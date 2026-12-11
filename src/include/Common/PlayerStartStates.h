// The states the player's ship controls start in, the [Player] keys of decomp_extended.ini.
//
// Common.dll starts the player's ship with them (ThrustManager::Init, the IBehaviorManager
// constructor) and freelancer.exe starts its own toggles with them (the HUD flips its copy of
// g_AutoLevel as the auto-level toggle, the third-person camera flips its copy of
// g_LevelCamera as the level-camera toggle); both halves have to start alike or a toggle shows the opposite of what the
// ship does. Every module that includes this header holds its own copy of the variables and
// registers it once.
//
// Decomp-only: no retail counterpart.

#pragma once

#include "Common/DecompExtended.h"

namespace PlayerStart
{
    // Whether the player's ship starts with auto-level on.
    inline bool g_AutoLevel = true;
    // Whether the player's ship starts with the level camera on.
    inline bool g_LevelCamera = true;

    inline const DecompExtended::CKey KEYS[] = {
        DecompExtended::Bool("Player", "auto_level", &g_AutoLevel, true, DecompExtended::SIDE_CLIENT,
                           "The player's ship starts with auto-level on, and the HUD's "
                           "auto-level toggle with it."),
        DecompExtended::Bool("Player", "level_camera", &g_LevelCamera, true,
                           DecompExtended::SIDE_CLIENT,
                           "The player's ship and the chase camera start with the level camera "
                           "on."),
    };

    inline DecompExtended::CRegistration s_KeysRegistration(KEYS);
} // namespace PlayerStart
