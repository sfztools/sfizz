// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// Tests for Synth::saveSfzFile() and Synth::exportSfzString().
//
// Each instrument is loaded, saved in every export mode, and the saved text
// is loaded again. Every region getter of the OSC interface must then answer
// the same on both synths, as well as the polyphony limits, the <control>
// values and the effects. The instruments are the SFZ snippets of the other
// tests and the test files.

#include "RoundTripHelpers.h"
#include "TestHelpers.h"
#include "sfizz/Effects.h"
#include "sfizz/Instrument.h"
#include "sfizz/PolyphonyGroup.h"
#include "sfizz/Region.h"
#include "sfizz/RegionSet.h"
#include "sfizz/Synth.h"
#include "Catch.h"
#include <absl/strings/match.h>
#include <absl/strings/str_cat.h>
#include <fstream>

using namespace sfz;

namespace {

const SfzExportMode allModes[] = {
    SfzExportMode::Flat,
    SfzExportMode::GroupsOnly,
    SfzExportMode::OriginalStructure,
};

const char* modeName(SfzExportMode mode)
{
    switch (mode) {
    case SfzExportMode::Flat:
        return "Flat";
    case SfzExportMode::GroupsOnly:
        return "GroupsOnly";
    case SfzExportMode::OriginalStructure:
        return "OriginalStructure";
    }
    return "";
}

// The non-default polyphony limits of the headers above each region
std::vector<std::string> headerPolyphonies(const Synth& synth)
{
    std::vector<std::string> limits;
    for (int i = 0; i < synth.getNumRegions(); ++i) {
        std::string limit = absl::StrCat("region ", i, ":");
        for (const RegionSet* set = synth.getRegionView(i)->parent; set; set = set->getParent()) {
            if (set->getPolyphonyLimit() != config::maxVoices)
                absl::StrAppend(&limit, " ", set->getLevel(), "=", set->getPolyphonyLimit());
        }
        limits.push_back(limit);
    }

    return limits;
}

std::vector<std::string> synthState(Synth& synth)
{
    std::vector<std::string> state;
    // Polyphony groups are numbered by the group opcode, so there can be gaps
    for (int i = 0; i < 128; ++i) {
        if (const PolyphonyGroup* group = synth.getPolyphonyGroupView(i))
            state.push_back(absl::StrCat("polyphony group ", i, ": ", group->getPolyphonyLimit()));
    }

    for (int cc = 0; cc < config::numCCs; ++cc)
        state.push_back(absl::StrCat("default cc ", cc, ": ", synth.getDefaultHdcc(cc)));

    for (const CCNamePair& label : synth.getCCLabels())
        state.push_back(absl::StrCat("label cc ", label.first, ": ", label.second));

    for (const NoteNamePair& label : synth.getKeyLabels())
        state.push_back(absl::StrCat("label key ", +label.first, ": ", label.second));

    for (int bus = 0; synth.getEffectBusView(bus) != nullptr; ++bus)
        state.push_back(absl::StrCat("effect bus ", bus, ": ", synth.getEffectBusView(bus)->numEffects()));

    return state;
}

// Sample paths are relative to each file, so compare them as full paths
std::vector<std::string> queryRegionsWithFullPaths(Synth& synth, const std::set<int>& ccs, const fs::path& directory, absl::string_view sfz)
{
    std::vector<std::string> replies = queryRegions(synth, ccs);
    for (std::string& reply : replies) {
        const size_t start = reply.find("/sample,s : { ");
        if (start == reply.npos || !absl::EndsWith(reply, " }"))
            continue;

        const size_t valueStart = start + 14;
        const std::string value = reply.substr(valueStart, reply.size() - valueStart - 2);
        const bool embedded = absl::StrContains(sfz, absl::StrCat("name=", value));
        if (value.empty() || value[0] == '*' || embedded)
            continue;

        reply = absl::StrCat(reply.substr(0, valueStart), (directory / value).lexically_normal().generic_string(), " }");
    }

    return replies;
}

void checkExport(absl::string_view sfz, const fs::path& savedPath, SfzExportMode mode)
{
    INFO("Mode: " << modeName(mode));
    INFO("Original:\n" << sfz);

    Synth original;
    original.loadSfzString(testFile("export.sfz"), sfz);
    const std::string saved = original.exportSfzString(savedPath, mode);
    INFO("Saved:\n" << saved);

    Synth reloaded;
    reloaded.loadSfzString(savedPath, saved);
    REQUIRE(reloaded.getNumRegions() == original.getNumRegions());

    const std::set<int> ccs = collectCCs(sfz);
    const std::vector<std::string> expected = queryRegionsWithFullPaths(original, ccs, testFilesDir(), sfz);
    const std::vector<std::string> actual = queryRegionsWithFullPaths(reloaded, ccs, savedPath.parent_path(), sfz);
    REQUIRE(actual.size() == expected.size());
    for (size_t i = 0; i < expected.size(); ++i) {
        if (actual[i] != expected[i])
            REQUIRE(actual[i] == expected[i]);
    }

    if (mode != SfzExportMode::Flat)
        REQUIRE(headerPolyphonies(reloaded) == headerPolyphonies(original));

    REQUIRE(synthState(reloaded) == synthState(original));

    // Saving again gives the same text
    REQUIRE(reloaded.exportSfzString(savedPath, mode) == saved);
}

void checkExport(absl::string_view sfz)
{
    for (SfzExportMode mode : allModes) {
        // Next to the original, and in its parent directory
        checkExport(sfz, testFile("saved.sfz"), mode);
        checkExport(sfz, testDir("saved.sfz"), mode);
    }
}

std::string exportString(absl::string_view sfz, SfzExportMode mode)
{
    Synth synth;
    synth.loadSfzString(testFile("export.sfz"), sfz);
    return synth.exportSfzString(testFile("saved.sfz"), mode);
}

} // namespace

TEST_CASE("[SfzExport] Snippets from the other tests")
{
    const std::vector<std::string> snippets = collectTestSnippets(true);
    REQUIRE(snippets.size() > 300);
    for (const std::string& snippet : snippets)
        checkExport(snippet);
}

TEST_CASE("[SfzExport] Test files")
{
    for (const auto& entry : fs::directory_iterator(testFilesDir())) {
        if (entry.path().extension() != ".sfz")
            continue;

        INFO("File: " << entry.path().filename());
        checkExport(readTextFile(entry.path()));
    }
}

TEST_CASE("[SfzExport] Layout of each mode")
{
    const absl::string_view sfz = R"(
        <control> label_cc20=Brightness set_cc20=64
        <global> volume=-3
        <master> pan=10
        <group> lokey=60 hikey=62 cutoff=500
        <region> sample=*sine pitch_keycenter=61
        <region> sample=*sine pitch_keycenter=62
        <group> lokey=63 hikey=65 cutoff=500
        <region> sample=*saw
    )";

    SECTION("Flat")
    {
        REQUIRE(exportString(sfz, SfzExportMode::Flat) ==
            "<control> set_hdcc20=0.503937 label_cc20=Brightness\n"
            "<region> sample=*sine lokey=60 hikey=62 volume=-3 pan=10 fil1_type=lpf_2p cutoff1=500 pitch_keycenter=61\n"
            "<region> sample=*sine lokey=60 hikey=62 volume=-3 pan=10 fil1_type=lpf_2p cutoff1=500 pitch_keycenter=62\n"
            "<region> sample=*saw lokey=63 hikey=65 volume=-3 pan=10 fil1_type=lpf_2p cutoff1=500\n");
    }

    SECTION("Groups only")
    {
        REQUIRE(exportString(sfz, SfzExportMode::GroupsOnly) ==
            "<control> set_hdcc20=0.503937 label_cc20=Brightness\n"
            "<group> sample=*sine lokey=60 hikey=62 volume=-3 pan=10 fil1_type=lpf_2p cutoff1=500\n"
            "<region> pitch_keycenter=61\n"
            "<region> pitch_keycenter=62\n"
            "<group>\n"
            "<region> sample=*saw lokey=63 hikey=65 volume=-3 pan=10 fil1_type=lpf_2p cutoff1=500\n");
    }

    SECTION("Original structure")
    {
        REQUIRE(exportString(sfz, SfzExportMode::OriginalStructure) ==
            "<control> set_hdcc20=0.503937 label_cc20=Brightness\n"
            "<global>\n"
            "<master> volume=-3 pan=10 fil1_type=lpf_2p cutoff1=500\n"
            "<group> sample=*sine lokey=60 hikey=62\n"
            "<region> pitch_keycenter=61\n"
            "<region> pitch_keycenter=62\n"
            "<group>\n"
            "<region> sample=*saw lokey=63 hikey=65\n");
    }
}

TEST_CASE("[SfzExport] Regions without their sample are written back")
{
    const std::string sfz = "<region> sample=*sine key=60\n"
                            "<region> sample=missing.wav key=61 loop_mode=loop_continuous loop_start=10 loop_end=20\n"
                            "<region> sample=missing.wav key=62 eq1_gain=3\n"
                            "<region> sample=*saw key=63\n";
    Synth synth;
    REQUIRE(synth.loadSfzString("/missing.sfz", exportString(sfz, SfzExportMode::Flat)));
    REQUIRE(synth.getNumRegions() == 4);
    REQUIRE(synth.getRegionView(1)->sampleId.filename() == "missing.wav");
    REQUIRE(synth.getRegionView(1)->loopRange == sfz::UncheckedRange<int64_t>(10, 20));
    REQUIRE(synth.getRegionView(2)->sampleId.filename() == "missing.wav");
    REQUIRE(synth.getRegionView(2)->equalizers.size() == 1);
    REQUIRE(synth.getRegionView(3)->sampleId.filename() == "*saw");
}

TEST_CASE("[SfzExport] Control hints")
{
    const absl::string_view sfz = R"(
        <control> hint_min_samplerate=96000 hint_stealing=first hint_sustain_cancels_release=on
        hint_release_voices_yield=off hint_self_choke=cakewalk
        <region> sample=*sine
    )";

    for (SfzExportMode mode : allModes) {
        REQUIRE(exportString(sfz, mode) ==
            "<control> hint_stealing=first hint_release_voices_yield=off hint_sustain_cancels_release=on hint_self_choke=cakewalk hint_min_samplerate=96000\n"
            "<region> sample=*sine\n");
    }
}

TEST_CASE("[SfzExport] Implicit volume and pan controllers")
{
    const auto graphAndDefaults = [](absl::string_view sfz) {
        INFO(std::string(sfz));
        Synth synth;
        REQUIRE(synth.loadSfzString("/implicit.sfz", sfz));
        return absl::StrCat(synth.getInstrument().modMatrix->toDotGraph(),
            synth.getDefaultHdcc(7), " ", synth.getDefaultHdcc(10));
    };

    for (absl::string_view sfz : {
             R"(<region> sample=*sine)",
             R"(<control> set_cc7=0 <region> sample=*sine)",
             R"(<control> set_cc7=100 set_hdcc10=0.5 <region> sample=*sine)",
             R"(<control> label_cc7=Volume label_cc10=Pan <region> sample=*sine)",
             R"(<region> sample=*sine <region> sample=missing.wav tune_oncc7=1 tune_oncc10=1)",
             R"(<region> sample=*sine amplitude_oncc7=100 pan_oncc10=100)",
             // Same as the implicit connections, but in the file
             R"(<region> sample=*sine amplitude_oncc7=100 amplitude_curvecc7=4 amplitude_smoothcc7=10
                pan_oncc10=100 pan_curvecc10=1 pan_smoothcc10=10)",
         }) {
        for (SfzExportMode mode : allModes)
            REQUIRE(graphAndDefaults(exportString(sfz, mode)) == graphAndDefaults(sfz));
    }

    REQUIRE(exportString("<region> sample=*sine", SfzExportMode::Flat) == "<region> sample=*sine\n");
}

TEST_CASE("[SfzExport] Polyphony limits")
{
    const std::vector<absl::string_view> instruments {
        R"(<group> polyphony=2 <region> sample=*sine <region> sample=*saw)",
        R"(<master> polyphony=3 <group> <region> sample=*sine <region> sample=*saw)",
        R"(<master> polyphony=3 <group> group=2 <region> sample=*sine <region> sample=*saw)",
        R"(<master> polyphony=3 <group> polyphony=5 <region> sample=*sine <region> sample=*saw polyphony=1)",
        R"(<global> polyphony=4 <group> group=1 polyphony=2 <region> sample=*sine <region> sample=*saw)",
        R"(<group> group=1 <region> sample=*sine polyphony=2 <region> sample=*saw polyphony=2)",
        R"(<group> polyphony=2 <region> sample=*sine <region> sample=*saw polyphony=64)",
    };

    for (absl::string_view sfz : instruments)
        checkExport(sfz);
}

TEST_CASE("[SfzExport] Opcodes read in order")
{
    // Moving off_mode up to the group would read it before off_time, which
    // sets the off mode to time
    checkExport(R"(
        <group> off_mode=normal
        <region> sample=*sine off_time=0.5 off_mode=normal
        <region> sample=*saw off_mode=normal
    )");
}

TEST_CASE("[SfzExport] Sample paths are relative to the saved file")
{
    const absl::string_view sfz = R"(
        <control> default_path=../TestFiles/
        <region> sample=kick.wav
        <region> sample=*sine
    )";

    Synth synth;
    synth.loadSfzString(testFile("export.sfz"), sfz);
    REQUIRE(synth.getNumRegions() == 2);
    REQUIRE(absl::StrContains(synth.exportSfzString(testFile("saved.sfz"), SfzExportMode::Flat), "sample=kick.wav\n"));
    REQUIRE(absl::StrContains(synth.exportSfzString(testDir("saved.sfz"), SfzExportMode::Flat), "sample=TestFiles/kick.wav\n"));
    REQUIRE(absl::StrContains(synth.exportSfzString(testDir("saved.sfz"), SfzExportMode::Flat), "sample=*sine\n"));
}

TEST_CASE("[SfzExport] Save to a file")
{
    const fs::path path = fs::temp_directory_path() / "sfizz_export_test.sfz";
    Synth original;
    original.loadSfzFile(testFile("kick.sfz"));
    REQUIRE(original.getNumRegions() > 0);
    REQUIRE(original.saveSfzFile(path));

    Synth reloaded;
    REQUIRE(reloaded.loadSfzFile(path));
    REQUIRE(reloaded.getNumRegions() == original.getNumRegions());
    REQUIRE(queryRegionsWithFullPaths(reloaded, {}, path.parent_path(), "") == queryRegionsWithFullPaths(original, {}, testFilesDir(), ""));
    fs::remove(path);

    REQUIRE_FALSE(original.saveSfzFile(testDir("no_such_directory/saved.sfz")));
}

TEST_CASE("[SfzExport] Save through a symbolic link")
{
    // The saved file is reached through a linked directory, as the temporary
    // directory of macOS is, so a relative sample path must go through the
    // directory the link points to
    const fs::path base = fs::temp_directory_path() / "sfizz_export_link_test";
    std::error_code ec;
    fs::remove_all(base, ec);
    fs::create_directories(base / "real" / "deep");
    fs::create_directory_symlink(base / "real" / "deep", base / "link", ec);
    if (ec) {
        fs::remove_all(base, ec);
        SKIP("Symbolic links are not available");
    }

    const fs::path path = base / "link" / "saved.sfz";
    Synth original;
    original.loadSfzFile(testFile("kick.sfz"));
    REQUIRE(original.saveSfzFile(path));

    Synth reloaded;
    REQUIRE(reloaded.loadSfzFile(path));
    REQUIRE(reloaded.getNumRegions() == original.getNumRegions());
    fs::remove_all(base, ec);
}
