#pragma once
#include "SfzFilter.h"
#include "Defaults.h"
#include "modulations/ModMatrix.h"
#include <vector>
#include <memory>

namespace sfz {
struct Region;
class Resources;
struct Instrument;
struct EQDescription;

class EQHolder
{
public:
    EQHolder() = delete;
    EQHolder(Resources& resources);
    /**
     * @brief Setup a new EQ from a region and an index
     *
     * @param instrument    the instrument the region belongs to
     * @param region        the region from which we take the EQ
     * @param eqId          the EQ index in the region
     * @param noteNumber    the triggering note number
     * @param velocity      the triggering velocity/value
     */
    void setup(Instrument& instrument, const Region& region, unsigned eqId, int noteNumber, float velocity);
    /**
     * @brief Process a block of stereo inputs
     *
     * @param inputs
     * @param outputs
     * @param numFrames
     */
    void process(const float** inputs, float** outputs, unsigned numFrames);
    /**
     * @brief Set the sample rate for the EQ
     *
     * @param sampleRate
     */
    void setSampleRate(float sampleRate);
    /**
     * Reset the filter.
     */
    void reset();
private:
    Resources& resources;
    Instrument* instrument { nullptr };
    const EQDescription* description;
    std::unique_ptr<FilterEq> eq;
    float baseBandwidth { Default::eqBandwidth };
    float baseFrequency { Default::eqFrequency };
    float baseGain { Default::eqGain };
    bool prepared { false };
    ModMatrix::TargetId gainTarget;
    ModMatrix::TargetId frequencyTarget;
    ModMatrix::TargetId bandwidthTarget;
};

} // namespace sfz
