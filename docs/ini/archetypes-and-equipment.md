# Archetype files and equipment sections

An archetype is a template shared by all game objects of the same kind. Common.dll reads these templates through `Archetype::LoadEquipment`, `LoadSolar`, `LoadShips`, `LoadAsteroids` and `LoadSimples`. This reference covers shared `Root` keys, non-weapon equipment, `[Motor]` and `[Explosion]`.

See also [weapons](archetypes-weapons.md), [ships, solars and asteroids](archetypes-ships-solars-asteroids.md) and [goods, loadouts and constants](goods-loadouts-constants.md).

**File locations.** The `[Data]` section of [freelancer.ini](freelancer-ini.md) lists the files. `GetFileSysPath(.., nullptr)` resolves paths relative to the data folder. Each key [selects a loader](../../src/Game/Common/Core/DataConfig.cpp#L56). The loader processes repeated keys in file order, which affects cross-record references.

| `[Data]` key | Loader | Sections understood |
|---|---|---|
| `equipment` (repeated) | `LoadEquipment` | `Motor`, `Explosion`, the 25 equipment kinds below, `LOD` |
| `solar` | `LoadSolar` | `Solar`, `CollisionGroup`, `Explosion`, `LOD` |
| `ships` (repeated) | `LoadShips` | `Ship`, `CollisionGroup`, `LOD`, `Simple`, `Explosion` |
| `asteroids` | `LoadAsteroids` | `Asteroid`, `AsteroidMine`, `DynamicAsteroid` |
| `explosions` (and `debris`, the same file) | `LoadSimples` | `Simple`, `Explosion` |

Any other section name in these files is skipped without a message ([ArchetypeLoader.cpp:453](../../src/Game/Common/Archetypes/ArchetypeLoader.cpp#L453)). The files are read as BINI or text by `INIReader` ([parsers.md](parsers.md)); section and key names are case-insensitive.

## Value notation used on these pages

| Type | Getter | Notes |
|---|---|---|
| `int` | `GetValueInt(i)` | MSVCRT `atoi` of the parameter: decimal only, wraps modulo 2^32, no hex. |
| `float` | `GetValueFloat(i)` / `ValueNum(i)` | `ParseNumber` (accepts `0x` hex etc. in text files); stored as `float` unless noted. |
| `bool` | `GetValueBool(i)` | Text files accept exactly `true`/`1`/`false`/`0` (case-insensitive); anything else logs "Invalid bool value" and gives `false`. |
| `str` (whole value) | `GetValueString()` | The entire right-hand side, commas included, as one string. |
| `str[i]` | `GetValueString(i)` | One comma-separated parameter, trimmed. |
| `id` | `CreateID(string)` | 32-bit hash of the text (lower-cased first, text truncated at 255 chars, null gives 0). Records are stored and looked up by this hash, so nicknames are case-insensitive and two names with the same hash collide. Used for every "nickname" and every reference to another record. |
| `cstr` | `StringAlloc(text, flag)` | Text interned in the process string pool; no interpretation. |

The **Default** column lists constructor values. Omitting a key preserves the default. For repeated scalar keys the last value wins. Values have no range checks unless specified.

## Loader behaviour (all archetype files)

* The loader reads each section in file order. On the client, [`ICliObj::Read`](client-world-fx-archetypes.md) reads the keys that the shared loader skips.
* The server ignores unknown keys in `Ship`, `Solar`, equipment, `Asteroid`, `DynamicAsteroid`, `Motor` and `Explosion` records.
* The client companion for the **last successfully inserted record** reads subsequent `[LOD]` sections. Common.dll skips them.
* Records without a `nickname` fail with "Loaded '%s' has no nickname .. not adding to database".
* For repeated nicknames, the loader keeps the first `Equipment`, `Asteroid`, `DynamicAsteroid`, `Ship` or `Simple` record. Duplicate `Ship` and `Simple` records log a warning. The ship warning reads "nickname = %s value is not unique".
* A duplicate `Solar` updates only `ids_name`, `ids_info`, `hit_pts`, `explosion_arch`, `explosion_resistance`, `mass`, `rotation_inertia` and `toughness`.
* An empty result ("contains no new definitions") logs a warning naming the file for `equipment`, `solar`, `ships`, `asteroids`, `explosions`, `loadouts`.
* `Archetype::LoadEquipment` also creates the shared `BEAM_ARCH` engine archetype after every file, whether or not the file opened.

### `inherit` (equipment, ship, solar, asteroid records)

`inherit = <nickname>` copies a previously loaded record of the same kind into the record being read and must come **before** the keys that should override it. The nickname of the record being read is preserved. Details that differ per kind:

* [Equipment](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L112) can inherit only from the same class. A missing parent logs `'inherit' failed. couldn't find %s`. A class mismatch silently skips the copy. `inherit` in an `Armor` record copies no fields.
* [Ships](../../src/Game/Common/Archetypes/ArchetypeLoader.cpp#L301) and [asteroids](../../src/Game/Common/Archetypes/ArchetypeLoader.cpp#L408) log a warning if the parent is missing. [Solars](../../src/Game/Common/Archetypes/ArchetypeLoader.cpp#L366) skip missing parents silently. See [which fields each type copies](archetypes-ships-solars-asteroids.md).

### Cross-record references

Define `loot_appearance` and `pod_appearance` targets before the equipment that uses them. If a target appears later in the file or in a later `[Data]` entry, the lookup fails (`ArchDB::Get(...) failed`) and leaves the reference empty.

The game resolves references stored only as an `id`, such as `explosion_arch`, `projectile_archetype`, `motor` and `loadout`, when it first uses them.

## Keys of every record (`CRootArchetype::Read`)

Every section of every archetype file accepts these ([Archetype.cpp:455](../../src/Game/Common/Archetypes/Archetype.cpp#L455)).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `nickname` | id (`str[0]`) | none (record rejected) | Record key. | [L457](../../src/Game/Common/Archetypes/Archetype.cpp#L457) |
| `DA_archetype` / `attachment_archetype` | cstr | empty | Path of the visual model file (the shipped data uses `.3db` and `.cmp` files); resolved by the engine, not validated by the loader. Both spellings set the same field. If empty on a Munition the shared `BEAM_ARCH` is used. | [L463](../../src/Game/Common/Archetypes/Archetype.cpp#L463) |
| `type` | object-type name (`str[0]`) | 0 | One of the object-type names in the table below (case-insensitive). An unknown name logs "unknown OBJECT_TYPE" and gives 0. Constructors preset the type for some classes (see below). | [L469](../../src/Game/Common/Archetypes/Archetype.cpp#L469) |
| `ids_name` | int | 0 | String-resource id of the display name. | [L475](../../src/Game/Common/Archetypes/Archetype.cpp#L475) |
| `ids_info` | int | 0 | String-resource id of the infocard. | [L481](../../src/Game/Common/Archetypes/Archetype.cpp#L481) |
| `explosion_arch` | id | 0 | `[Explosion]` nickname played on destruction. | [L487](../../src/Game/Common/Archetypes/Archetype.cpp#L487) |
| `explosion_resistance` | float | 1.0 | Scale of explosion damage taken. | [L493](../../src/Game/Common/Archetypes/Archetype.cpp#L493) |
| `hit_pts` | float | 100.0 (Equipment: 1.0, Shield: 0.0) | Maximum hit points: `CSimple::Init` starts the object at this value, and a mounted item gets its loadout health fraction times this value (`CEqObj` equipment setup). | [L499](../../src/Game/Common/Archetypes/Archetype.cpp#L499) |
| `mass` | float | 1.0 | Mass of the physics body built for the object (ship, solar, loot, projectile) or for a part that breaks off. Thrust, drag and impulses act against it. | [L505](../../src/Game/Common/Archetypes/Archetype.cpp#L505) |
| `rotation_inertia` | float x3 (`[0]`,`[1]`,`[2]`) | none (flag off) | Moment of inertia X, Y, Z; presence sets the "has rotation inertia" flag. | [L511](../../src/Game/Common/Archetypes/Archetype.cpp#L511) |
| `phantom_physics` | bool | false | When true, `CPhyCollisionStateManager` keeps the body a phantom while collision is enabled, so it registers overlaps but has no physical contact. | [L520](../../src/Game/Common/Archetypes/Archetype.cpp#L520) |
| `mission_property` | none | - | Recognised and ignored. | [L526](../../src/Game/Common/Archetypes/Archetype.cpp#L526) |

Constructor-preset object types (a later `type` key overrides them; for a `Munition` a later `seeker` key resets the type again): `LootCrate`, `Commodity` = `LOOT`; `Munition` = `BULLET` (becomes `GUIDED` as soon as `seeker` is `dumb` or `lock`, back to `BULLET` for any other `seeker` value); `Mine` = `MINE`; `Asteroid` = `ASTEROID`; `DynamicAsteroid` = internal value `0x40000000` (no name in the table).

### Object-type names (`type =`)

Table `OBJECT_TYPES` ([Archetype.cpp:309](../../src/Game/Common/Archetypes/Archetype.cpp#L309)); the value is the object-type bit mask. Matching is case-insensitive; the first match wins.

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

Added by the base class of all 25 equipment kinds ([ArchetypeEquipment.cpp:112](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L112)). `Root` keys are tried first.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `inherit` | nickname (`str`) | - | See "inherit" above. | [L117](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L117) |
| `use_count` | bool | true | Read and stored; no code uses it. | [L349](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L349) |
| `units_per_container` | int | 1 | Most units in one loot crate: `CSrvEqObj::BuildLoot` splits a dropped stack into crates of at most this many units, and `CSrvLoot::SplitStack` splits the stack of a destroyed cargo pod the same way. | [L355](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L355) |
| `volume` | float | 0.0 | Hold space one unit occupies: `EquipDesc::GetCargoSpaceOccupied` returns count times `volume` for items in the cargo bay, and the server compares the sum with the ship's `hold_size`. | [L368](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L368) |
| `tractored_explosion` | id | 0 | `[Explosion]` the client plays at a loot crate of this archetype when a tractor beam pulls it in. Empty removes the crate without an explosion (`CClientLootGameobj::Destroy`). | [L375](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L375) |
| `lootable` | bool | true | When false, `CEquip::IsLootable` returns false, so the server drops no loot for the item when its ship is destroyed or the part is shot off (the part separates instead), and the client disables the jettison button for it. | [L381](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L381) |

## Attached equipment keys (`CAttachedEquipmentArchetype::Read`)

Shared by `Shield`, `ShieldGenerator`, `Thruster`, `CargoPod`, `CloakingDevice` and every weapon launcher ([ArchetypeEquipment.cpp:489](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L489)). Applied after `Equipment` keys.

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `separation_explosion` | id (`str[0]`) | 0 | `[Explosion]` the client plays on the debris when the part is shot off as debris, except while the whole ship explodes (`CClientEquippedObj::SpawnPartDebris`). | [L494](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L494) |
| `debris_type` | id (`str[0]`) | 0 | Client `[Debris]` record of the object the separated part becomes. An unknown name logs a warning and uses the default debris record. | [L500](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L500) |
| `child_impulse` | float | 0.0 | Impulse `CAttachedEquip::Disconnect` applies to the part at its joint when it separates as debris. The server also adds `child_impulse / mass` (+/-25%) along the joint to the velocity of the loot crate a shot-off part becomes (`CSrvEqObj::BuildEquipLoot`). | [L506](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L506) |
| `parent_impulse` | float | 0.0 | Impulse `CAttachedEquip::Disconnect` applies to the ship at the joint when the part separates as debris. | [L512](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L512) |
| `HP_child` | cstr (`str[0]`) | empty | Hardpoint of the item's own model that `CNonPhysAttachment::Connect` joins to the mounting hardpoint. A failed connection logs an error. | [L518](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L518) |
| `toughness` | int | 0 | When several shield generators feed one shield, `CEShield::AddGen` selects the one with the highest `toughness`, and the client shield effects use that generator's client keys. No other code reads the equipment value. | [L524](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L524) |

## Equipment sections

The section name selects the class. The table below is the loader's dispatch table ([ArchetypeLoader.cpp:35](../../src/Game/Common/Archetypes/ArchetypeLoader.cpp#L35)); all names are matched case-insensitively and each section may appear any number of times.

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

Source: [L1396](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L1396).

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `decay_per_second` | float | 0.0 | Hit points lost per second in space; the runtime value is capped at 25% of `hit_pts`. | [L1411](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L1411) |
| `loot_appearance` | equipment nickname | none (the commodity itself) | Equipment whose model is shown as loot. Resolved at read time (see cross-record references). | [helper L155](../../src/Game/Common/Archetypes/Archetype.cpp#L155), [call L1417](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L1417) |
| `pod_appearance` | `CargoPod` nickname | none | Cargo pod record. Stored only if the found record is a `CargoPod`; any other class is ignored silently. | [L1420](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L1420) |

### `[Power]`

Source: [L576](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L576).

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `capacity` | float | 0.0 | Energy the power plant stores: the capacities of all undestroyed power plants add up to the ship's maximum power, and the ship starts full. | [L590](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L590) |
| `charge_rate` | float | 0.0 | Energy per second `CEPower::Update` adds to the ship's power, up to the maximum. | [L596](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L596) |
| `thrust_capacity` | float | 0.0 | Thruster energy the power plant stores: the values of all undestroyed power plants add up to the ship's maximum thruster energy, which thrusters draw from. | [L602](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L602) |
| `thrust_charge_rate` | float | 0.0 | Energy per second `CEPower::Update` adds to a ship's thruster energy, up to its maximum. | [L608](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L608) |

### `[Engine]`

Source: [L643](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L643).

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `power_usage` | float | 0.0 | Energy per second the engine draws at full throttle outside cruise. The draw is `abs(throttle)` times this value (`CEEngine::GetPowerDraw`). When the ship's power cannot cover a physics step, the engine applies no thrust in that step. | [L661](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L661) |
| `cruise_power_usage` | float | 0.0 | Energy per second the engine draws while cruise is engaged, also during the charge (`CEEngine::do_simulation_controller`). | [L667](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L667) |
| `cruise_charge_time` | float | 0.0 | Seconds from engaging cruise until the cruise thrust applies. Until then the engine gives normal throttle thrust. | [L673](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L673) |
| `max_force` | float | 0.0 | Engine force at full throttle: `CEEngine::GetThrust` returns throttle times this value. The ship's top speed is this force divided by the summed `linear_drag` of ship and engine. | [L679](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L679) |
| `linear_drag` | float | 0.0 | Linear drag `CShip::GetLinearDrag` adds to the ship's own `linear_drag` while the engine is active. In cruise `[EngineEquipConsts] CRUISE_DRAG` is added too. | [L685](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L685) |
| `indestructible` | bool | false | When true, the engine keeps working after the ship has lost all its `HpEngine0N` nozzle hardpoints (or has none), and the client keeps its engine sound (`CEEngine::IsFunctioning`). It does not protect the engine from damage. | [L691](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L691) |
| `reverse_fraction` | float | 0.0 | Multiplier `CEEngine::GetThrust` applies to the thrust at negative throttle. | [L697](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L697) |

### `[Armor]`

Source: [L735](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L735).

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `hit_pts_scale` | float | 1.0 | Divisor of the damage the server applies to the hull and to collision groups while the armour is mounted, so 2.0 halves that damage. The hit points themselves are unchanged. | [L747](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L747) |

### `[ShieldGenerator]`

Source: [L803](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L803).

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `hp_type` | hardpoint-type name (`str[0]`) | `hp_shield_generator` (5) | One entry of the hardpoint-type table in [archetypes-weapons.md](archetypes-weapons.md#hardpoint-type-names). **An unknown name sets the value 7 (`hp_elite_shield_generator`), not the default.** | [L914](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L914) |
| `shield_type` | id | 0 | Shield type matched against the `shield_mod` entries of a munition's `weapon_type` in `WeaponModDB.ini`: `CEShield::GetWeaponModifier` multiplies munition damage to the shield by the average of these modifiers over the shield's generators (1.0 for no entry). | [L926](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L926) |
| `regeneration_rate` | float | 0.0 | Shield hit points per second `CEShieldGenerator::Update` restores while the shield is below full and the ship's power covers the draw. | [L932](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L932) |
| `max_capacity` | float | 0.0 | Shield hit points the generator adds to its shield's maximum. The values of all generators on one shield add up (`CEShield::AddGen`). | [L938](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L938) |
| `constant_power_draw` | float | 0.0 | Energy per second the working generator draws from the ship's power. When the ship has less than a step's draw, the generator draws nothing and the shield does not regenerate in that step. | [L944](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L944) |
| `rebuild_power_draw` | float | 0.0 | Energy per second drawn in addition to `constant_power_draw` while the shield is below full. | [L950](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L950) |
| `offline_rebuild_time` | float | 0.0 | Seconds to rebuild after going offline. | [L956](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L956) |
| `offline_threshold` | float | 0.0 | Capacity fraction at which the shield goes offline. | [L962](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L962) |
| `hp_shield_type` | list of hardpoint-type names (`str[0..n]`) | empty list | Hardpoint types the generator can be mounted on, one per parameter until the first empty one. A name that is not in the hardpoint-type table is skipped silently. Repeated keys **append**. An empty list means "the built-in 34-entry list" (all `hp_*shield*` types). | [L968](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L968) |

### `[Thruster]`

Source: [L1016](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L1016).

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `power_usage` | float | 0.0 | Thruster energy per second the thruster draws while it fires (`CEThruster::do_simulation_controller`). When the ship's thruster energy (from `[Power] thrust_capacity`) cannot cover a step, the thruster does not push in that step and reports "not enough power". | [L1040](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L1040) |
| `max_force` | float | 0.0 | Force with which the firing thruster pushes the ship along its nose in each physics step that its energy cost is covered (`CEThruster::do_simulation_controller`). | [L1046](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L1046) |

### `[Scanner]`

Source: [L1067](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L1067).

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `power_usage` | float | 0.0 | Energy each cargo scan takes from the ship's power. With less power `CEScanner::ScanCargo` fails with "not enough power". | [L1081](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L1081) |
| `range` | float | 1000.0 | Radar range in metres, multiplied by (1 - scanner interference at the owner). The scanner lists objects within it and the HUD contact list and target selection use it (`CEScanner::GetRadarRange`). | [L1087](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L1087) |
| `cargo_scan_range` | float | 0.0 | Distance in metres up to which `CEScanner::ScanCargo` reads a target's cargo, multiplied by (1 - the stronger scanner interference of owner and target). | [L1093](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L1093) |

### `[Light]`

Source: [L1123](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L1123).

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `always_on` | bool | true | When true, the `CELightEquip` constructor switches the light on. Base-room ship props and equipment preview sets show only lights with `always_on = true`. | [L1136](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L1136) |
| `docking_light` | bool | false | When true, the server switches the light with docking: `pub::SpaceObj::Dock` turns all docking lights on when the dock host answers proceed or busy and off otherwise (`EQINFO_TYPE_DOCKING_LIGHTS`). | [L1142](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L1142) |

### `[Tractor]`

Source: [L1159](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L1159).

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `max_length` | float | 0.0 | Tractor range in metres from the beam source. Loot farther away is out of range. 0 (the default) means unlimited range (`CETractor::VerifyTarget`). | [L1171](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L1171) |
| `reach_speed` | float | 100.0 | Speed at which the beam extends. | [L1176](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L1176) |

### `[InternalFX]`

Source: [L1244](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L1244).

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `use_animation` | cstr (whole value) | empty | Animation script of the owner's model that the `CEInternalFX` constructor starts when the equipment is created. | [L1256](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L1256) |

### `[RepairDroid]`

Source: [L1277](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L1277).

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `repair_rate` | float | 0.0 | Hit points per second the server's repair droid restores on its damaged target, applied every 2 seconds. The droid loses the same amount from its own hit points. | [L1289](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L1289) |

### `[RepairKit]` and `[ShieldBattery]`

Source: [L1466](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L1466), [L1490](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L1490).

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `loot_appearance` | equipment nickname | none (the item itself) | Equipment whose model is shown as loot (resolved at read time). | [helper L155](../../src/Game/Common/Archetypes/Archetype.cpp#L155), calls [L1471](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L1471), [L1495](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L1495) |

### `[CloakingDevice]`

Source: [L1316](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L1316).

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `power_usage` | float | 0.0 | Read and stored; no code uses it. | [L1332](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L1332) |
| `cloakin_time` | float | 0.0 | Seconds the ship takes to become visible again after the device is switched off (`CECloakingDevice::CloakPercent`). | [L1338](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L1338) |
| `cloakout_time` | float | 0.0 | Seconds the ship takes to become fully cloaked after the device is switched on. | [L1344](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L1344) |
| `cloakin_fx` | id | 0 | Effect the client plays in world space at the ship when the device is switched off (decloaking). | [L1350](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L1350) |
| `cloakout_fx` | id | 0 | Effect the client plays on the device's root part when the device is switched on (cloaking) (`CCliCloakEquipFX::Notify`). | [L1356](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp#L1356) |

## `[Motor]` (in equipment files)

Defines a missile/torpedo motor referenced by `motor =` of a `Munition`. Parsed in `LoadEquipment` only ([ArchetypeLoader.cpp:154](../../src/Game/Common/Archetypes/ArchetypeLoader.cpp#L154), [ArchetypeMisc.cpp:110](../../src/Game/Common/Archetypes/ArchetypeMisc.cpp#L110)). A duplicate nickname updates the existing motor's `accel`, `lifetime`, `delay`.

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `nickname` | id (whole value) | none | Motor key. | [L120](../../src/Game/Common/Archetypes/ArchetypeMisc.cpp#L120) |
| `accel` | float | 15.0 | Acceleration in m/s^2 along the munition's nose while the motor burns: the server pushes the munition with mass * `accel` (`CSrvGuided`). | [L126](../../src/Game/Common/Archetypes/ArchetypeMisc.cpp#L126) |
| `lifetime` | float | 1.5 | Burn time in seconds: the motor burns from `delay` to `delay + lifetime` seconds after launch (`CGuided::MotorOn`). | [L132](../../src/Game/Common/Archetypes/ArchetypeMisc.cpp#L132) |
| `delay` | float | 0.0 | Seconds after launch before the motor starts to burn. | [L138](../../src/Game/Common/Archetypes/ArchetypeMisc.cpp#L138) |

## `[Explosion]` (equipment, solar, ship and explosion files)

Put `nickname` first in each [explosion section](../../src/Game/Common/Archetypes/ArchetypeLoader.cpp#L724). The [parser](../../src/Game/Common/Archetypes/ArchetypeMisc.cpp#L177) ignores preceding keys, later `nickname` lines and unknown keys. A second section with the same name updates only the fields it supplies, except on reload when the record resets.

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `nickname` | id (whole value) | none | Explosion key. | [loader L732](../../src/Game/Common/Archetypes/ArchetypeLoader.cpp#L732) |
| `radius` | float | 0.0 | Reach in metres. The server deals full damage to a target with d^2 - r^2 below `radius`^2/9, two thirds below 4*`radius`^2/9 and one third below `radius`^2 (d centre distance, r the target's radius). The client `impulse` reaches objects whose centre is inside `radius`. | [L179](../../src/Game/Common/Archetypes/ArchetypeMisc.cpp#L179) |
| `impulse` | float | 0.0 | Impulse the client applies, directed away from the blast, to the player's ship (unless it is the exploding object), debris and dynamic asteroids inside `radius` (`CAction_Explode::ApplyImpulse`). When the server runs the blast, it also applies `impulse` to every object in range that no player owns, once per part in range (`CStarSystem::Explode`). | [L184](../../src/Game/Common/Archetypes/ArchetypeMisc.cpp#L184) |
| `hull_damage` | float | 0.0 | Hit points dealt to the hull, mounted equipment and collision groups in reach, scaled by the distance band of `radius` and by the target's `explosion_resistance`. When the target has a working shield, only the shield takes damage (`hull_damage` * `[ShieldEquipConsts] HULL_DAMAGE_FACTOR` + `energy_damage`, scaled the same way) and hull, equipment and power take none (`CSrvEqObj::ExplosionHit`). | [L189](../../src/Game/Common/Archetypes/ArchetypeMisc.cpp#L189) |
| `energy_damage` | float | 0.0 | Energy drained from the power of an unshielded target in reach, scaled like `hull_damage`. It adds to the damage a shield takes. | [L194](../../src/Game/Common/Archetypes/ArchetypeMisc.cpp#L194) |
| `lifetime` | float `[0]`, optional float `[1]` | 0.0 / 10000.0 | `[0]` = minimum life; `[1]` = maximum life, defaults to `[0]` when given as `lifetime = x` (empty second parameter). The client draws the explosion's duration in seconds uniformly between the two (`CAction_Explode`). When it ends, `process` applies and effects and innards debris with a negative time start. | [L199](../../src/Game/Common/Archetypes/ArchetypeMisc.cpp#L199) |
| `effect` | id `[0]`, optional float `[1]` | - / -1.0 | `[0]` effect nickname; `[1]` start time in seconds after the explosion begins, where a negative value (-1 when omitted) starts the effect when the explosion's `lifetime` ends. The client plays each effect once at the blast point. Repeated keys append. | [L208](../../src/Game/Common/Archetypes/ArchetypeMisc.cpp#L208) |
| `process` | `none` \| `shatter` \| `disappear` | `disappear` | What the client does with the exploding object when the explosion's `lifetime` ends (stored as 2 / 0 / 1): `none` keeps it, `disappear` removes it, `shatter` removes it and turns its model parts into debris (see `num_child_pieces`). Case-insensitive. Any other value leaves the previous setting. | [L219](../../src/Game/Common/Archetypes/ArchetypeMisc.cpp#L219) |
| `debris_type` | id `[0]`, optional int `[1]` | - / count 0 | `[0]` client `[Debris]` record, `[1]` its selection weight. For each shatter piece and innards debris object, `PickExplosionDebrisArch` draws a number in [0, 1) and takes the first entry whose running weight sum exceeds it, else the default debris record. `[1]` is read as an int, as in the original, so fractional weights such as the stock `0.33` read as 0 and the default record is used ([CO-075](../retail_bugs_kept.md#co-075)). Repeated keys append. | [L231](../../src/Game/Common/Archetypes/ArchetypeMisc.cpp#L231) |
| `num_child_pieces` | int (truncated float) | 0 | With `process = shatter`: the most model parts `CAction_Explode::Shatter` turns into debris. Parts beyond it are discarded. | [L241](../../src/Game/Common/Archetypes/ArchetypeMisc.cpp#L241) |
| `debris_impulse` | float | 5.0 | Impulse each shatter piece gets away from the object's centre, plus a random part up to a quarter of it. Innards debris get a random speed up to twice this value along their spawn offset. | [L247](../../src/Game/Common/Archetypes/ArchetypeMisc.cpp#L247) |
| `innards_debris_object` | id (whole value) | - | `[Simple]` nickname of an interior debris object; `CAction_Explode::SpawnInnardsDebris` picks one of the listed objects at random for each piece. Repeated keys append. | [L252](../../src/Game/Common/Archetypes/ArchetypeMisc.cpp#L252) |
| `innards_debris_radius` | float | 0.0 | Radius in metres of the sphere around the blast point in which interior debris spawns; 0 or less uses the object's physical radius. | [L257](../../src/Game/Common/Archetypes/ArchetypeMisc.cpp#L257) |
| `innards_debris_start_time` | float | -1.0 | Seconds after the explosion begins at which interior debris spawns. A negative value spawns it when the explosion's `lifetime` ends. | [L262](../../src/Game/Common/Archetypes/ArchetypeMisc.cpp#L262) |
| `innards_debris_num` | float | 0.0 | Number of interior debris pieces spawned. Above 0 without any `innards_debris_object` logs an error and spawns none. | [L267](../../src/Game/Common/Archetypes/ArchetypeMisc.cpp#L267) |

## `[Simple]` records

In `ships\shiparch.ini` and `fx\explosions.ini`, a `[Simple]` section accepts only `Root` keys and client companion settings. [ArchetypeLoader.cpp:171](../../src/Game/Common/Archetypes/ArchetypeLoader.cpp#L171) keeps the first definition and warns about duplicates.
