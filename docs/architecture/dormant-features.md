---
title: Developer switches, unused data hooks and unfinished features
summary: The [Developer] section of freelancer.ini that the decomp reads to activate debug code of the original game, data edits and launch options for features that no stock file uses (with the CB-176 fix for effect meshes), and the features that stay unreachable because nothing activates them or code or data is missing.
cover: media/dormant-features/cover.svg
tags: [Modding, Effects, Missions]
audience:
  - modders
  - contributors
symbols:
  - LoadDeveloperSwitches
  - CNNNavMap::MouseEvent
  - CNNNavMap::DrawZoneOutlines
  - UIPageDrawLayoutFrame
  - CMissionScript::SetDesiredMissionState
  - CMainFrame::OnCreate
  - GetGameOption
  - AlchemyImpl::CFXMeshAppearance::EmitOne
  - Server::IServerImpl::ReqDifficultyScale
  - NebulaLightning::Draw
depends_on: []
pipeline_test: false
---

## Scope

This guide documents code of the original game that the stock game with its stock data and settings never runs, in three groups.

| Group | How the code is reached | Features |
|---|---|---|
| Developer switches | One line in the `[Developer]` section of `freelancer.ini`. The section is decomp-only; the original stores fixed values to the same flags. | Nav map teleport, zone outlines, menu layout frames, mission failure prevention, background execution, server traffic panes, the 70 developer options |
| Data edits and launch options | A change to a stock data file, a new data entry or a command-line flag | Trade lane tube effect, difficulty scale and God Mode, unbound maneuver commands, autosave quick start, `turret_sound`, unused trigger keys, administrator accounts |
| Unreachable and unfinished features | Not reachable: nothing activates the code, or code or data is missing | Shield intruder test, faction feeling packets, server debug menu and account dialogs, nebula lightning, mission debug texts, asteroid ring of the main menu |

Two bug fixes apply to this code and are always active: [CB-176](../retail_bugs_fixed.md#cb-176) (effect mesh appearances load no mesh) makes the trade lane tube visible, and XS-009 in [retail_bugs_fixed.md](../retail_bugs_fixed.md) (nebula lightning reads a null texture) prevents a crash with modded nebula data. A further decomp difference: the original ignores a `DISABLE_COLLIDE` value that is set before the first read; the decomp applies it.

The guide is for modders who use these features in their data or for testing, and for contributors who change the code. The [developer switch reference](../developer_switches.md) lists every key with its original addresses, log lines and limits, including `allow_multiple_instances`, which has no counterpart in the original.

## Readers of the [Developer] section

Each process reads the `freelancer.ini` in the folder of its own EXE. The game sends no switch value over the network.

| Key | Reader | Read when | Original value |
|---|---|---|---|
| `nav_map_teleport`, `nav_map_zone_outlines`, `menu_layout_frames`, `run_when_inactive`, `option` | [[LoadDeveloperSwitches]] in Freelancer.exe | Client start | Fixed 0, or the option table defaults |
| `missions_cannot_fail` | [[ContentMissionsCannotFail]] in Content.dll | The first mission script is created, in the process that runs the missions | 0 |
| `server_traffic_panes` | [[CMainFrame::OnCreate]] in FLServer.exe | The server window is created | Two status bar panes |

```mermaid
flowchart LR
  Ini["freelancer.ini [Developer]"] --> Client["LoadDeveloperSwitches"]
  Ini --> Content["ContentMissionsCannotFail"]
  Ini --> Server["CMainFrame::OnCreate"]
  Client --> Show["CNNNavMap::ProcessMessage"]
  Show --> Click["CNNNavMap::MouseEvent"]
  Client --> Outline["CNNNavMap::DrawZoneOutlines"]
  Client --> Frame["UIPageDrawLayoutFrame"]
  Client --> Option["GetGameOption"]
  Content --> Fail["CMissionScript::SetDesiredMissionState"]
  Server --> Panes["CMainFrame::OnUpdateTraffic"]
  %% anchor Client -> LoadDeveloperSwitches
  %% anchor Content -> ContentMissionsCannotFail
  %% anchor Server -> CMainFrame::OnCreate
  %% anchor Show -> CNNNavMap::ProcessMessage
  %% anchor Click -> CNNNavMap::MouseEvent
  %% anchor Outline -> CNNNavMap::DrawZoneOutlines
  %% anchor Frame -> UIPageDrawLayoutFrame
  %% anchor Option -> GetGameOption
  %% anchor Fail -> CMissionScript::SetDesiredMissionState
  %% anchor Panes -> CMainFrame::OnUpdateTraffic
```

`WinMain` calls [[LoadDeveloperSwitches]] after `LoadStartupConfig` has copied the option defaults and before the window, the nav map or the menu pages read any of the values.

:::excerpt LoadDeveloperSwitches
from: if \(reader.IsValue\("nav_map_teleport"\)\)
to: g_UIPageLayoutFrames = ReadSwitch\(reader\);
caption: LoadDeveloperSwitches stores each client switch to the flag that the original sets to 0.
:::

`bin\freelancer.ini` contains the `[Developer]` header and every switch as a comment. A switch takes effect after a restart, and the client logs each active switch in `FLSpew.txt`, for example `Developer: nav_map_teleport is on`.

```ini
[Developer]
nav_map_teleport = true
nav_map_zone_outlines = true
menu_layout_frames = true
run_when_inactive = true
missions_cannot_fail = true
server_traffic_panes = true
option = INVERSE MOUSE, 1
```

In multiplayer, use teleport and `DISABLE_COLLIDE` only with the permission of the server operator. On a server, only the server's own `missions_cannot_fail` applies.

## Features enabled by developer switches

### Nav map teleport: `nav_map_teleport`

Each time the map opens, [[CNNNavMap::ProcessMessage]] stores the switch to `m_DebugTeleportMode` and shows `NavMapDebugText` ("TELEPORT TO?", `IDS_TELEPORT_TO`, 0x4d2) while the mode is set. The original stores 0 there, so the prompt never appears.

While the mode is set and the map shows a system, [[CNNNavMap::MouseEvent]] handles a mouse button release that does not end a drag: in space it converts the cursor position to world coordinates, calls `BeamObject` with the ship's current orientation and clears the mode. Reopening the map sets the mode again.

:::excerpt CNNNavMap::MouseEvent
from: if \(IsPlayerDocked\(\)\)
to: m_DebugText->Hide\(\);
caption: The map point under the cursor converted to a world position for BeamObject.
:::

The destination has Y = 0 (map up is negative Z) and is a position in the player's current system, also when the map shows another system. `BeamObject` does no collision test, so the ship can end inside an object.

:::media media/dormant-features/teleport_prompt.png
caption: New York system map before and after one click. TELEPORT TO? is shown above the system name until the click moves the ship.
alt: New York map before and after a click. The amber prompt disappears and Player Ship appears at the destination.
recipe: tools/harnesses/fl_probe/scenarios/scene_nav_teleport.ini
:::

In multiplayer the client sends the new position as an ordinary position update. The decomp server logs the jump when it exceeds the tolerance `[AntiCheat] teleport_margin` of `decomp_extended.ini`.

### Zone outlines on the system map: `nav_map_zone_outlines`

The [[CNNNavMap]] constructor stores the switch to `m_DrawZoneOutlines`; the original stores 0. While the flag is set, [[CNNNavMap::DrawZoneOutlines]] draws every zone of the current system as a red outline: spheres and ellipsoids as 16-point rings, boxes as their top rectangle, cylinders as the rectangle through their axis. Ring and mesh zones have no outline. The outlines include population zones, asteroid field exclusion zones, mission zones and trade lane zones. The switch changes only the client display.

:::media media/dormant-features/zone_outlines_pair.png
caption: New York system map. Left, stock: trade lanes and known bases. Right, with nav_map_zone_outlines: population, asteroid field, exclusion and trade lane zones as red outlines.
alt: The same map grid appears twice. Red rings and rectangles cover the right map.
symbols: [CNNNavMap::DrawZoneOutlines]
recipe: tools/harnesses/fl_probe/scenarios/scene_nav_map.ini
:::

A second flag, `m_OutlineObjectOrNebulaZonesOnly`, limits the outlines to object and nebula zones. The original and the decomp store only 0 to it.

### Menu layout frames: `menu_layout_frames`

[[CUIStaticText::Draw]], [[CUITextMsgButton::Draw]], [[CUIListBox::Draw]], [[CUIWinObject::Draw]] and [[CUIWinDeform::Draw]] draw the elements of the `PAGE_*` menu screens: server list, character selection and creation, account selection and credits. While `g_UIPageLayoutFrames` is set, each calls [[UIPageDrawLayoutFrame]] before its own drawing. The original stores only 0 to the flag; the decomp stores the switch.

[[UIPageDrawLayoutFrame]] disables texturing, culling, depth test and blending and draws a red line loop round the element's bounds, which for a text button is its clickable area. The frame is drawn before the element tests its own visibility, so hidden elements also get a frame. On the server list, the buttons, the server description and the list area have frames; titles and column headings do not.

:::media media/dormant-features/layout_frames_pair.png
caption: Server list with menu_layout_frames off (left) and on (right). The red outlines are the bounds of the main menu button, the server description and the list area.
alt: In the enlarged view on the right, red rectangles outline the Main Menu button, server description and server table.
symbols: [UIPageDrawLayoutFrame, CUITextMsgButton::Draw]
recipe: tools/harnesses/fl_probe/scenarios/scene_layout_frames.ini
:::

### Mission failure prevention: `missions_cannot_fail`

[[CMissionScript::SetDesiredMissionState]] handles every state change of a story mission and drops a request to fail while `m_IgnoreFail` is 1.

:::excerpt CMissionScript::SetDesiredMissionState
caption: A request to fail is dropped while m_IgnoreFail is 1.
:::

The original constructor stores 0 to `m_IgnoreFail`. The decomp stores the value of [[ContentMissionsCannotFail]], read from the client's `freelancer.ini` in single player and from the server's in multiplayer. With the switch set, `Act_ChangeState` with `FAIL`, countdown warnings and friendly fire do not end a story mission, and success conditions work as before. A mission that needs a failure to advance stalls, also after saving and loading. Random missions are not affected.

### Background execution: `run_when_inactive`

In a windowed single-player game, the client pauses the simulation while the window is inactive unless `g_Display.PresentWhenInactive` is set. The original stores only 0 to this flag, in `LoadStartupConfig`. The decomp stores `run_when_inactive` there, and with the flag set the client also draws frames while inactive. `[Display] draw_when_inactive` of `decomp_extended.ini` has the same effect for every windowed game, multiplayer included.

### Traffic panes in the server window: `server_traffic_panes`

FLServer.exe samples the traffic of its clients every second and contains five status bar update handlers for it (`OnUpdateTraffic` to `OnUpdatePacketsIn`). The original status bar has only the message and uptime panes, and its message map connects none of the five handlers. With the switch set, [[CMainFrame::OnCreate]] creates seven panes, and the decomp's message map connects the handlers to them.

The panes show the message, traffic (`%.2f kbi, %.2f kbo`, kilobytes), uptime, `Connects: %02d`, throughput (`%03.2f kbp/s`, kilobits per second), `PktOut: %05d` and `PktIn: %05d`. The values are sums of the guaranteed DirectPlay traffic of the connected clients since each connected, so they drop when a client disconnects.

:::media media/dormant-features/traffic_panes_pair.png
caption: FLServer.exe with one client in space. Left, the original status bar with message and uptime. Right, with server_traffic_panes: seven panes.
alt: The original status bar has two numbered panes. The expanded bar has seven.
symbols: [CMainFrame::OnCreate]
recipe: tools/harnesses/fl_probe/scenarios/scene_traffic_panes.ini
:::

### Developer options: `option = <name>, <value>`

The option table `GAME_OPTION_DESCS` has 71 rows for 70 options, because `VOL_VOICE` appears twice. Each row has a name, a default and a group header flag; group headers have bracketed names such as `[EFFECTS]`. `LoadStartupConfig` copies the defaults into the option values. The debug menu that edits them is not in the shipped game, so the original keeps the defaults for the whole session. The decomp applies each `option` line to every row of that name right after the copy.

About 180 call sites read the values through [[GetGameOption]]. Several test a group header together with an option, for example `[EFFECTS]` and `PARTICLES` before particles are drawn.

| Entry | Default | Effect of a changed value |
|---|---|---|
| `INVERSE MOUSE` | 0 | 1: mouse flight with the vertical axis inverted. The stock Controls screen has no such option. |
| `HUD` | 1 | 0: no gauges, contact rows, target brackets and cruise bar. The corner panels, the weapon list and the NeuroNet buttons stay until `[INTERFACE]` is also 0. |
| `TARGET WINDOW LOCK` | 0 | 1: the target view looks at the target in the target's local coordinate frame. |
| `AMBIENT` | 0 | Adds the value to each channel of the system's ambient colour, up to 255. |
| `LIKE_PETAL` | 0 | 1: no characters and ships in base rooms. |
| `DISABLE_COLLIDE` | 0 | Not 0: no collisions for the player's ship on this client. |
| `STARS`, `SHIPS`, `PLANETS`, `NEBULA`, `TRADE_LANES`, ... | 1 | 0: that layer of the scene is not drawn. |

The [developer option table](../developer_switches.md#developer-option-table) lists every option and the options that no code reads. The original ship update applies `DISABLE_COLLIDE` only when the value changes after its first read, so a changed default has no effect. While the option is not 0, the decomp switches off the collisions of the player's ship in every update in which they are on.

:::media media/dormant-features/option_ambient_pair.png
caption: Planet Manhattan's night side from 17 km, with HUD and [INTERFACE] set to 0 for the capture. Left, stock ambient light. Right, option = AMBIENT, 100: the surface and the debris in front of the planet are visible.
alt: The same dark view of Planet Manhattan twice; on the left the planet is a dim blue disc, on the right its seas, clouds and continents are clearly visible and the debris around it is brighter
symbols: [GetGameOption]
recipe: tools/harnesses/fl_probe/scenarios/scene_option_ambient.ini
:::

:::media media/dormant-features/option_like_petal_pair.png
caption: Manhattan's bar, stock (left) and with option = LIKE_PETAL, 1 (middle). The right panel is the difference of the two: only the characters, because the room, lighting and interface are unchanged.
alt: Patrons fill the bar on the left. The middle image shows the empty room. The right image shows the patrons against black.
symbols: [GetGameOption]
recipe: tools/harnesses/fl_probe/scenarios/scene_option_like_petal.ini
:::

## Features reached by data edits and launch options

### CB-176: trade lane tube effect `gf_TLR_tube`

`DATA\FX\MISC\gf_tlr_tube.ale` defines one stationary particle with a lifespan of 1e8 seconds and a mesh appearance with the mesh `DATA\FX\MISC\tlrtube.3db`: an animated energy tube, 310 m across and 1,257 m long along its Z axis, with material `tlr_energy` and texture `torus2b.tga`. `misc_ale.ini` has the `[VisEffect]` entry `gf_TLR_tube`; no stock `[Effect]` uses it.

[[AlchemyImpl::CFXMeshAppearance::EmitOne]] requests one mesh per particle from the mesh factory. The original factory does not pass the mesh name to the format `fx\misc\%s.3db`, so every load is `fx\misc\(null).3db` and fails, and the tube is invisible even when a mod attaches the effect. The only other stock data with a mesh appearance is the asteroid ring of the main menu (see [Unfinished features](#/guide/dormant-features?section=unfinished-features)). The decomp formats the appearance's mesh name, up to 19 characters, so `TLRtube` loads `fx\misc\TLRtube.3db`. The fix is always active.

:::excerpt src/Freelancer/Client/Common/Graphics/FLFXMesh.cpp
from: char const\* name = static_cast<char const\*>\(meshName\);
to: FXMeshPathFormat\(&path, FX_MESH_PATH_FORMAT, name\);
caption: The effect mesh factory formats the path with the appearance's mesh name.
:::

To show the tube in New York (Li01), define an `[Effect]`, reference it from an `[AttachedFX]` equipment item and mount the item on both lane hardpoints of the [trade lane](#/trail/riding-a-trade-lane) ring loadout. `HpRightLane` and `HpLeftLane` are at local Y +252 m and -254 m, with their Z axes along the lane.

```ini
; FX\effects.ini (appended)
[Effect]
nickname = tlr_tube
effect_type = EFT_EQUIP_ATTACHED
vis_effect = gf_TLR_tube

; EQUIPMENT\select_equip.ini (appended)
[AttachedFX]
nickname = tlr_tube_fx
particles = tlr_tube

; SOLAR\loadouts.ini, in [Loadout] trade_lane_ring_li_01
equip = tlr_tube_fx, HpRightLane
equip = tlr_tube_fx, HpLeftLane
```

```mermaid
flowchart LR
  Loadout["loadouts.ini equip lines"] --> Attached["[AttachedFX] tlr_tube_fx"]
  Attached --> Effect["[Effect] tlr_tube"]
  Effect --> Ale["gf_tlr_tube.ale"]
  Ale --> Emit["CFXMeshAppearance::EmitOne"]
  Emit --> Factory["FLFXMesh.cpp CreateMesh"]
  Factory --> Mesh["fx\misc\TLRtube.3db"]
  %% anchor Emit -> AlchemyImpl::CFXMeshAppearance::EmitOne
  %% anchor Factory -> src/Freelancer/Client/Common/Graphics/FLFXMesh.cpp
```

The client draws the tube with depth writes disabled for the lifetime of the particle. Each tube extends about 600 m on either side of the ring.

:::media media/dormant-features/tube_pair.png
caption: A New York trade lane ring from 900 m with tlr_tube_fx on both lane hardpoints. Left, original behaviour: the mesh load fails and nothing is drawn. Right, with CB-176 fixed: TLRtube.3db at both openings.
alt: The same view of a trade lane ring twice; on the right a translucent yellow energy tube runs through both openings of the ring
symbols: [AlchemyImpl::CFXMeshAppearance::EmitOne]
recipe: tools/harnesses/fl_probe/scenarios/scene_fx_mesh_tube.ini
:::

### Difficulty scale and God Mode

The single-player server multiplies the damage that the player's ship takes by the player's difficulty scale. [[Server::IServerImpl::ReqDifficultyScale]] stores the scale, clamped to 0 to 2, and ignores the request in multiplayer. The client sends it at each single-player login and when the option changes.

:::excerpt Server::IServerImpl::ReqDifficultyScale
caption: The single-player server clamps the scale to 0 to 2.
:::

The option is `DIFFICULTY_SCALE` (row ID 0x57f) with four steps: God Mode (0.0), Easy (0.5), Average (1.0) and Hard (1.5). `DATA\INTERFACE\optlist.ini` lists it as row 18 of `[video]`, and the Performance page shows only rows 0 to 13, so the stock game has no control for it. Each of these edits sets the scale in single player:

- `optlist.ini`: move the line `option = 1407, -1, 2, true, false` into the first 14 rows of `[video]`, for example in place of the blank line `option = -1` after the first row. The Performance page then shows the selector.
- `PerfOptions.ini` in the user folder: `DIFFICULTY_SCALE = 0.00` for God Mode, up to `2.00` for double damage.
- Command-line flag `+G` (or `-G`): [[CLoginMgr::Login]] sends 0.0 at every single-player login, whatever the options hold.

:::media media/dormant-features/difficulty_row.png
caption: Performance page with the difficulty row moved into row 1 of [video], in place of the blank line after the first row. The selector is set to God Mode.
alt: The Options screen's Performance page; a yellow frame marks the second row, DIFFICULTY, whose slider reads God Mode, with a callout DIFFICULTY_SCALE
symbols: [Server::IServerImpl::ReqDifficultyScale]
recipe: tools/harnesses/fl_probe/scenarios/scene_difficulty_row.ini
:::

### Maneuver commands without a key binding

The stock `DATA\INTERFACE\keymap.ini` binds horizontal strafing to `A`, `D` and the arrow keys under `IDR_SPACE`. [[CHUD_Maneuvers::OnEvent]] also handles commands that have no `[KeyCmd]` entry:

| Command | Effect |
|---|---|
| `USER_MANEUVER_SLIDE_EVADE_UP`, `USER_MANEUVER_SLIDE_EVADE_DOWN` | Vertical strafing |
| `USER_MANEUVER_TRAIL_CLOSER`, `USER_MANEUVER_TRAIL_FARTHER` | While the ship follows a target: follow distance in 20 m steps between 20 m and 2,000 m |
| `USER_MANEUVER_CORKSCREW_EVADE` | Evasion maneuver |

To bind a command, add a `[KeyCmd]` and a line in the `IDR_SPACE` key map. Example for upward strafing:

```ini
[KeyCmd]
nickname = USER_MANEUVER_SLIDE_EVADE_UP
state = keydown, keyup
key = "R"

; in [KeyMap] nickname = IDR_SPACE
key = USER_MANEUVER_SLIDE_EVADE_UP
```

A `[key]` entry in `keylist.ini` makes the command rebindable on the Controls screen. With `[Controls] diagonal_strafe = true` in `decomp_extended.ini`, held horizontal and vertical strafe keys combine.

### Autosave quick start

[[CLoginMgr::LoadConfig]] reads `name`, `pwd` and `char` from `[Login]` in `freelancer.ini`; the login name defaults to `SinglePlayer`. When a character name is set, [[ComputeInitialEnvironment]] logs in to the single-player server at start-up and [[CLoginMgr::SelectAutoCharacter]] loads that character, docked at its base or in space. `char = AutoSave` loads the autosave:

```ini
[Login]
char = AutoSave
```

When the login or the character selection fails, for example because no save has that name, the client logs "ComputeInitialEnvironment() failed - exiting Freelancer" in `FLSpew.txt` and exits.

### Unused data hooks

| Feature | Code | How to reach it |
|---|---|---|
| A sound while a gun's turret turns | [[Archetype::CCliGunArchetype::Read]] reads `turret_sound` | `turret_sound = <sound nickname>` in a `[Gun]` section. No stock gun has the key. |
| Eleven trigger keys without stock data | `Act_PilotParams`, `Act_PlayerForm`, `Act_PlayNN`, `Act_RelocateForm`, `Act_RepChangeRequest`, `Act_SetFlee`, `Act_SpawnShipRel`, `Cnd_CmpToPlane`, `Cnd_JumpgateAct`, `Cnd_NPCSystemExit`, `Cnd_RumorHeard` in [[src/Game/Content/Missions/MissionScript.cpp]] | A line in a mission trigger. None of the 1,252 stock INI files uses these [actions](../ini/missions-actions.md) or [conditions](../ini/missions-conditions.md). |
| Administrator accounts | [[CAccount::InitFromFolder]] sets `Admin` when the account folder contains a file named `admin` | An empty file `admin` in the account's folder on the server. Only an administrator account or the server console can send universe chat (`/u`). [[PlayerDB::SetAccountAdminRights]] writes and deletes the file, and nothing calls it. |

## Unreachable features

### Features without an activation switch

The original and the decomp contain these features, and no code path or setting activates them.

| Feature | Code | Why nothing reaches it |
|---|---|---|
| A shield that stays down while an object is inside its bubble | [[CEShield::CanActivate]] tests `m_IntruderChecker` | Nothing creates a [[CEShieldIntruderChecker]]; the constructor stores null. |
| Faction feelings sent to multiplayer clients | [[IClientImpl::SendServerSetGroupFeelings]] and the packet codecs | Server.dll never calls the sender. |
| The server's Debug menu with "Crash Me" | [[CFLServerApp::OnDebugCrashMe]] writes through a null pointer | [[CMainFrame::OnCreate]] deletes the sixth menu at start-up. "Debug" and "AI Debugger" have empty handlers. |
| Create Account and Set Password dialogs of the server | [[CCreateAccountDlg]], [[CSetPasswordDlg]], [[PlayerDB::SetAccountPassword]] | Nothing opens them. No code reads the `password` file that `SetAccountPassword` writes into the account folder. |
| Hiding the whole interface | [[Win3DDrawAll]] returns while `s_DrawSuppressCount` is positive | Nothing writes the counter. `[Hud] hide_key` of `decomp_extended.ini` hides the HUD and the cursor through the option table instead. |

### Unfinished features

These features lack code or data in both the original and the decomp.

| Feature | What exists | What is missing |
|---|---|---|
| Lightning bolts in nebulae | [[NebulaLightning::LoadINI]] reads a `[Lightning]` section of a nebula file; [[NebulaLightning::Draw]] draws bolt segments | Nothing loads the bolt texture, builds the segments or advances the countdown. No stock nebula has the section. |
| Mission debug texts | 16 `Act_DebugMsg` lines in the missions M01A, M04, M05 and M06 ("Player getting too far from juni.", "All random encounters destroyed") | [[CActDebugMsg::Execute]] returns without showing the text. |
| Unused developer options | `PHYS WIRES`, `PHYS SPHERES`, `SHIELDS`, `DISPLAY SHIP IDS`, `LIGHTS_DEBUG` and 19 other options | No code reads these options, so a changed value has no effect. |
| Main menu asteroid ring | `DATA\SCRIPTS\INTRO\intro_volcanoplanet.thn` creates three effects `Intro_volcanoplanet_sun_asteroids` with mesh appearances (meshes `beryl_asteroid10`, `beryl_asteroid90`, `beryl_asteroid30`) at the volcano planet | The script's events start the volcanic glows, the storm and the sun, and none of these three. With CB-176 fixed, the names resolve to `fx\misc\beryl_asteroid*.3db`, which do not exist. |
| Debug packets | Codecs for `DBGCREATESHIP`, `DBGLOADSYSTEM`, `DBGCONSOLE`, `DBGFREESYSTEM` and others | No client sends them; the server logs "... encountered in release mode" and does nothing else. |
| A death penalty in multiplayer | The stock `freelancer.ini` has `death_penalty = 100` in `[Server]` | FLServer.exe tests the key name and discards the value. |

[[NebulaLightning::Draw]] returns while the countdown is negative. [[NebulaLightning::LoadINI]] sets the countdown to `gap` times a random factor between -1.5 and -0.8, and no code changes it, so a positive `gap` draws nothing. With a `gap` of 0 or less, NaN or no `gap` key, the original continues and reads the null texture, which crashes the client (XS-009 in [retail_bugs_fixed.md](../retail_bugs_fixed.md)). The decomp also returns while the texture is null.

:::excerpt NebulaLightning::Draw
from: Nothing unless Active
to: return;
caption: NebulaLightning::Draw returns while the flash is inactive, the countdown is negative or the texture is null.
:::
