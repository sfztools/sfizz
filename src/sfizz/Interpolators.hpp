// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Interpolators.h"
#include "WindowedSinc.h"
#include "MathHelpers.h"
#include "SIMDConfig.h"
#include <simde/simde-features.h>
#if SIMDE_NATURAL_VECTOR_SIZE_GE(128)
#include <simde/x86/sse.h>
#include <simde/x86/sse2.h>
#include <simde/arm/neon/addv.h>

#if defined(SIMDE_ARM_NEON_A32V7_NATIVE)
    #define simde__m128_to_simde_float32x4(a) simde__m128_to_neon_f32((a))
#elif defined(SIMDE_X86_SSE_NATIVE)
    #define simde__m128_to_simde_float32x4(a) simde_float32x4_from_m128(simde__m128_to_private((a)).n)
#elif defined(SIMDE_STATEMENT_EXPR_)
    #define simde__m128_to_simde_float32x4(a) SIMDE_STATEMENT_EXPR_(({ \
        simde__m128_private a_ = simde__m128_to_private((a)); \
        simde_float32x4_private r_; \
        r_.values = a_.f32; \
        simde_float32x4_from_private(r_); \
    }))
#endif

#endif /* SIMDE_NATURAL_VECTOR_SIZE_GE(128) */


namespace sfz {

template <InterpolatorModel M, class R>
class Interpolator;

template <InterpolatorModel M, class R>
inline R interpolate(const R* values, R coeff)
{
    return Interpolator<M, R>::process(values, coeff);
}

/**
 * @brief Interpolates channels one at a time, unless an interpolator
 *        specializes this to share its coefficients between channels.
 */
template <InterpolatorModel M, class R>
class ChannelInterpolator
{
public:
    template <size_t NumChannels>
    static inline void process(const R* const* values, R coeff, R* outputs)
    {
        for (size_t c = 0; c < NumChannels; ++c)
            outputs[c] = Interpolator<M, R>::process(values[c], coeff);
    }
};

template <InterpolatorModel M, size_t NumChannels, class R>
inline void interpolateChannels(const R* const* values, R coeff, R* outputs)
{
    ChannelInterpolator<M, R>::template process<NumChannels>(values, coeff, outputs);
}

//------------------------------------------------------------------------------
// Nearest

template <class R>
class Interpolator<kInterpolatorNearest, R>
{
public:
    static inline R process(const R* values, R coeff)
    {
        return values[coeff > static_cast<R>(0.5)];
    }
};

//------------------------------------------------------------------------------
// Linear

template <class R>
class Interpolator<kInterpolatorLinear, R>
{
public:
    static inline R process(const R* values, R coeff)
    {
        return values[0] * (static_cast<R>(1.0) - coeff) + values[1] * coeff;
    }
};

//------------------------------------------------------------------------------
// Hermite 3rd order, SSE specialization

#if SIMDE_NATURAL_VECTOR_SIZE_GE(128)
template <>
class Interpolator<kInterpolatorHermite3, float>
{
public:
    static inline float process(const float* values, float coeff)
    {
        simde__m128 x = simde_mm_sub_ps(simde_mm_setr_ps(-1, 0, 1, 2), simde_mm_set1_ps(coeff));
        simde__m128 h = hermite3x4(x);
        simde__m128 y = simde_mm_mul_ps(h, simde_mm_loadu_ps(values - 1));
        return simde_vaddvq_f32(simde__m128_to_simde_float32x4(y));
    }
};

template <>
class ChannelInterpolator<kInterpolatorHermite3, float>
{
public:
    template <size_t NumChannels>
    static inline void process(const float* const* values, float coeff, float* outputs)
    {
        simde__m128 x = simde_mm_sub_ps(simde_mm_setr_ps(-1, 0, 1, 2), simde_mm_set1_ps(coeff));
        simde__m128 h = hermite3x4(x);
        for (size_t c = 0; c < NumChannels; ++c) {
            simde__m128 y = simde_mm_mul_ps(h, simde_mm_loadu_ps(values[c] - 1));
            outputs[c] = simde_vaddvq_f32(simde__m128_to_simde_float32x4(y));
        }
    }
};
#endif

//------------------------------------------------------------------------------
// Hermite 3rd order, generic

template <class R>
class Interpolator<kInterpolatorHermite3, R>
{
public:
    static inline R process(const R* values, R coeff)
    {
        R y = 0;
        for (int i = -1; i < 3; ++i) {
            R h = hermite3<R>(i - coeff);
            y += h * values[i];
        }
        return y;
    }
};

//------------------------------------------------------------------------------
// B-spline 3rd order, SSE specialization

#if SIMDE_NATURAL_VECTOR_SIZE_GE(128)
template <>
class Interpolator<kInterpolatorBspline3, float>
{
public:
    static inline float process(const float* values, float coeff)
    {
        simde__m128 x = simde_mm_sub_ps(simde_mm_setr_ps(-1, 0, 1, 2), simde_mm_set1_ps(coeff));
        simde__m128 h = bspline3x4(x);
        simde__m128 y = simde_mm_mul_ps(h, simde_mm_loadu_ps(values - 1));
        return simde_vaddvq_f32(simde__m128_to_simde_float32x4(y));
    }
};

template <>
class ChannelInterpolator<kInterpolatorBspline3, float>
{
public:
    template <size_t NumChannels>
    static inline void process(const float* const* values, float coeff, float* outputs)
    {
        simde__m128 x = simde_mm_sub_ps(simde_mm_setr_ps(-1, 0, 1, 2), simde_mm_set1_ps(coeff));
        simde__m128 h = bspline3x4(x);
        for (size_t c = 0; c < NumChannels; ++c) {
            simde__m128 y = simde_mm_mul_ps(h, simde_mm_loadu_ps(values[c] - 1));
            outputs[c] = simde_vaddvq_f32(simde__m128_to_simde_float32x4(y));
        }
    }
};
#endif

//------------------------------------------------------------------------------
// B-spline 3rd order, generic

template <class R>
class Interpolator<kInterpolatorBspline3, R>
{
public:
    static inline R process(const R* values, R coeff)
    {
        R y = 0;
        for (int i = -1; i < 3; ++i) {
            R h = bspline3<R>(i - coeff);
            y += h * values[i];
        }
        return y;
    }
};

//------------------------------------------------------------------------------
// Windowed sinc

namespace SincInterpolatorDetail {
    // See sfizz wiki page "Resampling".
    constexpr size_t PointsMin = 8;
    constexpr size_t PointsMax = 72;

    // Adjust Kaiser window Beta as necessary.
    constexpr double BetaMin = 6.0;
    constexpr double BetaMax = 10.0;

    constexpr double getBetaForNumPoints(size_t points)
    {
        return BetaMin + (BetaMax - BetaMin) *
            (double(points - PointsMin) / double(PointsMax - PointsMin));
    }

    constexpr size_t getTableSizeForNumPoints(size_t /*points*/)
    {
        return 1u << 16;
    }
}

///
template <size_t Points>
struct SincInterpolatorTraits {
    static_assert(Points == 8  || Points == 12 || Points == 16 ||
                  Points == 24 || Points == 36 || Points == 48 ||
                  Points == 60 || Points == 72,
                  "Windowed sinc size is not acceptable");

    enum {
        TableSize = SincInterpolatorDetail::getTableSizeForNumPoints(Points)
    };

    static void initialize()
    {
        // Set the pointer only once, thread-safely: synths constructed later
        // must not rewrite it while others are reading it during rendering.
        static const FixedWindowedSinc<Points, TableSize> globalInstance(
            SincInterpolatorDetail::getBetaForNumPoints(Points));
        static const bool initialized = (windowedSinc = &globalInstance, true);
        static_cast<void>(initialized);
    }

    static const FixedWindowedSinc<Points, TableSize>* windowedSinc;
};

template <size_t Points>
const FixedWindowedSinc<Points, SincInterpolatorTraits<Points>::TableSize>*
SincInterpolatorTraits<Points>::windowedSinc = nullptr;

///
template <class R, size_t Points>
class SincInterpolator;

//------------------------------------------------------------------------------
// Windowed sinc any order, SSE specialization
#if SIMDE_NATURAL_VECTOR_SIZE_GE(128)
template <size_t Points>
class SincInterpolator<float, Points>
{
public:
    static_assert(Points % 4 == 0, "Windowed sinc must be multiple of 4");

    static inline float process(const float* values, float coeff)
    {
        const auto &ws = *SincInterpolatorTraits<Points>::windowedSinc;

        constexpr int j0 = 1 - int(Points) / 2;
        float x0 = j0 - coeff;

        simde__m128 y = simde_mm_set1_ps(0.0f);
        simde__m128 x = simde_mm_add_ps(simde_mm_set1_ps(x0), simde_mm_setr_ps(0, 1, 2, 3));
        int i = 0;
        do {
            simde__m128 h = ws.getUncheckedX4(x);
            y = simde_mm_add_ps(y, simde_mm_mul_ps(h, simde_mm_loadu_ps(&values[j0 + i])));
            x = simde_mm_add_ps(x, simde_mm_set1_ps(4.0f));
            i += 4;
        } while (i < static_cast<int>(Points));

        return simde_vaddvq_f32(simde__m128_to_simde_float32x4(y));
    }

    template <size_t NumChannels>
    static inline void processChannels(const float* const* values, float coeff, float* outputs)
    {
        const auto &ws = *SincInterpolatorTraits<Points>::windowedSinc;

        constexpr int j0 = 1 - int(Points) / 2;
        float x0 = j0 - coeff;

        simde__m128 h[Points / 4];
        simde__m128 x = simde_mm_add_ps(simde_mm_set1_ps(x0), simde_mm_setr_ps(0, 1, 2, 3));
        for (size_t k = 0; k < Points / 4; ++k) {
            h[k] = ws.getUncheckedX4(x);
            x = simde_mm_add_ps(x, simde_mm_set1_ps(4.0f));
        }

        for (size_t c = 0; c < NumChannels; ++c) {
            simde__m128 y = simde_mm_set1_ps(0.0f);
            for (size_t k = 0; k < Points / 4; ++k)
                y = simde_mm_add_ps(y, simde_mm_mul_ps(h[k], simde_mm_loadu_ps(&values[c][j0 + 4 * int(k)])));
            outputs[c] = simde_vaddvq_f32(simde__m128_to_simde_float32x4(y));
        }
    }
};

#define SFIZZ_SINC_SHARES_CHANNEL_COEFFS 1
#endif

//------------------------------------------------------------------------------
// Windowed sinc any order, generic
template <class R, size_t Points>
class SincInterpolator
{
public:
    static inline R process(const R* values, R coeff)
    {
        const auto &ws = *SincInterpolatorTraits<Points>::windowedSinc;

        int j0 = 1 - int(Points) / 2;

        R h[Points];
        for (int i = 0; i < int(Points); ++i)
            h[i] = R(ws.getUnchecked(j0 - coeff + i));

        R y = h[0] * values[j0];
        for (int i = 1; i < int(Points); ++i)
            y += h[i] * values[j0 + i];

        return y;
    }
};

template <class R>
class Interpolator<kInterpolatorSinc8, R> : public SincInterpolator<R, 8> {};
template <class R>
class Interpolator<kInterpolatorSinc12, R> : public SincInterpolator<R, 12> {};
template <class R>
class Interpolator<kInterpolatorSinc16, R> : public SincInterpolator<R, 16> {};
template <class R>
class Interpolator<kInterpolatorSinc24, R> : public SincInterpolator<R, 24> {};
template <class R>
class Interpolator<kInterpolatorSinc36, R> : public SincInterpolator<R, 36> {};
template <class R>
class Interpolator<kInterpolatorSinc48, R> : public SincInterpolator<R, 48> {};
template <class R>
class Interpolator<kInterpolatorSinc60, R> : public SincInterpolator<R, 60> {};
template <class R>
class Interpolator<kInterpolatorSinc72, R> : public SincInterpolator<R, 72> {};

#if defined(SFIZZ_SINC_SHARES_CHANNEL_COEFFS)
template <size_t Points>
class SincChannelInterpolator
{
public:
    template <size_t NumChannels>
    static inline void process(const float* const* values, float coeff, float* outputs)
    {
        SincInterpolator<float, Points>::template processChannels<NumChannels>(values, coeff, outputs);
    }
};

template <>
class ChannelInterpolator<kInterpolatorSinc8, float> : public SincChannelInterpolator<8> {};
template <>
class ChannelInterpolator<kInterpolatorSinc12, float> : public SincChannelInterpolator<12> {};
template <>
class ChannelInterpolator<kInterpolatorSinc16, float> : public SincChannelInterpolator<16> {};
template <>
class ChannelInterpolator<kInterpolatorSinc24, float> : public SincChannelInterpolator<24> {};
template <>
class ChannelInterpolator<kInterpolatorSinc36, float> : public SincChannelInterpolator<36> {};
template <>
class ChannelInterpolator<kInterpolatorSinc48, float> : public SincChannelInterpolator<48> {};
template <>
class ChannelInterpolator<kInterpolatorSinc60, float> : public SincChannelInterpolator<60> {};
template <>
class ChannelInterpolator<kInterpolatorSinc72, float> : public SincChannelInterpolator<72> {};

#undef SFIZZ_SINC_SHARES_CHANNEL_COEFFS
#endif


//------------------------------------------------------------------------------
// Vertical 4-frame interpolators
//
// These interpolate 4 output frames at once, with lane j of every vector
// belonging to output frame j. The caller gathers `rows[k]`, the source value
// at offset `first + k` from the integral position of each frame. Each lane
// does the same operations in the same order as `Interpolator<M, float>::process`,
// so the results are identical unless the compiler reorders them (-ffast-math).

#if SIMDE_NATURAL_VECTOR_SIZE_GE(128)
template <InterpolatorModel M>
struct InterpolatorX4 {
    static constexpr bool available = false;
};

template <>
struct InterpolatorX4<kInterpolatorNearest> {
    static constexpr bool available = true;
    static constexpr int first = 0;
    static constexpr int numRows = 2;
    struct Coeffs { simde__m128 upper; };
    static inline Coeffs prepare(simde__m128 coeff)
    {
        return { simde_mm_cmpgt_ps(coeff, simde_mm_set1_ps(0.5f)) };
    }
    static inline simde__m128 apply(const Coeffs& k, const simde__m128* rows)
    {
        return simde_mm_or_ps(simde_mm_and_ps(k.upper, rows[1]), simde_mm_andnot_ps(k.upper, rows[0]));
    }
};

template <>
struct InterpolatorX4<kInterpolatorLinear> {
    static constexpr bool available = true;
    static constexpr int first = 0;
    static constexpr int numRows = 2;
    struct Coeffs { simde__m128 h0, h1; };
    static inline Coeffs prepare(simde__m128 coeff)
    {
        return { simde_mm_sub_ps(simde_mm_set1_ps(1.0f), coeff), coeff };
    }
    static inline simde__m128 apply(const Coeffs& k, const simde__m128* rows)
    {
        return simde_mm_add_ps(simde_mm_mul_ps(rows[0], k.h0), simde_mm_mul_ps(rows[1], k.h1));
    }
};

template <>
struct InterpolatorX4<kInterpolatorHermite3> {
    static constexpr bool available = true;
    static constexpr int first = -1;
    static constexpr int numRows = 4;
    struct Coeffs { simde__m128 h[4]; };
    static inline Coeffs prepare(simde__m128 coeff)
    {
        // hermite3x4() of the distances to the taps -1, 0, 1, 2. The distances
        // to the inner taps are in [0, 1] and the outer ones in [1, 2], so each
        // tap needs one branch of the piecewise polynomial. At a distance of 1
        // both branches are exactly +0.
        const simde__m128 one = simde_mm_set1_ps(1.0f);
        const simde__m128 x[4] = {
            simde_x_mm_abs_ps(simde_mm_sub_ps(simde_mm_set1_ps(-1.0f), coeff)),
            simde_x_mm_abs_ps(simde_mm_sub_ps(simde_mm_set1_ps(0.0f), coeff)),
            simde_x_mm_abs_ps(simde_mm_sub_ps(one, coeff)),
            simde_x_mm_abs_ps(simde_mm_sub_ps(simde_mm_set1_ps(2.0f), coeff)),
        };
        Coeffs k;
        for (int t = 0; t < 4; ++t) {
            simde__m128 x2 = simde_mm_mul_ps(x[t], x[t]);
            simde__m128 x3 = simde_mm_mul_ps(x2, x[t]);
            simde__m128 q = simde_mm_mul_ps(simde_mm_set1_ps(5./2.), x2);
            if (t == 1 || t == 2)
                k.h[t] = simde_mm_add_ps(simde_mm_sub_ps(one, q), simde_mm_mul_ps(simde_mm_set1_ps(3./2.), x3));
            else
                k.h[t] = simde_mm_sub_ps(simde_mm_add_ps(simde_mm_sub_ps(simde_mm_set1_ps(2), simde_mm_mul_ps(simde_mm_set1_ps(4), x[t])), q), simde_mm_mul_ps(simde_mm_set1_ps(1./2.), x3));
        }
        return k;
    }
    static inline simde__m128 apply(const Coeffs& k, const simde__m128* rows)
    {
        simde__m128 y[4];
        for (int t = 0; t < 4; ++t)
            y[t] = simde_mm_mul_ps(k.h[t], rows[t]);
        // Sum in the order of simde_vaddvq_f32 in the scalar version
#if defined(SIMDE_ARM_NEON_A64V8_NATIVE)
        return simde_mm_add_ps(simde_mm_add_ps(y[0], y[1]), simde_mm_add_ps(y[2], y[3]));
#else
        // which is a sequential sum starting from 0
        simde__m128 r = simde_mm_add_ps(simde_mm_setzero_ps(), y[0]);
        r = simde_mm_add_ps(r, y[1]);
        r = simde_mm_add_ps(r, y[2]);
        return simde_mm_add_ps(r, y[3]);
#endif
    }
};
#endif

} // namespace sfz
