#include "PolyphonyGroup.h"
#include <absl/algorithm/container.h>

sfz::PolyphonyGroup::PolyphonyGroup()
{
    voices.reserve(config::maxVoices);
}

void sfz::PolyphonyGroup::setPolyphonyLimit(unsigned limit) noexcept
{
    polyphonyLimit = limit;
}

const sfz::Region* sfz::PolyphonyGroup::getOrInitNotePolyphonyRegion(uint64_t noteOnId, const Region* region) noexcept
{
    if (noteOnId_ != noteOnId) {
        noteOnId_ = noteOnId;
        notePolyphonyRegion_ = region;
    }

    return notePolyphonyRegion_;
}

void sfz::PolyphonyGroup::registerVoice(Voice* voice) noexcept
{
    if (absl::c_find(voices, voice) == voices.end())
        voices.push_back(voice);
    mostRecentStartStamp_ = voice->getStartTimestampSamples();
}

void sfz::PolyphonyGroup::removeVoice(const Voice* voice) noexcept
{
    swapAndPopFirst(voices, [voice](const Voice* v) { return v == voice; });
}

void sfz::PolyphonyGroup::removeAllVoices() noexcept
{
    voices.clear();
}

unsigned sfz::PolyphonyGroup::numPlayingVoices() const noexcept
{
    return absl::c_count_if(voices, [](const Voice* v) {
        return !v->offedOrFree();
    });
}
