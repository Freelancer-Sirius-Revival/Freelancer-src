---
title: Game loop and in-flight updates
summary: Trace a turn from mouse input to the next physics step, then follow a 450 ms server tick through two players' views, base updates and mission timers.
cover: media/game-loop/cover.svg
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

## Client frame order

Move the mouse during flight and the cursor can move in the current frame. The ship responds on a later physics step. The client calculates steering **after** it advances the ship, just before drawing the scene.

In single player, [[WinMain]] drives both the client and the local server. In multiplayer, [[ServerThreadProc]] runs independently. One client frame can pass without a server tick, and a single server tick can contain several physics steps.

:::excerpt WinMain
from: for \(;;\)
to: ^\s*\}
caption: Main loop in freelancer.exe. The client samples the frame time before processing input.
:::

The main menu, base, mission briefing and flight states share the same loop. Each state draws its own frame inside its `Update` method.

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

[[PumpMessages]] drains the DirectInput mouse queue through [[MouseDispatchEvents]]. It passes Windows messages through the input method and [[KeyMapRouteInputMessage]] before dispatching unclaimed messages to the window. By the time [[Win3DUpdateAll]] runs, the interface can use the current cursor position to decide which control is under the pointer.

[[UpdateClientState]] checks for a quit request before and after the active state's `Update`. A queued character load takes precedence over both the return value and a request to return to the menu. [[EnterClientState]] performs the transition. If no state remains, the client posts `WM_QUIT`.

:::media media/game-loop/frame_timing.svg
caption: Single player caps each physics step at 99.9 ms and discards excess time. Multiplayer accumulates short frames until the interval exceeds 5.1 ms. New steering input can affect the next physics step.
alt: Two-lane timing diagram comparing single-player and multiplayer frame steps, showing the one-frame mouse steering feedback loop and DirectPlay network bridge.
symbols: [WinMain, TickLocalServer, CSpaceApp::Update, CPhysicalSystem::Update, UpdateMouseFlightDirection]
:::

## Frame time and pauses

[[UpdateClientTiming]] waits until at least `1 / max_fps` seconds have passed since the previous sample. In flight, the default `[Graphics] max_fps = 200` in `decomp_extended.ini` sets a **5 ms minimum interval**. A slow draw or buffer swap increases the time measured on the next pass.

| Time value | Consumer | Example after a 1.4 s stall |
|---|---|---|
| [[GetClientFrameTimeRaw]] | Multiplayer client clock | 1.4 s, or zero when paused |
| [[GetClientFrameTimeCapped]] | Single-player client clock and the frame passed to both modes | 1 s, or zero when paused |
| [[GetClientElapsedTime]] | Elapsed time since the timer started | Adds 1 s even if the frame timer is paused |

[[PushClientTimingPause]] makes both frame-time getters return zero. [[SetClientServerTickPause]] controls a separate pause. In single player, [[ShouldSkipLocalServerTick]] then suppresses the global game clock update, the local server and the simulation part of the flight frame. The mixer and drawing still run, so the pause menu can respond over a stationary scene.

The decomp requests 1 ms timer resolution the first time the frame cap sleeps. The original can wait a full Windows timer tick for a requested 1 ms sleep. Setting `[Graphics] frame_cap_sleep = false` keeps polling the clock and occupies a CPU core during the wait. See [frame cap timing](../deviations.md#frame-limiter-and-1-ms-timer-resolution).

## Server messages and simulation

With a connection and no single-player pause, [[TickLocalServer]] calls `g_Server->Update()` followed by `g_Server->ElapseTime(deltaSeconds)`. The object behind `g_Server` determines where simulation runs.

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

In single player, [[rpclocal::IServerImpl::Update]] delivers pending replies **before** [[RPCClientPump]] sends queued requests to `Server.dll`. A request from this frame's interface can reach the server immediately. Its reply waits for the next client pass.

### Dedicated server timing

FLServer uses a target interval of 1/30 s. [[ServerThreadProc]] measures the time since the previous sample **before sleeping**. If it measures 10 ms, it requests about 23 ms of sleep and still advances the simulation by 10 ms. The next measurement includes that sleep. The server window's load measurement starts after the sleep and includes the wait for run permission.

:::excerpt ServerThreadProc
from: long long const ticks
to: GiveClientRunPermission
caption: FLServer handles queued requests under the server lock before advancing global time and running the simulation.
:::

[[Server::IServerImpl::Update]] dispatches incoming requests. [[Server::IServerImpl::ElapseTime]] advances the world. The server clock used in saved games tracks elapsed real time separately from the interval passed to the simulation.

:::excerpt Server::IServerImpl::ElapseTime
caption: The server updates space, sends changed base records, dispatches controller heartbeats and finally delivers expired timers.
:::

### Two players in one system during a 450 ms tick

Suppose two players stay in New York while a busy dedicated server measures **450 ms** between samples. [[Server_StepSystems]] visits both players but calls [[CStarSystem::Update]] once for New York. The system splits that interval into approximately 200, 200 and 50 ms.

| Work | Calls for New York | Timing |
|---|---|---|
| [[CStarSystem::UpdateObjects]] | 3 | Once per step. A solar near both players updates once per step ([GA-071](../retail_bugs_fixed.md#ga-071)). |
| [[CStarSystem::ProcessDockQueue]] | Up to 3 | Only when a request is waiting, after expired objects have been deleted. |
| [[CStarSystem::StepPhysics]] | 3 | While players remain. Each call can advance the physics engine several times. |
| [[CObserver::Update]] | 2 | Once per player, each with the full 450 ms. The two players can receive different [visibility updates](#/guide/netcode-ship-updates?section=view-distances). |

[[CObjectList::Tick]] unlinks objects whose update returns false. [[CStarSystem::DeleteDeferredObjects]] frees them after the other lists have run. Docking then checks its watched pointers. If the last player lands, the system skips that step's physics.

After all systems have advanced, [[Server_UpdateSpace]] delivers trigger-volume crossings and ship departures. [[BaseDB::Update]] sends changed characters, behaviours and ambient scripts to players in each room, then mission offers and news to players at the base.

### Mission conditions and one-shot timers

- **Mission conditions.** [[Server_UpdateControllers]] combines complete heartbeat periods into one message. A controller with a 100 ms period and 450 ms accumulated receives one 400 ms heartbeat and keeps 50 ms. [[CCndTimer::Matches]] adds that 400 ms to the [mission timer](#/guide/mission-scripting). `RUN_IN_SPACE_ONLY` excludes time spent docked.
- **One-shot timers.** [[FactionNames::ReleasePilotName]] can reserve a departing pilot's name for another 30 seconds. [[Server_ExpireTimers]] collects timers whose remaining time has fallen **below zero** before it calls their owners. A timer created by an expiry callback waits for a later pass.

## Ship updates and physics

[[CSpaceApp::Update]] calls [[CSpaceApp::UpdateSpaceSimulation]] before updating audio or drawing. [[ClientObjDB_UpdateAll]] walks the ship list first. Both the server and the client have wrappers for a ship, and ownership determines which wrapper advances the underlying [[CShip::Update]] in `Common.dll`.

| Ship in flight | [[CSrvShip::Update]] on the server | [[CClientShipGameobj::Update]] on this client |
|---|---|---|
| Local player's ship, single player | Skips the shared ship update | Full update |
| NPC, single player | Updates with `NO_SCANNER` | Skips the shared ship update |
| Local player's ship, multiplayer | Reduced update | Full update |
| Another player's ship, multiplayer | Reduced update | Reduced update |
| NPC, multiplayer | Updates with `NO_SCANNER` | Reduced update |

:::excerpt CClientShipGameobj::Update
from: if \(owner == GetPlayerConnectionID
to: CClientEquippedObj::Update
caption: The client still updates equipment effects when it skips the shared ship update.
:::

The reduced `UPDATE_DUMB` flags in [[src/include/Common/Object.h]] skip dynamics, scanning, behavior, actions and countermeasure AI. A full update advances actions, checks zones, updates equipment and sets damping for the physics body. The body moves in a later call.

:::excerpt CSpaceApp::UpdateSpaceSimulation
from: ClientObjDB_UpdateAll\(
to: ClientObjDB_ProcessCollisions\(
caption: Object and animation updates precede physics. The client moves beams separately before delivering collisions.
:::

[[PhySys::Update]] calls [[CPhysicalSystem::Update]] for the active system. After a **150 ms frame**, an initially empty physics accumulator produces different results in each mode.

| Mode | Time passed to [[CPhysicalSystem::SimulateStep]] |
|---|---|
| Single player | One 99.9 ms step. Physics discards the remaining 50.1 ms. The local server skips its own physics step. |
| Multiplayer | A 99.9 ms step followed by about 50.1 ms. For very short frames, time accumulates until it exceeds 5.1 ms. |

At exactly 200 fps, two 5 ms multiplayer frames produce **one 10 ms physics step**. The first frame can draw the scene and sample steering without moving the physics bodies. A frame that takes 5.2 ms already clears the threshold on its own.

The 200 ms system step and the 99.9 ms physics limit apply at different levels. With an empty accumulator, a 200 ms multiplayer step produces two 99.9 ms physics steps and a final step of about 0.2 ms. The client runs physics before moving beams. The dedicated server moves beams first. Both process contacts after those two operations.

The physics system copies the moving bodies' transforms back to game objects. [[ClientObjDB_ProcessCollisions]] resolves both objects in each contact and calls each side with the opposite surface normal. After trade lane, lighting and docking updates, the active camera can read the resulting ship position.

## Camera, audio and presentation

In [chase view](#/guide/flight-response), [[CThirdPersonCamera::Update]] calculates the camera transform and updates the HUD. The client then updates the star system and material animations. [[TickClientSoundMixer]] takes the listener's position and orientation from the camera, ranks audible sources and submits those that fit the voice budget.

```mermaid
flowchart TB
  Mix["Update sound from the camera"] --> Begin{"BeginClientRenderFrame<br/>Scene started?"}
  Begin -->|Yes| Steer["Calculate mouse steering"]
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

In [[CSpaceApp::DrawSpaceFrame]], [[UpdateMouseFlightDirection]] measures the cursor offset from the screen centre. When the current view allows steering, it passes the normalized offset to [[IBehaviorManager::UpdateCurrentBehaviorDirection]]. If the renderer skips the scene, the client skips this steering calculation too.

[[CThirdPersonCamera::DrawScene]] calls [[CHUDCamera::DrawSceneAndHUD]]. It draws space through [[CGameCamera::DrawScene]], clears depth when the HUD is enabled and calls [[CHUDCamera::DrawScene]]. [[Win3DDrawAll]] draws the interface windows on top. For the individual draw calls and their contribution to the image, open the [Direct3D frame dissection](#/guide/d3d8-to-d3d9-pipeline-rp9).

Between [[EndClientRenderScene]] and [[PresentClientRenderFrame]], the client removes finished objects and checks whether a [multiplayer position report](#/guide/netcode-ship-updates) is due. These checks also run if no scene begins. With default settings, switching away from a multiplayer window leaves the client updating and sending reports while drawing stops. Single player normally skips [[TickClientFrame]] entirely when inactive. The decomp's `[Display] draw_when_inactive = true` keeps windowed games drawing in both modes.
