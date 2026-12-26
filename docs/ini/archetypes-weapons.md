# Weapon equipment sections and hardpoint-type names

The equipment files define launchers and their projectiles in separate sections. Ships, guns, munitions and shield generators share a table of hardpoint types. See [equipment](archetypes-and-equipment.md) for shared keys and [ships](archetypes-ships-solars-asteroids.md) for mounting rules.

**File locations.** Each `equipment` entry in [freelancer.ini](freelancer-ini.md) under `[Data]` names a file. Examples in `bin\freelancer.ini` include `equipment\weapon_equip.ini` and `equipment\prop_equip.ini`. `Archetype::LoadEquipment` accepts all equipment sections in any of these files.

**Load order.** References in `inherit` and `loot_appearance` must point to records already loaded. The game resolves `projectile_archetype` and `motor` IDs later, when calculating range or using the equipment.

## Launcher keys (`Gun`, `MineDropper`, `CounterMeasureDropper`)

All three sections are `Launcher` records: `Root` + `Equipment` + `CAttachedEquipmentArchetype` keys (see the equipment page) plus the keys below ([ArchetypeWeapons.cpp](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp)).

| Key | Type | Default | Meaning |
|---|---|---|---|
| `damage_per_fire` | float | 0.0 | Damage value of one shot. Stored, but no code in `src/` reads it. |
| `power_usage` | float | 0.0 | Energy per barrel taken from the ship's power for each shot. The launcher fires only while the ship has at least barrels * `power_usage` (`CELauncher::PowerNeedsMet`, `DrawPower`). |
| `refire_delay` | float | 0.0 | Seconds between shots. |
| `muzzle_velocity` | float | 0.0 | Projectile speed in m/s along the aim direction, added to the ship's velocity (`CELauncher::ComputeLaunchInfoOneBarrel`). The gun's lead calculation for unguided munitions and the range `lifetime * muzzle_velocity` of a munition without `motor` use it too. |
| `projectile_archetype` | id (whole value) | 0 | Nickname of the projectile: a `Munition` for a `Gun`, a `Mine` for a `MineDropper`, a `CounterMeasure` for a `CounterMeasureDropper`. A launcher that names equipment of another class logs an error and has no projectile. |
| `use_animation` | cstr (whole value) | empty | Animation of the launcher's model, played when it fires. In the decomp, an underscore before the name plays the animation of the ship or station that carries the launcher. |

`MineDropper` has no other keys.

## `[Gun]`

Source: [ArchetypeWeapons.cpp](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp).

Launcher keys plus:

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `dispersion_angle` | float, degrees | 0.0 | Largest random deviation of each shot from the aim direction: `CEGun` tilts the projectile velocity by a random angle between 0 and this value. |
| `auto_turret` | bool | false | Gun is a turret (its hardpoint type becomes `hp_turret`). |
| `turn_rate` | float, degrees/s | 15 | Turn speed of the gun's yaw and pitch joints: `CEGun::CJointChannel::Tick` moves each joint towards the aim angle by at most this rate. |
| `muzzle_cone` | float, degrees | `MUZZLE_CONE_ANGLE` | Not in the original. The gun's own [`MUZZLE_CONE_ANGLE`](goods-loadouts-constants.md): the gun refuses the shot when the aim point is further than this angle off its first barrel's direction (`CEGun::CanFire`). Without the line, or with a negative value, `[Constants] MUZZLE_CONE_ANGLE` applies. 180 allows every direction. 0 is a value of its own and does not fall back to `MUZZLE_CONE_ANGLE`; rounding then decides whether a shot straight ahead is allowed. `inherit` copies the value. See [firing angle](../deviations.md#weapons-equipment-and-objects). |
| `gun_azimuth` | float `[0]` min, float `[1]` max, degrees | 0, 0 | Read and stored; no code uses the limits. |
| `gun_elevation` | float `[0]` min, float `[1]` max, degrees | 0, 0 | Read and stored; no code uses the limits. |
| `hp_gun_type` | list of hardpoint-type names (`str[0..n]`) | empty list | Hardpoint types the gun fits, one per parameter up to the first empty one. A name that is not in the table is skipped without a message. Repeated keys **append**. An empty list means the built-in list of 23 types (`hp_gun`, `hp_gun_special_1..10`, `hp_turret_special_1..10`, `hp_torpedo_special_1..2`). |

`CGunArchetype::GetHPType` returns `hp_turret` when `auto_turret = true`, none when `projectile_archetype` is empty or names no record (logged once per gun), and otherwise the `hp_type` of the referenced `Munition`.

## `[CounterMeasureDropper]`

Launcher keys plus:

| Key | Type | Default | Meaning |
|---|---|---|---|
| `ai_range` | float | 0.0 | Distance in metres at which the dropper reports an incoming missile: a guided munition in the owner's scanner list that targets the owner and is closer than this raises `INCOMING_MISSILE_DETECTED` for the AI; 0 disables the check. |

## Projectile keys (`Munition`, `Mine`, `CounterMeasure`)

`Projectile` is a `Root` + `Equipment` record (not attached equipment).

| Key | Type | Default | Meaning |
|---|---|---|---|
| `lifetime` | float | 0.0 | Seconds the projectile lives. |
| `owner_safe_time` | float | -1.0 | Seconds after launch during which a guided munition or mine does not detonate on its owner. Mines spare the ships of the owner's player group as well. When the time ends, mines and countermeasures leave the owner's collision group. A negative value (the default) keeps the protection for the projectile's whole life, 0 gives none (`CProjectile::IsOwnerSafe`). |
| `requires_ammo` | bool | false (`Mine` and `CounterMeasure`: true) | When true, the launcher fires only while the ship carries this projectile as cargo, at least one unit per barrel, and each shot removes one unit per barrel (`CELauncher::AmmoNeedsMet`, `DrawAmmoFromCargo`). |
| `force_gun_ori` | bool | false | When true, the launcher fires straight along its barrel (`FireForward`) instead of at the aim point, on server and client. |
| `ammo_limit` | int | `MAX_PLAYER_AMMO` | Not in the original. Most units of this projectile a ship carries. Without the line, or with -1, `[Constants] MAX_PLAYER_AMMO` applies. The `*` and `/` forms of adoxa's AmmoLimit plugin are not supported and read as 0. `inherit` copies the value. See [ammo limits](../deviations.md#weapons-equipment-and-objects). |
| `loot_appearance` | equipment nickname | none (the projectile itself) | Equipment whose model is shown as loot (resolved at read time). |

## `[Munition]`

Munitions accept the shared projectile keys. Their default object type is `BULLET`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `damage` or `hull_damage` | float | 0.0 | Hit points removed from the hull, collision group or equipment the munition hits (`CSrvEqObj::MunitionHit`). A shield takes this value * `[ShieldEquipConsts] HULL_DAMAGE_FACTOR` + `energy_damage`, multiplied by the `weapon_type` modifier. Both spellings set the same field. A negative value [repairs](../deviations.md#weapons-equipment-and-objects) what the munition hits; a shield takes damage by its size. |
| `energy_damage` | float | 0.0 | Energy drained from the target's power on a hit that is not on a shield. On a shield it adds to the shield damage (see `damage`). |
| `weapon_type` | id (whole value) | 0 | `[WeaponType]` nickname in `WeaponModDB.ini`: on a shield hit the server multiplies the damage by that type's `shield_mod` for each generator's `shield_type`, averaged over the generators. A missing entry gives 1.0 (`CEShield::GetWeaponModifier`). |
| `motor` | id (whole value) | 0 | `[Motor]` nickname; empty means no motor (range = `lifetime * muzzle_velocity`). |
| `seeker` | `dumb` \| `lock` | none (0) | `dumb` = 1, `lock` = 2 (case-insensitive), any other value = 0 (not seeking). A non-zero seeker changes the object type to `GUIDED`, otherwise `BULLET`. |
| `time_to_lock` | float | 0.0 | With `seeker = lock`: seconds the gun has to hold the target before a launched munition receives it as its target (`CEGun` lock timer). |
| `seeker_range` | float | 0.0 | Distance in metres within which the guided munition's seeker sees its target (`CGuided::SeekerCanSee`). For a `lock` seeker with `seeker_fov_deg` above 0, `CEGun::GetMunitionRange` reports it as the weapon range. |
| `seeker_fov_deg` | float, degrees | 0 | The seeker sees a target only when the angle between the munition's nose and the target direction is at most this value (`CGuided::SeekerCanSee`). |
| `max_angular_velocity` | float | 100.0 | Highest turn rate in radians per second that the server's homing steering of a guided munition requests (`CSrvGuided`). |
| `detonation_dist` | float | 0.0 | Proximity fuse radius in metres: above 0, the server gives the guided munition a sphere of this radius that detonates it when an object enters, except the owner while `owner_safe_time` runs. |
| `hp_type` | hardpoint-type name (`str[0]`) | `hp_gun` (4) | Hardpoint type the munition belongs to. A name that is not in the table also gives 4. |
| `cruise_disruptor` | bool | false | When true, the guided munition's explosion has the cause `CRUISE_DISRUPTER`, which takes every ship it damages out of cruise (the server for NPC ships, the client for the player's ship) and starts `[EngineEquipConsts] CRUISE_DISRUPT_TIME`. |

Example (synthetic):

```ini
[Munition]
nickname = demo_missile
hull_damage = 300
seeker = lock
seeker_range = 1500
seeker_fov_deg = 30
time_to_lock = 2
motor = demo_motor
lifetime = 6
hp_type = hp_torpedo
```

## `[Mine]`

Mines accept the shared projectile keys. Their default object type is `MINE`.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `linear_drag` | float | 0.0 | Linear drag of the mine: its physics body gets the damping `linear_drag / mass`, which the seeking push compensates. |
| `detonation_dist` | float | 0.0 | Distance in metres between the mine and the closest intruder inside its `seek_dist` sphere at which the server detonates the mine. With `seek_dist = 0` the mine has no such sphere (`CSrvMine::Arm`). |
| `seek_dist` | float | 0.0 | Distance in metres at which the mine starts to home in. |
| `acceleration` | float | -1.0 | Largest speed gain in m/s^2 while the mine moves towards its target. Exactly -1 means no limit (`CSrvMine::do_simulation_controller`). |
| `top_speed` | float | 40.0 | Speed in m/s towards the target up to which the seeking mine accelerates. |

## `[CounterMeasure]`

Countermeasures accept the shared projectile keys and three additional settings.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `linear_drag` | float | 0.0 | Linear drag of the countermeasure: its physics body gets the damping `linear_drag / mass`. |
| `range` | float | 0.0 | Radius in metres of the sphere around the countermeasure, checked once when it enters the system, in which guided munitions of other owners may be diverted to it (`CSrvCounterMeasure::DivertMissiles`). |
| `diversion_pctg` | int (float truncated) | 0 | Chance (percent) that a missile is diverted. |

## Hardpoint-type names

The 63 names ([Archetype.cpp](../../src/Game/Common/Archetypes/Archetype.cpp)) are matched case-insensitively. Used by `Gun hp_gun_type`, `Munition hp_type`, `ShieldGenerator hp_type` / `hp_shield_type` and `Ship hp_type` (the ship's first parameter).

| Name | Value | Name | Value |
|---|---|---|---|
| `hp_gun` | 4 | `hp_shield_generator` | 5 |
| `hp_fighter_shield_generator` | 6 | `hp_elite_shield_generator` | 7 |
| `hp_freighter_shield_generator` | 8 | `hp_thruster` | 9 |
| `hp_torpedo` | 0xa | `hp_mine_dropper` | 0xb |
| `hp_countermeasure_dropper` | 0xc | `hp_turret` | 0xd |
| `hp_cargo_pod` | 0xe | `hp_gun_special_1` ... `hp_gun_special_10` | 0xf ... 0x18 |
| `hp_turret_special_1` ... `hp_turret_special_10` | 0x19 ... 0x22 | `hp_torpedo_special_2` | 0x23 |
| `hp_torpedo_special_1` | 0x24 | `hp_fighter_shield_special_1` ... `_10` | 0x25 ... 0x2e |
| `hp_elite_shield_special_1` ... `_10` | 0x2f ... 0x38 | `hp_freighter_shield_special_1` ... `_10` | 0x39 ... 0x42 |

The two torpedo specials are in swapped order (`_1` = 0x24, `_2` = 0x23). A `Ship hp_type` line with a name that is not in the table is skipped without a message.
