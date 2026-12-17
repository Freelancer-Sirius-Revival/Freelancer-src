---
module: ListServer
subjects: [network-and-server]
---
ListServer is the standalone list server that dedicated servers register with and clients request the server list from. Both use the gundll.dll protocol over DirectPlay 8.

## Entry points
- [[ListServer]]: handshake, host data and server lists.
- [[Transport]]: the DirectPlay 8 session of the list server.
- [[ClientConnection]]: one connected server or client.
