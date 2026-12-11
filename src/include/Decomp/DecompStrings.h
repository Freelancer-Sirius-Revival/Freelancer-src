// DecompStrings: the English texts a player sees that come from the decomp's own features.
//
// One constant per text, named for its use. The original's resource DLLs stay unchanged; a later
// step moves these texts into a string table of their own.
//
// Decomp-only: no retail counterpart.

#pragma once

namespace DecompStrings
{
    // The dealers' message for a good or ship whose required reputation the base does not meet,
    // with the required reputation from -100 to 100 for %d ([Dealer]
    // show_reputation_requirement).
    inline constexpr wchar_t DEALER_REPUTATION_TOO_LOW[] =
        L"You must be on friendlier terms to purchase this. Required reputation: %d%%.";

    // The error box when the single player login at start fails, which happens when the game
    // cannot create or open the folder of its saved games (ConnectFlow.cpp, LoginToServer).
    inline constexpr wchar_t SAVES_FOLDER_FAILED[] =
        L"The game could not set up the folder for its saved games. Make sure that this folder "
        L"(normally My Games\\Freelancer in your Documents folder) can be written to, then "
        L"start the game again.";

    // The labels and units of the extra equipment stats of the inventory and dealer info cards
    // ([Inventory] extra_equipment_stats, DealerEquipStats.cpp).
    inline constexpr wchar_t STAT_CHARGE_RATE[] = L"Charge Rate:";
    inline constexpr wchar_t STAT_THRUST_CAPACITY[] = L"Thrust Capacity:";
    inline constexpr wchar_t STAT_THRUST_CHARGE_RATE[] = L"Thrust Charge Rate:";
    inline constexpr wchar_t STAT_CRUISE_CHARGE_TIME[] = L"Cruise Charge Time:";
    inline constexpr wchar_t STAT_CARGO_SCAN_RANGE[] = L"Cargo Scan Range:";
    inline constexpr wchar_t STAT_REACH_SPEED[] = L"Reach Speed:";
    inline constexpr wchar_t STAT_HULL_BONUS[] = L"Hull Bonus:";
    inline constexpr wchar_t STAT_UNIT_PER_SECOND[] = L"/s";
    inline constexpr wchar_t STAT_UNIT_SECONDS[] = L" s";
    // The value of an extra stat whose equipment name holds a non-breaking space.
    inline constexpr wchar_t STAT_NOT_AVAILABLE[] = L"n/a";

    // The arrival caption when the player's ship enters or leaves a named zone (a nebula, an
    // asteroid field), with the zone's name for %s ([ArrivalText] show_zone_names).
    inline constexpr wchar_t ZONE_ENTERING[] = L"Entering %s";
    inline constexpr wchar_t ZONE_LEAVING[] = L"Leaving %s";
} // namespace DecompStrings
