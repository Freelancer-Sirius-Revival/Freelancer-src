---
module: rpclocal
subjects: [network-and-server]
---
rpclocal connects freelancer.exe and Server.dll in single player, where both run in one process. Most `IServer` and `IClient` calls put a packet pointer on one of two queues, and the other side reads the packet from memory. Only the multiplayer transport encodes packets as bytes.

## Entry points
- [[rpclocal::IServerImpl]]: queues client requests and delivers server replies during `Update`.
- [[CLocalClientProxy]]: queues server notifications for the client.
- [[rpclocal::RPCHandleIncomingPacket]]: dispatches a queued message to the game client's `IClient` or `IChatClient`.
- [[RPCDispatchToServer]]: dispatches a queued request to Server.dll.
- [[src/Network/RPCLocal/PayloadChannel2.cpp]]: the server-to-client packet types.
