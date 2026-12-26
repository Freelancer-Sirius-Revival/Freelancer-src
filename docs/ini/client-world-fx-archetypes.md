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
| `LODranges` | up to 8 floats | - | Camera distances in metres at the standard view angle of 70 degrees on a 4:3 screen, before the factor below. A wider screen does not change them, and a narrower view angle (zoom) increases them. The first level is drawn from value 0 to value 1, the second from value 1 to value 2, and so on, so a model with n levels needs n + 1 values. Beyond the last value the part is not drawn. A block whose first value is negative is ignored. Fewer than three values set `MinSpecLOD` to 0. |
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
| `material_library` | str (whole value), optional int `[2]` | none | Path of a material library to load for the model; repeatable. Write only the path: the whole value, commas included, is used as the path. A third parameter is also read as the largest texture size while high detail textures are off, but the path is then wrong. |
| `LODranges`, `MinSpecLOD` | see section 1 | - | Same as in a `[LOD]` block. |
| `distance_render` | float | -1 | Not used. |
| `envmap_material` | str (whole value) | empty | Name of the environment-map material; a non-empty value enables environment mapping for the model ([ObjectShip.cpp](../../src/Freelancer/Client/GameFlow/ObjectShip.cpp)). |
| `surface_hit_effects` | float, then ids (`str[1..]`) | - | `surface_hit_effects = <threshold>, <effect>, <effect>, ...`: one record per key (repeatable). The effects are `[Effect]` nicknames. List thresholds in ascending order. The client uses collision damage or the incoming munition's `hull_damage` to find the last threshold at or below that damage. It plays one random effect from that record, or none if the damage falls below the first threshold ([CliArch.cpp](../../src/Freelancer/Client/Common/CliArch.cpp), [GameObj.cpp](../../src/Freelancer/Client/Space/Objects/GameObj.cpp)). |

## 3. `[Ship]`

`CCliShipArchetype::Read`. The three turn angles are given in degrees, clamped to `0..90` and stored in radians ([CliArch.cpp](../../src/Freelancer/Client/Common/CliArch.cpp)); a NaN is kept.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `bay_doors_open_snd` | id (`str`) | empty | Sound played when the bay doors open. |
| `bay_doors_close_snd` | id (`str`) | empty | Sound when they close. |
| `cockpit` | cstr (whole value) | empty | Cockpit INI used in first-person view (data-path relative, for example under `cockpits\<nation>\`); read by the camera loaders listed in [client-ui-config.md](client-ui-config.md). |
| `pilot_mesh` | id (`str`) | empty | Nickname of a `[Simple]` archetype drawn at the ship's `HpPilot` hardpoint, with its own `HpConnect` placed on it. The client draws it only at the ship's first LOD level and skips it when the ship has no `HpPilot` ([ClientShipGameobj.cpp](../../src/Freelancer/Client/Space/Objects/ClientShipGameobj.cpp)). |
| `camera_offset` | float x2 | `0, 0` | `<up>, <back>`: position of the third-person camera in metres above and behind the ship's `HpCockpit` hardpoint, before the speed look-ahead is added ([ThirdPersonCamera.cpp](../../src/Freelancer/Client/Space/Cameras/ThirdPersonCamera.cpp)). |
| `camera_angular_slerp_multiplier` | float | 0.04 | Upper limit, per frame at 60 frames per second, of the blend weight with which `CThirdPersonCamera::TurnAndPlace` turns the third-person camera each frame. |
| `camera_angular_acceleration` | float | 0.07 | Upper limit, per frame at 60 frames per second, on the increase of the third-person camera's turn rate in radians per second. |
| `camera_horizontal_turn_angle` | float (degrees) | 0.2 rad | Yaw of the third-person camera at full horizontal steering input. `TurnAndPlace` multiplies it by the ship's axis throttle. Clamped `0..90`, stored in radians. |
| `camera_vertical_turn_up_angle` | float (degrees) | 0.2 rad | Pitch of the third-person camera at full steering input with a positive pitch axis. Same treatment. |
| `camera_vertical_turn_down_angle` | float (degrees) | 0.2 rad | Pitch of the third-person camera at full steering input with a zero or negative pitch axis. In that case the yaw is also scaled by `1 + 0.8 * abs(pitch input)`. Same treatment. |
| `camera_turn_look_ahead_slerp_amount` | float | 0.5 | Blend weight 0..1 of the last step in `TurnAndPlace`: 0 keeps the camera orientation after this frame's turn, 1 restores the orientation from before the turn. Stored unchanged. |

## 4. `[Solar]`

`CCliSolarArchetype::Read`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `shape_name` | str (whole value), max 31 chars | `DEFAULT_TEXTURE` | Name of the nav-map shape used for this solar. |
| `infocard_ids` | int | 0 | Not used. |
| `open_sound` | id (`str`) | empty | Sound when the object (a door/gate) opens. |
| `close_sound` | id (`str`) | empty | Sound when it closes. |
| `animated_textures` | bool | false | Not used. |

## 5. `[DynamicAsteroid]`

`CCliDynamicAsteroidArchetype::Read`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `particle_effect` | id (`str`) | none | `[Effect]` nickname of the particle effect attached to the asteroid. Giving the key also sets the "has effect" flag. |

## 6. `[Engine]`

`CCliEngineArchetype::Read`. All `*_sound` values are sound nicknames and all `*_effect` values are `[Effect]` nicknames. The three `*_range` keys take two integers `low, high`; if `low` is greater than `high`, `high` is set to `low`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `flame_effect` | id (`str[0]`) | empty | Effect started at each exhaust nozzle hardpoint of the engine. `CCliEngineEquipFX` sets its intensity from the throttle and the cruise charge ([CliEngineEquipFX.cpp](../../src/Freelancer/Client/Space/Effects/CliEngineEquipFX.cpp)). |
| `trail_effect` | id (`str[0]`) | empty | Engine trail for non-player ships. |
| `trail_effect_player` | id (`str[0]`) | empty | Trail for the player's ship. |
| `cruise_disrupt_effect` | id (`str[0]`) | empty | Effect when cruise is disrupted. |
| `inside_sound_cone` | int | 0 | Inner DirectSound cone angle in degrees, at most 360, of the rumble, character and cruise start/loop/stop sounds. Inside it they play at full volume ([CliEngineEquipFX.cpp](../../src/Freelancer/Client/Space/Effects/CliEngineEquipFX.cpp), [SoundManager.cpp](../../src/Engine/SoundManager/SoundManager.cpp)). |
| `outside_sound_cone` | int | 360 | Outer cone angle in degrees, at most 360. Between the inner and outer angle the volume falls to `outside_cone_attenuation`. |
| `outside_cone_attenuation` | float | 0 | Volume in dB outside the outer cone, clamped to `-100..0`. |
| `rumble_sound` | id (`str`) | empty | Looping sound that plays while the ship moves faster than 0.001 m/s outside cruise and trade lanes (`CCliEngineEquipFX::UpdateSound`). |
| `rumble_pitch_range` | int x2 | `0, 0` | Pitch of `rumble_sound`, interpolated from `low` at standstill to `high` at the ship's full-throttle speed. Above that speed the interpolation continues past `high` unless the game option `GAME_OPT_AUDIO_GROUP` is 2. The sound source clamps the pitch to `-100..100`. |
| `rumble_atten_range` | int x2 | `0, 0` | Attenuation of `rumble_sound` in dB, interpolated over the speed like `rumble_pitch_range` and clamped to `-96..0` by the sound source. |
| `character_start_sound` | id (`str`) | empty | Sound played once when the engine is activated (`CCliEngineEquipFX::SetActiveSounds`). |
| `character_loop_sound` | id (`str`) | empty | Looping sound that plays while the engine is on and not in cruise. |
| `character_pitch_range` | int x2 | `0, 0` | Pitch of `character_loop_sound`, interpolated from `low` at throttle 0 to `high` at full throttle. |
| `cruise_start_sound` | id (`str`) | empty | Sound played when cruise starts charging and stopped when the charge is cancelled or disrupted (`CCliEngineEquipFX::SetCruiseState`). |
| `cruise_loop_sound` | id (`str`) | empty | Looping sound while cruise is charged, stopped when cruise ends or is disrupted. |
| `cruise_stop_sound` | id (`str`) | empty | Sound played when a charged cruise is switched off. |
| `cruise_disrupt_sound` | id (`str`) | empty | Sound played when a charged cruise is disrupted. |
| `cruise_backfire_sound` | id (`str`) | empty | Sound played when cruise is disrupted while it is still charging. |
| `engine_kill_sound` | id (`str`) | empty | Sound played when the engine is deactivated, unless `cruise_stop_sound` is still playing. |

## 7. `[ShieldGenerator]`

`CCliShieldGeneratorArchetype::Read`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `shield_collapse_particle` | id (`str`) | empty | `[Effect]` nickname played when the shield collapses. |
| `shield_collapse_sound` | id (`str`) | empty | Sound on collapse. |
| `shield_rebuilt_sound` | id (`str`) | empty | Sound when the shield is rebuilt. |
| `shield_hit_effects` | float, then ids (`str[1..]`) | - | Same shape and selection rule as `surface_hit_effects` (section 2): `<threshold>, <effect>, ...`, one record per key, repeatable; played when the shield is hit. The threshold is compared with the shield damage of the munition or with the collision damage. |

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
| `flash_radius` | float | 4.0 | Range in metres of the white point light that a shot of the player's own launcher creates at the barrel, from the cockpit camera only unless [`[Effects] gun_light_every_camera`](decomp_extended.md#effects) is on ([CliLauncher.cpp](../../src/Freelancer/Client/Space/Effects/CliLauncher.cpp)). The light exists only with a defined `light_anim`, whose frame intensities multiply this range. |
| `light_anim` | str (whole value), max 31 chars | empty | Name of a light animation from `fx\lightanim.ini` ([client-world-fx-effects.md](client-world-fx-effects.md#2-light-animations-fxlightanimini)). |
| `flash_particle_name` | id (`str`) | empty | `[Effect]` nickname of the muzzle flash. |
| `dry_fire_sound` | id (`str`) | empty | Sound when firing with no energy/ammunition. |
| `turret_sound` (`[Gun]` only) | id (`str`) | empty | Sound played while the gun's turret joint moves and stopped when it rests (`CCliGunFX::Update`). |

## 10. `[Light]`

`CCliEQLightArchetype::Read`. Colours are 0..255 floats divided by 255.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `color` | float x3 | `0, 0, 0` | Colour of the bulb sprite at full blink brightness ([CliLightEquipFX.cpp](../../src/Freelancer/Client/Space/Effects/CliLightEquipFX.cpp)). With `intensity` above 0 it is also the colour of the light source. While `glow_color` is still all zero, `color` also sets it. |
| `glow_color` | float x3 | `0, 0, 0` | Colour of the glow sprite, multiplied by the blink brightness and by the `flare_cone` fade (`CCliEquipLight::DrawFlare`). |
| `min_color` | float x3 | `0, 0, 0` | Colour at the dimmest point of a blink. |
| `avg_delay` | float | 0 | Blink period in seconds, randomised per light to 0.9..1.1 times the value. 0 or less: the sprites do not blink. |
| `intensity` | float | 0 | Range in metres of the light source that the light creates on the player's ship, or on every ship with [`[EquipmentLights] light_sources_on_every_ship`](decomp_extended.md#equipmentlights). 0 or less: no light source, only the sprites. |
| `bulb_size` | float | 1.0 | Radius in metres of the bulb sprite, projected to the screen by `ScreenQuadEnqueueFlare`. |
| `glow_size` | float | 1.0 | Radius in metres of the glow sprite, projected like `bulb_size`. |
| `blink_duration` | float | 0.3 | Seconds per blink period during which the blink brightness is above 0, capped at the period. Within that time the brightness rises linearly from 0 to 1 and falls back to 0. For the rest of the period the bulb shows `min_color` and the glow is off. |
| `flare_cone` | float x2 (degrees) | cosines `-1, -1` | `<outer>, <inner>`: angles between the light's -Z axis and the direction to the camera. Inside `inner` the glow sprite is drawn at full strength, between the two it fades linearly, and outside `outer` it is not drawn. When `inner` is not smaller than `outer`, the glow does not fade. The loader stores the cosines in reverse order. |
| `lightsource_cone` | float | 180 | Below 180, the light source is a spot light with this outer cone angle in degrees and an inner cone of half the angle ([EngineLight.cpp](../../src/Freelancer/Client/Common/Graphics/EngineLight.cpp)). 180 or more makes it a point light. Stored unchanged. |

## 11. `[Tractor]`

`CCliTractorArchetype::Read`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `color` | byte x3 | `255, 255, 255` | Beam colour ([`byte`](client-world-fx.md#notation)). |
| `operating_effect` | id (`str`) | empty | `[Effect]` nickname of the beam effect. |
| `tractor_complete_snd` | id (`str`) | empty | Sound when a pull completes. |

## 12. `[AttachedFX]`

`CCliEQAttachedFXArchetype::Read`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `particles` | id (`str`) | empty | `[Effect]` nickname of the attached effect. |
| `use_throttle` | bool | false | On a ship, the effect's intensity is set to the ship's throttle ([ClientEquipFX.cpp](../../src/Freelancer/Client/Space/Effects/ClientEquipFX.cpp)). |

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
| `tl_player_enter`, `tl_player_travel`, `tl_player_splash`, `tl_player_exit`, `tl_player_disrupt` | id (`str`) | empty | Effects (or sounds) for the player in a lane: enter, travel, splash, exit, disrupt. Without one, the `tl_ship_*` effect of the same name is used. |
| `tl_ship_enter`, `tl_ship_travel`, `tl_ship_splash`, `tl_ship_exit`, `tl_ship_disrupt` | id (`str`) | empty | The same for other ships. |
| `tl_ring_active` | id (`str`) | empty | Effect at the ring while a ship on the lane approaches it. |
| `tl_ring_shield`, `tl_ring_tube` | id (`str`) | empty | Effects of the shield and of the tube of the lane ring. |
| `tl_ring_active_start`, `tl_ring_active_loop`, `tl_ring_active_end` | id (`str`) | empty | Not used. |
| `secs_before_enter` | float | 1.0 | The ring plays the enter effect on a ship when the ship's time to the ring, distance divided by speed, falls below this many seconds. For the player's ship this applies only once it rides the lane ([TradeLaneRingRuntime.cpp](../../src/Freelancer/Client/Space/Effects/TradeLaneRingRuntime.cpp)). |
| `secs_before_exit` | float | 1.0 | The last ring of the lane plays the exit effects on a riding ship when its time to the ring falls below this many seconds. |
| `secs_before_splash` | float | 1.0 | A ring that has a next ring plays the splash effect on a riding ship when its time to the ring falls below this many seconds. |
| `activation_start` | float | 600 | Distance in metres between ship and ring at which the glow of the ring begins. The effect `tl_ring_active` gets the glow as its outer time, from 0 to 1. The stock effect does not use it. No effect in the original ([CB-205](../retail_bugs_fixed.md#cb-205)). |
| `activation_end` | float | 300 | Distance at which the glow is full. The larger of the two values is always the outer one. |
| `spin_max` | float | 50 | Spin speed of the ring joints in degrees per second, the start value and the upper limit ([CliTradeLaneEquipFX.cpp](../../src/Freelancer/Client/Space/Effects/CliTradeLaneEquipFX.cpp)). |
| `spin_accel` | float | 25 | Change of the ring spin speed in degrees per second squared. `CCliTradeLaneEquipFX::Update` lowers the speed towards 0 while the lane is disrupted and raises it back to `spin_max` otherwise. |

## 16. `[Munition]`, `[Mine]`, `[CounterMeasure]`

`[Mine]` and `[CounterMeasure]` use `CCliProjArchetype` and accept the first three keys; `[Munition]` (`CCliMunitionArchetype`) accepts all five.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `const_effect_delay` | float | 0 | Seconds after launch before `const_effect` starts. 0 starts it at once, and a negative value never starts it ([Munition.cpp](../../src/Freelancer/Client/Space/Objects/Munition.cpp)). |
| `const_effect` | id (`str`) | empty | `[Effect]` nickname of the effect that accompanies the projectile. |
| `one_shot_sound` | id (`str`) | empty | Sound played once when the projectile is launched. |
| `munition_hit_effect` (munition only) | id (`str`) | - | `[Effect]` nickname played on impact; repeatable, all are kept and one is chosen at random. |
| `HP_trail_parent` (munition only) | cstr | empty | Hardpoint on the guided munition's own model at which `const_effect` starts. A name the model lacks logs "Missing HP_trail_parent(%s)", and the effect then starts at a point taken from the mesh centroid (X, Y) and the mesh bounds (Z). |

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
