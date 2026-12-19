// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "Defaults.h"

namespace sfz
{
/**
 * How a self-choke group (`group=N off_by=N`) treats a retrigger of the same
 * note: ARIA chokes the playing voice, Cakewalk/RGC exempts it (sfizz behavior
 * since 863a08c4) while the region's CC switch conditions hold.
 */
enum class SelfChokeMode { Aria, Cakewalk };

struct SynthConfig
{
    bool freeWheeling { false };

    int liveSampleQuality { Default::sampleQuality };
    int freeWheelingSampleQuality { Default::freewheelingSampleQuality };

    int liveOscillatorQuality { Default::oscillatorQuality };
    int freeWheelingOscillatorQuality { Default::freewheelingOscillatorQuality };

    int currentSampleQuality() const noexcept
    {
        return freeWheeling ? freeWheelingSampleQuality : liveSampleQuality;
    }

    int currentOscillatorQuality() const noexcept
    {
        return freeWheeling ? freeWheelingOscillatorQuality : liveOscillatorQuality;
    }

    bool sustainCancelsRelease { Default::sustainCancelsRelease };
    /**
     * Same-note retriggers in a self-choke group choke the playing voice
     * (ARIA, the default) or leave it playing (Cakewalk/RGC).
     * Set by the `hint_self_choke` control opcode, reset on each file load.
     */
    SelfChokeMode selfChokeMode { SelfChokeMode::Aria };
    /**
     * Levels of sfizz 1.2 and earlier: +3dB make-up gain per pan stage,
     * equal-power width and CC11 connected to amplitude by default.
     * Set by the host, kept across file loads.
     */
    bool legacyLevels { Default::legacyLevels };
    /**
     * Minimum duration of a note, in seconds. A note released earlier has
     * its release postponed until it has played this long. Set by the host,
     * kept across file loads. 0 disables it.
     */
    float minimumNoteDuration { Default::minimumNoteDuration };
    /**
     * Factor by which voices oversample their sample playback, so that it
     * runs at least at the rate of `hint_min_samplerate`. 1 when the file
     * does not ask for it, in which case nothing is oversampled.
     */
    int oversampling { 1 };
};
}
