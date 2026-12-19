# DALib

DALib links DACOM components together and gives shared access to the engine, sound, renderer and file system interfaces. This page documents its startup, the DirectPlay message handling, server-side sending and the list server wrapper, for contributors who change the network transport.

The public declarations are in `src/include/DALib/DALib.h` (with `Core.h`, which it includes), `Net.h` and `MD5Hash.h`. The implementations are in `src/Engine/DALib/`.

At startup, DALib queries SystemContainer for the interfaces and initialises sound, the engine and the effects library. At shutdown it releases global references in a fixed order and retains the last `Release` result between calls to check for outstanding references. Exported type names and static members are unchanged. Interfaces use shared component headers. The open-data descriptor retains its own size.

`DispatchMsgs` delivers queued DirectPlay notifications to game handlers. DALib synchronises the queues and returns received buffers through `ReturnBuffer`. Copied enumeration replies and outgoing data use separate `malloc` and `free` allocations. All servers in the module share one registry of client proxies. DALib creates separate zlib streams for sending and receiving on first use and resets them after each operation.

## Sending on the server

On the server, `CDPClientProxy::Send` queues a copy of each message. `SendMsgs` (`0x065c3730`) sends the queue in blocks.

- Whole messages are packed into a batch of up to `0x400` bytes. When a message does not fit, `SendMsgs` sends the batch first.
- A block goes out deflated when it has at least `0x20` bytes and deflating does not make it larger, otherwise raw.
- The protocol has no compression flag. The client tries to decompress each block into a `0x7fff`-byte buffer. If decompression fails, it uses the original bytes.
- A message larger than a batch goes out on its own. From `0x7fff` bytes it goes out raw. Below that it goes out deflated or raw as above, preceded by a zero-length send of the empty batch.
- Each send updates the proxy's connection flag. A failure clears the flag permanently. After one failed send the proxy sends nothing more, while `Send` keeps queueing and counting.
- A message leaves the queue when it is added to a batch or sent on its own, whatever the send returns, so a failed send loses the whole batch or the message.

## GUN wrapper and MD5

`CGunWrapper` (`src/Engine/DALib/GunWrapper.cpp`) is the game's side of the list server library `gundll.dll`. It loads the library from the path it is given, obtains the class factory with `DllGetClassObject`, creates the connection (`IGunConnection`), calls `Initialize` and `Connect`, and in status 2 asks for `IGunHost` and `IGunBrowser`. `Update` reconnects in status 3 and 4, with a pause of 10 s only after a `Connect` that fails at once; it has no time-out. Its `Read` ignores every message. The destructor releases the interfaces, disconnects, and frees the library synchronously on the calling thread, and `Shutdown` is a no-op (the original's destructor hands the release to a worker thread, which can hang process exit; see CB-190 in [retail_bugs_fixed.md](../retail_bugs_fixed.md)). The interfaces, with the names of the original where they are known, are declared in `src/include/GunDll/GunDll.h`, which `Net.h` includes. The library itself is in `src/Network/GunDll`; see [gundll.md](gundll.md).

CMD5Hash (original: MD5Hash) is exported as a class. The special members and accessors that the header defines keep the exports for the consumer modules. DALib provides the remaining bodies.
