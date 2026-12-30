// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// What the C API does not show: the sister voices, the age of the voices and the
// regions by number. The tests of the changed files need a file system. The
// other tests of the synth are in api/SynthT.cpp.

#include "sfizz/Synth.h"
#include "sfizz/AudioBuffer.h"
#include "sfizz/Region.h"
#include "sfizz/Layer.h"
#include "sfizz/Voice.h"
#include "sfizz/SisterVoiceRing.h"
#include "sfizz/Filesystem.h"
#include "sfizz/utility/NumericId.h"
#include "TestHelpers.h"
#include "Catch.h"
#include <chrono>
#include <string>

TEST_CASE("[Synth] Region by identifier")
{
    sfz::Synth synth;
    synth.loadSfzString("regionByIdentifier.sfz", R"(
        <region>sample=*sine
        <region>sample=*sine
        <region>sample=doesNotExist.wav
        <region>sample=*sine
        <region>sample=doesNotExist.wav
        <region>sample=*sine
    )");

    // The regions without their sample keep their number
    REQUIRE(synth.getNumRegions() == 6);
    for (int i = 0; i < 6; ++i) {
        REQUIRE(synth.getRegionView(i) != nullptr);
        REQUIRE(synth.getRegionView(i) == synth.getRegionById(NumericId<sfz::Region>{i}));
        REQUIRE(synth.getLayerView(i)->getIndex() == i);
        REQUIRE(synth.getRegionView(i)->disabled() == (i == 2 || i == 4));
    }
    REQUIRE(nullptr == synth.getRegionById(NumericId<sfz::Region>{6}));
    REQUIRE(nullptr == synth.getRegionById(NumericId<sfz::Region>{}));
}

TEST_CASE("[Synth] Sample modulation CC indices are bounds checked")
{
    const int invalidCC = sfz::config::numCCs;
    const int validCC = invalidCC - 1;
    const std::string invalid = std::to_string(invalidCC);
    const std::string valid = std::to_string(validCC);

    sfz::Synth synth;
    synth.loadSfzString(testFile("ccBounds.sfz"),
        "<region> sample=*sine delay_oncc" + invalid + "=1 delay_curvecc" + invalid + "=7 offset_oncc" + invalid + "=1 offset_curvecc" + invalid + "=7\n"
        "<region> sample=*sine delay_oncc" + valid + "=1 delay_curvecc" + valid + "=7 offset_oncc" + valid + "=1 offset_curvecc" + valid + "=7");
    REQUIRE(synth.getNumRegions() == 2);

    const sfz::Region* invalidRegion = synth.getRegionView(0);
    const sfz::Region* validRegion = synth.getRegionView(1);
    REQUIRE(invalidRegion != nullptr);
    REQUIRE(validRegion != nullptr);
    CHECK(invalidRegion->delayCC.empty());
    CHECK(invalidRegion->offsetCC.empty());
    REQUIRE(validRegion->delayCC.contains(validCC));
    REQUIRE(validRegion->offsetCC.contains(validCC));
    CHECK(validRegion->delayCC.getWithDefault(validCC).modifier == 1.0f);
    CHECK(validRegion->delayCC.getWithDefault(validCC).curve == 7);
    CHECK(validRegion->delayCC.getWithDefault(validCC).curveExplicit);
    CHECK(validRegion->offsetCC.getWithDefault(validCC).modifier == 1);
    CHECK(validRegion->offsetCC.getWithDefault(validCC).curve == 7);
    CHECK(validRegion->offsetCC.getWithDefault(validCC).curveExplicit);
}

TEST_CASE("[Synth] Sister voices")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("sister_voices.sfz"), R"(
        <region> key=61 sample=*sine
        <region> key=62 sample=*sine
        <region> key=62 sample=*sine
        <region> key=63 sample=*saw
        <region> key=63 sample=*saw
        <region> key=63 sample=*saw
    )");
    synth.noteOn(0, 61, 85);
    synth.renderBlock(buffer);
    REQUIRE( sfz::SisterVoiceRing::countSisterVoices(synth.getVoiceView(0)) == 1 );
    REQUIRE( synth.getVoiceView(0)->getNextSisterVoice() == synth.getVoiceView(0) );
    REQUIRE( synth.getVoiceView(0)->getPreviousSisterVoice() == synth.getVoiceView(0) );
    synth.noteOn(0, 62, 85);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 3 );
    REQUIRE( sfz::SisterVoiceRing::countSisterVoices(synth.getVoiceView(1)) == 2 );
    REQUIRE( synth.getVoiceView(1)->getNextSisterVoice() == synth.getVoiceView(2) );
    REQUIRE( synth.getVoiceView(1)->getPreviousSisterVoice() == synth.getVoiceView(2) );
    REQUIRE( sfz::SisterVoiceRing::countSisterVoices(synth.getVoiceView(2)) == 2 );
    REQUIRE( synth.getVoiceView(2)->getNextSisterVoice() == synth.getVoiceView(1) );
    REQUIRE( synth.getVoiceView(2)->getPreviousSisterVoice() == synth.getVoiceView(1) );
    synth.noteOn(0, 63, 85);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 6 );
    REQUIRE( sfz::SisterVoiceRing::countSisterVoices(synth.getVoiceView(3)) == 3 );
    REQUIRE( synth.getVoiceView(3)->getNextSisterVoice() == synth.getVoiceView(4) );
    REQUIRE( synth.getVoiceView(3)->getPreviousSisterVoice() == synth.getVoiceView(5) );
    REQUIRE( sfz::SisterVoiceRing::countSisterVoices(synth.getVoiceView(4)) == 3 );
    REQUIRE( synth.getVoiceView(4)->getNextSisterVoice() == synth.getVoiceView(5) );
    REQUIRE( synth.getVoiceView(4)->getPreviousSisterVoice() == synth.getVoiceView(3) );
    REQUIRE( sfz::SisterVoiceRing::countSisterVoices(synth.getVoiceView(5)) == 3 );
    REQUIRE( synth.getVoiceView(5)->getNextSisterVoice() == synth.getVoiceView(3) );
    REQUIRE( synth.getVoiceView(5)->getPreviousSisterVoice() == synth.getVoiceView(4) );
}

TEST_CASE("[Synth] The age of a voice starts at its trigger")
{
    constexpr int blockSize = 64;
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    REQUIRE(synth.loadSfzString(testFile("age.sfz"), "<region> sample=*sine"));
    synth.noteOn(10, 60, 127);
    for (int numBlocks = 1; numBlocks <= 5; ++numBlocks) {
        renderOneBlock(synth);
        REQUIRE(synth.getVoiceView(0)->getAge() == numBlocks * blockSize - 10);
    }
}

TEST_CASE("[Synth] Apply function on sisters")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("sister_voices.sfz"), R"(
        <region> key=63 sample=*saw
        <region> key=63 sample=*saw
        <region> key=63 sample=*saw
    )");
    synth.noteOn(0, 63, 85);
    synth.renderBlock(buffer);
    REQUIRE( sfz::SisterVoiceRing::countSisterVoices(synth.getVoiceView(0)) == 3 );
    float start = 1.0f;
    sfz::SisterVoiceRing::applyToRing(synth.getVoiceView(0), [&](const sfz::Voice* v) {
        start += static_cast<float>(v->getTriggerEvent().number);
    });
    REQUIRE( start == 1.0f + 3.0f * 63.0f );
}

TEST_CASE("[Synth] Sisters and off-by")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("sister_voices.sfz"), R"(
        <region> key=62 sample=*sine
        <group> group=1 off_by=2 <region> key=62 sample=*sine
        <group> group=2 <region> key=63 sample=*saw
    )");
    synth.noteOn(0, 62, 85);
    synth.renderBlock(buffer);
    REQUIRE( sfz::SisterVoiceRing::countSisterVoices(synth.getVoiceView(0)) == 2 );
    REQUIRE( synth.getNumActiveVoices() == 2 );
    synth.noteOn(0, 63, 85);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 3 );
    for (unsigned i = 0; i < 100; ++i)
        synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 2 );
    REQUIRE( sfz::SisterVoiceRing::countSisterVoices(synth.getVoiceView(0)) == 1 );
}

namespace {
void writeTestFile(const fs::path& path, const std::string& content)
{
    fs::ofstream stream(path);
    stream << content;
}
} // namespace

TEST_CASE("[Synth] shouldReloadFile detects SFZ file change")
{
    TempDir dir("sfizz_synth_test");
    const fs::path sfzPath = dir.path / "test.sfz";

    writeTestFile(sfzPath, "<region> sample=*sine key=60\n");

    sfz::Synth synth;
    synth.setSampleRate(44100.0f);
    synth.loadSfzFile(sfzPath);
    REQUIRE(synth.getNumRegions() == 1);

    // No reload needed initially
    REQUIRE_FALSE(synth.shouldReloadFile());

    // Modify the file and bump mtime explicitly instead of sleeping
    const auto prevTime = fs::last_write_time(sfzPath);
    writeTestFile(sfzPath, "<region> sample=*sine key=60\n<region> sample=*sine key=61\n");
    fs::last_write_time(sfzPath, prevTime + std::chrono::seconds(2));

    // Now reload should be detected
    REQUIRE(synth.shouldReloadFile());

    // After detection, reload the file
    synth.loadSfzFile(sfzPath);
    REQUIRE(synth.getNumRegions() == 2);

    // No further reload needed
    REQUIRE_FALSE(synth.shouldReloadFile());

    // Also verify changes to an #included file trigger shouldReloadFile()
    const fs::path incPath = dir.path / "included.sfz";
    writeTestFile(incPath, "<region> sample=*sine key=62\n");
    writeTestFile(sfzPath, "#include \"included.sfz\"\n");
    REQUIRE(synth.loadSfzFile(sfzPath));
    REQUIRE_FALSE(synth.shouldReloadFile());

    const auto prevIncTime = fs::last_write_time(incPath);
    writeTestFile(incPath, "<region> sample=*sine key=62\n<region> sample=*sine key=63\n");
    fs::last_write_time(incPath, prevIncTime + std::chrono::seconds(2));
    REQUIRE(synth.shouldReloadFile());
}

TEST_CASE("[Synth] loadKbmFile and shouldReloadKbm through Synth API")
{
    TempDir dir("sfizz_synth_test");
    const fs::path kbmPath = dir.path / "test.kbm";

    writeTestFile(kbmPath,
        "! A440\n"
        "12\n0\n127\n60\n69\n440.0\n12\n"
        "0\n1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n");

    sfz::Synth synth;
    REQUIRE(synth.loadKbmFile(kbmPath));
    REQUIRE_FALSE(synth.shouldReloadKbm());

    // Modify file and bump mtime explicitly instead of sleeping
    const auto prevTime = fs::last_write_time(kbmPath);
    writeTestFile(kbmPath,
        "! A432\n"
        "12\n0\n127\n60\n69\n432.0\n12\n"
        "0\n1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n");
    fs::last_write_time(kbmPath, prevTime + std::chrono::seconds(2));

    REQUIRE(synth.shouldReloadKbm());
}
