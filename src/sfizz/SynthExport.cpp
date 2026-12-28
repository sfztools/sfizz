// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// Writing the loaded instrument back to SFZ text.
//
// Each region gives the list of its opcodes (Region::generateOpcodes()).
// Depending on the export mode, the opcodes shared by all the regions below a
// header are then moved up to that header, from the bottom up, except for
// headers with a single region or header below them. Moving an
// opcode up changes the order in which a region reads its opcodes, so each
// region is read again from the text it will get; a region that does not
// come out the same writes all of its opcodes again.

#include "Synth.h"
#include "Curve.h"
#include "FilePool.h"
#include "Region.h"
#include "RegionSet.h"
#include "SfzHelpers.h"
#include "SynthConfig.h"
#include "utility/U8Strings.h"
#include <absl/algorithm/container.h>
#include <absl/container/flat_hash_map.h>
#include <absl/container/flat_hash_set.h>
#include <absl/strings/match.h>
#include <absl/strings/str_cat.h>
#include <fstream>
#include <memory>
#include <system_error>

namespace sfz {

namespace {

// A header of the saved text, and the opcodes it holds
struct Header {
    OpcodeScope level { kOpcodeScopeGeneric };
    const RegionSet* set { nullptr };
    Header* parent { nullptr };
    absl::optional<Opcode> polyphony; // the polyphony limit of the header
    std::vector<Opcode> opcodes; // shared by everything below the header
    std::vector<std::vector<Opcode>*> children; // opcode lists of the regions and headers below
};

bool sameOpcode(const Opcode& lhs, const Opcode& rhs)
{
    return lhs.name == rhs.name && lhs.value == rhs.value;
}

bool hasOpcode(const std::vector<Opcode>& opcodes, const Opcode& opcode)
{
    return absl::c_any_of(opcodes, [&](const Opcode& other) { return sameOpcode(other, opcode); });
}

bool hasOpcodeNamed(const std::vector<Opcode>& opcodes, absl::string_view name)
{
    return absl::c_any_of(opcodes, [&](const Opcode& other) { return other.name == name; });
}

// Whether an opcode shared by all the regions below a header can be written
// in the header instead
bool canMoveToHeader(const Opcode& opcode, const Header& header)
{
    // In a header, polyphony limits the voices of the whole header
    if (opcode.name == "polyphony")
        return false;

    // In a <group>, group= next to a polyphony limit turns the limit into the
    // polyphony of the group number. A <master> ignores group=.
    if (opcode.name == "group")
        return header.level == kOpcodeScopeGroup && !header.polyphony
            && !(header.parent && header.parent->polyphony);

    // Keep the header variants at their level or below
    if (absl::StartsWith(opcode.name, "group_"))
        return header.level == kOpcodeScopeGroup;

    if (absl::StartsWith(opcode.name, "master_"))
        return header.level >= kOpcodeScopeMaster;

    return true;
}

void moveSharedOpcodes(Header& header)
{
    if (header.children.empty())
        return;

    const std::vector<Opcode>& first = *header.children.front();
    for (const Opcode& opcode : first) {
        if (!canMoveToHeader(opcode, header))
            continue;

        const bool shared = std::all_of(header.children.begin() + 1, header.children.end(),
            [&](const std::vector<Opcode>* child) { return hasOpcode(*child, opcode); });
        if (shared)
            header.opcodes.push_back(opcode);
    }

    for (std::vector<Opcode>* child : header.children) {
        child->erase(std::remove_if(child->begin(), child->end(),
            [&](const Opcode& opcode) { return hasOpcode(header.opcodes, opcode); }), child->end());
    }
}

absl::string_view headerName(OpcodeScope level)
{
    switch (level) {
    case kOpcodeScopeGlobal:
        return "<global>";
    case kOpcodeScopeMaster:
        return "<master>";
    default:
        return "<group>";
    }
}

void appendLine(std::string& text, absl::string_view header, const std::vector<Opcode>& opcodes)
{
    absl::StrAppend(&text, header);
    for (const Opcode& opcode : opcodes)
        absl::StrAppend(&text, " ", opcode.toString());

    absl::StrAppend(&text, "\n");
}

std::vector<Opcode> headerOpcodes(const Header& header)
{
    std::vector<Opcode> opcodes;
    if (header.polyphony)
        opcodes.push_back(*header.polyphony);

    opcodes.insert(opcodes.end(), header.opcodes.begin(), header.opcodes.end());
    return opcodes;
}

// The opcodes of a region read from these opcodes, as a region writes them.
// The values the loader takes from the sample file are copied from the
// loaded region.
std::vector<Opcode> readBack(const Region& loaded, const std::vector<Opcode>& opcodes)
{
    Region region { loaded.id.number() };
    for (const Opcode& opcode : opcodes)
        region.parseOpcode(opcode);

    region.fileSampleEnd = loaded.fileSampleEnd;
    region.fileLoopRange = loaded.fileLoopRange;

    std::vector<Opcode> result;
    region.generateOpcodes(result);
    return result;
}

// The absolute path of a directory with its symbolic links resolved, as far
// as it exists, so that relative paths go through the real directories (on
// macOS for instance, /var is a link to /private/var). The paths of a source
// which is not the file system have nothing to resolve.
fs::path resolvedPath(const fs::path& path, const FileSource& source)
{
    if (!source.hasNativePaths())
        return path.lexically_normal();

    std::error_code ec;
    const fs::path absolute = fs::absolute(path, ec);
    if (ec)
        return path.lexically_normal();

    const fs::path resolved = fs::weakly_canonical(absolute, ec);
    return ec ? absolute.lexically_normal() : resolved;
}

} // namespace

std::string Synth::exportSfz(const fs::path& directory, SfzExportMode mode) const
{
    const Instrument& instrument = controlInstrument();
    std::string text;

    // Paths are written relative to the saved file when possible
    const fs::path outputDirectory = resolvedPath(directory, *instrument.fileSource);
    const fs::path rootDirectory = resolvedPath(instrument.rootDirectory, *instrument.fileSource);
    const auto exportPath = [&](absl::string_view path) {
        // Only the directories are resolved, as resolving the file would
        // also change the case of its name on case-insensitive systems
        const fs::path fullPath = (rootDirectory / u8Path(std::string(path))).lexically_normal();
        const fs::path relativePath = fullPath.lexically_relative(outputDirectory);
        std::string exported = u8EncodedString(relativePath.empty() ? fullPath : relativePath);
#if defined(_WIN32)
        // SFZ files separate directories with slashes on every system
        absl::c_replace(exported, '\\', '/');
#endif
        return exported;
    };

    // <control>
    std::vector<Opcode> control;
    for (int cc = 0; cc < config::numCCs; ++cc) {
        float loadedDefault = 0.0f;
        if (cc == 7)
            loadedDefault = normalizeCC(100);
        else if (cc == 10)
            loadedDefault = 0.5f;
        else if (cc == 11)
            loadedDefault = options_.legacyLevels.get() ? 1.0f : 0.0f;

        // The other mentions of these may not be saved, such as a label
        const bool mentioned = absl::c_linear_search(Instrument::implicitCCs, cc) && instrument.ccMentionedInFile.test(cc);
        if (mentioned || instrument.defaultCCValues[cc] != loadedDefault)
            control.emplace_back(absl::StrCat("set_hdcc", cc), Default::loNormalized.toString(instrument.defaultCCValues[cc]));
    }

    for (const CCNamePair& label : instrument.ccLabels.entries()) {
        const bool loadedDefault = (label.first == 7 && label.second == "Volume")
            || (label.first == 10 && label.second == "Pan")
            || (label.first == 11 && label.second == "Expression");
        if (!loadedDefault)
            control.emplace_back(absl::StrCat("label_cc", label.first), label.second);
    }

    for (const NoteNamePair& label : instrument.keyLabels.entries())
        control.emplace_back(absl::StrCat("label_key", +label.first), label.second);

    if (!instrument.image.empty())
        control.emplace_back("image", exportPath(instrument.image));

    if (!instrument.imageControls.empty())
        control.emplace_back("image_controls", exportPath(instrument.imageControls));

    if (instrument.ramBased != config::loadInRam)
        control.emplace_back("hint_ram_based", Default::ramBased.toString(instrument.ramBased));

    switch (instrument.voiceManager.getStealingAlgorithm()) {
    case StealingAlgorithm::First:
        control.emplace_back("hint_stealing", "first");
        break;
    case StealingAlgorithm::EnvelopeAndAge:
        control.emplace_back("hint_stealing", "envelope_and_age");
        break;
    case StealingAlgorithm::Oldest:
        break;
    }

    const bool releaseVoicesYield = instrument.voiceManager.getReleaseVoicesYield();
    if (releaseVoicesYield != Default::releaseVoicesYield)
        control.emplace_back("hint_release_voices_yield", Default::releaseVoicesYield.toString(releaseVoicesYield));

    const bool sustainCancelsRelease = instrument.sustainCancelsRelease.value_or(
        options_.sustainCancelsRelease.get());
    if (sustainCancelsRelease != Default::sustainCancelsRelease)
        control.emplace_back("hint_sustain_cancels_release", Default::sustainCancelsRelease.toString(sustainCancelsRelease));

    const bool noteOffReleasesOldest = instrument.noteOffReleasesOldest.value_or(
        options_.noteOffReleasesOldest.get());
    if (noteOffReleasesOldest != Default::noteOffReleasesOldest)
        control.emplace_back("hint_note_off_releases_oldest", Default::noteOffReleasesOldest.toString(noteOffReleasesOldest));

    switch (instrument.selfChokeMode) {
    case SelfChokeMode::Aria:
        break;
    case SelfChokeMode::Cakewalk:
        control.emplace_back("hint_self_choke", "cakewalk");
        break;
    }

    if (instrument.minSampleRate != Default::minSampleRate)
        control.emplace_back("hint_min_samplerate", Default::minSampleRate.toString(instrument.minSampleRate));

    // note_offset and octave_offset are not written: the keys of the regions
    // already include them.
    if (!control.empty())
        appendLine(text, "<control>", control);

    // <sample>, <curve> and <effect>
    absl::flat_hash_set<std::string> embeddedSamples;
    for (const std::vector<Opcode>& sample : instrument.sampleHeaders) {
        appendLine(text, "<sample>", sample);
        for (const Opcode& opcode : sample) {
            if (opcode.name == "name")
                embeddedSamples.insert(opcode.value);
        }
    }

    const CurveSet& curves = instrument.curves;
    for (unsigned i = Curve::NumPredefinedCurves; i < curves.getNumCurves(); ++i) {
        if (const Curve* curve = curves.getRawCurve(i)) {
            std::vector<Opcode> opcodes { Opcode("curve_index", absl::StrCat(i)) };
            curve->generateOpcodes(opcodes);
            appendLine(text, "<curve>", opcodes);
        }
    }

    for (const std::vector<Opcode>& effect : instrument.effectHeaders)
        appendLine(text, "<effect>", effect);

    // The opcodes of each region
    const size_t numRegions = instrument.layers.size();
    std::vector<std::vector<Opcode>> allOpcodes(numRegions);
    for (size_t i = 0; i < numRegions; ++i) {
        const Region& region = instrument.layers[i]->getRegion();
        region.generateOpcodes(allOpcodes[i]);
        for (Opcode& opcode : allOpcodes[i]) {
            const bool samplePath = opcode.name == "sample" && !absl::StartsWith(opcode.value, "*")
                && !embeddedSamples.contains(opcode.value);
            if (samplePath)
                opcode = Opcode("sample", exportPath(opcode.value));
        }
    }

    // The headers to write, parents first
    const auto writeHeader = [mode](OpcodeScope level, bool keepUpperHeaders) {
        switch (mode) {
        case SfzExportMode::Flat:
            return false;
        case SfzExportMode::GroupsOnly:
            return level == kOpcodeScopeGroup || keepUpperHeaders;
        case SfzExportMode::OriginalStructure:
            return true;
        }
        return false;
    };

    // In GroupsOnly mode, <global> and <master> keep their polyphony limits
    bool keepUpperHeaders = false;
    bool droppedPolyphony = false;
    for (const auto& set : instrument.sets) {
        if (set->getPolyphonyLimit() == config::maxVoices)
            continue;

        if (set->getLevel() != kOpcodeScopeGroup)
            keepUpperHeaders = true;

        droppedPolyphony = droppedPolyphony || mode == SfzExportMode::Flat;
    }

    if (droppedPolyphony)
        resources_.getLoggerPtr()->log(LogMessage::Warning, "The polyphony limits of the headers are not saved in a flat SFZ file");

    std::vector<std::unique_ptr<Header>> headers;
    absl::flat_hash_map<const RegionSet*, Header*> headerOfSet;
    std::vector<std::vector<Header*>> regionHeaders(numRegions);
    std::vector<std::vector<Opcode>> regionOpcodes = allOpcodes;

    for (size_t i = 0; i < numRegions; ++i) {
        std::vector<const RegionSet*> sets;
        for (const RegionSet* set = instrument.layers[i]->getRegion().parent; set; set = set->getParent()) {
            if (writeHeader(set->getLevel(), keepUpperHeaders))
                sets.insert(sets.begin(), set);
        }

        Header* parent = nullptr;
        for (const RegionSet* set : sets) {
            auto it = headerOfSet.find(set);
            if (it == headerOfSet.end()) {
                headers.emplace_back(new Header);
                Header* header = headers.back().get();
                header->level = set->getLevel();
                header->set = set;
                header->parent = parent;

                // A <group> also reads the polyphony of its <master>, so
                // write the limit of the <group> when its <master> has one
                const unsigned limit = set->getPolyphonyLimit();
                const bool masterLimit = header->level == kOpcodeScopeGroup && parent
                    && parent->level == kOpcodeScopeMaster && parent->polyphony;
                if (limit != config::maxVoices || masterLimit)
                    header->polyphony = Opcode("polyphony", Default::polyphony.toString(limit));

                if (parent)
                    parent->children.push_back(&header->opcodes);

                it = headerOfSet.emplace(set, header).first;
            }
            parent = it->second;
            regionHeaders[i].push_back(parent);
        }

        if (parent)
            parent->children.push_back(&regionOpcodes[i]);
    }

    // Move the shared opcodes up, children first
    for (auto it = headers.rbegin(); it != headers.rend(); ++it) {
        const bool canHold = mode == SfzExportMode::OriginalStructure
            || (*it)->level == kOpcodeScopeGroup;
        if (canHold)
            moveSharedOpcodes(**it);
    }

    // Moving the opcodes up through a header with a single region or header
    // below it gains nothing, so move them back down, parents first
    for (const auto& header : headers) {
        if (header->children.size() != 1)
            continue;

        std::vector<Opcode>& child = *header->children.front();
        child.insert(child.begin(), header->opcodes.begin(), header->opcodes.end());
        header->opcodes.clear();
    }

    // Check that each region reads back the same, and otherwise write all of
    // its opcodes again
    for (size_t i = 0; i < numRegions; ++i) {
        if (regionHeaders[i].empty())
            continue;

        const Region& region = instrument.layers[i]->getRegion();
        std::vector<Opcode> inherited;
        for (const Header* header : regionHeaders[i]) {
            const std::vector<Opcode> opcodes = headerOpcodes(*header);
            inherited.insert(inherited.end(), opcodes.begin(), opcodes.end());
        }

        // A header polyphony limit also sets the polyphony of its regions
        if (hasOpcodeNamed(inherited, "polyphony") && !hasOpcodeNamed(allOpcodes[i], "polyphony")) {
            const Opcode polyphony { "polyphony", Default::polyphony.toString(region.polyphony) };
            allOpcodes[i].push_back(polyphony);
            regionOpcodes[i].push_back(polyphony);
        }

        const auto readsBack = [&] {
            std::vector<Opcode> opcodes = inherited;
            opcodes.insert(opcodes.end(), regionOpcodes[i].begin(), regionOpcodes[i].end());
            return absl::c_equal(readBack(region, opcodes), readBack(region, allOpcodes[i]), sameOpcode);
        };

        if (readsBack())
            continue;

        regionOpcodes[i] = allOpcodes[i];
        if (!readsBack()) {
            resources_.getLoggerPtr()->log(LogMessage::Warning,
                "Region %d may not be saved exactly", static_cast<int>(i));
        }
    }

    // Write the regions, opening their headers as they change
    std::vector<Header*> openHeaders;
    for (size_t i = 0; i < numRegions; ++i) {
        const std::vector<Header*>& needed = regionHeaders[i];
        size_t common = 0;
        while (common < needed.size() && common < openHeaders.size() && needed[common] == openHeaders[common])
            ++common;

        if (common == needed.size() && common < openHeaders.size()) {
            // Leave the open header with an empty one
            appendLine(text, headerName(openHeaders[common]->level), {});
        }

        for (size_t h = common; h < needed.size(); ++h)
            appendLine(text, headerName(needed[h]->level), headerOpcodes(*needed[h]));

        openHeaders = needed;
        appendLine(text, "<region>", regionOpcodes[i]);
    }

    return text;
}

bool Synth::saveSfzFile(const fs::path& file, SfzExportMode mode) const
{
    const std::string text = exportSfzString(file, mode);

    fs::ofstream stream(extendedLengthPath(file), std::ios::binary | std::ios::trunc);
    if (!stream)
        return false;

    stream.write(text.data(), static_cast<std::streamsize>(text.size()));
    stream.close();
    return !stream.fail();
}

std::string Synth::exportSfzString(const fs::path& path, SfzExportMode mode) const
{
    return exportSfz(path.parent_path(), mode);
}

} // namespace sfz
