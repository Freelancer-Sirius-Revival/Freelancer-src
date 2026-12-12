---
title: Shared game object classes
summary: CObject and the game objects of Common.dll that client and server share: simple objects, equipped objects, ships, solars, loot, asteroids and projectiles.
icon: class
root: CObject
subjects: [ships, projectiles-damage-and-shields, physics-and-collision]
---
Every object in space is a [[CObject]] of Common.dll, allocated from per-class heaps and found by id. The server wraps each one in a [[CSrvGameObject]], the client in a [[CClientGameobj]]; the [server object tree](#/tree/server-objects) and the [client object tree](#/tree/client-objects) mirror this one.

## Classes
- [[CObject]] (class): the base of every game object: engine instance, archetype, transform, physics body and the per-class heaps.
- [[CDynamicAsteroid]] (physics): animated or scripted asteroid scenery, with no data of its own.
- [[CEquipmentObj]] (gun): a bare object for the mesh of a mounted gun.
- [[CSimple]] (physics): adds the id, hit points, owner player, current zone and the creation of the physics body.
- [[CAsteroid]] (physics): a static asteroid that an asteroid cube of a field spawns.
- [[CEqObj]] (station): adds equipment, collision groups, cargo, docking, fuses and the behavior interface.
- [[CShip]] (ship): adds the body's controller, steering, thrust power, formation and target watchers and the trade-lane state.
- [[CSolar]] (station): adds what fixed objects need: jump gate destinations, trade-lane neighbours, atmosphere and loadout.
- [[CLoot]] (loot): a container in space with its contents, units and owner.
- [[CProjectile]] (missile): adds the owner, the lifetime and the time in which the owner cannot be hit.
- [[CCounterMeasure]] (missile): a flare or decoy that diverts missiles.
- [[CMine]] (missile): a mine.
- [[CMunition]] (missile): the layer of guided and beam weapons; it adds only the munition archetype.
- [[CBeam]] (gun): a gun round: collision group, velocity and positions, without a physics body.
- [[CGuided]] (missile): a missile: target watch, sub-target, seeker and motor.
