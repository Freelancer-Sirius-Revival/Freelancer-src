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
| `docking_camera` | bool | true | `false`: docking camera is not used for a landing here, and the dock animation has no door sound. Ship that launches from a docking ring appears at once at the end of the launch path. |
| `docking_sphere` | `[0]` type name, `[1]` hardpoint, `[2]` float radius, optional `[3]` animation | none | Point where ships dock. `[0]`: kind of dock, `berth` (1), `moor_small` (3), `moor_medium` (4), `moor_large` (5), `ring` (6), `pad` (6), `jump` (7) or `airlock` (8), case-insensitive. Any other name gives kind 0 without a message. `[1]`: hardpoint. `[2]`: radius. `[3]`: optional script of the dock animation. Repeated keys **add** docking points. |
| `fuse` | `[0]` fuse nickname (id), `[1]` float, `[2]` float | none | Fuse that is lit when the object is damaged. `[0]`: fuse. `[1]`: its start time. `[2]`: fuse is lit when the hit points of the object fall to this value or below. Repeated keys **add** fuses. Server and client light the fuse at the same value ([SrvEqObj.cpp](../../src/Game/Server/Space/SrvEqObj.cpp), [EquippedObj.cpp](../../src/Freelancer/Client/Space/Objects/EquippedObj.cpp)). See [fuses](client-world-fx-effects.md#5-fuses-data-fuses). Unknown fuse has no effect and is logged when the server starts, also in single player. |
| `shield_link` | `[0]` shield archetype (id), `[1]` shield hardpoint, `[2..n]` generator hardpoints | none | Links a shield to the hardpoints of its generators. `[0]`: shield archetype. `[1]`: shield hardpoint. `[2]` and later: generator hardpoints, up to the first empty value. Repeated keys **add** links. |
| `nomad` | bool | false | `true`: contact list shows this object as a Nomad contact, and the client draws it together with other Nomad objects. |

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
| `inherit` | nickname | - | Copies the values of an earlier ship, see below. Write own values after this key, because it overwrites values before it. |
| `bay_door_anim` | cstr (whole value) | empty | Animation script of the bay door. It is played when cargo is jettisoned. |
| `HP_bay_surface` | cstr (whole value) | empty | Hardpoint at which jettisoned cargo appears. If the model does not have this hardpoint or `HP_bay_external`, cargo appears at the centre of the ship. |
| `HP_bay_external` | cstr (whole value) | empty | Hardpoint towards which jettisoned cargo leaves the ship. Cargo starts at `HP_bay_surface`. |
| `HP_tractor_source` | cstr (whole value) | `HpHeadlight` | Hardpoint at which the tractor beam starts. |
| `num_exhaust_nozzles` | int | 9 | Maximum number of hardpoints `HpEngine01`, `HpEngine02`, ... that the engine uses as nozzles. |
| `hold_size` | float | 0.0 | Cargo capacity, in units of the equipment key `volume`. |
| `linear_drag` | float | 100.0 | Linear drag of the ship. A higher value lowers top speed. `linear_drag` of the engine is added. |
| `angular_drag` | float x3 (`[0]`,`[1]`,`[2]`) | 0.75, 0.75, 0.75 | Angular drag of the ship about X, Y and Z. A higher value lowers turn rate. |
| `steering_torque` | float x3 | 2000, 2000, 2000 | Torque with which the ship turns about X, Y and Z. A higher value gives a higher turn rate. |
| `nudge_force` | float | 0.0 | Force with which AI pushes the ship in any direction, for example to dodge. |
| `strafe_force` | float | 0.0 | Force with which the ship strafes. |
| `strafe_power_usage` | float | 0.0 | Thruster energy per second that strafing uses. Ship stops strafing if it has too little. |
| `ids_info1`, `ids_info2`, `ids_info3` | int | 0 | Infocard texts at the ship dealer: description, names of the values and values. Game does not calculate these values. Guide [Adding a ship](../architecture/adding-a-ship.md#step-5-the-texts) has an example. |
| `ship_class_ids` | int | 0 | String id of the class name that the ship dealer shows. 0 shows none. Original reads `ship_class` instead, a number from 0 to 3 for four fixed names (string ids 923 to 926). `ship_class` is no longer read. |
| `nanobot_limit` | int | -1 | Maximum number of nanobots; -1 = not set. |
| `shield_battery_limit` | int | -1 | Maximum number of shield batteries; -1 = not set. |
| `max_bank_angle` | float, degrees | 0.0 | Maximum angle to which the ship banks in a turn. Values above 180 count as 180. |
| `msg_id_prefix` | str (whole value, stored in a 64-char string) | empty | Voice line with the name of the ship type (stock example `gcs_refer_shiparch_Liblf`). NPCs and stations play it when a message names the type of the player's ship ([Watchable.cpp](../../src/Game/Common/Core/Watchable.cpp)). |
| `hp_type` | `[0]` hardpoint-type name, `[1..n]` hardpoint names | none | Hardpoints on which equipment of one type can be mounted. `[0]`: hardpoint type from the [built-in table](archetypes-weapons.md#hardpoint-type-names). `[1]` and later: hardpoints of the model, up to the first empty value. Repeated keys add hardpoints. A line with an unknown type is ignored and logged. Each ship also stores for every hardpoint the ids of all its types (names from [`hardpoint_types.ini`](world-data.md#13-hardpoint-types-data-hardpoint_types)), which nothing uses yet. |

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
| `inherit` | nickname | - | Copies the values of an earlier solar: keys shared by all archetypes, docking spheres, collision groups, `destructible`, `solar_radius`, `toughness`, `open_anim`, `jump_out_hp` and `loadout`. Missing parent is logged. |
| `toughness` | int | 0 | Toughness rank of the solar. It is also its rank for reputation. |
| `destructible` | bool | false | `true`: solar can be destroyed. |
| `open_anim` | cstr (whole value) | empty | Animation script that opens this solar. |
| `loadout` | id (whole value) | 0 | Default `[Loadout]` of this solar (see [goods-loadouts-constants.md](goods-loadouts-constants.md)). |
| `jump_out_hp` | cstr (whole value) | empty | Hardpoint at which ships leave a jump. |
| `solar_radius` | float | 500.0 | Radius of the solar on nav map. It is also the minimum of `atmosphere_range`. For a `.sph` model it is the radius of the physics body. `0` or less: a `.sph` model has no physics body. |

## `[Asteroid]`, `[AsteroidMine]`, `[DynamicAsteroid]`

Source: [ArchetypeMisc.cpp](../../src/Game/Common/Archetypes/ArchetypeMisc.cpp).

`[Asteroid]` and `[AsteroidMine]` are the same record type (object type preset to `ASTEROID`); `[DynamicAsteroid]` accepts only the `Root` keys. All three are loaded by `LoadAsteroids` from `solar\asteroidarch.ini`.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `inherit` | nickname | - | Copies the values of an earlier record: keys shared by all archetypes (except nickname and model), `detect_radius`, `explosion_offset` and `recharge_time`. Missing parent is logged. Not available in `[DynamicAsteroid]`. |
| `detect_radius` | float | 25.0 | Radius in metres within which a mine detects ships. |
| `explosion_offset` | float | 0.0 | Distance in metres between the explosion effect and the centre of the mine. |
| `recharge_time` | float | 1000.0 | Seconds until a mine can explode again. |
| `hit_pts` (in `[DynamicAsteroid]`) | float | 0.0 | Hit points, restored each time the client places the asteroid. A projectile hit takes the munition's `hull_damage` off; at 0 the asteroid explodes, so without the key the first hit destroys it. |
| `mass` (in `[DynamicAsteroid]`) | float | 1.0 | Mass of the physics body. |

## `[CollisionGroup]` (after `[Ship]` or `[Solar]`)

Describes one destructible/detachable part of the nearest preceding record ([ArchetypeShips.cpp](../../src/Game/Common/Archetypes/ArchetypeShips.cpp)). Groups get consecutive 16-bit ids per record. A `[CollisionGroup]` with no preceding record is skipped without a message in `ships`; in `solar` it logs "Attempt to load a solar group into a solar that wasn't loaded." In `ships` the 16-bit id counter running out logs "Exceeds maximum collision group". Unknown keys inside the section are ignored.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `obj` | cstr (whole value) | empty | Name of the part in the model (CMP object name). If the model of a ship does not have this name, an error is logged when the ship appears. |
| `type` | group-type name (whole value) | 1 | Kind of ship part (case-insensitive). Names and values: `Fin` 0x2, `Top_Fin` 0x4, `Port_Fin` 0x8, `Starboard_Fin` 0x10, `Port_Wing` 0x20, `Starboard_Wing` 0x40, `Middle_Wing` 0x80, `Engine` 0x100, `Port_Engine` 0x200, `Middle_Engine` 0x400, `Starboard_Engine` 0x800, `Top_Engine` 0x1000, `Bottom_Engine` 0x2000, `Spoiler` 0x4000, `Tail` 0x8000, `Port_Side_Panel` 0x10000, `Starboard_Side_Panel` 0x20000, `Port_Arm` 0x40000, `Starboard_Arm` 0x80000. Any other name gives 1 without a message. |
| `hit_pts` | int | 0 | Hit points of the part. |
| `separable` | none | false | Part can break off. Value is ignored: `separable = false` also makes the part separable. |
| `destroy_parent` | bool, optional | false | `true`: ship or solar is destroyed when this part is destroyed. `destroy_parent` without a value also means `true`. |
| `root_health_proxy` | bool | false | `true`: damage to this part also damages the hull. |
| `parent_impulse` | float | 0.0 | Impulse on the ship or solar when this part breaks off. |
| `child_impulse` | float | 0.0 | Impulse on this part when it breaks off. |
| `mass` | float | 1.0 | Mass of the part. |
| `rotation_inertia` | float x3 | none | Moment of inertia of the part about X, Y and Z. |
| `separation_explosion` | id (whole value) | 0 | Explosion when this part breaks off. An unknown name logs an error at start. |
| `debris_type` | id (whole value) | 0 | Debris archetype of this part. |
| `dmg_hp` | cstr (whole value) | - | Hardpoint of the ship or solar where the model of `dmg_obj` appears when this part breaks off. **Belongs together with `dmg_obj`** (see below). It works only for a `separable` part. |
| `dmg_obj` | id (whole value) | - | Nickname of the `[Simple]` record that covers the break on the ship or solar. |
| `group_dmg_hp` | cstr (whole value) | - | Hardpoint of the broken-off part where the model of `group_dmg_obj` appears. |
| `group_dmg_obj` | id (whole value) | - | Nickname of the `[Simple]` record that covers the break on the broken-off part. |
| `explosion_resistance` | float | 1.0 | Factor for explosion damage that this part takes. `0.5` halves the damage. |
| `fuse` | `[0]` fuse id, `[1]` float, `[2]` float | none | Fuse that is lit when this part is damaged. Its values are those of `fuse` for the whole object. Repeated keys add fuses. |
| `linked_equip` | `[0]` equipment-kind name, `[1]` float | none | Equipment that is damaged when this part is destroyed. `[0]`: kind of equipment. `[1]`: damage as a share of its maximum hit points. All mounted equipment of this kind is damaged. Kinds (case-insensitive): `scanner` 0x80000, `engine` 0x20000, `weapon` 0x80, `shield` 0x100, `thruster` 0x400, `power` 0x40000, `light` 0x1, `tractor` 0x100000, `attached_fx` 0x2, `internal_fx` 0x400000, `tradelane` 0x800000, `repairdroid` 0x200000, `cloaking_device` 0x1000, `armor` 0x1000000. `shield` only logs an error. Any other name has no effect. |

**Pairing damage entries.** Either key fills its slot in the last pair if available, or starts a new pair. If a pair is incomplete at the end of the section, the loader **discards the entire list** and logs "Unmatched dmg_obj or dmg_hp values for Group[%s]. No damage objects will be attached." It checks the `group_dmg_*` list separately using the corresponding warning.

## Asteroid field files (`AsteroidField::Load`)

A system file links each `[Asteroids]` section to a field definition with `file` and a zone with `zone`. Both the [server](server.md#asteroid-fields-on-the-server) and client use [`AsteroidField::Load`](../../src/Game/Common/Objects/AsteroidField.cpp) for the shared sections below. See [asteroid field visuals](client-world-fx.md#3-asteroid-field-files-asteroids-file-) for bands, billboards, moving asteroids and textures.

### `[Cube]`

The solid asteroids that fill every grid cube of the field. Constructor presets for the snap rotations are `0, 90, 180, 270` degrees on each axis.

Read by `LoadCubeSection`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `xaxis_rotation`, `yaxis_rotation`, `zaxis_rotation` | four floats, degrees (`[0]..[3]`) | 0, 90, 180, 270 | Four rotation angles about that axis that a cube can have. Missing values count as 0. |
| `asteroid` | `[0]` asteroid nickname, `[1]` x, `[2]` y, `[3]` z, `[4]` angle X, `[5]` angle Y, `[6]` angle Z, optional `[7]` flag | none | Rock placed in every cube. Repeated keys add rocks. `[0]`: loaded `[Asteroid]` archetype. A line with an unknown archetype is ignored and logged (the original crashes). `[1]` to `[3]`: position as fractions of half the cube size, limited to the range from -1 to 1. `[4]` to `[6]`: rotation in degrees. If one of these three is missing, all three are 0 and an error is logged. `[7]`: `mine` makes the rock a mine, `instant_kill` makes it kill on contact. This word is case-sensitive, and any other text has no effect. |

### `[Exclusion Zones]`

Keys apply to the **most recent** `exclusion` line of the section. A key before any `exclusion`, or after an `exclusion` whose zone does not exist, logs an error and is ignored.

Read by `LoadExclusionZonesSection`.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `exclusion` | zone nickname (`str[0]`) | none | Zone of the same system that is excluded from the field. Missing zone logs "AsteroidField linked to missing Exclusion Zone (%s)". |
| `exclude_billboards` | int (truncated float) | not set | Greater than 0: no billboards in this zone. |
| `billboard_count` | int (truncated float) | not set | Number of billboards inside this zone, if greater than 0. |
| `exclude_dynamic_asteroids` | int (truncated float) | not set | Greater than 0: no dynamic asteroids in this zone. It works only if the zone is a sphere or an ellipsoid. |
| `empty_cube_frequency` | float | not set | Share of empty cubes inside this zone. Negative values are ignored. |

### `[LootableZone]`

Set `dynamic_loot_container` or `dynamic_loot_commodity` to enable dynamic loot. The loot applies to the specified `zone`, or to the field's own zone without one. If neither exists, the loader logs "loot zone information attached to asteroid field (%s) that has no zone".

The keys `asteroid_loot_container`, `asteroid_loot_commodity`, `asteroid_loot_count` and `asteroid_loot_difficulty` have no effect.

Read by `LoadLootableZoneSection`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `dynamic_loot_container` | id (`str[0]`) | 0 | Loot crate archetype that destroyed dynamic asteroids drop. |
| `dynamic_loot_commodity` | id (`str[0]`) | 0 | Commodity inside the crate that destroyed dynamic asteroids drop. |
| `zone` | zone nickname (`str[0]`) | field's own zone | Zone this entry belongs to. Later `zone` line replaces an earlier one. With an unknown name the field's own zone is used. |
| `dynamic_loot_count` | int `[0]` min, int `[1]` max | 1, 1 | Units of the commodity in one crate: minimum and maximum. Values below 1 count as 1. A minimum above the maximum counts as the maximum. |
| `dynamic_loot_difficulty` | int | 1 | Rarity of dynamic asteroid loot: on average, one of this many asteroids shot by the player drops a crate. Values are limited to the range from 1 to 100. |
