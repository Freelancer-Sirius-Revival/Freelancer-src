---
module: Server
subjects: [network-and-server, saves-and-accounts, projectiles-damage-and-shields]
---
Server.dll simulates the world in single player and on dedicated servers. [[Server::IServerImpl]] handles client requests. Each [[CStarSystem]] updates its objects through server wrappers such as [[CSrvShip]]. Observers report visible objects to each client. [[PlayerData]] stores each player's character, cargo and cash. The server forwards events to controllers such as Content.dll for mission and encounter logic.

## Entry points
- [[Server::IServerImpl]]: the server's side of `IServer`.
- [[Server::IServerImpl::Update]]: dispatches incoming client requests.
- [[Server::IServerImpl::ElapseTime]]: advances occupied systems, base records, controllers and timers.
- [[CStarSystem::Update]]: splits long multiplayer ticks into steps before updating observers.
- [[CObserver::Update]]: updates the set of objects visible to a client.
- [[CSrvEqObj]]: handles firing, damage and docking for ships and solars.
- [[PlayerData]]: the record of one connected player.
- [[Server_ControllerDispatch]]: the events the controller DLLs receive.
