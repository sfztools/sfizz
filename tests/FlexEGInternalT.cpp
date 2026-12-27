// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz


#include "sfizz/Synth.h"
#include "sfizz/Instrument.h"
#include "sfizz/FlexEnvelope.h"
#include "TestHelpers.h"
#include "Catch.h"
#include <algorithm>
#include <vector>
using namespace Catch::literals;
using namespace sfz::literals;

TEST_CASE("[FlexEG] Advancing an envelope leaves it where processing it would")
{
    // A modulation which nobody reads moves its envelope on with advance():
    // once read again, the envelope must give what it would have if it had
    // run all along, bit for bit.
    const double sampleRate = 1000.0;
    const size_t blockSize = 64;
    const size_t numBlocks = 40;
    const size_t numSkipped = 13;

    sfz::Synth synth;
    sfz::Resources& resources = synth.getResources();
    REQUIRE(synth.loadSfzString(testFilesDir(), R"(
        <region> sample=*sine
        eg1_time1=0.01 eg1_level1=0.5
        eg1_time2=0.02 eg1_level2=1.0
        eg1_time3=0.03 eg1_level3=0.7 eg1_sustain=3
        eg1_time4=0.04 eg1_level4=0.0
        eg2_time1=0.0 eg2_level1=1.0
        eg2_time2=0.005 eg2_level2=0.2
        eg2_time3=0.1 eg2_level3=0.9 eg2_sustain=2
        eg2_time4=0.05 eg2_level4=0.0
        eg3_time1=0.02 eg3_level1=0.3 eg3_shape1=2
        eg3_time2=0.02 eg3_level2=0.8 eg3_shape2=-1
        eg3_time3=0.02 eg3_level3=0.0
    )"));
    REQUIRE(synth.getNumRegions() == 1);

    const std::vector<sfz::FlexEGDescription>& descs = synth.getRegionView(0)->flexEGs;
    REQUIRE(descs.size() == 3);

    for (size_t e = 0; e < descs.size(); ++e) {
        CAPTURE(e);
        // releaseBlock: -1 is no release, otherwise the skipped block during
        // which the release comes in
        for (int releaseBlock = -1; releaseBlock < 2; ++releaseBlock) {
            CAPTURE(releaseBlock);
            sfz::FlexEnvelope processed(resources.getMidiState());
            sfz::FlexEnvelope advanced(resources.getMidiState());
            for (sfz::FlexEnvelope* eg : { &processed, &advanced }) {
                eg->setSampleRate(sampleRate);
                eg->configure(&descs[e], synth.getInstrument().curves);
                eg->start(0);
            }

            std::vector<float> expected(blockSize), actual(blockSize);
            for (size_t b = 0; b < numBlocks; ++b) {
                CAPTURE(b);
                if (b == static_cast<size_t>(releaseBlock)) {
                    processed.release(blockSize / 2);
                    advanced.release(blockSize / 2);
                }

                processed.process(absl::MakeSpan(expected));
                if (b < numSkipped) {
                    REQUIRE(advanced.advance(blockSize));
                    continue;
                }

                advanced.process(absl::MakeSpan(actual));
                REQUIRE(actual == expected);
            }
        }
    }
}

TEST_CASE("[FlexEG] Advancing an envelope with a trigger delay")
{
    // The initial delay folds into the advance like process() skips it.
    const double sampleRate = 1000.0;
    const size_t blockSize = 64;
    const size_t numBlocks = 20;
    const size_t numSkipped = 7;

    sfz::Synth synth;
    sfz::Resources& resources = synth.getResources();
    REQUIRE(synth.loadSfzString(testFilesDir(), R"(
        <region> sample=*sine
        eg1_time1=0.01 eg1_level1=0.5
        eg1_time2=0.02 eg1_level2=1.0
        eg1_time3=0.03 eg1_level3=0.0
    )"));
    REQUIRE(synth.getNumRegions() == 1);

    const sfz::FlexEGDescription& desc = synth.getRegionView(0)->flexEGs[0];

    sfz::FlexEnvelope processed(resources.getMidiState());
    sfz::FlexEnvelope advanced(resources.getMidiState());
    for (sfz::FlexEnvelope* eg : { &processed, &advanced }) {
        eg->setSampleRate(sampleRate);
        eg->configure(&desc, synth.getInstrument().curves);
        eg->start(blockSize / 2); // trigger delay of half a block
    }

    std::vector<float> expected(blockSize), actual(blockSize);
    for (size_t b = 0; b < numBlocks; ++b) {
        CAPTURE(b);
        processed.process(absl::MakeSpan(expected));
        if (b < numSkipped) {
            REQUIRE(advanced.advance(blockSize));
            continue;
        }

        advanced.process(absl::MakeSpan(actual));
        REQUIRE(actual == expected);
    }
}

TEST_CASE("[FlexEG] Advancing a dynamic envelope declines")
{
    // A dynamic envelope re-reads its parameters from the MIDI state within
    // the block: advance() refuses and the caller processes the cycle.
    const double sampleRate = 1000.0;
    const size_t blockSize = 64;

    sfz::Synth synth;
    sfz::Resources& resources = synth.getResources();
    REQUIRE(synth.loadSfzString(testFilesDir(), R"(
        <region> sample=*sine
        eg1_dynamic=1
        eg1_time1=0.01 eg1_level1=0.5
        eg1_time2=0.02 eg1_level2=1.0
    )"));
    REQUIRE(synth.getNumRegions() == 1);

    const sfz::FlexEGDescription& desc = synth.getRegionView(0)->flexEGs[0];
    REQUIRE(desc.dynamic);

    sfz::FlexEnvelope envelope(resources.getMidiState());
    envelope.setSampleRate(sampleRate);
    envelope.configure(&desc, synth.getInstrument().curves);
    envelope.start(0);

    REQUIRE(!envelope.advance(blockSize));
}

TEST_CASE("[FlexEG] Reports constant blocks")
{
    const double sampleRate = 1000.0;
    const size_t blockSize = 64;

    sfz::Synth synth;
    sfz::Resources& resources = synth.getResources();
    REQUIRE(synth.loadSfzString(testFilesDir(), R"(
        <region> sample=*sine
        eg1_time0=0 eg1_level0=-1
        eg1_time1=0 eg1_level1=0.25 eg1_sustain=1
        eg1_time2=0.1 eg1_level2=0
        eg2_time0=0 eg2_level0=-1
        eg2_time1=0 eg2_level1=0.25 eg2_time1_oncc20=0.2 eg2_sustain=1
        eg2_time2=0.1 eg2_level2=0
    )"));
    REQUIRE(synth.getNumRegions() == 1);
    const std::vector<sfz::FlexEGDescription>& descs = synth.getRegionView(0)->flexEGs;
    REQUIRE(descs.size() == 2);

    std::vector<float> output(blockSize);
    const auto allEqual = [&output](float value) {
        return std::all_of(output.begin(), output.end(), [value](float x) { return x == value; });
    };

    sfz::FlexEnvelope envelope(resources.getMidiState());
    envelope.setSampleRate(sampleRate);

    SECTION("Sustain, release and end")
    {
        envelope.configure(&descs[0], synth.getInstrument().curves);
        envelope.start(0);
        for (int i = 0; i < 4; ++i) {
            REQUIRE(envelope.process(absl::MakeSpan(output)));
            REQUIRE(allEqual(0.25f));
        }

        // The release starts within the block, then takes 100 frames
        envelope.release(blockSize / 2);
        REQUIRE(!envelope.process(absl::MakeSpan(output)));
        REQUIRE(output[blockSize / 2 - 1] == 0.25f);
        REQUIRE(output[blockSize / 2] < 0.25f);
        REQUIRE(!envelope.process(absl::MakeSpan(output)));
        REQUIRE(!envelope.process(absl::MakeSpan(output)));
        REQUIRE(envelope.isFinished());
        REQUIRE(envelope.process(absl::MakeSpan(output)));
        REQUIRE(allEqual(0.0f));
    }

    SECTION("Trigger delay")
    {
        envelope.configure(&descs[0], synth.getInstrument().curves);
        envelope.start(blockSize + blockSize / 2);
        REQUIRE(envelope.process(absl::MakeSpan(output)));
        REQUIRE(allEqual(0.0f));
        REQUIRE(!envelope.process(absl::MakeSpan(output)));
        REQUIRE(output[0] == 0.0f);
        REQUIRE(output[blockSize - 1] == 0.25f);
        REQUIRE(envelope.process(absl::MakeSpan(output)));
        REQUIRE(allEqual(0.25f));
    }

    SECTION("Moving to the sustain")
    {
        // A glide of 200 frames, which ends in the fourth block
        resources.getMidiState().ccEvent(0, 20, 1.0f);
        envelope.configure(&descs[1], synth.getInstrument().curves);
        envelope.start(0);
        for (int i = 0; i < 4; ++i) {
            REQUIRE(!envelope.process(absl::MakeSpan(output)));
            REQUIRE(output.front() < output.back());
        }

        REQUIRE(output.back() == 0.25f);
        REQUIRE(envelope.process(absl::MakeSpan(output)));
        REQUIRE(allEqual(0.25f));
    }
}

TEST_CASE("[FlexEG] A dynamic envelope is constant until a CC moves it")
{
    const size_t blockSize = 1024;

    sfz::Synth synth;
    sfz::MidiState& state = synth.getResources().getMidiState();
    REQUIRE(synth.loadSfzString(testFilesDir(), R"(
        <region> sample=*sine
        eg1_dynamic=1
        eg1_time1=0 eg1_level1=0.25 eg1_level1_oncc20=0.5 eg1_sustain=1
    )"));
    REQUIRE(synth.getNumRegions() == 1);

    sfz::FlexEnvelope envelope(state);
    envelope.setSampleRate(48000.0);
    envelope.configure(&synth.getRegionView(0)->flexEGs[0], synth.getInstrument().curves);
    envelope.start(0);

    std::vector<float> output(blockSize);
    REQUIRE(envelope.process(absl::MakeSpan(output)));
    REQUIRE(output.front() == 0.25f);
    REQUIRE(output.back() == 0.25f);

    state.ccEvent(blockSize / 2, 20, 1.0f);
    REQUIRE(!envelope.process(absl::MakeSpan(output)));
    REQUIRE(output.front() == 0.25f);
    REQUIRE(output.back() == 0.75f);
}
