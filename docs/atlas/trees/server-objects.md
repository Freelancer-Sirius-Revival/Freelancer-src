---
title: Server object classes
summary: CSrvGameObject subclasses handle damage, fuses, docking and destruction in Server.dll.
icon: server
root: CSrvGameObject
subjects: [network-and-server, projectiles-damage-and-shields]
---
Each [[CStarSystem]] wraps its shared [[CObject]] instances in server objects. These handle damage, destruction, invincibility, fuses, docking and [[IObjAffect]] calls. The classes mirror the [shared object hierarchy](#/tree/objects). Equipment listeners derive separately from [[CServerEquip]].

## Classes
- [[CSrvGameObject]] (server): tracks the object, system, hull damage, invincibility, destruction and players who marked the object.
- [[CSrvEqObj]] (station): adds equipment listeners, fuses, the dock queue, cargo decay, damage to shields, equipment and groups, and dropped loot.
- [[CSrvShip]] (ship): adds steering, formations, cruise, trade lanes, dock and launch requests, jettison and zone damage.
- [[CSrvSolar]] (station): adds the arrival point of a jump into the system and the solar's own handling of hits and destruction.
- [[CSrvLoot]] (loot): handles commodity decay, expiry when no player is nearby and splitting overfilled cargo pods.
- [[CSrvProjectile]] (missile): base class for projectile wrappers, with no extra fields.
- [[CSrvCounterMeasure]] (missile): adds the pass that diverts other owners' guided missiles in range onto the countermeasure.
- [[CSrvMine]] (missile): adds a volume that detects ships and solars. A seeking mine accelerates towards the nearest one. The owner is safe for a time after the launch.
- [[CSrvMunition]] (missile): base class for bullets and guided missiles, with no extra fields.
- [[CSrvBullet]] (gun): a gun round, with its own update, hits and collision.
- [[CSrvGuided]] (missile): adds the motor as a physics controller, the seek towards the target, a proximity phantom and retargeting.
- [[SrvAsteroid::CSrvMedAsteroid]] (physics): represents a live asteroid of an active field cube and ignores all damage.
- [[SrvAsteroid::CSrvMedMine]] (physics): represents a mine of a field cube: a phantom that explodes near ships, with a recharge time.
