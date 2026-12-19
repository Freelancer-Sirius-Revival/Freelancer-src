# Archetypes: `Archetype::Load*`, `ArchDB`, `ICliObj`

An archetype is a game-data record (ship, solar, equipment, asteroid, explosion). `Common.dll` reads it from INI files during `DataConfig::Startup` and keeps it in databases keyed by `CreateID(nickname)`. This page documents the archetype classes, the databases, the loaders and the interface to the client companions.

For ship, solar, equipment, asteroid and simple records, the client supplies an `ICliObj` companion with materials, models and camera settings. Motor and explosion records have no companion.

Code: `src/include/Common/Archetype.h`, `src/include/Common/ICliObjFactory.h`, `src/Game/Common/Archetypes/Archetype*.cpp` and `ArchetypeLoader.cpp` in the same directory. The client side is described in [freelancer_cliobj.md](freelancer_cliobj.md).

## Archetype inheritance

The tree uses the original short names. For example, `Engine` is [`CEngineArchetype`](../../src/include/Common/EquipmentArchetype.h) in the decomp. Engines inherit directly from `CEquipmentArchetype`. Only the `AttachedEquipment` branch adds a child hardpoint.

```
Root                      base record (nickname, DA_archetype, type, hit_pts, mass, ...)
 ├─ EqObj                 object with equipment (CollisionGroup, shield_link, docking_sphere, fuse)
 │   ├─ Ship              + CommReferrable (multiple inheritance), hp_type
 │   └─ Solar
 ├─ Equipment             volume, use_count, units_per_container, lootable, ...
 │   ├─ LootCrate, Commodity, Power, Engine, Scanner, Light, Tractor, Armor, RepairDroid,
 │   │  RepairKit, ShieldBattery, TradeLaneEquip, AttachedFX/InternalFX
 │   ├─ AttachedEquipment -> Launcher -> Gun; MineDropper, CounterMeasureDropper,
 │   │                      ShieldGenerator, Thruster, CloakingDevice, CargoPod, Shield
 │   └─ Projectile -> Munition, Mine, CounterMeasure
 ├─ Asteroid, DynamicAsteroid   (in the database under Root, not under Equipment)
 └─ Simple                ("simple" explosion/effect objects)
MotorData                 not a Root: nickname, accel, lifetime, delay (separate database)
Explosion                 not a Root: separate database
```

`GetClassType()` returns an `AClassType` value, including 0 for `Root`, 1 for `EqObj`, 6 for `Equipment` and 8 for `LootCrate`. The virtual methods of `CRootArchetype` are its destructor, `Read(INIReader&)`, `Redefine(CRootArchetype const&)`, `Load()`, `GetClassType()` and `FreeResources()`. `CreateInstance` and `IsLoaded` are nonvirtual. `EngineIndex == -1` means the mesh is unloaded.

## `ArchDB` databases

There is one database per kind: `g_ShipDB`, `g_SolarDB`, `g_AsteroidDB`, `g_DynamicAsteroidDB`, `g_SimpleDB`, `g_EquipmentDB`, `g_MotorDB` and `g_ExplosionDB`. The key is `unsigned` = `CreateID(nickname)` = `CRootArchetype::Nickname`. A ship and a gun can share a nickname because they use separate databases.

| Situation on insert | Result |
|---|---|
| No `nickname` (id 0) | error `Loaded '%s' has no nickname .. not adding to database.`, the record is deleted |
| New id | the record stays in the database, `Bind` is called on the companion |
| Duplicate, `reload == false` (how DataConfig always calls it) | warning `... value is not unique. Aborted second version.`, the new record is deleted |
| Duplicate, `reload == true` | the existing record receives `Redefine(new)`, the new one is deleted |

On a miss, `Get*` (`GetShip`, `GetEquipment`, and others) writes `ArchDB::Get(%u|%s) failed` and returns `nullptr`. `GetExplosion` and the internal `Find` are silent.

To compress network IDs, `LargeIDToSmallID` and `SmallIDToLargeID` use a vector to map full IDs to 16-bit IDs and back. The vector includes Simple, Ship, Solar, Asteroid, DynamicAsteroid and Motor. It excludes Equipment and Explosion. `Archetype::Free` does not clear the vector.

## Loaders

All loaders are `__cdecl` in `namespace Archetype`. They return the increase in the number of records in the corresponding databases. 0 means that the file did not open or is empty. DataConfig only warns in that case.

| Loader | Typical files | Section headers |
|---|---|---|
| `LoadEquipment` | `equipment\*_equip.ini` | `[Motor]`, `[Explosion]`, `[LootCrate]`, `[Commodity]`, `[Power]`, `[Engine]`, `[Armor]`, `[Shield]`, `[ShieldGenerator]`, `[Thruster]`, `[Gun]`, `[MineDropper]`, `[CounterMeasureDropper]`, `[Scanner]`, `[Light]`, `[Tractor]`, `[CargoPod]`, `[AttachedFX]`, `[InternalFX]`, `[TradeLane]`, `[RepairDroid]`, `[RepairKit]`, `[ShieldBattery]`, `[CloakingDevice]`, `[Munition]`, `[Mine]`, `[CounterMeasure]`, `[LOD]` |
| `LoadSolar` | `solar\solararch.ini` | `[Solar]`, `[CollisionGroup]`, `[Explosion]`, `[LOD]` |
| `LoadShips` | `ships\shiparch.ini`, `rtc_shiparch.ini` | `[Ship]`, `[CollisionGroup]`, `[LOD]`, `[Simple]`, `[Explosion]` |
| `LoadAsteroids` | `solar\asteroidarch.ini` | `[Asteroid]`, `[AsteroidMine]` (the same class), `[DynamicAsteroid]` |
| `LoadSimples` | `fx\explosions.ini` | `[Simple]`, `[Explosion]` |

A record block (Ship, Solar, Asteroid, Equipment) is read in these steps:

1. If a factory exists, `ICliObjFactory::Create(typeID)` returns a companion.
2. The object is created and given the companion.
3. The values are read in a loop. The key `inherit = <nickname>` copies the donor (looked up in the same database; a miss gives the warning `'inherit' failed. couldn't find %s`) and reading continues. Other keys go to `Read()`. Keys that the record does not know go to `ICliObj::Read`.
4. The record is inserted into the database.

`[CollisionGroup]` belongs to the last Ship or Solar. `[LOD]` belongs to the companion of the last leaf. `[Explosion]` goes to `LoadExplosion`. When `Read()` returns `false`, the loader calls `SinglePlayer()` and discards the result, which has no effect. The section is inserted anyway.

Common keys of `CRootArchetype::Read`: `nickname`, `DA_archetype` and `attachment_archetype` (mesh path), `type` (`OBJECT_TYPE` bit mask, 29 names), `ids_name`, `ids_info`, `explosion_arch`, `explosion_resistance`, `hit_pts`, `mass`, `rotation_inertia`, `phantom_physics` and `mission_property`.

`EqObj`: `docking_camera`, `docking_sphere`, `fuse`, `shield_link` (nick, hardpoint, generator hardpoint, and others) and `nomad`.

`[CollisionGroup]`: `obj`, `type` (19 names: Fin, ..., Starboard_Arm), `hit_pts`, `separable`, `destroy_parent`, `root_health_proxy`, `parent_impulse` and `child_impulse`, `mass`, `rotation_inertia`, `separation_explosion`, `debris_type`, `explosion_resistance`, `dmg_hp` and `dmg_obj`, `fuse`, `linked_equip`. The counter starts at 3 and increments (`++`) before assignment, so the first group ID is 4.

`[Motor]`: `nickname`, `accel`, `lifetime`, `delay` (defaults 15, 1.5 and 0).

`[Explosion]` (`Explosion`): `nickname`, `radius`, `impulse`, `hull_damage`, `energy_damage`, `process` (`shatter`, `disappear` or `none`), `lifetime`, `effect` (id [, strength]), `num_child_pieces`, `debris_impulse`, `innards_debris_*` and `debris_type`.

## `ICliObjFactory` and `ICliObj` interfaces

The client factory is the single `ICliObjFactory` object (in the exe, `src/Freelancer/Client/Common/CliArch.*`). It has one slot, `Create(int typeID, ICliObj** out)`. Server passes `nullptr`. In that case `CRootArchetype::Companion == nullptr` and all companion branches are skipped.

See [client archetype companions](freelancer_cliobj.md) for all 14 `ICliObj` slots and their lifetimes. The factory uses the following section IDs.

| TypeId | Section | TypeId | Section |
|---:|---|---:|---|
| 0 | `[Simple]` | 0x15 | `[Light]` |
| 2 | `[Solar]` | 0x16 | `[Tractor]` |
| 3 | `[Ship]` | 0x17 | `[AttachedFX]` |
| 4 | `[Asteroid]`/`[AsteroidMine]` | 0x18 | `[InternalFX]` |
| 5 | `[DynamicAsteroid]` | 0x19 | `[RepairDroid]` |
| 8 | `[LootCrate]` | 0x1A | `[RepairKit]` |
| 9 | `[CargoPod]` | 0x1B | `[ShieldBattery]` |
| 0xA | `[Commodity]` | 0x1C | `[CloakingDevice]` |
| 0xB | `[Power]` | 0x1D | `[TradeLane]` |
| 0xC | `[Engine]` | 0x1F | `[Munition]` |
| 0xD | `[Shield]` | 0x20 | `[Mine]` |
| 0xE | `[ShieldGenerator]` | 0x21 | `[CounterMeasure]` |
| 0xF | `[Thruster]` | 0x22 | `[Armor]` |
| 0x11 | `[Gun]` | 0x12/0x13 | `[MineDropper]`/`[CounterMeasureDropper]` |
| 0x14 | `[Scanner]` | | |

The companion is copied or inherited together with the record. `CRootArchetype::operator=` calls `AddRef` on the new companion and `Release` on the old one; `inherit =` relies on this for equipment.

## Mesh and physical parts

`CRootArchetype::Load` calls `Archetype::Load(path)`. It puts the mesh into the `DALib::g_Engine` index (the key is `DACOM_CRC::GetCRC32` of the path) and records `EngineIndex`. Then, except for `.sph`, `PhyArch::LoadSurfaces` reads the neighbouring `.sur` (format in [common.md](common.md), section "Archetypes").

`CMunitionArchetype::Load` with an empty `DA_archetype` uses the shared beam archetype `BEAM_ARCH` (`LoadBeamArchIdx` at the end of `LoadEquipment`).

`Archetype::Free` walks the databases, frees the records and releases `BEAM_ARCH`. `FreeExplosions` clears the explosions.

## Differences from the original

- The `operator=` of the leaf classes copies the donor on `inherit =`. These are `EqObj`, `Ship`, `Solar` and the `Equipment` family (`AttachedFXEquip`, `Launcher`, `Munition`, and others). The common `CRootArchetype::operator=` does not do it.
- The stores for `fuse`, `docking_sphere`, `shield_link`, `CollisionGroup` and the map of physical parts are modern containers, often by pointer in the slot of an old VC6 list. They are not VC6 structures.
- Addresses in the original and quirks of single functions are in the comments in `src/Game/Common/Archetypes`. See [fixed bugs](../retail_bugs_fixed.md) and [kept bugs](../retail_bugs_kept.md).
