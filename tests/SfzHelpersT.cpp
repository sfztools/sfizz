// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Catch.h"
#include "sfizz/SfzHelpers.h"
#include <cmath>
#include <limits>
#include <set>

template<class F>
void checkAllCCs(const std::set<int>& validCCs, F&& check)
{
    for (int cc = 0; cc < sfz::config::numCCs; ++cc) {
        INFO("The number is " << cc);
        if (validCCs.find(cc) != validCCs.end())
            REQUIRE(check(cc));
        else
            REQUIRE_FALSE(check(cc));
    }
}

TEST_CASE("[CC] Extended CCs")
{
    std::set<int> supportedExtendedCCs { 128, 129, 130, 131, 132, 133, 134, 135, 136, 137, 140, 141};
    checkAllCCs(supportedExtendedCCs, sfz::isExtendedCC);
}

TEST_CASE("[CC] ARIA Extended CCs")
{
    std::set<int> supportedAriaExtendedCCs { 140, 141 };
    checkAllCCs(supportedAriaExtendedCCs, sfz::isAriaExtendedCC);
}

TEST_CASE("[CC] Per-Voice Extended CCs")
{
    std::set<int> perVoiceSupportedCCs { 131, 132, 133, 134, 135, 136, 137, 140, 141 };
    checkAllCCs(perVoiceSupportedCCs, sfz::ccModulationIsPerVoice);
}

TEST_CASE("[SfzHelpers] centsFactor handles extreme and non-finite inputs")
{
    REQUIRE(sfz::centsFactor(0.0f) == Approx(1.0f));
    REQUIRE(sfz::centsFactor(1200.0f) == Approx(2.0f));
    REQUIRE(sfz::centsFactor(-1200.0f) == Approx(0.5f));
    REQUIRE(sfz::centsFactor(12000.0f) == Approx(1024.0f));

    const float inf = std::numeric_limits<float>::infinity();
    const float nan = std::numeric_limits<float>::quiet_NaN();

    for (float cents : { 200000.0f, -200000.0f, 1e20f, -1e20f, inf, -inf, nan }) {
        const float ratio = sfz::centsFactor(cents);
        REQUIRE(std::isfinite(ratio));
        REQUIRE(ratio > 0.0f);
    }
    REQUIRE(sfz::centsFactor(nan) == Approx(1.0f));
}

