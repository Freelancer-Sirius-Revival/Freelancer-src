---
title: Program modules, startup order and IServer/IClient transports
summary: Which DLLs the game and the dedicated server load and how, how DACOM creates engine components, the startup and shutdown order of both programs, and how IServer and IClient calls pass through rpclocal.dll in single player and RemoteServer.dll and RemoteClient.dll in multiplayer.
cover: media/startup-and-module-wiring/cover.svg
schematic: media/startup-and-module-wiring/schematic.svg
tags: [Architecture, Multiplayer]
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

## Scope

This guide documents the modules of `freelancer.exe` and `FLServer.exe`, the order in which both programs load them and initialise, and the two transports between the game and `Server.dll`. It covers the DACOM component manager, [[WinMain]], [[CFLServerApp::InitInstance]], [[Server::IServerImpl]], the single-player transport `rpclocal.dll`, the network transports `remoteserver.dll` and `RemoteClient.dll`, the controllers in `Content.dll` and the startup keys of `freelancer.ini`, `DACOM.INI` and `dacomsrv.ini`.

The game calls [[IServer]] and the server calls [[IClient]] in both modes. In single player the game loads `rpclocal.dll`, which loads `Server.dll` into the game process and passes calls through in-process queues. In multiplayer the game loads `remoteserver.dll` and `FLServer.exe` uses `RemoteClient.dll`, which send the calls over DirectPlay.

[Differences from the original](#/guide/startup-and-module-wiring?section=differences-from-the-original) lists what the decomp changes.

## Executables and DLLs

The names of the network DLLs refer to the other end of the connection: `remoteserver.dll` in the game sends requests to the server, and `RemoteClient.dll` in the dedicated server sends [[IClient]] messages to the game. In single player `rpclocal.dll` handles both directions.

In the table, "import" means the PE import table, so Windows loads the DLL before the entry point runs.

| Module | In `freelancer.exe` | In `FLServer.exe` | What it holds |
|---|---|---|---|
| `dacom.dll` | import | import | Component manager, engine INI parser and `g_Fdump` log hook |
| `DALib.dll` | import | import | Engine startup ([[DALib::Startup]]), DirectPlay 8 client and server, list server wrapper. Imports `zlib.dll`. |
| `Common.dll` | import | import | Objects in space, archetypes, equipment, AI behaviours, physics, the universe, the data loader, the INI reader, the error handler |
| 14 engine DLLs (`ReadFile`, `x86math`, `EngBase`, `system`, `RP9`, `SoundStreamer`, `SoundManager`, `Deformable2`, `Thorn`, `Shading`, `RendComp`, `alchemy`, `ximage`, `flmaterials`) | `DACOM.INI` `[Libraries]` | - | File system, maths, models, rendering, sound, effects, cutscene scripts |
| 8 engine DLLs (`readfile`, `engbase`, `x86math`, `rendcomp`, `system`, `Thorn`, `RP9`, `shading`) | - | `dacomsrv.ini` `[Libraries]` | File system, maths, models, hardpoints and Thorn scripts |
| `Server.dll` | loaded by `rpclocal.dll` in single player | import | Players, star systems, objects, damage, docking, trade, saves and accounts |
| `Content.dll` | loaded by `Server.dll` | loaded by `Server.dll` | Missions, random missions, population, NPC pilots, dock queues, base characters, radio chatter |
| `rpclocal.dll` | `[Freelancer] local_server`, single player | - | The single-player transport between the game and `Server.dll` |
| `remoteserver.dll` | by name, multiplayer | - | Sends `IServer` requests and dispatches incoming `IClient` messages |
| `RemoteClient.dll` | - | import | Sends `IClient` messages and dispatches incoming `IServer` requests |
| `imeui.dll`, `movie.dll` | import | - | Chinese, Japanese and Korean text input, intro movies |
| `resources.dll` and the six DLLs of `[Resources]` | `LoadLibrary` | `LoadLibrary` | Strings, infocards, names, menus |
| `ServerResources.dll` | - | `LoadLibrary` | The server window's menus, dialogs and strings |
| `DecompResources.dll` | `LoadLibraryEx` as data file | `LoadLibraryEx` as data file | The decomp's own texts. Without the file the built-in English texts are used. |
| `gundll.dll` | `LoadLibrary` | `LoadLibrary` | The list server connection |
| `console_client.dll`, `console_server.dll` | `decomp_extended.ini` `[Plugins] game` | - | The single player console, a [plugin](../plugins.md) |
| `flhook_server.dll` | - | `decomp_extended.ini` `[Plugins] server` | FLHook, a [plugin](../plugins.md) |

`freelancer.exe`, `Common.dll`, `Server.dll` and `Content.dll` also import `x86math.dll`. `Server.dll` does not import the transport DLLs or `Content.dll`: it loads `rpclocal.dll`, `RemoteClient.dll` and `Content.dll` by names it gets at runtime. `freelancer.exe` has no import for `Server.dll`. `remoteserver.dll` imports the client object exported by `freelancer.exe`. `Content.dll` and `RemoteClient.dll` import `Server.dll`. [dll_inventory.md](../dll_inventory.md) lists the source folder of each module.

### Client DLL loading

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

### Dedicated server DLL loading

`FLServer.exe` imports both `Server.dll` and `RemoteClient.dll` and passes the path of `RemoteClient.dll` to `Server.dll`, which loads it again by that path to obtain its client interface.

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

Except where the table says otherwise, the caller loads the module by name, looks up an exported getter with `GetProcAddress` and stores the returned interface pointer. [[LoadServerModule]] and [[Server_LoadClientDll]] also look up `GetChatServerInterface` or `GetChatClientInterface` in the same module.

| Getter | Exported by | Called by |
|---|---|---|
| `GetServerInterface` | `Server.dll` (the world), `rpclocal.dll` (single-player transport), `remoteserver.dll` (network) | the game ([[LoadServerModule]]); `rpclocal.dll` for `Server.dll`; `RemoteClient.dll` through its import of `Server.dll` |
| `GetClientInterface` | `freelancer.exe` (the game), `rpclocal.dll` (single-player transport), `RemoteClient.dll` (network) | `Server.dll` ([[Server_LoadClientDll]]); `rpclocal.dll` and `remoteserver.dll` for the game |

`Server.dll` loads the client module named in [[StartupInfo]]. `FLServer.exe` names `RemoteClient.dll`. In single player `rpclocal.dll` saves the game's executable path and replaces it with its own path, so `Server.dll` gets the local client proxy, which loads `freelancer.exe` from the saved path.

:::excerpt Server::IServerImpl::Startup
from: Server_LoadClientDll
to: g_ClientInterface->Startup
caption: Server.dll obtains the client interface before loading data, controllers and world state.
:::

## DACOM component registration and lookup

- **Interface.** A table of functions with a text name such as `1.11_IRenderPipeline8B` or `1.11_ISystemContainer`. Every DACOM object derives from [[IDAComponent]], whose `QueryInterface(name, out)` returns the object's table for that name or an error.
- **Component.** An object that a factory creates. A factory is registered under a component name such as `DirectX9`, `SystemContainer`, `FileSystem` or `Engine`.
- **Component manager.** The single [[ICOManager]] instance, returned by [[DACOM_Acquire]]. It loads libraries, indexes factories by name and creates components.

### Factory selection

1. [[DALib::Startup]] passes `DACOM.INI` (game) or `dacomsrv.ini` (server) to the manager. [[CFCOManager::LoadLibraries]] loads the DLLs in `[Libraries]` from `[DACOM] DllPath` (`.\`, the program folder).
2. Each library registers its factories in its `DllMain`.
3. `CreateInstance` looks up the CRC-32 of the lower-case component name. It tries the matching factories in descending priority until one creates the object. For equal priorities it tries the newest registration first, usually the DLL listed later in `[Libraries]`.
4. The caller gets an interface of the new object with `QueryInterface`.

:::excerpt src/Engine/RP9/RP9.cpp
from: BOOL APIENTRY DllMain
to: DACOM_REGISTER_PRIORITY_LOWER
caption: RP9.dll registers the render pipeline factory as DirectX9. The pipeline itself is created later.
:::

:::excerpt CFCOManager::CreateInstance
from: ComponentRegistry::iterator bucket
to: return result;
caption: Factory lookup by component name
:::

`DALib::Startup` creates two composite components and stores their interfaces in globals such as `DALib::g_Pipeline` and `DALib::g_TextureLib`. `SystemContainer` in `system.dll` creates one child per `[System]` entry ([[CSystemContainer::LoadSystemComponents]]) and forwards `QueryInterface` to each child in turn ([[CSystemContainer::NonDelegatingQueryInterface]]). `Engine` in `EngBase.dll` does the same for `[Engine]` ([[EngBase::CEngineObject::LoadEngineComponents]]).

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
  %% anchor Rp9 -> CDirectX9
  %% anchor Sys -> CSystemContainer::LoadSystemComponents
```

[re/dacom.md](../re/dacom.md) documents registration and lookup in detail, and [cross_dll_protocol.md](../cross_dll_protocol.md) the interface calls between modules.

### Server rendering components

The server loads model geometry and hardpoints for the simulation, so `dacomsrv.ini` requests `DirectX9`, `MaterialLibrary` and `TextureLibrary` in `[System]` and `Animation`, `Hardpoint` and `RenderManager` in `[Engine]`. The server skips the pipeline's `Startup` and `CreateBuffers`, so it creates neither a game window nor a Direct3D device ([RP9 guide](#/guide/d3d8-to-d3d9-pipeline-rp9)).

## Client startup

[[WinMain]] runs these steps in order.

1. **Working directory and instance check.** `WinMain` creates the `FreelancerClient` mutex and switches to the executable's directory. A second client returns unless `[Developer] allow_multiple_instances` is set. When `..\DATA\CHARACTERS\ANIMATIONS\FACIALMALE.ANM` does not exist relative to that directory, the client starts `FLServer.exe` and returns, so a client started outside a complete installation opens the server window.
2. **EULA and error handlers.** The decomp checks for the original `resources.dll`, which supplies the interface text, and returns with a message naming the file when it is missing. The client then calls `EBUEula.dll`, installs the DALib error and warning callbacks, initialises COM, registers shutdown with `atexit` and loads `resources.dll`.
3. **Configuration and logs.** After the command line, [[DisplaySettings::LoadStartupConfig]] reads the data path from `freelancer.ini` and [[DecompExtended::LoadAtStart]] reads `decomp_extended.ini`. [[ErrorHandler::Activate]] creates the log channels of `freelancer.ini` `[Error]` (in the decomp's `freelancer.ini`: `freelancer_messages.log` and message boxes for errors and asserts) and replaces the function pointer `g_Fdump` exported by `dacom.dll`, and [[OpenSpewLog]] opens `FLSpew.txt` in the user's local application data. From here on, calls through `g_Fdump` reach these channels. `LoadDeveloperSwitches` then reads `[Developer]`, and [[CLoginMgr::LoadConfig]] reads `[Freelancer] local_server`, `[ListServer]` and `[Login]`.
4. **Game window.** The client registers the `Freelancer` window class and calls [[CreateGameWindow]], because sound initialisation needs the window handle. [[InitializeEngine]] then runs steps 5 to 7.
5. **Engine components.** [[DALib::Startup]] reads `DACOM.INI`, loads the libraries and initialises the system container, sound device and `Engine` component. [[SendEngineSettings]] passes the decomp settings to the loaded DLLs, and [[DALib::OpenData]] creates the `FileSystem` component from `ReadFile.dll` at the data path. `InitializeEngine` then checks for the filesystem, hardpoints, renderer, texture and material libraries, vertex buffers, material batcher and Alchemy. A missing Alchemy component is logged as an error and startup continues. Any other missing component is logged through `g_Fdump` and stops startup.
6. **Graphics device and intro.** [[StartupRenderPipeline]] starts the pipeline. After the saved mode check in `PerfOptions.ini` and any low-hardware warning, [[SelectStartRenderMode]] creates the Direct3D 9 device with the display mode of the command line, the player's choice in `PerfOptions.ini` or `[Display] mode`, in this order. [[PlayStartupMovies]] plays the intro only with `[Startup] play_movies = true`, and the startup image and loading screen follow.
7. **Data and UI.** `CreateID("Freelancer")` initialises ID generation. [[DataConfig::Startup]] reads every `[Data]` entry in `freelancer.ini` and the AI state graph ([data files and archetypes](#/atlas/data-files-and-archetypes)), and [[LoadClientINIData]] reads the client entries and loads the six DLLs in `[Resources]`. The client then sets up the window manager and UI sounds, calls `PreInit` for the main menu, base, space and mission briefing states, and initialises fonts, chat and tooltips.
8. **Plugins and initial client state.** `ClientPluginsAttach` loads the plugins of `[Plugins] game`. [[ComputeInitialEnvironment]] selects the main menu or a saved game specified in `[Login]` before the frame loop starts.

:::excerpt WinMain
from: if \(InitializeEngine
to: TickClientFrame\(deltaSeconds\)
caption: WinMain startup sequence and client frame loop
:::

The client loads `Server.dll` only when it starts a single-player game. [[MenuNavState::StartSinglePlayer]] sets the session mode and calls [[ConnectToServer]], which calls [[StartServer]]; multiplayer uses the same connection function. `StartServer` loads the DLL named by `[Freelancer] local_server` in single player and `remoteserver.dll` in multiplayer. Loading a single-player save restarts the local server ([[ShutdownServerConnection]], then [[ConnectAndLogin]]).

:::excerpt StartServer
from: if \(SinglePlayer\(\)\)
to: SetMultiPlayer\(true\)
caption: Server module selection at connection time
:::

Inside the game process, `Server.dll` loads the client module and calls [[DataConfig::Startup]], which only increments its reference count because the game has already loaded the data. The server then loads `[Freelancer] initial_world`, the controllers in `[Initial SP DLLs]`, bases and players.

## Dedicated server startup

[[CFLServerApp::InitInstance]] runs on the main thread. A separate thread initialises the world, so the server window keeps processing messages.

1. **Server licence and window.** The app displays the EULA and registers the DALib warning callback. The decomp checks for the original `ServerResources.dll` and `resources.dll`. The app loads `ServerResources.dll` for menus and dialogs, and [[SetIsMPServer]] marks the process as a multiplayer server. It loads `RICHED20.DLL` for the console and `resources.dll`, installs the crash handler and creates the window with its two views.
2. **Server configuration files.** [[ServerControl]] uses `freelancer.ini` beside the executable and selects `RemoteClient.dll` as the client module.
3. **Headless DACOM startup.** [[DALib::Startup]] uses `DACOMsrv.ini` without a game window.
4. **Server data and resources.** [[CFLServerApp::ReadFreelancerINI]] reads `freelancer.ini` and then `SrvLocal-freelancer.ini` in the same folder. `[Freelancer] data path` selects the filesystem root, `AppGUID` and `[ListServer]` configure the list server, and `[Resources]` lists the resource DLLs. The server then reads `decomp_extended.ini`.
5. **FLServer.cfg options.** The dialog saves the server name, description, password, player limit and PvP setting. The `/c` option loads the saved configuration without opening the dialog.
6. **Server world.** [[StartupThreadProc]] calls `Startup` in `Server.dll`, which loads `RemoteClient.dll`, data, the plugins of `[Plugins] server`, world settings, the `[Initial MP DLLs]` controllers, saved world state, bases and players. Finally, `Startup` in `RemoteClient.dll` hosts the DirectPlay session.
7. **Worker threads.** [[CFLServerApp::OnServerStartupFinished]] starts [[ServerThreadProc]] and, with list server reporting enabled, the list server thread. It passes the session name, password and host enumeration response to `RemoteClient.dll`.

[[ServerLogf]] writes to the console view and, with `/l<file>`, to a file ([FLServer configuration and logs](../re/server.md#flserverexe)).

:::media media/startup-and-module-wiring/server_window_pair.png
caption: FLServer's window with one player in space. Left, View > Status Summary: the session name, the statistics and the average tick time over 64 ticks; the load bar spans 66 ms, green up to 33 ms, yellow up to 49 ms and red above. Right, View > Console: startup and login lines, and in the status bar the traffic panes of [Developer] server_traffic_panes.
alt: Two captures of the same server window side by side; left the dark blue summary form with the FREELANCER banner, the server name fl_probe, a statistics list and a green load bar at 4 msec; right the console with green log lines; numbered yellow frames 1 to 6 mark the parts named in the legend
symbols: [CFLServerApp::InitInstance, ServerThreadProc, ServerLogf]
recipe: tools/harnesses/fl_probe/scenarios/scene_two_programs.ini
:::

## Local and network transports

The game holds one [[IServer]] pointer. Its methods include `Startup`, `Update`, `ElapseTime`, `Shutdown` and requests such as `FireWeapon`, `GFGoodBuy` and `Login`. The server holds one [[IClient]] pointer, whose methods include `SendCommonFireWeapon` and `SendServerCreateShip`. Both sides make the same calls with either transport. The [network and server subject page](#/atlas/network-and-server) lists the entry points and source folders of `Server.dll` and the transport modules.

| Interface | Implementation | Single-player proxy | Multiplayer proxy |
|---|---|---|---|
| `IServer` | [[Server::IServerImpl]] in `Server.dll` | [[rpclocal::IServerImpl]] in `rpclocal.dll`, in the game's process | [[CRemoteServerImpl]] in `remoteserver.dll`, in the game's process |
| `IClient` | [[IClientImpl]] in `freelancer.exe` | [[CLocalClientProxy]] in `rpclocal.dll`, in the game's process | [[CClientImpl]] in `RemoteClient.dll`, in the server's process |

Both proxies use the same packet numbers and channels: channel 1 for messages valid in either direction, channel 2 for server messages and channel 3 for client messages ([packets](../re/server.md#packets)).

- **Single player.** Most requests enter a queue as packet pointers. [[rpclocal::IServerImpl::Update]] first delivers the queued replies to [[IClientImpl]], then [[RPCClientPump]] delivers the queued requests to `Server.dll`. A request queued before `Update` therefore reaches the server in the same frame, and its reply reaches the game in the next frame's `Update`. `Startup`, `Connect`, `DisConnect`, `Shutdown` and `ElapseTime` call `Server.dll` directly.
- **Multiplayer.** [[CRemoteServerImpl::PushToServer]] encodes each request and sends it at once and uncompressed through DALib's DirectPlay client. On the next server tick, [[HandleClientPacket]] dispatches the matching `IServer` call. [[CClientImpl::PushToClient]] encodes the reply and queues it; [DALib sends the queue in compressed blocks](../re/server.md#sending-on-the-server). On the next client frame, [[CRemoteServerImpl::DecodeReceivedPackets]] decodes it and calls [[IClientImpl]]. [Server security](../security.md) documents the checks that `FLServer.exe` applies to these packets.

The diagram shows two independent calls: a weapon fire request from the game to the server, and a ship creation message from the server to the game.

```mermaid
flowchart TB
  Fire["Client fires gun<br/>CCliLauncherFX::FireBarrelAim"]
  subgraph SPpath["Single player (in-process)"]
    SPs["rpclocal IServerImpl::FireWeapon<br/>queue packet"] --> SPq["CLocalClientProxy::Update -> RPCDispatchToServer"]
  end
  subgraph MPpath["Multiplayer (two processes)"]
    MPs["RemoteServer IServerImpl::FireWeapon"] --> MPw["PushToServer: encode + DirectPlay"]
    MPw --> MPr["CClientImpl::Update -> HandleClientPacket"]
  end
  Srv["Server.dll IServerImpl::FireWeapon"]
  Fire --> SPs
  Fire --> MPs
  SPq --> Srv
  MPr --> Srv
  Back["Server.dll calls IClient::SendServerCreateShip"]
  Back --> SPb["rpclocal CLocalClientProxy<br/>queue -> rpclocal IServerImpl::Update"]
  Back --> MPb["RemoteClient CClientImpl<br/>encode -> RemoteServer DecodeReceivedPackets"]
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

:::excerpt rpclocal::IServerImpl::Update
caption: rpclocal delivers packets to the game first and then to Server.dll.
:::

:::excerpt CRemoteServerImpl::Update
caption: RemoteServer dispatches incoming DirectPlay messages between the two run-permission calls.
:::

`Server.dll` checks [[SinglePlayer]] to select controllers and physics. In single player it loads `[Initial SP DLLs]`, skips the saved world state and leaves physics and projectile creation to the client. The client's wrappers share the server's objects in `Common.dll` ([ship updates](#/guide/netcode-ship-updates?section=single-player)).

In multiplayer the server advances each occupied system in steps of at most 0.2 s, and [physics steps](#/guide/game-loop?section=ship-updates-and-physics) within a step last at most 99.9 ms. [Multiplayer authority](#/guide/netcode-authority) lists which decisions each side makes.

## Mission and population controllers

[[Server_ControllerDispatch]] sends events such as ship destruction and base entry to `IDLL::HandleMessage` of each controller in `Content.dll`. A controller calls `pub::` functions in `Server.dll`, for example to spawn a ship. The [mission trigger trail](#/trail/a-mission-trigger-fires) follows one such exchange, and the [missions and story subject page](#/atlas/missions-and-story) lists the mission controller classes.

[[Server_LoadInitialDlls]] reads one `DLL = <file>, <controller>, <priority>` line per controller from `[Initial SP DLLs]` in single player or `[Initial MP DLLs]` in multiplayer. Broadcast events reach the controllers in priority order, `HIGHEST` first. The section in the decomp's `freelancer.ini` (the original sets `path = ..\dlls\bin`, the folder of its `content.dll`):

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

`[Initial MP DLLs]` omits `StoryLauncher`, so only single player runs story missions. [[CreateInstance]] in `Content.dll` does not know the names `AISandbox` and `TestAutomation`, so those two lines create no controller. The [spawning trail](#/trail/spawning-a-ship) traces `SpacePop` from an encounter to a ship on screen.

## Client and server timing

[[WinMain]] calls [[TickClientFrame]] once per frame. `TickClientFrame` calls [[TickLocalServer]], which calls `Update` and `ElapseTime` on the loaded `IServer`: in single player `rpclocal.dll` passes both to `Server.dll`, in multiplayer `remoteserver.dll` dispatches received messages in `Update` and ignores `ElapseTime`. [[ServerThreadProc]] in `FLServer.exe` runs its own loop at a target of 30 ticks per second. [Client frame and server tick order](#/guide/game-loop) documents one frame on both paths, including physics, sound and presentation.

When both programs run in the same Windows session, `Common.dll` coordinates them through the events `MicrosoftFreelancerClientCanRunEvent` and `MicrosoftFreelancerServerCanRunEvent`. After processing network messages, the client waits up to 5 s for the server tick to finish. Before each tick, the server waits up to 500 ms for the client to process messages. With the programs on separate machines, or in single player, the events stay set and neither side waits.

## Shutdown

When the player quits, [[TickClientFrame]] closes the current client state and posts a quit message, [[PumpMessages]] returns false and [[WinMain]] returns. The `atexit` handler [[ClientAtExitTeardown]] then runs these steps:

1. Release the loading screen, then close the client state if one is still open.
2. [[ShutdownServerConnection]] logs out, calls `IServer::Shutdown` and releases the server DLL. In single player, `Server.dll` logs out the player, destroys the `Content.dll` controllers, releases its data and is unloaded together with `rpclocal.dll`.
3. Release the login manager and `gundll.dll`, then the client states, UI, sounds and effects. [[DataConfig::Shutdown]] frees the game data when the reference count reaches zero.
4. Release the render manager. [[DALib::CloseData]] and [[DALib::Shutdown]] release the engine components, the render pipeline last, then shut down the component manager.
5. Release `resources.dll`, the error handler and COM.

When the server window closes or Windows ends the session ([GA-235](../retail_bugs_fixed.md#ga-235)), [[CMainFrame::OnClose]] waits for startup to finish and calls [[CFLServerApp::BeginShutdown]]. The server thread stops after its current tick; the window terminates it after 60 s (600 checks at 100 ms). The list server thread stops next.

A shutdown thread then calls `Shutdown` in `Server.dll` while a wait dialog is open. The server logs out every player, which saves the multiplayer characters, destroys the controllers, releases the data and shuts down `RemoteClient.dll`. [[CFLServerApp::ExitInstance]] then closes the filesystem and shuts down the engine.

## Startup configuration

| File and key | Read by | Effect |
|---|---|---|
| `freelancer.ini` `[Freelancer] data path` | game, server | The data folder (stock `..\DATA`). |
| `freelancer.ini` `[Freelancer] local_server` | game | The single-player transport DLL (stock `rpclocal.dll`, at most 31 characters). |
| `freelancer.ini` `[Initial SP DLLs]`, `[Initial MP DLLs]` | `Server.dll` | `path` is the controller folder. Each `DLL = file, name, priority` line creates one controller. Priorities, in order: `HIGHEST`, `ABOVE_NORMAL`, `NORMAL`, `BELOW_NORMAL`, `LOWEST`; an unknown priority keeps that of the line before (`HIGHEST` for the first line). The loader logs a missing file and skips the line. |
| `freelancer.ini` `[Resources]` | game, server | The resource DLLs for strings, names and infocards. |
| `freelancer.ini` `[Data]` | game, server | Files for [[DataConfig::Startup]]. `decomp_extended = <file>` selects a different settings file. |
| `freelancer.ini` `[Error]` | game | The game's log channels. |
| `freelancer.ini` `[Developer] allow_multiple_instances`, `server_traffic_panes` | game, server | [Developer switches](../developer_switches.md) for running several clients and for the traffic panes in the server's status bar. |
| `DACOM.INI`, `dacomsrv.ini` `[Libraries]`, `[System]`, `[Engine]` | game, server | The engine DLLs and the components created from them. `[DACOM] DllPath` is the folder they are loaded from. Libraries built for the original program files cannot be added ([dll_inventory.md](../dll_inventory.md#plugins-and-mods-built-for-the-original)). |
| `decomp_extended.ini` `[Graphics] max_fps` | game | The client frame cap, default 200 fps. In single player it also limits the local server update rate. |
| `decomp_extended.ini` `[Startup] play_movies`, `[Display] mode`, `[Log] spew_log`, `spew_file`, `spew_to_console` | game | Intro movies, display mode at start, the spew log ([reference](../ini/decomp_extended.md)). |
| `decomp_extended.ini` `[Plugins] game`, `server` | game, server | The [plugins](../plugins.md) of the game and of the dedicated server, in load order. An empty value loads none. |
| `FLServer.exe` `/c`, `/p<port>`, `/l<file>` | server | `/c` skips the options dialog, `/p` sets the port and `/l` writes the console log to a file. |

The server's 30 ticks a second (`SERVER_FRAME_PERIOD`, 1/30 s), the 0.2 s cap of a system's step in multiplayer and the run-permission timeouts are constants in the code.

## Differences from the original

- **Rendering.** [RP9](#/guide/d3d8-to-d3d9-pipeline-rp9) replaces `rp8.dll` and registers as `DirectX9`. It keeps the original DACOM interface IDs and `[RenderPipeline]` section.
- **Startup options.** Both programs read `decomp_extended.ini`. The client skips intro movies and starts in a borderless window by default ([settings for the original behaviour](../deviations.md#defaults-that-differ-from-the-original), [running several clients](../developer_switches.md)).
- **Compatibility.** A decomp client can join an original server over DirectPlay. Within one process the executable and DLLs must come from the same build, because [export names, ordinals and object layouts differ](../dll_inventory.md#plugins-and-mods-built-for-the-original).
