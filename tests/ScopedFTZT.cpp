// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "sfizz/ScopedFTZ.h"
#include "sfizz/SIMDConfig.h"
#include "Catch.h"
#include <cstdint>
#if SFIZZ_HAVE_SSE
#include <pmmintrin.h>
#endif

namespace {

// The floating-point control register holding the flush-to-zero bit, or 0 where there is none
uintptr_t fpControlRegister()
{
    uintptr_t value = 0;
#if SFIZZ_HAVE_SSE
    value = _mm_getcsr();
#elif SFIZZ_HAVE_NEON && SFIZZ_CPU_FAMILY_ARM
    asm volatile("vmrs %0, fpscr" : "=r"(value));
#elif SFIZZ_HAVE_NEON && SFIZZ_CPU_FAMILY_AARCH64
    asm volatile("mrs %0, fpcr" : "=r"(value));
#endif
    return value;
}

}

TEST_CASE("[ScopedFTZ] Restores the floating-point control register")
{
    const uintptr_t before = fpControlRegister();
    {
        ScopedFTZ ftz;
#if SFIZZ_HAVE_SSE || SFIZZ_HAVE_NEON
        // The test thread runs without flush-to-zero, so the scope must change the register
        REQUIRE(fpControlRegister() != before);
#endif
    }
    REQUIRE(fpControlRegister() == before);
}
