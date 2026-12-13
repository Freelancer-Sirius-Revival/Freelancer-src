---
module: gundll
subjects: [network-and-server]
---
Dedicated servers register and clients fetch server lists through gundll over DirectPlay 8 with XML documents in its messages.

## Entry points
- [[CGunConnection]]: the connection object behind `IGunConnection`.
- [[CGunDP8Client]]: the DirectPlay 8 transport.
- [[src/Network/GunDll/XMLParser.cpp]]: the XML reader of its messages.
