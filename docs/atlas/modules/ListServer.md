---
module: ListServer
subjects: [network-and-server]
---
Dedicated servers register with the standalone list server so clients can find them. Both use the gundll.dll protocol over DirectPlay 8.

## Entry points
- [[ListServer]]: handshake, host data and server lists.
- [[Transport]]: the DirectPlay 8 session of the list server.
- [[ClientConnection]]: one connected server or client.
