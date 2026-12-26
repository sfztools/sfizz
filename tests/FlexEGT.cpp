// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz


#include "sfizz/Synth.h"
#include "sfizz/Instrument.h"
#include "sfizz/AudioBuffer.h"
#include "sfizz/FlexEnvelope.h"
#include "sfizz/modulations/ModMatrix.h"
#include "Catch.h"
#include "TestHelpers.h"
#include <array>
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
