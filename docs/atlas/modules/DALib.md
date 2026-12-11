---
module: DALib
subjects: [network-and-server]
---
The bootstrap of the engine and the network transport. [[DALib::Startup]] creates the system container from the DACOM ini and starts sound, streamer, engine and effects; the DirectPlay 8 client and server carry the game's packets with zlib compression; a wrapper loads gundll.dll.

## Entry points
- [[DALib::Startup]]: starts the engine components.
- [[CDPClient]]: the client's DirectPlay connection.
- [[CDPServer]]: the server's DirectPlay host.
- [[CConnectionTable]]: the limits on connections that have not logged in yet.
