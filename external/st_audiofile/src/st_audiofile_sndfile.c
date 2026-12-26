// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "st_audiofile.h"
#if defined(ST_AUDIO_FILE_USE_SNDFILE)
#if defined(_WIN32)
#include <windows.h>
#define ENABLE_SNDFILE_WINDOWS_PROTOTYPES 1
#endif
#include <sndfile.h>
#include <stdlib.h>
#include <string.h>

struct st_audio_file {
    SNDFILE* snd;
    SF_INFO info;
    // What the virtual IO reads from, and the position in it
    st_io io;
    sf_count_t offset;
};

static sf_count_t sndfile_io_get_filelen(void* user_data)
{
    struct st_audio_file* af = user_data;
    return af->io.size(af->io.user_data);
}

static sf_count_t sndfile_io_seek(sf_count_t offset, int whence, void* user_data)
{
    struct st_audio_file* af = user_data;
    sf_count_t base = 0;
    if (whence == SEEK_CUR)
        base = af->offset;
    else if (whence == SEEK_END)
        base = af->io.size(af->io.user_data);

    // The sizes in a damaged file can add up past what the offset holds
    if (base < 0 || offset > INT64_MAX - base || base + offset < 0)
        return -1;

    af->offset = base + offset;
    return af->offset;
}

static sf_count_t sndfile_io_read(void* ptr, sf_count_t count, void* user_data)
{
    struct st_audio_file* af = user_data;
    sf_count_t total = 0;
    while (total < count) {
        const int64_t got = af->io.read(af->io.user_data,
            (uint64_t)(af->offset + total), (char*)ptr + total, (size_t)(count - total));
        if (got <= 0)
            break;

        total += got;
    }

    af->offset += total;
    return total;
}

static sf_count_t sndfile_io_write(const void* ptr, sf_count_t count, void* user_data)
{
    (void)ptr;
    (void)count;
    (void)user_data;
    return -1;
}

static sf_count_t sndfile_io_tell(void* user_data)
{
    const struct st_audio_file* af = user_data;
    return af->offset;
}

st_audio_file* st_open_io(const st_io* io, const char* name)
{
    // libsndfile only takes a name along with a file that it opens itself
    (void)name;

    st_audio_file* af = (st_audio_file*)malloc(sizeof(st_audio_file));
    if (!af)
        return NULL;

    memset(&af->info, 0, sizeof(SF_INFO));
    af->io = *io;
    af->offset = 0;

    SF_VIRTUAL_IO virtual_io = {
        .get_filelen = sndfile_io_get_filelen,
        .seek = sndfile_io_seek,
        .read = sndfile_io_read,
        .write = sndfile_io_write,
        .tell = sndfile_io_tell
    };

    af->snd = sf_open_virtual(&virtual_io, SFM_READ, &af->info, af);
    if (!af->snd) {
        free(af);
        return NULL;
    }

    return af;
}

st_audio_file* st_open_file(const char* filename)
{
    st_audio_file* af = (st_audio_file*)malloc(sizeof(st_audio_file));
    if (!af)
        return NULL;

    memset(&af->info, 0, sizeof(SF_INFO));

    af->snd = sf_open(filename, SFM_READ, &af->info);
    if (!af->snd) {
        free(af);
        return NULL;
    }

    return af;
}

#if defined(_WIN32)
st_audio_file* st_open_file_w(const wchar_t* filename)
{
    st_audio_file* af = (st_audio_file*)malloc(sizeof(st_audio_file));
    if (!af)
        return NULL;

    memset(&af->info, 0, sizeof(SF_INFO));

    af->snd = sf_wchar_open(filename, SFM_READ, &af->info);
    if (!af->snd) {
        free(af);
        return NULL;
    }

    return af;
}
#endif

void st_close(st_audio_file* af)
{
    if (af->snd)
        sf_close(af->snd);

    free(af);
}

int st_get_type(st_audio_file* af)
{
    int type = st_audio_file_other;

    switch (af->info.format & SF_FORMAT_TYPEMASK) {
    case SF_FORMAT_WAV:
        type = st_audio_file_wav;
        break;
    case SF_FORMAT_FLAC:
        type = st_audio_file_flac;
        break;
    case SF_FORMAT_AIFF:
        type = st_audio_file_aiff;
        break;
    case SF_FORMAT_OGG:
        type = st_audio_file_ogg;
        break;
    }

    return type;
}

uint32_t st_get_channels(st_audio_file* af)
{
    return af->info.channels;
}

float st_get_sample_rate(st_audio_file* af)
{
    return af->info.samplerate;
}

uint64_t st_get_frame_count(st_audio_file* af)
{
    return af->info.frames;
}

bool st_seek(st_audio_file* af, uint64_t frame)
{
    return sf_seek(af->snd, frame, SEEK_SET) != -1;
}

uint64_t st_read_s16(st_audio_file* af, int16_t* buffer, uint64_t count)
{
    return sf_readf_short(af->snd, buffer, count);
}

uint64_t st_read_f32(st_audio_file* af, float* buffer, uint64_t count)
{
    return sf_readf_float(af->snd, buffer, count);
}

SNDFILE* st_get_sndfile_handle(st_audio_file* af)
{
    return af->snd;
}

int st_get_sndfile_format(st_audio_file* af)
{
    return af->info.format;
}

#endif // defined(ST_AUDIO_FILE_USE_SNDFILE)
