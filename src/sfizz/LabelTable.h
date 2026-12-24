// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace sfz {

using CCNamePair = std::pair<uint16_t, std::string>;
using NoteNamePair = std::pair<uint8_t, std::string>;

/**
 * @brief Ordered table of integer-keyed labels with fast lookup by key.
 *
 * Preserves insertion order for iteration and export while supporting lookup
 * and in-place overwrite by key.
 */
template <class Key>
class LabelTable {
public:
    using Entry = std::pair<Key, std::string>;

    const std::string* get(int key) const noexcept
    {
        auto it = indexByKey_.find(key);
        return (it == indexByKey_.end()) ? nullptr : &entries_[it->second].second;
    }

    void set(Key key, std::string name)
    {
        auto it = indexByKey_.find(key);
        if (it != indexByKey_.end()) {
            entries_[it->second].second = std::move(name);
            return;
        }

        const size_t index = entries_.size();
        entries_.emplace_back(key, std::move(name));
        indexByKey_[key] = index;
    }

    void clear() noexcept
    {
        entries_.clear();
        indexByKey_.clear();
    }

    const std::vector<Entry>& entries() const noexcept { return entries_; }
    bool empty() const noexcept { return entries_.empty(); }

private:
    std::vector<Entry> entries_;
    std::map<int, size_t> indexByKey_;
};

} // namespace sfz
