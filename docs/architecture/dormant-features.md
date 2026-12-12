---
title: Dormant features of the original game
summary: Features the shipped game contains and nothing switches on - nav map teleport and zone outlines, menu layout frames, missions that cannot fail, server traffic panes, the developer option table, the trade lane tube effect, the hidden difficulty row - and how the decomp lets a reader reach each of them.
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

## In brief

The shipped Freelancer contains complete features that no menu, key or data file of the stock game reaches: a debug teleport on the nav map, red outlines of every zone, red frames round the elements of the menu screens, a story mission mode that cannot fail, traffic figures in the server window, a table of 70 developer options whose editing menu was removed, and an effect that shows an energy tube in the trade lane rings. Some of them wait for a flag that only the constructor writes, some for data that no stock file provides, some for code the shipped game does not have.

This guide sorts them into three groups and shows, for each, the code that holds it, why nothing reaches it in the shipped game, and how the decomp reaches it:

| Group | What it takes | Examples |
|---|---|---|
| Reachable with a switch | One line in `[Developer]` of `freelancer.ini` | nav map teleport, zone outlines, menu layout frames, missions that cannot fail, server traffic panes, the developer options |
| Reachable with added data | A data file, a command line flag, or a `[Fixes]` key with data | the trade lane tube, God Mode, keys without a binding, the quick start, `turret_sound` |
| Present but not reachable | Code that the shipped game also lacks | nebula lightning bolts, mission debug texts, the main menu's asteroid ring |

A switch changes nothing until it is set: without the `[Developer]` section the decomp behaves as the original. The section is the decomp's own; the original does not read it.

:::media media/dormant-features/title_nav_map.png
caption: The nav map of the New York system with [Developer] nav_map_zone_outlines and nav_map_teleport: every zone of the system as a red outline, and the amber TELEPORT TO? above the system name
alt: The game in space near Planet Manhattan with the nav map open in the middle; the system map is covered with red rings and rectangles, and amber text TELEPORT TO? sits above NEW YORK
symbols: [CNNNavMap::DrawZoneOutlines, CNNNavMap::MouseEvent]
recipe: tools/harnesses/fl_probe/scenarios/scene_nav_map.ini
:::

## How a switch reaches the code

Each dormant feature in the first group waits on a value that the original sets once to zero and never changes: a member that only the constructor writes, a byte in the data segment with readers and no writer, or a table of defaults. The decomp replaces each such zero with the value of a key. Three readers take the keys: the client reads its keys once at start-up, Content.dll reads `missions_cannot_fail` when it creates the first mission script, and FLServer.exe reads `server_traffic_panes` when it creates its window.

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

The client's reader fills the flags that the nav map, the menu pages and the option table read later. `WinMain` calls it after the option table has its defaults and before anything reads an option:

:::excerpt LoadDeveloperSwitches
from: if \(reader.IsValue\("nav_map_teleport"\)\)
to: g_UIPageLayoutFrames = ReadSwitch\(reader\);
caption: The client's [Developer] keys and the flags they fill
:::

`bin\freelancer.ini` carries the section commented out, one line per key. Every switch that is on writes a notice line such as `Developer: nav_map_teleport is on` to `FLSpew.txt`. The full reference of the keys, with their limits in single player and multiplayer, is [developer_switches.md](../developer_switches.md).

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

## Reachable with a switch

### Nav map teleport: `nav_map_teleport`

The nav map has a text control `NavMapDebugText` with the string "TELEPORT TO?" (string id `IDS_TELEPORT_TO`, 0x4d2) and a branch of its mouse handler that moves the player's ship to the clicked point. Both depend on `m_DebugTeleportMode`. The original stores 0 to it in the constructor, at every opening of the map and after a teleport, and nowhere stores 1. In the decomp the show handler [[CNNNavMap::ProcessMessage]] stores the key's value at every opening.

While the mode is on, the first click on the system map (a release that does not end a drag) moves the ship there instead of opening the object tools. [[CNNNavMap::MouseEvent]] converts the map point to system coordinates with the map's scale and calls `BeamObject` with the ship's own orientation; the mode then ends until the map opens again:

:::excerpt CNNNavMap::MouseEvent
from: The debug beam
to: m_DebugText->Hide\(\);
caption: The teleport: the map point divided by the map scale, the ship beamed there, the mode ended
:::

The ship lands where the click points on the map: the map's north is -z, both axes have the map's own scale, and the height is 0, the plane of the map. Nothing tests the target: the ship can land inside a planet, a station or a sun. A map that shows another system gives a point that is used in the current system. In multiplayer the client moves its own ship and the new position reaches the server as an ordinary position update, so on someone else's server the switch is cheating; the decomp's server logs a jump beyond cruise speed (`[AntiCheat] teleport_margin` of `decomp_extended.ini`).

:::media media/dormant-features/teleport.mp4
caption: [Developer] nav_map_teleport in motion: F6 opens the nav map with TELEPORT TO?, a click on empty space of the system map east of Planet Manhattan, and the ship is 30 km away when the map closes
alt: A clip: the ship near Planet Manhattan, the nav map opens, a click on the map, the map closes and the ship is in open space
symbols: [CNNNavMap::MouseEvent]
recipe: tools/harnesses/fl_probe/scenarios/scene_nav_teleport.ini
:::

:::media media/dormant-features/teleport_after.png
caption: The same teleport from above, north up: the arrow runs from the start near Planet Manhattan to the ship, 30,253 m east and a little south of it. The ship arrives at height 0, the plane of the map
alt: A view from above with Planet Manhattan at the upper left and a yellow arrow labelled teleport, 30253 m running east to a green callout on the ship
recipe: tools/harnesses/fl_probe/scenarios/scene_nav_teleport.ini
:::

### Zone outlines on the system map: `nav_map_zone_outlines`

[[CNNNavMap::DrawZoneOutlines]] draws every zone of the current system as thin red bands on the system map: spheres and ellipsoids as rings of 16 points, boxes as their top rectangle, cylinders as the rectangle through their axis; ring and mesh zones get no outline. The function returns at once unless `m_DrawZoneOutlines` is set, which the original's constructor sets to 0 and nothing else writes. The decomp's constructor stores the key's value.

The outlines show the extents of zones that the stock map does not draw at all: population zones, the exclusion holes of asteroid fields, the mission zones of random missions, the trade lane zones. They are drawn on the client only and change nothing else.

:::media media/dormant-features/zone_outlines_pair.png
caption: New York system map: left the stock map, right with [Developer] nav_map_zone_outlines. The outlines cover the system's population, field, exclusion and trade lane zones; the stock map shows only the lanes and the known bases
alt: Two crops of the nav map side by side; the left shows the grid with thin trade lane lines and two base names, the right the same grid covered by dense red rings and rectangles
symbols: [CNNNavMap::DrawZoneOutlines]
recipe: tools/harnesses/fl_probe/scenarios/scene_nav_map.ini
:::

A second flag of the same kind, `m_OutlineObjectOrNebulaZonesOnly`, limits the outlines to object zones and nebulae. The original also only zeroes it, and the decomp has no key for it.

### Red frames on the menu pages: `menu_layout_frames`

The menu screens made of `PAGE_*` page files (server list, character selection and creation, account selection, credits) are built from five element classes. The `Draw` function of each draws a red frame round its element while one byte is set, through [[UIPageDrawLayoutFrame]]: texture, culling, depth test and blending off, colour (255, 0, 0), a line loop at the element's corners. In the original the byte has five readers and no writer. The decomp names it `g_UIPageLayoutFrames` and sets it from the key; [[CUIStaticText::Draw]], [[CUITextMsgButton::Draw]], [[CUIListBox::Draw]], [[CUIWinObject::Draw]] and [[CUIWinDeform::Draw]] test it.

The frames show where each element's box lies, the hit area of a text button included. The frame is drawn before the element's own visibility tests, so hidden elements get a frame as well. On the server list page the frames appear round the buttons, the server description box and the list area; the page's titles and column headings show none.

:::media media/dormant-features/layout_frames_pair.png
caption: The server list page: left stock, right with [Developer] menu_layout_frames. Red frames lie round the buttons, the server description box and the list area; the titles and column headings of this page get none. The row below magnifies the lower left of both pages
alt: The multiplayer server list page twice with a magnified row below; in the magnified right half thin red rectangles outline the Main Menu button, the server description box and the corner of the server table, in the left half there are none
symbols: [UIPageDrawLayoutFrame, CUITextMsgButton::Draw]
recipe: tools/harnesses/fl_probe/scenarios/scene_layout_frames.ini
:::

### Story missions that cannot fail: `missions_cannot_fail`

Every request of a story mission to change its state goes through [[CMissionScript::SetDesiredMissionState]]. The function drops a request to fail while `m_IgnoreFail` is 1:

:::excerpt CMissionScript::SetDesiredMissionState
caption: A request to fail is dropped while m_IgnoreFail is 1
:::

In the original the only write of `m_IgnoreFail` is the constructor's 0. The decomp's constructor takes the value from [[ContentMissionsCannotFail]], which reads the key from the `freelancer.ini` beside the program that runs the missions: in single player the game's file, in multiplayer the server's. With the key on, `Act_ChangeState` with `FAIL`, the countdown warnings ("you strayed too far") and the friendly-fire failure all leave the mission running; requests to succeed pass. A mission whose only way on is its failure stays where it is, and a save made in that state keeps it. Random missions are not affected.

### A game that keeps running in a background window: `run_when_inactive`

The original has a flag that keeps a windowed single-player game's simulation running while its window is inactive; the only write of the flag is the start-up's 0. The decomp sets it from the key and also draws the frames while the window is inactive, which the original's frame function does not. `[Display] draw_when_inactive` of `decomp_extended.ini` does the same and covers multiplayer as well.

### Traffic panes in the server window: `server_traffic_panes`

FLServer.exe contains five status bar handlers that print the server's traffic, and its timer samples the counters every second. The original's status bar has two panes (message and uptime), and its message map connects none of the five handlers. With the key, [[CMainFrame::OnCreate]] creates seven panes and the message map connects the handlers, in this order: message, traffic (`%.2f kbi, %.2f kbo`, kilobytes received and sent), uptime, `Connects: %02d`, throughput (`%03.2f kbp/s`, kilobits per second), `PktOut: %05d`, `PktIn: %05d`. The figures are the original's: sums over the connected clients of the counters of guaranteed DirectPlay traffic since each client connected, so they fall when a client leaves.

:::media media/dormant-features/traffic_panes_pair.png
caption: FLServer's window with one client in space: left the stock status bar (message and uptime), right with [Developer] server_traffic_panes (message, traffic, uptime, Connects, throughput, PktOut, PktIn). Without the key the window is narrower
alt: Two FLServer summary windows side by side with numbered yellow frames on their status bars; the left bar has two panes, the right one seven with traffic figures
symbols: [CMainFrame::OnCreate]
recipe: tools/harnesses/fl_probe/scenarios/scene_traffic_panes.ini
:::

### The developer option table: `option = <name>, <value>`

The client keeps a table of 71 rows of developer options: a name, a default, and whether the row is a group header such as `[EFFECTS]`. The table belongs to an in-game debug menu that is not in the shipped game, so every option keeps its default for the whole session. [[GetGameOption]] reads the values; the code calls it in about 180 places, for example "draw particles when `[EFFECTS]` and `PARTICLES` are on". An `option` line sets the value of every row of that name right after the defaults are set, before any reader runs. The entries a player notices most:

| Entry | Default | What another value does |
|---|---|---|
| `INVERSE MOUSE` | 0 | 1: mouse flight with the vertical axis inverted. The stock Controls screen has no such option. |
| `HUD` | 1 | 0: the gauges, the contact list's rows, the target brackets and the cruise bar are not drawn; the corner panels, the weapons list and the NeuroNet buttons stay. With `[INTERFACE]` also 0 the space view shows no interface (the tube clip below). |
| `TARGET WINDOW LOCK` | 0 | 1: the target view looks at the target in the target's own frame. |
| `AMBIENT` | 0 | n: n is added to each channel of the system's ambient light (cut at 255). |
| `LIKE_PETAL` | 0 | 1: base rooms without characters and ships. |
| `DISABLE_COLLIDE` | 0 | Not 0: the player's ship has no collisions in this client. |
| `STARS`, `SHIPS`, `PLANETS`, `NEBULA`, `TRADE_LANES`, ... | 1 | 0: that layer of the scene is not drawn. |

The table of every entry with a reader, and the list of entries that nothing reads, are in [developer_switches.md](../developer_switches.md#the-developer-option-table). `DISABLE_COLLIDE` needs more than a changed default: the original's reader acts only on a change after its first call, so the decomp's reader applies the value whenever the ship's collisions come on again.

:::media media/dormant-features/option_ambient_pair.png
caption: option = AMBIENT, 100: 100 added to each channel of New York's ambient light. Planet Manhattan's night side from 17 km, the sun behind the planet; with the option the surface and the debris in front of it show
alt: The same dark view of Planet Manhattan twice; on the left the planet is a dim blue disc, on the right its seas, clouds and continents are clearly visible and the debris around it is brighter
symbols: [GetGameOption]
recipe: tools/harnesses/fl_probe/scenarios/scene_option_ambient.ini
:::

:::media media/dormant-features/option_like_petal_pair.png
caption: Manhattan's bar: left stock, middle with option = LIKE_PETAL, 1, right the difference of the two. The room, its lights and its interface stay; the characters are not drawn, and the difference shows the characters alone
alt: The bar of Planet Manhattan twice and their difference; on the left patrons stand at the bar and sit at the tables, in the middle the same room is empty, on the right only the patrons show on black
symbols: [GetGameOption]
recipe: tools/harnesses/fl_probe/scenarios/scene_option_like_petal.ini
:::

## Reachable with added data

### The trade lane tube effect `gf_TLR_tube`

`DATA\FX\MISC\gf_tlr_tube.ale` holds one effect: a single permanent particle (lifespan 1e8 s, speed 0) with a mesh appearance whose mesh name is `TLRtube`. `DATA\FX\MISC\tlrtube.3db` is that mesh: an animated energy tube with the material `tlr_energy` (texture `torus2b.tga`), 310 m across and 1257 m long along its z axis. `misc_ale.ini` lists the effect as the `[VisEffect]` `gf_TLR_tube`; no `[Effect]` of the stock data uses it, so no object of the game carries it.

Even with data that attaches it, the original shows nothing. Alchemy's mesh appearance asks freelancer.exe's mesh factory for one mesh per particle and passes the mesh name ([[AlchemyImpl::CFXMeshAppearance::EmitOne]]); the factory never reads the name and formats the path `fx\misc\%s.3db` with a null pointer, so every load is `fx\misc\(null).3db` and fails. The decomp formats the name when `[Fixes] effect_mesh_name` of `decomp_extended.ini` is on, which is the default ([retail_bugs_fixed.md](../retail_bugs_fixed.md), CB-176):

:::excerpt src/Freelancer/Client/Common/Graphics/FLFXMesh.cpp
from: if \(s_FixEffectMeshName\)
to: FXMeshPathFormat\(&path, FX_MESH_PATH_FORMAT, name\);
caption: The mesh factory formats the appearance's mesh name with [Fixes] effect_mesh_name
:::

With the fix, three entries attach the tube to both lane openings of every New York (Li01) ring. An `[Effect]` makes the visual effect an equipment effect, an `[AttachedFX]` makes it equipment, and two lines in the rings' loadout mount it on the hardpoints `HpRightLane` and `HpLeftLane`, the centres of the ring's two lane openings (local y +252 m and -254 m, their z axis along the lane):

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

The mesh then sits at the hardpoint, drawn with depth writes off for the particle's lifetime: a translucent tube through each opening, about 600 m out on either side of the ring.

:::media media/dormant-features/tube_pair.png
caption: gf_TLR_tube on the lane openings of trade lane ring 147 in New York, from 900 m: left without [Fixes] effect_mesh_name (fx\misc\(null).3db), right with it (fx\misc\TLRtube.3db), the staged data above attaching the effect
alt: The same view of a trade lane ring twice; on the right a translucent yellow and violet energy tube runs through both openings of the ring
symbols: [AlchemyImpl::CFXMeshAppearance::EmitOne]
recipe: tools/harnesses/fl_probe/scenarios/scene_fx_mesh_tube.ini
:::

:::media media/dormant-features/tube_orbit.mp4
caption: One orbit around ring 147 in 8 s, 1200 m away: the tube's animated texture through both lane openings, with the staged data above and [Developer] option = HUD, 0 and [INTERFACE], 0 for a view without interface
alt: A clip circling a trade lane ring; two translucent yellow and violet tubes run through its upper and lower openings, with Planet Manhattan and the sun passing behind
symbols: [AlchemyImpl::CFXMeshAppearance::EmitOne]
recipe: tools/harnesses/fl_probe/scenarios/scene_fx_mesh_tube_orbit.ini
:::

The effect file `intro_volcanoplanet.ale` also has mesh appearances; they are described under the unfinished features below.

### God Mode and the hidden difficulty row

The Options screen has a difficulty selector (option `DIFFICULTY_SCALE`, row id 0x57f) with four steps: God Mode (0.0), Easy (0.5), Average (1.0) and Hard (1.5). The stock `DATA\INTERFACE\optlist.ini` lists it as row 18 of `[video]`, and a page shows only rows 0 to 13 of its section, so the row is never on screen. In single player the client sends the value to the server after login; [[Server::IServerImpl::ReqDifficultyScale]] clamps it to 0 to 2 and the damage the player's own ship takes is multiplied by it. Multiplayer sends nothing.

:::excerpt Server::IServerImpl::ReqDifficultyScale
caption: The server takes the scale in single player only, clamped to 0 to 2
:::

Three ways reach it:

- `optlist.ini`: move the line `option = 1407, -1, 2, true, false` into the first 14 rows of `[video]`, for example in place of the blank line `option = -1` that follows the first row. The row then appears on the Options screen's Performance page, the page of `[video]`.
- `PerfOptions.ini` in the user folder: `DIFFICULTY_SCALE = 0.00` for God Mode, up to `2.00` for double damage.
- The command line flag `+G` (or `-G`): [[CLoginMgr::Login]] sends 0.0 at every single-player login, whatever the options hold.

:::media media/dormant-features/difficulty_row.png
caption: The Performance page with the difficulty row moved into row 1 of [video], set to God Mode with two clicks on its left arrow
alt: The Options screen's Performance page; a yellow frame marks the second row, DIFFICULTY, whose slider reads God Mode, with a callout DIFFICULTY_SCALE
symbols: [Server::IServerImpl::ReqDifficultyScale]
recipe: tools/harnesses/fl_probe/scenarios/scene_difficulty_row.ini
:::

### Key commands without a key

The key map knows commands that have a handler but no binding in the stock `DATA\INTERFACE\keymap.ini`. [[CHUD_Maneuvers::OnEvent]] handles strafing up and down (`USER_MANEUVER_SLIDE_EVADE_UP`, `_DOWN`), trailing 20 m closer or farther (`USER_MANEUVER_TRAIL_CLOSER`, `_FARTHER`, kept between 20 m and 2000 m) and the evade manoeuvre (`USER_MANEUVER_CORKSCREW_EVADE`). The stock file binds only strafing left and right (`A`, `D` and the arrow keys) and lists them in the `[KeyMap]` group `IDR_SPACE`. A binding is added the same way:

```ini
[KeyCmd]
nickname = USER_MANEUVER_SLIDE_EVADE_UP
state = keydown, keyup
key = "R"

; in [KeyMap] nickname = IDR_SPACE
key = USER_MANEUVER_SLIDE_EVADE_UP
```

The Controls screen lists only the commands of `keylist.ini`; a command added there as a `[key]` entry can be rebound in the game. `[Controls] diagonal_strafe` of `decomp_extended.ini` combines a held left or right strafe with a held up or down strafe.

### Quick start into the autosave

[[CLoginMgr::LoadConfig]] reads a `[Login]` section of `freelancer.ini` that no stock file has. With `char = AutoSave`, single player skips the main menu: [[ComputeInitialEnvironment]] connects, logs in under the default name `SinglePlayer` and [[CLoginMgr::SelectAutoCharacter]] picks the autosave, so the game starts docked at the autosave's base or in space. Another `char` value names a saved character. When the character is not found, the game writes "ComputeInitialEnvironment() failed - exiting Freelancer" to `FLSpew.txt` and exits.

```ini
[Login]
char = AutoSave
```

### Smaller hooks that no stock data uses

| Feature | Code | How to reach it |
|---|---|---|
| A sound while a gun's turret turns | [[Archetype::CCliGunArchetype::Read]] reads `turret_sound` | `turret_sound = <sound nickname>` in a `[Gun]` section; no stock gun has it. |
| Eleven mission triggers | `Act_PilotParams`, `Act_PlayerForm`, `Act_PlayNN`, `Act_RelocateForm`, `Act_RepChangeRequest`, `Act_SetFlee`, `Act_SpawnShipRel`, `Cnd_CmpToPlane`, `Cnd_JumpgateAct`, `Cnd_NPCSystemExit`, `Cnd_RumorHeard` in the trigger table of [[src/Game/Content/Missions/MissionScript.cpp]] | A mission script line; none of the 1252 stock ini files uses them. The [mission script reference](../ini/missions-actions.md) describes them. |
| Administrator accounts | [[CAccount::InitFromFolder]] sets `Admin` when the account folder holds a file named `admin` | An empty file `admin` in the account's folder on the server. Only an administrator may send universe chat (`/u`). FLServer.exe has no command that writes the file. |

## Present but not reachable

### Complete code without a switch

These parts are complete in the original and in the decomp, and the decomp has no key for them:

| Feature | Code | Why nothing reaches it |
|---|---|---|
| A shield that stays down while an object is inside its bubble | [[CEShield::CanActivate]] tests `m_IntruderChecker` | Nothing creates a [[CEShieldIntruderChecker]]; the constructor stores null. |
| Faction feelings sent to multiplayer clients | [[IClientImpl::SendServerSetGroupFeelings]] and the packet codecs | Server.dll never calls the sender. |
| The server's Debug menu with "Crash Me" | [[CFLServerApp::OnDebugCrashMe]] writes through a null pointer | [[CMainFrame::OnCreate]] deletes the sixth menu at start-up. "Debug" and "AI Debugger" have empty handlers. |
| Create Account and Set Password dialogs of the server | [[CCreateAccountDlg]], [[CSetPasswordDlg]], [[PlayerDB::SetAccountPassword]] | Nothing opens them. The `password` file that `SetAccountPassword` writes into the account folder is read nowhere. |
| Hiding the whole interface | [[Win3DDrawAll]] returns while `s_DrawSuppressCount` is positive | Nothing writes the counter. `[Hud] hide_key` of `decomp_extended.ini` hides the HUD and the cursor through the option table instead. |

### Unfinished features

These have parts in the code and in the data, and the rest is missing in the original as well:

| Feature | What exists | What is missing |
|---|---|---|
| Lightning bolts in nebulae | A `[Lightning]` section of a nebula file is read by [[NebulaLightning::LoadINI]]; [[NebulaLightning::Draw]] draws bolt segments | Nothing loads the bolt texture, builds the segments or advances the countdown. No stock nebula has the section. |
| Mission debug texts | 16 `Act_DebugMsg` lines in the missions M01A, M04, M05 and M06 ("Player getting too far from juni.", "All random encounters destroyed") | [[CActDebugMsg::Execute]] returns without showing the text. |
| Developer options without a reader | `PHYS WIRES`, `PHYS SPHERES`, `SHIELDS`, `DISPLAY SHIP IDS`, `LIGHTS_DEBUG` and 19 more rows of the option table | The code that would draw or do them; setting them has no effect. |
| The main menu's asteroid ring | `DATA\SCRIPTS\INTRO\intro_volcanoplanet.thn` creates three effects `Intro_volcanoplanet_sun_asteroids` with mesh appearances (meshes `beryl_asteroid10`, `beryl_asteroid90`, `beryl_asteroid30`) on the volcano planet | The script's events start the volcanic glows, the storm and the sun, and never these three. With `[Fixes] effect_mesh_name` the names would resolve to `fx\misc\beryl_asteroid*.3db`, which do not exist. |
| Debug packets | Codecs for `DBGCREATESHIP`, `DBGLOADSYSTEM`, `DBGCONSOLE`, `DBGFREESYSTEM` and others | No client sends them; the server logs "... encountered in release mode" and does nothing. |
| A death penalty in multiplayer | The stock `freelancer.ini` has `death_penalty = 100` in `[Server]` | FLServer.exe tests the key name and discards the value. |

[[NebulaLightning::Draw]] shows where the original stops. The draw returns while its countdown is below zero, and the only write of the countdown is the load's negative start value. A section with a gap of 0 or less makes the original go on and read the texture that nothing loaded; the decomp also returns while the texture is null:

:::excerpt NebulaLightning::Draw
from: Nothing unless Active
to: return;
caption: The lightning draw returns while nothing has loaded its texture
:::

:::media media/dormant-features/intro_volcano.png
caption: The main menu's volcano planet scene as shipped: the script creates the three asteroid ring effects on the planet and starts only the volcanic glows, the storm and the sun
alt: The main menu with its five buttons on the left and a dark volcanic planet with orange lava fields at the lower right, a small moon and a bright sun above
recipe: tools/harnesses/fl_probe/scenarios/scene_intro_volcano.ini
:::

## What you can change

| Where | Key or data | Effect |
|---|---|---|
| `freelancer.ini` `[Developer]` | `nav_map_teleport`, `nav_map_zone_outlines`, `menu_layout_frames`, `run_when_inactive`, `missions_cannot_fail`, `server_traffic_panes`, `option = <name>, <value>` | The switches of the first group ([developer_switches.md](../developer_switches.md)). `allow_multiple_instances` in the same section is the decomp's own and lets several clients run on one machine. |
| `decomp_extended.ini` `[Fixes]` | `effect_mesh_name` (default true) | Effect mesh appearances load their mesh ([decomp_extended.md](../ini/decomp_extended.md#fixes)). |
| `decomp_extended.ini` | `[Display] draw_when_inactive`, `[Hud] hide_key`, `[TargetPanel] switch_to_target_toggles_top_down`, `[Controls] diagonal_strafe` | Settings that build on the same parts: drawing in an inactive window, hiding the HUD by key, switching the target view, diagonal strafing. |
| Data | `FX\effects.ini`, `EQUIPMENT\select_equip.ini`, `SOLAR\loadouts.ini` | The trade lane tube on the rings, as shown above. |
| Data | `DATA\INTERFACE\optlist.ini`, `PerfOptions.ini` | The difficulty row, God Mode. |
| Data | `DATA\INTERFACE\keymap.ini`, `keylist.ini` | Keys for strafing up and down, trailing closer and farther, the evade manoeuvre. |
| Command line | `+G` | God Mode in single player. |

Several switches give an advantage: the teleport, `missions_cannot_fail`, `DISABLE_COLLIDE` and the layer options that hide objects. Each acts only in the process that reads it, and no packet carries it; on someone else's server they are cheating.

## Related pages

- Atlas subjects: [HUD and interface](#/atlas/hud-and-interface), [Effects and lights](#/atlas/effects-and-lights), [Missions and the story script](#/atlas/missions-and-story), [Network and the server](#/atlas/network-and-server).
- The [trade lane trail](#/trail/riding-a-trade-lane) follows a ship through the rings that carry the tube.
- [developer_switches.md](../developer_switches.md): every `[Developer]` key and every entry of the option table.
- [retail_bugs_fixed.md](../retail_bugs_fixed.md): the fix of the effect mesh name (CB-176). [deviations.md](../deviations.md): `allow_multiple_instances`.
