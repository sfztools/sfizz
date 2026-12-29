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
     * Whether a note-off releases only the oldest held note of its key, when
     * the key was struck again before it, rather than all of them. The held
     * notes are found from their voices: once a note has ended by itself or
     * was stolen, its note-off releases the next one.
     */
    bool noteOffReleasesOldest { Default::noteOffReleasesOldest };
    /**
     * Levels of sfizz 1.2 and earlier: +3dB make-up gain per pan stage,
     * equal-power width, CC11 connected to amplitude and starting at 1 by default,
     * and CC7 and CC10 controlling the volume and the pan unless a region uses them.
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
     * How a load lets the replaced instrument play out. Set by the host
     * through OSC (/retiring/...), kept across file loads.
     * - retiringInstruments: how many replaced instruments can play out at
     *   once; past that, a load stops the oldest one. 0 stops the
     *   notes on a load, as before.
     * - once the voices of a replaced instrument have ended, it stops when
     *   its effects stay under retiringSilenceLevel (dB) for
     *   retiringSilenceTime seconds, or after retiringMaxTail seconds.
     */
    int retiringInstruments { Default::retiringInstruments };
    float retiringSilenceLevel { Default::retiringSilenceLevel };
    float retiringSilenceTime { Default::retiringSilenceTime };
    float retiringMaxTail { Default::retiringMaxTail };
};
}
