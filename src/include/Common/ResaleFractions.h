// The resale fractions of ships and used equipment, the [Economy] keys of decomp_extended.ini.
//
// The client prices a sale with them and the server counts a player's worth with them; the
// server's cheat test compares that worth with the money the player has earned, so client and
// server have to hold the same values. Every module that includes this header holds its own copy
// of the variables and registers it once.
//
// Decomp-only: no retail counterpart.

#pragma once

#include "Common/DecompExtended.h"

namespace Resale
{
    // The part of a ship's price the ship dealer pays for it (before the condition scaling).
    inline float g_ShipFraction = 0.8f;
    // The part of the market price a used item of equipment sells for (before the health
    // scaling).
    inline float g_UsedEquipmentFraction = 0.3f;

    inline const DecompExtended::CKey KEYS[] = {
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

    inline DecompExtended::CRegistration s_KeysRegistration(KEYS);
} // namespace Resale
