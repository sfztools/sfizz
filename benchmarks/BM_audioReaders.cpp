// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "AudioReader.h"
#include <benchmark/benchmark.h>
#if defined(SFIZZ_USE_SNDFILE)
#include <sndfile.hh>
#endif
#include "sfizz/Filesystem.h"
#include <vector>
#include <memory>
#include <system_error>
#include <stdexcept>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#ifndef _WIN32
#include <climits>
#include <sys/types.h>
#include <unistd.h>
#else
#include <io.h>
#include <windows.h>
#endif

static fs::path getDataDir()
{
#ifdef __linux__
    char buf[PATH_MAX + 1];
    ssize_t len = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (len != -1) {
        buf[len] = '\0';
        fs::path exeDir = fs::path(buf).parent_path();
        if (fs::exists(exeDir / "sample1.wav"))
            return exeDir;
    }
#endif
#ifdef SFIZZ_BENCHMARK_DATA_DIR
    fs::path dataDir { SFIZZ_BENCHMARK_DATA_DIR };
    if (fs::exists(dataDir / "sample1.wav"))
        return dataDir;
#endif
    return fs::current_path();
}

#if defined(SFIZZ_USE_SNDFILE)
///
struct TemporaryFile {
    TemporaryFile();
    ~TemporaryFile();

    TemporaryFile(const TemporaryFile&) = delete;
    TemporaryFile& operator=(const TemporaryFile&) = delete;

    TemporaryFile(TemporaryFile&&) = default;
    TemporaryFile& operator=(TemporaryFile&&) = default;

    const fs::path& path() const { return path_; }

private:
    fs::path path_;
    static fs::path createTemporaryFile();
};

TemporaryFile::TemporaryFile()
    : path_(createTemporaryFile())
{
}

TemporaryFile::~TemporaryFile()
{
    std::error_code ec;
    fs::remove(path_, ec);
}

#if !defined(_WIN32)
fs::path TemporaryFile::createTemporaryFile()
{
    char path[] = P_tmpdir "/sndXXXXXX";
    int fd = mkstemp(path);
    if (fd == -1)
        throw std::runtime_error("Cannot create temporary file.");
    close(fd);
    return path;
}
#else
fs::path TemporaryFile::createTemporaryFile()
{
    DWORD ret = GetTempPathW(0, nullptr);
    std::unique_ptr<WCHAR[]> path;
    if (ret != 0) {
        path.reset(new WCHAR[ret + 8]{});
        ret = GetTempPathW(ret, path.get());
        if (ret != 0)
            wcscat(path.get(), L"\\XXXXXX");
    }
    if (ret == 0 || !_wmktemp(path.get()))
        throw std::runtime_error("Cannot create temporary file.");
    return path.get();
}
#endif
#endif

///
class AudioReaderFixture : public benchmark::Fixture {
public:
    void SetUp(const ::benchmark::State& state) override
    {
        workBuffer.resize(2 * static_cast<size_t>(state.range(0)));
    }

    void TearDown(const ::benchmark::State& /* state */) override
    {
    }

#if defined(SFIZZ_USE_SNDFILE)
    static TemporaryFile createAudioFile(int format);

    static const fs::path& wavPath()
    {
        static TemporaryFile file = createAudioFile(SF_FORMAT_WAV | SF_FORMAT_PCM_16);
        return file.path();
    }
    static const fs::path& flacPath()
    {
        static TemporaryFile file = createAudioFile(SF_FORMAT_FLAC | SF_FORMAT_PCM_16);
        return file.path();
    }
    static const fs::path& aiffPath()
    {
        static TemporaryFile file = createAudioFile(SF_FORMAT_AIFF | SF_FORMAT_PCM_16);
        return file.path();
    }
    static const fs::path& oggPath()
    {
        static TemporaryFile file = createAudioFile(SF_FORMAT_OGG | SF_FORMAT_VORBIS);
        return file.path();
    }
#else
    static const fs::path& wavPath()
    {
        static fs::path path = getDataDir() / "sample1.wav";
        return path;
    }
    static const fs::path& flacPath()
    {
        static fs::path path = getDataDir() / "sample1.flac";
        return path;
    }
#endif

    std::vector<float> workBuffer;
};

#if defined(SFIZZ_USE_SNDFILE)
TemporaryFile AudioReaderFixture::createAudioFile(int format)
{
    constexpr unsigned sampleRate = 44100;
    constexpr unsigned fileDuration = 10;
    constexpr unsigned fileFrames = sampleRate * fileDuration;

    // synth 2 channels of arbitrary waveform
    std::unique_ptr<double[]> sndData { new double[2 * fileFrames] };
    double phase = 0.0;
    for (unsigned i = 0; i < fileFrames; ++i) {
        sndData[2 * i    ] = std::sin(2.0 * M_PI * phase);
        sndData[2 * i + 1] = std::cos(2.0 * M_PI * phase);
        phase += 440.0 * (1.0 / sampleRate);
        phase -= static_cast<long>(phase);
    }

    // create temp file
    TemporaryFile temp;
    fprintf(stderr, "* Temporary file: %s\n", temp.path().u8string().c_str());

    // write to file
#if !defined(_WIN32)
    SndfileHandle snd(temp.path().c_str(), SFM_WRITE, format, 2, sampleRate);
#else
    SndfileHandle snd(temp.path().wstring().c_str(), SFM_WRITE, format, 2, sampleRate);
#endif

    if (snd.error())
        throw std::runtime_error("cannot open sound file for writing");
    snd.writef(sndData.get(), fileFrames);
    snd = SndfileHandle();

    return temp;
}
#endif

static void doReaderBenchmark(const fs::path& path, std::vector<float>& buffer, bool reverse)
{
    sfz::AudioReaderPtr reader = sfz::createAudioReader(path, reverse);
    if (!reader)
        return;

    const unsigned channels = reader->channels();
    if (channels == 0)
        return;

    while (reader->readNextBlock(buffer.data(), buffer.size() / channels) > 0)
        ;
}

static void doEntireRead(const fs::path& path)
{
    sfz::AudioReaderPtr reader = sfz::createAudioReader(path, false);
    if (!reader)
        return;

    const auto frames = static_cast<size_t>(reader->frames());
    std::vector<float> buffer(frames * reader->channels());
    reader->readNextBlock(buffer.data(), frames);
}

BENCHMARK_DEFINE_F(AudioReaderFixture, EntireWav)(benchmark::State& state)
{
    const fs::path& path = wavPath();
    for (auto _ : state) {
        doEntireRead(path);
    }
}

BENCHMARK_DEFINE_F(AudioReaderFixture, ForwardWav)(benchmark::State& state)
{
    const fs::path& path = wavPath();
    for (auto _ : state) {
        doReaderBenchmark(path, workBuffer, false);
    }
}

BENCHMARK_DEFINE_F(AudioReaderFixture, ReverseWav)(benchmark::State& state)
{
    const fs::path& path = wavPath();
    for (auto _ : state) {
        doReaderBenchmark(path, workBuffer, true);
    }
}

BENCHMARK_DEFINE_F(AudioReaderFixture, EntireFlac)(benchmark::State& state)
{
    const fs::path& path = flacPath();
    for (auto _ : state) {
        doEntireRead(path);
    }
}

BENCHMARK_DEFINE_F(AudioReaderFixture, ForwardFlac)(benchmark::State& state)
{
    const fs::path& path = flacPath();
    for (auto _ : state) {
        doReaderBenchmark(path, workBuffer, false);
    }
}

BENCHMARK_DEFINE_F(AudioReaderFixture, ReverseFlac)(benchmark::State& state)
{
    const fs::path& path = flacPath();
    for (auto _ : state) {
        doReaderBenchmark(path, workBuffer, true);
    }
}

#if defined(SFIZZ_USE_SNDFILE)
BENCHMARK_DEFINE_F(AudioReaderFixture, EntireAiff)(benchmark::State& state)
{
    const fs::path& path = aiffPath();
    for (auto _ : state) {
        doEntireRead(path);
    }
}

BENCHMARK_DEFINE_F(AudioReaderFixture, ForwardAiff)(benchmark::State& state)
{
    const fs::path& path = aiffPath();
    for (auto _ : state) {
        doReaderBenchmark(path, workBuffer, false);
    }
}

BENCHMARK_DEFINE_F(AudioReaderFixture, ReverseAiff)(benchmark::State& state)
{
    const fs::path& path = aiffPath();
    for (auto _ : state) {
        doReaderBenchmark(path, workBuffer, true);
    }
}

BENCHMARK_DEFINE_F(AudioReaderFixture, EntireOgg)(benchmark::State& state)
{
    const fs::path& path = oggPath();
    for (auto _ : state) {
        doEntireRead(path);
    }
}

BENCHMARK_DEFINE_F(AudioReaderFixture, ForwardOgg)(benchmark::State& state)
{
    const fs::path& path = oggPath();
    for (auto _ : state) {
        doReaderBenchmark(path, workBuffer, false);
    }
}

BENCHMARK_DEFINE_F(AudioReaderFixture, ReverseOgg)(benchmark::State& state)
{
    const fs::path& path = oggPath();
    for (auto _ : state) {
        doReaderBenchmark(path, workBuffer, true);
    }
}
#endif

BENCHMARK_REGISTER_F(AudioReaderFixture, ForwardWav)->RangeMultiplier(2)->Range((1 << 6), (1 << 10));
BENCHMARK_REGISTER_F(AudioReaderFixture, ReverseWav)->RangeMultiplier(2)->Range((1 << 6), (1 << 10));
BENCHMARK_REGISTER_F(AudioReaderFixture, EntireWav)->Range(1, 1);
BENCHMARK_REGISTER_F(AudioReaderFixture, ForwardFlac)->RangeMultiplier(2)->Range((1 << 6), (1 << 10));
BENCHMARK_REGISTER_F(AudioReaderFixture, ReverseFlac)->RangeMultiplier(2)->Range((1 << 6), (1 << 10));
BENCHMARK_REGISTER_F(AudioReaderFixture, EntireFlac)->Range(1, 1);
#if defined(SFIZZ_USE_SNDFILE)
BENCHMARK_REGISTER_F(AudioReaderFixture, ForwardAiff)->RangeMultiplier(2)->Range((1 << 6), (1 << 10));
BENCHMARK_REGISTER_F(AudioReaderFixture, ReverseAiff)->RangeMultiplier(2)->Range((1 << 6), (1 << 10));
BENCHMARK_REGISTER_F(AudioReaderFixture, EntireAiff)->Range(1, 1);
BENCHMARK_REGISTER_F(AudioReaderFixture, ForwardOgg)->RangeMultiplier(2)->Range((1 << 6), (1 << 10));
BENCHMARK_REGISTER_F(AudioReaderFixture, ReverseOgg)->RangeMultiplier(2)->Range((1 << 6), (1 << 10));
BENCHMARK_REGISTER_F(AudioReaderFixture, EntireOgg)->Range(1, 1);
#endif
BENCHMARK_MAIN();
