// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have received a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "VoiceWaterfall.h"
#include "imgui.h"
#include "imgui_internal.h" // ScrollbarEx: a scrollbar with 64-bit positions
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace {
constexpr float kMinPixelsPerSecond = 5.0f;
constexpr float kMaxPixelsPerSecond = 2000.0f;
constexpr float kMinSpanHeight = 2.0f;
constexpr float kReleaseAlpha = 0.45f;
constexpr float kUnrelatedAlpha = 0.3f; // when hovering linked voices
constexpr size_t kMaxListedVoices = 8;
constexpr float kMinLaneWidthForGap = 4.0f;
constexpr float kMinTimeLabelSpacing = 50.0f;

constexpr ImU32 kLaneEven = IM_COL32(24, 26, 32, 255);
constexpr ImU32 kLaneOdd = IM_COL32(30, 32, 40, 255);
constexpr ImU32 kOverflowLaneEven = IM_COL32(36, 28, 28, 255);
constexpr ImU32 kOverflowLaneOdd = IM_COL32(43, 34, 34, 255);
constexpr ImU32 kHoveredLane = IM_COL32(255, 255, 255, 14);
constexpr ImU32 kGridLine = IM_COL32(255, 255, 255, 22);
constexpr ImU32 kPolyphonyLine = IM_COL32(200, 110, 90, 255);
constexpr ImU32 kOutline = IM_COL32(255, 255, 255, 255);
constexpr ImU32 kStolenTail = IM_COL32(225, 145, 55, 255);

ImU32 withAlpha(ImU32 color, float alpha)
{
    ImVec4 result = ImGui::ColorConvertU32ToFloat4(color);
    result.w *= alpha;
    return ImGui::ColorConvertFloat4ToU32(result);
}

//! The louder the note, the lighter the shade; violet for the release voices.
ImU32 spanColor(float velocity, bool releaseVoice, float alpha)
{
    const ImVec4 soft = releaseVoice ? ImVec4(0.46f, 0.22f, 0.48f, 1.0f) : ImVec4(0.20f, 0.34f, 0.50f, 1.0f);
    const ImVec4 loud = releaseVoice ? ImVec4(0.96f, 0.66f, 0.96f, 1.0f) : ImVec4(0.66f, 0.87f, 1.00f, 1.0f);
    ImVec4 color = ImLerp(soft, loud, std::clamp(velocity, 0.0f, 1.0f));
    color.w = alpha;
    return ImGui::ColorConvertFloat4ToU32(color);
}

void formatTime(char* out, size_t size, double seconds, int decimals)
{
    const int minutes = static_cast<int>(seconds / 60.0);
    const int width = decimals > 0 ? 3 + decimals : 2;
    std::snprintf(out, size, "%d:%0*.*f", minutes, width, decimals, seconds - 60.0 * minutes);
}
} // namespace

void VoiceWaterfall::receiveTrampoline(void* data, int delay, const char* path, const char* sig, const sfizz_arg_t* args)
{
    auto* self = static_cast<VoiceWaterfall*>(data);
    Event event {};
    event.time = self->clock_.load(std::memory_order_relaxed) + delay;
    if (std::strcmp(path, SFIZZ_PATH_TRACE_VOICE_STARTED) == 0 && std::strcmp(sig, "iiifi") == 0) {
        event.type = EventType::Started;
        event.region = args[1].i;
        event.note = args[2].i;
        event.velocity = args[3].f;
        event.trigger = static_cast<Trigger>(args[4].i);
    } else if (std::strcmp(path, SFIZZ_PATH_TRACE_VOICE_ENDED) == 0 && std::strcmp(sig, "i") == 0)
        event.type = EventType::Ended;
    else if (std::strcmp(path, SFIZZ_PATH_TRACE_VOICE_RELEASED) == 0 && std::strcmp(sig, "i") == 0)
        event.type = EventType::Released;
    else if (std::strcmp(path, SFIZZ_PATH_TRACE_VOICE_RELEASE_CANCELLED) == 0 && std::strcmp(sig, "i") == 0)
        event.type = EventType::ReleaseCancelled;
    else if (std::strcmp(path, SFIZZ_PATH_TRACE_VOICE_STOLEN) == 0 && std::strcmp(sig, "i") == 0)
        event.type = EventType::Stolen;
    else if (std::strcmp(path, SFIZZ_PATH_TRACE_VOICE_PARAMS) == 0 && std::strcmp(sig, "ifff") == 0) {
        event.type = EventType::Params;
        event.gain = args[1].f;
        event.pitchRatio = args[2].f;
        event.baseFrequency = args[3].f;
    } else
        return;

    event.voice = args[0].i;
    self->pushEvent(event);
}

void VoiceWaterfall::pushVoicesReset(bool newInstrument) noexcept
{
    Event event {};
    event.time = clock_.load(std::memory_order_relaxed);
    event.type = newInstrument ? EventType::InstrumentReset : EventType::VoicesReset;
    pushEvent(event);
}

void VoiceWaterfall::pushEvent(const Event& event) noexcept
{
    if (!queue_.push(event))
        dropped_.fetch_add(1, std::memory_order_relaxed);
}

void VoiceWaterfall::startRecording()
{
    // An event may still have been on its way when the recording stopped.
    const int64_t clock = clock_.load(std::memory_order_relaxed);
    drainEvents();
    endAllSpans(clock, true);
    forgetAttacks(); // notes may have been played since
    if (numSpans_ > 0)
        restarts_.push_back(clock);

    recording_.store(true, std::memory_order_relaxed);
}

void VoiceWaterfall::stopRecording()
{
    recording_.store(false, std::memory_order_relaxed);
    drainEvents();
    endAllSpans(clock_.load(std::memory_order_relaxed), true);
}

void VoiceWaterfall::drainEvents()
{
    Event events[128];
    size_t count = queue_.pop(events, 128);
    while (count > 0) {
        for (size_t i = 0; i < count; ++i)
            handleEvent(events[i]);

        count = queue_.pop(events, 128);
    }
}

void VoiceWaterfall::update(double deltaTime, double sampleRate)
{
    if (sampleRate > 0.0)
        sampleRate_ = sampleRate;

    drainEvents();
    if (!recording())
        return;

    // Run at the pace of the UI and drift towards the audio clock, never
    // backwards, so that the scrolling is smooth. Jump after a stall.
    const double clock = static_cast<double>(clock_.load(std::memory_order_relaxed));
    const double error = clock - now_;
    if (std::abs(error) > sampleRate_)
        now_ = clock;
    else
        now_ += std::max(0.0, deltaTime * sampleRate_ + 0.1 * error);

    if (follow_)
        viewEnd_ = now_;
}

void VoiceWaterfall::handleEvent(const Event& event)
{
    if (event.type == EventType::VoicesReset || event.type == EventType::InstrumentReset) {
        endAllSpans(event.time, false);
        if (event.type == EventType::InstrumentReset) {
            ++instrument_;
            forgetAttacks();
        }

        return;
    }

    if (event.voice < 0 || event.voice >= static_cast<int32_t>(maxLanes))
        return;

    Lane& lane = lanes_[static_cast<size_t>(event.voice)];
    const bool alive = !lane.empty() && lane.back().end == never;
    switch (event.type) {
    case EventType::Started: {
        // Delays may put events of the same block out of order: keep the spans
        // of the lane sorted.
        int64_t start = event.time;
        if (!lane.empty()) {
            Span& last = lane.back();
            if (alive) // its end was dropped
                last.end = std::max(last.start, start);

            start = std::max(start, last.end);
        }
        Span span {};
        span.start = start;
        span.end = never;
        span.released = never;
        span.stolen = never;
        span.region = event.region;
        span.note = event.note;
        span.velocity = event.velocity;
        span.instrument = instrument_;
        span.trigger = event.trigger;
        span.group = findGroup(event);
        lane.push_back(span);
        if (++numSpans_ > maxSpans)
            evictOldest();

        break;
    }
    case EventType::Ended:
        if (alive)
            lane.back().end = std::max(lane.back().start, event.time);

        break;
    case EventType::Released:
        if (alive)
            lane.back().released = std::max(lane.back().start, event.time);

        break;
    case EventType::ReleaseCancelled:
        if (alive)
            lane.back().released = never; // only the last release is shown

        break;
    case EventType::Stolen:
        if (alive && lane.back().stolen == never)
            lane.back().stolen = std::max(lane.back().start, event.time);

        break;
    case EventType::Params:
        if (alive) {
            Span& span = lane.back();
            span.hasParams = true;
            span.gain = event.gain;
            span.pitchRatio = event.pitchRatio;
            span.baseFrequency = event.baseFrequency;
        }
        break;
    default:
        break;
    }
}

// The engine does not know which voices a release voice comes from: take the
// latest note-on of the same key. The notes repeated under the sustain pedal
// hence have all their releases linked to the last one.
uint32_t VoiceWaterfall::findGroup(const Event& event)
{
    if (event.trigger == Trigger::CC || event.note < 0 || event.note >= static_cast<int32_t>(attacks_.size()))
        return 0;

    Attack& attack = attacks_[static_cast<size_t>(event.note)];
    // The voices started by the same note-on have the same time.
    if (event.trigger == Trigger::NoteOn && (attack.group == 0 || attack.time != event.time))
        attack = { event.time, ++lastGroup_ };

    return attack.group;
}

void VoiceWaterfall::endAllSpans(int64_t time, bool cut)
{
    for (Lane& lane : lanes_) {
        if (!lane.empty() && lane.back().end == never) {
            lane.back().end = std::max(lane.back().start, time);
            lane.back().cut = cut;
        }
    }
}

void VoiceWaterfall::evictOldest()
{
    // The first span of a lane is also the first one to end; living voices
    // never compare lower than a finished one.
    const auto oldest = std::min_element(lanes_.begin(), lanes_.end(), [](const Lane& lhs, const Lane& rhs) {
        return (lhs.empty() ? never : lhs.front().end) < (rhs.empty() ? never : rhs.front().end);
    });
    if (oldest->empty() || oldest->front().end == never)
        return;

    historyStart_ = std::max(historyStart_, oldest->front().end);
    oldest->pop_front();
    --numSpans_;
}

// Forget the finished voices, the living ones still are in the engine.
void VoiceWaterfall::clear()
{
    numSpans_ = 0;
    for (Lane& lane : lanes_) {
        if (!lane.empty() && lane.back().end == never)
            lane.erase(lane.begin(), lane.end() - 1);
        else
            lane.clear();

        numSpans_ += lane.size();
    }
    restarts_.clear();
    historyStart_ = static_cast<int64_t>(now_);
    dropped_.store(0, std::memory_order_relaxed);
    follow_ = true;
    viewEnd_ = now_;
}

size_t VoiceWaterfall::numLanesToDraw(size_t numVoices) const
{
    size_t used = maxLanes;
    while (used > 0 && lanes_[used - 1].empty())
        --used;

    if (used <= numVoices)
        return numVoices;

    // Add lanes by groups, so that the width does not change all the time.
    constexpr size_t group = 8;
    const size_t extra = (used - numVoices + group - 1) / group * group;
    return std::min(numVoices + extra, maxLanes);
}

VoiceWaterfall::Lane::const_iterator VoiceWaterfall::firstSpanFrom(const Lane& lane, double time)
{
    return std::partition_point(lane.begin(), lane.end(), [time](const Span& span) {
        return span.end != never && static_cast<double>(span.end) < time;
    });
}

void VoiceWaterfall::drawContents(int numVoices, const std::vector<std::string>& regionSamples)
{
    if (ImGui::Button("Clear"))
        clear();

    ImGui::SameLine();
    ImGui::Checkbox("Auto-scroll", &follow_);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Scroll up to look at the past, back to the bottom to resume");

    ImGui::SameLine();
    ImGui::SetNextItemWidth(140.0f);
    ImGui::SliderFloat("Zoom", &pixelsPerSecond_, kMinPixelsPerSecond, kMaxPixelsPerSecond, "%.0f px/s",
        ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Also Ctrl + mouse wheel over the lanes");

    ImGui::SameLine();
    ImGui::TextDisabled("(%zu voices recorded)", numSpans_);
    const uint32_t dropped = dropped_.load(std::memory_order_relaxed);
    if (dropped > 0) {
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.9f, 0.75f, 0.2f, 1.0f), "%u event(s) lost", dropped);
    }

    drawLanes(static_cast<size_t>(std::clamp(numVoices, 1, static_cast<int>(maxLanes))), regionSamples);
}

void VoiceWaterfall::drawLanes(size_t numVoices, const std::vector<std::string>& regionSamples)
{
    const ImGuiStyle& style = ImGui::GetStyle();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float gutterWidth = ImGui::CalcTextSize("000:00.00").x + 6.0f;
    const float headerHeight = ImGui::GetTextLineHeight() + 4.0f;
    const float width = std::max(avail.x - gutterWidth - style.ScrollbarSize - 2.0f, 32.0f);
    const float height = std::max(avail.y - headerHeight, 32.0f);
    const float left = origin.x + gutterWidth;
    const float right = left + width;
    const float top = origin.y + headerHeight;
    const float bottom = top + height;

    // --- input: wheel and scrollbar -----------------------------------------
    ImGui::SetCursorScreenPos(ImVec2(left, top));
    ImGui::InvisibleButton("##lanes", ImVec2(width, height));
    ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
    const bool hovered = ImGui::IsItemHovered();
    const ImGuiIO& io = ImGui::GetIO();

    double framesPerPixel = sampleRate_ / pixelsPerSecond_;
    double viewFrames = height * framesPerPixel;
    const auto scrollTo = [&](double end) {
        // Stop at the start of the history, unless the view already is before.
        const double lowest = std::min(viewEnd_, static_cast<double>(historyStart_) + viewFrames);
        const double target = std::clamp(end, lowest, now_);
        if (target != viewEnd_)
            follow_ = target >= now_;

        viewEnd_ = target;
    };

    if (hovered && io.MouseWheel != 0.0f) {
        if (io.KeyCtrl) {
            const double pixelsToBottom = bottom - io.MousePos.y;
            const double timeAtMouse = viewEnd_ - pixelsToBottom * framesPerPixel;
            pixelsPerSecond_ = std::clamp(pixelsPerSecond_ * std::pow(1.2f, io.MouseWheel), kMinPixelsPerSecond, kMaxPixelsPerSecond);
            framesPerPixel = sampleRate_ / pixelsPerSecond_;
            viewFrames = height * framesPerPixel;
            if (!follow_)
                viewEnd_ = std::min(timeAtMouse + pixelsToBottom * framesPerPixel, now_);
        } else
            scrollTo(viewEnd_ - io.MouseWheel * 60.0 * framesPerPixel);
    }

    const double historyFrames = now_ - static_cast<double>(historyStart_);
    ImS64 scroll = static_cast<ImS64>(std::max(viewEnd_ - viewFrames - static_cast<double>(historyStart_), 0.0));
    const ImS64 previousScroll = scroll;
    const ImRect scrollbar(ImVec2(right + 2.0f, top), ImVec2(right + 2.0f + style.ScrollbarSize, bottom));
    ImGui::ScrollbarEx(scrollbar, ImGui::GetID("##scrollbar"), ImGuiAxis_Y, &scroll,
        static_cast<ImS64>(viewFrames), static_cast<ImS64>(std::max(historyFrames, viewFrames)));
    if (scroll != previousScroll)
        scrollTo(static_cast<double>(historyStart_) + static_cast<double>(scroll) + viewFrames);

    const double viewStart = viewEnd_ - viewFrames;
    const auto yAt = [&](double time) {
        return static_cast<float>(bottom - (viewEnd_ - time) / framesPerPixel);
    };

    // --- lanes ----------------------------------------------------------------
    const size_t numLanes = numLanesToDraw(numVoices);
    const float laneWidth = width / static_cast<float>(numLanes);
    const float gap = laneWidth >= kMinLaneWidthForGap ? 1.0f : 0.0f;
    const auto xAt = [&](size_t lane) { return std::floor(left + static_cast<float>(lane) * laneWidth); };
    const size_t hoveredLane = hovered
        ? std::min(static_cast<size_t>(std::max((io.MousePos.x - left) / laneWidth, 0.0f)), numLanes - 1)
        : numLanes;
    const ImU32 labelColor = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    ImDrawList* drawList = ImGui::GetWindowDrawList();

    for (size_t i = 0; i < numLanes; ++i) {
        const bool odd = i % 2 != 0;
        const ImU32 color = i < numVoices ? (odd ? kLaneOdd : kLaneEven) : (odd ? kOverflowLaneOdd : kOverflowLaneEven);
        drawList->AddRectFilled(ImVec2(xAt(i), top), ImVec2(xAt(i + 1), bottom), color);
    }

    // Voice numbers, as in the log, spaced by a power of two.
    const float minLabelSpacing = ImGui::CalcTextSize("000").x + 6.0f;
    size_t labelStep = 1;
    while (static_cast<float>(labelStep) * laneWidth < minLabelSpacing)
        labelStep *= 2;

    char text[64];
    for (size_t i = 0; i < numLanes; i += labelStep) {
        std::snprintf(text, sizeof(text), "%zu", i);
        drawList->AddText(ImVec2(xAt(i) + 1.0f, origin.y), labelColor, text);
    }

    // Time since the start, at round intervals.
    constexpr double steps[] = { 0.05, 0.1, 0.2, 0.5, 1.0, 2.0, 5.0, 10.0, 20.0 };
    double step = steps[0];
    for (double candidate : steps) {
        step = candidate;
        if (step * pixelsPerSecond_ >= kMinTimeLabelSpacing)
            break;
    }
    const int decimals = step < 0.1 ? 2 : (step < 1.0 ? 1 : 0);
    const double firstTick = std::max(0.0, std::ceil(viewStart / sampleRate_ / step));
    for (double tick = firstTick; tick * step * sampleRate_ <= viewEnd_; tick += 1.0) {
        const float y = std::floor(yAt(tick * step * sampleRate_));
        drawList->AddLine(ImVec2(left, y), ImVec2(right, y), kGridLine);
        formatTime(text, sizeof(text), tick * step, decimals);
        const ImVec2 size = ImGui::CalcTextSize(text);
        if (y - size.y * 0.5f >= origin.y && y + size.y * 0.5f <= bottom)
            drawList->AddText(ImVec2(left - size.x - 4.0f, y - size.y * 0.5f), labelColor, text);
    }

    drawList->PushClipRect(ImVec2(left, top), ImVec2(right, bottom), true);
    if (hoveredLane < numLanes)
        drawList->AddRectFilled(ImVec2(xAt(hoveredLane), top), ImVec2(xAt(hoveredLane + 1), bottom), kHoveredLane);

    const auto spanRect = [&](size_t lane, const Span& span) {
        const float y0 = std::max(yAt(static_cast<double>(span.start)), top - kMinSpanHeight);
        const float y1 = span.end == never ? bottom : std::min(yAt(static_cast<double>(span.end)), bottom);
        return ImRect(xAt(lane), y0, xAt(lane + 1) - gap, std::max(y1, y0 + kMinSpanHeight));
    };
    // Short spans are drawn longer than they are: start a bit before.
    const double firstTime = viewStart - kMinSpanHeight * framesPerPixel;

    // Find the hovered voice first, as it changes how the others are drawn.
    const Span* hoveredSpan = nullptr;
    if (hoveredLane < numLanes) {
        const Lane& lane = lanes_[hoveredLane];
        for (auto it = firstSpanFrom(lane, firstTime); it != lane.end() && static_cast<double>(it->start) <= viewEnd_; ++it) {
            const ImRect rect = spanRect(hoveredLane, *it);
            if (io.MousePos.y >= rect.Min.y && io.MousePos.y < rect.Max.y)
                hoveredSpan = &*it;
        }
    }

    // Voices of the same note, even out of the view.
    std::vector<size_t> attackVoices;
    std::vector<size_t> releaseVoices;
    if (hoveredSpan != nullptr && hoveredSpan->group != 0) {
        for (size_t i = 0; i < maxLanes; ++i) {
            for (const Span& span : lanes_[i]) {
                if (span.group == hoveredSpan->group && &span != hoveredSpan)
                    (span.trigger == Trigger::NoteOff ? releaseVoices : attackVoices).push_back(i);
            }
        }
    }
    const bool hasLinks = !attackVoices.empty() || !releaseVoices.empty();

    for (size_t i = 0; i < numLanes; ++i) {
        const Lane& lane = lanes_[i];
        for (auto it = firstSpanFrom(lane, firstTime); it != lane.end() && static_cast<double>(it->start) <= viewEnd_; ++it) {
            const ImRect rect = spanRect(i, *it);
            const float y0 = rect.Min.y;
            const float y1 = rect.Max.y;
            const bool linked = hasLinks && it->group == hoveredSpan->group;
            const float alpha = hasLinks && !linked ? kUnrelatedAlpha : 1.0f;
            const bool releaseVoice = it->trigger == Trigger::NoteOff;

            // Dimmed from the release on.
            const float yReleased = it->released == never ? y1 : std::clamp(yAt(static_cast<double>(it->released)), y0, y1);
            if (yReleased > y0)
                drawList->AddRectFilled(rect.Min, ImVec2(rect.Max.x, yReleased), spanColor(it->velocity, releaseVoice, alpha));
            if (yReleased < y1)
                drawList->AddRectFilled(ImVec2(rect.Min.x, yReleased), rect.Max, spanColor(it->velocity, releaseVoice, alpha * kReleaseAlpha));

            if (it->stolen != never) {
                // The voice fades out from there.
                const float yStolen = std::clamp(yAt(static_cast<double>(it->stolen)), y0, y1 - kMinSpanHeight);
                drawList->AddRectFilled(ImVec2(rect.Min.x, yStolen), rect.Max, withAlpha(kStolenTail, alpha));
            }
            // Separate the successive spans of a busy lane.
            if (y1 - y0 > 2.0f * kMinSpanHeight)
                drawList->AddRectFilled(rect.Min, ImVec2(rect.Max.x, y0 + 1.0f), withAlpha(kOutline, alpha));

            if (linked)
                drawList->AddRect(rect.Min, rect.Max, kOutline);
        }
    }

    for (int64_t restart : restarts_) {
        const float y = std::floor(yAt(static_cast<double>(restart)));
        if (y < top || y > bottom + headerHeight)
            continue;

        drawList->AddLine(ImVec2(left, y), ImVec2(right, y), labelColor);
        constexpr const char* label = "not recorded while hidden";
        const ImVec2 size = ImGui::CalcTextSize(label);
        drawList->AddRectFilled(ImVec2(left, y - size.y - 2.0f), ImVec2(left + size.x + 8.0f, y), ImGui::GetColorU32(ImGuiCol_PopupBg));
        drawList->AddText(ImVec2(left + 4.0f, y - size.y - 1.0f), ImGui::GetColorU32(ImGuiCol_Text), label);
    }

    if (numLanes > numVoices) {
        const float x = xAt(numVoices);
        drawList->AddLine(ImVec2(x, top), ImVec2(x, bottom), kPolyphonyLine);
    }
    if (hoveredSpan != nullptr) {
        ImRect rect = spanRect(hoveredLane, *hoveredSpan);
        rect.Expand(1.0f);
        drawList->AddRect(rect.Min, rect.Max, kOutline, 0.0f, 2.0f);
    }

    drawList->PopClipRect();

    if (hoveredSpan != nullptr)
        drawTooltip(hoveredLane, *hoveredSpan, attackVoices, releaseVoices, regionSamples);
    else if (hoveredLane < numLanes && hoveredLane >= numVoices)
        ImGui::SetTooltip("Voice %zu: above the polyphony, for the voices fading out", hoveredLane);
}

void VoiceWaterfall::drawTooltip(size_t voice, const Span& span, const std::vector<size_t>& attackVoices,
    const std::vector<size_t>& releaseVoices, const std::vector<std::string>& regionSamples) const
{
    if (!ImGui::BeginTooltip())
        return;

    const auto seconds = [this](double frames) { return frames / sampleRate_; };

    const bool releaseVoice = span.trigger == Trigger::NoteOff;
    ImGui::Text("%s %zu%s", releaseVoice ? "Release voice" : "Voice", voice, span.trigger == Trigger::CC ? " (CC triggered)" : "");
    ImGui::Separator();
    if (span.note >= 0 && span.note < 128) {
        static const char* const names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        ImGui::Text("Note %d (%s%d), velocity %.0f", span.note, names[span.note % 12], span.note / 12 - 1,
            static_cast<double>(span.velocity * 127.0f));
    }
    const auto region = static_cast<size_t>(span.region);
    if (span.instrument != instrument_)
        ImGui::Text("Region %d of a previous instrument", span.region);
    else if (span.region >= 0 && region < regionSamples.size() && !regionSamples[region].empty())
        ImGui::Text("Region %d: %s", span.region, regionSamples[region].c_str());
    else
        ImGui::Text("Region %d", span.region);

    if (span.hasParams)
        ImGui::Text("Gain %.1f dB, pitch ratio %.4f, base %.1f Hz", static_cast<double>(span.gain),
            static_cast<double>(span.pitchRatio), static_cast<double>(span.baseFrequency));

    char start[32];
    formatTime(start, sizeof(start), seconds(static_cast<double>(span.start)), 3);
    if (span.end == never)
        ImGui::Text("Started at %s, playing for %.2f s", start, seconds(std::max(now_ - static_cast<double>(span.start), 0.0)));
    else
        ImGui::Text("Started at %s, lasted %s%.3f s", start, span.cut ? "more than " : "", seconds(static_cast<double>(span.end - span.start)));

    if (span.released != never)
        ImGui::Text("Released after %.3f s", seconds(static_cast<double>(span.released - span.start)));

    if (span.stolen != never)
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kStolenTail), "Stolen after %.3f s",
            seconds(static_cast<double>(span.stolen - span.start)));

    const auto listVoices = [](const char* label, const std::vector<size_t>& voices) {
        if (voices.empty())
            return;

        std::string text = label;
        for (size_t i = 0; i < std::min(voices.size(), kMaxListedVoices); ++i)
            text += (i == 0 ? " " : ", ") + std::to_string(voices[i]);

        if (voices.size() > kMaxListedVoices)
            text += " and " + std::to_string(voices.size() - kMaxListedVoices) + " more";

        ImGui::TextUnformatted(text.c_str());
    };
    if (!attackVoices.empty() || !releaseVoices.empty())
        ImGui::Separator();

    listVoices(releaseVoice ? "Release of voice" : "Started with voice", attackVoices);
    listVoices(releaseVoice ? "Other release voices:" : "Release voices:", releaseVoices);

    ImGui::EndTooltip();
}
