// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "sfizz/Synth.h"
#include "sfizz/Region.h"
#include "sfizz/Voice.h"
#include "sfizz/Messaging.h"
#include "Catch.h"
#include <absl/strings/string_view.h>
#include "sfizz/Filesystem.h"
#include <atomic>
#include <chrono>
#include <iostream>
#include <iomanip>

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
