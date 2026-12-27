// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "ApiHelpers.h"
#include <cmath>
#include <string>
#include <utility>
#include <vector>

using Catch::Approx;

namespace {

/// Plays regions whose sample is constant, so that the level is the gain
class Player {
public:
    explicit Player(const std::string& opcodes)
    {
        synth.addConstantSample("constant.wav", 1.0f);
        synth.load("<region> sample=constant.wav pitch_keytrack=0 " + opcodes);
    }

    float level(int key, int velocity)
    {
        synth.allSoundOff();
        synth.noteOn(0, key, velocity);
        return api::peak(synth.render());
    }

    api::Synth synth;
};

float fullLevel()
{
    static const float level = Player("amp_veltrack=0").level(60, 127);
    return level;
}

/// The gains for a sequence of keys, velocities or values of a controller
using Gains = std::vector<std::pair<int, float>>;

void requireKeyGains(const std::string& opcodes, const Gains& gains)
{
    Player player { opcodes };
    for (const auto& gain : gains) {
        CAPTURE( opcodes, gain.first );
        REQUIRE( player.level(gain.first, 127) / fullLevel() == Approx(gain.second).margin(1e-4) );
    }
}

void requireVelocityGains(const std::string& opcodes, const Gains& gains, float margin = 1e-4f)
{
    Player player { opcodes };
    for (const auto& gain : gains) {
        CAPTURE( opcodes, gain.first );
        REQUIRE( player.level(60, gain.first) / fullLevel() == Approx(gain.second).margin(margin) );
    }
}

void requireControllerGains(const std::string& opcodes, const Gains& gains)
{
    Player player { "amp_veltrack=0 " + opcodes };
    for (const auto& gain : gains) {
        CAPTURE( opcodes, gain.first );
        player.synth.cc(0, 24, gain.first);
        player.synth.render();
        REQUIRE( player.level(60, 127) / fullLevel() == Approx(gain.second).margin(1e-4) );
    }
}

} // namespace

TEST_CASE("[Region] Crossfade in on key", "[gain][crossfade]") // de30501e
{
    requireKeyGains("xfin_lokey=1 xfin_hikey=3", { { 1, 0.0f }, { 2, 0.70711f }, { 3, 1.0f } });
    requireKeyGains("xfin_lokey=1 xfin_hikey=5",
        { { 1, 0.0f }, { 2, 0.5f }, { 3, 0.70711f }, { 4, 0.86603f }, { 5, 1.0f }, { 6, 1.0f } });
    requireKeyGains("xfin_lokey=1 xfin_hikey=5 xf_keycurve=gain",
        { { 1, 0.0f }, { 2, 0.25f }, { 3, 0.5f }, { 4, 0.75f }, { 5, 1.0f } });
}

TEST_CASE("[Region] Crossfade out on key", "[gain][crossfade]") // de30501e
{
    requireKeyGains("xfout_lokey=51 xfout_hikey=55",
        { { 50, 1.0f }, { 51, 1.0f }, { 52, 0.86603f }, { 53, 0.70711f }, { 54, 0.5f }, { 55, 0.0f }, { 56, 0.0f } });
    requireKeyGains("xfout_lokey=51 xfout_hikey=55 xf_keycurve=gain",
        { { 50, 1.0f }, { 51, 1.0f }, { 52, 0.75f }, { 53, 0.5f }, { 54, 0.25f }, { 55, 0.0f }, { 56, 0.0f } });
}

TEST_CASE("[Region] Crossfade in on velocity", "[gain][crossfade][velocity]") // de30501e
{
    requireVelocityGains("amp_veltrack=0 xfin_lovel=20 xfin_hivel=24",
        { { 19, 0.0f }, { 20, 0.0f }, { 21, 0.5f }, { 22, 0.70711f }, { 23, 0.86603f }, { 24, 1.0f }, { 25, 1.0f } });
    requireVelocityGains("amp_veltrack=0 xfin_lovel=20 xfin_hivel=24 xf_velcurve=gain",
        { { 19, 0.0f }, { 20, 0.0f }, { 21, 0.25f }, { 22, 0.5f }, { 23, 0.75f }, { 24, 1.0f }, { 25, 1.0f } });
}

TEST_CASE("[Region] Crossfade out on vel", "[gain][crossfade]") // de30501e
{
    requireVelocityGains("amp_veltrack=0 xfout_lovel=51 xfout_hivel=55",
        { { 50, 1.0f }, { 51, 1.0f }, { 52, 0.86603f }, { 53, 0.70711f }, { 54, 0.5f }, { 55, 0.0f }, { 56, 0.0f } });
    requireVelocityGains("amp_veltrack=0 xfout_lovel=51 xfout_hivel=55 xf_velcurve=gain",
        { { 50, 1.0f }, { 51, 1.0f }, { 52, 0.75f }, { 53, 0.5f }, { 54, 0.25f }, { 55, 0.0f }, { 56, 0.0f } });
}

TEST_CASE("[Region] Crossfade in on CC", "[gain][cc][crossfade]") // de30501e
{
    requireControllerGains("xfin_locc24=20 xfin_hicc24=24",
        { { 19, 0.0f }, { 20, 0.0f }, { 21, 0.5f }, { 22, 0.70711f }, { 23, 0.86603f }, { 24, 1.0f }, { 25, 1.0f } });
    requireControllerGains("xfin_locc24=20 xfin_hicc24=24 xf_cccurve=gain",
        { { 19, 0.0f }, { 20, 0.0f }, { 21, 0.25f }, { 22, 0.5f }, { 23, 0.75f }, { 24, 1.0f }, { 25, 1.0f } });
}

TEST_CASE("[Region] Crossfade out on CC", "[gain][cc][crossfade]") // de30501e
{
    requireControllerGains("xfout_locc24=20 xfout_hicc24=24",
        { { 19, 1.0f }, { 20, 1.0f }, { 21, 0.86603f }, { 22, 0.70711f }, { 23, 0.5f }, { 24, 0.0f }, { 25, 0.0f } });
    requireControllerGains("xfout_locc24=20 xfout_hicc24=24 xf_cccurve=gain",
        { { 19, 1.0f }, { 20, 1.0f }, { 21, 0.75f }, { 22, 0.5f }, { 23, 0.25f }, { 24, 0.0f }, { 25, 0.0f } });
}

TEST_CASE("[Region] Velocity bug for extreme values", "[gain][velocity]") // a4df74a9
{
    // A note on with a velocity of 0 is a note off for the C API
    requireVelocityGains("amp_veltrack=0", { { 127, 1.0f }, { 1, 1.0f } });
    requireVelocityGains("amp_veltrack=100", { { 127, 1.0f }, { 1, 0.0001f } });
    requireVelocityGains("amp_veltrack=-100", { { 127, 0.0f }, { 1, 1.0f } });
}

TEST_CASE("[Region] velcurve", "[gain]") // #263
{
    requireVelocityGains("amp_velcurve_064=1",
        { { 1, 0.0156f }, { 32, 0.5f }, { 64, 1.0f }, { 96, 1.0f }, { 127, 1.0f } }, 1e-3f);
    requireVelocityGains("amp_velcurve_064=1 amp_veltrack=-100",
        { { 1, 0.9844f }, { 32, 0.5f }, { 64, 0.0f }, { 96, 0.0f }, { 127, 0.0f } }, 1e-3f);
    // The numbers with and without zeros in front
    requireVelocityGains("amp_velcurve_6=0.4 amp_velcurve_127=0.5 amp_velcurve_008=0.3 amp_velcurve_064=0.9",
        { { 6, 0.4f }, { 8, 0.3f }, { 64, 0.9f }, { 127, 0.5f } });
}

TEST_CASE("[Region] veltrack", "[gain]") // #371
{
    // Measured on ARIA, in dB
    struct Measure {
        int veltrack;
        Gains gains;
    };
    const std::vector<Measure> measures {
        { 25, { { 127, 0.0f }, { 96, -1.0f }, { 64, -1.8f }, { 32, -2.3f }, { 1, -2.5f } } },
        { 50, { { 127, 0.0f }, { 96, -2.1f }, { 64, -4.1f }, { 32, -5.5f }, { 1, -6.0f } } },
        { 75, { { 127, 0.0f }, { 96, -3.4f }, { 64, -7.2f }, { 32, -10.5f }, { 1, -12.0f } } },
        { 100, { { 127, 0.0f }, { 96, -4.9f }, { 64, -12.0f }, { 32, -24.0f }, { 1, -84.1f } } },
    };
    for (const Measure& measure : measures) {
        Player player { "amp_veltrack=" + std::to_string(measure.veltrack) };
        for (const auto& gain : measure.gains) {
            CAPTURE( measure.veltrack, gain.first );
            REQUIRE( 20.0f * std::log10(player.level(60, gain.first) / fullLevel()) == Approx(gain.second).margin(0.1) );
        }
    }
}

TEST_CASE("[Region] rt_decay", "[gain]") // 61d1f196
{
    const auto levelAfter = [](const std::string& opcodes) {
        api::Synth synth;
        synth.setSamplesPerBlock(480);
        synth.addConstantSample("constant.wav", 1.0f);
        synth.load("<region> sample=constant.wav key=60 amp_veltrack=0 rt_dead=on " + opcodes);
        synth.noteOn(0, 60, 127);
        synth.render(10); // 0.1 s
        synth.noteOff(0, 60);
        synth.render();
        return 20.0f * std::log10(api::peak(synth.render()) / fullLevel());
    };
    REQUIRE( levelAfter("trigger=release") == Approx(0.0f).margin(0.1) );
    REQUIRE( levelAfter("trigger=release rt_decay=10") == Approx(-1.0f).margin(0.1) );
    REQUIRE( levelAfter("trigger=release rt_decay=20") == Approx(-2.0f).margin(0.1) );
    // The other triggers ignore it
    REQUIRE( levelAfter("trigger=attack ampeg_release=10 rt_decay=20") > -0.5f );
}

TEST_CASE("[Region] Delay", "[gain]") // 4bce1dc0
{
    api::Synth synth { R"(
        <region> key=60 sample=*sine delay=10
        <region> key=61 sample=*sine delay=10 delay_random=10
    )" };
    const auto delay = [&synth](int key) {
        synth.allSoundOff();
        synth.render();
        synth.noteOn(0, key, 127);
        REQUIRE( synth.voiceSlots().size() == 1 );
        return synth.read<int32_t>("/voice" + std::to_string(synth.voiceSlots()[0]) + "/remaining_delay");
    };
    constexpr int seconds { api::Synth::sampleRate };
    REQUIRE( delay(60) == 10 * seconds );
    bool varies { false };
    for (int i = 0; i < 64; ++i) {
        const int randomDelay = delay(61);
        REQUIRE( randomDelay >= 10 * seconds );
        REQUIRE( randomDelay <= 20 * seconds );
        varies = varies || randomDelay != 10 * seconds;
    }
    REQUIRE( varies );
}

TEST_CASE("[Region] Offsets with CCs", "[gain][cc]") // #385
{
    Player player { "offset_cc4=255 offset=10" };
    const auto offset = [&player](int cc4) {
        player.synth.allSoundOff();
        player.synth.cc(0, 4, cc4);
        player.synth.render();
        player.synth.noteOn(0, 60, 127);
        return player.synth.read<int32_t>("/voice" + std::to_string(player.synth.voiceSlots().at(0)) + "/source_position");
    };
    REQUIRE( offset(0) == 10 );
    REQUIRE( offset(127) == 265 );
    REQUIRE( offset(100) == 210 );
    REQUIRE( offset(10) == 30 );
    REQUIRE( offset(0) == 10 );
}

TEST_CASE("[Region] Pitch variation with veltrack", "[gain][pitch]") // #461
{
    // The speed at which the voice reads its sample, in cents
    const auto cents = [](const std::string& opcodes, int velocity) {
        Player player { opcodes };
        player.synth.noteOn(0, 60, velocity);
        player.synth.render(10);
        const auto position = static_cast<float>(player.synth.readVoice<int32_t>("source_position"));
        return 1200.0f * std::log2(position / (10.0f * api::Synth::blockSize));
    };
    for (int velocity : { 1, 64, 127 })
        REQUIRE( cents("", velocity) == Approx(0.0f).margin(1.0) );

    REQUIRE( cents("pitch_veltrack=1200", 1) == Approx(1200.0f * 1 / 127).margin(1.0) );
    REQUIRE( cents("pitch_veltrack=1200", 64) == Approx(1200.0f * 64 / 127).margin(1.0) );
    REQUIRE( cents("pitch_veltrack=1200", 127) == Approx(1200.0f).margin(1.0) );
}

TEST_CASE("[Region] Default levels: unity master, -3dB at center pan", "[gain]") // #1357
{
    const auto centerPannedSinePeak = [](float legacyLevels) {
        api::Synth synth;
        synth.setOption("/legacy_levels", legacyLevels);
        synth.load("<control> set_cc7=127\n<region> sample=*sine key=69");
        synth.noteOn(0, 69, 127);
        synth.render(5);
        return api::peak(synth.render(5));
    };
    REQUIRE( centerPannedSinePeak(0.0f) == Approx(0.7071).margin(0.005) );
    REQUIRE( centerPannedSinePeak(1.0f) == Approx(0.9988).margin(0.005) );
}
