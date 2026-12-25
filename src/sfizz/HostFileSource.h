// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "FileSource.h"
#include <memory>

namespace sfz {

class HostFileSource;

/**
 * @brief Make the synth read the files that the host gives through the public
 * API. Each call makes another object, with the same identity for the same
 * @p source, which must not be null.
 */
std::shared_ptr<const FileSource> makeFileSource(std::shared_ptr<HostFileSource> source);

} // namespace sfz
