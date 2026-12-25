---
module: DALib
subjects: [network-and-server]
---
[[DALib::Startup]] reads `DACOM.INI` to create the system container and initialise sound, streaming, the engine and effects. DALib also loads gundll.dll, the connection to the list server. Its DirectPlay 8 client and server exchange packets compressed with zlib.

## Entry points
- [[DALib::Startup]]: starts the engine components.
- [[CDPClient]]: the client's DirectPlay connection.
- [[CDPServer]]: the server's DirectPlay host.
- [[ConnectionTable]]: tracks connections that have not logged in, refuses connects over the limits and blocks addresses.
