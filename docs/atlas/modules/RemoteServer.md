---
module: RemoteServer
subjects: [network-and-server]
---
The client's network side in multiplayer: its `IServer` turns each call of the game into a packet for the server, and its receivers decode the server's packets into `IClient` calls of the game. It connects through DALib's DirectPlay client.

## Entry points
- [[src/Network/RemoteServer/IServerImpl.cpp]]: the remote `IServer`: one sender per call.
- [[RPCHandleServerPacket]]: decodes the server's packets into `IClient` calls.
- [[CRemoteServerConnection]]: the connection to the server.
