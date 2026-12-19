// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Resources.h"
#include "SynthConfig.h"
#include "MidiState.h"
#include "FilePool.h"
#include "BufferPool.h"
#include "Wavetables.h"
#include "Curve.h"
#include "Tuning.h"
#include "BeatClock.h"
#include "Metronome.h"
#include "utility/Debug.h"
#include "Logger.h"
#include "modulations/ModMatrix.h"

namespace sfz {

struct Resources::Impl {
    std::shared_ptr<Logger> logger { std::make_shared<Logger>() };
    SynthConfig synthConfig;
    BufferPool bufferPool;
    MidiState midiState;
    // Those of the current instrument
    CurveSet* curves { nullptr };
    std::shared_ptr<FilePool> filePool;
    WavetablePool wavePool;
    Tuning tuning;
    absl::optional<StretchTuning> stretch;
    ModMatrix* modMatrix { nullptr };
    BeatClock beatClock;
    Metronome metronome;
};

Resources::Resources()
    : Resources(std::make_shared<FilePool>())
{
}

Resources::Resources(std::shared_ptr<FilePool> filePool)
    : impl_(new Impl)
{
    impl_->filePool = filePool ? std::move(filePool) : std::make_shared<FilePool>();
    impl_->bufferPool.setLogger(impl_->logger.get());
    impl_->tuning.setLogger(impl_->logger.get());
    impl_->wavePool.setLogger(impl_->logger.get());
}

Resources::~Resources()
{
    if (impl_)
        setFreeWheeling(false);
}

void Resources::setSampleRate(float samplerate)
{
    Impl& impl = *impl_;
    impl.midiState.setSampleRate(samplerate);
    if (impl.modMatrix)
        impl.modMatrix->setSampleRate(samplerate);

    impl.beatClock.setSampleRate(samplerate);
    impl.metronome.init(samplerate);
}

void Resources::setSamplesPerBlock(int samplesPerBlock)
{
    Impl& impl = *impl_;
    impl.bufferPool.setBufferSize(samplesPerBlock * impl.synthConfig.oversampling);
    impl.midiState.setSamplesPerBlock(samplesPerBlock);
    if (impl.modMatrix)
        impl.modMatrix->setSamplesPerBlock(samplesPerBlock);

    impl.beatClock.setSamplesPerBlock(samplesPerBlock);
}

bool Resources::setFreeWheeling(bool enabled) noexcept
{
    Impl& impl = *impl_;
    if (impl.synthConfig.freeWheeling == enabled)
        return false;

    impl.synthConfig.freeWheeling = enabled;
    if (enabled)
        impl.filePool->beginFreeWheeling();
    else
        impl.filePool->endFreeWheeling();

    return true;
}

void Resources::clearNonState()
{
    Impl& impl = *impl_;
    impl.wavePool.clearFileWaves();
    impl.metronome.clear();
}

void Resources::clearState()
{
    Impl& impl = *impl_;
    impl.midiState.resetNoteStates();
    impl.midiState.resetEventStates();
    impl.beatClock.clear();
}

const SynthConfig& Resources::getSynthConfig() const noexcept
{
    return impl_->synthConfig;
}

const BufferPool& Resources::getBufferPool() const noexcept
{
    return impl_->bufferPool;
}

const MidiState& Resources::getMidiState() const noexcept
{
    return impl_->midiState;
}


const CurveSet& Resources::getCurves() const noexcept
{
    ASSERT(impl_->curves);
    return *impl_->curves;
}

const FilePool& Resources::getFilePool() const noexcept
{
    return *impl_->filePool;
}

const WavetablePool& Resources::getWavePool() const noexcept
{
    return impl_->wavePool;
}

const Tuning& Resources::getTuning() const noexcept
{
    return impl_->tuning;
}

const absl::optional<StretchTuning>& Resources::getStretch() const noexcept
{
    return impl_->stretch;
}

const ModMatrix& Resources::getModMatrix() const noexcept
{
    ASSERT(impl_->modMatrix);
    return *impl_->modMatrix;
}

void Resources::setInstrumentState(ModMatrix& modMatrix, CurveSet& curves) noexcept
{
    impl_->modMatrix = &modMatrix;
    impl_->curves = &curves;
}

const BeatClock& Resources::getBeatClock() const noexcept
{
    return impl_->beatClock;
}

const Metronome& Resources::getMetronome() const noexcept
{
    return impl_->metronome;
}

const Logger& Resources::getLogger() const noexcept
{
    return *impl_->logger;
}

const std::shared_ptr<FilePool>& Resources::getFilePoolPtr() const noexcept
{
    return impl_->filePool;
}

const std::shared_ptr<Logger>& Resources::getLoggerPtr() const noexcept
{
    return impl_->logger;
}

} // namespace sfz
