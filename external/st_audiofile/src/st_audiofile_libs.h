// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "dr_wav.h"
#include "dr_flac.h"
#include "dr_mp3.h"
#include "libaiff/libaiff.h"
#include "wavpack.h"
#include "st_stream.h"

// The Vorbis decoder is built to read from a st_stream instead of a FILE,
// see st_audiofile_vorbis.c
#include <stdio.h>
#define FILE st_stream
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"
#undef STB_VORBIS_HEADER_ONLY
#undef FILE

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Open an AIFF file, which reads from the stream until it is closed.
 */
AIFF_Ref st_aiff_open_stream(st_stream* stream);

#ifdef __cplusplus
} // extern "C"
#endif
