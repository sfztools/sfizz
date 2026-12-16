// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "Opcode.h"
#include "CCMap.h"
#include "Defaults.h"
#include "SfzHelpers.h"
#include <absl/strings/str_cat.h>
#include <absl/strings/string_view.h>
#include <absl/types/optional.h>
#include <vector>

namespace sfz {

/**
 * @brief Collects opcodes, skipping those that keep their default value
 */
class OpcodeWriter {
public:
    explicit OpcodeWriter(std::vector<Opcode>& opcodes)
        : opcodes_(opcodes)
    {
    }

    void text(absl::string_view name, absl::string_view value)
    {
        opcodes_.emplace_back(name, value);
    }

    template <class T>
    void value(absl::string_view name, const OpcodeSpec<T>& spec, T value)
    {
        opcodes_.emplace_back(name, spec.toString(value));
    }

    // Skips the value when it is the default of the spec
    template <class T>
    void changed(absl::string_view name, const OpcodeSpec<T>& spec, T value)
    {
        changed(name, spec, value, static_cast<T>(spec));
    }

    // Skips the value when it is the given default, for specs shared by
    // opcodes with different defaults
    template <class T>
    void changed(absl::string_view name, const OpcodeSpec<T>& spec, T value, T reference)
    {
        if (value != reference)
            this->value(name, spec, value);
    }

    // A field, skipped when it has the default value of the spec
    template <class T, class F>
    void field(absl::string_view name, const OpcodeSpec<T>& spec, const F& value)
    {
        changed(name, spec, static_cast<T>(value));
    }

    // An optional field, skipped when it is not set
    template <class T, class F>
    void field(absl::string_view name, const OpcodeSpec<T>& spec, const absl::optional<F>& value)
    {
        if (value)
            this->value(name, spec, static_cast<T>(*value));
    }

    template <class T>
    void optional(absl::string_view name, const OpcodeSpec<T>& spec, const absl::optional<T>& value)
    {
        if (value)
            this->value(name, spec, *value);
    }

    template <class T, class U>
    void ccMap(absl::string_view prefix, absl::string_view suffix,
        const OpcodeSpec<T>& spec, const CCMap<U>& map, U reference)
    {
        for (const auto& item : map) {
            if (item.data != reference)
                value(absl::StrCat(prefix, item.cc, suffix), spec, static_cast<T>(item.data));
        }
    }

    template <class T>
    void modifierCurveMap(absl::string_view modifierPrefix, absl::string_view curvePrefix,
        const OpcodeSpec<T>& spec, const CCMap<ModifierCurvePair<T>>& map,
        const ModifierCurvePair<T>& reference)
    {
        for (const auto& item : map) {
            if (item.data.modifier != reference.modifier)
                value(absl::StrCat(modifierPrefix, item.cc), spec, item.data.modifier);
            if (item.data.curve != reference.curve)
                value(absl::StrCat(curvePrefix, item.cc), Default::curveCC, item.data.curve);
        }
    }

private:
    std::vector<Opcode>& opcodes_;
};

} // namespace sfz
