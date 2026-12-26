// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "RoundTripHelpers.h"
#include "TestHelpers.h"
#include <absl/strings/match.h>
#include <absl/strings/numbers.h>
#include <absl/strings/str_cat.h>
#include <absl/strings/str_replace.h>
#include <absl/strings/str_split.h>
#include <fstream>
#include <regex>
#include <sstream>

// NOTE: This file reads source code (SynthMessaging.cpp) and other test files
// at test time via regex to discover getter templates and SFZ snippets.
// This approach is fragile:
// - Reformatting SynthMessaging.cpp can break the getter regex
// - Adding raw strings to any test .cpp file changes collectTestSnippets() results
// - The regex-based CC collection can match non-CC numbers
//
// A more robust approach would expose the getter list from the Synth API
// and maintain explicit test fixture files. The collectCCs() function has
// been fixed to only match actual CC references (_ccN, onccN, ccN=).

using namespace sfz;

std::string readTextFile(const fs::path& path)
{
    std::ifstream stream(path, std::ios::binary);
    std::ostringstream text;
    text << stream.rdbuf();
    return text.str();
}

const std::vector<std::string>& regionGetterTemplates()
{
    static const std::vector<std::string> templates = [] {
        const fs::path source = testDir() / ".." / "src" / "sfizz" / "SynthMessaging.cpp";
        const std::string text = readTextFile(source);
        std::vector<std::string> result;
        const std::regex getter(R"re(MATCH\("(/region&/[^"]*)", ""\))re");
        for (std::sregex_iterator it(text.begin(), text.end(), getter), end; it != end; ++it) {
            const std::string path = (*it)[1];
            // Skip the getters that create elements, and the region id
            if (absl::StrContains(path, "/add_") || path == "/region&/id")
                continue;

            result.push_back(path);
        }
        return result;
    }();

    return templates;
}

std::vector<std::string> expandTemplate(const std::string& pathTemplate, int region, const std::set<int>& ccs)
{
    std::vector<std::string> paths { "" };
    const std::vector<std::string> segments = absl::StrSplit(pathTemplate.substr(1), '/');

    for (const std::string& segment : segments) {
        std::vector<int> indices;
        if (absl::EndsWith(segment, "&")) {
            if (segment == "region&")
                indices = { region };
            else if (absl::EndsWith(segment, "cc&") || absl::EndsWith(segment, "range&"))
                indices.assign(ccs.begin(), ccs.end());
            else
                indices = { 0, 1, 2, 3 }; // filter, eq, lfo, eg, point, effect, wave
        }

        std::vector<std::string> expanded;
        for (const std::string& path : paths) {
            if (indices.empty()) {
                // Inner ampersands, as in ampeg_vel&attack or vel&freq
                expanded.push_back(absl::StrCat(path, "/", absl::StrReplaceAll(segment, { { "&", "2" } })));
            } else {
                const std::string stem = segment.substr(0, segment.size() - 1);
                for (int index : indices)
                    expanded.push_back(absl::StrCat(path, "/", absl::StrReplaceAll(stem, { { "&", "2" } }), index));
            }
        }
        paths = std::move(expanded);
    }

    return paths;
}

std::vector<std::string> queryRegions(Synth& synth, const std::set<int>& ccs)
{
    std::vector<std::string> messages;
    sfz::Client client(&messages);
    client.setReceiveCallback(&simpleMessageReceiver);

    for (int region = 0; region < synth.getNumRegions(); ++region) {
        for (const std::string& pathTemplate : regionGetterTemplates()) {
            for (const std::string& path : expandTemplate(pathTemplate, region, ccs))
                synth.dispatchMessage(client, 0, path.c_str(), "", nullptr);
        }
    }

    return messages;
}

// All CC numbers referenced in the text (e.g. _cc20, oncc42, cc7=), plus a few usual ones.
// Only matches actual CC references, not arbitrary numbers like cutoff=1200.
std::set<int> collectCCs(absl::string_view sfz)
{
    std::set<int> ccs { 0, 1, 7, 10, 11, 64, 127, 128, 129, 130, 131, 133, 135, 137, 140 };
    const std::string text(sfz);
    // Match CC references: _ccN, onccN, ccN= (but not bare numbers)
    const std::regex ccRef(R"re((?:_cc|oncc|cc)(\d+))re");
    for (std::sregex_iterator it(text.begin(), text.end(), ccRef), end; it != end; ++it) {
        int value;
        if (absl::SimpleAtoi((*it)[1].str(), &value) && value < config::numCCs)
            ccs.insert(value);
    }
    return ccs;
}

bool hasEmbeddedSample(absl::string_view sfz)
{
    return absl::StrContains(sfz, "<sample>");
}

std::vector<std::string> collectTestSnippets(bool withEmbeddedSamples)
{
    std::vector<std::string> snippets;
    const std::regex rawString(R"re(R"\(([\s\S]*?)\)")re");

    for (const fs::path& directory : { testDir(), testDir("api") }) {
        for (const auto& entry : fs::directory_iterator(directory)) {
            if (entry.path().extension() != ".cpp")
                continue;

            const std::string text = readTextFile(entry.path());
            for (std::sregex_iterator it(text.begin(), text.end(), rawString), end; it != end; ++it) {
                std::string snippet = (*it)[1];
                if (absl::StrContains(snippet, "<region>") && (withEmbeddedSamples || !hasEmbeddedSample(snippet)))
                    snippets.push_back(std::move(snippet));
            }
        }
    }

    return snippets;
}
