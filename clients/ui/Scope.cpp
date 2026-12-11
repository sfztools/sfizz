// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have received a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Scope.h"
#include "imgui.h"
#include <algorithm>
#include <cmath>

void Scope::setWindow(double sampleRate, double seconds)
{
    capacityFrames_ = std::max<size_t>(1024, static_cast<size_t>(sampleRate * seconds));
    buffer_.assign(capacityFrames_ * 2, 0.0f);
    head_.store(0);
}

void Scope::push(const float* left, const float* right, uint32_t frames) noexcept
{
    size_t head = head_.load(std::memory_order_relaxed);
    for (uint32_t i = 0; i < frames; ++i) {
        const size_t index = (head + i) % capacityFrames_;
        buffer_[index * 2] = left[i];
        buffer_[index * 2 + 1] = right[i];
    }
    head_.store(head + frames, std::memory_order_release);
}

size_t Scope::readLatest(float* out, size_t maxFrames, float& peak) noexcept
{
    const size_t head = head_.load(std::memory_order_acquire);
    const size_t count = std::min(maxFrames, std::min(head, capacityFrames_));
    const size_t start = head - count;
    peak = 0.0f;
    for (size_t i = 0; i < count; ++i) {
        const size_t index = (start + i) % capacityFrames_;
        const float l = buffer_[index * 2];
        const float r = buffer_[index * 2 + 1];
        out[i * 2] = l;
        out[i * 2 + 1] = r;
        peak = std::max(peak, std::max(std::fabs(l), std::fabs(r)));
    }
    return count;
}

void Scope::drawContents()
{
    bool enabled = enabled_.load();
    if (ImGui::Checkbox("Enabled", &enabled))
        enabled_.store(enabled);
    ImGui::SameLine();
    ImGui::Checkbox("Normalize", &normalize_);
    ImGui::SameLine();
    ImGui::TextDisabled("(wave: last %zu frames)", capacityFrames_);

    const ImVec2 size = ImGui::GetContentRegionAvail();
    const float width = std::max(size.x, 32.0f);
    const float height = std::max(size.y - 24.0f, 32.0f); // leave room for the meters row

    if (enabled) {
        // Waveform: the whole ring window (up to capacityFrames, ~5 s), one
        // min/max vertical line per pixel column, optionally normalized.
        drawBuffer_.resize(capacityFrames_ * 2);
        float peakAll = 0.0f;
        const size_t frames = readLatest(drawBuffer_.data(), capacityFrames_, peakAll);

        if (normalize_ && peakAll > 0.001f) {
            const float target = std::clamp(0.9f / peakAll, 1.0f, 64.0f);
            gain_ += (target - gain_) * 0.25f; // smooth to avoid pumping
        } else {
            gain_ = 1.0f;
        }
        const float gain = normalize_ ? gain_ : 1.0f;

        ImDrawList* drawList = ImGui::GetWindowDrawList();
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        const ImVec2 boxMin = origin;
        const ImVec2 boxMax = ImVec2(origin.x + width, origin.y + height);
        const float midY = origin.y + height * 0.5f;

        drawList->AddRectFilled(boxMin, boxMax, IM_COL32(24, 26, 32, 255));
        drawList->AddLine(ImVec2(origin.x, midY), ImVec2(origin.x + width, midY), IM_COL32(90, 90, 100, 255));

        if (frames > 0) {
            const size_t columns = static_cast<size_t>(width);
            const float samplesPerColumn = static_cast<float>(frames) / static_cast<float>(columns);
            for (size_t col = 0; col < columns; ++col) {
                const size_t begin = static_cast<size_t>(col * samplesPerColumn);
                const size_t end = std::min(frames, static_cast<size_t>((col + 1) * samplesPerColumn) + 1);
                float minL = 1.0f, maxL = -1.0f, minR = 1.0f, maxR = -1.0f;
                for (size_t i = begin; i < end; ++i) {
                    minL = std::min(minL, drawBuffer_[i * 2]);
                    maxL = std::max(maxL, drawBuffer_[i * 2]);
                    minR = std::min(minR, drawBuffer_[i * 2 + 1]);
                    maxR = std::max(maxR, drawBuffer_[i * 2 + 1]);
                }
                const float x = origin.x + static_cast<float>(col);
                const float yL1 = midY - maxL * gain * height * 0.45f;
                const float yL2 = midY - minL * gain * height * 0.45f;
                const float yR1 = midY - maxR * gain * height * 0.45f;
                const float yR2 = midY - minR * gain * height * 0.45f;
                drawList->AddLine(ImVec2(x, yL1), ImVec2(x, yL2), IM_COL32(120, 200, 255, 255));
                drawList->AddLine(ImVec2(x, yR1), ImVec2(x, yR2), IM_COL32(120, 255, 160, 255));
            }
        }

        drawList->AddRect(boxMin, boxMax, IM_COL32(70, 70, 80, 255));
        ImGui::Dummy(ImVec2(width, height));

        // Level meters: peak over a short recent window (~2 samples per pixel
        // column, like before), not over the whole 5 s ring.
        const size_t meterFrames = std::min(frames, static_cast<size_t>(width) * 2);
        float peakL = 0.0f, peakR = 0.0f;
        for (size_t i = frames - meterFrames; i < frames; ++i) {
            peakL = std::max(peakL, std::fabs(drawBuffer_[i * 2]));
            peakR = std::max(peakR, std::fabs(drawBuffer_[i * 2 + 1]));
        }

        ImGui::Text("L");
        ImGui::SameLine();
        ImGui::ProgressBar(std::min(peakL, 1.0f), ImVec2(width * 0.35f, 0.0f), "");
        ImGui::SameLine();
        ImGui::Text("R");
        ImGui::SameLine();
        ImGui::ProgressBar(std::min(peakR, 1.0f), ImVec2(width * 0.35f, 0.0f), "");
        ImGui::SameLine();
        ImGui::TextDisabled("peak %.3f", static_cast<double>(std::max(peakL, peakR)));
    }
}
