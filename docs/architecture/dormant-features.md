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

Two bug fixes apply to this code and are always active: [CB-176](../retail_bugs_fixed.md#cb-176) (effect mesh appearances load no mesh) makes the trade lane tube visible, and XS-009 in [retail_bugs_fixed.md](../retail_bugs_fixed.md) (nebula lightning reads a null texture) prevents a crash with modded nebula data. A further decomp difference is the startup value of `DISABLE_COLLIDE` (see [Collisions of the player's ship](#/guide/dormant-features?section=collisions-of-the-player-s-ship-disable-collide)).

The guide is for modders who use these features in their data or for testing, and for contributors who change the code. The [developer switch reference](../developer_switches.md) shows how to enable the keys and gives, for each key, the process that reads it and when, the original address, the log line and the multiplayer rules. It also lists every entry of the developer option table and documents `allow_multiple_instances`, which has no counterpart in the original.

## Readers of the [Developer] section

[[LoadDeveloperSwitches]] in freelancer.exe reads the client keys, [[ContentMissionsCannotFail]] in Content.dll reads `missions_cannot_fail`, and [[CMainFrame::OnCreate]] in FLServer.exe reads `server_traffic_panes`.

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

## Features enabled by developer switches

### Nav map teleport: `nav_map_teleport`

The original has a teleport click on the nav map: a flag `m_TeleportArmed` that [[CNNNavMap::MouseEvent]] tests, and `NavMapDebugText` ("TELEPORT TO?", `IDS_TELEPORT_TO`, 0x4d2). The original only ever clears the flag, so the click and the prompt never appear. With the switch on, the decomp adds a TELEPORT button to the top row of the map, between the label button and the filters. Without the switch the button stays hidden and the map works as in the original.

[[CNNNavMap::RefreshTeleportButton]] shows the button when the map shows the player's own system in space and neither the legend, an info card nor the known-bases list covers the map. It hides the button in the universe view, while docked and while the map shows another system. The map of a mission briefing follows the same rules. The map opens disarmed. The button arms one click: [[CNNNavMap::SetTeleportArmed]] lights the button and shows the prompt. While armed, a left mouse release on the map that does not end a drag teleports the ship and disarms. A right release, the button again, hiding the button and closing the map disarm without teleporting. While disarmed, a click opens the object tools as in the original.

:::excerpt CNNNavMap::MouseEvent
from: if \(event->Button == WIN3D_MOUSE_RIGHT\)
to: TeleportPlayerTo\(MapToWorld\(mapPos, m_SystemScale\)\);
caption: A right release disarms; a left release converts the map point to a world position.
:::

The destination has Y = 0 (map up is negative Z) and lies in the player's current system. [[CNNNavMap::TeleportPlayerTo]] keeps the ship's orientation. In single player it calls `BeamObject`, which keeps the velocity. `BeamObject` does no collision test, so the ship can end inside a planet, station, sun or field. Trade lane travel and autopilot continue from the new position, and mission triggers between the old and the new position do not fire.

:::media media/dormant-features/teleport_prompt.png
caption: New York system map. Left, TELEPORT pressed: the button is lit and TELEPORT TO? is shown above the system name. Right, after one click on the map: the ship is at the destination and the button is no longer lit.
alt: New York map before and after a click. The lit button and the amber prompt disappear and Player Ship appears at the destination.
recipe: tools/harnesses/fl_probe/scenarios/scene_nav_teleport.ini
:::

#### Teleport in multiplayer

In multiplayer the client does not move its ship. It sends the chat line `/teleport <x> <y> <z>` to the console id, which no other player receives. Each number has nine significant digits, so the server reads back the same float. The decomp server runs the command only for an [administrator account](#/guide/dormant-features?section=unused-data-hooks) whose ship is in space. For any other account it sends one line to the sender ("Teleport requires admin rights on this server.") and the ship stays. A line without three numbers gets the usage line, and a ship in a base gets "Teleport works only for a ship in space."

For an administrator the server sends a LAUNCH packet without a launch object. A client receives this packet at every launch, and for a ship in space it only places the ship at the packet's position and orientation, with no launch camera. The server then moves its own copy of the ship with `pub::SpaceObj::Relocate`. [[AntiCheat::OnAdminTeleport]] makes the server accept the first position report near the destination without a `teleport` line. Every other jump is logged as before ([player reports](../security.md#player-reports)).

An original server does not know the command and handles the line as a private message to the console: it sends the line back to the sender alone as chat text, and the ship stays. An administrator who plays with an original client can type the same command on a decomp server, because an original client handles the LAUNCH packet in the same way.

The scenario `tools/harnesses/fl_probe/scenarios/mp_admin_teleport.ini` tests both cases on a decomp server.

### Zone outlines on the system map: `nav_map_zone_outlines`

The [[CNNNavMap]] constructor stores the switch to `m_DrawZoneOutlines`; the original stores 0. While the flag is set, [[CNNNavMap::DrawZoneOutlines]] draws every zone of the current system as a thin red outline: spheres and ellipsoids as 16-point rings, boxes as their top rectangle, cylinders as the rectangle through their axis. Ring and mesh zones have no outline. The outlines include population zones, asteroid field exclusion zones, mission zones and trade lane zones, so they show zone extents that the stock map hides, and a system with many zones gets many lines.

:::media media/dormant-features/zone_outlines_pair.png
caption: New York system map. Left, stock: trade lanes and known bases. Right, with nav_map_zone_outlines: population, asteroid field, exclusion and trade lane zones as red outlines.
alt: The same map grid appears twice. Red rings and rectangles cover the right map.
symbols: [CNNNavMap::DrawZoneOutlines]
recipe: tools/harnesses/fl_probe/scenarios/scene_nav_map.ini
:::

A second flag, `m_OutlineObjectOrNebulaZonesOnly`, limits the outlines to object and nebula zones. The original and the decomp store only 0 to it.

### Menu layout frames: `menu_layout_frames`

[[CUIStaticText::Draw]], [[CUITextMsgButton::Draw]], [[CUIListBox::Draw]], [[CUIWinObject::Draw]] and [[CUIWinDeform::Draw]] draw the elements (texts, text buttons, lists, meshes and character previews) of the `PAGE_*` menu screens: server list, character selection and creation, account selection and credits. While `g_UIPageLayoutFrames` is set, each calls [[UIPageDrawLayoutFrame]] before its own drawing. The original stores only 0 to the flag; the decomp stores the switch.

[[UIPageDrawLayoutFrame]] disables texturing, culling, depth test and blending and draws a red line loop round the element's bounds, which for a text button is its clickable area. It leaves those states off for the element's own drawing that follows, as the original frame code does. The frame is drawn before the element tests its own visibility and `[INTERFACE]`, so hidden elements also get a frame. On the server list, the buttons, the server description and the list area have frames; titles and column headings do not.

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

The original constructor stores 0 to `m_IgnoreFail`. The decomp stores the value of [[ContentMissionsCannotFail]] ([which file it reads](../developer_switches.md#keys)). With the switch set, `Act_ChangeState` with `FAIL`, countdown warnings and friendly fire do not end a story mission, and success conditions work as before. A mission that needs a failure to advance stalls, also after saving and loading. Random missions are not affected.

### Background execution: `run_when_inactive`

In a windowed single-player game, the client pauses the simulation while the window is inactive unless `g_Display.PresentWhenInactive` is set. In the original this flag keeps only the simulation running, without drawing, and the only store to it is 0, in `LoadStartupConfig`. The decomp stores `run_when_inactive` there, and with the flag set [[ClientAppDrawsFrames]] also lets the client draw frames while inactive, loading screens included. The game, combat included, then continues while the player is away. The mouse is still released while the window is inactive, and exclusive full screen pauses as before.

Multiplayer keeps simulating while inactive also in the original, and its picture pauses unless `[Display] draw_when_inactive` of `decomp_extended.ini` is set. That key has the effect of `run_when_inactive` for every windowed game, multiplayer included.

The client decides whether to draw when the window loses focus and keeps that decision until the focus changes again. A window deactivated in the menus, where the session still counts as single player, therefore keeps drawing after a multiplayer connection started before the deactivation completes. While the display device is lost during inactivity, for example because the workstation is locked, the client ticks at about 1 fps until the device returns.

### Traffic panes in the server window: `server_traffic_panes`

FLServer.exe samples the traffic of its clients every second and contains five status bar update handlers for it (`OnUpdateTraffic` to `OnUpdatePacketsIn`). The original status bar has only the message and uptime panes, and its message map connects none of the five handlers. With the switch set, [[CMainFrame::OnCreate]] creates seven panes, and the decomp's message map connects the handlers to them. The five new panes use the IDs of the placeholder strings `0xe706` and `0xe708` to `0xe70b` of `ServerResources.dll`.

The panes show the message, traffic (`%.2f kbi, %.2f kbo`, kilobytes), uptime, `Connects: %02d`, throughput (`%03.2f kbp/s`, kilobits per second), `PktOut: %05d` and `PktIn: %05d`. The values are sums of the guaranteed DirectPlay traffic of the connected clients since each connected, so they drop when a client disconnects. [[CMainFrame::OnTimer]] samples nothing while no client or more than 16 clients are connected. Throughput is the change of the byte sum since the previous sample, so it reads 0 when two samples are less than 1 s apart and wraps to a high value when a disconnect lowers the sum.

[[CMainFrame::SizeTrafficPanes]] measures each pane in the status bar font at its largest value (32-bit byte and bit sums, 128 clients, 31-bit packet counts) and keeps the message pane at the width of a 999-day uptime. [[CMainFrame::OnGetMinMaxInfo]] enlarges the minimum window width to fit all seven panes: about 730, 920 and 1,130 px at 100%, 125% and 150% display scaling. Without the switch, the panes and the window size are those of the original.

:::media media/dormant-features/traffic_panes_pair.png
caption: FLServer.exe with one client in space. Left, the original status bar with message and uptime. Right, with server_traffic_panes: seven panes.
alt: The original status bar has two numbered panes. The expanded bar has seven.
symbols: [CMainFrame::OnCreate]
recipe: tools/harnesses/fl_probe/scenarios/scene_traffic_panes.ini
:::

### Developer options: `option = <name>, <value>`

The option table `GAME_OPTION_DESCS` has 71 rows for 70 options, because `VOL_VOICE` appears twice. Each row has a name, a default and a group header flag; group headers have bracketed names such as `[EFFECTS]`. `LoadStartupConfig` copies the defaults into the option values. The debug menu that edits them is not in the shipped game, so the original keeps the defaults for the whole session. The decomp applies each `option` line to every row of that name right after the copy.

About 180 call sites read the values through [[GetGameOption]]. Several test a group header together with an option, for example `[EFFECTS]` and `PARTICLES` before particles are drawn. The [developer option table](../developer_switches.md#developer-option-table) gives the default and the effect of every option, and lists the options that no code reads. The captures show two of them, `AMBIENT` and `LIKE_PETAL`.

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

### Collisions of the player's ship: `DISABLE_COLLIDE`

[[CClientShipGameobj::Update]] latches `DISABLE_COLLIDE` at its first call for the player's ship and switches the ship's collisions only when the value changes after that, so in the original a value set at startup has no effect. While the option is not 0, the decomp also switches off the collisions of the player's current ship and its attachments in every update in which they are on, so the setting also holds after a recharged shield, a launch, a trade lane exit, a respawn and a ship replacement.

Without a physics collision entry, the ship has no collisions and no local ray hits, and the client skips the atmosphere and corona checks and reports no collision damage. Single player runs the whole simulation on the client. In multiplayer the server and the other clients continue their own checks. The effect on explosion damage is not verified.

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

A `[key]` entry in `keylist.ini` makes the command rebindable on the Controls screen. With `[Controls] diagonal_strafe = true` in `decomp_extended.ini` (the default), held horizontal and vertical strafe keys combine.

### Autosave quick start

[[CLoginMgr::LoadConfig]] reads `name`, `pwd` and `char` from `[Login]` in `freelancer.ini`; the login name defaults to `SinglePlayer`. When a character name is set, [[ComputeInitialEnvironment]] logs in to the single-player server at startup and [[CLoginMgr::SelectAutoCharacter]] loads that character, docked at its base or in space. `char = AutoSave` loads the autosave:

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
| Administrator accounts | [[CAccount::InitFromFolder]] sets `Admin` when the account folder contains a file named `admin` | An empty file `admin` in the account's folder on the server. Only an administrator account or the server console can send universe chat (`/u`). On a decomp server only an administrator account can use the decomp's `/teleport` command ([Nav map teleport](#/guide/dormant-features?section=nav-map-teleport-nav-map-teleport)). [[PlayerDB::SetAccountAdminRights]] writes and deletes the file, and nothing calls it. |

## Unreachable features

### Features without an activation switch

The original and the decomp contain these features, and no code path or setting activates them.

| Feature | Code | Why nothing reaches it |
|---|---|---|
| A shield that stays down while an object is inside its bubble | [[CEShield::CanActivate]] tests `m_IntruderChecker` | Nothing creates a [[CEShieldIntruderChecker]]; the constructor stores null. |
| Faction feelings sent to multiplayer clients | [[IClientImpl::SendServerSetGroupFeelings]] and the packet codecs | Server.dll never calls the sender. |
| The server's Debug menu with "Crash Me" | [[CFLServerApp::OnDebugCrashMe]] writes through a null pointer | [[CMainFrame::OnCreate]] deletes the sixth menu at startup. "Debug" and "AI Debugger" have empty handlers. |
| Create Account and Set Password dialogs of the server | [[CCreateAccountDlg]], [[CSetPasswordDlg]], [[PlayerDB::SetAccountPassword]] | Nothing opens them. No code reads the `password` file that `SetAccountPassword` writes into the account folder. |
| Hiding the whole interface | [[Win3DDrawAll]] returns while `s_DrawSuppressCount` is positive | Nothing writes the counter. `[Hud] hide_key` of `decomp_extended.ini` hides the HUD and the cursor through the option table instead. |

### Unfinished features

These features lack code or data in both the original and the decomp.

| Feature | What exists | What is missing |
|---|---|---|
| Lightning bolts in nebulae | [[NebulaLightning::LoadINI]] reads a `[Lightning]` section of a nebula file; [[NebulaLightning::Draw]] draws bolt segments | Nothing loads the bolt texture, builds the segments or advances the countdown. No stock nebula has the section. |
| Mission debug texts | 16 `Act_DebugMsg` lines in the missions M01A, M04, M05 and M06 ("Player getting too far from juni.", "All random encounters destroyed") | [[CActDebugMsg::Execute]] returns without showing the text. |
| Main menu asteroid ring | `DATA\SCRIPTS\INTRO\intro_volcanoplanet.thn` creates three effects `Intro_volcanoplanet_sun_asteroids` with mesh appearances (meshes `beryl_asteroid10`, `beryl_asteroid90`, `beryl_asteroid30`) at the volcano planet | The script's events start the volcanic glows, the storm and the sun, and none of these three. With CB-176 fixed, the names resolve to `fx\misc\beryl_asteroid*.3db`, which do not exist. |
| Debug packets | Codecs for `DBGCREATESHIP`, `DBGLOADSYSTEM`, `DBGCONSOLE`, `DBGFREESYSTEM` and others | No client sends them; the server logs "... encountered in release mode" and does nothing else. |
| A death penalty in multiplayer | The stock `freelancer.ini` has `death_penalty = 100` in `[Server]` | FLServer.exe tests the key name and discards the value. |

[[NebulaLightning::Draw]] returns while the countdown is negative. [[NebulaLightning::LoadINI]] sets the countdown to `gap` times a random factor between -1.5 and -0.8, and no code changes it, so a positive `gap` draws nothing. With a `gap` of 0 or less, NaN or no `gap` key, the original continues and reads the null texture, which crashes the client (XS-009 in [retail_bugs_fixed.md](../retail_bugs_fixed.md)). The decomp also returns while the texture is null.

:::excerpt NebulaLightning::Draw
from: Nothing unless Active
to: return;
caption: NebulaLightning::Draw returns while the flash is inactive, the countdown is negative or the texture is null.
:::
