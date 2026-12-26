// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "Defaults.h"
#include "CCMap.h"
#include <vector>
#include <memory>

namespace sfz {
class Curve;
class MidiState;
class CurveSet;

namespace FlexEGs {
    std::shared_ptr<Curve> getShapeCurve(float shape);
    void clearUnusedCurves();
};

struct FlexEGPoint {
    float time { Default::flexEGPointTime }; // duration until next step (s)
    float level { Default::flexEGPointLevel }; // normalized amplitude
    uint8_t curveIndex { Default::curveCC }; // egN_curveX, used when no shape is set

    CCMap<float> ccTime;
    CCMap<float> ccLevel;

    float getTime(const MidiState& state, int delay = 0) const noexcept;
    float getLevel(const MidiState& state, int delay = 0) const noexcept;

    void setShape(float shape);
    /**
     * @brief Set the shape on the audio thread, without allocating. The first
     * time, this takes the spare curve, and leaves the previous one there.
     *
     * @param spare must hold a curve if needsSpareCurve()
     */
    void changeShape(float shape, std::shared_ptr<Curve>& spare) noexcept;
    bool needsSpareCurve() const noexcept { return !ownsShapeCurve_; }
    float shape() const noexcept { return shape_; }
    /**
     * @brief The curve for the shape, or null if none is set. It goes away or
     * changes along with the shape.
     */
    const Curve* shapeCurve() const noexcept { return shapeCurve_.get(); }

private:
    float shape_ { Default::flexEGPointShape }; // 0: linear, positive: exp, negative: log
    // Shared by the points with the same shape, until changeShape()
    std::shared_ptr<Curve> shapeCurve_;
    bool ownsShapeCurve_ { false };
};

struct FlexEGDescription {
    bool dynamic { Default::flexEGDynamic }; // whether parameters can be modulated while EG runs
    int sustain { Default::flexEGSustain }; // index of the sustain point (default to 0 in ARIA)
    std::vector<FlexEGPoint> points;
    // ARIA
    bool ampeg { Default::flexEGAmpeg }; // replaces the SFZv1 AmpEG (lowest with this bit wins)
};

} // namespace sfz
