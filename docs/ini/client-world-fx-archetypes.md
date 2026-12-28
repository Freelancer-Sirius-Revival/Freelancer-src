# Client companion keys of archetype records (`ICliObj::Read`, `[LOD]`)

This page documents the archetype keys that only the client reads. For each record that the [Common.dll archetype loader](archetypes-and-equipment.md) reads, the client factory creates a **companion** object (`Archetype::ICliObj`) that stores effects, sounds, camera and cockpit settings, light parameters and level-of-detail (LOD) ranges.

**File locations.** The client reads these settings from the same archetype files through [`INIReader`](parsers.md). See the `[Data]` keys `equipment`, `solar`, `ships`, `asteroids` and `explosions` in [freelancer.ini](freelancer-ini.md).

An `id` on this page is the nickname of an [effect](client-world-fx-effects.md), sound or mesh. The loader accepts the nickname without checking that the target exists. See [system files](client-world-fx.md) for settings on individual objects.

## Client companion lookup

* [Common.dll](../../src/Game/Common/Archetypes/Archetype.cpp) reads each key first and passes only the keys it does not handle to [`Companion->Read(reader)`](../../src/Game/Common/Archetypes/Archetype.cpp). For example, Common handles `ids_info`, so it does not reach the client companion.
* Every companion accepts the generic keys in section 2. See [archetype loading](archetypes-and-equipment.md) for unknown keys.
* Place `[LOD]` immediately after its record. The [loader](../../src/Game/Common/Archetypes/ArchetypeLoader.cpp) attaches it to the last record it successfully inserted.
* `inherit` also copies the parent record's companion fields ([archetypes-and-equipment.md](archetypes-and-equipment.md)).

The companion class is chosen by the section kind (`CCliObjFactoryArchetype::Create` in [CliArch.cpp](../../src/Freelancer/Client/Common/CliArch.cpp)):

| Section | Companion | Extra keys |
|---|---|---|
| `[Ship]` | `CCliShipArchetype` | section 3 |
| `[Solar]` | `CCliSolarArchetype` | section 4 |
| `[Asteroid]`, `[AsteroidMine]` | `CCliAsteroidArchetype` | none (generic keys only) |
| `[DynamicAsteroid]` | `CCliDynamicAsteroidArchetype` | section 5 |
| `[Engine]` | `CCliEngineArchetype` | section 6 |
| `[Shield]` | `CCliEQShieldArchetype` | none |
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

`ApplyLODSection` in [ArchLod.cpp](../../src/Freelancer/Client/Common/Graphics/ArchLod.cpp). Each `[LOD]` block describes the LOD ranges of one sub-object of the model.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `obj` | str (whole value) | - | Name of the part of the model that the block applies to; `Root` is the root part. Write one `obj` per block, before the other keys. **Only the last `obj` of a block counts**. |
| `LODranges` | up to 8 floats | - | Camera distances in metres at which the level of detail changes. The first level is drawn from value 0 to value 1, the second from value 1 to value 2, so n levels need n + 1 values. Beyond the last value the part is not drawn. `[Graphics] lod_range_scale` multiplies all values. They apply to a view angle of 70 degrees on a 4:3 screen; zoom increases them, a wider screen does not. A block with a negative first value is ignored. Fewer than three values set `MinSpecLOD` to 0. |
| `MinSpecLOD` | int | 1 | Number of most detailed levels that are not drawn while the option [`level_of_detail`](client-ui-config.md#32-performance-option-keys) is below 0.75. Write it after `LODranges`. |

`LODranges` and `MinSpecLOD` are also accepted directly inside a record (section 2) and then apply to all parts without a `[LOD]` block.

The decomp [multiplies each `LODranges` value](../../src/Freelancer/Client/Common/Graphics/ArchLod.cpp) by [`[Graphics] lod_range_scale`](decomp_extended.md#graphics) before applying the detail slider. With the default factor of `15`, the ship below starts with distances of `0, 600, 1800, 6000` metres. Its turret uses `0, 900, 3000` metres.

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

[CliArch.cpp](../../src/Freelancer/Client/Common/CliArch.cpp).

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `material_library` | str (whole value), optional int `[2]` | none | Path of a material library that is loaded for the model. Repeatable. Write only the path, because the whole value, commas included, is used as the path. |
| `LODranges`, `MinSpecLOD` | see section 1 | - | Same as in a `[LOD]` block, but for all parts of the model without a `[LOD]` block of their own. |
| `distance_render` | float | -1 | No effect. Use `LODranges` to limit the draw distance. |
| `envmap_material` | str (whole value) | empty | Name of the environment-map material; a non-empty value enables environment mapping for the model ([ObjectShip.cpp](../../src/Freelancer/Client/GameFlow/ObjectShip.cpp)). |
| `surface_hit_effects` | float, then ids (`str[1..]`) | - | Effects of a hit: `surface_hit_effects = <threshold>, <effect>, <effect>, ...`. The effects are `[Effect]` nicknames. A hit plays one random effect of the last line whose threshold is not above the damage. This is the `hull_damage` of the munition or the collision damage. Below the first threshold no effect plays. Repeatable; write the thresholds in ascending order ([CliArch.cpp](../../src/Freelancer/Client/Common/CliArch.cpp), [GameObj.cpp](../../src/Freelancer/Client/Space/Objects/GameObj.cpp)). |

## 3. `[Ship]`

`CCliShipArchetype::Read`. The three turn angles are given in degrees, clamped to `0..90` and stored in radians ([CliArch.cpp](../../src/Freelancer/Client/Common/CliArch.cpp)); a NaN is kept.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `bay_doors_open_snd` | id (`str`) | empty | Sound played when the bay doors open. |
| `bay_doors_close_snd` | id (`str`) | empty | Sound played when the bay doors close. |
| `cockpit` | cstr (whole value) | empty | INI file of the cockpit in first-person view. The path is relative to the Data directory, for example under `cockpits\<nation>\` ([client-ui-config.md](client-ui-config.md)). |
| `pilot_mesh` | id (`str`) | empty | Pilot model: nickname of a `[Simple]` archetype. Its `HpConnect` is placed on the hardpoint `HpPilot` of the ship. It is drawn only at the most detailed level, and not on a ship without `HpPilot` ([ClientShipGameobj.cpp](../../src/Freelancer/Client/Space/Objects/ClientShipGameobj.cpp)). |
| `camera_offset` | float x2 | `0, 0` | Position of the third-person camera: `<up>, <back>`, metres above and behind the hardpoint `HpCockpit`. At speed the camera moves farther away ([ThirdPersonCamera.cpp](../../src/Freelancer/Client/Space/Cameras/ThirdPersonCamera.cpp)). |
| `camera_angular_slerp_multiplier` | float | 0.04 | How quickly the third-person camera follows a turn of the ship: largest share of the remaining angle that it turns per frame, at 60 frames per second. Higher values follow faster. |
| `camera_angular_acceleration` | float | 0.07 | How quickly the third-person camera starts to turn: largest increase of its turn rate per frame, in radians per second, at 60 frames per second. Higher values react faster. |
| `camera_horizontal_turn_angle` | float (degrees) | 0.2 rad | Sideways turn of the third-person camera at full steering, in degrees. Clamped to `0..90`. |
| `camera_vertical_turn_up_angle` | float (degrees) | 0.2 rad | Upward turn of the third-person camera when the player steers fully up, in degrees. Clamped to `0..90`. |
| `camera_vertical_turn_down_angle` | float (degrees) | 0.2 rad | Downward turn of the third-person camera when the player steers fully down, in degrees. Clamped to `0..90`. Steering down also increases the sideways turn, up to 1.8 times. |
| `camera_turn_look_ahead_slerp_amount` | float | 0.5 | How much of the camera turn from steering is taken back, 0 to 1. `0`: camera shows the full turn. `1`: camera does not turn ahead. |

## 4. `[Solar]`

`CCliSolarArchetype::Read`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `shape_name` | str (whole value), max 31 chars | `DEFAULT_TEXTURE` | Name of the nav-map shape used for this solar. |
| `infocard_ids` | int | 0 | Not used. |
| `open_sound` | id (`str`) | empty | Sound when the object (a door/gate) opens. |
| `close_sound` | id (`str`) | empty | Sound played when this object (door or gate) closes. |
| `animated_textures` | bool | false | Not used. |

## 5. `[DynamicAsteroid]`

`CCliDynamicAsteroidArchetype::Read`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `particle_effect` | id (`str`) | none | `[Effect]` nickname of the particle effect attached to the asteroid. |

## 6. `[Engine]`

`CCliEngineArchetype::Read`. All `*_sound` values are sound nicknames and all `*_effect` values are `[Effect]` nicknames. The three `*_range` keys take two integers `low, high`; if `low` is greater than `high`, `high` is set to `low`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `flame_effect` | id (`str[0]`) | empty | Effect at each exhaust nozzle of the engine. Throttle and cruise charge set its intensity ([CliEngineEquipFX.cpp](../../src/Freelancer/Client/Space/Effects/CliEngineEquipFX.cpp)). |
| `trail_effect` | id (`str[0]`) | empty | Engine trail for non-player ships. |
| `trail_effect_player` | id (`str[0]`) | empty | Trail for the player's ship. |
| `cruise_disrupt_effect` | id (`str[0]`) | empty | Effect when cruise is disrupted. |
| `inside_sound_cone` | int | 0 | Inner angle of the sound cone in degrees, at most 360. Inside it, engine sounds play at full volume: rumble, character and cruise start, loop and stop ([CliEngineEquipFX.cpp](../../src/Freelancer/Client/Space/Effects/CliEngineEquipFX.cpp), [SoundManager.cpp](../../src/Engine/SoundManager/SoundManager.cpp)). |
| `outside_sound_cone` | int | 360 | Outer cone angle in degrees, at most 360. Between the inner and outer angle the volume falls to `outside_cone_attenuation`. |
| `outside_cone_attenuation` | float | 0 | Volume in dB outside the outer cone, clamped to `-100..0`. |
| `rumble_sound` | id (`str`) | empty | Looping sound that plays while the ship moves, except in cruise and trade lanes. |
| `rumble_pitch_range` | int x2 | `0, 0` | Pitch of `rumble_sound`: `<low>, <high>`. It rises from `low` at standstill to `high` at full-throttle speed. Above that speed it rises further, unless the game option `[AUDIO]` is 2. Clamped to `-100..100`. |
| `rumble_atten_range` | int x2 | `0, 0` | Volume change of `rumble_sound` in dB: `<low>, <high>`. It follows the speed like `rumble_pitch_range`. Clamped to `-96..0`. |
| `character_start_sound` | id (`str`) | empty | Sound played once when the engine is switched on. |
| `character_loop_sound` | id (`str`) | empty | Looping sound that plays while the engine is on and not in cruise. |
| `character_pitch_range` | int x2 | `0, 0` | Pitch of `character_loop_sound`: `<low>, <high>`. It rises from `low` at throttle 0 to `high` at full throttle. |
| `cruise_start_sound` | id (`str`) | empty | Sound played when cruise starts to charge. It stops when the charge is cancelled or disrupted. |
| `cruise_loop_sound` | id (`str`) | empty | Looping sound while cruise is charged. It stops when cruise ends or is disrupted. |
| `cruise_stop_sound` | id (`str`) | empty | Sound played when a charged cruise is switched off. |
| `cruise_disrupt_sound` | id (`str`) | empty | Sound played when a charged cruise is disrupted. |
| `cruise_backfire_sound` | id (`str`) | empty | Sound played when cruise is disrupted while it is still charging. |
| `engine_kill_sound` | id (`str`) | empty | Sound played when the engine is deactivated, unless `cruise_stop_sound` is still playing. |

## 7. `[ShieldGenerator]`

`CCliShieldGeneratorArchetype::Read`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `shield_collapse_particle` | id (`str`) | empty | `[Effect]` nickname played when the shield collapses. |
| `shield_collapse_sound` | id (`str`) | empty | Sound played when the shield collapses. |
| `shield_rebuilt_sound` | id (`str`) | empty | Sound when the shield is rebuilt. |
| `shield_hit_effects` | float, then ids (`str[1..]`) | - | Effects of a hit on the shield: `<threshold>, <effect>, ...`, one line per threshold. The line is chosen as for `surface_hit_effects`, by the shield damage of the munition or the collision damage. |

## 8. `[Thruster]`

`CCliEQThrusterArchetype::Read`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `particles` | id (`str`) | empty | `[Effect]` nickname of the thruster flame. |
| `hp_particles` | cstr | empty | Hardpoint name on which the particles are placed. |

## 9. `[Gun]`, `[MineDropper]`, `[CounterMeasureDropper]` (launchers)

`CCliLauncherArchetype::Read`; `[Gun]` adds `turret_sound` (`CCliGunArchetype::Read`). Loading a launcher also loads the companion of the equipment named by its `projectile_archetype`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `flash_radius` | float | 4.0 | Range in metres of the white light that a shot creates at the barrel. It needs `light_anim`, whose intensities multiply it. Only shots of the player's ship create it, and only in cockpit view, unless [`[Effects] gun_light_every_camera`](decomp_extended.md#effects) is on ([CliLauncher.cpp](../../src/Freelancer/Client/Space/Effects/CliLauncher.cpp)). |
| `light_anim` | str (whole value), max 31 chars | empty | Light animation of a shot: `name` from `fx\lightanim.ini` ([client-world-fx-effects.md](client-world-fx-effects.md#2-light-animations-fxlightanimini)). |
| `flash_particle_name` | id (`str`) | empty | `[Effect]` nickname of the muzzle flash. |
| `dry_fire_sound` | id (`str`) | empty | Sound played when the launcher cannot fire for lack of energy or ammunition. |
| `turret_sound` (`[Gun]` only) | id (`str`) | empty | Sound played while the gun turns. It stops when the gun stands still. |

## 10. `[Light]`

`CCliEQLightArchetype::Read`. Colours are 0..255 floats divided by 255.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `color` | float x3 | `0, 0, 0` | Colour of the bulb at full brightness ([CliLightEquipFX.cpp](../../src/Freelancer/Client/Space/Effects/CliLightEquipFX.cpp)). With `intensity` above 0 it is also the colour of the light source. Without `glow_color`, or with `0, 0, 0`, the glow has this colour too. |
| `glow_color` | float x3 | `0, 0, 0` | Colour of the glow at full brightness. Blinking and `flare_cone` reduce it. |
| `min_color` | float x3 | `0, 0, 0` | Colour at the dimmest point of a blink. |
| `avg_delay` | float | 0 | Blink period in seconds. Each light gets a random period of 0.9 to 1.1 times this value. `0` or less: no blinking. |
| `intensity` | float | 0 | Range in metres of the light that this lamp casts on its surroundings. Only lamps of the player's ship cast it, or lamps of every ship with [`[EquipmentLights] light_sources_on_every_ship`](decomp_extended.md#equipmentlights). `0` or less: no such light, only bulb and glow. |
| `bulb_size` | float | 1.0 | Radius of the bulb in metres. |
| `glow_size` | float | 1.0 | Radius of the glow in metres. |
| `blink_duration` | float | 0.3 | Seconds per blink period in which the light is on, at most the whole period. Brightness rises to full in the first half and falls to 0 in the second. For the rest of the period the bulb shows `min_color` and the glow is off. |
| `flare_cone` | float x2 (degrees) | cosines `-1, -1` | Directions from which the glow is visible: `<outer>, <inner>`, angles in degrees from the light's -Z axis to the camera. The glow has full strength inside `inner`, fades up to `outer` and is off beyond it. If `inner` is not smaller than `outer`, it does not fade. |
| `lightsource_cone` | float | 180 | Outer cone angle of the light source in degrees. Below 180 it is a spot light, whose inner cone is half as wide ([EngineLight.cpp](../../src/Freelancer/Client/Common/Graphics/EngineLight.cpp)). `180` or more: point light, which shines in all directions. |

## 11. `[Tractor]`

`CCliTractorArchetype::Read`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `color` | byte x3 | `255, 255, 255` | Beam colour ([`byte`](client-world-fx.md#notation)). |
| `operating_effect` | id (`str`) | empty | `[Effect]` nickname of the beam effect. |
| `tractor_complete_snd` | id (`str`) | empty | Sound played when an object has been pulled in. |

## 12. `[AttachedFX]`

`CCliEQAttachedFXArchetype::Read`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `particles` | id (`str`) | empty | `[Effect]` nickname of the attached effect. |
| `use_throttle` | bool | false | `true`: throttle of the ship sets the intensity of the effect ([ClientEquipFX.cpp](../../src/Freelancer/Client/Space/Effects/ClientEquipFX.cpp)). |

## 13. `[InternalFX]`

`CCliInternalFXArchetype::Read`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `use_sound` | id (`str`) | empty | Looping sound at the object that has the equipment. |
| `inside_sound_cone`, `outside_sound_cone` | float | 360 | Not used. |
| `outside_cone_attenuation` | float | 0 | Not used. |

## 14. `[RepairDroid]`

`CCliRepairDroidArchetype::Read`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `active_effect` | id (`str`) | empty | `[Effect]` nickname played while repairing. |

## 15. `[TradeLane]`

`CCliTradeLaneArchetype::Read`. All `tl_*` values are stored as hashed nicknames (effects or sounds) and looked up when a lane is used.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `tl_player_enter`, `tl_player_travel`, `tl_player_splash`, `tl_player_exit`, `tl_player_disrupt` | id (`str`) | empty | Effects or sounds for the player's ship in a trade lane: enter, travel, splash, exit, disrupt. Without one, the `tl_ship_*` effect of the same name is played. This does not apply to `tl_player_travel`, which has no replacement. |
| `tl_ship_enter`, `tl_ship_travel`, `tl_ship_splash`, `tl_ship_exit`, `tl_ship_disrupt` | id (`str`) | empty | Effects or sounds for other ships in a trade lane: enter, travel, splash, exit, disrupt. |
| `tl_ring_active` | id (`str`) | empty | Effect at the ring while a ship on the lane approaches it. |
| `tl_ring_shield`, `tl_ring_tube` | id (`str`) | empty | Effects of the shield and of the tube of the lane ring. |
| `tl_ring_active_start`, `tl_ring_active_loop`, `tl_ring_active_end` | id (`str`) | empty | Not used. |
| `secs_before_enter` | float | 1.0 | Enter effect starts this many seconds before a ship reaches the ring. For the player's ship it starts only when the ride in the lane has begun ([TradeLaneRingRuntime.cpp](../../src/Freelancer/Client/Space/Effects/TradeLaneRingRuntime.cpp)). |
| `secs_before_exit` | float | 1.0 | Exit effect starts this many seconds before a ship in the lane reaches the last ring. |
| `secs_before_splash` | float | 1.0 | Splash effect starts this many seconds before a ship in the lane reaches a ring, except the last one. |
| `activation_start` | float | 600 | Distance in metres between ship and ring at which the ring begins to glow. The glow is full at `activation_end` and sets the intensity of `tl_ring_active`. It is not visible with the stock effect, because that effect does not use its intensity. Original: no effect ([CB-205](../retail_bugs_fixed.md#cb-205)). |
| `activation_end` | float | 300 | Distance in metres at which the ring glows fully. The order of `activation_start` and `activation_end` does not matter: the glow always begins at the larger value. |
| `spin_max` | float | 50 | Normal and highest spin speed of a ring in degrees per second ([CliTradeLaneEquipFX.cpp](../../src/Freelancer/Client/Space/Effects/CliTradeLaneEquipFX.cpp)). |
| `spin_accel` | float | 25 | Change of spin speed in degrees per second squared. A ring slows down to 0 while the lane is disrupted and speeds up to `spin_max` afterwards. |

## 16. `[Munition]`, `[Mine]`, `[CounterMeasure]`

`[Mine]` and `[CounterMeasure]` use `CCliProjArchetype` and accept the first three keys; `[Munition]` (`CCliMunitionArchetype`) accepts all five.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `const_effect_delay` | float | 0 | Seconds after launch before `const_effect` starts. `0`: it starts at once. Negative value: it never starts ([Munition.cpp](../../src/Freelancer/Client/Space/Objects/Munition.cpp)). |
| `const_effect` | id (`str`) | empty | `[Effect]` nickname of the effect that accompanies the projectile. |
| `one_shot_sound` | id (`str`) | empty | Sound played once when the projectile is launched. |
| `munition_hit_effect` (munition only) | id (`str`) | - | `[Effect]` nickname of the effect played on impact. Repeatable: one of them is chosen at random. |
| `HP_trail_parent` (munition only) | cstr | empty | Hardpoint on the guided munition at which `const_effect` starts. If the model has no such hardpoint, "Missing HP_trail_parent(%s)" is logged and the effect starts at a point calculated from the mesh. |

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
