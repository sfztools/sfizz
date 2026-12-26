// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "FileSource.h"
#include "utility/U8Strings.h"
#include <absl/memory/memory.h>
#include <absl/strings/match.h>
#include <absl/strings/str_cat.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <system_error>

namespace sfz {

namespace {

struct FileCloser {
    void operator()(FILE* file) const noexcept { fclose(file); }
};

class FileSystemFile : public OpenFile {
public:
    explicit FileSystemFile(FILE* file)
        : file_(file)
    {
    }

    int64_t read(uint64_t offset, void* buffer, size_t count) override
    {
        // Seek only when needed: it drops what the file has buffered, and some
        // files such as pipes cannot do it
        if (offset != position_ && !seek(static_cast<int64_t>(offset), SEEK_SET))
            return -1;

        const size_t got = fread(buffer, 1, count, file_.get());
        position_ = offset + got;
        if (got > 0 || !ferror(file_.get()))
            return static_cast<int64_t>(got);

        // Otherwise the next reads would fail too, even at the end of the file
        clearerr(file_.get());
        return -1;
    }

    int64_t size() override
    {
        // The position stays the same if the file cannot seek
        if (!seek(0, SEEK_END))
            return -1;

        // The next read has to seek
        position_ = UINT64_MAX;

#if defined(_WIN32)
        return _ftelli64(file_.get());
#else
        return ftello(file_.get());
#endif
    }

private:
    bool seek(int64_t offset, int origin)
    {
#if defined(_WIN32)
        return _fseeki64(file_.get(), offset, origin) == 0;
#else
        return fseeko(file_.get(), static_cast<off_t>(offset), origin) == 0;
#endif
    }

    std::unique_ptr<FILE, FileCloser> file_;
    uint64_t position_ { 0 };
};

class MemoryFile : public OpenFile {
public:
    MemoryFile(const void* memory, size_t length)
        : memory_(static_cast<const char*>(memory))
        , length_(length)
    {
    }

    int64_t read(uint64_t offset, void* buffer, size_t count) override
    {
        // The buffer can be null when nothing is asked for
        if (count == 0 || offset >= length_)
            return 0;

        count = std::min(count, length_ - static_cast<size_t>(offset));
        std::memcpy(buffer, memory_ + offset, count);
        return static_cast<int64_t>(count);
    }

    int64_t size() override { return static_cast<int64_t>(length_); }

private:
    const char* memory_;
    size_t length_;
};

class FileSystemSource : public FileSource {
public:
    bool findName(const fs::path& directory, std::string& name, std::string& error) const override;
    absl::optional<ResolvedFile> resolve(const fs::path& directory, const std::string& name) const override;
    std::unique_ptr<OpenFile> open(const fs::path& path) const override;
    bool hasNativePaths() const override { return true; }
};

bool FileSystemSource::findName(const fs::path& directory, std::string& name, std::string& error) const
{
    const fs::path root = extendedLengthPath(directory);
    fs::path path = extendedLengthPath(root / u8Path(name));
    std::error_code ec;
    if (fs::exists(path, ec))
        return true;

    fs::path oldPath = std::move(path);
    path = oldPath.root_path();

    static const fs::path dot { "." };
    static const fs::path dotdot { ".." };

    for (const fs::path& part : oldPath.relative_path()) {
#if defined(_WIN32)
        // On MSVC STL, `\\?\C:\dir` splits as root_path `\\?\` followed by `C:`
        // in relative_path(); append the drive root directly instead of iterating `\\?\`.
        if (path == L"\\\\?\\" && part.wstring().size() == 2 && part.wstring()[1] == L':') {
            path = fs::path { path.wstring() + part.wstring() + L'\\' };
            continue;
        }
#endif
        if (part == dot || part == dotdot) {
            path /= part;
            continue;
        }

        if (fs::exists(path / part, ec)) {
            path /= part;
            continue;
        }

        auto it = path.empty() ? fs::directory_iterator { dot, ec } : fs::directory_iterator { path, ec };
        if (ec) {
            error = absl::StrCat("Error creating a directory iterator for ", name,
                " (error code: ", ec.message(), ")");
            return false;
        }

        auto searchPredicate = [&part](const fs::directory_entry& ent) -> bool {
            return absl::EqualsIgnoreCase(
                u8EncodedString(ent.path().filename()), u8EncodedString(part));
        };

        while (it != fs::directory_iterator {} && !searchPredicate(*it))
            it.increment(ec);

        if (it == fs::directory_iterator {}) {
            error = absl::StrCat("File not found, could not resolve ", name);
            return false;
        }

        path /= it->path().filename();
    }

    const auto newPath = fs::relative(path, root, ec);
    if (ec) {
        error = absl::StrCat("Error extracting the new relative path for ", name,
            " (error code: ", ec.message(), ")");
        return false;
    }

    name = u8EncodedString(newPath);
    return true;
}

absl::optional<FileSource::ResolvedFile> FileSystemSource::resolve(const fs::path& directory, const std::string& name) const
{
    const fs::path raw = extendedLengthPath(extendedLengthPath(directory) / u8Path(name));
    std::error_code ec;
    if (!fs::exists(raw, ec) || ec)
        return {};

    fs::path normalized = fs::weakly_canonical(raw, ec);
    if (ec)
        normalized = raw.lexically_normal();

    normalized = extendedLengthPath(normalized);

    const auto size = fs::file_size(normalized, ec);
    if (ec)
        return {};

    const auto mtime = fs::last_write_time(normalized, ec);
    if (ec)
        return {};

    ResolvedFile file;
    file.path = std::move(normalized);
    file.size = static_cast<uint64_t>(size);
    file.version = static_cast<int64_t>(mtime.time_since_epoch().count());
    return file;
}

std::unique_ptr<OpenFile> FileSystemSource::open(const fs::path& path) const
{
#if defined(_WIN32)
    FILE* file = _wfopen(extendedLengthPath(path).c_str(), L"rb");
#else
    FILE* file = fopen(path.c_str(), "rb");
#endif
    if (!file)
        return {};

    return absl::make_unique<FileSystemFile>(file);
}

} // namespace

std::unique_ptr<OpenFile> openMemory(const void* memory, size_t length)
{
    return absl::make_unique<MemoryFile>(memory, length);
}

std::string FileSource::publicPath(const fs::path& path) const
{
    return u8EncodedString(path);
}

const std::shared_ptr<const FileSource>& FileSource::fileSystem()
{
    static const std::shared_ptr<const FileSource> source = std::make_shared<FileSystemSource>();
    return source;
}

} // namespace sfz
