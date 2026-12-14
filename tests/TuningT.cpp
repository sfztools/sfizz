// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "sfizz/Tuning.h"
#include "sfizz/MathHelpers.h"
#include "sfizz/Filesystem.h"
#include "TestHelpers.h"
#include "Catch.h"
#include <chrono>
#include <fstream>

namespace {
void writeFile(const fs::path& path, const std::string& content)
{
    fs::ofstream stream(path);
    stream << content;
}
} // namespace

TEST_CASE("[Tuning] Default tuning")
{
    sfz::Tuning defaultTuning;

    for (int key = 0; key < 128; ++key)
        REQUIRE(defaultTuning.getFrequencyOfKey(key) == Approx(midiNoteFrequency(key)));
}

TEST_CASE("[Tuning] KBM load from string")
{
    sfz::Tuning tuning;

    // Standard KBM: 12-tone equal temperament, A4=440
    const std::string kbmText =
        "! Standard mapping\n"
        "12\n"
        "0\n"
        "127\n"
        "60\n"
        "69\n"
        "440.0\n"
        "12\n"
        "0\n1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n";

    REQUIRE(tuning.loadKbmString(kbmText));

    // A4 should be 440 Hz
    REQUIRE(tuning.getFrequencyOfKey(69) == Approx(440.0).margin(0.01));
    // C4 should be standard
    REQUIRE(tuning.getFrequencyOfKey(60) == Approx(midiNoteFrequency(60)).margin(0.01));
}

TEST_CASE("[Tuning] KBM with custom tuning frequency")
{
    sfz::Tuning tuning;

    // KBM with A4=432 Hz
    const std::string kbmText =
        "! A432 mapping\n"
        "12\n"
        "0\n"
        "127\n"
        "60\n"
        "69\n"
        "432.0\n"
        "12\n"
        "0\n1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n";

    REQUIRE(tuning.loadKbmString(kbmText));

    REQUIRE(tuning.getFrequencyOfKey(69) == Approx(432.0).margin(0.01));
}

TEST_CASE("[Tuning] KBM invalid string returns false")
{
    sfz::Tuning tuning;

    const std::string invalidKbm = "not a kbm file";
    REQUIRE_FALSE(tuning.loadKbmString(invalidKbm));

    // Should fall back to equal temperament
    REQUIRE(tuning.getFrequencyOfKey(69) == Approx(440.0).margin(0.01));
}

TEST_CASE("[Tuning] KBM with unmapped keys")
{
    sfz::Tuning tuning;

    // 12-tone mapping but keys 2, 5, 7, 10 are unmapped ('x')
    const std::string kbmText =
        "! Mapping with unmapped keys\n"
        "12\n"
        "0\n"
        "127\n"
        "60\n"
        "69\n"
        "440.0\n"
        "12\n"
        "0\n1\nx\n3\n4\nx\n6\nx\n8\n9\nx\n11\n";

    REQUIRE(tuning.loadKbmString(kbmText));

    // Mapped keys should have valid frequencies
    REQUIRE(tuning.isKeyMapped(60));  // C4 -> scale position 0
    REQUIRE(tuning.isKeyMapped(61));  // C#4 -> scale position 1
    REQUIRE(tuning.isKeyMapped(63));  // D#4 -> scale position 3
    REQUIRE(tuning.isKeyMapped(69));  // A4 -> tuned to 440 Hz

    // Unmapped keys should report as unmapped
    REQUIRE_FALSE(tuning.isKeyMapped(62));  // D4 -> x
    REQUIRE_FALSE(tuning.isKeyMapped(65));  // F4 -> x
    REQUIRE_FALSE(tuning.isKeyMapped(67));  // G4 -> x
    REQUIRE_FALSE(tuning.isKeyMapped(70));  // A#4 -> x

    // A4 should still be 440 Hz (tuning reference)
    REQUIRE(tuning.getFrequencyOfKey(69) == Approx(440.0).margin(0.01));
}

TEST_CASE("[Tuning] SCL and KBM combination")
{
    sfz::Tuning tuning;

    // Load a 7-tone scale (100 cents per step)
    const std::string sclText =
        "7-tone equal division of octave\n"
        "7\n"
        "100.0\n"
        "200.0\n"
        "300.0\n"
        "400.0\n"
        "500.0\n"
        "600.0\n"
        "700.0\n";

    REQUIRE(tuning.loadScalaString(sclText));

    // Load a KBM that maps 12 keys to the 7-tone scale
    const std::string kbmText =
        "! 7-tone mapping on 12 keys\n"
        "12\n"
        "0\n"
        "127\n"
        "60\n"
        "69\n"
        "440.0\n"
        "7\n"
        "0\n1\n2\n3\n4\n5\n6\n0\n1\n2\n3\n4\n";

    REQUIRE(tuning.loadKbmString(kbmText));

    // A4 (key 69) should be 440 Hz as specified in KBM
    REQUIRE(tuning.getFrequencyOfKey(69) == Approx(440.0).margin(0.01));

    // All 12 keys in range should be mapped
    for (int key = 60; key < 72; ++key)
        REQUIRE(tuning.isKeyMapped(key));
}

TEST_CASE("[Tuning] KBM overrides previous mapping")
{
    sfz::Tuning tuning;

    // First load standard mapping
    const std::string kbm1 =
        "! Standard\n"
        "12\n0\n127\n60\n69\n440.0\n12\n"
        "0\n1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n";
    REQUIRE(tuning.loadKbmString(kbm1));
    REQUIRE(tuning.getFrequencyOfKey(69) == Approx(440.0).margin(0.01));

    // Then override with A432
    const std::string kbm2 =
        "! A432\n"
        "12\n0\n127\n60\n69\n432.0\n12\n"
        "0\n1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n";
    REQUIRE(tuning.loadKbmString(kbm2));
    REQUIRE(tuning.getFrequencyOfKey(69) == Approx(432.0).margin(0.01));
}

TEST_CASE("[Tuning] Railsback disabled")
{
    auto tuning = sfz::StretchTuning::createRailsbackFromRatio(0.0f);
    for (int key = 0; key < 128; ++key)
        REQUIRE(tuning.getRatioForIntegralKey(key) == 1.0f);
}

TEST_CASE("[Tuning] Stretch integral == float")
{
    auto tuning = sfz::StretchTuning::createRailsbackFromRatio(0.25f);
    for (int key = 0; key < 128; ++key)
        REQUIRE(tuning.getRatioForIntegralKey(key) == tuning.getRatioForFractionalKey(static_cast<float>(key)));
}

TEST_CASE("[Tuning] Stretch definition points")
{
    SECTION("For 0.5f")
    {
        static constexpr float railsback[128] = {
            #include "sfizz/railsback/4-1.h"
        };
        auto tuning = sfz::StretchTuning::createRailsbackFromRatio(0.5f);
        for (int key = 0; key < 128; ++key)
            REQUIRE(tuning.getRatioForIntegralKey(key) == railsback[key]);
    }
    SECTION("For 1.0f")
    {
        static constexpr float railsback[128] = {
            #include "sfizz/railsback/4-2.h"
        };
        auto tuning = sfz::StretchTuning::createRailsbackFromRatio(1.0f);
        for (int key = 0; key < 128; ++key)
            REQUIRE(tuning.getRatioForIntegralKey(key) == railsback[key]);
    }

    SECTION("For 0.25f")
    {
        static constexpr float railsback[128] = {
            #include "sfizz/railsback/2-1.h"
        };
        auto tuning = sfz::StretchTuning::createRailsbackFromRatio(0.25f);
        for (int key = 0; key < 128; ++key)
            REQUIRE(tuning.getRatioForIntegralKey(key) == railsback[key]);
    }
}

TEST_CASE("[Tuning] Stretch interpolation bounds")
{
    SECTION("Between 0 and 0.25f")
    {
        static constexpr float bound1[128] = {
            #include "sfizz/railsback/2-1.h"
        };
        auto tuning = sfz::StretchTuning::createRailsbackFromRatio(0.1f);
        for (int key = 0; key < 128; ++key) {
            if (bound1[key] < 1.0f) {
                REQUIRE(tuning.getRatioForIntegralKey(key) >= bound1[key]);
                REQUIRE(tuning.getRatioForIntegralKey(key) <= 1.0f);
            } else {
                REQUIRE(tuning.getRatioForIntegralKey(key) <= bound1[key]);
                REQUIRE(tuning.getRatioForIntegralKey(key) >= 1.0f);
            }
        }
    }
    SECTION("Between 0.25f and 0.5f")
    {
        static constexpr float bound1[128] = {
            #include "sfizz/railsback/2-1.h"
        };
        static constexpr float bound2[128] = {
            #include "sfizz/railsback/4-1.h"
        };
        auto tuning = sfz::StretchTuning::createRailsbackFromRatio(0.3f);
        for (int key = 0; key < 128; ++key) {
            if (bound1[key] < bound2[key]) {
                REQUIRE(tuning.getRatioForIntegralKey(key) >= bound1[key]);
                REQUIRE(tuning.getRatioForIntegralKey(key) <= bound2[key]);
            } else {
                REQUIRE(tuning.getRatioForIntegralKey(key) <= bound1[key]);
                REQUIRE(tuning.getRatioForIntegralKey(key) >= bound2[key]);
            }
        }
    }
    SECTION("Between 0.5f and 1.0f")
    {
        static constexpr float bound1[128] = {
            #include "sfizz/railsback/4-1.h"
        };
        static constexpr float bound2[128] = {
            #include "sfizz/railsback/4-2.h"
        };
        auto tuning = sfz::StretchTuning::createRailsbackFromRatio(0.7f);
        for (int key = 0; key < 128; ++key) {
            if (bound1[key] < bound2[key]) {
                REQUIRE(tuning.getRatioForIntegralKey(key) >= bound1[key]);
                REQUIRE(tuning.getRatioForIntegralKey(key) <= bound2[key]);
            } else {
                REQUIRE(tuning.getRatioForIntegralKey(key) <= bound1[key]);
                REQUIRE(tuning.getRatioForIntegralKey(key) >= bound2[key]);
            }
        }
    }
}

TEST_CASE("[Tuning] KBM load from file")
{
    TempDir dir;
    const fs::path kbmPath = dir.path / "test.kbm";

    writeFile(kbmPath,
        "! Standard mapping from file\n"
        "12\n0\n127\n60\n69\n440.0\n12\n"
        "0\n1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n");

    sfz::Tuning tuning;
    REQUIRE(tuning.loadKbmFile(kbmPath));
    REQUIRE(tuning.getFrequencyOfKey(69) == Approx(440.0).margin(0.01));
}

TEST_CASE("[Tuning] KBM file not found returns false")
{
    sfz::Tuning tuning;
    REQUIRE_FALSE(tuning.loadKbmFile("/nonexistent/path/to/file.kbm"));
    // Should fall back to equal temperament
    REQUIRE(tuning.getFrequencyOfKey(69) == Approx(440.0).margin(0.01));
}

TEST_CASE("[Tuning] KBM shouldReloadKbm detects file change")
{
    TempDir dir;
    const fs::path kbmPath = dir.path / "reload.kbm";

    writeFile(kbmPath,
        "! A440\n"
        "12\n0\n127\n60\n69\n440.0\n12\n"
        "0\n1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n");

    sfz::Tuning tuning;
    REQUIRE(tuning.loadKbmFile(kbmPath));
    REQUIRE(tuning.getFrequencyOfKey(69) == Approx(440.0).margin(0.01));

    // No reload needed initially
    REQUIRE_FALSE(tuning.shouldReloadKbm());

    // Modify the file and bump mtime explicitly instead of sleeping
    const auto prevTime = fs::last_write_time(kbmPath);
    writeFile(kbmPath,
        "! A432\n"
        "12\n0\n127\n60\n69\n432.0\n12\n"
        "0\n1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n");
    fs::last_write_time(kbmPath, prevTime + std::chrono::seconds(2));

    // Now reload should be detected
    REQUIRE(tuning.shouldReloadKbm());

    // Reload and verify new frequency
    REQUIRE(tuning.loadKbmFile(kbmPath));
    REQUIRE(tuning.getFrequencyOfKey(69) == Approx(432.0).margin(0.01));

    // After reload, no further reload needed
    REQUIRE_FALSE(tuning.shouldReloadKbm());
}

TEST_CASE("[Tuning] shouldReloadKbm false when no file loaded")
{
    sfz::Tuning tuning;
    REQUIRE_FALSE(tuning.shouldReloadKbm());
}

TEST_CASE("[Tuning] Failed KBM load preserves loaded Scala scale")
{
    sfz::Tuning tuning;

    // 5-TET scale (240 cents per step)
    const std::string sclText =
        "5-TET\n"
        "5\n"
        "240.0\n"
        "480.0\n"
        "720.0\n"
        "960.0\n"
        "1200.0\n";
    REQUIRE(tuning.loadScalaString(sclText));
    const float expectedKey61 = tuning.getFrequencyOfKey(61);
    REQUIRE(expectedKey61 != Approx(midiNoteFrequency(61)).margin(1.0));

    REQUIRE_FALSE(tuning.loadKbmString("not a valid kbm"));
    REQUIRE(tuning.getFrequencyOfKey(61) == Approx(expectedKey61).margin(0.01));
}

TEST_CASE("[Tuning] Incompatible KBM catches TuningError and returns false")
{
    sfz::Tuning tuning;

    // Reference note 69 is unmapped ('x') and every key is unmapped -> Surge throws TuningError
    const std::string unmappedRefKbm =
        "! All unmapped\n"
        "12\n0\n127\n60\n69\n440.0\n12\n"
        "x\nx\nx\nx\nx\nx\nx\nx\nx\nx\nx\nx\n";
    REQUIRE_FALSE(tuning.loadKbmString(unmappedRefKbm));
    REQUIRE(tuning.isKeyMapped(69));
    REQUIRE(tuning.getFrequencyOfKey(69) == Approx(440.0).margin(0.01));
}

TEST_CASE("[Tuning] setTuningFrequency and setScalaRootKey override active KBM mapping")
{
    sfz::Tuning tuning;
    const std::string kbmText =
        "! Unmapped D4 with A4=440\n"
        "12\n0\n127\n60\n69\n440.0\n12\n"
        "0\n1\nx\n3\n4\n5\n6\n7\n8\n9\n10\n11\n";
    REQUIRE(tuning.loadKbmString(kbmText));
    REQUIRE_FALSE(tuning.isKeyMapped(62));

    // Even setting the same root key (60) must clear the custom KBM mapping
    tuning.setScalaRootKey(60);
    REQUIRE(tuning.isKeyMapped(62));
}

