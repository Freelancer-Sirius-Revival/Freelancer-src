---
title: Dormant features and developer settings
summary: Enable hidden developer options, restore unused effects and identify features missing code or data in the original game.
cover: media/dormant-features/cover.svg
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

## Developer switches and missing data

The original game contains 70 developer options but omits their editing menu. The decomp exposes several of these features through `[Developer]` in `freelancer.ini`. Map teleport and zone outlines work with a switch alone. Other features need changes to effect or interface data. Some remain incomplete in both versions.

| Feature group | Requirements | Examples |
|---|---|---|
| INI switches | One line under `[Developer]` in `freelancer.ini` | Nav map teleport, zone outlines, menu layout frames, mission failure prevention, server traffic panes and developer options |
| Data edits or launch options | A data file or command-line flag | Trade lane tube, God Mode, unbound commands, autosave quick start and `turret_sound` |
| Incomplete features | Missing code or assets | Nebula lightning bolts, mission debug text and the main menu's asteroid ring |

Only the decomp reads `[Developer]`. Omitting the section preserves the original defaults.

## Developer switch parsing

The original initializes these flags to zero and never updates them. The decomp reads their values from `[Developer]`. The client reads its settings at startup, Content.dll reads `missions_cannot_fail` when it creates the first mission script, and FLServer.exe reads `server_traffic_panes` when it creates the server window.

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

`WinMain` calls the settings reader after initializing the option table and before the nav map, menu pages or other code read the values.

:::excerpt LoadDeveloperSwitches
from: if \(reader.IsValue\("nav_map_teleport"\)\)
to: g_UIPageLayoutFrames = ReadSwitch\(reader\);
caption: Client flags set by [Developer] options
:::

In `bin\freelancer.ini`, the `[Developer]` header is already active. Uncomment the switches you want to use and restart. For example, the client logs `Developer: nav_map_teleport is on` in `FLSpew.txt` when teleport is enabled. The [developer switch reference](../developer_switches.md) lists the available keys, logging behavior and multiplayer restrictions.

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

## Features enabled by configuration

### Nav map teleport: `nav_map_teleport`

Opening the map with `[Developer] nav_map_teleport = true` arms one teleport. [[CNNNavMap::ProcessMessage]] sets `m_DebugTeleportMode` and the map displays `NavMapDebugText` (`IDS_TELEPORT_TO`, 0x4d2). The original client clears this flag on opening and never sets it.

:::media media/dormant-features/teleport_prompt.png
caption: A click moves the ship and clears TELEPORT TO? above the system name. Reopening the map arms the next teleport.
alt: New York map before and after a click. The amber prompt disappears and Player Ship appears at the destination.
recipe: tools/harnesses/fl_probe/scenarios/scene_nav_teleport.ini
:::

[[CNNNavMap::MouseEvent]] ignores a release that ends a drag. A click converts the cursor position to system coordinates and calls `BeamObject` with the ship's current orientation.

:::excerpt CNNNavMap::MouseEvent
from: if \(IsPlayerDocked\(\)\)
to: m_DebugText->Hide\(\);
caption: Map coordinates converted to a destination in world space
:::

Map north is negative Z. The destination uses Y = 0 in the current system, even when viewing another system. There is no collision check, so the destination can be inside an object.

In multiplayer the client sends a normal position update. The decomp server logs jumps above its configured speed threshold (`[AntiCheat] teleport_margin` in `decomp_extended.ini`).

### Zone outlines on the system map: `nav_map_zone_outlines`

The original client initializes `m_DrawZoneOutlines` to zero and never changes it. With the switch enabled, [[CNNNavMap::DrawZoneOutlines]] marks current-system zones in red. It represents spheres and ellipsoids as 16-point rings, boxes as their top rectangles and cylinders as rectangles through their axes. Ring and mesh zones have no outline.

The overlay reveals NPC population zones, gaps in asteroid fields, random mission areas and trade lane zones. It affects only the client display.

:::media media/dormant-features/zone_outlines_pair.png
caption: The original New York map shows lanes and known bases (left). Enabling nav_map_zone_outlines adds population, asteroid field, exclusion and trade lane boundaries (right).
alt: The same map grid appears twice. Red rings and rectangles cover the right map.
symbols: [CNNNavMap::DrawZoneOutlines]
recipe: tools/harnesses/fl_probe/scenarios/scene_nav_map.ini
:::

A separate flag, `m_OutlineObjectOrNebulaZonesOnly`, restricts the display to object and nebula zones. Both versions leave this flag disabled.

### Menu layout frames: `menu_layout_frames`

Five classes draw elements on `PAGE_*` screens such as the server list, character selection, character creation, account selection and credits. [[CUIStaticText::Draw]], [[CUITextMsgButton::Draw]], [[CUIListBox::Draw]], [[CUIWinObject::Draw]] and [[CUIWinDeform::Draw]] check the same flag. The original never enables it. The decomp sets `g_UIPageLayoutFrames` from this switch. [[UIPageDrawLayoutFrame]] disables textures, culling, depth testing and blending and draws a red line loop around the corners.

Frames mark element bounds, including the clickable area of text buttons. The client draws frames before checking visibility, so hidden elements also get outlines. On the server list, the buttons, server description and list area have frames. Titles and column headings have none.

:::media media/dormant-features/layout_frames_pair.png
caption: Server list with menu_layout_frames off and on. Red outlines identify control bounds.
alt: In the enlarged view on the right, red rectangles outline the Main Menu button, server description and server table.
symbols: [UIPageDrawLayoutFrame, CUITextMsgButton::Draw]
recipe: tools/harnesses/fl_probe/scenarios/scene_layout_frames.ini
:::

### Mission failure prevention: `missions_cannot_fail`

[[CMissionScript::SetDesiredMissionState]] handles every story mission state change. When `m_IgnoreFail` is 1, it ignores failure requests.

:::excerpt CMissionScript::SetDesiredMissionState
caption: A request to fail is dropped while m_IgnoreFail is 1
:::

The original constructor always sets `m_IgnoreFail` to 0. The decomp calls [[ContentMissionsCannotFail]] to read the setting from the client's `freelancer.ini` in single player or the server's file in multiplayer. With the switch enabled, `Act_ChangeState` with `FAIL`, countdown warnings and friendly fire cannot end the mission. Success still works. A mission that requires failure to advance can stall permanently, even after saving and reloading. Random missions are unaffected.

### Background execution: `run_when_inactive`

In the original game, switching away from a windowed single-player session pauses the simulation. The original startup code never enables its background simulation flag. The decomp sets that flag from `run_when_inactive` and continues rendering in the background. The `[Display] draw_when_inactive` setting in `decomp_extended.ini` also covers multiplayer.

### Traffic panes in the server window: `server_traffic_panes`

FLServer.exe samples traffic every second. The original status bar shows only messages and uptime. It has five more handlers that the message map never calls. With this switch enabled, [[CMainFrame::OnCreate]] creates seven panes and connects the handlers. The panes show messages, traffic (`%.2f kbi, %.2f kbo` in kilobytes), uptime, `Connects: %02d`, throughput (`%03.2f kbp/s` in kilobits per second), `PktOut: %05d` and `PktIn: %05d`. Totals cover guaranteed DirectPlay traffic since each active client connected. They fall when a client leaves.

:::media media/dormant-features/traffic_panes_pair.png
caption: With one client in space, enabling server_traffic_panes widens the status bar and adds five network counters.
alt: The original status bar has two numbered panes. The expanded bar has seven.
symbols: [CMainFrame::OnCreate]
recipe: tools/harnesses/fl_probe/scenarios/scene_traffic_panes.ini
:::

### Developer options: `option = <name>, <value>`

The original debug menu's table contains 71 rows for 70 distinct options. One option appears twice. Each row stores a name, default and group-header flag, for example `[EFFECTS]`. Without the menu, the original keeps these defaults throughout the session. In the decomp, each `option` line overrides all matching rows at startup. About 180 call sites read values through [[GetGameOption]]. For example, drawing particles requires both `[EFFECTS]` and `PARTICLES`.

| Entry | Default | Effect of changing the value |
|---|---|---|
| `INVERSE MOUSE` | 0 | 1: mouse flight with the vertical axis inverted. The stock Controls screen has no such option. |
| `HUD` | 1 | Set to 0 to hide gauges, contact rows, target brackets and the cruise bar. Corner panels, the weapon list and NeuroNet buttons remain visible until you also set `[INTERFACE]` to 0. |
| `TARGET WINDOW LOCK` | 0 | Set to 1 to lock the target view to the target's local coordinate frame. |
| `AMBIENT` | 0 | Adds the specified amount to each ambient colour channel, up to 255. |
| `LIKE_PETAL` | 0 | Set to 1 to hide characters and ships in base rooms. |
| `DISABLE_COLLIDE` | 0 | Any nonzero value disables collisions for the player's ship on this client. |
| `STARS`, `SHIPS`, `PLANETS`, `NEBULA`, `TRADE_LANES`, ... | 1 | 0: that layer of the scene is not drawn. |

The [developer option table](../developer_switches.md#developer-option-table) lists each option and identifies unused entries. The original checks `DISABLE_COLLIDE` only for changes after its first call. The decomp reapplies this option whenever ship collisions resume.

:::media media/dormant-features/option_ambient_pair.png
caption: Manhattan's night side from 17 km away. Adding 100 to each ambient colour channel with option = AMBIENT, 100 reveals the surface and nearby debris.
alt: The same dark view of Planet Manhattan twice; on the left the planet is a dim blue disc, on the right its seas, clouds and continents are clearly visible and the debris around it is brighter
symbols: [GetGameOption]
recipe: tools/harnesses/fl_probe/scenarios/scene_option_ambient.ini
:::

:::media media/dormant-features/option_like_petal_pair.png
caption: Setting option = LIKE_PETAL, 1 removes the characters from Manhattan's bar. The difference image isolates the characters because the room, lighting and interface remain unchanged.
alt: Patrons fill the bar on the left. The middle image shows the empty room. The right image shows the patrons against black.
symbols: [GetGameOption]
recipe: tools/harnesses/fl_probe/scenarios/scene_option_like_petal.ini
:::

## Features requiring additional data

### Trade lane tube effect `gf_TLR_tube`

`DATA\FX\MISC\gf_tlr_tube.ale` defines a single stationary particle with a lifespan of 1e8 seconds. Its mesh, `DATA\FX\MISC\tlrtube.3db`, forms an animated energy tube 310 m across and 1,257 m long along the Z axis. The mesh uses material `tlr_energy` and texture `torus2b.tga`. The `[VisEffect]` entry `gf_TLR_tube` exists in `misc_ale.ini`, but no original `[Effect]` references it.

In the original client, the tube stays invisible even if a mod attaches it. [[AlchemyImpl::CFXMeshAppearance::EmitOne]] requests one mesh per particle. The mesh factory ignores the supplied name and passes a null pointer to `fx\misc\%s.3db`, so every load attempts `fx\misc\(null).3db`. The decomp uses the supplied mesh name ([CB-176](../retail_bugs_fixed.md)).

:::excerpt src/Freelancer/Client/Common/Graphics/FLFXMesh.cpp
from: char const\* name = static_cast<char const\*>\(meshName\);
to: FXMeshPathFormat\(&path, FX_MESH_PATH_FORMAT, name\);
caption: Mesh name formatting in the effect mesh factory
:::

To display the tube in New York (Li01), define an `[Effect]`, link it to `[AttachedFX]` equipment and mount the equipment on both openings in the ring loadout. `HpRightLane` and `HpLeftLane` sit at local Y coordinates +252 m and -254 m. Their Z axes follow the lane.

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
caption: New York ring 147 from 900 m with the same modified loadout. The original fails to load the mesh (left). The decomp loads TLRtube.3db at both openings (right).
alt: The same view of a trade lane ring twice; on the right a translucent yellow and violet energy tube runs through both openings of the ring
symbols: [AlchemyImpl::CFXMeshAppearance::EmitOne]
recipe: tools/harnesses/fl_probe/scenarios/scene_fx_mesh_tube.ini
:::

The [unfinished features](#unfinished-features) section covers the unused meshes in `intro_volcanoplanet.ale`.

### God Mode and the hidden difficulty row

The original difficulty selector (`DIFFICULTY_SCALE`, row ID 0x57f) offers God Mode (0.0), Easy (0.5), Average (1.0) and Hard (1.5). In `DATA\INTERFACE\optlist.ini`, the selector occupies row 18 of `[video]`, but the Performance page displays only rows 0 through 13. After single-player login, [[Server::IServerImpl::ReqDifficultyScale]] clamps the client's value to the range 0 to 2. The server multiplies damage to the player's ship by this factor. Multiplayer clients omit this setting.

:::excerpt Server::IServerImpl::ReqDifficultyScale
caption: Single-player server scale clamped to 0 to 2
:::

Choose one of these methods to adjust difficulty in single player.

- `optlist.ini`: move the line `option = 1407, -1, 2, true, false` into the first 14 rows of `[video]`, for example in place of the blank line `option = -1` that follows the first row. The row then appears on the Options screen's Performance page, the page of `[video]`.
- `PerfOptions.ini` in the user folder: `DIFFICULTY_SCALE = 0.00` for God Mode, up to `2.00` for double damage.
- The command line flag `+G` (or `-G`): [[CLoginMgr::Login]] sends 0.0 at every single-player login, whatever the options hold.

:::media media/dormant-features/difficulty_row.png
caption: Difficulty control restored to the second row of Performance settings (replacing the blank spacer line after the first row).
alt: The Options screen's Performance page; a yellow frame marks the second row, DIFFICULTY, whose slider reads God Mode, with a callout DIFFICULTY_SCALE
symbols: [Server::IServerImpl::ReqDifficultyScale]
recipe: tools/harnesses/fl_probe/scenarios/scene_difficulty_row.ini
:::

### Unbound commands

The original `DATA\INTERFACE\keymap.ini` binds horizontal strafing to `A`, `D` and the arrow keys under `IDR_SPACE`. [[CHUD_Maneuvers::OnEvent]] also supports vertical strafing (`USER_MANEUVER_SLIDE_EVADE_UP`, `_DOWN`), adjusting follow distance in 20 m steps between 20 m and 2,000 m (`USER_MANEUVER_TRAIL_CLOSER`, `_FARTHER`) and evasion (`USER_MANEUVER_CORKSCREW_EVADE`). To bind upward strafing, define the command and add it to the existing space controls.

```ini
[KeyCmd]
nickname = USER_MANEUVER_SLIDE_EVADE_UP
state = keydown, keyup
key = "R"

; in [KeyMap] nickname = IDR_SPACE
key = USER_MANEUVER_SLIDE_EVADE_UP
```

To make a command rebindable in Controls, add a `[key]` entry to `keylist.ini`. In `decomp_extended.ini`, `[Controls] diagonal_strafe` lets players combine horizontal and vertical strafing.

### Autosave quick start

To load the autosave directly, add the `[Login]` section below to `freelancer.ini`. [[CLoginMgr::LoadConfig]] reads `char`, [[ComputeInitialEnvironment]] logs in as `SinglePlayer` and [[CLoginMgr::SelectAutoCharacter]] loads the save at its base or in space. You can substitute another saved character name. If the character is missing, the game logs "ComputeInitialEnvironment() failed - exiting Freelancer" in `FLSpew.txt` and exits.

```ini
[Login]
char = AutoSave
```

### Unused data hooks

| Feature | Code | How to reach it |
|---|---|---|
| A sound while a gun's turret turns | [[Archetype::CCliGunArchetype::Read]] reads `turret_sound` | `turret_sound = <sound nickname>` in a `[Gun]` section; no stock gun has it. |
| Eleven unused trigger keys | `Act_PilotParams`, `Act_PlayerForm`, `Act_PlayNN`, `Act_RelocateForm`, `Act_RepChangeRequest`, `Act_SetFlee`, `Act_SpawnShipRel`, `Cnd_CmpToPlane`, `Cnd_JumpgateAct`, `Cnd_NPCSystemExit`, `Cnd_RumorHeard` in [[src/Game/Content/Missions/MissionScript.cpp]] | Add a line to a mission trigger. None of the 1,252 stock INI files uses these [actions](../ini/missions-actions.md) or [conditions](../ini/missions-conditions.md). |
| Administrator accounts | [[CAccount::InitFromFolder]] sets `Admin` when the account folder holds a file named `admin` | An empty file `admin` in the account's folder on the server. Only an administrator may send universe chat (`/u`). FLServer.exe has no command that writes the file. |

## Unreachable features

### Features without an activation switch

Both versions implement these features but provide no switch to activate them.

| Feature | Code | Why nothing reaches it |
|---|---|---|
| A shield that stays down while an object is inside its bubble | [[CEShield::CanActivate]] tests `m_IntruderChecker` | Nothing creates a [[CEShieldIntruderChecker]]; the constructor stores null. |
| Faction feelings sent to multiplayer clients | [[IClientImpl::SendServerSetGroupFeelings]] and the packet codecs | Server.dll never calls the sender. |
| The server's Debug menu with "Crash Me" | [[CFLServerApp::OnDebugCrashMe]] writes through a null pointer | [[CMainFrame::OnCreate]] deletes the sixth menu at start-up. "Debug" and "AI Debugger" have empty handlers. |
| Create Account and Set Password dialogs of the server | [[CCreateAccountDlg]], [[CSetPasswordDlg]], [[PlayerDB::SetAccountPassword]] | Nothing opens them. The `password` file that `SetAccountPassword` writes into the account folder is read nowhere. |
| Hiding the whole interface | [[Win3DDrawAll]] returns while `s_DrawSuppressCount` is positive | Nothing writes the counter. `[Hud] hide_key` of `decomp_extended.ini` hides the HUD and the cursor through the option table instead. |

### Unfinished features

These features lack code or data in both the original and the decomp.

| Feature | What exists | What is missing |
|---|---|---|
| Lightning bolts in nebulae | A `[Lightning]` section of a nebula file is read by [[NebulaLightning::LoadINI]]; [[NebulaLightning::Draw]] draws bolt segments | Nothing loads the bolt texture, builds the segments or advances the countdown. No stock nebula has the section. |
| Mission debug texts | 16 `Act_DebugMsg` lines in the missions M01A, M04, M05 and M06 ("Player getting too far from juni.", "All random encounters destroyed") | [[CActDebugMsg::Execute]] returns without showing the text. |
| Unused developer options | `PHYS WIRES`, `PHYS SPHERES`, `SHIELDS`, `DISPLAY SHIP IDS`, `LIGHTS_DEBUG` and 19 other rows | No code reads these options, so changing them has no effect. |
| Main menu asteroid ring | `DATA\SCRIPTS\INTRO\intro_volcanoplanet.thn` creates three effects `Intro_volcanoplanet_sun_asteroids` with mesh appearances (meshes `beryl_asteroid10`, `beryl_asteroid90`, `beryl_asteroid30`) on the volcano planet | The script's events start the volcanic glows, the storm and the sun, and never these three. Even with mesh name formatting fixed, the names resolve to `fx\misc\beryl_asteroid*.3db`, which do not exist. |
| Debug packets | Codecs for `DBGCREATESHIP`, `DBGLOADSYSTEM`, `DBGCONSOLE`, `DBGFREESYSTEM` and others | No client sends them; the server logs "... encountered in release mode" and does nothing. |
| A death penalty in multiplayer | The stock `freelancer.ini` has `death_penalty = 100` in `[Server]` | FLServer.exe tests the key name and discards the value. |

[[NebulaLightning::Draw]] skips drawing while the countdown is negative. The loader sets the initial value and no code updates it. A gap of zero or less lets the original proceed with a missing texture. The decomp checks for a null texture and returns safely.

:::excerpt NebulaLightning::Draw
from: Nothing unless Active
to: return;
caption: Lightning rendering exits early when the texture is missing
:::

## Feature settings and data files

| Where | Key or data | Effect |
|---|---|---|
| `freelancer.ini` `[Developer]` | `nav_map_teleport`, `nav_map_zone_outlines`, `menu_layout_frames`, `run_when_inactive`, `missions_cannot_fail`, `server_traffic_panes`, `option = <name>, <value>` | The switches of the first group ([developer_switches.md](../developer_switches.md)). `allow_multiple_instances` in the same section is the decomp's own and lets several clients run on one machine. |
| `decomp_extended.ini` | `[Display] draw_when_inactive`, `[Hud] hide_key`, `[TargetPanel] switch_to_target_toggles_top_down`, `[Controls] diagonal_strafe` | Settings that build on the same parts: drawing in an inactive window, hiding the HUD by key, switching the target view, diagonal strafing. |
| Data | `FX\effects.ini`, `EQUIPMENT\select_equip.ini`, `SOLAR\loadouts.ini` | The trade lane tube on the rings, as shown above. |
| Data | `DATA\INTERFACE\optlist.ini`, `PerfOptions.ini` | The difficulty row, God Mode. |
| Data | `DATA\INTERFACE\keymap.ini`, `keylist.ini` | Keys for strafing up and down, trailing closer and farther, the evade manoeuvre. |
| Command line | `+G` | God Mode in single player. |

Teleporting, preventing mission failure, disabling collisions and hiding scene layers can give players an unfair advantage. Use these options only in single player or with the server operator's permission. Each setting applies locally. Network packets never include the switch values.

## Related pages

- Related systems: [HUD and interface](#/atlas/hud-and-interface), [Effects and lights](#/atlas/effects-and-lights), [Missions and the story script](#/atlas/missions-and-story), [Network and the server](#/atlas/network-and-server).
- The [trade lane trail](#/trail/riding-a-trade-lane) follows a ship through the rings that carry the tube.
- [developer_switches.md](../developer_switches.md): every `[Developer]` key and every entry of the option table.
- [retail_bugs_fixed.md](../retail_bugs_fixed.md): the fix of the effect mesh name (CB-176). [deviations.md](../deviations.md): `allow_multiple_instances`.
