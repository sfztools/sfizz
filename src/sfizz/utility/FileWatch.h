// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "../Filesystem.h"
#include <absl/types/optional.h>
#include <system_error>
#include <utility>
#include <vector>

namespace sfz {

/**
 * @brief Tracks the latest modification time of one or more files on disk.
 *
 * Filesystem queries wrap paths with extendedLengthPath() so long Windows paths
 * (> MAX_PATH) are handled consistently, and ignore missing or unreadable files
 * via std::error_code instead of throwing.
 */
class FileWatch {
public:
    /// @brief Stop watching all files and clear the recorded modification time.
    void clear()
    {
        files_.clear();
        modificationTime_.reset();
    }

    /// @brief Watch a single file (or stop watching if empty).
    void watch(absl::optional<fs::path> file)
    {
        files_.clear();
        if (file)
            files_.push_back(std::move(*file));

        modificationTime_ = latestModificationTime();
    }

    /// @brief Watch a collection of files (e.g. an SFZ and its #included files).
    template <class PathRange>
    void watchAll(const PathRange& files)
    {
        files_.assign(files.begin(), files.end());
        modificationTime_ = latestModificationTime();
    }

    /**
     * @brief Check whether any watched file is newer than the recorded timestamp.
     *
     * @param advance If true, updates the recorded timestamp on change so
     *                subsequent calls return false until the file changes again.
     */
    bool hasChanged(bool advance = false)
    {
        if (!modificationTime_)
            return false;

        const auto current = latestModificationTime();
        if (!current || !(*current > *modificationTime_))
            return false;

        if (advance)
            modificationTime_ = current;

        return true;
    }

    /// @brief Return the latest modification time across all watched files.
    absl::optional<fs::file_time_type> latestModificationTime() const
    {
        absl::optional<fs::file_time_type> latest;
        for (const auto& file : files_) {
            std::error_code ec;
            const auto fileTime = fs::last_write_time(extendedLengthPath(file), ec);
            if (!ec && (!latest || fileTime > *latest))
                latest = fileTime;
        }
        return latest;
    }

private:
    std::vector<fs::path> files_;
    absl::optional<fs::file_time_type> modificationTime_;
};

} // namespace sfz
