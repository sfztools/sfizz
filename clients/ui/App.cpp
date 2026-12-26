// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have received a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "App.h"
#include "imgui.h"
#define GLFW_INCLUDE_NONE
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_opengl3_loader.h" // embedded GL loader: provides the GL symbols below
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>

bool App::init(const std::string& initialFile)
{
    // Wayland: libdecor (GTK or cairo plugin) stalls event polling for
    // 150-400 ms per step during interactive resizing; GLFW's built-in
    // fallback decorations resize smoothly. Ignored on other platforms.
    glfwInitHint(GLFW_WAYLAND_LIBDECOR, GLFW_WAYLAND_DISABLE_LIBDECOR);

    if (!glfwInit()) {
        std::fprintf(stderr, "sfizz_ui: failed to initialize GLFW\n");
        return false;
    }

#if defined(__APPLE__)
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 2);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
#else
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
#endif

    window_ = glfwCreateWindow(1440, 900, "sfizz debug UI", nullptr, nullptr);
    if (window_ == nullptr) {
        std::fprintf(stderr, "sfizz_ui: failed to create the window\n");
        glfwTerminate();
        return false;
    }
    glfwMakeContextCurrent(window_);
    glfwSwapInterval(1); // vsync

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr; // fixed layout: nothing worth persisting, and no stray imgui.ini
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    ImGui::StyleColorsDark();

    ImGui_ImplGlfw_InitForOpenGL(window_, true);
    ImGui_ImplOpenGL3_Init();

    // Configure the audio device first so the synth can follow its sample
    // rate, but only start it once the synth and the scratch buffers are
    // ready: the audio callback may fire immediately after start.
    const bool audioOk = audio_.init(this, &App::audioTrampoline);
    if (!audioOk)
        log_.add(LogLevel::Error, "Failed to open the audio device; continuing without sound.");
    else {
        sampleRate_ = static_cast<double>(audio_.sampleRate());
        log_.add(LogLevel::Info, "Audio device opened at " + std::to_string(audio_.sampleRate()) + " Hz");
    }

    sfizz_set_sample_rate(synth_.get(), static_cast<float>(sampleRate_ > 0.0 ? sampleRate_ : 48000.0));
    sfizz_set_samples_per_block(synth_.get(), static_cast<int>(maxChunkFrames));
    client_.reset(sfizz_create_client(this));
    sfizz_set_receive_callback(client_.get(), &App::receiveTrampoline);

    // Keyswitch changes come as events instead of polling
    eventClient_.reset(sfizz_create_client(this));
    sfizz_set_receive_callback(eventClient_.get(), &App::eventTrampoline);
    sfizz_subscribe(synth_.get(), SFIZZ_PATH_EVENT_KEYSWITCH, eventClient_.get());

    // Subscribed while the voices pane is visible, see syncVoiceSubscription().
    waterfallClient_.reset(sfizz_create_client(&waterfall_));
    sfizz_set_receive_callback(waterfallClient_.get(), &VoiceWaterfall::receiveTrampoline);

    // Text log messages are buffered by the engine and pumped in run().
    sfizz_set_log_buffering_enabled(synth_.get(), true);
    scratchL_.assign(maxChunkFrames, 0.0f);
    scratchR_.assign(maxChunkFrames, 0.0f);
    scope_.setWindow(sampleRate_ > 0.0 ? sampleRate_ : 48000.0, 5.0); // ~5 s of waveform

    if (audioOk && !audio_.start())
        log_.add(LogLevel::Error, "Failed to start the audio device; continuing without sound.");

    glfwSetWindowUserPointer(window_, this);
    glfwSetDropCallback(window_, &App::dropTrampoline);

    if (initialFile.empty())
        loadDefaultInstrument();
    else
        loadSfzFile(initialFile);

    return true;
}

int App::run()
{
    while (!glfwWindowShouldClose(window_)) {
        glfwPollEvents();

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        waterfall_.update(ImGui::GetIO().DeltaTime, sampleRate_);
        sfizz_pump_log(synth_.get(), &LogView::logSinkTrampoline, &log_);
        const uint64_t dropped = sfizz_get_dropped_log_count(synth_.get());
        if (dropped != lastDroppedLogCount_) {
            log_.add(LogLevel::Warning, std::to_string(dropped - lastDroppedLogCount_) + " synth log record(s) dropped (buffer full)");
            lastDroppedLogCount_ = dropped;
        }
        buildUI();

        ImGui::Render();
        int width = 0, height = 0;
        glfwGetFramebufferSize(window_, &width, &height);
        glViewport(0, 0, width, height);
        glClearColor(0.10f, 0.10f, 0.12f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(window_);
    }
    return 0;
}

void App::shutdown()
{
    audio_.shutdown();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    if (window_ != nullptr)
        glfwDestroyWindow(window_);

    glfwTerminate();
}

void App::audioTrampoline(void* userData, float* out, uint32_t frameCount)
{
    static_cast<App*>(userData)->audioCallback(out, frameCount);
}

void App::receiveTrampoline(void* data, int /*delay*/, const char* path, const char* sig, const sfizz_arg_t* args)
{
    // Real-time thread: copy everything into a fixed-size message, no allocation.
    auto* app = static_cast<App*>(data);
    ReplyMsg msg {};
    std::strncpy(msg.path, path, sizeof(msg.path) - 1);
    std::strncpy(msg.sig, sig, sizeof(msg.sig) - 1);
    msg.nargs = 0;
    const size_t sigLength = std::strlen(sig);
    for (size_t i = 0; i < sigLength; ++i) {
        switch (sig[i]) {
        case 'i':
            if (msg.nargs < 4) {
                msg.nums[msg.nargs++] = args[i].i;
            }
            break;
        case 'h':
            if (msg.nargs < 4) {
                msg.nums[msg.nargs++] = static_cast<double>(args[i].h);
            }
            break;
        case 'f':
        case 'd':
            if (msg.nargs < 4) {
                msg.nums[msg.nargs++] = sig[i] == 'f' ? args[i].f : args[i].d;
            }
            break;
        case 'T':
            if (msg.nargs < 4) {
                msg.nums[msg.nargs++] = 1.0;
            }
            break;
        case 'F':
            if (msg.nargs < 4) {
                msg.nums[msg.nargs++] = 0.0;
            }
            break;
        case 's':
            std::strncpy(msg.str, args[i].s != nullptr ? args[i].s : "", sizeof(msg.str) - 1);
            break;
        default:
            break;
        }
    }
    app->replyQueue_.push(msg);
}

void App::pushMidiEvent(uint8_t status, uint8_t data1, uint8_t data2)
{
    MidiEvent event { status, data1, data2 };
    uiEvents_.push(event);
}

void App::audioCallback(float* out, uint32_t frameCount)
{
    if (scratchL_.empty() || scratchR_.empty()) {
        std::memset(out, 0, static_cast<size_t>(frameCount) * 2 * sizeof(float));
        return;
    }

    // RT-side application of UI-requested RT-only controls.
    if (allSoundOffRequested_.exchange(false))
        sfizz_all_sound_off(synth_.get());

    // MIDI events queued by the UI thread (keyboard, sliders).
    MidiEvent events[256];
    size_t count = uiEvents_.pop(events, 256);
    for (size_t i = 0; i < count; ++i)
        dispatchMidiEvent(synth_.get(), events[i].status, events[i].data1, events[i].data2, 0);

    // Engine introspection queries queued by the UI thread.
    if (client_) {
        QueryMsg queries[32];
        const size_t queryCount = queryQueue_.pop(queries, 32);
        for (size_t i = 0; i < queryCount; ++i)
            sfizz_send_message(synth_.get(), client_.get(), 0, queries[i].path, "", nullptr);
    }

    // Render in chunks so numFrames never exceeds the synth block size.
    uint32_t offset = 0;
    while (offset < frameCount) {
        const uint32_t chunk = std::min(frameCount - offset, maxChunkFrames);
        float* buffers[2] = { scratchL_.data(), scratchR_.data() };
        sfizz_render_block(synth_.get(), buffers, 2, static_cast<int>(chunk));
        waterfall_.advanceClock(chunk);
        for (uint32_t i = 0; i < chunk; ++i) {
            out[(offset + i) * 2] = scratchL_[i];
            out[(offset + i) * 2 + 1] = scratchR_[i];
        }
        if (scope_.enabled())
            scope_.push(scratchL_.data(), scratchR_.data(), chunk);
        offset += chunk;
    }

    activeVoices_.store(sfizz_get_num_active_voices(synth_.get()), std::memory_order_relaxed);
}

void App::addRecent(const std::string& path)
{
    auto it = std::find(recentFiles_.begin(), recentFiles_.end(), path);
    if (it != recentFiles_.end())
        recentFiles_.erase(it);
    recentFiles_.insert(recentFiles_.begin(), path);
    if (recentFiles_.size() > 8)
        recentFiles_.pop_back();
}

// The engine only emits what is subscribed: no cost while the pane is hidden.
void App::syncVoiceSubscription(bool visible)
{
    if (visible == waterfall_.recording())
        return;

    if (visible) {
        waterfall_.startRecording();
        sfizz_subscribe(synth_.get(), voiceTracePath, waterfallClient_.get());
    } else {
        sfizz_unsubscribe(synth_.get(), voiceTracePath);
        waterfall_.stopRecording();
    }
}

void App::eventTrampoline(void* data, int /*delay*/, const char* path, const char* sig, const sfizz_arg_t* args)
{
    auto* app = static_cast<App*>(data);
    if (std::strcmp(path, SFIZZ_PATH_EVENT_KEYSWITCH) == 0 && std::strcmp(sig, "i") == 0)
        app->keyswitchEvent_.store(args[0].i);
}

void App::enqueueQuery(const char* path)
{
    QueryMsg query {};
    std::strncpy(query.path, path, sizeof(query.path) - 1);
    queryQueue_.push(query);
}

// Called from glfwPollEvents() on the UI thread, outside of any ImGui frame.
void App::dropTrampoline(GLFWwindow* window, int count, const char** paths)
{
    App* app = static_cast<App*>(glfwGetWindowUserPointer(window));
    for (int i = 0; i < count; ++i) {
        const std::string path = paths[i];
        if (FileBrowser::hasExtension(path, ".sfz")) {
            app->loadSfzFile(path);
            return;
        }
    }
    app->log_.add(LogLevel::Warning, "Ignored the dropped file(s): expected a .sfz file");
}

void App::loadSfzFile(const std::string& path)
{
    log_.add(LogLevel::Info, "Loading SFZ file: " + path);
    const bool ok = sfizz_load_file(synth_.get(), path.c_str());
    waterfall_.changeInstrument();
    const int regions = sfizz_get_num_regions(synth_.get());
    readUnknownOpcodes();

    // The engine clears its instrument before loading, even when it fails.
    readInstrumentInfo();
    if (!ok) {
        loadedSfz_.clear();
        log_.add(LogLevel::Error, "Failed to load " + path + " (file not found or no regions)");
        loadDefaultInstrument();
        return;
    }

    regionSamples_.assign(static_cast<size_t>(std::max(regions, 0)), std::string());
    structure_.loadFile(path);
    loadedSfz_ = path;
    collapseFileNext_ = true; // fold the File section once a file is loaded
    addRecent(path);
    log_.add(LogLevel::Info, "Loaded " + std::to_string(regions) + " region(s) from " + path);
    if (!unknownOpcodes_.empty())
        log_.add(LogLevel::Warning, std::to_string(unknownOpcodes_.size()) + " unknown opcode(s), see Synth section");
}

// The engine returns a copy of the list, so keep it instead of asking on each frame.
void App::readUnknownOpcodes()
{
    unknownOpcodes_.clear();
    const SynthTextPtr text { sfizz_get_unknown_opcodes(synth_.get()) };
    if (!text)
        return;

    std::istringstream stream { text.get() };
    for (std::string opcode; std::getline(stream, opcode, ',');)
        unknownOpcodes_.push_back(opcode);
}

// Plain sine with a simple envelope, so the keyboard makes sound while no file
// is loaded. `loadedSfz_` stays empty.
void App::loadDefaultInstrument()
{
    static const char* const text = "<region> sample=*sine volume=-12\n"
                                    "ampeg_attack=0.01 ampeg_decay=0.3 ampeg_sustain=70 ampeg_release=0.2\n";
    const bool ok = sfizz_load_string(synth_.get(), "default.sfz", text);
    waterfall_.changeInstrument();
    const int regions = sfizz_get_num_regions(synth_.get());
    readUnknownOpcodes();

    readInstrumentInfo();
    if (!ok) {
        log_.add(LogLevel::Error, "Failed to load the default instrument");
        return;
    }

    regionSamples_.assign(static_cast<size_t>(std::max(regions, 0)), std::string());
    structure_.loadString("default.sfz", text);
    log_.add(LogLevel::Info, "No file loaded: using the default sine instrument");
}

// Introspection state of the loaded instrument: what the load fixes at once, and
// the rest from the audio thread.
void App::readInstrumentInfo()
{
    // The audio thread kept answering for the previous instrument during the load
    drainReplies();

    sfizz_synth_t* synth = synth_.get();
    numGroups_ = queryInstrumentCount(synth, "/num_groups");
    numMasters_ = queryInstrumentCount(synth, "/num_masters");
    numCurves_ = queryInstrumentCount(synth, "/num_curves");

    const auto readSlots = [synth](const char* path, auto& slots) {
        slots.fill(false);
        queryInstrument(synth, path, [&slots](const char* sig, const sfizz_arg_t* args) {
            if (std::strcmp(sig, "b") != 0)
                return;

            const sfizz_blob_t& blob = *args[0].b;
            for (size_t i = 0; i < slots.size() && i / 8 < blob.size; ++i)
                slots[i] = (blob.data[i / 8] >> (i % 8)) & 1u;
        });
    };
    readSlots("/key/slots", playableNotes_);
    readSlots("/cc/slots", usedCCs_);
    readSlots("/sw/last/slots", keySwitchNotes_);

    const auto readLabels = [synth](const char* pathFormat, const auto& slots, std::unordered_map<int, std::string>& labels) {
        labels.clear();
        for (size_t i = 0; i < slots.size(); ++i) {
            if (!slots[i])
                continue;

            char path[64];
            std::snprintf(path, sizeof(path), pathFormat, i);
            queryInstrument(synth, path, [&labels, i](const char* sig, const sfizz_arg_t* args) {
                if (std::strcmp(sig, "s") == 0 && args[0].s[0] != '\0')
                    labels[static_cast<int>(i)] = args[0].s;
            });
        }
    };
    readLabels("/cc%zu/label", usedCCs_, ccLabels_);
    readLabels("/sw/last/%zu/label", keySwitchNotes_, swLabels_);

    ccValues_.fill(0.0f);
    currentSwitch_ = -1;
    enqueueQuery("/sw/last/current"); // initial state; changes come as events
    regionSamples_.clear();
    nextSampleQuery_ = 0;
}

// Sample name of every region, for the voices pane. Batched so
// large instruments do not flood the 64-entry query queue (also used by the
// other queries) nor the reply ring.
void App::querySampleNames()
{
    constexpr size_t batch = 32;
    char path[64];
    for (size_t sent = 0; sent < batch && nextSampleQuery_ < regionSamples_.size(); ++sent) {
        std::snprintf(path, sizeof(path), "/region%zu/sample", nextSampleQuery_);
        QueryMsg query {};
        std::strncpy(query.path, path, sizeof(query.path) - 1);
        if (!queryQueue_.push(query))
            break;

        ++nextSampleQuery_;
    }
}

void App::scheduleQueries()
{
    querySampleNames();

    const int keyswitch = keyswitchEvent_.exchange(noKeyswitchEvent);
    if (keyswitch != noKeyswitchEvent)
        currentSwitch_ = keyswitch;

    // Polled: CC values (changed by incoming MIDI, no event).
    queryTimer_ += ImGui::GetIO().DeltaTime;
    if (queryTimer_ < 0.2)
        return;

    queryTimer_ = 0.0;
    char path[64];
    for (size_t i = 0; i < numCCs; ++i) {
        if (!usedCCs_[i])
            continue;

        std::snprintf(path, sizeof(path), "/cc%zu/value", i);
        enqueueQuery(path);
    }
}

void App::drainReplies()
{
    ReplyMsg replies[64];
    size_t count = replyQueue_.pop(replies, 64);
    while (count > 0) {
        for (size_t i = 0; i < count; ++i)
            handleReply(replies[i]);

        count = replyQueue_.pop(replies, 64);
    }
}

void App::handleReply(const ReplyMsg& msg)
{
    if (std::strcmp(msg.path, "/sw/last/current") == 0) {
        if (msg.sig[0] == 'i' && msg.nargs > 0)
            currentSwitch_ = static_cast<int>(msg.nums[0]);
        else
            currentSwitch_ = -1;
        return;
    }

    // Indexed paths: "/ccN/value" and "/regionN/sample"
    if (std::strncmp(msg.path, "/cc", 3) == 0 && std::isdigit(static_cast<unsigned char>(msg.path[3]))) {
        char* rest = nullptr;
        const unsigned long index = std::strtoul(msg.path + 3, &rest, 10);
        if (std::strcmp(rest, "/value") == 0 && index < numCCs && msg.nargs > 0)
            ccValues_[index] = static_cast<float>(msg.nums[0]);

        return;
    }
    if (std::strncmp(msg.path, "/region", 7) == 0 && std::isdigit(static_cast<unsigned char>(msg.path[7]))) {
        char* rest = nullptr;
        const unsigned long index = std::strtoul(msg.path + 7, &rest, 10);
        if (std::strcmp(rest, "/sample") == 0 && msg.sig[0] == 's' && index < regionSamples_.size())
            regionSamples_[index] = msg.str;
    }
}

namespace {
constexpr float kSplitterWidth = 5.0f;
}

// Draggable vertical splitter: adjusts `value` (a width) with the mouse X delta.
void App::vSplitter(const char* id, float& value, float minValue, float maxValue, bool panelOnRight)
{
    ImGui::InvisibleButton(id, ImVec2(kSplitterWidth, -1.0f));
    if (ImGui::IsItemHovered())
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    if (ImGui::IsItemActive()) {
        const float delta = ImGui::GetIO().MouseDelta.x;
        value = std::clamp(panelOnRight ? value - delta : value + delta, minValue, maxValue);
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    }
    const ImVec2 min = ImGui::GetItemRectMin();
    const ImVec2 max = ImGui::GetItemRectMax();
    ImGui::GetWindowDrawList()->AddLine(
        ImVec2((min.x + max.x) * 0.5f, min.y), ImVec2((min.x + max.x) * 0.5f, max.y),
        ImGui::GetColorU32(ImGuiCol_SeparatorHovered), 2.0f);
}

void App::buildUI()
{
    drainReplies();
    scheduleQueries();

    // One fixed window covering the whole viewport; docking is disabled so the
    // layout stays put. Top row: left sidebar | log/structure/voices tabs | right sidebar.
    // Bottom: fixed-height piano, then the scope filling the rest.
    ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    constexpr ImGuiWindowFlags windowFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove
        | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::Begin("sfizz debug UI", nullptr, windowFlags);
    ImGui::PopStyleVar(2);

    // The Wayland fallback decorations have no close button (right-click the
    // title bar for the compositor's window menu): offer Ctrl+Q as well.
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Q, ImGuiInputFlags_RouteGlobal))
        glfwSetWindowShouldClose(window_, GLFW_TRUE);

    const float availWidth = ImGui::GetContentRegionAvail().x;
    const float availHeight = ImGui::GetContentRegionAvail().y;
    leftWidth_ = std::clamp(leftWidth_, 220.0f, std::max(220.0f, availWidth - 480.0f));
    rightWidth_ = std::clamp(rightWidth_, 200.0f, std::max(200.0f, availWidth - leftWidth_ - 320.0f));
    const ImVec2 spacing = ImGui::GetStyle().ItemSpacing;
    // The bottom row starts one item spacing below the top row: account for it
    // so the content fits exactly and no scrollbar appears.
    const float topHeight = std::max(140.0f, availHeight - pianoHeight_ - spacing.y);

    ImGui::BeginChild("##top", ImVec2(0.0f, topHeight), false);

    ImGui::BeginChild("##left", ImVec2(leftWidth_, -1.0f), true);
    drawFileSection();
    drawSynthSection();
    ImGui::EndChild();
    ImGui::SameLine();
    vSplitter("##vsplitL", leftWidth_, 220.0f, std::max(220.0f, availWidth - 480.0f), false);
    ImGui::SameLine();

    // Exact remainder: two splitters plus the item spacing around them, so the
    // right sidebar ends flush with the bottom row.
    const float centerWidth = std::max(140.0f, availWidth - leftWidth_ - rightWidth_ - 2.0f * kSplitterWidth - 4.0f * spacing.x);
    ImGui::BeginChild("##center", ImVec2(centerWidth, -1.0f), true);
    bool voicesVisible = false;
    if (ImGui::BeginTabBar("##centerTabs")) {
        if (ImGui::BeginTabItem("Log")) {
            log_.drawContents();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Structure")) {
            structure_.drawContents();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Voices")) {
            voicesVisible = true;
            waterfall_.drawContents(numVoices_, regionSamples_);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::EndChild();
    syncVoiceSubscription(voicesVisible);
    ImGui::SameLine();
    vSplitter("##vsplitR", rightWidth_, 200.0f, std::max(200.0f, availWidth - leftWidth_ - 320.0f), true);
    ImGui::SameLine();

    ImGui::BeginChild("##right", ImVec2(rightWidth_, -1.0f), true);
    drawCCSection();
    drawKeyswitchSection();
    ImGui::EndChild();

    ImGui::EndChild(); // ##top

    // Bottom row, one line: fixed-size piano on the left, scope fills the rest.
    const float pianoWidth = piano_.totalWidth();
    ImGui::BeginChild("##bottom", ImVec2(0.0f, pianoHeight_), false);
    ImGui::BeginChild("##piano", ImVec2(pianoWidth, -1.0f), true);
    // No file loaded: every key counts as playable.
    piano_.draw(uiEvents_, loadedSfz_.empty() ? nullptr : playableNotes_.data(), keySwitchNotes_.data());
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("##scope", ImVec2(0.0f, -1.0f), true); // fills the rest of the row
    scope_.drawContents();
    ImGui::EndChild();
    ImGui::EndChild(); // ##bottom

    ImGui::End();
}

void App::drawFileSection()
{
    if (collapseFileNext_) {
        ImGui::SetNextItemOpen(false);
        collapseFileNext_ = false;
    }
    if (!ImGui::CollapsingHeader("File"))
        return;

    std::string picked;
    if (sfzBrowser_.draw("sfz", ".sfz", picked))
        loadSfzFile(picked);

    ImGui::Separator();
    if (loadedSfz_.empty())
        ImGui::TextDisabled("No file loaded (default sine)\nDrop an SFZ file on the window");
    else
        ImGui::TextWrapped("Loaded: %s", loadedSfz_.c_str());

    if (!recentFiles_.empty()) {
        ImGui::Separator();
        ImGui::TextDisabled("Recent:");
        for (const auto& recent : recentFiles_) {
            if (ImGui::SmallButton(recent.c_str()))
                loadSfzFile(recent);
        }
    }
}

void App::drawSynthSection()
{
    ImGui::SeparatorText("Synth");

    // One stat per row so the section fits a narrow sidebar.
    if (ImGui::BeginTable("##synthStats", 2, ImGuiTableFlags_SizingStretchProp)) {
        const auto row = [](const char* label, const char* fmt, auto... args) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", label);
            ImGui::TableNextColumn();
            ImGui::Text(fmt, args...);
        };
        row("Sample rate", "%.0f Hz", sampleRate_);
        row("Block", "%u frames", maxChunkFrames);
        row("Active voices", "%d / %d", activeVoices_.load(std::memory_order_relaxed), numVoices_);
        row("Regions", "%d", sfizz_get_num_regions(synth_.get()));
        row("Groups", "%d", numGroups_);
        row("Masters", "%d", numMasters_);
        row("Curves", "%d", numCurves_);
        row("Preloaded samples", "%zu", sfizz_get_num_preloaded_samples(synth_.get()));
        ImGui::EndTable();
    }

    if (!unknownOpcodes_.empty() && ImGui::CollapsingHeader("Unknown opcodes", ImGuiTreeNodeFlags_DefaultOpen)) {
        for (const auto& opcode : unknownOpcodes_)
            ImGui::TextDisabled("%s", opcode.c_str());
    }

    ImGui::Separator();

    if (ImGui::SliderFloat("Volume (dB)", &volume_, -96.0f, 24.0f))
        sfizz_set_volume(synth_.get(), volume_);

    if (ImGui::SliderInt("Max voices", &numVoices_, 1, 256))
        sfizz_set_num_voices(synth_.get(), numVoices_);

    if (ImGui::Button("All sound off"))
        allSoundOffRequested_.store(true);

    if (!loadedSfz_.empty()) {
        ImGui::SameLine();
        if (ImGui::Button("Reload"))
            loadSfzFile(loadedSfz_);
    }

    if (ImGui::SliderInt("Pitch bend", &pitchBend_, -8192, 8191)) {
        const int centered = pitchBend_ + 8192;
        pushMidiEvent(0xE0, static_cast<uint8_t>(centered & 0x7F), static_cast<uint8_t>((centered >> 7) & 0x7F));
    }
}

void App::drawCCSection()
{
    ImGui::SeparatorText("CCs (used by the file)");

    bool any = false;
    for (size_t i = 0; i < numCCs; ++i) {
        if (!usedCCs_[i])
            continue;

        any = true;
        ImGui::PushID(static_cast<int>(i));
        const auto labelIt = ccLabels_.find(static_cast<int>(i));
        char label[160];
        if (labelIt != ccLabels_.end())
            std::snprintf(label, sizeof(label), "CC %zu (%s)", i, labelIt->second.c_str());
        else
            std::snprintf(label, sizeof(label), "CC %zu", i);
        float value = ccValues_[i];
        if (ImGui::SliderFloat(label, &value, 0.0f, 1.0f, "%.3f"))
            pushMidiEvent(0xB0, static_cast<uint8_t>(i), static_cast<uint8_t>(std::lround(value * 127.0f)));
        ImGui::PopID();
    }
    if (!any)
        ImGui::TextDisabled("No CC in use");
}

void App::drawKeyswitchSection()
{
    ImGui::SeparatorText("Keyswitches");

    const ImVec4 switchColor(1.0f, 0.55f, 0.55f, 1.0f);
    if (currentSwitch_ >= 0) {
        const auto labelIt = swLabels_.find(currentSwitch_);
        if (labelIt != swLabels_.end())
            ImGui::TextColored(switchColor, "Active: key %d (%s)", currentSwitch_, labelIt->second.c_str());
        else
            ImGui::TextColored(switchColor, "Active: key %d", currentSwitch_);
    } else {
        ImGui::TextDisabled("Active: none");
    }

    ImGui::TextDisabled("Available:");
    bool any = false;
    for (size_t n = 0; n < numNotes; ++n) {
        if (!keySwitchNotes_[n])
            continue;

        any = true;
        ImGui::PushID(static_cast<int>(n) + 1000);
        const auto labelIt = swLabels_.find(static_cast<int>(n));
        char label[96];
        if (labelIt != swLabels_.end())
            std::snprintf(label, sizeof(label), "%zu (%s)", n, labelIt->second.c_str());
        else
            std::snprintf(label, sizeof(label), "%zu", n);
        if (ImGui::SmallButton(label)) {
            // Trigger the keyswitch with a short note.
            pushMidiEvent(0x90, static_cast<uint8_t>(n), 127);
            pushMidiEvent(0x80, static_cast<uint8_t>(n), 0);
        }
        ImGui::PopID();
    }
    if (!any)
        ImGui::TextDisabled("(none)");
}
