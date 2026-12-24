// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Tuning.h"
#include "Tunings.h" // Surge tuning library
#include "LoggerMixin.h"
#include "utility/Debug.h"
#include "utility/FileWatch.h"
#include "utility/U8Strings.h"
#include <absl/memory/memory.h>
#include <absl/types/optional.h>
#include <atomic_queue/atomic_queue.h>
#include <algorithm>
#include <atomic>
#include <fstream>
#include <sstream>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace sfz {

namespace {

constexpr int defaultRootKey = 60;
constexpr float defaultTuningFrequency = 440.0f;

/**
 * @brief A value with the number of times that the audio thread had changed
 * it, packed to be stored in an atomic.
 */
template <class T>
struct Counted {
    static_assert(sizeof(T) == sizeof(uint32_t), "The value must fit in 32 bits");

    T value;
    uint32_t count;

    uint64_t pack() const noexcept
    {
        uint32_t bits;
        std::memcpy(&bits, &value, sizeof(bits));
        return (static_cast<uint64_t>(count) << 32) | bits;
    }

    static Counted unpack(uint64_t packed) noexcept
    {
        Counted counted;
        const auto bits = static_cast<uint32_t>(packed);
        std::memcpy(&counted.value, &bits, sizeof(bits));
        counted.count = static_cast<uint32_t>(packed >> 32);
        return counted;
    }
};

Tunings::KeyboardMapping mappingFromParameters(int rootKey, float tuningFrequency)
{
#if 1
    // root note is the start of octave. like Scala
#else
    // root note is the start of next octave. like Sforzando
    rootKey = std::max(0, rootKey - 12);
#endif
    // fixed frequency of the root note
    return Tunings::startScaleOnAndTuneNoteTo(rootKey, 69, tuningFrequency);
}

/**
 * @brief The tables that the voices read, and what they were made from.
 */
struct TuningTables {
    static constexpr int numKeys = Tunings::Tuning::N;
    static constexpr int keyOffset = 256; // Surge tuning has key range ±256

    /**
     * @brief Make the tables from a scale and a keyboard mapping.
     *
     * This throws a TuningError if they are incompatible, which cannot happen
     * for a valid scale and a mapping from mappingFromParameters(). It does
     * not allocate in this case, as the scales have no description.
     */
    void update(const Tunings::Scale& scale, const Tunings::KeyboardMapping& mapping)
    {
        tuning = Tunings::Tuning(scale, mapping);

        // mapping of MIDI key to equal temperament key
        for (int key = 0; key < numKeys; ++key) {
            const double freq = tuning.frequencyForMidiNote(key - keyOffset);
            keysFractional12TET[key] = (freq > 0.0)
                ? static_cast<float>(12.0 * std::log2(freq / 440.0) + 69.0)
                : 0.0f;
        }
    }

    Tunings::Tuning tuning;
    std::array<float, numKeys> keysFractional12TET;
    bool customMapping = false;
    Counted<int32_t> rootKey { defaultRootKey, 0 };
    Counted<float> tuningFrequency { defaultTuningFrequency, 0 };
};

} // namespace

// The control thread loads the scales and mappings, while the audio thread
// sets the root key and the tuning frequency and reads the tables.
//
// A load makes new tables aside and publishes them to `pending_`; the audio
// thread adopts them at its next call, and hands the previous ones back
// through `toFree_` for the next load to delete.
//
// The audio thread can change the root key or the frequency while a load makes
// its tables, which then have the previous value. Each of the two values goes
// with the number of times that the audio thread changed it, so both sides
// find such a change, and it applies on top of the load.
struct Tuning::Impl : LoggerMixin {
public:
    using LoggerMixin::log;

    Impl();
    ~Impl();

    // Control thread
    bool updateScale(const Tunings::Scale& scale, absl::optional<fs::path> sourceFile = {});
    bool updateMapping(const Tunings::KeyboardMapping& mapping, absl::optional<fs::path> sourceFile = {});
    void resetMapping();
    void loadEqualTemperament();
    bool shouldReloadScala();
    bool shouldReloadKbm();

    // Audio thread
    const TuningTables& tables() const noexcept { return *tables_; }
    void adoptPending() noexcept;
    void updateRootKey(int rootKey) noexcept;
    void updateTuningFrequency(float tuningFrequency) noexcept;

    // Any thread
    int rootKey() const noexcept { return latest<int32_t>(loadedRootKey_, hostRootKey_); }
    float tuningFrequency() const noexcept { return latest<float>(loadedTuningFrequency_, hostTuningFrequency_); }

private:
    /**
     * @brief Take the changes that the audio thread made since the last call,
     * which replace the loaded mapping.
     */
    void syncHostChanges();

    /**
     * @brief Make tables from a scale and the mapping, then publish them.
     *
     * @return false if they are incompatible, in which case nothing changes
     */
    bool publish(const Tunings::Scale& scale, const absl::optional<Tunings::KeyboardMapping>& mapping);

    void freeReplacedTables();

    /**
     * @brief Make the tables of the audio thread again, from their scale, root
     * key and tuning frequency, without the loaded mapping.
     */
    void updateFromParameters() noexcept;

    template <class T>
    static T latest(const std::atomic<uint64_t>& loaded, const std::atomic<uint64_t>& host) noexcept
    {
        // In this order, the host value is at least as recent as the one
        // that the load knew
        const auto loadedValue = Counted<T>::unpack(loaded.load(std::memory_order_acquire));
        const auto hostValue = Counted<T>::unpack(host.load(std::memory_order_acquire));
        return (hostValue.count != loadedValue.count) ? hostValue.value : loadedValue.value;
    }

private:
    // Control thread: what the last load left, with the changes of the audio
    // thread that it knows
    Tunings::Scale scale_ { Tunings::evenTemperament12NoteScale() };
    absl::optional<Tunings::KeyboardMapping> customMapping_;
    Counted<int32_t> rootKey_ { defaultRootKey, 0 };
    Counted<float> tuningFrequency_ { defaultTuningFrequency, 0 };
    FileWatch scalaWatch_;
    FileWatch kbmWatch_;

    // Audio thread: the tables it reads, which it owns
    TuningTables* tables_ { nullptr };

    // Published by a load and not adopted yet
    std::atomic<TuningTables*> pending_ { nullptr };

    // Tables that the audio thread no longer uses. It can adopt two tables at
    // most between two loads: the ones of the last load, and the ones that
    // were pending before it.
    static constexpr unsigned freeQueueCapacity = 8;
    atomic_queue::AtomicQueue2<TuningTables*, freeQueueCapacity> toFree_;

    // Packed values after the last load, and after the last change by the
    // audio thread
    std::atomic<uint64_t> loadedRootKey_ { rootKey_.pack() };
    std::atomic<uint64_t> loadedTuningFrequency_ { tuningFrequency_.pack() };
    std::atomic<uint64_t> hostRootKey_ { rootKey_.pack() };
    std::atomic<uint64_t> hostTuningFrequency_ { tuningFrequency_.pack() };
};

Tuning::Impl::Impl()
{
    auto tables = absl::make_unique<TuningTables>();
    tables->update(scale_, mappingFromParameters(defaultRootKey, defaultTuningFrequency));
    tables_ = tables.release();
}

Tuning::Impl::~Impl()
{
    delete pending_.exchange(nullptr);
    delete tables_;
    freeReplacedTables();
}

void Tuning::Impl::syncHostChanges()
{
    const auto rootKey = Counted<int32_t>::unpack(hostRootKey_.load(std::memory_order_acquire));
    const auto tuningFrequency = Counted<float>::unpack(hostTuningFrequency_.load(std::memory_order_acquire));
    const bool rootKeyChanged = rootKey.count != rootKey_.count;
    const bool tuningFrequencyChanged = tuningFrequency.count != tuningFrequency_.count;
    if (!rootKeyChanged && !tuningFrequencyChanged)
        return;

    if (rootKeyChanged)
        rootKey_ = rootKey;

    if (tuningFrequencyChanged)
        tuningFrequency_ = tuningFrequency;

    customMapping_.reset();
    kbmWatch_.clear();
}

bool Tuning::Impl::publish(const Tunings::Scale& scale, const absl::optional<Tunings::KeyboardMapping>& mapping)
{
    freeReplacedTables();

    auto tables = absl::make_unique<TuningTables>();
    try {
        tables->update(scale, mapping ? *mapping : mappingFromParameters(rootKey_.value, tuningFrequency_.value));
    }
    catch (const Tunings::TuningError& error) {
        log(LogMessage::Error, "Tuning: %s", error.what());
        return false;
    }

    scale_ = scale;
    customMapping_ = mapping;
    if (mapping) {
        rootKey_.value = std::max(0, mapping->middleNote);
        tuningFrequency_.value = std::max(0.0f, static_cast<float>(mapping->tuningFrequency));
    }
    tables->customMapping = mapping.has_value();
    tables->rootKey = rootKey_;
    tables->tuningFrequency = tuningFrequency_;
    loadedRootKey_.store(rootKey_.pack(), std::memory_order_release);
    loadedTuningFrequency_.store(tuningFrequency_.pack(), std::memory_order_release);

    // Pending tables that the audio thread never adopted come back
    delete pending_.exchange(tables.release(), std::memory_order_acq_rel);
    return true;
}

void Tuning::Impl::freeReplacedTables()
{
    TuningTables* tables = nullptr;
    while (toFree_.try_pop(tables))
        delete tables;
}

bool Tuning::Impl::updateScale(const Tunings::Scale& scale, absl::optional<fs::path> sourceFile)
{
    syncHostChanges();
    if (!publish(scale, customMapping_))
        return false;

    scalaWatch_.watch(std::move(sourceFile));
    return true;
}

bool Tuning::Impl::updateMapping(const Tunings::KeyboardMapping& mapping, absl::optional<fs::path> sourceFile)
{
    syncHostChanges();
    if (!publish(scale_, mapping))
        return false;

    kbmWatch_.watch(std::move(sourceFile));
    return true;
}

void Tuning::Impl::resetMapping()
{
    syncHostChanges();
    publish(scale_, absl::nullopt);
    kbmWatch_.clear();
}

void Tuning::Impl::loadEqualTemperament()
{
    const auto equalScale = Tunings::evenTemperament12NoteScale();
    if (!updateScale(equalScale)) {
        publish(equalScale, absl::nullopt);
        scalaWatch_.clear();
        kbmWatch_.clear();
    }
}

bool Tuning::Impl::shouldReloadScala()
{
    if (scalaWatch_.hasChanged(true)) {
        log(LogMessage::Debug, "Scala file changed");
        return true;
    }

    return false;
}

bool Tuning::Impl::shouldReloadKbm()
{
    // The root key and the tuning frequency replace the mapping
    syncHostChanges();

    if (kbmWatch_.hasChanged(true)) {
        log(LogMessage::Debug, "KBM file changed");
        return true;
    }

    return false;
}

void Tuning::Impl::adoptPending() noexcept
{
    if (pending_.load(std::memory_order_relaxed) == nullptr)
        return;

    TuningTables* next = pending_.exchange(nullptr, std::memory_order_acq_rel);
    if (next == nullptr)
        return;

    TuningTables* previous = tables_;
    tables_ = next;

    // The changes that the load did not know apply on top of it. The counts
    // of the host values are the latest, since only this thread changes them.
    const auto rootKey = Counted<int32_t>::unpack(hostRootKey_.load(std::memory_order_relaxed));
    const auto tuningFrequency = Counted<float>::unpack(hostTuningFrequency_.load(std::memory_order_relaxed));
    const bool rootKeyChanged = rootKey.count != next->rootKey.count;
    const bool tuningFrequencyChanged = tuningFrequency.count != next->tuningFrequency.count;
    if (rootKeyChanged)
        next->rootKey = rootKey;

    if (tuningFrequencyChanged)
        next->tuningFrequency = tuningFrequency;

    if (rootKeyChanged || tuningFrequencyChanged)
        updateFromParameters();

    const bool pushed = toFree_.try_push(previous);
    ASSERT(pushed);
    (void)pushed;
}

void Tuning::Impl::updateFromParameters() noexcept
{
    TuningTables& tables = *tables_;
    tables.update(tables.tuning.scale, mappingFromParameters(tables.rootKey.value, tables.tuningFrequency.value));
    tables.customMapping = false;
}

void Tuning::Impl::updateRootKey(int rootKey) noexcept
{
    ASSERT(rootKey >= 0);
    rootKey = std::max(0, rootKey);

    // This call comes after the pending load
    adoptPending();

    TuningTables& tables = *tables_;
    if (!tables.customMapping && tables.rootKey.value == rootKey)
        return;

    tables.rootKey.value = rootKey;
    ++tables.rootKey.count;
    hostRootKey_.store(tables.rootKey.pack(), std::memory_order_release);
    updateFromParameters();
}

void Tuning::Impl::updateTuningFrequency(float tuningFrequency) noexcept
{
    ASSERT(tuningFrequency >= 0);
    tuningFrequency = std::max(0.0f, tuningFrequency);

    // This call comes after the pending load
    adoptPending();

    TuningTables& tables = *tables_;
    if (!tables.customMapping && tables.tuningFrequency.value == tuningFrequency)
        return;

    tables.tuningFrequency.value = tuningFrequency;
    ++tables.tuningFrequency.count;
    hostTuningFrequency_.store(tables.tuningFrequency.pack(), std::memory_order_release);
    updateFromParameters();
}

///
Tuning::Tuning()
    : impl_(new Impl)
{
}

Tuning::~Tuning()
{
}

void Tuning::setLogger(Logger* logger) noexcept
{
    impl_->setLogger(logger);
}

void Tuning::adoptPending() noexcept
{
    impl_->adoptPending();
}

bool Tuning::loadScalaFile(const fs::path& path)
{
    Tunings::Scale scl;
    fs::ifstream stream(extendedLengthPath(path));

    if (!stream) {
        impl_->log(LogMessage::Error, "Cannot open scale file: %s", u8EncodedString(path).c_str());
        goto failure;
    }

    try {
        scl = Tunings::readSCLStream(stream);
        // Not used, and the audio thread would allocate to copy it
        scl.description = {};
    }
    catch (const Tunings::TuningError& error) {
        impl_->log(LogMessage::Error, "Tuning: %s", error.what());
        goto failure;
    }

    if (scl.count <= 0) {
        impl_->log(LogMessage::Error, "The scale file is empty: %s", u8EncodedString(path).c_str());
        goto failure;
    }

    if (!impl_->updateScale(scl, path))
        goto failure;

    return true;

failure:
    loadEqualTemperamentScale();
    return false;
}

bool Tuning::loadScalaString(const std::string& text)
{
    Tunings::Scale scl;
    std::istringstream stream(text);

    try {
        scl = Tunings::readSCLStream(stream);
        // Not used, and the audio thread would allocate to copy it
        scl.description = {};
    }
    catch (const Tunings::TuningError& error) {
        impl_->log(LogMessage::Error, "Tuning: %s", error.what());
        goto failure;
    }

    if (scl.count <= 0) {
        impl_->log(LogMessage::Error, "Error loading scala string: %s", text.c_str());
        goto failure;
    }

    if (!impl_->updateScale(scl))
        goto failure;

    return true;

failure:
    loadEqualTemperamentScale();
    return false;
}

bool Tuning::loadKbmFile(const fs::path& path)
{
    Tunings::KeyboardMapping kbm;
    fs::ifstream stream(extendedLengthPath(path));

    if (!stream) {
        impl_->log(LogMessage::Error, "Cannot open KBM file: %s", u8EncodedString(path).c_str());
        goto failure;
    }

    try {
        kbm = Tunings::readKBMStream(stream);
    }
    catch (const Tunings::TuningError& error) {
        impl_->log(LogMessage::Error, "Tuning: %s", error.what());
        goto failure;
    }

    if (!impl_->updateMapping(kbm, path))
        goto failure;

    return true;

failure:
    impl_->resetMapping();
    return false;
}

bool Tuning::loadKbmString(const std::string& text)
{
    Tunings::KeyboardMapping kbm;
    std::istringstream stream(text);

    try {
        kbm = Tunings::readKBMStream(stream);
    }
    catch (const Tunings::TuningError& error) {
        impl_->log(LogMessage::Error, "Tuning: %s", error.what());
        goto failure;
    }

    if (!impl_->updateMapping(kbm))
        goto failure;

    return true;

failure:
    impl_->resetMapping();
    return false;
}

void Tuning::setScalaRootKey(int rootKey)
{
    impl_->updateRootKey(rootKey);
}

int Tuning::getScalaRootKey() const
{
    return impl_->rootKey();
}

void Tuning::setTuningFrequency(float frequency)
{
    impl_->updateTuningFrequency(frequency);
}

float Tuning::getTuningFrequency() const
{
    return impl_->tuningFrequency();
}

void Tuning::loadEqualTemperamentScale()
{
    impl_->loadEqualTemperament();
}

float Tuning::getFrequencyOfKey(int midiKey) const
{
    return impl_->tables().tuning.frequencyForMidiNote(midiKey);
}

bool Tuning::isKeyMapped(int midiKey) const
{
    return impl_->tables().tuning.isMidiNoteMapped(midiKey);
}

float Tuning::getKeyFractional12TET(int midiKey) const
{
    const int index = midiKey + TuningTables::keyOffset;
    return impl_->tables().keysFractional12TET[std::max(0, std::min(TuningTables::numKeys - 1, index))];
}

bool Tuning::shouldReloadScala()
{
    return impl_->shouldReloadScala();
}

bool Tuning::shouldReloadKbm()
{
    return impl_->shouldReloadKbm();
}

///
float StretchTuning::getRatioForIntegralKey(int key) const noexcept
{
    return keyDetuneRatio_[std::max(0, std::min(127, key))];
}

float StretchTuning::getRatioForFractionalKey(float key) const noexcept
{
    int index1 = static_cast<int>(key);
    float mu = key - index1;

    index1 = std::max(0, std::min(127, index1));
    int index2 = std::min(127, index1 + 1);

    return keyDetuneRatio_[index1] * (1 - mu) + keyDetuneRatio_[index2] * mu;
}

StretchTuning StretchTuning::createFromDetuneRatios(const float detune[128])
{
    StretchTuning t;
    std::copy(detune, detune + 128, t.keyDetuneRatio_);
    return t;
}

StretchTuning StretchTuning::createRailsbackFromRatio(float stretch)
{
    float data[128];

    static constexpr float railsback21[128] = {
        #include "sfizz/railsback/2-1.h"
    };
    static constexpr float railsback41[128] = {
        #include "sfizz/railsback/4-1.h"
    };
    static constexpr float railsback42[128] = {
        #include "sfizz/railsback/4-2.h"
    };

    // known curves and their matching knob positions
    const float* curves[] = { railsback21, railsback41, railsback42 };
    const float points[] = { 0.25f, 0.5f, 1.0f };
    constexpr int num_curves = sizeof(curves) / sizeof(decltype(curves[0]));

    //
    int index = -1;
    while (index + 1 < num_curves && stretch >= points[index + 1])
        ++index;

    //
    if (index < 0) {
        float mu = std::max(0.0f, stretch / points[0]);
        const float* c = curves[0];
        for (int i = 0; i < 128; ++i)
            data[i] = mu * c[i] + (1 - mu);
    }
    else if (index + 1 < num_curves) {
        float mu = (stretch - points[index]) / (points[index + 1] - points[index]);
        const float* c1 = curves[index];
        const float* c2 = curves[index + 1];
        for (int i = 0; i < 128; ++i)
            data[i] = mu * c2[i] + (1 - mu) * c1[i];
    }
    else {
        const float* c = curves[num_curves - 1];
        for (int i = 0; i < 128; ++i)
            data[i] = c[i];
    }

    //
    return createFromDetuneRatios(data);
}

} // namespace sfz
