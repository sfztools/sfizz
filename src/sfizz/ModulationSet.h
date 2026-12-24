// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once

#include "modulations/ModMatrix.h"
#include "modulations/sources/ADSREnvelope.h"
#include "modulations/sources/ChannelAftertouch.h"
#include "modulations/sources/Controller.h"
#include "modulations/sources/FlexEnvelope.h"
#include "modulations/sources/LFO.h"
#include "modulations/sources/PolyAftertouch.h"
#include <absl/types/span.h>
#include <cstdint>

namespace sfz {

class CurveSet;
class Logger;
class Resources;
struct Layer;
struct VoiceManager;

/**
 * @brief The modulations of some regions of an instrument: their matrix and its
 * sources.
 *
 * The regions of a file share one. The regions which are added later get their
 * own, so that the audio thread goes on using the others in the meantime.
 */
struct ModulationSet {
    /**
     * @param voiceManager the voices of the instrument
     * @param curves the curves of the instrument
     */
    ModulationSet(Resources& resources, VoiceManager& voiceManager, const CurveSet& curves);

    /**
     * @brief Connect the modulations of the regions. Call it once.
     */
    void connect(absl::Span<Layer* const> layers, Logger* logger = nullptr);

    void setSampleRate(double sampleRate);
    void setSamplesPerBlock(unsigned samplesPerBlock);

    // The controller source keeps a smoother for each CC modulation of the
    // regions. The other sources keep no state of their own, but find the
    // voices they modulate in the voice manager.
    ControllerSource controllerSource;
    LFOSource genLFO;
    FlexEnvelopeSource genFlexEnvelope;
    ADSREnvelopeSource genADSREnvelope;
    ChannelAftertouchSource genChannelAftertouch;
    PolyAftertouchSource genPolyAftertouch;
    // Declared after the sources, which outlive it
    ModMatrix modMatrix;

    // The last cycle of the instrument which used this set
    uint64_t cycle { 0 };
    // The last cycle which ended
    uint64_t ended { 0 };
};

} // namespace sfz
