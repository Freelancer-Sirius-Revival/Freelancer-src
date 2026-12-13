---
module: Server
subjects: [network-and-server, saves-and-accounts, projectiles-damage-and-shields]
---
Server.dll runs the world simulation in both single-player and dedicated server sessions. [[Server::IServerImpl]] receives the client's calls; each [[CStarSystem]] creates, updates and destroys its objects through server wrappers such as [[CSrvShip]]; observers tell each client what it can see; [[PlayerData]] keeps each player's character, cargo and cash. Game logic is left to controller DLLs such as Content.dll, which the server sends its events to.

## Entry points
- [[Server::IServerImpl]]: the server's side of `IServer`.
- [[Server::IServerImpl::Update]]: the server's frame.
- [[CStarSystem]]: one star system on the server.
- [[CObserver::Update]]: what each client is told.
- [[CSrvEqObj]]: the server wrapper of ships and solars: firing, damage, docking.
- [[PlayerData]]: the record of one connected player.
- [[Server_ControllerDispatch]]: the events the controller DLLs receive.
