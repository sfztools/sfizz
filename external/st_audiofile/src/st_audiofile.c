// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "st_audiofile.h"
#if !defined(ST_AUDIO_FILE_USE_SNDFILE)
#include "st_audiofile_libs.h"
#include <stdlib.h>

#ifdef _WIN32
#include <windows.h>
#endif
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
    } cache;

    union {
        stb_vorbis_alloc ogg;
    } alloc;
};

/*
 * Each opener returns ST_OPEN_OK when the file was opened as its format,
 * ST_OPEN_NOT_THIS_FORMAT when the next format should be tried, and
 * ST_OPEN_FAILED when the file is of this format but cannot be used.
 * Openers never free `af`: the caller owns it.
 */
enum {
    ST_OPEN_FAILED = -1,
    ST_OPEN_NOT_THIS_FORMAT = 0,
    ST_OPEN_OK = 1,
};

static int st_open_file_wav(const void* filename, int widepath, st_audio_file* af)
{
    af->wav = (drwav*)malloc(sizeof(drwav));
    if (!af->wav)
        return ST_OPEN_FAILED;
    drwav_bool32 ok =
#if defined(_WIN32)
        widepath ? drwav_init_file_w(af->wav, (const wchar_t*)filename, NULL) :
#endif
        drwav_init_file(af->wav, (const char*)filename, NULL);
    if (!ok) {
        free(af->wav);
        return ST_OPEN_NOT_THIS_FORMAT;
    }
    af->type = st_audio_file_wav;
    return ST_OPEN_OK;
}

static int st_open_file_flac(const void* filename, int widepath, st_audio_file* af)
{
    af->flac =
#if defined(_WIN32)
        widepath ? drflac_open_file_w((const wchar_t*)filename, NULL) :
#endif
        drflac_open_file((const char*)filename, NULL);
    if (!af->flac)
        return ST_OPEN_NOT_THIS_FORMAT;
    af->type = st_audio_file_flac;
    return ST_OPEN_OK;
}

static int st_open_file_aiff(const void* filename, int widepath, st_audio_file* af)
{
    af->aiff =
#if defined(_WIN32)
        widepath ? AIFF_OpenFileW((const wchar_t*)filename, F_RDONLY) :
#endif
        AIFF_OpenFile((const char*)filename, F_RDONLY);
    if (!af->aiff)
        return ST_OPEN_NOT_THIS_FORMAT;
    int channels;
    double sample_rate;
    uint64_t frames;
    if (AIFF_GetAudioFormat(af->aiff, &frames, &channels, &sample_rate, NULL, NULL) == -1) {
        AIFF_CloseFile(af->aiff);
        return ST_OPEN_FAILED;
    }
    af->cache.aiff.channels = (uint32_t)channels;
    af->cache.aiff.sample_rate = (float)sample_rate;
    af->cache.aiff.frames = frames;
    af->type = st_audio_file_aiff;
    return ST_OPEN_OK;
}

static int st_open_file_ogg(const void* filename, int widepath, st_audio_file* af)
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
#if defined(_WIN32)
            widepath ? stb_vorbis_open_filename_w((const wchar_t*)filename, NULL, NULL) :
#endif
            stb_vorbis_open_filename((const char*)filename, &err, &af->alloc.ogg);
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
        return ST_OPEN_NOT_THIS_FORMAT;
    }
    af->cache.ogg.frames = stb_vorbis_stream_length_in_samples(af->ogg);
    if (af->cache.ogg.frames == 0) {
        stb_vorbis_close(af->ogg);
        free(alloc_buffer);
        return ST_OPEN_FAILED;
    }
    stb_vorbis_info info = stb_vorbis_get_info(af->ogg);
    af->cache.ogg.channels = info.channels;
    af->cache.ogg.sample_rate = info.sample_rate;
    af->type = st_audio_file_ogg;
    return ST_OPEN_OK;
}

static int st_open_file_mp3(const void* filename, int widepath, st_audio_file* af)
{
    af->mp3 = (drmp3*)malloc(sizeof(drmp3));
    if (!af->mp3)
        return ST_OPEN_FAILED;
    drmp3_bool32 ok =
#if defined(_WIN32)
        widepath ? drmp3_init_file_w(af->mp3, (const wchar_t*)filename, NULL) :
#endif
        drmp3_init_file(af->mp3, (const char*)filename, NULL);
    if (!ok) {
        free(af->mp3);
        return ST_OPEN_NOT_THIS_FORMAT;
    }
    af->cache.mp3.frames = drmp3_get_pcm_frame_count(af->mp3);
    if (af->cache.mp3.frames == 0) {
        drmp3_uninit(af->mp3);
        free(af->mp3);
        return ST_OPEN_FAILED;
    }
    af->type = st_audio_file_mp3;
    return ST_OPEN_OK;
}

static int st_open_file_wv(const void* filename, int widepath, st_audio_file* af)
{
#if defined(_WIN32)
    if (widepath) {
        // WavPack expects an UTF8 input and has no widechar api, so we convert the filename back...
        unsigned wsize = wcslen(filename);
        unsigned size = WideCharToMultiByte(CP_UTF8, 0, filename, wsize, NULL, 0, NULL, NULL);
        char *buffer = (char*)malloc((size+1) * sizeof(char));
        if (!buffer)
            return ST_OPEN_FAILED;
        WideCharToMultiByte(CP_UTF8, 0, filename, wsize, buffer, size, NULL, NULL);
        buffer[size] = '\0';
        af->wv =
            WavpackOpenFileInput(buffer, NULL, OPEN_FILE_UTF8, 0);
        free(buffer);
    }
    else
#endif
    {
        af->wv =
            WavpackOpenFileInput((const char*)filename, NULL, 0, 0);
    }
    if (!af->wv)
        return ST_OPEN_NOT_THIS_FORMAT;
    af->cache.wv.channels = (uint32_t)WavpackGetNumChannels(af->wv);
    af->cache.wv.sample_rate = (float)WavpackGetSampleRate(af->wv);
    af->cache.wv.frames = (uint64_t)WavpackGetNumSamples64(af->wv);
    af->cache.wv.bitrate = WavpackGetBitsPerSample(af->wv);
    af->cache.wv.mode = WavpackGetMode(af->wv);
    af->type = st_audio_file_wv;
    return ST_OPEN_OK;
}

typedef int (*st_file_opener)(const void* filename, int widepath, st_audio_file* af);

/*
 * The openers in the order they are probed when the extension gives no hint,
 * or when the file does not match its extension.
 */
static const struct {
    int type;
    st_file_opener open;
} st_file_openers[] = {
    { st_audio_file_wav, &st_open_file_wav },
    { st_audio_file_flac, &st_open_file_flac },
    { st_audio_file_aiff, &st_open_file_aiff },
    { st_audio_file_ogg, &st_open_file_ogg },
    { st_audio_file_mp3, &st_open_file_mp3 },
    { st_audio_file_wv, &st_open_file_wv },
};

static int st_ascii_tolower(int c)
{
    return (c >= 'A' && c <= 'Z') ? (c - 'A' + 'a') : c;
}

/*
 * Compares the extension starting at `ext` (narrow or wide characters) with
 * `ref`, ignoring ASCII case.
 */
static int st_extension_equals(const void* ext, int widepath, const char* ref)
{
    size_t i = 0;
    for (;; ++i) {
        int c;
#if defined(_WIN32)
        if (widepath) {
            wchar_t wc = ((const wchar_t*)ext)[i];
            c = (wc < 128) ? (int)wc : -1;
        }
        else
#endif
        c = (unsigned char)((const char*)ext)[i];
        if (st_ascii_tolower(c) != ref[i])
            return 0;
        if (c == 0)
            return 1;
    }
}

/*
 * Guess the file type from the extension of the file name, or return
 * st_audio_file_other when the extension is unknown.
 */
static int st_type_from_extension(const void* filename, int widepath)
{
    const void* ext = NULL;
#if defined(_WIN32)
    if (widepath) {
        const wchar_t* name = (const wchar_t*)filename;
        for (const wchar_t* p = name; *p; ++p) {
            if (*p == L'.')
                ext = p + 1;
            else if (*p == L'/' || *p == L'\\')
                ext = NULL;
        }
    }
    else
#endif
    {
        const char* name = (const char*)filename;
        for (const char* p = name; *p; ++p) {
            if (*p == '.')
                ext = p + 1;
            else if (*p == '/' || *p == '\\')
                ext = NULL;
        }
    }

    if (!ext)
        return st_audio_file_other;

    static const struct {
        const char* ext;
        int type;
    } known_extensions[] = {
        { "wav", st_audio_file_wav },
        { "flac", st_audio_file_flac },
        { "aif", st_audio_file_aiff },
        { "aiff", st_audio_file_aiff },
        { "aifc", st_audio_file_aiff },
        { "ogg", st_audio_file_ogg },
        { "mp3", st_audio_file_mp3 },
        { "wv", st_audio_file_wv },
    };
    for (size_t i = 0; i < sizeof(known_extensions) / sizeof(known_extensions[0]); ++i) {
        if (st_extension_equals(ext, widepath, known_extensions[i].ext))
            return known_extensions[i].type;
    }
    return st_audio_file_other;
}

static st_audio_file* st_generic_open_file(const void* filename, int widepath)
{
#if !defined(_WIN32)
    if (widepath)
        return NULL;
#endif

    st_audio_file* af = (st_audio_file*)malloc(sizeof(st_audio_file));
    if (!af)
        return NULL;

    const size_t num_openers = sizeof(st_file_openers) / sizeof(st_file_openers[0]);

    // Try the format matching the extension first, then all the others
    const int guessed_type = st_type_from_extension(filename, widepath);
    for (size_t i = 0; i < num_openers; ++i) {
        if (st_file_openers[i].type != guessed_type)
            continue;
        int result = st_file_openers[i].open(filename, widepath, af);
        if (result == ST_OPEN_OK)
            return af;
        if (result == ST_OPEN_FAILED) {
            free(af);
            return NULL;
        }
    }

    for (size_t i = 0; i < num_openers; ++i) {
        if (st_file_openers[i].type == guessed_type)
            continue;
        int result = st_file_openers[i].open(filename, widepath, af);
        if (result == ST_OPEN_OK)
            return af;
        if (result == ST_OPEN_FAILED)
            break;
    }

    free(af);
    return NULL;
}

st_audio_file* st_open_memory(const void* memory, size_t length)
{
    st_audio_file* af = (st_audio_file*)malloc(sizeof(st_audio_file));
    if (!af)
        return NULL;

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

st_audio_file* st_open_file(const char* filename)
{
    return st_generic_open_file(filename, 0);
}

#if defined(_WIN32)
st_audio_file* st_open_file_w(const wchar_t* filename)
{
    return st_generic_open_file(filename, 1);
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
                        buf_i32[i] <<= d;
                    }
                }
                drwav_s32_to_f32(buffer, (drwav_int32*)buf_i32, (size_t)buf_size);
            }
            free(buf_i32);
        }
        break;
    }

    return count;
}

#endif // !defined(ST_AUDIO_FILE_USE_SNDFILE)
