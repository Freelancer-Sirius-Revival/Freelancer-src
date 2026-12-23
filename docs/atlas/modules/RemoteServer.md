---
module: RemoteServer
subjects: [network-and-server]
---
On the multiplayer client, RemoteServer sends `IServer` calls through DALib's DirectPlay client and decodes incoming server packets into `IClient` calls.

## Entry points
- [[src/Network/RemoteServer/IServerImpl.cpp]]: sends `IServer` calls to the server.
- [[src/Network/RemoteServer/ServerPacketReceivers.cpp]]: decodes the server's packets into `IClient` calls.
- [[CRemoteServerConnection]]: the connection to the server.
