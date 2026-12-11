---
module: rpclocal
subjects: [network-and-server]
---
The single-player bridge: it connects freelancer.exe and Server.dll in the same process through the same `IServer` and `IClient` calls the multiplayer DLLs carry, marshalling each call into the packet form of the original and delivering it on the other side.

## Entry points
- [[rpclocal::IServerImpl]]: the client's `IServer` in single player.
- [[CLocalClientProxy]]: the server's `IClient` in single player.
- [[rpclocal::RPCHandleIncomingPacket]]: the delivery of a packet to the server.
- [[src/Network/RPCLocal/PayloadChannel2.cpp]]: the server-to-client packet types.
