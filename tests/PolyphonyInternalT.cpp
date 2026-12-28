// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "sfizz/Synth.h"
#include "TestHelpers.h"
#include "Catch.h"

// The other tests of the polyphony are in api/PolyphonyT.cpp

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
TEST_CASE("[Polyphony] Notes without any rendering don't corrupt the sister voices (sfizz-plugins issue #92)")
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
