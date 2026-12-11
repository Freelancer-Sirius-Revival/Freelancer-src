---
title: Projectiles, damage and shields
summary: Rounds, missiles, mines and countermeasures in flight, the hit report, the damage list, shields and the fuses that run when parts are destroyed.
icon: missile
order: 3
guides: [netcode-authority]
---
A shot becomes a projectile object: a [[CMunition]] round or beam, a [[CGuided]] missile, a mine or a countermeasure, built from its munition archetype. Clients detect the hits of their own rounds and report them; the server turns each hit into a [[DamageList]] of hit points per sub-object, routes it to hull, parts, equipment, shield and power, and lights the fuses of what is destroyed.

## Start here
- [[CProjectile]]: the base of every projectile: owner, lifetime and the projectile archetype.
- [[Archetype::CMunitionArchetype]]: a `[Munition]` section: hull and energy damage, seeker, lifetime and the weapon type that shields resist.
- [[CStarSystem::MunitionCollision]]: the server's entry for a reported hit: the impact record and the damage list.
- [[CSrvEqObj::MunitionHit]]: routes a hit to hull, collision group, equipment or shield.
- [[DamageList]]: the record of damage per sub-object with the fate of each part.
- [[CSrvEqObj::ApplyDamageList]]: applies a damage list, tells the clients and destroys what has no hit points left.
- [[CEShield]]: the shield sub-object of a ship, which absorbs hits while it is up.
- [[CSrvGuided]]: the server's missile: arming, seeking and exploding.
- [[CClientBeamGameobj::ReportCollisionToServer]]: where a client reports a hit of its own round.

## Where it lives
- Common: the projectile objects in [[src/Game/Common/Objects/Projectile.cpp]], [[DamageList]] and the shield equipment.
- Server: hits, damage and destruction in [[src/Game/Server/Space/SrvEqObjDamage.cpp]], missiles and rounds in [[src/Game/Server/Space/Guided.cpp]], the fuse database in [[src/Game/Server/ServerFuse.cpp]].
- Freelancer: the client projectiles in [[src/Freelancer/Client/Space/Objects/Munition.cpp]], hit effects and the client fuses.

## Data files
- DATA/EQUIPMENT/weapon_equip.ini [Munition] [Motor] [Explosion] [Mine]: rounds, missile motors, explosions and mines.
- DATA/EQUIPMENT/misc_equip.ini [CounterMeasure]: countermeasure flares.
- DATA/EQUIPMENT/weaponmoddb.ini [WeaponType]: how much each shield type resists each weapon type.
- DATA/constants.ini [ShieldEquipConsts]: the shield constants, among them the factor of hull damage against shields.
- DATA/FX/fuse.ini [fuse] [destroy_group] [start_effect]: fuses: what happens when a part or a whole object is destroyed.
