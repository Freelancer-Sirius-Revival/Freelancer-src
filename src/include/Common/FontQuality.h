// The quality GDI renders the game's fonts with, the [Fonts] key of decomp_extended.ini.
//
// The interface fonts (freelancer.exe, CFontImp::Init) and the rich-text fonts (common.dll,
// CDeviceTRC::WinFont::BuildRichTextLogFont) put it into their LOGFONT, so both take the same
// value. Every module that includes this header holds its own copy of the variable and registers
// it once.
//
// Decomp-only: no retail counterpart.

#pragma once

#include "Common/DecompExtended.h"

namespace FontQuality
{
    // LOGFONT lfQuality values.
    inline const int QUALITY_SYSTEM = 0;      // DEFAULT_QUALITY: the Windows font smoothing
    inline const int QUALITY_ANTIALIASED = 4; // ANTIALIASED_QUALITY
    inline const int QUALITY_CLEARTYPE = 5;   // CLEARTYPE_QUALITY

    // The lfQuality of every font the game creates.
    inline int g_Quality = QUALITY_ANTIALIASED;

    inline const DecompExtended::CEnumName QUALITY_NAMES[] = {
        {"system", QUALITY_SYSTEM},
        {"antialiased", QUALITY_ANTIALIASED},
        {"cleartype", QUALITY_CLEARTYPE},
    };

    inline const DecompExtended::CKey KEYS[] = {
        DecompExtended::Enum("Fonts", "quality", &g_Quality, QUALITY_ANTIALIASED, QUALITY_NAMES,
                           DecompExtended::SIDE_CLIENT,
                           "Smoothing of the interface and text fonts: antialiased, cleartype, "
                           "or system (the font smoothing Windows is set to)."),
    };

    inline DecompExtended::CRegistration s_KeysRegistration(KEYS);
} // namespace FontQuality
