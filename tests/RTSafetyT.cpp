// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Catch.h"
#include "TestHelpers.h"
#include "sfizz/AudioBuffer.h"
#include "sfizz/FilePool.h"
#include "sfizz/Logger.h"
#include "sfizz/Messaging.h"
#include "sfizz/Region.h"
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

TEST_CASE("[RTSafety] Messages that read and change the regions are RT-safe")
{
    sfz::Synth synth;
    synth.setLogBufferingEnabled(true);
    REQUIRE(synth.loadSfzString("messages.sfz", R"(
        <region> sample=*saw key=60 cutoff=500 eq1_gain=3 cutoff_oncc20=1200
            eg1_time1=0.1 eg1_level1=1 eg1_time2=1 eg1_level2=0.5 eg1_sustain=2 eg1_cutoff=1200
        <region> sample=*sine key=62
    )"));

    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.noteOn(0, 60, 100);
    synth.renderBlock(buffer);

    sfz::Client client { nullptr };
    sfizz_arg_t frequency;
    frequency.f = 300.0f;

    const auto countViolations = [&](const char* path, const char* sig) {
        ScopedRTGuard guard;
        synth.dispatchMessage(client, 0, path, sig, &frequency);
        return ScopedRTGuard::violations();
    };

    CHECK(countViolations("/num_regions", "") == 0);
    CHECK(countViolations("/region0/filter0/cutoff_cc20", "") == 0);
    CHECK(countViolations("/region0/filter0/cutoff", "f") == 0);

    // Up to the filters and EQs that the voices have in advance
    for (int i = 0; i < 2; ++i) {
        CHECK(countViolations("/region0/add_filter", "") == 0);
        CHECK(countViolations("/region1/add_filter", "") == 0);
    }

    for (int i = 0; i < 3; ++i) {
        CHECK(countViolations("/region0/add_eq", "") == 0);
        CHECK(countViolations("/region1/add_eq", "") == 0);
    }

    CHECK(countViolations("/region0/add_eg", "") == 0);
    CHECK(countViolations("/region1/add_eg", "") == 0);
    for (int i = 0; i < 10; ++i) {
        CHECK(countViolations("/region0/eg0/add_point", "") == 0);
        CHECK(countViolations("/region1/eg0/add_point", "") == 0);
    }

    CHECK(countViolations("/region0/eg0/point0/shape", "f") == 0);
    CHECK(countViolations("/region0/eg0/point0/shape", "f") == 0);
    CHECK(countViolations("/region1/eg0/point0/shape", "f") == 0);
    CHECK(countViolations("/region0/filter2/cutoff", "f") == 0);
    CHECK(countViolations("/region0/eq3/frequency", "f") == 0);

    // Each type of CC map, twice for the same CC and up to several CCs
    for (const char* path : { "/region1/delay_cc33", "/region1/delay_cc33", "/region1/delay_cc20",
             "/region1/filter0/veltrack_cc33", "/region1/ampeg_attack_cc33", "/region0/ampeg_attack_cc33",
             "/region1/eg0/point0/time_cc33", "/region1/eg0/point0/level_cc33" }) {
        INFO(path);
        CHECK(countViolations(path, "f") == 0);
    }

    CHECK(countViolations("/region1/ampeg_attack_curvecc34", "i") == 0);
    sfizz_arg_t args[2] {};
    args[0].f = 0.1f;
    args[1].f = 0.9f;
    {
        ScopedRTGuard guard;
        synth.dispatchMessage(client, 0, "/region1/xfin_cc_range33", "ff", args);
        args[0].h = 100;
        synth.dispatchMessage(client, 0, "/region1/offset_cc33", "h", args);
        CHECK(ScopedRTGuard::violations() == 0);
    }

    const sfz::Region& region = *synth.getRegionView(1);
    CHECK(region.delayCC.size() == 2);
    CHECK(region.delayCC.contains(20));
    CHECK(region.offsetCC.getWithDefault(33) == 100);

    ScopedRTGuard guard;
    synth.noteOn(0, 60, 100);
    synth.noteOn(0, 62, 100);
    synth.renderBlock(buffer);
    CHECK(ScopedRTGuard::violations() == 0);
}

TEST_CASE("[RTSafety] Messages that change what plays the regions are RT-safe")
{
    sfz::Synth synth;
    synth.setLogBufferingEnabled(true);
    REQUIRE(synth.loadSfzString("messages.sfz", R"(
        <region> sample=*saw key=60
        <region> sample=*sine key=62 sw_last=24
    )"));

    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.noteOn(0, 60, 100);
    synth.renderBlock(buffer);
    sfz::Client client { nullptr };

    const auto countViolations = [&](const char* path, const char* sig, sfizz_arg_t first, sfizz_arg_t second) {
        const sfizz_arg_t args[2] { first, second };
        ScopedRTGuard guard;
        synth.dispatchMessage(client, 0, path, sig, args);
        return ScopedRTGuard::violations();
    };

    const auto integer = [](int value) { sfizz_arg_t arg; arg.i = value; return arg; };
    const auto wide = [](int64_t value) { sfizz_arg_t arg; arg.h = value; return arg; };
    const auto real = [](float value) { sfizz_arg_t arg; arg.f = value; return arg; };
    const auto text = [](const char* value) { sfizz_arg_t arg; arg.s = value; return arg; };

    CHECK(countViolations("/region0/key_range", "ii", integer(0), integer(127)) == 0);
    CHECK(countViolations("/region1/key_range", "ii", integer(0), integer(127)) == 0);
    CHECK(countViolations("/region0/sw_last", "ii", integer(20), integer(30)) == 0);
    CHECK(countViolations("/region1/sw_last", "i", integer(26), {}) == 0);
    CHECK(countViolations("/region0/sw_down", "i", integer(40), {}) == 0);
    CHECK(countViolations("/region0/sw_up", "i", integer(41), {}) == 0);
    CHECK(countViolations("/region0/sw_previous", "i", integer(42), {}) == 0);
    CHECK(countViolations("/region0/cc_range30", "ff", real(0.0f), real(0.5f)) == 0);
    CHECK(countViolations("/region1/start_cc_range31", "ff", real(0.5f), real(1.0f)) == 0);
    CHECK(countViolations("/region0/trigger", "s", text("release"), {}) == 0);
    CHECK(countViolations("/region1/sw_label", "s", text("A label too long for the small string optimization"), {}) == 0);
    for (int group = 1; group <= 16; ++group)
        CHECK(countViolations("/region0/group", "h", wide(group * 100), {}) == 0);

    CHECK(synth.getRegionView(1)->keyswitchLabel == std::string("A label too long for the small string optimization"));
    CHECK(synth.getRegionView(0)->trigger == sfz::Trigger::release);

    ScopedRTGuard guard;
    synth.noteOn(0, 26, 100);
    synth.cc(0, 64, 127);
    synth.noteOn(0, 42, 100);
    synth.noteOff(0, 42, 100);
    synth.cc(0, 64, 0);
    synth.renderBlock(buffer);
    CHECK(ScopedRTGuard::violations() == 0);
}
