# Client companion keys of archetype records (`ICliObj::Read`, `[LOD]`)

Archetype files (ships, solars, asteroids, equipment, explosions) are read by Common's archetype loader ([archetypes-and-equipment.md](archetypes-and-equipment.md)). In the client every record also carries a **companion** object (`Archetype::ICliObj`, created by the client's factory) that holds the data only the client needs: effect and sound references, cockpit and camera parameters, LOD ranges, light parameters. This page lists the keys the companions understand and the `[LOD]` section. The system-file readers are in [client-world-fx.md](client-world-fx.md), the effects these keys refer to are in [client-world-fx-effects.md](client-world-fx-effects.md).

**File location / how it is found.** The same files and `[Data]` keys as the archetype records (`equipment`, `solar`, `ships`, `asteroids`, `explosions`; see [freelancer-ini.md](freelancer-ini.md)), read through `INI_Reader` ([parsers.md](parsers.md)). Nothing is read by the client from a separate file. Notation (`str`, `id`, `float`, ...) is explained in [client-world-fx.md](client-world-fx.md#notation); `id` values here are nicknames of effects (`[Effect]`), sounds or meshes, hashed with `CreateID`, and **their existence is not checked when the key is read**.

## How the companion is reached

* While a record's section is being read, Common offers every key to the record class first (`CRootArchetype::Read` and the leaf classes, [Archetype.cpp:453](../../src/Game/Common/Archetypes/Archetype.cpp#L453)). Only a key that the record class does **not** consume falls through to `Companion->Read(reader)` ([Archetype.cpp:527](../../src/Game/Common/Archetypes/Archetype.cpp#L527)). A key that Common already handles (for example `ids_info`) therefore never reaches the companion even if the companion code also tests it.
* Each companion class first calls its base class, so the generic keys of section 2 are accepted by every record kind. A key nobody consumes is ignored without a message by the client (what the loader does with the `false` result is described in [archetypes-and-equipment.md](archetypes-and-equipment.md)).
* A `[LOD]` section is not read by Common: the loader hands it to the companion of the last record that was inserted successfully ([ArchetypeLoader.cpp:444](../../src/Game/Common/Archetypes/ArchetypeLoader.cpp#L444)), so it must follow the record it belongs to.
* Records marked "inherit" copy the donor's companion fields too, so a key given in the donor is inherited ([archetypes-and-equipment.md](archetypes-and-equipment.md)).

The companion class is chosen by the section kind ([CCliObjFactoryArchetype::Create, CliArch.cpp:2959](../../src/Freelancer/Client/Common/CliArch.cpp#L2959)):

| Section | Companion | Extra keys |
|---|---|---|
| `[Ship]` | `CCliShipArchetype` | section 3 |
| `[Solar]` | `CCliSolarArchetype` | section 4 |
| `[Asteroid]`, `[AsteroidMine]` | `FCliAsteroid` | none (generic keys only) |
| `[DynamicAsteroid]` | `CCliDynamicAsteroidArchetype` | section 5 |
| `[Engine]` | `CCliEngineArchetype` | section 6 |
| `[Shield]` | `FCliEQShield` | none |
| `[ShieldGenerator]` | `CCliShieldGeneratorArchetype` | section 7 |
| `[Thruster]` | `CCliEQThrusterArchetype` | section 8 |
| `[Gun]` | `CCliGunArchetype` (a launcher) | section 9 |
| `[MineDropper]`, `[CounterMeasureDropper]` | `CCliLauncherArchetype` | section 9 |
| `[Light]` | `CCliEQLightArchetype` | section 10 |
| `[Tractor]` | `CCliTractorArchetype` | section 11 |
| `[AttachedFX]` | `CCliEQAttachedFXArchetype` | section 12 |
| `[InternalFX]` | `CCliInternalFXArchetype` | section 13 |
| `[RepairDroid]` | `CCliRepairDroidArchetype` | section 14 |
| `[TradeLane]` | `CCliTradeLaneArchetype` | section 15 |
| `[Munition]` | `CCliMunitionArchetype` | section 16 |
| `[Mine]`, `[CounterMeasure]` | `CCliProjArchetype` | section 16 (first three keys) |
| `[Simple]`, `[LootCrate]`, `[CargoPod]`, `[Commodity]`, `[Power]`, `[Scanner]`, `[RepairKit]`, `[ShieldBattery]`, `[CloakingDevice]`, `[Armor]` | `CCliObjArchetype` | none (generic keys only) |

## 1. `[LOD]` section

[ApplyLODSection, ArchLod.cpp:300](../../src/Freelancer/Client/Common/Graphics/ArchLod.cpp#L300). Each `[LOD]` block describes the LOD ranges of one sub-object of the model.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `obj` | str (whole value) | - | Starts a new LOD node for the sub-object with this name (its CRC-32 is stored). **Only the last `obj` of a block is kept**; earlier nodes of the same block are dropped. `LODranges` before the first `obj` apply to an anonymous node (CRC 0). | [L308](../../src/Freelancer/Client/Common/Graphics/ArchLod.cpp#L308) |
| `LODranges` | up to 8 floats | - | Camera distances at which each successive LOD level of the model is used; the list is closed with -1 internally. At the end of a `[LOD]` block a node whose first range is negative is discarded. Fewer than three values set `MinSpecLOD` to 0. | [L270](../../src/Freelancer/Client/Common/Graphics/ArchLod.cpp#L270) |
| `MinSpecLOD` | int | 1 | LOD level capped on minimum-spec machines; applies to the current node, so it must follow `obj`/`LODranges`. Ignored when there is no node yet. | [L288](../../src/Freelancer/Client/Common/Graphics/ArchLod.cpp#L288) |

`LODranges` and `MinSpecLOD` are also accepted directly inside a record (section 2) and then apply to the record's default node.

Example (synthetic):

```ini
[Ship]
nickname = demo_fighter
LODranges = 0, 40, 120, 400

[LOD]
obj = demo_turret
LODranges = 0, 60, 200
MinSpecLOD = 1
```

## 2. Keys accepted by every record (`CCliObjArchetype::Read`)

[CliArch.cpp:639](../../src/Freelancer/Client/Common/CliArch.cpp#L639).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `material_library` | str (whole value), optional int `[2]` | none | Adds a material library (path) to load for the model; repeatable. If a third parameter is present it is read as the library id (otherwise -1), but the **whole value text, commas included,** is still used as the path. | [L642](../../src/Freelancer/Client/Common/CliArch.cpp#L642) |
| `LODranges`, `MinSpecLOD` | see section 1 | - | Same as in a `[LOD]` block. | [L652](../../src/Freelancer/Client/Common/CliArch.cpp#L652) |
| `distance_render` | float | -1 | Stored (and copied by `inherit`), but no code in `src/` reads it back. Not validated. | [L655](../../src/Freelancer/Client/Common/CliArch.cpp#L655) |
| `envmap_material` | str (whole value) | empty | Name of the environment-map material; a non-empty value enables environment mapping for the model ([ObjectShip.cpp:361](../../src/Freelancer/Client/GameFlow/ObjectShip.cpp#L361)). | [L661](../../src/Freelancer/Client/Common/CliArch.cpp#L661) |
| `surface_hit_effects` | float, then ids (`str[1..]`) | - | `surface_hit_effects = <threshold>, <effect>, <effect>, ...`: one record per key (repeatable). The effects are `[Effect]` nicknames. The record is chosen by comparing a damage value (the damage of a collision, or the `hull_damage` of a munition that hits the object) with the thresholds: the records are scanned in file order and the last one whose threshold is not above the value is used, so list them in ascending order; a value below the first threshold plays nothing; one effect of the chosen record is picked at random ([CliArch.cpp:974](../../src/Freelancer/Client/Common/CliArch.cpp#L974), [GameObj.cpp:586](../../src/Freelancer/Client/Space/Objects/GameObj.cpp#L586)). | [L667](../../src/Freelancer/Client/Common/CliArch.cpp#L667) |

## 3. `[Ship]`

[CCliShipArchetype::Read, L1087](../../src/Freelancer/Client/Common/CliArch.cpp#L1087). The three turn angles are given in degrees, clamped to `0..90` and stored in radians ([CliArch.cpp:42](../../src/Freelancer/Client/Common/CliArch.cpp#L42)); a NaN is kept.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `bay_doors_open_snd` | id (`str`) | empty | Sound played when the bay doors open. | [L1092](../../src/Freelancer/Client/Common/CliArch.cpp#L1092) |
| `bay_doors_close_snd` | id (`str`) | empty | Sound when they close. | [L1098](../../src/Freelancer/Client/Common/CliArch.cpp#L1098) |
| `cockpit` | cstr (whole value) | empty | Cockpit INI used in first-person view (data-path relative, for example under `cockpits\<nation>\`); read by the camera loaders listed in [client-ui-config.md](client-ui-config.md). | [L1104](../../src/Freelancer/Client/Common/CliArch.cpp#L1104) |
| `pilot_mesh` | id (`str`) | empty | Mesh of the pilot model. | [L1110](../../src/Freelancer/Client/Common/CliArch.cpp#L1110) |
| `camera_offset` | float x2 | `0, 0` | Camera offset (two values). | [L1116](../../src/Freelancer/Client/Common/CliArch.cpp#L1116) |
| `camera_angular_slerp_multiplier` | float | 0.04 | Camera rotation smoothing. | [L1123](../../src/Freelancer/Client/Common/CliArch.cpp#L1123) |
| `camera_angular_acceleration` | float | 0.07 | Camera angular acceleration. | [L1129](../../src/Freelancer/Client/Common/CliArch.cpp#L1129) |
| `camera_horizontal_turn_angle` | float (degrees) | 0.2 rad | Horizontal look-ahead angle; clamped `0..90`, stored in radians. | [L1135](../../src/Freelancer/Client/Common/CliArch.cpp#L1135) |
| `camera_vertical_turn_up_angle` | float (degrees) | 0.2 rad | Upward angle; same treatment. | [L1141](../../src/Freelancer/Client/Common/CliArch.cpp#L1141) |
| `camera_vertical_turn_down_angle` | float (degrees) | 0.2 rad | Downward angle; same treatment. | [L1147](../../src/Freelancer/Client/Common/CliArch.cpp#L1147) |
| `camera_turn_look_ahead_slerp_amount` | float | 0.5 | Smoothing of the look-ahead; stored unchanged. | [L1153](../../src/Freelancer/Client/Common/CliArch.cpp#L1153) |

## 4. `[Solar]`

[CCliSolarArchetype::Read, L1240](../../src/Freelancer/Client/Common/CliArch.cpp#L1240).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `shape_name` | str (whole value), max 31 chars | `DEFAULT_TEXTURE` | Name of the nav-map shape used for this solar. | [L1245](../../src/Freelancer/Client/Common/CliArch.cpp#L1245) |
| `infocard_ids` | int | 0 | Infocard string id (the same field is also written by `ids_info`, but `ids_info` is consumed by Common first and does not reach this code). | [L1264](../../src/Freelancer/Client/Common/CliArch.cpp#L1264) |
| `open_sound` | id (`str`) | empty | Sound when the object (a door/gate) opens. | [L1270](../../src/Freelancer/Client/Common/CliArch.cpp#L1270) |
| `close_sound` | id (`str`) | empty | Sound when it closes. | [L1276](../../src/Freelancer/Client/Common/CliArch.cpp#L1276) |
| `animated_textures` | bool | false | The solar's material uses animated textures. | [L1282](../../src/Freelancer/Client/Common/CliArch.cpp#L1282) |

## 5. `[DynamicAsteroid]`

[CCliDynamicAsteroidArchetype::Read, L1499](../../src/Freelancer/Client/Common/CliArch.cpp#L1499).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `particle_effect` | id (`str`) | none | `[Effect]` nickname of the particle effect attached to the asteroid. Giving the key also sets the "has effect" flag. | [L1504](../../src/Freelancer/Client/Common/CliArch.cpp#L1504) |

## 6. `[Engine]`

[CCliEngineArchetype::Read, L2524](../../src/Freelancer/Client/Common/CliArch.cpp#L2524). All `*_sound` values are sound nicknames and all `*_effect` values are `[Effect]` nicknames. The three `*_range` keys take two integers `low, high`; if `low` is greater than `high` the reader logs "<key> out of order!" and sets `high` to `low`.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `flame_effect` | id (`str[0]`) | empty | Engine flame effect. | [L2529](../../src/Freelancer/Client/Common/CliArch.cpp#L2529) |
| `trail_effect` | id (`str[0]`) | empty | Engine trail for non-player ships. | [L2535](../../src/Freelancer/Client/Common/CliArch.cpp#L2535) |
| `trail_effect_player` | id (`str[0]`) | empty | Trail for the player's ship. | [L2541](../../src/Freelancer/Client/Common/CliArch.cpp#L2541) |
| `cruise_disrupt_effect` | id (`str[0]`) | empty | Effect when cruise is disrupted. | [L2547](../../src/Freelancer/Client/Common/CliArch.cpp#L2547) |
| `inside_sound_cone` | int | 0 | Inner cone angle of the engine sound (degrees). | [L2553](../../src/Freelancer/Client/Common/CliArch.cpp#L2553) |
| `outside_sound_cone` | int | 360 | Outer cone angle. | [L2559](../../src/Freelancer/Client/Common/CliArch.cpp#L2559) |
| `outside_cone_attenuation` | float | 0 | Attenuation outside the outer cone. | [L2565](../../src/Freelancer/Client/Common/CliArch.cpp#L2565) |
| `rumble_sound` | id (`str`) | empty | Rumble loop. | [L2571](../../src/Freelancer/Client/Common/CliArch.cpp#L2571) |
| `rumble_pitch_range` | int x2 | `0, 0` | Pitch range of the rumble. | [L2577](../../src/Freelancer/Client/Common/CliArch.cpp#L2577) |
| `rumble_atten_range` | int x2 | `0, 0` | Attenuation range of the rumble. | [L2583](../../src/Freelancer/Client/Common/CliArch.cpp#L2583) |
| `character_start_sound` | id (`str`) | empty | Engine start sound. | [L2589](../../src/Freelancer/Client/Common/CliArch.cpp#L2589) |
| `character_loop_sound` | id (`str`) | empty | Engine running loop. | [L2595](../../src/Freelancer/Client/Common/CliArch.cpp#L2595) |
| `character_pitch_range` | int x2 | `0, 0` | Pitch range of the loop. | [L2601](../../src/Freelancer/Client/Common/CliArch.cpp#L2601) |
| `cruise_start_sound` | id (`str`) | empty | Cruise engine start. | [L2608](../../src/Freelancer/Client/Common/CliArch.cpp#L2608) |
| `cruise_loop_sound` | id (`str`) | empty | Cruise loop. | [L2614](../../src/Freelancer/Client/Common/CliArch.cpp#L2614) |
| `cruise_stop_sound` | id (`str`) | empty | Cruise stop. | [L2620](../../src/Freelancer/Client/Common/CliArch.cpp#L2620) |
| `cruise_disrupt_sound` | id (`str`) | empty | Cruise disruption. | [L2626](../../src/Freelancer/Client/Common/CliArch.cpp#L2626) |
| `cruise_backfire_sound` | id (`str`) | empty | Engine backfire. | [L2632](../../src/Freelancer/Client/Common/CliArch.cpp#L2632) |
| `engine_kill_sound` | id (`str`) | empty | Engine shut-off. | [L2638](../../src/Freelancer/Client/Common/CliArch.cpp#L2638) |

## 7. `[ShieldGenerator]`

[CCliShieldGeneratorArchetype::Read, L2218](../../src/Freelancer/Client/Common/CliArch.cpp#L2218).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `shield_collapse_particle` | id (`str`) | empty | `[Effect]` nickname played when the shield collapses. | [L2223](../../src/Freelancer/Client/Common/CliArch.cpp#L2223) |
| `shield_collapse_sound` | id (`str`) | empty | Sound on collapse. | [L2229](../../src/Freelancer/Client/Common/CliArch.cpp#L2229) |
| `shield_rebuilt_sound` | id (`str`) | empty | Sound when the shield is rebuilt. | [L2235](../../src/Freelancer/Client/Common/CliArch.cpp#L2235) |
| `shield_hit_effects` | float, then ids (`str[1..]`) | - | Same shape and selection rule as `surface_hit_effects` (section 2): `<threshold>, <effect>, ...`, one record per key, repeatable; played when the shield is hit (the compared value is supplied by the shield-hit code). | [L2241](../../src/Freelancer/Client/Common/CliArch.cpp#L2241) |

## 8. `[Thruster]`

[CCliEQThrusterArchetype::Read, L1606](../../src/Freelancer/Client/Common/CliArch.cpp#L1606).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `particles` | id (`str`) | empty | `[Effect]` nickname of the thruster flame. | [L1611](../../src/Freelancer/Client/Common/CliArch.cpp#L1611) |
| `hp_particles` | cstr | empty | Hardpoint name on which the particles are placed. | [L1617](../../src/Freelancer/Client/Common/CliArch.cpp#L1617) |

## 9. `[Gun]`, `[MineDropper]`, `[CounterMeasureDropper]` (launchers)

[CCliLauncherArchetype::Read, L2341](../../src/Freelancer/Client/Common/CliArch.cpp#L2341); `[Gun]` adds `turret_sound` ([CCliGunArchetype::Read, L2437](../../src/Freelancer/Client/Common/CliArch.cpp#L2437)). Loading a launcher also loads the companion of the equipment named by its `projectile_archetype`.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `flash_radius` | float | 4.0 | Radius of the muzzle-flash light. | [L2346](../../src/Freelancer/Client/Common/CliArch.cpp#L2346) |
| `light_anim` | str (whole value), max 31 chars | empty | Name of a light animation from `fx\lightanim.ini` ([client-world-fx-effects.md](client-world-fx-effects.md#2-light-animations-fxlightanimini)). | [L2352](../../src/Freelancer/Client/Common/CliArch.cpp#L2352) |
| `flash_particle_name` | id (`str`) | empty | `[Effect]` nickname of the muzzle flash. | [L2358](../../src/Freelancer/Client/Common/CliArch.cpp#L2358) |
| `dry_fire_sound` | id (`str`) | empty | Sound when firing with no energy/ammunition. | [L2364](../../src/Freelancer/Client/Common/CliArch.cpp#L2364) |
| `turret_sound` (`[Gun]` only) | id (`str`) | empty | Turret rotation sound. | [L2442](../../src/Freelancer/Client/Common/CliArch.cpp#L2442) |

## 10. `[Light]`

[CCliEQLightArchetype::Read, L1692](../../src/Freelancer/Client/Common/CliArch.cpp#L1692). Colours are 0..255 floats divided by 255.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `color` | float x3 | `0, 0, 0` | Bulb colour. While `glow_color` is still all zero, `color` also sets it. | [L1699](../../src/Freelancer/Client/Common/CliArch.cpp#L1699) |
| `glow_color` | float x3 | `0, 0, 0` | Glow colour. | [L1718](../../src/Freelancer/Client/Common/CliArch.cpp#L1718) |
| `min_color` | float x3 | `0, 0, 0` | Colour at the dimmest point of a blink. | [L1729](../../src/Freelancer/Client/Common/CliArch.cpp#L1729) |
| `avg_delay` | float | 0 | Average delay between blinks. | [L1740](../../src/Freelancer/Client/Common/CliArch.cpp#L1740) |
| `intensity` | float | 0 | Light intensity. | [L1746](../../src/Freelancer/Client/Common/CliArch.cpp#L1746) |
| `bulb_size` | float | 1.0 | Size of the bulb sprite. | [L1752](../../src/Freelancer/Client/Common/CliArch.cpp#L1752) |
| `glow_size` | float | 1.0 | Size of the glow sprite. | [L1758](../../src/Freelancer/Client/Common/CliArch.cpp#L1758) |
| `blink_duration` | float | 0.3 | Duration of a blink. | [L1764](../../src/Freelancer/Client/Common/CliArch.cpp#L1764) |
| `flare_cone` | float x2 (degrees) | cosines `-1, -1` | Two cone angles; the cosine of value 1 and of value 0 are stored. | [L1770](../../src/Freelancer/Client/Common/CliArch.cpp#L1770) |
| `lightsource_cone` | float | 180 | Cone angle of the light source (degrees, stored unchanged). | [L1781](../../src/Freelancer/Client/Common/CliArch.cpp#L1781) |

## 11. `[Tractor]`

[CCliTractorArchetype::Read, L1538](../../src/Freelancer/Client/Common/CliArch.cpp#L1538).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `color` | byte x3 | `255, 255, 255` | Beam colour (low 8 bits of each truncated value). | [L1544](../../src/Freelancer/Client/Common/CliArch.cpp#L1544) |
| `operating_effect` | id (`str`) | empty | `[Effect]` nickname of the beam effect. | [L1552](../../src/Freelancer/Client/Common/CliArch.cpp#L1552) |
| `tractor_complete_snd` | id (`str`) | empty | Sound when a pull completes. | [L1558](../../src/Freelancer/Client/Common/CliArch.cpp#L1558) |

## 12. `[AttachedFX]`

[CCliEQAttachedFXArchetype::Read, L1433](../../src/Freelancer/Client/Common/CliArch.cpp#L1433).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `particles` | id (`str`) | empty | `[Effect]` nickname of the attached effect. | [L1438](../../src/Freelancer/Client/Common/CliArch.cpp#L1438) |
| `use_throttle` | bool | false | The effect follows the throttle. | [L1444](../../src/Freelancer/Client/Common/CliArch.cpp#L1444) |

## 13. `[InternalFX]`

[CCliInternalFXArchetype::Read, L1876](../../src/Freelancer/Client/Common/CliArch.cpp#L1876). Unlike `[Engine]`, the cone values are floats.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `use_sound` | id (`str`) | empty | Sound played when the equipment is used. | [L1881](../../src/Freelancer/Client/Common/CliArch.cpp#L1881) |
| `inside_sound_cone` | float | 360 | Inner cone angle. | [L1887](../../src/Freelancer/Client/Common/CliArch.cpp#L1887) |
| `outside_sound_cone` | float | 360 | Outer cone angle. | [L1893](../../src/Freelancer/Client/Common/CliArch.cpp#L1893) |
| `outside_cone_attenuation` | float | 0 | Attenuation outside the outer cone. | [L1899](../../src/Freelancer/Client/Common/CliArch.cpp#L1899) |

## 14. `[RepairDroid]`

[CCliRepairDroidArchetype::Read, L2154](../../src/Freelancer/Client/Common/CliArch.cpp#L2154).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `active_effect` | id (`str`) | empty | `[Effect]` nickname played while repairing. | [L2159](../../src/Freelancer/Client/Common/CliArch.cpp#L2159) |

## 15. `[TradeLane]`

[CCliTradeLaneArchetype::Read, L2745](../../src/Freelancer/Client/Common/CliArch.cpp#L2745): sixteen id keys (table at L3460) and seven float keys (table at L3494). All `tl_*` values are stored as hashed nicknames (effects or sounds) and looked up when a lane is used.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `tl_player_enter`, `tl_player_travel`, `tl_player_splash`, `tl_player_exit`, `tl_player_disrupt` | id (`str`) | empty | Effects (or sounds) for the player in a lane: enter, travel, splash, exit, disrupt. | [L2756](../../src/Freelancer/Client/Common/CliArch.cpp#L2756) |
| `tl_ship_enter`, `tl_ship_travel`, `tl_ship_splash`, `tl_ship_exit`, `tl_ship_disrupt` | id (`str`) | empty | The same for other ships. | [L2761](../../src/Freelancer/Client/Common/CliArch.cpp#L2761) |
| `tl_ring_active`, `tl_ring_shield`, `tl_ring_tube` | id (`str`) | empty | Effects of the lane ring (active, shield, tube). | [L2766](../../src/Freelancer/Client/Common/CliArch.cpp#L2766) |
| `tl_ring_active_start`, `tl_ring_active_loop`, `tl_ring_active_end` | id (`str`) | empty | Ring activation start, loop and end (effect or sound nicknames; the loader does not distinguish them). | [L2769](../../src/Freelancer/Client/Common/CliArch.cpp#L2769) |
| `secs_before_enter` | float | 1.0 | Delay before the enter effect. | [L2790](../../src/Freelancer/Client/Common/CliArch.cpp#L2790) |
| `secs_before_exit` | float | 1.0 | Delay before the exit effect. | [L2791](../../src/Freelancer/Client/Common/CliArch.cpp#L2791) |
| `secs_before_splash` | float | 1.0 | Delay before the splash effect. | [L2792](../../src/Freelancer/Client/Common/CliArch.cpp#L2792) |
| `activation_start` | float | 600 | Activation parameter (start). | [L2793](../../src/Freelancer/Client/Common/CliArch.cpp#L2793) |
| `activation_end` | float | 300 | Activation parameter (end). | [L2794](../../src/Freelancer/Client/Common/CliArch.cpp#L2794) |
| `spin_max` | float | 50 | Maximum spin of the ring. | [L2795](../../src/Freelancer/Client/Common/CliArch.cpp#L2795) |
| `spin_accel` | float | 25 | Spin acceleration of the ring. | [L2796](../../src/Freelancer/Client/Common/CliArch.cpp#L2796) |

## 16. `[Munition]`, `[Mine]`, `[CounterMeasure]`

`[Mine]` and `[CounterMeasure]` use `CCliProjArchetype` ([L1362](../../src/Freelancer/Client/Common/CliArch.cpp#L1362)) and accept the first three keys; `[Munition]` (`CCliMunitionArchetype`, [L1942](../../src/Freelancer/Client/Common/CliArch.cpp#L1942)) accepts all five.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `const_effect_delay` | float | 0 | Delay before the constant (trail) effect starts. | [L1375](../../src/Freelancer/Client/Common/CliArch.cpp#L1375) |
| `const_effect` | id (`str`) | empty | `[Effect]` nickname of the effect that accompanies the projectile. | [L1381](../../src/Freelancer/Client/Common/CliArch.cpp#L1381) |
| `one_shot_sound` | id (`str`) | empty | Sound played once when the projectile is launched. | [L1387](../../src/Freelancer/Client/Common/CliArch.cpp#L1387) |
| `munition_hit_effect` (munition only) | id (`str`) | - | `[Effect]` nickname played on impact; repeatable, all are kept and one is chosen at random. | [L1965](../../src/Freelancer/Client/Common/CliArch.cpp#L1965) |
| `HP_trail_parent` (munition only) | cstr | empty | Hardpoint of the launcher that the trail follows. | [L1971](../../src/Freelancer/Client/Common/CliArch.cpp#L1971) |

Example (synthetic):

```ini
[Gun]
nickname = demo_gun
flash_particle_name = demo_muzzle
light_anim = demo_flash_light
dry_fire_sound = demo_dryfire

[Munition]
nickname = demo_shot
const_effect = demo_shot_trail
munition_hit_effect = demo_hit_a
munition_hit_effect = demo_hit_b
```
