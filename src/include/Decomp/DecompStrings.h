// DecompStrings: the texts a player sees that come from the decomp's own features.
//
// Each text has an id in the string table of DecompResources.dll and an English text built into
// the code. Get returns the DLL's text in the language Windows selects for the user. It returns
// the built-in English text when the DLL or the entry is missing, and when the DLL's text has
// other printf placeholders than the English one, so that a wrong '%' in a translation cannot
// read arguments that are not there. The DLL's script is
// src/Game/Resources/DecompResources/DecompResources.rc and uses the ids below.
//
// Common.dll holds the lookup; freelancer.exe and FLServer.exe call LoadAtStart. The original's
// resource DLLs are not involved: the DLL is not part of freelancer.ini's [Resources] list.
//
// Decomp-only: no retail counterpart.

#pragma once

#include "Common/Exports.h"

namespace DecompStrings
{
    // A text of the decomp: its id in DecompResources.dll and its built-in English text.
    struct Text
    {
        unsigned int ID;
        wchar_t const* English;
    };

    // Loads DecompResources.dll as a data file from the folder of the program's exe file. Without
    // it every text is the built-in English one. Called once at start, before the first Get.
    COMMON_API void LoadAtStart();

    // The text to show for text: the DLL's text or text.English (see above). The pointer stays
    // valid until the process ends. Called from the program's main thread only.
    COMMON_API wchar_t const* Get(Text const& text);

    // Whether the file fileName (a resource DLL of the original game) is in the folder of the
    // program's exe file. When it is not, shows RESOURCE_DLL_MISSING in a message box and
    // returns false; the caller then ends the program.
    COMMON_API bool RequireResourceDll(wchar_t const* fileName);

    // The dealers' message for a good or ship whose required reputation the base does not meet,
    // with the required reputation from -100 to 100 for %d ([Dealer]
    // show_reputation_requirement).
    inline constexpr Text DEALER_REPUTATION_TOO_LOW = {
        1, L"You must be on friendlier terms to purchase this. Required reputation: %d%%."};

    // The error box when the single player login at start fails, which happens when the game
    // cannot create or open the folder of its saved games (ConnectFlow.cpp, LoginToServer).
    inline constexpr Text SAVES_FOLDER_FAILED = {
        2, L"The game could not set up the folder for its saved games. Make sure that this folder "
           L"(normally My Games\\Freelancer in your Documents folder) can be written to, then "
           L"start the game again."};

    // The labels and units of the extra equipment stats of the inventory and dealer info cards
    // ([Inventory] extra_equipment_stats, DealerEquipStats.cpp).
    inline constexpr Text STAT_CHARGE_RATE = {3, L"Charge Rate:"};
    inline constexpr Text STAT_THRUST_CAPACITY = {4, L"Thrust Capacity:"};
    inline constexpr Text STAT_THRUST_CHARGE_RATE = {5, L"Thrust Charge Rate:"};
    inline constexpr Text STAT_CRUISE_CHARGE_TIME = {6, L"Cruise Charge Time:"};
    inline constexpr Text STAT_CARGO_SCAN_RANGE = {7, L"Cargo Scan Range:"};
    inline constexpr Text STAT_REACH_SPEED = {8, L"Reach Speed:"};
    inline constexpr Text STAT_HULL_BONUS = {9, L"Hull Bonus:"};
    inline constexpr Text STAT_UNIT_PER_SECOND = {10, L"/s"};
    inline constexpr Text STAT_UNIT_SECONDS = {11, L" s"};
    // The value of an extra stat whose equipment name holds a non-breaking space.
    inline constexpr Text STAT_NOT_AVAILABLE = {12, L"n/a"};

    // The arrival caption when the player's ship enters or leaves a named zone (a nebula, an
    // asteroid field), with the zone's name for %s ([ArrivalText] show_zone_names).
    inline constexpr Text ZONE_ENTERING = {13, L"Entering %s"};
    inline constexpr Text ZONE_LEAVING = {14, L"Leaving %s"};

    // The decomp's version after the game's in the main menu's version line, with
    // DecompVersion::MAJOR, MINOR and PATCH for the three %u (TypeSelect.cpp).
    inline constexpr Text MENU_VERSION_SUFFIX = {15, L" - DECOMP %u.%u.%u"};

    // The message box of RequireResourceDll, with the missing file's name and the program's
    // folder for the two %ls.
    inline constexpr Text RESOURCE_DLL_MISSING = {
        16, L"%ls is missing from the folder %ls.\n\nCopy the eight resource DLLs of Freelancer "
            L"(resources.dll, infocards.dll, misctext.dll, nameresources.dll, equipresources.dll, "
            L"offerbriberesources.dll, misctextinfo2.dll and serverresources.dll) from the EXE "
            L"folder of a Freelancer installation into that folder, then start the program "
            L"again."};

    // The label of the nav map's teleport button ([Developer] nav_map_teleport,
    // NNNavMap.cpp).
    inline constexpr Text NAV_MAP_TELEPORT = {17, L"TELEPORT"};

    // The display mode rows of the options and their tooltips (NNPreferencesOptions.cpp).
    inline constexpr Text WINDOWED = {18, L"WINDOWED"};
    inline constexpr Text WINDOWED_TIP = {19, L"Toggles windowed mode on/off."};
    inline constexpr Text BORDERLESS = {20, L"BORDERLESS FULL SCREEN"};
    inline constexpr Text BORDERLESS_TIP = {
        21, L"Toggles borderless full screen on/off. It uses the desktop resolution."};
} // namespace DecompStrings
