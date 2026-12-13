---
module: ListServer
subjects: [network-and-server]
---
The decomp includes a standalone list server. Dedicated servers register with it and clients ask it for the list of servers, over DirectPlay 8 with the protocol gundll.dll speaks.

## Entry points
- [[ListServer]]: the protocol: handshake, host data and server lists.
- [[Transport]]: the DirectPlay 8 session of the list server.
- [[ClientConnection]]: one connected server or client.
