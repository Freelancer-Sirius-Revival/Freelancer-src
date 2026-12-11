---
title: Two programs, one codebase
summary: How freelancer.exe and FLServer.exe are put together at run time, the DLLs each loads, the DACOM component system, the start-up order of both programs, how single player and multiplayer run the same server behind IServer and IClient, the frame and the server tick, and shutdown.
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

## In brief

Freelancer consists of two programs. `freelancer.exe` is the game: menus, bases, flight, sound and drawing. `FLServer.exe` is the dedicated multiplayer server: a window with a log and a load display, and a thread behind it that runs the world 30 times a second. The engine is a set of DLLs that the component manager DACOM loads from a list in an ini file; the runtime that both sides share is `Common.dll`; the world is `Server.dll`; the missions, the traffic in space and the people in the bases are `Content.dll`, which `Server.dll` loads as a plug-in.

The game never calls `Server.dll` by name. It calls the interface [[IServer]], and the server answers through the interface [[IClient]]. In single player the game loads `rpclocal.dll`, which loads `Server.dll` into the game's own process and hands every call to the other side within the frame. In multiplayer the game loads `RemoteServer.dll`, which turns every call into a packet; DirectPlay carries the packet to `FLServer.exe`, where `RemoteClient.dll` turns it back into the same call on the same `Server.dll`. The code of the world is the same in both modes. Only the DLL between the two interfaces changes.

:::media media/startup-and-module-wiring/two_programs.png
caption: A multiplayer game on one machine: the game in space near Planet Manhattan (left) and the dedicated server's window in its console view (right), about 11 s after the launch. The game reaches the server through RemoteServer.dll and DirectPlay at 127.0.0.1; the server's console ends with the start-up lines and the player's login
alt: Left a chase view of a ship in space with the game's HUD, labelled freelancer.exe; right FLServer's console window full of green log lines, labelled FLServer.exe; between them a double-headed arrow labelled with the IServer and IClient calls that travel as packets
symbols: [IServer, IClient, CRemoteServerImpl]
recipe: tools/harnesses/fl_probe/scenarios/scene_two_programs.ini
:::

## The two programs and their modules

Each program finds its modules in three ways: through its import table when it starts, by name from a settings file, and as DACOM components from the engine's library list. The table lists every module of the two programs and how each one comes into the process.

| Module | In `freelancer.exe` | In `FLServer.exe` | What it holds |
|---|---|---|---|
| `dacom.dll` | import | import | The component manager, the engine's ini parser, the `FDUMP` log hook |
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

The imports come from the PE headers of the built files in `bin\`. `Server.dll` imports only `Common.dll`, `dacom.dll` and `DALib.dll`; it has no import of `rpclocal.dll`, `RemoteClient.dll` or `Content.dll` and reaches each of them by a name it reads at run time. `freelancer.exe` has no import of `Server.dll`. `RemoteServer.dll` imports one name from `freelancer.exe` itself: the game's exported client object. [dll_inventory.md](../dll_inventory.md) gives each module's source folder.

The game's map: the left half is there from the start, the right half comes with the first game the player starts or joins.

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

The server's map: `Server.dll` and `RemoteClient.dll` are in its import table, so they are in the process before the first line of `FLServer.exe` runs; the engine DLLs, the resource DLLs, `Content.dll` and `gundll.dll` come during the start-up.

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

## The getters that connect the halves

Four DLLs and the game connect through two C functions with fixed names. A module that offers the server exports `GetServerInterface`; a module that offers the client exports `GetClientInterface`. The caller loads the DLL by name, looks the getter up with `GetProcAddress` and keeps the pointer it returns.

| Getter | Exported by | Called by |
|---|---|---|
| `GetServerInterface` | `Server.dll` (the world), `rpclocal.dll` (single-player transport), `RemoteServer.dll` (network) | the game ([[LoadServerModule]]); `rpclocal.dll` for `Server.dll` |
| `GetClientInterface` | `freelancer.exe` (the game), `rpclocal.dll` (single-player transport), `RemoteClient.dll` (network) | `Server.dll` ([[Server_LoadClientDll]]); `rpclocal.dll` and `RemoteServer.dll` for the game |

`Server.dll` loads as its client the module that the module path of the [[StartupInfo]] record names, which its `Startup` receives. `FLServer.exe` puts `RemoteClient.dll` there. In single player `rpclocal.dll` puts its own path there, so `Server.dll` gets `rpclocal.dll`'s client proxy, and the proxy in turn loads the path of the program that started it, `freelancer.exe`:

:::excerpt Server::IServerImpl::Startup
from: Server_LoadClientDll
to: g_ClientInterface->Startup
caption: Server.dll's start-up loads the client module first, then the data, the controllers and the world
:::

## DACOM: components and interfaces

The engine is built on DACOM, the component system of `dacom.dll`. Three terms describe it.

- **Interface.** A table of functions with a text name such as `1.11_IRenderPipeline8B` or `1.11_ISystemContainer`. Every object of the system derives from [[IDAComponent]], whose `QueryInterface(name, out)` returns the object's table for that name or an error.
- **Component.** An object that a factory creates. A factory is registered under a component name such as `DirectX9`, `SystemContainer`, `FileSystem` or `Engine`.
- **Component manager.** The one [[ICOManager]] that [[DACOM_Acquire]] returns. It loads the libraries, keeps the factories by name and creates components.

A component is found in four steps:

1. [[DALib::Startup]] hands the ini file to the manager: `DACOM.INI` in the game, `dacomsrv.ini` in the server. [[CFCOManager::LoadLibraries]] loads each DLL of `[Libraries]` from the folder of `[DACOM] DllPath` (`.\`, the program folder).
2. Each library registers its factories in its `DllMain`.
3. `CreateInstance` with a component name looks the name up (a CRC-32 of the lower-case name) and asks the factories under it, highest priority first, until one creates the object. Among equal priorities the most recent registration comes first.
4. The caller asks the new object for the interface it wants with `QueryInterface`.

`RP9.dll` registers its render pipeline factory under `DirectX9` when it loads:

:::excerpt src/Engine/RP9/RP9.cpp
from: BOOL APIENTRY DllMain
to: g_Factory->Release
caption: A library registers its factory with the component manager when it loads
:::

The manager creates a component by asking every factory under its name:

:::excerpt CFCOManager::CreateInstance
from: ComponentRegistry::iterator bucket
to: return result;
caption: The component manager asks every factory registered under a name until one answers
:::

`DALib::Startup` creates two composite components and keeps the interfaces it needs in globals such as `DALib::g_Pipeline` and `DALib::g_TextureLib`, which the rest of the code uses. The `SystemContainer` of `system.dll` creates one child per line of `[System]` ([[CSystemContainer::LoadSystemComponents]]) and answers a `QueryInterface` by asking each child in turn ([[CSystemContainer::NonDelegatingQueryInterface]]). The `Engine` component of `EngBase.dll` does the same for `[Engine]` ([[EngBase::CEngineObject::LoadEngineComponents]]).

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

Two consequences for a modder. The ini files decide which DLL answers a name: a library later in `[Libraries]` that registers a factory under the same name at the same priority comes first. And a component that no line asks for is never created, even when its library is loaded. The engine parts of the server are the same DLLs as the game's; `dacomsrv.ini` lists fewer of them and asks only for `DirectX9`, `MaterialLibrary` and `TextureLibrary` in `[System]` and `Animation`, `Hardpoint` and `RenderManager` in `[Engine]`. The server calls neither `Startup` nor `CreateBuffers` of the render pipeline, so it opens no window and no Direct3D device ([the RP9 guide](#/guide/d3d8-to-d3d9-pipeline-rp9)). [re/dacom.md](../re/dacom.md) and [re/system.md](../re/system.md) describe the records and the rules in full; [cross_dll_protocol.md](../cross_dll_protocol.md) says how code in one module declares and calls an interface of another.

## Start-up of the game

[[WinMain]] and [[InitializeEngine]] run the start-up in one fixed order. Each step needs what the steps before it set up.

1. **The program folder.** `WinMain` creates the mutex `FreelancerClient` and changes the current folder to the folder of the EXE. Every relative path from here on starts there: `DACOM.INI`, `[DACOM] DllPath = .\` and the data path `..\DATA`. When `..\DATA\CHARACTERS\ANIMATIONS\FACIALMALE.ANM` is missing, the game starts `FLServer.exe` and exits. A second game exits unless `[Developer] allow_multiple_instances` is set.
2. **The licence and the error callbacks.** The EULA dialog of `EBUEula.dll`; the fatal-error and warning functions that DALib calls; COM; `atexit` registers the shutdown; `resources.dll` is loaded.
3. **The settings.** The command line, then `freelancer.ini` with the data path ([[DisplaySettings::LoadStartupConfig]]), then `decomp_extended.ini` ([[DecompExtended::LoadAtStart]]), so that every later step sees the decomp's settings.
4. **The logs.** [[ErrorHandler::Activate]] creates the log channels of `freelancer.ini` `[Error]` (in the stock file `freelancer_messages.log` and message boxes for errors and asserts) and installs them as the `FDUMP` hook of `dacom.dll`; [[OpenSpewLog]] opens `FLSpew.txt` in the user's local application data. From here on the `FDUMP` lines of every module go to these channels.
5. **The login settings.** [[CLoginMgr::LoadConfig]] reads `[Freelancer] local_server`, `[ListServer]` and `[Login]`.
6. **The window.** The window class `Freelancer` and [[CreateGameWindow]]. The window has to exist before the engine, because the sound device starts with its handle.
7. **The engine.** [[DALib::Startup]] with the window: `DACOM.INI`, the libraries, the system container, the sound device, the `Engine` component. [[SendEngineSettings]] then hands the decomp's settings to the engine DLLs, which are loaded now.
8. **The data folder.** [[DALib::OpenData]] creates the `FileSystem` component of `ReadFile.dll` on the data path. `InitializeEngine` checks that the file system and seven components are there (hardpoints, renderer, texture library, material library, vertex buffers, material batcher, and Alchemy, whose absence is only reported) and stops with an `FDUMP` error otherwise.
9. **The device.** [[StartupRenderPipeline]] starts the render pipeline; `PerfOptions.ini` gives the saved display mode; the low-machine warning may ask the player to confirm; [[SelectStartRenderMode]] creates the Direct3D 9 device in the mode of `[Display] mode` or the command line.
10. **The pictures.** The intro movies ([[PlayStartupMovies]], off unless `[Startup] play_movies = true`), the start-up picture, the loading screen.
11. **The game data.** `CreateID("Freelancer")` starts the id maker; [[DataConfig::Startup]] reads every `[Data]` line of `freelancer.ini` (universe, archetypes, equipment, loadouts, effects and the rest) and the AI state graph; [[LoadClientINIData]] reads the client's own data lines and loads the six resource DLLs of `[Resources]`.
12. **The interface.** The window manager of the interface, the interface sounds, the `PreInit` of the four client states (main menu, base, space, mission briefing), fonts, chat and tooltips.
13. **The first state and the loop.** The main menu, or with `[Login]` a direct login into a saved game ([[ComputeInitialEnvironment]]), then the frame loop.

:::excerpt WinMain
from: if \(InitializeEngine
to: TickClientFrame\(deltaSeconds\)
caption: The end of WinMain: the engine, the first client state and the frame loop
:::

`Server.dll` is not part of this order. It is loaded when the player starts a game: [[MenuNavState::StartSinglePlayer]] marks the session as single player and calls [[ConnectToServer]], which calls [[StartServer]]. Joining a multiplayer server goes through the same function. Loading a saved game in single player shuts the local server down and starts it again ([[ShutdownServerConnection]], then [[ConnectAndLogin]]).

:::excerpt StartServer
from: if \(SinglePlayer\(\)\)
to: SetMultiPlayer\(true\)
caption: The game chooses its server module once per connection
:::

`Server.dll` then runs its own start-up inside the game's process: the client module, [[DataConfig::Startup]] (counted: the data the game loaded stays and the call only raises the count), the world settings of `[Freelancer] initial_world`, the controllers of `[Initial SP DLLs]`, the bases and the players. The game's start-up order is also listed in [re/winmain.md](../re/winmain.md).

## Start-up of the server

[[CFLServerApp::InitInstance]] runs on the program's main thread; the long part, the start of the world, runs on a thread of its own so that the window stays responsive.

1. **The licence and the window.** The EULA dialog; the warning callback for DALib; `ServerResources.dll` as the source of menus and dialogs; [[SetIsMPServer]] marks the process as a multiplayer server; `RICHED20.DLL` for the console; `resources.dll`; the crash handler; the frame window with its two views.
2. **The settings.** The `freelancer.ini` beside the EXE becomes the ini path, `RemoteClient.dll` the client module ([[ServerControl]]).
3. **The engine.** [[DALib::Startup]] without a window and with `DACOMsrv.ini`.
4. **The data folder and the resources.** [[CFLServerApp::ReadFreelancerINI]] reads `freelancer.ini` and then `SrvLocal-freelancer.ini` beside it: `[Freelancer] data path` opens the file system, `AppGUID` and `[ListServer]` go to the list server settings, `[Resources]` loads the resource DLLs. Then `decomp_extended.ini`.
5. **The configuration dialog.** Name, description, password, players, PvP; saved as `FLServer.cfg`. With `/c` on the command line the saved file is taken without the dialog.
6. **The world.** [[StartupThreadProc]] calls `Startup` of `Server.dll`: the client module `RemoteClient.dll`, the data, the world settings, the controllers of `[Initial MP DLLs]`, the saved world state, the bases, the players. Its last step, `Startup` of `RemoteClient.dll`, starts hosting the DirectPlay session.
7. **The threads.** When the start-up thread has finished, [[CFLServerApp::OnServerStartupFinished]] starts the server thread ([[ServerThreadProc]]) and, when the server reports to a list server, the list server thread; it hands the session name, the password and the answer to host enumeration to `RemoteClient.dll`.

The two orders side by side. The step numbers of the lists above are in brackets.

```mermaid
flowchart TB
  subgraph Game["freelancer.exe"]
    direction TB
    G1["program folder, mutex, DATA check (1)"] --> G2["EULA, error callbacks, resources.dll (2)"]
    G2 --> G3["freelancer.ini, decomp_extended.ini (3)"]
    G3 --> G4["[Error] logs, FLSpew.txt (4, 5)"]
    G4 --> G5["window (6)"]
    G5 --> G6["DALib::Startup with DACOM.INI (7)"]
    G6 --> G7["file system on ..\DATA (8)"]
    G7 --> G8["render device (9)"]
    G8 --> G9["movies, loading screen (10)"]
    G9 --> G10["DataConfig::Startup, [Resources] (11)"]
    G10 --> G11["interface, client states (12)"]
    G11 --> G12["main menu, frame loop (13)"]
    G12 -.-> G13["first game: StartServer<br/>rpclocal.dll, Server.dll, Content.dll"]
  end
  subgraph Server["FLServer.exe"]
    direction TB
    S1["EULA, ServerResources.dll, window (1)"] --> S2["ini path, client module RemoteClient.dll (2)"]
    S2 --> S3["DALib::Startup with dacomsrv.ini (3)"]
    S3 --> S4["data path, [Resources], decomp_extended.ini (4)"]
    S4 --> S5["configuration dialog or /c (5)"]
    S5 --> S6["start-up thread: Server.dll Startup<br/>data, Content.dll, world, hosting (6)"]
    S6 --> S7["server thread at 30 ticks per second (7)"]
  end
  %% anchor G1 -> WinMain
  %% anchor G3 -> DecompExtended::LoadAtStart
  %% anchor G4 -> ErrorHandler::Activate
  %% anchor G5 -> CreateGameWindow
  %% anchor G6 -> DALib::Startup
  %% anchor G7 -> DALib::OpenData
  %% anchor G8 -> SelectStartRenderMode
  %% anchor G9 -> PlayStartupMovies
  %% anchor G10 -> DataConfig::Startup
  %% anchor G11 -> InitializeEngine
  %% anchor G12 -> TickClientFrame
  %% anchor G13 -> StartServer
  %% anchor S1 -> CFLServerApp::InitInstance
  %% anchor S2 -> ServerControl
  %% anchor S3 -> DALib::Startup
  %% anchor S4 -> CFLServerApp::ReadFreelancerINI
  %% anchor S6 -> StartupThreadProc
  %% anchor S7 -> ServerThreadProc
```

The server logs through its own function [[ServerLogf]] into the console view and, with `/l<file>`, into a file; the game logs through `FDUMP` into the channels of `[Error]` and `FLSpew.txt`. [re/server.md](../re/server.md#flserverexe) describes the server's threads, its configuration file and its log in detail.

:::media media/startup-and-module-wiring/server_window_pair.png
caption: FLServer's window with one player in space, about 15 s after the launch. The summary view (View > Status Summary) shows the session name, the server load (the average time of a server tick over the last 64 ticks; the bar runs to 66 ms, green up to 33 ms, yellow up to 49 ms, red above) and the statistics. The console view (View > Console) shows the end of the start-up order, the player's login and the status bar with the traffic panes of [Developer] server_traffic_panes
alt: Two captures of the same server window side by side; left the dark blue summary form with the FREELANCER banner, the server name fl_probe, a statistics list and a green load bar at 9 msec; right the console with green log lines; numbered yellow frames 1 to 6 mark the parts named in the legend
symbols: [CFLServerApp::InitInstance, ServerThreadProc, ServerLogf]
recipe: tools/harnesses/fl_probe/scenarios/scene_two_programs.ini
:::

## One server, two transports

Two interfaces connect the game and the world. The game calls [[IServer]] (92 methods: `Startup`, `Update`, `ElapseTime`, `Shutdown` and one per request, such as `FireWeapon`, `GFGoodBuy` or `Login`); the server calls [[IClient]] (126 methods, one per kind of message, such as `SendCommonFireWeapon` or `SendServerCreateShip`). Each side holds one pointer to the other side's interface and does not know what is behind it.

| Interface | The real one | Single-player stand-in | Multiplayer stand-in |
|---|---|---|---|
| `IServer` | [[Server::IServerImpl]] in `Server.dll` | [[rpclocal::IServerImpl]] in `rpclocal.dll`, in the game's process | [[CRemoteServerImpl]] in `RemoteServer.dll`, in the game's process |
| `IClient` | [[IClientImpl]] in `freelancer.exe` | [[CLocalClientProxy]] in `rpclocal.dll`, in the game's process | [[CClientImpl]] in `RemoteClient.dll`, in the server's process |

Both stand-ins turn a call into a packet with the same channel and the same packet number: channel 1 for messages that go both ways, 2 for the server's, 3 for the client's ([re/rpclocal.md](../re/rpclocal.md)). The difference is the way the packet travels.

- **Single player.** A call of the game creates a packet and puts a pointer to it into a queue in memory; nothing is encoded. Once per frame the game calls `Update` of its `IServer`, and [[rpclocal::IServerImpl::Update]] delivers both queues: the server's packets to the game's [[IClientImpl]], then (through [[CLocalClientProxy::Update]]) the game's packets to `Server.dll`. A call of the game therefore reaches the server in the next frame, and the server's answer reaches the game one frame later.
- **Multiplayer.** A call of the game creates a packet, encodes it into bytes and sends it at once through DALib's DirectPlay client, which compresses it with zlib ([[CRemoteServerImpl::PushToServer]]). On the server, the next tick's `Update` takes the received messages from DirectPlay and turns each into the matching `IServer` call ([[HandleClientPacket]]). The way back is the mirror image: [[CClientImpl::PushToClient]] encodes and sends, and the game's next frame decodes and calls [[IClientImpl]] ([[CRemoteServerImpl::DecodeReceivedPackets]]).

One shot of the player's gun, and the creation of a ship the server sends back, in both modes:

```mermaid
flowchart LR
  Fire["the game fires a gun<br/>CCliLauncherFX::FireBarrelAim"]
  subgraph SPpath["single player, one process"]
    direction LR
    SPs["rpclocal IServerImpl::FireWeapon<br/>packet into the queue"] --> SPq["next frame: CLocalClientProxy::Update"]
    SPq --> SPd["RPCDispatchToServer"]
  end
  subgraph MPpath["multiplayer, two processes"]
    direction LR
    MPs["RemoteServer IServerImpl::FireWeapon<br/>CFireWeaponPacket"] --> MPw["PushToServer: encode, DirectPlay"]
    MPw --> MPr["next server tick: CClientImpl::Update"]
    MPr --> MPd["HandleClientPacket"]
  end
  Srv["Server.dll IServerImpl::FireWeapon"]
  Fire --> SPs
  Fire --> MPs
  SPd --> Srv
  MPd --> Srv
  Back["Server.dll calls IClient::SendServerCreateShip"]
  Srv -.-> Back
  Back --> SPb["rpclocal CLocalClientProxy<br/>packet into the queue"]
  Back --> MPb["RemoteClient CClientImpl<br/>encode, DirectPlay"]
  SPb --> SPh["next frame: rpclocal IServerImpl::Update"]
  MPb --> MPh["next frame: RemoteServer DecodeReceivedPackets"]
  SPh --> Recv["the game: IClientImpl::SendServerCreateShip"]
  MPh --> Recv
  %% anchor Fire -> CCliLauncherFX::FireBarrelAim
  %% anchor SPs -> rpclocal::IServerImpl::FireWeapon
  %% anchor SPq -> CLocalClientProxy::Update
  %% anchor SPd -> RPCDispatchToServer
  %% anchor MPs -> RemoteServer::IServerImpl::FireWeapon
  %% anchor MPw -> CRemoteServerImpl::PushToServer
  %% anchor MPr -> CClientImpl::Update
  %% anchor MPd -> HandleClientPacket
  %% anchor Srv -> Server::IServerImpl::FireWeapon
  %% anchor SPb -> CLocalClientProxy::SendServerCreateShip
  %% anchor MPb -> CClientImpl::SendServerCreateShip
  %% anchor SPh -> rpclocal::IServerImpl::Update
  %% anchor MPh -> CRemoteServerImpl::DecodeReceivedPackets
  %% anchor Recv -> IClientImpl::SendServerCreateShip
```

The single-player pump delivers the server's queue first and the game's second:

:::excerpt rpclocal::IServerImpl::Update
caption: rpclocal's Update: the server's packets to the game, then the game's packets to Server.dll
:::

The multiplayer pump on the game's side only takes what DirectPlay has received; sending happens during the frame, at each call:

:::excerpt CRemoteServerImpl::Update
caption: RemoteServer's Update dispatches the messages DirectPlay has received since the last frame
:::

`Server.dll` asks in a handful of places which mode it runs in ([[SinglePlayer]]): in single player it loads the controllers of `[Initial SP DLLs]` and no saved world state, its star systems skip their own physics step, and its guns create no rounds; in multiplayer it runs the physics of every system with players and steps a system in parts of at most 0.2 s. The game builds its objects in space around the server's own objects in single player, because both live in the same `Common.dll` ([the ship updates guide](#/guide/netcode-ship-updates#single-player)). Which side decides what in multiplayer is the subject of [the authority guide](#/guide/netcode-authority).

## What Common, Server and Content hold

The split of the game rules over the three game DLLs follows from who loads them.

- **`Common.dll`** is loaded by both programs and by every game DLL. It holds what both sides must compute in the same way: the objects of space ([[CObject]] and its family), their archetypes from the data files, equipment rules such as when a launcher may fire, the AI behaviours, the physics, the universe, the data loader and the ini reader. A ship flies by the same physics code in the game and on the server: both call [[PhySys::Update]] of `Common.dll`. The [objects tree](#/tree/objects) shows the family.
- **`Server.dll`** is loaded only where the world runs: in `FLServer.exe`, or in the game during single player. It holds what one side decides for everyone: players and their characters, accounts and saves, the star systems and their objects ([[CStarSystem]]), damage and destruction, loot, docking, trade and cash, and for each player an observer ([[CObserver]]) that decides what that player's client is told. `freelancer.exe` has no import of it, so client code cannot call into the world past `IServer`. The [server object tree](#/tree/server-objects) shows its object wrappers.
- **`Content.dll`** is loaded by `Server.dll` as a set of controllers. A controller is an object with one entry point, `IDLL::HandleMessage`: `Server.dll` sends it events such as a ship destroyed, a player entering a base or the time passing ([[Server_ControllerDispatch]]), and the controller acts through the `pub::` functions that `Server.dll` exports. `Content.dll` imports `Server.dll`; `Server.dll` reaches `Content.dll` only through `CreateInstance`, `DestroyInstance` and `HandleMessage`. The missions and their scripts, the random missions, the traffic and the encounters in space, the NPC pilots, the dock queues, the people in the bases and their dialogue live here. The [mission trigger trail](#/trail/a-mission-trigger-fires) follows one of these events.

The controllers come from `freelancer.ini`, one line each: the DLL, the controller's name in that DLL, and its priority, which orders the controllers when the server sends an event to all of them ([[Server_LoadInitialDlls]]):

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

`[Initial MP DLLs]` has the same lines without `StoryLauncher`, so the story missions exist only in single player. `Content.dll` knows 23 controller names ([[CreateInstance]]); `AISandbox` and `TestAutomation` are not among them, so these two lines create nothing. The [spawning trail](#/trail/spawning-a-ship) follows `SpacePop`'s path from an encounter to a ship in the client's picture.

## The frame and the tick

Both programs are driven by a loop. The game's loop runs on its main thread, as fast as the frame cap allows; the server's loop runs on the server thread, 30 times a second.

```mermaid
flowchart TB
  subgraph Frame["freelancer.exe: one frame, main thread"]
    direction TB
    F1["UpdateClientTiming<br/>frame time, wait for [Graphics] max_fps"] --> F2["PumpMessages<br/>DirectInput mouse, window messages, keys"]
    F2 --> F3["TickClientFrame: global time,<br/>connection check, interface update"]
    F3 --> F4["TickLocalServer: IServer Update"]
    F4 -- single player --> F5["rpclocal Update<br/>server packets to the game,<br/>game packets to Server.dll"]
    F5 --> F6["IServer ElapseTime<br/>Server.dll: systems, AI,<br/>controllers, timers"]
    F4 -- multiplayer --> F7["RemoteServer Update<br/>received packets to the game"]
    F6 --> F8["client state Update<br/>in space: CSpaceApp::Update"]
    F7 --> F8
    F8 --> F9["game objects, PhySys::Update,<br/>collisions, camera"]
    F9 --> F10["draw the scene and the HUD,<br/>present"]
  end
  subgraph Tick["FLServer.exe: one tick, server thread"]
    direction TB
    T1["sleep to 1/30 s<br/>WaitForServerRunPermission"] --> T2["Server.dll Update<br/>RemoteClient: received packets to IServer calls"]
    T2 --> T3["Server.dll ElapseTime<br/>systems with physics, AI, observers send,<br/>controllers, timers"]
    T3 --> T4["GiveClientRunPermission<br/>load and statistics to the window"]
  end
  %% anchor F1 -> UpdateClientTiming
  %% anchor F2 -> PumpMessages
  %% anchor F3 -> TickClientFrame
  %% anchor F4 -> TickLocalServer
  %% anchor F5 -> rpclocal::IServerImpl::Update
  %% anchor F6 -> Server::IServerImpl::ElapseTime
  %% anchor F7 -> CRemoteServerImpl::Update
  %% anchor F8 -> CSpaceApp::Update
  %% anchor F9 -> PhySys::Update
  %% anchor F10 -> CSpaceApp::Update
  %% anchor T1 -> ServerThreadProc
  %% anchor T2 -> CClientImpl::Update
  %% anchor T3 -> Server::IServerImpl::ElapseTime
  %% anchor T4 -> GiveClientRunPermission
```

The game's frame, in order:

- **Time.** [[UpdateClientTiming]] measures the frame and waits until 1/`max_fps` seconds have passed (`[Graphics] max_fps`, 200 frames per second by default). A frame counts at most 1 s, however long it took.
- **Input.** [[PumpMessages]] drains the DirectInput mouse queue and the window messages; the key map turns keys into commands.
- **The frame function.** [[TickClientFrame]] advances the global clock, handles a lost connection in multiplayer, updates the interface windows, runs [[TickLocalServer]] and then the current client state. Each state (menu, base, space, briefing) begins, draws and presents its own picture inside its `Update`.
- **The server's step in single player.** `ElapseTime` of `Server.dll` gets the frame time: the star systems that have players step their objects and AI, the controllers of `Content.dll` get their heartbeat, and the timers fire. While the pause screen or a modal dialog is up in single player, the game skips this step and the simulation half of the space frame.
- **The space frame.** [[CSpaceApp::Update]] updates the game objects, the animations and the physics of the current system ([[PhySys::Update]]), resolves collisions, moves the camera, then draws the scene and the HUD and presents. In single player this is the one physics step of the world; the server's systems skip theirs.

The server's tick, in [[ServerThreadProc]]:

:::excerpt ServerThreadProc
from: while \(g_ServerRunning != 0\)
to: GiveClientRunPermission\(\);
caption: The server thread: one Update and one ElapseTime per tick, 1/30 s apart
:::

`ElapseTime` of `Server.dll` is the same function in both modes:

:::excerpt Server::IServerImpl::ElapseTime
caption: One step of the world: systems and physics, bases, controller heartbeats, timers
:::

The run permissions are two named events of `Common.dll` (`MicrosoftFreelancerClientCanRunEvent` and `MicrosoftFreelancerServerCanRunEvent`). A game and a server in the same Windows session take turns through them: the server holds the game at the end of its network pump while a tick runs (at most 5 s), and the server waits up to 500 ms for the game's pump before a tick. When the two run on different machines, and in single player, the event each side waits for stays set, and neither side waits.

## Shutdown

The game ends when no client state follows the current one: [[TickClientFrame]] posts the quit message, [[PumpMessages]] returns false and [[WinMain]] returns. The teardown registered with `atexit` ([[ClientAtExitTeardown]]) then runs in this order: the loading screen and the work-item service `Async`; the current client state; the server connection ([[ShutdownServerConnection]]: logout, `Shutdown` of the `IServer` and the release of its DLL; in single player `Server.dll` logs the player out, destroys the controllers of `Content.dll`, releases its data and is unloaded with `rpclocal.dll`); the login manager and `gundll.dll`; the client states, the interface, sounds and effects; [[DataConfig::Shutdown]], which frees the game data when its count reaches zero; the render manager; [[DALib::CloseData]] and [[DALib::Shutdown]], which release the engine components with the render pipeline last and shut the component manager down; `resources.dll`; the error handler; COM.

The server ends when its window closes. [[CMainFrame::OnClose]] waits for a running start-up and calls [[CFLServerApp::BeginShutdown]]: the server thread finishes its tick and stops (the window waits up to 600 × 100 ms, then ends the thread), the list server thread stops, and a shutdown thread runs `Shutdown` of `Server.dll` behind a wait dialog. `Server.dll` logs every player out (a multiplayer logout saves the character), destroys the controllers, frees the data and shuts `RemoteClient.dll` down. [[CFLServerApp::ExitInstance]] finally closes the file system and shuts the engine down.

## What you can change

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

The server's 30 ticks a second (`g_ServerFramePeriod`, 1/30 s), the 0.2 s cap of a system's step in multiplayer and the run-permission timeouts are fixed in the code.

## Where the decomp differs from the original

- **The render pipeline.** `RP9.dll` (Direct3D 9) takes the place of `rp8.dll` under the same component name `DirectX9`; see [the RP9 guide](#/guide/d3d8-to-d3d9-pipeline-rp9).
- **The settings file.** `decomp_extended.ini` is read at the start of both programs, before the logs, the window and the engine in the game, and its values are handed to the engine DLLs once they are loaded ([[SendEngineSettings]]). The original has no such file.
- **Defaults at start.** The intro movies are skipped and the game starts in a borderless window; [deviations.md](../deviations.md#defaults-that-differ-from-the-original) lists the keys that restore the original's behaviour.
- **The single-instance guard** can be switched off ([deviations.md](../deviations.md#client-single-instance-guard-can-be-switched-off-in-freelancerini)).
- **The server's libraries.** `dacomsrv.ini` does not list `DebugLib.dll`, which the original's server loads and never uses ([deviations.md](../deviations.md#flserver-debuglibdll-is-not-built-and-not-loaded)).
- **rpclocal's packets** have no field-by-field encoders, because nothing in single player encodes them ([deviations.md](../deviations.md#rpclocal-the-packet-classes-have-no-field-by-field-encode-and-decode)).
- **Mixing modules.** The decomp's modules and the original's cannot be loaded together: export names, ordinals and the layout of standard library objects differ ([dll_inventory.md](../dll_inventory.md#plugins-and-mods-built-for-the-original)).

The order of the start-up steps, of the frame and of the teardown is the original's; the packets both transports carry are byte for byte the original's, and a decomp game plays on an original server.

## Where it lives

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

- Atlas: [Network and the server](#/atlas/network-and-server), [Data files and archetypes](#/atlas/data-files-and-archetypes), [Missions and story](#/atlas/missions-and-story); the module pages of [freelancer.exe](#/module/Freelancer), [FLServer.exe](#/module/FLServer), [dacom](#/module/dacom), [DALib](#/module/DALib), [rpclocal](#/module/rpclocal), [Server](#/module/Server) and [Content](#/module/Content).
- Trails: [Spawning a ship](#/trail/spawning-a-ship), [Firing a gun](#/trail/firing-a-gun), [A mission trigger fires](#/trail/a-mission-trigger-fires).
- Guides: [ship updates on the wire](#/guide/netcode-ship-updates), [who decides what, client or server](#/guide/netcode-authority), [the RP9 render pipeline](#/guide/d3d8-to-d3d9-pipeline-rp9), [one space frame](#/guide/scene-rendering-frame-anatomy).
- Documents: [dll_inventory.md](../dll_inventory.md), [re/server.md](../re/server.md), [re/rpclocal.md](../re/rpclocal.md), [re/dacom.md](../re/dacom.md), [re/winmain.md](../re/winmain.md), [deviations.md](../deviations.md), [security.md](../security.md).
