# Ship, solar and asteroid archetypes, collision groups, asteroid fields

This page documents `[Ship]`, `[Solar]`, `[Asteroid]`, `[AsteroidMine]`, `[DynamicAsteroid]` and `[CollisionGroup]` sections of the archetype files, the system-file `[Object]` section read through the solar archetypes (`CSolar::ReadObj`), the object-reputation pass over the same sections, and the asteroid-field files read by Common.dll and the server. Keys of every record (`nickname`, `type`, `hit_pts`, ...) and the value notation are in [archetypes-and-equipment.md](archetypes-and-equipment.md); hardpoint-type names are in [archetypes-weapons.md](archetypes-weapons.md#hardpoint-type-names).

**File location / how it is found.** `freelancer.ini` `[Data]` keys ([freelancer-ini.md](freelancer-ini.md)): `ships` (`bin\freelancer.ini`: `ships\shiparch.ini` and `ships\rtc_shiparch.ini`) -> `Archetype::LoadShips`; `solar` (`solar\solararch.ini`) -> `LoadSolar`; `asteroids` (`solar\asteroidarch.ini`) -> `LoadAsteroids`. Asteroid-field files are named by the `[Asteroids] file =` key of each system file ([client-world-fx.md](client-world-fx.md) and [server.md](server.md)). The system `[Object]` sections are part of the per-system files listed in `universe.ini`.

Because `inherit` and `CollisionGroup` act on records that were just read, section order inside the file matters: a donor must be defined before the record that inherits it, and a `[CollisionGroup]` belongs to the nearest preceding `[Ship]` / `[Solar]`.

## Keys shared by `Ship` and `Solar` (`CEqObjArchetype::Read`)

Applied after the `Root` keys ([ArchetypeShips.cpp:651](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L651)).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `docking_camera` | bool | true | Camera behaviour while docking. | [L656](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L656) |
| `docking_sphere` | `[0]` type name, `[1]` hardpoint, `[2]` float radius, optional `[3]` animation | none | One docking sphere per line; repeated keys **append**. `[0]`: `berth` (1), `moor_small` (3), `moor_medium` (4), `moor_large` (5), `ring` (6), `pad` (6), `jump` (7), `airlock` (8), case-insensitive; any other name gives type 0 (no message). `[1]` is lower-cased on read. `[3]` is the dock animation script name (stored only if present). | [L662](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L662) |
| `fuse` | `[0]` fuse nickname (id), `[1]` float, `[2]` float | none | Damage fuse for the whole object; repeated keys **append**. In `Server.dll` the fuse is lit (with `[1]` as its start time argument) when the object's hit points are at or below `[2]`, and when damage makes the hit points cross `[2]` ([SrvEqObj.cpp:876](../../src/Game/Server/Space/SrvEqObj.cpp#L876), [:1289](../../src/Game/Server/Space/SrvEqObjDamage.cpp#L1289)); so `[2]` is the hit-point threshold and `[1]` the start time. The client reader names the two floats the other way round ([ClientEquipFX.cpp:2969](../../src/Freelancer/Client/Space/Effects/ClientEquipFX.cpp#L2969)); the two decomp modules disagree and this was not settled against the retail binary here. Fuse files: see [server.md](server.md#fuse-files). | [L684](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L684) |
| `shield_link` | `[0]` shield archetype (id), `[1]` shield hardpoint, `[2..n]` generator hardpoints | none | Links a shield to the hardpoints of its generators; repeated keys **append**. Each line receives the next link id, counting up from 0xfff0. Parameters from `[2]` on are collected until the first empty one. | [L695](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L695) |
| `nomad` | bool | false | Ship is a Nomad (used by AI/visual code). | [L718](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L718) |

Example (synthetic):

```ini
[Ship]
nickname = demo_fighter
ids_name = 1100
ship_class = 0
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

Source: [ArchetypeShips.cpp:918](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L918).

`Root` + `EqObj` keys plus the following. A ship also carries a *CommReferrable* part.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `inherit` | nickname | - | Handled by the loader before `read()`; copies the donor ship, see below. | [loader L301](../../src/Game/Common/Archetypes/ArchetypeLoader.cpp#L301) |
| `bay_door_anim` | cstr (whole value) | empty | Animation script for the bay door. | [L925](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L925) |
| `HP_bay_surface` | cstr (whole value) | empty | Hardpoint on the bay surface. | [L931](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L931) |
| `HP_bay_external` | cstr (whole value) | empty | External bay hardpoint. | [L937](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L937) |
| `HP_tractor_source` | cstr (whole value) | `HpHeadlight` | Tractor beam origin hardpoint. | [L943](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L943) |
| `num_exhaust_nozzles` | int | 9 | Number of engine exhaust nozzles; the maximum (`Ship::MAX_EXHAUST_NOZZLES` = 9) is not enforced here. | [L949](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L949) |
| `hold_size` | float | 0.0 | Cargo capacity. | [L955](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L955) |
| `linear_drag` | float | 100.0 | Linear drag. | [L961](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L961) |
| `angular_drag` | float x3 (`[0]`,`[1]`,`[2]`) | 0.75, 0.75, 0.75 | Angular drag X, Y, Z. | [L967](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L967) |
| `steering_torque` | float x3 | 2000, 2000, 2000 | Steering torque X, Y, Z. | [L975](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L975) |
| `nudge_force` | float | 0.0 | Side-thrust ("nudge") force. | [L983](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L983) |
| `strafe_force` | float | 0.0 | Strafe force. | [L989](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L989) |
| `strafe_power_usage` | float | 0.0 | Power draw of strafing. | [L995](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L995) |
| `ids_info1`, `ids_info2`, `ids_info3` | int | 0 | Extra infocard string ids. | [L1001](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L1001), [L1007](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L1007), [L1013](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L1013) |
| `ship_class` | int | 0 | Ship class number; not validated. | [L1019](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L1019) |
| `nanobot_limit` | int | -1 | Maximum number of nanobots; -1 = not set. | [L1025](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L1025) |
| `shield_battery_limit` | int | -1 | Maximum number of shield batteries; -1 = not set. | [L1031](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L1031) |
| `max_bank_angle` | float, degrees | 0.0 | Values above 180 are clamped to 180, then converted to radians. Negative values are not clamped. | [L1037](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L1037) |
| `msg_id_prefix` | str (whole value, stored in a 64-char string) | empty | Prefix of the comm message ids of this ship (`CCommReferrable`). | [Watchable.cpp:87](../../src/Game/Common/Core/Watchable.cpp#L87) |
| `hp_type` | `[0]` hardpoint-type name, `[1..n]` hardpoint names | none | Declares which hardpoints of the model accept equipment of that type (the "legal hardpoints"). One entry per line; repeated keys append new entries. `[0]` must be in the hardpoint-type table; an unknown name (or one with value 0) swallows the line silently. Names from `[1]` on are read until the first empty parameter. | [L1052](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L1052) |

### Ship `inherit`

`inherit = <ship nickname>` ([ArchetypeLoader.cpp:301](../../src/Game/Common/Archetypes/ArchetypeLoader.cpp#L301)): the donor is looked up (hash of the value) among the ships already loaded; a miss logs `ArchDB::Get(...) failed` and the warning "'inherit' failed. couldn't find %s" and the line is ignored. A hit overwrites the record being read with: all `Root` fields, the docking spheres, a clone of the donor's collision groups, `msg_id_prefix`, `bay_door_anim`, `HP_bay_surface`, `HP_bay_external`, `HP_tractor_source`, `ids_info1..3`, `ship_class`, `num_exhaust_nozzles`, `hold_size`, `linear_drag`, `angular_drag`, `steering_torque`, `nudge_force`, `strafe_force`, `strafe_power_usage`, `max_bank_angle`, the `hp_type` list, `nanobot_limit`, `shield_battery_limit`. The record's own nickname is kept. **Not copied:** `fuse`, `shield_link`, `nomad`, `docking_camera`. Everything read before the `inherit` line is lost; keys after it override.

## `[Solar]`

Source: [ArchetypeShips.cpp:814](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L814).

`Root` + `EqObj` keys plus:

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `inherit` | nickname | - | Loader-level, as for ships but among the solars; a missing donor is silently ignored. Copies `Root` fields, docking spheres, collision groups, `destructible`, `solar_radius`, `toughness`, `open_anim`, `jump_out_hp`, `loadout`. | [loader L366](../../src/Game/Common/Archetypes/ArchetypeLoader.cpp#L366) |
| `toughness` | int | 0 | Toughness rank (also used as the reputation rank of solar objects). | [L821](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L821) |
| `destructible` | bool | false | Solar can be destroyed. | [L827](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L827) |
| `open_anim` | cstr (whole value) | empty | Animation script that opens the solar. | [L833](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L833) |
| `loadout` | id (whole value) | 0 | Default `[Loadout]` nickname for instances of this solar (see [goods-loadouts-constants.md](goods-loadouts-constants.md)). | [L839](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L839) |
| `jump_out_hp` | cstr (whole value) | empty | Hardpoint ships jump out of. | [L845](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L845) |
| `solar_radius` | float | 500.0 | Radius used for placement/atmosphere checks. | [L851](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L851) |

## `[Asteroid]`, `[AsteroidMine]`, `[DynamicAsteroid]`

Source: [ArchetypeMisc.cpp:43](../../src/Game/Common/Archetypes/ArchetypeMisc.cpp#L43).

`[Asteroid]` and `[AsteroidMine]` are the same record type (object type preset to `ASTEROID`); `[DynamicAsteroid]` accepts only the `Root` keys. All three are loaded by `LoadAsteroids` from `solar\asteroidarch.ini`.

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `inherit` | nickname | - | Loader-level; copies `Root` fields plus `detect_radius`, `explosion_offset`, `recharge_time`; a missing donor logs the 'inherit' warning. Not available in `[DynamicAsteroid]`. | [loader L408](../../src/Game/Common/Archetypes/ArchetypeLoader.cpp#L408) |
| `detect_radius` | float | 25.0 | Radius at which a mine detects ships. | [L49](../../src/Game/Common/Archetypes/ArchetypeMisc.cpp#L49) |
| `explosion_offset` | float | 0.0 | Offset of the explosion centre. | [L55](../../src/Game/Common/Archetypes/ArchetypeMisc.cpp#L55) |
| `recharge_time` | float | 1000.0 | Time before a mine can fire again. | [L61](../../src/Game/Common/Archetypes/ArchetypeMisc.cpp#L61) |

## `[CollisionGroup]` (after `[Ship]` or `[Solar]`)

Describes one destructible/detachable part of the nearest preceding record ([ArchetypeShips.cpp:464](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L464)). Groups get consecutive 16-bit ids per record. A `[CollisionGroup]` with no preceding record is skipped silently in `ships`; in `solar` it logs "Attempt to load a solar group into a solar that wasn't loaded." In `ships` the 16-bit id counter running out logs "Exceeds maximum collision group". Unknown keys inside the section are ignored.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `obj` | cstr (whole value) | empty | Name of the model part (CMP object name). | [L471](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L471) |
| `type` | group-type name (whole value) | 1 | Case-insensitive; names and values: `Fin` 0x2, `Top_Fin` 0x4, `Port_Fin` 0x8, `Starboard_Fin` 0x10, `Port_Wing` 0x20, `Starboard_Wing` 0x40, `Middle_Wing` 0x80, `Engine` 0x100, `Port_Engine` 0x200, `Middle_Engine` 0x400, `Starboard_Engine` 0x800, `Top_Engine` 0x1000, `Bottom_Engine` 0x2000, `Spoiler` 0x4000, `Tail` 0x8000, `Port_Side_Panel` 0x10000, `Starboard_Side_Panel` 0x20000, `Port_Arm` 0x40000, `Starboard_Arm` 0x80000. Any other value gives 1 without a message. | [L475](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L475) |
| `hit_pts` | int | 0 | Hit points of the part. | [L481](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L481) |
| `separable` | none | false | Presence alone makes the part separable; any value is ignored. | [L485](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L485) |
| `destroy_parent` | bool, optional | false | `destroy_parent` with no value means true; with a value it is parsed as a bool. | [L489](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L489) |
| `root_health_proxy` | bool | false | Damage to the part is applied to the root. | [L496](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L496) |
| `parent_impulse` | float | 0.0 | Impulse on the parent when the part breaks off. | [L500](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L500) |
| `child_impulse` | float | 0.0 | Impulse on the detached part. | [L504](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L504) |
| `mass` | float | 1.0 | Mass of the part. | [L508](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L508) |
| `rotation_inertia` | float x3 | none | Inertia X, Y, Z. | [L512](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L512) |
| `separation_explosion` | id (whole value) | 0 | Explosion when the part separates. | [L519](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L519) |
| `debris_type` | id (whole value) | 0 | Debris archetype of the part. | [L523](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L523) |
| `dmg_hp` | cstr (whole value) | - | Hardpoint damaged together with this part. **Pairs with `dmg_obj`** (see below). | [L189](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L189) |
| `dmg_obj` | id (whole value) | - | Object (equipment archetype) damaged together with this part. | [L195](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L195) |
| `group_dmg_hp` | cstr (whole value) | - | As `dmg_hp`, applied to the whole group. | [L201](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L201) |
| `group_dmg_obj` | id (whole value) | - | As `dmg_obj`, for the group list. | [L207](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L207) |
| `explosion_resistance` | float | 1.0 | Scale of explosion damage. | [L530](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L530) |
| `fuse` | `[0]` fuse id, `[1]` float, `[2]` float | none | Group damage fuse, repeated keys append; same parameter semantics as the object-level `fuse` above. | [L534](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L534) |
| `linked_equip` | `[0]` equipment-kind name, `[1]` float | kind 0, health 0.0 | Ties the part's health to an equipment class. `[0]` (case-insensitive): `scanner` 0x80000, `engine` 0x20000, `weapon` 0x80, `shield` 0x100, `thruster` 0x400, `power` 0x40000, `light` 0x1, `tractor` 0x100000, `attached_fx` 0x2, `internal_fx` 0x400000, `tradelane` 0x800000, `repairdroid` 0x200000, `cloaking_device` 0x1000, `armor` 0x1000000; any other value gives 0. | [L543](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L543) |

**`dmg_hp` / `dmg_obj` pairing.** The two key pairs fill a list of (hardpoint, object) entries in order: a `dmg_hp` fills the hardpoint of the last entry if that entry has none yet, otherwise it starts a new entry; `dmg_obj` fills the object of the last entry if it has none, otherwise starts a new one. At the end of the section every entry that lacks the hardpoint or the object is "unmatched": a warning "Unmatched dmg_obj or dmg_hp values for Group[%s]. No damage objects will be attached." (resp. `group_dmg_*`) is logged and the **whole list is discarded**. The same applies independently to the `group_dmg_*` list.

## System-file `[Object]` sections through the solar archetypes (`CSolar::ReadObj`)

Every `[Object]` section of a system file (e.g. `universe\systems\<sys>\<sys>.ini`) is read by `CSolar::ReadObj` ([Solar.cpp:667](../../src/Game/Common/Objects/Solar.cpp#L667)) when the solar is created, on the server in multiplayer ([StarSystemObjects.cpp:523](../../src/Game/Server/Space/StarSystemObjects.cpp#L523)) and by the client. The system file contains many more sections and keys that belong to other readers ([systems-and-bases.md](systems-and-bases.md), [world-data.md](world-data.md)); only the keys below are consumed here, other keys of the section are skipped.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `archetype` | solar nickname | none (object not created) | `[Solar]` archetype. Unknown name logs "Archetype \"%s\" not found while reading Solar object" and **stops reading the section**; the solar is not created. | [L681](../../src/Game/Common/Objects/Solar.cpp#L681) |
| `nickname` | id (whole value) | none | Object nickname and object id. Missing nickname: error "Solar with Archetype(%s) missing nickname" and the object is not created. | [L701](../../src/Game/Common/Objects/Solar.cpp#L701) |
| `pos` | float x3 | 0, 0, 0 | World position. | [L707](../../src/Game/Common/Objects/Solar.cpp#L707) |
| `rotate` | float x3, degrees | identity | Euler angles (`EulerMatrix`, degrees). | [L713](../../src/Game/Common/Objects/Solar.cpp#L713) |
| `spin` | float x3 | 0, 0, 0 | Angular velocity. | [L721](../../src/Game/Common/Objects/Solar.cpp#L721) |
| `visit` | int (cast to 8 bits) | 0 | Visit flags of the object. | [L727](../../src/Game/Common/Objects/Solar.cpp#L727) |
| `parent` | id (whole value) | 0 | Nickname of the parent object. | [L731](../../src/Game/Common/Objects/Solar.cpp#L731) |
| `goto` | `[0]` system nickname, `[1]` gate nickname | none | Jump gate/hole destination: system id and the nickname of the target gate. A system that does not resolve logs "Jumpgate has invalid destination". Further parameters (tunnel effect) are not read here. | [L735](../../src/Game/Common/Objects/Solar.cpp#L735) |
| `base` | base nickname (whole value) | none | Base this object leads to; unknown base logs "Could not find base %s for solar object." | [L746](../../src/Game/Common/Objects/Solar.cpp#L746) |
| `dock_with` | base nickname (whole value) | none | Base the object docks with; unknown base logs an error. | [L757](../../src/Game/Common/Objects/Solar.cpp#L757) |
| `loadout` | id (whole value) | the archetype's `loadout` | `[Loadout]` of the instance. A non-empty loadout that does not exist logs "Unable to find [Loadout] %s" (not fatal). | [L768](../../src/Game/Common/Objects/Solar.cpp#L768) |
| `atmosphere_range` | float | 0.0 | Atmosphere radius; if smaller than the archetype's `solar_radius` an error is logged. | [L772](../../src/Game/Common/Objects/Solar.cpp#L772) |
| `anim` | cstr (whole value) | none | Continuously played animation; repeated keys append. | [L777](../../src/Game/Common/Objects/Solar.cpp#L777) |
| `prev_ring`, `next_ring` | id (whole value) | 0 | Neighbouring trade-lane rings. | [L782](../../src/Game/Common/Objects/Solar.cpp#L782), [L786](../../src/Game/Common/Objects/Solar.cpp#L786) |
| `tradelane_space_name` | int | 0 | String id of the trade-lane's name. | [L790](../../src/Game/Common/Objects/Solar.cpp#L790) |
| `destructible` | bool | the archetype's | Overrides the archetype flag. | [L794](../../src/Game/Common/Objects/Solar.cpp#L794) |
| `space_costume` | `[0]` head, `[1]` body, `[2..n]` accessories | none | Names of body parts from `bodyparts.ini`/`costumes.ini`. Unknown head/body logs "space costume head/body %s does not exist"; a missing body logs "space costume malformed". An unknown accessory name is skipped without a log line (the original faults there), and accessories after the eighth are ignored. | [L799](../../src/Game/Common/Objects/Solar.cpp#L799) |
| `voice` | id (whole value) | 0 | Voice id. | [L852](../../src/Game/Common/Objects/Solar.cpp#L852) |
| `comm_appr` | costume nickname (whole value) | none | Whole costume looked up by name. | [L856](../../src/Game/Common/Objects/Solar.cpp#L856) |

After the loop the object is rejected (error logged) when the archetype is missing, the nickname is empty, or the reputation entry for the nickname does not exist (see next section).

### Object reputation pass (`LoadObjectVibesFromSystemINI`)

Before objects are created, Common walks the `[Object]` sections of the system file once to create a reputation entry for each ([SolarReps.cpp:105](../../src/Game/Common/Reputation/SolarReps.cpp#L105), called from [Universe.cpp:814](../../src/Game/Common/Universe/Universe.cpp#L814)). The original stops reading once it has the name, nickname and group. The decomp reads the whole section so later infocard and archetype entries still apply ([CO-027](../retail_bugs_fixed.md)).

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `nickname` | id (whole value) | none (section ignored) | Object nickname = reputation handle. | [L65](../../src/Game/Common/Reputation/SolarReps.cpp#L65) |
| `ids_name` | int | 0 | Display-name string id. | [L69](../../src/Game/Common/Reputation/SolarReps.cpp#L69) |
| `infocard_ids` or `ids_info` | int | 0 | Infocard string id (both spellings are accepted). | [L73](../../src/Game/Common/Reputation/SolarReps.cpp#L73) |
| `group` | str (whole value, truncated to 15 chars) | empty | Reputation (faction) group of the object, e.g. a group nickname defined in `initialworld.ini` ([saves-and-initial-world.md](saves-and-initial-world.md)). | [L77](../../src/Game/Common/Reputation/SolarReps.cpp#L77) |
| `archetype` | solar nickname | none | Looks up the solar archetype to take the rank (`toughness`) from. | [L81](../../src/Game/Common/Reputation/SolarReps.cpp#L81) |

## Asteroid field files (`AsteroidField::Load`)

A field file is named by the `file` key of an `[Asteroids]` section in the system file, together with a `zone` key naming the zone it fills. The Common loader `AsteroidField::Load` ([AsteroidField.cpp:103](../../src/Game/Common/Objects/AsteroidField.cpp#L103)) is run by the server on the whole file ([server.md](server.md#asteroid-fields-on-the-server)) and by the client; the other sections of the file (`[Band]`, `[AsteroidBillboards]`, `[DynamicAsteroids]`, `[TexturePanels]`, `[properties]`) are client/visual and are documented in [client-world-fx.md](client-world-fx.md). Unrecognised sections are skipped.

### `[Cube]`

The solid asteroids that fill every grid cube of the field. Constructor presets for the snap rotations are `0, 90, 180, 270` degrees on each axis.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `xaxis_rotation`, `yaxis_rotation`, `zaxis_rotation` | four floats, degrees (`[0]..[3]`) | 0, 90, 180, 270 | The four rotation angles a cube may be snapped to about that axis. All four are read (missing ones read as 0). | [L119](../../src/Game/Common/Objects/AsteroidField.cpp#L119), [L125](../../src/Game/Common/Objects/AsteroidField.cpp#L125), [L131](../../src/Game/Common/Objects/AsteroidField.cpp#L131) |
| `asteroid` | `[0]` asteroid nickname, `[1]` x, `[2]` y, `[3]` z, `[4]` angle X, `[5]` angle Y, `[6]` angle Z, optional `[7]` flag | none | One rock placed in every cube; repeated keys add rocks. `[0]` must be a loaded `[Asteroid]` archetype; a line naming no archetype logs "[Cube] asteroid <name> names no asteroid archetype; the line is ignored" and is left out (the original faults). `[1]`-`[3]` are fractions of half the cube size and are clamped to [-1, 1]. `[4]`-`[6]` are rotation angles in degrees; if any of the three is missing the error "invalid rotation specified for an asteroid" is logged and all three are 0. `[7]` is compared exactly (case-sensitive): `mine` makes the rock a mine, `instant_kill` makes it kill on contact; any other text means neither. | [L137](../../src/Game/Common/Objects/AsteroidField.cpp#L137) |

### `[Exclusion Zones]`

Keys apply to the **most recent** `exclusion` line of the section; `exclude_billboards`, `billboard_count`, `exclude_dynamic_asteroids` and `empty_cube_frequency` before any `exclusion` have no zone to act on (retail does not check this).

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `exclusion` | zone nickname (`str[0]`) | none | A zone of the same system that carves a hole in the field. A missing zone logs "AsteroidField linked to missing Exclusion Zone (%s)". | [L273](../../src/Game/Common/Objects/AsteroidField.cpp#L273) |
| `exclude_billboards` | int (truncated float) | not set | A value greater than 0 excludes billboards in the zone. | [L292](../../src/Game/Common/Objects/AsteroidField.cpp#L292) |
| `billboard_count` | int (truncated float) | not set | If greater than 0, billboard count inside the zone. | [L304](../../src/Game/Common/Objects/AsteroidField.cpp#L304) |
| `exclude_dynamic_asteroids` | int (truncated float) | not set | If greater than 0 **and** the zone is a sphere or ellipsoid, dynamic asteroids are excluded in the zone. | [L315](../../src/Game/Common/Objects/AsteroidField.cpp#L315) |
| `empty_cube_frequency` | float | not set | Share of empty cubes inside the zone; negative values are ignored. | [L331](../../src/Game/Common/Objects/AsteroidField.cpp#L331) |

### `[LootableZone]`

Dynamic-loot description attached to a zone. Defaults of a fresh entry: loot counts 1..1, asteroid difficulty 100, dynamic difficulty 1, ids 0. The entry is used only if `dynamic_loot_container` or `dynamic_loot_commodity` was given; it is attached to the zone named by `zone` (and remembered in the field's loot-zone list), else to the field's own zone, else the error "loot zone information attached to asteroid field (%s) that has no zone" is logged. The keys `asteroid_loot_container`, `asteroid_loot_commodity`, `asteroid_loot_count` and `asteroid_loot_difficulty` are tested by the retail code but have no effect.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `dynamic_loot_container` | id (`str[0]`) | 0 | Loot crate archetype. | [L372](../../src/Game/Common/Objects/AsteroidField.cpp#L372) |
| `dynamic_loot_commodity` | id (`str[0]`) | 0 | Commodity archetype. | [L377](../../src/Game/Common/Objects/AsteroidField.cpp#L377) |
| `zone` | zone nickname (`str[0]`) | field's own zone | Zone the entry belongs to; a later `zone` line replaces an earlier one (an unknown name gives none). | [L382](../../src/Game/Common/Objects/AsteroidField.cpp#L382) |
| `dynamic_loot_count` | int `[0]` min, int `[1]` max | 1, 1 | Both raised to at least 1; if max < min then min is set to max. | [L387](../../src/Game/Common/Objects/AsteroidField.cpp#L387) |
| `dynamic_loot_difficulty` | int | 1 | Clamped to 1..100. | [L400](../../src/Game/Common/Objects/AsteroidField.cpp#L400) |
