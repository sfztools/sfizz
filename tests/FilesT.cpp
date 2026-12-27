// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "TestHelpers.h"
#include "sfizz.h"
#include "sfizz/Synth.h"
#include "sfizz/Voice.h"
#include "sfizz/SfzHelpers.h"
#include "sfizz/FilePool.h"
#include "sfizz/Wavetables.h"
#include "sfizz/parser/Parser.h"
#include "sfizz/modulations/ModId.h"
#include "sfizz/modulations/ModKey.h"
#include "sfizz/utility/bit_array/BitArray.h"
#include "sfizz/utility/U8Strings.h"
#include "Catch.h"
#include "sfizz/Filesystem.h"
#include <absl/strings/str_cat.h>
#include <algorithm>
#include <chrono>
#include <limits>
#include <thread>
#include <catch2/generators/catch_generators.hpp>
#if defined(__APPLE__)
#include <unistd.h> // pathconf
#endif
using namespace Catch::literals;
using namespace sfz::literals;
using namespace sfz;

TEST_CASE("[Files] Single region (regions_one.sfz)")
{
    Synth synth;
    synth.loadSfzFile(testFile("Regions/regions_one.sfz"));
    REQUIRE(synth.getNumRegions() == 1);
    REQUIRE(synth.getRegionView(0)->sampleId.filename() == "dummy.wav");
}


TEST_CASE("[Files] Multiple regions (regions_many.sfz)")
{
    Synth synth;
    synth.loadSfzFile(testFile("Regions/regions_many.sfz"));
    REQUIRE(synth.getNumRegions() == 3);
    REQUIRE(synth.getRegionView(0)->sampleId.filename() == "dummy.wav");
    REQUIRE(synth.getRegionView(1)->sampleId.filename() == "dummy.1.wav");
    REQUIRE(synth.getRegionView(2)->sampleId.filename() == "dummy.2.wav");
}

TEST_CASE("[Files] Basic opcodes (regions_opcodes.sfz)")
{
    Synth synth;
    synth.loadSfzFile(testFile("Regions/regions_opcodes.sfz"));
    REQUIRE(synth.getNumRegions() == 1);
    REQUIRE(synth.getRegionView(0)->keyRange == Range<uint8_t>(2, 14));
}

TEST_CASE("[Files] Underscore opcodes (underscore_opcodes.sfz)")
{
    Synth synth;
    synth.loadSfzFile(testFile("Regions/underscore_opcodes.sfz"));
    REQUIRE(synth.getNumRegions() == 1);
    REQUIRE(synth.getRegionView(0)->loopMode == LoopMode::loop_sustain);
}

TEST_CASE("[Files] (regions_bad.sfz)")
{
    Synth synth;
    synth.loadSfzFile(testFile("Regions/regions_bad.sfz"));
    REQUIRE(synth.getNumRegions() == 4);
    std::vector<std::string> enabledSamples;
    for (int i = 0; i < synth.getNumRegions(); ++i) {
        const Region* region = synth.getRegionView(i);
        if (!region->disabled())
            enabledSamples.push_back(region->sampleId.filename());
    }
    REQUIRE(enabledSamples == std::vector<std::string> { "dummy.wav", "dummy.wav" });
}

TEST_CASE("[Files] Local include")
{
    Synth synth;
    synth.loadSfzFile(testFile("Includes/root_local.sfz"));
    REQUIRE(synth.getNumRegions() == 1);
    REQUIRE(synth.getRegionView(0)->sampleId.filename() == "dummy.wav");
}

TEST_CASE("[Files] Multiple includes")
{
    Synth synth;
    synth.loadSfzFile(testFile("Includes/multiple_includes.sfz"));
    REQUIRE(synth.getNumRegions() == 2);
    REQUIRE(synth.getRegionView(0)->sampleId.filename() == "dummy.wav");
    REQUIRE(synth.getRegionView(1)->sampleId.filename() == "dummy2.wav");
}

TEST_CASE("[Files] Multiple includes with comments")
{
    Synth synth;
    synth.loadSfzFile(testFile("Includes/multiple_includes_with_comments.sfz"));
    REQUIRE(synth.getNumRegions() == 2);
    REQUIRE(synth.getRegionView(0)->sampleId.filename() == "dummy.wav");
    REQUIRE(synth.getRegionView(1)->sampleId.filename() == "dummy2.wav");
}

TEST_CASE("[Files] Subdir include")
{
    Synth synth;
    synth.loadSfzFile(testFile("Includes/root_subdir.sfz"));
    REQUIRE(synth.getNumRegions() == 1);
    REQUIRE(synth.getRegionView(0)->sampleId.filename() == "dummy_subdir.wav");
}

TEST_CASE("[Files] Subdir include Win")
{
    Synth synth;
    synth.loadSfzFile(testFile("Includes/root_subdir_win.sfz"));
    REQUIRE(synth.getNumRegions() == 1);
    REQUIRE(synth.getRegionView(0)->sampleId.filename() == "dummy_subdir.wav");
}

TEST_CASE("[Files] Recursive include (with include guard)")
{
    Synth synth;
    Parser& parser = synth.getParser();
    parser.setRecursiveIncludeGuardEnabled(true);
    synth.loadSfzFile(testFile("Includes/root_recursive.sfz"));
    REQUIRE(synth.getNumRegions() == 2);
    REQUIRE(synth.getRegionView(0)->sampleId.filename() == "dummy_recursive2.wav");
    REQUIRE(synth.getRegionView(1)->sampleId.filename() == "dummy_recursive1.wav");
}

TEST_CASE("[Files] Include loops (with include guard)")
{
    Synth synth;
    Parser& parser = synth.getParser();
    parser.setRecursiveIncludeGuardEnabled(true);
    synth.loadSfzFile(testFile("Includes/root_loop.sfz"));
    REQUIRE(synth.getNumRegions() == 2);
    REQUIRE(synth.getRegionView(0)->sampleId.filename() == "dummy_loop2.wav");
    REQUIRE(synth.getRegionView(1)->sampleId.filename() == "dummy_loop1.wav");
}

TEST_CASE("[Files] Define test")
{
    Synth synth;
    synth.loadSfzFile(testFile("defines.sfz"));
    REQUIRE(synth.getNumRegions() == 4);
    REQUIRE(synth.getRegionView(0)->keyRange == Range<uint8_t>(36, 36));
    REQUIRE(synth.getRegionView(1)->keyRange == Range<uint8_t>(38, 38));
    REQUIRE(synth.getRegionView(2)->keyRange == Range<uint8_t>(42, 42));
    REQUIRE(synth.getRegionView(3)->volume == -12.0f);
}

TEST_CASE("[Files] Group from AVL")
{
    Synth synth;
    synth.loadSfzFile(testFile("groups_avl.sfz"));
    REQUIRE(synth.getNumRegions() == 5);
    for (int i = 0; i < synth.getNumRegions(); ++i) {
        REQUIRE(synth.getRegionView(i)->volume == 6.0f);
        REQUIRE(synth.getRegionView(i)->keyRange == Range<uint8_t>(36, 36));
    }

    almostEqualRanges(synth.getRegionView(0)->velocityRange, { 1_norm, std::nextafter(27_norm, 0.0f) });
    almostEqualRanges(synth.getRegionView(1)->velocityRange, { 27_norm, std::nextafter(53_norm, 0.0f) });
    almostEqualRanges(synth.getRegionView(2)->velocityRange, { 53_norm, std::nextafter(78_norm, 0.0f) });
    almostEqualRanges(synth.getRegionView(3)->velocityRange, { 78_norm, std::nextafter(103_norm, 0.0f) });
    almostEqualRanges(synth.getRegionView(4)->velocityRange, { 103_norm, 127_norm });
}

TEST_CASE("[Files] Full hierarchy")
{
    Synth synth;
    synth.loadSfzFile(testFile("basic_hierarchy.sfz"));
    REQUIRE(synth.getNumRegions() == 8);
    for (int i = 0; i < synth.getNumRegions(); ++i) {
        REQUIRE(synth.getRegionView(i)->width == 0.4_a);
    }
    REQUIRE(synth.getRegionView(0)->pan == 0.3_a);
    REQUIRE(synth.getRegionView(0)->delay == 67);
    REQUIRE(synth.getRegionView(0)->keyRange == Range<uint8_t>(60, 60));

    REQUIRE(synth.getRegionView(1)->pan == 0.3_a);
    REQUIRE(synth.getRegionView(1)->delay == 67);
    REQUIRE(synth.getRegionView(1)->keyRange == Range<uint8_t>(61, 61));

    REQUIRE(synth.getRegionView(2)->pan == 0.3_a);
    REQUIRE(synth.getRegionView(2)->delay == 56);
    REQUIRE(synth.getRegionView(2)->keyRange == Range<uint8_t>(50, 50));

    REQUIRE(synth.getRegionView(3)->pan == 0.3_a);
    REQUIRE(synth.getRegionView(3)->delay == 56);
    REQUIRE(synth.getRegionView(3)->keyRange == Range<uint8_t>(51, 51));

    REQUIRE(synth.getRegionView(4)->pan == -0.1_a);
    REQUIRE(synth.getRegionView(4)->delay == 47);
    REQUIRE(synth.getRegionView(4)->keyRange == Range<uint8_t>(40, 40));

    REQUIRE(synth.getRegionView(5)->pan == -0.1_a);
    REQUIRE(synth.getRegionView(5)->delay == 47);
    REQUIRE(synth.getRegionView(5)->keyRange == Range<uint8_t>(41, 41));

    REQUIRE(synth.getRegionView(6)->pan == -0.1_a);
    REQUIRE(synth.getRegionView(6)->delay == 36);
    REQUIRE(synth.getRegionView(6)->keyRange == Range<uint8_t>(30, 30));

    REQUIRE(synth.getRegionView(7)->pan == -0.1_a);
    REQUIRE(synth.getRegionView(7)->delay == 36);
    REQUIRE(synth.getRegionView(7)->keyRange == Range<uint8_t>(31, 31));
}

TEST_CASE("[Files] Reloading files")
{
    Synth synth;
    synth.loadSfzFile(testFile("basic_hierarchy.sfz"));
    REQUIRE(synth.getNumRegions() == 8);
    synth.loadSfzFile(testFile("basic_hierarchy.sfz"));
    REQUIRE(synth.getNumRegions() == 8);
}

TEST_CASE("[Files] Full hierarchy with antislashes")
{
    {
        Synth synth;
        synth.loadSfzFile(testFile("basic_hierarchy.sfz"));
        REQUIRE(synth.getNumRegions() == 8);
        REQUIRE(synth.getRegionView(0)->sampleId.filename() == "Regions/dummy.wav");
        REQUIRE(synth.getRegionView(1)->sampleId.filename() == "Regions/dummy.1.wav");
        REQUIRE(synth.getRegionView(2)->sampleId.filename() == "Regions/dummy.wav");
        REQUIRE(synth.getRegionView(3)->sampleId.filename() == "Regions/dummy.1.wav");
        REQUIRE(synth.getRegionView(4)->sampleId.filename() == "Regions/dummy.wav");
        REQUIRE(synth.getRegionView(5)->sampleId.filename() == "Regions/dummy.1.wav");
        REQUIRE(synth.getRegionView(6)->sampleId.filename() == "Regions/dummy.wav");
        REQUIRE(synth.getRegionView(7)->sampleId.filename() == "Regions/dummy.1.wav");
    }

    {
        Synth synth;
        synth.loadSfzFile(testFile("basic_hierarchy_antislash.sfz"));
        REQUIRE(synth.getNumRegions() == 8);
        REQUIRE(synth.getRegionView(0)->sampleId.filename() == "Regions/dummy.wav");
        REQUIRE(synth.getRegionView(1)->sampleId.filename() == "Regions/dummy.1.wav");
        REQUIRE(synth.getRegionView(2)->sampleId.filename() == "Regions/dummy.wav");
        REQUIRE(synth.getRegionView(3)->sampleId.filename() == "Regions/dummy.1.wav");
        REQUIRE(synth.getRegionView(4)->sampleId.filename() == "Regions/dummy.wav");
        REQUIRE(synth.getRegionView(5)->sampleId.filename() == "Regions/dummy.1.wav");
        REQUIRE(synth.getRegionView(6)->sampleId.filename() == "Regions/dummy.wav");
        REQUIRE(synth.getRegionView(7)->sampleId.filename() == "Regions/dummy.1.wav");
    }
}

TEST_CASE("[Files] Pizz basic")
{
    Synth synth;
    synth.loadSfzFile(testFile("SpecificBugs/MeatBassPizz/Programs/pizz.sfz"));
    REQUIRE(synth.getNumRegions() == 4);
    for (int i = 0; i < synth.getNumRegions(); ++i) {
        REQUIRE(synth.getRegionView(i)->keyRange == Range<uint8_t>(12, 22));
        almostEqualRanges(synth.getRegionView(i)->velocityRange, { 97_norm, 127_norm });
        REQUIRE(synth.getRegionView(i)->pitchKeycenter == 21);
        almostEqualRanges(synth.getRegionView(i)->ccConditions.getWithDefault(107),
            { 0_norm, std::nextafter(14_norm, 0.0f) }); // Fill in the gap from 13_norm to "almost 14_norm"
    }
    almostEqualRanges(synth.getRegionView(0)->randRange, { 0, 0.25 });
    almostEqualRanges(synth.getRegionView(1)->randRange, { 0.25, 0.5 });
    almostEqualRanges(synth.getRegionView(2)->randRange, { 0.5, 0.75 });
    almostEqualRanges(synth.getRegionView(3)->randRange, { 0.75, 1.0 });
    REQUIRE(synth.getRegionView(0)->sampleId.filename() == R"(../Samples/pizz/a0_vl4_rr1.wav)");
    REQUIRE(synth.getRegionView(1)->sampleId.filename() == R"(../Samples/pizz/a0_vl4_rr2.wav)");
    REQUIRE(synth.getRegionView(2)->sampleId.filename() == R"(../Samples/pizz/a0_vl4_rr3.wav)");
    REQUIRE(synth.getRegionView(3)->sampleId.filename() == R"(../Samples/pizz/a0_vl4_rr4.wav)");
}

TEST_CASE("[Files] Channels (channels.sfz)")
{
    Synth synth;
    synth.loadSfzFile(testFile("channels.sfz"));
    REQUIRE(synth.getNumRegions() == 2);
    REQUIRE(synth.getRegionView(0)->sampleId.filename() == "mono_sample.wav");
    REQUIRE(!synth.getRegionView(0)->isStereo());
    REQUIRE(synth.getRegionView(1)->sampleId.filename() == "stereo_sample.wav");
    REQUIRE(synth.getRegionView(1)->isStereo());
}

TEST_CASE("[Files] Generators and wavetables")
{
    Synth synth;
    synth.loadSfzFile(testFile("wavetables.sfz"));
    REQUIRE(synth.getNumRegions() == 12);

    int regionNumber = 0;
    const Region* region = nullptr;

    // generator only
    region = synth.getRegionView(regionNumber++);
    REQUIRE(region->sampleId.filename() == "*sine");
    REQUIRE(!region->isStereo());
    REQUIRE(region->isGenerator());
    REQUIRE(region->isOscillator());
    REQUIRE(region->oscillatorEnabled == OscillatorEnabled::Auto);

    // generator with multi
    region = synth.getRegionView(regionNumber++);
    REQUIRE(region->sampleId.filename() == "*sine");
    REQUIRE(region->isStereo());
    REQUIRE(region->isGenerator());
    REQUIRE(region->isOscillator());
    REQUIRE(region->oscillatorEnabled == OscillatorEnabled::Auto);

    // explicit wavetable
    region = synth.getRegionView(regionNumber++);
    REQUIRE(region->sampleId.filename() == "ramp_wave.wav");
    REQUIRE(!region->isStereo());
    REQUIRE(!region->isGenerator());
    REQUIRE(region->isOscillator());
    REQUIRE(region->oscillatorEnabled == OscillatorEnabled::On);

    // explicit wavetable with multi
    region = synth.getRegionView(regionNumber++);
    REQUIRE(region->sampleId.filename() == "ramp_wave.wav");
    REQUIRE(region->isStereo());
    REQUIRE(!region->isGenerator());
    REQUIRE(region->isOscillator());
    REQUIRE(region->oscillatorEnabled == OscillatorEnabled::On);

    // explicit disabled wavetable
    region = synth.getRegionView(regionNumber++);
    REQUIRE(region->sampleId.filename() == "ramp_wave.wav");
    REQUIRE(!region->isStereo());
    REQUIRE(!region->isGenerator());
    REQUIRE(!region->isOscillator());
    REQUIRE(region->oscillatorEnabled == OscillatorEnabled::Off);

    // explicit disabled wavetable with multi
    region = synth.getRegionView(regionNumber++);
    REQUIRE(region->sampleId.filename() == "ramp_wave.wav");
    REQUIRE(!region->isStereo());
    REQUIRE(!region->isGenerator());
    REQUIRE(!region->isOscillator());
    REQUIRE(region->oscillatorEnabled == OscillatorEnabled::Off);

    // implicit wavetable (sound file < 3000 frames and wavetable tags)
    region = synth.getRegionView(regionNumber++);
    REQUIRE(region->sampleId.filename() == "wavetables/surge.wav");
    REQUIRE(!region->isGenerator());
    REQUIRE(region->isOscillator());
    REQUIRE(region->oscillatorEnabled == OscillatorEnabled::Auto);

    // Parse oscillator=auto and same as above
    region = synth.getRegionView(regionNumber++);
    REQUIRE(region->sampleId.filename() == "wavetables/surge.wav");
    REQUIRE(!region->isGenerator());
    REQUIRE(region->isOscillator());
    REQUIRE(region->oscillatorEnabled == OscillatorEnabled::Auto);

    // implicit non wavetable (sound file < 3000 frames but no wavetable tags)
    region = synth.getRegionView(regionNumber++);
    REQUIRE(region->sampleId.filename() == "short_non_wavetable.wav");
    REQUIRE(!region->isGenerator());
    REQUIRE(!region->isOscillator());
    REQUIRE(region->oscillatorEnabled == OscillatorEnabled::Auto);

    // implicit non-wavetable (sound file >= 3000 frames)
    region = synth.getRegionView(regionNumber++);
    REQUIRE(region->sampleId.filename() == "snare.wav");
    REQUIRE(!region->isStereo());
    REQUIRE(!region->isGenerator());
    REQUIRE(!region->isOscillator());
    REQUIRE(region->oscillatorEnabled == OscillatorEnabled::Auto);

    // generator with multi=1 (single)
    region = synth.getRegionView(regionNumber++);
    REQUIRE(region->sampleId.filename() == "*sine");
    REQUIRE(!region->isStereo());
    REQUIRE(region->isGenerator());
    REQUIRE(region->isOscillator());
    REQUIRE(region->oscillatorEnabled == OscillatorEnabled::Auto);

    // generator with multi=2 (ring modulation)
    region = synth.getRegionView(regionNumber++);
    REQUIRE(region->sampleId.filename() == "*sine");
    REQUIRE(!region->isStereo());
    REQUIRE(region->isGenerator());
    REQUIRE(region->isOscillator());
    REQUIRE(region->oscillatorEnabled == OscillatorEnabled::Auto);
}

TEST_CASE("[Files] Embedded wavetables")
{
    Synth synth;
    synth.loadSfzFile(testFile("wavetables_embedded.sfz"));
    REQUIRE(synth.getNumRegions() == 7);

    int regionNumber = 0;
    const Region* region = nullptr;

    // explicit wavetable
    region = synth.getRegionView(regionNumber++);
    REQUIRE(region->sampleId.filename() == "ramp_wave.wav");
    REQUIRE(!region->isStereo());
    REQUIRE(!region->isGenerator());
    REQUIRE(region->isOscillator());
    REQUIRE(region->oscillatorEnabled == OscillatorEnabled::On);

    // explicit wavetable with multi
    region = synth.getRegionView(regionNumber++);
    REQUIRE(region->sampleId.filename() == "ramp_wave.wav");
    REQUIRE(region->isStereo());
    REQUIRE(!region->isGenerator());
    REQUIRE(region->isOscillator());
    REQUIRE(region->oscillatorEnabled == OscillatorEnabled::On);

    // explicit disabled wavetable
    region = synth.getRegionView(regionNumber++);
    REQUIRE(region->sampleId.filename() == "ramp_wave.wav");
    REQUIRE(!region->isStereo());
    REQUIRE(!region->isGenerator());
    REQUIRE(!region->isOscillator());
    REQUIRE(region->oscillatorEnabled == OscillatorEnabled::Off);

    // explicit disabled wavetable with multi
    region = synth.getRegionView(regionNumber++);
    REQUIRE(region->sampleId.filename() == "ramp_wave.wav");
    REQUIRE(!region->isStereo());
    REQUIRE(!region->isGenerator());
    REQUIRE(!region->isOscillator());
    REQUIRE(region->oscillatorEnabled == OscillatorEnabled::Off);

    // implicit wavetable (sound file < 3000 frames and wavetable tags)
    region = synth.getRegionView(regionNumber++);
    REQUIRE(region->sampleId.filename() == "wavetables/surge.wav");
    REQUIRE(!region->isGenerator());
    REQUIRE(region->isOscillator());
    REQUIRE(region->oscillatorEnabled == OscillatorEnabled::Auto);

    // Parse oscillator=auto and same as above
    region = synth.getRegionView(regionNumber++);
    REQUIRE(region->sampleId.filename() == "wavetables/surge.wav");
    REQUIRE(!region->isGenerator());
    REQUIRE(region->isOscillator());
    REQUIRE(region->oscillatorEnabled == OscillatorEnabled::Auto);

    // implicit non wavetable (sound file < 3000 frames but no wavetable tags)
    region = synth.getRegionView(regionNumber++);
    REQUIRE(region->sampleId.filename() == "short_non_wavetable.wav");
    REQUIRE(!region->isGenerator());
    REQUIRE(!region->isOscillator());
    REQUIRE(region->oscillatorEnabled == OscillatorEnabled::Auto);
}

TEST_CASE("[Files] wrong (overlapping) replacement for defines")
{
    Synth synth;
    synth.loadSfzFile(testFile("SpecificBugs/wrong-replacements.sfz"));

    REQUIRE( synth.getNumRegions() == 3 );

    // Note: test checked to be wrong under Sforzando 1.961
    //       It is the shorter matching $-variable which matches among both.
    //       The rest of the variable name creates some trailing junk text
    //       which Sforzando accepts without warning. (eg. `key=57Edge`)
    REQUIRE( synth.getRegionView(0)->keyRange.getStart() == 57 );
    REQUIRE( synth.getRegionView(0)->keyRange.getEnd() == 57 );

    REQUIRE( synth.getRegionView(1)->keyRange.getStart() == 57 );
    REQUIRE( synth.getRegionView(1)->keyRange.getEnd() == 57 );

    const ModKey target = ModKey::createNXYZ(ModId::Amplitude, synth.getRegionView(2)->getId());
    const RegionCCView view(*synth.getRegionView(2), target);
    REQUIRE(!view.empty());
    REQUIRE(view.valueAt(10) == Approx(0.34f).margin(1e-3));
}

TEST_CASE("[Files] Specific bug: relative path with backslashes")
{
    Synth synth;
    synth.loadSfzFile(testFile("SpecificBugs/win_backslashes.sfz"));
    REQUIRE(synth.getNumRegions() == 1);
    REQUIRE(synth.getRegionView(0)->sampleId.filename() == R"(Xylo/Subfolder/closedhat.wav)");
}

TEST_CASE("[Files] Default path")
{
    Synth synth;
    synth.loadSfzFile(testFile("default_path.sfz"));
    REQUIRE(synth.getNumRegions() == 4);
    REQUIRE(synth.getRegionView(0)->sampleId.filename() == R"(DefaultPath/SubPath1/sample1.wav)");
    REQUIRE(synth.getRegionView(1)->sampleId.filename() == R"(DefaultPath/SubPath2/sample2.wav)");
    REQUIRE(synth.getRegionView(2)->sampleId.filename() == R"(DefaultPath/SubPath1/sample1.wav)");
    REQUIRE(synth.getRegionView(3)->sampleId.filename() == R"(DefaultPath/SubPath2/sample2.wav)");
}

TEST_CASE("[Files] Default path reset when calling loadSfzFile again")
{
    Synth synth;
    synth.loadSfzFile(testFile("default_path.sfz"));
    REQUIRE(synth.getNumRegions() == 4);
    synth.loadSfzFile(testFile("default_path_reset.sfz"));
    REQUIRE(synth.getNumRegions() == 1);
    REQUIRE(synth.getRegionView(0)->sampleId.filename() == R"(DefaultPath/SubPath2/sample2.wav)");
}

TEST_CASE("[Files] Default path is ignored for generators")
{
    Synth synth;
    synth.loadSfzFile(testFile("default_path_generator.sfz"));
    REQUIRE(synth.getNumRegions() == 1);
    REQUIRE(synth.getRegionView(0)->sampleId.filename() == R"(*sine)");
}

TEST_CASE("[Files] Default path overridden for each included mapping")
{
    Synth synth;
    synth.loadSfzFile(testFile("default_path_include.sfz"));
    REQUIRE(synth.getNumRegions() == 2);
    REQUIRE(synth.getRegionView(0)->sampleId.filename() == R"(DefaultPath/SubPath1/sample1.wav)");
    REQUIRE(synth.getRegionView(1)->sampleId.filename() == R"(DefaultPath/SubPath2/sample2.wav)");
}

TEST_CASE("[Files] Default path overridden for each included mapping with absolute paths")
{
    Synth synth;
    const std::string basePath = testFilesDir().generic_string();
    const std::string sfz = absl::StrCat(
        "<control>\n"
        "#define $USERPATH ", basePath, "\n"
        "<control>\n"
        "default_path=$USERPATH/DefaultPath/SubPath1/\n"
        "#include \"$USERPATH/Includes/default_path_map1.sfz\"\n"
        "<control>\n"
        "default_path=$USERPATH/DefaultPath/SubPath2/\n"
        "#include \"$USERPATH/Includes/default_path_map2.sfz\"\n");
    synth.loadSfzString(testFile("default_path_include_absolute.sfz"), sfz);
    REQUIRE(synth.getNumRegions() == 2);
    REQUIRE(synth.getRegionView(0)->sampleId.filename() == basePath + "/DefaultPath/SubPath1/sample1.wav");
    REQUIRE(synth.getRegionView(1)->sampleId.filename() == basePath + "/DefaultPath/SubPath2/sample2.wav");
}

TEST_CASE("[Files] Set CC applies properly")
{
    Synth synth;
    const MidiState& midiState = synth.getResources().getMidiState();
    synth.loadSfzFile(testFile("set_cc.sfz"));
    renderOneBlock(synth);
    REQUIRE(midiState.getCCValue(142) == 63_norm);
    REQUIRE(midiState.getCCValue(61) == 122_norm);
}

TEST_CASE("[Files] Set HDCC applies properly")
{
    sfz::Synth synth;
    const MidiState& midiState = synth.getResources().getMidiState();
    synth.loadSfzFile(testFile("set_hdcc.sfz"));
    renderOneBlock(synth);
    REQUIRE(midiState.getCCValue(142) == Approx(0.5678));
    REQUIRE(midiState.getCCValue(61) == Approx(0.1234));
}

TEST_CASE("[Files] Set RealCC applies properly")
{
    sfz::Synth synth;
    const MidiState& midiState = synth.getResources().getMidiState();
    synth.loadSfzFile(testFile("set_realcc.sfz"));
    renderOneBlock(synth);
    REQUIRE(midiState.getCCValue(142) == Approx(0.5678));
    REQUIRE(midiState.getCCValue(61) == Approx(0.1234));
}

TEST_CASE("[Files] Note and octave offsets")
{
    Synth synth;
    synth.loadSfzString(testFile("note_offset.sfz"), R"(
        <control> note_offset=1
        <region> key=63 sample=*sine
        <region> lokey=50 hikey=55 pitch_keycenter=50 sample=*sine
        <region> lokey=40 hikey=44 pitch_keycenter=40 xfin_lokey=36 xfin_hikey=40 xfout_lokey=44 xfout_hikey=48 sample=*sine
        <control> note_offset=-1
        <region> key=63 sw_lokey=24 sw_hikey=28 sw_last=25 sw_up=25 sw_down=25 sw_previous=62 sample=*sine
        <control> note_offset=1 octave_offset=1
        <region> key=63 sample=*sine
        <control> note_offset=-1 octave_offset=-1
        <region> key=63 sample=*sine
        <control> // Check that this does not reset either note or octave offset
        <region> key=63 sample=*sine
    )");
    REQUIRE( synth.getNumRegions() == 7 );

    REQUIRE(synth.getRegionView(0)->keyRange == Range<uint8_t>(64, 64));
    REQUIRE( synth.getRegionView(0)->pitchKeycenter == 64 );
    REQUIRE(synth.getRegionView(0)->crossfadeKeyInRange == Default::crossfadeKeyInRange);
    REQUIRE(synth.getRegionView(0)->crossfadeKeyOutRange == Default::crossfadeKeyOutRange);

    REQUIRE(synth.getRegionView(1)->keyRange == Range<uint8_t>(51, 56));
    REQUIRE( synth.getRegionView(1)->pitchKeycenter == 51 );

    REQUIRE(synth.getRegionView(2)->keyRange == Range<uint8_t>(41, 45));
    REQUIRE( synth.getRegionView(2)->pitchKeycenter == 41 );
    REQUIRE(synth.getRegionView(2)->crossfadeKeyInRange == Range<uint8_t>(37, 41));
    REQUIRE(synth.getRegionView(2)->crossfadeKeyOutRange == Range<uint8_t>(45, 49));

    REQUIRE(synth.getRegionView(3)->keyRange == Range<uint8_t>(62, 62));
    REQUIRE( synth.getRegionView(3)->lastKeyswitch );
    REQUIRE( *synth.getRegionView(3)->lastKeyswitch == 25 );
    REQUIRE( synth.getRegionView(3)->upKeyswitch );
    REQUIRE( *synth.getRegionView(3)->upKeyswitch == 25 );
    REQUIRE( synth.getRegionView(3)->downKeyswitch );
    REQUIRE( *synth.getRegionView(3)->downKeyswitch == 25 );
    REQUIRE( synth.getRegionView(3)->previousKeyswitch );
    REQUIRE( *synth.getRegionView(3)->previousKeyswitch == 62 );

    REQUIRE(synth.getRegionView(4)->keyRange == Range<uint8_t>(76, 76));
    REQUIRE( synth.getRegionView(4)->pitchKeycenter == 76 );

    REQUIRE(synth.getRegionView(5)->keyRange == Range<uint8_t>(50, 50));
    REQUIRE( synth.getRegionView(5)->pitchKeycenter == 50 );

    REQUIRE(synth.getRegionView(6)->keyRange == Range<uint8_t>(50, 50));
    REQUIRE( synth.getRegionView(6)->pitchKeycenter == 50 );
}

TEST_CASE("[Files] Off modes")
{
    Synth synth;
    AudioBuffer<float> buffer { 2, 256 };
    synth.setSamplesPerBlock(256);

    synth.loadSfzFile(testFile("off_mode.sfz"));
    REQUIRE( synth.getNumRegions() == 3 );

    synth.noteOn(0, 64, 63);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 2 );
    const auto* fastVoice =
        synth.getVoiceView(0)->getRegion()->offMode == OffMode::fast ?
            synth.getVoiceView(0) :
            synth.getVoiceView(1) ;
    const auto* normalVoice =
        synth.getVoiceView(0)->getRegion()->offMode == OffMode::fast ?
            synth.getVoiceView(1) :
            synth.getVoiceView(0) ;
    synth.noteOn(100, 63, 63);
    synth.renderBlock(buffer);

    REQUIRE( synth.getNumActiveVoices() == 3 );
    REQUIRE( numPlayingVoices(synth) == 1 );
    for (unsigned i = 0; i < 20; ++i) // Not enough for the "normal" voice to die
        synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 2 );
    REQUIRE( fastVoice->isFree() );
    REQUIRE( !normalVoice->isFree() );
}

TEST_CASE("[Files] Looped regions taken from files and possibly overriden")
{
    Synth synth;
    synth.setSamplesPerBlock(256);
    synth.setSampleRate(44100);
    synth.loadSfzFile(testFile("looped_regions.sfz"));
    REQUIRE( synth.getNumRegions() == 3 );
    REQUIRE( synth.getRegionView(0)->loopMode == LoopMode::loop_continuous );
    REQUIRE( synth.getRegionView(1)->loopMode == LoopMode::no_loop );
    REQUIRE( synth.getRegionView(2)->loopMode == LoopMode::loop_continuous );

    REQUIRE(synth.getRegionView(0)->loopRange == Range<int64_t> { 77554, 186581 });
    REQUIRE(synth.getRegionView(1)->loopRange == Range<int64_t> { 77554, 186581 });
    REQUIRE(synth.getRegionView(2)->loopRange == Range<int64_t> { 4, 124 });
}

TEST_CASE("[Files] Looped regions can start at 0")
{
    Synth synth;
    synth.loadSfzString(testFile("loop_can_start_at_0.sfz"), R"(
    <region> sample=wavetable_with_loop_at_endings.wav
    )");
    REQUIRE( synth.getNumRegions() == 1 );
    REQUIRE( synth.getRegionView(0)->loopMode == LoopMode::loop_continuous );
    REQUIRE( synth.getRegionView(0)->loopRange == Range<int64_t> { 0, synth.getRegionView(0)->sampleEnd } );
}

TEST_CASE("[Synth] Release triggers automatically sets the loop mode")
{
    sfz::Synth synth;
    synth.loadSfzString(testFile("triggers_setting_loops.sfz"), R"(
        <region> sample=kick.wav pitch_keycenter=69 loop_mode=loop_sustain trigger=release
        <region> sample=kick.wav pitch_keycenter=69 loop_mode=loop_sustain trigger=release_key
        <region> sample=kick.wav pitch_keycenter=69 trigger=release loop_mode=loop_sustain
        <region> sample=kick.wav pitch_keycenter=69 trigger=release_key loop_mode=loop_sustain
        <region> sample=looped_flute.wav pitch_keycenter=69 trigger=release_key
        <region> sample=kick.wav pitch_keycenter=69 trigger=release_key // These are normal and set to one_shot
        <region> sample=kick.wav pitch_keycenter=69 trigger=release
    )");
    REQUIRE( synth.getNumRegions() == 7 );
    REQUIRE( synth.getRegionView(0)->loopMode == LoopMode::loop_sustain );
    REQUIRE( synth.getRegionView(1)->loopMode == LoopMode::loop_sustain );
    REQUIRE( synth.getRegionView(2)->loopMode == LoopMode::loop_sustain );
    REQUIRE( synth.getRegionView(3)->loopMode == LoopMode::loop_sustain );
    REQUIRE( synth.getRegionView(4)->loopMode == LoopMode::loop_continuous );
    REQUIRE( synth.getRegionView(5)->loopMode == LoopMode::one_shot );
    REQUIRE( synth.getRegionView(6)->loopMode == LoopMode::one_shot );
}

TEST_CASE("[Files] Case sentitiveness")
{
    const fs::path sfzFilePath = testFile("case_insensitive.sfz");

#if defined(_WIN32)
    const bool caseSensitiveFs = false;
#elif defined(__APPLE__)
    const bool caseSensitiveFs = pathconf(sfzFilePath.string().c_str(), _PC_CASE_SENSITIVE) != 0;
#else
    const bool caseSensitiveFs = true;
#endif

    if (caseSensitiveFs) {
        Synth synth;
        synth.loadSfzFile(sfzFilePath);
        REQUIRE(synth.getNumRegions() == 4);
        REQUIRE(synth.getRegionView(0)->sampleId.filename() == "dummy1.wav");
        REQUIRE(synth.getRegionView(1)->sampleId.filename() == "Regions/dummy.wav");
        REQUIRE(synth.getRegionView(2)->sampleId.filename() == "Regions/dummy.wav");
        REQUIRE(synth.getRegionView(3)->sampleId.filename() == "Regions/dummy.wav");
    }
}

TEST_CASE("[Files] Non-ASCII path through the UTF-8 string API")
{
    sfizz_synth_t* cSynth = sfizz_create_synth();
    const auto queryCount = [cSynth](const char* path) {
        sfizz_value_t value {};
        REQUIRE(sfizz_query_instrument(cSynth, path, &value));
        REQUIRE(value.type == 'h');
        return value.h;
    };
    const fs::path sfzPath = testFile("Unicode/pàth-é/instrument.sfz");
    REQUIRE(sfizz_load_file(cSynth, u8EncodedString(sfzPath).c_str()));
    REQUIRE(queryCount("/num_regions") == 1);
    REQUIRE(queryCount("/num_samples") == 1);

    // Also verify a non-ASCII sample= filename
    TempDir dir("sfizz_utf8_sample");
    const fs::path sampleDest = dir.path / u8Path("café.wav");
    std::error_code ec;
    fs::copy_file(testFile("Regions/dummy.wav"), sampleDest, fs::copy_options::overwrite_existing, ec);
    REQUIRE(!ec);
    const fs::path utf8Sfz = dir.path / u8Path("inst-é.sfz");
    {
        std::ofstream stream { extendedLengthPath(utf8Sfz) };
        stream << "<region> sample=café.wav\n";
    }

    REQUIRE(sfizz_load_file(cSynth, u8EncodedString(utf8Sfz).c_str()));
    REQUIRE(queryCount("/num_regions") == 1);
    REQUIRE(queryCount("/num_samples") == 1);
    sfizz_free(cSynth);
}

TEST_CASE("[Files] Sample in a path longer than MAX_PATH")
{
    TempDir root("sfizz_long_path_test");
    const std::string segment(48, 'd');
    fs::path dir = root.path;
    while ((dir / "soundfiles" / "dummy.wav").string().size() < 300)
        dir /= segment;

    std::error_code ec;
    fs::create_directories(extendedLengthPath(dir / "soundfiles"), ec);
    REQUIRE(!ec);
    fs::copy_file(
        testFile("Regions/dummy.wav"),
        extendedLengthPath(dir / "soundfiles" / "dummy.wav"),
        fs::copy_options::overwrite_existing, ec);
    REQUIRE(!ec);
    {
        std::ofstream stream { extendedLengthPath(dir / "instrument.sfz") };
        stream << "<region> sample=soundfiles/dummy.wav\n";
    }

    Synth synth;
    REQUIRE(synth.loadSfzFile(dir / "instrument.sfz"));
    REQUIRE(synth.getNumRegions() == 1);
    REQUIRE(synth.getNumPreloadedSamples() == 1);
}

TEST_CASE("[Files] Empty file")
{
    Synth synth;
    Parser& parser = synth.getParser();
    REQUIRE(!synth.loadSfzFile(""));
    REQUIRE(parser.getIncludedFiles().empty());
    REQUIRE(!synth.loadSfzFile({}));
    REQUIRE(parser.getIncludedFiles().empty());
}

TEST_CASE("[Files] Labels")
{
    sfz::Synth synth;
    synth.loadSfzFile(testFile("labels.sfz"));
    auto keyLabels = synth.getKeyLabels();
    auto ccLabels = synth.getCCLabels();
    REQUIRE( keyLabels.size() == 2);
    REQUIRE( keyLabels[0].first == 12 );
    REQUIRE( keyLabels[0].second == "Cymbals" );
    REQUIRE( keyLabels[1].first == 65 );
    REQUIRE( keyLabels[1].second == "Crash" );
    REQUIRE( ccLabels.size() >= 2);
    REQUIRE( absl::c_find(ccLabels, CCNamePair { 54, "Gain" }) != ccLabels.end() );
    REQUIRE( absl::c_find(ccLabels, CCNamePair { 2, "Other" }) != ccLabels.end() );
}

TEST_CASE("[Files] Duplicate labels")
{
    sfz::Synth synth;
    synth.loadSfzString(
        testFile("labels.sfz"),
        R"(<control> label_key60=Baz label_key60=Quux
<control> label_cc20=Foo label_cc20=Bar
<region> sample=*sine)");

    auto keyLabels = synth.getKeyLabels();
    auto ccLabels = synth.getCCLabels();
    REQUIRE( keyLabels.size() == 1);
    REQUIRE( keyLabels[0].first == 60 );
    REQUIRE( keyLabels[0].second == "Quux" );
    REQUIRE( ccLabels.size() >= 1);
    REQUIRE( absl::c_find(ccLabels, CCNamePair { 20, "Bar" }) != ccLabels.end() );
}

TEST_CASE("[Files] Key center from audio file")
{
    sfz::Synth synth;
    synth.loadSfzString(testFile("sample_keycenter.sfz"), R"(
        <group> pitch_keycenter=sample oscillator=off
        <region> sample=root_key_38.wav
        <region> sample=root_key_62.wav
        <region> sample=root_key_38.flac
        <region> sample=root_key_62.flac
        <region> pitch_keycenter=10 sample=root_key_62.flac
        <region> key=10 sample=root_key_62.flac
    )");

    REQUIRE(synth.getNumRegions() == 6);
    REQUIRE(synth.getRegionView(0)->pitchKeycenter == 38);
    REQUIRE(synth.getRegionView(1)->pitchKeycenter == 62);
    REQUIRE(synth.getRegionView(2)->pitchKeycenter == 38);
    REQUIRE(synth.getRegionView(3)->pitchKeycenter == 62);
    REQUIRE(synth.getRegionView(4)->pitchKeycenter == 10);
    REQUIRE(synth.getRegionView(5)->pitchKeycenter == 62);
}

TEST_CASE("[Files] Unused samples are cleared on reloading")
{
    sfz::Synth synth;
    synth.loadSfzString(testFile("unused_samples.sfz"), R"(
        <region> sample=*sine
        <region> sample=kick.wav
    )");
    REQUIRE(synth.getNumPreloadedSamples() == 1);

    // Same file path to reload
    synth.loadSfzString(testFile("unused_samples.sfz"), R"(
        <region> sample=*sine
    )");
    REQUIRE(synth.getNumPreloadedSamples() == 0);
}

TEST_CASE("[Files] Lists the files that a load did not find")
{
    TempDir tempDir { "sfizz_missing_files" };
    const fs::path& dir = tempDir.path;
    const auto pathOf = [&dir](const char* name) { return (dir / name).u8string(); };
    const std::vector<float> samples(100, 0.5f);
    sfz::Synth synth;

    SECTION("Samples, once each, with the opcodes that they inherit")
    {
        REQUIRE(writeMonoFloatWav(dir / "present.wav", samples, 44100));
        synth.loadSfzString(dir / "main.sfz", R"(
            <control> default_path=Kit\
            <global> sample=global.wav
            <region> key=60
            <region> key=61
            <group> sample=group.wav
            <region> key=62
            <region> key=63 sample=*sine
            <control> default_path=
            <region> key=64 sample=present.wav
            <region> key=65 sample=embedded.wav
            <sample> name=embedded.wav base64data=UklGRiYAAABXQVZFZm10IBAAAAABAAEARKwAAIhYAQACABAAZGF0YQIAAAAAQA==
        )");
        const std::vector<std::string> expected { pathOf("Kit/global.wav"), pathOf("Kit/group.wav") };
        REQUIRE(synth.getMissingFiles() == expected);
        REQUIRE(synth.getNumRegions() == 6);
    }

    SECTION("Included files, even if the load fails")
    {
        REQUIRE_FALSE(synth.loadSfzString(dir / "main.sfz", R"(
            #include "regions.sfzh"
            #include "regions.sfzh"
        )"));
        REQUIRE(synth.getMissingFiles() == std::vector<std::string> { pathOf("regions.sfzh") });
    }

    SECTION("The SFZ file itself")
    {
        REQUIRE_FALSE(synth.loadSfzFile(dir / "absent.sfz"));
        REQUIRE(synth.getMissingFiles() == std::vector<std::string> { pathOf("absent.sfz") });
    }

    SECTION("Nothing once the files are there")
    {
        const std::string sfz = "<region> sample=late.wav";
        synth.loadSfzString(dir / "main.sfz", sfz);
        REQUIRE(synth.getMissingFiles() == std::vector<std::string> { pathOf("late.wav") });

        REQUIRE(writeMonoFloatWav(dir / "late.wav", samples, 44100));
        REQUIRE(synth.loadSfzString(dir / "main.sfz", sfz));
        REQUIRE(synth.getMissingFiles().empty());
        REQUIRE(synth.getNumRegions() == 1);
    }
}

TEST_CASE("[Files] Key center from audio file, with embedded sample data")
{
    sfz::Synth synth;
    synth.loadSfzFile(testFile("sample_keycenter_embedded.sfz"));

    REQUIRE(synth.getNumRegions() == 6);
    REQUIRE(synth.getRegionView(0)->pitchKeycenter == 38);
    REQUIRE(synth.getRegionView(1)->pitchKeycenter == 62);
    REQUIRE(synth.getRegionView(2)->pitchKeycenter == 38);
    REQUIRE(synth.getRegionView(3)->pitchKeycenter == 62);
    REQUIRE(synth.getRegionView(4)->pitchKeycenter == 10);
    REQUIRE(synth.getRegionView(5)->pitchKeycenter == 62);
}

TEST_CASE("[Files] NewDrums: disappearing CCs (#1077)")
{
    sfz::Synth synth;
    REQUIRE( synth.loadSfzFile(testFile("newdrums_flat.sfz")) );
    REQUIRE( synth.getNumRegions() > 0 );

    auto used_ccs = synth.getUsedCCs().span();
    std::vector<int> used;
    std::vector<int> expected {
        4, 7, 10, 130,
        201, 221, 242, 262, 283,
        304, 325, 346, 367,
        451, 452, 453, 454, 455, 456, 457,
        471, 472, 473, 474, 475, 476, 477, 478, 479,
        496, 497, 498, 499, 500,
    };

    for (unsigned i = 0; i < used_ccs.bit_size(); ++i) {
        if (used_ccs.test(i))
            used.push_back(i);
    }

    REQUIRE( used == expected );
}

TEST_CASE("[Files] FileDataHolder move assignment releases previous file")
{
    FilePool pool;
    FileLoader loader { pool, testFilesDir(), 512, false };
    FileDataPtr first = loader.loadFile(FileId("kick.wav"), 0);
    FileDataPtr second = loader.loadFile(FileId("snare.wav"), 0);
    REQUIRE(first);
    REQUIRE(second);

    {
        FileDataHolder holderA { first.get() };
        FileDataHolder holderB { second.get() };
        REQUIRE(first->readerCount.load() == 1);
        REQUIRE(second->readerCount.load() == 1);

        holderA = std::move(holderB);
        REQUIRE(first->readerCount.load() == 0);
        REQUIRE(second->readerCount.load() == 1);
        REQUIRE(&*holderA == second.get());
        REQUIRE(!holderB);
    }

    REQUIRE(first->readerCount.load() == 0);
    REQUIRE(second->readerCount.load() == 0);
}

TEST_CASE("[Files] Waiting for background loading includes files not yet dispatched")
{
    if (!sfz::config::useThreads)
        SKIP("Nothing streams without threads");

    // A file promise queues the file for the background dispatching thread.
    // When freewheeling, `waitForBackgroundLoading` must wait for that file
    // even if the dispatching thread has not picked it up yet; otherwise
    // offline renders (e.g. many sfizz_render processes running at once)
    // play only the preloaded part of the sample.
    const FileId fileId { "looped_flute.wav" };
    for (int i = 0; i < 50; ++i) {
        FilePool pool;
        FileLoader loader { pool, testFilesDir(), config::preloadSize, false };
        FileDataPtr data = loader.loadFile(fileId, 0);
        REQUIRE(data);
        auto promise = pool.getFilePromise(data);
        REQUIRE(promise);
        const auto numFrames = static_cast<size_t>(promise->information.end) + 1;
        REQUIRE(promise->preloadedData.getNumFrames() < numFrames);
        pool.waitForBackgroundLoading();
        REQUIRE(promise->status.load() == FileData::Status::Done);
        REQUIRE(promise->getData().getNumFrames() == numFrames);
    }
}

TEST_CASE("[Files] Files loaded when freewheeling are collected once live again")
{
    if (!sfz::config::useThreads)
        SKIP("Nothing streams without threads");

    sfz::Synth synth;
    synth.setPreloadSize(1024);
    REQUIRE(synth.loadSfzString(testFile("freewheel_collection.sfz"),
        "<region> sample=looped_flute.wav loop_mode=no_loop"));
    FilePool& pool = synth.getResources().getFilePool();
    const FileDataPtr data = synth.getRegionView(0)->sampleData;
    REQUIRE(data);
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };

    synth.enableFreeWheeling();
    synth.noteOn(0, 60, 100);
    synth.renderBlock(buffer);
    REQUIRE(data->status.load() == FileData::Status::Done);
    REQUIRE(data->availableFrames.load() == static_cast<size_t>(data->information.end) + 1);

    synth.allSoundOff();
    synth.renderBlock(buffer);
    REQUIRE(synth.getNumActiveVoices() == 0);

    // Make the file look idle for long enough to be collected.
    const auto oldNs = std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count()
        - static_cast<int64_t>(10 * config::fileClearingPeriod) * 1000000000LL;
    data->lastViewerLeftNs.store(oldNs, std::memory_order_release);

    // Nothing is collected while freewheeling...
    pool.collectGarbage();
    REQUIRE(data->status.load() == FileData::Status::Done);

    // ...and the background garbage thread collects it promptly once live again.
    synth.disableFreeWheeling();
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (data->status.load() != FileData::Status::Preloaded
        && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }

    REQUIRE(data->status.load() == FileData::Status::Preloaded);
    REQUIRE(data->availableFrames.load() == 0);
}

TEST_CASE("[Files] Regions of sample files without frames never play")
{
    TempDir tempDir { "sfizz_empty_sample" };
    const fs::path& dir = tempDir.path;
    REQUIRE(writeMonoFloatWav(dir / "empty.wav", {}, 44100));

    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };

    SECTION("File on disk")
    {
        REQUIRE(synth.loadSfzString(dir / "empty.sfz", R"(
            <region> key=60 sample=*sine
            <region> key=60 sample=empty.wav
            <region> key=60 sample=empty.wav loop_mode=loop_continuous
        )"));
    }

    SECTION("Embedded sample data")
    {
        REQUIRE(synth.loadSfzString(dir / "empty.sfz", R"(
            <region> key=60 sample=*sine
            <region> key=60 sample=empty_embedded.wav
            <region> key=60 sample=garbage_embedded.wav
            <sample> name=empty_embedded.wav base64data=UklGRiQAAABXQVZFZm10IBAAAAABAAEARKwAAIhYAQACABAAZGF0YQAAAAA=
            <sample> name=garbage_embedded.wav base64data=AAAAAAAAAAAA
        )"));
    }

    REQUIRE(synth.getNumRegions() == 3);
    REQUIRE(synth.getRegionView(0)->sampleId.filename() == "*sine");
    REQUIRE(synth.getRegionView(1)->disabled());
    REQUIRE(synth.getRegionView(2)->disabled());

    synth.noteOn(0, 60, 100);
    for (int i = 0; i < 4; ++i)
        synth.renderBlock(buffer);
    REQUIRE(synth.getNumActiveVoices() == 1);
}

TEST_CASE("[Files] FileLoader reuses cached FileData until the file changes")
{
    TempDir tempDir { "sfizz_header_once" };
    const fs::path& dir = tempDir.path;
    REQUIRE(writeMonoFloatWav(dir / "a.wav", std::vector<float>(1000, 0.5f), 44100));

    const FileId fileId { "a.wav" };
    FilePool pool;
    {
        FileLoader loader { pool, dir, config::preloadSize, false };
        FileDataPtr data = loader.loadFile(fileId);
        REQUIRE(data);
        REQUIRE(data->information.end == 999);

        // Unchanged file on disk returns the exact same cached FileData.
        FileDataPtr data2 = loader.loadFile(fileId);
        REQUIRE(data2.get() == data.get());

        // Overwriting the file with a new size misses the cache.
        REQUIRE(writeMonoFloatWav(dir / "a.wav", std::vector<float>(2000, 0.5f), 44100));
        FileDataPtr updated = loader.loadFile(fileId);
        REQUIRE(updated);
        REQUIRE(updated->information.end == 1999);
        REQUIRE(updated.get() != data.get());
    }

    REQUIRE(writeMonoFloatWav(dir / "a.wav", std::vector<float>(3000, 0.5f), 44100));
    {
        FileLoader loader { pool, dir, config::preloadSize, false };
        FileDataPtr data = loader.loadFile(fileId);
        REQUIRE(data);
        REQUIRE(data->information.end == 2999);
    }
}

TEST_CASE("[Files] A new load reads the sample files' headers again")
{
    TempDir tempDir { "sfizz_header_reload" };
    const fs::path& dir = tempDir.path;
    REQUIRE(writeMonoFloatWav(dir / "a.wav", std::vector<float>(1000, 0.5f), 44100));

    sfz::Synth synth;
    const char* sfz = R"(
        <region> key=60 sample=a.wav
        <region> key=61 sample=a.wav
    )";
    REQUIRE(synth.loadSfzString(dir / "first.sfz", sfz));
    REQUIRE(synth.getNumRegions() == 2);
    REQUIRE(synth.getRegionView(0)->sampleEnd == 999);
    REQUIRE(synth.getRegionView(1)->sampleEnd == 999);

    REQUIRE(writeMonoFloatWav(dir / "a.wav", std::vector<float>(2000, 0.5f), 44100));
    REQUIRE(synth.loadSfzString(dir / "second.sfz", sfz));
    REQUIRE(synth.getNumRegions() == 2);
    REQUIRE(synth.getRegionView(0)->sampleEnd == 1999);
    REQUIRE(synth.getRegionView(1)->sampleEnd == 1999);
}

TEST_CASE("[Files] Many promises for one file in a burst all get the file")
{
    // A chord that plays the same file in many voices asks for its promise
    // many times in one block. A voice must not be refused because the queue
    // is full, least of all for a file that is already queued or streaming.
    const FileId fileId { "looped_flute.wav" };
    FilePool pool;
    FileLoader loader { pool, testFilesDir(), config::preloadSize, false };
    FileDataPtr data = loader.loadFile(fileId, 0);
    REQUIRE(data);

    constexpr int numPromises = 4 * config::maxVoices;
    std::vector<FileDataHolder> promises;
    promises.reserve(numPromises);
    for (int i = 0; i < numPromises; ++i)
        promises.push_back(pool.getFilePromise(data));

    const auto refused = std::count_if(promises.begin(), promises.end(),
        [](const FileDataHolder& promise) { return !promise; });
    CAPTURE(refused);
    REQUIRE(refused == 0);

    promises.clear();
    pool.waitForBackgroundLoading();
}

TEST_CASE("[Files] A voice reads only the frames streamed so far")
{
    if (!sfz::config::useThreads)
        SKIP("Nothing streams without threads");

    // While a file streams, the frames past those published are being
    // written by the loader. Make them NaN, publish only a part of the file,
    // and play it fast so the voice catches up with the "loader": no tap of
    // the interpolator may read the NaNs.
    const int quality = GENERATE(1, 2, 3, 10);
    CAPTURE(quality);

    sfz::Synth synth;
    synth.setPreloadSize(1024);
    synth.loadSfzString(testFile("streaming_taps.sfz"),
        "<region> sample=looped_flute.wav loop_mode=no_loop pitch_keycenter=60 transpose=24 sample_quality="
        + std::to_string(quality));

    FilePool& pool = synth.getResources().getFilePool();
    const FileDataPtr data = synth.getRegionView(0)->sampleData;
    REQUIRE(data);
    {
        auto promise = pool.getFilePromise(data);
        REQUIRE(promise);
        pool.waitForBackgroundLoading();
        REQUIRE(promise->status.load() == FileData::Status::Done);

        const size_t published = promise->preloadedData.getNumFrames() + 256;
        REQUIRE(published < promise->fileData.getNumFrames());
        for (size_t c = 0; c < promise->fileData.getNumChannels(); ++c) {
            auto channel = promise->fileData.getSpan(c);
            std::fill(channel.begin() + published, channel.end(), std::numeric_limits<float>::quiet_NaN());
        }
        promise->availableFrames.store(published, std::memory_order_release);
        promise->status.store(FileData::Status::Streaming, std::memory_order_release);
    }

    synth.noteOn(0, 60, 100);
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    bool finite = true;
    for (int block = 0; block < 8; ++block) {
        synth.renderBlock(buffer);
        for (size_t c = 0; c < 2; ++c) {
            for (float x : buffer.getConstSpan(c))
                finite = finite && std::isfinite(x);
        }
    }
    REQUIRE(finite);
}

TEST_CASE("[Files] Two loaders sharing a FilePool reuse identical FileData")
{
    FilePool pool;
    FileLoader first { pool, testFilesDir(), 512, false };
    FileLoader second { pool, testFilesDir(), 512, false };

    FileDataPtr a = first.loadFile(FileId("kick.wav"), 0);
    FileDataPtr b = second.loadFile(FileId("kick.wav"), 0);
    REQUIRE(a);
    REQUIRE(b);
    REQUIRE(a.get() == b.get());
    REQUIRE(pool.getNumCachedFiles() == 1);
}

TEST_CASE("[Files] Loaders with different root directories do not collide")
{
    TempDir dirA { "sfizz_dir_a" };
    TempDir dirB { "sfizz_dir_b" };
    REQUIRE(writeMonoFloatWav(dirA.path / "kick.wav", std::vector<float>(1000, 0.25f), 44100));
    REQUIRE(writeMonoFloatWav(dirB.path / "kick.wav", std::vector<float>(1000, -0.75f), 44100));

    FilePool pool;
    FileLoader loaderA { pool, dirA.path, 512, false };
    FileLoader loaderB { pool, dirB.path, 512, false };

    FileDataPtr a = loaderA.loadFile(FileId("kick.wav"), 0);
    FileDataPtr b = loaderB.loadFile(FileId("kick.wav"), 0);
    REQUIRE(a);
    REQUIRE(b);
    REQUIRE(a.get() != b.get());
    REQUIRE(a->preloadedData.getConstSpan(0)[0] == Approx(0.25f));
    REQUIRE(b->preloadedData.getConstSpan(0)[0] == Approx(-0.75f));
    REQUIRE(pool.getNumCachedFiles() == 2);
}

TEST_CASE("[Files] Embedded samples with the same name do not collide across loaders")
{
    // Two valid minimal 16-bit mono PCM WAV payloads with different sample data.
    const char* wavA = "UklGRjAAAABXQVZFZm10IBAAAAABAAEAQB8AAEAfAAABAAgAZGF0YQwAAAAAAABAAEAAQABAAEA=";
    const char* wavB = "UklGRjAAAABXQVZFZm10IBAAAAABAAEAQB8AAEAfAAABAAgAZGF0YQwAAAAA////AAAAAAAA////";

    sfz::Synth synthA;
    sfz::Synth synthB;
    REQUIRE(synthA.loadSfzString(testFile("embed_a.sfz"),
        std::string("<region> key=60 sample=shared_name.wav\n<sample> name=shared_name.wav base64data=") + wavA));
    REQUIRE(synthB.loadSfzString(testFile("embed_b.sfz"),
        std::string("<region> key=60 sample=shared_name.wav\n<sample> name=shared_name.wav base64data=") + wavB));

    FileDataPtr dataA = synthA.getRegionView(0)->sampleData;
    FileDataPtr dataB = synthB.getRegionView(0)->sampleData;
    REQUIRE(dataA);
    REQUIRE(dataB);
    REQUIRE(dataA.get() != dataB.get());
    REQUIRE(dataA->preloadedData.getConstSpan(0)[2] != Approx(dataB->preloadedData.getConstSpan(0)[2]));
}

TEST_CASE("[Files] Longer preload or RAM loading never mutates existing FileData")
{
    if (!sfz::config::useThreads)
        SKIP("Nothing streams without threads");

    FilePool pool;
    FileLoader shortLoader { pool, testFilesDir(), 256, false };
    FileDataPtr shortData = shortLoader.loadFile(FileId("looped_flute.wav"), 0);
    REQUIRE(shortData);
    const size_t initialFrames = shortData->preloadedData.getNumFrames();
    REQUIRE(!shortData->fullyLoaded);

    FileLoader longerLoader { pool, testFilesDir(), 256, false };
    FileDataPtr longerData = longerLoader.loadFile(FileId("looped_flute.wav"), 1024);
    REQUIRE(longerData);
    REQUIRE(longerData.get() != shortData.get());
    REQUIRE(longerData->preloadedData.getNumFrames() > initialFrames);
    REQUIRE(shortData->preloadedData.getNumFrames() == initialFrames);

    FileLoader ramLoader { pool, testFilesDir(), 256, true };
    FileDataPtr ramData = ramLoader.loadFile(FileId("looped_flute.wav"), 0);
    REQUIRE(ramData);
    REQUIRE(ramData->fullyLoaded);
    REQUIRE(ramData.get() != shortData.get());
    REQUIRE(ramData.get() != longerData.get());
    REQUIRE(shortData->preloadedData.getNumFrames() == initialFrames);
}

TEST_CASE("[Files] Editing a sample file on disk misses the cache without mutating old FileData")
{
    TempDir tempDir { "sfizz_cache_mtime" };
    const fs::path wavPath = tempDir.path / "sample.wav";
    REQUIRE(writeMonoFloatWav(wavPath, std::vector<float>(1000, 0.2f), 44100));

    FilePool pool;
    FileLoader first { pool, tempDir.path, 256, false };
    FileDataPtr data1 = first.loadFile(FileId("sample.wav"), 0);
    REQUIRE(data1);
    REQUIRE(data1->preloadedData.getConstSpan(0)[0] == Approx(0.2f));

    // Same file size, different content and explicitly bumped mtime.
    REQUIRE(writeMonoFloatWav(wavPath, std::vector<float>(1000, 0.8f), 44100));
    std::error_code ec;
    const auto oldTime = fs::last_write_time(wavPath, ec);
    REQUIRE(!ec);
    fs::last_write_time(wavPath, oldTime + std::chrono::seconds(2), ec);
    REQUIRE(!ec);

    FileLoader second { pool, tempDir.path, 256, false };
    FileDataPtr data2 = second.loadFile(FileId("sample.wav"), 0);
    REQUIRE(data2);
    REQUIRE(data2.get() != data1.get());
    REQUIRE(data1->preloadedData.getConstSpan(0)[0] == Approx(0.2f));
    REQUIRE(data2->preloadedData.getConstSpan(0)[0] == Approx(0.8f));
}

TEST_CASE("[Files] Dropping all FileDataPtrs and collecting garbage prunes the cache")
{
    FilePool pool;
    {
        FileLoader loader { pool, testFilesDir(), 512, false };
        FileDataPtr data = loader.loadFile(FileId("kick.wav"), 0);
        REQUIRE(data);
        REQUIRE(pool.getNumCachedFiles() == 1);
    }

    pool.collectGarbage();
    REQUIRE(pool.getNumCachedFiles() == 0);
}

TEST_CASE("[Files] A pool without threads loads the samples in full")
{
    TempDir tempDir { "sfizz_no_threads" };
    std::vector<float> frames(20000);
    for (size_t i = 0; i < frames.size(); ++i)
        frames[i] = static_cast<float>(i) / frames.size();

    REQUIRE(writeMonoFloatWav(tempDir.path / "ramp.wav", frames, 44100));

    FilePool pool { false };
    REQUIRE_FALSE(pool.usesThreads());
    FileLoader loader { pool, tempDir.path, 512, false };
    FileDataPtr data = loader.loadFile(FileId("ramp.wav"), 0);
    REQUIRE(data);
    REQUIRE(data->fullyLoaded);
    // Another preload size has nothing to change
    FileLoader smaller { pool, tempDir.path, 256, false };
    REQUIRE(smaller.loadFile(FileId("ramp.wav"), 0, false, true) == data);

    // The whole sample is there at once, and there is nothing to wait for
    FileDataHolder holder = pool.getFilePromise(data);
    REQUIRE(holder);
    const AudioSpan<const float> span = holder->getData();
    REQUIRE(span.getNumFrames() == frames.size());
    REQUIRE(span.getConstSpan(0)[frames.size() - 1] == Approx(frames.back()));
    pool.beginFreeWheeling();
    pool.waitForBackgroundLoading();
    pool.endFreeWheeling();
}

TEST_CASE("[Files] A pool without threads collects its garbage at the next load")
{
    FilePool pool { false };
    std::weak_ptr<FileData> weak;
    FileDataHolder holder;
    {
        FileLoader loader { pool, testFilesDir(), 512, false };
        FileDataPtr data = loader.loadFile(FileId("kick.wav"), 0);
        REQUIRE(data);
        weak = data;
        holder = pool.getFilePromise(data);
        pool.releaseWhenUnused(std::move(data));
    }

    // A voice still reads the data
    FileLoader { pool, testFilesDir(), 512, false };
    REQUIRE_FALSE(weak.expired());

    holder.reset();
    FileLoader { pool, testFilesDir(), 512, false };
    REQUIRE(weak.expired());
}

TEST_CASE("[Files] Reloading an SFZ reuses unchanged samples, drops removed ones, and reloads edited ones")
{
    TempDir tempDir { "sfizz_reload_reuse" };
    const fs::path keepWav = tempDir.path / "keep.wav";
    const fs::path dropWav = tempDir.path / "drop.wav";
    const fs::path editWav = tempDir.path / "edit.wav";
    REQUIRE(writeMonoFloatWav(keepWav, std::vector<float>(1000, 0.1f), 44100));
    REQUIRE(writeMonoFloatWav(dropWav, std::vector<float>(1000, 0.2f), 44100));
    REQUIRE(writeMonoFloatWav(editWav, std::vector<float>(1000, 0.3f), 44100));

    sfz::Synth synth;
    const fs::path sfzPath = tempDir.path / "kit.sfz";
    REQUIRE(synth.loadSfzString(sfzPath, R"(
        <region> key=60 sample=keep.wav
        <region> key=61 sample=drop.wav
        <region> key=62 sample=edit.wav
    )"));
    REQUIRE(synth.getNumPreloadedSamples() == 3);
    const FileData* keepPtrBefore = synth.getRegionView(0)->sampleData.get();
    const FileData* editPtrBefore = synth.getRegionView(2)->sampleData.get();
    REQUIRE(keepPtrBefore != nullptr);
    REQUIRE(editPtrBefore != nullptr);

    // Edit edit.wav with a bumped mtime so cache detects the change.
    REQUIRE(writeMonoFloatWav(editWav, std::vector<float>(1000, 0.9f), 44100));
    std::error_code ec;
    const auto oldTime = fs::last_write_time(editWav, ec);
    REQUIRE(!ec);
    fs::last_write_time(editWav, oldTime + std::chrono::seconds(2), ec);
    REQUIRE(!ec);

    // Reload same path without drop.wav.
    REQUIRE(synth.loadSfzString(sfzPath, R"(
        <region> key=60 sample=keep.wav
        <region> key=62 sample=edit.wav
    )"));
    REQUIRE(synth.getNumPreloadedSamples() == 2);
    REQUIRE(synth.getRegionView(0)->sampleData.get() == keepPtrBefore);
    REQUIRE(synth.getRegionView(1)->sampleData.get() != editPtrBefore);
    REQUIRE(synth.getRegionView(1)->sampleData->preloadedData.getConstSpan(0)[0] == Approx(0.9f));

    // The audio thread switches to the new instrument and hands back the
    // previous one, which the next load frees
    renderOneBlock(synth);
    REQUIRE(synth.loadSfzString(sfzPath, R"(
        <region> key=60 sample=keep.wav
        <region> key=62 sample=edit.wav
    )"));
    synth.getResources().getFilePool().collectGarbage();
    REQUIRE(synth.getResources().getFilePool().getNumCachedFiles() == 2);
}

TEST_CASE("[Files] WavetablePool::createFileWave does not pin raw PCM in FilePool")
{
    FilePool pool;
    WavetablePool wavePool;
    {
        FileLoader loader { pool, testFilesDir(), 512, false };
        REQUIRE(wavePool.createFileWave(loader, "ramp_wave.wav"));
        REQUIRE(wavePool.getFileWave("ramp_wave.wav") != nullptr);
    }

    pool.collectGarbage();
    REQUIRE(pool.getNumCachedFiles() == 0);
}

TEST_CASE("[Files] Synth::setPreloadSize reloads already-loaded regions when growing or shrinking")
{
    if (!sfz::config::useThreads)
        SKIP("Nothing streams without threads");

    sfz::Synth synth;
    synth.setPreloadSize(512);
    REQUIRE(synth.loadSfzString(testFile("preload_reload.sfz"), R"(
        <region> key=60 sample=looped_flute.wav offset=100
        <region> key=62 sample=looped_flute.wav
    )"));
    REQUIRE(synth.getNumPreloadedSamples() == 1);
    REQUIRE(synth.getRegionView(0)->sampleData->preloadedData.getNumFrames() == 512 + 100);
    REQUIRE(synth.getRegionView(0)->sampleData.get() == synth.getRegionView(1)->sampleData.get());

    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.noteOn(0, 60, 100);
    synth.renderBlock(buffer);
    const std::weak_ptr<FileData> firstData = synth.getRegionView(0)->sampleData;

    synth.setPreloadSize(2048);
    synth.renderBlock(buffer);
    const std::weak_ptr<FileData> secondData = synth.getRegionView(0)->sampleData;
    REQUIRE(synth.getNumPreloadedSamples() == 1);
    REQUIRE(synth.getRegionView(0)->sampleData->preloadedData.getNumFrames() == 2048 + 100);
    REQUIRE(synth.getRegionView(0)->sampleData.get() == synth.getRegionView(1)->sampleData.get());

    synth.setPreloadSize(256);
    synth.renderBlock(buffer);
    REQUIRE(synth.getNumPreloadedSamples() == 1);
    REQUIRE(synth.getRegionView(0)->sampleData->preloadedData.getNumFrames() == 256 + 100);
    REQUIRE(synth.getRegionView(0)->sampleData.get() == synth.getRegionView(1)->sampleData.get());

    // The note still reads the first data, which goes once the note has ended
    FilePool& filePool = synth.getResources().getFilePool();
    filePool.waitForBackgroundLoading();
    filePool.collectGarbage();
    REQUIRE(synth.getNumActiveVoices() == 1);
    REQUIRE(!firstData.expired());
    REQUIRE(secondData.expired());
    synth.allSoundOff();
    filePool.collectGarbage();
    REQUIRE(firstData.expired());
    REQUIRE(synth.getResources().getFilePool().getNumCachedFiles() == 1);
}

TEST_CASE("[Files] File wavetables are stored and shared on Region::waveData")
{
    sfz::Synth synth;
    REQUIRE(synth.loadSfzString(testFile("shared_wave.sfz"), R"(
        <region> key=60 sample=ramp_wave.wav oscillator=on
        <region> key=62 sample=ramp_wave.wav oscillator=on
    )"));

    const auto* r0 = synth.getRegionView(0);
    const auto* r1 = synth.getRegionView(1);
    REQUIRE(r0 != nullptr);
    REQUIRE(r1 != nullptr);
    REQUIRE(r0->waveData != nullptr);
    REQUIRE(r0->waveData.get() == r1->waveData.get());

    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.noteOn(0, 60, 100);
    synth.renderBlock(buffer);
    float peak = 0.0f;
    for (float s : buffer.getConstSpan(0))
        peak = std::max(peak, std::abs(s));

    REQUIRE(peak > 0.01f);
}
