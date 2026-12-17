// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// Round-trip tests for Region::generateOpcodes() and Curve::generateOpcodes().
//
// Each instrument is loaded, its regions and curves are written back as flat
// SFZ text, and that text is loaded again. Every region getter of the OSC
// interface must then answer the same on both synths. The list of getters is
// read from SynthMessaging.cpp, so new opcodes are covered as soon as they
// get a getter. The instruments are the SFZ snippets of the other tests.

#include "TestHelpers.h"
#include "sfizz/Synth.h"
#include "sfizz/Region.h"
#include "sfizz/Curve.h"
#include "sfizz/Resources.h"
#include "Catch.h"
#include <absl/strings/match.h>
#include <absl/strings/numbers.h>
#include <absl/strings/str_cat.h>
#include <absl/strings/str_join.h>
#include <absl/strings/str_replace.h>
#include <absl/strings/str_split.h>
#include <fstream>
#include <regex>
#include <set>
#include <sstream>

using namespace sfz;

namespace {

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

std::string writeFlatSfz(const Synth& synth)
{
    std::string text;

    const CurveSet& curves = synth.getResources().getCurves();
    for (unsigned i = Curve::NumPredefinedCurves; i < curves.getNumCurves(); ++i) {
        if (const Curve* curve = curves.getRawCurve(i)) {
            std::vector<Opcode> opcodes;
            curve->generateOpcodes(opcodes);
            absl::StrAppend(&text, "<curve> curve_index=", i);
            for (const Opcode& opcode : opcodes)
                absl::StrAppend(&text, " ", opcode.toString());
            absl::StrAppend(&text, "\n");
        }
    }

    for (int i = 0; i < synth.getNumRegions(); ++i) {
        std::vector<Opcode> opcodes;
        synth.getRegionView(i)->generateOpcodes(opcodes);
        absl::StrAppend(&text, "<region>");
        for (const Opcode& opcode : opcodes)
            absl::StrAppend(&text, "\n", opcode.toString());
        absl::StrAppend(&text, "\n\n");
    }

    return text;
}

// All CC numbers that appear in the text, plus a few usual ones
std::set<int> collectCCs(absl::string_view sfz)
{
    std::set<int> ccs { 0, 1, 7, 10, 11, 64, 127, 128, 129, 130, 131, 133, 135, 137, 140 };
    const std::string text(sfz);
    const std::regex number(R"re(\d+)re");
    for (std::sregex_iterator it(text.begin(), text.end(), number), end; it != end; ++it) {
        int value;
        if (absl::SimpleAtoi(it->str(), &value) && value < config::numCCs)
            ccs.insert(value);
    }
    return ccs;
}

// Embedded <sample> headers are not part of a region, so they are left to the
// file writer and its tests
bool hasEmbeddedSample(absl::string_view sfz)
{
    return absl::StrContains(sfz, "<sample>");
}

std::vector<std::string> collectTestSnippets()
{
    std::vector<std::string> snippets;
    const std::regex rawString(R"re(R"\(([\s\S]*?)\)")re");

    for (const auto& entry : fs::directory_iterator(testDir())) {
        if (entry.path().extension() != ".cpp" || entry.path().filename() == "RegionWriteT.cpp")
            continue;

        const std::string text = readTextFile(entry.path());
        for (std::sregex_iterator it(text.begin(), text.end(), rawString), end; it != end; ++it) {
            std::string snippet = (*it)[1];
            if (absl::StrContains(snippet, "<region>") && !hasEmbeddedSample(snippet))
                snippets.push_back(std::move(snippet));
        }
    }

    return snippets;
}

void checkRoundTrip(absl::string_view sfz)
{
    INFO("Original:\n" << sfz);
    const fs::path path = testFile("roundtrip.sfz");

    Synth original;
    original.loadSfzString(path, sfz);
    const std::string flat = writeFlatSfz(original);
    INFO("Written:\n" << flat);

    Synth reloaded;
    reloaded.loadSfzString(path, flat);
    REQUIRE(reloaded.getNumRegions() == original.getNumRegions());

    const std::set<int> ccs = collectCCs(sfz);
    const std::vector<std::string> expected = queryRegions(original, ccs);
    const std::vector<std::string> actual = queryRegions(reloaded, ccs);
    REQUIRE(actual.size() == expected.size());
    for (size_t i = 0; i < expected.size(); ++i) {
        if (actual[i] != expected[i])
            REQUIRE(actual[i] == expected[i]);
    }

    // Writing again gives the same text
    REQUIRE(writeFlatSfz(reloaded) == flat);
}

} // namespace

TEST_CASE("[RegionWrite] The getter list is found")
{
    REQUIRE(regionGetterTemplates().size() > 200);
    const std::vector<std::string> paths = expandTemplate("/region&/filter&/cutoff_cc&", 3, { 1, 2 });
    REQUIRE(paths.size() == 8);
    REQUIRE(paths.front() == "/region3/filter0/cutoff_cc1");
    REQUIRE(expandTemplate("/region&/ampeg_vel&attack", 0, {}).front() == "/region0/ampeg_vel2attack");
}

TEST_CASE("[RegionWrite] Snippets from the other tests")
{
    const std::vector<std::string> snippets = collectTestSnippets();
    REQUIRE(snippets.size() > 300);
    for (const std::string& snippet : snippets)
        checkRoundTrip(snippet);
}

TEST_CASE("[RegionWrite] Test files")
{
    for (const auto& entry : fs::directory_iterator(testDir() / "TestFiles")) {
        if (entry.path().extension() != ".sfz")
            continue;

        const std::string text = readTextFile(entry.path());
        if (hasEmbeddedSample(text))
            continue;

        INFO("File: " << entry.path().filename());
        checkRoundTrip(text);
    }
}
