// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "Region.h"
#include <absl/strings/string_view.h>
#include <absl/types/span.h>
#include <functional>

namespace sfz {

class OpcodeWriter;

/**
 * @brief A region opcode that follows a common pattern, such as setting one
 * field of the region from its value.
 *
 * Region::parseOpcode() reads these opcodes from the table, and
 * Region::generateOpcodes() writes them back from it. The opcodes with their
 * own logic stay in Region::parseOpcode().
 */
struct RegionOpcode {
    //! Canonical name as written in the case labels of Region::parseOpcode(),
    //! with & for the numbers. Aliases are resolved by Opcode::cleanUp().
    absl::string_view name;
    //! Reads the opcode into the region
    std::function<Region::ParseResult(Region&, const Opcode&)> read;
    //! Writes the opcode of the region, unless it has its default value
    std::function<void(const Region&, OpcodeWriter&)> write;
};

/**
 * @brief All the region opcodes of the table, in the order they are written.
 */
absl::Span<const RegionOpcode> regionOpcodes();

/**
 * @brief The region opcode of the table with this letters-only hash, if any.
 */
const RegionOpcode* findRegionOpcode(uint64_t lettersOnlyHash);

} // namespace sfz
