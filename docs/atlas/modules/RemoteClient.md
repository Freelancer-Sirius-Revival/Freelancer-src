---
module: RemoteClient
subjects: [network-and-server]
---
Server.dll loads RemoteClient for multiplayer sessions. [[CClientImpl]] turns each `IClient` call into a packet for a remote client, and the packet handler decodes what clients send into `IServer` calls. The packet codecs of `src/Network/RemoteCommon` are compiled into this DLL and into RemoteServer.dll.

## Entry points
- [[CClientImpl]]: the remote `IClient`: one sender per server call.
- [[DispatchClientPacket]]: decodes a client's packet into an `IServer` call.
- [[CFireWeaponPacket]]: one codec of the shared packet code.
- [[src/Network/RemoteClient/Transport.cpp]]: the transport to the clients.
