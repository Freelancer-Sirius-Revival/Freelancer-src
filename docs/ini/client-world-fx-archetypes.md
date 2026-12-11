# Client companion keys of archetype records (`ICliObj::Read`, `[LOD]`)

Archetype files (ships, solars, asteroids, equipment, explosions) are read by Common's archetype loader ([archetypes-and-equipment.md](archetypes-and-equipment.md)). In the client every record also carries a **companion** object (`Archetype::ICliObj`, created by the client's factory) that holds the data only the client needs: effect and sound references, cockpit and camera parameters, LOD ranges, light parameters. This page lists the keys the companions understand and the `[LOD]` section. The system-file readers are in [client-world-fx.md](client-world-fx.md), the effects these keys refer to are in [client-world-fx-effects.md](client-world-fx-effects.md).

**File location / how it is found.** The same files and `[Data]` keys as the archetype records (`equipment`, `solar`, `ships`, `asteroids`, `explosions`; see [freelancer-ini.md](freelancer-ini.md)), read through `INI_Reader` ([parsers.md](parsers.md)). Nothing is read by the client from a separate file. Notation (`str`, `id`, `float`, ...) is explained in [client-world-fx.md](client-world-fx.md#notation); `id` values here are nicknames of effects (`[Effect]`), sounds or meshes, hashed with `CreateID`, and **their existence is not checked when the key is read**.

## How the companion is reached

* While a record's section is being read, Common offers every key to the record class first (`CRootArchetype::Read` and the leaf classes, [Archetype.cpp:453](../../src/Game/Common/Archetypes/Archetype.cpp#L453)). Only a key that the record class does **not** consume falls through to `Companion->Read(reader)` ([Archetype.cpp:527](../../src/Game/Common/Archetypes/Archetype.cpp#L527)). A key that Common already handles (for example `ids_info`) therefore never reaches the companion even if the companion code also tests it.
* Each companion class first calls its base class, so the generic keys of section 2 are accepted by every record kind. A key nobody consumes is ignored without a message by the client (what the loader does with the `false` result is described in [archetypes-and-equipment.md](archetypes-and-equipment.md)).
* A `[LOD]` section is not read by Common: the loader hands it to the companion of the last record that was inserted successfully ([ArchetypeLoader.cpp:444](../../src/Game/Common/Archetypes/ArchetypeLoader.cpp#L444)), so it must follow the record it belongs to.
* Records marked "inherit" copy the donor's companion fields too, so a key given in the donor is inherited ([archetypes-and-equipment.md](archetypes-and-equipment.md)).

The companion class is chosen by the section kind ([CCliObjFactoryArchetype::Create, CliArch.cpp:2963](../../src/Freelancer/Client/Common/CliArch.cpp#L2963)):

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

[CliArch.cpp:640](../../src/Freelancer/Client/Common/CliArch.cpp#L640).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `material_library` | str (whole value), optional int `[2]` | none | Adds a material library (path) to load for the model; repeatable. If a third parameter is present it is read as the library id (otherwise -1), but the **whole value text, commas included,** is still used as the path. | [L643](../../src/Freelancer/Client/Common/CliArch.cpp#L643) |
| `LODranges`, `MinSpecLOD` | see section 1 | - | Same as in a `[LOD]` block. | [L653](../../src/Freelancer/Client/Common/CliArch.cpp#L653) |
| `distance_render` | float | -1 | Stored (and copied by `inherit`), but no code in `src/` reads it back. Not validated. | [L656](../../src/Freelancer/Client/Common/CliArch.cpp#L656) |
| `envmap_material` | str (whole value) | empty | Name of the environment-map material; a non-empty value enables environment mapping for the model ([ObjectShip.cpp:370](../../src/Freelancer/Client/GameFlow/ObjectShip.cpp#L370)). | [L662](../../src/Freelancer/Client/Common/CliArch.cpp#L662) |
| `surface_hit_effects` | float, then ids (`str[1..]`) | - | `surface_hit_effects = <threshold>, <effect>, <effect>, ...`: one record per key (repeatable). The effects are `[Effect]` nicknames. The record is chosen by comparing a damage value (the damage of a collision, or the `hull_damage` of a munition that hits the object) with the thresholds: the records are scanned in file order and the last one whose threshold is not above the value is used, so list them in ascending order; a value below the first threshold plays nothing; one effect of the chosen record is picked at random ([CliArch.cpp:975](../../src/Freelancer/Client/Common/CliArch.cpp#L975), [GameObj.cpp:586](../../src/Freelancer/Client/Space/Objects/GameObj.cpp#L586)). | [L668](../../src/Freelancer/Client/Common/CliArch.cpp#L668) |

## 3. `[Ship]`

[CCliShipArchetype::Read, L1088](../../src/Freelancer/Client/Common/CliArch.cpp#L1088). The three turn angles are given in degrees, clamped to `0..90` and stored in radians ([CliArch.cpp:43](../../src/Freelancer/Client/Common/CliArch.cpp#L43)); a NaN is kept.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `bay_doors_open_snd` | id (`str`) | empty | Sound played when the bay doors open. | [L1093](../../src/Freelancer/Client/Common/CliArch.cpp#L1093) |
| `bay_doors_close_snd` | id (`str`) | empty | Sound when they close. | [L1099](../../src/Freelancer/Client/Common/CliArch.cpp#L1099) |
| `cockpit` | cstr (whole value) | empty | Cockpit INI used in first-person view (data-path relative, for example under `cockpits\<nation>\`); read by the camera loaders listed in [client-ui-config.md](client-ui-config.md). | [L1105](../../src/Freelancer/Client/Common/CliArch.cpp#L1105) |
| `pilot_mesh` | id (`str`) | empty | Mesh of the pilot model. | [L1111](../../src/Freelancer/Client/Common/CliArch.cpp#L1111) |
| `camera_offset` | float x2 | `0, 0` | Camera offset (two values). | [L1117](../../src/Freelancer/Client/Common/CliArch.cpp#L1117) |
| `camera_angular_slerp_multiplier` | float | 0.04 | Camera rotation smoothing. | [L1124](../../src/Freelancer/Client/Common/CliArch.cpp#L1124) |
| `camera_angular_acceleration` | float | 0.07 | Camera angular acceleration. | [L1130](../../src/Freelancer/Client/Common/CliArch.cpp#L1130) |
| `camera_horizontal_turn_angle` | float (degrees) | 0.2 rad | Horizontal look-ahead angle; clamped `0..90`, stored in radians. | [L1136](../../src/Freelancer/Client/Common/CliArch.cpp#L1136) |
| `camera_vertical_turn_up_angle` | float (degrees) | 0.2 rad | Upward angle; same treatment. | [L1142](../../src/Freelancer/Client/Common/CliArch.cpp#L1142) |
| `camera_vertical_turn_down_angle` | float (degrees) | 0.2 rad | Downward angle; same treatment. | [L1148](../../src/Freelancer/Client/Common/CliArch.cpp#L1148) |
| `camera_turn_look_ahead_slerp_amount` | float | 0.5 | Smoothing of the look-ahead; stored unchanged. | [L1154](../../src/Freelancer/Client/Common/CliArch.cpp#L1154) |

## 4. `[Solar]`

[CCliSolarArchetype::Read, L1241](../../src/Freelancer/Client/Common/CliArch.cpp#L1241).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `shape_name` | str (whole value), max 31 chars | `DEFAULT_TEXTURE` | Name of the nav-map shape used for this solar. | [L1246](../../src/Freelancer/Client/Common/CliArch.cpp#L1246) |
| `infocard_ids` | int | 0 | Infocard string id (the same field is also written by `ids_info`, but `ids_info` is consumed by Common first and does not reach this code). | [L1265](../../src/Freelancer/Client/Common/CliArch.cpp#L1265) |
| `open_sound` | id (`str`) | empty | Sound when the object (a door/gate) opens. | [L1271](../../src/Freelancer/Client/Common/CliArch.cpp#L1271) |
| `close_sound` | id (`str`) | empty | Sound when it closes. | [L1277](../../src/Freelancer/Client/Common/CliArch.cpp#L1277) |
| `animated_textures` | bool | false | The solar's material uses animated textures. | [L1283](../../src/Freelancer/Client/Common/CliArch.cpp#L1283) |

## 5. `[DynamicAsteroid]`

[CCliDynamicAsteroidArchetype::Read, L1500](../../src/Freelancer/Client/Common/CliArch.cpp#L1500).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `particle_effect` | id (`str`) | none | `[Effect]` nickname of the particle effect attached to the asteroid. Giving the key also sets the "has effect" flag. | [L1505](../../src/Freelancer/Client/Common/CliArch.cpp#L1505) |

## 6. `[Engine]`

[CCliEngineArchetype::Read, L2528](../../src/Freelancer/Client/Common/CliArch.cpp#L2528). All `*_sound` values are sound nicknames and all `*_effect` values are `[Effect]` nicknames. The three `*_range` keys take two integers `low, high`; if `low` is greater than `high` the reader logs "<key> out of order!" and sets `high` to `low`.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `flame_effect` | id (`str[0]`) | empty | Engine flame effect. | [L2533](../../src/Freelancer/Client/Common/CliArch.cpp#L2533) |
| `trail_effect` | id (`str[0]`) | empty | Engine trail for non-player ships. | [L2539](../../src/Freelancer/Client/Common/CliArch.cpp#L2539) |
| `trail_effect_player` | id (`str[0]`) | empty | Trail for the player's ship. | [L2545](../../src/Freelancer/Client/Common/CliArch.cpp#L2545) |
| `cruise_disrupt_effect` | id (`str[0]`) | empty | Effect when cruise is disrupted. | [L2551](../../src/Freelancer/Client/Common/CliArch.cpp#L2551) |
| `inside_sound_cone` | int | 0 | Inner cone angle of the engine sound (degrees). | [L2557](../../src/Freelancer/Client/Common/CliArch.cpp#L2557) |
| `outside_sound_cone` | int | 360 | Outer cone angle. | [L2563](../../src/Freelancer/Client/Common/CliArch.cpp#L2563) |
| `outside_cone_attenuation` | float | 0 | Attenuation outside the outer cone. | [L2569](../../src/Freelancer/Client/Common/CliArch.cpp#L2569) |
| `rumble_sound` | id (`str`) | empty | Rumble loop. | [L2575](../../src/Freelancer/Client/Common/CliArch.cpp#L2575) |
| `rumble_pitch_range` | int x2 | `0, 0` | Pitch range of the rumble. | [L2581](../../src/Freelancer/Client/Common/CliArch.cpp#L2581) |
| `rumble_atten_range` | int x2 | `0, 0` | Attenuation range of the rumble. | [L2587](../../src/Freelancer/Client/Common/CliArch.cpp#L2587) |
| `character_start_sound` | id (`str`) | empty | Engine start sound. | [L2593](../../src/Freelancer/Client/Common/CliArch.cpp#L2593) |
| `character_loop_sound` | id (`str`) | empty | Engine running loop. | [L2599](../../src/Freelancer/Client/Common/CliArch.cpp#L2599) |
| `character_pitch_range` | int x2 | `0, 0` | Pitch range of the loop. | [L2605](../../src/Freelancer/Client/Common/CliArch.cpp#L2605) |
| `cruise_start_sound` | id (`str`) | empty | Cruise engine start. | [L2612](../../src/Freelancer/Client/Common/CliArch.cpp#L2612) |
| `cruise_loop_sound` | id (`str`) | empty | Cruise loop. | [L2618](../../src/Freelancer/Client/Common/CliArch.cpp#L2618) |
| `cruise_stop_sound` | id (`str`) | empty | Cruise stop. | [L2624](../../src/Freelancer/Client/Common/CliArch.cpp#L2624) |
| `cruise_disrupt_sound` | id (`str`) | empty | Cruise disruption. | [L2630](../../src/Freelancer/Client/Common/CliArch.cpp#L2630) |
| `cruise_backfire_sound` | id (`str`) | empty | Engine backfire. | [L2636](../../src/Freelancer/Client/Common/CliArch.cpp#L2636) |
| `engine_kill_sound` | id (`str`) | empty | Engine shut-off. | [L2642](../../src/Freelancer/Client/Common/CliArch.cpp#L2642) |

## 7. `[ShieldGenerator]`

[CCliShieldGeneratorArchetype::Read, L2222](../../src/Freelancer/Client/Common/CliArch.cpp#L2222).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `shield_collapse_particle` | id (`str`) | empty | `[Effect]` nickname played when the shield collapses. | [L2227](../../src/Freelancer/Client/Common/CliArch.cpp#L2227) |
| `shield_collapse_sound` | id (`str`) | empty | Sound on collapse. | [L2233](../../src/Freelancer/Client/Common/CliArch.cpp#L2233) |
| `shield_rebuilt_sound` | id (`str`) | empty | Sound when the shield is rebuilt. | [L2239](../../src/Freelancer/Client/Common/CliArch.cpp#L2239) |
| `shield_hit_effects` | float, then ids (`str[1..]`) | - | Same shape and selection rule as `surface_hit_effects` (section 2): `<threshold>, <effect>, ...`, one record per key, repeatable; played when the shield is hit (the compared value is supplied by the shield-hit code). | [L2245](../../src/Freelancer/Client/Common/CliArch.cpp#L2245) |

## 8. `[Thruster]`

[CCliEQThrusterArchetype::Read, L1607](../../src/Freelancer/Client/Common/CliArch.cpp#L1607).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `particles` | id (`str`) | empty | `[Effect]` nickname of the thruster flame. | [L1612](../../src/Freelancer/Client/Common/CliArch.cpp#L1612) |
| `hp_particles` | cstr | empty | Hardpoint name on which the particles are placed. | [L1618](../../src/Freelancer/Client/Common/CliArch.cpp#L1618) |

## 9. `[Gun]`, `[MineDropper]`, `[CounterMeasureDropper]` (launchers)

[CCliLauncherArchetype::Read, L2345](../../src/Freelancer/Client/Common/CliArch.cpp#L2345); `[Gun]` adds `turret_sound` ([CCliGunArchetype::Read, L2441](../../src/Freelancer/Client/Common/CliArch.cpp#L2441)). Loading a launcher also loads the companion of the equipment named by its `projectile_archetype`.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `flash_radius` | float | 4.0 | Radius of the muzzle-flash light. | [L2350](../../src/Freelancer/Client/Common/CliArch.cpp#L2350) |
| `light_anim` | str (whole value), max 31 chars | empty | Name of a light animation from `fx\lightanim.ini` ([client-world-fx-effects.md](client-world-fx-effects.md#2-light-animations-fxlightanimini)). | [L2356](../../src/Freelancer/Client/Common/CliArch.cpp#L2356) |
| `flash_particle_name` | id (`str`) | empty | `[Effect]` nickname of the muzzle flash. | [L2362](../../src/Freelancer/Client/Common/CliArch.cpp#L2362) |
| `dry_fire_sound` | id (`str`) | empty | Sound when firing with no energy/ammunition. | [L2368](../../src/Freelancer/Client/Common/CliArch.cpp#L2368) |
| `turret_sound` (`[Gun]` only) | id (`str`) | empty | Turret rotation sound. | [L2446](../../src/Freelancer/Client/Common/CliArch.cpp#L2446) |

## 10. `[Light]`

[CCliEQLightArchetype::Read, L1693](../../src/Freelancer/Client/Common/CliArch.cpp#L1693). Colours are 0..255 floats divided by 255.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `color` | float x3 | `0, 0, 0` | Bulb colour. While `glow_color` is still all zero, `color` also sets it. | [L1701](../../src/Freelancer/Client/Common/CliArch.cpp#L1701) |
| `glow_color` | float x3 | `0, 0, 0` | Glow colour. | [L1720](../../src/Freelancer/Client/Common/CliArch.cpp#L1720) |
| `min_color` | float x3 | `0, 0, 0` | Colour at the dimmest point of a blink. | [L1731](../../src/Freelancer/Client/Common/CliArch.cpp#L1731) |
| `avg_delay` | float | 0 | Average delay between blinks. | [L1742](../../src/Freelancer/Client/Common/CliArch.cpp#L1742) |
| `intensity` | float | 0 | Light intensity. | [L1748](../../src/Freelancer/Client/Common/CliArch.cpp#L1748) |
| `bulb_size` | float | 1.0 | Size of the bulb sprite. | [L1754](../../src/Freelancer/Client/Common/CliArch.cpp#L1754) |
| `glow_size` | float | 1.0 | Size of the glow sprite. | [L1760](../../src/Freelancer/Client/Common/CliArch.cpp#L1760) |
| `blink_duration` | float | 0.3 | Duration of a blink. | [L1766](../../src/Freelancer/Client/Common/CliArch.cpp#L1766) |
| `flare_cone` | float x2 (degrees) | cosines `-1, -1` | Two cone angles; the cosine of value 1 and of value 0 are stored. | [L1772](../../src/Freelancer/Client/Common/CliArch.cpp#L1772) |
| `lightsource_cone` | float | 180 | Cone angle of the light source (degrees, stored unchanged). | [L1785](../../src/Freelancer/Client/Common/CliArch.cpp#L1785) |

## 11. `[Tractor]`

[CCliTractorArchetype::Read, L1539](../../src/Freelancer/Client/Common/CliArch.cpp#L1539).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `color` | byte x3 | `255, 255, 255` | Beam colour (low 8 bits of each truncated value). | [L1545](../../src/Freelancer/Client/Common/CliArch.cpp#L1545) |
| `operating_effect` | id (`str`) | empty | `[Effect]` nickname of the beam effect. | [L1553](../../src/Freelancer/Client/Common/CliArch.cpp#L1553) |
| `tractor_complete_snd` | id (`str`) | empty | Sound when a pull completes. | [L1559](../../src/Freelancer/Client/Common/CliArch.cpp#L1559) |

## 12. `[AttachedFX]`

[CCliEQAttachedFXArchetype::Read, L1434](../../src/Freelancer/Client/Common/CliArch.cpp#L1434).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `particles` | id (`str`) | empty | `[Effect]` nickname of the attached effect. | [L1439](../../src/Freelancer/Client/Common/CliArch.cpp#L1439) |
| `use_throttle` | bool | false | The effect follows the throttle. | [L1445](../../src/Freelancer/Client/Common/CliArch.cpp#L1445) |

## 13. `[InternalFX]`

[CCliInternalFXArchetype::Read, L1880](../../src/Freelancer/Client/Common/CliArch.cpp#L1880). Unlike `[Engine]`, the cone values are floats.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `use_sound` | id (`str`) | empty | Sound played when the equipment is used. | [L1885](../../src/Freelancer/Client/Common/CliArch.cpp#L1885) |
| `inside_sound_cone` | float | 360 | Inner cone angle. | [L1891](../../src/Freelancer/Client/Common/CliArch.cpp#L1891) |
| `outside_sound_cone` | float | 360 | Outer cone angle. | [L1897](../../src/Freelancer/Client/Common/CliArch.cpp#L1897) |
| `outside_cone_attenuation` | float | 0 | Attenuation outside the outer cone. | [L1903](../../src/Freelancer/Client/Common/CliArch.cpp#L1903) |

## 14. `[RepairDroid]`

[CCliRepairDroidArchetype::Read, L2158](../../src/Freelancer/Client/Common/CliArch.cpp#L2158).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `active_effect` | id (`str`) | empty | `[Effect]` nickname played while repairing. | [L2163](../../src/Freelancer/Client/Common/CliArch.cpp#L2163) |

## 15. `[TradeLane]`

[CCliTradeLaneArchetype::Read, L2749](../../src/Freelancer/Client/Common/CliArch.cpp#L2749): sixteen id keys (table at L3460) and seven float keys (table at L3494). All `tl_*` values are stored as hashed nicknames (effects or sounds) and looked up when a lane is used.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `tl_player_enter`, `tl_player_travel`, `tl_player_splash`, `tl_player_exit`, `tl_player_disrupt` | id (`str`) | empty | Effects (or sounds) for the player in a lane: enter, travel, splash, exit, disrupt. | [L2760](../../src/Freelancer/Client/Common/CliArch.cpp#L2760) |
| `tl_ship_enter`, `tl_ship_travel`, `tl_ship_splash`, `tl_ship_exit`, `tl_ship_disrupt` | id (`str`) | empty | The same for other ships. | [L2765](../../src/Freelancer/Client/Common/CliArch.cpp#L2765) |
| `tl_ring_active`, `tl_ring_shield`, `tl_ring_tube` | id (`str`) | empty | Effects of the lane ring (active, shield, tube). | [L2770](../../src/Freelancer/Client/Common/CliArch.cpp#L2770) |
| `tl_ring_active_start`, `tl_ring_active_loop`, `tl_ring_active_end` | id (`str`) | empty | Ring activation start, loop and end (effect or sound nicknames; the loader does not distinguish them). | [L2773](../../src/Freelancer/Client/Common/CliArch.cpp#L2773) |
| `secs_before_enter` | float | 1.0 | Delay before the enter effect. | [L2794](../../src/Freelancer/Client/Common/CliArch.cpp#L2794) |
| `secs_before_exit` | float | 1.0 | Delay before the exit effect. | [L2795](../../src/Freelancer/Client/Common/CliArch.cpp#L2795) |
| `secs_before_splash` | float | 1.0 | Delay before the splash effect. | [L2796](../../src/Freelancer/Client/Common/CliArch.cpp#L2796) |
| `activation_start` | float | 600 | Activation parameter (start). | [L2797](../../src/Freelancer/Client/Common/CliArch.cpp#L2797) |
| `activation_end` | float | 300 | Activation parameter (end). | [L2798](../../src/Freelancer/Client/Common/CliArch.cpp#L2798) |
| `spin_max` | float | 50 | Maximum spin of the ring. | [L2799](../../src/Freelancer/Client/Common/CliArch.cpp#L2799) |
| `spin_accel` | float | 25 | Spin acceleration of the ring. | [L2800](../../src/Freelancer/Client/Common/CliArch.cpp#L2800) |

## 16. `[Munition]`, `[Mine]`, `[CounterMeasure]`

`[Mine]` and `[CounterMeasure]` use `CCliProjArchetype` ([L1363](../../src/Freelancer/Client/Common/CliArch.cpp#L1363)) and accept the first three keys; `[Munition]` (`CCliMunitionArchetype`, [L1946](../../src/Freelancer/Client/Common/CliArch.cpp#L1946)) accepts all five.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `const_effect_delay` | float | 0 | Delay before the constant (trail) effect starts. | [L1376](../../src/Freelancer/Client/Common/CliArch.cpp#L1376) |
| `const_effect` | id (`str`) | empty | `[Effect]` nickname of the effect that accompanies the projectile. | [L1382](../../src/Freelancer/Client/Common/CliArch.cpp#L1382) |
| `one_shot_sound` | id (`str`) | empty | Sound played once when the projectile is launched. | [L1388](../../src/Freelancer/Client/Common/CliArch.cpp#L1388) |
| `munition_hit_effect` (munition only) | id (`str`) | - | `[Effect]` nickname played on impact; repeatable, all are kept and one is chosen at random. | [L1969](../../src/Freelancer/Client/Common/CliArch.cpp#L1969) |
| `HP_trail_parent` (munition only) | cstr | empty | Hardpoint of the launcher that the trail follows. | [L1975](../../src/Freelancer/Client/Common/CliArch.cpp#L1975) |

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
