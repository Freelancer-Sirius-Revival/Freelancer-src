# Client companion keys of archetype records (`ICliObj::Read`, `[LOD]`)

This page documents the archetype keys that only the client reads. For each record that the [Common.dll archetype loader](archetypes-and-equipment.md) reads, the client factory creates a **companion** object (`Archetype::ICliObj`) that stores effects, sounds, camera and cockpit settings, light parameters and level-of-detail (LOD) ranges.

**File locations.** The client reads these settings from the same archetype files through [`INIReader`](parsers.md). See the `[Data]` keys `equipment`, `solar`, `ships`, `asteroids` and `explosions` in [freelancer.ini](freelancer-ini.md).

In the [value notation](client-world-fx.md#notation) below, `id` means an [effect](client-world-fx-effects.md), sound or mesh nickname hashed with `CreateID`. The loader accepts the nickname without checking that the target exists. See [system files](client-world-fx.md) for settings on individual objects.

## Client companion lookup

* [Common.dll](../../src/Game/Common/Archetypes/Archetype.cpp#L455) reads each key first and passes only the keys it does not handle to [`Companion->Read(reader)`](../../src/Game/Common/Archetypes/Archetype.cpp#L529). For example, Common handles `ids_info`, so the client companion never sees it.
* Every companion accepts the generic keys in section 2. See [archetype loading](archetypes-and-equipment.md) for unknown keys.
* Place `[LOD]` immediately after its record. The [loader](../../src/Game/Common/Archetypes/ArchetypeLoader.cpp#L444) attaches it to the last record it successfully inserted.
* `inherit` also copies the parent record's companion fields ([archetypes-and-equipment.md](archetypes-and-equipment.md)).

The companion class is chosen by the section kind ([CCliObjFactoryArchetype::Create, CliArch.cpp:2966](../../src/Freelancer/Client/Common/CliArch.cpp#L2966)):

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

The decomp [multiplies each `LODranges` value](../../src/Freelancer/Client/Common/Graphics/ArchLod.cpp#L279) by [`[Graphics] lod_range_scale`](decomp_extended.md#graphics) before applying the detail slider. With the default factor of `15`, the ship below starts with distances of `0, 600, 1800, 6000` metres. Its turret uses `0, 900, 3000` metres.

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

[CliArch.cpp:638](../../src/Freelancer/Client/Common/CliArch.cpp#L638).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `material_library` | str (whole value), optional int `[2]` | none | Adds a material library (path) to load for the model; repeatable. If a third parameter is present it is read as the library id (otherwise -1), but the **whole value text, commas included,** is still used as the path. | [L641](../../src/Freelancer/Client/Common/CliArch.cpp#L641) |
| `LODranges`, `MinSpecLOD` | see section 1 | - | Same as in a `[LOD]` block. | [L651](../../src/Freelancer/Client/Common/CliArch.cpp#L651) |
| `distance_render` | float | -1 | Stored (and copied by `inherit`), but no code in `src/` reads it back. Not validated. | [L654](../../src/Freelancer/Client/Common/CliArch.cpp#L654) |
| `envmap_material` | str (whole value) | empty | Name of the environment-map material; a non-empty value enables environment mapping for the model ([ObjectShip.cpp:362](../../src/Freelancer/Client/GameFlow/ObjectShip.cpp#L362)). | [L660](../../src/Freelancer/Client/Common/CliArch.cpp#L660) |
| `surface_hit_effects` | float, then ids (`str[1..]`) | - | `surface_hit_effects = <threshold>, <effect>, <effect>, ...`: one record per key (repeatable). The effects are `[Effect]` nicknames. List thresholds in ascending order. The client uses collision damage or the incoming munition's `hull_damage` to find the last threshold at or below that damage. It plays one random effect from that record, or none if the damage falls below the first threshold ([CliArch.cpp:975](../../src/Freelancer/Client/Common/CliArch.cpp#L975), [GameObj.cpp:595](../../src/Freelancer/Client/Space/Objects/GameObj.cpp#L595)). | [L666](../../src/Freelancer/Client/Common/CliArch.cpp#L666) |

## 3. `[Ship]`

[CCliShipArchetype::Read, L1089](../../src/Freelancer/Client/Common/CliArch.cpp#L1089). The three turn angles are given in degrees, clamped to `0..90` and stored in radians ([CliArch.cpp:42](../../src/Freelancer/Client/Common/CliArch.cpp#L42)); a NaN is kept.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `bay_doors_open_snd` | id (`str`) | empty | Sound played when the bay doors open. | [L1094](../../src/Freelancer/Client/Common/CliArch.cpp#L1094) |
| `bay_doors_close_snd` | id (`str`) | empty | Sound when they close. | [L1100](../../src/Freelancer/Client/Common/CliArch.cpp#L1100) |
| `cockpit` | cstr (whole value) | empty | Cockpit INI used in first-person view (data-path relative, for example under `cockpits\<nation>\`); read by the camera loaders listed in [client-ui-config.md](client-ui-config.md). | [L1106](../../src/Freelancer/Client/Common/CliArch.cpp#L1106) |
| `pilot_mesh` | id (`str`) | empty | Nickname of a `[Simple]` archetype drawn at the ship's `HpPilot` hardpoint, with its own `HpConnect` placed on it. The client draws it only at the ship's first LOD level and skips it when the ship has no `HpPilot` ([ClientShipGameobj.cpp:492](../../src/Freelancer/Client/Space/Objects/ClientShipGameobj.cpp#L492)). | [L1112](../../src/Freelancer/Client/Common/CliArch.cpp#L1112) |
| `camera_offset` | float x2 | `0, 0` | `<up>, <back>`: position of the third-person camera in metres above and behind the ship's `HpCockpit` hardpoint, before the speed look-ahead is added ([ThirdPersonCamera.cpp:336](../../src/Freelancer/Client/Space/Cameras/ThirdPersonCamera.cpp#L336), [L498](../../src/Freelancer/Client/Space/Cameras/ThirdPersonCamera.cpp#L498)). | [L1118](../../src/Freelancer/Client/Common/CliArch.cpp#L1118) |
| `camera_angular_slerp_multiplier` | float | 0.04 | Upper limit, per frame at 60 frames per second, of the blend weight with which `CThirdPersonCamera::TurnAndPlace` turns the third-person camera each frame ([ThirdPersonCamera.cpp:850](../../src/Freelancer/Client/Space/Cameras/ThirdPersonCamera.cpp#L850)). | [L1125](../../src/Freelancer/Client/Common/CliArch.cpp#L1125) |
| `camera_angular_acceleration` | float | 0.07 | Upper limit, per frame at 60 frames per second, on the increase of the third-person camera's turn rate in radians per second ([ThirdPersonCamera.cpp:849](../../src/Freelancer/Client/Space/Cameras/ThirdPersonCamera.cpp#L849)). | [L1131](../../src/Freelancer/Client/Common/CliArch.cpp#L1131) |
| `camera_horizontal_turn_angle` | float (degrees) | 0.2 rad | Yaw of the third-person camera at full horizontal steering input. `TurnAndPlace` multiplies it by the ship's axis throttle ([ThirdPersonCamera.cpp:775](../../src/Freelancer/Client/Space/Cameras/ThirdPersonCamera.cpp#L775)). Clamped `0..90`, stored in radians. | [L1137](../../src/Freelancer/Client/Common/CliArch.cpp#L1137) |
| `camera_vertical_turn_up_angle` | float (degrees) | 0.2 rad | Pitch of the third-person camera at full steering input with a positive pitch axis. Same treatment. | [L1143](../../src/Freelancer/Client/Common/CliArch.cpp#L1143) |
| `camera_vertical_turn_down_angle` | float (degrees) | 0.2 rad | Pitch of the third-person camera at full steering input with a zero or negative pitch axis. In that case the yaw is also scaled by `1 + 0.8 * abs(pitch input)`. Same treatment. | [L1149](../../src/Freelancer/Client/Common/CliArch.cpp#L1149) |
| `camera_turn_look_ahead_slerp_amount` | float | 0.5 | Blend weight 0..1 of the last step in `TurnAndPlace`: 0 keeps the camera orientation after this frame's turn, 1 restores the orientation from before the turn ([ThirdPersonCamera.cpp:893](../../src/Freelancer/Client/Space/Cameras/ThirdPersonCamera.cpp#L893)). Stored unchanged. | [L1155](../../src/Freelancer/Client/Common/CliArch.cpp#L1155) |

## 4. `[Solar]`

[CCliSolarArchetype::Read, L1243](../../src/Freelancer/Client/Common/CliArch.cpp#L1243).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `shape_name` | str (whole value), max 31 chars | `DEFAULT_TEXTURE` | Name of the nav-map shape used for this solar. | [L1248](../../src/Freelancer/Client/Common/CliArch.cpp#L1248) |
| `infocard_ids` | int | 0 | Read and stored; no code uses it. The reader also accepts `ids_info` for the same field, but Common consumes `ids_info` first, so it does not reach this code. | [L1267](../../src/Freelancer/Client/Common/CliArch.cpp#L1267) |
| `open_sound` | id (`str`) | empty | Sound when the object (a door/gate) opens. | [L1273](../../src/Freelancer/Client/Common/CliArch.cpp#L1273) |
| `close_sound` | id (`str`) | empty | Sound when it closes. | [L1279](../../src/Freelancer/Client/Common/CliArch.cpp#L1279) |
| `animated_textures` | bool | false | Read and stored; no code uses it. | [L1285](../../src/Freelancer/Client/Common/CliArch.cpp#L1285) |

## 5. `[DynamicAsteroid]`

[CCliDynamicAsteroidArchetype::Read, L1502](../../src/Freelancer/Client/Common/CliArch.cpp#L1502).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `particle_effect` | id (`str`) | none | `[Effect]` nickname of the particle effect attached to the asteroid. Giving the key also sets the "has effect" flag. | [L1507](../../src/Freelancer/Client/Common/CliArch.cpp#L1507) |

## 6. `[Engine]`

[CCliEngineArchetype::Read, L2530](../../src/Freelancer/Client/Common/CliArch.cpp#L2530). All `*_sound` values are sound nicknames and all `*_effect` values are `[Effect]` nicknames. The three `*_range` keys take two integers `low, high`; if `low` is greater than `high` the reader logs "<key> out of order!" and sets `high` to `low`.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `flame_effect` | id (`str[0]`) | empty | Effect started at each exhaust nozzle hardpoint of the engine. `CCliEngineEquipFX` sets its intensity from the throttle and the cruise charge ([ClientEquipFX.cpp:2748](../../src/Freelancer/Client/Space/Effects/ClientEquipFX.cpp#L2748)). | [L2535](../../src/Freelancer/Client/Common/CliArch.cpp#L2535) |
| `trail_effect` | id (`str[0]`) | empty | Engine trail for non-player ships. | [L2541](../../src/Freelancer/Client/Common/CliArch.cpp#L2541) |
| `trail_effect_player` | id (`str[0]`) | empty | Trail for the player's ship. | [L2547](../../src/Freelancer/Client/Common/CliArch.cpp#L2547) |
| `cruise_disrupt_effect` | id (`str[0]`) | empty | Effect when cruise is disrupted. | [L2553](../../src/Freelancer/Client/Common/CliArch.cpp#L2553) |
| `inside_sound_cone` | int | 0 | Inner DirectSound cone angle in degrees, at most 360, of the rumble, character and cruise start/loop/stop sounds. Inside it they play at full volume ([ClientEquipFX.cpp:1408](../../src/Freelancer/Client/Space/Effects/ClientEquipFX.cpp#L1408), [SoundManager.cpp:1991](../../src/Engine/SoundManager/SoundManager.cpp#L1991)). | [L2559](../../src/Freelancer/Client/Common/CliArch.cpp#L2559) |
| `outside_sound_cone` | int | 360 | Outer cone angle in degrees, at most 360. Between the inner and outer angle the volume falls to `outside_cone_attenuation`. | [L2565](../../src/Freelancer/Client/Common/CliArch.cpp#L2565) |
| `outside_cone_attenuation` | float | 0 | Volume in dB outside the outer cone, clamped to `-100..0` ([SoundManager.cpp:2007](../../src/Engine/SoundManager/SoundManager.cpp#L2007)). | [L2571](../../src/Freelancer/Client/Common/CliArch.cpp#L2571) |
| `rumble_sound` | id (`str`) | empty | Looping sound that plays while the ship moves faster than 0.001 m/s outside cruise and trade lanes (`CCliEngineEquipFX::UpdateSound`, [ClientEquipFX.cpp:2827](../../src/Freelancer/Client/Space/Effects/ClientEquipFX.cpp#L2827)). | [L2577](../../src/Freelancer/Client/Common/CliArch.cpp#L2577) |
| `rumble_pitch_range` | int x2 | `0, 0` | Pitch of `rumble_sound`, interpolated from `low` at standstill to `high` at the ship's full-throttle speed ([ClientEquipFX.cpp:2843](../../src/Freelancer/Client/Space/Effects/ClientEquipFX.cpp#L2843)). Above that speed the interpolation continues past `high` unless the game option `GAME_OPT_AUDIO_GROUP` is 2. The sound source clamps the pitch to `-100..100`. | [L2583](../../src/Freelancer/Client/Common/CliArch.cpp#L2583) |
| `rumble_atten_range` | int x2 | `0, 0` | Attenuation of `rumble_sound` in dB, interpolated over the speed like `rumble_pitch_range` and clamped to `-96..0` by the sound source. | [L2589](../../src/Freelancer/Client/Common/CliArch.cpp#L2589) |
| `character_start_sound` | id (`str`) | empty | Sound played once when the engine is activated (`CCliEngineEquipFX::SetActiveSounds`, [ClientEquipFX.cpp:2433](../../src/Freelancer/Client/Space/Effects/ClientEquipFX.cpp#L2433)). | [L2595](../../src/Freelancer/Client/Common/CliArch.cpp#L2595) |
| `character_loop_sound` | id (`str`) | empty | Looping sound that plays while the engine is on and not in cruise. | [L2601](../../src/Freelancer/Client/Common/CliArch.cpp#L2601) |
| `character_pitch_range` | int x2 | `0, 0` | Pitch of `character_loop_sound`, interpolated from `low` at throttle 0 to `high` at full throttle ([ClientEquipFX.cpp:2869](../../src/Freelancer/Client/Space/Effects/ClientEquipFX.cpp#L2869)). | [L2607](../../src/Freelancer/Client/Common/CliArch.cpp#L2607) |
| `cruise_start_sound` | id (`str`) | empty | Sound played when cruise starts charging and stopped when the charge is cancelled or disrupted (`CCliEngineEquipFX::SetCruiseState`, [ClientEquipFX.cpp:2438](../../src/Freelancer/Client/Space/Effects/ClientEquipFX.cpp#L2438)). | [L2614](../../src/Freelancer/Client/Common/CliArch.cpp#L2614) |
| `cruise_loop_sound` | id (`str`) | empty | Looping sound while cruise is charged, stopped when cruise ends or is disrupted. | [L2620](../../src/Freelancer/Client/Common/CliArch.cpp#L2620) |
| `cruise_stop_sound` | id (`str`) | empty | Sound played when a charged cruise is switched off. | [L2626](../../src/Freelancer/Client/Common/CliArch.cpp#L2626) |
| `cruise_disrupt_sound` | id (`str`) | empty | Sound played when a charged cruise is disrupted. | [L2632](../../src/Freelancer/Client/Common/CliArch.cpp#L2632) |
| `cruise_backfire_sound` | id (`str`) | empty | Sound played when cruise is disrupted while it is still charging. | [L2638](../../src/Freelancer/Client/Common/CliArch.cpp#L2638) |
| `engine_kill_sound` | id (`str`) | empty | Sound played when the engine is deactivated, unless `cruise_stop_sound` is still playing ([ClientEquipFX.cpp:2416](../../src/Freelancer/Client/Space/Effects/ClientEquipFX.cpp#L2416)). | [L2644](../../src/Freelancer/Client/Common/CliArch.cpp#L2644) |

## 7. `[ShieldGenerator]`

[CCliShieldGeneratorArchetype::Read, L2222](../../src/Freelancer/Client/Common/CliArch.cpp#L2222).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `shield_collapse_particle` | id (`str`) | empty | `[Effect]` nickname played when the shield collapses. | [L2227](../../src/Freelancer/Client/Common/CliArch.cpp#L2227) |
| `shield_collapse_sound` | id (`str`) | empty | Sound on collapse. | [L2233](../../src/Freelancer/Client/Common/CliArch.cpp#L2233) |
| `shield_rebuilt_sound` | id (`str`) | empty | Sound when the shield is rebuilt. | [L2239](../../src/Freelancer/Client/Common/CliArch.cpp#L2239) |
| `shield_hit_effects` | float, then ids (`str[1..]`) | - | Same shape and selection rule as `surface_hit_effects` (section 2): `<threshold>, <effect>, ...`, one record per key, repeatable; played when the shield is hit (the compared value is supplied by the shield-hit code). | [L2245](../../src/Freelancer/Client/Common/CliArch.cpp#L2245) |

## 8. `[Thruster]`

[CCliEQThrusterArchetype::Read, L1609](../../src/Freelancer/Client/Common/CliArch.cpp#L1609).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `particles` | id (`str`) | empty | `[Effect]` nickname of the thruster flame. | [L1614](../../src/Freelancer/Client/Common/CliArch.cpp#L1614) |
| `hp_particles` | cstr | empty | Hardpoint name on which the particles are placed. | [L1620](../../src/Freelancer/Client/Common/CliArch.cpp#L1620) |

## 9. `[Gun]`, `[MineDropper]`, `[CounterMeasureDropper]` (launchers)

[CCliLauncherArchetype::Read, L2345](../../src/Freelancer/Client/Common/CliArch.cpp#L2345); `[Gun]` adds `turret_sound` ([CCliGunArchetype::Read, L2441](../../src/Freelancer/Client/Common/CliArch.cpp#L2441)). Loading a launcher also loads the companion of the equipment named by its `projectile_archetype`.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `flash_radius` | float | 4.0 | Range in metres of the white point light that a shot of the player's own launcher creates at the barrel, from the cockpit camera only unless [`[Effects] gun_light_every_camera`](decomp_extended.md#effects) is on ([CliLauncher.cpp:394](../../src/Freelancer/Client/Space/Effects/CliLauncher.cpp#L394)). The light exists only with a defined `light_anim`, whose frame intensities multiply this range. | [L2350](../../src/Freelancer/Client/Common/CliArch.cpp#L2350) |
| `light_anim` | str (whole value), max 31 chars | empty | Name of a light animation from `fx\lightanim.ini` ([client-world-fx-effects.md](client-world-fx-effects.md#2-light-animations-fxlightanimini)). | [L2356](../../src/Freelancer/Client/Common/CliArch.cpp#L2356) |
| `flash_particle_name` | id (`str`) | empty | `[Effect]` nickname of the muzzle flash. | [L2362](../../src/Freelancer/Client/Common/CliArch.cpp#L2362) |
| `dry_fire_sound` | id (`str`) | empty | Sound when firing with no energy/ammunition. | [L2368](../../src/Freelancer/Client/Common/CliArch.cpp#L2368) |
| `turret_sound` (`[Gun]` only) | id (`str`) | empty | Sound played while the gun's turret joint moves and stopped when it rests (`CCliGunFX::Update`, [CliLauncher.cpp:799](../../src/Freelancer/Client/Space/Effects/CliLauncher.cpp#L799)). | [L2446](../../src/Freelancer/Client/Common/CliArch.cpp#L2446) |

## 10. `[Light]`

[CCliEQLightArchetype::Read, L1695](../../src/Freelancer/Client/Common/CliArch.cpp#L1695). Colours are 0..255 floats divided by 255.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `color` | float x3 | `0, 0, 0` | Colour of the bulb sprite at full blink brightness ([ClientEquipFX.cpp:433](../../src/Freelancer/Client/Space/Effects/ClientEquipFX.cpp#L433)). With `intensity` above 0 it is also the colour of the light source. While `glow_color` is still all zero, `color` also sets it. | [L1702](../../src/Freelancer/Client/Common/CliArch.cpp#L1702) |
| `glow_color` | float x3 | `0, 0, 0` | Colour of the glow sprite, multiplied by the blink brightness and by the `flare_cone` fade (`CCliEquipLight::DrawFlare`, [ClientEquipFX.cpp:426](../../src/Freelancer/Client/Space/Effects/ClientEquipFX.cpp#L426)). | [L1721](../../src/Freelancer/Client/Common/CliArch.cpp#L1721) |
| `min_color` | float x3 | `0, 0, 0` | Colour at the dimmest point of a blink. | [L1732](../../src/Freelancer/Client/Common/CliArch.cpp#L1732) |
| `avg_delay` | float | 0 | Blink period in seconds, randomised per light to 0.9..1.1 times the value. 0 or less: the sprites do not blink ([ClientEquipFX.cpp:294](../../src/Freelancer/Client/Space/Effects/ClientEquipFX.cpp#L294)). | [L1743](../../src/Freelancer/Client/Common/CliArch.cpp#L1743) |
| `intensity` | float | 0 | Range in metres of the light source that the light creates on the player's ship, or on every ship with [`[EquipmentLights] light_sources_on_every_ship`](decomp_extended.md#equipmentlights). 0 or less: no light source, only the sprites ([ClientEquipFX.cpp:317](../../src/Freelancer/Client/Space/Effects/ClientEquipFX.cpp#L317)). | [L1749](../../src/Freelancer/Client/Common/CliArch.cpp#L1749) |
| `bulb_size` | float | 1.0 | Radius in metres of the bulb sprite, projected to the screen by `ScreenQuadEnqueueFlare`. | [L1755](../../src/Freelancer/Client/Common/CliArch.cpp#L1755) |
| `glow_size` | float | 1.0 | Radius in metres of the glow sprite, projected like `bulb_size`. | [L1761](../../src/Freelancer/Client/Common/CliArch.cpp#L1761) |
| `blink_duration` | float | 0.3 | Seconds per blink period during which the blink brightness is above 0, capped at the period. Within that time the brightness rises linearly from 0 to 1 and falls back to 0 ([ClientEquipFX.cpp:513](../../src/Freelancer/Client/Space/Effects/ClientEquipFX.cpp#L513)). For the rest of the period the bulb shows `min_color` and the glow is off. | [L1767](../../src/Freelancer/Client/Common/CliArch.cpp#L1767) |
| `flare_cone` | float x2 (degrees) | cosines `-1, -1` | `<outer>, <inner>`: angles between the light's -Z axis and the direction to the camera. Inside `inner` the glow sprite is drawn at full strength, between the two it fades linearly, and outside `outer` it is not drawn ([ClientEquipFX.cpp:412](../../src/Freelancer/Client/Space/Effects/ClientEquipFX.cpp#L412)). When `inner` is not smaller than `outer`, the glow does not fade. The loader stores the cosines in reverse order. | [L1773](../../src/Freelancer/Client/Common/CliArch.cpp#L1773) |
| `lightsource_cone` | float | 180 | Below 180, the light source is a spot light with this outer cone angle in degrees and an inner cone of half the angle ([EngineLight.cpp:470](../../src/Freelancer/Client/Common/Graphics/EngineLight.cpp#L470)). 180 or more makes it a point light. Stored unchanged. | [L1784](../../src/Freelancer/Client/Common/CliArch.cpp#L1784) |

## 11. `[Tractor]`

[CCliTractorArchetype::Read, L1541](../../src/Freelancer/Client/Common/CliArch.cpp#L1541).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `color` | byte x3 | `255, 255, 255` | Beam colour (low 8 bits of each truncated value). | [L1547](../../src/Freelancer/Client/Common/CliArch.cpp#L1547) |
| `operating_effect` | id (`str`) | empty | `[Effect]` nickname of the beam effect. | [L1555](../../src/Freelancer/Client/Common/CliArch.cpp#L1555) |
| `tractor_complete_snd` | id (`str`) | empty | Sound when a pull completes. | [L1561](../../src/Freelancer/Client/Common/CliArch.cpp#L1561) |

## 12. `[AttachedFX]`

[CCliEQAttachedFXArchetype::Read, L1436](../../src/Freelancer/Client/Common/CliArch.cpp#L1436).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `particles` | id (`str`) | empty | `[Effect]` nickname of the attached effect. | [L1441](../../src/Freelancer/Client/Common/CliArch.cpp#L1441) |
| `use_throttle` | bool | false | On a ship, the effect's intensity is set to the ship's throttle ([ClientEquipFX.cpp:2148](../../src/Freelancer/Client/Space/Effects/ClientEquipFX.cpp#L2148)). | [L1447](../../src/Freelancer/Client/Common/CliArch.cpp#L1447) |

## 13. `[InternalFX]`

[CCliInternalFXArchetype::Read, L1879](../../src/Freelancer/Client/Common/CliArch.cpp#L1879). Unlike `[Engine]`, the cone values are floats.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `use_sound` | id (`str`) | empty | Sound played when the equipment is used. | [L1884](../../src/Freelancer/Client/Common/CliArch.cpp#L1884) |
| `inside_sound_cone` | float | 360 | Read and stored; no code uses it. | [L1890](../../src/Freelancer/Client/Common/CliArch.cpp#L1890) |
| `outside_sound_cone` | float | 360 | Read and stored; no code uses it. | [L1896](../../src/Freelancer/Client/Common/CliArch.cpp#L1896) |
| `outside_cone_attenuation` | float | 0 | Read and stored; no code uses it. | [L1902](../../src/Freelancer/Client/Common/CliArch.cpp#L1902) |

## 14. `[RepairDroid]`

[CCliRepairDroidArchetype::Read, L2157](../../src/Freelancer/Client/Common/CliArch.cpp#L2157).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `active_effect` | id (`str`) | empty | `[Effect]` nickname played while repairing. | [L2162](../../src/Freelancer/Client/Common/CliArch.cpp#L2162) |

## 15. `[TradeLane]`

[CCliTradeLaneArchetype::Read, L2752](../../src/Freelancer/Client/Common/CliArch.cpp#L2752): sixteen id keys (table at L3460) and seven float keys (table at L3494). All `tl_*` values are stored as hashed nicknames (effects or sounds) and looked up when a lane is used.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `tl_player_enter`, `tl_player_travel`, `tl_player_splash`, `tl_player_exit`, `tl_player_disrupt` | id (`str`) | empty | Effects (or sounds) for the player in a lane: enter, travel, splash, exit, disrupt. | [L2763](../../src/Freelancer/Client/Common/CliArch.cpp#L2763) |
| `tl_ship_enter`, `tl_ship_travel`, `tl_ship_splash`, `tl_ship_exit`, `tl_ship_disrupt` | id (`str`) | empty | The same for other ships. | [L2768](../../src/Freelancer/Client/Common/CliArch.cpp#L2768) |
| `tl_ring_active`, `tl_ring_shield`, `tl_ring_tube` | id (`str`) | empty | Effects of the lane ring (active, shield, tube). | [L2773](../../src/Freelancer/Client/Common/CliArch.cpp#L2773) |
| `tl_ring_active_start`, `tl_ring_active_loop`, `tl_ring_active_end` | id (`str`) | empty | Ring activation start, loop and end (effect or sound nicknames; the loader does not distinguish them). | [L2776](../../src/Freelancer/Client/Common/CliArch.cpp#L2776) |
| `secs_before_enter` | float | 1.0 | The ring plays the enter effect on a ship when the ship's time to the ring, distance divided by speed, falls below this many seconds. For the player's ship this applies only once it rides the lane ([TradeLaneRingRuntime.cpp:705](../../src/Freelancer/Client/Space/Effects/TradeLaneRingRuntime.cpp#L705)). | [L2797](../../src/Freelancer/Client/Common/CliArch.cpp#L2797) |
| `secs_before_exit` | float | 1.0 | The last ring of the lane plays the exit effects on a riding ship when its time to the ring falls below this many seconds. | [L2798](../../src/Freelancer/Client/Common/CliArch.cpp#L2798) |
| `secs_before_splash` | float | 1.0 | A ring that has a next ring plays the splash effect on a riding ship when its time to the ring falls below this many seconds. | [L2799](../../src/Freelancer/Client/Common/CliArch.cpp#L2799) |
| `activation_start` | float | 600 | Outer ship distance of the ring glow, sorted with `activation_end`. No effect: `TradeLaneRingRuntime::FindOrCreate` passes fade rate 0 to `SetGlowRange`, so `UpdateGlow` never moves the glow from 0 ([TradeLaneRingRuntime.cpp:282](../../src/Freelancer/Client/Space/Effects/TradeLaneRingRuntime.cpp#L282)). The original does the same. | [L2800](../../src/Freelancer/Client/Common/CliArch.cpp#L2800) |
| `activation_end` | float | 300 | Inner ship distance of the ring glow. No effect, see `activation_start`. | [L2801](../../src/Freelancer/Client/Common/CliArch.cpp#L2801) |
| `spin_max` | float | 50 | Spin speed of the ring joints in degrees per second, the start value and the upper limit ([ClientEquipFX.cpp:2270](../../src/Freelancer/Client/Space/Effects/ClientEquipFX.cpp#L2270), [L2300](../../src/Freelancer/Client/Space/Effects/ClientEquipFX.cpp#L2300)). | [L2802](../../src/Freelancer/Client/Common/CliArch.cpp#L2802) |
| `spin_accel` | float | 25 | Change of the ring spin speed in degrees per second squared. `CCliTradeLaneEquipFX::Update` lowers the speed towards 0 while the lane is disrupted and raises it back to `spin_max` otherwise. | [L2803](../../src/Freelancer/Client/Common/CliArch.cpp#L2803) |

## 16. `[Munition]`, `[Mine]`, `[CounterMeasure]`

`[Mine]` and `[CounterMeasure]` use `CCliProjArchetype` ([L1365](../../src/Freelancer/Client/Common/CliArch.cpp#L1365)) and accept the first three keys; `[Munition]` (`CCliMunitionArchetype`, [L1945](../../src/Freelancer/Client/Common/CliArch.cpp#L1945)) accepts all five.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `const_effect_delay` | float | 0 | Seconds after launch before `const_effect` starts. 0 starts it at once, and a negative value never starts it ([Munition.cpp:121](../../src/Freelancer/Client/Space/Objects/Munition.cpp#L121), [L140](../../src/Freelancer/Client/Space/Objects/Munition.cpp#L140)). | [L1378](../../src/Freelancer/Client/Common/CliArch.cpp#L1378) |
| `const_effect` | id (`str`) | empty | `[Effect]` nickname of the effect that accompanies the projectile. | [L1384](../../src/Freelancer/Client/Common/CliArch.cpp#L1384) |
| `one_shot_sound` | id (`str`) | empty | Sound played once when the projectile is launched. | [L1390](../../src/Freelancer/Client/Common/CliArch.cpp#L1390) |
| `munition_hit_effect` (munition only) | id (`str`) | - | `[Effect]` nickname played on impact; repeatable, all are kept and one is chosen at random. | [L1968](../../src/Freelancer/Client/Common/CliArch.cpp#L1968) |
| `HP_trail_parent` (munition only) | cstr | empty | Hardpoint on the guided munition's own model at which `const_effect` starts. A name the model lacks logs "Missing HP_trail_parent(%s)", and the effect then starts at a point taken from the mesh centroid (X, Y) and the mesh bounds (Z) ([Munition.cpp:738](../../src/Freelancer/Client/Space/Objects/Munition.cpp#L738)). | [L1974](../../src/Freelancer/Client/Common/CliArch.cpp#L1974) |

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
