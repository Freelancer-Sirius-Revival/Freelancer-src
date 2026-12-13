---
title: Ship position synchronization
summary: UPDATEOBJECT packets carry ship movement. Clients estimate remote positions between updates.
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

## Synchronization overview

- Clients simulate their own ships. The server simulates NPCs and sends nearby object updates to each client.
- Both directions use the 28-byte `UPDATEOBJECT` packet. It carries an object ID, position, orientation, throttle, behaviour index and timestamp.
- The sender predicts what the receiver will display. A position error above 2 m or a rotation error above roughly 29 degrees normally triggers an update. Beyond 5 km the server allows up to 20 m of position error.
- Between reports the receiver extrapolates from up to three samples. A new report corrects the prediction gradually.
- Single player shares objects between client and server and skips network replication.

:::media media/netcode-ship-updates/server_and_client_view.png
caption: NPC position with 250 ms of added incoming delay. Both markers refer to one ship at the same instant.
alt: A cyan circle marks the position drawn on the client and an orange square marks the position on the server.
recipe: tools/harnesses/fl_probe/scenarios/scene_netcode_views.ini
:::

## Player and NPC simulation ownership

| Ship | On its owner's client | On the server | On every other client |
|---|---|---|---|
| A player's ship | Flown: input, engine and physics. Sends `UPDATEOBJECT`. | A copy that follows the owner's updates. Docking and the other players' view distances use this copy. | A copy that follows the updates the server passes on. |
| An NPC ship | - | Flown: AI, engine and physics. | A copy that follows the server's updates. |

A copy is an object whose own physics is replaced by a [[CRemotePhysicsController]]. [[PhySys::RCBegin]] attaches it to the object's physics body: the server does so for a player's ship when the ship enters a system ([[CSrvGameObject::EnterSystem]]), a client for every ship, missile, mine, countermeasure and loot crate the server creates on it ([[IClientImpl::SendServerCreateShip]]). Every physics step the controller runs the dead reckoning forward and puts the body on the result ([[CRemotePhysicsController::do_simulation_controller]]); [[PhySys::RCSet]] feeds it a new sample, [[PhySys::RCEnd]] removes it.

The server never sends a player the position of that player's own ship. The owner's client keeps its ship where its own physics puts it; the server measures the reported speed and the steps between reports and logs what is too fast, as [security.md](../security.md#checks-on-what-a-logged-in-player-reports) describes. Which side decides hits, collisions, damage and the rest is the subject of the guide [who decides what, client or server](#/guide/netcode-authority).

The server runs its objects (AI, guns, fuses, timers) only within `[Server] object_update_radius` (10000 m) of a player's ship. The [spawning trail](#/trail/spawning-a-ship) follows how an NPC ship comes to exist on the server and on a client.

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

The client fills an [[SPObjUpdateInfo]] for its ship and hands it to `IServer::SPObjUpdate`; RemoteServer.dll turns it into the packet ([[CUpdateObjectPacket::Encode]]):

| Field | Content | On the wire |
|---|---|---|
| Packet id | channel 1, number 1: the bytes `01 01` | 2 bytes |
| `State` | the ship's behavior index | 1 byte |
| `ObjectID` | the ship's id | 4 bytes |
| `Position` | world position in metres | 3 floats, 12 bytes |
| `Orientation` | rotation as a quaternion | 4 bytes: each component times 127, truncated to a signed byte |
| `ThrottleBits` | the throttle from 0 to 1, 0 while engine kill is on | 1 byte, times 127 like the orientation |
| `Timestamp` | seconds since the client created the ship, the sum of its frame times | a float, 4 bytes |

An orientation component therefore arrives in steps of 1/127. The server's updates to the clients use the same packet with the same layout ([[CommonUpdateObjectInfo]]). The timestamp of a client's update counts from the moment the client created its ship; the timestamp of a server update counts from the moment the server added the receiving player to the system. A receiver compares timestamps only between samples of the same object.

### Update timing

[[ClientObjDB_UpdateRemotePhysics]] runs once per rendered frame in multiplayer, called from [[CSpaceApp::Update]]. It keeps a [[CRemotePhysicsSimulation]] for the player's ship and feeds it every update the client sends, so it holds the same prediction the server and the other clients make from those updates. Each frame it advances that prediction by the frame time and asks [[CRemotePhysicsSimulation::CheckForSync]] whether the real ship has left it:

:::excerpt ClientObjDB_UpdateRemotePhysics
from: bool const syncDue
to: GetPlayerConnectionID\(\)\);
caption: Ship synchronization checks and outgoing movement fields
:::

`CheckForSync` asks four questions in order and answers yes at the first that holds:

| Test | Threshold | Notes |
|---|---|---|
| Time since the last sample | more than the backoff | The backoff starts at 5 s and doubles each time this test fires; it returns to 5 s whenever one of the three other tests fires. |
| Distance between the ship and the predicted position | more than 2 m × scale | |
| Distance between the ship's X axis and the predicted X axis (unit vectors) | more than 0.5 × scale | 0.5 is the gap between two unit vectors 29 degrees apart. |
| The same for the Y axis | more than 0.5 × scale | A turn about the X axis shows only here. |

The scale grows with the distance between two positions the caller passes. The client passes its ship's position twice, so for the client's own ship the scale is always 1. The server passes the observing player's ship and the object (next section).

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

What this means in flight:

- A ship that sits still or flies straight at a constant speed matches the prediction. It sends an update 5 s after the last one, then after 10 s, 20 s, 40 s and so on.
- A ship that accelerates, slows or turns sends an update as soon as the prediction is 2 m or 29 degrees off. The test runs every frame, so the frame rate decides how soon after the threshold the update leaves, and two updates can be one frame apart.
- A newly created ship has no sample in its prediction, which then stands at the origin of the system, so the client sends its first update on the first frame.

:::media media/netcode-ship-updates/update_timeline_pair.png
caption: When the client sends an update, from above: the same 50 s of flight south from Planet Manhattan (15 s straight, 10 s with a steering key held, 15 s straight, engine kill on and off 5 s apart), a dot where each update left. Left, a build without pacing: 19 updates, up to 7.8 s apart in straight flight and bunched where the course changes. Right, the decomp's paced client: 34 updates, 2.0 s apart in straight flight
alt: Two tall top-down views of the same dotted track with a 500 m bar; on the left few yellow dots labelled 5.0 s, 7.3 s and 7.8 s with clusters at the bend, on the right evenly spaced dots labelled 2.0 s with clusters at the bend
recipe: tools/harnesses/fl_probe/scenarios/scene_netcode_updates.ini
:::

### Paced updates

The original client sends an update only when the sync test asks for one. With the backoff above, a ship that the prediction follows well goes 5 s, then 10 s and longer without an update, and the server's and the other clients' copies of the ship drift away from where its owner flies it. The decomp's client paces the updates itself ([[PaceShipUpdate]]); this is always on and has no key (CB-202 in [retail_bugs_fixed.md](../retail_bugs_fixed.md)). An update is due when the sync test asks for one, when engine kill was switched on or off, when the last update is 2 s old, or when the ship has turned by its turn threshold since the last update (looked at from 0.25 s after it). A due update never leaves sooner than 40 ms after the last one (750 ms while the ship is in a trade lane); it waits and goes out as soon as that time has passed.

:::excerpt PaceShipUpdate
from: bool const turned
to: return block->SendPending \|\| due;
caption: Four update triggers and the minimum send interval
:::

The turn threshold in degrees is `15 × √(top turn rate) / √(radius)`, at most 30, where the top turn rate is the ship's steering torque divided by its angular drag (the averages of the X and Y values of `steering_torque` and `angular_drag` in `shiparch.ini`), converted from radians to degrees per second, and the radius is the ship's in metres ([[ShipTurnThreshold]]). A ship with a value that is not positive uses 30 degrees.

Without pacing, consecutive updates can arrive one frame apart. The receiver fits a trajectory through three samples, so small differences between closely spaced positions can distort its prediction. Pacing keeps the samples at least 40 ms apart and adds the 2 s heartbeat. The key changes only when the client sends; the packet is the same, so a paced client plays on any server.

## Server processing of ship updates

The dedicated server runs at 30 ticks a second (`s_ServerFramePeriod`, 1/30 s, in [[ServerThreadProc]]). Each tick first handles the packets that arrived since the last one, then steps the systems. An update is therefore handled at the server's next tick after it arrives.

[[Server::IServerImpl::SPObjUpdate]] drops an update when:

- the object is not the sender's own ship, or the position, timestamp or orientation is not valid: not finite, or a quaternion whose length is not between 0.9 and 1.1 ([[AntiCheat::AcceptObjUpdate]], logged);
- the position lies more than `[Server] max_distance_from_origin` (750000 m) from the system's origin; the server then destroys the ship ([[PlayerData::CheckPositionBound]]).

`AcceptObjUpdate` also measures the speed over 2 s and the step between two updates against the cruise speed and logs what exceeds `[AntiCheat] speed_margin` and `teleport_margin`; it keeps such updates. Trade lanes and the seconds after a launch, a lane, a jump or a landing are not measured.

[[CStarSystem::SPObjUpdate]] then moves the server's copy of the ship and passes the update on:

:::excerpt CStarSystem::SPObjUpdate
from: PhySys::RCSet
to: view.SendObjectUpdate
caption: Server position update and observer notification
:::

[[CObserver::SendObjectUpdate]] sends the update only to a player whose client has the ship (it is within that player's view distance); either way it feeds the sample to that player's record of the ship. The timestamp and the throttle travel on unchanged. The server never changes the position: it passes on what the owner sent.

## Per-client replication

Each player in a system has a [[CObserver]], which holds one record per object of the system with a [[CRemotePhysicsSimulation]]: the prediction that player's client makes of the object. After the systems are stepped, [[CObserver::Update]] runs for every player:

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
  %% anchor P2 -> CObserver::Update
  %% anchor P3 -> CObserver::ShouldBeVisible
  %% anchor Queue -> CRemotePhysicsSimulation::CheckForSync
  %% anchor P4 -> CClientImpl::SendCommonUpdateObject
  %% anchor Feed -> CRemotePhysicsSimulation::RemoteUpdate
```

:::excerpt CObserver::Update
from: if \(!ShouldBeVisible\(obj\)\) \{
to: pending.insert\(where, record\);
caption: Phase 3: out of view, owned by a player, or tested against the client's prediction
:::

### View distances

[[CObserver::ShouldBeVisible]] measures from the player's ship to the object:

| Object | Seen within | Key |
|---|---|---|
| An object no player owns: NPC ships, solars, loot | 2500 m | `[Visibility] npc_view_distance` |
| Another player's ship and objects | 5000 m | `[Visibility] player_view_distance` |
| A group mate's ship and objects | 10000 m | `[Visibility] group_view_distance` |

An object that leaves the distance is destroyed on the client with the kind "vanish" and created again with a new create packet when it comes back. With `[Visibility] object_events_in_view_only = true` (the default) the client receives notifications of damage, comms, explosions, jumps and group changes only for objects within these distances.

:::media media/netcode-ship-updates/view_distances_overview.png
caption: NPC replication starts within 2,500 m of the player. Other players have a 5,000 m range.
alt: Overhead view of client and server ship positions near Planet Manhattan.
recipe: tools/harnesses/fl_probe/scenarios/scene_netcode_views.ini
:::

### Distance-based synchronization tolerances

The server passes the observing player's ship and the object to the sync test, so the tolerances grow with the distance between them: the scale is 1 up to 500 m and the distance times 0.002 beyond, at most 10.

| Distance from the player's ship | Scale | Position tolerance | Axis tolerance |
|---|---|---|---|
| up to 500 m | 1 | 2 m | 0.5 (29 degrees) |
| 1000 m | 2 | 4 m | 1.0 (60 degrees) |
| 2000 m | 4 | 8 m | 2.0: never fires |
| 2500 m (edge of NPC view) | 5 | 10 m | never fires |
| 5000 m and beyond | 10 | 20 m | never fires |

Two unit vectors are at most 2.0 apart, so from 2000 m on an NPC's turns alone never trigger an update; its position does. The time test with its 5 s backoff applies at every distance. An NPC gets at most one update per tick from the observer, 30 a second.

### Bandwidth throttling

Before every create, destroy and update, the observer asks RemoteClient.dll how full the player's link is and stops for this tick once the answer reaches 0.9. The answer is the average of the bytes waiting in DirectPlay's send queue for that player over its last three samples, taken at most once a second, times 0.0005 ([[CDPClientProxy::UpdateQueueHistory]]): 0.9 means 1800 bytes on average. The queue of updates is sorted by the time since each object's last update, so after a full tick the objects that have waited longest go first. The single-player transport always answers 0.

## Client dead reckoning

The receiving client looks the object up and hands the sample to its controller; a ship also takes the throttle (engine effects follow it) and the behavior byte:

:::excerpt IClientImpl::SendCommonUpdateObject
caption: Client processing of UPDATEOBJECT
:::

[[CRemotePhysicsSimulation::RemoteUpdate]] tracks position and the ship's local X and Y axes in three [[CDeadReckonedVector]] instances.

- **Motion prediction.** [[CDeadReckonedVector::AddSample]] fits `P(t) = P0 + V*t + A*t*t/2` to the three newest samples. If two coincide or the path turns more than 90 degrees at the middle sample, it extrapolates along the line through the newest two.
- **Correction after an update.** [[CDeadReckonedVector::Doit]] moves the rendered ship smoothly from its current position onto the revised path. The transition lasts one sample interval, capped at 0.25 s for linear extrapolation.
- **Rotation reconstruction.** [[CRemotePhysicsSimulation::Doit]] normalises the predicted axes, rebuilds an orthonormal frame and converts it to a quaternion.
- **Sample timing.** Timestamps determine the spacing between samples. Prediction starts at `t = 0` on receipt, so it excludes network transit time.

The server runs the same prediction per observer to estimate how far each client's NPC positions have drifted.

### Player turns between outgoing reports

The client responds immediately to steering input. Until the next movement report arrives, the server continues predicting motion from the previous reports. Limiting reports to one per second makes this error visible during turns.

:::media media/netcode-ship-updates/trailing_marker.mp4
caption: Watch the gap in metres as the player alternates left and right turns. The cyan circle follows local physics. The orange square tracks server prediction.
recipe: tools/harnesses/fl_probe/scenarios/scene_netcode_trailing.ini
:::

:::media media/netcode-ship-updates/trailing_pair.png
caption: Five seconds into the same turn, the position gap was 1.5 m at the normal rate and 102.3 m at one report per second.
alt: Normal client updates on the left and one outgoing report per second on the right. Each panel shows the measured distance between positions.
recipe: tools/harnesses/fl_probe/scenarios/scene_netcode_trailing.ini
:::

## Latency and lost packets

- **Ordered delivery.** [[CDPClient::Send]] and [[CDPServer::SendTo]] request guaranteed, ordered delivery. If DirectPlay retransmits a lost datagram, later messages wait and may arrive together.
- **Transit delay.** A remote player's update travels to the server, waits up to 33 ms for a server tick and travels to the receiving client. At 100 m/s, 150 ms of delay puts a ship about 15 m behind its current position.
- **Prediction during gaps.** Without a new report the receiver continues the last estimated turn or acceleration. The acceleration term grows with time squared. The next report starts a gradual correction.
- **Bandwidth limits.** When a connection reaches the bandwidth threshold, the server defers remaining updates and newly visible object records.

Local flight still responds immediately. In the comparison below, incoming NPC updates arrive late while the server continues simulating the NPC normally.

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

When a player leaves a base, the server creates the ship at the launch point ([[Server::IServerImpl::PlayerLaunch]]): the hardpoint of the docking sphere that [[CEqObj::LaunchPos]] gives for the base's first dockable solar, less the ship's `HpMount` offset. It sends that point to the client in `LAUNCH`. The client then flies the launch itself ([[CLaunchAction::Start]]), and where the ship starts depends on the object it launches from:

| Launch object | What the client does | Where the ship starts |
|---|---|---|
| Docking ring (the planets' rings) | Moves the ship along a straight path for 3 s ([[CLaunchAction::do_simulation_controller]]), at 200 m/s slowing to 80 m/s, to 150 m ahead of the launch point. | 240 m behind the launch point, on the ship's z axis. A ring whose archetype has `docking_camera = 0` (none in the stock game) puts the ship at the path's end at once. |
| Station berth, capital ship (Battleship Missouri is a station) | Gives the ship a launch directive; it waits a moment and flies itself out ([[CLaunchBehavior::Update]]). | At the launch point. |

The client's first update leaves after its first frame in space, with that frame's time as the timestamp (0.033 s). The original server seeds its copy at the launch point with timestamp 0 ([[CSrvGameObject::EnterSystem]]). From a docking ring the first update then lies 233 m behind the seed: [[CDeadReckonedVector::AddSample]] fits a straight line of about -7,000 m/s through the two samples, and the copy slides about 190 m backwards within a tenth of a second before the next updates bring it back onto the ship. A player who watches gets `CREATESHIP` from the copy at the launch point, then the update relayed unchanged; his client fits the same line, and the ship jumps back on his screen.

The decomp's server places its copy where the client starts the launch ([[LaunchPathStart]], which uses the constants of the launch path), so that the first update continues from the copy's place. `[Fixes] launch_copy_on_path` (on by default, read by the server; GA-211 in [retail_bugs_fixed.md](../retail_bugs_fixed.md)) switches it; `false` gives the original's behaviour.

:::excerpt Server::IServerImpl::PlayerLaunch
from: LAUNCH above carries the launch point
to: ClientLaunchStart\(sys
caption: LAUNCH supplies the starting position for server prediction
:::

`LAUNCH` carries the launch point either way, so the launching client is unchanged, and every packet keeps its form and order; the position of the copy differs, and with it the position in a watching player's `CREATESHIP`. The server's checks do not measure the motion of a ship in the 10 s after a launch.

<!-- media: the server's copy (red) and the ship (green) during a launch from Planet Manhattan's ring, launch_copy_on_path false and true -->

Measured with one client on one machine, the launch scene played: from Planet Manhattan's ring five launches with each value and two launches in one session, from Newark Station's berths five with each value. The server's copy is followed over the 3 s after its seed (12 s at the berth, where the ship waits about 4 s before it flies out). A watching player's `CREATESHIP` holds the copy's position before the first update, and the update the server relays is the client's:

| Launch | `launch_copy_on_path` | First update from the seed | The copy moves back | Copy to ship | Watching player's fit across `CREATESHIP` and the first update |
|---|---|---|---|---|---|
| Planet Manhattan's ring | false | 233.4 m behind, timestamp 0.033 s | 187 m to 194 m, nearly all within a tenth of a second, up to 108 m in one tick | 212 m to 229 m at the first update | -7,008 m/s |
| Planet Manhattan's ring | true | 6.6 m ahead | never | 11 m to 22 m at most | 199 m/s |
| Newark Station's berth | false and true | at the seed | never at the launch | 6 m to 8 m at most (37 m once, after both programs had stalled for 0.5 s) | 0 m/s |

## Single player

Single player runs the same server and client code through rpclocal.dll, the in-process transport, but no position travels:

- [[ClientObjDB_UpdateRemotePhysics]], [[CObserver::Update]] and [[Server::IServerImpl::SPObjUpdate]] return at once.
- The client builds its game object around the server's own [[CObject]]: `CREATESHIP` finds the object by its id ([[CClientShipGameobj::Find]]) and connects to it. One object, one physics simulation, nothing to send.
- Every record of the observer counts as created from the start ([[CObserver::AddTrackedObject]]), and every object is in view.

## Visibility and update settings

| Key or file | Read by | Default | Effect |
|---|---|---|---|
| `[Visibility] npc_view_distance` | server | 2500 m | Distance within which a client gets NPC ships, solars and loot. |
| `[Visibility] player_view_distance` | server | 5000 m | Distance within which a client gets another player's ship. |
| `[Visibility] group_view_distance` | server | 10000 m | The same for group mates. |
| `[Visibility] object_events_in_view_only` | server | true | Events only for objects within the view distances. |
| `[Server] object_update_radius` | server | 10000 m | Distance from a player's ship within which the server runs objects. |
| `[Server] max_distance_from_origin` | server | 750000 m | A player's update beyond it destroys the ship. |
| `[AntiCheat] speed_margin`, `teleport_margin` | server | 100 % | Margins above cruise speed before the server logs a player's speed or step. |

A larger view distance sends more creates and updates to every client; the bandwidth gate then decides what is held back. The tolerances of the sync test (2 m, 0.5 and the 5 s backoff), the scale (500 m, 0.002, at most 10), the server's 30 ticks a second and the gate at 0.9 are fixed in the code. Every key is described in [decomp_extended.md](../ini/decomp_extended.md).

## Differences from the original

- **Throttle replication.** The original client never writes the throttle into its update, so the packet carries whatever the memory held, in practice 0, and the other players' clients give the ship that throttle. The decomp sends the ship's throttle, 0 under engine kill (CB-137 in [retail_bugs_fixed.md](../retail_bugs_fixed.md), also listed in [deviations.md](../deviations.md); no key).
- **Paced updates.** The original client sends an update only when the sync test asks, so a steadily flying ship goes many seconds without one and its copies on the server and on other clients get out of step. The decomp's client paces its updates: at least one every 2 s, one when engine kill is switched or the ship has turned noticeably, and none sooner than 40 ms after the last (750 ms in a trade lane). Always on, no key (CB-202). The pacing and the throttle correction above are the multiplayer update fix of FLSharp, the plugin collection that Freelancer: HD Edition ships and switches on; [hd_edition.md](../hd_edition.md) lists both.
- **Movement validation.** The original server applies every update it receives. The decomp's drops updates for objects that are not the sender's ship and updates with invalid values, and logs speeds and jumps ([security.md](../security.md)).
- **View distances.** The three distances are the original's values, now keys; `object_events_in_view_only = false` is new.
- **Launch position synchronisation.** The original server places its copy of a ship that launches from a docking ring at the launch point, 240 m ahead of where the client starts the ship, and the copy and every watching player's view of the ship jump back at the first update. The decomp's server places the copy where the client starts the launch (GA-211, `[Fixes] launch_copy_on_path`, on by default).

The packet is byte for byte the original's in both directions, and a decomp client plays on an original server.

## Ship synchronization source files

- [[src/Freelancer/Client/Space/Objects/ClientObjDB.cpp]]: the client's sync test, the paced updates and the update it sends.
- [[src/Game/Common/Physics/RemotePhysics.cpp]] and [[src/Game/Common/Physics/DeadReckonedVector.cpp]]: the prediction, the sync test and the controller that moves a copy (Common.dll, used by the client and the server).
- [[src/Game/Server/Space/IServerS.cpp]], [[src/Game/Server/Space/StarSystem.cpp]] and [[src/Game/Server/AntiCheat.cpp]]: receiving, checking and passing on a player's update; the launch and the place of the launching ship's copy.
- [[src/Game/Common/Objects/LaunchAction.cpp]]: the launch path a client flies from a docking ring, and where it starts.
- [[src/Game/Server/Space/Observer.cpp]]: what each client is told, the view distances and the bandwidth gate.
- [[src/Network/RemoteCommon/CommonPacketCodecs.cpp]]: the packet's bytes.
- [[src/Freelancer/Client/Space/IClientS.cpp]]: the client's handlers of create, update and destroy.

Related pages: the guide [who decides what, client or server](#/guide/netcode-authority), the [network and server subject](#/atlas/network-and-server), the [physics subject](#/atlas/physics-and-collision), the [server object tree](#/tree/server-objects), the trails on [spawning a ship](#/trail/spawning-a-ship), [firing a gun](#/trail/firing-a-gun), [docking](#/trail/docking-at-a-base) and [trade lanes](#/trail/riding-a-trade-lane), and [network_hardening.md](../network_hardening.md) for the checks on every packet.
