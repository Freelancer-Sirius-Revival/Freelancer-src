---
title: Physics and collision
summary: The Ipion physics world of each star system, the controllers that push the bodies, collision surfaces and damage, and the remote physics that follows the server.
icon: physics
order: 4
guides: [netcode-ship-updates, ship-anatomy]
---
Each star system has one physics world, a [[CPhysicalSystem]] around an Ipion (IVP) environment in Common.dll. Objects get bodies built from the collision surfaces of their models; engines, steering and lane rides are controllers ([[PhySys::CController]]) that push those bodies every physics step. Remote objects on a client follow the server through [[CRemotePhysicsSimulation]].

## Start here
- [[CPhysicalSystem]]: one star system's physics: bodies, the simulation step, collision events and ray queries.
- [[PhySys::Update]]: one simulation step of a system.
- [[PhySys::BuildIVPReal]]: builds the body of an object from its collision surfaces.
- [[PhySys::CController]]: the base of everything that pushes a body each step.
- [[CEEngine]]: the engine, an equipment that is also a controller: thrust, cruise and drag.
- [[CSteering]]: the steering controller that turns the ship.
- [[PhyArch::LoadSurfaces]]: reads the `.sur` collision surfaces of a model.
- [[Collision::CalcCollisionDamage]]: the damage of an impact between two objects.
- [[PhySys::RCBegin]]: starts the remote correction that keeps a client's copy on the server's path.

## Where it lives
- Common: the physics layer in `src/Game/Common/Physics` and the controllers among the equipment.
- Server: collision damage between objects and the per-system update of the worlds.
- Freelancer: remote physics for objects other players and the server move.

## Data files
- DATA/constants.ini [PhySysConsts] [EngineEquipConsts]: physics and engine constants.
- DATA/SHIPS/shiparch.ini [Ship] [CollisionGroup]: mass, inertia, drag and the destructible parts of a hull.
- DATA/SOLAR/solararch.ini [Solar]: the same values for solars.
