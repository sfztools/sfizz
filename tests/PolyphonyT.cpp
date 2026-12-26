// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "sfizz/Synth.h"
#include "sfizz/SfzHelpers.h"
#include "TestHelpers.h"
#include <absl/algorithm/container.h>
#include <absl/strings/str_cat.h>
#include <catch2/generators/catch_generators.hpp>
#include <map>
#include "Catch.h"

// Need these for the introspection of Synth
#include "sfizz/PolyphonyGroup.h"
#include "sfizz/RegionSet.h"

using namespace Catch::literals;
using namespace sfz::literals;

TEST_CASE("[Polyphony] Polyphony in hierarchy")
{
    sfz::Synth synth;
    synth.loadSfzString(testFile("polyphony.sfz"), R"(
        <region> key=61 sample=*sine polyphony=2
        <group> polyphony=2
        <region> key=62 sample=*sine
        <master> polyphony=3
        <region> key=63 sample=*sine
        <region> key=63 sample=*sine
        <region> key=63 sample=*sine
        <group> polyphony=4
        <region> key=64 sample=*sine polyphony=5
        <region> key=64 sample=*sine
        <region> key=64 sample=*sine
        <region> key=64 sample=*sine
    )");
    REQUIRE( synth.getRegionView(0)->polyphony == 2 );
    REQUIRE( synth.getRegionSetView(0)->getPolyphonyLimit() == 2 );
    REQUIRE( synth.getRegionView(1)->polyphony == 2 );
    REQUIRE( synth.getRegionSetView(1)->getPolyphonyLimit() == 3 );
    REQUIRE( synth.getRegionSetView(1)->getRegions()[0]->polyphony == 3 );
    REQUIRE( synth.getRegionSetView(2)->getPolyphonyLimit() == 4 );
    REQUIRE( synth.getRegionSetView(2)->getRegions()[0]->polyphony == 5 );
    REQUIRE( synth.getRegionSetView(2)->getRegions()[1]->polyphony == 4 );
}

TEST_CASE("[Polyphony] Polyphony groups")
{
    sfz::Synth synth;
    synth.loadSfzString(testFile("polyphony.sfz"), R"(
        <group> polyphony=2
        <region> key=62 sample=*sine
        <group> group=1 polyphony=3
        <region> key=63 sample=*sine
        <region> key=63 sample=*sine group=2 polyphony=4
        <region> key=63 sample=*sine group=4 polyphony=5
        <group> group=4
        <region> key=62 sample=*sine
    )");
    REQUIRE( synth.getNumPolyphonyGroups() == 4 );
    REQUIRE( synth.getNumRegions() == 5 );
    REQUIRE( synth.getRegionView(0)->group == 0 );
    REQUIRE( synth.getRegionView(1)->group == 1 );
    REQUIRE( synth.getRegionView(2)->group == 2 );
    REQUIRE( synth.getRegionView(3)->group == 4 );
    REQUIRE( synth.getRegionView(3)->polyphony == 5 );
    REQUIRE( synth.getRegionView(4)->group == 4 );
    REQUIRE( synth.getPolyphonyGroupView(1)->getPolyphonyLimit() == 3 );
    REQUIRE( synth.getPolyphonyGroupView(2)->getPolyphonyLimit() == 4 );
    REQUIRE( !synth.getPolyphonyGroupView(3) );
    REQUIRE( synth.getPolyphonyGroupView(4)->getPolyphonyLimit() == 5 );
}

namespace {
// The keys of the voices which are neither released nor stolen, by sample
std::map<std::string, std::vector<int>> heldKeys(const sfz::Synth& synth)
{
    std::map<std::string, std::vector<int>> keys;
    for (const sfz::Voice* voice : synth.getActiveVoices()) {
        if (!voice->released() && !voice->offedOrFree())
            keys[voice->getRegion()->sampleId.filename()].push_back(voice->getTriggerEvent().number);
    }

    for (auto& k : keys)
        std::sort(k.second.begin(), k.second.end());

    return keys;
}
}

TEST_CASE("[Polyphony] Release voices yield to held notes at the engine polyphony")
{
    // A chord at the polyphony limit, three of its notes let go: each starts
    // a release voice, which takes the oldest voice, a held note, when
    // release voices don't yield. When they do, the first one takes a released
    // note, and each of the next ones the release voice before it.
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.setNumVoices(8);
    const bool yield = GENERATE(false, true);
    CAPTURE(yield);
    REQUIRE(synth.loadSfzString(fs::current_path() / "tests/TestFiles/release_yield.sfz", absl::StrCat(R"(
        <control> hint_release_voices_yield=)", yield ? "1" : "0", R"(
        <region> lokey=60 hikey=80 sample=*sine ampeg_release=5
        <region> lokey=60 hikey=80 sample=*saw trigger=release ampeg_release=5
    )")));

    for (int key = 60; key < 68; ++key)
        synth.noteOn(0, key, 100);

    synth.renderBlock(buffer);
    for (int key = 65; key < 68; ++key)
        synth.noteOff(10, key, 0);

    synth.renderBlock(buffer);
    using Keys = std::map<std::string, std::vector<int>>;
    if (yield)
        REQUIRE(heldKeys(synth) == Keys { { "*sine", { 60, 61, 62, 63, 64 } }, { "*saw", { 67 } } });
    else
        REQUIRE(heldKeys(synth) == Keys { { "*sine", { 63, 64 } }, { "*saw", { 65, 66, 67 } } });
}

TEST_CASE("[Polyphony] A release voice which finds only held notes does not start when release voices yield")
{
    TempDir tempDir { "sfizz_release_yield" };
    REQUIRE(writeMonoFloatWav(tempDir.path / "long.wav", std::vector<float>(48000 * 4, 0.5f), 48000));

    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.setNumVoices(4);
    const bool yield = GENERATE(false, true);
    CAPTURE(yield);
    REQUIRE(synth.loadSfzString(tempDir.path / "release_yield.sfz", absl::StrCat(R"(
        <control> hint_release_voices_yield=)", yield ? "1" : "0", R"(
        <region> lokey=60 hikey=70 sample=*sine ampeg_release=5
        <region> key=71 sample=long.wav loop_mode=one_shot
        <region> key=71 sample=*saw trigger=release ampeg_release=5
    )")));

    // A one-shot note is not released by its note-off, so it stays a held
    // note when its release voice starts
    for (int key = 60; key < 63; ++key)
        synth.noteOn(0, key, 100);

    synth.noteOn(0, 71, 100);
    synth.renderBlock(buffer);
    synth.noteOff(10, 71, 0);
    synth.renderBlock(buffer);

    using Keys = std::map<std::string, std::vector<int>>;
    if (yield)
        REQUIRE(heldKeys(synth) == Keys { { "*sine", { 60, 61, 62 } }, { "long.wav", { 71 } } });
    else
        REQUIRE(heldKeys(synth) == Keys { { "*sine", { 61, 62 } }, { "long.wav", { 71 } }, { "*saw", { 71 } } });
}

TEST_CASE("[Polyphony] A new note takes a released note before a held one, unless release voices don't yield")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.setNumVoices(4);
    const bool yield = GENERATE(false, true);
    CAPTURE(yield);
    REQUIRE(synth.loadSfzString(fs::current_path() / "tests/TestFiles/release_yield.sfz", absl::StrCat(R"(
        <control> hint_release_voices_yield=)", yield ? "1" : "0", R"(
        <region> lokey=60 hikey=80 sample=*sine ampeg_release=5
    )")));

    for (int key = 60; key < 64; ++key)
        synth.noteOn(0, key, 100);

    synth.renderBlock(buffer);
    synth.noteOff(0, 63, 0);
    synth.noteOn(10, 64, 100);
    synth.renderBlock(buffer);

    // The released note still sounds, unless it was taken
    std::vector<int> sounding;
    for (const sfz::Voice* voice : synth.getActiveVoices()) {
        if (!voice->offedOrFree())
            sounding.push_back(voice->getTriggerEvent().number);
    }

    std::sort(sounding.begin(), sounding.end());
    if (yield)
        REQUIRE(sounding == std::vector<int> { 60, 61, 62, 64 });
    else
        REQUIRE(sounding == std::vector<int> { 61, 62, 63, 64 });
}

TEST_CASE("[Polyphony] Release voices yield by default, and on a new load")
{
    sfz::Synth synth;
    REQUIRE(synth.getReleaseVoicesYield());
    REQUIRE(synth.loadSfzString(fs::current_path() / "tests/TestFiles/release_yield.sfz", R"(
        <control> hint_release_voices_yield=0
        <region> sample=*sine
    )"));
    REQUIRE(!synth.getReleaseVoicesYield());
    REQUIRE(synth.loadSfzString(fs::current_path() / "tests/TestFiles/release_yield2.sfz", R"(
        <region> sample=*sine
    )"));
    REQUIRE(synth.getReleaseVoicesYield());
}

TEST_CASE("[Polyphony] Walking the active voice slots visits the voices that are not free, in slot order")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(64);
    sfz::AudioBuffer<float> buffer { 2, 64 };
    synth.setNumVoices(96);
    synth.loadSfzString(fs::current_path() / "tests/TestFiles/active_slots.sfz", R"(
        <region> sample=*sine ampeg_release=0.05 key=60
        <region> sample=*saw ampeg_attack=0.01 ampeg_release=0.2 lokey=61 hikey=100
        <region> sample=*sine trigger=release ampeg_release=0.02 lokey=61 hikey=100
        <region> sample=*noise group=2 off_by=3 lokey=101 hikey=110 ampeg_release=0.01
        <region> sample=*noise group=3 lokey=111 hikey=127 ampeg_release=0.01
    )");

    auto check = [&]() {
        std::vector<int> scan, walk;
        for (int k = 0; k < synth.getNumVoiceSlots(); ++k) {
            if (!synth.getVoiceSlotView(k)->isFree())
                scan.push_back(k);
        }

        for (int k = synth.nextActiveVoiceSlot(-1); k >= 0; k = synth.nextActiveVoiceSlot(k))
            walk.push_back(k);

        REQUIRE(walk == scan);
        return scan.size();
    };

    uint32_t seed = 1;
    auto next = [&](int n) {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<int>((seed >> 8) % static_cast<uint32_t>(n));
    };

    REQUIRE(synth.getNumVoiceSlots() > 64);
    size_t most = 0;
    for (int step = 0; step < 3000; ++step) {
        const int key = 60 + next(68);
        if (next(3) == 0)
            synth.noteOff(next(64), key, 0);
        else
            synth.noteOn(next(64), key, 1 + next(127));

        if (next(4) == 0)
            synth.renderBlock(buffer);

        most = std::max(most, check());
    }

    REQUIRE(most > 64); // past the first word of the set
    synth.allSoundOff();
    REQUIRE(check() == 0);
}

// Such as in Pure Data, where the notes still come while its DSP is off
TEST_CASE("[Polyphony] Notes without any rendering don't corrupt the sister voices (sfizz-ui issue #92)")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(fs::current_path() / "tests/TestFiles/polyphony.sfz", R"(
        <region> sample=*sine ampeg_release=1
        <region> sample=*saw trigger=release
        <region> sample=*sine lokey=40 group=1 off_by=1
    )");

    uint32_t seed = 1;
    auto next = [&](int n) {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<int>((seed >> 8) % static_cast<uint32_t>(n));
    };

    for (int round = 0; round < 20; ++round) {
        const bool rendering = round % 2 == 0;
        for (int i = 0; i < (rendering ? 100 : 2000); ++i) {
            const int key = 20 + next(88);
            if (next(2) == 0)
                synth.noteOn(0, key, 1 + next(127));
            else
                synth.noteOff(0, key, 0);

            if (rendering)
                synth.renderBlock(buffer);
        }

        for (int i = 0; i < synth.getNumVoiceSlots(); ++i) {
            // Each ring comes back to its first voice, both ways
            const sfz::Voice* voice = synth.getVoiceSlotView(i);
            int count = 0;
            for (const sfz::Voice* v = voice->getNextSisterVoice(); v != voice; v = v->getNextSisterVoice()) {
                REQUIRE(v->getNextSisterVoice()->getPreviousSisterVoice() == v);
                REQUIRE(!v->isFree());
                REQUIRE(++count < synth.getNumVoiceSlots());
            }
        }
    }

    synth.allSoundOff();
    REQUIRE(synth.getNumActiveVoices() == 0);
}
