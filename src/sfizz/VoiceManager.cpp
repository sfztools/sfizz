// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "VoiceManager.h"
#include "SisterVoiceRing.h"
#include "RegionSet.h"
#include <absl/algorithm/container.h>
#include <absl/numeric/bits.h>

namespace sfz {

void VoiceManager::onVoiceStateChanging(NumericId<Voice> id, Voice::State state)
{
    // A voice is free exactly when idle; it may go to cleanMeUp without playing
    const auto slot = static_cast<size_t>(id.number());
    ASSERT(slot < config::maxVoices);
    const uint64_t slotBit = uint64_t { 1 } << (slot % 64);
    if (state == Voice::State::idle)
        activeSlots_[slot / 64] &= ~slotBit;
    else
        activeSlots_[slot / 64] |= slotBit;

    if (state == Voice::State::idle) {
        Voice* voice = getVoiceById(id);
        const Region* region = voice->getRegion();
        const uint32_t group = region->group;
        RegionSet::removeVoiceFromHierarchy(region, voice);
        swapAndPopFirst(activeVoices_, [voice](const Voice* v) { return v == voice; });
        ASSERT(polyphonyGroups_.contains(group));
        polyphonyGroups_[group].removeVoice(voice);
    } else if (state == Voice::State::playing) {
        Voice* voice = getVoiceById(id);
        const Region* region = voice->getRegion();
        const uint32_t group = region->group;
        activeVoices_.push_back(voice);
        RegionSet::registerVoiceInHierarchy(region, voice);
        ASSERT(polyphonyGroups_.contains(group));
        polyphonyGroups_[group].registerVoice(voice);
    }
}

const Voice* VoiceManager::getVoiceById(NumericId<Voice> id) const noexcept
{
    const size_t size = list_.size();

    if (size == 0 || !id.valid())
        return nullptr;

    // search a sequence of ordered identifiers with potential gaps
    size_t index = static_cast<size_t>(id.number());
    index = std::min(index, size - 1);

    while (index > 0 && list_[index].getId().number() > id.number())
        --index;

    return (list_[index].getId() == id) ? &list_[index] : nullptr;
}

Voice* VoiceManager::getVoiceById(NumericId<Voice> id) noexcept
{
    return const_cast<Voice*>(
        const_cast<const VoiceManager*>(this)->getVoiceById(id));
}

VoiceManager::VoiceManager()
{
    // The group of the regions without a group= opcode
    polyphonyGroups_.emplace(0, PolyphonyGroup{});
}

bool VoiceManager::playingAttackVoice(const Region* releaseRegion) noexcept
{
    const auto compatibleVoice = [releaseRegion](const Voice& v) -> bool {
        const TriggerEvent& event = v.getTriggerEvent();
        return (
            !v.isFree()
            && event.type == TriggerEventType::NoteOn
            && releaseRegion->keyRange.containsWithEnd(event.number)
            && releaseRegion->velocityRange.containsWithEnd(event.value)
        );
    };

    for (int k = nextActiveSlot(-1); k >= 0; k = nextActiveSlot(k)) {
        if (compatibleVoice(list_[static_cast<size_t>(k)]))
            return true;
    }

    return false;
}

unsigned VoiceManager::countReleaseVoices(const Region* releaseRegion, int noteNumber) noexcept
{
    bool found = false;
    bool multipleNoteOns = false;
    uint64_t noteOnId = 0;
    unsigned count = 0;
    for (int k = nextActiveSlot(-1); k >= 0; k = nextActiveSlot(k)) {
        const Voice& voice = list_[static_cast<size_t>(k)];
        const TriggerEvent& event = voice.getTriggerEvent();
        if (voice.isFree() || event.type != TriggerEventType::NoteOn
            || event.number != noteNumber
            || !releaseRegion->keyRange.containsWithEnd(event.number)
            || !releaseRegion->velocityRange.containsWithEnd(event.value)) {
            continue;
        }

        if (!found) {
            found = true;
            noteOnId = event.noteOnId;
        } else if (event.noteOnId != noteOnId) {
            multipleNoteOns = true;
        }

        if (!voice.offedOrFree())
            ++count;
    }

    if (!found)
        return playingAttackVoice(releaseRegion) ? 1 : 0;

    if (multipleNoteOns || count == 0)
        return 1;

    return count;
}

void VoiceManager::ensureNumPolyphonyGroups(int groupIdx) noexcept
{
    if (!polyphonyGroups_.contains(groupIdx))
        polyphonyGroups_.emplace(groupIdx, PolyphonyGroup{});
}

void VoiceManager::setGroupPolyphony(int groupIdx, unsigned polyphony) noexcept
{
    ensureNumPolyphonyGroups(groupIdx);
    polyphonyGroups_[groupIdx].setPolyphonyLimit(polyphony);
}


const PolyphonyGroup* VoiceManager::getPolyphonyGroupView(int idx) const noexcept
{
    const auto it = polyphonyGroups_.find(idx);
    return it != polyphonyGroups_.end() ? &it->second : nullptr;
}

int VoiceManager::nextActiveSlot(int slot) const noexcept
{
    const int size = static_cast<int>(list_.size());
    for (int i = slot + 1; i < size; i = (i / 64 + 1) * 64) {
        const uint64_t bits = activeSlots_[static_cast<size_t>(i / 64)] >> (i % 64);
        if (bits != 0) {
            const int next = i + absl::countr_zero(bits);
            return next < size ? next : -1;
        }
    }

    return -1;
}

std::vector<const Voice*> VoiceManager::getActiveVoices() const noexcept
{
    std::vector<const Voice*> returned;
    std::copy(activeVoices_.begin(), activeVoices_.end(), std::back_inserter(returned));
    return returned;
}


void VoiceManager::clear()
{
    for (auto& pg : polyphonyGroups_)
        pg.second.removeAllVoices();
    list_.clear();
    activeVoices_.clear();
    activeSlots_.fill(0);
}

void VoiceManager::setStealingAlgorithm(StealingAlgorithm algorithm)
{
    stealingAlgorithm_ = algorithm;
    switch(algorithm){
    case StealingAlgorithm::First:
        for (auto& voice : list_)
            voice.disablePowerFollower();

        stealer_ = absl::make_unique<FirstStealer>();
        break;
    case StealingAlgorithm::Oldest:
        for (auto& voice : list_)
            voice.disablePowerFollower();

        stealer_ = absl::make_unique<OldestStealer>();
        break;
    case StealingAlgorithm::EnvelopeAndAge:
        for (auto& voice : list_)
            voice.enablePowerFollower();

        stealer_ = absl::make_unique<EnvelopeAndAgeStealer>();
        break;
    }
}

bool VoiceManager::checkPolyphony(const Region* region, int delay, const TriggerEvent& triggerEvent) noexcept
{
    checkNotePolyphony(region, delay, triggerEvent);
    checkRegionPolyphony(region, delay);
    checkGroupPolyphony(region, delay);
    checkSetPolyphony(region, delay);
    return checkEnginePolyphony(delay, triggerEvent);
}

Voice* VoiceManager::findFreeVoice() noexcept
{
    int numBusy = 0;
    for (const uint64_t bits : activeSlots_)
        numBusy += absl::popcount(bits);

    // After the polyphony was lowered there are more voices than it needs:
    // they only play if the held notes take all the others
    const bool allInUse = numBusy >= getNumSlots(numRequiredVoices_);
    Voice* freeVoice = nullptr;
    Voice* offedVoice = nullptr;
    for (auto& v: list_) {
        if (v.isFree()) {
            if (!allInUse)
                return &v;

            if (freeVoice == nullptr)
                freeVoice = &v;
        } else if (v.offedOrFree()) {
            if (offedVoice == nullptr || v.getAge() > offedVoice->getAge())
                offedVoice = &v;
        }
    }

    // Take the oldest choked voice before going past the number of voices
    // that this polyphony needs
    if (offedVoice != nullptr)
        return offedVoice;

    if (freeVoice != nullptr)
        return freeVoice;

    log(LogMessage::Warning, "Engine hard polyphony reached");
    return {};
}

int VoiceManager::getNumSlots(int numVoices) noexcept
{
    return std::min(int(config::maxVoices), numVoices +
            std::max(int(numVoices * config::overflowVoiceMultiplier), config::minOverflowVoices));
}

void VoiceManager::requireNumVoices(int numVoices, Resources& resources)
{
    clear();
    list_.reserve(config::maxVoices);
    temp_.reserve(config::maxVoices);
    activeVoices_.reserve(config::maxVoices);

    std::vector<Voice> voices = makeVoices(0, getNumSlots(numVoices), resources);
    changeNumVoices(numVoices, absl::MakeSpan(voices));
}

std::vector<Voice> VoiceManager::makeVoices(int first, int last, Resources& resources)
{
    std::vector<Voice> voices;
    voices.reserve(static_cast<size_t>(std::max(0, last - first)));
    for (int i = first; i < last; ++i) {
        voices.emplace_back(i, resources);
        Voice& voice = voices.back();
        voice.setStateListener(this);
        if (stealingAlgorithm_ == StealingAlgorithm::EnvelopeAndAge)
            voice.enablePowerFollower();
    }

    return voices;
}

void VoiceManager::changeNumVoices(int numVoices, absl::Span<Voice> added) noexcept
{
    numRequiredVoices_ = numVoices;
    ASSERT(list_.size() + added.size() <= list_.capacity());
    for (Voice& voice : added) {
        ASSERT(voice.getId().number() == static_cast<int>(list_.size()));
        list_.push_back(std::move(voice));
    }
}

void VoiceManager::stealVoice(Voice* candidate, int delay, bool fast) noexcept
{
    if (candidate == nullptr)
        return;

    send(delay, LogMessage::VoiceStolen, candidate->getId().number());
    SisterVoiceRing::offAllSisters(candidate, delay, fast);
}

void VoiceManager::checkRegionPolyphony(const Region* region, int delay) noexcept
{
    Voice* candidate = stealer_->checkRegionPolyphony(region, absl::MakeSpan(activeVoices_));
    stealVoice(candidate, delay);
}

void VoiceManager::checkNotePolyphony(const Region* region, int delay, const TriggerEvent& triggerEvent) noexcept
{
    if (!region->notePolyphony)
        return;

    unsigned notePolyphonyCounter { 0 };
    temp_.clear();

    for (Voice* voice : activeVoices_) {
        const TriggerEvent& voiceTriggerEvent = voice->getTriggerEvent();
        if (!voice->offedOrFree()
            && voice->getRegion()->group == region->group
            && voiceTriggerEvent.number == triggerEvent.number) {
            notePolyphonyCounter += 1;
            if (region->selfMask == SelfMask::dontMask || voiceTriggerEvent.value <= triggerEvent.value)
                temp_.push_back(voice);
        }
    }

    if (region->selfMask == SelfMask::mask) {
        absl::c_sort(temp_, [](const Voice* lhs, const Voice* rhs) {
            const auto lhsTrigger = lhs->getTriggerEvent();
            const auto rhsTrigger = rhs->getTriggerEvent();
            return lhsTrigger.value < rhsTrigger.value;
        });
    } else if (region->selfMask == SelfMask::dontMask) {
        absl::c_sort(temp_, [](const Voice* lhs, const Voice* rhs) {
            return lhs->getAge() > rhs->getAge();
        });
    } else {
        ASSERTFALSE;
    }

    auto it = temp_.begin();
    unsigned targetPolyphony { *region->notePolyphony - 1 };
    while (notePolyphonyCounter > targetPolyphony && it < temp_.end()) {
        Voice* voice = *it;
        if (!voice->offedOrFree())
            stealVoice(voice, delay);

        notePolyphonyCounter--;
        it++;
    }
}

bool VoiceManager::withinValidTimerRange(const Region* region, unsigned timestampSamples, float sampleRate) const noexcept
{
    auto found = polyphonyGroups_.find(static_cast<int>(region->group));
    if (found != polyphonyGroups_.end()) {
        // convert timestamp to seconds
        return region->timerRange.contains((timestampSamples - found->second.getMostRecentStartTimestamp()) / sampleRate);
    }
    return true;
}

void VoiceManager::checkGroupPolyphony(const Region* region, int delay) noexcept
{
    auto& group = polyphonyGroups_[region->group];
    Voice* candidate = stealer_->checkPolyphony(
        absl::MakeSpan(group.getActiveVoices()), group.getPolyphonyLimit());
    stealVoice(candidate, delay);
}

void VoiceManager::checkSetPolyphony(const Region* region, int delay) noexcept
{
    auto parent = region->parent;
    while (parent != nullptr) {
        Voice* candidate = stealer_->checkPolyphony(
            absl::MakeSpan(parent->getActiveVoices()), parent->getPolyphonyLimit());
        stealVoice(candidate, delay);
        parent = parent->getParent();
    }
}

VoiceManager::EngineCandidate VoiceManager::releaseVoicesYieldCandidate(const TriggerEvent& triggerEvent) noexcept
{
    // At the limit, the oldest voice started by a note-off gives way first,
    // then the oldest released note. A voice started by a note-off never takes
    // a held note: it does not start.
    unsigned numPlaying = 0;
    Voice* oldestReleaseVoice = nullptr;
    Voice* oldestReleased = nullptr;
    for (Voice* voice : activeVoices_) {
        if (voice == nullptr || voice->offedOrFree())
            continue;

        ++numPlaying;
        if (voice->getTriggerEvent().type == TriggerEventType::NoteOff) {
            if (oldestReleaseVoice == nullptr || voice->getAge() > oldestReleaseVoice->getAge())
                oldestReleaseVoice = voice;
        }
        else if (voice->releasing()) {
            if (oldestReleased == nullptr || voice->getAge() > oldestReleased->getAge())
                oldestReleased = voice;
        }
    }

    if (numPlaying < static_cast<unsigned>(numRequiredVoices_))
        return { nullptr, true };

    if (oldestReleaseVoice != nullptr)
        return { oldestReleaseVoice, true };

    if (oldestReleased != nullptr)
        return { oldestReleased, true };

    if (triggerEvent.type == TriggerEventType::NoteOff)
        return { nullptr, false };

    // A held note, by the stealing algorithm
    return { stealer_->checkPolyphony(absl::MakeSpan(activeVoices_), numRequiredVoices_), true };
}

bool VoiceManager::checkEnginePolyphony(int delay, const TriggerEvent& triggerEvent) noexcept
{
    const EngineCandidate candidate = releaseVoicesYield_ ?
        releaseVoicesYieldCandidate(triggerEvent) :
        EngineCandidate { stealer_->checkPolyphony(absl::MakeSpan(activeVoices_), numRequiredVoices_), true };

    stealVoice(candidate.voice, delay, true);
    return candidate.voiceMayStart;
}

} // namespace sfz
