// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// Makes the code included after this header use st_stream instead of the stdio
// files, for the libraries which only read from a FILE. Only to be included in
// a source file made for one such library.

#pragma once
// Every system header that these libraries use has to come before the macros
#include <assert.h>
#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include "st_stream.h"

static inline size_t st_stdio_fread(void* data, size_t size, size_t count, st_stream* stream)
{
    return (size == 0) ? 0 : (st_stream_read(stream, data, size * count) / size);
}

// The owner of the stream closes it
static inline int st_stdio_fclose(st_stream* stream)
{
    (void)stream;
    return 0;
}

// The streams are never opened by name, and never written
static inline st_stream* st_stdio_fopen(const void* name, const void* mode)
{
    (void)name;
    (void)mode;
    return NULL;
}

static inline int st_stdio_fopen_s(st_stream** stream, const void* name, const void* mode)
{
    *stream = st_stdio_fopen(name, mode);
    return -1;
}

static inline size_t st_stdio_fwrite(const void* data, size_t size, size_t count, st_stream* stream)
{
    (void)data;
    (void)size;
    (void)count;
    (void)stream;
    return 0;
}

static inline int st_stdio_fputc(int c, st_stream* stream)
{
    (void)c;
    (void)stream;
    return EOF;
}

#undef FILE
#undef fopen
#undef fopen_s
#undef _wfopen
#undef fclose
#undef fread
#undef fwrite
#undef fgetc
#undef getc
#undef fputc
#undef putc
#undef fseek
#undef fseeko
#undef _fseeki64
#undef ftell
#undef ftello
#undef _ftelli64

#define FILE st_stream
#define fopen st_stdio_fopen
#define fopen_s st_stdio_fopen_s
#define _wfopen st_stdio_fopen
#define fclose st_stdio_fclose
#define fread st_stdio_fread
#define fwrite st_stdio_fwrite
#define fgetc st_stream_getc
#define getc st_stream_getc
#define fputc st_stdio_fputc
#define putc st_stdio_fputc
#define fseek st_stream_seek
#define fseeko st_stream_seek
#define _fseeki64 st_stream_seek
#define ftell st_stream_tell
#define ftello st_stream_tell
#define _ftelli64 st_stream_tell
