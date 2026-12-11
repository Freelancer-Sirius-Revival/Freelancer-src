---
title: The server object tree
summary: CSrvGameObject and the wrappers of Server.dll around the shared game objects: ships, solars, loot, projectiles and the live asteroids and mines of asteroid fields, with their damage, fuses and invincibility.
icon: server
root: CSrvGameObject
subjects: [network-and-server, projectiles-damage-and-shields]
---
On the server every object of a [[CStarSystem]] is a wrapper that holds the shared [[CObject]] and adds what only the server decides: damage, destruction, invincibility, fuses, docking and the answers to the calls of [[IObjAffect]]. The tree follows the [object tree](#/tree/objects); the server's per-equipment listeners are a separate family below [[CServerEquip]].

## Classes
- [[CSrvGameObject]] (server): the base: the wrapped object, its star system, hull damage, invincibility, destruction and the players who marked it.
- [[CSrvEqObj]] (station): adds equipment listeners, fuses, the dock queue, cargo decay, damage to shields, equipment and groups, and dropped loot.
- [[CSrvShip]] (ship): adds steering, formations, cruise, trade lanes, dock and launch requests, jettison and zone damage.
- [[CSrvSolar]] (station): adds the arrival point of a jump into the system and the solar's own handling of hits and destruction.
- [[CSrvLoot]] (loot): adds commodity decay, a lifetime while no player is near and the split of an overfull cargo pod.
- [[CSrvProjectile]] (missile): the base of the projectile wrappers; it adds nothing.
- [[CSrvCounterMeasure]] (missile): adds the pass that diverts other owners' guided missiles in range onto the countermeasure.
- [[CSrvMine]] (missile): adds a proximity phantom that triggers on a hostile ship and, for a seeking mine, the acceleration toward it.
- [[CSrvMunition]] (missile): the base of bullets and guided missiles; it adds nothing.
- [[CSrvBullet]] (gun): a gun round, with its own update, hits and collision.
- [[CSrvGuided]] (missile): adds the motor as a physics controller, the seek toward the target, a proximity phantom and retargeting.
- [[SrvAsteroid::CSrvMedAsteroid]] (physics): stands in for a live asteroid of an active field cube and ignores all damage.
- [[SrvAsteroid::CSrvMedMine]] (physics): stands in for a mine of a field cube: a phantom that explodes near ships, with a recharge time.
