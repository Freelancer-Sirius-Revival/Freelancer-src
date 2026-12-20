# Single-player RPC queues and packet layout

This page documents `rpclocal.dll`, which passes requests from `freelancer.exe` to Server.dll and returns replies and notifications in the same process. It queues packet pointers, so the two sides can read the same packet without encoding it as a byte stream.

See [server startup](server.md) for the connection sequence and [multiplayer packet formats](packet_format_quirks.md) for the network codecs.

**Source files**

- The registry of all packet types: `src/Network/RPCLocal/PacketRegistry.cpp`.
- Payload layouts: `PayloadChannel1RecordsInternal.h`, `PayloadChannel2RecordsInternal.h` and `PayloadChannel3RecordsInternal.h`; their senders and receivers: `PayloadChannel1.cpp`, `PayloadChannel2.cpp` and `PayloadChannel3.cpp`.
- The codec tables, their lookups and the server-bound dispatcher: `CodecInternal.h`.
- `src/Network/RemoteCommon/PacketBase.cpp` holds the packet base that rpclocal shares with the remote DLLs; `Transport.cpp` holds rpclocal's `Encode`, `Decode` and packet factory instance. Local packets inherit the [base Encode and Decode methods](../deviations.md#local-rpc-packet-encoding) because local delivery never calls them.
- `ContainersInternal.h` and `Containers.cpp` hold the equipment record list, the create-object header of `CREATESHIP` and `CREATESOLAR`, the character-info records and the FmtStr flatten helpers; the payloads that hold them are in `PayloadChannel2RecordsInternal.h`.
- `LocalSession` (`TransportInternal.h`) holds the state `IServerImpl` and the IClient proxy share: the connection, the packet factory, the connected and pump flags, the real interfaces of Server.dll and the client, and the caller's module path. `IServerImpl::Shutdown` frees the connection and resets the session, so a later `Startup` and `Connect` start a new one.

## Local RPC responsibilities

- The client calls `IServerImpl`. Most methods push a packet onto the server queue with `PushToServer` (vtable `+0x170`). `Startup`, `Shutdown`, `ElapseTime`, `Connect` and `DisConnect` call Server.dll directly.
- Server.dll obtains `CLocalClientProxy` through `GetClientInterface`. It queues notifications with `PushToClient` (slot 9, `+0x24`).
- `IServerImpl::Update` drains the client queue. `HandlePacket` calls `RPCHandleIncomingPacket` to deliver each notification to the executable's `IClient` or, for channel 1 opcode 5, `IChatClient`.
- After `WaitForClientRunPermission`, `RPCClientPump` drains the server queue. `RPCDispatchToServer` (`0x06d86a70` in the original) calls the corresponding method in Server.dll.
- Some functions are stubs in the original itself: `GetServerID` (always 0), `GetServerSig` (empty string), `GetServerStats`, `OnConnect` and `SetActiveConnection` (do nothing), and `SwapConnections` (always `true`).
- `rpclocal.dll` exports `GetClientInterface`, `GetChatClientInterface` (the second base class of the same object, one slot), `GetServerInterface` and `GetChatServerInterface`.

## Packet header and routing

The packet base class is exactly `0x20` bytes (`CDAPacket`, `src/include/RPC/Packet.h`). The fields of the concrete type follow it.

| Offset | Contents |
|----------|-----------|
| `+0x00` | `vptr`, 4 slots: destructor, Encode (codec A), Decode (codec B), dump |
| `+0x04` | use counter (the constructor sets 1) |
| `+0x08` | reserved for the queue link |
| `+0x0C` | **`PacketID` = `Channel << 16 \| Opcode`**; the dispatchers read exactly this |
| `+0x20` | start of the type-specific payload |

The total object size differs per type (the argument of its `operator new`, from `0x24` to `0xEC`).

Only the network transport calls Encode and Decode. Slot 0 destroys the packet (`scalar deleting destructor`).

`Channel = PacketID >> 16` and `Opcode = PacketID & 0xFFF`. The dispatcher drops an unknown channel.

| Channel | Direction | Types | Opcode | Handled by |
|-------|-------------|------:|--------|---------------|
| 1 | both directions ("fast": physics/combat/trade/state buffers) | 21 | 1..0x1D | client: `HandlePacket`; server: `RPCDispatchToServer` |
| 2 | server -> client (major game events) | 81 | 1..0x5B | `HandlePacket` |
| 3 | client -> server (player requests) | 60 | 1..0x47 | `RPCDispatchToServer` |

There are 162 `FLPACKET_*` types in total. Three registrars register them: `RPCRegisterCommonPackets` (`FUN_06d9ace0`, channel 1), `RPCRegisterServerPackets` (`FUN_06d9bc80`, channel 2) and `RPCRegisterClientPackets` (`FUN_06d9f100`, channel 3). The registry is kept in `CPacketFactory` (`RegisterType(packetID, name, factory)`). It is created at `Startup` and shared by all instances in the DLL.

## Delivery

- **Queues.** `RPCConnection` (`CDAConnection` in the original, `TransportInternal.h`) holds two pointer queues, server-bound and client-bound. `Connect` creates it. The original's connection also has a double-buffered mode with two more queues, which `Connect` never selects; the decomp leaves it out. `PushToServer` without a connection drops the packet without a message.
- **Queued packets.** Every packet is queued by pointer, as in the original, `SET_WEAPON_GROUP` (0x11) included. The packet holds its payload as a plain record that starts zeroed; where the payload is exactly an argument record (for example `ServerLaunchInfo` for `LAUNCH`, `ServerCreateProjectileInfo` for `CREATEMINE` and `CREATECOUNTER`), the packet holds that record and the receiver gets it directly. Senders fill it through the typed `Fill` functions of `PayloadChannel1Internal.h`, `PayloadChannel2Internal.h` and `PayloadChannel3Internal.h`, and the tables hold only opcode and `deliver`. Channel 1 travels both ways: where the two directions fill a packet differently, the `Fill` overload takes a direction tag (`ClientBound`, `ServerBound`), and the buffer family takes an ownership tag (`BufferBorrowed`, `BufferTakenOver`, `BufferCopied`). Packets that own their blocks free them in their destructor. These are the "buffer family" of channel 1, `POP_UP_DIALOG` and the lists. Where the original stores the caller's pointer in the payload, the decomp does the same.
- **Containers.** Packets hold their lists in standard containers (`std::list`, `std::vector`): equipment, collision groups, loot, relations, mission objectives and character records. The packet owns the records and the strings. A failed allocation throws, and the program ends with the crash report ([deviations](../deviations.md#all-modules-guards-against-faults-the-original-also-has)).
  - rpclocal links `Common.lib` (`src/Network/RPCLocal/rpclocal.vcxproj:55`) and works with the real Common types. The `rpclocal.dll` of the original imports 417 symbols from COMMON.DLL by name (`.rdata:06db3004`, `06db3070..06db308c`, `06db30d8`, `06db30ac`), among them `EquipDesc::is_internal`, `make_internal`, `set_hardpoint`, `set_*` and `StringAlloc`.
  - ch2 `SETEQUIPMENT`, `SETCARGO` and `REMOTEOBJECTCARGOUPDATE` use `EquipDescVector` (`RPCEquipWireList`, `Containers.cpp`). Equipment is interned through the real `EquipDesc` and `StringAlloc`.
  - ch3 `REQEQUIPMENT` and `REQCARGO` use `EquipDescList`. `REQCOLLISIONGROUPS` uses `std::list<CollisionGroupDesc>`. `DAMAGEOBJECT` holds the Common `DamageList` (`PayloadChannel2RecordsInternal.h`). `MISCOBJUPDATE` holds `std::wstring` and `std::vector<unsigned int>` (`IClient.h`: `SendServerMiscObjUpdateMotd`, `SendServerMiscObjUpdateFormation`).
  - Equipment travels as a list of the 0x18 equipment record `RPCEquipWireRecord` (`RPCEquipWireList`, `ContainersInternal.h`), which is declared once for rpclocal and the remote DLLs, in `src/include/RPC/EquipWireRecord.h`. The collision-group lists hold Common's `CollisionGroupDesc`.
- **Threading.** The run permissions (`GiveServerRunPermission` and `WaitForClientRunPermission`) are ordinary `Common.dll` imports. The order of the `Update` steps is described in [server.md](server.md).

## Gaps

- The payload layout of every packet type is in `PayloadChannel1.cpp`, `PayloadChannel2.cpp` and `PayloadChannel3.cpp` (the tables `COMMON_PACKET_CODECS` and `COMMON_SERVER_BOUND_CODECS`, channel 1 toward the client and toward the server, `SERVER_PACKET_CODECS` and `CLIENT_PACKET_CODECS`). The only channel 3 type that has no sender and no handler in the original itself is `GFREQUESTSHIPINFO` (0x0A).
- The original calls the unpackers `HandleCharacterInfo` and `HandleDamageObject` (channel 2, opcodes `0x03` and `0x05`) without going through `HandlePacket`.
- The numeric output of `CServerLaunchPacket::Dump` and `CServerCharSelectVerifiedPacket::Dump` (`PacketDump.cpp`) differs from MSVCP60 in the `float` and `double` format (see [crt_compat.md](../crt_compat.md)). Binary serialisation is not affected.
