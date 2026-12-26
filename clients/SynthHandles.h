// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have received a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

/**
 * @file
 * @brief Owning pointers for the objects of the C API.
 */

#pragma once

#include "sfizz.h"
#include <memory>

struct SynthDeleter {
    void operator()(sfizz_synth_t* synth) const { sfizz_free(synth); }
    void operator()(sfizz_client_t* client) const { sfizz_delete_client(client); }
    void operator()(char* text) const { sfizz_free_memory(text); }
};

using SynthPtr = std::unique_ptr<sfizz_synth_t, SynthDeleter>;
using ClientPtr = std::unique_ptr<sfizz_client_t, SynthDeleter>;
//! For the strings that the caller has to free, such as the unknown opcodes.
using SynthTextPtr = std::unique_ptr<char, SynthDeleter>;
