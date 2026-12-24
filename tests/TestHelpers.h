// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "sfizz/Synth.h"
#include "sfizz/Region.h"
#include "sfizz/Voice.h"
#include "sfizz/Range.h"
#include "sfizz/Messaging.h"
#include "Catch.h"
#include "sfizz/modulations/ModKey.h"
#include <absl/strings/string_view.h>
#include "sfizz/Filesystem.h"
#include <atomic>
#include <chrono>
#include <iostream>
#include <iomanip>

class RegionCCView {
public:
    RegionCCView(const sfz::Region& region, sfz::ModKey target)
        : region_(region), target_(target)
    {
    }

    size_t size() const;
    bool empty() const;
    sfz::ModKey::Parameters at(int cc) const;
    float valueAt(int cc) const;

private:
    bool match(const sfz::Region::Connection& conn) const;

private:
    const sfz::Region& region_;
    sfz::ModKey target_;
};

template<class Range>
void almostEqualRanges(const Range& lhs, const Range& rhs)
{
    REQUIRE(lhs.getStart() == Approx(rhs.getStart()));
    REQUIRE(lhs.getEnd() == Approx(rhs.getEnd()));
}

template<class C>
void sortAll(C& container)
{
    std::sort(container.begin(), container.end());
}

template<class C, class... Args>
void sortAll(C& container, Args&... others)
{
    std::sort(container.begin(), container.end());
    sortAll(others...);
}

/**
 * @brief Get active voices from the synth
 *
 * @param synth
 * @return const std::vector<const sfz::Voice*>
 */
const std::vector<const sfz::Voice*> getActiveVoices(const sfz::Synth& synth);

/**
 * @brief Get playing (unreleased) voices from the synth
 *
 * @param synth
 * @return const std::vector<const sfz::Voice*>
 */
const std::vector<const sfz::Voice*> getPlayingVoices(const sfz::Synth& synth);


/**
 * @brief Count the number of playing (unreleased) voices from the synth
 *
 * @param synth
 * @return unsigned
 */
unsigned numPlayingVoices(const sfz::Synth& synth);

/**
 * @brief Count the number of active (not free or offed) voices from the synth
 *
 * @param synth
 * @return unsigned
 */
unsigned numActiveVoices(const sfz::Synth& synth);

/**
 * @brief Get the playing samples
 *
 * @param synth
 * @return std::vector<std::string>
 */
const std::vector<std::string> playingSamples(const sfz::Synth& synth);

/**
 * @brief Get the playing notes velocities
 *
 * @param synth
 * @return std::vector<float>
 */
const std::vector<float> playingVelocities(const sfz::Synth& synth);

/**
 * @brief Get the playing notes
 *
 * @param synth
 * @return std::vector<int>
 */
const std::vector<int> playingNotes(const sfz::Synth& synth);

/**
 * @brief Get the active samples
 *
 * @param synth
 * @return std::vector<std::string>
 */
const std::vector<std::string> activeSamples(const sfz::Synth& synth);

/**
 * @brief Get the active notes velocities
 *
 * @param synth
 * @return std::vector<float>
 */
const std::vector<float> activeVelocities(const sfz::Synth& synth);

/**
 * @brief Get the active notes
 *
 * @param synth
 * @return std::vector<int>
 */
const std::vector<int> activeNotes(const sfz::Synth& synth);

/**
 * @brief Create the default dot graph representation for standard regions
 *
 */
std::string createDefaultGraph(std::vector<std::string> lines, int numRegions = 1);

/**
 * @brief Create a dot graph with the specified lines.
 * The lines are sorted.
 *
 */
std::string createModulationDotGraph(std::vector<std::string> lines);

template <class Type>
bool approxEqual(absl::Span<const Type> lhs, absl::Span<const Type> rhs, Type eps = 1e-3)
{
    if (lhs.size() != rhs.size()) {
        std::cerr << "Span size are different: "<< lhs.size() << " != " << rhs.size() << '\n';
        return false;
    }

    bool different = false;
    for (size_t i = 0; i < rhs.size(); ++i)
        if (rhs[i] != Approx(lhs[i]).margin(eps)) {
            std::cerr << lhs[i] << " != " << rhs[i] << " (delta " << std::abs(rhs[i] - lhs[i]) << ") at index " << i << '\n';
            different = true;
            break;
        }

    auto print_span = [](absl::Span<const Type> span) {
        if (span.empty()) {
            std::cerr << "{ }" << '\n';
            return;
        }

        std::cerr << "{ ";
        if (span.size() < 16) {
            for (unsigned i = 0; i < span.size() - 1; ++i) {
                std::cerr << span[i] << ", ";
            }
        } else {
            for (unsigned i = 0; i < 8; ++i) {
                std::cerr << span[i] << ", ";
            }
            std::cerr << "..., ";
            for (unsigned i = span.size() - 8; i < span.size() - 1; ++i) {
                std::cerr << span[i] << ", ";
            }
        }
        std::cerr << span.back() << " }" << '\n';
    };

    if (different) {
        std::cerr << std::setprecision(3) << std::fixed;
        std::cerr << "Differences between spans" << '\n';
        std::cerr << "lhs: ";
        print_span(lhs);
        std::cerr << "rhs: ";
        print_span(rhs);
    }

    return !different;
}

/**
 * @brief Simple helper function that feeds all received messages into a std::vector<std::string>* in data.
 */
void simpleMessageReceiver(void* data, int delay, const char* path, const char* sig, const sfizz_arg_t* args);

/**
 * @brief Return the root tests directory (honors SFIZZ_TEST_DIR env var if set).
 */
fs::path testDir();

/**
 * @brief Return a path relative to the root tests directory.
 */
fs::path testDir(absl::string_view relativePath);

/**
 * @brief Return the TestFiles directory (honors SFIZZ_TEST_FILES env var if set).
 */
fs::path testFilesDir();

/**
 * @brief Return a path relative to the TestFiles directory.
 */
fs::path testFile(absl::string_view relativePath);

/**
 * @brief Write a mono 32-bit float WAV file.
 *
 * This does not use an audio library, as the one sfizz reads with may not
 * write (libsndfile builds have no dr_wav).
 *
 * @return true if the file was written
 */
bool writeMonoFloatWav(const fs::path& path, const std::vector<float>& frames, int sampleRate);

/**
 * @brief Render the left output of a synth block by block.
 *
 * @return the first numFrames frames
 */
std::vector<float> renderLeftChannel(sfz::Synth& synth, int numFrames);

/**
 * @brief Render one block, for the synth to switch to the instrument that a
 * load published; the switch happens at the next audio thread call.
 */
void renderOneBlock(sfz::Synth& synth);

/**
 * @brief Play one note at full velocity on an SFZ text and render the left output.
 *
 * The text loads as if it were the file at sfzPath, so sample paths resolve
 * from that directory.
 *
 * @return the first numFrames frames
 */
std::vector<float> renderNote(const fs::path& sfzPath, absl::string_view sfz, int sampleRate,
    int blockSize, int numFrames, int key = 60, int noteDelay = 0);

/**
 * @brief RAII temporary directory with a unique path, cleaned up on destruction.
 */
struct TempDir {
    fs::path path;
    explicit TempDir(absl::string_view prefix = "sfizz_test")
    {
        static std::atomic<uint64_t> counter { 0 };
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        const auto id = counter.fetch_add(1, std::memory_order_relaxed);
        path = fs::temp_directory_path()
            / (std::string(prefix) + "_" + std::to_string(stamp) + "_" + std::to_string(id));
        fs::create_directories(sfz::extendedLengthPath(path));
    }
    ~TempDir()
    {
        std::error_code ec;
        fs::remove_all(sfz::extendedLengthPath(path), ec);
    }

    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;
};
