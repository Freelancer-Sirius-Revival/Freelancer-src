# Client configuration: key map, preferences, performance options, startup, fonts, cursors, cameras

This page documents the client files for key bindings (`KeyMap.ini`, `UserKeyMap.ini`), the Options screen rows (`keylist.ini`, `optlist.ini`), player preferences (`PerfOptions.ini`), the client keys of `Freelancer.ini`, fonts, mouse cursors, cameras and the intro screen. See [window and HUD settings](client-ui-config-windows.md) and [sound and effect tables](client-audio-misc.md) for related files.

## File locations and loading order

[INIReader](parsers.md) accepts text and binary (BINI) files. Section and key names are case-insensitive unless stated otherwise. `PerfOptions.ini` option names are case-sensitive.

* A *number* uses `GetValueFloat`. An *int* uses `GetValueInt`, which drops the fractional part.
* For *bool* keys in text files use `true`, `false`, `1` or `0`. For *flags* use numbers only. A non-zero value enables a flag.

* [`GetFileSysPath`](../../src/Game/Common/Core/CmnMisc.cpp#L945) resolves relative data files against `[Freelancer] data path` in [Freelancer.ini](#4-freelancerini-client-keys), normally `..\Data`.
* [`GetUserDataPath`](../../src/Game/Common/Core/CmnMisc.cpp#L1008) creates the user directory for preferences, key bindings and saves. It defaults to `<Documents>\My Games\Freelancer`. See [`[Paths]`](decomp_extended.md#paths) to change it.

| File | Location | Read by | Section |
|---|---|---|---|
| `Freelancer.ini` | current directory | [Config.cpp](../../src/Freelancer/Client/Core/Config.cpp), [LoginMgr.cpp](../../src/Freelancer/Client/Network/LoginMgr.cpp), [DataConfigProgress.cpp](../../src/Freelancer/Client/Core/DataConfigProgress.cpp) | 4 |
| `interface\KeyMap.ini` | relative to Data | `LoadKeyMapINI` | 1 |
| `UserKeyMap.ini` | user directory | `LoadUserKeyMapINI` / `SaveUserKeyMapINI` | 1 |
| `../Data/interface/keylist.ini`, `../Data/interface/optlist.ini` | relative to the **current directory** | `CNNPreferences` | 2 |
| `PerfOptions.ini` | user directory | `LoadPerfOptions` / `SavePerfOptions` | 3 |
| files named by `[Data]` `fonts`, `rich_fonts` | relative to Data | `LoadFonts`, `LoadRichFontsFromINI` | 5 |
| `mouse.ini` | relative to Data | `MouseInitCursors` | 6 |
| `cameras.ini`, per-ship cockpit `.ini` | relative to Data | `CSpaceApp::LoadCamerasINI`, four camera loaders | 7 |
| `[Data] intro` file | relative to Data | `LoadIntroConfigFromINI` | 8 |

---

## 1. Key map

The key map is two files with the same format: the base map `interface\KeyMap.ini` (shipped, defines every command and its default keys) and the user map `UserKeyMap.ini` (written by the in-game Key page, replaces the key bindings of the base map). Sources: [KeyMap.cpp](../../src/Freelancer/Client/Interface/KeyMap.cpp), constants in [KeyMap.h](../../src/Freelancer/Client/Interface/KeyMap.h), name table [KeyMapNicknames.inc](../../src/Freelancer/Client/Interface/KeyMapNicknames.inc).

Loading order ([KeyMap.cpp:525](../../src/Freelancer/Client/Interface/KeyMap.cpp#L525)): on the first request for an accelerator group the base map is loaded with `fatal = true` (a missing base map is a fatal error, the only reader in the client that passes `fatal = true`), then the user map is loaded on top of it. Group names requested by the code: `IDR_ALWAYS_PRESENT`, `IDR_COCKPIT`, `IDR_SPACE` (string literals in `Main.cpp`, `GameCam.cpp`, `SpaceApp.cpp`).

### 1.1 Header line

The **first section header** of both files must be exactly `[KeyMap=1.1]` (the version is part of the section name).

* Base map: a missing or different first header logs `KeyMap file (...) is not version 1.1` and loading **continues** ([KeyMap.cpp:252](../../src/Freelancer/Client/Interface/KeyMap.cpp#L252)).
* User map: without the exact first header the file is ignored (load returns 0, nothing changes) ([KeyMap.cpp:309](../../src/Freelancer/Client/Interface/KeyMap.cpp#L309)).

### 1.2 `[KeyCmd]` (repeated section)

One command with its key bindings. Every `[KeyCmd]` section of the base map is appended; sections are never merged.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `nickname` | string | none | Command name, one of the 204 names in the [nickname table](#13-nickname-table) (case-insensitive, first match wins). A name that is not in the table resolves to `USER_NONE` and the **whole section is dropped**. A section without `nickname` is dropped as well. | [KeyMap.cpp:155](../../src/Freelancer/Client/Interface/KeyMap.cpp#L155) |
| `ids_name` | number -> int | `0` | String-resource id of the command's label on the Key page. `0` = no label (the row then shows an empty caption). Not validated. | [KeyMap.cpp:162](../../src/Freelancer/Client/Interface/KeyMap.cpp#L162) |
| `ids_info` | number -> int | `0` | String-resource id of the help text. Not validated. | [KeyMap.cpp:167](../../src/Freelancer/Client/Interface/KeyMap.cpp#L167) |
| `state` | comma list of words | `keydown` | Which key events trigger the command. Words (case-insensitive): `keydown`, `keyup`, `repeat`, `shift_ignore`. They are OR-ed together; unknown words add nothing; an empty value or a result of zero means `keydown`. `repeat` is required for auto-repeat key-downs to fire; `shift_ignore` makes the command match whatever modifier keys are held. | [KeyMap.cpp:171](../../src/Freelancer/Client/Interface/KeyMap.cpp#L171), [KeyMap.cpp:220](../../src/Freelancer/Client/Interface/KeyMap.cpp#L220) |
| `key` | **repeated**; see key syntax below | none | Adds one binding to the command, in file order. Bindings that fail to parse are skipped silently. A command can hold any number of bindings from a file; the in-game Key page shows the first two (primary and alternate) and refuses to add a third. | [KeyMap.cpp:198](../../src/Freelancer/Client/Interface/KeyMap.cpp#L198) |

Commands with the same nickname may appear several times; lookups by nickname use the **first** one.

#### Key value syntax (`key = <code>[, <modifier>]`)

Parsed by `ParseKeyValue` ([KeyMap.cpp:93](../../src/Freelancer/Client/Interface/KeyMap.cpp#L93)); the same parser is used for the user map.

| Form of the first parameter | Result |
|---|---|
| `"c` (a double quote followed by one character) | virtual-key code = character code of the second character, **not** converted to upper case (so `"a` is code 97, not `A`) |
| starts with `0` (`0x41`, `041`, `0`) | parsed as **hexadecimal** with `sscanf("%X")`; a parse failure drops the binding |
| anything else | decimal integer (`MsvcrtAtoi`); a value outside `-8 ... 255` only logs `invalid KeyMap key value`, and the binding is still stored |

Codes `0 ... 255` are Windows virtual-key codes. Negative codes are mouse events: `-1` ... `-8` = mouse button index 0 ... 7, `-9` = mouse-wheel notch ([Mouse.cpp:336](../../src/Freelancer/Client/Common/Mouse.cpp#L336), [KeyMap.cpp:827](../../src/Freelancer/Client/Interface/KeyMap.cpp#L827)).

Modifiers are optional. The parser accepts any word beginning with `shift`, `control` or `alt`, ignoring case. Only the last modifier counts. For example, `key = 13,SHIFT,ALT` binds Alt+Enter. An unknown modifier such as `ctrl` invalidates the entire binding. Unless `shift_ignore` applies, the current modifiers must match the binding exactly (Shift = 1, Control = 4, Alt = `0x10`).

### 1.3 Nickname table

`[KeyCmd] nickname` values (index = internal id; `USER_NONE` = 0 means "unknown"):

```
USER_NONE, USER_KEY, USER_CHAR, USER_BUTTON, USER_WHEEL, USER_MOVE, USER_BUTTON0, USER_BUTTON1, USER_BUTTON2,
USER_BUTTON3, USER_BUTTON4, USER_BUTTON5, USER_BUTTON6, USER_BUTTON7, USER_EVENTS, USER_CANCEL,
USER_STACKABLE_CANCEL, USER_ENTER, USER_NO, USER_YES, USER_PAUSE, USER_RESET, USER_SAVE_GAME,
USER_FULLSCREEN, USER_USE_ITEM, USER_ACTIVATE_ITEM, USER_NEXT_ITEM, USER_PREV_ITEM, USER_SET_TARGET,
USER_NEXT_TARGET, USER_PREV_TARGET, USER_NEXT_WEAPON_SUBTARGET, USER_PREV_WEAPON_SUBTARGET,
USER_NEXT_SUBTARGET, USER_PREV_SUBTARGET, USER_CLEAR_TARGET, USER_NEXT_ENEMY, USER_PREV_ENEMY,
USER_CLOSEST_ENEMY, USER_ZOOM_IN, USER_ZOOM_OUT, USER_ZOOM_TOGGLE, USER_X_ROTATE, USER_X_UNROTATE,
USER_Y_ROTATE, USER_Y_UNROTATE, USER_Z_ROTATE, USER_Z_UNROTATE, USER_VIEW_RESET, USER_COCKPIT_CAMERA_MODE,
USER_LOOK_ROTATE_CAMERA_LEFT, USER_LOOK_ROTATE_CAMERA_RIGHT, USER_LOOK_ROTATE_CAMERA_UP,
USER_LOOK_ROTATE_CAMERA_DOWN, USER_LOOK_ROTATE_CAMERA_RESET, USER_CHASE_CAMERA_MODE,
USER_REARVIEW_CAMERA_MODE, USER_REARVIEW_CAMERA_MODE_OFF, USER_AFTERBURN, USER_AFTERBURN_OFF,
USER_AFTERBURN_ON, USER_TOGGLE_AUTO_AVOIDANCE, USER_TOGGLE_AUTO_LEVEL, USER_TOGGLE_LEVEL_CAMERA, USER_WARP,
USER_ENGINE_TOGGLE, USER_SET_THROTTLE, USER_INC_THROTTLE, USER_DEC_THROTTLE, USER_CRUISE, USER_THROTTLE_0,
USER_THROTTLE_10, USER_THROTTLE_20, USER_THROTTLE_25, USER_THROTTLE_30, USER_THROTTLE_40, USER_THROTTLE_50,
USER_THROTTLE_60, USER_THROTTLE_70, USER_THROTTLE_75, USER_THROTTLE_80, USER_THROTTLE_90, USER_THROTTLE_100,
USER_RADAR, USER_CONTACT_LIST, USER_RADAR_ZOOM, USER_SWITCH_TO_PLAYER_SHIP, USER_SWITCH_TO_WEAPON_LIST,
USER_SWITCH_TO_TARGET, USER_FORMATION_LIST, USER_RADAR_ZOOM_IN, USER_RADAR_ZOOM_OUT, USER_RADIO, USER_CHAT,
USER_STATUS, USER_TARGET, USER_STATUS_MODE, USER_TOGGLE_MAINFRAME, USER_NN, USER_NAV_MAP, USER_NAVMAP,
USER_PLAYER_STATS, USER_INVENTORY, USER_STORY_STAR, USER_CHAT_WINDOW, USER_GROUP_WINDOW, USER_HELP,
USER_INVENTORY_CLOSE, NN_TOGGLE_OPEN, USER_MINIMIZE_HUD, USER_DISPLAY_LAST_OBJECTIVE, USER_COLLECT_LOOT,
USER_ACTIONS, USER_MANEUVER, USER_SET_MANEUVER_DIRECTION, USER_MANEUVER_WINDOW, USER_MANEUVER_TRAIL,
USER_MANEUVER_AFTERBURNER, USER_MANEUVER_EVADE, USER_MANEUVER_ENGINEKILL, USER_MANEUVER_BRAKE_REVERSE,
USER_MANEUVER_DOCK, USER_MANEUVER_GOTO, USER_MANEUVER_FACE, USER_MANEUVER_CRUISE, USER_MANEUVER_TRADE_LANE,
USER_MANEUVER_DRASTIC_EVADE, USER_MANEUVER_FORMATION, USER_MANEUVER_STRAFE, USER_MANEUVER_TRAIL_CLOSER,
USER_MANEUVER_TRAIL_FARTHER, USER_MANEUVER_CORKSCREW_EVADE, USER_MANEUVER_SLIDE_EVADE,
USER_MANEUVER_SLIDE_EVADE_LEFT, USER_MANEUVER_SLIDE_EVADE_RIGHT, USER_MANEUVER_SLIDE_EVADE_UP,
USER_MANEUVER_SLIDE_EVADE_DOWN, USER_ACTIVATE_MANEUVER, USER_SCAN_CARGO, USER_TRACTOR_BEAM, USER_JAMMER,
USER_STEALTH, USER_CLOAK, USER_REPAIR_HEALTH, USER_REPAIR_SHIELD, USER_WEAPON_GROUP1, USER_WEAPON_GROUP2,
USER_WEAPON_GROUP3, USER_WEAPON_GROUP4, USER_WEAPON_GROUP5, USER_WEAPON_GROUP6, USER_TOGGLE_WEAPON1,
USER_TOGGLE_WEAPON2, USER_TOGGLE_WEAPON3, USER_TOGGLE_WEAPON4, USER_TOGGLE_WEAPON5, USER_TOGGLE_WEAPON6,
USER_TOGGLE_WEAPON7, USER_TOGGLE_WEAPON8, USER_TOGGLE_WEAPON9, USER_TOGGLE_WEAPON10, USER_FIRE_WEAPON1,
USER_FIRE_WEAPON2, USER_FIRE_WEAPON3, USER_FIRE_WEAPON4, USER_FIRE_WEAPON5, USER_FIRE_WEAPON6,
USER_FIRE_WEAPON7, USER_FIRE_WEAPON8, USER_FIRE_WEAPON9, USER_FIRE_WEAPON10, USER_FIRE_WEAPON_GROUP1,
USER_FIRE_WEAPON_GROUP2, USER_FIRE_WEAPON_GROUP3, USER_FIRE_WEAPON_GROUP4, USER_FIRE_WEAPON_GROUP5,
USER_FIRE_WEAPON_GROUP6, USER_ASSIGN_WEAPON_GROUP1, USER_ASSIGN_WEAPON_GROUP2, USER_ASSIGN_WEAPON_GROUP3,
USER_ASSIGN_WEAPON_GROUP4, USER_ASSIGN_WEAPON_GROUP5, USER_ASSIGN_WEAPON_GROUP6, USER_REMAPPABLE_LEFT,
USER_REMAPPABLE_RIGHT, USER_REMAPPABLE_UP, USER_REMAPPABLE_DOWN, USER_FIRE_FORWARD, USER_LAUNCH_MISSILES,
USER_LAUNCH_MINES, USER_LAUNCH_COUNTERMEASURES, USER_AUTO_TURRET, USER_LAUNCH_TORPEDOS,
USER_LAUNCH_CRUISE_DISRUPTORS, USER_TURN, USER_NEXT_OBJECT, USER_PREV_OBJECT, USER_EXIT_GAME,
USER_MANEUVER_FREE_FLIGHT, USER_FIRE_WEAPONS, USER_TURN_SHIP, USER_GROUP_INVITE, USER_TRADE_REQUEST,
USER_SCREEN_SHOT
```

### 1.4 `[KeyMap]` (repeated section, base map only)

Defines an *accelerator group*: a named set of commands that is switched on and off as a unit (see the group names in the loading paragraph). The user map has no `[KeyMap]` sections (any that appear are ignored).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `nickname` | string (whole value) | empty | Group name, looked up case-insensitively by the code. The first group with a matching name is used. | [KeyMap.cpp:279](../../src/Freelancer/Client/Interface/KeyMap.cpp#L279) |
| `key` | **repeated**, string | none | **A `[KeyCmd]` nickname, not a key code.** Adds that command (the first `[KeyCmd]` with this nickname) to the group; unknown names are ignored. A group registered later is consulted before older ones. | [KeyMap.cpp:283](../../src/Freelancer/Client/Interface/KeyMap.cpp#L283) |

### 1.5 `UserKeyMap.ini` (user directory)

Written by `SaveUserKeyMapINI` ([KeyMap.cpp:347](../../src/Freelancer/Client/Interface/KeyMap.cpp#L347)) when the player confirms the Key page; file name is `<user directory>/UserKeyMap.ini` ([KeyMap.cpp:407](../../src/Freelancer/Client/Interface/KeyMap.cpp#L407)). Layout produced by the game:

```ini
; Freelancer - User Key Commands

[KeyMap=1.1]

[KeyCmd]
nickname = USER_FULLSCREEN
key = 13,ALT

[KeyCmd]
nickname = USER_PAUSE
key = 19
```

Only commands that still have at least one binding are written, and `key` is always written as a decimal code with an optional `,SHIFT`, `,CONTROL` or `,ALT` suffix. When the game reads the file back (`LoadUserKeyMapINI`, [KeyMap.cpp:298](../../src/Freelancer/Client/Interface/KeyMap.cpp#L298)):

| Key | Type | Meaning | Source |
|---|---|---|---|
| `[KeyCmd]` / `nickname` | string | Selects the existing command with this nickname (first match). If the name is unknown, no command is selected and the `key` lines of that section are ignored. A later `nickname` in the same section re-selects. | [KeyMap.cpp:327](../../src/Freelancer/Client/Interface/KeyMap.cpp#L327) |
| `[KeyCmd]` / `key` (repeated) | see key syntax | Appended to the selected command. `ids_name`, `ids_info` and `state` are **not read** from the user map. | [KeyMap.cpp:331](../../src/Freelancer/Client/Interface/KeyMap.cpp#L331) |

When the first header of `UserKeyMap.ini` is `[KeyMap=1.1]`, the loader clears all base-map bindings before reading the commands, so every command the file omits is unbound (a file with only the header clears every binding). A missing file or a different first header leaves the base map unchanged.

On the Key page, *Defaults* reads the base file as a user map. *Cancel* reloads the user file, falling back to the base map if the file has no `[KeyCmd]` sections ([NNPreferences.cpp:768](../../src/Freelancer/Client/NeuroNet/NNPreferences.cpp#L768)).

The Key page does not bind virtual-key codes `0x10` Shift, `0x11` Ctrl, `0x12` Alt, `0x1B` Esc, `0x70` F1, `0x5B`/`0x5C` Windows keys and `-1` (mouse button index 0). The loader does not check these codes, so a hand-edited file can bind them ([NNPreferences.cpp:72](../../src/Freelancer/Client/NeuroNet/NNPreferences.cpp#L72)).

---

## 2. Options screen definition: `keylist.ini` and `optlist.ini`

Both files describe the rows of the in-game Options screen (class `CNNPreferences`). Both paths are hard-coded as `../Data/interface/keylist.ini` and `../Data/interface/optlist.ini`, relative to the **current directory**, and do not follow `data path` ([NNPreferences.cpp:76](../../src/Freelancer/Client/NeuroNet/NNPreferences.cpp#L76), [NNPreferences.cpp:1948](../../src/Freelancer/Client/NeuroNet/NNPreferences.cpp#L1948)). A file that cannot be opened logs `Could not open` and leaves the page empty.

### 2.1 `keylist.ini`

Read by `CNNPreferences::LoadKeyList` ([NNPreferences.cpp:1476](../../src/Freelancer/Client/NeuroNet/NNPreferences.cpp#L1476)): the three row lists are cleared, then the file is read.

| Section | Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `[Group]` | `group_num` | int | `-1` | Group slot the following rows belong to. The group captions have the slots `0 ... 2` (out-of-range group indices are guarded; see [deviations.md](../deviations.md#all-modules-guards-against-faults-the-original-also-has)). Group `1` gets a fixed caption row first. | [NNPreferences.cpp:1496](../../src/Freelancer/Client/NeuroNet/NNPreferences.cpp#L1496) |
| `[Group]` | `name` | int | none | String-resource id of the group's tab caption, stored in the slot given by `group_num` (so `group_num` must come first; a `name` before it, or with a group number outside `0 ... 2`, is ignored). | [NNPreferences.cpp:1498](../../src/Freelancer/Client/NeuroNet/NNPreferences.cpp#L1498) |
| `[Key]` (repeated, one row each) | `id` | string | `-1` | A `[KeyCmd]` nickname from the key map, or the text `-1` for an empty spacer row. A name not found in the key map leaves the row empty. The row is added to the group set by the most recent `[Group]`. | [NNPreferences.cpp:1529](../../src/Freelancer/Client/NeuroNet/NNPreferences.cpp#L1529) |
| `[Key]` | `name` | int | none | Read and discarded (the label comes from the key map's `ids_name`). | [NNPreferences.cpp:1543](../../src/Freelancer/Client/NeuroNet/NNPreferences.cpp#L1543) |

Rows are only added when the group number is `0 ... 3`. The row of the command with internal id `0x14` (`USER_PAUSE`) is shown non-editable when it has a label (see `AddKeyRow`, [NNPreferences.cpp:1555](../../src/Freelancer/Client/NeuroNet/NNPreferences.cpp#L1555)).

### 2.2 `optlist.ini`

Read by `CNNPreferences::LoadOptList` ([NNPreferences.cpp:1787](../../src/Freelancer/Client/NeuroNet/NNPreferences.cpp#L1787)); also read once in "seed mode" on a first run to compute default performance settings (`SeedGraphicsDefaults`, [NNPreferences.cpp:1995](../../src/Freelancer/Client/NeuroNet/NNPreferences.cpp#L1995)). Three sections, each a list of `option` lines:

| Section | Page |
|---|---|
| `[Interface]` | Interface page |
| `[Video]` | Video page |
| `[Audio]` | Audio page |

Each section is padded with blank rows to 15 rows when it has 14 or fewer `option` lines; a page shows 14 rows. Keys other than `option` are ignored.

`option` (repeated, one row each) takes **positional** parameters ([NNPreferences.cpp:1719](../../src/Freelancer/Client/NeuroNet/NNPreferences.cpp#L1719)):

| Param | Type | Default | Meaning / allowed values |
|---|---|---|---|
| 0 | int | `-1` | String-resource id of the row caption. The loader also matches it against the *IDS* column of the [performance options table](#32-performance-option-keys) to select the option the row sets. Two ids are special: `0x536` (screen resolution selector) and `0x767` (graphics preset slider). |
| 1 | int | `-1` | String-resource id of the rollover help text. |
| 2 | int | `-1` | Default value of the row (`-1` = none). Its meaning depends on the row: for a slider it is a percentage (`0 ... 100`); for a toggle it is on when `> 0.999` (the stock file uses both `1` and `100`); for the difficulty row (`0x57f`) it is the step index `0 ... 3` (the option value is `step * 0.5`). Not validated. The first-run seeding walk stores `Default * 0.01` in the matching performance option whatever the kind, and the row cascade of the same call overwrites it through the row's own setter (see [First-run seeding](#33-first-run-seeding)). |
| 3 | bool | `0` | `1` = slider, `0` = on/off toggle. |
| 4 | bool | `0` | `1` = the row is greyed out while the options screen is opened in flight ("not changeable in game"). |
| 5 | int | `-1` | Preset range lower bound (only used for rows driven by the graphics preset, id `0x767`). |
| 6 | int | `-1` | Preset range upper bound. |

A line with a **single** parameter is a section header row (caption only). Parameters 5 and 6 are read only when the line has more than five parameters. Preset behaviour ([NNPreferences.cpp:2079](../../src/Freelancer/Client/NeuroNet/NNPreferences.cpp#L2079)): for a row with a preset range, a slider is set to `0` when the preset value is `<= min`, to `100` when `>= max`, and linearly in between; a toggle is switched on when `min <= value <= max`.

---

## 3. `PerfOptions.ini` (user directory)

Stores the player's graphics, sound and gameplay-comfort settings. Read once at engine start (`LoadPerfOptions`, [PerfOptions.cpp:480](../../src/Freelancer/Client/Core/PerfOptions.cpp#L480), called from [EngineInit.cpp:400](../../src/Freelancer/Client/Core/EngineInit.cpp#L400)) and rewritten by `SavePerfOptions` ([PerfOptions.cpp:588](../../src/Freelancer/Client/Core/PerfOptions.cpp#L588)) at startup and whenever the Options screen is left or confirmed. Path: `<user directory>\PerfOptions.ini`.

If any of these checks fail, the client discards the entire file and recalculates defaults from `optlist.ini` and the hardware probe.

* The file must open successfully.
* `[PerfVersion]` must precede `[PerfOptions]` and specify `version` of at least `5.0`.
* All recognised values in `[PerfOptions]` must be non-negative.
* `[PerfCount] count` must match the number of **recognised** entries in `[PerfOptions]`. The count section can appear anywhere in the file.

The following example abbreviates the list of options.

```ini
[PerfVersion]
version=5
SkipMachineWarnings=FALSE

[PerfCount]
count=36

[PerfOptions]
mouse_speed = 0.28
audio_music = 0.80
; ... all 36 options ...

[Display]
size= 1024, 768
color_bpp= 32
depth_bpp= 24
```

### 3.1 Sections

| Section | Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `[PerfVersion]` | `version` | number | unset (= rejected) | File format version; accepted when `>= 5`. The game writes `5`. | [PerfOptions.cpp:511](../../src/Freelancer/Client/Core/PerfOptions.cpp#L511) |
| `[PerfVersion]` | `SkipMachineWarnings` | bool | `false` | `true`/`1`/`false`/`0`. `true` suppresses the low-machine-specification warning dialog at startup. The game writes `TRUE`/`FALSE`. | [PerfOptions.cpp:513](../../src/Freelancer/Client/Core/PerfOptions.cpp#L513) |
| `[PerfCount]` | `count` | number -> int | `0` | Must equal the number of recognised option keys in `[PerfOptions]` (the game writes 36). | [PerfOptions.cpp:524](../../src/Freelancer/Client/Core/PerfOptions.cpp#L524) |
| `[PerfOptions]` | one key per option (below) | number | `0` until applied | One floating-point value per option, normally `0.0 ... 1.0`. **Option names are matched case-sensitively** and exactly. Unknown names are ignored and not counted. A negative value rejects the file. Repeated keys: each recognised occurrence counts towards `count`; the last value wins. Upper bounds are not validated. | [PerfOptions.cpp:540](../../src/Freelancer/Client/Core/PerfOptions.cpp#L540) |
| `[Display]` | `size` | int, int | `0, 0` (auto) | Window client area or fullscreen width and height in pixels, two comma-separated parameters. Used at startup as written, whether or not the Options screen lists it. Missing or `0, 0`: a fullscreen start uses the desktop resolution when the desktop is at least 800×600 and at least as wide as 4:3 and the device has more than 16 MB of video memory, otherwise 1024×768 or 800×600. | [PerfOptions.cpp:560](../../src/Freelancer/Client/Core/PerfOptions.cpp#L560) |
| `[Display]` | `color_bpp` | int | `-1` | Colour depth in bits (the game writes `16`/`32`); `-1` = automatic. Not validated. | [PerfOptions.cpp:565](../../src/Freelancer/Client/Core/PerfOptions.cpp#L565) |
| `[Display]` | `depth_bpp` | int | `-1` | Depth-buffer bits; `-1` = automatic. Not validated. | [PerfOptions.cpp:567](../../src/Freelancer/Client/Core/PerfOptions.cpp#L567) |

The defaults of `[Display]` are the values `InitializeEngine` sets before loading ([EngineInit.cpp:390](../../src/Freelancer/Client/Core/EngineInit.cpp#L390)). Command-line display switches are applied after the file ([Config.cpp:182](../../src/Freelancer/Client/Core/Config.cpp#L182)).

### 3.2 Performance option keys

The `IDS` column is the string-resource id that `optlist.ini` rows use to refer to the option (`0` = no Options-screen row). "Applied by" describes what the value does as implemented; the registry is [PerfOptions.cpp:316](../../src/Freelancer/Client/Core/PerfOptions.cpp#L316). Written back only for options that have been applied at least once; written with two decimals (`name = 0.50`).

| Key | IDS | Applied by / meaning |
|---|---|---|
| `mouse_speed` | 0x5dd | Clamped to `0 ... 1`, mouse speed factor `v * 1.75 + 0.25` ([Mouse.cpp:1458](../../src/Freelancer/Client/Common/Mouse.cpp#L1458)) |
| `gamma_ramp` | 0x534 | Values `>= 0`: render gamma = `v + 1.0`; negative values do nothing ([RenderMgr.cpp:404](../../src/Freelancer/Client/Core/RenderMgr.cpp#L404)) |
| `DitherControl` | 0x67f | Dithering on when `v >= 0.3` ([RenderMgr.cpp:414](../../src/Freelancer/Client/Core/RenderMgr.cpp#L414)) |
| `MipFilterControlCallback` | - | The original client forces point filtering. The decomp ignores this option and uses `[Graphics] texture_mip_filter` ([RenderMgr.cpp:423](../../src/Freelancer/Client/Core/RenderMgr.cpp#L423)) |
| `TurnSensitivity` | 0x614 | Passed to the player ship's behaviour manager (`set_turn_sensitivity`) ([PerfOptions.cpp:196](../../src/Freelancer/Client/Core/PerfOptions.cpp#L196)), which clamps it to `0 ... 0.9`. The face, goto, trail and formation behaviours divide their steering input by `1 - v` before clamping it to `+/-1`, so a higher value turns at full rate for smaller heading errors (`FaceBehavior`) |
| `generic_effect_perf` | 0x5cb | Stored as `1.0 - v`; effect types whose `priority` is `>=` this level are drawn (see `[EffectType]` in [client-audio-misc.md](client-audio-misc.md#4-effect-types-and-lod-effecttype-effectlod)) |
| `Nebula` | 0x57d | Nebula detail `0 ... 1` (`NebulaApplyGlobalDetail`, [NebulaEffect.cpp](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp)): forces a camera cut and rebuilds every nebula's exterior bits and cloud puffs and the planetary ring clouds. Lower values make fewer, smaller and fainter bits (0.35 times the count at 0) and halve the puff count at 0 |
| `SunEffect` | 0x5ca | `min(1, v * 1.33333)` scales the detail of every star's sun body ([PerfOptions.cpp:159](../../src/Freelancer/Client/Core/PerfOptions.cpp#L159)) |
| `Asteroids` | 0x57c | Asteroid-field detail `0 ... 1` (`CliAsteroidApplyGlobalDetail`, [CliAsteroid.cpp](../../src/Freelancer/Client/Space/Environment/CliAsteroid.cpp)): each field's rock fill distance is multiplied by `0.65 + 0.35 * v` (times `distance_scale`), the billboard count by `0.25 + 0.75 * v`, and the dynamic asteroid count by `0.5 + 0.5 * v` (`CliAsteroid::ApplyDetail`) |
| `space_dust_detail` | 0x57a | Space-dust detail (default `1.0`): zone dust is drawn when `v > 0.75`, and the system dust intensity is interpolated between its zero-detail and full-detail values by `v` ([SpaceDust.cpp:184](../../src/Freelancer/Client/Space/Environment/SpaceDust.cpp#L184)) |
| `star_sphere` | 0x57b | Background layers drawn (`StarSphereApplyDetail`, [StarSys.cpp](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L730)): `v > 0.75` the nebulae and complex-stars layers, `> 0.5` the nebulae and basic-stars layers, `> 0.001` the nebulae layer only, otherwise none |
| `AtmosphereMaterialConfig` | 0x5c9 | Material-library global record 1 is enabled when `v > 0.999` |
| `HUDAnimConfig` | 0x65e | Material-library global record 4 is enabled when `v > 0.999` |
| `level_of_detail` | 0x5d5 | `v < 0.75` selects the "low" mode; the LOD scale is `v * 2/3 + 0.5` (low) or `(v - 0.75) * 4 + 1` ([PerfOptions.cpp:285](../../src/Freelancer/Client/Core/PerfOptions.cpp#L285)) |
| `use_environment_maps` | 0x657 | Kept only when `v > 0` **and** the video device reports environment-map ability. Otherwise forced to `0`. While the kept value is above 0, space objects whose archetype names an environment map and room meshes with `EnvMap` are drawn with it ([GameObj.cpp:481](../../src/Freelancer/Client/Space/Objects/GameObj.cpp#L481), [RoomControl.cpp:1840](../../src/Freelancer/Client/GameFlow/RoomControl.cpp#L1840)) |
| `high_detail_textures` | 0x658 | Thresholds on `v`: `> 0.6` (and enough video memory) high-detail textures, `> 0.5` pipeline state 4, `> 0.4` / `> 0.3` material-library records 0 / 2 ([PerfOptions.cpp:232](../../src/Freelancer/Client/Core/PerfOptions.cpp#L232)) |
| `sound_max_dist_scale` | 0x77a | Multiplies the maximum distance of every sound source (`range` max of its archetype) ([ClientSoundArch.cpp:912](../../src/Freelancer/Client/Common/Audio/ClientSoundArch.cpp#L912)) |
| `sound_level_of_detail` | 0x77b | Sound LOD level `floor(2 * (1 - v))`. At level 0 every sound archetype plays itself. At level 1 or 2 it plays its first or second LOD link instead, and a link of `NONE` silences it (`CClientSoundArch::ResolveLOD`) |
| `USE_3D_SOUNDS` | 0x77e | Values below `1.0` create sound archetypes as panned 2D sounds instead of 3D sounds. Read when a sound archetype is loaded ([ClientSoundArch.cpp:3175](../../src/Freelancer/Client/Common/Audio/ClientSoundArch.cpp#L3175)) |
| `audio_music` | 0x539 | Music volume (`SetClientAudioMusicVolume`): the `0 ... 1` value becomes `10 * log2(v)` dB (0.5 gives -10 dB), floored at -96 dB, and is added to every music source ([ClientSoundArch.cpp:3211](../../src/Freelancer/Client/Common/Audio/ClientSoundArch.cpp#L3211)) |
| `audio_ambient` | 0x584 | Ambient volume. The same conversion, added to every ambient source |
| `audio_sfx` | 0x538 | Effects volume. The same conversion, added to every sound-effect source |
| `audio_interface` | 0x583 | Interface-sound volume. The same conversion, added to every interface source outside space (interface sources are muted in space) |
| `audio_voice` | 0x581 | Voice volume. The same conversion, added to every voice source |
| `rtc_performance` | 0x656 | Passed to `RtcSlider::SetSlider` (real-time-cutscene performance). The value is compared with the thresholds of the `[RtcSlider]` file: a `set` entry is on when the value is at least its threshold, a `set_less` entry when it is below. The `fps_20_cap` and `fps_30_cap` entries select the frame cap that `RtcSlider::GetFpsCap` returns ([RTCSlider.cpp:48](../../src/Game/Common/Core/RTCSlider.cpp#L48)) |
| `general_graphics` | - | Stored as an integer (`ftol`). Follows the graphics preset slider. The Options screen shows the preset slider at `v * 100` ([NNPreferences.cpp:2698](../../src/Freelancer/Client/NeuroNet/NNPreferences.cpp#L2698)) |
| `advanced_graphics` | - | Flag: `v != 0`. Only written (as 0). No code reads it |
| `default_graphics` | - | Stored as an integer (`ftol`). Machine-probe result (see below). *Defaults* on the Options screen sets the preset slider to `v * 100` ([NNPreferences.cpp:796](../../src/Freelancer/Client/NeuroNet/NNPreferences.cpp#L796)) |
| `skip_transition_scripts` | 0x5d7 | `1.0` enables TRANSITION SCRIPTS in Options. Values below `0.5` skip eligible transition scripts and room camera movements by jumping to the final frame. |
| `enable_tooltips` | 0x578 | Tooltips are shown when `v >= 0.999` (default on) ([NNToolTipControl.cpp:407](../../src/Freelancer/Client/Interface/Controls/NNToolTipControl.cpp#L407)) |
| `enable_rollover` | 0x579 | Rollover help is shown when `v >= 0.999` (default on) ([NNRolloverControl.cpp:40](../../src/Freelancer/Client/Interface/Controls/NNRolloverControl.cpp#L40)) |
| `cockpit` | 0x5da | `v > 0.999` draws the cockpit mesh in the first-person view and adds head lag and roll ([FirstPersonCamera.cpp:392](../../src/Freelancer/Client/Space/Cameras/FirstPersonCamera.cpp#L392)) |
| `USE_DYNAMIC_COMM_HEAD` | 0x631 | `v > 0` shows the animated speaker head in the comm window ([HUDComm.cpp:978](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp#L978)) |
| `DIFFICULTY_SCALE` | 0x57f | Stored (difficulty slot 6). The Options row is a four-step selector, `step * 0.5`: 0 "God Mode" (0.0), 1 "Easy" (0.5), 2 "Average" (1.0), 3 "Hard" (1.5). The stock screen never shows the row: a page shows rows 0..13 of its section and this row is index 18 of `[Video]`. In single player the value is sent to the server after login (`ReqDifficultyScale`), which clamps it to `0 ... 2` and multiplies by it the damage the player's own ship takes (hull, equipment, shield, collision groups, energy drain: five readers in Server.dll); damage dealt by the player, NPC behaviour, loot and rewards are not affected. Multiplayer sends nothing |
| `autohide_maneuver_bar` | 0x613 | `v > 0.999` draws the maneuver bar only while the mouse is over its frame or tab ([HUD_Maneuvers.cpp:646](../../src/Freelancer/Client/Space/HUD/HUD_Maneuvers.cpp#L646)) |
| `max_submitted_sounds` | 0x687 | Voice budget `int(v * 100 + 0.5)`. The `optlist.ini` default (32) is not what a first run ends with: the row carries a preset range `0,100`, so the final graphics preset sets it to the probe level times 100 (100 voices on a top machine). The mixer clamps the budget to `8 ... 0x80` |

### 3.3 First-run seeding

When `PerfOptions.ini` is missing or invalid, [`SeedGraphicsDefaults`](../../src/Freelancer/Client/NeuroNet/NNPreferences.cpp#L1995) calculates new settings.

1. [`PrefOption::ParseLine`](../../src/Freelancer/Client/NeuroNet/NNPreferences.cpp#L1719) initially treats every default in `optlist.ini` as a percentage. That gives sliders their final scale, but a toggle with a default of `1` temporarily gets `0.01`.
2. `ProbeMachineGraphicsLevel` ([NNPreferences.cpp:2002](../../src/Freelancer/Client/NeuroNet/NNPreferences.cpp#L2002)) scores hardware transform and lighting support and video memory (`0.5`, `0.75` or `1.0`). The original CPU speed test could lower this to `0.25` or `0.6`. The decomp skips that test. The client sets `default_graphics` and `general_graphics` to the score and `advanced_graphics` to 0.
3. [`ApplyPercent`](../../src/Freelancer/Client/NeuroNet/NNPreferences.cpp#L1978) applies the defaults from `[Interface]`, `[Audio]` and `[Video]` in file order. Sliders use `Default * 0.01`, toggles turn on if `Default > 0.999` and difficulty uses `Default * 0.5`. The graphics preset (`0x767`) then applies the hardware score to each video option with a preset range.

The client completes these steps before rendering a frame or saving `PerfOptions.ini`. The stock defaults enable the cockpit and transition scripts (`1.00`) and select Average difficulty (`DIFFICULTY_SCALE = 1.00`). Unsupported gamma (`0x534`) and environment map (`0x657`) settings keep their initial values of `0.30` and `1.00`.

Later runs load these saved values directly. *Defaults* restores cockpit and transition settings on the Interface page and difficulty on the Video page.

---

## 4. `Freelancer.ini` client keys

`Freelancer.ini` is opened from the **current directory** by name; there is no command-line override of the path ([Config.cpp:48](../../src/Freelancer/Client/Core/Config.cpp#L48)). The same file also carries server, resource and data sections documented in [freelancer-ini.md](freelancer-ini.md); this section lists only what the client's startup code reads. The client reads the file at least three times, in this order: `DisplaySettings::LoadStartupConfig`, `CLoginMgr::LoadConfig` (both in `WinMain`), then `LoadClientINIData` during engine initialisation.

### 4.1 Startup

Source: `DisplaySettings::LoadStartupConfig`, [Config.cpp:41](../../src/Freelancer/Client/Core/Config.cpp#L41).

| Section | Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `[Freelancer]` | `data path` | string | `..\Data` | Root of all game data. Truncated to 259 characters. | [Config.cpp:78](../../src/Freelancer/Client/Core/Config.cpp#L78) |
| `[Startup]` | `movie_file` | string, **repeated, at most 3** | none | Startup movies, played in file order when `[Startup] play_movies` of [decomp_extended.ini](decomp_extended.md) is on (default off). A fourth and later `movie_file` is ignored; the counter runs across all `[Startup]` sections. | [Config.cpp:99](../../src/Freelancer/Client/Core/Config.cpp#L99) |
| `[Data]` | `gate_tunnels` | string | empty | File with the jump-tunnel layer definitions (`[gate_tunnel]`, see [client-world-fx-effects.md](client-world-fx-effects.md)). | [Config.cpp:120](../../src/Freelancer/Client/Core/Config.cpp#L120) |
| `[Data]` | `jump_effect` | string | empty | File with the jump gate / jump ship effects (see [client-world-fx-effects.md](client-world-fx-effects.md)). | [Config.cpp:134](../../src/Freelancer/Client/Core/Config.cpp#L134) |

Command-line tokens `+Q`/`-Q` (quick start) and `+X`/`-X` (floating-point exception trap) are read in the same function; they are not INI keys.

### 4.2 Login and list server

Source: `CLoginMgr::LoadConfig`, [LoginMgr.cpp:1516](../../src/Freelancer/Client/Network/LoginMgr.cpp#L1516).

| Section | Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `[Freelancer]` | `local_server` | string | `Server.dll` | Module name of the in-process single-player server. Truncated to 31 characters. Not validated; a bad name fails when the module is loaded. | [LoginMgr.cpp:1534](../../src/Freelancer/Client/Network/LoginMgr.cpp#L1534) |
| `[Freelancer]` | `AppGUID` | string | none | Application GUID in the braced text form `{xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx}`, parsed by `ParseGUID`; applied to the network client only if the key is present. | [LoginMgr.cpp:1548](../../src/Freelancer/Client/Network/LoginMgr.cpp#L1548) |
| `[ListServer]` | `hostname` | string | `FLListServer2` | Host name or IP of the multiplayer list server. The connection is made by the list server library `gundll.dll` (see [gundll.md](../re/gundll.md)); a replacement list server needs only this key changed. | [LoginMgr.cpp:1559](../../src/Freelancer/Client/Network/LoginMgr.cpp#L1559) |
| `[ListServer]` | `port` | number -> unsigned | `28810` (0x708a) | UDP port of the list server (DirectPlay 8). Not validated; the library uses its low 16 bits. | [LoginMgr.cpp:1563](../../src/Freelancer/Client/Network/LoginMgr.cpp#L1563) |
| `[Login]` | `name` | wide string | `SinglePlayer` | Account name used for the login. | [LoginMgr.cpp:1575](../../src/Freelancer/Client/Network/LoginMgr.cpp#L1575) |
| `[Login]` | `pwd` | wide string | empty | Account password in clear text. | [LoginMgr.cpp:1579](../../src/Freelancer/Client/Network/LoginMgr.cpp#L1579) |
| `[Login]` | `char` | wide string | empty | Name of the character to select automatically. | [LoginMgr.cpp:1583](../../src/Freelancer/Client/Network/LoginMgr.cpp#L1583) |

`[Login]` is not present in the stock `Freelancer.ini`; it exists for auto-login. If the file cannot be read at all, `LoadConfig` returns silently and every default stays.

### 4.3 Data file loads

Read by `LoadClientINIData` ([DataConfigProgress.cpp:175](../../src/Freelancer/Client/Core/DataConfigProgress.cpp#L175)). For each `[Data]` line below the value is a path. All of them except `fonts`, `rich_fonts` and `intro` (resolved by their own loader) are resolved with `GetFileSysPath(value, Data root)` first. Each key is read once per occurrence; **repeating a key loads another file** into the same registry (they accumulate). Other modules read the other `[Data]` keys (archetypes, universe, ...) ([freelancer-ini.md](freelancer-ini.md)).

| Section | Key | Loader | Format documented in |
|---|---|---|---|
| `[Data]` | `fonts` | `LoadFonts` | [section 5.1](#51-fonts-file-truetype) |
| `[Data]` | `rich_fonts` | `LoadRichFontsFromINI` | [section 5.2](#52-rich-fonts-file) |
| `[Data]` | `sounds` | `LoadClientSoundArchINI` | [client-audio-misc.md](client-audio-misc.md#1-sound-archetypes-sound) |
| `[Data]` | `voices` | `LoadClientVoicesINI` | [client-audio-misc.md](client-audio-misc.md#2-voice-profiles-voice-sound) |
| `[Data]` | `effects` | `EffectArchLoadINI` | [client-world-fx-effects.md](client-world-fx-effects.md); `[EffectType]`/`[EffectLOD]` in [client-audio-misc.md](client-audio-misc.md#4-effect-types-and-lod-effecttype-effectlod) |
| `[Data]` | `effect_shapes` | queued, loaded at the end of engine startup as a shape DB | [client-audio-misc.md](client-audio-misc.md#5-shape-databases-texture-and-shape) |
| `[Data]` | `debris` | `LoadDebrisArchFile` | [client-audio-misc.md](client-audio-misc.md#6-debris-debris) |
| `[Data]` | `intro` | `LoadIntroConfigFromINI` | [section 8](#8-intro-screen-configuration-data-intro) |
| `[Data]` | `HUD` | path stored; elements created when the player enters space | [client-ui-config-windows.md](client-ui-config-windows.md#4-hudini) |
| `[Data]` | `igraph` | `GraphLibraryLoad` | [client-audio-misc.md](client-audio-misc.md#8-graph-library-igraph) |
| `[Resources]` | `DLL` (repeated) | `LoadLibraryA` of each resource DLL, in order | [freelancer-ini.md](freelancer-ini.md) |

For `[Resources] DLL` a failed `LoadLibrary` logs an error but the slot is kept in the string-resource module list, so the ids of later DLLs keep their index. After the sections are read, `audio\SoundCFG.ini` (relative to Data) is loaded unconditionally if `Freelancer.ini` opened ([client-audio-misc.md](client-audio-misc.md#3-soundcfgini)).

---

## 5. Fonts

### 5.1 Fonts file (`[TrueType]`)

`[Data] fonts = ...` (for example `fonts\fonts.ini`). Loaded by `LoadFonts` ([FontImp.cpp:587](../../src/Freelancer/Client/Common/Fonts/FontImp.cpp#L587)). One `[TrueType]` section per named font (other sections ignored).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `nickname` | string (<=127 chars) | empty | Name that UI definitions use in their `font = ...` keys; looked up case-insensitively, **first** font with the name wins ([FontImp.cpp:674](../../src/Freelancer/Client/Common/Fonts/FontImp.cpp#L674)). | [FontImp.cpp:612](../../src/Freelancer/Client/Common/Fonts/FontImp.cpp#L612) |
| `font` | string (<=127 chars) | empty | GDI face name. | [FontImp.cpp:625](../../src/Freelancer/Client/Common/Fonts/FontImp.cpp#L625) |
| `fixed_height` | number | `0.0` | Font height as a fraction of the screen height ([FontImp.h:25](../../src/Freelancer/Client/Common/Fonts/FontImp.h#L25)). The font is created non-bold, non-italic, non-underlined. Not validated. | [FontImp.cpp:638](../../src/Freelancer/Client/Common/Fonts/FontImp.cpp#L638) |

A font that cannot be created logs `failed to create FONT font <nickname>` and is skipped from the count; loading continues.

### 5.2 Rich fonts file

`[Data] rich_fonts = ...`. Loaded by `LoadRichFontsFromINI` ([RichFonts.cpp:52](../../src/Freelancer/Client/Common/Fonts/RichFonts.cpp#L52)); defines the 32 numbered fonts and the text styles used by rich-text windows.

`[TrueType]` (repeated; each `font` line defines one numbered font):

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `font` (repeated) | int, string, int | none | `font = <index>, <face name>, <size>`. Index `0 ... 31` is accepted; larger indices are silently ignored. Size is an integer. Always non-bold, non-italic, non-underlined. | [RichFonts.cpp:82](../../src/Freelancer/Client/Common/Fonts/RichFonts.cpp#L82) |

`[Style]` (repeated; one text style per section; the style is registered at the end of the section):

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `name` | string | previous section's id, or `0` for the first | Style name; its **16-bit hash** is the style id (the name itself is not kept). A `[Style]` without `name` is registered under the id of the previous style (or `0`), replacing it. | [RichFonts.cpp:119](../../src/Freelancer/Client/Common/Fonts/RichFonts.cpp#L119) |
| `font` | int | not set | Font index (into the `[TrueType]` table, `0 ... 31`; stored in 5 bits, not validated). | [RichFonts.cpp:123](../../src/Freelancer/Client/Common/Fonts/RichFonts.cpp#L123) |
| `bold` | bool | not set | `true`/`1`/`false`/`0`. | [RichFonts.cpp:133](../../src/Freelancer/Client/Common/Fonts/RichFonts.cpp#L133) |
| `italic` | bool | not set | as above. | [RichFonts.cpp:142](../../src/Freelancer/Client/Common/Fonts/RichFonts.cpp#L142) |
| `underline` | bool | not set | as above. | [RichFonts.cpp:151](../../src/Freelancer/Client/Common/Fonts/RichFonts.cpp#L151) |
| `color` | int, int, int | not set | Red, green, blue, each truncated to a byte (`0 ... 255`). Alpha is not part of the style. | [RichFonts.cpp:160](../../src/Freelancer/Client/Common/Fonts/RichFonts.cpp#L160) |
| `justify` | string | not set | `left`, `center` or `right` (case-insensitive); any other word is ignored. May appear more than once; each valid occurrence adds a justification setting. | [RichFonts.cpp:168](../../src/Freelancer/Client/Common/Fonts/RichFonts.cpp#L168) |

"Not set" means the attribute is not overridden by the style, so the text keeps whatever the surrounding style specifies.

---

## 6. Mouse cursors: `mouse.ini`

Fixed name `mouse.ini`, relative to Data. The same file is loaded twice: as a shape database (`[Texture]`/`[Shape]` sections, see [client-audio-misc.md](client-audio-misc.md#5-shape-databases-texture-and-shape)) and by `LoadCursors` ([Mouse.cpp:1010](../../src/Freelancer/Client/Common/Mouse.cpp#L1010)) for the `[Cursor]` sections. At most **20** cursors are kept; further `[Cursor]` sections are parsed but not stored. Cursor names are looked up case-insensitively; the code asks for `DEFAULT` (the cursor most recently set as default), `Arrow`, `Cross`, `Stretch`, `fire`, `fire_friendly`, `fire_neutral`, `friendly`, `hostile`, `neutral` ([Mouse.cpp:1390](../../src/Freelancer/Client/Common/Mouse.cpp#L1390)). A cursor that does not exist logs `missing cursor`.

`[Cursor]` (repeated). Keys that come **before** `nickname` in a section are skipped, and a section without `nickname` is dropped, so write `nickname` first.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `nickname` | string | none | Cursor name. | [Mouse.cpp:1038](../../src/Freelancer/Client/Common/Mouse.cpp#L1038) |
| `shape` | string (<=23 chars) | empty | Name of a shape from the `[Shape]` entries of the same file. | [Mouse.cpp:1061](../../src/Freelancer/Client/Common/Mouse.cpp#L1061) |
| `hotspot` | number, number | `0, 0` | Offset of the click point in pixels. | [Mouse.cpp:1075](../../src/Freelancer/Client/Common/Mouse.cpp#L1075) |
| `blend` | number -> int | `1` | Blend mode: `0` = alpha blending off; `1 ... 5` choose one of five source/destination blend-factor pairs; any other value uses the default pair. | [Mouse.cpp:1081](../../src/Freelancer/Client/Common/Mouse.cpp#L1081), [Mouse.cpp:951](../../src/Freelancer/Client/Common/Mouse.cpp#L951) |
| `color` | number ×4 | `255,255,255,255` | R, G, B, A, each clamped to `0 ... 255`; an alpha of `0` is replaced by `255`. | [Mouse.cpp:1085](../../src/Freelancer/Client/Common/Mouse.cpp#L1085) |
| `anim` | string, number, number | none | `anim = <format>, <frames>, <fps>`: animated cursor. The format is a `printf`-style shape-name template taking the frame number; the shape is replaced each frame. The frame index is `int(time * fps) % frames`; an `fps` of `0` freezes it on frame 0. Not validated (a frame count of `0` with a non-zero fps divides by zero). | [Mouse.cpp:1098](../../src/Freelancer/Client/Common/Mouse.cpp#L1098), [Mouse.cpp:803](../../src/Freelancer/Client/Common/Mouse.cpp#L803) |
| `angle` | number | `0` | Rotation of the cursor image about the hotspot, in radians. A non-zero `spin` replaces it every frame. | [Mouse.cpp:1112](../../src/Freelancer/Client/Common/Mouse.cpp#L1112), [Mouse.cpp:853](../../src/Freelancer/Client/Common/Mouse.cpp#L853) |
| `spin` | number | `0` | Rotation speed in radians per second; when non-zero the angle becomes `time * spin`. | [Mouse.cpp:1117](../../src/Freelancer/Client/Common/Mouse.cpp#L1117) |
| `scale` | number | `1.0` | Size multiplier of the cursor image and of the `hotspot` offset. The drawn size in pixels is the shape size × `scale` × screen width / 800. On a screen wider than 4:3 the decomp uses the width of a 4:3 screen of the same height. Not validated. | [Mouse.cpp:1120](../../src/Freelancer/Client/Common/Mouse.cpp#L1120), [Mouse.cpp:841](../../src/Freelancer/Client/Common/Mouse.cpp#L841) |

---

## 7. Cameras and cockpits

### 7.1 `cameras.ini`

Fixed name `cameras.ini` ([SpaceApp.cpp:519](../../src/Freelancer/Client/Space/SpaceApp.cpp#L519)), resolved with `GetFullFilename` (Data root). Each section names one camera and each key is passed to that camera's property setter as a raw string.

| Section | Camera |
|---|---|
| `[WinCamera]` | the user-interface (window) camera |
| `[CockpitCamera]` | first-person cockpit camera |
| `[ThirdPersonCamera]` | chase camera |
| `[TurretCamera]` | turret camera |
| `[RearViewCamera]` | rear-view camera |
| `[DeathCamera]` | camera used after the player's ship is destroyed |

An unknown section name logs `Unknown camera type?` and the section is skipped. Every key goes to `SetProperty(name, value)`; a key that is not recognised logs `unknown property` and loading continues. Recognised keys (the same four for every camera; only the first parameter of the value is used and it is converted with `atof`, [SpaceCamera.cpp:891](../../src/Freelancer/Client/Space/Cameras/SpaceCamera.cpp#L891)):

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `fovx` | number | camera-specific | **Full** horizontal field of view in degrees; the code halves it. Recomputes the vertical field for the current aspect ratio. | [SpaceCamera.cpp:894](../../src/Freelancer/Client/Space/Cameras/SpaceCamera.cpp#L894) |
| `fovy` | number | camera-specific | **Full** vertical field of view in degrees (halved by the code); the horizontal angle follows from the aspect ratio. | [SpaceCamera.cpp:915](../../src/Freelancer/Client/Space/Cameras/SpaceCamera.cpp#L915) |
| `znear` | number | `3` (game cameras), `0.1` (`[WinCamera]`) | Distance in metres from the camera to the near clipping plane. Geometry closer than this is not drawn. The cockpit mesh is drawn with its own near plane of `0.05` m. | [SpaceCamera.cpp:934](../../src/Freelancer/Client/Space/Cameras/SpaceCamera.cpp#L934), [FirstPersonCamera.cpp:406](../../src/Freelancer/Client/Space/Cameras/FirstPersonCamera.cpp#L406) |
| `zfar` | number | `250000` (game cameras), `1000` (`[WinCamera]`) | Distance in metres from the camera to the far clipping plane. In the game cameras the space scene draw replaces it every frame with the draw range + 1,000 m, so the value has no visible effect there. | [SpaceCamera.cpp:939](../../src/Freelancer/Client/Space/Cameras/SpaceCamera.cpp#L939), [SceneObjDraw.cpp:1854](../../src/Freelancer/Client/Space/SceneObjDraw.cpp#L1854) |

Not validated. The game cameras (`CockpitCamera`, `ThirdPersonCamera`, `TurretCamera`, `RearViewCamera`, `DeathCamera`) additionally remember the field of view set by `fovx`/`fovy` as their resting angle ([GameCam.cpp:1129](../../src/Freelancer/Client/Space/Cameras/GameCam.cpp#L1129)).

### 7.2 Cockpit files

The client-side ship archetype key `cockpit = <path>` ([CliArch.cpp:1106](../../src/Freelancer/Client/Common/CliArch.cpp#L1106), see [client-world-fx-archetypes.md](client-world-fx-archetypes.md)) names the cockpit file, relative to Data. When the ship has no cockpit, the game logs `ship has no cockpit definition` and uses `cockpits\cockpit.ini` ([CockpitLoad.cpp:77](../../src/Freelancer/Client/Space/CockpitLoad.cpp#L77)). Four camera loaders read the same file in sequence. Each uses only its own section.

**First person**: `CFirstPersonCamera::Load` ([FirstPersonCamera.cpp:454](../../src/Freelancer/Client/Space/Cameras/FirstPersonCamera.cpp#L454)). A missing file logs a warning but loading goes on. A section `[Camera]` logs `no longer supported`.

| Section | Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `[Cockpit]` | `mesh` | string | empty | Cockpit model. An empty value loads no mesh. If the model contains a part whose name contains `cam`, that part supplies the head position and orientation. | [FirstPersonCamera.cpp:479](../../src/Freelancer/Client/Space/Cameras/FirstPersonCamera.cpp#L479) |
| `[Cockpit]` | `material_library` | string | empty | Material library for the cockpit mesh. | [FirstPersonCamera.cpp:494](../../src/Freelancer/Client/Space/Cameras/FirstPersonCamera.cpp#L494) |
| `[Cockpit]` | `head_turn` | number, number | `30, 25` | Maximum head turn: horizontal and vertical angle (degrees; not validated). These two values are global to the cockpit camera. | [FirstPersonCamera.cpp:508](../../src/Freelancer/Client/Space/Cameras/FirstPersonCamera.cpp#L508) |

After loading, the field of view of the cockpit camera must be 4:3 (`tan(half fovx) / tan(half fovy)` within 0.05 of 1.333) or `cockpit aspect ... is not PC-compatible?` is logged (warning only).

**Third person**: `CThirdPersonCamera::Load` ([ThirdPersonCamera.cpp:904](../../src/Freelancer/Client/Space/Cameras/ThirdPersonCamera.cpp#L904)). No key is read. A `[ThirdPerson]` section logs `obsolete`. The ship archetype holds the chase-camera parameters (section 7.3). The same 4:3 check applies.

**Turret**: `CTurretCamera::Load` ([TurretCamera.cpp:427](../../src/Freelancer/Client/Space/Cameras/TurretCamera.cpp#L427)). `[Turret]` logs `obsolete`.

| Section | Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `[TurretCamera]` | `tether` | number ×3 | `0, 5, 25` | Camera offset from the turret mount (x, y, z). | [TurretCamera.cpp:455](../../src/Freelancer/Client/Space/Cameras/TurretCamera.cpp#L455) |
| `[TurretCamera]` | `yaw_rotate_speed` | number | `2.0` | Yaw speed of the turret view's target in radians per second, multiplied by the key rate, or, when the mouse steers (left button held or mouse flight locked, after 0.25 s), by the cursor's offset from the screen centre (1 at the left or right edge). The camera then eases towards the target at `accel_speed` ([TurretCamera.cpp:214](../../src/Freelancer/Client/Space/Cameras/TurretCamera.cpp#L214)). | [TurretCamera.cpp:463](../../src/Freelancer/Client/Space/Cameras/TurretCamera.cpp#L463) |
| `[TurretCamera]` | `pitch_rotate_speed` | number | `1.5` | Pitch speed of the target in radians per second, scaled the same way (cursor offset 1 at the top or bottom edge). | [TurretCamera.cpp:467](../../src/Freelancer/Client/Space/Cameras/TurretCamera.cpp#L467) |
| `[TurretCamera]` | `accel_speed` | number | `5.0` | Easing rate: each frame the camera yaw and pitch move the fraction `dt * accel_speed` of the way to their targets, and reach them when that fraction exceeds 1 ([TurretCamera.cpp:274](../../src/Freelancer/Client/Space/Cameras/TurretCamera.cpp#L274)). | [TurretCamera.cpp:471](../../src/Freelancer/Client/Space/Cameras/TurretCamera.cpp#L471) |

**Rear view**: `CRearViewCamera::Load` ([RearViewCamera.cpp:95](../../src/Freelancer/Client/Space/Cameras/RearViewCamera.cpp#L95)). `[RearView]` logs `obsolete`.

| Section | Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `[RearViewCamera]` | `view_position` | number ×3 | `0, 5, 20` | Camera position behind the ship (x, y, z). A missing component reads as `0`. | [RearViewCamera.cpp:123](../../src/Freelancer/Client/Space/Cameras/RearViewCamera.cpp#L123) |

### 7.3 Ship archetype camera keys

[`CCliShipArchetype::Read`](../../src/Freelancer/Client/Common/CliArch.cpp#L1089) reads the per-ship chase-camera keys of `shiparch.ini` (camera offset, turn limits and smoothing), listed under [ship keys and defaults](client-world-fx-archetypes.md#3-ship).

---

## 8. Intro screen configuration: `[Data] intro`

`LoadIntroConfigFromINI` ([DataConfigProgress.cpp:61](../../src/Freelancer/Client/Core/DataConfigProgress.cpp#L61)); path resolved against Data. A missing file leaves everything empty. Only `[Images]` is read.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `TgaPath` | string (<=63 chars) | empty | Directory/prefix of the intro images. | [DataConfigProgress.cpp:78](../../src/Freelancer/Client/Core/DataConfigProgress.cpp#L78) |
| `ScreenType` | string (<=63) | empty | Stored. No code reads it. | [DataConfigProgress.cpp:80](../../src/Freelancer/Client/Core/DataConfigProgress.cpp#L80) |
| `ScreenExit` | string (<=63) | empty | Stored. No code reads it. | [DataConfigProgress.cpp:82](../../src/Freelancer/Client/Core/DataConfigProgress.cpp#L82) |
| `ScreenReset` | string (<=63) | empty | Stored. No code reads it. | [DataConfigProgress.cpp:84](../../src/Freelancer/Client/Core/DataConfigProgress.cpp#L84) |
| `Screen1` ... `Screen4` | string (<=63) | empty | Stored. No code reads them. | [DataConfigProgress.cpp:86](../../src/Freelancer/Client/Core/DataConfigProgress.cpp#L86) |
| `bDrawScripts` | bool | `true` | `true`/`1`/`false`/`0`. `true` loads an intro base (`Intro<n>_Base`, picked at random after loading) behind the main menu and runs its scripts; `false` shows the main menu without it. | [DataConfigProgress.cpp:94](../../src/Freelancer/Client/Core/DataConfigProgress.cpp#L94), [MenuNavState.cpp:1092](../../src/Freelancer/Client/Interface/Pages/MenuNavState.cpp#L1092) |

Any other key logs `unknown ini parameter`. A key that is absent keeps its previous value, so the file can be loaded more than once.
