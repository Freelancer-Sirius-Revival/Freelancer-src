# Resource DLLs

Freelancer stores localised text, HTML infocards and the dedicated server's menus and dialogs in
eight resource DLLs. These DLLs contain no executable code. The decomp uses the installed
versions unchanged and builds a ninth DLL, `DecompResources.dll`, for its own text. This page
documents how both programs load the DLLs and how to add a string or a translation to
`DecompResources.dll`.

## Original resource DLLs

| DLL | Loaded by | Index | Holds |
|---|---|---|---|
| `resources.dll` | `WinMain` of `freelancer.exe` and `InitInstance` of `FLServer.exe`, by name | 0 | interface texts, messages, mission objectives, news |
| `infocards.dll` | `[Resources]` of `freelancer.ini` | 1 | infocards |
| `misctext.dll` | `[Resources]` | 2 | rumours, mission offers, other texts |
| `nameresources.dll` | `[Resources]` | 3 | names of objects, bases, systems and characters |
| `equipresources.dll` | `[Resources]` | 4 | names and infocards of equipment |
| `offerbriberesources.dll` | `[Resources]` | 5 | random mission offers and bribes |
| `misctextinfo2.dll` | `[Resources]` | 6 | multiplayer interface texts and other texts |
| `serverresources.dll` | `InitInstance` of `FLServer.exe`, by name | - | the menus, dialogs and strings of the server's window |

A string ID combines the DLL index and the resource ID within that DLL
(`index * 65536 + resource ID`). The client registers DLLs in table order
(`RegisterIDsResourceModule`, `src/Freelancer/Client/Common/Fonts/IDsStrings.cpp`).
A failed load leaves a null handle at that index so later IDs stay valid.

The client uses `FindResourceExA` to look up a string or the corresponding infocard
(type 23, `RT_HTML`). The server registers the same DLLs in the same order
(`AddResourceDll`, `src/FLServer/ResourceStrings.cpp`). Its MFC window uses
`serverresources.dll` as its resource handle.

### Resource origins

The decomp uses the eight DLLs of the installed game's `EXE` folder. If a mod such as Jason's
Freelancer Patch or Freelancer: HD Edition replaces them, the game displays the mod's text.

- **Repository build.** Copy the eight DLLs to `bin\` during setup (see "Installing and running"
  in the README). Debug and DebugASan builds run `src/copy_dev_ini.py` to copy the settings and
  available DLLs to `bin_debug\` and `binasan\`. The script skips missing DLLs.
- **Release archive.** Installing the release in `EXE` leaves the eight DLLs in place. The archive
  excludes them.

**Text differences between versions**

- The mission log shows the waypoint hint after the objective of 101 story mission steps,
  because the objective's text in the original's `resources.dll` ends in the placeholder `%M`,
  which the log replaces with the waypoint's text (`FormatFmtStrMadLib`,
  `src/Freelancer/Client/NeuroNet/Missions/NNStoryStar.cpp`). DLLs made from the texts of Jason's
  Freelancer Patch lack the placeholder, so the log shows only the objective.
- The original's DLLs hold the news item with the headline 15263 and the text 15264
  (`resources.dll`) and the bar rumour 131460 (`misctext.dll`); DLLs made from the texts of
  Jason's Freelancer Patch lack these entries. The stock data lists no base for the news item,
  so no base shows it.

If `resources.dll` is missing, both programs stop at startup and display the file name,
expected folder and setup instructions. `FLServer.exe` also requires `serverresources.dll`
(`DecompStrings::RequireResourceDll`). The other six DLLs load through `[Resources]`.
If a DLL fails to load, its text stays blank and the client logs the failure.

## DecompResources.dll

`src/Game/Resources/DecompResources/DecompResources.rc` holds the texts of the decomp's own
features, such as the extra equipment stats, the zone captions, the dealers' reputation message
and the decomp's version in the main menu. The project builds the DLL with no entry point into
`bin\`, `bin_debug\` and `binasan\`. The shared property sheet
`src/Game/Resources/ResourceDll.props` sets the resource compiler to UTF-8 (`rc.exe /c65001`),
so a script holds characters outside ASCII directly.

Mods such as Freelancer: HD Edition use index 7, the next free slot in `[Resources]`.
To keep that slot available, `DecompStrings::LoadAtStart` loads `DecompResources.dll` by name
as a data file from the executable's folder. Both `WinMain` and the server's `InitInstance`
call this function. The server uses one of these strings to report missing resource DLLs.

### Lookup

Each constant in `src/include/Decomp/DecompStrings.h` contains an ID and an English fallback.
Call `DecompStrings::Get` (`src/Game/Common/Core/DecompStrings.cpp` in `Common.dll`) to retrieve a string.

```cpp
    swprintf(g_NNTextScratchB, 0x1000,
             DecompStrings::Get(DecompStrings::DEALER_REPUTATION_TOO_LOW),
             (int)(feelingRequired * 100.0f));
```

`Get` caches each string for the life of the process. It falls back to English if the DLL or entry
is missing, the entry is empty or the translation changes the printf placeholders.

`Get` compares the placeholders in order, each from `%` to its conversion letter (`%%` is a
literal percent sign), so a malformed translation does not read a nonexistent argument.

| ID | Constant | Shown |
|---|---|---|
| 1 | `DEALER_REPUTATION_TOO_LOW` | dealer: a good or ship whose required reputation the base does not meet (`[Dealer] show_reputation_requirement`) |
| 2 | `SAVES_FOLDER_FAILED` | error box when the folder of the saved games cannot be set up |
| 3–9 | `STAT_CHARGE_RATE`, `STAT_THRUST_CAPACITY`, `STAT_THRUST_CHARGE_RATE`, `STAT_CRUISE_CHARGE_TIME`, `STAT_CARGO_SCAN_RANGE`, `STAT_REACH_SPEED`, `STAT_HULL_BONUS` | labels of the extra equipment stats (`[Inventory] extra_equipment_stats`) |
| 10–12 | `STAT_UNIT_PER_SECOND`, `STAT_UNIT_SECONDS`, `STAT_NOT_AVAILABLE` | units and the n/a value of those stats |
| 13, 14 | `ZONE_ENTERING`, `ZONE_LEAVING` | arrival caption at a named zone (`[ArrivalText] show_zone_names`) |
| 15 | `MENU_VERSION_SUFFIX` | the decomp's version after the game's in the main menu |
| 16 | `RESOURCE_DLL_MISSING` | message box when a resource DLL of the original is missing |
| 17 | `NAV_MAP_TELEPORT` | label of the nav map's teleport button (`[Developer] nav_map_teleport`) |

To add a string, assign the next ID in `DecompStrings.h` and add the same ID and text to the resource script.

### Adding a translation

A translation is a further `LANGUAGE` block in `DecompResources.rc` with a string table of the
same ids:

```
LANGUAGE LANG_GERMAN, SUBLANG_GERMAN

STRINGTABLE
{
    13, "Eintritt in %s"
    14, "Austritt aus %s"
}
```

Windows selects the user's display language when available and falls back to English.
Missing IDs use the built-in English text. Keep all placeholders in the same order as in English.
