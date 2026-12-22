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
                            "Part of a ship's price the dealer pays for it, scaled by the ship's "
                            "condition.")
            .AtLeast(0.0),
        DecompExtended::Float("Economy", "used_equipment_resale_fraction",
                            &g_UsedEquipmentFraction, 0.3f, DecompExtended::SIDE_MUST_MATCH,
                            "fraction of the price",
                            "Part of the market price a used item of equipment (not a commodity, "
                            "not stackable) sells for, scaled by its health.")
            .AtLeast(0.0),
    };

    inline DecompExtended::Registration s_KeysRegistration(KEYS);
} // namespace Resale
