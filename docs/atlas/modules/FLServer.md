---
module: FLServer
subjects: [network-and-server]
---
FLServer runs the dedicated server in an MFC window that loads `freelancer.ini` and the resource DLLs, hosts Server.dll and shows its status, the players, accounts and chat. The world itself runs in Server.dll; this program configures and drives it.

## Entry points
- [[CFLServerApp::InitInstance]]: parses the command line, loads the configuration and starts the server.
- [[ServerControl]]: the settings the program hands to the server: paths, logs, list server.
- [[src/FLServer/FLServerApp.cpp]]: the application and its server thread.
