// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "Filesystem.h"
#include <absl/types/optional.h>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace sfz {

/**
 * @brief An open file of a FileSource. Used by one thread at a time.
 */
class OpenFile {
public:
    virtual ~OpenFile() = default;

    /**
     * @brief Read up to @p count bytes from @p offset, which may be past the end.
     *
     * @return the number of bytes read, 0 at the end of the file, or -1 on error
     */
    virtual int64_t read(uint64_t offset, void* buffer, size_t count) = 0;

    /**
     * @brief Get the size in bytes, or -1 on error.
     */
    virtual int64_t size() = 0;
};

/**
 * @brief Read @p memory as a file. The memory is not copied, and has to outlive it.
 */
std::unique_ptr<OpenFile> openMemory(const void* memory, size_t length);

/**
 * @brief Where the files of an instrument come from: the SFZ file, the files
 * it includes and its samples.
 *
 * The control thread and the background loading threads call it, possibly at
 * the same time, and never the audio thread. The files are read as long as an
 * instrument uses them, and not only during the load.
 */
class FileSource {
public:
    virtual ~FileSource() = default;

    /**
     * @brief What identifies a file, and one state of its content.
     */
    struct ResolvedFile {
        fs::path path; //!< to pass to open(), the same for every name of the file
        uint64_t size { 0 };
        int64_t version { 0 }; //!< changes with the content, such as a modification time
    };

    /**
     * @brief Check that the file @p name exists in @p directory. Updates
     * @p name if the file is found with another casing.
     *
     * @param error set to the reason when it returns false
     */
    virtual bool findName(const fs::path& directory, std::string& name, std::string& error) const = 0;

    /**
     * @brief Identify the file @p name of @p directory, with its exact casing.
     */
    virtual absl::optional<ResolvedFile> resolve(const fs::path& directory, const std::string& name) const = 0;

    /**
     * @brief Open a file, or return null if it cannot be read.
     *
     * @param path a path given by resolve()
     */
    virtual std::unique_ptr<OpenFile> open(const fs::path& path) const = 0;

    /**
     * @brief Open an SFZ file or a file that it includes, by a path which was
     * not resolved.
     */
    virtual std::unique_ptr<OpenFile> openDocument(const fs::path& path) const { return open(path); }

    /**
     * @brief The path that the host sees for a file which was not resolved.
     */
    virtual std::string publicPath(const fs::path& path) const;

    /**
     * @brief What tells the sources apart. Two objects which read the same
     * files can have the same identity, and then share the loaded samples.
     */
    virtual const void* identity() const { return this; }

    /**
     * @brief Whether the paths are those of ordinary files, that a library can
     * open by itself. The other paths are only names for the source.
     */
    virtual bool hasNativePaths() const { return false; }

    /**
     * @brief The source which reads the files of the system, the same for the
     * whole process.
     */
    static const std::shared_ptr<const FileSource>& fileSystem();
};

} // namespace sfz
