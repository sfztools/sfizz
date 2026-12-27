// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "HostFileSource.h"
#include "sfizz.hpp"
#include "utility/U8Strings.h"
#include <absl/memory/memory.h>
#include <absl/strings/ascii.h>
#include <absl/strings/str_cat.h>
#include <algorithm>
#include <map>
#include <mutex>
#include <utility>

namespace sfz {

namespace {

/// The path as the hosts see it, in UTF-8 with slashes and without the `..`
/// that can be removed
std::string hostPath(const fs::path& path)
{
    return from_u8string(path.lexically_normal().generic_u8string());
}

class OpenHostFile : public OpenFile {
public:
    explicit OpenHostFile(std::unique_ptr<HostFile> file)
        : file_(std::move(file))
    {
    }

    int64_t read(uint64_t offset, void* buffer, size_t count) override
    {
        const int64_t got = file_->read(offset, buffer, count);
        // The callers trust the count to stay in their buffers
        return (got < 0 || static_cast<uint64_t>(got) > count) ? -1 : got;
    }

    int64_t size() override { return file_->size(); }

private:
    std::unique_ptr<HostFile> file_;
};

class HostFileSourceAdapter : public FileSource {
public:
    explicit HostFileSourceAdapter(std::shared_ptr<HostFileSource> source)
        : source_(std::move(source))
    {
    }

    // The name stays as it is, since the id tells which file it is
    bool findName(const fs::path& directory, std::string& name, std::string& error) const override
    {
        if (resolve(directory, name))
            return true;

        error = absl::StrCat("File not found: ", hostPath(directory / u8Path(name)));
        return false;
    }

    absl::optional<ResolvedFile> resolve(const fs::path& directory, const std::string& name) const override
    {
        return resolve(directory / u8Path(name));
    }

    std::unique_ptr<OpenFile> open(const fs::path& path) const override
    {
        std::unique_ptr<HostFile> file = source_->open(u8EncodedString(path));
        if (!file)
            return {};

        return absl::make_unique<OpenHostFile>(std::move(file));
    }

    std::unique_ptr<OpenFile> openDocument(const fs::path& path) const override
    {
        const absl::optional<ResolvedFile> file = resolve(path);
        if (!file)
            return {};

        return open(file->path);
    }

    std::string publicPath(const fs::path& path) const override { return hostPath(path); }

    const void* identity() const override { return source_.get(); }

private:
    absl::optional<ResolvedFile> resolve(const fs::path& path) const
    {
        const std::string asked = hostPath(path);
        std::string id = asked;
        ResolvedFile file;
        if (!source_->resolve(asked, id, file.version))
            return {};

        file.path = u8Path(id);
        return file;
    }

    std::shared_ptr<HostFileSource> source_;
};

} // namespace

std::shared_ptr<const FileSource> makeFileSource(std::shared_ptr<HostFileSource> source)
{
    return std::make_shared<HostFileSourceAdapter>(std::move(source));
}

///
// MemoryFileSource

namespace {

/// A path to find whatever its casing
struct AnyCase {
    const std::string& path;
};

/// Sorts the paths without their casing, and those which only differ by it with
/// it, to find both an exact path and one in another casing
struct PathLess {
    using is_transparent = void;

    static int compare(const std::string& a, const std::string& b) noexcept
    {
        const size_t length = std::min(a.size(), b.size());
        for (size_t i = 0; i < length; ++i) {
            const auto ca = absl::ascii_tolower(static_cast<unsigned char>(a[i]));
            const auto cb = absl::ascii_tolower(static_cast<unsigned char>(b[i]));
            if (ca != cb)
                return ca < cb ? -1 : 1;
        }

        return a.size() == b.size() ? 0 : (a.size() < b.size() ? -1 : 1);
    }

    bool operator()(const std::string& a, const std::string& b) const noexcept
    {
        const int order = compare(a, b);
        return order != 0 ? order < 0 : a < b;
    }

    bool operator()(const std::string& a, AnyCase b) const noexcept { return compare(a, b.path) < 0; }
    bool operator()(AnyCase a, const std::string& b) const noexcept { return compare(a.path, b) < 0; }
};

} // namespace

struct MemoryFileSource::Impl {
    using Contents = std::shared_ptr<const std::string>;

    struct Entry {
        Contents contents;
        int64_t version { 0 };
    };

    // An open file keeps its contents, even if the source removes them
    class File : public HostFile {
    public:
        explicit File(Contents contents)
            : contents_(std::move(contents))
            , memory_(openMemory(contents_->data(), contents_->size()))
        {
        }

        int64_t read(uint64_t offset, void* buffer, size_t count) override { return memory_->read(offset, buffer, count); }
        int64_t size() override { return memory_->size(); }

    private:
        Contents contents_;
        std::unique_ptr<OpenFile> memory_;
    };

    std::mutex mutex;
    std::map<std::string, Entry, PathLess> files;
    int64_t lastVersion { 0 };
};

MemoryFileSource::MemoryFileSource()
    : impl_(absl::make_unique<Impl>())
{
}

MemoryFileSource::~MemoryFileSource() = default;

void MemoryFileSource::addFile(const std::string& path, const void* data, size_t size)
{
    // The data can be null for an empty file
    auto contents = data
        ? std::make_shared<const std::string>(static_cast<const char*>(data), size)
        : std::make_shared<const std::string>();
    const std::string key = hostPath(u8Path(path));

    std::lock_guard<std::mutex> lock { impl_->mutex };
    impl_->files[key] = { std::move(contents), ++impl_->lastVersion };
}

bool MemoryFileSource::removeFile(const std::string& path)
{
    const std::string key = hostPath(u8Path(path));

    std::lock_guard<std::mutex> lock { impl_->mutex };
    return impl_->files.erase(key) > 0;
}

bool MemoryFileSource::resolve(const std::string& path, std::string& id, int64_t& version)
{
    std::lock_guard<std::mutex> lock { impl_->mutex };
    auto it = impl_->files.find(path);
    if (it == impl_->files.end())
        it = impl_->files.find(AnyCase { path });

    if (it == impl_->files.end())
        return false;

    id = it->first;
    version = it->second.version;
    return true;
}

std::unique_ptr<HostFile> MemoryFileSource::open(const std::string& id)
{
    std::lock_guard<std::mutex> lock { impl_->mutex };
    const auto it = impl_->files.find(id);
    if (it == impl_->files.end())
        return {};

    return absl::make_unique<Impl::File>(it->second.contents);
}

} // namespace sfz
