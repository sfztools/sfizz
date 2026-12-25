// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "st_stream.h"
#include <stdio.h>
#include <string.h>

void st_stream_init(st_stream* stream, const st_io* io)
{
    stream->io = *io;
    stream->position = 0;
    stream->buffer_start = 0;
    stream->buffer_size = 0;
}

static size_t st_stream_read_io(st_stream* stream, void* data, size_t count)
{
    size_t total = 0;
    while (total < count) {
        const int64_t got = stream->io.read(stream->io.user_data,
            stream->position + total, (unsigned char*)data + total, count - total);
        if (got <= 0)
            break;

        total += (size_t)got;
    }
    return total;
}

size_t st_stream_read(st_stream* stream, void* data, size_t count)
{
    unsigned char* output = (unsigned char*)data;
    size_t total = 0;

    while (total < count) {
        const uint64_t offset = stream->position - stream->buffer_start;
        if (stream->position >= stream->buffer_start && offset < stream->buffer_size) {
            size_t copied = stream->buffer_size - (size_t)offset;
            if (copied > count - total)
                copied = count - total;

            memcpy(output + total, stream->buffer + offset, copied);
            stream->position += copied;
            total += copied;
            continue;
        }

        if (count - total >= sizeof(stream->buffer)) {
            const size_t got = st_stream_read_io(stream, output + total, count - total);
            stream->position += got;
            total += got;
            break;
        }

        stream->buffer_start = stream->position;
        stream->buffer_size = st_stream_read_io(stream, stream->buffer, sizeof(stream->buffer));
        if (stream->buffer_size == 0)
            break;
    }

    return total;
}

int st_stream_getc(st_stream* stream)
{
    unsigned char byte;
    return (st_stream_read(stream, &byte, 1) == 1) ? byte : EOF;
}

int st_stream_seek(st_stream* stream, int64_t offset, int origin)
{
    int64_t base = 0;
    if (origin == SEEK_CUR)
        base = (int64_t)stream->position;
    else if (origin == SEEK_END)
        base = st_stream_size(stream);

    // The sizes in a damaged file can add up past what the offset holds
    if (base < 0 || offset > INT64_MAX - base || base + offset < 0)
        return -1;

    stream->position = (uint64_t)(base + offset);
    return 0;
}

int64_t st_stream_tell(st_stream* stream)
{
    return (int64_t)stream->position;
}

int64_t st_stream_size(st_stream* stream)
{
    return stream->io.size(stream->io.user_data);
}
