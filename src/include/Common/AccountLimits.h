// The number of characters an account holds, the [Accounts] key of decomp_extended.ini.
//
// The client's character page offers NEW CHARACTER below the limit and the server refuses a new
// character at it, so client and server have to hold the same value. Every module that includes
// this header holds its own copy of the variable and registers it once.
//
// Decomp-only: no retail counterpart.

#pragma once

#include "Common/DecompExtended.h"

namespace Accounts
{
    // The most characters one account holds on a multiplayer server.
    inline int g_MaxCharacters = 5;

    // The upper limit is the most CHARACTERINFO records at their largest that fit the default
    // [Network] max_server_packet_size (102400 bytes, 7 of them for the packet's header, count
    // and trailer). One record is at most 6426 bytes: file name 14 characters, character name
    // 23, multiplayer description 17 ("<date> <time>"), two costumes of eight accessories,
    // 255 equipment lines (the record counts them in one byte: 40 mounted with a hardpoint name
    // of 30 characters, 215 cargo lines) and 18 collision groups (the most of a stock ship).
    inline const DecompExtended::CKey KEYS[] = {
        DecompExtended::Int("Accounts", "max_characters", &g_MaxCharacters, 5,
                          DecompExtended::SIDE_MUST_MATCH, "characters",
                          "Most characters one account holds on a multiplayer server. The server "
                          "sends the whole list in one packet; 15 characters at their largest "
                          "(longest names, 255 equipment and cargo lines) fit the default "
                          "[Network] max_server_packet_size.")
            .Range(1.0, 15.0),
    };

    inline DecompExtended::CRegistration s_KeysRegistration(KEYS);
} // namespace Accounts
