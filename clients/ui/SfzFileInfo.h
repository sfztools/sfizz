// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have received a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

/**
 * @file
 * @brief Lightweight scan of an SFZ file to learn which keys are playable.
 */

#pragma once

#include <array>
#include <cstdint>
#include <string>

/**
 * @brief Result of scanning an SFZ file for note range opcodes.
 *
 * `validNotes[n]` tells whether key n is mapped by at least one region
 * (via key/lokey/hikey). If the file sets no note constraint at all,
 * `hasConstraints` is false and every key counts as valid.
 */
struct SfzFileInfo {
    std::array<bool, 128> validNotes {};
    bool hasConstraints = false;

    bool isValid(int note) const noexcept { return !hasConstraints || validNotes[static_cast<size_t>(note)]; }

    //! Read and scan the file. UI/control thread only. Returns false if the
    //! file cannot be read (validNotes then stays all-false/hasConstraints=false).
    bool parse(const std::string& path);

    //! Parse a note number from "60" or a note name like "c#4". Returns false on failure.
    static bool noteFromName(const std::string& text, int& note);
};
