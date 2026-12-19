# Physics: `PhySys`, `CObject`, IVP

Freelancer uses Ipion Virtual Physics (IVP) to simulate movement and collisions. `PhySys` connects game objects such as `CObject`, `CShip` and `CBeam` to IVP. This page documents the physics worlds, the object and body wrappers and the layout of the IVP sources.

The decomp keeps the wrapper in `src/Game/Common/Physics/PhySys*.cpp` and `Collision.cpp`. `PhysicalSystem.cpp` manages each star system's physics world. As in the original, `Common.dll` links IVP statically. The IVP sources are in `src/ThirdParty/IVP/`. Function comments include original addresses and implementation details.

## Physics worlds and simulation steps

- `PhySys::Startup(systemID)` creates or reuses the system's `CPhysicalSystem` in `std::map<unsigned, CPhysicalSystem>` and increments its reference count. `Shutdown` releases one reference. The last release deletes the IVP environment. Removing the last world also releases its material.
- The class is `CPhysicalSystem : IVP_Listener_Object, IVP_Listener_Collision, IVP_Collision_Filter_Coll_Group_Ident`. Its fields are the system id, `IVP_Environment*`, a vector of `PhySys::CollisionEvent` (filled by `event_pre_collision`, cleared every tick, read by `GetCollisions`), a `set<CObject*>` of moving objects (`MovingObjectCount`) and a reference counter.
- The first `AddRef` builds the environment: creation parameters with the collision filter of the world and a `PhyPerfCounter` counter, `create_environment("digitalanvil", 0x11c2de34)`, PSI step = `1/PHYSICAL_SIM_RATE`, zero gravity, both listeners, anomaly limits and the look-ahead time of the range manager (`RMGR_LOOK_AHEAD_*`). `[PhySysConsts]` sets the values. Before the INI is loaded, `RMGR_LOOK_AHEAD_MIN_SECONDS_WORLD` and `RMGR_LOOK_AHEAD_MIN_SECONDS_INTRA` are `2.1 / PHYSICAL_SIM_RATE` and the other values have fixed defaults (`src/Game/Common/Core/Constants.cpp`).
- In single player, [CPhysicalSystem](../../src/Game/Common/Physics/PhysicalSystem.cpp) advances once per update, capping elapsed time at 99.9 ms. Multiplayer accumulates time until it exceeds 5.1 ms. It then processes steps of at most 99.9 ms and simulates any remainder above 0.01 ms. A 20 ms update therefore advances physics by 20 ms. Moving objects copy their transforms from IVP after each step.
- The physics constants are `[PhySysConsts]` in `constants.ini`: `PHYSICAL_SIM_RATE`, `ANOM_LIMITS_*`, `RMGR_*`, `DEFAULT_*_DAMPING`, `GOLEM_*`, `MATERIAL_FRICTION/ELASTICITY`, `MAX_SPAWNED_MINDIST_COUNT` and `RC_*`. The value of `MAX_SPAWNED_MINDIST_COUNT` is copied into `IVP_Mindist_Settings` (global `.data:0658aa10`).

## Objects and bodies

- `CObject` (`0x9c`) holds the class (`Class`), the archetype, a reference counter, a pointer to the IVP body, the part map (`PartMap`: part id to engine instance), a list of phantoms, `PhyCollisionStateManager*` and advisors (`advise`). The object registry is a list per class. `Alloc(class)` creates an object of the required type (`0x503` is `CShip`, `0x2001` is `CEquipmentObj`, `0x67` is `CBeam`, `0xa7` is `CGuided`, and so on). `Find`, `FindFirst` and `FindNext` walk the list. The destructor detaches advisors and phantoms, and calls `PhySys::DeactivatePhysics` and `CRootArchetype::Release`.
- `PhySys::BuildIVPReal(object, CreateParms)` creates a body (a hull from `.sur`, `IVP_Real_Object` through the builders in `src/ThirdParty/IVP/ivp_compact_builder`). `BuildIVPSphere` creates a sphere body. `CreateParms` is 13 dwords. Mass, inertia, damping, impulses, `Attach` and `Detach` (compound cores), `BeamR`, collision groups and states go through the methods of `IVP_Real_Object` and `IVP_Core`.
- Phantoms (`PhySys::CPhantom`) are an IVP body and a `CObjectCB` listener. The queries are `FindRayCollisions`, `FindRayIntersect` and `FindSphereCollisions` (`IVP_Ray_Solver_Min_Hash`, `IVP_Sphere_Object_Query`), and `GenerateCollisions` for rays (`CPhysicalSystem::GenerateCollisions`).
- Controllers (`PhySys::CController`, `RCBegin`, `RCSet` and `RCEnd` for remote correction) work with the first registered core. `CRemotePhysicsSimulation` is the network part.
- `PhyArch` stores the parts from `.sur` (extents, `!fxd`, the hardpoint list). `CRootArchetype::GetPhyPart(id)` looks up a part, and `GetDefaultPart()` returns the unit box.

## IVP in the decomp (`src/ThirdParty/IVP`)

| Directory | Contents |
|---|---|
| `ivp_physics` | environment, cores, objects, controllers, contact point/friction, impulses, materials, listeners, hull manager, simulation manager |
| `ivp_collision` | mindist (creation, minimisation, manager, complex mindist, contact frame), listmanager topology, ray/sphere queries, ledge solvers |
| `ivp_compact_builder` | compact hull builders (pointsoup, ledgesoup, polygon_convex) |
| `ivp_utility` | hashes, vectors, memory, active values, message router |

The original `IVP_ListManager` corresponds to Ipion's `IVP_Friction_System`. The contact point is `IVP_Contact_Point`, and its contact frame is `IVP_Impact_Solver_Long_Term` (0xd8). Both are declared in `ivp_mindist.h`. `IVP_Linear_Constraint_Solver` and `IVP_Great_Matrix_Many_Zero` (`ivp_physics/ivp_great_matrix.*`) are the linear friction solver (Dantzig-like).

## Known differences

- The `Heap::Malloc` pools of the original are replaced by `new`. Containers are modern STL. `EquipManager` stores its lists by pointer.
- The deliberate differences in behaviour from the original are in [deviations.md](../deviations.md). See [fixed bugs](../retail_bugs_fixed.md) and [kept bugs](../retail_bugs_kept.md).
