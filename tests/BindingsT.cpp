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
