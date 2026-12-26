// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// The routing of the effect buses, and the loading of the ARIA effects. A gain
// of 6 dB on a constant sample shows which effects the sound goes through.

#include "ApiHelpers.h"
#include <string>
#include <vector>

namespace {

// The level on the left of each stereo output, relative to the sample without
// any effect
std::vector<float> levels(api::Synth& synth, int numOutputs = 1)
{
    constexpr int numFrames = api::Synth::blockSize;
    std::vector<std::vector<float>> output(2 * numOutputs, std::vector<float>(numFrames));
    std::vector<float*> channels;
    for (auto& channel : output)
        channels.push_back(channel.data());

    synth.allSoundOff();
    synth.noteOn(0, 60, 127);
    sfizz_render_block(synth.get(), channels.data(), 2 * numOutputs, numFrames);
    std::vector<float> levels;
    for (int i = 0; i < numOutputs; ++i)
        levels.push_back(output[2 * i].back());

    return levels;
}

class Routing {
public:
    Routing()
    {
        synth_.addConstantSample("constant.wav", 1.0f);
    }

    // Checks the level of each output for a file; "6dB" doubles the sound
    void check(const std::string& sfz, const std::vector<float>& expected)
    {
        INFO(sfz);
        synth_.load("<global> sample=constant.wav <region> amp_veltrack=0");
        const float dry = levels(synth_).front();
        REQUIRE(dry > 0.1f);
        synth_.load("<global> sample=constant.wav amp_veltrack=0 " + sfz);
        const auto found = levels(synth_, static_cast<int>(expected.size()));
        for (size_t i = 0; i < expected.size(); ++i) {
            INFO("Output " << i);
            CHECK(found[i] / dry == Approx(expected[i]).margin(0.001));
        }
    }

private:
    api::Synth synth_;
};

const std::string doubled = " type=gain gain=6.0206";
const std::string quadrupled = " type=gain gain=12.0412";

const std::vector<std::string> mdaTypes = {
    "Ambience", "Bandisto", "BeatBox", "Combo", "Degrade", "Delay", "DeEss", "Detune", "Dither", "DubDelay",
    "Dynamics", "Envelope", "Image", "Leslie", "Limiter", "Loudness", "MultiBand", "Overdrive", "RePsycho",
    "RezFilter", "RingMod", "RoundPan", "Shepard", "Splitter", "Stereo", "SubSynth", "ThruZero", "Tracker",
    "Transient",
};

void append(std::vector<float>& output, const std::vector<float>& signal)
{
    output.insert(output.end(), signal.begin(), signal.end());
}

// The left and then the right output of a note with some effects
std::vector<float> render(const std::string& effects, int cc = -1, float value = 0.0f)
{
    api::Synth synth { "<region> sample=*saw " + effects };
    synth.render();
    if (cc >= 0)
        synth.hdcc(0, cc, value);

    synth.noteOn(0, 60, 100);
    auto [output, right] = synth.renderStereo(5);
    append(output, right);
    return output;
}

} // namespace

TEST_CASE("[Effects] Number of effect buses and resetting behavior") // #84
{
    Routing routing;
    routing.check("<region>", { 1.0f });
    routing.check("<region> effect1=100 <effect> directtomain=50 fx1tomain=50 bus=fx1" + doubled, { 1.5f });
    // The bus of the previous file is gone
    routing.check("<region> effect1=100", { 1.0f });
    routing.check("<region> effect3=100 <effect> directtomain=50 fx3tomain=50 bus=fx3" + doubled, { 1.5f });
    // The buses under fx3 don't exist
    routing.check("<region> effect1=100 effect2=100 <effect> directtomain=50 fx3tomain=50 bus=fx3" + doubled, { 0.5f });
}

TEST_CASE("[Effects] Effects in the main bus") // #84
{
    Routing routing;
    routing.check("<region> <effect>" + doubled, { 2.0f });
    routing.check("<region> <effect>" + doubled + " <effect>" + quadrupled, { 8.0f });
}

TEST_CASE("[Effects] Effect on another bus") // #84
{
    Routing routing;
    for (const char* number : { "1", "2", "3" }) {
        const std::string n { number };
        routing.check("<region> effect" + n + "=100 <effect> directtomain=50 fx" + n + "tomain=50 bus=fx" + n + doubled, { 1.5f });
        // The region sends half of its sound to the bus
        routing.check("<region> effect" + n + "=50 <effect> directtomain=50 fx" + n + "tomain=50 bus=fx" + n + doubled, { 1.0f });
    }
}

TEST_CASE("[Effects] Gain to mix") // #84
{
    Routing routing;
    // The effects of the main bus don't change what goes to the mix
    const std::string main = " <effect>" + quadrupled;
    routing.check("<region> effect1=100 <effect> fx1tomix=50 bus=fx1" + doubled + main, { 5.0f });
    routing.check("<region> effect1=100 <effect> fx1tomain=50 bus=fx1" + doubled + main, { 5.0f });
}

TEST_CASE("[Effects] Effect with two outputs") // #1002
{
    Routing routing;
    const std::string regions = "<region> effect1=100 <region> effect1=100 output=1 ";
    const std::string effect = "<effect> directtomain=50 fx1tomain=50 bus=fx1" + doubled;
    routing.check(regions + effect, { 1.5f, 1.0f });
    routing.check(regions + effect + " output=1", { 1.0f, 1.5f });
}

TEST_CASE("[Effects] All com.mda effect types load and render") // #1419
{
    const auto dry = render("");
    for (const std::string& type : mdaTypes) {
        CAPTURE(type);
        api::Synth synth;
        synth.log();
        synth.load("<region> lokey=0 hikey=127 sample=*saw\n<effect> type=com.mda." + type + " param_offset=300");
        for (const auto& line : synth.log())
            CHECK(line.level != SFIZZ_LOG_WARNING);

        // Render with a few CC variations to exercise the param_offset mapping
        synth.noteOn(0, 60, 100);
        api::Synth::Stereo output;
        for (int block = 0; block < 5; ++block) {
            if (block > 0)
                synth.hdcc(0, 300 + block, 0.25f * static_cast<float>(block)); // sweep first few params

            const auto [left, right] = synth.renderStereo();
            CHECK(api::allFinite(left));
            CHECK(api::allFinite(right));
            append(output.left, left);
            append(output.right, right);
        }
        append(output.left, output.right);
        CHECK(api::maxDifference(output.left, dry) > 0.0f);
    }
}

TEST_CASE("[Effects] Unknown ARIA effect type falls back to a dry passthrough") // #1419
{
    const auto output = render("<effect> type=com.Plogue.Saturation.Basic param_offset=300");
    CHECK(api::maxDifference(output, render("")) == 0.0f);
}

TEST_CASE("[Effects] The CCs of an ARIA effect change its sound") // #1419
{
    const std::string limiter = "<effect> type=com.mda.Limiter param_offset=400";
    const auto plain = render(limiter);

    // From the file
    const auto fromFile = render("<control> set_hdcc400=0.25 set_hdcc401=0.75 " + limiter);
    CHECK(api::maxDifference(fromFile, plain) > 0.01f);

    // From the host
    CHECK(api::maxDifference(render("<control> set_hdcc401=0.75 " + limiter, 400, 0.25f), fromFile) == 0.0f);
}

TEST_CASE("[Effects] Multiple MDA effects on the same bus") // #1419
{
    const std::string overdrive = "<control> set_hdcc300=1 <effect> type=com.mda.Overdrive param_offset=300 ";
    const std::string limiter = "<effect> type=com.mda.Limiter param_offset=400 ";
    const auto both = render(overdrive + limiter);
    CHECK(api::maxDifference(both, render(overdrive)) > 0.01f);
    CHECK(api::maxDifference(both, render(limiter)) > 0.01f);
}

TEST_CASE("[Effects] An effect with a param_offset out of range follows no CC") // #1442
{
    const std::string limiter = "<effect> type=com.mda.Limiter param_offset=";
    CHECK(api::maxDifference(render(limiter + "511", 511, 0.0f), render(limiter + "511")) > 0.01f);
    for (const char* offset : { "512", "2147483647" }) {
        INFO(offset);
        const auto plain = render(limiter + offset);
        for (int cc : { 0, 1, 2, 3, 511 })
            CHECK(api::maxDifference(render(limiter + offset, cc, 1.0f), plain) == 0.0f);
    }
}

TEST_CASE("[Effects] The used CCs include the ones that the effects follow")
{
    api::Synth synth { R"(
        <region> sample=*sine cutoff=500 cutoff_oncc20=100
        <effect> type=com.mda.Overdrive param_offset=300
        <effect> bus=fx1 type=com.mda.Limiter param_offset=508
    )" };
    // The Overdrive has 3 parameters, and the last ones of the Limiter are out of range
    REQUIRE( synth.slots("/cc/slots") == std::vector<int> { 7, 10, 20, 300, 301, 302, 508, 509, 510, 511 } );

    // Without an effect which follows CCs
    synth.load(R"(
        <region> sample=*sine cutoff=500 cutoff_oncc20=100
        <effect> type=lofi bitred=90
    )");
    REQUIRE( synth.slots("/cc/slots") == std::vector<int> { 7, 10, 20 } );
}
