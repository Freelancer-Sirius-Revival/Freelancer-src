# Physics: `PhySys`, `CObject` and IVP

Ipion Virtual Physics (IVP) simulates movement and collisions. `PhySys` connects it to the game objects, and `Common.dll` links it statically. This page documents the simulation steps, the bodies and queries, and the IVP sources.

| Files | Content |
|---|---|
| `src/include/Common/PhySys.h`, `src/Game/Common/Physics/PhySys*.cpp`, `Collision.cpp` | Interface of the game: bodies, controllers, phantoms, queries |
| `src/Game/Common/Physics/PhysicalSystem.cpp` | The physics world of one star system |
| `src/ThirdParty/IVP` | The library; [third_party.md](../third_party.md#ipion-virtual-physics-ivp) has its origin |

## Worlds

Each star system has its own world with its own `IVP_Environment`, without gravity. `PhySys::Startup(systemID)` creates the world or adds a reference, and `Shutdown` releases one. The last release deletes the world.

`[PhySysConsts]` in `constants.ini` has the simulation rate, damping, material, anomaly limits and look-ahead times ([constants](../ini/goods-loadouts-constants.md#physysconsts)). They apply to worlds that are created after the file was read.

## Simulation steps

`PhySys::Update(systemID, dt)` advances a world. Afterwards each moving object copies its transform from its IVP body.

| Mode | Steps |
|---|---|
| Single player | One step for each call. Time above 99.9 ms is lost, so the simulation runs slower below 10 frames per second. |
| Multiplayer | The time accumulates until it is above 5.1 ms. Then it is simulated in steps of at most 99.9 ms, so no time is lost. A remainder of 0.01 ms or less is dropped. |

IVP divides each step into intervals of `1 / PHYSICAL_SIM_RATE` seconds.

The collisions of a call are in `GetCollisions` until the next call.

## Bodies and controllers

- `PhySys::BuildIVPReal` creates the body of an object from the hull of its [`.sur` file](common.md#collision-file-sur), `BuildIVPSphere` a sphere. A part without a hull uses the unit box of `GetDefaultPart`.
- `CObject` owns the link to its body, its parts and its phantoms. Code outside `PhySys` uses the functions of `PhySys` or `CObject`, not the IVP body.
- A controller (`PhySys::CController`) applies forces in each interval, for example of the engine and the thrusters.
- `RCBegin`, `RCSet` and `RCEnd` move an object to the position that another computer sent. `CRemotePhysicsSimulation` uses them.
- A phantom (`PhySys::CPhantom`) is a volume without collision response. It reports the objects that enter and leave it.
- `FindRayCollisions`, `FindRayIntersect` and `FindSphereCollisions` query a world. Hits of a body without an object are left out.

## IVP sources

| Folder | Content |
|---|---|
| `ivp_physics` | Environment, cores, objects, controllers, contacts and friction, impulses, materials, listeners |
| `ivp_collision` | Distances between bodies, ray and sphere queries, ledge solvers |
| `ivp_compact_builder` | Builders for hulls |
| `ivp_utility` | Hashes, vectors, memory, active values |

The classes have the names of the library. The friction solver is in `ivp_physics/ivp_friction_solver.*`, the equation solver that it uses in `ivp_great_matrix.*`. [Deviations](../deviations.md), [fixed bugs](../retail_bugs_fixed.md) and [kept bugs](../retail_bugs_kept.md) list the differences from the original.
