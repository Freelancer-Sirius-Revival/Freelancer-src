# Weapon equipment sections and hardpoint-type names

The equipment files define launchers and their projectiles in separate sections. Ships, guns, munitions and shield generators share a table of hardpoint types. See [equipment](archetypes-and-equipment.md) for shared keys and [ships](archetypes-ships-solars-asteroids.md) for mounting rules.

**File locations.** Each `equipment` entry in [freelancer.ini](freelancer-ini.md) under `[Data]` names a file. Examples in `bin\freelancer.ini` include `equipment\weapon_equip.ini` and `equipment\prop_equip.ini`. `Archetype::LoadEquipment` accepts all equipment sections in any of these files.

**Load order.** References in `inherit` and `loot_appearance` must point to records already loaded. The game resolves `projectile_archetype` and `motor` IDs later, when calculating range or using the equipment.

## Launcher keys (`Gun`, `MineDropper`, `CounterMeasureDropper`)

All three sections are `Launcher` records: `Root` + `Equipment` + `CAttachedEquipmentArchetype` keys (see the equipment page) plus the keys below ([ArchetypeWeapons.cpp](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp)).

| Key | Type | Default | Meaning |
|---|---|---|---|
| `damage_per_fire` | float | 0.0 | No effect. `hull_damage` and `energy_damage` of the munition set the damage. |
| `power_usage` | float | 0.0 | Energy that each barrel uses for a shot, from the ship's power. The launcher fires only if the power is enough for all barrels. |
| `refire_delay` | float | 0.0 | Seconds between shots. A `[Gun]` without a value above 0 fires in each frame and gives an error line. |
| `muzzle_velocity` | float | 0.0 | Speed of the projectile in m/s, added to the speed of the ship. It also sets how far an unguided gun aims ahead of a moving target. A munition without `motor` has a range of `lifetime * muzzle_velocity`. |
| `projectile_archetype` | id (whole value) | 0 | Nickname of the projectile: a `Munition` for a `Gun`, a `Mine` for a `MineDropper`, a `CounterMeasure` for a `CounterMeasureDropper`. A launcher that names equipment of another class logs an error and has no projectile. |
| `use_animation` | cstr (whole value) | empty | Animation of the launcher's model, played when it fires. With an underscore before the name, an animation of the ship or station that carries the launcher is played (decomp only). |

`MineDropper` has no other keys.

## `[Gun]`

Source: [ArchetypeWeapons.cpp](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp).

Launcher keys plus:

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `dispersion_angle` | float, degrees | 0.0 | Largest random deviation of a shot from the aim direction. |
| `auto_turret` | bool | false | `true`: gun is a turret, and its hardpoint type is `hp_turret`. |
| `turn_rate` | float, degrees/s | 15 | Speed at which the gun turns and tilts towards its target. |
| `muzzle_cone` | float, degrees | `MUZZLE_CONE_ANGLE` | Not in the original. The gun's own [`MUZZLE_CONE_ANGLE`](goods-loadouts-constants.md): largest angle between the first barrel and the aim point at which the gun fires. Without the line, or with a negative value, `[Constants] MUZZLE_CONE_ANGLE` applies. 180 allows every direction. 0 is a value of its own and does not fall back to `MUZZLE_CONE_ANGLE`; rounding then decides whether a shot straight ahead is allowed. `inherit` copies the value. See [firing angle](../deviations.md#weapons-equipment-and-objects). |
| `gun_azimuth` | float `[0]` min, float `[1]` max, degrees | 0, 0 | No effect. The joints of the gun's model limit its movement. |
| `gun_elevation` | float `[0]` min, float `[1]` max, degrees | 0, 0 | No effect. The joints of the gun's model limit its movement. |
| `hp_gun_type` | list of hardpoint-type names (`str[0..n]`) | empty list | Hardpoint types that the gun fits, separated by commas. An unknown name is skipped and logged. Repeated keys **add** types. Without this key the gun fits 23 types: `hp_gun`, `hp_gun_special_1..10`, `hp_turret_special_1..10` and `hp_torpedo_special_1..2`. |

`CGunArchetype::GetHPType` returns `hp_turret` when `auto_turret = true`, none when `projectile_archetype` is empty or names no record (logged once per gun), and otherwise the `hp_type` of the referenced `Munition`.

## `[CounterMeasureDropper]`

Launcher keys plus:

| Key | Type | Default | Meaning |
|---|---|---|---|
| `ai_range` | float | 0.0 | Distance in metres at which the AI of the ship notices an incoming missile. Only guided munitions that target this ship and are on its scanner count. `0`: this dropper does not warn the AI. |

## Projectile keys (`Munition`, `Mine`, `CounterMeasure`)

`Projectile` is a `Root` + `Equipment` record (not attached equipment).

| Key | Type | Default | Meaning |
|---|---|---|---|
| `lifetime` | float | 0.0 | Seconds until the projectile disappears. |
| `owner_safe_time` | float | -1.0 | Seconds after launch in which a guided munition or mine does not detonate on its owner. Mines [spare the ships of the owner's player group](../deviations.md#weapons-equipment-and-objects) as well. Afterwards mines and countermeasures can also collide with the owner. `0`: no protection. Negative value: protection never ends. |
| `requires_ammo` | bool | false (`Mine` and `CounterMeasure`: true) | `true`: each shot uses one unit of this projectile per barrel from the ship's cargo. Without enough units the launcher does not fire. `false`: no ammunition needed. |
| `force_gun_ori` | bool | false | `true`: launcher fires straight along its barrel. `false`: it fires at the aim point. |
| `ammo_limit` | int | `MAX_PLAYER_AMMO` | Not in the original. Largest number of units of this projectile that a ship carries. Without the line, or with -1, `[Constants] MAX_PLAYER_AMMO` applies. The `*` and `/` forms of adoxa's AmmoLimit plugin are not supported and read as 0. `inherit` copies the value. See [ammo limits](../deviations.md#weapons-equipment-and-objects). |
| `loot_appearance` | equipment nickname | none (the projectile itself) | Equipment whose model is shown when this projectile is loot. Define it before this section, because the name is looked up at once. |

## `[Munition]`

Munitions accept the shared projectile keys. Their default object type is `BULLET`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `damage` or `hull_damage` | float | 0.0 | Hit points that the hull, a collision group or a piece of equipment loses when it is hit. A shield loses this value * `[ShieldEquipConsts] HULL_DAMAGE_FACTOR` + `energy_damage`, multiplied by the shield factor of `weapon_type`. Both spellings set the same value. A negative value [repairs](../deviations.md#weapons-equipment-and-objects) what the munition hits; a shield takes damage by its size. |
| `energy_damage` | float | 0.0 | Energy drained from the target's power on a hit that is not on a shield. On a shield it adds to the shield damage (see `damage`). |
| `weapon_type` | id (whole value) | 0 | Makes the munition stronger or weaker against types of shield: nickname of a `[WeaponType]` in `WeaponModDB.ini`. Its `shield_mod` for the `shield_type` of the target multiplies the shield damage. For several shield generators, the average counts. Without an entry the factor is 1.0. |
| `motor` | id (whole value) | 0 | `[Motor]` nickname. Without a motor, the range is `lifetime * muzzle_velocity`. |
| `seeker` | `dumb` \| `lock` | none (0) | Makes the munition guided. `lock`: it homes in on the target that the gun has locked. `dumb`: it does not home in, but counts as a guided munition. Any other value: unguided. Upper and lower case do not matter. |
| `time_to_lock` | float | 0.0 | `seeker = lock`: seconds that the gun must aim at a target before it is locked. A munition fired earlier does not home in. |
| `seeker_range` | float | 0.0 | Distance in metres at which a guided munition can follow its target. With `seeker = lock` and `seeker_fov_deg` above 0, it is also shown as the range of the weapon. |
| `seeker_fov_deg` | float, degrees | 0 | A guided munition follows its target only while the angle between its nose and the target is at most this value. |
| `max_angular_velocity` | float | 100.0 | Highest turn rate of a guided munition in radians per second. |
| `detonation_dist` | float | 0.0 | Distance in metres at which the guided munition detonates near an object. Its owner does not count during `owner_safe_time`. `0`: no proximity fuse. |
| `hp_type` | hardpoint-type name (`str[0]`) | `hp_gun` (4) | Hardpoint type of a gun that fires this munition, unless the gun has `auto_turret`. An unknown name counts as `hp_gun` and is logged. |
| `cruise_disruptor` | bool | false | `true`: every ship that the explosion of this guided munition damages drops out of cruise. `[EngineEquipConsts] CRUISE_DISRUPT_TIME` then starts for that ship. |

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
| `linear_drag` | float | 0.0 | Drag that slows the mine down. A heavier mine slows down less. A mine that homes in is not slowed. |
| `detonation_dist` | float | 0.0 | Distance in metres at which the mine detonates near an object. It notices only objects within `seek_dist`. With `seek_dist = 0` it notices none and does not detonate by distance. |
| `seek_dist` | float | 0.0 | Distance in metres at which the mine starts to home in. |
| `acceleration` | float | -1.0 | Largest speed gain in m/s^2 while the mine moves towards its target. `-1`: no limit. |
| `top_speed` | float | 40.0 | Speed in m/s up to which the mine accelerates towards its target. |

## `[CounterMeasure]`

Countermeasures accept the shared projectile keys and three additional settings.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `linear_drag` | float | 0.0 | Drag that slows the countermeasure down. A heavier one slows down less. |
| `range` | float | 0.0 | Radius in metres in which the countermeasure can divert guided munitions. They are checked once, at launch. Munitions of its owner are not diverted. |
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

The two torpedo specials are in swapped order (`_1` = 0x24, `_2` = 0x23). A `Ship hp_type` line with a name that is not in the table is skipped with an error line.
