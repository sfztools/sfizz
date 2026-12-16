// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "Region.h"
#include "modulations/ModId.h"
#include <absl/strings/string_view.h>
#include <absl/types/span.h>
#include <functional>
#include <string>
#include <vector>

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
    //! Canonical names as written in the case labels of Region::parseOpcode(),
    //! with & for the numbers. Aliases are resolved by Opcode::cleanUp().
    std::vector<std::string> names;
    //! Reads the opcode into the region
    std::function<Region::ParseResult(Region&, const Opcode&)> read;
    //! Writes the opcode of the region, unless it has its default value
    std::function<void(const Region&, OpcodeWriter&)> write;
};

/**
 * @brief A modulation target of the region, set by the `_oncc`, `_curvecc`,
 * `_stepcc` and `_smoothcc` opcodes of its stem, such as `pan_oncc10`.
 */
struct RegionTarget {
    //! The stem, with & for the index of a filter or an EQ, as in `fil&_gain`
    absl::string_view stem;
    ModId id;
    OpcodeSpec<float> spec;
    //! The elements the target is indexed by, if any
    enum Elements { None, Filters, Equalizers } elements { None };
};

/**
 * @brief Resize a list of filters, EQs and the like so that it holds `size`
 * elements, reserving `defaultCapacity` the first time.
 *
 * @return false for a size of 0, which comes from an index of 0 in an
 * opcode name
 */
template <class T>
bool extendIfNecessary(std::vector<T>& vec, unsigned size, unsigned defaultCapacity)
{
    if (size == 0)
        return false;

    if (vec.capacity() == 0)
        vec.reserve(defaultCapacity);

    if (vec.size() < size)
        vec.resize(size);

    return true;
}

/**
 * @brief The modulation target with this id, if it is in the table.
 */
const RegionTarget* findRegionTarget(ModId id);

/**
 * @brief All the region opcodes of the table, in the order they are written.
 */
absl::Span<const RegionOpcode> regionOpcodes();

/**
 * @brief The region opcode of the table with this letters-only hash, if any.
 */
const RegionOpcode* findRegionOpcode(uint64_t lettersOnlyHash);

} // namespace sfz
