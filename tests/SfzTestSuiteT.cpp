// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "TestHelpers.h"
#include "sfizz/Synth.h"
#include "sfizz/parser/Parser.h"
#include "sfizz/parser/ParserListener.h"
#include "sfizz/Filesystem.h"
#include "Catch.h"
#include <absl/strings/str_cat.h>
#include <algorithm>
#include <string>
#include <vector>

#ifndef SFIZZ_SFZ_TEST_SUITE_DIR
#define SFIZZ_SFZ_TEST_SUITE_DIR ""
#endif

namespace {

fs::path sfzSuiteDir()
{
    if (const char* envDir = std::getenv("SFIZZ_SFZ_TEST_SUITE_DIR")) {
        if (envDir[0] != '\0')
            return fs::u8path(envDir);
    }
    return fs::u8path(SFIZZ_SFZ_TEST_SUITE_DIR);
}

struct ParseResult {
    size_t errorCount { 0 };
    size_t warningCount { 0 };
    std::vector<std::string> errors;
    std::vector<std::string> warnings;
};

class ResultCollector : public sfz::ParserListener {
public:
    void onParseError(const sfz::SourceRange&, const std::string& message) override
    {
        result.errors.push_back(message);
    }

    void onParseWarning(const sfz::SourceRange&, const std::string& message) override
    {
        result.warnings.push_back(message);
    }

    ParseResult result;
};

std::vector<fs::path> collectSfzFiles(const fs::path& root)
{
    std::vector<fs::path> files;
    std::error_code ec;
    for (const auto& entry : fs::recursive_directory_iterator(root, ec)) {
        if (ec)
            break;
        if (entry.is_regular_file() && entry.path().extension() == ".sfz")
            files.push_back(entry.path());
    }
    std::sort(files.begin(), files.end());
    return files;
}

} // namespace

TEST_CASE("[sfz_test_suite] suite directory is available", "[sfz_test_suite]")
{
    const fs::path dir = sfzSuiteDir();
    REQUIRE_FALSE(dir.empty());
    REQUIRE(fs::is_directory(dir));
}

TEST_CASE("[sfz_test_suite] all files parse without errors", "[sfz_test_suite]")
{
    const fs::path dir = sfzSuiteDir();
    const auto files = collectSfzFiles(dir);
    REQUIRE_FALSE(files.empty());

    size_t totalErrors = 0;
    size_t totalWarnings = 0;

    for (const auto& file : files) {
        const std::string relative = fs::relative(file, dir).string();
        DYNAMIC_SECTION(relative)
        {
            sfz::Parser parser;
            ResultCollector collector;
            parser.setListener(&collector);
            parser.parseFile(file);

            const ParseResult& result = collector.result;
            totalErrors += result.errors.size();
            totalWarnings += result.warnings.size();

            INFO("Errors: " << result.errors.size() << ", Warnings: " << result.warnings.size());
            for (const auto& msg : result.errors)
                INFO("  error: " << msg);
            for (const auto& msg : result.warnings)
                INFO("  warning: " << msg);

            CHECK(result.errors.empty());
        }
    }

    INFO("Total files: " << files.size() << ", total errors: " << totalErrors << ", total warnings: " << totalWarnings);
}

TEST_CASE("[sfz_test_suite] all files load into Synth", "[sfz_test_suite]")
{
    const fs::path dir = sfzSuiteDir();
    const auto files = collectSfzFiles(dir);
    REQUIRE_FALSE(files.empty());

    size_t loadedCount = 0;
    size_t emptyCount = 0;
    std::vector<std::string> failedFiles;

    for (const auto& file : files) {
        const std::string relative = fs::relative(file, dir).string();
        DYNAMIC_SECTION(relative)
        {
            sfz::Synth synth;
            const bool loaded = synth.loadSfzFile(file);
            const int numRegions = synth.getNumRegions();

            if (loaded) {
                ++loadedCount;
            } else if (numRegions == 0) {
                // File parsed but has no regions (e.g. "20 - nothing.sfz" which is
                // intentionally a comments-only file). This is expected behavior.
                ++emptyCount;
            } else {
                failedFiles.push_back(relative);
            }

            INFO("Loaded: " << loaded << ", Regions: " << numRegions);
            CHECK((loaded || numRegions == 0));
        }
    }

    INFO("Total files: " << files.size() << ", loaded: " << loadedCount
         << ", empty (no regions): " << emptyCount << ", failed: " << failedFiles.size());
    for (const auto& f : failedFiles)
        INFO("  failed: " << f);
}
