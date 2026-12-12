---
title: Ship updates on the wire
summary: How a ship's position, orientation and throttle travel between the clients and the server in multiplayer, when an update is sent, and how a client moves a ship between two updates.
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

## In brief

- Each client flies its own ship with its own physics and tells the server where the ship is. The server flies every ship that no player owns (the NPCs) and tells each client about the objects near that client's ship.
- Both directions use one packet, `UPDATEOBJECT`, 28 bytes: the object id, the position, the orientation, the throttle, a behavior byte and a timestamp.
- There is no fixed update rate. The sender runs the same prediction the receivers run and sends an update when the prediction is more than 2 m or about 29 degrees off, or when it has sent nothing for 5 s (then 10 s, 20 s and so on while nothing else asks for an update). For objects far from the player who receives them the server lets the prediction drift further, up to 20 m from 5 km on.
- A receiving client moves the ship between updates by dead reckoning: a curve through the last three samples, onto which the drawn ship is blended each time a sample arrives.
- The server checks a player's update, moves its own copy of the player's ship with it and passes it on to every other player in the system that has the ship.
- A client sees NPCs within 2500 m of its ship, other players within 5000 m and group mates within 10000 m. Beyond that the server removes the object from the client.
- In single player none of this runs: the client and the server share the same objects.

:::media media/netcode-ship-updates/server_and_client_view.png
caption: One moment as the client draws it and as the server has it: three NPC ships near Planet Manhattan, multiplayer on one machine with 250 ms added to every message the client receives. The client draws each ship (green) 16 m to 18 m behind the position the server holds for it at the same moment (red); at loopback latency without the added delay the two boxes lie a few metres apart
alt: Three small ships flying right below a planet, each with a green box on the ship and a red box some way ahead of it, joined by red lines labelled 18 m, 16 m and 17 m
recipe: tools/harnesses/fl_probe/scenarios/scene_netcode_views.ini
:::

## Who flies which ship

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

## The update a client sends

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

### When the client sends one

[[ClientObjDB_UpdateRemotePhysics]] runs once per rendered frame in multiplayer, called from [[CSpaceApp::Update]]. It keeps a [[CRemotePhysicsSimulation]] for the player's ship and feeds it every update the client sends, so it holds the same prediction the server and the other clients make from those updates. Each frame it advances that prediction by the frame time and asks [[CRemotePhysicsSimulation::CheckForSync]] whether the real ship has left it:

:::excerpt ClientObjDB_UpdateRemotePhysics
from: bool const syncDue
to: GetPlayerConnectionID\(\)\);
caption: The sync test decides; the update carries the ship's position, orientation, clock, throttle and behavior index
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
caption: The time test with its doubling backoff, and the scale of the tolerances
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
caption: The paced decision: the four reasons, then the shortest interval
:::

The turn threshold in degrees is `15 × √(top turn rate) / √(radius)`, at most 30, where the top turn rate is the ship's steering torque divided by its angular drag (the averages of the X and Y values of `steering_torque` and `angular_drag` in `shiparch.ini`), converted from radians to degrees per second, and the radius is the ship's in metres ([[ShipTurnThreshold]]). A ship with a value that is not positive uses 30 degrees.

Without pacing, two updates can be a frame apart, and the curve every receiver fits through its last three samples follows each small difference between samples taken milliseconds apart. Pacing keeps the samples at least 40 ms apart and adds the 2 s heartbeat. The key changes only when the client sends; the packet is the same, so a paced client plays on any server.

## What the server does with an update

The dedicated server runs at 30 ticks a second (`g_ServerFramePeriod`, 1/30 s, in [[ServerThreadProc]]). Each tick first handles the packets that arrived since the last one, then steps the systems. An update is therefore handled at the server's next tick after it arrives.

[[Server::IServerImpl::SPObjUpdate]] drops an update when:

- the object is not the sender's own ship, or the position, timestamp or orientation is not valid: not finite, or a quaternion whose length is not between 0.9 and 1.1 ([[AntiCheat::AcceptObjUpdate]], logged);
- the position lies more than `[Server] max_distance_from_origin` (750000 m) from the system's origin; the server then destroys the ship ([[PlayerData::CheckPositionBound]]).

`AcceptObjUpdate` also measures the speed over 2 s and the step between two updates against the cruise speed and logs what exceeds `[AntiCheat] speed_margin` and `teleport_margin`; it keeps such updates. Trade lanes and the seconds after a launch, a lane, a jump or a landing are not measured.

[[CStarSystem::SPObjUpdate]] then moves the server's copy of the ship and passes the update on:

:::excerpt CStarSystem::SPObjUpdate
from: PhySys::RCSet
to: view.SendObjectUpdate
caption: The server's copy takes the sample, and every other player's observer gets the update
:::

[[CObserver::SendObjectUpdate]] sends the update only to a player whose client has the ship (it is within that player's view distance); either way it feeds the sample to that player's record of the ship. The timestamp and the throttle travel on unchanged. The server never changes the position: it passes on what the owner sent.

## What the server sends to each client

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

An object that leaves the distance is destroyed on the client with the kind "vanish" and created again with a new create packet when it comes back. With `[Visibility] object_events_in_view_only = true` (the default) the client hears of damage, comms, explosions, jumps and group changes only for objects within these distances.

:::media media/netcode-ship-updates/view_distances_overview.png
caption: Near Planet Manhattan from above, 6 km around the player's ship, about 30 s after the launch with random population on: the 6 NPC ships within 2,500 m exist on the client (green); 6 more ships the server has farther out are not created on it (grey). The 5,000 m sphere is the distance for other players' ships
alt: A top-down view with a yellow circle of 2,500 m and a cyan circle of 5,000 m around the player; green boxes inside the yellow circle, grey boxes labelled server only outside it
recipe: tools/harnesses/fl_probe/scenarios/scene_netcode_views.ini
:::

### Near and far

The server passes the observing player's ship and the object to the sync test, so the tolerances grow with the distance between them: the scale is 1 up to 500 m and the distance times 0.002 beyond, at most 10.

| Distance from the player's ship | Scale | Position tolerance | Axis tolerance |
|---|---|---|---|
| up to 500 m | 1 | 2 m | 0.5 (29 degrees) |
| 1000 m | 2 | 4 m | 1.0 (60 degrees) |
| 2000 m | 4 | 8 m | 2.0: never fires |
| 2500 m (edge of NPC view) | 5 | 10 m | never fires |
| 5000 m and beyond | 10 | 20 m | never fires |

Two unit vectors are at most 2.0 apart, so from 2000 m on an NPC's turns alone never trigger an update; its position does. The time test with its 5 s backoff applies at every distance. An NPC gets at most one update per tick from the observer, 30 a second.

### The bandwidth gate

Before every create, destroy and update, the observer asks RemoteClient.dll how full the player's link is and stops for this tick once the answer reaches 0.9. The answer is the average of the bytes waiting in DirectPlay's send queue for that player over its last three samples, taken at most once a second, times 0.0005 ([[CDPClientProxy::UpdateQueueHistory]]): 0.9 means 1800 bytes on average. The queue of updates is sorted by the time since each object's last update, so after a full tick the objects that have waited longest go first. The single-player transport always answers 0.

## How a client moves a ship between updates

The receiving client looks the object up and hands the sample to its controller; a ship also takes the throttle (engine effects follow it) and the behavior byte:

:::excerpt IClientImpl::SendCommonUpdateObject
caption: The client's handler of UPDATEOBJECT
:::

[[CRemotePhysicsSimulation::RemoteUpdate]] feeds three [[CDeadReckonedVector]] objects: one for the position and one each for the ship's X and Y axes, taken from the orientation.

- **The curve.** [[CDeadReckonedVector::AddSample]] fits the curve `P(t) = P0 + V·t + ½·A·t²` through the three newest samples, spaced by their timestamps, with `t = 0` at the newest. When the three samples turn back on themselves (the path bends by more than 90 degrees at the middle one) or two of them coincide, it uses the straight line through the two newest instead.
- **The blend.** A new sample does not move the drawn ship at once. For a short window, the time between the two newest samples' timestamps (at most 0.25 s on the straight-line path), the ship follows a second curve from where it is drawn now onto the new curve; after the window it follows the new curve itself ([[CDeadReckonedVector::Doit]]).
- **The orientation.** The two axis curves are normalised every step and rebuilt into an orthonormal frame, from which [[CRemotePhysicsSimulation::Doit]] takes the quaternion.
- **The clock.** Each sample starts the curve's clock at 0 when it arrives. The timestamp only spaces the samples; the time the sample spent on the way is not added.

The server's observer runs the same code for each of its records, so it knows how far each client's picture of an NPC has drifted.

:::media media/netcode-ship-updates/trailing_marker.mp4
caption: The server's copy of the player's ship (red) between updates, with the client's updates held back to one a second for the demonstration: the player steers left and right at full throttle while a hostile weapons platform fires, and the copy runs on its curve, away from the ship (green), until the next update pulls it back
recipe: tools/harnesses/fl_probe/scenarios/scene_netcode_trailing.ini
:::

:::media media/netcode-ship-updates/trailing_pair.png
caption: The same manoeuvre in two runs, 5 s into it: with the updates as the client sends them the server's copy is 0.7 m from the ship, with one update a second let through 98 m
alt: Two chase views of a small ship below the weapons platform; on the left the green and red boxes overlap, on the right a red line of 98 m joins the ship to a red box far to its right
recipe: tools/harnesses/fl_probe/scenarios/scene_netcode_trailing.ini
:::

## Latency and lost packets

- **Nothing is skipped.** Every game message is sent guaranteed and in order ([[CDPClient::Send]], [[CDPServer::SendTo]]). DirectPlay resends a lost datagram, and the messages after it wait for it. Loss shows as a late update, and the updates queued behind it arrive together.
- **Ships trail by the transit time.** A sample is carried forward from the moment it arrives, so the drawn ship is the sender's ship as it was when the update left, carried forward by the time since the update arrived: it lags the real one by the time the update spent on the way. For another player's ship that is the way to the server, the wait for the server's next tick (up to 33 ms) and the way to the receiving client. With 150 ms in all, a ship at 100 m/s is drawn about 15 m behind where its owner sees it.
- **Without updates the curve runs on.** While no sample arrives, a ship that was turning keeps curving the same way, and one that was speeding up keeps speeding up; the acceleration part of the curve grows with the square of the time. When the next sample arrives the blend brings the drawn ship back onto it.
- **A full link delays creates and updates.** Above the bandwidth gate the server holds back whatever is left for that tick, creates of objects that came into view included.

The player's own ship is not affected: it moves by the client's own physics, and the server corrects nothing.

:::media media/netcode-ship-updates/latency_pair.png
caption: One NPC ship, followed by the same camera in one run: left at loopback latency, where the client draws it 3.9 m behind the position the server holds for it; right 5.5 s after 250 ms were added to every message the client receives, where it is drawn 40 m behind. The row below magnifies the ship
alt: Two views of the same small ship in flight with a magnified row below; on the left the green and red boxes nearly coincide with a 3.9 m label, on the right a red line of 40 m leads from the ship to a red box ahead of it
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

### The launch hand-over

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
caption: The copy starts where the client starts the launch; LAUNCH has already gone out with the launch point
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

## What you can change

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

- **The throttle.** The original client never writes the throttle into its update, so the packet carries whatever the memory held, in practice 0, and the other players' clients give the ship that throttle. The decomp sends the ship's throttle, 0 under engine kill (CB-137 in [retail_bugs_fixed.md](../retail_bugs_fixed.md), also listed in [deviations.md](../deviations.md); no key).
- **Paced updates.** The original client sends an update only when the sync test asks, so a steadily flying ship goes many seconds without one and its copies on the server and on other clients get out of step. The decomp's client paces its updates: at least one every 2 s, one when engine kill is switched or the ship has turned noticeably, and none sooner than 40 ms after the last (750 ms in a trade lane). Always on, no key (CB-202). The pacing and the throttle correction above are the multiplayer update fix of FLSharp, the plugin collection that Freelancer: HD Edition ships and switches on; [hd_edition.md](../hd_edition.md) lists both.
- **The server's checks.** The original server applies every update it receives. The decomp's drops updates for objects that are not the sender's ship and updates with invalid values, and logs speeds and jumps ([security.md](../security.md)).
- **View distances.** The three distances are the original's values, now keys; `object_events_in_view_only = false` is new.
- **The launch hand-over.** The original server places its copy of a ship that launches from a docking ring at the launch point, 240 m ahead of where the client starts the ship, and the copy and every watching player's view of the ship jump back at the first update. The decomp's server places the copy where the client starts the launch (GA-211, `[Fixes] launch_copy_on_path`, on by default).

The packet is byte for byte the original's in both directions, and a decomp client plays on an original server.

## Where it lives

- [[src/Freelancer/Client/Space/Objects/ClientObjDB.cpp]]: the client's sync test, the paced updates and the update it sends.
- [[src/Game/Common/Physics/RemotePhysics.cpp]] and [[src/Game/Common/Physics/DeadReckonedVector.cpp]]: the prediction, the sync test and the controller that moves a copy (Common.dll, used by the client and the server).
- [[src/Game/Server/Space/IServerS.cpp]], [[src/Game/Server/Space/StarSystem.cpp]] and [[src/Game/Server/AntiCheat.cpp]]: receiving, checking and passing on a player's update; the launch and the place of the launching ship's copy.
- [[src/Game/Common/Objects/LaunchAction.cpp]]: the launch path a client flies from a docking ring, and where it starts.
- [[src/Game/Server/Space/Observer.cpp]]: what each client is told, the view distances and the bandwidth gate.
- [[src/Network/RemoteCommon/CommonPacketCodecs.cpp]]: the packet's bytes.
- [[src/Freelancer/Client/Space/IClientS.cpp]]: the client's handlers of create, update and destroy.

Related pages: the guide [who decides what, client or server](#/guide/netcode-authority), the [network and server subject](#/atlas/network-and-server), the [physics subject](#/atlas/physics-and-collision), the [server object tree](#/tree/server-objects), the trails on [spawning a ship](#/trail/spawning-a-ship), [firing a gun](#/trail/firing-a-gun), [docking](#/trail/docking-at-a-base) and [trade lanes](#/trail/riding-a-trade-lane), and [network_hardening.md](../network_hardening.md) for the checks on every packet.
