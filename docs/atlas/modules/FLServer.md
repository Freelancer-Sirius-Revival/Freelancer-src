---
module: FLServer
subjects: [network-and-server]
---
FLServer loads `freelancer.ini` and the resource DLLs, then starts the world simulation in Server.dll. Administrators can monitor server status and manage players, accounts and chat in its MFC window.

## Entry points
- [[CFLServerApp::InitInstance]]: parses the command line, loads the configuration and starts the server.
- [[ServerControl]]: paths, logging and list server settings.
- [[ServerThreadProc]]: measures elapsed time and dispatches client requests before each simulation tick.
