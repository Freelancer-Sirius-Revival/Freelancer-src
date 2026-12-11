---
title: Network and the server
summary: The IServer and IClient interfaces between game and server, the single-player bridge and the multiplayer DLLs, packets, the star systems, observers and the player database.
icon: network
order: 14
guides: [netcode-ship-updates, netcode-authority, startup-and-module-wiring, dormant-features]
---
The game and the server talk only through two interfaces: the client calls [[IServer]], the server calls [[IClient]]. In single player rpclocal.dll connects them in the same process; in multiplayer RemoteServer.dll in the client and RemoteClient.dll in the server turn each call into a packet over DirectPlay. Server.dll runs the world: [[Server::IServerImpl]] receives the calls, each [[CStarSystem]] simulates its objects, and each player's [[CObserver]] decides what that player's client is told.

## Start here
- [[IServer]]: the calls the client makes into the server.
- [[IClient]]: the calls the server makes into the client.
- [[Server::IServerImpl]]: the server's side of IServer: login, characters, bases, trade and the in-space calls.
- [[CStarSystem]]: one star system on the server: its objects, players and update.
- [[CObserver::Update]]: what a player's client is told each frame: create, update and destroy records within its bandwidth.
- [[CClientImpl]]: RemoteClient.dll's IClient, which turns server calls into packets.
- [[CFireWeaponPacket]]: one packet codec, with the packed encoding of multiplayer.
- [[PlayerDB]]: the connected players, their accounts and characters.
- [[Server_ControllerDispatch]]: hands server events to the controller DLLs such as Content.

## Where it lives
- Server: the world simulation and IServerImpl in `src/Game/Server`.
- rpclocal: the single-player bridge in `src/Network/RPCLocal`.
- RemoteServer: the client's network side in `src/Network/RemoteServer`.
- RemoteClient: the server's network side in `src/Network/RemoteClient`, with the packet codecs in `src/Network/RemoteCommon`.
- DALib: the DirectPlay client and server ([[CDPClient]], [[CDPServer]]).
- FLServer: the dedicated server window that hosts Server.dll.
- Freelancer: the client's IClient in [[src/Freelancer/Client/Space/IClientS.cpp]] and [[src/Freelancer/Client/Network/IClientImpl.cpp]].

## Data files
- DATA/UNIVERSE/universe.ini [system]: the systems the server loads.
- EXE/freelancer.ini [Initial MP DLLs] [Initial SP DLLs]: the network DLLs each mode loads.
