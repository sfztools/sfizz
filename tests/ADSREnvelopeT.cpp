// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "sfizz/ADSREnvelope.h"
#include "sfizz/Curve.h"
#include "sfizz/RandomGenerators.h"
#include "TestHelpers.h"
#include "Catch.h"
#include <absl/algorithm/container.h>
#include <absl/types/span.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <string>
#include <vector>
using namespace Catch::literals;

namespace {

float shapeCurve(float x, float shape)
{
    if (shape == 0)
        return x;

    const double s = shape;
    return static_cast<float>(std::expm1(s * x) / std::expm1(s));
}

using ShapeMember = absl::optional<float> sfz::EGDescription::*;

ShapeMember shapeMember(size_t index)
{
    switch (index) {
    case 0: return &sfz::EGDescription::attackShape;
    case 1: return &sfz::EGDescription::decayShape;
    case 2: return &sfz::EGDescription::holdShape;
    case 3: return &sfz::EGDescription::releaseShape;
    default: return &sfz::EGDescription::sustainShape;
    }
}

sfz::EGDescription& egForPrefix(sfz::Region& region, size_t index)
{
    switch (index) {
    case 1: return *region.pitchEG;
    case 2: return *region.filterEG;
    default: return region.amplitudeEG;
    }
}

}

TEST_CASE("[ADSREnvelope] Basic state")
{
    sfz::RandomGenerators random;
    sfz::MidiState state { random };
    sfz::CurveSet curveSet;
    sfz::ADSREnvelope envelope { state };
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
    sfz::RandomGenerators random;
    sfz::MidiState state { random };
    sfz::CurveSet curveSet;
    sfz::ADSREnvelope envelope { state };
    sfz::Region region { 0 };
    region.amplitudeEG.attack = 0.02f;

    envelope.reset(region.amplitudeEG, region, curveSet, 0, 0.0f, 100.0f);
    std::array<float, 5> output;
    std::array<float, 5> expected { 0.5f, 1.0f, 1.0f, 1.0f, 1.0f };
    envelope.getBlock(absl::MakeSpan(output));
    REQUIRE(approxEqual<float>(output, expected));

    envelope.reset(region.amplitudeEG, region, curveSet, 0, 0.0f, 100.0f);
    absl::c_fill(output, -1.0f);
    envelope.getBlock(absl::MakeSpan(output));
    REQUIRE(approxEqual<float>(output, expected));
}

TEST_CASE("[ADSREnvelope] Reports constant blocks")
{
    sfz::RandomGenerators random;
    sfz::MidiState state { random };
    sfz::CurveSet curveSet;
    sfz::ADSREnvelope envelope { state };
    std::array<float, 5> output;
    // Done
    REQUIRE(envelope.getBlock(absl::MakeSpan(output)));

    sfz::Region region { 0 };
    region.amplitudeEG.attack = 0.02f;
    envelope.reset(region.amplitudeEG, region, curveSet, 0, 0.0f, 100.0f);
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
    sfz::RandomGenerators random;
    sfz::MidiState state { random };
    sfz::CurveSet curveSet;
    sfz::ADSREnvelope envelope { state };
    sfz::Region region { 0 };
    region.amplitudeEG.attack = 0.03f;

    envelope.reset(region.amplitudeEG, region, curveSet, 0, 0.0f, 100.0f);
    std::array<float, 5> output;
    std::array<float, 5> expected { 0.33333f, 0.66667f, 1.0f, 1.0f, 1.0f };
    envelope.getBlock(absl::MakeSpan(output));
    REQUIRE(approxEqual<float>(output, expected));

    envelope.reset(region.amplitudeEG, region, curveSet, 0, 0.0f, 100.0f);
    absl::c_fill(output, -1.0f);
    envelope.getBlock(absl::MakeSpan(output));
    REQUIRE(approxEqual<float>(output, expected));
}

TEST_CASE("[ADSREnvelope] Release")
{
    sfz::RandomGenerators random;
    sfz::MidiState state { random };
    sfz::CurveSet curveSet;
    sfz::ADSREnvelope envelope { state };
    sfz::Region region { 0 };
    region.amplitudeEG.attack = 0.02f;
    region.amplitudeEG.release = 0.04f;

    envelope.reset(region.amplitudeEG, region, curveSet, 0, 0.0f, 100.0f);
    envelope.startRelease(2);
    std::array<float, 8> output;
    std::array<float, 8> expected { 0.5f, 1.0f, 0.074990f, 0.0056235f, 0.00042171f, 3.1624e-05f, 2.5299e-05f, 1.8974e-05f };
    envelope.getBlock(absl::MakeSpan(output));
    REQUIRE(approxEqual<float>(output, expected));

    envelope.reset(region.amplitudeEG, region, curveSet, 0, 0.0f, 100.0f);
    envelope.startRelease(2);
    absl::c_fill(output, -1.0f);
    envelope.getBlock(absl::MakeSpan(output));
    REQUIRE(approxEqual<float>(output, expected));
}

TEST_CASE("[ADSREnvelope] Delay")
{
    sfz::RandomGenerators random;
    sfz::MidiState state { random };
    sfz::CurveSet curveSet;
    sfz::ADSREnvelope envelope { state };
    sfz::Region region { 0 };
    region.amplitudeEG.attack = 0.02f;
    region.amplitudeEG.release = 0.04f;
    region.amplitudeEG.delay = 0.02f;
    std::array<float, 10> output;
    envelope.reset(region.amplitudeEG, region, curveSet, 0, 0.0f, 100.0f);
    envelope.startRelease(4);
    std::array<float, 10> expected { 0.0f, 0.0f, 0.5f, 1.0f, 0.074990f, 0.0056235f, 0.00042171f, 3.1624e-05f, 2.5299e-05f, 1.8974e-05f };
    envelope.getBlock(absl::MakeSpan(output));
    REQUIRE(approxEqual<float>(output, expected));

    envelope.reset(region.amplitudeEG, region, curveSet, 0, 0.0f, 100.0f);
    envelope.startRelease(4);
    absl::c_fill(output, -1.0f);
    envelope.getBlock(absl::MakeSpan(output));
    REQUIRE(approxEqual<float>(output, expected));
}

TEST_CASE("[ADSREnvelope] Lower sustain")
{
    sfz::RandomGenerators random;
    sfz::MidiState state { random };
    sfz::CurveSet curveSet;
    sfz::ADSREnvelope envelope { state };
    sfz::Region region { 0 };
    region.amplitudeEG.attack = 0.02f;
    region.amplitudeEG.release = 0.04f;
    region.amplitudeEG.delay = 0.02f;
    region.amplitudeEG.sustain = 0.5f;
    std::array<float, 10> output;
    envelope.reset(region.amplitudeEG, region, curveSet, 0, 0.0f, 100.0f);
    std::array<float, 10> expected { 0.0f, 0.0f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f };
    envelope.getBlock(absl::MakeSpan(output));
    REQUIRE(approxEqual<float>(output, expected));

    envelope.reset(region.amplitudeEG, region, curveSet, 0, 0.0f, 100.0f);
    absl::c_fill(output, -1.0f);
    envelope.getBlock(absl::MakeSpan(output));
    REQUIRE(approxEqual<float>(output, expected));
}

TEST_CASE("[ADSREnvelope] Decay")
{
    sfz::RandomGenerators random;
    sfz::MidiState state { random };
    sfz::CurveSet curveSet;
    sfz::ADSREnvelope envelope { state };
    sfz::Region region { 0 };
    region.amplitudeEG.attack = 0.02f;
    region.amplitudeEG.release = 0.04f;
    region.amplitudeEG.delay = 0.02f;
    region.amplitudeEG.sustain = 0.5f;
    region.amplitudeEG.decay = 0.4f;
    std::array<float, 10> output;
    envelope.reset(region.amplitudeEG, region, curveSet, 0, 0.0f, 100.0f);
    std::array<float, 10> expected {
        0.0f, 0.0f, 0.5f, 0.771792f, 0.595663f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f
    };
    envelope.getBlock(absl::MakeSpan(output));
    REQUIRE(approxEqual<float>(output, expected));

    envelope.reset(region.amplitudeEG, region, curveSet, 0, 0.0f, 100.0f);
    absl::c_fill(output, -1.0f);
    envelope.getBlock(absl::MakeSpan(output));
    REQUIRE(approxEqual<float>(output, expected));
}

TEST_CASE("[ADSREnvelope] Hold")
{
    sfz::RandomGenerators random;
    sfz::MidiState state { random };
    sfz::CurveSet curveSet;
    sfz::ADSREnvelope envelope { state };
    sfz::Region region { 0 };
    region.amplitudeEG.attack = 0.02f;
    region.amplitudeEG.release = 0.04f;
    region.amplitudeEG.delay = 0.02f;
    region.amplitudeEG.sustain = 0.5f;
    region.amplitudeEG.decay = 0.02f;
    region.amplitudeEG.hold = 0.02f;
    std::array<float, 12> output;
    envelope.reset(region.amplitudeEG, region, curveSet, 0, 0.0f, 100.0f);
    std::array<float, 12> expected { 0.0f, 0.0f, 0.5f, 1.0f, 1.0f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f };
    envelope.getBlock(absl::MakeSpan(output));
    REQUIRE(approxEqual<float>(output, expected));

    envelope.reset(region.amplitudeEG, region, curveSet, 0, 0.0f, 100.0f);
    absl::c_fill(output, -1.0f);
    envelope.getBlock(absl::MakeSpan(output));
    REQUIRE(approxEqual<float>(output, expected));
}

TEST_CASE("[ADSREnvelope] Hold with release")
{
    sfz::RandomGenerators random;
    sfz::MidiState state { random };
    sfz::CurveSet curveSet;
    sfz::ADSREnvelope envelope { state };
    sfz::Region region { 0 };
    region.amplitudeEG.attack = 0.02f;
    region.amplitudeEG.release = 0.04f;
    region.amplitudeEG.delay = 0.02f;
    region.amplitudeEG.sustain = 0.5f;
    region.amplitudeEG.decay = 0.02f;
    region.amplitudeEG.hold = 0.02f;
    envelope.reset(region.amplitudeEG, region, curveSet, 0, 0.0f, 100.0f);
    envelope.startRelease(8);
    std::array<float, 15> output;
    std::array<float, 15> expected { 0.0f, 0.0f, 0.5f, 1.0f, 1.0f, 0.5f, 0.5f, 0.5f, 0.037495f, 0.0028118f, 0.00021085f, 0.00016868f, 0.00012651f, 8.4341e-05f, 4.2171e-05f };
    envelope.getBlock(absl::MakeSpan(output));

    REQUIRE(approxEqual<float>(output, expected));
    envelope.reset(region.amplitudeEG, region, curveSet, 0, 0.0f, 100.0f);
    envelope.startRelease(8);
    absl::c_fill(output, -1.0f);
    envelope.getBlock(absl::MakeSpan(output));
    REQUIRE(approxEqual<float>(output, expected));
}

TEST_CASE("[ADSREnvelope] Hold with release 2")
{
    sfz::RandomGenerators random;
    sfz::MidiState state { random };
    sfz::CurveSet curveSet;
    sfz::ADSREnvelope envelope { state };
    sfz::Region region { 0 };
    region.amplitudeEG.attack = 0.02f;
    region.amplitudeEG.release = 0.04f;
    region.amplitudeEG.delay = 0.02f;
    region.amplitudeEG.sustain = 0.5f;
    region.amplitudeEG.decay = 0.02f;
    region.amplitudeEG.hold = 0.02f;
    envelope.reset(region.amplitudeEG, region, curveSet, 0, 0.0f, 100.0f);
    envelope.startRelease(4);
    std::array<float, 15> output;
    std::array<float, 15> expected { 0.0f, 0.0f, 0.5f, 1.0f, 0.074990f, 0.0056235f, 0.00042171f, 3.1624e-05f, 2.5299e-05f, 1.8974e-05f, 1.2649e-05f, 6.3247e-06f, 0.0f, 0.0f, 0.0f };
    envelope.getBlock(absl::MakeSpan(output));
    REQUIRE(approxEqual<float>(output, expected));
    envelope.reset(region.amplitudeEG, region, curveSet, 0, 0.0f, 100.0f);
    envelope.startRelease(4);
    absl::c_fill(output, -1.0f);
    envelope.getBlock(absl::MakeSpan(output));
    REQUIRE(approxEqual<float>(output, expected));
}

TEST_CASE("[ADSREnvelope] Dynamic delay elapses and releases (issue #1261)")
{
    sfz::RandomGenerators random;
    sfz::MidiState state { random };
    sfz::CurveSet curveSet;
    sfz::ADSREnvelope envelope { state };
    sfz::Region region { 0 };
    region.amplitudeEG.delay = 0.5f;
    region.amplitudeEG.release = 0.05f;
    region.amplitudeEG.dynamic = true;
    const float sampleRate = 44100.0f;
    std::array<float, 512> output;
    envelope.reset(region.amplitudeEG, region, curveSet, 0, 1.0f, sampleRate);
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
    sfz::RandomGenerators random;
    sfz::MidiState state { random };
    sfz::CurveSet curveSet;
    sfz::ADSREnvelope envelope { state };
    sfz::Region region { 0 };
    region.amplitudeEG.hold = 0.1f;
    region.amplitudeEG.decay = 0.05f;
    region.amplitudeEG.sustain = 0.25f;
    region.amplitudeEG.dynamic = true;
    const float sampleRate = 48000.0f;
    std::array<float, 512> output;
    envelope.reset(region.amplitudeEG, region, curveSet, 0, 1.0f, sampleRate);

    // Hold is 4800 samples (~9.4 blocks); render ~0.5s (48 blocks) so hold and decay must complete
    for (int i = 0; i < 48; ++i)
        envelope.getBlock(absl::MakeSpan(output));

    REQUIRE(output.back() == Approx(0.25f).margin(1e-3f));
}

TEST_CASE("[ADSREnvelope] Segment shape opcodes parse and round-trip")
{
    const std::array<const char*, 3> prefixes { "ampeg_", "pitcheg_", "fileg_" };
    const std::array<const char*, 5> segments { "attack", "decay", "hold", "release", "sustain" };

    for (size_t prefixIndex = 0; prefixIndex < prefixes.size(); ++prefixIndex) {
        for (size_t segmentIndex = 0; segmentIndex < segments.size(); ++segmentIndex) {
            const std::string name = std::string(prefixes[prefixIndex]) + segments[segmentIndex] + "_shape";
            sfz::Region region { 0 };
            REQUIRE(region.parseOpcode({ name, "2.5" }) == sfz::Region::ParseResult::Ok);

            const ShapeMember member = shapeMember(segmentIndex);
            const sfz::EGDescription& eg = egForPrefix(region, prefixIndex);
            REQUIRE(eg.*member == absl::optional<float>(2.5f));

            std::vector<sfz::Opcode> opcodes;
            region.generateOpcodes(opcodes);
            sfz::Region copy { 0 };
            for (const sfz::Opcode& opcode : opcodes)
                REQUIRE(copy.parseOpcode(opcode) == sfz::Region::ParseResult::Ok);

            const sfz::EGDescription& copiedEg = egForPrefix(copy, prefixIndex);
            REQUIRE(copiedEg.*member == eg.*member);
        }
    }
}

TEST_CASE("[ADSREnvelope] Attack shapes")
{
    sfz::RandomGenerators random;
    sfz::MidiState state { random };
    sfz::CurveSet curveSet;
    sfz::ADSREnvelope envelope { state };
    sfz::Region region { 0 };
    region.amplitudeEG.attack = 0.5f;
    std::array<float, 4> output;

    for (const float shape : { -5.0f, -3.8f, -1.0f, 0.0f, 2.1f, 5.0f }) {
        INFO("shape " << shape);
        region.amplitudeEG.attackShape = shape;
        envelope.reset(region.amplitudeEG, region, curveSet, 0, 0.0f, 8.0f);
        envelope.getBlock(absl::MakeSpan(output));
        for (size_t i = 0; i < output.size(); ++i) {
            const float x = static_cast<float>(i + 1) / output.size();
            REQUIRE(output[i] == Approx(shapeCurve(x, shape)).margin(1e-5f));
        }
    }
}

TEST_CASE("[ADSREnvelope] Zero attack shape remains linear over long segments")
{
    sfz::RandomGenerators random;
    sfz::MidiState state { random };
    sfz::CurveSet curveSet;
    sfz::ADSREnvelope envelope { state };
    sfz::Region region { 0 };
    region.amplitudeEG.attack = 1.0f;
    region.amplitudeEG.attackShape = 0.0f;
    std::vector<float> output(48000);

    envelope.reset(region.amplitudeEG, region, curveSet, 0, 0.0f, 48000.0f);
    envelope.getBlock(absl::MakeSpan(output));
    for (const size_t index : { 0u, 12000u, 24000u, 36000u, 47999u }) {
        const float expected = static_cast<float>(index + 1) / output.size();
        REQUIRE(output[index] == Approx(expected).margin(1e-5f));
    }
}

TEST_CASE("[ADSREnvelope] Decay shapes")
{
    sfz::RandomGenerators random;
    sfz::MidiState state { random };
    sfz::CurveSet curveSet;
    sfz::ADSREnvelope envelope { state };
    sfz::Region region { 0 };
    region.amplitudeEG.hold = 0.125f;
    region.amplitudeEG.decay = 0.5f;
    region.amplitudeEG.sustain = 0.0f;
    std::array<float, 5> output;

    for (const float shape : { -5.0f, -3.8f, -1.0f, 0.0f, 2.1f, 5.0f }) {
        INFO("shape " << shape);
        region.amplitudeEG.decayShape = shape;
        envelope.reset(region.amplitudeEG, region, curveSet, 0, 0.0f, 8.0f);
        envelope.getBlock(absl::MakeSpan(output));
        REQUIRE(output[0] == 1.0f);
        for (size_t i = 1; i < 4; ++i) {
            const float x = static_cast<float>(i) / 4.0f;
            REQUIRE(output[i] == Approx(1.0f - shapeCurve(x, shape)).margin(1e-5f));
        }
        REQUIRE(output[4] == 0.0f);
    }
}

TEST_CASE("[ADSREnvelope] Release shapes")
{
    sfz::RandomGenerators random;
    sfz::MidiState state { random };
    sfz::CurveSet curveSet;
    sfz::ADSREnvelope envelope { state };
    sfz::Region region { 0 };
    region.amplitudeEG.hold = 0.125f;
    region.amplitudeEG.release = 0.5f;
    std::array<float, 1> peak;
    std::array<float, 4> output;

    for (const float shape : { -5.0f, -3.8f, -1.0f, 0.0f, 2.1f, 5.0f }) {
        INFO("shape " << shape);
        region.amplitudeEG.releaseShape = shape;
        envelope.reset(region.amplitudeEG, region, curveSet, 0, 0.0f, 8.0f);
        envelope.getBlock(absl::MakeSpan(peak));
        REQUIRE(peak[0] == 1.0f);
        envelope.startRelease(0);
        envelope.getBlock(absl::MakeSpan(output));
        for (size_t i = 0; i < 3; ++i) {
            const float x = static_cast<float>(i + 1) / 4.0f;
            REQUIRE(output[i] == Approx(1.0f - shapeCurve(x, shape)).margin(1e-5f));
        }
        REQUIRE(output[3] == 0.0f);
    }
}

TEST_CASE("[ADSREnvelope] Hold and sustain shapes preserve flat segments")
{
    sfz::RandomGenerators random;
    sfz::MidiState state { random };
    sfz::CurveSet curveSet;
    sfz::ADSREnvelope plain { state };
    sfz::ADSREnvelope shaped { state };
    sfz::Region plainRegion { 0 };
    sfz::Region shapedRegion { 0 };
    plainRegion.amplitudeEG.attack = shapedRegion.amplitudeEG.attack = 0.25f;
    plainRegion.amplitudeEG.hold = shapedRegion.amplitudeEG.hold = 0.25f;
    plainRegion.amplitudeEG.decay = shapedRegion.amplitudeEG.decay = 0.5f;
    plainRegion.amplitudeEG.sustain = shapedRegion.amplitudeEG.sustain = 0.5f;
    shapedRegion.amplitudeEG.holdShape = 5.0f;
    shapedRegion.amplitudeEG.sustainShape = -3.0f;
    std::array<float, 8> plainOutput;
    std::array<float, 8> shapedOutput;

    plain.reset(plainRegion.amplitudeEG, plainRegion, curveSet, 0, 0.0f, 8.0f);
    shaped.reset(shapedRegion.amplitudeEG, shapedRegion, curveSet, 0, 0.0f, 8.0f);
    plain.getBlock(absl::MakeSpan(plainOutput));
    shaped.getBlock(absl::MakeSpan(shapedOutput));
    REQUIRE(shapedOutput == plainOutput);

    plain.startRelease(0);
    shaped.startRelease(0);
    plain.getBlock(absl::MakeSpan(plainOutput));
    shaped.getBlock(absl::MakeSpan(shapedOutput));
    REQUIRE(shapedOutput == plainOutput);
}

TEST_CASE("[ADSREnvelope] Zero-length shaped segments finish")
{
    sfz::RandomGenerators random;
    sfz::MidiState state { random };
    sfz::CurveSet curveSet;
    sfz::ADSREnvelope envelope { state };
    sfz::Region region { 0 };
    region.amplitudeEG.attackShape = 5.0f;
    region.amplitudeEG.decayShape = -5.0f;
    region.amplitudeEG.releaseShape = 5.0f;
    region.amplitudeEG.sustain = 0.0f;
    std::array<float, 32> output;

    envelope.reset(region.amplitudeEG, region, curveSet, 0, 0.0f, 8.0f);
    envelope.getBlock(absl::MakeSpan(output));
    for (const float value : output)
        REQUIRE(std::isfinite(value));
    REQUIRE(!envelope.isSmoothing());
}

TEST_CASE("[ADSREnvelope] Zero release time is instant mute")
{
    sfz::RandomGenerators random;
    sfz::MidiState state { random };
    sfz::CurveSet curveSet;
    sfz::ADSREnvelope envelope { state };
    sfz::Region region { 0 };
    region.amplitudeEG.attack = 0.02f;
    region.amplitudeEG.release = 0.0f;
    std::array<float, 8> output;

    envelope.reset(region.amplitudeEG, region, curveSet, 0, 0.0f, 100.0f);
    envelope.startRelease(2);
    envelope.getBlock(absl::MakeSpan(output));

    // After the attack peak, the release must be immediate silence.
    REQUIRE(output[0] == 0.5f);
    REQUIRE(output[1] == 1.0f);
    for (size_t i = 2; i < output.size(); ++i)
        REQUIRE(output[i] == 0.0f);
    REQUIRE(!envelope.isSmoothing());
}

TEST_CASE("[ADSREnvelope] Default ampeg release matches reference engine")
{
    sfz::RandomGenerators random;
    sfz::MidiState state { random };
    sfz::CurveSet curveSet;
    sfz::ADSREnvelope envelope { state };
    sfz::Region region { 0 };

    // The region constructor sets amplitudeEG.release from Default::egRelease.
    REQUIRE(region.amplitudeEG.release == 0.03f);

    region.amplitudeEG.attack = 0.02f;
    std::array<float, 8> output;
    envelope.reset(region.amplitudeEG, region, curveSet, 0, 0.0f, 100.0f);
    envelope.startRelease(2);
    envelope.getBlock(absl::MakeSpan(output));

    // With release=0.03s at 100 Hz sample rate, the exponential rate is
    // exp(-10.3616 / (0.03 * 100)) = exp(-3.45387) ~= 0.031623.
    // After the attack peak at 1.0, the release decays from there.
    REQUIRE(output[0] == 0.5f);
    REQUIRE(output[1] == 1.0f);
    REQUIRE(output[2] == Approx(0.031623f).margin(1e-5f));
}
