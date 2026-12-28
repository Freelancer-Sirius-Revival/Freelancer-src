// The resale fractions of ships and used equipment, the [Economy] keys of decomp_extended.ini.
//
// The client calculates prices with them and the server the worth of a player for its cheat test,
// so both need the same values. Each module has its own copy of the variables.

#pragma once

#include "Common/DecompExtended.h"

namespace Resale
{
    // Of the price of the ship, before its condition counts.
    inline float g_ShipFraction = 0.8f;
    // Of the market price, before the condition counts.
    inline float g_UsedEquipmentFraction = 0.3f;

    inline const DecompExtended::Key KEYS[] = {
        DecompExtended::Float("Economy", "ship_resale_fraction", &g_ShipFraction, 0.8f,
                            DecompExtended::SIDE_MUST_MATCH, "fraction of the price",
                            "Part of the ship price that a dealer pays for the ship of a player. "
                            "Damage lowers it further.")
            .AtLeast(0.0),
        DecompExtended::Float("Economy", "used_equipment_resale_fraction",
                            &g_UsedEquipmentFraction, 0.3f, DecompExtended::SIDE_MUST_MATCH,
                            "fraction of the price",
                            "Part of the market price that a dealer pays for used equipment. Used "
                            "is what the player had before the dealer window opened. Damage "
                            "lowers the price further. Commodities and stackable items sell at "
                            "full price.")
            .AtLeast(0.0),
    };

    inline DecompExtended::Registration s_KeysRegistration(KEYS);
} // namespace Resale
