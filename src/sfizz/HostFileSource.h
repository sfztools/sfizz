// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "FileSource.h"
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>

namespace sfz {

/**
 * @brief Files that the host gives to the synth, where the synth cannot open
 * them by path: the SFZ file, the files that it includes and its samples.
 *
 * The paths that the synth asks for start from the path given to
 * sfizz_load_file_from_source() or
 * sfizz_load_string_from_source(). When loading "Piano/main.sfz",
 * its sample "../Samples/a.wav" is asked for as "Samples/a.wav". They are in
 * UTF-8 and separated by slashes, and they are not URLs. The current directory
 * plays no part.
 *
 * The synth calls resolvePath() on the control thread, in the functions which load
 * an SFZ file and in sfizz_set_preload_size(). It calls openId() and uses the files
 * there and on its background threads too, possibly several at once, as long as
 * an instrument loaded from the source plays: the samples stream from their
 * files, which are opened again when needed. When freewheeling, the thread which
 * renders can also do it. The audio thread never does it in live mode. If synths
 * with different control threads share a source, they can also call resolvePath() at
 * the same time.
 *
 * These functions must not throw, nor call the synth.
 *
 * The synth keeps the source while it needs it, and may release it on one of
 * its background threads, some time after the instrument was replaced. Two loads
 * from the same source share the samples that they have in common.
 */
class HostFileSource : public FileSource {
public:
    /**
     * @brief Find a file from its path. It is called several times for the same
     * file, so it should be fast.
     *
     * @param path    The path of the file, as described above.
     * @param id      What to give to openId() for this file, which is the path
     *                unless this function changes it. It must be the same each
     *                time, and tell the files apart. For samples it should end
     *                with the file name: the headerless formats are only known
     *                by it.
     * @param version A number that changes with the content of the file, such
     *                as a modification time, or 0 if this is not known. A load
     *                does not read a sample again if it is still in memory with
     *                the same number, so with a constant number it can miss a
     *                change of the file.
     *
     * @return @false if there is no such file.
     */
    virtual bool resolvePath(const std::string& path, std::string& id, int64_t& version) const = 0;

    /**
     * @brief Open a file, or return null if it cannot be read.
     *
     * @param id The identifier given by resolvePath().
     */
    virtual std::unique_ptr<OpenFile> openId(const std::string& id) const = 0;

    // What the synth calls, with the paths as the host sees them
    bool findName(const fs::path& directory, std::string& name, std::string& error) const final;
    absl::optional<ResolvedFile> resolve(const fs::path& directory, const std::string& name) const final;
    std::unique_ptr<OpenFile> open(const fs::path& path) const final;
    std::unique_ptr<OpenFile> openDocument(const fs::path& path) const final;
    std::string publicPath(const fs::path& path) const final;

private:
    absl::optional<ResolvedFile> resolve(const fs::path& path) const;
};

/**
 * @brief Files in memory, to load an instrument from.
 *
 * The files are found with another casing if the exact path does not exist, as
 * they are in the file system.
 *
 * The functions can be called from any thread, including while an instrument
 * plays from these files.
 */
class MemoryFileSource : public HostFileSource {
public:
    /**
     * @brief Add a file, or replace the one with the same path. Load the
     * instrument again after replacing one of its files: until then, its
     * samples can stream from the new file.
     *
     * @param path The path of the file, in UTF-8.
     * @param data The content of the file, which is copied.
     * @param size The size of the content in bytes.
     */
    void addFile(const std::string& path, const void* data, size_t size);

    /**
     * @brief Remove a file. The samples that stream from it then only play
     * what is already loaded.
     *
     * @return @false if there is no file with this exact path.
     */
    bool removeFile(const std::string& path);

    bool resolvePath(const std::string& path, std::string& id, int64_t& version) const override;
    std::unique_ptr<OpenFile> openId(const std::string& id) const override;

private:
    /// A path to find whatever its casing
    struct AnyCase {
        const std::string& path;
    };

    /// Sorts the paths without their casing, and those which only differ by it with
    /// it, to find both an exact path and one in another casing
    struct PathLess {
        using is_transparent = void;
        bool operator()(const std::string& a, const std::string& b) const noexcept;
        bool operator()(const std::string& a, AnyCase b) const noexcept;
        bool operator()(AnyCase a, const std::string& b) const noexcept;
    };

    struct Entry {
        std::shared_ptr<const std::string> contents;
        int64_t version { 0 };
    };

    mutable std::mutex mutex_;
    std::map<std::string, Entry, PathLess> files_;
    int64_t lastVersion_ { 0 };
};

} // namespace sfz
