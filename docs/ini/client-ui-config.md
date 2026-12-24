# Client configuration: key map, preferences, performance options, startup, fonts, cursors, cameras

This page documents the client files for key bindings (`KeyMap.ini`, `UserKeyMap.ini`), the Options screen rows (`keylist.ini`, `optlist.ini`), player preferences (`PerfOptions.ini`), the client keys of `Freelancer.ini`, fonts, mouse cursors, cameras and the intro screen. See [window and HUD settings](client-ui-config-windows.md) and [sound and effect tables](client-audio-misc.md) for related files. The [interface guide](../architecture/hud-and-interface.md) describes how the client uses key commands and fonts.

## File locations and loading order

The option names of `PerfOptions.ini` are case-sensitive. On this page a *number* is a [`float`](parsers.md#conventions-used-in-the-other-pages) and a *flag* a number that is on if it is not 0.

`GetUserDataPath` ([CmnMisc.cpp](../../src/Game/Common/Core/CmnMisc.cpp)) creates the user directory for preferences, key bindings and saves. It defaults to `<Documents>\My Games\Freelancer`. See [`[Paths]`](decomp_extended.md#paths) to change it.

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

Loading order: on the first request for an accelerator group the base map is loaded (a missing base map is a fatal error), then the user map on top of it. Group names requested by the code: `IDR_ALWAYS_PRESENT`, `IDR_COCKPIT`, `IDR_SPACE` (string literals in `Main.cpp`, `GameCam.cpp`, `SpaceApp.cpp`).

### 1.1 Header line

The **first section header** of both files must be exactly `[KeyMap=1.1]` (the version is part of the section name).

* Base map: a missing or different first header logs `KeyMap file (...) is not version 1.1` and loading **continues**.
* User map: without the exact first header the file is ignored (load returns 0, nothing changes).

### 1.2 `[KeyCmd]` (repeated section)

One command with its key bindings. Every `[KeyCmd]` section of the base map is appended; sections are never merged.

Read by `ParseKeyCmdSection`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | string | none | Name of the command, one of 204 names in the [nickname table](#13-nickname-table) (case-insensitive). If the name is missing or unknown, the **whole section is ignored**. |
| `ids_name` | number -> int | `0` | String-resource id of the label on the Key page. `0`: row has an empty caption. Value is not checked. |
| `ids_info` | number -> int | `0` | String-resource id of the help text. Value is not checked. |
| `state` | comma list of words | `keydown` | Key events that trigger the command: `keydown`, `keyup`, `repeat` and `shift_ignore` in any combination (case-insensitive). `repeat`: command repeats while the key is held down. `shift_ignore`: command works with any modifier keys. Unknown words are ignored. Without a valid word `keydown` counts. |
| `key` | **repeated**; see key syntax below | none | Adds one key to the command. A key that cannot be read is skipped without a message. Command can have any number of keys in a file. Key page shows only the first two (primary and alternate) and cannot add a third. |

Commands with the same nickname may appear several times; lookups by nickname use the **first** one.

#### Key value syntax (`key = <code>[, <modifier>]`)

Parsed by `ParseKeyValue`; the same parser is used for the user map.

| Form of the first parameter | Result |
|---|---|
| `"c` (a double quote followed by one character) | virtual-key code = character code of the second character, **not** converted to upper case (so `"a` is code 97, not `A`) |
| starts with `0` (`0x41`, `041`, `0`) | parsed as **hexadecimal** with `sscanf("%X")`; a parse failure drops the binding |
| anything else | decimal integer; a value outside `-8 ... 255` only logs `invalid KeyMap key value`, and the binding is still stored |

Codes `0 ... 255` are Windows virtual-key codes. Negative codes are mouse events: `-1` ... `-8` = mouse button index 0 ... 7, `-9` = mouse-wheel notch ([Mouse.cpp](../../src/Freelancer/Client/Common/Mouse.cpp)).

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

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | string (whole value) | empty | Name of the key group (case-insensitive). Client uses `IDR_ALWAYS_PRESENT`, `IDR_COCKPIT` and `IDR_SPACE`. If a name occurs twice, the first group counts. |
| `key` | **repeated**, string | none | **A `[KeyCmd]` nickname, not a key code.** Adds this command to the group. If a nickname occurs twice, its first `[KeyCmd]` counts. Unknown names are ignored. If several active groups have the same key, the group activated last has priority. |

### 1.5 `UserKeyMap.ini` (user directory)

Written by `SaveUserKeyMapINI` when the player confirms the Key page; file name is `<user directory>/UserKeyMap.ini`. Layout produced by the game:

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

Only commands with at least one binding are written, and `key` is always written as a decimal code with an optional `,SHIFT`, `,CONTROL` or `,ALT` suffix. When the game reads the file back (`LoadUserKeyMapINI`):

| Key | Type | Meaning |
|---|---|---|
| `[KeyCmd]` / `nickname` | string | Command that the following `key` lines change. If the nickname occurs twice in the key map, the first command counts. After an unknown name the `key` lines of this section are ignored. A second `nickname` in the same section selects another command. |
| `[KeyCmd]` / `key` (repeated) | see key syntax | Key that is added to the selected command. `ids_name`, `ids_info` and `state` are **not read** from this file. |

When the first header of `UserKeyMap.ini` is `[KeyMap=1.1]`, the loader clears all base-map bindings before reading the commands, so every command the file omits is unbound (a file with only the header clears every binding). A missing file or a different first header leaves the base map unchanged.

On the Key page, *Defaults* reads the base file as a user map. *Cancel* reloads the user file, falling back to the base map if the file has no `[KeyCmd]` sections ([NNPreferencesKeyMap.cpp](../../src/Freelancer/Client/NeuroNet/NNPreferencesKeyMap.cpp)).

The Key page does not bind virtual-key codes `0x10` Shift, `0x11` Ctrl, `0x12` Alt, `0x1B` Esc, `0x70` F1, `0x5B`/`0x5C` Windows keys and `-1` (mouse button index 0). The loader does not check these codes, so a hand-edited file can bind them.

> **Original bugs, fixed in the decomp:** [CB-313](../retail_bugs_fixed.md#cb-313), [CB-314](../retail_bugs_fixed.md#cb-314)
>
> - **CB-313.** After the player cancels the question whether to replace a key that is already in use, the next *Clear* gives the selected command that key instead of removing its own.
> - **CB-314.** A command loses its key when the player presses the same key again and confirms the question.

---

## 2. Options screen definition: `keylist.ini` and `optlist.ini`

Both files describe the rows of the in-game Options screen (class `CNNPreferences`). Both paths are hard-coded as `../Data/interface/keylist.ini` and `../Data/interface/optlist.ini`, relative to the **current directory**, and do not follow `data path` ([NNPreferencesKeyMap.cpp](../../src/Freelancer/Client/NeuroNet/NNPreferencesKeyMap.cpp), [NNPreferencesOptions.cpp](../../src/Freelancer/Client/NeuroNet/NNPreferencesOptions.cpp)). A file that cannot be opened logs `Could not open` and leaves the page empty.

### 2.1 `keylist.ini`

Read by `CNNPreferences::LoadKeyList`: the three row lists are cleared, then the file is read.

| Section | Key | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `[Group]` | `group_num` | int | `-1` | Group of the following rows, `0 ... 2`. Rows of any other group are left out. Rows before the first `[Group]` belong to group `0`. Group `1` starts with a fixed row for the left mouse button. |
| `[Group]` | `name` | int | none | Not used, because the captions of the groups are fixed. |
| `[Key]` (repeated, one row each) | `id` | string | `-1` | `[KeyCmd]` nickname of this row, or `-1` for an empty row between others. With an unknown name the row stays empty. Row belongs to the group of the last `[Group]` before it. |
| `[Key]` | `name` | int | none | Not used. The label is the `ids_name` of the key map. |

The row of `USER_PAUSE` cannot be edited.

### 2.2 `optlist.ini`

Read by `CNNPreferences::LoadOptList`; also read once in "seed mode" on a first run to compute default performance settings (`SeedGraphicsDefaults`, [NNPreferences.cpp](../../src/Freelancer/Client/NeuroNet/NNPreferences.cpp)). Three sections, each a list of `option` lines:

| Section | Page |
|---|---|
| `[Interface]` | Interface page |
| `[Video]` | Video page |
| `[Audio]` | Audio page |

A page shows 14 rows; a shorter section gets blank rows at its end.

The client adds the rows WINDOWED and BORDERLESS FULL SCREEN ([display modes](../deviations.md#display-modes-and-gamma-correction)) below the resolution row (`1334`) of `[Interface]`. If the page then has more than 14 rows, its blank rows are removed. If it is still too long, the two rows are left out.

Every section has this key:

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `option` | int, int, int, bool, bool, int, int (repeated) | none | One row of the page: `[0]` string id of the caption, `[1]` string id of the help text, `[2]` default value, `[3]` `1` = slider or `0` = on/off, `[4]` `1` = cannot be changed in flight, `[5]` and `[6]` range in which the graphics preset sets the row. Line with one value is a heading. |

| Param | Type | Default | Meaning / allowed values |
|---|---|---|---|
| 0 | int | `-1` | String-resource id of the row caption. The loader also matches it against the *IDS* column of the [performance options table](#32-performance-option-keys) to select the option the row sets. Two ids are special: `0x536` (1334, screen resolution selector) and `0x767` (1895, graphics preset slider). The file gives the ids as decimal numbers. |
| 1 | int | `-1` | String-resource id of the rollover help text. |
| 2 | int | `-1` | Default value of the row (`-1` = none). Its meaning depends on the row: for a slider it is a percentage (`0 ... 100`); for a toggle it is on when `> 0.999` (the stock file uses both `1` and `100`); for the difficulty row (`0x57f`) it is the step index `0 ... 3` (the option value is `step * 0.5`). Not validated. The first-run seeding walk stores `Default * 0.01` in the matching performance option whatever the kind, and the row cascade of the same call overwrites it through the row's own setter (see [First-run seeding](#33-first-run-seeding)). |
| 3 | bool | `0` | `1` = slider, `0` = on/off toggle. |
| 4 | bool | `0` | `1` = the row is greyed out while the options screen is opened in flight ("not changeable in game"). |
| 5 | int | `-1` | Preset range lower bound (only used for rows driven by the graphics preset, id `0x767`). |
| 6 | int | `-1` | Preset range upper bound. |

A line with a **single** parameter is a section header row (caption only). Parameters 5 and 6 are read only when the line has more than five parameters. Preset behaviour: for a row with a preset range, a slider is set to `0` when the preset value is `<= min`, to `100` when `>= max`, and linearly in between; a toggle is switched on when `min <= value <= max`.

---

## 3. `PerfOptions.ini` (user directory)

Stores the player's graphics, sound and gameplay settings. Read once at engine start (`LoadPerfOptions`, [PerfOptions.cpp](../../src/Freelancer/Client/Core/PerfOptions.cpp), called from [EngineInit.cpp](../../src/Freelancer/Client/Core/EngineInit.cpp)) and rewritten by `SavePerfOptions` at startup, whenever the Options screen is left or confirmed, and after Alt+Enter while the Options screen is closed. Path: `<user directory>\PerfOptions.ini`.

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

Read by `LoadPerfOptions` in [PerfOptions.cpp](../../src/Freelancer/Client/Core/PerfOptions.cpp).

| Section | Key | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `[PerfVersion]` | `version` | number | unset (= rejected) | Version of the file format. `5` or higher is accepted. Game writes `5`. |
| `[PerfVersion]` | `SkipMachineWarnings` | bool | `false` | `true`: no warning at start that the computer is too slow. `1` and `0` work too. Game writes `TRUE` or `FALSE`. |
| `[PerfCount]` | `count` | number -> int | `0` | Number of known option keys in `[PerfOptions]`. With any other number the file is rejected. Game writes 36. |
| `[PerfOptions]` | one key per option (below) | number | `0` until applied | Value of one option, normally `0.0 ... 1.0`. **Option names are case-sensitive.** Unknown names are ignored and not counted. A negative value rejects the file. There is no upper limit. If a key occurs twice, the last value counts, but `count` must include both lines. |
| `[Display]` | `size` | int, int | `0, 0` (auto) | Width and height of the picture in pixels (window or full screen), separated by a comma. Game uses them at start even if the Options screen does not list this size. Missing or `0, 0`: full screen starts in desktop resolution if the desktop has at least 800×600, is at least as wide as 4:3 and the device has more than 16 MB of video memory. Otherwise it starts in 1024×768 or 800×600. |
| `[Display]` | `color_bpp` | int | `-1` | Colour depth in bits (the game writes `16` or `32`). `-1` = automatic. Value is not checked. |
| `[Display]` | `depth_bpp` | int | `-1` | Bits of the depth buffer. `-1` = automatic. Value is not checked. |
| `[Display]` | `windowed` | bool | from `[Display] mode` | Decomp only. Option WINDOWED: `TRUE` = framed window. Game writes this key after the player has changed the display mode. |
| `[Display]` | `borderless` | bool | from `[Display] mode` | Decomp only. Option BORDERLESS FULL SCREEN: `TRUE` = borderless window, `FALSE` = exclusive full screen. Game writes it together with `windowed`. |

The defaults of `[Display]` are the values `InitializeEngine` sets before loading. Command-line display switches are applied after the file ([Config.cpp](../../src/Freelancer/Client/Core/Config.cpp)).

### 3.2 Performance option keys

The `IDS` column is the string-resource id that `optlist.ini` rows use to refer to the option (`0` = no Options-screen row). The options are registered in [PerfOptions.cpp](../../src/Freelancer/Client/Core/PerfOptions.cpp). The client writes back only options that have been applied at least once, with two decimals (`name = 0.50`).

| Key | IDS | Applied by / meaning |
|---|---|---|
| `mouse_speed` | 0x5dd | Mouse speed from `0` to `1`. Speed factor is 0.25 at `0` and 2 at `1` ([Mouse.cpp](../../src/Freelancer/Client/Common/Mouse.cpp)). |
| `gamma_ramp` | 0x534 | Brightness of the picture: gamma is this value + 1.0. A negative value does nothing ([RenderMgr.cpp](../../src/Freelancer/Client/Core/RenderMgr.cpp)). |
| `DitherControl` | 0x67f | Dithering is on from `0.3`. |
| `MipFilterControlCallback` | - | No effect in the decomp, which uses `[Graphics] texture_mip_filter` instead. Original always uses point filtering. |
| `TurnSensitivity` | 0x614 | Turn sensitivity of the player's ship. With a higher value the ship turns at full rate even if it is already close to its target direction. Values above `0.9` count as `0.9`. It applies to turning towards a direction, Goto and Formation. |
| `generic_effect_perf` | 0x5cb | Detail of effects. A higher value shows more effects. Effect types whose `priority` is at least `1.0 - v` are drawn (see `[EffectType]` in [client-audio-misc.md](client-audio-misc.md#4-effect-types-and-lod-effecttype-effectlod)). |
| `Nebula` | 0x57d | Detail of nebulae, `0 ... 1`. A lower value gives fewer, smaller and fainter exterior clouds and fewer cloud puffs. At `0` there are 0.35 times as many exterior clouds and half as many puffs. It also changes the clouds of planetary rings. All of them are rebuilt after a change ([NebulaEffect.cpp](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp)). |
| `SunEffect` | 0x5ca | Detail of suns. It is at its maximum from `0.75` on. |
| `Asteroids` | 0x57c | Detail of asteroid fields, `0 ... 1`. At `0`, rocks are drawn up to 65% of the full distance, with 25% of the billboards and 50% of the dynamic asteroids. These shares rise evenly to 100% at `1`. `distance_scale` also changes the distance ([CliAsteroid.cpp](../../src/Freelancer/Client/Space/Environment/CliAsteroid.cpp)). |
| `space_dust_detail` | 0x57a | Detail of space dust (default `1.0`). It sets the intensity of system dust between its values for zero and full detail. Zone dust is drawn only above `0.75` ([SpaceDust.cpp](../../src/Freelancer/Client/Space/Environment/SpaceDust.cpp)). |
| `star_sphere` | 0x57b | Number of background layers. Above `0.75`: nebulae and complex stars. Above `0.5`: nebulae and basic stars. Above `0.001`: only nebulae. Otherwise none ([StarSys.cpp](../../src/Freelancer/Client/Space/Environment/StarSys.cpp)). |
| `AtmosphereMaterialConfig` | 0x5c9 | Planets have an atmosphere if this value is above `0.999`. |
| `HUDAnimConfig` | 0x65e | HUD materials are animated if this value is above `0.999`. |
| `level_of_detail` | 0x5d5 | Detail of models at a distance, as a factor for their [`LODranges`](client-world-fx-archetypes.md#1-lod-section): 0.5 at `0`, 1 at `0.75` and 2 at `1`. Below `0.75` the most detailed levels given by `MinSpecLOD` are not drawn. |
| `use_environment_maps` | 0x657 | Above `0`: space objects whose archetype names an environment map and room meshes with `EnvMap` are drawn with it. If the video device cannot draw environment maps, the game sets this value to `0` ([GameObj.cpp](../../src/Freelancer/Client/Space/Objects/GameObj.cpp), [RoomControl.cpp](../../src/Freelancer/Client/GameFlow/RoomControl.cpp)). |
| `high_detail_textures` | 0x658 | Detail of textures. Above `0.3`: emissive textures. Above `0.4`: also detail textures. Above `0.5`: also 32-bit textures. Above `0.6`: also full-size textures, if there is enough video memory. |
| `sound_max_dist_scale` | 0x77a | Factor for the maximum distance of every sound (`range` max of its archetype) ([ClientSoundSource.cpp](../../src/Freelancer/Client/Common/Audio/ClientSoundSource.cpp)). |
| `sound_level_of_detail` | 0x77b | Detail of sounds. Above `0.5`: every sound is played as it is. Above `0` and up to `0.5`: `lod1` of the sound is played instead. `0`: `lod2` is played instead. If this link is `NONE`, the sound is silent. |
| `USE_3D_SOUNDS` | 0x77e | Below `1.0`: sounds are panned 2D sounds instead of 3D sounds. Value is read when a sound is loaded. |
| `audio_music` | 0x539 | Music volume, `0 ... 1`. `0.5` gives -10 dB, `0.25` gives -20 dB. The lowest level is -96 dB. |
| `audio_ambient` | 0x584 | Volume of ambient sounds, `0 ... 1`. It works like `audio_music`. |
| `audio_sfx` | 0x538 | Volume of sound effects, `0 ... 1`. It works like `audio_music`. |
| `audio_interface` | 0x583 | Volume of interface sounds, `0 ... 1`. It works like `audio_music`. Interface sounds are always silent in space. |
| `audio_voice` | 0x581 | Volume of voices, `0 ... 1`. It works like `audio_music`. |
| `rtc_performance` | 0x656 | Detail of real-time cutscenes. It switches entries of the `[RtcSlider]` file: a `set` entry is on if this value is at least its threshold, a `set_less` entry if it is below. `fps_20_cap` and `fps_30_cap` have no effect, because [`[Graphics] max_fps`](decomp_extended.md#graphics) limits the frame rate ([RTCSlider.cpp](../../src/Game/Common/Core/RTCSlider.cpp)). |
| `general_graphics` | - | Position of the graphics preset slider on the Options screen: slider shows this value × 100 ([NNPreferencesOptions.cpp](../../src/Freelancer/Client/NeuroNet/NNPreferencesOptions.cpp)). |
| `advanced_graphics` | - | No effect. Game only writes it, always as 0. |
| `default_graphics` | - | Graphics preset that the game has calculated for this computer (see below). *Defaults* on the Options screen sets the preset slider to this value × 100. |
| `skip_transition_scripts` | 0x5d7 | Below `0.5`: transition scripts and room camera movements that can be skipped go straight to their last frame. `1.0`: option TRANSITION SCRIPTS is on. |
| `enable_tooltips` | 0x578 | Tooltips are shown from `0.999` on (default on) ([NNToolTipControl.cpp](../../src/Freelancer/Client/Interface/Controls/NNToolTipControl.cpp)). |
| `enable_rollover` | 0x579 | Rollover help is shown from `0.999` on (default on) ([NNRolloverControl.cpp](../../src/Freelancer/Client/Interface/Controls/NNRolloverControl.cpp)). |
| `cockpit` | 0x5da | Above `0.999`: first-person view shows the cockpit mesh, with head lag and roll ([FirstPersonCamera.cpp](../../src/Freelancer/Client/Space/Cameras/FirstPersonCamera.cpp)). |
| `USE_DYNAMIC_COMM_HEAD` | 0x631 | Above `0`: comm window shows an animated head of the speaker ([HUDComm.cpp](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp)). |
| `DIFFICULTY_SCALE` | 0x57f | Factor for damage that the player's own ship takes in single player (hull, equipment, shield, collision groups, energy drain). Damage dealt by the player, NPC behaviour, loot and rewards do not change. Values are limited to `0 ... 2`. The option has four steps: "God Mode" (0.0), "Easy" (0.5), "Average" (1.0) and "Hard" (1.5). Stock Options screen never shows it, because a page shows only rows 0 to 13 and this is row 18 of `[Video]`. It has no effect in multiplayer. |
| `autohide_maneuver_bar` | 0x613 | Above `0.999`: maneuver bar is shown only while the mouse is over its frame or tab ([HUD_Maneuvers.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Maneuvers.cpp)). |
| `max_submitted_sounds` | 0x687 | Maximum number of sounds at the same time: this value × 100, limited to `8 ... 128`. `optlist.ini` has the default 32, but it has no effect on a first run, because the graphics preset sets this option too (100 sounds at preset 1.0). |

### 3.3 First-run seeding

When `PerfOptions.ini` is missing or invalid, [`SeedGraphicsDefaults`](../../src/Freelancer/Client/NeuroNet/NNPreferencesOptions.cpp) calculates new settings.

1. [`PrefOption::ParseLine`](../../src/Freelancer/Client/NeuroNet/NNPreferencesOptions.cpp) initially treats every default in `optlist.ini` as a percentage. That gives sliders their final scale, but a toggle with a default of `1` temporarily gets `0.01`.
2. `ProbeMachineGraphicsLevel` scores hardware transform and lighting support and video memory (`0.5`, `0.75` or `1.0`). The original CPU speed test could lower this to `0.25` or `0.6`. The decomp skips that test. The client sets `default_graphics` and `general_graphics` to the score and `advanced_graphics` to 0.
3. [`ApplyPercent`](../../src/Freelancer/Client/NeuroNet/NNPreferencesOptions.cpp) applies the defaults from `[Interface]`, `[Audio]` and `[Video]` in file order. Sliders use `Default * 0.01`, toggles turn on if `Default > 0.999` and difficulty uses `Default * 0.5`. The graphics preset (`0x767`) then applies the hardware score to each video option with a preset range.

The client completes these steps before rendering a frame or saving `PerfOptions.ini`. The stock defaults enable the cockpit and transition scripts (`1.00`) and select Average difficulty (`DIFFICULTY_SCALE = 1.00`). Unsupported gamma (`0x534`) and environment map (`0x657`) settings keep their initial values of `0.30` and `1.00`.

Later runs load these saved values directly. *Defaults* restores cockpit and transition settings on the Interface page and difficulty on the Video page.

---

## 4. `Freelancer.ini` client keys

[freelancer.ini](freelancer-ini.md) describes the keys. The client opens the file in the current directory; no command-line switch changes the path ([Config.cpp](../../src/Freelancer/Client/Core/Config.cpp)). If `CLoginMgr::LoadConfig` cannot read it, all defaults stay without a message.

---

## 5. Fonts

### 5.1 Fonts file (`[TrueType]`)

`[Data] fonts = ...` (for example `fonts\fonts.ini`). Loaded by `LoadFonts` ([FontImp.cpp](../../src/Freelancer/Client/Common/Fonts/FontImp.cpp)). One `[TrueType]` section per named font.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | string (<=127 chars) | empty | Name that `font = ...` keys of UI definitions use (case-insensitive). If a name occurs twice, the **first** font counts. |
| `font` | string (<=127 chars) | empty | Name of the Windows font. |
| `fixed_height` | number | `0.0` | Font height as a fraction of the screen height ([FontImp.h](../../src/Freelancer/Client/Common/Fonts/FontImp.h)). This font is never bold, italic or underlined. Value is not checked. |

A font that cannot be created logs `failed to create FONT font <nickname>` and is not counted; loading continues.

`[FontFiles]` (repeated, decomp only) names font files that the game loads before it creates the fonts, so they need no installation:

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| any name | path (repeated) | none | Decomp only. Font file, relative to the data folder. Font is available only to the game. A file that cannot be loaded logs a warning. |

### 5.2 Rich fonts file

`[Data] rich_fonts = ...`. Loaded by `LoadRichFontsFromINI` ([RichFonts.cpp](../../src/Freelancer/Client/Common/Fonts/RichFonts.cpp)); defines the 32 numbered fonts and the text styles used by rich-text windows.

`[TrueType]` (repeated; each `font` line defines one numbered font):

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `font` (repeated) | int, string, int | none | `font = <index>, <face name>, <size>`. Index is `0 ... 31`. Larger index is ignored without a message. Size is an integer. Font is never bold, italic or underlined. |

`[Style]` (repeated; one text style per section; the style is registered at the end of the section):

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `name` | string | previous section's id, or `0` for the first | Name of the style. Only its **16-bit hash** is stored as style id. A `[Style]` without `name` replaces the previous style, or style `0` if it is the first. |
| `font` | int | not set | Font index (into the `[TrueType]` table, `0 ... 31`; stored in 5 bits, not validated). |
| `bold` | bool | not set | `true`/`1`/`false`/`0`. |
| `italic` | bool | not set | `true`/`1`/`false`/`0`. |
| `underline` | bool | not set | `true`/`1`/`false`/`0`. |
| `color` | int, int, int | not set | Red, green and blue, each `0 ... 255`. Style has no alpha. |
| `justify` | string | not set | `left`, `center` or `right` (case-insensitive). Any other word is ignored. Each valid line adds a setting. |

"Not set" means the attribute is not overridden by the style, so the text keeps whatever the surrounding style specifies.

---

## 6. Mouse cursors: `mouse.ini`

Fixed name `mouse.ini`, relative to Data. The same file is loaded twice: as a shape database (`[Texture]`/`[Shape]` sections, see [client-audio-misc.md](client-audio-misc.md#5-shape-databases-texture-and-shape)) and by `LoadCursors` ([Mouse.cpp](../../src/Freelancer/Client/Common/Mouse.cpp)) for the `[Cursor]` sections. At most **20** cursors are kept; further `[Cursor]` sections are ignored with a warning. Cursor names are looked up case-insensitively; the code looks up `DEFAULT` (the cursor most recently set as default), `Arrow`, `Cross`, `Stretch`, `fire`, `fire_friendly`, `fire_neutral`, `friendly`, `hostile`, `neutral`. A cursor that does not exist logs `missing cursor`.

`[Cursor]` (repeated). Keys that come **before** `nickname` in a section are skipped, and a section without `nickname` is dropped, so write `nickname` first.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | string | none | Cursor name. |
| `shape` | string (<=23 chars) | empty | Name of a shape from `[Shape]` sections of this file. |
| `hotspot` | number, number | `0, 0` | Click point of the cursor, in pixels from its corner. |
| `blend` | number -> int | `1` | How the cursor image is blended with the screen (source factor / destination factor): `0` = no blending, `1` = one / one, `2` = one / inverse source colour, `3` = source alpha / one, `4` = source alpha / inverse source alpha (normal transparency), `5` = source alpha / inverse source colour. |
| `color` | number ×4 | `255,255,255,255` | Colour of the cursor: R, G, B, A, each limited to `0 ... 255`. Alpha of `0` counts as `255`. |
| `anim` | string, number, number | none | Animated cursor: `anim = <format>, <frames>, <fps>`. Each frame is a shape of its own. `<format>` is the shape name with a placeholder for the frame number, for example `%d`, which starts at 0. `<frames>`: number of frames. A value below 1 logs an error and counts as 1. `<fps>`: frames per second. `0`: only frame 0 is shown. |
| `angle` | number | `0` | Rotation of the cursor image about its hotspot, in radians. A `spin` other than 0 replaces it. |
| `spin` | number | `0` | Cursor image rotates at this speed, in radians per second. `0`: it has the fixed `angle`. |
| `scale` | number | `1.0` | Size factor for the cursor image and its `hotspot`. At `1`, one pixel of the shape is one pixel on a screen that is 800 pixels wide, and it grows with the screen width. On a screen wider than 4:3 the decomp uses the width of a 4:3 screen of the same height. Value is not checked. |

---

## 7. Cameras and cockpits

### 7.1 `cameras.ini`

Fixed name `cameras.ini` ([SpaceApp.cpp](../../src/Freelancer/Client/Space/SpaceApp.cpp)), resolved with `GetFullFilename` (Data root). Each section names one camera and each key is passed to that camera's property setter as a raw string.

| Section | Camera |
|---|---|
| `[WinCamera]` | the user-interface (window) camera |
| `[CockpitCamera]` | first-person cockpit camera |
| `[ThirdPersonCamera]` | chase camera |
| `[TurretCamera]` | turret camera |
| `[RearViewCamera]` | rear-view camera |
| `[DeathCamera]` | camera used after the player's ship is destroyed |

No program reads the section `[ChaseCamera]` of the original's file. Every key goes to `SetProperty(name, value)`. Recognised keys (the same four for every camera; only the first parameter of the value is used and it is converted with `atof`, [SpaceCamera.cpp](../../src/Freelancer/Client/Space/Cameras/SpaceCamera.cpp)):

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `fovx` | number | `70` (game cameras), `54.432` (`[WinCamera]`) | **Full** horizontal field of view in degrees on a 4:3 screen. Wider screens show more at the sides. |
| `fovy` | number | from `fovx` | **Full** vertical field of view in degrees. It replaces `fovx`. If both keys are present, the last one counts. |
| `znear` | number | `3` (game cameras), `0.1` (`[WinCamera]`) | Near clipping distance in metres. Geometry closer to the camera is not drawn. Cockpit mesh has its own near plane of `0.05` m. |
| `zfar` | number | `250000` (game cameras), `1000` (`[WinCamera]`) | Far clipping distance in metres. Geometry farther from the camera is not drawn. In game cameras this value has no visible effect, because the game replaces it in every frame with the draw range + 1,000 m. |

Not validated. The game cameras (`CockpitCamera`, `ThirdPersonCamera`, `TurretCamera`, `RearViewCamera`, `DeathCamera`) also store the field of view set by `fovx`/`fovy` as their resting angle ([GameCam.cpp](../../src/Freelancer/Client/Space/Cameras/GameCam.cpp)).

### 7.2 Cockpit files

The client-side ship archetype key `cockpit = <path>` ([CliArch.cpp](../../src/Freelancer/Client/Common/CliArch.cpp), see [client-world-fx-archetypes.md](client-world-fx-archetypes.md)) names the cockpit file, relative to Data. When the ship has no cockpit, the game logs `ship has no cockpit definition` and uses `cockpits\cockpit.ini` ([CockpitLoad.cpp](../../src/Freelancer/Client/Space/CockpitLoad.cpp)). Four camera loaders read the same file in sequence. Each uses only its own section.

**First person**: `CFirstPersonCamera::Load` ([FirstPersonCamera.cpp](../../src/Freelancer/Client/Space/Cameras/FirstPersonCamera.cpp)). A missing file logs a warning but loading goes on. A section `[Camera]` logs `no longer supported`.

| Section | Key | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `[Cockpit]` | `mesh` | string | empty | Cockpit model. With an empty value no mesh is loaded. If the model has a part whose name contains `cam`, that part sets the position and orientation of the head. |
| `[Cockpit]` | `material_library` | string | empty | Material library of the cockpit mesh. |
| `[Cockpit]` | `head_turn` | number, number | - | Set in the original's files, not read. |
| `[Cockpit]` | `int_brightness` | number | - | Set in the original's files, not read. |
| `[CockpitCamera]` | `znear` | number | - | Not read here, although two of the original's files set it. Key works in `cameras.ini`. |

After loading, the field of view of the cockpit camera must be 4:3 (`tan(half fovx) / tan(half fovy)` within 0.05 of 1.333) or `cockpit aspect ... is not PC-compatible?` is logged (warning only).

**Third person**: `CThirdPersonCamera::Load` ([ThirdPersonCamera.cpp](../../src/Freelancer/Client/Space/Cameras/ThirdPersonCamera.cpp)). No key is read. A `[ThirdPerson]` section logs `obsolete`. The ship archetype holds the chase-camera parameters (section 7.3). The same 4:3 check applies.

**Turret**: `CTurretCamera::Load` ([TurretCamera.cpp](../../src/Freelancer/Client/Space/Cameras/TurretCamera.cpp)). `[Turret]` logs `obsolete`.

| Section | Key | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `[TurretCamera]` | `tether` | number ×3 | `0, 5, 25` | Camera offset from the turret mount (x, y, z). |
| `[TurretCamera]` | `yaw_rotate_speed` | number | `2.0` | Turret view turns left and right at this speed, in radians per second. With the mouse it turns at full speed when the cursor is at the left or right edge of the screen, and slower towards the centre. Mouse steers while its left button is held or mouse flight is locked, after 0.25 s. Camera follows this movement smoothly (`accel_speed`). |
| `[TurretCamera]` | `pitch_rotate_speed` | number | `1.5` | Turret view turns up and down at this speed, in radians per second. It works like `yaw_rotate_speed`: with the mouse, full speed is at the top or bottom edge of the screen. |
| `[TurretCamera]` | `accel_speed` | number | `5.0` | How quickly the turret camera follows steering. A higher value follows faster. In each frame the camera turns by the fraction `frame time * accel_speed` of the remaining angle. From 1 on it follows at once. |

**Rear view**: `CRearViewCamera::Load` ([RearViewCamera.cpp](../../src/Freelancer/Client/Space/Cameras/RearViewCamera.cpp)). `[RearView]` logs `obsolete`.

| Section | Key | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `[RearViewCamera]` | `view_position` | number ×3 | `0, 5, 20` | Camera position behind the ship (x, y, z). Missing components count as `0`. |

### 7.3 Ship archetype camera keys

[`CCliShipArchetype::Read`](../../src/Freelancer/Client/Common/CliArch.cpp) reads the per-ship chase-camera keys of `shiparch.ini` (camera offset, turn limits and smoothing), listed under [ship keys and defaults](client-world-fx-archetypes.md#3-ship).

---

## 8. Intro screen configuration: `[Data] intro`

`LoadIntroConfigFromINI` ([DataConfigProgress.cpp](../../src/Freelancer/Client/Core/DataConfigProgress.cpp)); path resolved against Data. A missing file leaves everything empty. The sections `[Images]` and `[IntroBases]` are read.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `TgaPath` | string (<=63 chars) | empty | Folder or prefix of the intro images. |
| `ScreenType`, `ScreenExit`, `ScreenReset`, `Screen1` ... `Screen4` | - | - | Not used. |
| `bDrawScripts` | bool | `true` | `true`: intro base of `[IntroBases]` is shown behind the main menu, and its scripts run. `false`: main menu is shown without it. `1` and `0` work too. |

`[IntroBases]` (not in the original) names the backgrounds of the main menu. The original picks `Intro1_Base`, `Intro2_Base` or `Intro3_Base` at random at start-up and keeps it.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `base` | string | none | Repeatable. Nickname of a `[Base]` of `universe.ini`. The menu shows the start room of the base, with its scene and music, and picks one of the bases at random. An unknown base is logged and left out. Without any base the menu has a black background, and an error is logged. |
| `random_intro_on_menu_visit` | bool | `false` | `true` picks a base at each visit of the main menu, `false` keeps the first until the game is closed. |

Example (synthetic):

```ini
[IntroBases]
random_intro_on_menu_visit = true
base = Menu_City_Base
base = Menu_Nebula_Base
```
