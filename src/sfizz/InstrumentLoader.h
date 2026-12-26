// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once

#include "Config.h"
#include "Effects.h"
#include "FileId.h"
#include "FileSource.h"
#include "Instrument.h"
#include "Opcode.h"
#include "parser/Parser.h"
#include "parser/ParserListener.h"
#include <absl/container/flat_hash_map.h>
#include <absl/functional/function_ref.h>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace sfz {

class RegionSet;
class Resources;
struct FileData;

/**
 * @brief Builds instruments from SFZ documents, on the control thread.
 *
 * It holds the parser and what the headers read so far define. Loading does not
 * touch the instruments that play, nor anything that the audio thread reads.
 * The effects of the instruments come from this loader, which must outlive them.
 */
class InstrumentLoader final : private Parser::Listener {
public:
    // The settings of the synth that a load depends on
    struct Settings {
        float sampleRate { config::defaultSampleRate };
        int samplesPerBlock { config::defaultSamplesPerBlock };
        int numVoices { config::numVoices };
        uint32_t preloadSize { config::preloadSize };
        bool legacyLevels { false };
    };

    explicit InstrumentLoader(Resources& resources);

    /**
     * @brief Parse a document with `parse`, load its samples and build its
     * instrument, ready to play.
     *
     * @param source where the document, the files it includes and its samples
     *               are read from
     * @param parse calls the parser on the document
     * @return null if the load failed
     */
    std::unique_ptr<Instrument> load(const Settings& settings, std::shared_ptr<const FileSource> source, absl::FunctionRef<void(Parser&)> parse);

    Parser& getParser() noexcept { return parser_; }
    const Parser& getParser() const noexcept { return parser_; }

    /**
     * @brief The files that the last load did not find, even if it failed
     */
    const std::vector<std::string>& getMissingFiles() const noexcept { return missingFiles_; }

private:
    /**
     * @brief The parser callback; this is called each time
     * a new region, group, master, global, curve or control set of opcodes
     * appears in the parser
     *
     * @param header the header for the set of opcodes
     * @param members the opcode members
     */
    void onParseFullBlock(const std::string& header, const std::vector<Opcode>& members) final;

    /**
     * @brief The parser callback when an error occurs.
     */
    void onParseError(const SourceRange& range, const std::string& message) final;

    /**
     * @brief The parser callback when a warning occurs.
     */
    void onParseWarning(const SourceRange& range, const std::string& message) final;

    /**
     * @brief Helper function to dispatch <global> opcodes
     *
     * @param members the opcodes of the <global> block
     */
    void handleGlobalOpcodes(const std::vector<Opcode>& members);
    /**
     * @brief Helper function to dispatch <master> opcodes
     *
     * @param members the opcodes of the <master> block
     */
    void handleMasterOpcodes(const std::vector<Opcode>& members);
    /**
     * @brief Helper function to dispatch <group> opcodes
     *
     * @param members the opcodes of the <group> block
     */
    void handleGroupOpcodes(const std::vector<Opcode>& members, const std::vector<Opcode>& masterMembers);
    /**
     * @brief Helper function to dispatch <control> opcodes
     *
     * @param members the opcodes of the <control> block
     */
    void handleControlOpcodes(const std::vector<Opcode>& members);
    /**
     * @brief Helper function to dispatch <effect> opcodes
     *
     * @param members the opcodes of the <effect> block
     */
    void handleEffectOpcodes(const std::vector<Opcode>& members);
    /**
     * @brief Helper function to dispatch <sample> opcodes
     *
     * @param members the opcodes of the <sample> block
     */
    void handleSampleOpcodes(const std::vector<Opcode>& members);
    /**
     * @brief Helper function to merge all the currently active opcodes
     * as set by the successive callbacks and create a new region to store
     * in the instrument.
     *
     * @param regionOpcodes the opcodes that are specific to the region
     */
    void buildRegion(const std::vector<Opcode>& regionOpcodes);

    /**
     * @brief Load the samples and complete the instrument, once the document is
     * parsed.
     */
    void finalize(const Settings& settings);

    Resources& resources_;
    Parser parser_;
    EffectFactory effectFactory_;

    // The instrument that the load is building
    std::unique_ptr<Instrument> building_;
    // Kept apart from the instrument, since a load which fails has some too
    std::vector<std::string> missingFiles_;

    // What the headers read so far define for the next regions
    std::vector<Opcode> globalOpcodes_;
    std::vector<Opcode> masterOpcodes_;
    std::vector<Opcode> groupOpcodes_;
    bool globalOpcodesLogged_ { false };
    bool masterOpcodesLogged_ { false };
    bool groupOpcodesLogged_ { false };
    std::string defaultPath_;
    absl::flat_hash_map<FileId, std::shared_ptr<FileData>> embeddedSamples_;
    // These are more general "groups" than sfz and encapsulates the full hierarchy
    RegionSet* currentSet_ { nullptr };
};

} // namespace sfz
