# gundll.dll: the list server library

`gundll.dll` is the list server library that dedicated servers use to register with a list server and clients use to fetch the server list. This page documents the original DLL, the game's calls into it and the rebuilt library, for contributors who change the library or its callers.

The decomp builds `gundll.dll` from `src/Network/GunDll/`. It does not use or ship the original DLL. The rebuilt library implements the methods of `IGunConnection`, `IGunHost` and `IGunBrowser` that Freelancer calls and the messages of the connection, the host registration and the server list. Every other method of the eight original interfaces returns `E_NOTIMPL`; see [unused list server interfaces and messages](../deviations.md#unused-list-server-interfaces-and-messages). The wire format is the original's, so the rebuilt and the original library work with the same list servers.

| | Original `gundll.dll` | Rebuilt `gundll.dll` |
|---|---|---|
| Source | Microsoft, written for the MSN Gaming Zone "GUN 2" service | `src/Network/GunDll/` |
| Version resource: company, product | Microsoft Corporation, "MSN Gaming Zone" | Freelancer Decomp, "Freelancer Decomp" |
| Version resource: description, version | "GUN Dll", 0.50.142.1 | "GUN Dll", 0.50.142.1 |

The original file's time stamp is 2002-05-14. Its status messages refer to the Zone services ZoneTech, ZoneAuth and ZoneMatch.

The library is one in-process COM object that connects over DirectPlay 8 to a list server and exchanges XML text messages with it. The service it was written for also has accounts, friends lists, chat rooms and other parts; Freelancer uses only the connection, the host registration and the server list.

`src/include/GunDll/GunDll.h` declares the public interfaces. `src/include/GunDll/Protocol.h` defines message types, element and attribute names and result codes. Both programs load the library by the path `..\exe\gundll.dll`, relative to the folder they run in. Each build writes `gundll.dll` to its configuration's output folder. The Release build also copies the DLL to the folder in the build property `FlGunDllGameDir`, the repository's `EXE\` folder, so the same relative path works from any output folder. The wire protocol is specified in [list_server_protocol.md](list_server_protocol.md).

## Original file

- PE32 DLL, image base `0x10000000`, built with Visual C++ 6 and its static C runtime. No RTTI, no ATL or MFC, no standard library containers: the COM plumbing, the hash tables, the pools and the XML reader and writer are the library's own code. All cryptography goes to CryptoAPI.
- Exports at ordinals 1 to 4: `DllRegisterServer` (`0x10001020`), `DllUnregisterServer` (`0x10001030`), `DllCanUnloadNow` (`0x100010a0`, always `S_FALSE`), `DllGetClassObject` (`0x100010b0`).
- One class, "GUN 2.0 API Object" (class table `0x10050040`, threading model "Both"), `CLSID {76633332-52A2-4460-B089-3541A8443C9A}`. The game does not use the registry: DALib loads the file with `LoadLibrary` and calls `DllGetClassObject` itself.
- Eight interfaces `{EEEEEExx-85EA-40F7-8157-CD07A138B49F}`, xx = 21 to 28: 21 `IGunConnection` (object `+0x00`), 22 an HTTP request (`+0x04`), 23 accounts (`+0x08`), 25 chat rooms (`+0x0c`), 24 friends (`+0x10`), 26 `IGunHost` (`+0x14`), 27 `IGunBrowser` (`+0x18`), 28 row helpers (`+0x1c`). `QueryInterface` (`0x10001810`) hands out all eight. The names `IGunConnection`, `IGunHost`, `IGunBrowser`, `Gun2::GUNQueueMessage` and `Gun2::IGUNQueueRead` are the original's (decorated names and type information in the game's modules); the other names in `GunDll.h` describe what the code does.
- DirectPlay 8 is not imported. The library creates `CLSID_DirectPlay8Client` and `CLSID_DirectPlay8Address` through `CoCreateInstance`; WinSock is used only to find a free local UDP port.

## Game integration

The game uses three interfaces: it creates the object as `IGunConnection` through the class factory, and asks for `IGunHost` and `IGunBrowser` with `QueryInterface` once the status is 2 (connected). DALib's `CGunWrapper` (`src/Engine/DALib/GunWrapper.cpp`) does this for both programs. DALib, `FLServer.exe` and `freelancer.exe` contain the ids of these three interfaces and of the class only.

`IGunConnection` methods: `Initialize(AppGuid, GameVersion, Locale, KeyName)`, `Connect(Host, Port)`, `Disconnect`, `GetStatus` (0 before the first `Connect`, 1 connecting, 2 connected, 3 disconnected, 4 failed), `GetLastError` (the failure result in status 4) and `DispatchQueue(Reader)`.

### Wrapper (DALib)

- Constructor: `LoadLibrary` of the path the caller gives, `DllGetClassObject(CLSID, IID_IClassFactory)`, `CreateInstance(IID_IGunConnection)`, `Initialize(&AppGuid, version text or "0", 0, "CD-KEY")`, `Connect(host, port)`.
- `Update` (`0x065c5b50`): reads the status and does nothing unless the status is 4 or has changed. Status 2: `QueryInterface` for `IGunHost` and `IGunBrowser`. Status 3 or 4: `Connect` again once `timeGetTime()` has passed the retry time; when the status is 4 right after that `Connect` (a failure before any network traffic) the retry time becomes now plus 10 s, otherwise 0. Status 0 and 1: nothing; the wrapper has no time-out.
- `Read` (`0x065c5b30`) returns 0 for every message.
- Destructor: releases the host and browser interfaces, calls `Disconnect`, releases the connection and frees the library synchronously on the calling thread (`Shutdown` is a no-op; the original's destructor hands the release to a new `CoInitialize` worker thread, which can hang process exit, see CB-190 in [retail_bugs_fixed.md](../retail_bugs_fixed.md)).

### Dedicated server

`FLServer.exe` runs a list thread (`GunThreadProc`, `0x0040afc0`) only when the server is published on the Internet. Once a second, under the application lock `g_AppMutex`, it:

1. creates the wrapper when there is none, with the library path `..\exe\gundll.dll`, the `AppGUID` of `freelancer.ini`, the `[ListServer]` host and port, and the server version as decimal text;
2. calls `Update` and `DispatchQueue` (DALib's wrapper is the reader);
3. on a change of status: status 3 deletes the wrapper (a new one is made a second later); status 2 calls `UpdateGunReport` (`0x0040c6f0`): `CreateSession(server name)`, `SetProperty(0, "GameOpts", text)`, `SetProperty(0, "GameDesc", description)`; the results of the two `SetProperty` calls are not tested;
4. deletes the wrapper after 46,800 s (13 hours) in status 2, which makes a new connection and a new registration.

`GameOpts` is `<ports joined by ','>:<max players>:<password 0|1>:<PvP 0|1>:<new players 0|1>:<server signature>:<server id>`. The three calls of `UpdateGunReport` produce one HostData message at the next `DispatchQueue`. The server sends no other report, so player counts are not sent. The stock server cannot change its settings while it runs, and every reconnect and the renewal after 13 hours register again through a new wrapper with the current values. `CreateSession` fails with `0xC1120009` while a session exists; the dedicated server does not reach a second `UpdateGunReport` on the same object, because status 3 deletes the wrapper.

### Client

`CLoginMgr` (`src/Freelancer/Client/Network/LoginMgr.cpp`):

- `CreateGun` (`0x005ab4c0`), when the Internet server list is chosen: a wrapper with the same library path, Freelancer's application GUID, the `[ListServer]` host and port, and no version text (`"0"`).
- `PumpServerList` (`0x005ac9d0`), every frame of the server list page: `DispatchQueue` with the login manager as reader, then `Update`.
- `RequestServerList` (`0x005ac240`): when the status is 2 and no pass is running, `RequestPage(101, 0, 0, null, 0)`.
- `Read` (`0x005ab590`) acts on PageRes (`0x7204`) only. When the page has rows it asks for the next page number; an empty page ends the pass. Each row becomes a server entry (columns 1 to 5: name, description, version, the `GameOpts` text, the IPv4 address); entries are de-duplicated by server signature and server id. The client then asks each listed server directly over DirectPlay for its ping and player count; the list server takes no part in that.
- `DestroyGun` deletes the wrapper.

### Reader callback

The caller implements `Gun2::IGUNQueueRead` with one method, `long __stdcall Read(GUNQueueMessage*)`. The library calls it from `DispatchQueue` on the caller's thread for every message the server sends except ConnectRes, ConInfoRes and HostDataRes, and for the local events ConnectEv (`0x1300`), DisconnectEv (`0x1301`) and ConnectFailedEv (`0x1302`). The item is `{4, 1, 0, 0, message}`; the message is the library's and is deleted after `Read` returns. A negative result of `Read` ends that `DispatchQueue` call with `S_FALSE`; the items behind it wait for the next call. A reader may send requests from `Read` (the client asks for the next page there). It must not release the last reference to the object there.

## Structure of the decomp

The table maps source files to address ranges in the original DLL.

| Files | Contents | Original |
|---|---|---|
| `GunDllMain.cpp`, `gundll.def` | `DllMain`, the exports | `0x10001000..0x1000117f` |
| `GunClassFactory.*` | class factory and class table | `0x10001180..0x100012bf`, `0x10050040` |
| `GunConnection.*` | `CGunConnection` (0x9c bytes, nine base vtables in the original's order): creation, `QueryInterface`, reference count, the `IGunConnection` methods, the internal sink of the event queue, sending, the field encryption, the handshake | `0x10001560..0x10001d1f`, `0x10002880..0x10002ba4`, `0x10006e90..0x1000746d`, `0x10008070..0x100080c4` |
| `GunHost.cpp` | the `IGunHost` methods, the host tables, the HostData difference and its flush | `0x10004790..0x1000601f`, `0x1001b800..0x1001c17f` |
| `GunBrowser.cpp` | the `IGunBrowser` methods | `0x10006bc0..0x10006e3c` |
| `GunUnused.cpp` | the HTTP, account, chat, friends and row helper interfaces | `0x10002bb0`, `0x100030f0..0x1000478f`, `0x10006e40..0x10006e7f` |
| `Crypto.*` | `CCryptContext`, `CCryptKey` (CryptoAPI wrappers) | `0x10007470..0x1000806f` |
| `GunMemory.*`, `Text.*` | operator new and delete, heap blocks, pools, blobs; string copies, code page conversion, GUID text, number parsing, the 64-character coding | `0x10001d20..0x1000287f`, `0x1000c140..0x1000c64f`, `0x1001ac80..0x1001af1f` |
| `GunHashTable.h`, `GunAttributes.*` | hash tables, attribute records and tables, item lists | `0x10004af0..0x10004b3f`, `0x10006020..0x10006bbf`, `0x1001b030..0x1001b7a0` |
| `XMLParser.*`, `XMLDocument.*`, `XMLWriter.*` | lexer, grammar, document; formatting and escaping | `0x1001c660`, `0x1001cb50..0x1001dadf`, `0x1002af80`, `0x1002e2a0..0x1002ef2f` |
| `GunMessages.*`, `GunConnectMessages.cpp`, `GunHostMessages.cpp`, `GunMessageFields.*`, `GunMessageTable.h`, `MessageFactory.*` | message base classes, the message classes of Freelancer's paths, the generic message, field encodings, the table of all 179 classes, name lookup and factory | `0x1000cba0..0x1000db51`, `0x10019250..0x1001a8cc`, `0x1001c190..0x1001ca6f`, `0x1002af80..0x1002e29f`, `0x10008de0`, `0x10008e60`, `0x10008f80..0x1000c0af`, `0x1001b110` |
| `GunEventQueue.*`, `GunAllocator.*` | the event queue; the transport's heap allocator | `0x1002ef30..0x1002f84f`, `0x10008dc0` |
| `NetGlue.*` | the network sink and the client glue between a connection and its DirectPlay client | `0x100080d0..0x1000846f`, `0x10008900..0x100089df`, `0x10008c00..0x10008dbf`, `0x1000c960..0x1000cb9f` |
| `GunDP8Client.*`, `GunEndpoint.*`, `GunNetShared.*` | the DirectPlay 8 client, the send buffer, transport records, clock, event log | `0x1002f850..0x10031050`, `0x10033230..0x100340df`, `0x10034340..0x100343df` |

The layouts the game reads (the message header, PageRes and its rows) are checked with `static_assert`s.

## Scope

The decomp implements all code paths that Freelancer uses, including the class factory and exports, the object with all nine vtables, `Initialize`, `Connect`, `Disconnect`, `GetStatus`, `GetLastError`, `DispatchQueue`, `IGunHost::CreateSession` and `SetProperty` with the HostData difference, `IGunBrowser::RequestPage`, the handshake with its cryptography, the XML reader and writer, the DirectPlay 8 client transport, and the message classes on these paths: Connect, ConInfo, ConnectRes, ConInfoRes, HostData, HostDataRes, Page, PageRes and the three local events.

The following unused methods are stubs:

- All HTTP, account, chat, friends and row helper methods.
- `IGunHost` methods `DestroySession`, `AddPlayer`, `RemovePlayer`, `GetPlayerCount`, `EnumPlayers`, `GetProperty`, `DeleteProperty`, `GetPropertyCount` and `EnumProperties`.
- `IGunBrowser` methods `RequestViewList`, `RequestHeaderRow` and `RequestRowPage`.

Each stub preserves its original vtable slot and stack cleanup. It returns the original's error when the original precondition fails (uninitialized `0xC1120008`, disconnected `0xC1120405`, missing session or null argument), otherwise `E_NOTIMPL` (`0x80004001`). The DirectPlay server and peer transports, the host glue and the WinINet code are not built; nothing in the library's client path reaches them.

The original factory (`0x10008f80`) selects one of 174 message classes by XML element name. The decomp implements eight specific classes and uses a generic message for the remaining classes. The generic message has the original class's type code at `+0x08`, the ready flag set, the parsed document, and the header the original's base class reads (none, Cx, or Cx and HR, with the same rules: required, hexadecimal). The object is 0x3c bytes; everything behind the header is zero.

- Differences a caller can see: the fields behind the header read zero; a message whose class in the original refuses it for a missing or malformed field is delivered with its header; serialising it writes `<Element header />`.
- No difference in the type code, the ready flag, Cx and HR, or in which elements are dropped: an unknown element name is dropped with `0xC112000E`, a known name without a class (ConnectEv, DisconnectEv, GetNews and a few others) with `0x8007000E`, as in the original.

Both Freelancer message readers inspect only the type code of a generic message.

## Threads and locks

- The caller's thread runs everything except the DirectPlay message handler: every interface method, `DispatchQueue`, XML parsing, cryptography and sending. `DispatchQueue` first pumps the transport (the received DirectPlay messages, their records, `ReturnBuffer`), then pops the connection's event queue item by item (transport events, messages, HostData flushes). `Read` runs inside it. On the client this is the main thread, on the dedicated server the list thread.
- DirectPlay's own threads run only the message handler (`0x10030d50`). It copies the message and posts it to the transport queue. A received buffer is kept by returning `DPNSUCCESS_PENDING` and goes back to DirectPlay with `ReturnBuffer` in the next `DispatchQueue`. A sent buffer is freed on DirectPlay's thread when `DPN_MSGID_SEND_COMPLETE` arrives.
- Locks: each event queue has a spin lock (`InterlockedExchange`, 50 turns, then `Sleep(0)` per retry); inside it the shared pool of queue links takes its critical section. Another spin lock guards the shared 0xffff-character buffer into which every message is written before it is converted to UTF-8 (`0x10055058`, buffer `0x10055060`). The pools have their own critical sections. The object's critical section (`+0x70`) is used only by the HTTP request in the original.
- The library has no timer and no thread of its own on the game's paths, and sets no DirectPlay capabilities: connect retries, keep-alives and the detection of a dead link are DirectPlay's defaults.

## Behaviours of the original that are kept

The decomp reproduces these behaviours of the original with a list server that does not answer as expected. [retail_bugs_kept.md](../retail_bugs_kept.md) gives the reasons.

- **Handshake answers are acted on in any state** (`0x100073d0` tests no status). A repeated ConnectRes repeats the key exchange and sends a second ConInfo. A ConInfoRes without a ConnectRes sets status 2. Messages of a closed connection that are still queued act on the next one.
- **No time-out.** When the server never answers ConnectRes or ConInfoRes, sends a ConnectRes without its key, or a step of the key exchange fails, the status stays 1 without an event. The wrapper does nothing in status 1, so the client's server list stays at "connecting" and the dedicated server is never listed. Only DirectPlay ending the link (status 3) starts a new attempt.
- **Reconnects after a refused handshake.** An HR below 0 in ConnectRes or ConInfoRes sets status 4 without an event and leaves the DirectPlay connection open. The wrapper reconnects at once; `Connect` closes the open connection first, and that connection's end event, handled by the next `DispatchQueue`, sets status 3 while the new connection runs, so the wrapper connects again. The client opens two new DirectPlay connections per refused handshake, without a pause, while the server list page is shown; the rate is bounded by the round trip to the server. The dedicated server makes three connections and loads the library once per cycle of about 4 to 6 s, about one connection every 1.5 to 2 s, for as long as the server refuses.
- **16-bit message lengths.** The size of a received DirectPlay message is read as 16 bits (`0x1002fc44`): a message of 64 KB or more is handled as its first (size modulo 65536) bytes, which normally fail the test for the closing NUL. The send takes the low 16 bits of a message's length (`0x10033c10`, `0x1002fb08`): a longer text goes out cut, and a length whose low 16 bits are 0 or `0xfff4..0xffff` makes the send write through a null buffer (`0x1002fb34`). Only the game's own messages are sent, and the HostData of the dedicated server stays below 1.5 KB.
- **Base cryptographic provider.** The key exchange always uses "Microsoft Base Cryptographic Provider v1.0" (`PROV_RSA_FULL`) with the per-user key container "Gun2Key", created with `CRYPT_NEWKEYSET` when it does not exist. On current Windows this provider imports RSA public keys of 384 to 1024 bits only; a larger key fails with `NTE_BAD_LEN` and the client stays in status 1. The library takes any key blob `CryptImportKey` accepts; a private key blob sent as the server's key is stored by the provider in the user's "Gun2Key" container.
- **Ignored HostDataRes replies.** Its HR has no effect (`0x100073ea`), and a HostData that fails to send is not sent again until the next change.
- The result codes of the transport: a connect refused by the server reaches the caller as `E_ACCESSDENIED`, any other connect failure as `0xC1120401`; the end of a session gives status 3 with `0xC112040C..0xC112040F` by reason.

## Differences from the original

- The parts the decomp does not rebuild, and the generic message: [deviations.md](../deviations.md#unused-list-server-interfaces-and-messages).
- Entries EN-200 to EN-204 in [retail_bugs_fixed.md](../retail_bugs_fixed.md) cover out-of-bounds access, double frees, leaks and hangs when processing list server responses.
- The checks on what a list server sends, with their effect on a stock list server: [network_hardening.md](../network_hardening.md#list-server-library-and-server-list).
- The sink of a closed connection and the host tables are freed; the original frees neither. `Disconnect` (`0x10002aa0`) clears the pointer to the sink without deleting it, and the end event deletes only the current sink (`0x10006f62`). The decomp's `Disconnect` queues a release event for the closed sink behind the events the close has queued for it, and deletes the sink when that event is handled; the destructor deletes the sinks of the release events still queued and frees the host tables (`+0x8c`, `+0x90`), which the original's destructor (`0x100016c0`) leaves. Nothing on the wire or in the events a reader receives changes.
