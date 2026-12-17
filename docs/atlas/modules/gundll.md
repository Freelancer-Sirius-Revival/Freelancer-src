---
module: gundll
subjects: [network-and-server]
---
Dedicated servers use gundll to register with a list server. Clients use it to retrieve the server list. Both exchange XML messages over DirectPlay 8. The module is built from `src/Network/GunDll` and implements the interfaces of the original gundll.dll that Freelancer calls. The original DLL is not used.

## Entry points
- [[CGunConnection]]: the connection object behind `IGunConnection`.
- [[CGunDP8Client]]: the DirectPlay 8 transport.
- [[src/Network/GunDll/XMLParser.cpp]]: parses XML messages.
