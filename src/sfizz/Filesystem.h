// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once

#include <filesystem>
#include <fstream>
#include <string>

namespace fs {
using namespace std::filesystem;
using ifstream = std::ifstream;
using ofstream = std::ofstream;
using fstream = std::fstream;
} // namespace fs

namespace sfz {

/**
 * @brief Return a path that Windows file APIs can use even beyond MAX_PATH.
 *
 * On Windows, absolute paths are normalized to native separators and prefixed
 * with the extended-length prefix `\\?\`, which lifts the MAX_PATH limitation.
 * Relative paths and other platforms are returned unchanged.
 */
inline fs::path extendedLengthPath(const fs::path& path)
{
#if defined(_WIN32)
    if (!path.is_absolute())
        return path;

    const fs::path normalized = path.lexically_normal().make_preferred();
    const std::wstring native = normalized.wstring();
    if (native.compare(0, 4, L"\\\\?\\") == 0 || native.compare(0, 4, L"\\\\.\\") == 0)
        return normalized;

    if (native.compare(0, 2, L"\\\\") == 0)
        return fs::path { L"\\\\?\\UNC\\" + native.substr(2) };

    return fs::path { L"\\\\?\\" + native };
#else
    return path;
#endif
}

} // namespace sfz
