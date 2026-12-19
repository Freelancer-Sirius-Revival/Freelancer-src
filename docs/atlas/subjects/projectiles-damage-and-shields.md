---
title: Projectiles, damage and shields
summary: Projectile simulation, countermeasures, hit reports, shields and destruction effects.
icon: missile
order: 3
guides: [netcode-authority, ship-explosions-and-debris]
---
Freelancer creates each projectile from its archetype. A projectile can be a round or beam ([[CMunition]]), a missile ([[CGuided]]), a mine or a countermeasure. Clients report hits from their own rounds. The server records damage per component in a [[DamageList]], applies it to the hull, parts, equipment, shields or power supply and triggers fuses for destroyed components.

## Entry points
- [[CProjectile]]: base class storing owner, lifetime and archetype.
- [[Archetype::CMunitionArchetype]]: reads hull and energy damage, seeker, lifetime and weapon type from `[Munition]`. Shield resistance depends on weapon type.
- [[CStarSystem::MunitionCollision]]: processes a reported hit and builds the damage list on the server.
- [[CSrvEqObj::MunitionHit]]: routes a hit to hull, collision group, equipment or shield.
- [[DamageList]]: records damage and destruction for each part.
- [[CSrvEqObj::ApplyDamageList]]: applies a damage list, tells the clients and destroys what has no hit points left.
- [[CEShield]]: the shield sub-object of a ship, which absorbs hits while it is up.
- [[CSrvGuided]]: server simulation of missile arming, guidance and detonation.
- [[CClientBeamGameobj::ReportCollisionToServer]]: reports a hit from the client's own projectile.

## Modules
- Common: the projectile objects in [[src/Game/Common/Objects/Projectile.cpp]], [[DamageList]] and the shield equipment.
- Server: hits, damage and destruction in [[src/Game/Server/Space/SrvEqObjDamage.cpp]], missiles and rounds in [[src/Game/Server/Space/Guided.cpp]], the fuse database in [[src/Game/Server/ServerFuse.cpp]].
- Freelancer: the client projectiles in [[src/Freelancer/Client/Space/Objects/Munition.cpp]], hit effects and the client fuses.

## Data files
- DATA/EQUIPMENT/weapon_equip.ini [Munition] [Motor] [Explosion] [Mine]: rounds, missile motors, explosions and mines.
- DATA/EQUIPMENT/misc_equip.ini [CounterMeasure]: countermeasure flares.
- DATA/EQUIPMENT/weaponmoddb.ini [WeaponType]: how much each shield type resists each weapon type.
- DATA/constants.ini [ShieldEquipConsts]: shield constants, including the multiplier for hull damage against shields.
- DATA/FX/fuse.ini [fuse] [destroy_group] [start_effect]: fuse actions for destroyed parts and objects.
