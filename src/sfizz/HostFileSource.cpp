// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "HostFileSource.h"
#include "utility/U8Strings.h"
#include <absl/memory/memory.h>
#include <absl/strings/ascii.h>
#include <absl/strings/str_cat.h>
#include <algorithm>
#include <utility>

namespace sfz {

/// The path as the hosts see it, in UTF-8 with slashes and without the `..`
/// that can be removed
static std::string hostPath(const fs::path& path)
{
    return from_u8string(path.lexically_normal().generic_u8string());
}

// The name stays as it is, since the id tells which file it is
bool HostFileSource::findName(const fs::path& directory, std::string& name, std::string& error) const
{
    if (resolve(directory, name))
        return true;

    error = absl::StrCat("File not found: ", hostPath(directory / u8Path(name)));
    return false;
}

absl::optional<FileSource::ResolvedFile> HostFileSource::resolve(const fs::path& directory, const std::string& name) const
{
    return resolve(directory / u8Path(name));
}

absl::optional<FileSource::ResolvedFile> HostFileSource::resolve(const fs::path& path) const
{
    const std::string asked = hostPath(path);
    std::string id = asked;
    ResolvedFile file;
    if (!resolvePath(asked, id, file.version))
        return {};

    file.path = u8Path(id);
    return file;
}

std::unique_ptr<OpenFile> HostFileSource::open(const fs::path& path) const
{
    return openId(u8EncodedString(path));
}

std::unique_ptr<OpenFile> HostFileSource::openDocument(const fs::path& path) const
{
    const absl::optional<ResolvedFile> file = resolve(path);
    if (!file)
        return {};

    return open(file->path);
}

std::string HostFileSource::publicPath(const fs::path& path) const
{
    return hostPath(path);
}

///
// MemoryFileSource

namespace {

/// Compares the paths without their casing
int comparePaths(const std::string& a, const std::string& b) noexcept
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

/// An open file keeps its contents, even if the source removes them
class MemoryFile : public OpenFile {
public:
    explicit MemoryFile(std::shared_ptr<const std::string> contents)
        : contents_(std::move(contents))
        , memory_(openMemory(contents_->data(), contents_->size()))
    {
    }

    int64_t read(uint64_t offset, void* buffer, size_t count) override { return memory_->read(offset, buffer, count); }
    int64_t size() override { return memory_->size(); }

private:
    std::shared_ptr<const std::string> contents_;
    std::unique_ptr<OpenFile> memory_;
};

} // namespace

bool MemoryFileSource::PathLess::operator()(const std::string& a, const std::string& b) const noexcept
{
    const int order = comparePaths(a, b);
    return order != 0 ? order < 0 : a < b;
}

bool MemoryFileSource::PathLess::operator()(const std::string& a, AnyCase b) const noexcept
{
    return comparePaths(a, b.path) < 0;
}

bool MemoryFileSource::PathLess::operator()(AnyCase a, const std::string& b) const noexcept
{
    return comparePaths(a.path, b) < 0;
}

void MemoryFileSource::addFile(const std::string& path, const void* data, size_t size)
{
    // The data can be null for an empty file
    auto contents = data
        ? std::make_shared<const std::string>(static_cast<const char*>(data), size)
        : std::make_shared<const std::string>();
    const std::string key = hostPath(u8Path(path));

    std::lock_guard<std::mutex> lock { mutex_ };
    files_[key] = { std::move(contents), ++lastVersion_ };
}

bool MemoryFileSource::removeFile(const std::string& path)
{
    const std::string key = hostPath(u8Path(path));

    std::lock_guard<std::mutex> lock { mutex_ };
    return files_.erase(key) > 0;
}

bool MemoryFileSource::resolvePath(const std::string& path, std::string& id, int64_t& version) const
{
    std::lock_guard<std::mutex> lock { mutex_ };
    auto it = files_.find(path);
    if (it == files_.end())
        it = files_.find(AnyCase { path });

    if (it == files_.end())
        return false;

    id = it->first;
    version = it->second.version;
    return true;
}

std::unique_ptr<OpenFile> MemoryFileSource::openId(const std::string& id) const
{
    std::lock_guard<std::mutex> lock { mutex_ };
    const auto it = files_.find(id);
    if (it == files_.end())
        return {};

    return absl::make_unique<MemoryFile>(it->second.contents);
}

} // namespace sfz
