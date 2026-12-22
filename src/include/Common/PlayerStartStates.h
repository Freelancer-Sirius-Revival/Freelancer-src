// The states the player's ship controls start in, the [Player] keys of decomp_extended.ini.
//
// The ship in Common.dll and the switches of the interface in freelancer.exe start with them. When
// the two differ, a switch shows the opposite of what the ship does. Each module has its own copy
// of the variables.

#pragma once

#include "Common/DecompExtended.h"

namespace PlayerStart
{
    inline bool g_AutoLevel = true;
    inline bool g_LevelCamera = true;

    inline const DecompExtended::Key KEYS[] = {
        DecompExtended::Bool("Player", "auto_level", &g_AutoLevel, true, DecompExtended::SIDE_CLIENT,
                           "The player's ship starts with auto-level on, and the HUD's "
                           "auto-level toggle with it."),
        DecompExtended::Bool("Player", "level_camera", &g_LevelCamera, true,
                           DecompExtended::SIDE_CLIENT,
                           "The player's ship and the chase camera start with the level camera "
                           "on."),
    };

    inline DecompExtended::Registration s_KeysRegistration(KEYS);
} // namespace PlayerStart
