# Ship, solar and asteroid archetypes, collision groups, asteroid fields

Archetypes define the properties shared by every ship, solar object or asteroid of a given type. System files place individual objects and asteroid fields. For common keys such as `nickname`, `type` and `hit_pts`, see [archetype records](archetypes-and-equipment.md) and [hardpoint types](archetypes-weapons.md#hardpoint-type-names).

**File locations.** The `[Data]` keys in [freelancer.ini](freelancer-ini.md) select the loaders. The paths below come from `bin\freelancer.ini`.

| Key | Files | Loader |
|---|---|---|
| `ships` | `ships\shiparch.ini`, `ships\rtc_shiparch.ini` | `Archetype::LoadShips` |
| `solar` | `solar\solararch.ini` | `LoadSolar` |
| `asteroids` | `solar\asteroidarch.ini` | `LoadAsteroids` |

`universe.ini` lists the system files. Each system defines individual objects in [`[Object]`](world-data.md#25-object) sections and references asteroid fields through `[Asteroids] file`. See [client effects](client-world-fx.md) and [server settings](server.md).

Define a parent archetype before referencing it with `inherit`. Each `[CollisionGroup]` belongs to the nearest preceding `[Ship]` or `[Solar]`.

## Keys shared by `Ship` and `Solar` (`CEqObjArchetype::Read`)

Applied after the `Root` keys ([ArchetypeShips.cpp](../../src/Game/Common/Archetypes/ArchetypeShips.cpp)).

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `docking_camera` | bool | true | When false, a landing at this object ends without the docking-camera run of `CAction_Land`, `CClientSolarGameobj::Notify` plays no door sound when the dock animation starts, and a launch from a docking ring places the ship at the end of the launch path at once. |
| `docking_sphere` | `[0]` type name, `[1]` hardpoint, `[2]` float radius, optional `[3]` animation | none | One docking sphere per line; repeated keys **append**. `[0]`: `berth` (1), `moor_small` (3), `moor_medium` (4), `moor_large` (5), `ring` (6), `pad` (6), `jump` (7), `airlock` (8), case-insensitive; any other name gives type 0 (no message). `[1]` is lower-cased on read. `[3]` is the dock animation script name (stored only if present). |
| `fuse` | `[0]` fuse nickname (id), `[1]` float, `[2]` float | none | Damage fuse for the whole object; repeated keys **append**. In `Server.dll` the fuse is lit (with `[1]` as its start time argument) when the object's hit points are at or below `[2]`, and when damage makes the hit points cross `[2]` ([SrvEqObj.cpp](../../src/Game/Server/Space/SrvEqObj.cpp)); so `[2]` is the hit-point threshold and `[1]` the start time. The client lights the fuse on the same threshold ([EquippedObj.cpp](../../src/Freelancer/Client/Space/Objects/EquippedObj.cpp)). See [fuses](client-world-fx-effects.md#5-fuses-data-fuses). |
| `shield_link` | `[0]` shield archetype (id), `[1]` shield hardpoint, `[2..n]` generator hardpoints | none | Links a shield to the hardpoints of its generators; repeated keys **append**. Parameters from `[2]` on are collected until the first empty one. |
| `nomad` | bool | false | When true, the HUD contact list shows the object as a Nomad contact, and the client draws it in the pass for Nomad objects. |

Example (synthetic):

```ini
[Ship]
nickname = demo_fighter
ids_name = 1100
ship_class_ids = 923
mass = 40
hold_size = 50
steering_torque = 7000, 7000, 8000
angular_drag = 2, 2, 2
hp_type = hp_gun, HpWeapon01, HpWeapon02
hp_type = hp_fighter_shield_generator, HpShield01
shield_link = demo_shield_01, HpShield01, HpShield01
docking_sphere = berth, HpDockMountA, 2, Sc_open dock A
```

## `[Ship]`

Source: [ArchetypeShips.cpp](../../src/Game/Common/Archetypes/ArchetypeShips.cpp).

Ships accept `Root` and `EqObj` keys plus the ship settings below.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `inherit` | nickname | - | Read by the loader before `Read()`; copies the parent ship, see below. |
| `bay_door_anim` | cstr (whole value) | empty | Animation script of the bay door, played when cargo is jettisoned. |
| `HP_bay_surface` | cstr (whole value) | empty | Hardpoint at which jettisoned cargo appears. Without this hardpoint or `HP_bay_external` on the model, the cargo appears at the centre of the ship. |
| `HP_bay_external` | cstr (whole value) | empty | Hardpoint towards which jettisoned cargo leaves the ship, starting from `HP_bay_surface`. |
| `HP_tractor_source` | cstr (whole value) | `HpHeadlight` | Tractor beam origin hardpoint. |
| `num_exhaust_nozzles` | int | 9 | Highest number of the hardpoints `HpEngine01`, `HpEngine02`, ... that the engine uses as nozzles. |
| `hold_size` | float | 0.0 | Cargo capacity, in the units of the equipment key `volume`. |
| `linear_drag` | float | 100.0 | Linear drag. |
| `angular_drag` | float x3 (`[0]`,`[1]`,`[2]`) | 0.75, 0.75, 0.75 | Angular drag X, Y, Z. |
| `steering_torque` | float x3 | 2000, 2000, 2000 | Steering torque X, Y, Z. |
| `nudge_force` | float | 0.0 | Force with which the AI pushes the ship in any direction, for example to dodge. |
| `strafe_force` | float | 0.0 | Strafe force. |
| `strafe_power_usage` | float | 0.0 | Thruster energy per second that strafing uses. The ship stops strafing when its thruster energy is too low. |
| `ids_info1`, `ids_info2`, `ids_info3` | int | 0 | Extra infocard string ids. |
| `ship_class_ids` | int | 0 | String id of the class name that the ship dealer shows. 0 shows none. Not in the original, which reads `ship_class` instead, a number from 0 to 3 for four fixed names (string ids 923 to 926). `ship_class` is no longer read. |
| `nanobot_limit` | int | -1 | Maximum number of nanobots; -1 = not set. |
| `shield_battery_limit` | int | -1 | Maximum number of shield batteries; -1 = not set. |
| `max_bank_angle` | float, degrees | 0.0 | Values above 180 are clamped to 180, then converted to radians. Negative values are not clamped. |
| `msg_id_prefix` | str (whole value, stored in a 64-char string) | empty | Name of the ship type's voice line (stock `gcs_refer_shiparch_Liblf`). NPC and station messages that name the player's ship type play it. Read by `CCommReferrable::ReadCommINIData` ([Watchable.cpp](../../src/Game/Common/Core/Watchable.cpp)). |
| `hp_type` | `[0]` hardpoint-type name, `[1..n]` hardpoint names | none | Declares which hardpoints of the model accept equipment of that type (the "legal hardpoints"). One entry per line; repeated keys append new entries. The game still uses only types in the [built-in table](archetypes-weapons.md#hardpoint-type-names); it ignores a line with another name. Each ship also stores, for every hardpoint, the ids of all its types (names from [`hardpoint_types.ini`](world-data.md#13-hardpoint-types-data-hardpoint_types)), which nothing uses yet. Names from `[1]` on are read until the first empty parameter. |

### Ship `inherit`

[`inherit = <ship nickname>`](../../src/Game/Common/Archetypes/ArchetypeLoader.cpp) requires a ship that has already loaded. A missing parent logs `ArchDB::Get(...) failed` and `'inherit' failed. couldn't find %s`. Put overrides **after** `inherit` so the parent values do not overwrite them.

* The ship keeps its own nickname and copies the parent's `Root` fields, docking spheres and collision groups.
* It also copies `msg_id_prefix`, `bay_door_anim`, `HP_bay_surface`, `HP_bay_external`, `HP_tractor_source`, `ids_info1..3`, `ship_class_ids`, `num_exhaust_nozzles`, `hold_size`, `linear_drag`, `angular_drag`, `steering_torque`, `nudge_force`, `strafe_force`, `strafe_power_usage`, `max_bank_angle`, the `hp_type` list, `nanobot_limit`, `shield_battery_limit`.
* `inherit` does not copy `fuse`, `shield_link`, `nomad` or `docking_camera`.

## `[Solar]`

Source: [ArchetypeShips.cpp](../../src/Game/Common/Archetypes/ArchetypeShips.cpp).

Solar objects such as stations and jump gates accept `Root` and `EqObj` keys in addition to the following settings.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `inherit` | nickname | - | Loader-level, as for ships but among the solars; a missing parent logs the same messages. Copies `Root` fields, docking spheres, collision groups, `destructible`, `solar_radius`, `toughness`, `open_anim`, `jump_out_hp`, `loadout`. |
| `toughness` | int | 0 | Toughness rank (also used as the reputation rank of solar objects). |
| `destructible` | bool | false | Solar can be destroyed. |
| `open_anim` | cstr (whole value) | empty | Animation script that opens the solar. |
| `loadout` | id (whole value) | 0 | Default `[Loadout]` nickname for instances of this solar (see [goods-loadouts-constants.md](goods-loadouts-constants.md)). |
| `jump_out_hp` | cstr (whole value) | empty | Hardpoint ships jump out of. |
| `solar_radius` | float | 500.0 | Radius of the physics sphere when the model is a `.sph` file (no physics body when not positive), minimum `atmosphere_range` of an instance, and the nav-map radius. |

## `[Asteroid]`, `[AsteroidMine]`, `[DynamicAsteroid]`

Source: [ArchetypeMisc.cpp](../../src/Game/Common/Archetypes/ArchetypeMisc.cpp).

`[Asteroid]` and `[AsteroidMine]` are the same record type (object type preset to `ASTEROID`); `[DynamicAsteroid]` accepts only the `Root` keys. All three are loaded by `LoadAsteroids` from `solar\asteroidarch.ini`.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `inherit` | nickname | - | Loader-level; copies `Root` fields plus `detect_radius`, `explosion_offset`, `recharge_time`; a missing parent logs the 'inherit' warning. Not available in `[DynamicAsteroid]`. |
| `detect_radius` | float | 25.0 | Radius in metres within which a mine detects ships. |
| `explosion_offset` | float | 0.0 | Distance in metres of the explosion effect from the centre of the mine. |
| `recharge_time` | float | 1000.0 | Seconds until a mine can explode again. |
| `hit_pts` (in `[DynamicAsteroid]`) | float | 0.0 | Hit points, restored each time the client places the asteroid. A projectile hit takes the munition's `hull_damage` off; at 0 the asteroid explodes, so without the key the first hit destroys it. |
| `mass` (in `[DynamicAsteroid]`) | float | 1.0 | Mass of the physics body. |

## `[CollisionGroup]` (after `[Ship]` or `[Solar]`)

Describes one destructible/detachable part of the nearest preceding record ([ArchetypeShips.cpp](../../src/Game/Common/Archetypes/ArchetypeShips.cpp)). Groups get consecutive 16-bit ids per record. A `[CollisionGroup]` with no preceding record is skipped without a message in `ships`; in `solar` it logs "Attempt to load a solar group into a solar that wasn't loaded." In `ships` the 16-bit id counter running out logs "Exceeds maximum collision group". Unknown keys inside the section are ignored.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `obj` | cstr (whole value) | empty | Name of the model part (CMP object name). |
| `type` | group-type name (whole value) | 1 | Case-insensitive; names and values: `Fin` 0x2, `Top_Fin` 0x4, `Port_Fin` 0x8, `Starboard_Fin` 0x10, `Port_Wing` 0x20, `Starboard_Wing` 0x40, `Middle_Wing` 0x80, `Engine` 0x100, `Port_Engine` 0x200, `Middle_Engine` 0x400, `Starboard_Engine` 0x800, `Top_Engine` 0x1000, `Bottom_Engine` 0x2000, `Spoiler` 0x4000, `Tail` 0x8000, `Port_Side_Panel` 0x10000, `Starboard_Side_Panel` 0x20000, `Port_Arm` 0x40000, `Starboard_Arm` 0x80000. Any other value gives 1 without a message. |
| `hit_pts` | int | 0 | Hit points of the part. |
| `separable` | none | false | Presence alone makes the part separable; any value is ignored. |
| `destroy_parent` | bool, optional | false | `destroy_parent` with no value means true; with a value it is parsed as a bool. |
| `root_health_proxy` | bool | false | Damage to the part is also applied to the hull. |
| `parent_impulse` | float | 0.0 | Impulse on the ship or solar when the part breaks off. |
| `child_impulse` | float | 0.0 | Impulse on the detached part. |
| `mass` | float | 1.0 | Mass of the part. |
| `rotation_inertia` | float x3 | none | Inertia X, Y, Z. |
| `separation_explosion` | id (whole value) | 0 | Explosion when the part separates. |
| `debris_type` | id (whole value) | 0 | Debris archetype of the part. |
| `dmg_hp` | cstr (whole value) | - | Hardpoint of the ship or solar at which the model of `dmg_obj` is attached when the part breaks off. **Pairs with `dmg_obj`** (see below). Only for a `separable` part. |
| `dmg_obj` | id (whole value) | - | Nickname of a `[Simple]` record, the cap that covers the break on the ship or solar. |
| `group_dmg_hp` | cstr (whole value) | - | As `dmg_hp`, a hardpoint of the part that breaks off. |
| `group_dmg_obj` | id (whole value) | - | As `dmg_obj`, the cap on the part that breaks off. |
| `explosion_resistance` | float | 1.0 | Scale of explosion damage. |
| `fuse` | `[0]` fuse id, `[1]` float, `[2]` float | none | Group damage fuse, repeated keys append; same parameter semantics as the object-level `fuse` above. |
| `linked_equip` | `[0]` equipment-kind name, `[1]` float | none | When the part is destroyed, all mounted equipment of the kind `[0]` takes damage of `[1]` × its maximum hit points. `shield` only logs an error. `[0]` (case-insensitive): `scanner` 0x80000, `engine` 0x20000, `weapon` 0x80, `shield` 0x100, `thruster` 0x400, `power` 0x40000, `light` 0x1, `tractor` 0x100000, `attached_fx` 0x2, `internal_fx` 0x400000, `tradelane` 0x800000, `repairdroid` 0x200000, `cloaking_device` 0x1000, `armor` 0x1000000; any other value has no effect. |

**Pairing damage entries.** Either key fills its slot in the last pair if available, or starts a new pair. If a pair is incomplete at the end of the section, the loader **discards the entire list** and logs "Unmatched dmg_obj or dmg_hp values for Group[%s]. No damage objects will be attached." It checks the `group_dmg_*` list separately using the corresponding warning.

## Asteroid field files (`AsteroidField::Load`)

A system file links each `[Asteroids]` section to a field definition with `file` and a zone with `zone`. Both the [server](server.md#asteroid-fields-on-the-server) and client use [`AsteroidField::Load`](../../src/Game/Common/Objects/AsteroidField.cpp) for the shared sections below. See [asteroid field visuals](client-world-fx.md#3-asteroid-field-files-asteroids-file-) for bands, billboards, moving asteroids and textures.

### `[Cube]`

The solid asteroids that fill every grid cube of the field. Constructor presets for the snap rotations are `0, 90, 180, 270` degrees on each axis.

Read by `LoadCubeSection`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `xaxis_rotation`, `yaxis_rotation`, `zaxis_rotation` | four floats, degrees (`[0]..[3]`) | 0, 90, 180, 270 | The four rotation angles a cube may be snapped to about that axis. All four are read (missing ones read as 0). |
| `asteroid` | `[0]` asteroid nickname, `[1]` x, `[2]` y, `[3]` z, `[4]` angle X, `[5]` angle Y, `[6]` angle Z, optional `[7]` flag | none | One rock placed in every cube; repeated keys add rocks. `[0]` must be a loaded `[Asteroid]` archetype; a line naming no archetype logs "[Cube] asteroid <name> names no asteroid archetype; the line is ignored" and is left out (the original faults). `[1]`-`[3]` are fractions of half the cube size and are clamped to [-1, 1]. `[4]`-`[6]` are rotation angles in degrees; if any of the three is missing the error "invalid rotation specified for an asteroid" is logged and all three are 0. `[7]` is compared exactly (case-sensitive): `mine` makes the rock a mine, `instant_kill` makes it kill on contact; any other text means neither. |

### `[Exclusion Zones]`

Keys apply to the **most recent** `exclusion` line of the section. A key before any `exclusion`, or after an `exclusion` whose zone does not exist, logs an error and is ignored.

Read by `LoadExclusionZonesSection`.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `exclusion` | zone nickname (`str[0]`) | none | A zone of the same system excluded from the field. A missing zone logs "AsteroidField linked to missing Exclusion Zone (%s)". |
| `exclude_billboards` | int (truncated float) | not set | A value greater than 0 excludes billboards in the zone. |
| `billboard_count` | int (truncated float) | not set | If greater than 0, billboard count inside the zone. |
| `exclude_dynamic_asteroids` | int (truncated float) | not set | If greater than 0 **and** the zone is a sphere or ellipsoid, dynamic asteroids are excluded in the zone. |
| `empty_cube_frequency` | float | not set | Share of empty cubes inside the zone; negative values are ignored. |

### `[LootableZone]`

Set `dynamic_loot_container` or `dynamic_loot_commodity` to enable dynamic loot. The loot applies to the specified `zone`, or to the field's own zone without one. If neither exists, the loader logs "loot zone information attached to asteroid field (%s) that has no zone".

The keys `asteroid_loot_container`, `asteroid_loot_commodity`, `asteroid_loot_count` and `asteroid_loot_difficulty` have no effect.

Read by `LoadLootableZoneSection`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `dynamic_loot_container` | id (`str[0]`) | 0 | Loot crate archetype. |
| `dynamic_loot_commodity` | id (`str[0]`) | 0 | Commodity archetype. |
| `zone` | zone nickname (`str[0]`) | field's own zone | Zone the entry belongs to; a later `zone` line replaces an earlier one (an unknown name gives none). |
| `dynamic_loot_count` | int `[0]` min, int `[1]` max | 1, 1 | Both raised to at least 1; if max < min then min is set to max. |
| `dynamic_loot_difficulty` | int | 1 | Clamped to 1..100. |
