// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have received a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

/**
 * @file
 * @brief Entry point of the sfizz debug UI.
 *
 * Usage: sfizz_ui [file.sfz]
 */

#include "App.h"
#include <cstdio>
#include <memory>
#include <string>

int main(int argc, char** argv)
{
    std::string initialFile;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (!arg.empty() && arg[0] != '-')
            initialFile = arg;
        else
            std::fprintf(stderr, "sfizz_ui: ignoring argument '%s' (expected a .sfz file)\n", arg.c_str());
    }

    auto app = std::make_unique<App>(); // large lock-free rings: keep them off the stack
    if (!app->init(initialFile))
        return 1;
    const int result = app->run();
    app->shutdown();
    return result;
}
