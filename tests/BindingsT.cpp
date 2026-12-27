// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "TestHelpers.h"
#include "sfizz.h"
#include "Catch.h"
#include "sfizz/Filesystem.h"
#include <absl/strings/match.h>
#include <array>

static int numRegions(sfizz_synth_t* synth)
{
    sfizz_value_t value {};
    REQUIRE(sfizz_query_instrument(synth, "/num_regions", &value));
    REQUIRE(value.type == 'i');
    return value.i;
}

TEST_CASE("[Bindings] Save")
{
    sfizz_synth_t* synth = sfizz_create_synth();
    const auto strPath = testFile("labels.sfz").string();
    sfizz_load_file(synth, strPath.c_str());
    const std::string saved = (fs::temp_directory_path() / "sfizz_bindings_save_c.sfz").string();
    REQUIRE(sfizz_save_file(synth, saved.c_str(), SFIZZ_EXPORT_GROUPS_ONLY));

    sfizz_synth_t* reloaded = sfizz_create_synth();
    REQUIRE(sfizz_load_file(reloaded, saved.c_str()));
    REQUIRE(numRegions(reloaded) == numRegions(synth));
    REQUIRE_FALSE(sfizz_save_file(synth, nullptr, SFIZZ_EXPORT_FLAT));

    const char* text = sfizz_export_string(synth, saved.c_str(), SFIZZ_EXPORT_GROUPS_ONLY);
    REQUIRE(text != nullptr);
    sfizz_synth_t* fromString = sfizz_create_synth();
    REQUIRE(sfizz_load_string(fromString, saved.c_str(), text));
    REQUIRE(numRegions(fromString) == numRegions(synth));
    // The text stays valid while the same synth loads it
    REQUIRE(sfizz_load_string(synth, saved.c_str(), text));
    REQUIRE(numRegions(fromString) == numRegions(synth));
    sfizz_free(fromString);
    REQUIRE(sfizz_export_string(synth, nullptr, SFIZZ_EXPORT_FLAT) == nullptr);
    fs::remove(saved);
    sfizz_free(reloaded);
    sfizz_free(synth);
}

TEST_CASE("[Bindings] Missing files in C")
{
    sfizz_synth_t* synth = sfizz_create_synth();
    sfizz_value_t value {};
    REQUIRE(sfizz_query_instrument(synth, "/num_missing_files", &value));
    REQUIRE(value.type == 'i');
    REQUIRE(value.i == 0);
    REQUIRE_FALSE(sfizz_query_instrument(synth, "/missing_file0", &value));

    REQUIRE(sfizz_load_string(synth, "missing.sfz", "<region> sample=*sine <region> sample=absent.wav"));
    REQUIRE(sfizz_query_instrument(synth, "/num_missing_files", &value));
    REQUIRE(value.type == 'i');
    REQUIRE(value.i == 1);
    REQUIRE(sfizz_query_instrument(synth, "/missing_file0", &value));
    REQUIRE(value.type == 's');
    REQUIRE(absl::EndsWith(value.s, "absent.wav"));
    REQUIRE_FALSE(sfizz_query_instrument(synth, "/missing_file-1", &value));
    REQUIRE_FALSE(sfizz_query_instrument(synth, "/missing_file1", &value));

    REQUIRE(sfizz_load_string(synth, "known.sfz", "<region> sample=*sine"));
    REQUIRE(sfizz_query_instrument(synth, "/num_missing_files", &value));
    REQUIRE(value.i == 0);
    sfizz_free(synth);
}

TEST_CASE("[Bindings] Unknown opcodes in C")
{
    sfizz_synth_t* synth = sfizz_create_synth();
    sfizz_value_t value {};
    REQUIRE(sfizz_load_string(synth, "known.sfz", "<region> sample=*sine"));
    REQUIRE(sfizz_query_instrument(synth, "/num_unknown_opcodes", &value));
    REQUIRE(value.type == 'i');
    REQUIRE(value.i == 0);
    REQUIRE_FALSE(sfizz_query_instrument(synth, "/unknown_opcode0", &value));

    REQUIRE(sfizz_load_string(synth, "unknown.sfz", "<region> sample=*sine foo=1 bar=2 foo=3"));
    REQUIRE(sfizz_query_instrument(synth, "/num_unknown_opcodes", &value));
    REQUIRE(value.type == 'i');
    REQUIRE(value.i == 2);
    REQUIRE(sfizz_query_instrument(synth, "/unknown_opcode0", &value));
    REQUIRE(value.type == 's');
    REQUIRE(std::string(value.s) == "foo");
    REQUIRE(sfizz_query_instrument(synth, "/unknown_opcode1", &value));
    REQUIRE(value.type == 's');
    REQUIRE(std::string(value.s) == "bar");
    REQUIRE_FALSE(sfizz_query_instrument(synth, "/unknown_opcode2", &value));
    sfizz_free(synth);
}

TEST_CASE("[Bindings] Time events with a delay out of the block")
{
    constexpr int blockSize = 256;
    std::array<float, blockSize> left;
    std::array<float, blockSize> right;
    float* channels[] { left.data(), right.data() };

    for (int delay : { -1, blockSize, blockSize + 1, 100000 }) {
        INFO("Delay " << delay);
        sfizz_synth_t* synth = sfizz_create_synth();
        sfizz_set_samples_per_block(synth, blockSize);
        REQUIRE(sfizz_load_string(synth, "time.sfz", "<region> sample=*sine"));
        // The clock starts the first block empty, and the next ones full
        for (int block = 0; block < 2; ++block) {
            sfizz_send_playback_state(synth, delay, 1);
            sfizz_send_bpm_tempo(synth, delay, 90.0f);
            sfizz_send_time_signature(synth, delay, 3, 4);
            sfizz_send_time_position(synth, delay, 1, 0.5);
            sfizz_send_note_on(synth, 0, 60, 100);
            sfizz_render_block(synth, channels, 2, blockSize);
            REQUIRE(sfizz_get_num_active_voices(synth) == block + 1);
        }
        sfizz_free(synth);
    }
}
