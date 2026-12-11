---
title: The client object tree
summary: CClientGameobj and the game objects of freelancer.exe that hold a CObject on the client and add its models, effects, sounds and calls to the server.
icon: render
root: CClientGameobj
subjects: [ships, rendering, effects-and-lights]
---
On the client every object in space has a game object that holds the shared [[CObject]] and adds what only the client needs: effects, sounds, explosions, drawing and the calls the player's ship sends to the server. The tree follows the [object tree](#/tree/objects).

## Classes
- [[CClientGameobj]] (class): the base: the object, its effect list, sounds, hit effects, nebula fog and draw submission.
- [[CCliDynamicAsteroidGameobj]] (physics): a free-flying rock placed near the camera, faded and recycled.
- [[CCliMedAsteroidGameobj]] (physics): one live asteroid of an active field cube.
- [[CClientDebrisGameobj]] (effect): a flying wreck piece that explodes or vanishes at the end of its life.
- [[CClientSimpleGameobj]] (class): the game object of a simple object; it adds no data.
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
