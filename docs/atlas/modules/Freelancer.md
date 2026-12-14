---
module: Freelancer
subjects: [hud-and-interface, rendering, flight-and-docking]
---
[[WinMain]] starts the engine, loads game data and enters the client frame loop. Each frame, [[TickClientFrame]] updates timers, the local server in single player and the active screen (menus, base rooms and NeuroNet, or space). In flight, [[CSpaceApp::Update]] runs the client simulation and draws the scene and HUD. The client maintains a local copy of each known object and sends requests through `IServer`.

## Entry points
- [[WinMain]]: command-line parsing, engine startup and the frame loop.
- [[InitializeEngine]]: brings up the engine DLLs, the render device and the game data.
- [[TickClientFrame]]: one frame of the client.
- [[CSpaceApp::Update]]: input, simulation and rendering in space.
- [[CClientGameobj]]: client representation of a space object.
- [[CWin3D]]: the root of the interface tree.
- [[src/Freelancer/Client/Space/IClientS.cpp]]: the server's calls into the client while in space.
