// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have received a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

/**
 * @file
 * @brief Small in-app file browser (std::filesystem based, no native dialog).
 */

#pragma once

#include <string>
#include <utility>
#include <vector>

class FileBrowser {
public:
    //! Draw the browser. Returns true when the user picked a file; the path is
    //! then available in `pickedPath`.
    bool draw(const char* id, const std::string& extension, std::string& pickedPath);

    const std::string& currentDir() const noexcept { return currentDir_; }
    void setCurrentDir(const std::string& dir);

    //! Case-insensitive test of the end of `name`.
    static bool hasExtension(const std::string& name, const std::string& extension);

private:
    void refresh(const std::string& extension);

    std::string currentDir_;
    std::vector<std::pair<std::string, bool>> entries_; // name, isDirectory
    bool dirty_ = true;
    bool showAllFiles_ = false;
    std::string selected_;
    char pathBuffer_[1024] = {};
};
