// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "HostOptions.h"
#include "utility/Debug.h"

namespace sfz {

AnyHostOption::AnyHostOption(HostOptions& options, absl::string_view path) noexcept
    : path_(path), changed_(options.changed_), bit_(1u << options.count_)
{
    ASSERT(options.count_ < HostOptions::maxOptions);
    options.all_[options.count_++] = this;
}

const AnyHostOption* HostOptions::find(absl::string_view path) const noexcept
{
    for (size_t i = 0; i < count_; ++i) {
        if (all_[i]->path() == path)
            return all_[i];
    }

    return nullptr;
}

AnyHostOption* HostOptions::find(absl::string_view path) noexcept
{
    return const_cast<AnyHostOption*>(static_cast<const HostOptions*>(this)->find(path));
}

} // namespace sfz
