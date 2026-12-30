// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// Round-trip tests for Region::generateOpcodes() and Curve::generateOpcodes().
//
// Each instrument is loaded, its regions and curves are written back as flat
// SFZ text, and that text is loaded again. Every region getter of the OSC
// interface must then answer the same on both synths.
//
// NOTE: The list of getters is currently read from SynthMessaging.cpp source
// at test time via regex, and test snippets are extracted from other .cpp
// files via regex. This is fragile: reformatting source code or test files
// can silently change what these tests cover. A more robust approach would
// be to expose the getter list from the Synth API and maintain explicit
// test fixture files. See the project issue tracker for details.

#include "RoundTripHelpers.h"
#include "TestHelpers.h"
#include "sfizz/Synth.h"
#include "sfizz/Instrument.h"
#include "sfizz/Region.h"
#include "sfizz/Curve.h"
#include "sfizz/Resources.h"
#include "Catch.h"
#include <absl/strings/str_cat.h>

using namespace sfz;

namespace {

std::string writeFlatSfz(const Synth& synth)
{
    std::string text;

    // The regions depend on whether the file mentions these, even in <control>
    const Instrument& instrument = synth.getInstrument();
    for (int cc : Instrument::implicitCCs) {
        if (instrument.ccMentionedInFile.test(cc))
            absl::StrAppend(&text, "<control> set_hdcc", cc, "=", instrument.defaultCCValues[cc], "\n");
    }

    const CurveSet& curves = instrument.curves;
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
    REQUIRE(!regionGetterTemplates().empty());
    const std::vector<std::string> paths = expandTemplate("/region&/filter&/cutoff_cc&", 3, { 1, 2 });
    REQUIRE(paths.size() == 8);
    REQUIRE(paths.front() == "/region3/filter0/cutoff_cc1");
    REQUIRE(expandTemplate("/region&/ampeg_vel&attack", 0, {}).front() == "/region0/ampeg_vel2attack");
}

TEST_CASE("[RegionWrite] Explicit curve zero is preserved")
{
    Synth synth;
    synth.loadSfzString(testFile("explicitCurveZero.sfz"), R"(
        <region> sample=*sine delay_oncc1=1 delay_curvecc1=0 offset_oncc1=1 offset_curvecc1=0
    )");

    const std::string flat = writeFlatSfz(synth);
    CHECK(flat.find("delay_curvecc1=0") != std::string::npos);
    CHECK(flat.find("offset_curvecc1=0") != std::string::npos);
}

// Embedded <sample> headers are not part of a region, so they are left to the
// file writer and its tests
TEST_CASE("[RegionWrite] Snippets from the other tests")
{
    const std::vector<std::string> snippets = collectTestSnippets(false);
    REQUIRE(!snippets.empty());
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
