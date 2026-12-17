---
module: Freelancer
subjects: [hud-and-interface, rendering, flight-and-docking]
---
[[WinMain]] starts the engine, loads game data and enters the client frame loop. Each frame, [[TickClientFrame]] updates timers, the local server in single player and the active screen (menus, base rooms and NeuroNet, or space). In flight, [[CSpaceApp::Update]] runs the client simulation and draws the scene and HUD. The client maintains a local copy of each known object and sends requests through `IServer`.

## Entry points
- [[WinMain]]: command-line parsing, engine startup and the frame loop.
- [[InitializeEngine]]: starts the engine DLLs and the render pipeline and loads the game data.
- [[TickClientFrame]]: advances timers, runs the single-player server and updates the active screen.
- [[CSpaceApp::Update]]: runs the flight frame and handles landing or system changes before presentation.
- [[CSpaceApp::UpdateSpaceSimulation]]: advances objects and physics, then updates docking and the camera.
- [[CSpaceApp::DrawSpaceFrame]]: samples steering for the next update and draws space and the interface.
- [[CClientGameobj]]: client representation of a space object.
- [[CWin3D]]: the root of the interface tree.
- [[src/Freelancer/Client/Space/IClientS.cpp]]: the `IClient` calls that create, update, damage and destroy objects in space.
