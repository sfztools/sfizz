// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once

#include "Config.h"
#include "LoggerMixin.h"
#include "PolyphonyGroup.h"
#include "Region.h"
#include "Resources.h"
#include "Voice.h"
#include "VoiceStealing.h"
#include <absl/types/span.h>
#include <array>
#include <cstdint>
#include <map>
#include <vector>

namespace sfz {

struct VoiceManager final : public Voice::StateListener, public LoggerMixin
{
    VoiceManager();

    /**
     * @brief The voice callback which is called during a change of state.
     */
    void onVoiceStateChanging(NumericId<Voice> id, Voice::State state) final;

    /**
     * @brief Find the voice which is associated with the given identifier.
     *
     * @param id
     * @return const Voice*
     */
    const Voice* getVoiceById(NumericId<Voice> id) const noexcept;

    /**
     * @brief Find the voice which is associated with the given identifier.
     *
     * @param id
     * @return Voice*
     */
    Voice* getVoiceById(NumericId<Voice> id) noexcept;


    /**
     * @brief Check if a compatible attack voice is playing for the release region.
     *
     * @param releaseRegion
     * @return true
     * @return false
     */
    bool playingAttackVoice(const Region* releaseRegion) noexcept;

    /**
     * @brief Ensures that the polyphony groups are at least this size.
     * Call this each time a new `group=N` is given in an sfz file.
     *
     * @param groupIdx
     */
    void ensureNumPolyphonyGroups(int groupIdx) noexcept;

    /**
     * @brief Set the polyphony for a given group
     * If the number of polyphony groups is too small, it will
     * be increased.
     *
     * @param groupIdx
     * @param polyphony
     */
    void setGroupPolyphony(int groupIdx, unsigned polyphony) noexcept;

    // A map with nodes, so that the audio thread can add groups made by the
    // control thread
    using PolyphonyGroups = std::map<int, PolyphonyGroup>;

    /**
     * @brief Add groups to others, with no allocation. A group which is already
     * there keeps its voices, and takes the new polyphony if there is one.
     *
     * @param groups the groups to add to
     * @param added the groups to add. Those that were there already stay in it.
     */
    static void addPolyphonyGroups(PolyphonyGroups& groups, PolyphonyGroups& added) noexcept;
    PolyphonyGroups& getPolyphonyGroups() noexcept { return polyphonyGroups_; }

    /**
     * @brief Move the voices of a region to its group, after it changed.
     *
     * @param region
     * @param previousGroup the group it had when its voices started
     */
    void changeGroup(const Region& region, int64_t previousGroup);

    /**
     * @brief Get a view into a given polyphony group
     *
     * @param idx
     * @return const PolyphonyGroup*
     */
    const PolyphonyGroup* getPolyphonyGroupView(int idx) noexcept;

    /**
     * @brief Get the actives voices as a view
     *
     * @return std::vector<const Voice*>
     */
    std::vector<const Voice*> getActiveVoices() const noexcept;

    /**
     * @brief Clear all voices and polyphony groups.
     * Also resets the stealing algorithm to default.
     */
    void clear();

    /**
     * @brief Set the stealing algorithm
     *
     * @param algorithm
     */
    void setStealingAlgorithm(StealingAlgorithm algorithm);

    /**
     * @brief Get the stealing algorithm
     */
    StealingAlgorithm getStealingAlgorithm() const noexcept { return stealingAlgorithm_; }

    /**
     * @brief Off voices as necessary depending on the trigger event and started region
     *
     * @param region
     * @param delay
     * @param triggerEvent
     */
    bool checkPolyphony(const Region* region, int delay, const TriggerEvent& triggerEvent) noexcept;

    /**
     * @brief Make the voices started by a note-off, then the released notes,
     * give way first at the engine polyphony (hint_release_voices_yield).
     */
    void setReleaseVoicesYield(bool yield) noexcept { releaseVoicesYield_ = yield; }
    bool getReleaseVoicesYield() const noexcept { return releaseVoicesYield_; }

    /**
     * @brief Get the number of active voices
     *
     * @return size_t
     */
    size_t getNumActiveVoices() const { return activeVoices_.size(); }
    /**
     * @brief The number of voices asked for, without the overflow voices
     */
    int getNumRequiredVoices() const noexcept { return numRequiredVoices_; }

    /**
     * @brief The first voice slot after `slot` whose voice is not free, or -1.
     *
     * Going through the slots this way visits the voices that a loop over all
     * the slots skipping the free ones visits, in the same order, without
     * touching the free ones. It reads the slots as they change, so the voices
     * may change state on the way.
     */
    int nextActiveSlot(int slot) const noexcept;

    /**
     * @brief Call `f` on each voice that is not free, in slot order.
     */
    template <class F>
    void forEachActiveVoice(F&& f)
    {
        for (int k = nextActiveSlot(-1); k >= 0; k = nextActiveSlot(k))
            f(list_[static_cast<size_t>(k)]);
    }

    /**
     * @brief Get the number of polyphony groups
     *
     * @return size_t
     */
    size_t getNumPolyphonyGroups() const noexcept { return polyphonyGroups_.size(); }

    /**
     * @brief Find a voice that is not currently playing, or one that was
     * choked once all the voices and overflow voices are in use
     *
     * @return Voice*
     */
    Voice* findFreeVoice() noexcept;
    /**
     * @brief The number of voices to have for a polyphony of numVoices, with
     * the overflow voices
     */
    static int getNumSlots(int numVoices) noexcept;
    /**
     * @brief Require a number of voices from this manager.
     * In practice, the manager will handle slightly more, in order to
     * allow voices to die off upon reaching higher polyphony count.
     *
     * @param numVoices
     * @param resources
     */
    void requireNumVoices(int numVoices, Resources& resources);

    /**
     * @brief Make voices for the slots from `first` up to `last`, excluded,
     * without adding them: this can run on the control thread while the audio
     * thread plays the voices of this manager.
     */
    std::vector<Voice> makeVoices(int first, int last, Resources& resources);

    /**
     * @brief Change the polyphony while the voices play on. Real-time safe.
     *
     * @param numVoices the new polyphony
     * @param added the voices to add, made by makeVoices() for the slots that
     *              follow the current ones. A lower polyphony adds none, and
     *              keeps the voices it has.
     */
    void changeNumVoices(int numVoices, absl::Span<Voice> added) noexcept;

    /**
     * @brief Is this timestamp within the lo/hitimer range for this region based on current group activity
     *
     * @param region
     * @param timestampSamples in samples
     * @param sampleRate
     * @return bool
     */
    bool withinValidTimerRange(const Region* region, unsigned timestampSamples, float sampleRate) const noexcept;

private:
    int numRequiredVoices_ { config::numVoices };
    bool releaseVoicesYield_ { Default::releaseVoicesYield };
    // Has room for config::maxVoices, so that adding voices on the audio
    // thread does not move the others
    std::vector<Voice> list_;
    std::vector<Voice*> activeVoices_;
    // A bit for each slot of list_ whose voice is not free
    std::array<uint64_t, (config::maxVoices + 63) / 64> activeSlots_ {};
    std::vector<Voice*> temp_;
    // These are the `group=` groups where you can off voices
    PolyphonyGroups polyphonyGroups_;
    std::unique_ptr<VoiceStealer> stealer_ { absl::make_unique<OldestStealer>() };
    StealingAlgorithm stealingAlgorithm_ { StealingAlgorithm::Oldest };

    /**
     * @brief Check the region polyphony, releasing voices if necessary
     *
     * @param region
     * @param delay
     */
    void checkRegionPolyphony(const Region* region, int delay) noexcept;

    /**
     * @brief Check the note polyphony, releasing voices if necessary
     *
     * @param region
     * @param delay
     * @param triggerEvent
     */
    void checkNotePolyphony(const Region* region, int delay, const TriggerEvent& triggerEvent) noexcept;

    /**
     * @brief Check the group polyphony, releasing voices if necessary
     *
     * @param region
     * @param delay
     */
    void checkGroupPolyphony(const Region* region, int delay) noexcept;

    /**
     * @brief Check the region set polyphony at all levels, releasing voices if necessary
     *
     * @param region
     * @param delay
     */
    void checkSetPolyphony(const Region* region, int delay) noexcept;

    /**
     * @brief Check the engine polyphony, fast releasing voices if necessary
     *
     * @param delay
     */
    bool checkEnginePolyphony(int delay, const TriggerEvent& triggerEvent) noexcept;

    /**
     * @brief The voice to steal at the engine polyphony, and whether the new
     * voice may start
     */
    struct EngineCandidate {
        Voice* voice;
        bool voiceMayStart;
    };

    /**
     * @brief The engine candidate when release voices yield: the oldest voice
     * started by a note-off, then the oldest released note, then a held note
     * by the stealing algorithm, which a voice started by a note-off never takes.
     */
    EngineCandidate releaseVoicesYieldCandidate(const TriggerEvent& triggerEvent) noexcept;

    void stealVoice(Voice* candidate, int delay, bool fast = false) noexcept;

public:
    // Vector shortcuts
    typename decltype(list_)::iterator begin() { return list_.begin(); }
    typename decltype(list_)::const_iterator cbegin() const { return list_.cbegin(); }
    typename decltype(list_)::iterator end() { return list_.end(); }
    typename decltype(list_)::const_iterator cend() const { return list_.cend(); }
    typename decltype(list_)::reference operator[] (size_t n) { return list_[n]; }
    typename decltype(list_)::const_reference operator[] (size_t n) const { return list_[n]; }
};

} // namespace sfz
