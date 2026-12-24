// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Catch.h"
#include "TestHelpers.h"
#include "sfizz/AudioBuffer.h"
#include "sfizz/FilePool.h"
#include "sfizz/Logger.h"
#include "sfizz/Synth.h"
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <new>
#include <thread>
#include <vector>

#if defined(__GLIBC__)
#include <dlfcn.h>
#include <fcntl.h>
#include <pthread.h>
#endif

namespace {

thread_local int gRtDepth = 0;
thread_local bool gInHook = false;
thread_local bool gTrapOnViolation = false;
thread_local int gViolations = 0;
thread_local const char* gLastTag = nullptr;

inline void recordViolation(const char* tag) noexcept
{
    ++gViolations;
    gLastTag = tag;
    if (gTrapOnViolation)
        std::abort();
}

struct ScopedRTGuard {
    explicit ScopedRTGuard(bool trap = false) noexcept
        : prevTrap_(gTrapOnViolation)
    {
        if (gRtDepth == 0) {
            gViolations = 0;
            gLastTag = nullptr;
        }
        gTrapOnViolation = trap;
        ++gRtDepth;
    }

    ~ScopedRTGuard() noexcept
    {
        --gRtDepth;
        gTrapOnViolation = prevTrap_;
    }

    ScopedRTGuard(const ScopedRTGuard&) = delete;
    ScopedRTGuard& operator=(const ScopedRTGuard&) = delete;

    static int violations() noexcept { return gViolations; }
    static const char* lastTag() noexcept { return gLastTag ? gLastTag : ""; }

private:
    bool prevTrap_ { false };
};

} // namespace

#if defined(__GNUC__) || defined(__clang__)
#define RT_EXPORT __attribute__((visibility("default"), used))
#define RT_NOINLINE __attribute__((noinline))
#elif defined(_MSC_VER)
#define RT_EXPORT
#define RT_NOINLINE __declspec(noinline)
#else
#define RT_EXPORT
#define RT_NOINLINE
#endif

#if defined(__GLIBC__)

extern "C" {
void* __libc_malloc(size_t);
void* __libc_calloc(size_t, size_t);
void* __libc_realloc(void*, size_t);
void __libc_free(void*);
void* __libc_memalign(size_t, size_t);
}

namespace {

inline void* rawAlloc(std::size_t size) noexcept
{
    return __libc_malloc(size);
}

inline void rawFree(void* ptr) noexcept
{
    __libc_free(ptr);
}

using MutexLockFn = int (*)(pthread_mutex_t*);
using CondWaitFn = int (*)(pthread_cond_t*, pthread_mutex_t*);
using CondTimedWaitFn = int (*)(pthread_cond_t*, pthread_mutex_t*, const struct timespec*);
using FopenFn = FILE* (*)(const char*, const char*);
using OpenFn = int (*)(const char*, int, ...);

MutexLockFn gRealMutexLock = nullptr;
CondWaitFn gRealCondWait = nullptr;
CondTimedWaitFn gRealCondTimedWait = nullptr;
FopenFn gRealFopen = nullptr;
OpenFn gRealOpen = nullptr;
OpenFn gRealOpen64 = nullptr;

__attribute__((constructor)) void initRTHooks() noexcept
{
    gInHook = true;
    gRealMutexLock = reinterpret_cast<MutexLockFn>(dlsym(RTLD_NEXT, "pthread_mutex_lock"));
    gRealCondWait = reinterpret_cast<CondWaitFn>(dlsym(RTLD_NEXT, "pthread_cond_wait"));
    gRealCondTimedWait = reinterpret_cast<CondTimedWaitFn>(dlsym(RTLD_NEXT, "pthread_cond_timedwait"));
    gRealFopen = reinterpret_cast<FopenFn>(dlsym(RTLD_NEXT, "fopen"));
    gRealOpen = reinterpret_cast<OpenFn>(dlsym(RTLD_NEXT, "open"));
    gRealOpen64 = reinterpret_cast<OpenFn>(dlsym(RTLD_NEXT, "open64"));
    gInHook = false;
}

} // namespace

extern "C" RT_EXPORT void* malloc(size_t size)
{
    if (gRtDepth > 0 && !gInHook)
        recordViolation("malloc");

    return __libc_malloc(size);
}

extern "C" RT_EXPORT void* calloc(size_t nmemb, size_t size)
{
    if (gRtDepth > 0 && !gInHook)
        recordViolation("calloc");

    return __libc_calloc(nmemb, size);
}

extern "C" RT_EXPORT void* realloc(void* ptr, size_t size)
{
    if (gRtDepth > 0 && !gInHook)
        recordViolation("realloc");

    return __libc_realloc(ptr, size);
}

extern "C" RT_EXPORT void free(void* ptr)
{
    if (ptr != nullptr && gRtDepth > 0 && !gInHook)
        recordViolation("free");

    __libc_free(ptr);
}

extern "C" RT_EXPORT void* memalign(size_t alignment, size_t size)
{
    if (gRtDepth > 0 && !gInHook)
        recordViolation("memalign");

    return __libc_memalign(alignment, size);
}

extern "C" RT_EXPORT void* aligned_alloc(size_t alignment, size_t size)
{
    if (gRtDepth > 0 && !gInHook)
        recordViolation("aligned_alloc");

    return __libc_memalign(alignment, size);
}

extern "C" RT_EXPORT int posix_memalign(void** memptr, size_t alignment, size_t size)
{
    if (gRtDepth > 0 && !gInHook)
        recordViolation("posix_memalign");

    if (alignment < sizeof(void*) || (alignment & (alignment - 1)) != 0)
        return EINVAL;

    void* ptr = __libc_memalign(alignment, size);
    if (ptr == nullptr && size != 0)
        return ENOMEM;

    *memptr = ptr;
    return 0;
}

extern "C" RT_EXPORT int pthread_mutex_lock(pthread_mutex_t* mutex)
{
    if (gRealMutexLock == nullptr) {
        gInHook = true;
        gRealMutexLock = reinterpret_cast<MutexLockFn>(dlsym(RTLD_NEXT, "pthread_mutex_lock"));
        gInHook = false;
    }

    if (gRtDepth > 0 && !gInHook)
        recordViolation("pthread_mutex_lock");

    return gRealMutexLock(mutex);
}

extern "C" RT_EXPORT int pthread_cond_wait(pthread_cond_t* cond, pthread_mutex_t* mutex)
{
    if (gRealCondWait == nullptr) {
        gInHook = true;
        gRealCondWait = reinterpret_cast<CondWaitFn>(dlsym(RTLD_NEXT, "pthread_cond_wait"));
        gInHook = false;
    }

    if (gRtDepth > 0 && !gInHook)
        recordViolation("pthread_cond_wait");

    return gRealCondWait(cond, mutex);
}

extern "C" RT_EXPORT int pthread_cond_timedwait(pthread_cond_t* cond,
                                                pthread_mutex_t* mutex,
                                                const struct timespec* abstime)
{
    if (gRealCondTimedWait == nullptr) {
        gInHook = true;
        gRealCondTimedWait = reinterpret_cast<CondTimedWaitFn>(dlsym(RTLD_NEXT, "pthread_cond_timedwait"));
        gInHook = false;
    }

    if (gRtDepth > 0 && !gInHook)
        recordViolation("pthread_cond_timedwait");

    return gRealCondTimedWait(cond, mutex, abstime);
}

extern "C" RT_EXPORT FILE* fopen(const char* pathname, const char* mode)
{
    if (gRealFopen == nullptr) {
        gInHook = true;
        gRealFopen = reinterpret_cast<FopenFn>(dlsym(RTLD_NEXT, "fopen"));
        gInHook = false;
    }

    if (gRtDepth > 0 && !gInHook)
        recordViolation("fopen");

    return gRealFopen(pathname, mode);
}

extern "C" RT_EXPORT int open(const char* pathname, int flags, ...)
{
    if (gRealOpen == nullptr) {
        gInHook = true;
        gRealOpen = reinterpret_cast<OpenFn>(dlsym(RTLD_NEXT, "open"));
        gInHook = false;
    }

    if (gRtDepth > 0 && !gInHook)
        recordViolation("open");

    mode_t mode = 0;
    const bool needsMode = (flags & O_CREAT) != 0
#ifdef O_TMPFILE
        || (flags & O_TMPFILE) == O_TMPFILE
#endif
        ;
    if (needsMode) {
        va_list args;
        va_start(args, flags);
        mode = static_cast<mode_t>(va_arg(args, int));
        va_end(args);
        return gRealOpen(pathname, flags, mode);
    }

    return gRealOpen(pathname, flags);
}

extern "C" RT_EXPORT int open64(const char* pathname, int flags, ...)
{
    if (gRealOpen64 == nullptr) {
        gInHook = true;
        gRealOpen64 = reinterpret_cast<OpenFn>(dlsym(RTLD_NEXT, "open64"));
        gInHook = false;
    }

    if (gRtDepth > 0 && !gInHook)
        recordViolation("open64");

    mode_t mode = 0;
    const bool needsMode = (flags & O_CREAT) != 0
#ifdef O_TMPFILE
        || (flags & O_TMPFILE) == O_TMPFILE
#endif
        ;
    if (needsMode) {
        va_list args;
        va_start(args, flags);
        mode = static_cast<mode_t>(va_arg(args, int));
        va_end(args);
        return gRealOpen64(pathname, flags, mode);
    }

    return gRealOpen64(pathname, flags);
}

#else

namespace {

inline void* rawAlloc(std::size_t size) noexcept
{
    return std::malloc(size);
}

inline void rawFree(void* ptr) noexcept
{
    std::free(ptr);
}

} // namespace

#endif

RT_EXPORT void* operator new(std::size_t size)
{
    if (gRtDepth > 0 && !gInHook)
        recordViolation("operator new");

    if (void* ptr = rawAlloc(size == 0 ? 1 : size))
        return ptr;

    throw std::bad_alloc();
}

RT_EXPORT void* operator new[](std::size_t size)
{
    if (gRtDepth > 0 && !gInHook)
        recordViolation("operator new[]");

    if (void* ptr = rawAlloc(size == 0 ? 1 : size))
        return ptr;

    throw std::bad_alloc();
}

RT_EXPORT void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
    if (gRtDepth > 0 && !gInHook)
        recordViolation("operator new");

    return rawAlloc(size == 0 ? 1 : size);
}

RT_EXPORT void* operator new[](std::size_t size, const std::nothrow_t&) noexcept
{
    if (gRtDepth > 0 && !gInHook)
        recordViolation("operator new[]");

    return rawAlloc(size == 0 ? 1 : size);
}

RT_EXPORT void operator delete(void* ptr) noexcept
{
    if (ptr != nullptr && gRtDepth > 0 && !gInHook)
        recordViolation("operator delete");

    rawFree(ptr);
}

RT_EXPORT void operator delete[](void* ptr) noexcept
{
    if (ptr != nullptr && gRtDepth > 0 && !gInHook)
        recordViolation("operator delete[]");

    rawFree(ptr);
}

RT_EXPORT void operator delete(void* ptr, std::size_t) noexcept
{
    if (ptr != nullptr && gRtDepth > 0 && !gInHook)
        recordViolation("operator delete");

    rawFree(ptr);
}

RT_EXPORT void operator delete[](void* ptr, std::size_t) noexcept
{
    if (ptr != nullptr && gRtDepth > 0 && !gInHook)
        recordViolation("operator delete[]");

    rawFree(ptr);
}

RT_EXPORT void operator delete(void* ptr, const std::nothrow_t&) noexcept
{
    if (ptr != nullptr && gRtDepth > 0 && !gInHook)
        recordViolation("operator delete");

    rawFree(ptr);
}

RT_EXPORT void operator delete[](void* ptr, const std::nothrow_t&) noexcept
{
    if (ptr != nullptr && gRtDepth > 0 && !gInHook)
        recordViolation("operator delete[]");

    rawFree(ptr);
}

namespace {

volatile std::size_t gTestAllocCount = 64;
void* volatile gTestPtrSink = nullptr;

RT_NOINLINE void triggerVectorAllocAndFree()
{
    std::vector<int> v;
    const std::size_t count = gTestAllocCount;
    v.reserve(count);
    for (std::size_t i = 0; i < count; ++i)
        v.push_back(static_cast<int>(i));

    gTestPtrSink = v.data();
}

RT_NOINLINE void triggerNewAndDelete()
{
    const std::size_t count = gTestAllocCount;
    int* p = new int[count];
    p[0] = 7;
    gTestPtrSink = p;
    delete[] p;
}

#if defined(__GLIBC__)
RT_NOINLINE void triggerMallocAndFree()
{
    const std::size_t bytes = gTestAllocCount * sizeof(int);
    void* p = std::malloc(bytes);
    gTestPtrSink = p;
    std::free(p);
}
#endif

} // namespace

TEST_CASE("[RTSafety] Guard detects allocations, mutex locks, and file I/O")
{
    int vecViolations = 0;
    {
        ScopedRTGuard guard;
        triggerVectorAllocAndFree();
        vecViolations = ScopedRTGuard::violations();
    }
    REQUIRE(vecViolations >= 2);

    int newViolations = 0;
    {
        ScopedRTGuard guard;
        triggerNewAndDelete();
        newViolations = ScopedRTGuard::violations();
    }
    REQUIRE(newViolations >= 2);

#if defined(__GLIBC__)
    int mallocViolations = 0;
    {
        ScopedRTGuard guard;
        triggerMallocAndFree();
        mallocViolations = ScopedRTGuard::violations();
    }
    REQUIRE(mallocViolations >= 2);

    int mutexViolations = 0;
    std::mutex mutex;
    {
        ScopedRTGuard guard;
        std::lock_guard<std::mutex> lock(mutex);
        mutexViolations = ScopedRTGuard::violations();
    }
    REQUIRE(mutexViolations >= 1);

    int fopenViolations = 0;
    {
        ScopedRTGuard guard;
        FILE* f = std::fopen("/dev/null", "r");
        if (f != nullptr)
            std::fclose(f);

        fopenViolations = ScopedRTGuard::violations();
    }
    REQUIRE(fopenViolations >= 1);
#endif
}

TEST_CASE("[RTSafety] FilePool::getFilePromise and FileData::getData are RT-safe")
{
    sfz::FilePool pool;
    auto logger = std::make_shared<sfz::Logger>();
    logger->setBufferingEnabled(true);

    sfz::FileDataPtr streamingFile;
    sfz::FileDataPtr ramFile;
    {
        sfz::FileLoader streamLoader { pool, testFilesDir(), 512, false, {}, logger.get() };
        streamingFile = streamLoader.loadFile(sfz::FileId("looped_flute.wav"), 0);
        sfz::FileLoader ramLoader { pool, testFilesDir(), 512, true, {}, logger.get() };
        ramFile = ramLoader.loadFile(sfz::FileId("kick.wav"), 0);
    }
    REQUIRE(streamingFile);
    REQUIRE(ramFile);
    REQUIRE(!streamingFile->fullyLoaded);
    REQUIRE(ramFile->fullyLoaded);

    std::atomic<bool> stopControl { false };
    std::thread controlThread([&]() {
        while (!stopControl.load(std::memory_order_acquire)) {
            sfz::FileLoader loader { pool, testFilesDir(), 512, false };
            auto loaded = loader.loadFile(sfz::FileId("snare.wav"), 0);
            (void)loaded;
            pool.collectGarbage();
        }
    });

    int rtViolations = 0;
    const char* rtTag = "";
    bool gotValidSpans = true;
    {
        ScopedRTGuard guard;
        for (int i = 0; i < 64; ++i) {
            sfz::FileDataHolder h1 = pool.getFilePromise(streamingFile, false, logger);
            sfz::FileDataHolder h2 = pool.getFilePromise(ramFile, false, logger);
            if (!h1 || !h2) {
                gotValidSpans = false;
                break;
            }
            auto s1 = h1->getData();
            auto s2 = h2->getData();
            if (s1.getNumFrames() == 0 || s2.getNumFrames() == 0) {
                gotValidSpans = false;
                break;
            }
        }
        rtViolations = ScopedRTGuard::violations();
        rtTag = ScopedRTGuard::lastTag();
    }

    stopControl.store(true, std::memory_order_release);
    controlThread.join();
    pool.waitForBackgroundLoading();

    INFO("Last RT violation: " << rtTag);
    REQUIRE(gotValidSpans);
    REQUIRE(rtViolations == 0);
}

TEST_CASE("[RTSafety] Synth MIDI events and renderBlock are RT-safe")
{
    sfz::Synth synth;
    synth.setPreloadSize(1024);
    synth.setLogBufferingEnabled(true);
    REQUIRE(synth.loadSfzString(testFile("rt_safety.sfz"), R"(
        <region> key=60 sample=looped_flute.wav loop_mode=no_loop
        <region> key=62 sample=kick.wav
        <region> key=64 sample=ramp_wave.wav oscillator=on
        <region> key=66 sample=embedded_beep.wav
        <sample> name=embedded_beep.wav base64data=UklGRjAAAABXQVZFZm10IBAAAAABAAEAQB8AAEAfAAABAAgAZGF0YQwAAAAAAAD///8AAAAAAAA=
    )"));

    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };

    // Warm up one block outside the guard to absorb any one-time libc/platform init.
    synth.renderBlock(buffer);

    int rtViolations = 0;
    const char* rtTag = "";
    {
        ScopedRTGuard guard;
        synth.noteOn(0, 60, 100);
        synth.noteOn(0, 62, 100);
        synth.noteOn(0, 64, 100);
        synth.noteOn(0, 66, 100);
        synth.hdcc(0, 7, 0.8f);
        synth.pitchWheel(0, 1024);
        for (int block = 0; block < 8; ++block)
            synth.renderBlock(buffer);

        synth.noteOff(0, 60, 0);
        synth.noteOff(0, 62, 0);
        synth.noteOff(0, 64, 0);
        synth.noteOff(0, 66, 0);
        for (int block = 0; block < 4; ++block)
            synth.renderBlock(buffer);

        rtViolations = ScopedRTGuard::violations();
        rtTag = ScopedRTGuard::lastTag();
    }

    synth.getResources().getFilePool().waitForBackgroundLoading();

    INFO("Last RT violation: " << rtTag);
    REQUIRE(rtViolations == 0);
}

TEST_CASE("[RTSafety] Playing out a replaced instrument with its own CC values is RT-safe")
{
    sfz::Synth synth;
    synth.setLogBufferingEnabled(true);
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    REQUIRE(synth.loadSfzString("first.sfz", "<control> set_cc74=100 set_cc75=100 <region> sample=*saw amplitude_oncc74=100 pan_oncc75=100 cutoff_oncc76=1200"));
    synth.noteOn(0, 60, 100);
    synth.renderBlock(buffer);
    // The next file also resets the CCs that the host sent, one of them while it ramps
    for (int delay = 0; delay < synth.getSamplesPerBlock(); ++delay)
        synth.hdcc(delay, 76, 0.001f * static_cast<float>(delay % 1000));

    REQUIRE(synth.loadSfzString("next.sfz", "<control> set_cc74=0 set_cc75=0 <region> sample=*silence"));

    int rtViolations = 0;
    const char* rtTag = "";
    int numRetiring = 0;
    {
        // The switch, which holds the CC values of the old instrument,
        // happens on the audio thread
        ScopedRTGuard guard;
        synth.renderBlock(buffer);
        numRetiring = synth.getNumRetiringInstruments();
        for (int delay = 0; delay < synth.getSamplesPerBlock(); ++delay)
            synth.hdcc(delay, 74, 0.001f * static_cast<float>(delay % 1000));

        synth.renderBlock(buffer);
        synth.renderBlock(buffer);
        synth.cc(0, 121, 0);
        synth.noteOff(0, 60, 0);
        for (int block = 0; block < 4; ++block)
            synth.renderBlock(buffer);

        rtViolations = ScopedRTGuard::violations();
        rtTag = ScopedRTGuard::lastTag();
    }

    INFO("Last RT violation: " << rtTag);
    REQUIRE(rtViolations == 0);
    REQUIRE(numRetiring == 1);
}

TEST_CASE("[RTSafety] Switching to a loaded tuning and changing it is RT-safe")
{
    sfz::Synth synth;
    synth.setLogBufferingEnabled(true);
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    REQUIRE(synth.loadSfzString("tuning.sfz", "<region> sample=*sine"));
    synth.renderBlock(buffer);

    // A description too long for the small string optimization
    REQUIRE(synth.loadScalaString("An equal temperament with only five tones in each octave\n5\n240.0\n480.0\n720.0\n960.0\n2/1\n"));
    REQUIRE(synth.loadKbmString("0\n0\n127\n60\n69\n432.0\n0\n"));

    int rtViolations = 0;
    const char* rtTag = "";
    {
        ScopedRTGuard guard;
        synth.noteOn(0, 60, 100);
        synth.renderBlock(buffer);
        synth.setTuningFrequency(442.0f);
        synth.setScalaRootKey(62);
        synth.loadStretchTuningByRatio(0.5f);
        synth.noteOn(0, 64, 100);
        synth.renderBlock(buffer);
        rtViolations = ScopedRTGuard::violations();
        rtTag = ScopedRTGuard::lastTag();
    }

    INFO("Last RT violation: " << rtTag);
    REQUIRE(rtViolations == 0);
    REQUIRE(synth.getTuningFrequency() == 442.0f);
}

TEST_CASE("[RTSafety] Applying a new number of voices and preload size is RT-safe")
{
    sfz::Synth synth;
    synth.setLogBufferingEnabled(true);
    synth.setNumVoices(4);
    synth.setPreloadSize(512);
    REQUIRE(synth.loadSfzString(testFile("rt_safety_live.sfz"), R"(
        <region> lokey=0 hikey=63 sample=looped_flute.wav
        <region> lokey=64 hikey=127 sample=kick.wav
    )"));

    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.noteOn(0, 60, 100);
    synth.renderBlock(buffer);

    const auto countViolations = [&]() {
        ScopedRTGuard guard;
        for (int key = 50; key < 80; ++key)
            synth.noteOn(0, key, 100);

        for (int block = 0; block < 4; ++block)
            synth.renderBlock(buffer);

        return ScopedRTGuard::violations();
    };

    synth.setNumVoices(100);
    synth.setPreloadSize(2048);
    CHECK(countViolations() == 0);

    synth.setNumVoices(2);
    synth.setPreloadSize(256);
    CHECK(countViolations() == 0);
    REQUIRE(synth.getRegionView(0)->sampleData->preloadedData.getNumFrames() == 256);

    synth.getResources().getFilePool().waitForBackgroundLoading();
}

TEST_CASE("[RTSafety] Adding, replacing and removing regions is RT-safe")
{
    sfz::Synth synth;
    synth.setLogBufferingEnabled(true);
    REQUIRE(synth.loadSfzString(testFile("rt_safety_regions.sfz"), R"(
        <region> sample=looped_flute.wav
        <region> sample=*sine trigger=release
    )"));

    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.noteOn(0, 60, 100);
    synth.renderBlock(buffer);

    const auto countViolations = [&]() {
        ScopedRTGuard guard;
        for (int key = 50; key < 80; ++key) {
            synth.noteOn(0, key, 100);
            synth.cc(1, 20, key);
            synth.noteOff(2, key, 0);
        }

        for (int block = 0; block < 4; ++block)
            synth.renderBlock(buffer);

        return ScopedRTGuard::violations();
    };

    // Everything that the instrument does not have yet
    REQUIRE(synth.addRegions(R"(
        <master> polyphony=20 <group> group=2 polyphony=10
        <region> sample=*saw output=2 sw_last=30 sw_default=30 sw_lokey=30 sw_hikey=40 sw_label=A_long_enough_label_for_the_heap
            cutoff=500 cutoff2=2000 cutoff_oncc20=1200 cutoff_smoothcc20=50 eq1_gain=3 eq2_gain=4 eq3_gain=5 eq4_gain=3
            lfo01_freq=1 lfo02_freq=2 lfo03_freq=3 lfo03_pitch=100 eg01_level1=1 eg01_time1=0.1 eg01_volume=3
            pitcheg_depth=100 amplfo_depth=3 pitchlfo_depth=20 fillfo_depth=100 fileg_depth=300
        <region> sample=kick.wav on_locc20=64 on_hicc20=127 trigger=release
    )"));
    CHECK(countViolations() == 0);

    // More layers than the lists had room for
    for (int i = 0; i < 100; ++i)
        REQUIRE(synth.addRegions("<region> sample=*sine locc21=64"));

    CHECK(countViolations() == 0);

    REQUIRE(synth.replaceRegion(0, "<region> sample=kick.wav group=5"));
    REQUIRE(synth.replaceRegion(1, "<region> sample=*triangle trigger=release"));
    REQUIRE(synth.removeRegion(2));
    CHECK(countViolations() == 0);

    synth.getResources().getFilePool().waitForBackgroundLoading();
}
