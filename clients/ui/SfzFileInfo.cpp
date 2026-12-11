// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have received a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "SfzFileInfo.h"
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <sstream>

bool SfzFileInfo::noteFromName(const std::string& text, int& note)
{
    if (text.empty())
        return false;

    // Numeric value.
    if (std::isdigit(static_cast<unsigned char>(text[0])) || text[0] == '-') {
        char* end = nullptr;
        const long value = std::strtol(text.c_str(), &end, 10);
        if (end == text.c_str() || *end != '\0')
            return false;
        note = static_cast<int>(value);
        return note >= 0 && note < 128;
    }

    // Note name: letter, optional accidental, octave number (e.g. "c#4", "eb3").
    size_t i = 0;
    int semitone = -1;
    switch (std::tolower(static_cast<unsigned char>(text[i]))) {
    case 'c': semitone = 0; break;
    case 'd': semitone = 2; break;
    case 'e': semitone = 4; break;
    case 'f': semitone = 5; break;
    case 'g': semitone = 7; break;
    case 'a': semitone = 9; break;
    case 'b': semitone = 11; break;
    default: return false;
    }
    ++i;
    if (i < text.size() && (text[i] == '#' || text[i] == 's')) {
        ++semitone;
        ++i;
    } else if (i < text.size() && (text[i] == 'b' || text[i] == 'f')) {
        --semitone;
        ++i;
    }
    if (i >= text.size() || !std::isdigit(static_cast<unsigned char>(text[i])))
        return false;
    const int octave = std::atoi(text.c_str() + i);
    note = (octave + 1) * 12 + semitone;
    return note >= 0 && note < 128;
}

bool SfzFileInfo::parse(const std::string& path)
{
    std::ifstream stream(path, std::ios::binary);
    if (!stream)
        return false;

    std::ostringstream contents;
    contents << stream.rdbuf();
    const std::string text = contents.str();

    validNotes.fill(false);
    hasConstraints = false;

    // Running key range with SFZ-style inheritance (a <global> lokey applies
    // to all following regions); only ranges anchored by an explicit
    // key/lokey/hikey opcode count as constraints.
    int lo = 0;
    int hi = 127;
    bool keySeen = false;

    auto flushRegion = [&]() {
        if (!keySeen) {
            return;
        }
        for (int n = lo; n <= hi && n < 128; ++n) {
            if (n >= 0) {
                validNotes[static_cast<size_t>(n)] = true;
                hasConstraints = true;
            }
        }
    };

    size_t pos = 0;
    while (pos < text.size()) {
        // Skip whitespace and comments (// ... and /* ... */).
        const char c = text[pos];
        if (std::isspace(static_cast<unsigned char>(c))) {
            ++pos;
            continue;
        }
        if (c == '/' && pos + 1 < text.size() && text[pos + 1] == '/') {
            const size_t end = text.find('\n', pos);
            pos = (end == std::string::npos) ? text.size() : end + 1;
            continue;
        }
        if (c == '/' && pos + 1 < text.size() && text[pos + 1] == '*') {
            const size_t end = text.find("*/", pos + 2);
            pos = (end == std::string::npos) ? text.size() : end + 2;
            continue;
        }

        // Read one token.
        const size_t start = pos;
        while (pos < text.size() && !std::isspace(static_cast<unsigned char>(text[pos])))
            ++pos;
        const std::string token = text.substr(start, pos - start);

        if (!token.empty() && token[0] == '<') {
            // Header: flush the range accumulated for the previous region.
            flushRegion();
            continue;
        }

        const size_t eq = token.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        const std::string name = token.substr(0, eq);
        const std::string value = token.substr(eq + 1);

        int note = 0;
        if (name == "key") {
            if (noteFromName(value, note)) {
                lo = note;
                hi = note;
                keySeen = true;
            }
        } else if (name == "lokey") {
            if (noteFromName(value, note)) {
                lo = note;
                keySeen = true;
            }
        } else if (name == "hikey") {
            if (noteFromName(value, note)) {
                hi = note;
                keySeen = true;
            }
        }
    }
    flushRegion();
    return true;
}
