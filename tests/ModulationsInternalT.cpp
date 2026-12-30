// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "sfizz/modulations/ModId.h"
#include "sfizz/modulations/ModKey.h"
#include "sfizz/ModifierHelpers.h"
#include "Catch.h"

TEST_CASE("[Modulations] Identifiers")
{
    // check that modulations are well defined as either source and target
    // and all targets have their default value defined

    sfz::ModIds::forEachSourceId([](sfz::ModId id)
    {
        REQUIRE(sfz::ModIds::isSource(id));
        REQUIRE(!sfz::ModIds::isTarget(id));
    });

    sfz::ModIds::forEachTargetId([](sfz::ModId id)
    {
        REQUIRE(sfz::ModIds::isTarget(id));
        REQUIRE(!sfz::ModIds::isSource(id));
    });
}

TEST_CASE("[Modulations] Flags")
{
    // check validity of modulation flags

    static auto* checkBasicFlags = +[](int flags)
    {
        REQUIRE(flags != sfz::kModFlagsInvalid);
        REQUIRE((bool(flags & sfz::kModIsPerCycle) +
                 bool(flags & sfz::kModIsPerVoice)) == 1);
    };
    static auto* checkSourceFlags = +[](int flags)
    {
        checkBasicFlags(flags);
        REQUIRE((bool(flags & sfz::kModIsAdditive) +
                 bool(flags & sfz::kModIsMultiplicative)) == 0);
    };
    static auto* checkTargetFlags = +[](int flags)
    {
        checkBasicFlags(flags);
        REQUIRE((bool(flags & sfz::kModIsAdditive) +
                 bool(flags & sfz::kModIsMultiplicative)) == 1);
    };

    sfz::ModIds::forEachSourceId([](sfz::ModId id)
    {
        checkSourceFlags(sfz::ModIds::flags(id));
    });

    sfz::ModIds::forEachTargetId([](sfz::ModId id)
    {
        checkTargetFlags(sfz::ModIds::flags(id));
    });
}

TEST_CASE("[Modulations] Display names")
{
    // check all modulations are implemented in `toString`

    sfz::ModIds::forEachSourceId([](sfz::ModId id)
    {
        REQUIRE(!sfz::ModKey(id).toString().empty());
    });

    sfz::ModIds::forEachTargetId([](sfz::ModId id)
    {
        REQUIRE(!sfz::ModKey(id).toString().empty());
    });
}

TEST_CASE("[Modulations] Source depth keys identify their connections")
{
    const NumericId<sfz::Region> region { 4 };

    SECTION("Volume depths use the source numbers")
    {
        const sfz::ModKey volume = sfz::ModKey::createNXYZ(sfz::ModId::Volume, region);
        const sfz::ModKey lfo3 = sfz::ModKey::createNXYZ(sfz::ModId::LFO, region, 2);
        const sfz::ModKey lfo4 = sfz::ModKey::createNXYZ(sfz::ModId::LFO, region, 3);
        const sfz::ModKey eg3 = sfz::ModKey::createNXYZ(sfz::ModId::Envelope, region, 2);
        const sfz::ModKey eg4 = sfz::ModKey::createNXYZ(sfz::ModId::Envelope, region, 3);
        const sfz::ModKey lfo3Depth = sfz::ModKey::getSourceDepthKey(lfo3, volume);
        const sfz::ModKey lfo4Depth = sfz::ModKey::getSourceDepthKey(lfo4, volume);
        const sfz::ModKey eg3Depth = sfz::ModKey::getSourceDepthKey(eg3, volume);
        const sfz::ModKey eg4Depth = sfz::ModKey::getSourceDepthKey(eg4, volume);
        CHECK(lfo3Depth == sfz::ModKey::createNXYZ(sfz::ModId::LFOVolumeDepth, region, 2));
        CHECK(lfo4Depth == sfz::ModKey::createNXYZ(sfz::ModId::LFOVolumeDepth, region, 3));
        CHECK(lfo3Depth != lfo4Depth);
        CHECK(eg3Depth == sfz::ModKey::createNXYZ(sfz::ModId::EGVolumeDepth, region, 2));
        CHECK(eg4Depth == sfz::ModKey::createNXYZ(sfz::ModId::EGVolumeDepth, region, 3));
        CHECK(eg3Depth != eg4Depth);
    }

    SECTION("All target families preserve the source and target indices")
    {
        const struct {
            sfz::ModId source;
            sfz::ModId target;
            sfz::ModId depth;
            bool indexedTarget;
        } tests[] {
            { sfz::ModId::LFO, sfz::ModId::Amplitude, sfz::ModId::LFOAmplitudeDepth, false },
            { sfz::ModId::LFO, sfz::ModId::Pan, sfz::ModId::LFOPanDepth, false },
            { sfz::ModId::LFO, sfz::ModId::Width, sfz::ModId::LFOWidthDepth, false },
            { sfz::ModId::LFO, sfz::ModId::Position, sfz::ModId::LFOPositionDepth, false },
            { sfz::ModId::LFO, sfz::ModId::Pitch, sfz::ModId::LFOPitchDepth, false },
            { sfz::ModId::LFO, sfz::ModId::Volume, sfz::ModId::LFOVolumeDepth, false },
            { sfz::ModId::LFO, sfz::ModId::FilCutoff, sfz::ModId::LFOFilCutoffDepth, true },
            { sfz::ModId::LFO, sfz::ModId::FilResonance, sfz::ModId::LFOFilResonanceDepth, true },
            { sfz::ModId::LFO, sfz::ModId::FilGain, sfz::ModId::LFOFilGainDepth, true },
            { sfz::ModId::LFO, sfz::ModId::EqGain, sfz::ModId::LFOEqGainDepth, true },
            { sfz::ModId::LFO, sfz::ModId::EqFrequency, sfz::ModId::LFOEqFrequencyDepth, true },
            { sfz::ModId::LFO, sfz::ModId::EqBandwidth, sfz::ModId::LFOEqBandwidthDepth, true },
            { sfz::ModId::Envelope, sfz::ModId::Amplitude, sfz::ModId::EGAmplitudeDepth, false },
            { sfz::ModId::Envelope, sfz::ModId::Pan, sfz::ModId::EGPanDepth, false },
            { sfz::ModId::Envelope, sfz::ModId::Width, sfz::ModId::EGWidthDepth, false },
            { sfz::ModId::Envelope, sfz::ModId::Position, sfz::ModId::EGPositionDepth, false },
            { sfz::ModId::Envelope, sfz::ModId::Pitch, sfz::ModId::EGPitchDepth, false },
            { sfz::ModId::Envelope, sfz::ModId::Volume, sfz::ModId::EGVolumeDepth, false },
            { sfz::ModId::Envelope, sfz::ModId::FilCutoff, sfz::ModId::EGFilCutoffDepth, true },
            { sfz::ModId::Envelope, sfz::ModId::FilResonance, sfz::ModId::EGFilResonanceDepth, true },
            { sfz::ModId::Envelope, sfz::ModId::FilGain, sfz::ModId::EGFilGainDepth, true },
            { sfz::ModId::Envelope, sfz::ModId::EqGain, sfz::ModId::EGEqGainDepth, true },
            { sfz::ModId::Envelope, sfz::ModId::EqFrequency, sfz::ModId::EGEqFrequencyDepth, true },
            { sfz::ModId::Envelope, sfz::ModId::EqBandwidth, sfz::ModId::EGEqBandwidthDepth, true },
            { sfz::ModId::Envelope, sfz::ModId::LFOFrequency, sfz::ModId::EGLFOFreqDepth, true },
        };
        for (const auto& test : tests) {
            CAPTURE( static_cast<int>(test.source), static_cast<int>(test.target) );
            const sfz::ModKey source = sfz::ModKey::createNXYZ(test.source, region, 2);
            const sfz::ModKey target = sfz::ModKey::createNXYZ(test.target, region, test.indexedTarget ? 4 : 0);
            const sfz::ModKey expected = sfz::ModKey::createNXYZ(test.depth, region, 2, test.indexedTarget ? 4 : 0);
            CHECK( sfz::ModKey::getSourceDepthKey(source, target) == expected );
        }
    }
}

TEST_CASE("[Modulations] Sample positions use nearest-integer rounding")
{
    CHECK(sfz::roundSamplePosition(3.5) == 4);
    CHECK(sfz::roundSamplePosition(3.51) == 4);
    CHECK(sfz::roundSamplePosition(7.51) == 8);
    CHECK(sfz::roundSamplePosition(112.0) == 112);
    CHECK(sfz::roundSamplePosition(114.292913) == 114);
    CHECK(sfz::roundSamplePosition(115.51) == 116);
    CHECK(sfz::roundSamplePosition(230.51) == 231);
    CHECK(sfz::roundSamplePosition(562.5) == 563);
}
