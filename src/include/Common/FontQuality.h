// The quality GDI renders the game's fonts with, the [Fonts] key of decomp_extended.ini.
//
// The interface fonts (freelancer.exe) and the text fonts (common.dll) use it. Each module has its
// own copy of the variable.

#pragma once

#include "Common/DecompExtended.h"

namespace FontQuality
{
    inline const int QUALITY_SYSTEM = 0;      // DEFAULT_QUALITY, the setting of Windows
    inline const int QUALITY_ANTIALIASED = 4; // ANTIALIASED_QUALITY
    inline const int QUALITY_CLEARTYPE = 5;   // CLEARTYPE_QUALITY

    inline int g_Quality = QUALITY_ANTIALIASED;

    inline const DecompExtended::EnumName QUALITY_NAMES[] = {
        {"system", QUALITY_SYSTEM},
        {"antialiased", QUALITY_ANTIALIASED},
        {"cleartype", QUALITY_CLEARTYPE},
    };

    inline const DecompExtended::Key KEYS[] = {
        DecompExtended::Enum("Fonts", "quality", &g_Quality, QUALITY_ANTIALIASED, QUALITY_NAMES,
                           DecompExtended::SIDE_CLIENT,
                           "Smoothing of interface and text fonts. antialiased or cleartype: "
                           "always this kind. system: font smoothing that is set in Windows."),
    };

    inline DecompExtended::Registration s_KeysRegistration(KEYS);
} // namespace FontQuality
