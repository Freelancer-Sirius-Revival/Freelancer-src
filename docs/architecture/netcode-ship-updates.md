---
title: Ship position synchronization
summary: See when clients send ship positions, which players receive them and how the game predicts motion between packets.
cover: media/netcode-ship-updates/cover.svg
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
depends_on: []
pipeline_test: false
---

In multiplayer the player's client simulates its own ship and the server simulates NPCs. Everyone else predicts motion between 28-byte `UPDATEOBJECT` packets using dead reckoning. Two probe experiments make the resulting drift visible. One limits outgoing reports to **one per second**. The other delays incoming NPC updates by **250 ms**. Neither restriction applies in normal play.

## Player and NPC simulation ownership

| Ship | On its owner's client | On the server | On every other client |
|---|---|---|---|
| A player's ship | Flown: input, engine and physics. Sends `UPDATEOBJECT`. | A copy that follows the owner's updates. Docking and the other players' view distances use this copy. | A copy that follows the updates the server passes on. |
| An NPC ship | - | Flown: AI, engine and physics. | A copy that follows the server's updates. |

[[PhySys::RCBegin]] attaches a [[CRemotePhysicsController]] to each remote object's physics body. The server attaches one when a player enters a system ([[CSrvGameObject::EnterSystem]]). The client attaches one to each remote ship, missile, mine, countermeasure and loot crate created by the server ([[IClientImpl::SendServerCreateShip]] for ships). Each physics step, [[CRemotePhysicsController::do_simulation_controller]] predicts the body's position and moves it there. [[PhySys::RCSet]] supplies new samples and [[PhySys::RCEnd]] removes the controller.

The owner's client controls the ship's position throughout flight. The server [logs unusually fast movement](../security.md#player-reports) without sending position corrections to the owner. See [multiplayer authority](#/guide/netcode-authority) for the division of responsibility for hits, collisions and damage.

The server updates AI, guns, fuses and timers within `[Server] object_update_radius` (10,000 m by default) of a player ship. The [NPC creation trail](#/trail/spawning-a-ship) shows how the server and client create their copies.

```mermaid
sequenceDiagram
  participant A as Client A (owner)
  participant S as Server
  participant B as Client B
  A->>A: sync test every frame
  A->>S: UPDATEOBJECT (own ship)
  S->>S: checks, moves its copy
  S->>B: UPDATEOBJECT (passed on)
  B->>B: dead reckoning of A's ship
  S->>S: observer update every tick
  S->>B: UPDATEOBJECT (NPC ship)
  %% anchor A -> ClientObjDB_UpdateRemotePhysics
  %% anchor S -> CStarSystem::SPObjUpdate
  %% anchor B -> IClientImpl::SendCommonUpdateObject
```

## Client update packet

The client passes an [[SPObjUpdateInfo]] to `IServer::SPObjUpdate`. RemoteServer.dll calls [[CUpdateObjectPacket::Encode]] to serialize the fields.

| Field | Content | On the wire |
|---|---|---|
| Packet id | channel 1, number 1: the bytes `01 01` | 2 bytes |
| `State` | the ship's behavior index | 1 byte |
| `ObjectID` | the ship's id | 4 bytes |
| `Position` | world position in metres | 3 floats, 12 bytes |
| `Orientation` | rotation as a quaternion | 4 bytes: each component times 127, truncated to a signed byte |
| `ThrottleBits` | the throttle from 0 to 1, 0 while engine kill is on | 1 byte, times 127 like the orientation |
| `Timestamp` | seconds since the client created the ship, the sum of its frame times | a float, 4 bytes |

Each orientation component has a resolution of 1/127. Server updates use the same packet layout ([[CommonUpdateObjectInfo]]), but their timestamps start when the receiving player enters the system. Client timestamps start when the client creates its ship. Receivers compare timestamps only for the same object.

### Update timing

In multiplayer, [[CSpaceApp::Update]] calls [[ClientObjDB_UpdateRemotePhysics]] each frame. The client feeds its own outgoing updates into a [[CRemotePhysicsSimulation]] to predict what other machines see. [[CRemotePhysicsSimulation::CheckForSync]] compares that prediction with the ship's actual position and orientation.

:::excerpt ClientObjDB_UpdateRemotePhysics
from: bool const syncDue
to: GetPlayerConnectionID\(\)\);
caption: Ship synchronization checks and outgoing movement fields
:::

`CheckForSync` returns true as soon as one of these tests passes.

| Test | Threshold | Notes |
|---|---|---|
| Time since the last sample | more than the backoff | The backoff starts at 5 s and doubles each time this test fires; it returns to 5 s whenever one of the three other tests fires. |
| Distance between the ship and the predicted position | more than 2 m × scale | |
| Distance between the ship's X axis and the predicted X axis (unit vectors) | more than 0.5 × scale | 0.5 is the gap between two unit vectors 29 degrees apart. |
| The same for the Y axis | more than 0.5 × scale | A turn about the X axis shows only here. |

The scale depends on the distance between the observer and the object. The client supplies its own position twice, so its scale is always 1. The server uses the observing player's position and the object's position.

:::excerpt CRemotePhysicsSimulation::CheckForSync
from: if \(m_SimulationTime > m_SyncBackoff\)
to: blendScale = 10.0;
caption: Update tolerances and exponential backoff
:::

```mermaid
flowchart TD
  Frame["Frame: advance the prediction"] --> T{"no sample for longer than the backoff?"}
  T -- yes --> Dbl["double the backoff"] --> Send["send UPDATEOBJECT"]
  T -- no --> P{"more than 2 m off?"}
  P -- yes --> Reset["backoff back to 5 s"] --> Send
  P -- no --> X{"X or Y axis more than 0.5 off?"}
  X -- yes --> Reset
  X -- no --> Skip["nothing sent this frame"]
  Send --> Feed["feed the sample to the prediction"]
  %% anchor Frame -> ClientObjDB_UpdateRemotePhysics
  %% anchor T -> CRemotePhysicsSimulation::CheckForSync
  %% anchor Feed -> CRemotePhysicsSimulation::RemoteUpdate
```

**Original update timing**

- A ship that sits still or flies straight at a constant speed matches the prediction. It sends an update 5 s after the last one, then after 10 s, 20 s, 40 s and so on.
- During acceleration, braking or turning, the original client sends an update once the prediction error exceeds 2 m or about 29 degrees. It checks every frame, so consecutive frames can both send updates.
- A new ship's prediction starts at the system origin. The first update normally goes out on the first frame.

:::media media/netcode-ship-updates/update_timeline_pair.png
caption: Each dot marks a report during the same 50-second flight south from Manhattan. The ship flies straight for 15 s, turns for 10 s, flies straight for 15 s, then toggles engine kill twice, 5 s apart. The unpaced client sends 19 reports with gaps up to 7.8 s (left). The decomp sends 34, with 2 s gaps in straight flight (right).
alt: Dots cluster at the bend in both tracks. On straight segments the right track has shorter, more regular gaps.
recipe: tools/harnesses/fl_probe/scenarios/scene_netcode_updates.ini
:::

### Paced updates

The original client's increasing delays let remote copies drift during steady flight. The decomp adds [[PaceShipUpdate]] as an always-on fix ([CB-202](../retail_bugs_fixed.md)). The client schedules a report when the sync test passes, engine kill changes, two seconds have elapsed, or the ship turns past its threshold. It starts checking for a turn 0.25 s after the last report. A scheduled report waits until at least 40 ms have elapsed since the previous send, or 750 ms in a trade lane.

:::excerpt PaceShipUpdate
from: bool const turned
to: return block->SendPending \|\| due;
caption: Four update triggers and the minimum send interval
:::

[[ShipTurnThreshold]] computes the turn threshold in degrees as `15 × √(top turn rate) / √(radius)`, capped at 30°. The radius is in metres. To calculate top turn rate, divide the mean X and Y `steering_torque` by the mean X and Y `angular_drag` in `shiparch.ini`, then convert radians per second to degrees per second. Nonpositive inputs use the 30° fallback.

The receiver fits a trajectory through three samples. If two arrive only one frame apart, tiny position differences can distort that prediction. The minimum interval separates the samples, and the two-second heartbeat limits drift. Both changes preserve the original packet format.

## Server processing of ship updates

[[ServerThreadProc]] targets 30 ticks per second (`s_ServerFramePeriod` is 1/30 s). At the start of each tick the server processes incoming packets before advancing the simulation.

[[Server::IServerImpl::SPObjUpdate]] drops an update when:

- the object is not the sender's own ship, or the position, timestamp or orientation is not valid: not finite, or a quaternion whose length is not between 0.9 and 1.1 ([[AntiCheat::AcceptObjUpdate]], logged);
- the position lies more than `[Server] max_distance_from_origin` (750000 m) from the system's origin; the server then destroys the ship ([[PlayerData::CheckPositionBound]]).

`AcceptObjUpdate` compares average speed over two seconds and displacement between consecutive updates with cruise speed. It logs values beyond `[AntiCheat] speed_margin` or `teleport_margin` and still accepts the update. These measurements pause during trade lane travel and briefly after launch, lane travel, a jump or landing.

[[CStarSystem::SPObjUpdate]] then moves the server's copy of the ship and passes the update on:

:::excerpt CStarSystem::SPObjUpdate
from: PhySys::RCSet
to: view.SendObjectUpdate
caption: Server position update and observer notification
:::

[[CObserver::SendObjectUpdate]] forwards the owner's position, timestamp and throttle unchanged to clients that can see the ship. It updates the observer's prediction even if the ship is out of view.

## Per-client replication

The server maintains one [[CObserver]] per player in a system. Each observer uses a [[CRemotePhysicsSimulation]] for each object to predict where that client's copy will be. [[CObserver::Update]] runs after the system simulation.

```mermaid
flowchart TD
  P1["1: advance the prediction of every object the client has"] --> P2["2: create the objects that came into view (CREATESHIP, CREATELOOT ...)"]
  P2 --> P3{"3: for every object the client has"}
  P3 -- out of view --> Gone["DESTROYOBJECT (vanish)"]
  P3 -- owned by a player --> Skip["nothing: its updates come from the owner"]
  P3 -- NPC, sync test says yes --> Queue["queue it, longest without an update first"]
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
caption: When several NPCs need position corrections, the server updates the one with the oldest prediction first.
:::

### View distances

[[CObserver::ShouldBeVisible]] measures from the player's ship to the object:

| Object | Seen within | Key |
|---|---|---|
| An object no player owns: NPC ships, solars, loot | 2500 m | `[Visibility] npc_view_distance` |
| Another player's ship and objects | 5000 m | `[Visibility] player_view_distance` |
| A group mate's ship and objects | 10000 m | `[Visibility] group_view_distance` |

When an object moves out of range, the server sends `DESTROYOBJECT` with the reason "vanish". It sends a new creation packet if the object returns. Clients receive damage, comms, explosion, jump and group notifications only for objects in range.

:::media media/netcode-ship-updates/view_distances_overview.png
caption: NPC replication starts within 2,500 m of the player. Other players have a 5,000 m range.
alt: Overhead view of client and server ship positions near Planet Manhattan.
recipe: tools/harnesses/fl_probe/scenarios/scene_netcode_views.ini
:::

### Distance-based synchronization tolerances

The server allows larger prediction errors for distant objects. The tolerance multiplier is 1 within 500 m. Beyond that it equals the distance in metres times 0.002, up to 10.

| Distance from the player's ship | Scale | Position tolerance | Axis tolerance |
|---|---|---|---|
| up to 500 m | 1 | 2 m | 0.5 (29 degrees) |
| 1000 m | 2 | 4 m | 1.0 (60 degrees) |
| 2000 m | 4 | 8 m | 2.0: never fires |
| 2500 m (edge of NPC view) | 5 | 10 m | never fires |
| 5000 m and beyond | 10 | 20 m | never fires |

The maximum distance between two unit vectors is 2.0. At 2,000 m or farther, turning alone cannot trigger an NPC update. Position error and the timer still can. Each observer sends at most one update per NPC per tick (30 per second).

### Bandwidth throttling

Before sending a create, destroy or update message, the observer checks the client's DirectPlay send queue through RemoteClient.dll. [[CDPClientProxy::UpdateQueueHistory]] samples queued bytes at most once per second and multiplies the last three samples' average by 0.0005. At 0.9 (1,800 bytes on average), the observer stops sending for this tick. Objects waiting longest for an update have priority next tick. The single-player transport always returns 0.

## Client dead reckoning

The receiving client passes each sample to the object's controller. For ships, it also updates the behavior byte and throttle, which controls engine effects.

:::excerpt IClientImpl::SendCommonUpdateObject
caption: Client processing of UPDATEOBJECT
:::

[[CRemotePhysicsSimulation::RemoteUpdate]] tracks position and the ship's local X and Y axes in three [[CDeadReckonedVector]] instances.

- **Motion prediction.** [[CDeadReckonedVector::AddSample]] fits `P(t) = P0 + V*t + A*t*t/2` to the three newest samples. If two coincide or the path turns more than 90 degrees at the middle sample, it extrapolates along the line through the newest two.
- **Correction after an update.** [[CDeadReckonedVector::Doit]] moves the rendered ship smoothly from its current position onto the revised path. The transition lasts one sample interval, capped at 0.25 s for linear extrapolation.
- **Rotation reconstruction.** [[CRemotePhysicsSimulation::Doit]] normalises the predicted axes, rebuilds an orthonormal frame and converts it to a quaternion.
- **Sample timing.** Timestamps determine the spacing between samples. Prediction starts at `t = 0` on receipt, so it excludes network transit time.

The server runs the same prediction per observer to estimate how far each client's NPC positions have drifted.

### Demonstration with a one-second limit on outgoing reports

**Only the test run limits the player to one position report per second.** During normal flight, [[PaceShipUpdate]] responds to changes in motion and sends a heartbeat after two seconds without a report. A turn can trigger several reports in a second.

The probe repeats the same steering inputs with `hold_updates = 1.0`. It drops outgoing `UPDATEOBJECT` messages sent less than one second after the last accepted report. It does not force a send every second or change the server tick rate.

:::media media/netcode-ship-updates/trailing_pair.png
caption: Five seconds into the same steering sequence, the gap measured 1.8 m with normal timing (left) and 58.3 m with the one-second test limit (right).
alt: Both runs show the same steering sequence. A cyan circle marks the client and an orange square marks the server prediction.
recipe: tools/harnesses/fl_probe/scenarios/scene_netcode_trailing.ini
:::

:::media media/netcode-ship-updates/trailing_marker.mp4
caption: Test run only, capped at one outgoing report per second. Watch the timer reset on each report and the orange server prediction adjust to the turn.
recipe: tools/harnesses/fl_probe/scenarios/scene_netcode_trailing.ini
:::


## Latency and lost packets

- **Ordered delivery.** [[CDPClient::Send]] and [[CDPServer::SendTo]] request guaranteed, ordered delivery. If DirectPlay retransmits a lost datagram, later messages wait and may arrive together.
- **Transit delay.** A remote player's update travels to the server, waits up to 33 ms for a server tick and travels to the receiving client. At 100 m/s, 150 ms of delay puts a ship about 15 m behind its current position.
- **Prediction during gaps.** Without a new report the receiver continues the last estimated turn or acceleration. The acceleration term grows with time squared. The next report starts a gradual correction.
- **Bandwidth limits.** When a connection reaches the bandwidth threshold, the server defers remaining updates and newly visible object records.

This second experiment delays **incoming NPC updates** by 250 ms. It uses normal outgoing player reports. The server continues simulating the NPC while the client waits for the delayed samples.

:::media media/netcode-ship-updates/latency_pair.png
caption: Incoming delay affects where the client draws an NPC. Both panels follow the same ship before and after the probe adds 250 ms to inbound messages.
alt: Two views of one NPC with client and server position markers and a world-space distance readout.
recipe: tools/harnesses/fl_probe/scenarios/scene_netcode_views.ini
:::

## Launch, trade lanes, docking, jumps and death

| Event | The owner's client | The server | The other clients |
|---|---|---|---|
| Launch | [[SpawnPlayerShip]] creates the ship with a new prediction and a clock at 0; the first update goes out on the first frame. | The ship enters the system as a copy ([[CSrvGameObject::EnterSystem]]), where the client starts the launch (next section). | Get `CREATESHIP` once the ship is within view. |
| Trade lane | The lane action moves the ship ([trade lane trail](#/trail/riding-a-trade-lane)); updates go on as before, paced at most every 750 ms. | Marks the ship as in a lane, tells Content and the NPC ships, and sends `GOTRADELANE` to the players that see it ([[CStarSystem::NotifyGoTradelane]]); the anti-cheat speed measure pauses. | Mark the ship as in a lane and play the ring effects ([[TradeLaneIClientGoTradelane]]); the ship still moves by its updates. |
| Docking | The dock behavior flies the ship into the docking sphere ([docking trail](#/trail/docking-at-a-base)). | Lands the ship when its copy is inside the docking sphere ([[CSrvEqObj::ProcessDockQueue]]); `LAND` goes to the owner and to the players that had the ship ([[CObserver::OnObjectLanded]]). | Remove the ship. |
| Jump | The ship leaves the system. | [[CSrvGameObject::LeaveSystem]] removes the copy's controller; `SYSTEM_SWITCH_OUT` goes to the owner and to the players that had the ship ([[CObserver::OnObjectLeftSystem]]); in the new system the ship enters as a copy again. | Remove the ship. |
| Death | Gets `DESTROYOBJECT` and switches to the death camera. | `DESTROYOBJECT` with the kind of destruction goes to the owner and to the players that had the ship ([[CObserver::OnObjectDestroyed]]). | Take the object over from the server and play its destruction ([[IClientImpl::SendServerDestroyObject]]). |
| Out of view | - | `DESTROYOBJECT` with the kind "vanish"; a new create packet when it comes back. | Remove the ship, create it again later. |

### Control transfer at launch

At launch, [[Server::IServerImpl::PlayerLaunch]] uses [[CEqObj::LaunchPos]] to find the docking sphere hardpoint on the base's first dockable object. It subtracts the ship's `HpMount` offset and sends the resulting launch point in `LAUNCH`. The client runs [[CLaunchAction::Start]]. The ship's actual starting position depends on the launch facility.

| Launch object | What the client does | Where the ship starts |
|---|---|---|
| Docking ring (the planets' rings) | Moves the ship along a straight path for 3 s ([[CLaunchAction::do_simulation_controller]]), at 200 m/s slowing to 80 m/s, to 150 m ahead of the launch point. | 240 m behind the launch point, on the ship's z axis. A ring whose archetype has `docking_camera = 0` (none in the stock game) puts the ship at the path's end at once. |
| Station berth, capital ship (Battleship Missouri is a station) | Gives the ship a launch directive; it waits a moment and flies itself out ([[CLaunchBehavior::Update]]). | At the launch point. |

The original server initializes its copy at the launch point with timestamp 0 ([[CSrvGameObject::EnterSystem]]). At a docking ring, the client actually starts 240 m behind that point. In the first update (0.033 s in this capture), the ship is still 233 m behind. [[CDeadReckonedVector::AddSample]] interprets that difference as a velocity of about −7,000 m/s. The server's copy jumps backwards about 190 m in 0.1 s. Other clients see the same jump because they receive the initial position in `CREATESHIP` followed by the same update.

The decomp calls [[LaunchPathStart]] to initialize the server's copy at the same position as the client. The first report now shows forward movement ([GA-211](../retail_bugs_fixed.md)).

:::excerpt Server::IServerImpl::PlayerLaunch
from: LAUNCH above carries the launch point
to: ClientLaunchStart\(sys
caption: The server keeps the LAUNCH coordinates and calculates the start of the client's actual path separately.
:::

Only the server's starting position and the observer's `CREATESHIP` coordinates change. The launching client receives the usual `LAUNCH` packet, and packet order and layout stay the same. The server skips movement measurements for ten seconds after launch.

The probe measured the first three seconds after launch at Planet Manhattan and Newark Station. The initial server position is the one observers receive in `CREATESHIP`.

| Launch | Server copy start | First update from seed | Backwards jump | Max copy error | Observer initial velocity fit |
|---|---|---|---|---|---|
| Planet Manhattan's ring | Original (launch point) | 233.4 m behind (at 0.033 s) | 187–194 m in 0.1 s | 212–229 m | -7,008 m/s |
| Planet Manhattan's ring | Decomp (launch path start) | 6.6 m ahead | None | 11–22 m | 199 m/s |
| Newark Station's berth | Both | At seed | None | 6–8 m | 0 m/s |

## Single player

In single player, `rpclocal.dll` connects the client and server in one process. Both use the same physics simulation.

- [[ClientObjDB_UpdateRemotePhysics]], [[CObserver::Update]] and [[Server::IServerImpl::SPObjUpdate]] return at once.
- During `CREATESHIP`, [[CClientShipGameobj::Find]] looks up the server's [[CObject]] by ID. The client wraps this shared instance without exchanging positions.
- [[CObserver::AddTrackedObject]] marks each object as created immediately. All objects count as visible.

## Visibility and update settings

| Key or file | Read by | Default | Effect |
|---|---|---|---|
| `[Visibility] npc_view_distance` | server | 2500 m | Distance within which a client gets NPC ships, solars and loot. |
| `[Visibility] player_view_distance` | server | 5000 m | Distance within which a client gets another player's ship. |
| `[Visibility] group_view_distance` | server | 10000 m | The same for group mates. |
| `[Server] object_update_radius` | server | 10000 m | Distance from a player's ship within which the server runs objects. |
| `[Server] max_distance_from_origin` | server | 750000 m | A player's update beyond it destroys the ship. |
| `[AntiCheat] speed_margin`, `teleport_margin` | server | 100 % | Margins above cruise speed before the server logs a player's speed or step. |

Increasing view distance sends more creation and update messages, so clients can reach the bandwidth limit sooner. The sync tolerances (2 m, 0.5 and 5 s), distance scaling (500 m, 0.002 and 10), server tick rate (30 Hz) and queue limit (0.9) are fixed in code. The [settings reference](../ini/decomp_extended.md) lists configurable values.

## Differences from the original

- **Throttle replication.** The original client leaves the throttle field uninitialized, so other players typically see zero throttle. The decomp sends the actual throttle, or zero during engine kill ([CB-137](../retail_bugs_fixed.md), [deviations](../deviations.md)).
- **Paced updates.** The original sync test allows long gaps in steady flight and consecutive sends during turns. The decomp adds a two-second heartbeat, a minimum interval and extra checks for turns and engine kill (CB-202). Both pacing and throttle replication are always active and follow the FLSharp fixes included in [Freelancer HD Edition](../hd_edition.md).
- **Movement validation.** The original server accepts every movement report. The decomp rejects invalid values and reports for other objects, then [logs unusual speeds and position changes](../security.md).
- **View distances.** The decomp makes the original three distances configurable. Event delivery still depends on visibility.
- **Launch position.** Starting at the correct end of the docking ring path eliminates the backwards jump other players saw at launch (GA-211, always on).

The packet layout remains compatible in both directions. Decomp clients can join original servers.

## Ship synchronization source files

- [[src/Freelancer/Client/Space/Objects/ClientObjDB.cpp]]: the client's sync test, the paced updates and the update it sends.
- [[src/Game/Common/Physics/RemotePhysics.cpp]] and [[src/Game/Common/Physics/DeadReckonedVector.cpp]]: the prediction, the sync test and the controller that moves a copy (Common.dll, used by the client and the server).
- [[src/Game/Server/Space/IServerS.cpp]], [[src/Game/Server/Space/StarSystem.cpp]] and [[src/Game/Server/AntiCheat.cpp]]: server update handling, validation, forwarding and launch positions.
- [[src/Game/Common/Objects/LaunchAction.cpp]]: the launch path a client flies from a docking ring, and where it starts.
- [[src/Game/Server/Space/Observer.cpp]]: per-client updates, visibility and bandwidth limits.
- [[src/Network/RemoteCommon/CommonPacketCodecs.cpp]]: the packet's bytes.
- [[src/Freelancer/Client/Space/IClientS.cpp]]: the client's handlers of create, update and destroy.

## Related

- Guides: [Multiplayer client and server authority](#/guide/netcode-authority).
- Systems: [Network and the server](#/atlas/network-and-server), [Physics and collision](#/atlas/physics-and-collision).
- Trees: [Server object classes](#/tree/server-objects).
- Trails: [Spawning a ship](#/trail/spawning-a-ship), [Firing a gun](#/trail/firing-a-gun), [Docking at a base](#/trail/docking-at-a-base), [Riding a trade lane](#/trail/riding-a-trade-lane).
- Security: [network_hardening.md](../network_hardening.md) for the checks on every packet.
