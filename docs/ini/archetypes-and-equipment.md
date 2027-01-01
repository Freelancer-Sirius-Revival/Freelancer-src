# Archetype files and equipment sections

An archetype is a template shared by all game objects of the same kind. Common.dll reads these templates through `Archetype::LoadEquipment`, `LoadSolar`, `LoadShips`, `LoadAsteroids` and `LoadSimples`. This reference covers shared `Root` keys, non-weapon equipment, `[Motor]` and `[Explosion]`.

See also [weapons](archetypes-weapons.md), [ships, solars and asteroids](archetypes-ships-solars-asteroids.md) and [goods, loadouts and constants](goods-loadouts-constants.md).

**File locations.** The `[Data]` section of [freelancer.ini](freelancer-ini.md) lists the files. `DataConfig::Startup` ([DataConfig.cpp](../../src/Game/Common/Core/DataConfig.cpp)) calls the loaders in file order, which affects cross-record references.

| `[Data]` key | Loader | Sections understood |
|---|---|---|
| `equipment` (repeated) | `LoadEquipment` | `Motor`, `Explosion`, the 25 equipment kinds below, `LOD` |
| `solar` | `LoadSolar` | `Solar`, `CollisionGroup`, `Explosion`, `LOD` |
| `ships` (repeated) | `LoadShips` | `Ship`, `CollisionGroup`, `LOD`, `Simple`, `Explosion` |
| `asteroids` | `LoadAsteroids` | `Asteroid`, `AsteroidMine`, `DynamicAsteroid` |
| `explosions` (and `debris`, the same file) | `LoadSimples` | `Simple`, `Explosion` |

Any other section name in these files is skipped without a message ([ArchetypeLoader.cpp](../../src/Game/Common/Archetypes/ArchetypeLoader.cpp)).

## Value notation used on these pages

See [common types](parsers.md#conventions-used-in-the-other-pages). `cstr` is text stored in the string pool of the process, without interpretation. Two nicknames with the same hash collide.

Values have no range checks unless specified.

## Loader behaviour (all archetype files)

* The loader reads each section in file order. On the client, [`ICliObj::Read`](client-world-fx-archetypes.md) reads the keys that the shared loader skips.
* Unknown sections and keys are ignored. The decomp [logs a warning](parsers.md#iteration-model) for each, on FLServer not for the keys that only the client reads.
* A `[LOD]` section belongs to the record before it in the file and is read on the client only. If the loader left that record out, for example for a repeated nickname, it ignores the `[LOD]` too.
* Records without a `nickname` fail with "Loaded '%s' has no nickname .. not adding to database".
* For repeated nicknames, the loader keeps the first `Equipment`, `Asteroid`, `DynamicAsteroid`, `Ship` or `Simple` record. Duplicate `Ship` and `Simple` records log a warning. The ship warning reads "nickname = %s value is not unique".
* A duplicate `Solar` updates only `ids_name`, `ids_info`, `hit_pts`, `explosion_arch`, `explosion_resistance`, `mass`, `rotation_inertia` and `toughness`.
* A file of `equipment`, `solar`, `ships`, `asteroids`, `explosions` or `loadouts` that adds no record logs the warning "contains no new definitions" with its name.

### `inherit` (equipment, ship, solar, asteroid records)

`inherit = <nickname>` copies a previously loaded record of the same kind into the record being read and must come **before** the keys that should override it. The nickname of the record being read is preserved. Details that differ per kind:

* Equipment can inherit only from the same class. A missing parent logs `'inherit' failed. couldn't find %s`. A class mismatch skips the copy without a message. `inherit` in an `Armor` record copies only the client companion fields.
* Ships, solars and asteroids log a warning if the parent is missing. See [which fields each type copies](archetypes-ships-solars-asteroids.md).

### Cross-record references

Define `loot_appearance` and `pod_appearance` targets before the equipment that uses them. If a target appears later in the file or in a later `[Data]` entry, the lookup fails (`ArchDB::Get(...) failed`) and leaves the reference empty.

The game resolves references stored only as an `id`, such as `explosion_arch`, `projectile_archetype`, `motor` and `loadout`, when it first uses them. After each equipment file the loader checks `projectile_archetype`: a launcher that names equipment of another class than the `Munition`, `Mine` or `CounterMeasure` it fires logs an error and has no projectile.

## Keys of every record (`CRootArchetype::Read`)

Every section of the archetype files except `[Motor]`, `[Explosion]`, `[CollisionGroup]` and `[LOD]` accepts these ([Archetype.cpp](../../src/Game/Common/Archetypes/Archetype.cpp)).

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | id (`str[0]`) | none (record rejected) | Unique name of the record. Other files refer to the record by this name. |
| `DA_archetype` / `attachment_archetype` | cstr | empty | Path of the visual model, a `.3db` or `.cmp` file. Both spellings set the same value. If the file cannot be loaded, the object has no model and one error line with its section is logged. Munition without this key uses the shared model `BEAM_ARCH`. |
| `type` | object-type name (`str[0]`) | 0 | Object type: one of the names in the table below (case-insensitive). An unknown name logs "unknown OBJECT_TYPE" and gives 0. Some classes have their own default (see below). |
| `ids_name` | int | 0 | String-resource id of the display name. |
| `ids_info` | int | 0 | String-resource id of the infocard. |
| `explosion_arch` | id | 0 | `[Explosion]` that is played when the object is destroyed. With an unknown name there is no explosion, and an error is logged at start. |
| `explosion_resistance` | float | 1.0 | Factor for explosion damage the object takes. `0.5` halves the damage, `2.0` doubles it. |
| `hit_pts` | float | 100.0 (Equipment: 1.0, Shield: 0.0) | Maximum hit points. Object starts with this value. Mounted items start with this value times the health in their loadout. Objects and unmounted items with 0 count as undamaged. |
| `mass` | float | 1.0 | Mass of the object (ship, solar, loot, projectile) or of a part that breaks off. Heavier objects change their speed less under thrust, drag and impulses. For a ship, the `mass` of its equipment is added, and for a player's ship also that of [each unit of cargo](../deviations.md#weapons-equipment-and-objects). |
| `rotation_inertia` | float x3 (`[0]`,`[1]`,`[2]`) | none | Moment of inertia about X, Y and Z. All three values must be above 0, otherwise the line is ignored with an error. Without this key the game calculates it from the collision model. |
| `phantom_physics` | bool | false | `true`: other objects pass through this object. Game still detects that they overlap. |
| `mission_property` | none | - | Ignored in this pass. Random missions read this key from `ships\shiparch.ini`, see [random-missions.md](random-missions.md). |

Constructor-preset object types (a later `type` key overrides them; for a `Munition` a later `seeker` key resets the type again): `LootCrate`, `Commodity` = `LOOT`; `Munition` = `BULLET` (becomes `GUIDED` as soon as `seeker` is `dumb` or `lock`, back to `BULLET` for any other `seeker` value); `Mine` = `MINE`; `Asteroid` = `ASTEROID`; `DynamicAsteroid` = internal value `0x40000000` (no name in the table).

### Object-type names (`type =`)

Table `OBJECT_TYPES`; the value is the object-type bit mask. Matching is case-insensitive; the first match wins.

| Name | Bits | Name | Bits | Name | Bits |
|---|---|---|---|---|---|
| `NONE` | 0 | `MOON` | 0x1 | `PLANET` | 0x2 |
| `SUN` | 0x4 | `BLACKHOLE` | 0x8 | `SATELLITE` | 0x10 |
| `DOCKING_RING` | 0x20 | `JUMP_GATE` | 0x40 | `TRADELANE_RING` | 0x80 |
| `STATION` | 0x100 | `WAYPOINT` | 0x200 | `AIRLOCK_GATE` | 0x400 |
| `JUMP_HOLE` | 0x800 | `WEAPONS_PLATFORM` | 0x1000 | `DESTROYABLE_DEPOT` | 0x2000 |
| `NON_TARGETABLE` | 0x4000 | `MISSION_SATELLITE` | 0x8000 | `FIGHTER` | 0x10000 |
| `FREIGHTER` | 0x20000 | `GUNBOAT` | 0x40000 | `CRUISER` | 0x80000 |
| `TRANSPORT` | 0x100000 | `CAPITAL` | 0x200000 | `MINING` | 0x400000 |
| `GUIDED` | 0x1000000 | `BULLET` | 0x2000000 | `MINE` | 0x4000000 |
| `LOOT` | 0x10000000 | `ASTEROID` | 0x20000000 | | |

The same table is used by `[CollisionConsts] damage` in `constants.ini` ([goods-loadouts-constants.md](goods-loadouts-constants.md)).

## Keys of every equipment record (`CEquipmentArchetype::Read`)

Added by the base class of all 25 equipment kinds ([ArchetypeEquipment.cpp](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp)). `Root` keys are tried first.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `inherit` | nickname (`str`) | - | Copies the values of an earlier record of the same class. Write it before keys that replace copied values. Section "inherit" describes the details. |
| `use_count` | bool | true | No effect. |
| `units_per_container` | int | 1 | Maximum number of units in one loot crate. Larger stack, also of a destroyed cargo pod, is split into several crates. A value below 1 is ignored and logged. |
| `volume` | float | 0.0 | Cargo space of one unit. Volume of all items in the cargo hold must fit into `hold_size` of the ship. |
| `tractored_explosion` | id | 0 | `[Explosion]` that is played when a tractor beam pulls in a loot crate of this archetype. Without it the crate disappears without an explosion. |
| `lootable` | bool | true | `false`: item leaves no loot when its ship is destroyed or it is shot off, and the player cannot jettison it. Part that is shot off then floats away as debris. |
| `hp_type` | id | none | The one hardpoint type of the item, a name from `hardpoint_types.ini` ([world-data.md](world-data.md#13-hardpoint-types-data-hardpoint_types)). The original reads the key only for `[ShieldGenerator]` and `[Munition]`; its lists `hp_gun_type` and `hp_shield_type` are no longer read. The player can mount weapons, shield generators, thrusters, engines, power plants, scanners, tractor beams, repair droids, armor and cloaking devices only on a hardpoint with this type, and without the key on none. For a munition it only marks torpedoes. An unknown name counts as `hp_elite_shield_generator` for a shield generator, as in the original, and as no type for the others. |

## Attached equipment keys (`CAttachedEquipmentArchetype::Read`)

Shared by `Shield`, `ShieldGenerator`, `Thruster`, `CargoPod`, `CloakingDevice` and every weapon launcher ([ArchetypeEquipment.cpp](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp)). Applied after `Equipment` keys.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `separation_explosion` | id (`str[0]`) | 0 | `[Explosion]` that is played on the debris when this part is shot off. It is not played while the whole ship explodes. |
| `debris_type` | id (`str[0]`) | 0 | Client `[Debris]` record of the separated part. An unknown name logs a warning, and the default debris record is used. |
| `child_impulse` | float | 0.0 | Impulse on this part when it breaks off as debris. If the part becomes a loot crate, the crate gets the additional speed `child_impulse / mass` (+/-25%) along its joint. |
| `parent_impulse` | float | 0.0 | Impulse on the ship when this part breaks off as debris. It acts at the joint of the part. |
| `HP_child` | cstr (`str[0]`) | empty | Hardpoint of the item's own model that is joined to the mounting hardpoint. Failed connection logs an error. |
| `toughness` | int | 0 | If a shield has several generators, shield effects of the client come from the generator with the highest `toughness`. It has no other effect. |

## Equipment sections

The section name selects the class. The table below is the loader's dispatch table ([ArchetypeLoader.cpp](../../src/Game/Common/Archetypes/ArchetypeLoader.cpp)); all names are matched case-insensitively and each section may appear any number of times.

| Section | Class | Reads | Notes |
|---|---|---|---|
| `LootCrate` | LootCrate | Root + Equipment | Object type preset to `LOOT`. No own keys. |
| `Commodity` | Commodity | + `decay_per_second`, `loot_appearance`, `pod_appearance` | Object type preset to `LOOT`. |
| `Power` | Power | + 4 keys | |
| `Engine` | Engine | + 7 keys | |
| `Armor` | Armor | + `hit_pts_scale` | |
| `Shield` | Shield | Root + Equipment + AttachedEquipment | `hit_pts` default is 0. No own keys. |
| `ShieldGenerator` | ShieldGenerator | + 9 keys | |
| `Thruster` | Thruster | + 2 keys | |
| `Gun`, `MineDropper`, `CounterMeasureDropper` | launchers | see [archetypes-weapons.md](archetypes-weapons.md) | |
| `Scanner` | Scanner | + 3 keys | |
| `Light` | Light | + 2 keys | |
| `Tractor` | Tractor | + 2 keys | |
| `CargoPod` | CargoPod | AttachedEquipment keys | No own keys. |
| `AttachedFX` | AttachedFXEquip | Root + Equipment | No own keys (the client companion reads its visual keys). |
| `InternalFX` | InternalFXEquip | + `use_animation` | |
| `TradeLane` | TradeLaneEquip | Root + Equipment | No own keys. |
| `RepairDroid` | RepairDroid | + `repair_rate` | |
| `RepairKit` | RepairKit | + `loot_appearance` | |
| `ShieldBattery` | ShieldBattery | + `loot_appearance` | |
| `CloakingDevice` | CloakingDevice | + 5 keys | |
| `Munition`, `Mine`, `CounterMeasure` | projectiles | see [archetypes-weapons.md](archetypes-weapons.md) | |

Example (synthetic):

```ini
[Engine]
nickname = demo_engine_01
ids_name = 1000
DA_archetype = equipment\models\demo_engine.cmp
hit_pts = 2000
volume = 5
max_force = 30000
power_usage = 20
linear_drag = 0.4
```

### `[Commodity]`

| Key | Type | Default | Meaning |
|---|---|---|---|
| `decay_per_second` | float | 0.0 | Hit points lost per second in space. More than 25% of `hit_pts` per second is not possible. |
| `loot_appearance` | equipment nickname | none (the commodity itself) | Equipment whose model is shown when this commodity floats in space as loot. |
| `pod_appearance` | `CargoPod` nickname | none | `CargoPod` record that is used for this commodity. Any other class is ignored without a message. |

### `[Power]`

| Key | Type | Default | Meaning |
|---|---|---|---|
| `capacity` | float | 0.0 | Energy that this power plant stores. Capacities of all undestroyed power plants add up to the maximum power of the ship. Ship starts with full power. |
| `charge_rate` | float | 0.0 | Energy per second that the power plant adds to the power of the ship, up to its maximum. |
| `thrust_capacity` | float | 0.0 | Thruster energy that this power plant stores. Values of all undestroyed power plants add up to the maximum thruster energy of the ship. |
| `thrust_charge_rate` | float | 0.0 | Energy per second that the power plant adds to the thruster energy of the ship, up to its maximum. |

### `[Engine]`

| Key | Type | Default | Meaning |
|---|---|---|---|
| `power_usage` | float | 0.0 | Energy per second that the engine uses at full throttle outside cruise. At lower throttle it uses proportionally less. If the ship has too little power, the engine gives no thrust. |
| `cruise_power_usage` | float | 0.0 | Energy per second that the engine uses in cruise, also while it charges. |
| `cruise_charge_time` | float | 0.0 | Seconds from engaging cruise until cruise thrust starts. Until then the engine gives normal thrust. |
| `cruise_speed` | float | 0.0 | Cruise speed of ships with this engine in m/s. `0` or no line: `[EngineEquipConsts] CRUISING_SPEED`. Client and server must load the same value. |
| `max_force` | float | 0.0 | Engine force at full throttle. At lower throttle it is proportionally lower. Top speed of the ship is this force divided by `linear_drag` of ship and engine together. |
| `linear_drag` | float | 0.0 | Linear drag that is added to `linear_drag` of the ship while the engine is active. Cruise adds `[EngineEquipConsts] CRUISE_DRAG` too. |
| `indestructible` | bool | false | `true`: engine works, and its sound plays, even if the ship has lost all its `HpEngine0N` hardpoints or has none. Engine can still be damaged. |
| `reverse_fraction` | float | 0.0 | Factor for engine thrust in reverse. `0`: no reverse thrust. |

### `[Armor]`

| Key | Type | Default | Meaning |
|---|---|---|---|
| `hit_pts_scale` | float | 1.0 | Hull and collision groups of the ship take damage divided by this value. `2.0` halves the damage. Hit points do not change. |

### `[ShieldGenerator]`

| Key | Type | Default | Meaning |
|---|---|---|---|
| `shield_type` | id | 0 | Shield type. It decides how much damage each weapon type does to the shield, according to its `shield_mod` entries in `WeaponModDB.ini`. Without an entry the factor is 1.0. If a shield has several generators, the average of their factors counts. |
| `regeneration_rate` | float | 0.0 | Hit points per second that the shield regains while it is not full and the ship has enough power. |
| `max_capacity` | float | 0.0 | Hit points that this generator adds to the maximum of its shield. Values of all generators of one shield add up. |
| `constant_power_draw` | float | 0.0 | Energy per second that the working generator uses from the power of the ship. While the ship has too little power, the generator uses none and the shield does not regenerate. |
| `rebuild_power_draw` | float | 0.0 | Additional energy per second while the shield is below full. It is added to `constant_power_draw`. |
| `offline_rebuild_time` | float | 0.0 | Shield stays offline for this many seconds after it went down. Shield battery ends this time. Then the shield returns when its capacity is above `offline_threshold` and the hull is not at 0. With several generators the longest time counts. |
| `offline_threshold` | float | 0.0 | Shield goes offline when its capacity falls to this share (0 to 1) of its maximum. With several generators their average counts. |

### `[Thruster]`

| Key | Type | Default | Meaning |
|---|---|---|---|
| `power_usage` | float | 0.0 | Thruster energy per second that the thruster uses while it fires. If the ship has too little (see `[Power] thrust_capacity`), the thruster does not push and reports "not enough power". |
| `max_force` | float | 0.0 | Force with which the thruster pushes the ship along its nose while it fires and has enough energy. |

### `[Scanner]`

| Key | Type | Default | Meaning |
|---|---|---|---|
| `power_usage` | float | 0.0 | Energy that each cargo scan uses from the power of the ship. With less power the scan fails with "not enough power". |
| `range` | float | 1000.0 | Radar range in metres. Contact list and target selection use only objects within this range. Scanner interference at the ship reduces it. |
| `cargo_scan_range` | float | 0.0 | Cargo of a target can be scanned up to this distance in metres. Scanner interference reduces it. The stronger interference at the ship or the target counts. |

### `[Light]`

| Key | Type | Default | Meaning |
|---|---|---|---|
| `always_on` | bool | true | `true`: light is on from the start. `false`: it is off, and base-room ship props and equipment preview do not show it. |
| `docking_light` | bool | false | `true`: light shows that its ship is docking. Server switches it on when a dock accepts the request of the ship or lets it wait, and off after any other answer. |

### `[Tractor]`

| Key | Type | Default | Meaning |
|---|---|---|---|
| `max_length` | float | 0.0 | Tractor range in metres from the beam source. Loot farther away is out of range. `0` means unlimited range. |
| `reach_speed` | float | 100.0 | Speed in m/s at which the beam extends. |

### `[InternalFX]`

| Key | Type | Default | Meaning |
|---|---|---|---|
| `use_animation` | cstr (whole value) | empty | Animation script of the owner's model that starts when this equipment is created. |

### `[RepairDroid]`

| Key | Type | Default | Meaning |
|---|---|---|---|
| `repair_rate` | float | 0.0 | Hit points per second that the repair droid restores on its damaged ship, applied every 2 seconds. Droid loses the same number of its own hit points. |

### `[RepairKit]` and `[ShieldBattery]`

| Key | Type | Default | Meaning |
|---|---|---|---|
| `loot_appearance` | equipment nickname | none (the item itself) | Equipment whose model is shown when this item floats in space as loot. |

### `[CloakingDevice]`

| Key | Type | Default | Meaning |
|---|---|---|---|
| `power_usage` | float | 0.0 | No effect. |
| `cloakin_time` | float | 0.0 | Ship becomes visible in this many seconds after the device is switched off. |
| `cloakout_time` | float | 0.0 | Ship becomes fully cloaked in this many seconds after the device is switched on. |
| `cloakin_fx` | id | 0 | Effect at the position of the ship when the device is switched off (decloaking). It does not move with the ship. |
| `cloakout_fx` | id | 0 | Effect on the device when it is switched on (cloaking). |

## `[Motor]` (in equipment files)

Defines a missile/torpedo motor referenced by `motor =` of a `Munition`. Parsed in `LoadEquipment` only ([ArchetypeLoader.cpp](../../src/Game/Common/Archetypes/ArchetypeLoader.cpp), [ArchetypeMisc.cpp](../../src/Game/Common/Archetypes/ArchetypeMisc.cpp)). A duplicate nickname updates the existing motor's `accel`, `lifetime`, `delay`.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `nickname` | id (whole value) | none | Name of the motor. Munitions refer to it by this name. |
| `accel` | float | 15.0 | Acceleration in m/s^2 along the munition's nose while the motor burns. |
| `lifetime` | float | 1.5 | Burn time of the motor in seconds. It starts after `delay`. |
| `delay` | float | 0.0 | Motor starts to burn this many seconds after launch. |

## `[Explosion]` (equipment, solar, ship and explosion files)

Read by `Archetype::LoadExplosion` in [ArchetypeLoader.cpp](../../src/Game/Common/Archetypes/ArchetypeLoader.cpp). Put `nickname` first in each section. The parser ignores preceding keys, later `nickname` lines and unknown keys. A second section with the same name updates only the fields it supplies, except on reload when the record resets.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `nickname` | id (whole value) | none | Name of the explosion. Other files refer to it by this name. |
| `radius` | float | 0.0 | Reach in metres. Damage falls in steps: full damage in the inner third of the radius, two thirds of it up to two thirds of the radius, one third up to the full radius. Larger targets are hit from farther away, because their own radius counts too. `impulse` pushes objects whose centre is inside `radius`. |
| `impulse` | float | 0.0 | Push away from the explosion for objects inside `radius`. Client pushes the player's ship (unless it is the exploding object), debris and dynamic asteroids. Server pushes every object that no player owns, once for each part in range. |
| `hull_damage` | float | 0.0 | Damage in hit points to the hull, mounted equipment and collision groups in reach. It is scaled by distance (see `radius`) and by `explosion_resistance` of the target. If the target has a working shield, only the shield takes damage: `hull_damage` * `[ShieldEquipConsts] HULL_DAMAGE_FACTOR` + `energy_damage`, scaled in the same way. A negative value [repairs](../deviations.md#weapons-equipment-and-objects) instead; a shield takes damage by its size. |
| `energy_damage` | float | 0.0 | Energy that a target without a working shield loses from its power, scaled like `hull_damage`. Working shield takes it as additional damage. |
| `lifetime` | float `[0]`, optional float `[1]` | 0.0 / 10000.0 | Duration of the explosion in seconds: `[0]` minimum, `[1]` maximum. Client picks a random value between them. With one value the duration is fixed. At the end `process` happens, and effects and interior debris with a negative start time appear. |
| `effect` | id `[0]`, optional float `[1]` | - / -1.0 | `[0]`: effect nickname. `[1]`: start time in seconds after the explosion begins. A negative value (-1 if omitted) starts the effect when `lifetime` of the explosion ends. Each effect is played once at the centre of the explosion. Repeated keys add effects. |
| `process` | `none` \| `shatter` \| `disappear` | `disappear` | What happens to the exploding object when `lifetime` of the explosion ends. `none`: it stays. `disappear`: it is removed. `shatter`: it is removed and its model parts become debris (see `num_child_pieces`). Case-insensitive. Any other value changes nothing. |
| `debris_type` | id `[0]`, optional float `[1]` | - / count 0 | `[0]`: client `[Debris]` record for shattered pieces and interior debris. `[1]`: probability from 0 to 1 that a piece uses this record. Repeated keys add records. If all values add up to less than 1, the default debris record is used for the rest. In the original, a value such as the stock `0.33` counts as 0, because it is read as an int ([CO-075](../retail_bugs_fixed.md#co-075)). |
| `num_child_pieces` | int (truncated float) | 0 | With `process = shatter`: maximum number of model parts that become debris. Further parts disappear. |
| `debris_impulse` | float | 5.0 | Impulse that pushes each piece of a shattered object away from the centre of the object. Up to a quarter of it is added at random. Interior debris gets a random speed of up to twice this value away from the centre. |
| `innards_debris_object` | id (whole value) | - | `[Simple]` record of an interior debris object. Repeated keys add objects. Each piece is one of them, chosen at random. |
| `innards_debris_radius` | float | 0.0 | Interior debris appears inside a sphere of this radius in metres around the centre of the explosion. `0` or less: physical radius of the object is used. |
| `innards_debris_start_time` | float | -1.0 | Interior debris appears this many seconds after the explosion begins. Negative value: it appears when `lifetime` of the explosion ends. |
| `innards_debris_num` | float | 0.0 | Number of interior debris pieces. Without `innards_debris_object` there are none, and a value above 0 logs an error. |

## `[Simple]` records

In `ships\shiparch.ini` and `fx\explosions.ini`, a `[Simple]` section accepts only `Root` keys and client companion settings. [ArchetypeLoader.cpp](../../src/Game/Common/Archetypes/ArchetypeLoader.cpp) keeps the first definition and warns about duplicates.
