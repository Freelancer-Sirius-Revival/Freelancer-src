// The resale fractions of ships and used equipment.
//
// The client calculates prices with them and the server the worth of a player for its cheat test,
// so both need the same values.

#pragma once

namespace Resale
{
    // Of the price of the ship, before its condition counts.
    inline constexpr float SHIP_FRACTION = 0.5f;
    // Of the market price, before the condition counts. Commodities and stackable items sell at
    // full price.
    inline constexpr float USED_EQUIPMENT_FRACTION = 0.5f;
} // namespace Resale
