// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "sfizz/Interpolators.h"
#include "Catch.h"
#include <array>
#include <cmath>
#include <limits>
#include <numeric>
using namespace Catch::literals;

TEST_CASE("[Interpolators] Sample at points")
{
    std::array<float, 32> values;
    std::iota(values.begin(), values.end(), 0.0f);
    for (unsigned i = 2; i < values.size() - 2; ++i) {
        REQUIRE(sfz::interpolate<sfz::InterpolatorModel::kInterpolatorLinear>(&values[i], 0.0f)
            == Approx(values[i]).margin(1e-2));
        REQUIRE(sfz::interpolate<sfz::InterpolatorModel::kInterpolatorHermite3>(&values[i], 0.0f)
            == Approx(values[i]).margin(1e-2));
        REQUIRE(sfz::interpolate<sfz::InterpolatorModel::kInterpolatorBspline3>(&values[i], 0.0f)
            == Approx(values[i]).margin(1e-2));
    }
}

TEST_CASE("[Interpolators] Sample next")
{
    std::array<float, 32> values;
    std::iota(values.begin(), values.end(), 0.0f);
    for (unsigned i = 2; i < values.size() - 2; ++i) {
        REQUIRE(sfz::interpolate<sfz::InterpolatorModel::kInterpolatorLinear>(&values[i], 1.0f)
            == Approx(values[i + 1]).margin(1e-2));
        REQUIRE(sfz::interpolate<sfz::InterpolatorModel::kInterpolatorHermite3>(&values[i], 1.0f)
            == Approx(values[i + 1]).margin(1e-2));
        REQUIRE(sfz::interpolate<sfz::InterpolatorModel::kInterpolatorBspline3>(&values[i], 1.0f)
            == Approx(values[i + 1]).margin(1e-2));
    }
}

TEST_CASE("[Interpolators] Straight line")
{
    std::array<float, 32> values;
    std::iota(values.begin(), values.end(), 0.0f);
    for (unsigned i = 2; i < values.size() - 2; ++i) {
        REQUIRE(sfz::interpolate<sfz::InterpolatorModel::kInterpolatorLinear>(&values[i], 0.5f)
            == Approx(values[i] + 0.5f).margin(1e-2));
        REQUIRE(sfz::interpolate<sfz::InterpolatorModel::kInterpolatorHermite3>(&values[i], 0.5f)
            == Approx(values[i] + 0.5f).margin(1e-2));
        REQUIRE(sfz::interpolate<sfz::InterpolatorModel::kInterpolatorBspline3>(&values[i], 0.5f)
            == Approx(values[i] + 0.5f).margin(1e-2));
    }
}

TEST_CASE("[Interpolators] Squares")
{
    std::array<float, 32> x;
    std::array<float, 32> y;
    for (unsigned i = 0; i < x.size(); ++i) {
        x[i] = static_cast<float>(i) / static_cast<float>(x.size());
        y[i] = x[i] * x[i];
    }

    for (unsigned i = 2; i < x.size() - 2; ++i) {
        const auto half_x = x[i] + 0.5f / static_cast<float>(x.size());
        const auto expected = (half_x) * (half_x);
        REQUIRE(sfz::interpolate<sfz::InterpolatorModel::kInterpolatorHermite3>(&y[i], 0.5f)
            == Approx(expected).margin(1e-2));
        REQUIRE(sfz::interpolate<sfz::InterpolatorModel::kInterpolatorBspline3>(&y[i], 0.5f)
            == Approx(expected).margin(1e-2));
    }
}

template <class WS>
static std::pair<double, double> windowedSincError(WS& ws, double step = 0.1, bool verbose = false)
{
    size_t points = ws.getNumPoints();
    double x1 = points / -2.0;
    double x2 = points / +2.0;
    double maxAbsErr = 0.0;
    double meanAbsErr = 0.0;
    //double meanSquareErr = 0.0;

    double x;
    size_t n;
    for (n = 0; (x = x1 + n * step) < x2; ++n) {
        double val = ws.getUnchecked(x);
        double ref = ws.getExact(x);
        double absErr = std::fabs(val - ref);
        maxAbsErr = std::max(maxAbsErr, absErr);
        meanAbsErr += absErr;
        //meanSquareErr += absErr * absErr;
    }
    meanAbsErr /= n;
    //meanSquareErr /= n;

    if (verbose) {
        std::cerr << "MaxAbsErr=" << maxAbsErr
                  << " MeanAbsErr=" << meanAbsErr
                  //<< " MeanSquareErr=" << meanSquareErr
                  << " with Points=" << points
                  << " TableSize=" << ws.getTableSize()
                  << "\n";
    }

    return { maxAbsErr, meanAbsErr };
}

TEST_CASE("[Interpolators] Windowed sinc precision")
{
    sfz::initializeInterpolators();

    double maxAbsTolerance = 5e-2;
    double meanAbsTolerance = 1e-3;

    auto Check = [=](std::pair<double, double> maxAndMeanErr) {
        REQUIRE(maxAndMeanErr.first < maxAbsTolerance);
        REQUIRE(maxAndMeanErr.second < meanAbsTolerance);
    };

    Check(windowedSincError(*sfz::SincInterpolatorTraits<8>::windowedSinc));
    Check(windowedSincError(*sfz::SincInterpolatorTraits<12>::windowedSinc));
    Check(windowedSincError(*sfz::SincInterpolatorTraits<16>::windowedSinc));
    Check(windowedSincError(*sfz::SincInterpolatorTraits<24>::windowedSinc));
    Check(windowedSincError(*sfz::SincInterpolatorTraits<36>::windowedSinc));
    Check(windowedSincError(*sfz::SincInterpolatorTraits<48>::windowedSinc));
    Check(windowedSincError(*sfz::SincInterpolatorTraits<60>::windowedSinc));
    Check(windowedSincError(*sfz::SincInterpolatorTraits<72>::windowedSinc));
}

template <sfz::InterpolatorModel M>
static void checkSupport()
{
    // Values outside of the support are NaN: reading any of them poisons the output
    constexpr auto support = sfz::interpolatorSupport(M);
    constexpr int center = 64;
    std::array<float, 2 * center> values;
    values.fill(std::numeric_limits<float>::quiet_NaN());
    for (int i = support.first; i <= support.last; ++i)
        values[center + i] = 1.0f;

    for (float coeff : { 0.0f, 0.25f, 0.5f, 0.75f, 0.999f })
        REQUIRE(std::isfinite(sfz::interpolate<M>(&values[center], coeff)));

    // Both ends of the support are actually read
    for (int end : { support.first, support.last }) {
        values[center + end] = std::numeric_limits<float>::quiet_NaN();
        const float coeff = (end == support.first) ? 0.25f : 0.75f;
        REQUIRE(std::isnan(sfz::interpolate<M>(&values[center], coeff)));
        values[center + end] = 1.0f;
    }
}

TEST_CASE("[Interpolators] Interpolators read exactly their support")
{
    sfz::initializeInterpolators();
    checkSupport<sfz::kInterpolatorNearest>();
    checkSupport<sfz::kInterpolatorLinear>();
    checkSupport<sfz::kInterpolatorHermite3>();
    checkSupport<sfz::kInterpolatorBspline3>();
    checkSupport<sfz::kInterpolatorSinc8>();
    checkSupport<sfz::kInterpolatorSinc12>();
    checkSupport<sfz::kInterpolatorSinc16>();
    checkSupport<sfz::kInterpolatorSinc24>();
    checkSupport<sfz::kInterpolatorSinc36>();
    checkSupport<sfz::kInterpolatorSinc48>();
    checkSupport<sfz::kInterpolatorSinc60>();
    checkSupport<sfz::kInterpolatorSinc72>();
}

#if SIMDE_NATURAL_VECTOR_SIZE_GE(128)
template <sfz::InterpolatorModel M>
static void checkX4MatchesScalar()
{
    using X4 = sfz::InterpolatorX4<M>;
    std::array<float, 64> values;
    for (size_t i = 0; i < values.size(); ++i)
        values[i] = std::sin(0.37f * i) + 0.25f * std::cos(1.91f * i);

    for (int trial = 0; trial < 200; ++trial) {
        // 4 frames at increasing positions, with coefficients over [0, 1)
        const int indices[4] = { 8 + trial % 7, 11 + trial % 5, 20, 20 + trial % 23 };
        float coeffs[4];
        for (int j = 0; j < 4; ++j)
            coeffs[j] = std::fmod(0.013f * trial + 0.29f * j, 1.0f);
        if (trial == 0)
            coeffs[0] = 0.0f;

        simde__m128 rows[4];
        float r[4][4];
        for (int k = 0; k < X4::numRows; ++k)
            for (int j = 0; j < 4; ++j)
                r[k][j] = values[indices[j] + X4::first + k];
        for (int k = 0; k < X4::numRows; ++k)
            rows[k] = simde_mm_loadu_ps(r[k]);

        float y[4];
        simde_mm_storeu_ps(y, X4::apply(X4::prepare(simde_mm_loadu_ps(coeffs)), rows));
        // Identical without -ffast-math; with it, the compiler may order the
        // sums differently in each version
        for (int j = 0; j < 4; ++j)
            REQUIRE(y[j] == Approx(sfz::interpolate<M>(&values[indices[j]], coeffs[j])).margin(1e-5));
    }
}

TEST_CASE("[Interpolators] 4-frame kernels match the per-frame kernels")
{
    checkX4MatchesScalar<sfz::kInterpolatorNearest>();
    checkX4MatchesScalar<sfz::kInterpolatorLinear>();
    checkX4MatchesScalar<sfz::kInterpolatorHermite3>();
}
#endif

template <sfz::InterpolatorModel M>
static void checkTwoChannels()
{
    std::array<float, 128> left;
    std::array<float, 128> right;
    for (size_t i = 0; i < left.size(); ++i) {
        left[i] = std::sin(0.21f * i);
        right[i] = std::cos(0.83f * i);
    }
    for (float coeff : { 0.0f, 0.1f, 0.5f, 0.77f, 0x1.fffffep-1f }) {
        const float* frames[2] = { &left[64], &right[64] };
        float outputs[2];
        sfz::interpolateChannels<M, 2>(frames, coeff, outputs);
        REQUIRE(outputs[0] == Approx(sfz::interpolate<M>(&left[64], coeff)).margin(1e-5));
        REQUIRE(outputs[1] == Approx(sfz::interpolate<M>(&right[64], coeff)).margin(1e-5));
    }
}

TEST_CASE("[Interpolators] Interpolating two channels matches one channel")
{
    sfz::initializeInterpolators();
    checkTwoChannels<sfz::kInterpolatorLinear>();
    checkTwoChannels<sfz::kInterpolatorHermite3>();
    checkTwoChannels<sfz::kInterpolatorBspline3>();
    checkTwoChannels<sfz::kInterpolatorSinc8>();
    checkTwoChannels<sfz::kInterpolatorSinc24>();
    checkTwoChannels<sfz::kInterpolatorSinc72>();
}
