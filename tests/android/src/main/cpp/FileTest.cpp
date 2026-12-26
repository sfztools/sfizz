// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// The native side of the Android test: two sources of files, for the assets of
// the application and for the documents of a folder, and the rendering of a note.
// It only uses the public API of sfizz.

#include <sfizz.hpp>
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
// Assets

class AssetFile : public sfz::HostFile {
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

class AssetSource : public sfz::HostFileSource {
public:
    AssetSource(JNIEnv* env, jobject manager)
        : javaManager_(env->NewGlobalRef(manager))
        , manager_(AAssetManager_fromJava(env, javaManager_))
    {
    }

    ~AssetSource() override { javaEnv()->DeleteGlobalRef(javaManager_); }

    bool resolve(const std::string& path, std::string&, int64_t&) override { return open(path) != nullptr; }

    std::unique_ptr<sfz::HostFile> open(const std::string& id) override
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

class DescriptorFile : public sfz::HostFile {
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

class DocumentSource : public sfz::HostFileSource {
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

    bool resolve(const std::string& path, std::string& id, int64_t&) override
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

    std::unique_ptr<sfz::HostFile> open(const std::string& id) override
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

// Renders a note, whose sample is streamed by the background threads. Without a
// source, sfizz opens the files itself.
jfloatArray render(JNIEnv* env, const std::string& path, std::shared_ptr<sfz::HostFileSource> source, int note)
{
    sfz::Sfizz synth;
    synth.setSampleRate(sampleRate);
    synth.setSamplesPerBlock(blockSize);
    synth.setPreloadSize(preloadSize);

    const bool loaded = source ? synth.loadSfzFile(path, std::move(source)) : synth.loadSfzFile(path);
    if (!loaded || !synth.getMissingFiles().empty()) {
        std::string message = "Could not load " + path + ", missing files:";
        for (const std::string& file : synth.getMissingFiles())
            message += " " + file;

        env->ThrowNew(env->FindClass("java/lang/IllegalStateException"), message.c_str());
        return nullptr;
    }

    // Each block waits for the background threads, so the output is always the same
    synth.enableFreeWheeling();
    synth.noteOn(0, note, 127);

    std::vector<float> left(numBlocks * blockSize);
    std::vector<float> right(left.size());
    for (size_t start = 0; start < left.size(); start += blockSize) {
        float* channels[] = { &left[start], &right[start] };
        synth.renderBlock(channels, blockSize);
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
    return render(env, toString(env, path), std::make_shared<AssetSource>(env, assets), note);
}

JNIEXPORT jfloatArray JNICALL Java_org_sfztools_sfizz_filetest_Renderer_renderDocument(
    JNIEnv* env, jobject, jobject folder, jstring path, jint note)
{
    return render(env, toString(env, path), std::make_shared<DocumentSource>(env, folder), note);
}

}
