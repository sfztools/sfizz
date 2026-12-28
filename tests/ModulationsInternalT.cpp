// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "sfizz/modulations/ModId.h"
#include "sfizz/modulations/ModKey.h"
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
    const sfz::ModKey volume = sfz::ModKey::createNXYZ(sfz::ModId::Volume, region);
    const sfz::ModKey lfo3 = sfz::ModKey::createNXYZ(sfz::ModId::LFO, region, 2);
    const sfz::ModKey lfo4 = sfz::ModKey::createNXYZ(sfz::ModId::LFO, region, 3);

    SECTION("LFO volume depths use the source numbers")
    {
        const sfz::ModKey lfo3Depth = sfz::ModKey::getSourceDepthKey(lfo3, volume);
        const sfz::ModKey lfo4Depth = sfz::ModKey::getSourceDepthKey(lfo4, volume);
        CHECK(lfo3Depth == sfz::ModKey::createNXYZ(sfz::ModId::LFOVolumeDepth, region, 2));
        CHECK(lfo4Depth == sfz::ModKey::createNXYZ(sfz::ModId::LFOVolumeDepth, region, 3));
        CHECK(lfo3Depth != lfo4Depth);
    }

    SECTION("LFO indexed targets keep their target indices")
    {
        const sfz::ModKey filter2 = sfz::ModKey::createNXYZ(sfz::ModId::FilCutoff, region, 1);
        const sfz::ModKey eq3 = sfz::ModKey::createNXYZ(sfz::ModId::EqGain, region, 2);
        CHECK(sfz::ModKey::getSourceDepthKey(lfo3, filter2)
            == sfz::ModKey::createNXYZ(sfz::ModId::LFOFilCutoffDepth, region, 2, 1));
        CHECK(sfz::ModKey::getSourceDepthKey(lfo4, eq3)
            == sfz::ModKey::createNXYZ(sfz::ModId::LFOEqGainDepth, region, 3, 2));
    }

    const sfz::ModKey eg3 = sfz::ModKey::createNXYZ(sfz::ModId::Envelope, region, 2);
    const sfz::ModKey eg4 = sfz::ModKey::createNXYZ(sfz::ModId::Envelope, region, 3);

    SECTION("EG volume depths use the source numbers")
    {
        const sfz::ModKey eg3Depth = sfz::ModKey::getSourceDepthKey(eg3, volume);
        const sfz::ModKey eg4Depth = sfz::ModKey::getSourceDepthKey(eg4, volume);
        CHECK(eg3Depth == sfz::ModKey::createNXYZ(sfz::ModId::EGVolumeDepth, region, 2));
        CHECK(eg4Depth == sfz::ModKey::createNXYZ(sfz::ModId::EGVolumeDepth, region, 3));
        CHECK(eg3Depth != eg4Depth);
    }

    SECTION("EG indexed targets keep their target indices")
    {
        const sfz::ModKey filter2 = sfz::ModKey::createNXYZ(sfz::ModId::FilCutoff, region, 1);
        const sfz::ModKey eq3 = sfz::ModKey::createNXYZ(sfz::ModId::EqGain, region, 2);
        const sfz::ModKey lfo5 = sfz::ModKey::createNXYZ(sfz::ModId::LFOFrequency, region, 4);
        CHECK(sfz::ModKey::getSourceDepthKey(eg3, filter2)
            == sfz::ModKey::createNXYZ(sfz::ModId::EGFilCutoffDepth, region, 2, 1));
        CHECK(sfz::ModKey::getSourceDepthKey(eg4, eq3)
            == sfz::ModKey::createNXYZ(sfz::ModId::EGEqGainDepth, region, 3, 2));
        CHECK(sfz::ModKey::getSourceDepthKey(eg3, lfo5)
            == sfz::ModKey::createNXYZ(sfz::ModId::EGLFOFreqDepth, region, 2, 4));
    }
}
