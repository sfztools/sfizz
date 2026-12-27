// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "ApiHelpers.h"
#include <string>
#include <vector>

// From #1403. The filters and the equalizers have a faster path when nothing
// changes their parameters within a block.

namespace {

// Four blocks of a note, after the controllers 20 to 22 are set
std::vector<float> renderNote(const std::string& sfz, int cc20 = 0, int cc21 = 0, int cc22 = 0)
{
    api::Synth synth { sfz };
    synth.cc(0, 20, cc20);
    synth.cc(0, 21, cc21);
    synth.cc(0, 22, cc22);
    synth.noteOn(0, 60, 100);
    const std::vector<float> output = synth.render(4);
    REQUIRE( api::allFinite(output) );
    REQUIRE( api::rms(output) > 0.0 );
    return output;
}

const std::string filter { R"(<region> sample=*saw key=60 fil_type=lpf_2p cutoff=1000 resonance=2 )" };
const std::string eq { R"(<region> sample=*saw key=60 eq1_type=peak eq1_frequency=2000 eq1_bandwidth=1 eq1_gain=6 )" };

} // namespace

TEST_CASE("[FilterEq] A modulation with a depth of zero does not change the filter", "[filter]")
{
    const auto modulated = renderNote(filter + "cutoff_oncc20=0 resonance_oncc21=0 fil_gain_oncc22=0", 64, 100, 32);
    REQUIRE( api::maxDifference(renderNote(filter), modulated) <= 1e-6f );
}

TEST_CASE("[FilterEq] A controller changes the filter", "[filter][cc]")
{
    const std::string sfz = filter + "cutoff_oncc20=2000";
    REQUIRE( api::maxDifference(renderNote(sfz, 0), renderNote(sfz, 127)) > 1e-4f );
}

TEST_CASE("[FilterEq] An envelope changes the filter within a block", "[filter]")
{
    const auto modulated = renderNote(filter + "eg1_cutoff=5000 eg1_time1=0.001 eg1_level1=1 eg1_time2=0.1 eg1_level2=0 eg1_sustain=2");
    REQUIRE( api::maxDifference(renderNote(filter), modulated) > 1e-4f );
}

TEST_CASE("[FilterEq] A modulation with a depth of zero does not change the equalizer", "[filter]")
{
    const auto modulated = renderNote(eq + "eq1_frequency_oncc20=0 eq1_bandwidth_oncc21=0 eq1_gain_oncc22=0", 64, 100, 32);
    REQUIRE( api::maxDifference(renderNote(eq), modulated) <= 1e-6f );
}

TEST_CASE("[FilterEq] A controller changes the equalizer", "[filter][cc]")
{
    const std::string sfz = eq + "eq1_gain_oncc20=12";
    REQUIRE( api::maxDifference(renderNote(sfz, 0), renderNote(sfz, 127)) > 1e-4f );
}

TEST_CASE("[FilterEq] An envelope changes the equalizer within a block", "[filter]")
{
    const auto modulated = renderNote(eq + "eg1_eq1gain=12 eg1_time1=0.001 eg1_level1=1 eg1_time2=0.1 eg1_level2=0 eg1_sustain=2");
    REQUIRE( api::maxDifference(renderNote(eq), modulated) > 1e-4f );
}

TEST_CASE("[FilterEq] A cutoff over 20 kHz has an effect at 96 kHz", "[filter]")
{
    // From #1495
    const auto render = [](const std::string& cutoff) {
        api::Synth synth;
        synth.setSampleRate(96000);
        synth.load("<region> sample=*saw key=60 fil_type=lpf_2p cutoff=" + cutoff);
        synth.noteOn(0, 60, 127);
        return synth.render();
    };

    const auto at20k = render("20000");
    REQUIRE( api::rms(at20k) > 0.0 );
    REQUIRE( at20k != render("30000") );
}
