---
title: Ships
summary: Ship archetypes, loadouts and client and server representations.
icon: ship
order: 1
guides: [ship-anatomy, alchemy-effects, flight-response, ship-explosions-and-debris]
---
In Common.dll, [[CShip]] extends [[CEqObj]] with flight controls, steering, thrust, targeting and trade lane state. Client and server build the same equipped ship and physics body from an [[Archetype::CShipArchetype]] and a loadout. The server wraps the ship in [[CSrvShip]]. The client adds models, effects and sounds through [[CClientShipGameobj]].

## Entry points
- [[CShip]]: flight controls, targets and trade lane state.
- [[CShip::Init]]: initialises the ship on both client and server.
- [[Archetype::CShipArchetype]]: handling, hold size, bay and nozzles from a `[Ship]` section in `shiparch.ini`.
- [[CEqObj]]: base class for ships and solars, with equipment, collision groups, docking and fuses.
- [[CStarSystem::CreateShip]]: creates a ship on the server and notifies players.
- [[CSrvShip]]: server updates, launch, throttle input, jettison and formation.
- [[CClientShipGameobj]]: handles jumps, docking, trade lanes and client requests to the server.
- [[IClientImpl::SendServerCreateShip]]: creates the client object of a new ship.
- [[CShip::Update]]: the per-frame update of a ship in Common.

## Modules
- Common: [[CShip]], [[CEqObj]] and the archetypes in `src/Game/Common/Objects` and `src/Game/Common/Archetypes`.
- Server: [[CSrvShip]] and the star system that creates, updates and removes ships.
- Freelancer: [[CClientShipGameobj]], the HUD that controls the player's ship and the cockpit.
- Content: [[CContentNpcShip]], Content's record of an NPC ship and its pilot.

## Data files
- DATA/SHIPS/shiparch.ini [Ship] [CollisionGroup]: ship archetypes and the destructible parts of each hull.
- DATA/SHIPS/loadouts.ini [Loadout]: the equipment a ship starts with, read by [[Loadout::Load]].
- DATA/EQUIPMENT/goods.ini [Good]: ship packages that ship dealers sell.
