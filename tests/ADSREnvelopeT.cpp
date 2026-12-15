// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "sfizz/ADSREnvelope.h"
#include "sfizz/Curve.h"
#include "TestHelpers.h"
#include "Catch.h"
#include <absl/algorithm/container.h>
#include <absl/types/span.h>
#include <algorithm>
#include <array>
#include <iostream>
using namespace Catch::literals;

TEST_CASE("[ADSREnvelope] Basic state")
{
    sfz::MidiState state;
    sfz::CurveSet curveSet;
    sfz::ADSREnvelope envelope { state, curveSet };
    std::array<float, 5> output;
    std::array<float, 5> expected { 0.0, 0.0, 0.0, 0.0, 0.0 };
    envelope.getBlock(absl::MakeSpan(output));
    REQUIRE(approxEqual<float>(output, expected));

    absl::c_fill(output, -1.0f);
    envelope.getBlock(absl::MakeSpan(output));
    REQUIRE(approxEqual<float>(output, expected));
}

TEST_CASE("[ADSREnvelope] Attack")
{
    sfz::MidiState state;
    sfz::CurveSet curveSet;
    sfz::ADSREnvelope envelope { state, curveSet };
    sfz::Region region { 0 };
    region.amplitudeEG.attack = 0.02f;

    envelope.reset(region.amplitudeEG, region, 0, 0.0f, 100.0f);
    std::array<float, 5> output;
    std::array<float, 5> expected { 0.5f, 1.0f, 1.0f, 1.0f, 1.0f };
    envelope.getBlock(absl::MakeSpan(output));
    REQUIRE(approxEqual<float>(output, expected));

    envelope.reset(region.amplitudeEG, region, 0, 0.0f, 100.0f);
    absl::c_fill(output, -1.0f);
    envelope.getBlock(absl::MakeSpan(output));
    REQUIRE(approxEqual<float>(output, expected));
}

TEST_CASE("[ADSREnvelope] Reports constant blocks")
{
    sfz::MidiState state;
    sfz::CurveSet curveSet;
    sfz::ADSREnvelope envelope { state, curveSet };
    std::array<float, 5> output;
    // Done
    REQUIRE(envelope.getBlock(absl::MakeSpan(output)));

    sfz::Region region { 0 };
    region.amplitudeEG.attack = 0.02f;
    envelope.reset(region.amplitudeEG, region, 0, 0.0f, 100.0f);
    // Attack, then sustain
    REQUIRE(!envelope.getBlock(absl::MakeSpan(output)));
    // Sustain
    REQUIRE(envelope.getBlock(absl::MakeSpan(output)));
    REQUIRE(approxEqual<float>(output, { 1.0f, 1.0f, 1.0f, 1.0f, 1.0f }));
    // Release
    envelope.startRelease(0);
    REQUIRE(!envelope.getBlock(absl::MakeSpan(output)));
}

TEST_CASE("[ADSREnvelope] Attack again")
{
    sfz::MidiState state;
    sfz::CurveSet curveSet;
    sfz::ADSREnvelope envelope { state, curveSet };
    sfz::Region region { 0 };
    region.amplitudeEG.attack = 0.03f;

    envelope.reset(region.amplitudeEG, region, 0, 0.0f, 100.0f);
    std::array<float, 5> output;
    std::array<float, 5> expected { 0.33333f, 0.66667f, 1.0f, 1.0f, 1.0f };
    envelope.getBlock(absl::MakeSpan(output));
    REQUIRE(approxEqual<float>(output, expected));

    envelope.reset(region.amplitudeEG, region, 0, 0.0f, 100.0f);
    absl::c_fill(output, -1.0f);
    envelope.getBlock(absl::MakeSpan(output));
    REQUIRE(approxEqual<float>(output, expected));
}

TEST_CASE("[ADSREnvelope] Release")
{
    sfz::MidiState state;
    sfz::CurveSet curveSet;
    sfz::ADSREnvelope envelope { state, curveSet };
    sfz::Region region { 0 };
    region.amplitudeEG.attack = 0.02f;
    region.amplitudeEG.release = 0.04f;

    envelope.reset(region.amplitudeEG, region, 0, 0.0f, 100.0f);
    envelope.startRelease(2);
    std::array<float, 8> output;
    std::array<float, 8> expected { 0.5f, 1.0f, 0.105399f, 0.011109f, 0.00117088f, 0.00012341f, 9.87278e-05f, 7.40459e-05f };
    envelope.getBlock(absl::MakeSpan(output));
    REQUIRE(approxEqual<float>(output, expected));

    envelope.reset(region.amplitudeEG, region, 0, 0.0f, 100.0f);
    envelope.startRelease(2);
    absl::c_fill(output, -1.0f);
    envelope.getBlock(absl::MakeSpan(output));
    REQUIRE(approxEqual<float>(output, expected));
}

TEST_CASE("[ADSREnvelope] Delay")
{
    sfz::MidiState state;
    sfz::CurveSet curveSet;
    sfz::ADSREnvelope envelope { state, curveSet };
    sfz::Region region { 0 };
    region.amplitudeEG.attack = 0.02f;
    region.amplitudeEG.release = 0.04f;
    region.amplitudeEG.delay = 0.02f;
    std::array<float, 10> output;
    envelope.reset(region.amplitudeEG, region, 0, 0.0f, 100.0f);
    envelope.startRelease(4);
    std::array<float, 10> expected { 0.0f, 0.0f, 0.5f, 1.0f, 0.105399f, 0.011109f, 0.00117088f, 0.00012341f, 9.87278e-05f, 7.40459e-05f };
    envelope.getBlock(absl::MakeSpan(output));
    REQUIRE(approxEqual<float>(output, expected));

    envelope.reset(region.amplitudeEG, region, 0, 0.0f, 100.0f);
    envelope.startRelease(4);
    absl::c_fill(output, -1.0f);
    envelope.getBlock(absl::MakeSpan(output));
    REQUIRE(approxEqual<float>(output, expected));
}

TEST_CASE("[ADSREnvelope] Lower sustain")
{
    sfz::MidiState state;
    sfz::CurveSet curveSet;
    sfz::ADSREnvelope envelope { state, curveSet };
    sfz::Region region { 0 };
    region.amplitudeEG.attack = 0.02f;
    region.amplitudeEG.release = 0.04f;
    region.amplitudeEG.delay = 0.02f;
    region.amplitudeEG.sustain = 0.5f;
    std::array<float, 10> output;
    envelope.reset(region.amplitudeEG, region, 0, 0.0f, 100.0f);
    std::array<float, 10> expected { 0.0f, 0.0f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f };
    envelope.getBlock(absl::MakeSpan(output));
    REQUIRE(approxEqual<float>(output, expected));

    envelope.reset(region.amplitudeEG, region, 0, 0.0f, 100.0f);
    absl::c_fill(output, -1.0f);
    envelope.getBlock(absl::MakeSpan(output));
    REQUIRE(approxEqual<float>(output, expected));
}

TEST_CASE("[ADSREnvelope] Decay")
{
    sfz::MidiState state;
    sfz::CurveSet curveSet;
    sfz::ADSREnvelope envelope { state, curveSet };
    sfz::Region region { 0 };
    region.amplitudeEG.attack = 0.02f;
    region.amplitudeEG.release = 0.04f;
    region.amplitudeEG.delay = 0.02f;
    region.amplitudeEG.sustain = 0.5f;
    region.amplitudeEG.decay = 0.4f;
    std::array<float, 10> output;
    envelope.reset(region.amplitudeEG, region, 0, 0.0f, 100.0f);
    std::array<float, 10> expected {
        0.0f, 0.0f, 0.5f, 0.798516f, 0.637628f, 0.509156f, 0.5f, 0.5f, 0.5f, 0.5f
    };
    envelope.getBlock(absl::MakeSpan(output));
    REQUIRE(approxEqual<float>(output, expected));

    envelope.reset(region.amplitudeEG, region, 0, 0.0f, 100.0f);
    absl::c_fill(output, -1.0f);
    envelope.getBlock(absl::MakeSpan(output));
    REQUIRE(approxEqual<float>(output, expected));
}

TEST_CASE("[ADSREnvelope] Hold")
{
    sfz::MidiState state;
    sfz::CurveSet curveSet;
    sfz::ADSREnvelope envelope { state, curveSet };
    sfz::Region region { 0 };
    region.amplitudeEG.attack = 0.02f;
    region.amplitudeEG.release = 0.04f;
    region.amplitudeEG.delay = 0.02f;
    region.amplitudeEG.sustain = 0.5f;
    region.amplitudeEG.decay = 0.02f;
    region.amplitudeEG.hold = 0.02f;
    std::array<float, 12> output;
    envelope.reset(region.amplitudeEG, region, 0, 0.0f, 100.0f);
    std::array<float, 12> expected { 0.0f, 0.0f, 0.5f, 1.0f, 1.0f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f };
    envelope.getBlock(absl::MakeSpan(output));
    REQUIRE(approxEqual<float>(output, expected));

    envelope.reset(region.amplitudeEG, region, 0, 0.0f, 100.0f);
    absl::c_fill(output, -1.0f);
    envelope.getBlock(absl::MakeSpan(output));
    REQUIRE(approxEqual<float>(output, expected));
}

TEST_CASE("[ADSREnvelope] Hold with release")
{
    sfz::MidiState state;
    sfz::CurveSet curveSet;
    sfz::ADSREnvelope envelope { state, curveSet };
    sfz::Region region { 0 };
    region.amplitudeEG.attack = 0.02f;
    region.amplitudeEG.release = 0.04f;
    region.amplitudeEG.delay = 0.02f;
    region.amplitudeEG.sustain = 0.5f;
    region.amplitudeEG.decay = 0.02f;
    region.amplitudeEG.hold = 0.02f;
    envelope.reset(region.amplitudeEG, region, 0, 0.0f, 100.0f);
    envelope.startRelease(8);
    std::array<float, 15> output;
    std::array<float, 15> expected { 0.0f, 0.0f, 0.5f, 1.0f, 1.0f, 0.5f, 0.5f, 0.5f, 0.0526996f, 0.0055545f, 0.00058544f, 0.000468352f, 0.000351264f, 0.000234176f, 0.000117088f };
    envelope.getBlock(absl::MakeSpan(output));

    REQUIRE(approxEqual<float>(output, expected));
    envelope.reset(region.amplitudeEG, region, 0, 0.0f, 100.0f);
    envelope.startRelease(8);
    absl::c_fill(output, -1.0f);
    envelope.getBlock(absl::MakeSpan(output));
    REQUIRE(approxEqual<float>(output, expected));
}

TEST_CASE("[ADSREnvelope] Hold with release 2")
{
    sfz::MidiState state;
    sfz::CurveSet curveSet;
    sfz::ADSREnvelope envelope { state, curveSet };
    sfz::Region region { 0 };
    region.amplitudeEG.attack = 0.02f;
    region.amplitudeEG.release = 0.04f;
    region.amplitudeEG.delay = 0.02f;
    region.amplitudeEG.sustain = 0.5f;
    region.amplitudeEG.decay = 0.02f;
    region.amplitudeEG.hold = 0.02f;
    envelope.reset(region.amplitudeEG, region, 0, 0.0f, 100.0f);
    envelope.startRelease(4);
    std::array<float, 15> output;
    std::array<float, 15> expected { 0.0f, 0.0f, 0.5f, 1.0f, 0.105399f, 0.011109f, 0.00117088f, 0.00012341f, 9.87278e-05f, 7.40459e-05f, 4.93639e-05f, 2.4682e-05f, 0.0f, 0.0f, 0.0f };
    envelope.getBlock(absl::MakeSpan(output));
    REQUIRE(approxEqual<float>(output, expected));
    envelope.reset(region.amplitudeEG, region, 0, 0.0f, 100.0f);
    envelope.startRelease(4);
    absl::c_fill(output, -1.0f);
    envelope.getBlock(absl::MakeSpan(output));
    REQUIRE(approxEqual<float>(output, expected));
}

TEST_CASE("[ADSREnvelope] Dynamic delay elapses and releases (issue #1261)")
{
    sfz::MidiState state;
    sfz::CurveSet curveSet;
    sfz::ADSREnvelope envelope { state, curveSet };
    sfz::Region region { 0 };
    region.amplitudeEG.delay = 0.5f;
    region.amplitudeEG.release = 0.05f;
    region.amplitudeEG.dynamic = true;
    const float sampleRate = 44100.0f;
    std::array<float, 512> output;
    envelope.reset(region.amplitudeEG, region, 0, 1.0f, sampleRate);
    for (int i = 0; i < static_cast<int>(sampleRate / output.size()) + 1; ++i)
        envelope.getBlock(absl::MakeSpan(output));
    REQUIRE(envelope.getRemainingDelay() <= 0);
    REQUIRE(envelope.isSmoothing());
    envelope.startRelease(0);
    bool done = false;
    for (int i = 0; i < static_cast<int>(2 * sampleRate / output.size()); ++i) {
        envelope.getBlock(absl::MakeSpan(output));
        if (!envelope.isSmoothing()) {
            done = true;
            break;
        }
    }
    REQUIRE(done);
}

TEST_CASE("[ADSREnvelope] Dynamic hold elapses and decays to sustain")
{
    sfz::MidiState state;
    sfz::CurveSet curveSet;
    sfz::ADSREnvelope envelope { state, curveSet };
    sfz::Region region { 0 };
    region.amplitudeEG.hold = 0.1f;
    region.amplitudeEG.decay = 0.05f;
    region.amplitudeEG.sustain = 0.25f;
    region.amplitudeEG.dynamic = true;
    const float sampleRate = 48000.0f;
    std::array<float, 512> output;
    envelope.reset(region.amplitudeEG, region, 0, 1.0f, sampleRate);

    // Hold is 4800 samples (~9.4 blocks); render ~0.5s (48 blocks) so hold and decay must complete
    for (int i = 0; i < 48; ++i)
        envelope.getBlock(absl::MakeSpan(output));

    REQUIRE(output.back() == Approx(0.25f).margin(1e-3f));
}
