---
title: Multiplayer ship position updates and dead reckoning
summary: When the owner's client and the server send UPDATEOBJECT for a ship, which clients receive it, how each receiver predicts motion between two packets, and the decomp fixes CB-137, CB-202 and GA-211.
cover: media/netcode-ship-updates/cover.svg
tags: [Multiplayer, Ships, Physics]
audience:
  - contributors
  - modders
symbols:
  - ClientObjDB_UpdateRemotePhysics
  - CRemotePhysicsSimulation::CheckForSync
  - CRemotePhysicsSimulation
  - CDeadReckonedVector
  - CRemotePhysicsController
  - CStarSystem::SPObjUpdate
  - CObserver::Update
  - CObserver::ShouldBeVisible
  - SPObjUpdateInfo
  - CommonUpdateObjectInfo
  - Server::IServerImpl::PlayerLaunch
  - LaunchPathStart
  - PaceShipUpdate
  - CObserver::QueuePositionUpdate
depends_on: []
pipeline_test: false
---

## Scope

This guide documents the multiplayer position updates of ships: when the owner's client sends `UPDATEOBJECT`, what the server checks and forwards, when the server sends NPC positions to each client, and how a receiver predicts motion between two packets. It is for contributors who change the client update code, the server observer or the dead reckoning, and for modders who change the view distances.

| Part | Code | Decomp difference |
|---|---|---|
| Update packet | [[SPObjUpdateInfo]], [[CUpdateObjectPacket::Encode]], [[CommonUpdateObjectInfo]] | [CB-137](../retail_bugs_fixed.md#cb-137): the client sends the ship's throttle. |
| Send timing of the owner's client | [[ClientObjDB_UpdateRemotePhysics]], [[CRemotePhysicsSimulation::CheckForSync]], [[PaceShipUpdate]] | [CB-202](../retail_bugs_fixed.md#cb-202): an update at least every 2 s, after a turn and on engine kill. |
| Server checks and forwarding | [[Server::IServerImpl::SPObjUpdate]], [[CStarSystem::SPObjUpdate]] | [[AntiCheat::AcceptObjUpdate]] rejects invalid reports and logs speed. |
| NPC updates per client | [[CObserver::Update]], [[CObserver::ShouldBeVisible]] | The view distances are `[Visibility]` keys in `decomp_extended.ini`. |
| Prediction on the receiver | [[CRemotePhysicsSimulation]], [[CDeadReckonedVector]] | none |
| Start position of the server's copy at launch | [[Server::IServerImpl::PlayerLaunch]], [[LaunchPathStart]] | [GA-211](../retail_bugs_fixed.md#ga-211): the copy starts where the client starts the launch path. |

The three fixes are always active and change no packet. CB-137 and CB-202 are also fixed by FLSharp in [Freelancer: HD Edition](../hd_edition.md). None of this code runs in single player.

## Player and NPC simulation ownership

| Ship | On its owner's client | On the server | On every other client |
|---|---|---|---|
| A player's ship | Flown: input, engine and physics. Sends `UPDATEOBJECT`. | A copy that follows the owner's updates. Docking and the view distances of the other players use this copy. | A copy that follows the updates the server forwards. |
| An NPC ship | - | Flown: AI, engine and physics. | A copy that follows the server's updates. |

[[PhySys::RCBegin]] attaches a [[CRemotePhysicsController]] to the physics body of every object that another machine simulates. The server attaches one to each player-owned object when it enters a system ([[CSrvGameObject::EnterSystem]]). The client attaches one to each ship, missile, mine, countermeasure and loot object that the server creates ([[IClientImpl::SendServerCreateShip]] for ships). In each physics step [[CRemotePhysicsController::do_simulation_controller]] advances the prediction and moves the body to the predicted position. [[PhySys::RCSet]] passes a received sample to the controller and [[PhySys::RCEnd]] removes it.

The server sends no position correction to the owner's client, so the owner's client alone sets the position of its ship. The server [logs unusually fast movement](../security.md#player-reports) and accepts it. [Multiplayer authority](#/guide/netcode-authority) documents which machine decides hits, collisions and damage.

The server runs AI, guns, fuses and timers only for objects within `[Server] object_update_radius` (default 10,000 m) of a player ship. The [NPC creation trail](#/trail/spawning-a-ship) shows how server and client create their copies.

```mermaid
sequenceDiagram
  participant A as Client A (owner)
  participant S as Server
  participant B as Client B
  A->>A: sync test and pacing every frame
  A->>S: UPDATEOBJECT (own ship)
  S->>S: checks, moves its copy
  S->>B: UPDATEOBJECT (forwarded)
  B->>B: dead reckoning of A's ship
  S->>S: observer update every tick
  S->>B: UPDATEOBJECT (NPC ship)
  %% anchor A -> ClientObjDB_UpdateRemotePhysics
  %% anchor S -> CStarSystem::SPObjUpdate
  %% anchor B -> IClientImpl::SendCommonUpdateObject
```

## UPDATEOBJECT packet layout

The client passes an [[SPObjUpdateInfo]] to `IServer::SPObjUpdate`. `remoteserver.dll` serialises it with [[CUpdateObjectPacket::Encode]] into 28 bytes.

| Field | Content | On the wire |
|---|---|---|
| Packet id | channel 1, number 1: the bytes `01 01` | 2 bytes |
| `State` | the ship's behaviour index | 1 byte |
| `ObjectID` | the ship's ID | 4 bytes |
| `Position` | world position in metres | 3 floats, 12 bytes |
| `Orientation` | rotation as a quaternion | 4 bytes: each component times 127, truncated to a signed byte |
| `ThrottleBits` | the throttle from 0 to 1, 0 under engine kill | 1 byte, times 127 like the orientation |
| `Timestamp` | seconds since the client created the ship, the sum of its frame times | a float, 4 bytes |

The original client never writes `ThrottleBits`, so the field holds stack contents, in practice 0, and other clients set the ship's throttle and engine effects to that value. The decomp sends the ship's throttle ([CB-137](../retail_bugs_fixed.md#cb-137)).

Throttle bytes of the decomp client's UPDATEOBJECT packets after a launch from Planet Manhattan ([mp_launch_handover.ini](../../tools/harnesses/fl_probe/scenarios/mp_launch_handover.ini), evaluated by [launch_handover.py](../../tools/harnesses/fl_probe/launch_handover.py)):

| Ship's throttle | Throttle byte |
|---|---:|
| 0, on the launch path | 0 |
| 1, set by the game at the end of the launch path | 127 |
| 0.5, lowered by holding S (`USER_DEC_THROTTLE`) for 0.5 s | 63 |
| 0.5 with engine kill on | 0 |
| 0.5 after engine kill is switched off | 63 |

The server sends the same layout ([[CommonUpdateObjectInfo]]) to clients. In a forwarded player update `Timestamp` is the owner's clock. In an NPC update it is the clock of the receiving player's [[CObserver]], which starts when the player enters the system. A receiver compares timestamps only between samples of the same object.

## Send timing of the owner's client

In multiplayer [[CSpaceApp::Update]] calls [[ClientObjDB_UpdateRemotePhysics]] every frame. For the player's ship it keeps a [[CRemotePhysicsSimulation]] that receives only the updates the client sends, so it predicts the position that the server and the other clients draw. A new prediction starts at the system origin, so the first frame after the ship is created sends an update.

:::excerpt ClientObjDB_UpdateRemotePhysics
from: bool const syncDue
to: GetPlayerConnectionID\(\)\);
caption: The sync test, PaceShipUpdate and the fields of the outgoing update
:::

### Sync test in CheckForSync

[[CRemotePhysicsSimulation::CheckForSync]] compares the prediction with the ship's actual position and orientation. It returns true when one of four tests passes, in this order.

| Test | Threshold | Notes |
|---|---|---|
| Time since the last sample | more than the backoff | The backoff starts at 5 s and doubles each time this test passes. It returns to 5 s when one of the other three tests passes. |
| Distance between the ship and the predicted position | more than 2 m × scale | |
| Distance between the ship's X axis and the predicted X axis (unit vectors) | more than 0.5 × scale | 0.5 is the distance between two unit vectors 29 degrees apart. |
| The same for the Y axis | more than 0.5 × scale | A turn about the X axis changes only the Y axis. |

The scale depends on the distance between the two positions the caller passes. The client passes its ship's position twice, so its scale is always 1. The server passes the observing player's position and the object's position ([Sync tolerance by distance](#/guide/netcode-ship-updates?section=sync-tolerance-by-distance)).

:::excerpt CRemotePhysicsSimulation::CheckForSync
from: if \(m_SimulationTime > m_SyncBackoff\)
to: blendScale = 10.0;
caption: The backoff test and the distance scale of the tolerances
:::

```mermaid
flowchart TD
  Frame["Frame: advance the prediction"] --> T{"no sample for longer than the backoff?"}
  T -- yes --> Dbl["double the backoff"] --> Send["return true"]
  T -- no --> P{"more than 2 m × scale off?"}
  P -- yes --> Reset["backoff back to 5 s"] --> Send
  P -- no --> X{"X or Y axis more than 0.5 × scale off?"}
  X -- yes --> Reset
  X -- no --> Skip["return false"]
  Send --> Feed["after a send: feed the sample to the prediction"]
  %% anchor Frame -> ClientObjDB_UpdateRemotePhysics
  %% anchor T -> CRemotePhysicsSimulation::CheckForSync
  %% anchor Feed -> CRemotePhysicsSimulation::RemoteUpdate
```

### CB-202: the update interval doubles during steady flight

The original client sends an update in every frame in which `CheckForSync` returns true.

- A ship that is stationary or flies straight at constant speed matches the prediction, so it sends updates 5 s, 10 s, 20 s, 40 s and so on apart.
- While the ship accelerates, brakes or turns, the client sends an update when the prediction error exceeds 2 m or about 29 degrees. The test runs every frame, so consecutive frames can both send an update.

The copies on the server and the other clients drift from the owner's ship during steady flight, for up to the length of the backoff.

### CB-202 fix: PaceShipUpdate

[[PaceShipUpdate]] decides whether a frame sends an update. An update is due when:

- `CheckForSync` returns true,
- engine kill was switched on or off,
- 2 s have passed since the last update, or
- the ship has turned by its turn threshold since the last update. This test starts 0.25 s after the last update.

A due update waits until 40 ms have passed since the last update, or 750 ms in a trade lane.

:::excerpt PaceShipUpdate
from: bool const turned
to: return block->SendPending \|\| due;
caption: The four update conditions and the minimum interval
:::

[[ShipTurnThreshold]] returns `15 × √(top turn rate) / √(radius)` degrees, at most 30. The top turn rate is the mean X and Y `steering_torque` divided by the mean X and Y `angular_drag` of the `shiparch.ini` entry, converted from radians to degrees per second. The radius is the ship's radius in metres. When one of the three values is not positive, the threshold is 30 degrees.

The receiver fits its prediction through the three newest samples ([dead reckoning](#/guide/netcode-ship-updates?section=dead-reckoning-in-cdeadreckonedvector)). Two samples one frame apart let small position errors distort the fit, so the minimum interval keeps the samples apart. The 2 s interval limits the drift between two updates.

### CB-202 test capture

The probe flies the same 50 s course south from Planet Manhattan once with the original timing and once with [[PaceShipUpdate]]: 15 s straight, 10 s turning, 15 s straight, then engine kill on and off 5 s apart.

| Timing | Updates | Longest gap |
|---|---|---|
| Original | 19 | 7.8 s |
| Decomp | 34 | 2 s in straight flight |

:::media media/netcode-ship-updates/update_timeline_pair.png
caption: Each dot is one update, labelled with the seconds since the previous update. Left, original timing: gaps up to 7.8 s. Right, decomp: 2 s gaps in straight flight and additional updates in the turn and at engine kill.
alt: Two overhead tracks with yellow dots. The dots cluster at the bend in both tracks. On the straight segments the right track has shorter, regular gaps.
recipe: tools/harnesses/fl_probe/scenarios/scene_netcode_updates.ini
:::

## Server processing of ship updates

[[ServerThreadProc]] runs a server tick every 1/30 s (`s_ServerFramePeriod`). Each tick handles the received packets before it advances the simulation.

[[Server::IServerImpl::SPObjUpdate]] drops a report in two cases:

- [[AntiCheat::AcceptObjUpdate]] rejects a report for an object that is not the sender's ship, with a non-finite position or timestamp, or with an orientation quaternion whose length is outside 0.9 to 1.1.
- [[PlayerData::CheckPositionBound]] destroys the ship when the reported position is farther than `[Server] max_distance_from_origin` (default 750,000 m) from the system origin.

`AcceptObjUpdate` also compares the average speed over 2 s and the distance between consecutive reports with cruise speed. It logs values above `[AntiCheat] speed_margin` or `teleport_margin` and accepts the report. It does not measure in a trade lane and for 10 s after a launch, a trade lane, a jump or a landing.

[[CStarSystem::SPObjUpdate]] passes the sample to the server's copy with [[PhySys::RCSet]] and forwards it to every other player in the system.

:::excerpt CStarSystem::SPObjUpdate
from: PhySys::RCSet
to: view.SendObjectUpdate
caption: The server's copy receives the sample, then every other player's observer.
:::

[[CObserver::SendObjectUpdate]] forwards position, timestamp and throttle unchanged when the player's client has the ship. It feeds the sample to the observer's prediction in either case.

## Server updates per client in CObserver::Update

The server keeps one [[CObserver]] per player in a system. For each object the observer tracks, a [[CRemotePhysicsSimulation]] predicts the position that the player's client draws. [[CStarSystem::Update]] calls [[CObserver::Update]] after the simulation steps of the tick.

```mermaid
flowchart TD
  P1["1: advance the prediction of every object the client has"] --> P2["2: create the objects that came into view (CREATESHIP, CREATELOOT ...)"]
  P2 --> P3{"3: for every object the client has"}
  P3 -- out of view --> Gone["DESTROYOBJECT (vanish)"]
  P3 -- owned by a player --> Skip["nothing: its updates come from the owner"]
  P3 -- NPC, sync test true --> Queue["queue it, longest without an update first"]
  Queue --> P4["4: UPDATEOBJECT for each queued object"]
  P4 --> Feed["feed the sample to the prediction"]
  %% anchor P1 -> CRemotePhysicsSimulation::Doit
  %% anchor P2 -> CObserver::SendObjectCreation
  %% anchor P3 -> CObserver::QueuePositionUpdate
  %% anchor Queue -> CRemotePhysicsSimulation::CheckForSync
  %% anchor P4 -> CClientImpl::SendCommonUpdateObject
  %% anchor Feed -> CRemotePhysicsSimulation::RemoteUpdate
```

:::excerpt CObserver::QueuePositionUpdate
from: if \(!ShouldBeVisible\(obj\)\)
to: pending.insert\(where, record\);
caption: QueuePositionUpdate sends DESTROYOBJECT for an object out of view, skips player-owned objects and sorts the queue by time since the last update, longest first.
:::

### View distances in ShouldBeVisible

[[CObserver::ShouldBeVisible]] compares the distance between the object and the player's ship with three radii. The keys are in [`decomp_extended.ini`](../ini/decomp_extended.md#visibility); the two player radii default to the original values. The radius for objects no player owns is 2,500 m in the original; the default is the value of [Freelancer: HD Edition](../hd_edition.md)'s servers.

| Object | Visible within | Key |
|---|---|---|
| An object no player owns: NPC ships, solars, loot | 6,500 m | `[Visibility] npc_view_distance` |
| Another player's ship and objects | 5,000 m | `[Visibility] player_view_distance` |
| A group mate's ship and objects | 10,000 m | `[Visibility] group_view_distance` |

When an object leaves its radius, the server sends `DESTROYOBJECT` with the kind "vanish", and it creates the object again when it returns. A client receives damage, comm, explosion, jump and group notifications only for objects in range. Larger radii put more objects in view, so a client's send queue reaches the [bandwidth limit](#/guide/netcode-ship-updates?section=bandwidth-limit-per-client) sooner.

:::media media/netcode-ship-updates/view_distances_overview.png
caption: Ships near Planet Manhattan, 6 km around the player's ship. Green: the five ships the client has, all within the 2,500 m NPC view distance (yellow). Grey: two NPC ships the server has and the client does not. Cyan: the 5,000 m player view distance.
alt: Overhead view with a yellow circle of 2,500 m and a cyan circle of 5,000 m around the player. Green markers lie inside the yellow circle, grey markers on or outside it.
recipe: tools/harnesses/fl_probe/scenarios/scene_netcode_views.ini
:::

### Sync tolerance by distance

For an NPC, [[CObserver::QueuePositionUpdate]] passes the position of the player's ship to `CheckForSync`, so the tolerances grow with the distance between the player and the NPC. The scale is 1 up to 500 m and the distance in metres times 0.002 beyond, at most 10.

| Distance from the player's ship | Scale | Position tolerance | Axis tolerance |
|---|---|---|---|
| up to 500 m | 1 | 2 m | 0.5 (29 degrees) |
| 1,000 m | 2 | 4 m | 1.0 (60 degrees) |
| 2,000 m | 4 | 8 m | 2.0: never exceeded |
| 2,500 m (NPC view distance) | 5 | 10 m | never exceeded |
| 5,000 m and beyond | 10 | 20 m | never exceeded |

Two unit vectors are at most 2.0 apart, so from 2,000 m on a turn alone does not trigger an NPC update; the position test and the backoff still do. An observer sends at most one update per object per tick, 30 per second.

### Bandwidth limit per client

Before each creation, destruction and update message, [[CObserver::Update]] reads the client's link saturation and ends its work for this tick at 0.9 or more. [[CDPClientProxy::UpdateQueueHistory]] computes the saturation at most once per second: the bytes waiting for the client in the proxy and in the DirectPlay queue, averaged over the last three samples, times 0.0005. An average of 1,800 bytes gives 0.9; one sample of 5,400 bytes and two of 0 give the same. Objects left unsent are first in the next tick's queue, because their time since the last update is the longest. The single-player transport returns 0.

## Dead reckoning in CDeadReckonedVector

The receiving client passes each sample to the object's controller with [[PhySys::RCSet]]. For a ship it also sets the throttle, which the engine effects use, and the behaviour index from `State`.

:::excerpt IClientImpl::SendCommonUpdateObject
caption: Client processing of UPDATEOBJECT
:::

[[CRemotePhysicsSimulation::RemoteUpdate]] feeds three [[CDeadReckonedVector]] instances: the position and the ship's local X and Y axes.

- **Fit.** [[CDeadReckonedVector::AddSample]] fits `P(t) = P0 + V*t + A*t*t/2` through the three newest samples, with `t = 0` at the newest. When two samples have the same position or timestamp, or the path turns by more than 90 degrees at the middle sample, it extrapolates along the line through the newest two.
- **Correction.** [[CDeadReckonedVector::Doit]] moves the drawn position from its current value onto the new path over one sample interval, at most 0.25 s for a linear extrapolation.
- **Rotation.** [[CRemotePhysicsSimulation::Doit]] normalises the two predicted axes, builds an orthonormal frame from them and converts it to a quaternion.
- **Timing.** The timestamps set the spacing of the samples. The prediction starts at `t = 0` when the sample arrives, so it does not include the transit time.

The server runs the same prediction in each observer ([previous section](#/guide/netcode-ship-updates?section=server-updates-per-client-in-cobserver-update)).

### Test capture: one position report per second

The probe setting `hold_updates = 1.0` exists only in fl_probe. It drops every outgoing `UPDATEOBJECT` sent less than 1 s after the last one that went out. The client does not detect the drop and feeds the dropped sample to its own prediction, so it does not send the update again. The second run uses the same steering inputs with normal timing.

| Run | Distance between client position and server's copy after 5 s of steering |
|---|---|
| Normal timing | 1.8 m |
| At most one report per second | 58.3 m |

:::media media/netcode-ship-updates/trailing_pair.png
caption: The player's ship after 5 s of the same steering inputs. Cyan circle: position on the client. Orange square: position of the server's copy. Left, normal timing: 1.8 m apart. Right, at most one report per second: 58.3 m apart.
alt: Two views of the player's ship from behind with a cyan circle and an orange square. On the right the two markers are 58.3 m apart.
recipe: tools/harnesses/fl_probe/scenarios/scene_netcode_trailing.ini
:::

:::media media/netcode-ship-updates/trailing_marker.mp4
caption: The run with at most one report per second. The label shows the time since the last report that went out. The orange square is the position of the server's copy; it moves to the ship at each report.
recipe: tools/harnesses/fl_probe/scenarios/scene_netcode_trailing.ini
:::

## Latency and lost packets

- **Ordered delivery.** [[CDPClient::Send]] and [[CDPServer::SendTo]] send with guaranteed, ordered delivery. When DirectPlay sends a lost datagram again, the later messages wait and can arrive together.
- **Transit delay.** A player's update reaches another client after the transit to the server, up to 33 ms until the next server tick, and the transit to that client. At 100 m/s a total delay of 150 ms puts the drawn ship 15 m behind the owner's position.
- **Prediction during gaps.** Without a new sample the receiver continues the last fitted velocity and acceleration, and the acceleration term grows with the square of the time. The next sample starts a correction.
- **Bandwidth limit.** When a client's link saturation reaches 0.9, the server defers the remaining updates and creations to the next tick.

The probe step `receive_delay` exists only in fl_probe. It delays every message the client receives by 250 ms, so the client draws an NPC from samples that are 250 ms old while the server's NPC has moved on.

:::media media/netcode-ship-updates/latency_pair.png
caption: One NPC with its position on the client (cyan circle) and on the server (orange square). Left, local connection: 2.5 m apart. Right, every received message delayed by 250 ms: 20.6 m apart.
alt: Two views of one NPC with client and server position markers and a world-space distance readout.
recipe: tools/harnesses/fl_probe/scenarios/scene_netcode_views.ini
:::

## Launch, trade lanes, docking, jumps and death

| Event | The owner's client | The server | The other clients |
|---|---|---|---|
| Launch | [[SpawnPlayerShip]] creates the ship with a new prediction and a clock at 0; the first frame sends an update. | The ship enters the system as a copy ([[CSrvGameObject::EnterSystem]]) at the start position that GA-211 sets. | Receive `CREATESHIP` when the ship is within view. |
| Trade lane | The lane action moves the ship ([trade lane trail](#/trail/riding-a-trade-lane)); updates continue at most every 750 ms. | Marks the ship as in a lane, notifies Content and the NPC ships, and sends `GOTRADELANE` to the players that have the ship ([[CStarSystem::NotifyGoTradelane]]); the anti-cheat speed measurement pauses. | Mark the ship as in a lane and play the ring effects ([[TradeLaneIClientGoTradelane]]); the ship moves by its updates. |
| Docking | The dock behaviour flies the ship into the docking sphere ([docking trail](#/trail/docking-at-a-base)). | Lands the ship when its copy is inside the docking sphere ([[CSrvEqObj::ProcessDockQueue]]); sends `LAND` to the owner and to the players that have the ship ([[CObserver::OnObjectLanded]]). | Remove the ship. |
| Jump | The ship leaves the system. | [[CSrvGameObject::LeaveSystem]] removes the copy's controller; sends `SYSTEM_SWITCH_OUT` to the owner and to the players that have the ship ([[CObserver::OnObjectLeftSystem]]); in the new system the ship enters as a copy again. | Remove the ship. |
| Death | Receives `DESTROYOBJECT` and switches to the death camera. | Sends `DESTROYOBJECT` with the kind of destruction to the owner and to the players that have the ship ([[CObserver::OnObjectDestroyed]]). | Take the object over from the server and play its destruction ([[IClientImpl::SendServerDestroyObject]]). |
| Out of view | - | Sends `DESTROYOBJECT` with the kind "vanish", and a new creation packet when the ship is in view again. | Remove the ship and create it again later. |

### Launch path at docking rings and stations

[[Server::IServerImpl::PlayerLaunch]] sends the launch point in `LAUNCH`, and the client moves the ship out with [[CLaunchAction]]. From a docking ring the ship starts 240 m behind the launch point and follows a 3 s path. From a station berth or a capital ship it starts at the launch point ([Launching from a base](#/guide/launching-from-a-base?section=launch-start-on-the-client)).

### GA-211: the server's copy starts at the launch point

The original server creates its copy at the launch point, and [[CSrvGameObject::EnterSystem]] starts its remote correction there with timestamp 0. At a docking ring the client starts the ship 240 m behind that point, and its first update (0.033 s in the capture below) is still 233 m behind. [[CDeadReckonedVector::AddSample]] fits a velocity of about -7,000 m/s through these two samples.

The server's copy moves about 190 m backwards within 0.1 s. The other clients receive the launch point in `CREATESHIP` and then the same update, so they draw the same backward movement. A launch from a station berth or a capital ship starts at the launch point and is not affected.

### GA-211 fix

In multiplayer `PlayerLaunch` creates the copy at [[LaunchPathStart]], the start of the client's launch path: 240 m behind the launch point on the ship's z axis at a docking ring, 150 m ahead of it at a ring with `docking_camera = 0`, the launch point at any other object. `LAUNCH` still carries the launch point. Only the start position of the server's copy and the coordinates in the observers' `CREATESHIP` change; packet order and layout are unchanged.

:::excerpt Server::IServerImpl::PlayerLaunch
from: LAUNCH above carries the launch point
to: ClientLaunchStart\(sys
caption: LAUNCH keeps the launch point; the server's copy starts at the start of the client's launch path.
:::

### GA-211 test capture

The probe records the first 3 s after a launch at Planet Manhattan and at Newark Station. The start of the server's copy is the position the observers receive in `CREATESHIP`.

| Launch | Start of the server's copy | First update relative to the start | Backward movement | Largest error of the copy | Velocity fitted by an observer |
|---|---|---|---|---|---|
| Planet Manhattan's ring | Original (launch point) | 233.4 m behind (at 0.033 s) | 187–194 m in 0.1 s | 212–229 m | -7,008 m/s |
| Planet Manhattan's ring | Decomp (start of the launch path) | 6.6 m ahead | none | 11–22 m | 199 m/s |
| Newark Station's berth | Both | at the start | none | 6–8 m | 0 m/s |

Positions in the first 0.5 s after the server receives the first report at Planet Manhattan, in metres along the ship's forward axis from the first report's position. Each value is the last sample at or before that moment: every client frame for the client's ship, every server tick for the copy. Both runs use one build, with the fix switched off and on ([mp_launch_handover.ini](../../tools/harnesses/fl_probe/scenarios/mp_launch_handover.ini), evaluated by [launch_handover.py](../../tools/harnesses/fl_probe/launch_handover.py)).

| ms after the first report | Client's ship | Server's copy, original | Server's copy, decomp |
|---:|---:|---:|---:|
| 0 | 0.0 | 233.4 | -6.6 |
| 25 | 20.5 | 203.5 | 24.4 |
| 50 | 27.0 | 171.6 | 32.3 |
| 75 | 30.1 | 127.4 | 45.0 |
| 100 | 36.5 | 42.9 | 48.7 |
| 125 | 39.6 | 46.3 | 56.2 |
| 150 | 45.9 | 53.2 | 61.0 |
| 175 | 49.0 | 55.2 | 61.0 |
| 200 | 55.2 | 61.1 | 64.4 |
| 300 | 73.4 | 71.6 | 74.3 |
| 400 | 91.1 | 92.0 | 93.0 |
| 500 | 108.4 | 114.2 | 108.4 |

The original copy starts at the launch point, 233.4 m ahead of the first report, and moves 190.5 m backwards within 100 ms. The decomp copy starts 6.6 m behind the first report and moves forward from the first tick.

## Single player

In single player, `rpclocal.dll` connects client and server in one process, and both use the same physics simulation.

- [[ClientObjDB_UpdateRemotePhysics]], [[CObserver::Update]] and [[Server::IServerImpl::SPObjUpdate]] return at once.
- During `CREATESHIP`, [[CClientShipGameobj::Find]] looks up the server's [[CObject]] by ID, and the client wraps this shared object without exchanging positions.
- [[CObserver::AddTrackedObject]] marks each object as created at once, and [[CObserver::ShouldBeVisible]] returns true for every object.
