# Developer switches in freelancer.ini

This page documents the `[Developer]` section that the decomp adds to `freelancer.ini`, for
contributors and testers: how to enable a key, which process reads it and when, the original
address of the flag or code it controls, the log lines and the developer option table. What each feature does and how
the code implements it is in the guide [Developer switches, unused data hooks and unfinished
features](architecture/dormant-features.md). Type, default and a one-line meaning of each key are
in the [freelancer.ini reference](ini/freelancer-ini.md#developer).

In `bin\freelancer.ini`, uncomment the switches you want and restart the game or server.
The section header is already active. The template leaves every switch off.
[Section and key names](ini/parsers.md) are case-insensitive.

**Example configuration**

```ini
[Developer]
allow_multiple_instances = true
nav_map_teleport = true
nav_map_zone_outlines = true
run_when_inactive = true
missions_cannot_fail = true
menu_layout_frames = true
server_traffic_panes = true
option = INVERSE MOUSE, 1
option = HUD, 0
```

**Startup messages**

- Check `%LOCALAPPDATA%\Freelancer\FLSpew.txt` for enabled client switches, for example
  `Developer: nav_map_teleport is on`. Each `option` line produces a confirmation
  (`Developer: option <name> is <value>`) or a warning. The client reads
  `allow_multiple_instances` before opening the log.
- The process running the mission logs `missions_cannot_fail`. FLServer writes to its console
  and to the file specified by `-l<file>`. The `server_traffic_panes` message follows
  "Loading initial data..." at log level 3 or higher (default 4).

## Multiplayer

Each process reads the `freelancer.ini` in the folder of its own EXE. The game sends no switch
value over the network, so in multiplayer only the server's own `missions_cannot_fail` applies.
In multiplayer the `nav_map_teleport` button asks the server with the chat command `/teleport`.
A decomp server moves the ship only for an administrator account; an original server sends the
line back as chat text and the ship stays. On someone else's server, use
`option = DISABLE_COLLIDE` only with the permission of the server operator. Using developer
switches to gain an advantage there is cheating.

## Keys

| Key | Process and read time | Original address | Feature |
|---|---|---|---|
| `allow_multiple_instances` | freelancer.exe, right after `WinMain` has changed to the program folder. The original tests its single-instance mutex before that change, see [deviations.md](deviations.md). | single-instance mutex `FreelancerClient`, `0x005b2f87..0x005b2fac` | Several clients on one machine. They share the user folder (saves, `PerfOptions.ini`, `FLSpew.txt`). |
| `nav_map_teleport` | freelancer.exe, at client start. Shows the nav map's TELEPORT button, which the decomp adds. | nav map flag `+0x818`, stored at `0x00494627`; click handler `0x00497fa7` | [Nav map teleport](architecture/dormant-features.md#nav-map-teleport-nav_map_teleport) |
| `nav_map_zone_outlines` | freelancer.exe, at client start. Display only. | nav map flag `+0x898`, stored at `0x0048e337`; drawing `0x0049aa30` | [Zone outlines on the system map](architecture/dormant-features.md#zone-outlines-on-the-system-map-nav_map_zone_outlines) |
| `run_when_inactive` | freelancer.exe, at client start | `DAT_0067a438`, read at `0x005b2667` | [Background execution](architecture/dormant-features.md#background-execution-run_when_inactive) |
| `missions_cannot_fail` | Content.dll, in the process that runs the missions, when the first mission script is created. Content.dll reads the `freelancer.ini` next to that process's EXE into memory, so the read draws no loading screen frame. Single player: the client's file. Multiplayer: the server's file, and a client's key has no effect on a server. FLServer.exe also reads `SrvLocal-freelancer.ini` for its own settings. Content.dll does not, so the key has no effect there. The stock `[Initial MP DLLs]` starts no story missions, so the key has an effect on a server only if its operator adds them. | mission script flag `+0x2b0`, stored at `0x06eb7793`, tested at `0x06eb9730` (content.dll) | [Mission failure prevention](architecture/dormant-features.md#mission-failure-prevention-missions_cannot_fail) |
| `menu_layout_frames` | freelancer.exe, at client start. Display only. | `DAT_0067dbc4`, read at `0x00599ce0`, `0x0059a310`, `0x0059a6a0`, `0x0059ab6c`, `0x0059bda0` | [Menu layout frames](architecture/dormant-features.md#menu-layout-frames-menu_layout_frames) |
| `server_traffic_panes` | FLServer.exe only, from the `freelancer.ini` beside FLServer.exe (not `SrvLocal-freelancer.ini`), when the window is created: after the status bar is created and before the panes are sized. | `CMainFrame::OnUpdateTraffic` `0x004121a0`..`OnUpdatePacketsIn` `0x00412430`; `OnTimer` `0x00412670` (FLServer.exe) | [Traffic panes in the server window](architecture/dormant-features.md#traffic-panes-in-the-server-window-server_traffic_panes) |
| `option` | freelancer.exe, at client start | descriptor table `0x006143b8`, values `0x00679be8`, accessor `0x005792b0` | [Developer options](architecture/dormant-features.md#developer-options-option--name-value), entries in the [developer option table](#developer-option-table) |

## Developer option table

The guide section [Developer options](architecture/dormant-features.md#developer-options-option--name-value)
describes the option table of the original and how the decomp applies the `option` lines.

- Use one `option = <name>, <value>` line per setting. For a name on several lines, the last value applies.
- Names ignore case but preserve spaces (`INVERSE MOUSE`) and brackets (`[INTERFACE]`).
- Values are 32-bit integers parsed by `atoi`. For example, `0x10` parses as zero.
- Unknown names and missing values (`option = HUD` or `option = HUD,`) produce a warning in
  `FLSpew.txt`. The game ignores the line.

### Entries with a reader

The table uses the original indices, names and defaults. Set a group header to 0 to disable the
whole group. Some checks accept any nonzero or positive value, as indicated below.

| Index | Name | Default | Effect |
|---|---|---|---|
| 0x06 | `[INTERFACE]` | 1 | 0: no interface controls, no HUD, no mouse cursor, no text windows. |
| 0x08 | `TEXT` | 1 | 0: font strings off. |
| 0x09 | `NEURONET` | 2 | 0: NeuroNet controls off. Only 0 is tested. |
| 0x0a | `HUD` | 1 | 0: no gauges, contact rows, target brackets and cruise bar (for screenshots). The corner panels, the weapon list and the NeuroNet buttons stay until `[INTERFACE]` is also 0. |
| 0x0b | `SHIP WIRES` | 1 | 0: ship wireframes off, the target view as well. |
| 0x0c | `TARGET WINDOW LOCK` | 0 | 1: the target view looks at the target in the target's own frame instead of along the player's line of sight. |
| 0x0e | `DRAW MOUSE` | 1 | 0: mouse cursor off. |
| 0x13 | `DRAW TEXT CONTROLS` | 1 | 0: NeuroNet text controls and tooltips off. |
| 0x14 | `DRAW BUTTON CONTROLS` | 1 | 0: NeuroNet buttons off. |
| 0x15 | `DRAW STATIC CONTROLS` | 1 | 0: static controls off. |
| 0x16 | `DRAW SCROLL BAR CONTROLS` | 1 | 0: scroll bars off. |
| 0x17 | `INVERSE MOUSE` | 0 | 1: mouse flight with the vertical axis inverted. The stock Controls screen has no such option. |
| 0x18 | `LIGHTING` | 2 | 0: flat lighting. Only 0 is tested. |
| 0x19 | `[BACKGROUND]` | 1 | 0: stars, background and space dust off. |
| 0x1a | `STARS` | 1 | 0: star sphere off. |
| 0x1b | `[OBJECTS]` | 1 | 0: ships, characters, solars and other objects off. |
| 0x1c | `CHARACTERS` | 1 | 0: characters in rooms off. |
| 0x1d | `SHIPS` | 1 | 0: ships off. |
| 0x1e | `PROJECTILES` | 1 | 0: projectiles not drawn. |
| 0x1f | `DEBRIS` | 1 | 0: debris not drawn. |
| 0x20 | `SOLAR` | 1 | 0: solars not drawn. |
| 0x21 | `ASTEROIDS` | 1 | 0: asteroids off. |
| 0x22 | `DYN_ASTEROIDS` | 1 | 0: dynamic asteroids off. |
| 0x23 | `PLANETS` | 1 | 0: planets off. |
| 0x24 | `SUN` | 1 | 0: suns off. |
| 0x25 | `[EFFECTS]` | 1 | 0: effects off. |
| 0x26 | `PARTICLES` | 1 | 0: particles off. |
| 0x27 | `NEBULA` | 1 | 0: nebulae off. |
| 0x28 | `SUN_EFFECTS` | 1 | 0: sun glow and lens flare off. |
| 0x29 | `FLASHLIGHTS` | 1 | 0: lights off. 1: lights with flares. Another value: the lights of ship equipment without flares (`0x004fdfe0` tests 0 and 1), the running lights of room props and of equipment visual sets with flares (`0x00558000` tests 0); the fixed lights of a base room are updated and their flares drawn only for a value above 0 (`0x0044ac57`, `0x0044b760`), so a negative value switches those off. |
| 0x2a | `TRADE_LANES` | 1 | 0: trade lane effect off. |
| 0x2b | `SHADOWS` | 1 | 0: room shadows off. |
| 0x2c | `ASTEROID_EXT` | 2 | 0: asteroid field extras (bands, their distant pieces, billboards) off. 1: without billboards. 2: all. The places test differently for other values: the band update runs only for 1 and 2 (`0x005223dd`), the distant band pieces are drawn for every value but 0 below 3 (`0x0051ba73`, `0x0052287a`), the billboards for every value above 1. So a negative value keeps the distant pieces (with bands that are not updated) and drops the billboards; 3 or more drops the bands and keeps the billboards. |
| 0x2d | `[AUDIO]` | 1 | 0: pitch bend off, and the number of sounds at once is 128 instead of `max_submitted_sounds`. |
| 0x34 | `PITCH_BEND_SOUNDS` | 1 | 0: engine pitch bend off. |
| 0x35 | `[PLAYER]` | 0 | Tested together with `AUTO_AIM`. |
| 0x36 | `AUTO_AIM` | 0 | 5, with `[PLAYER]` above 0: the aim point does not snap onto a lead marker under the cursor. |
| 0x37 | `DISABLE_COLLIDE` | 0 | Not 0: collisions of the player's own ship off on this client, see [collisions of the player's ship](architecture/dormant-features.md#collisions-of-the-players-ship-disable_collide). |
| 0x38 | `SURFACE_HIT_EFFECTS` | 1 | 0: surface hit effects off. |
| 0x39 | `SPLASH_HIT_EFFECTS` | 0 | 1: splash hit effects also on the player's own ship. |
| 0x3b | `AMBIENT` | 0 | n: n added to each channel of the system's ambient light; a sum above 255 is cut to 255, a negative sum wraps round. |
| 0x3e | `LIKE_PETAL` | 0 | 1: base rooms without characters and ships. |
| 0x40 | `ALCHEMY_LOD` | 1 | 0: particle level of detail off. |
| 0x43 | `BATCH_PARTICLES` | 0 | 1: particles drawn through the material batcher (another drawing order). |
| 0x44 | `USE_DYN_VB` | 1 | A value other than 1: dynamic vertex buffers off. |
| 0x45 | `COPY_TO_DYN_VB` | 1 | A value other than 1: copying into dynamic vertex buffers off. |

### Entries without a reader

The game ignores the following options even when you set them.

 `[OUTLINES]`, `PHYS WIRES`, `PHYS SPHERES`, `SHIELDS`, `PHANTOMS`, `HOTSPOTS`, `BUTTONS`, `AUTO OPEN TARGET WINDOW`, `DISPLAY SHIP IDS`, `DISPLAY INTERFACE TIMING`, `DISPLAY PLAYER STATS`, `SWITCHING TARGETS CLEARS MANEUVER`, `VOL_MUSIC`, `VOL_VOICE`, `VOL_SFX`, `VOL_INTERFACE`, `VOL_AMBIENCE`, `VOICE PROFILE OFFSET`, `[MISC]`, `DETAIL_LEVELS`, `CHAR_PLACES`, `LIGHTS_DEBUG`, `COMM_LOG`, `[ALCHEMY_DEBUG]`.

## Source

| Part | File |
|---|---|
| Client reader (all client keys but `allow_multiple_instances`) | [DeveloperSwitches.cpp](../src/Freelancer/Client/Core/DeveloperSwitches.cpp) |
| `allow_multiple_instances` | [Main.cpp](../src/Freelancer/Client/Core/Main.cpp), `ClientAllowsMultipleInstances` and `WinMain` |
| `run_when_inactive` | [Window.cpp](../src/Freelancer/Client/Core/Window.cpp), `OnActivateApp`, `ClientAppDrawsFrames`; [RenderMgr.cpp](../src/Freelancer/Client/Core/RenderMgr.cpp), `RenderMgrFrameReadyToDraw`; their callers `TryBeginFrame` (RenderMgr.cpp) and [LoadingScreen.cpp](../src/Freelancer/Client/Interface/LoadingScreen.cpp) (`CLoadingScreen::Update`) |
| `missions_cannot_fail` | [Developer.cpp](../src/Game/Content/Core/Developer.cpp) |
| `server_traffic_panes` | [MainFrame.cpp](../src/FLServer/MainFrame.cpp), `ReadServerTrafficPanesSwitch`, `CMainFrame::OnCreate`, `CMainFrame::SizeTrafficPanes`, `CMainFrame::OnGetMinMaxInfo` and the message map; the notice in `WriteServerTrafficPanesNotice`, called from `CFLServerApp::InitInstance` in [FLServerApp.cpp](../src/FLServer/FLServerApp.cpp) |
| The option table | [GameOptions.cpp](../src/Freelancer/Client/Core/GameOptions.cpp) |
| `DISABLE_COLLIDE` | [ClientShipGameobj.cpp](../src/Freelancer/Client/Space/Objects/ClientShipGameobj.cpp), `CClientShipGameobj::Update` |
| Layout frames | [UIPage.cpp](../src/Freelancer/Client/Interface/UIPage/UIPage.cpp), `g_UIPageLayoutFrames`, and the `Draw` functions of the `UI*.cpp` files beside it |
