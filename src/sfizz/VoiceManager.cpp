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

void VoiceManager::reset()
{
    for (auto& voice : list_)
        voice.reset();

    polyphonyGroups_.clear();
    polyphonyGroups_.emplace(0, PolyphonyGroup{});
    setStealingAlgorithm(StealingAlgorithm::Oldest);
    releaseVoicesYield_ = Default::releaseVoicesYield;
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

void VoiceManager::ensureNumPolyphonyGroups(int groupIdx) noexcept
{
    if (addition_ != nullptr) {
        if (addition_->known.contains(groupIdx))
            return;

        auto& newGroups = addition_->newGroups;
        const bool known = absl::c_any_of(newGroups,
            [groupIdx](const std::pair<int, PolyphonyGroup>& g) { return g.first == groupIdx; });
        if (!known)
            newGroups.emplace_back(groupIdx, PolyphonyGroup{});
        return;
    }

    if (polyphonyGroups_.contains(groupIdx))
        return;

    polyphonyGroups_.emplace(groupIdx, PolyphonyGroup{});
}

void VoiceManager::setGroupPolyphony(int groupIdx, unsigned polyphony) noexcept
{
    ensureNumPolyphonyGroups(groupIdx);
    if (addition_ != nullptr) {
        addition_->limits.emplace_back(groupIdx, polyphony);
        return;
    }

    polyphonyGroups_[groupIdx].setPolyphonyLimit(polyphony);
}

void VoiceManager::beginAddition(Addition& addition, const Addition* base)
{
    ASSERT(addition_ == nullptr);
    addition.known.clear();
    if (base) {
        addition.known = base->known;
        for (const auto& group : base->newGroups)
            addition.known.insert(group.first);
    } else {
        for (const auto& group : polyphonyGroups_)
            addition.known.insert(group.first);
    }
    addition.newGroups.clear();
    addition.limits.clear();
    addition.groups.clear();
    addition_ = &addition;
}

void VoiceManager::endAddition()
{
    ASSERT(addition_ != nullptr);
    Addition& addition = *addition_;
    addition_ = nullptr;
    if (!addition.newGroups.empty())
        addition.groups.reserve(addition.known.size() + addition.newGroups.size());
}

void VoiceManager::commitAddition(Addition& addition) noexcept
{
    if (!addition.newGroups.empty()) {
        // No allocation: the map was reserved, and the groups are moved
        for (auto& group : polyphonyGroups_)
            addition.groups.emplace(group.first, std::move(group.second));
        for (auto& group : addition.newGroups)
            addition.groups.emplace(group.first, std::move(group.second));
        polyphonyGroups_.swap(addition.groups);
    }

    for (const auto& limit : addition.limits) {
        auto it = polyphonyGroups_.find(limit.first);
        if (it != polyphonyGroups_.end())
            it->second.setPolyphonyLimit(limit.second);
    }
}


const PolyphonyGroup* VoiceManager::getPolyphonyGroupView(int idx) noexcept
{
    if (!polyphonyGroups_.contains(idx))
        return {};

    return &polyphonyGroups_[idx];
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
    Voice* freeVoice = nullptr;
    for (auto& v: list_) {
        if (v.isFree()) {
            freeVoice = &v;
            break;
        }

        if (v.offedOrFree()) {
            if (freeVoice == nullptr || v.getAge() > freeVoice->getAge())
                freeVoice = &v;
        }
    };

    if (freeVoice != nullptr)
        return freeVoice;

    log(LogMessage::Warning, "Engine hard polyphony reached");
    return {};
}

void VoiceManager::requireNumVoices(int numVoices, Resources& resources)
{
    numRequiredVoices_ = numVoices;
    const int numEffectiveVoices = std::min(int(config::maxVoices), numVoices +
            std::max(int(numVoices * config::overflowVoiceMultiplier), config::minOverflowVoices));

    clear();
    list_.reserve(numEffectiveVoices);
    temp_.reserve(numEffectiveVoices);
    activeVoices_.reserve(numEffectiveVoices);

    for (int i = 0; i < numEffectiveVoices; ++i) {
        list_.emplace_back(i, resources);
        Voice& lastVoice = list_.back();
        lastVoice.setStateListener(this);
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
