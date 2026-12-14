---
title: Physics and collision
summary: Ipion physics, body controllers, collision surfaces, damage and remote movement.
icon: physics
order: 4
guides: [game-loop, flight-response, netcode-ship-updates, ship-anatomy]
---
Common.dll creates a [[CPhysicalSystem]] for each star system. It wraps an Ipion (IVP) environment and builds physics bodies from each model's collision surfaces. Engine, steering and trade lane controllers derive from [[PhySys::CController]] and apply forces each physics step. The client uses [[CRemotePhysicsSimulation]] to follow server updates for remote objects.

## Entry points
- [[CPhysicalSystem]]: manages bodies, simulation steps, collisions and ray queries within one system.
- [[PhySys::Update]]: one simulation step of a system.
- [[PhySys::BuildIVPReal]]: builds the body of an object from its collision surfaces.
- [[PhySys::CController]]: base class for physics controllers.
- [[CEEngine]]: engine equipment that controls thrust, cruise and drag.
- [[CSteering]]: the steering controller that turns the ship.
- [[PhyArch::LoadSurfaces]]: reads the `.sur` collision surfaces of a model.
- [[Collision::CalcCollisionDamage]]: calculates damage when two objects collide.
- [[PhySys::RCBegin]]: starts the remote correction that keeps a client's copy on the server's path.

## Modules
- Common: the physics layer in `src/Game/Common/Physics` and equipment controllers.
- Server: collision damage and physics updates for each system.
- Freelancer: local simulation of objects controlled by other players or the server.

## Data files
- DATA/constants.ini [PhySysConsts] [EngineEquipConsts]: physics and engine constants.
- DATA/SHIPS/shiparch.ini [Ship] [CollisionGroup]: mass, inertia, drag and the destructible parts of a hull.
- DATA/SOLAR/solararch.ini [Solar]: the same values for solars.
