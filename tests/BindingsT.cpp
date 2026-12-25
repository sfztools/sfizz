// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "TestHelpers.h"
#include "sfizz.h"
#include "sfizz.hpp"
#include "Catch.h"
#include "sfizz/Filesystem.h"
#include <absl/strings/match.h>

TEST_CASE("[Bindings] Save C++")
{
    sfz::Sfizz synth;
    synth.loadSfzFile(testFile("labels.sfz").string());
    const fs::path saved = fs::temp_directory_path() / "sfizz_bindings_save_cpp.sfz";
    REQUIRE(synth.saveSfzFile(saved.string(), sfz::Sfizz::ExportMode::OriginalStructure));

    sfz::Sfizz reloaded;
    REQUIRE(reloaded.loadSfzFile(saved.string()));
    REQUIRE(reloaded.getNumRegions() == synth.getNumRegions());
    REQUIRE(reloaded.getKeyLabels() == synth.getKeyLabels());
    REQUIRE(reloaded.getCCLabels() == synth.getCCLabels());
    fs::remove(saved);

    const std::string text = synth.exportSfzString(saved.string(), sfz::Sfizz::ExportMode::OriginalStructure);
    sfz::Sfizz fromString;
    REQUIRE(fromString.loadSfzString(saved.string(), text));
    REQUIRE(fromString.getNumRegions() == synth.getNumRegions());
    REQUIRE(fromString.getKeyLabels() == synth.getKeyLabels());
    REQUIRE(fromString.getCCLabels() == synth.getCCLabels());
}

TEST_CASE("[Bindings] Save C")
{
    sfizz_synth_t* synth = sfizz_create_synth();
    const auto strPath = testFile("labels.sfz").string();
    sfizz_load_file(synth, strPath.c_str());
    const std::string saved = (fs::temp_directory_path() / "sfizz_bindings_save_c.sfz").string();
    REQUIRE(sfizz_save_file(synth, saved.c_str(), SFIZZ_EXPORT_GROUPS_ONLY));

    sfizz_synth_t* reloaded = sfizz_create_synth();
    REQUIRE(sfizz_load_file(reloaded, saved.c_str()));
    REQUIRE(sfizz_get_num_regions(reloaded) == sfizz_get_num_regions(synth));
    REQUIRE_FALSE(sfizz_save_file(synth, nullptr, SFIZZ_EXPORT_FLAT));

    char* text = sfizz_export_string(synth, saved.c_str(), SFIZZ_EXPORT_GROUPS_ONLY);
    REQUIRE(text != nullptr);
    sfizz_synth_t* fromString = sfizz_create_synth();
    REQUIRE(sfizz_load_string(fromString, saved.c_str(), text));
    REQUIRE(sfizz_get_num_regions(fromString) == sfizz_get_num_regions(synth));
    sfizz_free_memory(text);
    sfizz_free(fromString);
    REQUIRE(sfizz_export_string(synth, nullptr, SFIZZ_EXPORT_FLAT) == nullptr);
    fs::remove(saved);
    sfizz_free(reloaded);
    sfizz_free(synth);
}

TEST_CASE("[Bindings] Label texts in C stay valid after the call")
{
    // Longer than the small string buffers, so that the texts are on the heap
    const std::string firstKey = "A key label that is too long to be stored inline";
    const std::string secondKey = "Another key label that is too long to be stored inline";
    const std::string firstCC = "A controller label that is too long to be stored inline";
    const std::string secondCC = "Another controller label that is too long to be stored inline";
    const std::string sfz = "<control>"
        "\nlabel_key36=" + firstKey + "\nlabel_key38=" + secondKey
        + "\nlabel_cc20=" + firstCC + "\nlabel_cc21=" + secondCC
        + "\n<region> sample=*sine\n";

    sfizz_synth_t* synth = sfizz_create_synth();
    REQUIRE(sfizz_load_string(synth, "labels.sfz", sfz.c_str()));
    REQUIRE(sfizz_get_num_key_labels(synth) == 2);
    // The default labels (CC 7, 10 and 11) come before those of the file
    const int numCCs = static_cast<int>(sfizz_get_num_cc_labels(synth));
    REQUIRE(numCCs >= 2);

    const char* keyTexts[] { sfizz_get_key_label_text(synth, 0), sfizz_get_key_label_text(synth, 1) };
    const char* ccTexts[] { sfizz_get_cc_label_text(synth, numCCs - 2), sfizz_get_cc_label_text(synth, numCCs - 1) };
    REQUIRE(sfizz_get_key_label_number(synth, 0) == 36);
    REQUIRE(sfizz_get_key_label_number(synth, 1) == 38);
    REQUIRE(sfizz_get_cc_label_number(synth, numCCs - 2) == 20);
    REQUIRE(sfizz_get_cc_label_number(synth, numCCs - 1) == 21);
    REQUIRE(keyTexts[0] == firstKey);
    REQUIRE(keyTexts[1] == secondKey);
    REQUIRE(ccTexts[0] == firstCC);
    REQUIRE(ccTexts[1] == secondCC);

    REQUIRE(sfizz_get_key_label_text(synth, -1) == nullptr);
    REQUIRE(sfizz_get_key_label_text(synth, 2) == nullptr);
    REQUIRE(sfizz_get_cc_label_text(synth, -1) == nullptr);
    REQUIRE(sfizz_get_cc_label_text(synth, numCCs) == nullptr);
    sfizz_free(synth);
}

TEST_CASE("[Bindings] Missing files in C")
{
    sfizz_synth_t* synth = sfizz_create_synth();
    REQUIRE(sfizz_get_num_missing_files(synth) == 0);
    REQUIRE(sfizz_get_missing_file(synth, 0) == nullptr);

    REQUIRE(sfizz_load_string(synth, "missing.sfz", "<region> sample=*sine <region> sample=absent.wav"));
    REQUIRE(sfizz_get_num_missing_files(synth) == 1);
    REQUIRE(absl::EndsWith(sfizz_get_missing_file(synth, 0), "absent.wav"));
    REQUIRE(sfizz_get_missing_file(synth, -1) == nullptr);
    REQUIRE(sfizz_get_missing_file(synth, 1) == nullptr);

    REQUIRE(sfizz_load_string(synth, "known.sfz", "<region> sample=*sine"));
    REQUIRE(sfizz_get_num_missing_files(synth) == 0);
    sfizz_free(synth);
}

TEST_CASE("[Bindings] Unknown opcodes in C")
{
    sfizz_synth_t* synth = sfizz_create_synth();
    REQUIRE(sfizz_load_string(synth, "known.sfz", "<region> sample=*sine"));
    REQUIRE(sfizz_get_unknown_opcodes(synth) == nullptr);

    REQUIRE(sfizz_load_string(synth, "unknown.sfz", "<region> sample=*sine foo=1 bar=2 foo=3"));
    char* opcodes = sfizz_get_unknown_opcodes(synth);
    REQUIRE(opcodes != nullptr);
    REQUIRE(std::string(opcodes) == "foo,bar");
    sfizz_free_memory(opcodes);
    sfizz_free(synth);
}
