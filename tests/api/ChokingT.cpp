// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// The groups which turn each other off, with off_by

#include "ApiHelpers.h"
#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

TEST_CASE("[Choke] end=-1 voices are immediately killed after triggering but they kill other voices", "[choke][polyphony]") // #380
{
    api::Synth synth;

    synth.load(R"(
        <region> key=60 end=-1 sample=*sine
        <region> key=61 end=-1 sample=*silence
        <region> key=62 sample=*sine off_by=2
        <region> key=63 end=-1 sample=*saw group=2
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
    synth.noteOn(0, 61, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
    synth.noteOn(0, 62, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
    REQUIRE( synth.numPlayingVoices() == 1 );
    synth.noteOn(1, 63, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 0 );
}

TEST_CASE("[Choke] end=0 voices are immediately killed after triggering but they kill other voices", "[choke][polyphony]") // #380
{
    api::Synth synth;

    synth.load(R"(
        <region> key=60 end=0 sample=*sine
        <region> key=61 end=0 sample=*silence
        <region> key=62 sample=*sine off_by=2
        <region> key=63 end=0 sample=*saw group=2
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
    synth.noteOn(0, 61, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
    synth.noteOn(0, 62, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
    REQUIRE( synth.numPlayingVoices() == 1 );
    synth.noteOn(1, 63, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 0 );
}

TEST_CASE("[Choke] Off by alone and repeated", "[choke][polyphony]") // #393
{
    api::Synth synth;

    synth.load(R"(
        <region> group=1 off_by=1 sample=*sine key=60
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 1 );
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 1 );
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 1 );
}

TEST_CASE("[Choke] Off by alone and repeated with hint_self_choke=cakewalk", "[choke][polyphony]") // #1421
{
    api::Synth synth;

    synth.load(R"(
        <control> hint_self_choke=cakewalk
        <region> group=1 off_by=1 sample=*sine key=60
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 1 );
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 2 );
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 3 );
}

TEST_CASE("[Choke] Off by same note and group", "[choke][polyphony]") // #393
{
    api::Synth synth;

    synth.load(R"(
        <region> group=1 off_by=1 sample=*saw transpose=12 key=60
        <region> group=1 off_by=1 sample=*triangle key=60
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 1 );
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*triangle" } );
}

TEST_CASE("[Choke] Off by same note and group with hint_self_choke=cakewalk", "[choke][polyphony]") // #1421
{
    api::Synth synth;

    synth.load(R"(
        <control> hint_self_choke=cakewalk
        <region> group=1 off_by=1 sample=*saw transpose=12 key=60
        <region> group=1 off_by=1 sample=*triangle key=60
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 2 );
}

static int numReleaseVoices(api::Synth& synth)
{
    const auto voices = synth.voices();
    return static_cast<int>(std::count_if(voices.begin(), voices.end(), [](const api::Voice& voice) {
        return voice.trigger == "note_off";
    }));
}

static int numPlayingSample(api::Synth& synth, const std::string& sample)
{
    const auto samples = synth.playingSamples();
    return static_cast<int>(std::count(samples.begin(), samples.end(), sample));
}

TEST_CASE("[Choke] Self-choke does not synthesize note-off releases", "[choke][release]")
{
    for (const char* trigger : { "release", "release rt_dead=on", "release_key" }) {
        CAPTURE( trigger );
        api::Synth synth;
        synth.load(std::string(R"(
            <region> sample=*saw key=60 group=1 off_by=1 trigger=first
            <region> sample=*triangle key=60 group=1 off_by=1 trigger=first
            <region> sample=*sine key=60 group=2 off_by=1 trigger=)") + trigger);
        synth.noteOn(0, 60, 85);
        synth.render();
        REQUIRE( synth.playingSamples() == std::vector<std::string> { "*triangle" } );
        REQUIRE( numReleaseVoices(synth) == 0 );

        synth.noteOff(0, 60, 85);
        synth.render();
        REQUIRE( numReleaseVoices(synth) == 1 );
    }
}

TEST_CASE("[Choke] Self-choke release is rendered only after note-off", "[choke][release]")
{
    const auto render = [](bool withRelease) {
        api::Synth synth;
        synth.addConstantSample("attack.wav", 1.0f, 0.5f);
        synth.addConstantSample("release.wav", 1.0f, 0.25f);
        synth.load(std::string(R"(
            <region> sample=attack.wav key=60 group=1 off_by=1
            <region> sample=attack.wav key=60 group=1 off_by=1
        )") + (withRelease ? "<region> sample=release.wav key=60 trigger=release" : ""));
        synth.noteOn(0, 60, 64);
        const auto before = synth.render();
        synth.noteOff(0, 60, 64);
        const auto after = synth.render();
        return std::make_pair(before, after);
    };

    const auto withRelease = render(true);
    const auto withoutRelease = render(false);
    REQUIRE( api::maxDifference(withRelease.first, withoutRelease.first) == 0.0f );
    REQUIRE( api::maxDifference(withRelease.second, withoutRelease.second) > 0.0f );
}

TEST_CASE("[Choke] Cross-note choke does not synthesize releases", "[choke][release]")
{
    for (const char* trigger : { "release", "release_key" }) {
        CAPTURE( trigger );
        api::Synth synth;
        synth.load(std::string(R"(
            <region> sample=*saw key=60 group=1 off_by=2 off_mode=fast
            <region> sample=*triangle key=62 group=2
            <region> sample=*sine key=60 trigger=)") + trigger);
        synth.noteOn(0, 60, 85);
        synth.render();
        synth.noteOn(0, 62, 85);
        synth.settle();
        REQUIRE( numReleaseVoices(synth) == 0 );

        synth.noteOff(0, 60, 85);
        synth.render();
        REQUIRE( numReleaseVoices(synth) == (std::string(trigger) == "release_key" ? 1 : 0) );
    }
}

TEST_CASE("[Choke] A choked attack tail releases on its real note-off", "[choke][release]")
{
    api::Synth synth;
    synth.load(R"(
        <region> sample=*saw key=60 group=1 off_by=2 off_mode=normal ampeg_release=1
        <region> sample=*triangle key=62 group=2
        <region> sample=*sine key=60 trigger=release
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    synth.noteOn(0, 62, 85);
    synth.render();
    REQUIRE( numReleaseVoices(synth) == 0 );

    synth.noteOff(0, 60, 85);
    synth.render();
    REQUIRE( numReleaseVoices(synth) == 1 );
}

TEST_CASE("[Choke] Retriggers do not synthesize releases", "[choke][release]")
{
    api::Synth synth;
    synth.load(R"(
        <region> sample=*saw key=60 group=1 off_by=1 ampeg_release=1
        <region> sample=*sine key=60 trigger=release ampeg_release=1
    )");
    synth.noteOn(0, 60, 85);
    synth.render();

    SECTION("while held")
    {
        synth.noteOn(0, 60, 85);
        synth.render();
        REQUIRE( numReleaseVoices(synth) == 0 );

        synth.noteOff(0, 60, 85);
        synth.render();
        REQUIRE( numReleaseVoices(synth) == 1 );
    }

    SECTION("during the release tail")
    {
        synth.noteOff(0, 60, 85);
        synth.render();
        REQUIRE( numReleaseVoices(synth) == 1 );

        synth.noteOn(0, 60, 85);
        synth.render();
        REQUIRE( numReleaseVoices(synth) == 1 );
    }
}

TEST_CASE("[Choke] Cross-note choke during a release tail does not duplicate releases", "[choke][release]")
{
    api::Synth synth;
    synth.load(R"(
        <region> sample=*saw key=60 group=1 off_by=2 ampeg_release=1
        <region> sample=*triangle key=62 group=2
        <region> sample=*sine key=60 trigger=release ampeg_release=1
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    synth.noteOff(0, 60, 85);
    synth.render();
    REQUIRE( numReleaseVoices(synth) == 1 );

    synth.noteOn(0, 62, 85);
    synth.render();
    REQUIRE( numReleaseVoices(synth) == 1 );
}

TEST_CASE("[Choke] Multi-layer choke does not synthesize releases", "[choke][release]")
{
    api::Synth synth;
    synth.load(R"(
        <region> sample=*saw key=60 group=1 off_by=2
        <region> sample=*square key=60 group=1 off_by=2
        <region> sample=*triangle key=62 group=2
        <region> sample=*sine key=60 trigger=release
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    synth.noteOn(0, 62, 85);
    synth.render();
    REQUIRE( numReleaseVoices(synth) == 0 );
}

TEST_CASE("[Choke] CC-initiated choke does not synthesize a note-off", "[choke][release][cc]")
{
    api::Synth synth;
    synth.load(R"(
        <region> sample=*saw key=60 group=1 off_by=2
        <region> sample=*triangle hikey=-1 on_locc67=127 on_hicc67=127 group=2
        <region> sample=*sine key=60 trigger=release
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    synth.cc(0, 67, 127);
    synth.render();
    REQUIRE( numReleaseVoices(synth) == 0 );
}

TEST_CASE("[Choke] Choking a held key preserves sw_down", "[choke][keyswitch]")
{
    api::Synth synth;
    synth.load(R"(
        <region> sample=*saw key=40 group=1 off_by=2 sw_down=40
        <region> sample=*triangle key=62 group=2
        <region> sample=*sine key=60 sw_down=40
    )");
    synth.noteOn(0, 40, 85);
    synth.render();
    synth.noteOn(0, 62, 85);
    synth.render();
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( numPlayingSample(synth, "*sine") == 1 );
}

TEST_CASE("[Choke] Off by chokes ringing release voices", "[choke][release]")
{
    for (int key : { 60, 62 }) {
        CAPTURE( key );
        api::Synth synth;
        synth.load(R"(
            <region> sample=*saw key=60 group=1 off_by=1 ampeg_release=10
            <region> sample=*triangle key=62 group=1
            <region> sample=*sine key=60 group=2 off_by=1 trigger=release ampeg_release=10
        )");
        synth.noteOn(0, 60, 85);
        synth.render();
        synth.noteOff(0, 60, 85);
        synth.render();
        REQUIRE( numPlayingSample(synth, "*sine") == 1 );

        synth.noteOn(0, key, 85);
        synth.render();
        REQUIRE( numPlayingSample(synth, "*sine") == 0 );
    }
}

TEST_CASE("[Choke] Off by with CC switches", "[choke][polyphony][cc]") // #413
{
    api::Synth synth;

    synth.load(R"(
        <group> ampeg_decay=5 ampeg_sustain=0 ampeg_release=5 key=60
        <region> sample=*saw transpose=12   group=1   off_by=2 hicc4=63
        <region> sample=*triangle           group=2   off_by=1 locc4=64
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw" });
    synth.cc(0, 4, 127);
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*triangle" });
    synth.cc(0, 4, 0);
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw" });
}

TEST_CASE("[Choke] Off by a CC event", "[choke][polyphony][cc]") // #778
{
    api::Synth synth;

    synth.load(R"(
        <region> group=1 off_by=2 sample=*saw
        <region> group=2 hikey=-1 on_locc67=127 on_hicc67=127 sample=*sine
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw" });
    synth.cc(10, 67, 127);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*sine" });
}

TEST_CASE("[Choke] CC triggered off by a CC event", "[choke][polyphony][cc]") // #917
{
    api::Synth synth;

    synth.load(R"(
        <region> group=1 off_by=2 sample=*saw hikey=-1 on_locc64=126 on_hicc64=127
        <region> group=2 sample=*triangle hikey=-1 on_locc64=0 on_hicc64=1
    )");
    synth.cc(0, 64, 127);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw" });
    synth.cc(0, 64, 0);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*triangle" });
}

TEST_CASE("[Choke] Off by a note-off event", "[choke][polyphony]") // #778
{
    api::Synth synth;

    synth.load(R"(
        <region> key=60 group=1 off_by=2 sample=*saw
        <region> key=62 sample=*sine
        <region> key=62 trigger=release group=2 sample=*silence
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw" });
    synth.noteOn(0, 62, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw", "*sine" });
    synth.noteOff(10, 62, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*silence" });
}

TEST_CASE("[Choke] Off by standard", "[choke][polyphony]") // #380
{
    api::Synth synth;

    synth.load(R"(
        <region> group=1 off_by=2 sample=*saw transpose=12 key=60
        <region> group=2 off_by=1 sample=*triangle key=62
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 1 );
    synth.noteOn(10, 62, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*triangle" } );
    synth.noteOn(10, 60, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw" } );
}

TEST_CASE("[Choke] Off by negative groups", "[choke][polyphony]") // #934
{
    api::Synth synth;

    synth.load(R"(
        <region> group=-1 off_by=-2 sample=*saw transpose=12 key=60
        <region> group=-2 off_by=-1 sample=*triangle key=62
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 1 );
    synth.noteOn(10, 62, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*triangle" } );
    synth.noteOn(10, 60, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw" } );
}

TEST_CASE("[Choke] Off by same group", "[choke][polyphony]") // #380
{
    api::Synth synth;

    synth.load(R"(
        <region> group=1 off_by=1 sample=*saw transpose=12 key=60
        <region> group=1 off_by=1 sample=*triangle key=62
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 1 );
    synth.noteOn(10, 62, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*triangle" } );
    synth.noteOn(10, 60, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw" } );
}

TEST_CASE("[Choke] Off by with staccato notes", "[choke][polyphony]") // #972
{
    api::Synth synth;

    synth.load(R"(
        <region> group=1 off_by=1 sample=*sine ampeg_release=2
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 1 );
    synth.noteOff(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 0 );
    REQUIRE( synth.numVoices() == 1 );
    synth.noteOn(0, 62, 85);
    synth.settle();
    REQUIRE( synth.keys() == std::vector<int> { 62 } );
}

TEST_CASE("[Choke] Reuse offed voices in the last case scenario for new notes", "[choke][polyphony]") // #1088
{
    api::Synth synth;
    synth.setNumVoices(2);
    synth.load("<region> sample=*sine ampeg_release=10");
    synth.noteOn(0, 60, 63);
    synth.render();
    REQUIRE( synth.keys() == std::vector<int> { 60 } );
    for (int i = 61; i < 80; ++i) {
        synth.noteOn(0, i, 63);
        synth.render();
        std::vector<int> playing;
        for (int slot : synth.voiceSlots()) {
            const std::string prefix = "/voice" + std::to_string(slot);
            if (synth.read<std::string>(prefix + "/state") == "playing")
                playing.push_back(synth.read<int32_t>(prefix + "/trigger_number"));
        }
        std::sort(playing.begin(), playing.end());
        REQUIRE( playing == std::vector<int> { i - 1, i } );
    }
}

TEST_CASE("[Choke] A note-off does not postpone the end of a choked note", "[choke]") // #1503
{
    const auto play = [](bool noteOff) {
        api::Synth synth { R"(
            <region> key=60 sample=*sine oscillator_phase=0 group=1 off_by=2
            <region> key=61 sample=*silence group=2
        )" };
        synth.noteOn(0, 60, 100);
        synth.render();
        synth.noteOn(0, 61, 100);
        if (noteOff)
            synth.noteOff(900, 60);

        return synth.render(2);
    };
    const std::vector<float> output = play(false);
    REQUIRE( api::peak(output) > 0.01f );
    REQUIRE( api::same(output, play(true)) );
}

static float chokeEnergy(const std::string& regionOpcodes)
{
    api::Synth synth;
    synth.addConstantSample("const.wav", 1.0f, 1.0f);
    synth.load("<region> group=1 off_by=2 sample=const.wav key=60 "
               + regionOpcodes + " "
               "<region> group=2 sample=*silence key=62");
    synth.noteOn(0, 60, 85);
    synth.render();
    synth.noteOn(0, 62, 85);
    const auto output = synth.render(10);
    float energy = 0;
    for (float s : output)
        energy += std::abs(s);

    return energy;
}

TEST_CASE("[Choke] Off shape affects the choked release curve", "[choke][polyphony]")
{
    const float convex = chokeEnergy("off_mode=time off_time=0.1 off_shape=10");
    const float linear = chokeEnergy("off_mode=time off_time=0.1 off_shape=0");
    const float concave = chokeEnergy("off_mode=time off_time=0.1 off_shape=-10");

    // Convex (positive) stays louder longer; concave (negative) drops faster
    REQUIRE( convex > linear );
    REQUIRE( linear > concave );
}

TEST_CASE("[Choke] Off mode normal ignores off shape", "[choke][polyphony]")
{
    const float withShape = chokeEnergy("off_mode=normal ampeg_release=0.05 off_shape=100");
    const float withoutShape = chokeEnergy("off_mode=normal ampeg_release=0.05");

    // off_mode=normal: off_shape has no effect on the choked release
    REQUIRE( std::abs(withShape - withoutShape) < 0.001f );
}

TEST_CASE("[Choke] Choked release is independent of ampeg release shape", "[choke][polyphony]")
{
    // Baseline: no shapes at all → exponential choke
    const float baseline = chokeEnergy("off_mode=time off_time=0.1");
    // ampeg_release_shape set but no off_shape → still exponential on choke
    const float withAmpegShape = chokeEnergy("off_mode=time off_time=0.1 ampeg_release_shape=5");
    // off_shape set → shaped choke (different from baseline)
    const float withOffShape = chokeEnergy("off_mode=time off_time=0.1 off_shape=5");

    // ampeg_release_shape does NOT leak into the choked release
    REQUIRE( std::abs(withAmpegShape - baseline) < 0.001f );
    // off_shape DOES affect the choked release
    REQUIRE( std::abs(withOffShape - baseline) > 0.01f );
}

TEST_CASE("[Choke] Off shape does not spike when choking a releasing voice", "[choke][polyphony]")
{
    api::Synth synth;
    synth.addConstantSample("const.wav", 2.0f, 1.0f);
    synth.load(R"(
        <region> group=1 off_by=2 sample=const.wav key=60 ampeg_release=1.0 off_mode=time off_time=0.01 off_shape=-3
        <region> group=2 sample=*silence key=62
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 1 );
    synth.noteOff(0, 60, 0);
    // Let the voice release for a couple blocks so its level decays significantly
    synth.render(2);
    const auto preChoke = synth.renderStereo();
    REQUIRE( api::peak(preChoke.left) > 0.01f );
    // Choke arrives mid-block (delay=512 of 1024)
    synth.noteOn(512, 62, 85);
    const auto chokeBlock = synth.renderStereo();
    // With a constant sample the output equals the envelope value.
    // The whole block must be monotonically non-increasing: during the delay
    // period (samples 0..511) the voice continues its original exponential
    // release, and at sample 512 the choke handoff captures the current level
    // without discontinuity before the faster shaped release takes over.
    // (Without the deferred override, releaseShape_.enabled flips early and
    // currentValue jumps back up to the stale releaseShape_.start.)
    float previous = preChoke.left.back();
    for (int i = 0; i < 1024; ++i) {
        REQUIRE( chokeBlock.left[i] <= previous + 1e-6f );
        previous = chokeBlock.left[i];
    }
}
