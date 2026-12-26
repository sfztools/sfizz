// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "FlexEGDescription.h"
#include "Curve.h"
#include "MidiState.h"
#include "utility/Debug.h"
#include <absl/container/flat_hash_map.h>
#include <cmath>
#include <mutex>

namespace sfz {

static Curve buildShapeCurve(float shape) noexcept
{
    if (shape == 0)
        return Curve::getDefault();

    constexpr unsigned numPoints = Curve::NumValues;
    float points[numPoints];
    for (unsigned i = 0; i < numPoints; ++i) {
        const float x = float(i) / (numPoints - 1);
        points[i] = shape > 0 ? std::pow(x, 1 + shape) : 1 - std::pow(1 - x, 1 - shape);
    }

    return Curve::buildFromPoints(points);
}

void FlexEGPoint::setShape(float shape)
{
    shape_ = shape;
    shapeCurve_ = FlexEGs::getShapeCurve(shape);
    ownsShapeCurve_ = false;
}

void FlexEGPoint::changeShape(float shape, std::shared_ptr<Curve>& spare) noexcept
{
    if (!ownsShapeCurve_) {
        ASSERT(spare);
        shapeCurve_.swap(spare);
        ownsShapeCurve_ = true;
    }

    shape_ = shape;
    *shapeCurve_ = buildShapeCurve(shape);
}

///
typedef absl::flat_hash_map<float, std::weak_ptr<Curve>> FlexEGShapes;

static FlexEGShapes& getShapeMap()
{
    static FlexEGShapes shapes;
    return shapes;
}

// The map is shared by the synths, which may load files on separate threads
static std::mutex& getShapeMapMutex()
{
    static std::mutex mutex;
    return mutex;
}

std::shared_ptr<Curve> FlexEGs::getShapeCurve(float shape)
{
    static FlexEGShapes& map = getShapeMap();
    std::lock_guard<std::mutex> lock { getShapeMapMutex() };

    std::weak_ptr<Curve>& slot = map[shape];

    std::shared_ptr<Curve> curve = slot.lock();
    if (curve)
        return curve;

    curve = std::make_shared<Curve>(buildShapeCurve(shape));
    slot = curve;
    return curve;
}

void FlexEGs::clearUnusedCurves()
{
    static FlexEGShapes& map = getShapeMap();
    std::lock_guard<std::mutex> lock { getShapeMapMutex() };

    for (auto it = map.begin(); it != map.end(); ) {
        if (it->second.use_count() == 0)
            map.erase(it++);
        else
            ++it;
    }
}

///
float FlexEGPoint::getTime(const MidiState& state, int delay) const noexcept
{
    float returnedValue { time };
    for (const CCData<float>& mod : ccTime)
        returnedValue += state.getCCValueAt(mod.cc, delay) * mod.data;
    return returnedValue;
}

float FlexEGPoint::getLevel(const MidiState& state, int delay) const noexcept
{
    float returnedValue { level };
    for (const CCData<float>& mod : ccLevel)
        returnedValue += state.getCCValueAt(mod.cc, delay) * mod.data;
    return returnedValue;
}

} // namespace sfz
