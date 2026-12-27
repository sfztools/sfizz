// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// The native side of the Android test: two sources of files, for the assets of
// the application and for the documents of a folder, and the rendering of a note.
// It only uses the public API of sfizz.

#include <sfizz.h>
#include <android/asset_manager.h>
#include <android/asset_manager_jni.h>
#include <jni.h>
#include <sys/stat.h>
#include <unistd.h>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

constexpr int sampleRate { 48000 };
constexpr int blockSize { 256 };
constexpr int numBlocks { 2 * sampleRate / blockSize };
// Much shorter than the samples, so that most of them is streamed
constexpr uint32_t preloadSize { 1024 };

JavaVM* javaVM { nullptr };

// The Java environment of the current thread. The background threads of sfizz are
// unknown to Java, so this attaches them until they end.
JNIEnv* javaEnv()
{
    struct Attachment {
        ~Attachment()
        {
            if (attached)
                javaVM->DetachCurrentThread();
        }
        bool attached { false };
    };
    thread_local Attachment attachment;

    JNIEnv* env = nullptr;
    if (javaVM->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) == JNI_EDETACHED)
        attachment.attached = javaVM->AttachCurrentThread(&env, nullptr) == JNI_OK;

    return env;
}

std::string toString(JNIEnv* env, jstring string)
{
    const char* chars = env->GetStringUTFChars(string, nullptr);
    std::string result { chars };
    env->ReleaseStringUTFChars(string, chars);
    return result;
}

///
// The files of the application, given to sfizz through its C functions

class File {
public:
    virtual ~File() = default;
    virtual int64_t read(uint64_t offset, void* buffer, size_t count) = 0;
    virtual int64_t size() = 0;
};

class Source {
public:
    virtual ~Source() = default;
    // Changes the id if it is not the path
    virtual bool resolve(const std::string& path, std::string& id) = 0;
    virtual std::unique_ptr<File> open(const std::string& id) = 0;

    // sfizz deletes the source when nothing uses it anymore
    static sfizz_file_source_t* create(std::unique_ptr<Source> source)
    {
        sfizz_file_callbacks_t callbacks {};
        callbacks.resolve = [](void* data, const char* path, const char** id, int64_t*) {
            auto& self = *static_cast<Source*>(data);
            self.lastId_ = path;
            if (!self.resolve(path, self.lastId_))
                return false;

            *id = self.lastId_.c_str();
            return true;
        };
        callbacks.open = [](void* data, const char* id) -> void* {
            return static_cast<Source*>(data)->open(id).release();
        };
        callbacks.read = [](void*, void* file, uint64_t offset, void* buffer, size_t count) {
            return static_cast<File*>(file)->read(offset, buffer, count);
        };
        callbacks.size = [](void*, void* file) { return static_cast<File*>(file)->size(); };
        callbacks.close = [](void*, void* file) { delete static_cast<File*>(file); };
        callbacks.release = [](void* data) { delete static_cast<Source*>(data); };
        return sfizz_create_file_source(&callbacks, source.release());
    }

private:
    std::string lastId_; // sfizz copies it as soon as resolve returns
};

///
// Assets

class AssetFile : public File {
public:
    explicit AssetFile(AAsset* asset)
        : asset_(asset)
    {
    }

    ~AssetFile() override { AAsset_close(asset_); }

    int64_t read(uint64_t offset, void* buffer, size_t count) override
    {
        // Seeking past the end is an error for an asset
        if (offset >= static_cast<uint64_t>(size()))
            return 0;

        if (AAsset_seek64(asset_, static_cast<off64_t>(offset), SEEK_SET) < 0)
            return -1;

        return AAsset_read(asset_, buffer, count);
    }

    int64_t size() override { return AAsset_getLength64(asset_); }

private:
    AAsset* asset_;
};

class AssetSource : public Source {
public:
    AssetSource(JNIEnv* env, jobject manager)
        : javaManager_(env->NewGlobalRef(manager))
        , manager_(AAssetManager_fromJava(env, javaManager_))
    {
    }

    ~AssetSource() override { javaEnv()->DeleteGlobalRef(javaManager_); }

    bool resolve(const std::string& path, std::string&) override { return open(path) != nullptr; }

    std::unique_ptr<File> open(const std::string& id) override
    {
        AAsset* asset = AAssetManager_open(manager_, id.c_str(), AASSET_MODE_RANDOM);
        if (!asset)
            return {};

        return std::make_unique<AssetFile>(asset);
    }

private:
    jobject javaManager_; // The native manager is valid as long as this one
    AAssetManager* manager_;
};

///
// Documents

class DescriptorFile : public File {
public:
    explicit DescriptorFile(int descriptor)
        : descriptor_(descriptor)
    {
    }

    ~DescriptorFile() override { close(descriptor_); }

    int64_t read(uint64_t offset, void* buffer, size_t count) override
    {
        return pread64(descriptor_, buffer, count, static_cast<off64_t>(offset));
    }

    int64_t size() override
    {
        struct stat64 info;
        return fstat64(descriptor_, &info) == 0 ? info.st_size : -1;
    }

private:
    int descriptor_;
};

class DocumentSource : public Source {
public:
    DocumentSource(JNIEnv* env, jobject folder)
        : folder_(env->NewGlobalRef(folder))
    {
        jclass folderClass = env->GetObjectClass(folder);
        find_ = env->GetMethodID(folderClass, "find", "(Ljava/lang/String;)Ljava/lang/String;");
        open_ = env->GetMethodID(folderClass, "open", "(Ljava/lang/String;)I");
        env->DeleteLocalRef(folderClass);
    }

    ~DocumentSource() override { javaEnv()->DeleteGlobalRef(folder_); }

    bool resolve(const std::string& path, std::string& id) override
    {
        JNIEnv* env = javaEnv();
        jstring javaPath = env->NewStringUTF(path.c_str());
        auto uri = static_cast<jstring>(env->CallObjectMethod(folder_, find_, javaPath));
        env->DeleteLocalRef(javaPath);
        if (clearException(env) || !uri)
            return false;

        id = toString(env, uri);
        env->DeleteLocalRef(uri);
        return true;
    }

    std::unique_ptr<File> open(const std::string& id) override
    {
        JNIEnv* env = javaEnv();
        jstring uri = env->NewStringUTF(id.c_str());
        const int descriptor = env->CallIntMethod(folder_, open_, uri);
        env->DeleteLocalRef(uri);
        if (clearException(env) || descriptor < 0)
            return {};

        return std::make_unique<DescriptorFile>(descriptor);
    }

private:
    // The functions of a source must not throw. Returns whether Java did.
    static bool clearException(JNIEnv* env)
    {
        if (!env->ExceptionCheck())
            return false;

        env->ExceptionDescribe();
        env->ExceptionClear();
        return true;
    }

    jobject folder_;
    jmethodID find_;
    jmethodID open_;
};

///
// Rendering

struct SynthDeleter {
    void operator()(sfizz_synth_t* synth) const { sfizz_free(synth); }
};

// Renders a note, whose sample is streamed by the background threads. Without a
// source, sfizz opens the files itself.
jfloatArray render(JNIEnv* env, const std::string& path, std::unique_ptr<Source> source, int note)
{
    const std::unique_ptr<sfizz_synth_t, SynthDeleter> owner { sfizz_create_synth() };
    sfizz_synth_t* synth = owner.get();
    sfizz_set_sample_rate(synth, sampleRate);
    sfizz_set_samples_per_block(synth, blockSize);
    sfizz_set_preload_size(synth, preloadSize);

    bool loaded = false;
    if (source) {
        sfizz_file_source_t* files = Source::create(std::move(source));
        loaded = sfizz_load_file_from_source(synth, path.c_str(), files);
        sfizz_free_file_source(files); // The synth keeps what it needs
    } else {
        loaded = sfizz_load_file(synth, path.c_str());
    }

    sfizz_value_t missingCount {};
    const int numMissingFiles = sfizz_query_instrument(synth, "/num_missing_files", &missingCount) ? missingCount.i : 0;
    if (!loaded || numMissingFiles > 0) {
        std::string message = "Could not load " + path + ", missing files:";
        for (int i = 0; i < numMissingFiles; ++i) {
            sfizz_value_t file {};
            const std::string filePath = "/missing_file" + std::to_string(i);
            if (sfizz_query_instrument(synth, filePath.c_str(), &file) && file.type == 's')
                message += std::string(" ") + file.s;
        }

        env->ThrowNew(env->FindClass("java/lang/IllegalStateException"), message.c_str());
        return nullptr;
    }

    // Each block waits for the background threads, so the output is always the same
    sfizz_enable_freewheeling(synth);
    sfizz_send_note_on(synth, 0, note, 127);

    std::vector<float> left(numBlocks * blockSize);
    std::vector<float> right(left.size());
    for (size_t start = 0; start < left.size(); start += blockSize) {
        float* channels[] = { &left[start], &right[start] };
        sfizz_render_block(synth, channels, 2, blockSize);
    }

    left.insert(left.end(), right.begin(), right.end());
    const auto size = static_cast<jsize>(left.size());
    jfloatArray result = env->NewFloatArray(size);
    if (result)
        env->SetFloatArrayRegion(result, 0, size, left.data());

    return result;
}

}

extern "C" {

JNIEXPORT jint JNI_OnLoad(JavaVM* vm, void*)
{
    javaVM = vm;
    return JNI_VERSION_1_6;
}

JNIEXPORT jfloatArray JNICALL Java_org_sfztools_sfizz_filetest_Renderer_renderFile(
    JNIEnv* env, jobject, jstring path, jint note)
{
    return render(env, toString(env, path), nullptr, note);
}

JNIEXPORT jfloatArray JNICALL Java_org_sfztools_sfizz_filetest_Renderer_renderAsset(
    JNIEnv* env, jobject, jobject assets, jstring path, jint note)
{
    return render(env, toString(env, path), std::make_unique<AssetSource>(env, assets), note);
}

JNIEXPORT jfloatArray JNICALL Java_org_sfztools_sfizz_filetest_Renderer_renderDocument(
    JNIEnv* env, jobject, jobject folder, jstring path, jint note)
{
    return render(env, toString(env, path), std::make_unique<DocumentSource>(env, folder), note);
}

}
