---
title: Ships
summary: The ship object shared by client and server, its archetype and loadout, and the wrappers each side puts around it.
icon: ship
order: 1
guides: [ship-anatomy, scene-rendering-frame-anatomy]
---
A ship is a [[CShip]] of Common.dll: an object that carries equipment ([[CEqObj]]) with a physics body, steering, thrust power, targets and trade-lane state. Both sides build it from the same [[Archetype::CShipArchetype]] and loadout; the server wraps it in a [[CSrvShip]], the client in a [[CClientShipGameobj]] that adds models, effects and sounds.

## Start here
- [[CShip]]: the ship itself; its header lists what a ship has beyond an equipped object.
- [[CShip::Init]]: builds a ship from its create parameters, the same code on client and server.
- [[Archetype::CShipArchetype]]: the values of one `[Ship]` section of `shiparch.ini`: handling, hold size, bay and nozzles.
- [[CEqObj]]: the base of ships and solars: equipment manager, collision groups, docking and fuses.
- [[CStarSystem::CreateShip]]: where the server creates a ship in a system and tells the players.
- [[CSrvShip]]: the server's wrapper: per-frame update, launch, throttle input, jettison, formation.
- [[CClientShipGameobj]]: the client's game object of a ship: jumps, docking, trade lanes and the calls it sends to the server.
- [[IClientImpl::SendServerCreateShip]]: the client side of a ship appearing.
- [[CShip::Update]]: the per-frame update of a ship in Common.

## Where it lives
- Common: [[CShip]], [[CEqObj]] and the archetypes in `src/Game/Common/Objects` and `src/Game/Common/Archetypes`.
- Server: [[CSrvShip]] and the star system that creates, updates and removes ships.
- Freelancer: [[CClientShipGameobj]], the HUD that controls the player's ship and the cockpit.
- Content: [[CContentNpcShip]], Content's record of an NPC ship and the pilot behind it.

## Data files
- DATA/SHIPS/shiparch.ini [Ship] [CollisionGroup]: ship archetypes and the destructible parts of each hull.
- DATA/SHIPS/loadouts.ini [Loadout]: the equipment a ship starts with, read by [[Loadout::Load]].
- DATA/EQUIPMENT/goods.ini [Good]: ship packages that ship dealers sell.
