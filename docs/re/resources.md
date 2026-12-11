# Resource DLLs

The texts of the game are stored in resource DLLs that contain no code: string tables, the
infocards as HTML resources, and the menus and dialogs of the dedicated server. The programs use
the eight resource DLLs of the original game as they are; the solution does not build them. The
texts that the decomp adds are in a ninth DLL of its own, `DecompResources.dll`, which the
solution builds.

## The original's resource DLLs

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

A string id is the index of its DLL times 65536 plus the id inside the DLL. The client keeps the
loaded DLLs in the order of the table (`RegisterIDsResourceModule`, `src/Freelancer/Client/Common/Fonts/IDsStrings.cpp`);
a DLL that fails to load keeps its index with a null handle, so the ids of the DLLs after it stay
the same. A text is looked up with `FindResourceExA` in the string table of the DLL, and an
infocard as a resource of type 23 (`RT_HTML`) with the same id. The server keeps its own list in
the same order (`AddResourceDll`, `src/FLServer/ResourceStrings.cpp`) and installs
`serverresources.dll` as the resource handle of its MFC window.

### Where they come from

The eight DLLs are files of the game installation's `EXE` folder. A game installation that
carries other versions of them, such as those of Jason's Freelancer Patch or Freelancer: HD
Edition, shows that version's texts.

- **Repository build.** The set-up copies the eight DLLs from the `EXE` folder of a Freelancer
  installation into `bin\` (see the README, "Installing and running"). The Debug and DebugASan
  builds copy them from `bin\` into `bin_debug\` and `binasan\` together with the settings files
  (`src/copy_dev_ini.py`); a DLL that is not in `bin\` is skipped.
- **Release archive.** The archive carries none of the eight. Its programs are copied into the
  `EXE` folder of an installation, where the installation's own resource DLLs stay in place.

Two texts of the stock game depend on the version of the DLLs:

- The mission log shows the waypoint hint after the objective of 101 story mission steps,
  because the objective's text in the original's `resources.dll` ends in the placeholder `%M`,
  which the log replaces with the waypoint's text (`FormatFmtStrMadLib`,
  `src/Freelancer/Client/NeuroNet/Missions/NNStoryStar.cpp`); DLLs made from the texts of Jason's
  Freelancer Patch lack the placeholder and show the objective alone.
- The original's DLLs hold the news item with the headline 15263 and the text 15264
  (`resources.dll`) and the bar rumour 131460 (`misctext.dll`); DLLs made from the texts of
  Jason's Freelancer Patch lack these entries. The stock data lists no base for the news item,
  so no base shows it.

When `resources.dll` is not in the program's folder, `freelancer.exe` and `FLServer.exe` end the
start with a message box that names the file, the folder and the set-up step;
`FLServer.exe` does the same for `serverresources.dll`
(`DecompStrings::RequireResourceDll`). The other six DLLs are loaded through `[Resources]`: the
texts of a missing one stay empty, and the client writes the failed load to its log.

## DecompResources.dll

`src/Game/Resources/DecompResources/DecompResources.rc` holds the texts of the decomp's own
features, such as the extra equipment stats, the zone captions, the dealers' reputation message
and the decomp's version in the main menu. The project builds the DLL with no entry point into
`bin\`, `bin_debug\` and `binasan\`. The shared property sheet
`src/Game/Resources/ResourceDll.props` sets the resource compiler to UTF-8 (`rc.exe /c65001`),
so a script holds characters outside ASCII directly.

The DLL is not listed in `[Resources]`: the next free index there, 7, is the one that mods such
as Freelancer: HD Edition give their own resource DLL. The programs load `DecompResources.dll` by name, as a data file, from the
folder of their own exe file at start (`DecompStrings::LoadAtStart`, called by `WinMain` and by
the server's `InitInstance`, which shows one of its texts when a resource DLL is missing).

### The lookup

Each text is a constant in `src/include/Decomp/DecompStrings.h`: its id in the DLL and its
English text. The code shows a text through one function, `DecompStrings::Get`
(`src/Game/Common/Core/DecompStrings.cpp` in `Common.dll`):

```cpp
    swprintf(g_NNTextScratchB, 0x1000,
             DecompStrings::Get(DecompStrings::DEALER_REPUTATION_TOO_LOW),
             (int)(feelingRequired * 100.0f));
```

`Get` returns the DLL's text, or the built-in English text when the DLL is missing, when the
entry is missing or empty, or when the DLL's text has other printf placeholders than the English
one. Placeholders are compared in their order, each from its `%` to its conversion letter;
`%%` is a literal percent sign and no placeholder. A translation with a wrong `%` therefore shows
the English text and never makes the formatting read an argument that is not there. Each text
is looked up once and kept until the process ends. Without the DLL the game shows the same
English texts.

| Id | Constant | Shown |
|---|---|---|
| 1 | `DEALER_REPUTATION_TOO_LOW` | dealer: a good or ship whose required reputation the base does not meet (`[Dealer] show_reputation_requirement`) |
| 2 | `SAVES_FOLDER_FAILED` | error box when the folder of the saved games cannot be set up |
| 3-9 | `STAT_CHARGE_RATE`, `STAT_THRUST_CAPACITY`, `STAT_THRUST_CHARGE_RATE`, `STAT_CRUISE_CHARGE_TIME`, `STAT_CARGO_SCAN_RANGE`, `STAT_REACH_SPEED`, `STAT_HULL_BONUS` | labels of the extra equipment stats (`[Inventory] extra_equipment_stats`) |
| 10-12 | `STAT_UNIT_PER_SECOND`, `STAT_UNIT_SECONDS`, `STAT_NOT_AVAILABLE` | units and the n/a value of those stats |
| 13, 14 | `ZONE_ENTERING`, `ZONE_LEAVING` | arrival caption at a named zone (`[ArrivalText] show_zone_names`) |
| 15 | `MENU_VERSION_SUFFIX` | the decomp's version after the game's in the main menu |
| 16 | `RESOURCE_DLL_MISSING` | message box when a resource DLL of the original is missing |

A new text gets a constant with the next id in `DecompStrings.h` and an entry with the same id
and text in the script.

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

Windows takes the block of the user's display language and otherwise the English one. An id that
the translated block leaves out shows the built-in English text. The translated text keeps the
placeholders of the English one in the same order.
