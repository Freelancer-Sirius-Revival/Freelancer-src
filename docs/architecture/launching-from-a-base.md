---
title: Launching from a base, docking ring and station paths
summary: How the server selects the launch point of a ship that leaves a base, how CLaunchAction and CLaunchBehavior move it out of a docking ring, a berth or a mooring, when the pilot gets control, and how NPC launches and multiplayer differ.
cover: media/launching-from-a-base/cover.svg
schematic: media/launching-from-a-base/schematic.svg
tags: [Ships, Multiplayer, AI]
audience:
  - contributors
  - modders
symbols:
  - Server::IServerImpl::PlayerLaunch
  - Server_GetLaunchPosition
  - CEqObj::LaunchPos
  - CShip::Launch
  - CLaunchAction
  - CLaunchAction::Start
  - CLaunchAction::Update
  - CLaunchAction::do_simulation_controller
  - CLaunchBehavior
  - CLaunchBehavior::OnUpdate
  - CLaunchBehavior::StartLaunchSequence
  - CClientShipGameobj::LaunchFromDock
  - CSrvShip::LaunchComplete
  - CStarSystem::Launch
  - LaunchQueuedShips
depends_on: []
pipeline_test: false
---

## Scope

This guide documents what happens between the Launch button of a base and the ship in free flight: the base screen's launch request, the server's choice of the launch point, the movement out of a docking ring, a station berth or a mooring, the return of control to the pilot and the end of the launch on the server. It also covers NPC launches from stations, docking rings and capital ships.

| Part | Code | Section |
|---|---|---|
| Base screen to space | [[CObjectShip::PlayLaunchScript]], [[CSpaceApp::Init]], [[SpawnPlayerShip]] | [Base screen to space](#/guide/launching-from-a-base?section=base-screen-to-space) |
| Launch point | [[Server::IServerImpl::PlayerLaunch]], [[Server_GetLaunchPosition]], [[CEqObj::LaunchPos]] | [Launch point](#/guide/launching-from-a-base?section=launch-point-of-a-player-s-ship) |
| Docking ring path | [[CLaunchAction]] as physics controller | [Docking ring path](#/guide/launching-from-a-base?section=docking-ring-path-in-claunchaction) |
| Berth and mooring exit | [[CLaunchBehavior]] | [Berth and mooring exit](#/guide/launching-from-a-base?section=berth-and-mooring-exit-in-claunchbehavior) |
| Control and camera | [[CEqObj::SetControlExclusion]], [[CClientShipGameobj::LaunchFromDock]], [[CSpaceApp::UpdateSpaceDocking]] | [Control and camera](#/guide/launching-from-a-base?section=pilot-control-and-camera-during-the-launch) |
| Launch completion | [[CSrvShip::LaunchComplete]] | [Launch completion](#/guide/launching-from-a-base?section=launch-completion-and-launch-invincibility) |
| NPC launches | [[LaunchQueuedShips]], [[CStarSystem::Launch]] | [NPC launches](#/guide/launching-from-a-base?section=npc-launches) |

The decomp fixes [GA-211](../retail_bugs_fixed.md#ga-211) in this code: in multiplayer the server's copy of a player's ship starts where the client starts the launch path. [Multiplayer ship position updates](#/guide/netcode-ship-updates?section=ga-211-the-server-s-copy-starts-at-the-launch-point) documents the bug, the fix and its measurements. The `[Launch]` keys of [`decomp_extended.ini`](../ini/decomp_extended.md#launch) default to the original behaviour. Docking, the approach into a base, is documented in the [docking trail](#/trail/docking-at-a-base) and in [Multiplayer authority](#/guide/netcode-authority?section=docking-launch-and-trade-lanes).

## Launch sequence of a player's ship

```mermaid
sequenceDiagram
  participant B as Base screen (client)
  participant C as Space (client)
  participant S as Server
  participant K as Content.dll
  B->>B: launch script, then BaseExit
  C->>S: RequestCreateShip
  S-->>C: ship ID
  C->>C: SpawnPlayerShip
  C->>S: PlayerLaunch
  S->>K: FREE_TERMINAL_REQUEST (not at a docking ring)
  K-->>S: free terminal
  S-->>C: LAUNCH (launch object, port, position)
  S->>S: CreateShip, launch invincibility
  C->>C: CShip::Launch, CLaunchAction
  C->>S: LaunchComplete
  S->>K: LAUNCH_COMPLETE
  %% anchor B -> CObjectShip::PlayLaunchScript
  %% anchor C -> SpawnPlayerShip
  %% anchor S -> Server::IServerImpl::PlayerLaunch
  %% anchor K -> CSpaceSupport::HandleMessage
```

The client runs the launch of the player's ship in single player and in multiplayer. The server selects the launch point and the port and ends the launch invincibility when the client reports the end of the launch.

## Base screen to space

[[CNavBar::OnButtonClicked]] handles the Launch tab. [[CheckLaunchEquipment]] refuses the launch, with a voice line and an 8 s tooltip, when the ship has no mounted engine, power plant or scanner. [[CObjectShip::PlayLaunchScript]] plays the `launching_script` of the room's `[PlayerShipPlacement]` (the ship leaving the base room) as a letterboxed sequence. When the script stops, or without a script, [[RequestGameflowMissionBriefing]] ends the base state. [[LeaveClientLocationBase]] sends `LocationExit` and `BaseExit` to the server, and [[CMissionBriefing::Update]] shows the nav map with the mission briefing or passes directly to space.

[[CSpaceApp::Init]] then requests the ship and launches it:

1. `RequestCreateShip`: the server reserves the ship's ID ([[Server::IServerImpl::RequestCreateShip]]). The client waits up to 60 s. In multiplayer a dialog that the player can cancel opens after 5 s.
2. [[SpawnPlayerShip]] creates the client's ship and calls `PlayerLaunch` with the reserved ID.
3. The client waits for the server's `LAUNCH` in the same way. Without an answer single player quits and multiplayer disconnects.

:::excerpt SpawnPlayerShip
from: s_PlayerLaunchAcknowledged = false;
to: ->PlayerLaunch
caption: SpawnPlayerShip sends PlayerLaunch after the ship exists on the client.
:::

## Launch point of a player's ship

[[Server::IServerImpl::PlayerLaunch]] refuses the call when the player already has a ship, the ID is not the reserved one or the ship archetype does not resolve. It adds the player to the system, dispatches `PLAYER_LAUNCH`, reads the launch point from [[Server_GetLaunchPosition]] and sends it in `LAUNCH`.

### Launch object and port in Server_GetLaunchPosition

| Case | Launch object | Port | Launch point |
|---|---|---|---|
| Leaving a base, the base has a dockable solar | the first solar whose `[Object] dock_with` names the base and that has a free terminal for the ship, else the first of these solars | docking ring: 1; other objects: the free terminal Content reports, else 0 | [[CEqObj::LaunchPos]] of that port |
| Leaving a base without a dockable solar | none | -1 | 2.2 × the radius of the base's object from that object, towards the system origin, facing the origin; a warning in `FLSpew.txt`. The base's object is the first solar whose `[Object] base` names the base. |
| Leaving a base that has no object in the system | none | -1 | the system origin; an error in `FLSpew.txt` |
| Not leaving a base, with `starting_ring` in the character file | the named solar | 1 for a docking ring, else 0 | [[CEqObj::LaunchPos]] of that port |
| Not leaving a base, otherwise | none | -1 | the saved position and orientation |

[[CStarSystem::CollectDockableSolars]] reads `dock_with`, not `base`. On Planet Manhattan only `Dock_Ring_Li01_01` and `Li01_docking_fixture_1` have `dock_with = Li01_01_Base`. The server uses the first one in the system's solar list that has a free terminal for the ship, and the first of all if none has. The original always uses the first of all.

:::excerpt LaunchFromBase
from: const CSrvGameObject& dock = ChooseLaunchSolar
to: return LaunchFromPort
caption: A docking ring launches from port 1; for any other object the server requests a free terminal from Content.
:::

For a launch object other than a docking ring the server dispatches `FREE_TERMINAL_REQUEST`. The handler in [[CSpaceSupport::HandleMessage]] calls [[ChooseDockTerminal]] with the `mission_property` classes of the player's ship ([shiparch.ini mission properties](../ini/random-missions.md#shipsshiparchini-second-pass-mission-properties)):

- In single player it tests port 0 first. If port 0 does not fit the ship, such as a berth for a ship that moors, it selects a port as in multiplayer. The original tests port 0 only.
- In multiplayer it selects a random port that fits the ship's classes and that no ship in Content's docking list holds.

The handler reports the port with `pub::ReportFreeTerminal`. Without a report the port is 0.

### Launch point and orientation in CEqObj::LaunchPos

[[CEqObj::LaunchPos]] takes the hardpoint of the archetype's docking sphere with the port's index (the `docking_sphere` lines of `solararch.ini`, counted from 0). It returns the hardpoint's position and its orientation turned 180 degrees about the hardpoint's Y axis, because dock hardpoints point into the dock. For an invalid port or a hardpoint the model does not have, it returns the object's own position with its orientation turned 180 degrees about the Y axis. The decomp writes an error to `FLSpew.txt` for the missing hardpoint.

`PlayerLaunch` subtracts the ship's `HpMount` offset, rotated into the launch orientation, so that `HpMount` lies on the launch point. `LAUNCH` contains the launch object, the port, this position and the orientation ([[ServerLaunchInfo]]).

| Stock example | Archetype | Launch port | Launch hardpoint |
|---|---|---|---|
| Planet Manhattan | `dock_ring` (`Dock_Ring_Li01_01`) | 1 | `HpDockMountB` |
| Newark Station | `largestation1` (`Li01_08`) | a free berth: 0–3 | `HpDockMountA` to `HpDockMountD` |
| Battleship Missouri | `l_dreadnought` (`Li01_03`, type `STATION`) | the berth: 0 | `HpDockMountA` |

## Launch start on the client

[[IClientImpl::SendServerLaunch]] receives `LAUNCH`. In multiplayer it moves the ship to the transmitted position. In single player [[Server::IServerImpl::PlayerLaunch]] moves the shared ship object. `SendServerLaunch` then calls [[CClientShipGameobj::LaunchFromDock]], which acts only on the player's own ship:

:::excerpt CClientShipGameobj::LaunchFromDock
from: ship->Launch\(this, dockEqObj, launchIndex\);
to: StarSysSuppressPlayerCollisions
caption: The client starts the launch action and suppresses collisions with the player's ship for 7 s.
:::

[[CShip::Launch]] adds a [[CLaunchAction]] to the ship's actions and calls [[CLaunchAction::Start]]. The type of the launch object selects one of two mechanisms:

| Launch object | Mechanism | Ship start position | Ends |
|---|---|---|---|
| Docking ring | [[CLaunchAction]] as physics controller on a fixed path | 240 m behind the launch point | after 3 s |
| Station (type `STATION`, including battleships) or capital ship | a Launch directive for [[CLaunchBehavior]] | the launch point | when the behaviour ends |
| Any other object | none: `Start` returns | the launch point | never: the action stays registered. The server's launch invincibility stays on, in multiplayer for 120 s |

A `LAUNCH` without a launch object only moves the ship to the transmitted position.

:::excerpt CLaunchAction::Start
from: if \(\(m_BaseType & OBJ_DOCKING_RING\) == 0\)
to: bm->SetCurrentDirective\(dir, &op\);
caption: A station or capital ship launch gives the ship a Launch directive, or ends at once with [Launch] manual_launch.
:::

## Docking ring path in CLaunchAction

For a docking ring [[CLaunchAction::Start]] switches off the ship's collisions, sets its throttle to 0 and its control exclusion to `CONTROL_EXCLUSION_ALL`, and registers the action as the ship's physics controller. The action always uses port 1 of a docking ring. The path end is 150 m ahead of the launch point, with the ship's `HpMount` on the path.

Every physics step, [[CLaunchAction::do_simulation_controller]] places the ship on a straight line through the end point, along the launch orientation:

- For the first 2.5 s (`LAUNCH_DECEL_TIME`) the distance behind the end is `150 × (r / 2.5)² + 80 × r + 40` metres, with `r` the seconds left of the 2.5 s.
- For the last 0.5 s (`LAUNCH_COAST_TIME`) the ship moves at 80 m/s over the remaining 40 m.

:::excerpt CLaunchAction::do_simulation_controller
from: if \(m_LaunchElapsed < decel\)
to: BeamObject\(interpPos
caption: The path position from the elapsed time: a quadratic deceleration, then 40 m at constant speed.
:::

| Time after the start | Position of `HpMount` relative to the launch point | Speed |
|---|---|---|
| 0 s | -240 m | 200 m/s |
| 1 s | -64.0 m | 152 m/s |
| 2 s | 64.0 m | 104 m/s |
| 2.5 s | 110.0 m | 80 m/s |
| 3 s | 150.0 m | 80 m/s |

:::media media/launching-from-a-base/ring_path.mp4
caption: A launch from Planet Manhattan's docking ring in single player, seen from the side. The ship (green box at its HpMount) moves from the path start 240 m behind the launch point HpDockMountB to the path end 150 m ahead of it in 3 s, then flies on at 80 m/s with full throttle.
alt: Side view of the docking ring and the planet with a cyan circle at the launch point, two yellow circles at the path's start and end, and a small green box that moves from left to right.
symbols: [CLaunchAction::do_simulation_controller, CLaunchAction::Update]
recipe: tools/harnesses/fl_probe/scenarios/scene_launch_ring.ini
:::

The ship's orientation stays the launch orientation for the whole path. The controller sets the position directly, so engine, thrusters and collisions have no effect.

### End of the docking ring path

When 3 s have passed, [[CLaunchAction::Update]] sets the throttle to `[Launch] ring_exit_throttle` (default 1, full throttle) and adds 80 m/s along the ship's heading. In multiplayer it turns the player's ship by a random angle of up to 22.5 degrees left or right and up or down, so that ships launched one after another do not follow the same line. It then switches collisions on, clears the control exclusion, reports the launch completion and sets the throttle and the throttle of the current behaviour to `ring_exit_throttle` again.

:::excerpt CLaunchAction::Update
from: shipObject->EnableCollisionsR\(true\);
to: UpdateCurrentBehaviorThrottle
caption: The end of a docking ring launch: control back to the pilot, completion report, exit throttle.
:::

When the ring's archetype has `docking_camera = 0`, the first physics step places the ship at the path end and the launch ends in the next update, without the 80 m/s push. No stock docking ring sets `docking_camera`. The 42 stock archetypes with `docking_camera = 0` are stations and one mission satellite, and on a launch from them the key has no effect.

## Berth and mooring exit in CLaunchBehavior

For a station or capital ship [[CLaunchAction::Start]] sets the control exclusion to `CONTROL_EXCLUSION_SCRIPTED_LAUNCH`, registers itself as the directive callback of the ship's behaviour manager and gives the ship a Launch directive with the port. [[CLaunchBehavior]] flies the ship out with the ship's own engine. It uses the three hardpoints of the port, which [[IObjInspectImpl::GetDockHardpoints]] derives from the docking sphere's hardpoint name:

| Point | Hardpoint for `HpDockMountA` | Role |
|---|---|---|
| Dock mount | `HpDockMountA` | the launch point |
| Middle point | `HpDockPointA01` | end of the bay exit |
| Outer point | `HpDockPointA02` | end of the launch |

A missing point takes the position of the dock mount.

[[CLaunchBehavior::OnEngage]] switches the shield off and the avoidance of obstacles off. [[CLaunchBehavior::OnUpdate]] then steps through these states:

| State | Action | Next |
|---|---|---|
| `LAUNCH_STATE_DWELL` | waits 3.5 s in the bay | plan |
| `LAUNCH_STATE_PLAN_APPROACH` | reads the three points and the offset of the ship's `HpMount` | await port |
| `LAUNCH_STATE_AWAIT_PORT` | port -1: plans again; port -2: ends the behaviour; other ports: [[CLaunchBehavior::StartLaunchSequence]] | exit bay |
| `LAUNCH_STATE_EXIT_BAY` | flies to the middle point in move mode `MOVE_MODE_NUDGE` at `[Launch] exit_bay_throttle_scale` (default 15 m/s), facing along the middle point's orientation; skipped for a straight path | fly out |
| `LAUNCH_STATE_FLY_OUT` | flies to the outer point; ends when the ship arrives or passes it; switches the shield on | done, or turn around |
| `LAUNCH_STATE_TURN_AROUND` | turns the ship by 180 degrees | done |

:::media media/launching-from-a-base/berth_exit.png
caption: The track of a launch from berth 0 of Newark Station in single player, 10 s after the launch. The ship stays at HpDockMountA for 4.2 s, flies at full throttle (80 m/s) through HpDockPointA01 to HpDockPointA02, 256 m from the mount, and continues at throttle 0.5 (40 m/s).
alt: Overhead view of Newark Station's berth with three labelled cyan circles in a line out of the bay, a dotted yellow track through them and the ship beyond the outer point.
symbols: [CLaunchBehavior::OnUpdate, CLaunchBehavior::StartLaunchSequence]
recipe: tools/harnesses/fl_probe/scenarios/scene_launch_berth.ini
:::

The behaviour aborts after 15 s for a player's ship and after 60 s for an NPC, and it finishes when the ship changes system. A path is straight when the dock mount, the middle point and the outer point lie on one line and the Z axes of the three hardpoints point along it.

[[CLaunchBehavior::StartLaunchSequence]] reads the terminal type of the docking sphere:

:::excerpt CLaunchBehavior::StartLaunchSequence
from: switch \(\(int\)type\)
to: default:
caption: A berth exit faces out of the bay and ends at half throttle. A pad exit turns the ship around at the outer point, a mooring exit only an NPC.
:::

| `docking_sphere` type | Orientation of the three points | At the outer point |
|---|---|---|
| `berth` | turned 180 degrees about their Y axis, so the ship faces out of the bay | throttle `[Launch] berth_exit_throttle` (default 0.5) |
| `ring`, `jump`, `airlock` | turned 180 degrees about their Y axis | throttle unchanged |
| `pad` | as in the model; never a straight path | turns the ship around |
| `moor_small`, `moor_medium`, `moor_large` | as in the model; never a straight path | turns an NPC around; a player's ship keeps its heading |

When the behaviour ends, [[CLaunchBehavior::OnDisengage]] switches the shield and avoidance on and reports the Launch directive as completed, also after an abort. The manager calls [[CLaunchAction::OnDirectiveComplete]], which clears the control exclusion and reports the launch completion.

With `[Launch] manual_launch = true`, `Start` gives no directive and calls `OnDirectiveComplete` at once, so the pilot controls the ship inside the bay. The key does not change a docking ring launch.

## Pilot control and camera during the launch

[[CEqObj::SetControlExclusion]] stores three bits that the launch uses:

| Bit | Effect while set | Ring (`CONTROL_EXCLUSION_ALL`, 7) | Berth (`CONTROL_EXCLUSION_SCRIPTED_LAUNCH`, 6) |
|---|---|---|---|
| 1 | [[CEqObj::Update]] skips the behaviour manager's tick, so steering and throttle input has no effect | set | clear: the Launch behaviour runs |
| 2 | no effect of its own. Trade lanes and the death camera set it with bit 1 as `CONTROL_EXCLUSION_FLIGHT` (3), and [[CEqObj::IsControlExcluded]] with that value is true when either bit is set | set | set |
| 4 (`CONTROL_EXCLUSION_CINEMATIC`) | the HUD camera hides the cursor and shows the letterbox; the client keeps the launch camera | set | set |

During a launch the cinematic bit hides the cursor and shows the letterbox, so [[CHUD_Maneuvers::OnEvent]] drops the throttle and strafe keys, [[CHUDCamera::OnEvent]] the steering keys and [[UpdateMouseFlightDirection]] the mouse flight. [[CLaunchBehavior]] ignores throttle and steering input as well.

[[CClientShipGameobj::LaunchFromDock]] selects the launch camera. It looks for the hardpoint `HPLaunchCam` plus the letter of the port's `docking_sphere` hardpoint (C for `HpDockMountC`) on the launch object, then `HPDockCam` plus the letter. When it finds one, [[CSpaceApp::SetDockingCameraTransform]] switches to the docking camera at that hardpoint, which turns to follow the ship. Otherwise it switches to the player camera. The camera selection does not read `docking_camera`.

:::media media/launching-from-a-base/launch_camera.png
caption: The launch camera at HpLaunchCamB of Planet Manhattan's docking ring 0.5 s after the launch in single player, with the letterbox of the cinematic control exclusion. The ship is in the middle of the ring.
alt: The docking ring seen along its axis from a camera on the ring, the small ship with its engine glow inside the ring, black bars at the top and bottom of the screen.
symbols: [CClientShipGameobj::LaunchFromDock, CSpaceApp::UpdateSpaceDocking]
recipe: tools/harnesses/fl_probe/scenarios/scene_launch_camera.ini
:::

[[CSpaceApp::UpdateSpaceDocking]] switches back to the player camera in the first frame in which the ship's control exclusion no longer has the cinematic bit, unless a mission script holds the camera:

:::excerpt CSpaceApp::UpdateSpaceDocking
from: if \(m_SpaceReady\)
to: SwitchCameraMode\(SPACE_CAMERA_PLAYER, nullptr\);
caption: The launch camera ends when CLaunchAction clears the control exclusion.
:::

## Launch completion and launch invincibility

[[Server::IServerImpl::PlayerLaunch]] creates the server's ship and, for a launch from an object, calls [[CSrvShip::ApplyLaunchInvincibility]]. The ship takes no damage until the launch completes. In multiplayer the server completes the launch itself when the client has not reported it after 120 s ([[CSrvShip::TickReportTimeout]]).

At the end of the launch, `CLaunchAction` calls `LaunchComplete` on the ship with the ID of the launch object. On the client [[CClientShipGameobj::LaunchComplete]] sends it to the server, in single player and in multiplayer. [[Server::IServerImpl::LaunchComplete]] passes it to [[CSrvShip::LaunchComplete]], which ends the launch invincibility and dispatches `LAUNCH_COMPLETE`:

:::excerpt CSrvShip::LaunchComplete
caption: The completion takes effect once per launch: it ends the protection and notifies Content.
:::

| Receiver of `LAUNCH_COMPLETE` | Effect |
|---|---|
| [[CSpaceSupport::HandleMessage]] | removes the ship from Content's docking list, which frees the port |
| `Cnd_LaunchComplete` ([[CCndLaunchComplete::Matches]]) | true for the labelled ship, and with a second value only for a launch from that object ([condition reference](../ini/missions-conditions.md)) |
| [[CMissionNagGreet::HandleMessage]] | the greeting comm to the player's ship |

In multiplayer a client reports the end of the launch of every ship that it sees. [[AntiCheat::AcceptLaunchComplete]] accepts only the first report of the ship's owner ([player reports](../security.md#player-reports)).

> **Original bugs, fixed in the decomp:** [CO-080](../retail_bugs_fixed.md#co-080), [GA-259](../retail_bugs_fixed.md#ga-259)
>
> - **CO-080.** When a station or capital ship is destroyed while a ship launches from it, the end of the launch reports a random ID or crashes the game. In the decomp the ID is kept from the start of the launch.
> - **GA-259.** The server accepts the report of any client. The launch invincibility of a ship ends when the first client that sees it has completed the launch, or when a changed client sends the report.

## NPC launches

Content creates a ship that launches from an object through the launch queue of that object:

- encounters with an `arrival` method `object_station`, `object_docking_ring`, `object_capital` or `object_all` ([formation placement](#/guide/npc-population?section=formation-placement)), only for a formation of one ship,
- mission ships with `arrival_obj` in their `[MsnShip]` or `[MsnFormation]` section, and random mission ships.

[[CSystemInfo::CreateNpcShip]] passes a ship with a launch object to [[QueueDockLaunch]]. [[LaunchQueuedShips]] runs at once and on every SpaceSupport heartbeat. For a station, docking ring or capital ship it calls [[CheckDockPermission]], which also chooses a free port that fits the ship's `mission_property` classes, at random.

| Response | Effect on the queue |
|---|---|
| Hostile or no fitting port | the ship is dropped |
| No port at all | the whole queue of the object is dropped |
| Busy | the whole queue is dropped unless the ship never expires (`longevity = -1`): such ships wait for the next pass |
| Access denied (a gate lock) | the ship is created with the port data left from the previous ship of the pass |
| Proceed | the ship is created at the port |

`PlaceLaunchedShip` places the ship with its `HpMount` on the port's hardpoint, turned 180 degrees about the hardpoint's Y axis except at a mooring or a pad. At a docking ring it places the ship 10–20 km above the hardpoint until the launch action moves it. Content puts a Launch directive first in the ship's directive list, except for a ship that never expires at a mooring or a pad, adds the ship to the docking list so that the port stays taken, and queues the launch radio line of the launch object.

:::excerpt StartLaunch
from: if \(\(targetType & OBJ_STATION\) == 0\)
to: pub::SpaceObj::Launch\(shipID
caption: Only a launch object that is not a station gets a server launch with CLaunchAction.
:::

| Launch object | Server launch | Movement | Invincibility and `LAUNCH_COMPLETE` |
|---|---|---|---|
| Docking ring | [[CStarSystem::Launch]] -> [[CShip::Launch]] | the ring path of [[CLaunchAction]] | yes |
| Station, including battleships | none | the Launch directive ([[CLaunchBehavior]]) | no |
| Object of type `CAPITAL` (none in stock) | [[CStarSystem::Launch]] -> [[CShip::Launch]] | [[CLaunchBehavior]] | yes |

The ship's entry in Content's docking list ends on `LAUNCH_COMPLETE` or, at the next update of the docking list, when the ship is no longer at the port. At a berth, pad or mooring that condition is a distance of 200 m from the hardpoint.

[[CStarSystem::Launch]] refuses a player's ship with an error in `FLSpew.txt`. In multiplayer the server runs the NPC's launch and clients draw the ship from its position updates.

## Single player and multiplayer

| | Single player | Multiplayer |
|---|---|---|
| Ship objects | One: the server wraps the client's ship object ([[CSrvShip]] over the client's [[CShip]]). | The client's ship and the server's copy, which follows the client's updates. |
| Who runs `CLaunchAction` for the player's ship | the client | the client |
| Port at a station | 0 | a random free port that fits the ship |
| Start position of the client's ship | the server moves the shared object to the launch point | the client moves its ship to the launch point from `LAUNCH` |
| Start position of the server's copy | the shared object | the start of the client's path ([[LaunchPathStart]], [GA-211](../retail_bugs_fixed.md#ga-211)) |
| End of a ring path | heading unchanged | heading turned randomly by up to 22.5 degrees |
| `LaunchComplete` | sent by the client through the local transport | sent by the client over the network |

[Launch, trade lanes, docking, jumps and death](#/guide/netcode-ship-updates?section=launch-trade-lanes-docking-jumps-and-death) documents the position updates of the first seconds after a multiplayer launch and the throttle the other clients see ([CB-137](../retail_bugs_fixed.md#cb-137)).

## Launch settings

The `[Launch]` keys of [`decomp_extended.ini`](../ini/decomp_extended.md#launch):

| Key | Default | Effect |
|---|---|---|
| `ring_exit_throttle` | 1 | Throttle at the end of a docking ring launch. |
| `manual_launch` | false | A station or capital ship launch ends at once: the pilot controls the ship inside the bay. |
| `exit_bay_throttle_scale` | 15 | Speed in m/s of the bay exit to the middle point on a path that is not straight. |
| `berth_exit_throttle` | 0.5 | Throttle at the outer point of a berth. |

The launch behaviour reads `exit_bay_throttle_scale` and `berth_exit_throttle` in the process that runs it: the player's client for the player's ship, the server for an NPC.

Data that controls a launch:

| Data | Effect on the launch |
|---|---|
| `[Object] dock_with` in the system file | the objects a base launches from ([dock_with](../ini/world-data.md#25-object)) |
| `docking_sphere` in `solararch.ini` | the port order, terminal type and launch hardpoint ([docking_sphere](../ini/archetypes-ships-solars-asteroids.md#keys-shared-by-ship-and-solar-ceqobjarchetyperead)) |
| `HpDockPoint<letter>01`, `HpDockPoint<letter>02` in the model | the path of a berth or mooring exit |
| `HPLaunchCam<letter>`, `HPDockCam<letter>` in the model | the launch camera of the port with `HpDockMount<letter>` |
| `docking_camera` in `solararch.ini` | `0` on a docking ring skips the ring path |
| `mission_property` in `shiparch.ini` | the ports a ship may launch from ([mission properties](../ini/random-missions.md#shipsshiparchini-second-pass-mission-properties)) |
| `HpMount` in the ship model | the point of the ship placed on the launch point |
| `launching_script` in a room's `[PlayerShipPlacement]` | the base scene before space ([room files](../ini/world-data.md#55-playershipplacement--forsaleshipplacement)) |

## Original bugs and decomp differences at launch

| ID | Subject | Decomp |
|---|---|---|
| [GA-211](../retail_bugs_fixed.md#ga-211) | The server's copy of a ship that launches from a docking ring starts at the launch point and slides backwards. | The copy starts at the start of the client's path ([section](#/guide/netcode-ship-updates?section=ga-211-fix)). |
| [GA-286](../retail_bugs_fixed.md#ga-286) | In multiplayer the launch clearance of the station or docking ring does not reach the player. | The server knows the position of the player before it sends the message. |
| [CB-136](../retail_bugs_fixed.md#cb-136) | [[SpawnPlayerShip]] starts the ship with the default auto-level and level camera while the HUD toggles keep the last flight's states. | The ship takes the toggles' states. |
| [CB-167](../retail_bugs_fixed.md#cb-167) | The maneuver panel is drawn unset for a few frames after a launch. | Its buttons are set up when it is shown. |
| [CB-072](../retail_bugs_fixed.md#cb-072) | After a launch the status panel activates weapon group 1 but can keep the group of the last flight as the current one. | Group 1 is also the current group. |
| [GA-160](../retail_bugs_fixed.md#ga-160) | The equipment check at base exit kicks a player who bought the same ship type again. | Counts the package equipment of every ship bought during the visit. |
| [CO-080](../retail_bugs_fixed.md#co-080) | A launch from an object that is destroyed during the launch ends with a random ID or a crash. | The ID is kept from the start of the launch. |
| [GA-005](../retail_bugs_fixed.md#ga-005) | A base exit without a visit record executes a debug break. | The process continues. |

> **Original bugs, fixed in the decomp:** [GA-251](../retail_bugs_fixed.md#ga-251), [crash offsets](../crash_offsets.md)
>
> A launch crashes in five cases. The decomp writes a line to the log and handles them as follows:
>
> - A base without a dockable solar launches the ship beside its object. The original looks for this object by the ID of the base and never finds it (GA-251).
> - A base with no object in its system launches the ship at the system origin.
> - A docking sphere whose hardpoint the model does not have launches the ship at the object's position.
> - A `LAUNCH` from an object the client's system files do not have ends the game with a message, because the ship cannot leave the base.
> - `PlayerLaunch` refuses a ship archetype that does not resolve ([network hardening](../network_hardening.md#serverdll-and-contentdll)).
