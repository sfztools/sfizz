// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Tuning.h"
#include "Tunings.h" // Surge tuning library
#include "LoggerMixin.h"
#include "utility/Debug.h"
#include "utility/U8Strings.h"
#include <absl/types/optional.h>
#include <algorithm>
#include <fstream>
#include <sstream>
#include <array>
#include <cmath>

namespace sfz {

struct Tuning::Impl : LoggerMixin {
public:
    using LoggerMixin::log;

    Impl() { updateKeysFractional12TET(); }

    const Tunings::Tuning& tuning() const { return tuning_; }

    float getKeyFractional12TET(int midiKey) const;

    int rootKey() const { return rootKey_; }
    float tuningFrequency() const { return tuningFrequency_; }

    bool updateScale(const Tunings::Scale& scale, absl::optional<fs::path> sourceFile = {});
    bool updateMapping(const Tunings::KeyboardMapping& mapping, absl::optional<fs::path> sourceFile = {});
    void resetMapping();
    void loadEqualTemperament();
    bool shouldReloadScala();
    bool shouldReloadKbm();
    void updateRootKey(int rootKey);
    void updateTuningFrequency(float tuningFrequency);
    void reset();
private:
    struct FileWatch {
        absl::optional<fs::path> file;
        fs::file_time_type modificationTime { fs::file_time_type::min() };

        void set(absl::optional<fs::path> path)
        {
            file = std::move(path);
            if (file) {
                std::error_code ec;
                const auto time = fs::last_write_time(extendedLengthPath(*file), ec);
                modificationTime = ec ? fs::file_time_type::min() : time;
            } else {
                modificationTime = fs::file_time_type::min();
            }
        }

        void reset()
        {
            file.reset();
            modificationTime = fs::file_time_type::min();
        }

        bool hasChanged()
        {
            if (!file)
                return false;

            std::error_code ec;
            const auto newTime = fs::last_write_time(extendedLengthPath(*file), ec);
            if (!ec && newTime > modificationTime) {
                modificationTime = newTime;
                return true;
            }

            return false;
        }
    };

    void updateKeysFractional12TET();
    static Tunings::KeyboardMapping mappingFromParameters(int rootKey, float tuningFrequency);

private:
    static constexpr int defaultRootKey = 60;
    static constexpr float defaultTuningFrequency = 440.0;
    int rootKey_ = defaultRootKey;
    float tuningFrequency_ = defaultTuningFrequency;
    bool customMapping_ = false;

    Tunings::Tuning tuning_ {
        Tunings::evenTemperament12NoteScale(),
        mappingFromParameters(defaultRootKey, defaultTuningFrequency)
    };

    FileWatch scalaWatch_;
    FileWatch kbmWatch_;

    static constexpr int numKeys = Tunings::Tuning::N;
    static constexpr int keyOffset = 256; // Surge tuning has key range ±256
    std::array<float, numKeys> keysFractional12TET_;
};

void Tuning::Impl::reset()
{
    rootKey_ = defaultRootKey;
    tuningFrequency_ = defaultTuningFrequency;
    customMapping_ = false;
    tuning_ = Tunings::Tuning(
        Tunings::evenTemperament12NoteScale(),
        mappingFromParameters(defaultRootKey, defaultTuningFrequency)
    );
    scalaWatch_.reset();
    kbmWatch_.reset();
    updateKeysFractional12TET();
}

float Tuning::Impl::getKeyFractional12TET(int midiKey) const
{
    return keysFractional12TET_[std::max(0, std::min(numKeys - 1, midiKey + keyOffset))];
}

bool Tuning::Impl::updateScale(const Tunings::Scale& scale, absl::optional<fs::path> sourceFile)
{
    try {
        tuning_ = Tunings::Tuning(scale, tuning_.keyboardMapping);
    }
    catch (const Tunings::TuningError& error) {
        log(LogMessage::Error, "Tuning: %s", error.what());
        return false;
    }

    updateKeysFractional12TET();
    scalaWatch_.set(std::move(sourceFile));
    return true;
}

bool Tuning::Impl::updateMapping(const Tunings::KeyboardMapping& mapping, absl::optional<fs::path> sourceFile)
{
    try {
        tuning_ = Tunings::Tuning(tuning_.scale, mapping);
    }
    catch (const Tunings::TuningError& error) {
        log(LogMessage::Error, "Tuning: %s", error.what());
        return false;
    }

    rootKey_ = std::max(0, mapping.middleNote);
    tuningFrequency_ = std::max(0.0f, static_cast<float>(mapping.tuningFrequency));
    customMapping_ = true;
    updateKeysFractional12TET();
    kbmWatch_.set(std::move(sourceFile));
    return true;
}

void Tuning::Impl::resetMapping()
{
    const auto fallback = mappingFromParameters(rootKey_, tuningFrequency_);
    try {
        tuning_ = Tunings::Tuning(tuning_.scale, fallback);
    }
    catch (const Tunings::TuningError& error) {
        log(LogMessage::Error, "Tuning: %s", error.what());
        tuning_ = Tunings::Tuning(Tunings::evenTemperament12NoteScale(), fallback);
        scalaWatch_.reset();
    }

    customMapping_ = false;
    kbmWatch_.reset();
    updateKeysFractional12TET();
}

void Tuning::Impl::loadEqualTemperament()
{
    const auto equalScale = Tunings::evenTemperament12NoteScale();
    if (!updateScale(equalScale)) {
        tuning_ = Tunings::Tuning(equalScale, mappingFromParameters(rootKey_, tuningFrequency_));
        customMapping_ = false;
        scalaWatch_.reset();
        kbmWatch_.reset();
        updateKeysFractional12TET();
    }
}

bool Tuning::Impl::shouldReloadScala()
{
    if (scalaWatch_.hasChanged()) {
        log(LogMessage::Debug, "Scala file changed");
        return true;
    }

    return false;
}

bool Tuning::Impl::shouldReloadKbm()
{
    if (kbmWatch_.hasChanged()) {
        log(LogMessage::Debug, "KBM file changed");
        return true;
    }

    return false;
}

void Tuning::Impl::updateRootKey(int rootKey)
{
    ASSERT(rootKey >= 0);
    rootKey = std::max(0, rootKey);

    if (!customMapping_ && rootKey_ == rootKey)
        return;

    try {
        tuning_ = Tunings::Tuning(tuning_.scale, mappingFromParameters(rootKey, tuningFrequency_));
    }
    catch (const Tunings::TuningError& error) {
        log(LogMessage::Error, "Tuning: %s", error.what());
        return;
    }

    rootKey_ = rootKey;
    customMapping_ = false;
    kbmWatch_.reset();
    updateKeysFractional12TET();
}

void Tuning::Impl::updateTuningFrequency(float tuningFrequency)
{
    ASSERT(tuningFrequency >= 0);
    tuningFrequency = std::max(0.0f, tuningFrequency);

    if (!customMapping_ && tuningFrequency_ == tuningFrequency)
        return;

    try {
        tuning_ = Tunings::Tuning(tuning_.scale, mappingFromParameters(rootKey_, tuningFrequency));
    }
    catch (const Tunings::TuningError& error) {
        log(LogMessage::Error, "Tuning: %s", error.what());
        return;
    }

    tuningFrequency_ = tuningFrequency;
    customMapping_ = false;
    kbmWatch_.reset();
    updateKeysFractional12TET();
}

void Tuning::Impl::updateKeysFractional12TET()
{
    // mapping of MIDI key to equal temperament key
    for (int key = 0; key < numKeys; ++key) {
        double freq = tuning_.frequencyForMidiNote(key - keyOffset);
        keysFractional12TET_[key] = (freq > 0.0)
            ? static_cast<float>(12.0 * std::log2(freq / 440.0) + 69.0)
            : 0.0f;
    }
}

Tunings::KeyboardMapping Tuning::Impl::mappingFromParameters(int rootKey, float tuningFrequency)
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
    return impl_->tuning().frequencyForMidiNote(midiKey);
}

bool Tuning::isKeyMapped(int midiKey) const
{
    return impl_->tuning().isMidiNoteMapped(midiKey);
}

float Tuning::getKeyFractional12TET(int midiKey)
{
    return impl_->getKeyFractional12TET(midiKey);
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
