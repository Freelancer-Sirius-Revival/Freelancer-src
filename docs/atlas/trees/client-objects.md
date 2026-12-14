---
title: Client object classes
summary: CClientGameobj subclasses add rendering, audio and server requests to shared game objects.
icon: render
root: CClientGameobj
subjects: [ships, rendering, effects-and-lights]
---
For each [[CObject]] in space the client creates a wrapper to draw the model, play sounds and effects, handle explosions and send player requests to the server. These classes mirror the [shared object hierarchy](#/tree/objects).

## Classes
- [[CClientGameobj]] (class): tracks the object, sounds, effects, impacts and nebula fog and submits draw calls.
- [[CCliDynamicAsteroidGameobj]] (physics): a free-flying rock placed near the camera, faded and recycled.
- [[CCliMedAsteroidGameobj]] (physics): one live asteroid of an active field cube.
- [[CClientDebrisGameobj]] (effect): a flying wreck piece that explodes or vanishes at the end of its life.
- [[CClientSimpleGameobj]] (class): wraps simple objects without adding fields.
- [[CClientEquippedObj]] (gun): adds equipment effects, fuses, gun sub-targets and the weapon and equipment calls.
- [[CClientShipGameobj]] (ship): adds jumps, docking, trade lanes, the pilot mesh and the ship's requests to the server.
- [[CClientSolarGameobj]] (station): adds stars, jump gate effects and the waypoint marker of a solar.
- [[CClientLootGameobj]] (loot): a loot crate.
- [[CClientProjectileGameobj]] (missile): runs the constant effect of the projectile's archetype.
- [[CClientCounterMeasureGameobj]] (missile): a countermeasure.
- [[CClientMineGameobj]] (missile): a mine.
- [[CClientMunitionGameobj]] (missile): a projectile whose hits are reported to the server.
- [[CClientBeamGameobj]] (gun): a gun's bolt with its beam effect.
- [[CClientGuidedGameobj]] (missile): a guided missile.
