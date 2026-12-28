# Server modules and transports

The game's server is `Server.dll`. The client runs it in its own process in single player; `FLServer.exe` runs it in multiplayer. This page documents the modules between client and server, the packets, the sending rules of DALib and the dedicated server program.

[Startup and module wiring](../architecture/startup-and-module-wiring.md) describes how the modules are loaded and how a call passes through them, [server connection](../architecture/server-connection-lifecycle.md) the login and [security](../security.md) the checks of the server.

| Module | Sources | Task |
|---|---|---|
| `Server.dll` | `src/Game/Server` | Players, ships, bases, saves; `pub::` functions for [Content.dll](content.md) |
| `rpclocal.dll` | `src/Network/RPCLocal` | Single player: passes packets between client and server in memory |
| `remoteserver.dll` | `src/Network/RemoteServer` | Loaded by the client: sends its requests to the server |
| `RemoteClient.dll` | `src/Network/RemoteClient` | Loaded by the server: sends its messages to the clients |
| `DALib.dll` | `src/Engine/DALib` | DirectPlay sessions, queues and compression |
| `FLServer.exe` | `src/FLServer` | Window and settings of the dedicated server |

The client calls `IServer` and the server calls `IClient` (`src/include/Server/IServer.h`, `src/include/RPC/IClient.h`). The transport modules implement both interfaces, so the calls are the same in single player and multiplayer. `rpclocal.dll` and `Server.dll` must come from the same build.

## Packets

A call becomes a packet, an object derived from `CDAPacket` (`src/include/RPC/Packet.h`). Its ID is `Channel << 16 | Opcode`. `FLPacket` in the same file lists all IDs.

| Channel | Direction | Types | Names |
|---|---|---|---|
| 1 | Both | 21 | `FLPACKET_COMMON_...` |
| 2 | Server to client | 81 | `FLPACKET_SERVER_...` |
| 3 | Client to server | 60 | `FLPACKET_CLIENT_...` |

[Packet compatibility](packet_format_quirks.md#1-all-packets) describes what the client and the server do with an unknown ID.

### In single player

`rpclocal.dll` queues pointers to packets and does not encode them. A `Fill` function (`PayloadChannel<n>Internal.h`) copies the arguments of the call into the packet, and a deliver function (`PayloadChannel<n>.cpp`) calls the receiver with them. A packet that only passes on one argument needs no functions of its own: it is a `CLocalPacket` with the type of the argument, and `DeliverRecord` delivers it. A packet owns its lists and strings.

`rpclocal::IServerImpl::Update` first delivers the messages for the client, then the requests for the server. A request without a connection is dropped.

### In multiplayer

An encoded packet starts with the opcode and the channel, one byte each. The codecs in `src/Network/RemoteCommon` define the rest. Both remote DLLs compile them. The structure layout, pointers and containers of a packet are never sent.

The original game must understand each packet, so do not change a codec. [Packet compatibility](packet_format_quirks.md) lists the fields where the original encodes and decodes differently.

### Adding a packet

1. Add the ID to `FLPacket` and a class to `PacketClassesInternal.h`.
2. Register the class in `src/Network/RemoteCommon/PacketRegistry.cpp`.
3. Add the packet to the table of the channel. Write a `Fill` and a deliver function unless the packet only passes on one argument.
4. Add the class of the encoded packet to `RemoteCommon`. A packet that is a list of fields derives from `CFieldPacket` and names its fields in the order of the packet in `Fields`. Any other packet needs an encoder and a decoder of its own; the decoder must check each length and count against the received size.
5. Send the packet in `ClientImplServerChannel.cpp` or `ClientImpl.cpp` of `RemoteClient` (server to client) or in `IServerImpl.cpp` of `RemoteServer` (client to server). Add the function that receives it to the table in `ServerPacketReceivers.cpp` of `RemoteServer` or `FLServerPacketHandler.cpp` of `RemoteClient`.
6. Send it only to a program that supports it. The server disconnects a client that sends an unknown packet, and a client cannot read the packets behind an unknown one in the same message.

## Sending on the server

`CDPClientProxy::Send` queues a copy of the message, and `SendMsgs` sends the queue to the client in blocks.

- Whole messages are packed into a block of up to 1,024 bytes. A longer message is a block of its own.
- A block of at least 32 bytes is compressed with zlib. The compressed form is sent if it is not larger.
- Nothing marks a compressed block. The client tries to decompress each block into 32,767 bytes and uses the received bytes if that fails. A message of 32,767 bytes or more is therefore never compressed.
- Before a long message that can be compressed, an empty block is sent.
- After a failed send nothing more is sent to this client. The messages of the failed block are lost, later ones stay in the queue.

The client sends each request at once and never compresses it.

## FLServer.exe

`FLServer.exe` is an MFC application. Its menus and dialogs are in `ServerResources.dll` of the game installation ([resources.md](resources.md)).

| Thread | Task |
|---|---|
| Main | Window, dialogs and chat |
| Startup | `IServerImpl::Startup`; ends when the world is loaded |
| Server | `Update` and `ElapseTime` in a loop, statistics for the window |
| List server | Registration with the [list server](list_server_protocol.md#gundlldll-in-the-game), if publishing is on |
| Shutdown | `IServerImpl::Shutdown` while a dialog is shown |

Each thread except the server thread must hold the server lock while it uses data of `Server.dll` (`src/FLServer/ServerLock.h`).

`ServerLogf` writes to the console, to the debugger output and, with `/l<file>`, to a file. Fatal messages and errors are also appended to `c:\fl-server-errors.log`. The low four bits of the code are the level. `ServerLogf` is also the log function of DACOM and `RemoteClient.dll`.

[Server configuration](../ini/server.md) lists the settings, the command line and `FLServer.cfg`.
