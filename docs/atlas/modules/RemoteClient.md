---
module: RemoteClient
subjects: [network-and-server]
---
Server.dll loads RemoteClient for multiplayer sessions. [[CClientImpl]] encodes outgoing `IClient` calls as packets. The packet handler decodes incoming client requests into `IServer` calls. RemoteClient.dll and RemoteServer.dll both compile the packet codecs in `src/Network/RemoteCommon`.

## Entry points
- [[CClientImpl]]: sends `IClient` calls to remote clients.
- [[DispatchClientPacket]]: decodes a client's packet into an `IServer` call.
- [[CFireWeaponPacket]]: example of a shared packet codec.
- [[src/Network/RemoteClient/Transport.cpp]]: the transport to the clients.
