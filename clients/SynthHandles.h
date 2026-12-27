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
#include <cstring>
#include <memory>
#include <type_traits>

struct SynthDeleter {
    void operator()(sfizz_synth_t* synth) const { sfizz_free(synth); }
    void operator()(sfizz_client_t* client) const { sfizz_delete_client(client); }
    void operator()(char* text) const { sfizz_free_memory(text); }
};

using SynthPtr = std::unique_ptr<sfizz_synth_t, SynthDeleter>;
using ClientPtr = std::unique_ptr<sfizz_client_t, SynthDeleter>;
//! For the strings that the caller has to free, such as the unknown opcodes.
using SynthTextPtr = std::unique_ptr<char, SynthDeleter>;

//! Ask for something of the last loaded instrument, such as `/key/slots`, on the
//! control thread. Calls `reply(sig, args)` with the answer, if there is one.
template <class F>
void queryInstrument(sfizz_synth_t* synth, const char* path, F&& reply)
{
    using Reply = std::remove_reference_t<F>;
    const ClientPtr client { sfizz_create_client(&reply) };
    sfizz_set_receive_callback(client.get(), [](void* data, int, const char*, const char* sig, const sfizz_arg_t* args) {
        (*static_cast<Reply*>(data))(sig, args);
    });
    sfizz_query_instrument(synth, client.get(), path);
}

//! Read a count of the last loaded instrument, such as `/num_groups`, on the
//! control thread.
inline int queryInstrumentCount(sfizz_synth_t* synth, const char* path)
{
    int count = 0;
    queryInstrument(synth, path, [&count](const char* sig, const sfizz_arg_t* args) {
        if (std::strcmp(sig, "i") == 0)
            count = args[0].i;
        else if (std::strcmp(sig, "h") == 0)
            count = static_cast<int>(args[0].h);
    });
    return count;
}
