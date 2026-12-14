# Developer switches: the `[Developer]` section of freelancer.ini

Freelancer 1.1 includes developer tools such as map teleportation and menu layout frames, but
ships without a menu to enable them. The decomp adds a `[Developer]` section to `freelancer.ini`.

In `bin\freelancer.ini`, uncomment the switches you want and restart the game or server.
The section header is already active. The template leaves every switch off.
[Section and key names](ini/parsers.md) are case-insensitive.

The client reads its settings at startup. Content.dll reads `missions_cannot_fail` when it
creates the first mission script. FLServer reads `server_traffic_panes` when it creates its window.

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

Each process reads its own settings. The game never sends these switches over the network.
For example, only the server can enable `missions_cannot_fail` in multiplayer. Using developer
switches to gain an advantage on someone else's server is cheating.

## Keys

| Key | What it does | Original address | Single player / multiplayer | Limits |
|---|---|---|---|---|
| `allow_multiple_instances` | Several clients run on one machine. Without the key a second client exits with code 1. | single-instance mutex `FreelancerClient`, `0x005b2f87..0x005b2fac` | Client. The decomp decides right after `WinMain` has changed to the program folder, where it reads the key; the original decides before that. See [deviations.md](deviations.md). | The clients share the user folder (saves, `PerfOptions.ini`, `FLSpew.txt`). |
| `nav_map_teleport` | Opening the nav map displays "TELEPORT TO?", including during mission briefings. In space, the first click on the system map moves the ship to that point on the map plane and preserves orientation and velocity. This click replaces the object tools. Dragging does not trigger teleportation. Reopen the map to teleport again. | nav map flag `+0x818`, stored at `0x00494627`; click handler `0x00497fa7` | Client. In multiplayer the client moves its own ship; the new position travels as an ordinary position update. | The ship can land inside a planet, station, sun or field. A map that shows another system gives a point that is used in the current system. Trade lane travel and autopilot continue from the new point. Mission triggers on the way are skipped. |
| `nav_map_zone_outlines` | Every zone of the current system is drawn on the system map as thin red outlines: spheres and ellipsoids as rings, boxes as their top rectangle, cylinders as their side rectangle. | nav map flag `+0x898`, stored at `0x0048e337`; drawing `0x0049aa30` | Client, display only. | Many lines in systems with many zones. Zone extents that the stock map does not show become visible. |
| `run_when_inactive` | A windowed single-player game keeps simulating and drawing while inactive (including loading screens). The original's flag only kept simulation running without drawing; the mouse is still released when unfocused. | `DAT_0067a438`, read at `0x005b2667` | Client, windowed single player only (see notes below; `[Display] draw_when_inactive` covers multiplayer too). | The game continues while away, including combat. |
| `missions_cannot_fail` | Suppresses story mission failures from `Act_ChangeState` with `FAIL`, countdown warnings and friendly fire. Success conditions and random missions still work. | mission script flag `+0x2b0`, stored at `0x06eb7793`, tested at `0x06eb9730` (content.dll) | Read by Content.dll from the `freelancer.ini` next to the program that runs it, when the first mission script is created; the file is read into memory, so the read draws no loading screen frame. Single player: the same file as the client. Multiplayer: the server's file counts; a client's key has no effect on a server. FLServer.exe also reads `SrvLocal-freelancer.ini` for its own settings; Content.dll does not, so the key has no effect there. The stock `[Initial MP DLLs]` starts no story missions, so the key has an effect on a server only if its operator adds them. | Missions that require failure to progress can stall. Saving preserves that state. |
| `menu_layout_frames` | A red frame round each element (text, text button, list, mesh, character preview) of the `PAGE_*` menu screens: server list, character selection and creation, account selection, credits. | `DAT_0067dbc4`, read at `0x00599ce0`, `0x0059a310`, `0x0059a6a0`, `0x0059ab6c`, `0x0059bda0` | Client, display only. | The frame is drawn before the element's own tests of its visibility and of `[INTERFACE]`. The frame code leaves texturing, culling, depth test and blending switched off for the element's own drawing that follows; the original does the same. |
| `server_traffic_panes` | Adds five traffic panes to FLServer's status bar alongside message and uptime: traffic (`%.2f kbi, %.2f kbo`), `Connects: %02d`, throughput (`%03.2f kbp/s`), `PktOut: %05d`, and `PktIn: %05d`. Connects the original's five unwired status handlers using placeholder IDs `0xe706`, `0xe708..0xe70b` of `ServerResources.dll`. | `CMainFrame::OnUpdateTraffic` `0x004121a0`..`OnUpdatePacketsIn` `0x00412430`; `OnTimer` `0x00412670` (FLServer.exe) | Dedicated server (`FLServer.exe`) only; read from `freelancer.ini` beside FLServer.exe when the window is created. | Counters sum per-client DirectPlay guaranteed traffic (drop on disconnect; throughput wraps if a client leaves; sampling stops with 0 or >16 clients). See sizing notes below. |
| `option` | Use one `option = <name>, <value>` line per setting. The last value for each name wins. | descriptor table `0x006143b8`, values `0x00679be8`, accessor `0x005792b0` | Client. | Depends on the entry. |

### Notes on `run_when_inactive` and `server_traffic_panes`

- **`run_when_inactive`**: Exclusive full screen is unaffected. Multiplayer already keeps simulating while inactive in the original, though its picture still pauses unless `[Display] draw_when_inactive` is set. Because the client decides whether to draw when the window loses focus, deactivating during single-player menus keeps drawing if the last click started a multiplayer connection. If the display device is lost while inactive (e.g. workstation locked), the client ticks at roughly 1 fps until the device returns.
- **`server_traffic_panes`**: Read from `freelancer.ini` beside `FLServer.exe` (not `SrvLocal-freelancer.ini`) after status bar creation and before pane sizing. Throughput is the 1-second byte delta in kbit/s (reads `0` if sampled under 1 s apart, wraps high if a client disconnects and lowers the sum). Each pane is measured in the status bar font at its maximum value (32-bit byte/bit sums, 128 clients, 31-bit packet counts), with message width kept at 999-day uptime width and minimum window width enlarged to fit all seven panes (~730 / 920 / 1130 px at 100% / 125% / 150% DPI scaling). Without the key, panes and window sizing match the original.

## Developer option table

The original game reads 70 options from 71 table rows. One option appears twice. Each row
stores a name, value and group flag. About 200 places in the game read the table, but the
original game omits the editing menu.

- Use `option = <name>, <value>` to update all matching rows before the first read.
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
| 0x0a | `HUD` | 1 | 0: the flight HUD off (for screenshots). |
| 0x0b | `SHIP WIRES` | 1 | 0: ship wireframes off, the target view as well. |
| 0x0c | `TARGET WINDOW LOCK` | 0 | 1: the target view looks at the target in the target's own frame instead of along the player's line of sight. |
| 0x0e | `DRAW MOUSE` | 1 | 0: mouse cursor off. |
| 0x13 | `DRAW TEXT CONTROLS` | 1 | 0: NeuroNet text controls and tooltips off. |
| 0x14 | `DRAW BUTTON CONTROLS` | 1 | 0: NeuroNet buttons off. |
| 0x15 | `DRAW STATIC CONTROLS` | 1 | 0: static controls off. |
| 0x16 | `DRAW SCROLL BAR CONTROLS` | 1 | 0: scroll bars off. |
| 0x17 | `INVERSE MOUSE` | 0 | 1: mouse flight with the vertical axis inverted. |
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
| 0x36 | `AUTO_AIM` | 0 | 5, with `[PLAYER]` above 0: the aim point no longer snaps onto a lead marker under the cursor. |
| 0x37 | `DISABLE_COLLIDE` | 0 | Not 0: collisions of the player's own ship off, see below. |
| 0x38 | `SURFACE_HIT_EFFECTS` | 1 | 0: surface hit effects off. |
| 0x39 | `SPLASH_HIT_EFFECTS` | 0 | 1: splash hit effects also on the player's own ship. |
| 0x3b | `AMBIENT` | 0 | n: n added to each channel of the system's ambient light; a sum above 255 is cut to 255, a negative sum wraps round. |
| 0x3e | `LIKE_PETAL` | 0 | 1: base rooms without characters and ships. |
| 0x40 | `ALCHEMY_LOD` | 1 | 0: particle level of detail off. |
| 0x43 | `BATCH_PARTICLES` | 0 | 1: particles drawn through the material batcher (another drawing order). |
| 0x44 | `USE_DYN_VB` | 1 | A value other than 1: dynamic vertex buffers off. |
| 0x45 | `COPY_TO_DYN_VB` | 1 | A value other than 1: copying into dynamic vertex buffers off. |

**Collision checks**

With `DISABLE_COLLIDE` set to a nonzero value, the client disables collisions for the current
ship and its attachments on each update. This also covers a recharged shield, launch, trade lane
exit, respawn and ship replacement. The original code only reacts to changes after the first
read, so editing the original default alone has no effect.

The following behaviour comes from the code. Without a physics collision entry, the ship
avoids collisions and local ray hits. The client skips atmosphere and corona checks and
reports no collision damage. Single player runs the entire simulation locally. In multiplayer
the server and other clients continue their own checks. Explosion damage remains unverified.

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
