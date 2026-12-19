# Weapon equipment sections and hardpoint-type names

The equipment files define launchers and their projectiles in separate sections. Ships, guns, munitions and shield generators share a table of hardpoint types. See [equipment](archetypes-and-equipment.md) for shared keys and [ships](archetypes-ships-solars-asteroids.md) for mounting rules.

**File locations.** Each `equipment` entry in [freelancer.ini](freelancer-ini.md) under `[Data]` names a file. Examples in `bin\freelancer.ini` include `equipment\weapon_equip.ini` and `equipment\prop_equip.ini`. `Archetype::LoadEquipment` accepts all equipment sections in any of these files and ignores case in section and key names. See [value notation](archetypes-and-equipment.md#value-notation-used-on-these-pages).

**Load order.** References in `inherit` and `loot_appearance` must point to records already loaded. The game resolves `projectile_archetype` and `motor` IDs later, when calculating range or using the equipment.

## Launcher keys (`Gun`, `MineDropper`, `CounterMeasureDropper`)

All three sections are `Launcher` records: `Root` + `Equipment` + `CAttachedEquipmentArchetype` keys (see the equipment page) plus the keys below ([ArchetypeWeapons.cpp:67](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L67)).

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `damage_per_fire` | float | 0.0 | Damage value of one shot. Stored, but no code in `src/` reads it. | [L72](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L72) |
| `power_usage` | float | 0.0 | Energy per barrel taken from the ship's power for each shot. The launcher fires only while the ship has at least barrels * `power_usage` (`CELauncher::PowerNeedsMet`, `DrawPower`). | [L78](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L78) |
| `refire_delay` | float | 0.0 | Seconds between shots. | [L84](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L84) |
| `muzzle_velocity` | float | 0.0 | Projectile speed in m/s along the aim direction, added to the ship's velocity (`CELauncher::ComputeLaunchInfoOneBarrel`). The gun's lead calculation for unguided munitions and the range `lifetime * muzzle_velocity` of a munition without `motor` use it too. | [L90](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L90) |
| `projectile_archetype` | id (whole value) | 0 | Nickname of the `Munition` / `Mine` / `CounterMeasure` fired. | [L96](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L96) |
| `use_animation` | cstr (whole value) | empty | Animation script played when the launcher fires. | [L102](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L102) |

`MineDropper` has no other keys.

## `[Gun]`

Source: [ArchetypeWeapons.cpp:266](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L266).

Launcher keys plus:

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `dispersion_angle` | float, degrees | 0.0 | Converted to radians (multiplied by 0.017453292) on read. Largest random deviation of each shot from the aim direction: `CEGun` tilts the projectile velocity by a random angle between 0 and this value. | [L271](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L271) |
| `auto_turret` | bool | false | Gun is a turret (its hardpoint type becomes `hp_turret`). | [L278](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L278) |
| `turn_rate` | float, degrees/s | 15 deg (0.2617994 rad) | Converted to radians on read. Turn speed of the gun's yaw and pitch joints: `CEGun::CJointChannel::Tick` moves each joint towards the aim angle by at most this rate. | [L284](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L284) |
| `gun_azimuth` | float `[0]` min, float `[1]` max, degrees | 0, 0 (limits not valid) | Stored as given (no radian conversion). The limits become "valid" only if `max - min` is between 1 and 360 inclusive. Otherwise the values are kept but the validity flag stays off. No code reads the limits or the flag. | [L291](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L291) |
| `gun_elevation` | float `[0]` min, float `[1]` max, degrees | 0, 0 (limits not valid) | Same rule as `gun_azimuth`. No code reads the limits or the flag. | [L304](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L304) |
| `hp_gun_type` | list of hardpoint-type names (`str[0..n]`) | empty list | Hardpoint types the gun fits, one per parameter up to the first empty one. A name that is not in the table is skipped silently. Repeated keys **append**. An empty list means the built-in list of 23 types (`hp_gun`, `hp_gun_special_1..10`, `hp_turret_special_1..10`, `hp_torpedo_special_1..2`). | [L316](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L316) |

`CGunArchetype::GetHPType` returns `hp_turret` when `auto_turret = true`, none when `projectile_archetype` is empty or names no record (logged once per gun), and otherwise the `hp_type` of the referenced `Munition`.

## `[CounterMeasureDropper]`

Source: [L428](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L428).

Launcher keys plus:

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `ai_range` | float | 0.0 | Distance in metres at which the dropper reports an incoming missile: a guided munition in the owner's scanner list that targets the owner and is closer than this raises `INCOMING_MISSILE_DETECTED` for the AI; 0 disables the check. **Stored squared** (`ai_range * ai_range`). | [L433](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L433) |

## Projectile keys (`Munition`, `Mine`, `CounterMeasure`)

`Projectile` is a `Root` + `Equipment` record (not attached equipment) ([L472](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L472)).

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `lifetime` | float | 0.0 | Seconds the projectile lives. | [L477](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L477) |
| `owner_safe_time` | float | -1.0 | Seconds after launch during which a guided munition or mine does not detonate on its owner. When the time ends, mines and countermeasures leave the owner's collision group. A negative value (the default) keeps the protection for the projectile's whole life, 0 gives none (`CProjectile::IsOwnerSafe`). | [L483](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L483) |
| `requires_ammo` | bool | false (`Mine` and `CounterMeasure`: true) | When true, the launcher fires only while the ship carries this projectile as cargo, at least one unit per barrel, and each shot removes one unit per barrel (`CELauncher::AmmoNeedsMet`, `DrawAmmoFromCargo`). | [L489](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L489) |
| `force_gun_ori` | bool | false | When true, the launcher fires straight along its barrel (`FireForward`) instead of at the aim point, on server and client. | [L495](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L495) |
| `loot_appearance` | equipment nickname | none (the projectile itself) | Equipment whose model is shown as loot (resolved at read time). | [helper L155](../../src/Game/Common/Archetypes/Archetype.cpp#L155), [call L501](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L501) |

## `[Munition]`

Source: [L558](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L558).

Munitions accept the shared projectile keys. Their default object type is `BULLET`.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `damage` or `hull_damage` | float | 0.0 | Hit points removed from the hull, collision group or equipment the munition hits (`CSrvEqObj::MunitionHit`). A shield takes this value * `[ShieldEquipConsts] HULL_DAMAGE_FACTOR` + `energy_damage`, multiplied by the `weapon_type` modifier. Both spellings set the same field. | [L563](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L563) |
| `energy_damage` | float | 0.0 | Energy drained from the target's power on a hit that is not on a shield. On a shield it adds to the shield damage (see `damage`). | [L569](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L569) |
| `weapon_type` | id (whole value) | 0 | `[WeaponType]` nickname in `WeaponModDB.ini`: on a shield hit the server multiplies the damage by that type's `shield_mod` for each generator's `shield_type`, averaged over the generators. A missing entry gives 1.0 (`CEShield::GetWeaponModifier`). | [L575](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L575) |
| `motor` | id (whole value) | 0 | `[Motor]` nickname; empty means no motor (range = `lifetime * muzzle_velocity`). | [L581](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L581) |
| `seeker` | `dumb` \| `lock` | none (0) | `dumb` = 1, `lock` = 2 (case-insensitive), any other value = 0 (not seeking). A non-zero seeker changes the object type to `GUIDED`, otherwise `BULLET`. | [L587](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L587) |
| `time_to_lock` | float | 0.0 | With `seeker = lock`: seconds the gun has to hold the target before a launched munition receives it as its target (`CEGun` lock timer). | [L605](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L605) |
| `seeker_range` | float | 0.0 | Distance in metres within which the guided munition's seeker sees its target (`CGuided::SeekerCanSee`). For a `lock` seeker with `seeker_fov_deg` above 0, `CEGun::GetMunitionRange` reports it as the weapon range. | [L611](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L611) |
| `seeker_fov_deg` | float, degrees | cos 0 = 1.0 | **Stored as the cosine** of the angle in radians. The seeker sees a target only when the angle between the munition's nose and the target direction is at most this value (`CGuided::SeekerCanSee`). | [L617](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L617) |
| `max_angular_velocity` | float | 100.0 | Highest turn rate in radians per second that the server's homing steering of a guided munition requests (`CSrvGuided`). | [L626](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L626) |
| `detonation_dist` | float | 0.0 | Proximity fuse radius in metres: above 0, the server gives the guided munition a sphere of this radius that detonates it when an object enters, except the owner while `owner_safe_time` runs. **Stored squared**. | [L632](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L632) |
| `hp_type` | hardpoint-type name (`str[0]`) | `hp_gun` (4) | Hardpoint type the munition belongs to. A name that is not in the table also gives 4. | [L640](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L640) |
| `cruise_disruptor` | bool | false | When true, the guided munition's explosion has the cause `CRUISE_DISRUPTER`, which takes every ship it damages out of cruise (the server for NPC ships, the client for the player's ship) and starts `[EngineEquipConsts] CRUISE_DISRUPT_TIME`. | [L646](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L646) |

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

Source: [L781](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L781).

Mines accept the shared projectile keys. Their default object type is `MINE`.

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `linear_drag` | float | 0.0 | Linear drag of the mine: its physics body gets the damping `linear_drag / mass`, which the seeking push compensates. | [L786](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L786) |
| `detonation_dist` | float | 0.0 | Distance in metres between the mine and the closest intruder inside its `seek_dist` sphere at which the server detonates the mine (stored as read, not squared). With `seek_dist = 0` the mine has no such sphere (`CSrvMine::Arm`). | [L792](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L792) |
| `seek_dist` | float | 0.0 | Distance at which the mine starts to home in. | [L798](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L798) |
| `acceleration` | float | -1.0 | Largest speed gain in m/s^2 while the mine moves towards its target. Exactly -1 means no limit (`CSrvMine::do_simulation_controller`). | [L804](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L804) |
| `top_speed` | float | 40.0 | Speed in m/s towards the target up to which the seeking mine accelerates. | [L810](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L810) |

## `[CounterMeasure]`

Source: [L868](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L868).

Countermeasures accept the shared projectile keys and three additional settings.

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `linear_drag` | float | 0.0 | Linear drag of the countermeasure: its physics body gets the damping `linear_drag / mass`. | [L873](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L873) |
| `range` | float | 0.0 | Radius in metres of the sphere around the countermeasure, checked once when it enters the system, in which guided munitions of other owners may be diverted to it (`CSrvCounterMeasure::DivertMissiles`). | [L879](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L879) |
| `diversion_pctg` | int (float truncated) | 0 | Chance (percent) that a missile is diverted. | [L885](../../src/Game/Common/Archetypes/ArchetypeWeapons.cpp#L885) |

## Hardpoint-type names

Table `HPTypeTable` ([Archetype.cpp:50](../../src/Game/Common/Archetypes/Archetype.cpp#L50)); 63 entries, matched case-insensitively with the first match winning. Used by `Gun hp_gun_type`, `Munition hp_type`, `ShieldGenerator hp_type` / `hp_shield_type` and `Ship hp_type` (the ship's first parameter). The numeric value is stored in the record.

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

The two torpedo specials are in swapped order (`_1` = 0x24, `_2` = 0x23). The value 0 is not in the table (a `Ship hp_type` whose name is missing is skipped).
