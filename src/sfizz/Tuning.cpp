// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Tuning.h"
#include "Tunings.h" // Surge tuning library
#include "LoggerMixin.h"
#include "utility/Debug.h"
#include "utility/FileWatch.h"
#include "utility/Handoff.h"
#include "utility/U8Strings.h"
#include <absl/memory/memory.h>
#include <absl/types/optional.h>
#include <algorithm>
#include <atomic>
#include <fstream>
#include <sstream>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>

namespace sfz {

namespace {

constexpr int16_t defaultRootKey = Tuning::defaultRootKey;
constexpr float defaultTuningFrequency = Tuning::defaultTuningFrequency;

/**
 * @brief The root key and the tuning frequency, and whether they come from the
 * loaded keyboard mapping.
 */
struct Parameters {
    float tuningFrequency { defaultTuningFrequency };
    int16_t rootKey { defaultRootKey };
    uint16_t customMapping { 0 }; //!< 0 or 1; not a bool, for compare_exchange to see no padding

    bool operator==(const Parameters& other) const noexcept
    {
        return tuningFrequency == other.tuningFrequency && rootKey == other.rootKey && customMapping == other.customMapping;
    }
};

int16_t validRootKey(int rootKey) noexcept
{
    return static_cast<int16_t>(std::max(0, std::min<int>(std::numeric_limits<int16_t>::max(), rootKey)));
}

// The platforms where this needs libatomic are the ones where uint64_t does
static_assert(sizeof(Parameters) == sizeof(uint64_t)
        && std::atomic<Parameters>::is_always_lock_free == std::atomic<uint64_t>::is_always_lock_free,
    "The parameters must be as lock-free as a 64-bit integer");

Tunings::KeyboardMapping mappingFromParameters(const Parameters& parameters)
{
    // root note is the start of octave. like Scala
    // fixed frequency of the root note
    return Tunings::startScaleOnAndTuneNoteTo(parameters.rootKey, 69, parameters.tuningFrequency);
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

    float keyFractional12TET(int key) const noexcept
    {
        return keysFractional12TET[std::max(0, std::min(numKeys - 1, key + keyOffset))];
    }

    Tunings::Tuning tuning;
    std::array<float, numKeys> keysFractional12TET;
    Parameters parameters;
};

} // namespace

// Any thread sets the root key and the tuning frequency, which replaces the
// loaded mapping. The control thread loads the scales and mappings, and the
// audio thread reads the tables.
//
// `parameters_` tells which of a mapping and a set value came last. A load makes
// new tables aside and publishes them through `handoff_`; the audio thread adopts
// them at its next call, and gives the previous ones back. It then makes them
// again if the parameters changed since.
struct Tuning::Impl : LoggerMixin {
public:
    using LoggerMixin::log;

    Impl();

    // Control thread
    bool updateScale(Tunings::Scale scale, absl::optional<fs::path> sourceFile = {});
    bool updateMapping(const Tunings::KeyboardMapping& mapping, absl::optional<fs::path> sourceFile = {});
    void resetMapping();
    void loadEqualTemperament();
    bool shouldReloadScala();
    bool shouldReloadKbm();

    // Audio thread
    const TuningTables& tables() const noexcept { return *tables_; }
    void adoptPending() noexcept;

    // Any thread
    void setRootKey(int rootKey) noexcept
    {
        setParameters([rootKey](Parameters& parameters) { parameters.rootKey = validRootKey(rootKey); });
    }
    void setTuningFrequency(float frequency) noexcept
    {
        setParameters([frequency](Parameters& parameters) { parameters.tuningFrequency = std::max(0.0f, frequency); });
    }
    Parameters parameters() const noexcept { return parameters_.load(std::memory_order_acquire); }

private:
    /**
     * @brief Change the parameters, which then replace the loaded mapping.
     */
    template <class F>
    void setParameters(F&& change) noexcept;

    /**
     * @brief Make the tables of a scale and a mapping.
     *
     * @param parameters what the audio thread compares with the current ones
     *
     * @return null if they are incompatible
     */
    std::unique_ptr<TuningTables> makeTables(const Tunings::Scale& scale, const Tunings::KeyboardMapping& mapping, const Parameters& parameters);

private:
    // Control thread: what the last loads left. The mapping is only the current
    // one if the parameters say so.
    Tunings::Scale scale_ { Tunings::evenTemperament12NoteScale() };
    Tunings::KeyboardMapping customMapping_;
    FileWatch scalaWatch_;
    FileWatch kbmWatch_;

    // Audio thread: the tables it reads, which it owns
    std::unique_ptr<TuningTables> tables_ { absl::make_unique<TuningTables>() };

    // Tables that a load publishes
    Handoff<TuningTables> handoff_;

    // Any thread. Only a load says that they come from a mapping.
    std::atomic<Parameters> parameters_ { Parameters {} };
};

Tuning::Impl::Impl()
{
    tables_->update(scale_, mappingFromParameters(tables_->parameters));
}

std::unique_ptr<TuningTables> Tuning::Impl::makeTables(const Tunings::Scale& scale, const Tunings::KeyboardMapping& mapping, const Parameters& parameters)
{
    auto tables = absl::make_unique<TuningTables>();
    tables->parameters = parameters;
    try {
        tables->update(scale, mapping);
    }
    catch (const Tunings::TuningError& error) {
        log(LogMessage::Error, "Tuning: %s", error.what());
        return {};
    }

    return tables;
}

bool Tuning::Impl::updateScale(Tunings::Scale scale, absl::optional<fs::path> sourceFile)
{
    // Not used, and the audio thread would allocate to copy it
    scale.description = {};

    // If they change from now on, the audio thread applies them on this scale
    const Parameters parameters = this->parameters();
    auto tables = makeTables(scale, parameters.customMapping ? customMapping_ : mappingFromParameters(parameters), parameters);
    if (!tables)
        return false;

    scale_ = std::move(scale);
    handoff_.publish(std::move(tables));
    scalaWatch_.watch(std::move(sourceFile));
    return true;
}

bool Tuning::Impl::updateMapping(const Tunings::KeyboardMapping& mapping, absl::optional<fs::path> sourceFile)
{
    Parameters parameters;
    parameters.tuningFrequency = std::max(0.0f, static_cast<float>(mapping.tuningFrequency));
    parameters.rootKey = validRootKey(mapping.middleNote);
    parameters.customMapping = 1;
    auto tables = makeTables(scale_, mapping, parameters);
    if (!tables)
        return false;

    // The mapping replaces what was set until here. The parameters go first: the
    // audio thread keeps its tables until it gets the ones of the mapping, while
    // it would drop a mapping that it gets before its parameters.
    customMapping_ = mapping;
    parameters_.store(parameters, std::memory_order_release);
    handoff_.publish(std::move(tables));
    kbmWatch_.watch(std::move(sourceFile));
    return true;
}

void Tuning::Impl::resetMapping()
{
    // The audio thread makes its tables again without the mapping
    setParameters([](Parameters&) {});
    kbmWatch_.clear();
}

void Tuning::Impl::loadEqualTemperament()
{
    const auto equalScale = Tunings::evenTemperament12NoteScale();
    if (!updateScale(equalScale)) {
        resetMapping();
        updateScale(equalScale);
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
    if (!parameters().customMapping)
        kbmWatch_.clear();

    if (kbmWatch_.hasChanged(true)) {
        log(LogMessage::Debug, "KBM file changed");
        return true;
    }

    return false;
}

void Tuning::Impl::adoptPending() noexcept
{
    if (TuningTables* next = handoff_.take()) {
        handoff_.giveBack(tables_.release());
        tables_.reset(next);
    }

    // Read them after the tables, to have the ones of their mapping or newer
    // ones. The tables of a mapping only come from its load.
    const Parameters parameters = this->parameters();
    TuningTables& tables = *tables_;
    if (parameters.customMapping || parameters == tables.parameters)
        return;

    tables.update(tables.tuning.scale, mappingFromParameters(parameters));
    tables.parameters = parameters;
}

template <class F>
void Tuning::Impl::setParameters(F&& change) noexcept
{
    // Another thread can change the other parameter at the same time
    Parameters current = parameters();
    Parameters next;
    do {
        next = current;
        change(next);
        next.customMapping = 0;
    } while (!parameters_.compare_exchange_weak(current, next, std::memory_order_acq_rel, std::memory_order_acquire));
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

void Tuning::setScalaRootKey(int rootKey) noexcept
{
    ASSERT(rootKey >= 0);
    impl_->setRootKey(rootKey);
}

int Tuning::getScalaRootKey() const noexcept
{
    return impl_->parameters().rootKey;
}

void Tuning::setTuningFrequency(float frequency) noexcept
{
    ASSERT(frequency >= 0);
    impl_->setTuningFrequency(frequency);
}

float Tuning::getTuningFrequency() const noexcept
{
    return impl_->parameters().tuningFrequency;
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
    return impl_->tables().keyFractional12TET(midiKey);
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
