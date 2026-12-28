---
title: Client frame and server tick order
summary: The order of work in one freelancer.exe frame and one Server.dll tick, how each mode splits elapsed time into system and physics steps, and where in the frame mouse steering is sampled.
cover: media/game-loop/cover.svg
schematic: media/game-loop/schematic.svg
tags: [Architecture, Physics, Multiplayer]
audience:
  - contributors
  - modders
symbols:
  - WinMain
  - UpdateClientTiming
  - PumpMessages
  - TickClientFrame
  - TickLocalServer
  - ServerThreadProc
  - Server::IServerImpl::ElapseTime
  - Server_UpdateSpace
  - Server_UpdateBases
  - Server_UpdateControllers
  - Server_ExpireTimers
  - CStarSystem::Update
  - CStarSystem::UpdateObjects
  - CStarSystem::UpdateNearShips
  - CSpaceApp::Update
  - CSpaceApp::UpdateSpaceSimulation
  - CSpaceApp::DrawSpaceFrame
  - ClientObjDB_UpdateAll
  - CClientShipGameobj::Update
  - PhySys::Update
  - CPhysicalSystem::Update
  - TickClientSoundMixer
  - UpdateMouseFlightDirection
  - PresentClientRenderFrame
depends_on: []
pipeline_test: false
---

## Scope

This guide documents the order of work in one client frame of `freelancer.exe` and one tick of `Server.dll`, and how each mode splits elapsed time into system steps and physics steps.

| Part | Code | Section |
|---|---|---|
| Client main loop and state changes | [[WinMain]], [[TickClientFrame]] | [Client frame order](#/guide/game-loop?section=client-frame-order) |
| Frame time, frame cap and pauses | [[UpdateClientTiming]], [[ShouldSkipLocalServerTick]] | [Frame time and pauses](#/guide/game-loop?section=frame-time-and-pauses) |
| Server tick: systems, bases, heartbeats, timers | [[TickLocalServer]], [[ServerThreadProc]], [[Server::IServerImpl::ElapseTime]] | [Server tick](#/guide/game-loop?section=server-tick) |
| Client ship updates and physics steps | [[CSpaceApp::UpdateSpaceSimulation]], [[CPhysicalSystem::Update]] | [Ship updates and physics](#/guide/game-loop?section=ship-updates-and-physics) |
| Camera, sound, mouse steering and present | [[CSpaceApp::Update]], [[CSpaceApp::DrawSpaceFrame]] | [Camera, sound, steering and present](#/guide/game-loop?section=camera-sound-steering-and-present) |

The time limits of both loops:

| Limit | Value | Code |
|---|---|---|
| Minimum client frame interval | `1 / max_fps`, 5 ms at the default `[Graphics] max_fps = 200` | [[UpdateClientTiming]] |
| Maximum frame time passed to the client state and the local server | 1 s | [[GetClientFrameTimeCapped]] |
| Target interval of the dedicated server | 1/30 s | [[ServerThreadProc]] |
| System step, multiplayer | at most 200 ms | [[CStarSystem::Update]] |
| Physics step | at most 99.9 ms | [[CPhysicalSystem::Update]] |
| Multiplayer physics threshold | steps only when more than 5.1 ms have accumulated | [[CPhysicalSystem::Update]] |

In single player, `Server.dll` runs in the client thread: [[TickLocalServer]] advances it once per client frame with the client frame time. In multiplayer, `FLServer.exe` advances it in [[ServerThreadProc]] on its own clock, so a client frame can pass without a server tick and one server tick can contain several system and physics steps.

The client samples mouse steering in [[CSpaceApp::DrawSpaceFrame]], after the physics step of the frame, so a steering change takes effect in the next physics step.

Differences from the original:

- The frame cap wait polls the clock without sleeping unless `[Graphics] frame_cap_sleep = true` ([frame cap timing](../deviations.md#windows-compatibility)).
- Bases and cutscenes use `[Graphics] max_fps` in place of the 20 or 30 fps cap of the performance slider ([built-in changes](../deviations.md#built-in-client-and-server-changes)).
- `[Display] draw_when_inactive = true` keeps an inactive windowed game drawing in single player and multiplayer.
- The server updates each solar near the players once per system step ([GA-071](../retail_bugs_fixed.md#ga-071)).

## Client frame order

[[WinMain]] runs one loop for every client state: main menu, base, mission briefing and flight. Each pass:

1. [[UpdateClientTiming]] waits for the frame cap and measures the frame time.
2. [[PumpMessages]] dispatches the DirectInput mouse queue through [[MouseDispatchEvents]] ([mouse input](#/guide/hud-and-interface?section=mouse-input)), then empties the Windows message queue. A message that the input method or [[KeyMapRouteInputMessage]] claims is not dispatched to the window. `WM_QUIT` ends the loop.
3. When [[ClientPresentAllowed]] returns true, [[TickClientFrame]] advances the global game clock, handles a lost connection and calls [[Win3DUpdateAll]], [[TickLocalServer]] and the `Update` of the current state ([[CSpaceApp::Update]] in flight). Each state draws and presents its own frame inside `Update`. [[ClientPluginsFrame]] then calls the frame function of each plugin.

:::excerpt RunMainLoop
from: for \(;;\)
to: ^\s*\}
caption: Main loop in freelancer.exe. The client samples the frame time before processing input.
:::

```mermaid
flowchart TB
  Clock["UpdateClientTiming<br/>Wait for the frame cap and measure time"] --> Pump["PumpMessages<br/>Mouse events, then window messages"]
  Pump -->|WM_QUIT| Exit["Return from WinMain"]
  Pump -->|Queue empty| Gate{"ClientPresentAllowed?"}
  Gate -->|No| Clock
  Gate -->|Yes| Tick["TickClientFrame<br/>Advance game time and check the connection"]
  Tick --> UI["Win3DUpdateAll<br/>Pick controls and update windows"]
  UI --> Network["TickLocalServer<br/>Exchange messages and advance the local server"]
  Network --> State["Current state Update<br/>CSpaceApp in flight"]
  State -->|Stay| Clock
  State -->|Change state| Change["EnterClientState<br/>For example, enter a base after landing"]
  Change --> Clock
  %% anchor Clock -> UpdateClientTiming
  %% anchor Pump -> PumpMessages
  %% anchor Exit -> WinMain
  %% anchor Gate -> ClientPresentAllowed
  %% anchor Tick -> TickClientFrame
  %% anchor UI -> Win3DUpdateAll
  %% anchor Network -> TickLocalServer
  %% anchor State -> CSpaceApp::Update
  %% anchor Change -> EnterClientState
```

[[Win3DUpdateAll]] runs after [[PumpMessages]], so it picks the control under the cursor position of the current frame.

[[UpdateClientState]] tests for a quit request before and after the `Update` of the current state. A queued character load replaces both the state that `Update` returns and a return to the menu. [[EnterClientState]] performs the change ([from space into a base](#/guide/base-interiors-and-characters?section=base-and-room-entry), [from a base into space](#/guide/launching-from-a-base)), and the client posts `WM_QUIT` when no state remains.

:::media media/game-loop/frame_timing.svg
caption: Order of work per frame in single player and multiplayer. Single player caps each physics step at 99.9 ms and discards the excess time. Multiplayer accumulates frame time until it exceeds 5.1 ms. Steering sampled after physics affects the next physics step.
alt: Two-lane timing diagram comparing single-player and multiplayer frame steps, showing the one-frame mouse steering feedback loop and DirectPlay network bridge.
symbols: [WinMain, TickLocalServer, CSpaceApp::Update, CPhysicalSystem::Update, UpdateMouseFlightDirection]
:::

## Frame time and pauses

[[UpdateClientTiming]] waits until at least `1 / max_fps` seconds have passed since the previous sample. The frame time is the time between the two samples, so a slow draw or buffer swap enlarges the next frame time.

| Time value | Consumer | Value after a 1.4 s stall |
|---|---|---|
| [[GetClientFrameTimeRaw]] | Multiplayer client clock | 1.4 s, or 0 while paused |
| [[GetClientFrameTimeCapped]] | Single-player client clock, and the frame time that [[TickClientFrame]] receives in both modes | 1 s, or 0 while paused |
| [[GetClientElapsedTime]] | Elapsed time since the timer started | Adds 1 s, also while paused |

The client has two pauses:

- [[PushClientTimingPause]] makes both frame-time getters return 0.
- [[SetClientServerTickPause]] sets the server tick pause. In single player, [[ShouldSkipLocalServerTick]] then returns true, and the client skips the global game clock update, the local server and the simulation part of the flight frame. The sound mixer and drawing still run, so the pause menu responds over a stationary scene.

The frame cap wait of the original sleeps 1 ms per check, and one `Sleep(1)` can last a full timer tick of about 15.6 ms. The decomp's wait polls the clock and keeps one CPU core busy. With `[Graphics] frame_cap_sleep = true` it sleeps 1 ms per check and raises the Windows timer resolution to 1 ms before the first sleep.

## Server tick

With a server interface and no single-player server tick pause, [[TickLocalServer]] calls `g_Server->Update()` and then `g_Server->ElapseTime(deltaSeconds)`. The object behind `g_Server` selects where the simulation runs.

| Mode | `Update` | `ElapseTime` |
|---|---|---|
| Single player | [[rpclocal::IServerImpl::Update]] delivers pending replies to the client, then [[RPCClientPump]] sends queued requests to `Server.dll`. | [[rpclocal::IServerImpl::ElapseTime]] passes the client frame time to [[Server::IServerImpl::ElapseTime]]. |
| Multiplayer client | [[CRemoteServerImpl::Update]] dispatches DirectPlay messages. | [[RemoteServer::IServerImpl::ElapseTime]] returns immediately. |
| Dedicated server | [[Server::IServerImpl::Update]], called from [[ServerThreadProc]], dispatches client requests. | [[Server::IServerImpl::ElapseTime]] with the measured interval. |

In single player, replies are delivered before requests are sent, so a request from this frame's interface reaches the server in the same frame and its reply reaches the client in the next frame.

```mermaid
flowchart TB
  Client["TickLocalServer"] -->|Single player| Local["rpclocal Update<br/>Deliver messages to the client"]
  Local --> Back["RPCClientPump<br/>Deliver requests to Server.dll"]
  Back --> Forward["rpclocal ElapseTime<br/>Forward client frame time"]
  Client -->|Multiplayer| Remote["RemoteServer Update<br/>Dispatch DirectPlay messages"]
  Remote --> Empty["RemoteServer ElapseTime<br/>Return immediately"]
  Thread["FLServer.exe<br/>ServerThreadProc"] --> Receive["Server Update<br/>Receive client requests"]
  Receive -->|Advance global time| World["Server.dll ElapseTime"]
  Forward --> World
  World --> Systems["Update occupied systems<br/>and process departures"]
  Systems --> Bases["Send changed base records"]
  Bases --> Heartbeat["Dispatch controller heartbeats"]
  Heartbeat --> Timers["Deliver expired timers"]
  %% anchor Client -> TickLocalServer
  %% anchor Local -> rpclocal::IServerImpl::Update
  %% anchor Back -> RPCClientPump
  %% anchor Forward -> rpclocal::IServerImpl::ElapseTime
  %% anchor Remote -> CRemoteServerImpl::Update
  %% anchor Empty -> RemoteServer::IServerImpl::ElapseTime
  %% anchor Thread -> ServerThreadProc
  %% anchor Receive -> Server::IServerImpl::Update
  %% anchor World -> Server::IServerImpl::ElapseTime
  %% anchor Systems -> Server_UpdateSpace
  %% anchor Bases -> Server_UpdateBases
  %% anchor Heartbeat -> Server_UpdateControllers
  %% anchor Timers -> Server_ExpireTimers
```

### Dedicated server timing

[[ServerThreadProc]] measures the time since the previous sample before it sleeps towards the 1/30 s target interval, and passes the measured time to the simulation. After a 10 ms measurement it sleeps about 23 ms and advances the simulation by 10 ms; the sleep is part of the next measurement. The load value in the server window covers the time from the end of the sleep to the end of the tick, including the wait for run permission.

:::excerpt ServerThreadProc
from: long long const ticks
to: GiveClientRunPermission
caption: FLServer handles queued requests under the server lock before advancing global time and running the simulation.
:::

### Order in Server::IServerImpl::ElapseTime

[[Server::IServerImpl::ElapseTime]] adds the real time since its previous call to the server clock that saves store (`s_Uptime`), independent of the `dt` it receives. It then passes `dt` to four functions in this order:

| Function | Work |
|---|---|
| [[Server_UpdateSpace]] | [[Server_StepSystems]] advances each system that has a player. Then trigger-volume events and `SHIP_LEFT_SYSTEM` for ships that left a dock are delivered. |
| [[Server_UpdateBases]] | [[BaseDB::Update]] sends changed characters, behaviours and ambient scripts to the players in each room, then changed mission offers and news to the players at the base. |
| [[Server_UpdateControllers]] | Sends controller heartbeats. |
| [[Server_ExpireTimers]] | Delivers expired timers. |

:::excerpt Server::IServerImpl::ElapseTime
caption: The server updates space, sends changed base records, dispatches controller heartbeats and finally delivers expired timers.
:::

### System steps in CStarSystem::Update

[[Server_StepSystems]] calls [[CStarSystem::Update]] once per system, also when several players are in it. In multiplayer, `CStarSystem::Update` splits `dt` into steps of at most 200 ms; in single player it runs one step of `dt`. Each step runs:

1. [[CStarSystem::UpdateObjects]] ticks the object lists. [[CObjectList::Tick]] moves an object whose `Update` returns false to the deferred list. [[CStarSystem::UpdateNearShips]] updates the solars within `[Server] object_update_radius` (default 10,000 m) of a player ship and the solars with a queued dock request, each once per step ([GA-071](../retail_bugs_fixed.md#ga-071)).
2. [[CStarSystem::DeleteDeferredObjects]] deletes the deferred objects.
3. [[CStarSystem::ProcessDockQueue]], when a dock request is waiting. It drops an entry whose ship has been deleted and removes landed players from the system.
4. In multiplayer, while the system has players, [[CStarSystem::StepPhysics]] moves beams, steps physics and processes collisions. When the last player lands in step 3, the system skips physics for that step. Single player runs physics on the client.

> **Original bug, fixed in the decomp:** [GA-071](../retail_bugs_fixed.md#ga-071)
>
> The server updates an object more than once per step when it is near three or more players or several ships wait to dock at it, so its timers (gun refire, AI) run too fast. In single player this happens only at docking queues.

After the last step, each [[CObserver::Update]] receives the full `dt` once.

Example: two players in New York, and the dedicated server measures 450 ms between samples. `CStarSystem::Update` runs steps of 200, 200 and 50 ms.

| Work | Calls for New York | Time per call |
|---|---|---|
| [[CStarSystem::UpdateObjects]] | 3 | 200, 200, 50 ms |
| [[CStarSystem::ProcessDockQueue]] | 0 to 3, one per step with a waiting request | none |
| [[CStarSystem::StepPhysics]] | 3 while players remain | 200, 200, 50 ms, each split into physics steps of at most 99.9 ms |
| [[CObserver::Update]] | 2, one per player | 450 ms. The two players can receive different [visibility updates](#/guide/netcode-ship-updates?section=view-distances-in-shouldbevisible). |

### Heartbeats and timers

[[Server_UpdateControllers]] sends each controller one `HEARTBEAT` per tick that covers all complete heartbeat periods. A controller with a 100 ms period and 450 ms accumulated receives one 400 ms heartbeat and keeps 50 ms. [[CCndTimer::Matches]] adds the heartbeat time to the [mission timer](#/guide/mission-scripting); with `RUN_IN_SPACE_ONLY` it adds nothing while the player has no ship in space.

[[Server_ExpireTimers]] subtracts `dt` from every timer, then delivers `TIMER_EXPIRED` to the owning controller of each timer whose remaining time is below zero, at most 128 per tick. A timer at exactly zero expires in a later tick, and a timer created by an expiry callback is first advanced in the next tick. Example: [[FactionNames::ReleasePilotName]] with `immediate = false` keeps a departing pilot's name reserved until its 30 s timer expires.

## Ship updates and physics

[[CSpaceApp::Update]] calls [[CSpaceApp::UpdateSpaceSimulation]] before it updates sound and draws. [[ClientObjDB_UpdateAll]] updates the ship list first. [[CSrvShip::Update]] on the server and [[CClientShipGameobj::Update]] on the client both call [[CShip::Update]] in `Common.dll`; the owner of the ship and the mode select the flags.

| Ship in flight | [[CSrvShip::Update]] on the server | [[CClientShipGameobj::Update]] on this client |
|---|---|---|
| Local player's ship, single player | No `CShip::Update` | Full update |
| NPC, single player | `NO_SCANNER` | No `CShip::Update` |
| Local player's ship, multiplayer | `UPDATE_DUMB` | Full update |
| Another player's ship, multiplayer | `UPDATE_DUMB` | `UPDATE_DUMB` |
| NPC, multiplayer | `NO_SCANNER` | `UPDATE_DUMB` |

:::excerpt CClientShipGameobj::Update
from: if \(owner == GetPlayerConnectionID
to: CClientEquippedObj::Update
caption: The client still updates equipment effects when it skips the shared ship update.
:::

`UPDATE_DUMB` in [[src/include/Common/Object.h]] skips dynamics, scanning, behaviour, actions and countermeasure AI. A full [[CShip::Update]] runs actions, zone checks and equipment, wakes the physics body and sets its damping from hull, engine and zone drag. The body moves in the following physics step.

:::excerpt CSpaceApp::UpdateSpaceSimulation
from: ClientObjDB_UpdateAll\(
to: ClientObjDB_ProcessCollisions\(
caption: Object and animation updates precede physics. The client moves beams separately before delivering collisions.
:::

[[PhySys::Update]] calls [[CPhysicalSystem::Update]] for the active system.

| Mode | Physics steps per call |
|---|---|
| Single player | One step of the frame time, at most 99.9 ms. The rest of the frame time is discarded. The local server runs no physics. |
| Multiplayer | Adds the frame time to the accumulator of the physics system. When the accumulator exceeds 5.1 ms, runs 99.9 ms steps while it exceeds 99.9 ms, then one step of the remainder, and clears it. |

| Frame time, empty accumulator | Time passed to [[CPhysicalSystem::SimulateStep]] |
|---|---|
| 150 ms, single player | 99.9 ms. 50.1 ms are discarded. |
| 150 ms, multiplayer | 99.9 ms, then about 50.1 ms |
| 200 ms multiplayer system step on the server | 99.9 ms, 99.9 ms, then about 0.2 ms |
| 5 ms, multiplayer | none. The next 5 ms frame gives one 10 ms step. |
| 5.2 ms, multiplayer | 5.2 ms |

At the default 200 fps cap, a multiplayer frame of exactly 5 ms therefore draws the scene and samples steering without moving the physics bodies.

> **Original bug, fixed in the decomp:** [CO-074](../retail_bugs_fixed.md#co-074)
>
> In multiplayer all systems of a server share one accumulator, so one system can lose up to 5.1 ms and the next one gains it. In the decomp each [[CPhysicalSystem]] has its own.

The client runs physics before it moves beams with [[ClientObjDB_MoveBeams]]; the dedicated server moves beams first. Both process contacts after these two operations. After each call, the physics system copies the transforms of the moving bodies to the game objects. [[ClientObjDB_ProcessCollisions]] resolves both objects of each contact and calls each side with the opposite surface normal. After the trade lane, lighting and docking updates, the active camera reads the resulting ship position.

## Camera, sound, steering and present

In [chase view](#/guide/flight-response), [[CThirdPersonCamera::Update]] calculates the camera transform and updates the HUD. The client then updates the star system and the material animations. [[TickClientSoundMixer]] takes the listener position and orientation from the camera, ranks the audible sources and submits those that fit the voice budget.

```mermaid
flowchart TB
  Mix["Update sound from the camera"] --> Begin{"BeginClientRenderFrame<br/>Scene started?"}
  Begin -->|Yes| Steer["Sample mouse steering"]
  Steer --> Scene["Draw space and HUD"]
  Scene --> Windows["Draw interface windows and any fade"]
  Windows --> Finish["Flush material batches and end scene"]
  Finish --> Reap["Remove finished objects"]
  Begin -->|No| Reap
  Reap --> Sync["Multiplayer prediction and position reports"]
  Sync --> Switch["Handle pending landing or system change<br/>and check the camera"]
  Switch -->|Scene started| Swap["Swap buffers"]
  Switch -->|No scene| Return["Return next state"]
  Swap --> Return
  %% anchor Mix -> TickClientSoundMixer
  %% anchor Begin -> BeginClientRenderFrame
  %% anchor Steer -> UpdateMouseFlightDirection
  %% anchor Scene -> CHUDCamera::DrawSceneAndHUD
  %% anchor Windows -> Win3DDrawAll
  %% anchor Finish -> EndClientRenderScene
  %% anchor Reap -> ClientObjDB_Reap
  %% anchor Sync -> ClientObjDB_UpdateRemotePhysics
  %% anchor Switch -> ProcessPendingSystemSwitch
  %% anchor Swap -> PresentClientRenderFrame
  %% anchor Return -> CSpaceApp::Update
```

[[CSpaceApp::DrawSpaceFrame]] calls [[UpdateMouseFlightDirection]], which measures the cursor offset from the screen centre and, when the current view allows steering, passes the normalised offset to [[IBehaviorManager::UpdateCurrentBehaviorDirection]]. When [[BeginClientRenderFrame]] starts no scene, `DrawSpaceFrame` does not run and the frame samples no steering.

[[CThirdPersonCamera::DrawScene]] calls [[CHUDCamera::DrawSceneAndHUD]], which draws space through [[CGameCamera::DrawScene]], clears depth when the HUD is enabled and calls [[CHUDCamera::DrawScene]]. [[Win3DDrawAll]] draws the interface windows on top. The [Direct3D frame dissection](#/guide/frame-draw-order) lists the individual draw calls.

Between [[EndClientRenderScene]] and [[PresentClientRenderFrame]], [[ClientObjDB_Reap]] removes finished objects, and in multiplayer [[ClientObjDB_UpdateRemotePhysics]] advances the prediction and sends a [position report](#/guide/netcode-ship-updates) when one is due. Both also run when no scene starts.

| Window inactive | Single player | Multiplayer |
|---|---|---|
| Default | [[ClientPresentAllowed]] returns false: no [[TickClientFrame]], so no simulation and no drawing. | [[TickClientFrame]] runs: simulation and position reports continue, no scene is drawn. |
| Windowed, `[Display] draw_when_inactive = true` | Simulates and draws. | Simulates and draws. |
| Windowed, `[Developer] run_when_inactive` in `freelancer.ini` ([developer keys](#/guide/dormant-features?section=background-execution-run-when-inactive)) | Simulates and draws. | As default. |
| Exclusive full screen | As default. | As default. |
