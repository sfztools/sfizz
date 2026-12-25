// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "st_audiofile.h"
#if !defined(ST_AUDIO_FILE_USE_SNDFILE)
#include "st_audiofile_libs.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#define WAVPACK_MEMORY_ASSUMED_VERSION 5

struct st_audio_file {
    int type;
    union {
        drwav *wav;
        drflac *flac;
        AIFF_Ref aiff;
        drmp3 *mp3;
        stb_vorbis* ogg;
        WavpackContext* wv;
    };

    union {
        struct { uint32_t channels; float sample_rate; uint64_t frames; } aiff;
        struct { uint64_t frames; } mp3;
        struct { uint32_t channels; float sample_rate; uint64_t frames; } ogg;
        struct { uint32_t channels; float sample_rate; uint64_t frames; int bitrate; int mode; } wv;
        struct { uint32_t channels; float sample_rate; uint64_t frames; uint32_t bytes_per_sample; } raw;
    } cache;

    union {
        stb_vorbis_alloc ogg;
    } alloc;

    // What the decoder reads from, unless it was opened from memory
    st_stream stream;
    // The file opened by name, if any, and the position in it
    FILE* file;
    uint64_t file_position;
};

// Each opener returns st_open_ok when the file was opened as its format,
// st_open_not_this_format when the next format should be tried, and
// st_open_failed when the file is of this format but cannot be used.
// They read from the start of `af->stream`.
// Openers never free `af`: the caller owns it.
typedef enum st_open_result {
    st_open_failed = -1,
    st_open_not_this_format = 0,
    st_open_ok = 1,
} st_open_result;

static size_t st_dr_read(void* user_data, void* buffer, size_t count)
{
    return st_stream_read((st_stream*)user_data, buffer, count);
}

static drwav_bool32 st_drwav_seek(void* user_data, int offset, drwav_seek_origin origin)
{
    return st_stream_seek((st_stream*)user_data, offset,
        (origin == drwav_seek_origin_current) ? SEEK_CUR : SEEK_SET) == 0;
}

static drflac_bool32 st_drflac_seek(void* user_data, int offset, drflac_seek_origin origin)
{
    return st_stream_seek((st_stream*)user_data, offset,
        (origin == drflac_seek_origin_current) ? SEEK_CUR : SEEK_SET) == 0;
}

static drmp3_bool32 st_drmp3_seek(void* user_data, int offset, drmp3_seek_origin origin)
{
    return st_stream_seek((st_stream*)user_data, offset,
        (origin == drmp3_seek_origin_current) ? SEEK_CUR : SEEK_SET) == 0;
}

static st_open_result st_open_stream_wav(const char* name, st_audio_file* af)
{
    (void)name;
    af->wav = (drwav*)malloc(sizeof(drwav));
    if (!af->wav)
        return st_open_failed;
    drwav_bool32 ok = drwav_init(af->wav, &st_dr_read, &st_drwav_seek, &af->stream, NULL);
    if (!ok) {
        free(af->wav);
        return st_open_not_this_format;
    }
    af->type = st_audio_file_wav;
    return st_open_ok;
}

static st_open_result st_open_stream_flac(const char* name, st_audio_file* af)
{
    (void)name;
    af->flac = drflac_open(&st_dr_read, &st_drflac_seek, &af->stream, NULL);
    if (!af->flac)
        return st_open_not_this_format;
    af->type = st_audio_file_flac;
    return st_open_ok;
}

static st_open_result st_open_stream_aiff(const char* name, st_audio_file* af)
{
    (void)name;
    af->aiff = st_aiff_open_stream(&af->stream);
    if (!af->aiff)
        return st_open_not_this_format;
    int channels;
    double sample_rate;
    uint64_t frames;
    if (AIFF_GetAudioFormat(af->aiff, &frames, &channels, &sample_rate, NULL, NULL) == -1) {
        AIFF_CloseFile(af->aiff);
        return st_open_failed;
    }
    af->cache.aiff.channels = (uint32_t)channels;
    af->cache.aiff.sample_rate = (float)sample_rate;
    af->cache.aiff.frames = frames;
    af->type = st_audio_file_aiff;
    return st_open_ok;
}

static st_open_result st_open_stream_ogg(const char* name, st_audio_file* af)
{
    (void)name;
    int err = 0;
    char* alloc_buffer = NULL;
    int alloc_size = 0;
    const int alloc_max_size = 16 * 1024 * 1024;

    af->alloc.ogg.alloc_buffer = NULL;
    af->alloc.ogg.alloc_buffer_length_in_bytes = 0;

    int try_again;
    do {
        st_stream_seek(&af->stream, 0, SEEK_SET);
        af->ogg = stb_vorbis_open_file(&af->stream, 0, &err, &af->alloc.ogg);
        try_again = 0;
        if (!af->ogg && err == VORBIS_outofmem) {
            int next_size = alloc_size ? (int)(alloc_size * 3L / 2) : (128 * 1024);
            if (next_size <= alloc_max_size) {
                free(alloc_buffer);
                alloc_size = next_size;
                alloc_buffer = (char*)malloc(alloc_size);
                af->alloc.ogg.alloc_buffer = alloc_buffer;
                af->alloc.ogg.alloc_buffer_length_in_bytes = alloc_size;
                try_again = alloc_buffer != NULL;
            }
        }
    } while (try_again);

    if (!af->ogg) {
        free(alloc_buffer);
        return st_open_not_this_format;
    }
    af->cache.ogg.frames = stb_vorbis_stream_length_in_samples(af->ogg);
    if (af->cache.ogg.frames == 0) {
        stb_vorbis_close(af->ogg);
        free(alloc_buffer);
        return st_open_failed;
    }
    stb_vorbis_info info = stb_vorbis_get_info(af->ogg);
    af->cache.ogg.channels = info.channels;
    af->cache.ogg.sample_rate = info.sample_rate;
    af->type = st_audio_file_ogg;
    return st_open_ok;
}

static st_open_result st_open_stream_mp3(const char* name, st_audio_file* af)
{
    (void)name;
    af->mp3 = (drmp3*)malloc(sizeof(drmp3));
    if (!af->mp3)
        return st_open_failed;
    drmp3_bool32 ok = drmp3_init(af->mp3, &st_dr_read, &st_drmp3_seek, &af->stream, NULL);
    if (!ok) {
        free(af->mp3);
        return st_open_not_this_format;
    }
    af->cache.mp3.frames = drmp3_get_pcm_frame_count(af->mp3);
    if (af->cache.mp3.frames == 0) {
        drmp3_uninit(af->mp3);
        free(af->mp3);
        return st_open_failed;
    }
    af->type = st_audio_file_mp3;
    return st_open_ok;
}

static int32_t st_wv_read_bytes(void* id, void* data, int32_t count)
{
    return (count > 0) ? (int32_t)st_stream_read((st_stream*)id, data, (size_t)count) : 0;
}

static int64_t st_wv_get_pos(void* id)
{
    return st_stream_tell((st_stream*)id);
}

static int st_wv_set_pos_abs(void* id, int64_t position)
{
    return st_stream_seek((st_stream*)id, position, SEEK_SET);
}

static int st_wv_set_pos_rel(void* id, int64_t delta, int mode)
{
    return st_stream_seek((st_stream*)id, delta, mode);
}

// Only called with the byte that was just read
static int st_wv_push_back_byte(void* id, int c)
{
    return (st_stream_seek((st_stream*)id, -1, SEEK_CUR) == 0) ? c : EOF;
}

static int64_t st_wv_get_length(void* id)
{
    const int64_t size = st_stream_size((st_stream*)id);
    return (size > 0) ? size : 0;
}

static int st_wv_can_seek(void* id)
{
    (void)id;
    return 1;
}

static WavpackStreamReader64 st_wv_reader = {
    .read_bytes = &st_wv_read_bytes,
    .get_pos = &st_wv_get_pos,
    .set_pos_abs = &st_wv_set_pos_abs,
    .set_pos_rel = &st_wv_set_pos_rel,
    .push_back_byte = &st_wv_push_back_byte,
    .get_length = &st_wv_get_length,
    .can_seek = &st_wv_can_seek,
};

static st_open_result st_open_stream_wv(const char* name, st_audio_file* af)
{
    (void)name;
    af->wv = WavpackOpenFileInputEx64(&st_wv_reader, &af->stream, NULL, NULL, 0, 0);
    if (!af->wv)
        return st_open_not_this_format;
    af->cache.wv.channels = (uint32_t)WavpackGetNumChannels(af->wv);
    af->cache.wv.sample_rate = (float)WavpackGetSampleRate(af->wv);
    af->cache.wv.frames = (uint64_t)WavpackGetNumSamples64(af->wv);
    af->cache.wv.bitrate = WavpackGetBitsPerSample(af->wv);
    af->cache.wv.mode = WavpackGetMode(af->wv);
    af->type = st_audio_file_wv;
    return st_open_ok;
}

// ARIA raw audio: headerless little-endian PCM, whose format is encoded in
// the file name as `<name>_CCCCBBRR.audio`, with 8 hexadecimal digits:
// CCCC the channel count (1 or 2), BB the bit depth (16 or 24) and RR the
// sample rate in kHz (44, 48, 88, 96 or 192).
static int st_parse_raw_pcm_name(const char* name,
    uint32_t* channels, uint32_t* bytes_per_sample, float* sample_rate)
{
    const size_t length = strlen(name);

    // "_" + 8 hex digits + ".audio"
    const size_t suffix_length = 15;
    if (length < suffix_length)
        return 0;

    char suffix[16];
    for (size_t i = 0; i < suffix_length; ++i) {
        const int c = (unsigned char)name[length - suffix_length + i];
        suffix[i] = (char)((c >= 'A' && c <= 'Z') ? (c - 'A' + 'a') : c);
    }
    suffix[suffix_length] = '\0';

    if (suffix[0] != '_' || strcmp(&suffix[9], ".audio") != 0)
        return 0;

    uint32_t code = 0;
    for (size_t i = 1; i < 9; ++i) {
        char c = suffix[i];
        uint32_t digit;
        if (c >= '0' && c <= '9')
            digit = (uint32_t)(c - '0');
        else if (c >= 'a' && c <= 'f')
            digit = (uint32_t)(c - 'a' + 10);
        else
            return 0;
        code = (code << 4) | digit;
    }

    switch (code & 0xff) {
    case 44: *sample_rate = 44100.0f; break;
    case 48: *sample_rate = 48000.0f; break;
    case 88: *sample_rate = 88200.0f; break;
    case 96: *sample_rate = 96000.0f; break;
    case 192: *sample_rate = 192000.0f; break;
    default: return 0;
    }

    switch ((code >> 8) & 0xff) {
    case 16: *bytes_per_sample = 2; break;
    case 24: *bytes_per_sample = 3; break;
    default: return 0;
    }

    switch (code >> 16) {
    case 1: *channels = 1; break;
    case 2: *channels = 2; break;
    default: return 0;
    }

    return 1;
}

static st_open_result st_open_stream_raw_pcm(const char* name, st_audio_file* af)
{
    uint32_t channels;
    uint32_t bytes_per_sample;
    float sample_rate;
    if (!st_parse_raw_pcm_name(name, &channels, &bytes_per_sample, &sample_rate))
        return st_open_not_this_format;

    const int64_t size = st_stream_size(&af->stream);
    const uint64_t frame_size = (uint64_t)channels * bytes_per_sample;
    if (size <= 0 || (uint64_t)size % frame_size != 0)
        return st_open_failed;

    af->cache.raw.channels = channels;
    af->cache.raw.sample_rate = sample_rate;
    af->cache.raw.frames = (uint64_t)size / frame_size;
    af->cache.raw.bytes_per_sample = bytes_per_sample;
    af->type = st_audio_file_raw_pcm;
    return st_open_ok;
}

// Reads up to `count` frames of raw PCM into `buffer`, as int16_t samples
// when `as_float` is 0 and as float samples otherwise. Returns the number of
// frames read.
static uint64_t st_read_raw_pcm(st_audio_file* af, void* buffer, uint64_t count, int as_float)
{
    const uint32_t channels = af->cache.raw.channels;
    const uint32_t bytes_per_sample = af->cache.raw.bytes_per_sample;
    const uint32_t frame_size = channels * bytes_per_sample;
    unsigned char chunk[4096];
    const uint64_t frames_per_chunk = sizeof(chunk) / frame_size;

    uint64_t frames_read = 0;
    while (frames_read < count) {
        uint64_t frames = count - frames_read;
        if (frames > frames_per_chunk)
            frames = frames_per_chunk;
        const size_t got = st_stream_read(&af->stream, chunk, frame_size * (size_t)frames) / frame_size;
        const size_t samples = got * channels;
        const uint64_t offset = frames_read * channels;
        for (size_t i = 0; i < samples; ++i) {
            // Left-align the sample in 32 bits
            const unsigned char* b = &chunk[i * bytes_per_sample];
            const int32_t value = (int32_t)((bytes_per_sample == 2) ?
                ((uint32_t)b[0] << 16) | ((uint32_t)b[1] << 24) :
                ((uint32_t)b[0] << 8) | ((uint32_t)b[1] << 16) | ((uint32_t)b[2] << 24));
            if (as_float)
                ((float*)buffer)[offset + i] = (float)(value / 2147483648.0);
            else
                ((int16_t*)buffer)[offset + i] = (int16_t)(value >> 16);
        }
        frames_read += got;
        if (got < frames)
            break;
    }
    return frames_read;
}

typedef st_open_result (*st_stream_opener)(const char* name, st_audio_file* af);

// The openers with the extensions they handle, in the order they are probed
// when the extension gives no hint or the file does not match its extension.
static const struct {
    st_stream_opener open;
    const char* extensions[4];
} st_openers[] = {
    { &st_open_stream_wav, { "wav" } },
    { &st_open_stream_flac, { "flac" } },
    { &st_open_stream_aiff, { "aif", "aiff", "aifc" } },
    { &st_open_stream_ogg, { "ogg" } },
    { &st_open_stream_mp3, { "mp3" } },
    { &st_open_stream_wv, { "wv" } },
    { &st_open_stream_raw_pcm, { "audio" } },
};

static const size_t st_num_openers = sizeof(st_openers) / sizeof(st_openers[0]);

static int st_ascii_tolower(int c)
{
    return (c >= 'A' && c <= 'Z') ? (c - 'A' + 'a') : c;
}

// Compares the extension starting at `ext` with `ref`, ignoring ASCII case.
static int st_extension_equals(const char* ext, const char* ref)
{
    size_t i = 0;
    for (;; ++i) {
        const int c = (unsigned char)ext[i];
        if (st_ascii_tolower(c) != ref[i])
            return 0;
        if (c == 0)
            return 1;
    }
}

// Returns the index of the opener handling the extension of the file name,
// or st_num_openers when the extension is unknown.
static size_t st_opener_from_extension(const char* name)
{
    const char* ext = NULL;
    for (const char* p = name; *p; ++p) {
        if (*p == '.')
            ext = p + 1;
        else if (*p == '/' || *p == '\\')
            ext = NULL;
    }

    if (!ext)
        return st_num_openers;

    for (size_t i = 0; i < st_num_openers; ++i) {
        for (size_t j = 0; j < 4 && st_openers[i].extensions[j]; ++j) {
            if (st_extension_equals(ext, st_openers[i].extensions[j]))
                return i;
        }
    }
    return st_num_openers;
}

static st_open_result st_try_opener(size_t index, const char* name, st_audio_file* af)
{
    st_stream_seek(&af->stream, 0, SEEK_SET);
    return st_openers[index].open(name, af);
}

// Opens the file which `af->stream` reads from
static int st_open_stream(const char* name, st_audio_file* af)
{
    // Try the format matching the extension first, then all the others
    const size_t guessed = st_opener_from_extension(name);
    if (guessed < st_num_openers) {
        st_open_result result = st_try_opener(guessed, name, af);
        if (result != st_open_not_this_format)
            return result == st_open_ok;
    }
    for (size_t i = 0; i < st_num_openers; ++i) {
        if (i == guessed)
            continue;
        st_open_result result = st_try_opener(i, name, af);
        if (result != st_open_not_this_format)
            return result == st_open_ok;
    }

    return 0;
}

st_audio_file* st_open_io(const st_io* io, const char* name)
{
    st_audio_file* af = (st_audio_file*)malloc(sizeof(st_audio_file));
    if (!af)
        return NULL;

    af->file = NULL;
    st_stream_init(&af->stream, io);
    if (!st_open_stream(name ? name : "", af)) {
        free(af);
        return NULL;
    }

    return af;
}

st_audio_file* st_open_memory(const void* memory, size_t length)
{
    st_audio_file* af = (st_audio_file*)malloc(sizeof(st_audio_file));
    if (!af)
        return NULL;

    af->file = NULL;

    // Try WAV
    {
        af->wav = (drwav*)malloc(sizeof(drwav));
        if (!af->wav) {
            free(af);
            return NULL;
        }
        drwav_bool32 ok =
            drwav_init_memory(af->wav, memory, length, NULL);
        if (!ok)
            free(af->wav);
        else {
            af->type = st_audio_file_wav;
            return af;
        }
    }

    // Try FLAC
    {
        af->flac =
            drflac_open_memory(memory, length, NULL);
        if (af->flac) {
            af->type = st_audio_file_flac;
            return af;
        }
    }

    // Try OGG
    {
        int err = 0;
        char* alloc_buffer = NULL;
        int alloc_size = 0;
        const int alloc_max_size = 16 * 1024 * 1024;

        af->alloc.ogg.alloc_buffer = NULL;
        af->alloc.ogg.alloc_buffer_length_in_bytes = 0;

        int try_again;
        do {
            af->ogg =
                stb_vorbis_open_memory(memory, length, &err, &af->alloc.ogg);
            try_again = 0;
            if (!af->ogg && err == VORBIS_outofmem) {
                int next_size = alloc_size ? (int)(alloc_size * 3L / 2) : (128 * 1024);
                if (next_size <= alloc_max_size) {
                    free(alloc_buffer);
                    alloc_size = next_size;
                    alloc_buffer = (char*)malloc(alloc_size);
                    af->alloc.ogg.alloc_buffer = alloc_buffer;
                    af->alloc.ogg.alloc_buffer_length_in_bytes = alloc_size;
                    try_again = alloc_buffer != NULL;
                }
            }
        } while (try_again);

        if (!af->ogg)
            free(alloc_buffer);
        else {
            af->cache.ogg.frames = stb_vorbis_stream_length_in_samples(af->ogg);
            if (af->cache.ogg.frames == 0) {
                stb_vorbis_close(af->ogg);
                free(alloc_buffer);
                free(af);
                return NULL;
            }
            stb_vorbis_info info = stb_vorbis_get_info(af->ogg);
            af->cache.ogg.channels = info.channels;
            af->cache.ogg.sample_rate = info.sample_rate;
            af->type = st_audio_file_ogg;
            return af;
        }
    }

    // Try MP3
    {
        af->mp3 = (drmp3*)malloc(sizeof(drmp3));
        if (!af->mp3) {
            free(af);
            return NULL;
        }
        drmp3_bool32 ok = drmp3_init_memory(af->mp3, memory, length, NULL);
        if (!ok)
            free(af->mp3);
        else {
            af->cache.mp3.frames = drmp3_get_pcm_frame_count(af->mp3);
            if (af->cache.mp3.frames == 0) {
                free(af->mp3);
                free(af);
                return NULL;
            }
            af->type = st_audio_file_mp3;
            return af;
        }
    }

    // Try WV
    {
        af->wv =
            WavpackOpenRawDecoder((void*)memory, (int32_t)length, NULL, 0,
                WAVPACK_MEMORY_ASSUMED_VERSION, NULL, 0, 0);
        if (af->wv) {
            af->type = st_audio_file_wv;
            return af;
        }
    }

    free(af);
    return NULL;
}

static int st_file_seek(FILE* file, int64_t offset, int origin)
{
#if defined(_WIN32)
    return _fseeki64(file, offset, origin);
#else
    return fseeko(file, (off_t)offset, origin);
#endif
}

static int64_t st_file_read(void* user_data, uint64_t offset, void* buffer, size_t count)
{
    st_audio_file* af = (st_audio_file*)user_data;
    if (offset != af->file_position && st_file_seek(af->file, (int64_t)offset, SEEK_SET) != 0)
        return -1;

    const size_t got = fread(buffer, 1, count, af->file);
    af->file_position = offset + got;
    return (int64_t)got;
}

static int64_t st_file_size(void* user_data)
{
    st_audio_file* af = (st_audio_file*)user_data;
    // The next read has to seek
    af->file_position = UINT64_MAX;
    if (st_file_seek(af->file, 0, SEEK_END) != 0)
        return -1;

#if defined(_WIN32)
    return _ftelli64(af->file);
#else
    return ftello(af->file);
#endif
}

static st_audio_file* st_open_stdio(FILE* file, const char* name)
{
    if (!file)
        return NULL;

    st_audio_file* af = (st_audio_file*)malloc(sizeof(st_audio_file));
    if (!af) {
        fclose(file);
        return NULL;
    }

    const st_io io = { af, &st_file_read, &st_file_size };
    af->file = file;
    af->file_position = 0;
    st_stream_init(&af->stream, &io);
    if (!st_open_stream(name, af)) {
        fclose(file);
        free(af);
        return NULL;
    }

    return af;
}

st_audio_file* st_open_file(const char* filename)
{
    return st_open_stdio(fopen(filename, "rb"), filename);
}

#if defined(_WIN32)
st_audio_file* st_open_file_w(const wchar_t* filename)
{
    // The end of the name tells the format, and only ASCII matters there
    const size_t length = wcslen(filename);
    char* name = (char*)malloc(length + 1);
    if (!name)
        return NULL;
    for (size_t i = 0; i <= length; ++i)
        name[i] = (filename[i] < 128) ? (char)filename[i] : '?';

    st_audio_file* af = st_open_stdio(_wfopen(filename, L"rb"), name);
    free(name);
    return af;
}
#endif

void st_close(st_audio_file* af)
{
    switch (af->type) {
    case st_audio_file_wav:
        drwav_uninit(af->wav);
        free(af->wav);
        break;
    case st_audio_file_flac:
        drflac_close(af->flac);
        break;
    case st_audio_file_aiff:
        AIFF_CloseFile(af->aiff);
        break;
    case st_audio_file_ogg:
        stb_vorbis_close(af->ogg);
        free(af->alloc.ogg.alloc_buffer);
        break;
    case st_audio_file_mp3:
        drmp3_uninit(af->mp3);
        free(af->mp3);
        break;
    case st_audio_file_wv:
        WavpackCloseFile(af->wv);
        break;
    }

    if (af->file)
        fclose(af->file);

    free(af);
}

int st_get_type(st_audio_file* af)
{
    return af->type;
}

uint32_t st_get_channels(st_audio_file* af)
{
    uint32_t channels = 0;

    switch (af->type) {
    case st_audio_file_wav:
        channels = af->wav->channels;
        break;
    case st_audio_file_flac:
        channels = af->flac->channels;
        break;
    case st_audio_file_aiff:
        channels = af->cache.aiff.channels;
        break;
    case st_audio_file_ogg:
        channels = af->cache.ogg.channels;
        break;
    case st_audio_file_mp3:
        channels = af->mp3->channels;
        break;
    case st_audio_file_wv:
        channels = af->cache.wv.channels;
        break;
    case st_audio_file_raw_pcm:
        channels = af->cache.raw.channels;
        break;
    }

    return channels;
}

float st_get_sample_rate(st_audio_file* af)
{
    float sample_rate = 0;

    switch (af->type) {
    case st_audio_file_wav:
        sample_rate = af->wav->sampleRate;
        break;
    case st_audio_file_flac:
        sample_rate = af->flac->sampleRate;
        break;
    case st_audio_file_aiff:
        sample_rate = af->cache.aiff.sample_rate;
        break;
    case st_audio_file_ogg:
        sample_rate = af->cache.ogg.sample_rate;
        break;
    case st_audio_file_mp3:
        sample_rate = af->mp3->sampleRate;
        break;
    case st_audio_file_wv:
        sample_rate = af->cache.wv.sample_rate;
        break;
    case st_audio_file_raw_pcm:
        sample_rate = af->cache.raw.sample_rate;
        break;
    }

    return sample_rate;
}

uint64_t st_get_frame_count(st_audio_file* af)
{
    uint64_t frames = 0;

    switch (af->type) {
    case st_audio_file_wav:
        frames = af->wav->totalPCMFrameCount;
        break;
    case st_audio_file_flac:
        frames = af->flac->totalPCMFrameCount;
        break;
    case st_audio_file_aiff:
        frames = af->cache.aiff.frames;
        break;
    case st_audio_file_ogg:
        frames = af->cache.ogg.frames;
        break;
    case st_audio_file_mp3:
        frames = af->cache.mp3.frames;
        break;
    case st_audio_file_wv:
        frames = af->cache.wv.frames;
        break;
    case st_audio_file_raw_pcm:
        frames = af->cache.raw.frames;
        break;
    }

    return frames;
}

bool st_seek(st_audio_file* af, uint64_t frame)
{
    bool success = false;

    switch (af->type) {
    case st_audio_file_wav:
        success = drwav_seek_to_pcm_frame(af->wav, frame);
        break;
    case st_audio_file_flac:
        success = drflac_seek_to_pcm_frame(af->flac, frame);
        break;
    case st_audio_file_aiff:
        success = AIFF_Seek(af->aiff, frame) != -1;
        break;
    case st_audio_file_ogg:
        success = stb_vorbis_seek(af->ogg, (unsigned)frame) != 0;
        break;
    case st_audio_file_mp3:
        success = drmp3_seek_to_pcm_frame(af->mp3, frame);
        break;
    case st_audio_file_wv:
        success = WavpackSeekSample64(af->wv, (int64_t)frame);
        break;
    case st_audio_file_raw_pcm:
        success = frame <= af->cache.raw.frames &&
            st_stream_seek(&af->stream,
                (int64_t)(frame * af->cache.raw.channels * af->cache.raw.bytes_per_sample), SEEK_SET) == 0;
        break;
    }

    return success;
}

uint64_t st_read_s16(st_audio_file* af, int16_t* buffer, uint64_t count)
{
    switch (af->type) {
    case st_audio_file_wav:
        count = drwav_read_pcm_frames_s16(af->wav, count, buffer);
        break;
    case st_audio_file_flac:
        count = drflac_read_pcm_frames_s16(af->flac, count, buffer);
        break;
    case st_audio_file_aiff:
        {
            uint32_t channels = af->cache.aiff.channels;
            unsigned samples = AIFF_ReadSamples16Bit(af->aiff, buffer, (unsigned)(channels * count));
            count = ((int)samples != -1) ? (samples / channels) : 0;
        }
        break;
    case st_audio_file_ogg:
        count = stb_vorbis_get_samples_short_interleaved(
            af->ogg, af->cache.ogg.channels, buffer,
            count * af->cache.ogg.channels);
        break;
    case st_audio_file_mp3:
        count = drmp3_read_pcm_frames_s16(af->mp3, count, buffer);
        break;
    case st_audio_file_wv:
        {
            uint32_t channels = af->cache.wv.channels;
            int32_t* buf_i32 = (int32_t*)malloc(4 * channels * count);
            if (!buf_i32) {
                return 0;
            }
            count = WavpackUnpackSamples(af->wv, buf_i32, (uint32_t)count);
            uint64_t buf_size = channels * count;
            if (af->cache.wv.mode & MODE_FLOAT) {
                drwav_f32_to_s16((drwav_int16*)buffer, (float*)buf_i32, (size_t)buf_size);
            } else {
                int d = af->cache.wv.bitrate - 16;
                for (uint64_t i = 0; i < buf_size; i++) {
                    buffer[i] = (int16_t)(buf_i32[i] >> d);
                }
            }
            free(buf_i32);
        }
        break;
    case st_audio_file_raw_pcm:
        count = st_read_raw_pcm(af, buffer, count, 0);
        break;
    }

    return count;
}

uint64_t st_read_f32(st_audio_file* af, float* buffer, uint64_t count)
{
    switch (af->type) {
    case st_audio_file_wav:
        count = drwav_read_pcm_frames_f32(af->wav, count, buffer);
        break;
    case st_audio_file_flac:
        count = drflac_read_pcm_frames_f32(af->flac, count, buffer);
        break;
    case st_audio_file_aiff:
        {
            uint32_t channels = af->cache.aiff.channels;
            unsigned samples = AIFF_ReadSamplesFloat(af->aiff, buffer, (unsigned)(channels * count));
            count = ((int)samples != -1) ? (samples / channels) : 0;
        }
        break;
    case st_audio_file_ogg:
        count = stb_vorbis_get_samples_float_interleaved(
            af->ogg, af->cache.ogg.channels, buffer,
            count * af->cache.ogg.channels);
        break;
    case st_audio_file_mp3:
        count = drmp3_read_pcm_frames_f32(af->mp3, count, buffer);
        break;
    case st_audio_file_wv:
        if (af->cache.wv.mode & MODE_FLOAT) {
            count = WavpackUnpackSamples(af->wv, (int32_t*)buffer, (uint32_t)count);
        } else {
            uint32_t channels = af->cache.wv.channels;
            int32_t* buf_i32 = (int32_t*)malloc(4 * channels * count);
            if (!buf_i32) {
                return 0;
            }
            count = WavpackUnpackSamples(af->wv, buf_i32, (uint32_t)count);
            {
                uint64_t buf_size = count * channels;
                if (af->cache.wv.bitrate < 32) {
                    int d = 32 - af->cache.wv.bitrate;
                    for (uint64_t i = 0; i < buf_size; i++) {
                        // shift as unsigned: a left shift of a negative value is undefined
                        buf_i32[i] = (int32_t)((uint32_t)buf_i32[i] << d);
                    }
                }
                drwav_s32_to_f32(buffer, (drwav_int32*)buf_i32, (size_t)buf_size);
            }
            free(buf_i32);
        }
        break;
    case st_audio_file_raw_pcm:
        count = st_read_raw_pcm(af, buffer, count, 1);
        break;
    }

    return count;
}

#endif // !defined(ST_AUDIO_FILE_USE_SNDFILE)
