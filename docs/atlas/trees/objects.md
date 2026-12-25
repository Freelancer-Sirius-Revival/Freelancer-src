---
title: Shared game object classes
summary: Common.dll supplies the shared CObject hierarchy for ships, solars, asteroids, cargo and projectiles.
icon: class
root: CObject
subjects: [ships, projectiles-damage-and-shields, physics-and-collision]
---
Common.dll allocates each [[CObject]] from a per-class heap and looks it up by ID. Both the [server](#/tree/server-objects) and [client](#/tree/client-objects) mirror this hierarchy with their own wrappers, [[CSrvGameObject]] and [[CClientGameobj]] respectively.

## Classes
- [[CObject]] (class): manages the engine instance, archetype, transform, physics body and per-class heaps.
- [[CDynamicAsteroid]] (physics): an asteroid that flies freely near the camera, with no data of its own.
- [[CEquipmentObj]] (gun): a bare object for the mesh of a mounted gun.
- [[CSimple]] (physics): adds the ID, hit points, owner player, current zone and the creation of the physics body.
- [[CAsteroid]] (physics): a static asteroid spawned in one cube of an asteroid field.
- [[CEqObj]] (station): adds equipment, collision groups, cargo, docking, fuses and the behaviour interface.
- [[CShip]] (ship): adds the body's controller, steering, thrust power, formation and target watchers and the trade lane state.
- [[CSolar]] (station): stores jump destinations, adjacent lane rings, atmosphere and loadout for fixed objects.
- [[CLoot]] (loot): a container in space with its contents, units and owner.
- [[CProjectile]] (missile): adds the owner, the lifetime and the time in which the owner cannot be hit.
- [[CCounterMeasure]] (missile): a flare or decoy that diverts missiles.
- [[CMine]] (missile): a mine.
- [[CMunition]] (missile): the layer of guided and beam weapons; it adds only the munition archetype.
- [[CBeam]] (gun): a gun round: collision group, velocity and positions, without a physics body.
- [[CGuided]] (missile): a missile: target watch, sub-target, seeker and motor.
