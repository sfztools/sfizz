// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// What a reload of the same file keeps of the state of the player

#include "ApiHelpers.h"
#include <string>
#include <vector>

TEST_CASE("[Reload] The keyswitch that the player chose stays", "[load][keyswitch]") // #1481
{
    using Samples = std::vector<std::string>;
    const std::string path = "reload_keyswitch.sfz";
    const std::string regions = R"(
        <region> sw_last=36 key=60 sample=*sine
        <region> sw_last=37 key=60 sample=*saw
        <region> sw_last=38 key=60 sample=*triangle
    )";
    const std::string from36 = "<global> sw_default=36 " + regions;
    const std::string from38 = "<global> sw_default=38 " + regions;

    api::Synth synth;
    synth.loadAs(path, from36);
    CHECK(api::samplesOfNote(synth, 60) == Samples { "*sine" });

    SECTION("Without a choice, the new default applies")
    {
        synth.loadAs(path, from38);
        CHECK(api::samplesOfNote(synth, 60) == Samples { "*triangle" });
    }

    SECTION("The choice wins over the default, over several reloads")
    {
        synth.noteOn(0, 37, 100);
        synth.noteOff(1, 37, 0);
        synth.loadAs(path, from36);
        CHECK(api::samplesOfNote(synth, 60) == Samples { "*saw" });
        // The audio thread never sees the first of these
        synth.loadAs(path, from36);
        synth.loadAs(path, from38);

        CHECK(synth.read<int32_t>("/sw/last/current") == 37);
        CHECK(api::samplesOfNote(synth, 60) == Samples { "*saw" });

        // The next keyswitch replaces it
        synth.noteOn(0, 36, 100);
        CHECK(api::samplesOfNote(synth, 60) == Samples { "*sine" });
    }

    SECTION("Choosing the default counts as a choice")
    {
        synth.noteOn(0, 36, 100);
        synth.loadAs(path, from38);
        CHECK(api::samplesOfNote(synth, 60) == Samples { "*sine" });
    }

    SECTION("A version without the keyswitch uses its default")
    {
        synth.noteOn(0, 37, 100);
        synth.loadAs(path, R"(
            <global> sw_default=36
            <region> sw_last=36 key=60 sample=*sine
            <region> sw_last=38 key=60 sample=*triangle
        )");
        CHECK(api::samplesOfNote(synth, 60) == Samples { "*sine" });

        // The keyswitch is back
        synth.loadAs(path, from36);
        CHECK(api::samplesOfNote(synth, 60) == Samples { "*saw" });
    }

    SECTION("A version which fails to load does not lose it")
    {
        synth.noteOn(0, 37, 100);
        REQUIRE(!synth.tryLoad(path, "<regoin> sample=*sine"));
        synth.render();
        synth.loadAs(path, from36);
        CHECK(api::samplesOfNote(synth, 60) == Samples { "*saw" });
    }

    SECTION("Another file starts from its default")
    {
        synth.noteOn(0, 37, 100);
        synth.loadAs("other_keyswitch.sfz", from38);
        CHECK(api::samplesOfNote(synth, 60) == Samples { "*triangle" });
        synth.loadAs(path, from36);
        CHECK(api::samplesOfNote(synth, 60) == Samples { "*sine" });
    }
}

TEST_CASE("[Reload] The regions follow the held keys and the previous note", "[load]") // #1481
{
    using Samples = std::vector<std::string>;
    const std::string path = "reload_held_keys.sfz";
    const std::string text = R"(
        <region> sw_down=36 key=60 sample=*sine
        <region> sw_up=36 key=60 sample=*saw
        <region> sw_previous=62 key=61 sample=*triangle
    )";

    api::Synth synth;
    synth.loadAs(path, text);
    synth.noteOn(0, 36, 100);
    CHECK(api::samplesOfNote(synth, 60) == Samples { "*sine" });

    synth.loadAs(path, text);
    CHECK(api::samplesOfNote(synth, 60) == Samples { "*sine" });
    synth.loadAs("other_held_keys.sfz", text);
    CHECK(api::samplesOfNote(synth, 60) == Samples { "*sine" });
    synth.noteOff(0, 36, 0);
    CHECK(api::samplesOfNote(synth, 60) == Samples { "*saw" });

    synth.noteOn(0, 62, 100);
    synth.loadAs("other_held_keys.sfz", text);
    CHECK(api::samplesOfNote(synth, 61) == Samples { "*triangle" });
}

TEST_CASE("[Reload] The round robins carry on", "[load]") // #1481
{
    using Samples = std::vector<std::string>;
    const std::string path = "reload_round_robin.sfz";
    const std::string regions = R"(
        <group> lokey=60 hikey=61 seq_length=3
        <region> seq_position=1 sample=*sine
        <region> seq_position=2 sample=*saw
        <region> seq_position=3 sample=*triangle
    )";

    api::Synth synth;
    synth.loadAs(path, regions);
    CHECK(api::samplesOfNote(synth, 60) == Samples { "*sine" });

    SECTION("Same regions")
    {
        synth.loadAs(path, regions);
        CHECK(api::samplesOfNote(synth, 61) == Samples { "*saw" });
        synth.loadAs(path, regions);
        CHECK(api::samplesOfNote(synth, 60) == Samples { "*triangle" });
        CHECK(api::samplesOfNote(synth, 60) == Samples { "*sine" });
    }

    SECTION("More regions before, and notes out of the range")
    {
        api::samplesOfNote(synth, 59);
        api::samplesOfNote(synth, 62);
        synth.loadAs(path, "<region> key=20 sample=*noise " + regions);
        CHECK(api::samplesOfNote(synth, 60) == Samples { "*saw" });
    }

    SECTION("Another file starts from the first position")
    {
        synth.loadAs("other_round_robin.sfz", regions);
        CHECK(api::samplesOfNote(synth, 60) == Samples { "*sine" });
    }
}
