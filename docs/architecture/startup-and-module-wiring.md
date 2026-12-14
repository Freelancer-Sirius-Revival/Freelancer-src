---
title: Client and server startup
summary: How freelancer.exe and FLServer.exe initialize DACOM, load DLLs and route client and server calls in single player and multiplayer.
cover: media/startup-and-module-wiring/cover.svg
audience:
  - contributors
  - modders
symbols:
  - WinMain
  - InitializeEngine
  - TickClientFrame
  - TickLocalServer
  - StartServer
  - CFLServerApp::InitInstance
  - ServerThreadProc
  - DALib::Startup
  - CFCOManager::CreateInstance
  - CSystemContainer::LoadSystemComponents
  - IServer
  - IClient
  - Server::IServerImpl
  - rpclocal::IServerImpl
  - CLocalClientProxy
  - CRemoteServerImpl
  - CClientImpl
  - IClientImpl
  - Server_LoadInitialDlls
  - Server_ControllerDispatch
depends_on: []
pipeline_test: false
---

## Client and server startup paths

Single player runs a server inside `freelancer.exe`. Multiplayer runs the same simulation in `FLServer.exe`. Follow startup from the executable and DACOM configuration to the first frame, then trace how the same [[IServer]] call reaches `Server.dll` in each mode.

In single player, `rpclocal.dll` forwards calls inside the process. In multiplayer, `RemoteServer.dll` sends them through DirectPlay to `RemoteClient.dll` on the dedicated server. Replies use [[IClient]]. Both programs load `Common.dll`, and `Server.dll` loads `Content.dll` for traffic, missions and base characters.

## Executables and DLLs

Each executable imports some DLLs at startup, loads others by name from settings files and uses DACOM to load engine components from a library list.

| Module | In `freelancer.exe` | In `FLServer.exe` | What it holds |
|---|---|---|---|
| `dacom.dll` | import | import | The component manager, the engine's ini parser, the `g_Fdump` log hook |
| `DALib.dll` | import | import | The engine start-up [[DALib::Startup]], the DirectPlay 8 client and server, the list server wrapper |
| `Common.dll` | import | import | Objects in space, archetypes, equipment, AI behaviours, physics, the universe, the data loader, the ini reader, the error handler |
| 14 engine DLLs (`ReadFile`, `x86math`, `EngBase`, `system`, `RP9`, `SoundStreamer`, `SoundManager`, `Deformable2`, `Thorn`, `Shading`, `RendComp`, `alchemy`, `ximage`, `flmaterials`) | `DACOM.INI` `[Libraries]` | - | File system, maths, models, rendering, sound, effects, cutscene scripts |
| 8 engine DLLs (`readfile`, `engbase`, `x86math`, `rendcomp`, `system`, `Thorn`, `RP9`, `shading`) | - | `dacomsrv.ini` `[Libraries]` | File system, maths, models, hardpoints and meshes, Thorn scripts; `RP9.dll` creates no device here |
| `Server.dll` | loaded by `rpclocal.dll` in single player | import | The world: players, star systems, objects, damage, docking, trade, saves, accounts |
| `Content.dll` | loaded by `Server.dll` | loaded by `Server.dll` | Missions, random missions, population, NPC pilots, dock queues, base characters, radio chatter |
| `rpclocal.dll` | `[Freelancer] local_server`, single player | - | The single-player transport between the game and `Server.dll` |
| `RemoteServer.dll` | by name, multiplayer | - | The game's side of the network: `IServer` calls out as packets, packets in as `IClient` calls |
| `RemoteClient.dll` | - | import | The server's side of the network: `IClient` calls out as packets, packets in as `IServer` calls |
| `imeui.dll`, `movie.dll` | import | - | Input of Chinese, Japanese and Korean text; the intro movies |
| `resources.dll` and the six DLLs of `[Resources]` | `LoadLibrary` | `LoadLibrary` | Strings, infocards, names, menus |
| `ServerResources.dll` | - | `LoadLibrary` | The server window's menus, dialogs and strings |
| `gundll.dll` | `..\exe\gundll.dll` | `..\exe\gundll.dll` | The list server connection |

The import columns come from the PE headers in `bin\`. Of the modules listed here, `Server.dll` imports only `Common.dll`, `dacom.dll` and `DALib.dll`. It reads the names of `rpclocal.dll`, `RemoteClient.dll` and `Content.dll` at runtime. `freelancer.exe` has no import for `Server.dll`. `RemoteServer.dll` imports the client object exported by `freelancer.exe`. See [dll_inventory.md](../dll_inventory.md) for source folders.

The client loads the modules on the left at startup and those on the right when the player starts or joins a game.

```mermaid
flowchart LR
  subgraph AtStart["loaded at start"]
    Exe["freelancer.exe"]
    Dacom["dacom.dll"]
    Dalib["DALib.dll"]
    Common["Common.dll"]
    Engine["14 engine DLLs<br/>DACOM.INI [Libraries]"]
    Res["resources.dll<br/>[Resources] DLLs"]
  end
  subgraph SP["single player"]
    Rpc["rpclocal.dll"]
    Srv["Server.dll"]
    Cnt["Content.dll"]
  end
  subgraph MP["multiplayer"]
    Rs["RemoteServer.dll"]
  end
  Exe -- imports --> Dacom
  Exe -- imports --> Dalib
  Exe -- imports --> Common
  Dalib -- DALib::Startup --> Engine
  Exe -- LoadLibrary --> Res
  Exe -- "[Freelancer] local_server" --> Rpc
  Rpc -- LoadLibrary --> Srv
  Srv -- "[Initial SP DLLs]" --> Cnt
  Exe -- LoadLibrary --> Rs
  Rs -- DirectPlay --> Net(("FLServer.exe"))
  %% anchor Exe -> WinMain
  %% anchor Dacom -> DACOM_Acquire
  %% anchor Dalib -> DALib::Startup
  %% anchor Common -> DataConfig::Startup
  %% anchor Engine -> CFCOManager::LoadLibraries
  %% anchor Res -> LoadClientINIData
  %% anchor Rpc -> rpclocal::IServerImpl
  %% anchor Srv -> Server::IServerImpl
  %% anchor Cnt -> CreateInstance
  %% anchor Rs -> CRemoteServerImpl
```

Windows loads `Server.dll` and `RemoteClient.dll` from the import table before `FLServer.exe` starts. During startup the server loads the engine and resource DLLs, `Content.dll` and `gundll.dll`.

```mermaid
flowchart LR
  Fls["FLServer.exe"]
  Dacom["dacom.dll"]
  Dalib["DALib.dll"]
  Common["Common.dll"]
  Srv["Server.dll"]
  Rc["RemoteClient.dll"]
  Engine["8 engine DLLs<br/>dacomsrv.ini [Libraries]"]
  Res["ServerResources.dll<br/>resources.dll, [Resources] DLLs"]
  Cnt["Content.dll"]
  Gun["gundll.dll"]
  Fls -- imports --> Dacom
  Fls -- imports --> Dalib
  Fls -- imports --> Common
  Fls -- imports --> Srv
  Fls -- imports --> Rc
  Dalib -- DALib::Startup --> Engine
  Fls -- LoadLibrary --> Res
  Srv -- "[Initial MP DLLs]" --> Cnt
  Srv -- "StartupInfo module path" --> Rc
  Fls -- list server thread --> Gun
  Rc -- DirectPlay --> Net(("game clients"))
  %% anchor Fls -> CFLServerApp::InitInstance
  %% anchor Dacom -> DACOM_Acquire
  %% anchor Dalib -> DALib::Startup
  %% anchor Common -> DataConfig::Startup
  %% anchor Srv -> Server::IServerImpl
  %% anchor Rc -> CClientImpl
  %% anchor Engine -> CFCOManager::LoadLibraries
  %% anchor Res -> CFLServerApp::ReadFreelancerINI
  %% anchor Cnt -> Server_LoadInitialDlls
```

## Client and server interface getters

Four DLLs and the game use two C exports to exchange interface pointers. Server modules export `GetServerInterface` and client modules export `GetClientInterface`. The caller loads the DLL by name, finds the getter with `GetProcAddress` and stores the returned pointer.

| Getter | Exported by | Called by |
|---|---|---|
| `GetServerInterface` | `Server.dll` (the world), `rpclocal.dll` (single-player transport), `RemoteServer.dll` (network) | the game ([[LoadServerModule]]); `rpclocal.dll` for `Server.dll` |
| `GetClientInterface` | `freelancer.exe` (the game), `rpclocal.dll` (single-player transport), `RemoteClient.dll` (network) | `Server.dll` ([[Server_LoadClientDll]]); `rpclocal.dll` and `RemoteServer.dll` for the game |

At startup, `Server.dll` reads the client module path from [[StartupInfo]]. `FLServer.exe` supplies `RemoteClient.dll`. In single player, `rpclocal.dll` supplies its own path, so the server gets a local client proxy. The proxy uses the executable path to load `freelancer.exe`.

:::excerpt Server::IServerImpl::Startup
from: Server_LoadClientDll
to: g_ClientInterface->Startup
caption: Server.dll's start-up loads the client module first, then the data, the controllers and the world
:::

## DACOM: components and interfaces

`dacom.dll` provides the engine's component system, DACOM.

- **Interface.** A table of functions with a text name such as `1.11_IRenderPipeline8B` or `1.11_ISystemContainer`. Every object of the system derives from [[IDAComponent]], whose `QueryInterface(name, out)` returns the object's table for that name or an error.
- **Component.** An object that a factory creates. A factory is registered under a component name such as `DirectX9`, `SystemContainer`, `FileSystem` or `Engine`.
- **Component manager.** [[DACOM_Acquire]] returns the single [[ICOManager]] instance. It loads libraries, indexes factories by name and creates components.

A component is found in four steps:

1. [[DALib::Startup]] passes `DACOM.INI` (game) or `dacomsrv.ini` (server) to the manager. [[CFCOManager::LoadLibraries]] loads the DLLs in `[Libraries]` from `[DACOM] DllPath` (`.\`, the program folder).
2. Each library registers its factories in its `DllMain`.
3. `CreateInstance` looks up the CRC-32 of the lower-case component name. It tries matching factories in descending priority until one creates the object. The newest registration wins a tie.
4. The caller asks the new object for the interface it wants with `QueryInterface`.

`RP9.dll` registers its render pipeline factory under `DirectX9` when it loads:

:::excerpt src/Engine/RP9/RP9.cpp
from: BOOL APIENTRY DllMain
to: s_Factory->Release
caption: A library registers its factory with the component manager when it loads
:::

The manager tries matching factories in priority order.

:::excerpt CFCOManager::CreateInstance
from: ComponentRegistry::iterator bucket
to: return result;
caption: Factory lookup by component name
:::

`DALib::Startup` creates two composite components and stores their interfaces in globals such as `DALib::g_Pipeline` and `DALib::g_TextureLib`. In `system.dll`, `SystemContainer` creates one child per `[System]` entry ([[CSystemContainer::LoadSystemComponents]]). It forwards `QueryInterface` to each child in turn ([[CSystemContainer::NonDelegatingQueryInterface]]). In `EngBase.dll`, `Engine` does the same for `[Engine]` ([[EngBase::CEngineObject::LoadEngineComponents]]).

```mermaid
sequenceDiagram
  participant Dalib as DALib::Startup
  participant Mgr as Component manager
  participant Rp9 as RP9.dll
  participant Sys as SystemContainer
  Dalib->>Mgr: SetINIConfig("DACOM.INI")
  Mgr->>Rp9: LoadLibrary (a [Libraries] line)
  Rp9->>Mgr: RegisterComponent(factory, "DirectX9")
  Dalib->>Mgr: CreateInstance("SystemContainer")
  Mgr-->>Dalib: the container
  Dalib->>Sys: LoadSystemComponents
  Sys->>Mgr: CreateInstance("DirectX9") (a [System] line)
  Mgr->>Rp9: the factory's CreateInstance
  Rp9-->>Sys: the render pipeline object
  Dalib->>Sys: QueryInterface("1.11_IRenderPipeline8B")
  Sys-->>Dalib: answered by the child that has it
  %% anchor Dalib -> DALib::Startup
  %% anchor Mgr -> CFCOManager::CreateInstance
  %% anchor Rp9 -> CRp9Factory
  %% anchor Sys -> CSystemContainer::LoadSystemComponents
```

If two libraries register a factory with the same name and priority, DACOM tries the library listed later in `[Libraries]` first. Loading a library registers its factories. Components are created only on request.

The server uses a subset of the game's engine DLLs. In `dacomsrv.ini`, `[System]` requests only `DirectX9`, `MaterialLibrary` and `TextureLibrary`. `[Engine]` requests `Animation`, `Hardpoint` and `RenderManager`. The server skips the pipeline's `Startup` and `CreateBuffers`, so it creates neither a game window nor a Direct3D device ([RP9 guide](#/guide/d3d8-to-d3d9-pipeline-rp9)).

See [re/dacom.md](../re/dacom.md) and [re/system.md](../re/system.md) for component registration and lookup, and [cross_dll_protocol.md](../cross_dll_protocol.md) for interface calls between modules.

## Client startup

[[WinMain]] and [[InitializeEngine]] start the client in the following order.

1. **Client working directory.** `WinMain` creates the mutex `FreelancerClient` and sets the working directory to the executable directory. Every relative path from here on starts there: `DACOM.INI`, `[DACOM] DllPath = .\` and the data path `..\DATA`. When `..\DATA\CHARACTERS\ANIMATIONS\FACIALMALE.ANM` is missing, the game starts `FLServer.exe` and exits. A second game exits unless `[Developer] allow_multiple_instances` is set.
2. **EULA and error handlers.** The client opens the licence dialog from `EBUEula.dll`, installs DALib error and warning callbacks, initializes COM, registers shutdown with `atexit` and loads `resources.dll`.
3. **Client configuration order.** Command-line parsing comes first. [[DisplaySettings::LoadStartupConfig]] reads the data path from `freelancer.ini`, then [[DecompExtended::LoadAtStart]] reads `decomp_extended.ini`.
4. **Log channels.** [[ErrorHandler::Activate]] creates the log channels of `freelancer.ini` `[Error]` (in the stock file `freelancer_messages.log` and message boxes for errors and asserts) and replaces the function pointer `g_Fdump` exported by `dacom.dll`. [[OpenSpewLog]] opens `FLSpew.txt` in the user's local application data. Calls through `g_Fdump` now reach these channels.
5. **Login and list server settings.** [[CLoginMgr::LoadConfig]] reads `[Freelancer] local_server`, `[ListServer]` and `[Login]`.
6. **Game window creation.** The client registers the `Freelancer` window class and calls [[CreateGameWindow]]. Sound initialization needs the resulting window handle.
7. **DACOM startup.** [[DALib::Startup]] reads `DACOM.INI`, loads the libraries and initializes the system container, sound device and `Engine` component. [[SendEngineSettings]] passes the decomp settings to the loaded DLLs.
8. **Game data filesystem.** [[DALib::OpenData]] creates the `FileSystem` component from `ReadFile.dll` at the data path. `InitializeEngine` checks for the filesystem, hardpoints, renderer, texture and material libraries, vertex buffers, material batcher and Alchemy. Missing Alchemy produces a warning. Any other missing dependency stops startup with an error through `g_Fdump`.
9. **Graphics device creation.** [[StartupRenderPipeline]] starts the pipeline. After the saved mode check in `PerfOptions.ini` and any hardware warning, [[SelectStartRenderMode]] creates the Direct3D 9 device using `[Display] mode` or the command-line override.
10. **Intro movies and loading screens.** [[PlayStartupMovies]] runs the intro only when `[Startup] play_movies = true`. The startup image and loading screen follow.
11. **Archetypes and data.** `CreateID("Freelancer")` initializes ID generation. [[DataConfig::Startup]] reads every `[Data]` entry in `freelancer.ini` and the AI state graph. [[LoadClientINIData]] reads the client entries and loads the six DLLs in `[Resources]`.
12. **UI initialization.** The client sets up the window manager and UI sounds, calls `PreInit` for the main menu, base, space and mission briefing states, then initializes fonts, chat and tooltips.
13. **Initial client state and frame loop.** [[ComputeInitialEnvironment]] selects the main menu or a saved game specified in `[Login]` before the frame loop starts.

:::excerpt WinMain
from: if \(InitializeEngine
to: TickClientFrame\(deltaSeconds\)
caption: WinMain startup sequence and client frame loop
:::

The client loads `Server.dll` only when starting a single-player game. [[MenuNavState::StartSinglePlayer]] sets the session mode and calls [[ConnectToServer]], which calls [[StartServer]]. Multiplayer uses the same connection function. Loading a single-player save restarts the local server ([[ShutdownServerConnection]], then [[ConnectAndLogin]]).

:::excerpt StartServer
from: if \(SinglePlayer\(\)\)
to: SetMultiPlayer\(true\)
caption: Server module selection at connection time
:::

Inside the game process, `Server.dll` loads the client module and calls [[DataConfig::Startup]]. The data is already loaded, so this call only increments the reference count. The server then loads `[Freelancer] initial_world`, the controllers in `[Initial SP DLLs]`, bases and players. See [re/winmain.md](../re/winmain.md) for the full sequence.

## Dedicated server startup

[[CFLServerApp::InitInstance]] starts on the main thread. A separate thread initializes the world so the server window stays responsive.

1. **Server licence and window.** The app displays the EULA, registers the DALib warning callback and loads `ServerResources.dll` for menus and dialogs. [[SetIsMPServer]] marks the process as a multiplayer server. The app loads `RICHED20.DLL` for the console and `resources.dll`, installs the crash handler and creates the window with its two views.
2. **Server configuration files.** [[ServerControl]] uses `freelancer.ini` beside the executable and selects `RemoteClient.dll` as the client module.
3. **Headless DACOM startup.** [[DALib::Startup]] uses `DACOMsrv.ini` without a game window.
4. **Server data and resources.** [[CFLServerApp::ReadFreelancerINI]] reads `freelancer.ini` followed by `SrvLocal-freelancer.ini` in the same folder. `[Freelancer] data path` selects the filesystem root. `AppGUID` and `[ListServer]` configure the list server. `[Resources]` lists the resource DLLs. The server then reads `decomp_extended.ini`.
5. **FLServer.cfg options.** The dialog saves the server name, description, password, player limit and PvP setting. The `/c` option loads the saved configuration without opening the dialog.
6. **Server world.** [[StartupThreadProc]] calls `Startup` in `Server.dll`. It loads `RemoteClient.dll`, data, world settings, `[Initial MP DLLs]` controllers, saved world state, bases and players. Finally, `Startup` in `RemoteClient.dll` hosts the DirectPlay session.
7. **Worker threads.** [[CFLServerApp::OnServerStartupFinished]] starts [[ServerThreadProc]] and, if enabled, the list server thread. It passes the session name, password and host enumeration response to `RemoteClient.dll`.

The server logs through its own function [[ServerLogf]] into the console view and, with `/l<file>`, into a file. The game logs through `g_Fdump` into the channels of `[Error]` and `FLSpew.txt`. [re/server.md](../re/server.md#flserverexe) describes the server's threads, its configuration file and its log in detail.

:::media media/startup-and-module-wiring/server_window_pair.png
caption: One player in space, about 15 s after launch. View > Status Summary shows the session, statistics and average tick time over 64 ticks. The load bar spans 66 ms, green through 33 ms, yellow through 49 ms and red above. View > Console shows startup, login and the traffic panes enabled by [Developer] server_traffic_panes.
alt: Two captures of the same server window side by side; left the dark blue summary form with the FREELANCER banner, the server name fl_probe, a statistics list and a green load bar at 9 msec; right the console with green log lines; numbered yellow frames 1 to 6 mark the parts named in the legend
symbols: [CFLServerApp::InitInstance, ServerThreadProc, ServerLogf]
recipe: tools/harnesses/fl_probe/scenarios/scene_two_programs.ini
:::

## Local and network transports

The game calls [[IServer]] through a single interface pointer. Its 92 methods include `Startup`, `Update`, `ElapseTime`, `Shutdown` and requests such as `FireWeapon`, `GFGoodBuy` and `Login`. The server holds a pointer to [[IClient]], whose 126 methods include `SendCommonFireWeapon` and `SendServerCreateShip`. The same calls work with either transport.

| Interface | Implementation | Single-player proxy | Multiplayer proxy |
|---|---|---|---|
| `IServer` | [[Server::IServerImpl]] in `Server.dll` | [[rpclocal::IServerImpl]] in `rpclocal.dll`, in the game's process | [[CRemoteServerImpl]] in `RemoteServer.dll`, in the game's process |
| `IClient` | [[IClientImpl]] in `freelancer.exe` | [[CLocalClientProxy]] in `rpclocal.dll`, in the game's process | [[CClientImpl]] in `RemoteClient.dll`, in the server's process |

Both proxies use the same packet numbers and channels. Channel 1 carries messages valid in either direction, channel 2 server messages and channel 3 client messages ([re/rpclocal.md](../re/rpclocal.md)).

- **Single player.** The client queues a pointer to a packet in memory without encoding it. Once per frame, [[rpclocal::IServerImpl::Update]] delivers server packets to [[IClientImpl]]. Then [[CLocalClientProxy::Update]] delivers client packets to `Server.dll`. A request reaches the server on the next frame and the reply reaches the client one frame later.
- **Multiplayer.** [[CRemoteServerImpl::PushToServer]] encodes and sends each request immediately through DALib's DirectPlay client, which compresses it with zlib. On the next server tick, [[HandleClientPacket]] dispatches the matching `IServer` call. [[CClientImpl::PushToClient]] encodes and sends the reply. On the next client frame, [[CRemoteServerImpl::DecodeReceivedPackets]] decodes it and calls [[IClientImpl]].

The diagram traces two messages in each mode, a firing request from the player and a ship creation message from the server.

```mermaid
flowchart TB
  Fire["Client fires gun<br/>CCliLauncherFX::FireBarrelAim"]
  subgraph SPpath["Single player (in-process)"]
    SPs["rpclocal IServerImpl::FireWeapon<br/>queue packet"] --> SPq["CLocalClientProxy::Update → RPCDispatchToServer"]
  end
  subgraph MPpath["Multiplayer (two processes)"]
    MPs["RemoteServer IServerImpl::FireWeapon"] --> MPw["PushToServer: encode + DirectPlay"]
    MPw --> MPr["CClientImpl::Update → HandleClientPacket"]
  end
  Srv["Server.dll IServerImpl::FireWeapon"]
  Fire --> SPs
  Fire --> MPs
  SPq --> Srv
  MPr --> Srv
  Back["Server.dll calls IClient::SendServerCreateShip"]
  Srv -.-> Back
  Back --> SPb["rpclocal CLocalClientProxy<br/>queue → rpclocal IServerImpl::Update"]
  Back --> MPb["RemoteClient CClientImpl<br/>encode → RemoteServer DecodeReceivedPackets"]
  SPb --> Recv["Client: IClientImpl::SendServerCreateShip"]
  MPb --> Recv
  %% anchor Fire -> CCliLauncherFX::FireBarrelAim
  %% anchor SPs -> rpclocal::IServerImpl::FireWeapon
  %% anchor SPq -> RPCDispatchToServer
  %% anchor MPs -> RemoteServer::IServerImpl::FireWeapon
  %% anchor MPw -> CRemoteServerImpl::PushToServer
  %% anchor MPr -> HandleClientPacket
  %% anchor Srv -> Server::IServerImpl::FireWeapon
  %% anchor SPb -> CLocalClientProxy::SendServerCreateShip
  %% anchor MPb -> CClientImpl::SendServerCreateShip
  %% anchor Recv -> IClientImpl::SendServerCreateShip
```

Single player processes the server queue before the client queue.

:::excerpt rpclocal::IServerImpl::Update
caption: rpclocal delivers packets to the game first and then to Server.dll.
:::

In multiplayer the client sends each request immediately. Its frame update processes incoming DirectPlay messages.

:::excerpt CRemoteServerImpl::Update
caption: RemoteServer's Update dispatches the messages DirectPlay has received since the last frame
:::

`Server.dll` checks [[SinglePlayer]] to select controllers and physics. In single player it loads `[Initial SP DLLs]`, skips the saved world state and leaves physics and projectile creation to the client. Client wrappers share the server's objects in `Common.dll` ([ship updates](#/guide/netcode-ship-updates?section=single-player)).

In multiplayer, the server advances physics for every occupied system in steps of at most 0.2 s. See [multiplayer authority](#/guide/netcode-authority) for which decisions each side makes.

## Common.dll, Server.dll and Content.dll responsibilities

Three DLLs implement shared simulation, server decisions and scripted events.

- **`Common.dll`** supplies both programs and every game DLL with space objects ([[CObject]] and its subclasses), archetypes, equipment rules, AI, physics, the universe, data loading and INI parsing. Both programs use [[PhySys::Update]] for ship physics. See the [object hierarchy](#/tree/objects).
- **`Server.dll`** runs in `FLServer.exe` or inside a single-player game. It manages accounts, characters, saves, star systems ([[CStarSystem]]), damage, destruction, loot, docking, trade and cash. Each player's [[CObserver]] selects updates for that client. The game accesses the simulation through `IServer` because `freelancer.exe` does not import this DLL. See the [server object hierarchy](#/tree/server-objects).
- **`Content.dll`** supplies controllers for story and random missions, traffic, encounters, pilots, docking queues and base characters and dialogue. [[Server_ControllerDispatch]] sends events such as ship destruction, base entry and elapsed time to `IDLL::HandleMessage`. Controllers call `pub::` functions imported from `Server.dll`. The server calls only `CreateInstance`, `DestroyInstance` and `HandleMessage` in `Content.dll`. See the [mission trigger trail](#/trail/a-mission-trigger-fires).

[[Server_LoadInitialDlls]] reads one line per controller from `freelancer.ini`. Each line names the DLL and controller, followed by the priority that determines the order of broadcast events.

```ini
[Initial SP DLLs]
path = .
DLL = Content.dll, GameSupport, HIGHEST
DLL = Content.dll, SpaceSupport, NORMAL
DLL = Content.dll, BaseSupport, NORMAL
DLL = Content.dll, StoryLauncher, BELOW_NORMAL ;story/static missions
DLL = Content.dll, SpacePop, LOWEST ;populator
DLL = Content.dll, AISandbox, BELOW_NORMAL
DLL = Content.dll, TestAutomation, BELOW_NORMAL
DLL = Content.dll, BasePop, LOWEST
```

`[Initial MP DLLs]` omits `StoryLauncher`, so only single player runs story missions. [[CreateInstance]] recognizes 23 controller names in `Content.dll`. `AISandbox` and `TestAutomation` are absent, so those entries create no controllers. The [spawning trail](#/trail/spawning-a-ship) traces `SpacePop` from an encounter to a ship on screen.

## Client and server timing

After startup, [[TickClientFrame]] drives the client. A single-player game advances its local server within that call. In multiplayer, [[ServerThreadProc]] in `FLServer.exe` runs its own loop at a target of 30 ticks per second. [Game loop and in-flight updates](#/guide/game-loop) follows one frame through both paths, including physics, sound and presentation.

When both programs run in the same Windows session, `Common.dll` coordinates them through `MicrosoftFreelancerClientCanRunEvent` and `MicrosoftFreelancerServerCanRunEvent`. The client waits up to 5 s after processing network messages for the server tick to finish. Before each tick, the server waits up to 500 ms for the client to process messages. On separate machines or in single player, the events stay set and neither side waits.

## Shutdown

When the current client state has no successor, [[TickClientFrame]] posts a quit message, [[PumpMessages]] returns false and [[WinMain]] returns. The `atexit` handler [[ClientAtExitTeardown]] then runs these steps.

1. Stop the loading screen and `Async` work service, then close the current client state.

2. [[ShutdownServerConnection]] logs out, calls `IServer` shutdown and releases its DLL. In single player, `Server.dll` logs out the player, destroys the `Content.dll` controllers, releases its data and unloads with `rpclocal.dll`.

3. Release the login manager and `gundll.dll`, then the client states, UI, sounds and effects. [[DataConfig::Shutdown]] frees the game data when the reference count reaches zero.

4. Release the render manager. [[DALib::CloseData]] and [[DALib::Shutdown]] release engine components, ending with the render pipeline, then shut down the component manager.

5. Release `resources.dll`, the error handler and COM.

When the server window closes, [[CMainFrame::OnClose]] waits for startup to finish and calls [[CFLServerApp::BeginShutdown]]. The server thread stops after its current tick. The window waits up to 60 s (600 checks at 100 ms) before terminating it. The list server thread stops next.

A shutdown thread calls `Shutdown` in `Server.dll` while a wait dialog remains open. The server logs out every player, saving multiplayer characters, destroys controllers, releases data and shuts down `RemoteClient.dll`. Finally, [[CFLServerApp::ExitInstance]] closes the filesystem and shuts down the engine.

## Startup configuration

| File and key | Read by | Effect |
|---|---|---|
| `freelancer.ini` `[Freelancer] data path` | game, server | The data folder (stock `..\DATA`). |
| `freelancer.ini` `[Freelancer] local_server` | game | The single-player transport DLL (stock `rpclocal.dll`, at most 31 characters). |
| `freelancer.ini` `[Initial SP DLLs]`, `[Initial MP DLLs]` | `Server.dll` | The controllers: `path` for the folder, one `DLL = file, name, priority` line each; priorities `HIGHEST`, `ABOVE_NORMAL`, `NORMAL`, `BELOW_NORMAL`, `LOWEST`. A file that does not exist is skipped with an error line. |
| `freelancer.ini` `[Resources]` | game, server | The resource DLLs for strings, names and infocards. |
| `freelancer.ini` `[Data]` | game, server | The data files [[DataConfig::Startup]] reads; `decomp_extended = <file>` names another settings file. |
| `freelancer.ini` `[Error]` | game | The game's log channels. |
| `freelancer.ini` `[Developer] allow_multiple_instances`, `server_traffic_panes` | game; server | A second game may start; traffic panes in the server's status bar ([developer_switches.md](../developer_switches.md)). |
| `DACOM.INI`, `dacomsrv.ini` `[Libraries]`, `[System]`, `[Engine]` | game; server | The engine DLLs and the components created from them. `[DACOM] DllPath` is the folder they are loaded from. Libraries built for the original program files cannot be added ([dll_inventory.md](../dll_inventory.md#plugins-and-mods-built-for-the-original)). |
| `decomp_extended.ini` `[Graphics] max_fps` | game | The frame cap (200 frames per second). In single player it is also the rate of the server's steps. |
| `decomp_extended.ini` `[Startup] play_movies`, `[Display] mode`, `[Log] spew_log`, `spew_file`, `spew_to_console` | game | Intro movies, display mode at start, the spew log ([reference](../ini/decomp_extended.md)). |
| `FLServer.exe` `/c`, `/p<port>`, `/l<file>` | server | Take `FLServer.cfg` without the dialog; the port; a log file. |

The server's 30 ticks a second (`s_ServerFramePeriod`, 1/30 s), the 0.2 s cap of a system's step in multiplayer and the run-permission timeouts are fixed in the code.

## Differences from the original

- **Direct3D 9 pipeline.** `RP9.dll` (Direct3D 9) takes the place of `rp8.dll` (which registered as `DirectX8`), keeping the same DACOM interface IIDs and `[RenderPipeline]` section; see [the RP9 guide](#/guide/d3d8-to-d3d9-pipeline-rp9).
- **Shared settings.** `decomp_extended.ini` is read at the start of both programs, before the logs, the window and the engine in the game, and its values are handed to the engine DLLs once they are loaded ([[SendEngineSettings]]). The original has no such file.
- **Defaults at start.** The intro movies are skipped and the game starts in a borderless window; [deviations.md](../deviations.md#defaults-that-differ-from-the-original) lists the keys that restore the original's behaviour.
- **Client instance locking** can be switched off ([deviations.md](../deviations.md#client-single-instance-guard-can-be-switched-off-in-freelancerini)).
- **Dedicated server dependencies.** `dacomsrv.ini` does not list `DebugLib.dll`, which the original's server loads and never uses ([deviations.md](../deviations.md#flserver-debuglibdll-is-not-built-and-not-loaded)).
- **rpclocal's packets** have no field-by-field encoders, because nothing in single player encodes them ([deviations.md](../deviations.md#rpclocal-the-packet-classes-have-no-field-by-field-encode-and-decode)).
- **Mixing modules.** The decomp's modules and the original's cannot be loaded together: export names, ordinals and the layout of standard library objects differ ([dll_inventory.md](../dll_inventory.md#plugins-and-mods-built-for-the-original)).

Startup, frame processing and shutdown follow the original order. Both transports preserve the original packet formats byte for byte, so a decomp client can play on an original server.

## Startup source files

- [[src/Freelancer/Client/Core/Main.cpp]]: [[WinMain]], the settings and logs, the frame loop, the teardown.
- [[src/Freelancer/Client/Core/EngineInit.cpp]]: [[InitializeEngine]].
- [[src/Freelancer/Client/Core/FrameTick.cpp]] and [[src/Freelancer/Client/Core/FrameTimer.cpp]]: the frame function, the frame time and the frame cap.
- [[src/Freelancer/Client/Network/ServerConnect.cpp]]: loading the server module, the local server tick.
- [[src/FLServer/FLServerApp.cpp]]: the server program, its start-up, server and shutdown threads.
- [[src/Engine/DALib/DALib.cpp]], [[src/Engine/DACOM/DACOM.cpp]], [[src/Engine/System/SystemContainer.cpp]]: the engine start-up and the component system.
- [[src/Game/Server/IServerImpl.cpp]] and [[src/Game/Server/Dlls.cpp]]: the server's start-up, step and shutdown; the client module and the controllers.
- [[src/Network/RPCLocal/IServerImpl.cpp]] and [[src/Network/RPCLocal/LocalClientProxy.cpp]]: the single-player transport.
- [[src/Network/RemoteServer/RemoteServerConnection.cpp]] and [[src/Network/RemoteClient/Transport.cpp]]: the two ends of the network transport.
- [[src/Game/Common/Core/CmnMisc.cpp]]: the mode flags and the run-permission events.

## Related pages

- Systems: [Network and the server](#/atlas/network-and-server), [Data files and archetypes](#/atlas/data-files-and-archetypes), [Missions and story](#/atlas/missions-and-story); the module pages of [freelancer.exe](#/module/Freelancer), [FLServer.exe](#/module/FLServer), [dacom](#/module/dacom), [DALib](#/module/DALib), [rpclocal](#/module/rpclocal), [Server](#/module/Server) and [Content](#/module/Content).
- Trails: [Spawning a ship](#/trail/spawning-a-ship), [Firing a gun](#/trail/firing-a-gun), [A mission trigger fires](#/trail/a-mission-trigger-fires).
- Guides: [ship updates on the wire](#/guide/netcode-ship-updates), [who decides what, client or server](#/guide/netcode-authority), [frame rendering and Direct3D 9 translation](#/guide/d3d8-to-d3d9-pipeline-rp9).
- Documents: [dll_inventory.md](../dll_inventory.md), [re/server.md](../re/server.md), [re/rpclocal.md](../re/rpclocal.md), [re/dacom.md](../re/dacom.md), [re/winmain.md](../re/winmain.md), [deviations.md](../deviations.md), [security.md](../security.md).
