// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "sfizz/Tuning.h"
#include "sfizz/MathHelpers.h"
#include "Catch.h"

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


