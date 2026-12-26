// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "ApiHelpers.h"
#include <catch2/generators/catch_generators.hpp>
#include <string>

// From #1403. The voices read their sample in segments, between the points
// where it loops or ends.

namespace {

// Requires that both channels sound
void requireSound(const api::Synth::Stereo& output)
{
    REQUIRE( api::allFinite(output.left) );
    REQUIRE( api::allFinite(output.right) );
    REQUIRE( api::rms(output.left) > 0.0 );
    REQUIRE( api::rms(output.right) > 0.0 );
}

} // namespace

TEST_CASE("[SegmentWalker] A sample plays at any speed")
{
    const char* pitch = GENERATE("transpose=0", "transpose=12", "transpose=-12");
    CAPTURE(pitch);
    api::Synth synth;
    synth.addTestFile("ramp_wave.wav");
    synth.load(std::string(pitch).insert(0, R"(
        <region> sample=ramp_wave.wav key=60 oscillator=off sample_quality=0
        pitch_keycenter=60 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100 )"));
    synth.noteOn(0, 60, 127);
    requireSound(synth.renderStereo(4));
}

TEST_CASE("[SegmentWalker] A stereo sample plays on both channels")
{
    api::Synth synth;
    synth.addTestFile("stereo_sample.wav");
    synth.load(R"(<region> sample=stereo_sample.wav key=60 ampeg_attack=0)");
    synth.noteOn(0, 60, 100);
    requireSound(synth.renderStereo(4));
}

TEST_CASE("[SegmentWalker] A continuous loop plays on, until its loop_count")
{
    const char* loop = GENERATE("", "loop_crossfade=0.01", "loop_count=3");
    CAPTURE(loop);
    api::Synth synth;
    synth.addTestFile("looped_flute.wav");
    synth.load(std::string(loop).insert(0, R"(
        <region> sample=looped_flute.wav key=60 loop_mode=loop_continuous loop_start=100 loop_end=200
        ampeg_attack=0 ampeg_sustain=100 ampeg_release=0.001 )"));
    synth.noteOn(0, 60, 100);
    requireSound(synth.renderStereo(16));
    synth.render(284);
    REQUIRE( synth.numVoices() == (std::string(loop) == "loop_count=3" ? 0 : 1) );
}

TEST_CASE("[SegmentWalker] A one-shot sample stops at its end")
{
    api::Synth synth;
    synth.addTestFile("kick.wav");
    synth.load(R"(<region> sample=kick.wav key=60 loop_mode=one_shot)");
    synth.noteOn(0, 60, 100);
    requireSound(synth.renderStereo());
    synth.render(299);
    REQUIRE( synth.numVoices() == 0 );
}
