// The number of characters an account holds, the [Accounts] key of decomp_extended.ini.
//
// The client offers NEW CHARACTER below the limit and the server refuses a new character at it, so
// both need the same value. Each module has its own copy of the variable.

#pragma once

#include "Common/DecompExtended.h"

namespace Accounts
{
    inline int g_MaxCharacters = 5;

    // The upper limit: so many of the largest CHARACTERINFO records (6426 bytes each) fit the
    // default [Network] max_server_packet_size of 102400 bytes. The largest record has names of
    // full length, two costumes with eight accessories, 255 equipment lines, 40 of them mounted,
    // and 18 collision groups.
    inline const DecompExtended::Key KEYS[] = {
        DecompExtended::Int("Accounts", "max_characters", &g_MaxCharacters, 5,
                          DecompExtended::SIDE_MUST_MATCH, "characters",
                          "Maximum characters per multiplayer account. The server "
                          "sends the list in one packet. Even with the longest names "
                          "and 255 equipment and cargo entries each, 15 characters "
                          "fit the default [Network] max_server_packet_size.")
            .Range(1.0, 15.0),
    };

    inline DecompExtended::Registration s_KeysRegistration(KEYS);
} // namespace Accounts
