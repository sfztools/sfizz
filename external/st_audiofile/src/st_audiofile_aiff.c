// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// Before the macros, which are only for libaiff
#include "st_audiofile_libs.h"
#include "st_stream_stdio.h"
#include "libaiff.all.c"

AIFF_Ref st_aiff_open_stream(st_stream* stream)
{
    return AIFF_ReadOpen(stream, F_RDONLY);
}
