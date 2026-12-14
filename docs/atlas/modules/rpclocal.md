---
module: rpclocal
subjects: [network-and-server]
---
In single player, rpclocal passes messages between freelancer.exe and Server.dll in the same process. It serializes the same `IServer` and `IClient` calls used in multiplayer into the original packet format.

## Entry points
- [[rpclocal::IServerImpl]]: the client's `IServer` in single player.
- [[CLocalClientProxy]]: the server's `IClient` in single player.
- [[rpclocal::RPCHandleIncomingPacket]]: the delivery of a packet to the server.
- [[src/Network/RPCLocal/PayloadChannel2.cpp]]: the server-to-client packet types.
