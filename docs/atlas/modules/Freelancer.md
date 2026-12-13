---
module: Freelancer
subjects: [hud-and-interface, rendering, flight-and-docking]
---
In the game client, [[WinMain]] starts the engine, loads the data and runs the frame loop; each frame [[TickClientFrame]] runs the timers, the local server and the current client state. The states are the menus, the base (rooms, characters, NeuroNet screens) and space, where [[CSpaceApp::Update]] runs the simulation half and draws the scene and the HUD. The client keeps a game object for every object it knows and talks to the server only through `IServer`.

## Entry points
- [[WinMain]]: the entry point: command line, engine start-up and the frame loop.
- [[InitializeEngine]]: brings up the engine DLLs, the render device and the game data.
- [[TickClientFrame]]: one frame of the client.
- [[CSpaceApp::Update]]: the in-space frame: input, simulation and drawing.
- [[CClientGameobj]]: the client's game object of an object in space.
- [[CWin3D]]: the root of the interface tree.
- [[src/Freelancer/Client/Space/IClientS.cpp]]: the server's calls into the client while in space.
