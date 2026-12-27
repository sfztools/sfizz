// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "Filesystem.h"
#include <memory>

namespace sfz {

class Logger;

/**
 * @brief The tuning of the MIDI keys, from a scale and a keyboard mapping.
 *
 * The loads and the file checks run on the control thread, and can do so while
 * the audio thread uses the tuning. The audio thread switches to the tables of
 * the last load when it calls adoptPending(). It sets the root key and the
 * tuning frequency, and reads the keys.
 */
class Tuning {
public:
    static constexpr int defaultRootKey = 60;
    static constexpr float defaultTuningFrequency = 440.0f;

    Tuning();
    ~Tuning();

    /**
     * @brief Set the logger used for tuning-file messages (not owned).
     *
     * @param logger
     */
    void setLogger(Logger* logger) noexcept;

    /**
     * @brief Switch to the tables of the last load if there are new ones, on
     * the audio thread. This does not allocate.
     */
    void adoptPending() noexcept;

    /**
     * @brief Load a scale from a file in the Scala format.
     */
    bool loadScalaFile(const fs::path& path);

    /**
     * @brief Load a scale from memory in the Scala format.
     */
    bool loadScalaString(const std::string& text);

    /**
     * @brief Load a keyboard mapping from a file in the KBM format.
     */
    bool loadKbmFile(const fs::path& path);

    /**
     * @brief Load a keyboard mapping from memory in the KBM format.
     */
    bool loadKbmString(const std::string& text);

    /**
     * @brief Drop the loaded keyboard mapping and stop watching its file, but
     * keep its root key and tuning frequency.
     */
    void resetMapping();

    /**
     * @brief Set the root key, on the audio thread. It replaces the loaded
     * keyboard mapping.
     */
    void setScalaRootKey(int rootKey);

    /**
     * @brief Get the root key, on any thread. A load changes it at once.
     */
    int getScalaRootKey() const;

    /**
     * @brief Set the tuning frequency, on the audio thread. It replaces the
     * loaded keyboard mapping.
     */
    void setTuningFrequency(float frequency);

    /**
     * @brief Get the tuning frequency, on any thread. A load changes it at once.
     */
    float getTuningFrequency() const;

    /**
     * @brief Load the equal-temperament scale.
     */
    void loadEqualTemperamentScale();

    /**
     * @brief Get the MIDI key frequency under the present tuning.
     *
     * @par Thread-safety constraints
     * - @b RT: audio thread only; call adoptPending() first to see the last load
     */
    float getFrequencyOfKey(int midiKey) const;

    /**
     * @brief Check whether a MIDI key is mapped under the present keyboard mapping.
     *
     * Unmapped keys (marked 'x' in a KBM file) return false.
     *
     * @par Thread-safety constraints
     * - @b RT: audio thread only; call adoptPending() first to see the last load
     */
    bool isKeyMapped(int midiKey) const;

    /**
     * @brief Get the fractional MIDI key reconverted into equal temperament scale.
     *
     * @par Thread-safety constraints
     * - @b RT: audio thread only; call adoptPending() first to see the last load
     */
    float getKeyFractional12TET(int midiKey) const;

    /**
     * @brief Check whether the underlying scala file has changed.
     *
     */
    bool shouldReloadScala();

    /**
     * @brief Check whether the underlying KBM file has changed.
     *
     * This stops watching the file if the root key or the tuning frequency
     * was set since the load, as they replace the keyboard mapping.
     */
    bool shouldReloadKbm();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

class StretchTuning {
public:
    float getRatioForIntegralKey(int key) const noexcept;
    float getRatioForFractionalKey(float key) const noexcept;

    static StretchTuning createFromDetuneRatios(const float detune[128]);
    static StretchTuning createRailsbackFromRatio(float stretch);

private:
    float keyDetuneRatio_[128] {};
};

} // namespace sfz
