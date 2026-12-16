// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// Helpers for the tests that write an instrument as SFZ text and load it again

#pragma once
#include "sfizz/Synth.h"
#include <absl/strings/string_view.h>
#include <set>
#include <string>
#include <vector>

std::string readTextFile(const fs::path& path);

// The paths of the region getters of the OSC interface, as found in
// SynthMessaging.cpp, such as /region&/filter&/cutoff_cc&
const std::vector<std::string>& regionGetterTemplates();

// The paths of a getter template for a region, with every CC number given
// and a few indices for the filters, EQs, LFOs, EGs and the like
std::vector<std::string> expandTemplate(const std::string& pathTemplate, int region, const std::set<int>& ccs);

// The answers of every region getter, for every region
std::vector<std::string> queryRegions(sfz::Synth& synth, const std::set<int>& ccs);

// All CC numbers that appear in the text, plus a few usual ones
std::set<int> collectCCs(absl::string_view sfz);

// Whether the text has embedded <sample> headers, which are not part of a region
bool hasEmbeddedSample(absl::string_view sfz);

// The SFZ snippets with regions found in the raw strings of the test sources
std::vector<std::string> collectTestSnippets(bool withEmbeddedSamples);
