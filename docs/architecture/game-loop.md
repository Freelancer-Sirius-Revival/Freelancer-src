---
title: Game loop and in-flight updates
summary: How one frame runs in freelancer.exe and FLServer.exe: frame timing, input, local or remote server ticks, ship updates, IVP physics, audio and presentation.
cover: media/game-loop/cover.svg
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
  - CStarSystem::Update
  - CSpaceApp::Update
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

Move the mouse during flight and the client reads the input near the start of the frame. It calculates the new steering direction **after** it has moved the ship, just before drawing the scene. The next simulation update can use that direction. Following one trip through [[WinMain]] shows where input takes effect, which work runs on the server and how the client can keep simulating even when it skips a picture.

:::excerpt WinMain
from: for \(;;\)
to: ^\s*\}
caption: Main loop in freelancer.exe. The client samples the frame time before processing input.
:::

The arrows show execution order. Each client state draws its own frame inside its `Update` method. The menu, base and mission briefing all share the steps above that call.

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

After the state returns, [[TickClientFrame]] checks for a pending quit or a queued character load. A queued load takes precedence over the state's return value. [[EnterClientState]] handles the transition. If no active state remains, the client posts `WM_QUIT` for the message pump.

The diagram below puts single-player and multiplayer frame cadence side by side, including the one-frame mouse steering feedback loop and the DirectPlay bridge to `FLServer`:

:::media media/game-loop/frame_timing.svg
caption: Single-player shares one thread and caps each physics step at 99.9 ms without carrying overflow; multiplayer decouples the client loop from FLServer's 30 Hz tick and accumulates short frames past 5.1 ms. In both modes, mouse steering is computed after physics and takes effect on the next frame.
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

The decomp requests 1 ms timer resolution the first time the frame cap sleeps. The original can wait a full Windows timer tick for a requested 1 ms sleep. Setting `[Graphics] frame_cap_sleep = false` keeps polling the clock and occupies a CPU core during the wait. See [frame cap timing](../deviations.md#client-the-frame-caps-wait-raises-the-timer-resolution-to-1-ms).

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
  Receive -->|Server elapsed time| World["Server.dll ElapseTime"]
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
  %% anchor Systems -> Server_PhysicsUpdate
  %% anchor Bases -> BaseDB::Update
  %% anchor Heartbeat -> Server_TimerTick
  %% anchor Timers -> Server_TimerFiring
```

In single player, the client-bound queue drains **before** the server handles requests. A reply queued during that handling waits for the next client-bound drain. In multiplayer, [[ServerThreadProc]] in `FLServer.exe` targets 30 updates per second and passes the measured interval to [[Server::IServerImpl::ElapseTime]]. Raising the client's frame cap leaves that server loop unchanged.

[[Server_StepSystems]] visits the active players and updates each distinct system once. Two players in New York share one [[CStarSystem::Update]]. It updates objects, removes deferred objects and processes docking. In multiplayer it divides long intervals into steps of at most 200 ms and calls [[CStarSystem::StepPhysics]] while players remain. After all steps, each player's [[CObserver::Update]] gets the full interval to decide which changes to send.

Controller timing has a separate rule. [[Server_TimerTick]] adds time to each enabled controller's accumulator. For example, a controller with a 100 ms period and 250 ms accumulated receives **one** `HEARTBEAT` covering 200 ms and carries 50 ms forward. [[Server_TimerFiring]] then collects expired timers before notifying their owners. A timer created by one of those callbacks waits for a later pass.

## Ship updates and physics

Back in `freelancer.exe`, [[CSpaceApp::Update]] starts the flight simulation with [[ClientObjDB_UpdateAll]]. It walks the ship list first. Both the server and the client have wrappers for a ship, and ownership determines which wrapper advances the underlying [[CShip::Update]] in `Common.dll`.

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

:::excerpt CSpaceApp::Update
from: ClientObjDB_UpdateAll\(
to: ClientObjDB_ProcessCollisions\(
caption: Object and animation updates precede physics. The client moves beams separately before delivering collisions.
:::

[[PhySys::Update]] finds the active system's [[CPhysicalSystem::Update]]. This is where the time passed into the frame can diverge from the time used for motion. Consider a **150 ms frame**, starting with an empty physics accumulator.

| Mode | Time passed to [[CPhysicalSystem::SimulateStep]] |
|---|---|
| Single player | One 99.9 ms step. Physics discards the remaining 50.1 ms. The local server skips its own physics step. |
| Multiplayer | A 99.9 ms step followed by about 50.1 ms. For very short frames, time accumulates until it exceeds 5.1 ms. |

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

Once mouse flight is engaged, [[UpdateMouseFlightDirection]] measures the cursor offset from the screen centre. When the current view allows steering, it passes the normalized offset to [[IBehaviorManager::UpdateCurrentBehaviorDirection]]. A breakpoint here sees the ship **after this frame's physics** and the steering input available for the next update.

[[CThirdPersonCamera::DrawScene]] calls [[CHUDCamera::DrawSceneAndHUD]]. It draws space through [[CGameCamera::DrawScene]], clears depth when the HUD is enabled and calls [[CHUDCamera::DrawScene]]. [[Win3DDrawAll]] draws the interface windows on top. For the individual draw calls and their contribution to the image, open the [Direct3D frame dissection](#/guide/d3d8-to-d3d9-pipeline-rp9).

Between [[EndClientRenderScene]] and [[PresentClientRenderFrame]], the client removes finished objects and checks whether a [multiplayer position report](#/guide/netcode-ship-updates) is due. These checks also run if no scene begins. With default settings, switching away from a multiplayer window leaves the client updating and sending reports while drawing stops. Single player normally skips [[TickClientFrame]] entirely when inactive. The decomp's `[Display] draw_when_inactive = true` keeps windowed games drawing in both modes.
