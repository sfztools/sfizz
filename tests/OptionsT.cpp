// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Catch.h"
#include "sfizz.h"
#include <atomic>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace {

struct Deleter {
    void operator()(sfizz_synth_t* synth) const { sfizz_free(synth); }
    void operator()(sfizz_client_t* client) const { sfizz_delete_client(client); }
};
using SynthPtr = std::unique_ptr<sfizz_synth_t, Deleter>;

constexpr int blockSize = 256;

SynthPtr makeSynth(const char* text = "<region> sample=*sine")
{
    SynthPtr synth { sfizz_create_synth() };
    sfizz_set_samples_per_block(synth.get(), blockSize);
    REQUIRE(sfizz_load_string(synth.get(), "options.sfz", text));
    return synth;
}

void render(sfizz_synth_t* synth)
{
    std::vector<float> left(blockSize), right(blockSize);
    float* channels[] { left.data(), right.data() };
    sfizz_render_block(synth, channels, 2, blockSize);
}

float option(const SynthPtr& synth, const char* path)
{
    float value = std::numeric_limits<float>::quiet_NaN();
    REQUIRE(sfizz_get_option(synth.get(), path, &value));
    return value;
}

// Keeps the last answer
struct Receiver {
    Receiver() { sfizz_set_receive_callback(client.get(), &receive); }

    static void receive(void* data, int, const char* path, const char* sig, const sfizz_arg_t* args)
    {
        auto& self = *static_cast<Receiver*>(data);
        ++self.count;
        self.path = path;
        self.sig = sig;
        if (self.sig == "s")
            self.text = args[0].s;
        else if (self.sig == "b")
            self.blob.assign(args[0].b->data, args[0].b->data + args[0].b->size);
        else if (!self.sig.empty())
            self.arg = args[0];
    }

    bool query(const SynthPtr& synth, const char* path) { return sfizz_query_instrument(synth.get(), client.get(), path); }
    bool hasBit(unsigned i) const { return blob.size() > i / 8 && (blob[i / 8] >> (i % 8)) & 1; }

    std::unique_ptr<sfizz_client_t, Deleter> client { sfizz_create_client(this) };
    int count = 0;
    std::string path, sig, text;
    std::vector<uint8_t> blob;
    sfizz_arg_t arg {};
};

} // namespace

TEST_CASE("[Options] Defaults, ranges and values")
{
    const SynthPtr synth = makeSynth();
    const struct { const char* path; float initial, value, lower, upper; } options[] {
        { "/volume", 0, -3.5f, -144, 48 },
        { "/tuning_frequency", 440, 442, 1, 20000 },
        { "/scala_root_key", 60, 62, 0, 127 },
        { "/stretch_tuning", 0, 0.5f, 0, 1 },
        { "/sample_quality", 2, 3, 0, 10 },
        { "/freewheeling_sample_quality", 10, 4, 0, 10 },
        { "/oscillator_quality", 1, 2, 0, 3 },
        { "/freewheeling_oscillator_quality", 3, 2, 0, 3 },
        { "/sustain_cancels_release", 0, 1, 0, 1 },
        { "/minimum_note_duration", 0, 0.25f, 0, 10 },
        { "/legacy_levels", 0, 1, 0, 1 },
        { "/retiring/instruments", 4, 2, 0, 8 },
        { "/retiring/silence_level", -90, -60, -160, 0 },
        { "/retiring/silence_time", 1, 2, 0, 60 },
        { "/retiring/max_tail", 30, 5, 0, 600 },
    };

    for (const auto& o : options) {
        INFO(o.path);
        REQUIRE(option(synth, o.path) == o.initial);
        const bool isSwitch = o.lower == 0 && o.upper == 1 && o.value == 1;
        REQUIRE(sfizz_set_option(synth.get(), o.path, 1e6f));
        REQUIRE(option(synth, o.path) == o.upper);
        REQUIRE(sfizz_set_option(synth.get(), o.path, isSwitch ? 0.0f : -1e6f));
        REQUIRE(option(synth, o.path) == o.lower);
        REQUIRE(sfizz_set_option(synth.get(), o.path, o.value));
        // At once, before the audio thread applies it, and after
        REQUIRE(option(synth, o.path) == o.value);
        render(synth.get());
        REQUIRE(option(synth, o.path) == o.value);
        REQUIRE_FALSE(sfizz_set_option(synth.get(), o.path, std::numeric_limits<float>::quiet_NaN()));
        REQUIRE(option(synth, o.path) == o.value);
    }

    // Another file keeps them
    REQUIRE(sfizz_load_string(synth.get(), "other.sfz", "<region> sample=*saw"));
    render(synth.get());
    for (const auto& o : options) {
        INFO(o.path);
        REQUIRE(option(synth, o.path) == o.value);
    }
}

TEST_CASE("[Options] Unknown and read-only paths")
{
    const SynthPtr synth = makeSynth();
    float value = 12.0f;
    for (const char* path : { "/unknown", "volume", "", "/volume/", "/num_regions" }) {
        INFO(path);
        REQUIRE_FALSE(sfizz_set_option(synth.get(), path, 1.0f));
        REQUIRE_FALSE(sfizz_get_option(synth.get(), path, &value));
        REQUIRE(value == 12.0f);
    }

    sfizz_set_num_voices(synth.get(), 24);
    sfizz_set_preload_size(synth.get(), 4096);
    REQUIRE(option(synth, "/num_voices") == 24.0f);
    REQUIRE(option(synth, "/preload_size") == 4096.0f);
    REQUIRE_FALSE(sfizz_set_option(synth.get(), "/num_voices", 1.0f));
    REQUIRE_FALSE(sfizz_set_option(synth.get(), "/preload_size", 1.0f));

    REQUIRE_FALSE(sfizz_set_option(nullptr, "/volume", 1.0f));
    REQUIRE_FALSE(sfizz_set_option(synth.get(), nullptr, 1.0f));
    REQUIRE_FALSE(sfizz_get_option(synth.get(), "/volume", nullptr));
}

TEST_CASE("[Options] Messages and functions change the same value")
{
    const SynthPtr synth = makeSynth();
    Receiver receiver;
    const auto send = [&](const char* path, const char* sig, const sfizz_arg_t* args) {
        sfizz_send_message(synth.get(), receiver.client.get(), 0, path, sig, args);
    };

    sfizz_arg_t arg {};
    arg.f = -6.0f;
    send("/volume", "f", &arg);
    REQUIRE(option(synth, "/volume") == -6.0f);
    REQUIRE(sfizz_set_option(synth.get(), "/volume", -9.0f));
    send("/volume", "", nullptr);
    REQUIRE(receiver.sig == "f");
    REQUIRE(receiver.arg.f == -9.0f);

    arg.i = 5;
    send("/sample_quality", "i", &arg);
    REQUIRE(option(synth, "/sample_quality") == 5.0f);
    send("/sample_quality", "", nullptr);
    REQUIRE(receiver.sig == "i");
    REQUIRE(receiver.arg.i == 5);

    send("/legacy_levels", "T", nullptr);
    REQUIRE(option(synth, "/legacy_levels") == 1.0f);
    send("/legacy_levels", "", nullptr);
    REQUIRE(receiver.sig == "T");

    send("/num_voices", "", nullptr);
    REQUIRE(receiver.arg.i == 64);

    // The shorter function for the volume
    sfizz_set_volume(synth.get(), -12.0f);
    REQUIRE(option(synth, "/volume") == -12.0f);
}

TEST_CASE("[Options] A message only sets a value that the option can have")
{
    const SynthPtr synth = makeSynth();
    Receiver receiver;
    const auto send = [&](const char* path, const char* sig) {
        const sfizz_arg_t args[2] {};
        sfizz_send_message(synth.get(), receiver.client.get(), 0, path, sig, args);
    };
    const auto sendValue = [&](const char* path, const char* sig, sfizz_arg_t arg) {
        sfizz_send_message(synth.get(), receiver.client.get(), 0, path, sig, &arg);
    };
    const auto number = [](float value) { sfizz_arg_t arg {}; arg.f = value; return arg; };
    const auto integer = [](int value) { sfizz_arg_t arg {}; arg.i = value; return arg; };
    const auto text = [](const char* value) { sfizz_arg_t arg {}; arg.s = value; return arg; };

    // Any option takes both types of numbers
    sendValue("/volume", "i", integer(-6));
    REQUIRE(option(synth, "/volume") == -6.0f);
    sendValue("/sample_quality", "f", number(4.0f));
    REQUIRE(option(synth, "/sample_quality") == 4.0f);
    sendValue("/legacy_levels", "f", number(1.0f));
    REQUIRE(option(synth, "/legacy_levels") == 1.0f);

    // Only a switch can be on or off
    for (const char* sig : { "T", "F", "N", "ff" }) {
        INFO(sig);
        send("/volume", sig);
        REQUIRE(option(synth, "/volume") == -6.0f);
        send("/tuning_frequency", sig);
        REQUIRE(option(synth, "/tuning_frequency") == 440.0f);
        send("/sample_quality", sig);
        REQUIRE(option(synth, "/sample_quality") == 4.0f);
    }
    sendValue("/volume", "s", text("on"));
    REQUIRE(option(synth, "/volume") == -6.0f);
    sendValue("/sustain_cancels_release", "s", text("on"));
    REQUIRE(option(synth, "/sustain_cancels_release") == 1.0f);
    sendValue("/sustain_cancels_release", "s", text("bogus"));
    REQUIRE(option(synth, "/sustain_cancels_release") == 1.0f);
    sendValue("/sustain_cancels_release", "s", text("off"));
    REQUIRE(option(synth, "/sustain_cancels_release") == 0.0f);

    // Not a number
    const float nan = std::numeric_limits<float>::quiet_NaN();
    sfizz_set_volume(synth.get(), nan);
    REQUIRE(option(synth, "/volume") == -6.0f);
    sendValue("/volume", "f", number(nan));
    REQUIRE(option(synth, "/volume") == -6.0f);
    sendValue("/tuning_frequency", "f", number(nan));
    REQUIRE(option(synth, "/tuning_frequency") == 440.0f);
    sendValue("/sustain_cancels_release", "f", number(nan));
    REQUIRE(option(synth, "/sustain_cancels_release") == 0.0f);
}

TEST_CASE("[Options] The volume applies to the next block")
{
    const SynthPtr synth = makeSynth("<region> sample=*sine");
    std::vector<float> left(blockSize), right(blockSize);
    float* channels[] { left.data(), right.data() };
    const auto peak = [&] {
        sfizz_render_block(synth.get(), channels, 2, blockSize);
        float peak = 0.0f;
        for (float sample : left)
            peak = std::max(peak, std::abs(sample));
        return peak;
    };

    sfizz_send_note_on(synth.get(), 0, 69, 127);
    peak();
    const float before = peak();
    REQUIRE(before > 0.1f);
    REQUIRE(sfizz_set_option(synth.get(), "/volume", -20.0f));
    REQUIRE(peak() == Approx(before * 0.1f).epsilon(0.05));
}

TEST_CASE("[Options] A keyboard mapping and the tuning options replace each other")
{
    const SynthPtr synth = makeSynth();
    const char* mapping = "0\n0\n127\n60\n69\n432.0\n0\n";

    // The load comes last, even if the audio thread did not see the option yet
    REQUIRE(sfizz_set_option(synth.get(), "/tuning_frequency", 450.0f));
    REQUIRE(sfizz_load_kbm_string(synth.get(), mapping));
    REQUIRE(option(synth, "/tuning_frequency") == 432.0f);
    render(synth.get());
    REQUIRE(option(synth, "/tuning_frequency") == 432.0f);

    // This keeps the frequency for the mapping of the next scale
    REQUIRE(sfizz_set_option(synth.get(), "/tuning_frequency", 445.0f));
    REQUIRE(sfizz_load_scala_string(synth.get(), "Five\n5\n240.0\n480.0\n720.0\n960.0\n2/1\n"));
    render(synth.get());
    REQUIRE(option(synth, "/tuning_frequency") == 445.0f);

    // A failed load leaves the option
    REQUIRE(sfizz_set_option(synth.get(), "/scala_root_key", 64.0f));
    REQUIRE_FALSE(sfizz_load_kbm_string(synth.get(), "not a mapping"));
    render(synth.get());
    REQUIRE(option(synth, "/scala_root_key") == 64.0f);
}

namespace {

// Maps the 12 notes of an octave, with A4 at 432 Hz
const char* const twelveNoteMapping = "12\n0\n127\n60\n69\n432.0\n12\n0\n1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n";
const char* const twelveNotes = "Twelve\n12\n100.\n200.\n300.\n400.\n500.\n600.\n700.\n800.\n900.\n1000.\n1100.\n2/1\n";
const char* const fiveNotes = "Five\n5\n240.0\n480.0\n720.0\n960.0\n2/1\n";

// The mapping needs more notes than this scale has, so the scale only loads if
// something replaced the mapping
bool usesTwelveNoteMapping(const SynthPtr& synth)
{
    const bool fails = !sfizz_load_scala_string(synth.get(), fiveNotes);
    sfizz_load_scala_string(synth.get(), twelveNotes);
    return fails;
}

} // namespace

TEST_CASE("[Options] A tuning option replaces the mapping before the audio thread runs")
{
    const SynthPtr synth = makeSynth();
    for (const char* path : { "/tuning_frequency", "/scala_root_key" }) {
        INFO(path);
        REQUIRE(sfizz_load_kbm_string(synth.get(), twelveNoteMapping));
        render(synth.get());
        REQUIRE(usesTwelveNoteMapping(synth));
        REQUIRE(sfizz_set_option(synth.get(), path, 64.0f));
        REQUIRE_FALSE(usesTwelveNoteMapping(synth));
        REQUIRE(option(synth, path) == 64.0f);
        render(synth.get());
        REQUIRE_FALSE(usesTwelveNoteMapping(synth));
        REQUIRE(option(synth, path) == 64.0f);
    }
}

TEST_CASE("[Options] The last of a mapping and a tuning option wins, from any thread")
{
    const SynthPtr synth = makeSynth();
    constexpr int numRounds = 2000;
    std::atomic<int> started { 0 }, ended { 0 };
    std::thread host([&] {
        for (int round = 1; round <= numRounds; ++round) {
            while (started < round)
                std::this_thread::yield();

            // At various times of the load
            for (int i = 0; i < round % 50; ++i)
                sfizz_set_option(synth.get(), "/volume", static_cast<float>(-i));

            sfizz_set_option(synth.get(), "/tuning_frequency", 450.0f);
            ended = round;
        }
    });

    int numErrors = 0;
    for (int round = 1; round <= numRounds; ++round) {
        started = round;
        numErrors += !sfizz_load_kbm_string(synth.get(), twelveNoteMapping);
        while (ended < round)
            std::this_thread::yield();

        // Either the mapping with its frequency, or the option without the mapping
        render(synth.get());
        const float expected = usesTwelveNoteMapping(synth) ? 432.0f : 450.0f;
        numErrors += option(synth, "/tuning_frequency") != expected;
    }
    host.join();
    REQUIRE(numErrors == 0);
}

TEST_CASE("[Options] Any thread sets and reads options while the audio thread renders")
{
    const SynthPtr synth = makeSynth();
    std::atomic<bool> stop { false };
    std::vector<std::thread> threads;
    for (int t = 0; t < 2; ++t) {
        threads.emplace_back([&synth, &stop, t] {
            float value = 0.0f;
            for (int i = 0; !stop; ++i) {
                sfizz_set_option(synth.get(), "/volume", static_cast<float>(-(i % 20)));
                sfizz_set_option(synth.get(), "/stretch_tuning", static_cast<float>(i % 2));
                sfizz_set_option(synth.get(), "/tuning_frequency", static_cast<float>(440 + t));
                sfizz_get_option(synth.get(), "/tuning_frequency", &value);
            }
        });
    }
    for (int i = 0; i < 200; ++i) {
        sfizz_send_note_on(synth.get(), 0, 40 + i % 40, 100);
        render(synth.get());
    }
    stop = true;
    for (std::thread& thread : threads)
        thread.join();

    REQUIRE(sfizz_set_option(synth.get(), "/volume", -1.0f));
    render(synth.get());
    REQUIRE(option(synth, "/volume") == -1.0f);
}

static const char* const infoFile = R"(
    <control> label_key36=Kick label_cc20=Cutoff set_cc20=127 note_offset=1 octave_offset=-1
        image=back.png image_controls=controls.png
    <global> sw_lokey=20 sw_hikey=22
    <master> <group> <region> sample=*sine lokey=40 hikey=42 sw_last=20 sw_label=Slow
    <group> <region> sample=*sine key=50 sw_last=21 cutoff_cc20=100
)";

TEST_CASE("[Query] Instrument information")
{
    // No audio call since the load
    const SynthPtr synth = makeSynth(infoFile);
    Receiver receiver;

    const struct { const char* path; const char* sig; } paths[] {
        { "/num_regions", "h" }, { "/num_groups", "i" }, { "/num_masters", "i" }, { "/num_curves", "i" },
        { "/num_samples", "h" }, { "/num_outputs", "i" }, { "/key/slots", "b" }, { "/key36/label", "s" },
        { "/key37/label", "N" }, { "/sw/last/slots", "b" }, { "/sw/last/20/label", "s" }, { "/octave_offset", "i" },
        { "/note_offset", "i" }, { "/cc/slots", "b" }, { "/cc20/label", "s" }, { "/cc21/label", "N" },
        { "/cc20/default", "f" }, { "/sustain_or_sostenuto/slots", "b" }, { "/root_path", "s" },
        { "/image", "s" }, { "/image_controls", "s" },
    };
    int count = 0;
    for (const auto& p : paths) {
        INFO(p.path);
        REQUIRE(receiver.query(synth, p.path));
        REQUIRE(receiver.count == ++count);
        REQUIRE(receiver.path == p.path);
        REQUIRE(receiver.sig == p.sig);

        // The same answer as the message, on the audio thread
        sfizz_send_message(synth.get(), receiver.client.get(), 0, p.path, "", nullptr);
        REQUIRE(receiver.count == ++count);
        REQUIRE(receiver.sig == p.sig);
    }

    REQUIRE(receiver.query(synth, "/num_regions"));
    REQUIRE(receiver.arg.h == 2);
    REQUIRE(receiver.query(synth, "/num_groups"));
    REQUIRE(receiver.arg.i == 2);
    REQUIRE(receiver.query(synth, "/key36/label"));
    REQUIRE(receiver.text == "Kick");
    REQUIRE(receiver.query(synth, "/cc20/label"));
    REQUIRE(receiver.text == "Cutoff");
    REQUIRE(receiver.query(synth, "/cc20/default"));
    REQUIRE(receiver.arg.f == 1.0f);
    REQUIRE(receiver.query(synth, "/cc/slots"));
    REQUIRE(receiver.hasBit(20));
    REQUIRE_FALSE(receiver.hasBit(21));

    // The two files use other keys
    REQUIRE(receiver.query(synth, "/sw/last/slots"));
    const std::vector<uint8_t> switches = receiver.blob;
    REQUIRE(receiver.query(synth, "/key/slots"));
    REQUIRE(receiver.blob != switches);

    // The next load shows at once
    REQUIRE(sfizz_load_string(synth.get(), "other.sfz", "<region> sample=*sine key=60"));
    REQUIRE(receiver.query(synth, "/num_regions"));
    REQUIRE(receiver.arg.h == 1);
    REQUIRE(receiver.query(synth, "/key36/label"));
    REQUIRE(receiver.sig == "N");
    REQUIRE(receiver.query(synth, "/key/slots"));
    REQUIRE(receiver.hasBit(60));
    REQUIRE_FALSE(receiver.hasBit(61));
}

TEST_CASE("[Query] No answer for the other paths")
{
    const SynthPtr synth = makeSynth(infoFile);
    Receiver receiver;
    for (const char* path : { "/region0/volume", "/cc20/value", "/sw/last/current", "/num_active_voices", "/volume",
             "/key128/label", "/cc512/default", "/cc99999/label", "/key/label", "/unknown", "" }) {
        INFO(path);
        REQUIRE_FALSE(receiver.query(synth, path));
        REQUIRE(receiver.count == 0);
    }
    REQUIRE_FALSE(sfizz_query_instrument(synth.get(), nullptr, "/num_regions"));
    REQUIRE_FALSE(sfizz_query_instrument(synth.get(), receiver.client.get(), nullptr));
}

TEST_CASE("[Query] The control thread queries while the audio thread edits the regions")
{
    const SynthPtr synth = makeSynth(infoFile);
    std::atomic<bool> stop { false };
    int numEdits = 0;
    std::thread audio([&] {
        Receiver receiver;
        for (int i = 0; i < 50 || !stop; ++i) {
            sfizz_arg_t volume {};
            volume.f = static_cast<float>(-1 - i % 10);
            sfizz_send_message(synth.get(), receiver.client.get(), 0, "/region0/volume", "f", &volume);
            sfizz_send_message(synth.get(), receiver.client.get(), 0, "/region0/volume", "", nullptr);
            // A load can replace the region in between
            numEdits += receiver.sig == "f" && receiver.arg.f == volume.f;
            sfizz_send_note_on(synth.get(), 0, 41, 100);
            render(synth.get());
        }
    });

    Receiver receiver;
    bool answered = true;
    for (int i = 0; i < 300; ++i) {
        for (const char* path : { "/key/slots", "/sw/last/slots", "/cc/slots", "/key36/label", "/num_regions" })
            answered &= receiver.query(synth, path);
        if (i % 50 == 0)
            answered &= sfizz_load_string(synth.get(), "options.sfz", infoFile);
    }
    stop = true;
    audio.join();
    REQUIRE(answered);
    REQUIRE(numEdits > 0);
}
