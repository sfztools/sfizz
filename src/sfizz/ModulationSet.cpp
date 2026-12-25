// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "ModulationSet.h"
#include "Layer.h"
#include "Logger.h"
#include "Region.h"
#include "Resources.h"
#include "VoiceManager.h"
#include "modulations/ModId.h"
#include "modulations/ModKey.h"
#include "utility/Debug.h"

namespace sfz {

ModulationSet::ModulationSet(Resources& resources, VoiceManager& voiceManager, const CurveSet& curves)
    : controllerSource(resources, voiceManager, curves)
    , genLFO(voiceManager)
    , genFlexEnvelope(voiceManager)
    , genADSREnvelope(voiceManager)
    , genChannelAftertouch(voiceManager, resources.getMidiState())
    , genPolyAftertouch(voiceManager, resources.getMidiState())
{
}

void ModulationSet::setSampleRate(double sampleRate)
{
    modMatrix.setSampleRate(sampleRate);
}

void ModulationSet::setSamplesPerBlock(unsigned samplesPerBlock)
{
    modMatrix.setSamplesPerBlock(samplesPerBlock);
}

void ModulationSet::connect(absl::Span<Layer* const> layers, Logger* logger)
{
    ModMatrix& mm = modMatrix;

    for (const Layer* layer : layers) {
        const Region& region = layer->getRegion();

        for (const Region::Connection& conn : region.connections) {
            // skip CC connections which only carry smoothcc/stepcc/curvecc
            // parameters and were never given an explicit oncc depth
            if (!conn.sourceDepthSet)
                continue;

            ModGenerator* gen = nullptr;

            ModKey sourceKey = conn.source;
            ModKey targetKey = conn.target;

            // normalize the stepcc to 0-1
            if (sourceKey.id() == ModId::Controller) {
                ModKey::Parameters p = sourceKey.parameters();
                p.step = (conn.sourceDepth <= 0.0f) ? 0.0f :
                    (p.step / conn.sourceDepth);
                sourceKey = ModKey::createCC(p.cc, p.curve, p.smooth, p.step);
            }

            switch (sourceKey.id()) {
            case ModId::Controller:
            case ModId::PerVoiceController:
                gen = &controllerSource;
                break;
            case ModId::AmpLFO:
            case ModId::PitchLFO:
            case ModId::FilLFO:
            case ModId::LFO:
                gen = &genLFO;
                break;
            case ModId::Envelope:
                gen = &genFlexEnvelope;
                break;
            case ModId::AmpEG:
            case ModId::PitchEG:
            case ModId::FilEG:
                gen = &genADSREnvelope;
                break;
            case ModId::ChannelAftertouch:
                gen = &genChannelAftertouch;
                break;
            case ModId::PolyAftertouch:
                gen = &genPolyAftertouch;
                break;
            default:
                if (logger)
                    logger->log(LogMessage::Warning, "Unknown type of source generator");
                break;
            }

            ASSERT(gen);
            if (!gen)
                continue;

            ModMatrix::SourceId source = mm.registerSource(sourceKey, *gen);
            ModMatrix::TargetId target = mm.registerTarget(targetKey);

            ASSERT(source);
            if (!source) {
                if (logger)
                    logger->log(LogMessage::Warning, "Failed to register modulation source");
                continue;
            }

            ASSERT(target);
            if (!target) {
                if (logger)
                    logger->log(LogMessage::Warning, "Failed to register modulation target");
                continue;
            }

            if (!mm.connect(source, target, conn.sourceDepth, conn.sourceDepthMod, conn.velToDepth)) {
                if (logger)
                    logger->log(LogMessage::Warning, "Failed to connect modulation source and target");
                ASSERTFALSE;
            }
        }
    }

    mm.init();
}

} // namespace sfz
