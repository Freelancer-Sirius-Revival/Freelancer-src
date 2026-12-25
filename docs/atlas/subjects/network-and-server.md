---
title: Networking and server simulation
summary: IServer and IClient calls, local and network transports, observers and player records.
icon: network
order: 14
guides: [netcode-ship-updates, netcode-authority, startup-and-module-wiring, dormant-features, server-connection-lifecycle]
---
The client calls [[IServer]] and the server calls [[IClient]]. In single player, rpclocal.dll passes these calls within one process. In multiplayer, remoteserver.dll on the client and RemoteClient.dll on the server exchange packets over DirectPlay. In Server.dll, [[Server::IServerImpl]] handles requests and each [[CStarSystem]] simulates its objects. A separate [[CObserver]] for each player selects which updates to send.

## Entry points
- [[IServer]]: client requests to the server.
- [[IClient]]: server messages to the client.
- [[Server::IServerImpl]]: handles login, character selection, base visits, trade and flight requests.
- [[CStarSystem]]: updates objects and players in one system.
- [[CObserver::Update]]: selects create, position and damage messages within each client's bandwidth budget.
- [[CClientImpl]]: RemoteClient.dll's IClient, which encodes server calls as packets.
- [[CFireWeaponPacket]]: example of a packed multiplayer packet codec.
- [[PlayerDB]]: the connected players, their accounts and characters.
- [[Server_ControllerDispatch]]: sends server events to the controller DLLs such as Content.

## Modules
- Server: the world simulation and IServerImpl in `src/Game/Server`.
- rpclocal: single-player packet queues in `src/Network/RPCLocal`.
- RemoteServer: encodes client requests and receives replies in `src/Network/RemoteServer`.
- RemoteClient: decodes client requests and sends replies in `src/Network/RemoteClient`, with the packet codecs in `src/Network/RemoteCommon`.
- DALib: the DirectPlay client and server ([[CDPClient]], [[CDPServer]]).
- FLServer: the dedicated server window that hosts Server.dll.
- Freelancer: the client's IClient in [[src/Freelancer/Client/Space/IClientS.cpp]] and [[src/Freelancer/Client/Network/IClientImpl.cpp]].

## Data files
- DATA/UNIVERSE/universe.ini [system]: the systems the server loads.
- EXE/freelancer.ini [Initial MP DLLs] [Initial SP DLLs]: the controllers, such as those of Content.dll, that the server loads in each mode.
