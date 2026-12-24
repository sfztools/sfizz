// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "st_audiofile.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Buffered stream over a st_io, with the semantics of a stdio FILE
 * opened for reading: one can seek past the end, where nothing is read.
 */
typedef struct st_stream {
    st_io io;
    uint64_t position;
    uint64_t buffer_start;
    size_t buffer_size;
    unsigned char buffer[4096];
} st_stream;

void st_stream_init(st_stream* stream, const st_io* io);
size_t st_stream_read(st_stream* stream, void* data, size_t count);
int st_stream_getc(st_stream* stream);
int st_stream_seek(st_stream* stream, int64_t offset, int origin);
int64_t st_stream_tell(st_stream* stream);
int64_t st_stream_size(st_stream* stream);

#ifdef __cplusplus
} // extern "C"
#endif
