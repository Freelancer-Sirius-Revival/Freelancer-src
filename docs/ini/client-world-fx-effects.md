# Client visual effects, light animations, gate/jump effects and fuses

This page documents the client-side effect configuration files: the effect archive files named by `[Data] effects` (`[Effect]`, `[VisEffect]`, `[BeamSpear]`, `[BeamBolt]`, `[EffectType]`, `[EffectLOD]`), `fx\lightanim.ini`, the gate tunnel file (`[Data] gate_tunnels`), the jump effect file (`[Data] jump_effect`) and the fuse files (`[Data] fuses`) as the client reads them. The system-file, star, asteroid and nebula readers are in [client-world-fx.md](client-world-fx.md); the client-side keys of archetype records (which reference effects by nickname) are in [client-world-fx-archetypes.md](client-world-fx-archetypes.md).

**File location / how it is found.** All files are resolved against the data path (`GetFileSysPath(.., nullptr)`, see [freelancer-ini.md](freelancer-ini.md)). Which file is read comes from `freelancer.ini [Data]`:

| `[Data]` key | Read by | When |
|---|---|---|
| `effects` (repeatable) | `EffectArchLoadINI(path, false)` ([VisEffectArch.cpp:314](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L314)) via `LoadClientDataValue` ([DataConfigProgress.cpp:131](../../src/Freelancer/Client/Core/DataConfigProgress.cpp#L131)) | Client start-up, in the order the keys appear in `[Data]`. |
| `effect_shapes` | queued, loaded into the effect shape library (format in [client-ui-config.md](client-ui-config.md)) | End of engine initialisation; the shape names of gate tunnel layers are looked up there. |
| `gate_tunnels` | `CGateTunnel::LoadINI` ([GateTunnel.cpp:1034](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1034)); the value is captured by `DisplaySettings::LoadStartupConfig` ([Config.cpp:119](../../src/Freelancer/Client/Core/Config.cpp#L119)) | At every system load of the player (space entry), before the system file is read ([SpaceApp.cpp:867](../../src/Freelancer/Client/Space/SpaceApp.cpp#L867)). |
| `jump_effect` | `JumpEffectINILoad` ([JumpEffect.cpp:207](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L207)); value captured as above | Each time a system is entered, before the system file is read ([SpaceApp.cpp:768](../../src/Freelancer/Client/Space/SpaceApp.cpp#L768)). |
| `fuses` (repeatable) | queued by Common (`FuseDB::AddFuseINIFile`), loaded by `ClientFuseDB::LoadAll` ([ClientFuse.cpp:870](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L870)); the server reads the same files ([server.md](server.md)) | At every system load of the player (space entry), before the system file is read ([SpaceApp.cpp:863](../../src/Freelancer/Client/Space/SpaceApp.cpp#L863)). |
| (literal) `fx\lightanim.ini` | `LightAnimationLoad` ([GameLight.cpp:235](../../src/Freelancer/Client/Common/Graphics/GameLight.cpp#L235)) | At every system load of the player (space entry), before the system file is read ([SpaceApp.cpp:861](../../src/Freelancer/Client/Space/SpaceApp.cpp#L861)). |

A file that does not open is skipped silently by all of these loaders (no message). Header and key names are case-insensitive; the notation (`str`, `id`, `float`, ...) is the one explained in [client-world-fx.md](client-world-fx.md#notation).

## 1. Effect archive files (`[Data] effects`)

`EffectArchLoadINI` reads one file as a flat list of sections in file order and dispatches on the header; unknown headers are skipped. All references between sections are resolved **while the key is read**, so the target must already be loaded: an earlier section of the same file or an earlier `effects` file (and, for `snd_effect`, an earlier `sounds` file in `[Data]`). A `[VisEffect]` or beam therefore has to precede the `[Effect]` that names it.

| Header | Reader | Purpose |
|---|---|---|
| `[Effect]` | `LoadEffectSection` ([L188](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L188)) | An effect archetype: ties a visual effect, a sound and a light together under one nickname. This is the nickname that weapons, engines, explosions, fuses etc. refer to. |
| `[VisEffect]` | `VisEffectLoadSection` ([L254](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L254)) | A particle/alchemy visual effect and its texture libraries. |
| `[BeamSpear]`, `[BeamBolt]` | `LoadBeamSection` ([L151](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L151)) | Beam appearance (projectile streaks). |
| `[EffectType]` | `LoadEffectTypeSection` ([EffectTypes.cpp:148](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L148)) | Overrides built-in per-type parameters (priority, LOD, radius, ...). |
| `[EffectLOD]` | `LoadEffectLODSection` ([EffectTypes.cpp:245](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L245)) | Screen-size thresholds for the LOD classes. |

### 1.1 `[Effect]`

[EffectArch::ParseValue, VisEffectArch.cpp:400](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L400). The registry is keyed by `nickname`. A nickname that already exists logs "[Effect] nickname = %s value is not unique. Aborted second version." and the second section is discarded (the reload/merge path is never selected by the data loader). Unknown keys are ignored without a message. `nickname` has no special position, but an effect without one is registered under id 0.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `nickname` | id (`str`) | 0 | Registry key. | [L402](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L402) |
| `effect_type` | str (whole value), exact match | `EFT_NONE` (index 0) | One of the built-in type names in the table below, compared with a **case-sensitive** `strcmp`. An unknown name logs the error "unknown effect type" (plus an `INI_Reader` link message) and the effect is stored with the invalid index 47. When the type's `run_time` is negative, bit 0 of the effect's flags is set (cleared otherwise). | [L407](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L407) |
| `vis_effect` | str (whole value) | none | Nickname of an already loaded `[VisEffect]`. A miss logs "[Effect] %s couldn't find [VisEffect] %s." | [L437](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L437) |
| `vis_generic` | str (whole value) | none | Second `[VisEffect]`, the "generic" variant: it replaces `vis_effect` when the generic-effects performance level is above the type's `priority` but not above its `generic_priority` ([ParticleEffect.cpp:267](../../src/Freelancer/Client/Space/Effects/ParticleEffect.cpp#L267)). Same lookup and message as `vis_effect`. | [L451](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L451) |
| `vis_beam` | str (whole value) | none | Nickname of an already loaded `[BeamSpear]`/`[BeamBolt]`. A miss logs "[Effect] %s couldn't find [VisBeam] %s." | [L462](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L462) |
| `snd_effect` | id (`str`) | none | Sound archetype nickname. A miss logs "[Effect] %s couldn't find [Sound] %s." | [L473](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L473) |
| `lgt_effect` | str (whole value), max 31 chars | empty | Name of a light animation (`[LightAnim]` `name`, section 2) played with the effect. The name is looked up when the effect runs, not at load time ([ParticleEffect.cpp:905](../../src/Freelancer/Client/Space/Effects/ParticleEffect.cpp#L905)). | [L488](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L488) |
| `lgt_range_scale` | float | 1.0 | Scale of the light range. | [L505](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L505) |
| `lgt_time_scale` | float | 1.0 | Scale of the light animation time. | [L510](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L510) |
| `lgt_radius` | float | 0 | Light radius. | [L515](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L515) |
| `lgt_color` | byte x3 (`float[0..2]`) | `255, 255, 255` | Light RGB, 0..255 (low 8 bits of the truncated value). | [L520](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L520) |

Built-in effect type names (47; index = position in this list): `EFT_NONE`, `EFT_EXPLOSION_SMALL`, `EFT_EXPLOSION_MEDIUM`, `EFT_EXPLOSION_LARGE`, `EFT_EXPLOSION_DEBRIS`, `EFT_EXPLOSION_SHIP`, `EFT_EXPLOSION_MISSILE`, `EFT_EXPLOSION_MINE`, `EFT_MUZZLE_FLASH`, `EFT_MUZZLE_LARGE_FLASH`, `EFT_MISSILE_DRIVE`, `EFT_WEAPON_PROJ`, `EFT_WEAPON_LARGE_PROJ`, `EFT_WEAPON_IMPACT`, `EFT_WEAPON_LARGE_IMPACT`, `EFT_WEAPON_COUNTER_MEASURE`, `EFT_WEAPON_MINE`, `EFT_DAMAGE_HULL`, `EFT_DAMAGE_LARGE_SHIELD`, `EFT_DAMAGE_SHIELD`, `EFT_DAMAGE_CRUISE`, `EFT_DAMAGE_SMOKE`, `EFT_DAMAGE_LARGE_SMOKE`, `EFT_DEBRIS_TRAIL`, `EFT_ENGINE_CONTRAIL`, `EFT_ENGINE_TRAIL`, `EFT_ENGINE_LARGE_TRAIL`, `EFT_ENGINE_FIRE`, `EFT_ENGINE_LARGE_FIRE`, `EFT_ENGINE_THRUSTER`, `EFT_EQUIP_CLOAK`, `EFT_EQUIP_LARGE_CLOAK`, `EFT_EQUIP_ATTACHED`, `EFT_EQUIP_ATTACHED_LARGE`, `EFT_EQUIP_ATTACHED_INSANELY_LARGE`, `EFT_MISC_DUST`, `EFT_MOTION_DUST`, `EFT_JUMP_EFFECTS`, `EFT_JUMP_GATE_EFFECTS`, `EFT_LANE_ACTIVE`, `EFT_LANE_TUBE`, `EFT_LANE_SHIP`, `EFT_LANE_SHIP_TRAVEL`, `EFT_CUSTOM_EFFECTS`, `EFT_CODE_PROJ_EFFECT`, `EFT_TRACTORBEAM`, `EFT_FLASHLIGHT` ([EffectTypes.cpp:61](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L61)). The numeric defaults of each type live in that table, not in the data files.

Example (synthetic):

```ini
[Effect]
nickname = demo_muzzle
effect_type = EFT_MUZZLE_FLASH
vis_effect = demo_muzzle_vis
snd_effect = demo_muzzle_snd
lgt_effect = demo_flash_light
lgt_color = 255, 220, 160
lgt_radius = 12
```

### 1.2 `[VisEffect]`

[VisEffectLoadSection, L254](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L254). The section is keyed by its **first `nickname`**; keys before it are dropped. Entries are found case-insensitively and an existing entry is **modified, not replaced**: a second section with the same nickname overwrites scalar keys and appends further `textures`. Unknown keys are ignored.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `nickname` | str (whole value) | - | Entry key (case-insensitive). | [L261](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L261) |
| `effect_crc` | int (`atoi`) | 0 | Case-sensitive Alchemy hash of the effect name inside the ALE. [CreateAlchemyNodes](../../src/Freelancer/Client/Space/Effects/ParticleEffect.cpp#L185) uses the 32-bit pattern, including for negative INI values. | [L271](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L271) |
| `has_alpha` | bool | false | Effect uses alpha blending. | [L275](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L275) |
| `alchemy` | str (whole value), max 259 chars | empty | Path of the alchemy effect library (`.ale`) the effect comes from. | [L279](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L279) |
| `textures` | str (whole value) | - | One texture-library name per key; repeatable, the names are kept in order. Each is resolved when the effect is first loaded; one that cannot be loaded logs "[VisEffect] ...: Failed to load texture library: %s. Removing from txm list." and is dropped. | [L285](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L285), [L866](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L866) |

### 1.3 `[BeamSpear]` and `[BeamBolt]`

Both headers use [LoadBeamSection, L151](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L151); the header decides the kind (`BeamSpear` = 0, `BeamBolt` = 1). Keys before the first `nickname` are dropped; a nickname that already exists (case-insensitive) updates the existing entry. All numeric fields start at 1.0, the two texture modes at 0. When the section ends, the values are corrected: `tip_length` is raised to at least `core_width`; `tail_length` to at least `core_width` for a spear and at least `sec_core_width` for a bolt; `head_width` to at least `core_width`; `head_brightness` and `trail_brightness` are clamped to `0.01..1.0` ([L670](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L670)). Unknown keys are ignored.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `nickname` | str (whole value) | - | Entry key; referenced by `vis_beam` of `[Effect]`. | [L157](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L157) |
| `tip_color` | float x3 (0..255, /255) | `1, 1, 1` | Colour. | [L715](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L715) |
| `tail_color` | float x3 (/255) | `1, 1, 1` | Colour. | [L721](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L721) |
| `core_color` | float x3 (/255) | `1, 1, 1` | Colour. | [L727](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L727) |
| `sec_core_color` | float x3 (/255) | `1, 1, 1` | Colour. | [L733](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L733) |
| `outter_color` | float x3 (/255) | `1, 1, 1` | Colour (the key is spelled with two `t`). | [L739](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L739) |
| `sec_outter_color` | float x3 (/255) | `1, 1, 1` | Colour (two `t`). | [L745](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L745) |
| `tip_length` | float | 1.0 | Length; corrected as above. | [L751](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L751) |
| `tail_length` | float | 1.0 | Length; corrected as above. | [L756](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L756) |
| `core_length` | float | 1.0 | Length. | [L761](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L761) |
| `core_width` | float | 1.0 | Width; lower bound for `tip_length`, `tail_length` (spear) and `head_width`. | [L766](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L766) |
| `sec_core_width` | float | 1.0 | Width; lower bound for `tail_length` of a bolt. | [L771](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L771) |
| `head_brightness` | float | 1.0 | Clamped to `0.01..1.0`. | [L776](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L776) |
| `trail_brightness` | float | 1.0 | Clamped to `0.01..1.0`. | [L781](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L781) |
| `flash_size` | float | 1.0 | Size of the muzzle flash. | [L786](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L786) |
| `head_width` | float | 1.0 | Width of the head; corrected as above. | [L791](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L791) |
| `head_texture` | enum | mode 0 | Exactly `ball` selects mode 1; `star` or any other text selects mode 0 (case-sensitive). | [L796](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L796) |
| `trail_texture` | enum | mode 0 | Exactly `thin` selects mode 1; `wide` or any other text selects mode 0 (case-sensitive). | [L806](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L806) |

### 1.4 `[EffectType]`

[LoadEffectTypeSection, EffectTypes.cpp:148](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L148). Patches one row of the built-in type table. `nickname` selects the row (exact, case-sensitive match against the 47 names in section 1.1); an unknown name logs the warning "EffectTypes: unknown type" and the following keys **continue to modify the previous row** (or are ignored when there was none). Keys before the first valid `nickname` are ignored. This is the only reader on this page that reports an unknown key: it logs the error "EffectType (%s) has unknown parameter (%s)".

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `nickname` | str (whole value) | - | Type name (see 1.1). | [L158](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L158) |
| `priority` | float | per type | The effect is created in full detail while the generic-effects performance level (`generic_effect_perf` option) is at or below this value. | [L175](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L175) |
| `generic_priority` | float | per type | Upper level up to which the `vis_generic` variant is used instead (see `vis_generic`). | [L177](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L177) |
| `lod_type` | enum | per type | `EFT_LOD_TRAIL`, `EFT_LOD_WEAPON`, `EFT_LOD_SMALL`, `EFT_LOD_MEDIUM`, `EFT_LOD_LARGE` or `EFT_LOD_SMALL_DISTANT` (case-insensitive). `EFT_LOD_NONE` is not accepted; any other text leaves the value unchanged without a message. | [L179](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L179) |
| `radius` | float | per type | Effect radius, also used for the screen-size LOD computation. A negative value logs "effect type (%s) has negative radius" and is replaced by 1.0. | [L192](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L192) |
| `visibility` | enum | per type | `EXIST_OFFSCREEN` (case-insensitive) = the effect exists off screen; any other text = it does not. | [L205](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L205) |
| `update` | enum | per type | `UPDATE_OFFSCREEN` (case-insensitive) = updated off screen; any other text = not. | [L211](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L211) |
| `run_time` | float | per type | Run time in seconds; a negative value marks a continuous effect. | [L217](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L217) |
| `fps` | float | per type | Update rate. | [L219](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L219) |
| `pbubble` | float x2 | per type | Visibility distance bubble: the working distance is interpolated from the first value (full effects detail) to the second (lowest detail) by the effects performance setting. Far below near logs the warning "pbubble ranges backwards" but is kept. | [L221](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L221) |

### 1.5 `[EffectLOD]`

[LoadEffectLODSection, EffectTypes.cpp:245](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L245). The **first key must be `type`**; if it is missing the section is ignored without a message.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `type` | enum | - | `lod_type_trail`, `lod_type_weapon`, `lod_type_small`, `lod_type_medium`, `lod_type_large` or `lod_type_small_distant` (case-insensitive). Anything else logs "invalid LOD type (%s)" and drops the section. | [L249](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L249) |
| `max_lod_screen_size` | float | -1.0 | On-screen size (radius / distance, scaled by the camera) at and above which the effect is at full LOD blend 1.0. Between `min_lod_screen_size` and this value the blend rises linearly. | [L273](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L273) |
| `min_lod_screen_size` | float | -1.0 | On-screen size at which the LOD blend is 0. | [L275](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L275) |
| `min_screen_size` | float | -1.0 | On-screen size at or below which the effect is not drawn at all. | [L277](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L277) |

The `[EffectType]`/`[EffectLOD]` keys are also described by the chunk that owns `EffectTypes.cpp`; this table is verified against the same code.

## 2. Light animations: `fx\lightanim.ini`

[LightAnimationLoad, GameLight.cpp:235](../../src/Freelancer/Client/Common/Graphics/GameLight.cpp#L235). Each `[LightAnim]` section is one animation; other headers are skipped. Animations are looked up by name (case-insensitive) from the launcher key `light_anim` ([client-world-fx-archetypes.md](client-world-fx-archetypes.md)) and by `lgt_effect` of `[Effect]`. A section without frames is still registered.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `name` | str (whole value), max 31 chars | empty | Animation name. | [L250](../../src/Freelancer/Client/Common/Graphics/GameLight.cpp#L250) |
| `frame` | float, byte x3, float | - | `frame = <time>, <r>, <g>, <b>, <intensity>`. Repeatable; frames are kept in file order and the loader does not sort or check the times. `r`, `g`, `b` are 0..255 (low 8 bits of the truncated value). An `intensity` of 0 or less is replaced by 0.01. The last frame of the section is marked as the end. | [L263](../../src/Freelancer/Client/Common/Graphics/GameLight.cpp#L263) |

Example (synthetic):

```ini
[LightAnim]
name = demo_flash_light
frame = 0.0, 255, 240, 200, 1.0
frame = 0.15, 255, 120, 40, 0.6
frame = 0.4, 0, 0, 0, 0
```

## 3. Gate tunnels (`[Data] gate_tunnels`)

[CGateTunnel::LoadINI, GateTunnel.cpp:1034](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1034). Each `[gate_tunnel]` section creates a tunnel; the `[layer]` sections that follow (at most two) belong to the most recent tunnel. A tunnel is looked up by its `nickname` from `jump_tunnel` of a jump gate effect (section 4). Unknown keys are ignored. A `[layer]` before any `[gate_tunnel]` is not guarded (retail behaviour).

### 3.1 `[gate_tunnel]`

If `num_spline_control_points` is above 0 the random paths (radius, rotation, colour offsets, brightness) are generated once when the section ends.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `nickname` | id (`str`) | id of `default` | Tunnel key. | [L1049](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1049) |
| `write_depth_buffer` | float, tested for 0 | on | Exactly 0 turns depth writing off; anything else keeps it on. | [L1051](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1051) |
| `num_spline_control_points` | float, truncated to int | 11 | Number of random control points of the tunnel path. 0 or less skips path generation. | [L1056](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1056) |
| `x_range` | float | 0 | Control points are drawn from `-x_range/2 .. +x_range/2` sideways. | [L1058](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1058) |
| `y_range` | float | 0 | The same vertically. | [L1060](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1060) |
| `z_range` | float | 0 | Length: control point `i` lies at `-(i * z_range / count) - 5` along the axis. | [L1062](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1062) |
| `min_radius` | float | 50 | Lower bound of the random ring radius per control point. | [L1064](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1064) |
| `max_radius` | float | 50 | Upper bound. | [L1066](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1066) |
| `far_radius_factor` | float | 1.0 | The radius is blended towards `radius * factor` with distance. | [L1068](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1068) |
| `min_speed` | float | 3e-5 | Travel speed at time 0. | [L1070](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1070) |
| `max_speed` | float | 0.06 | Speed reached after `time_to_max_speed`. | [L1072](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1072) |
| `time_to_max_speed` | float | 8 | Seconds to accelerate from `min_speed` to `max_speed`. | [L1074](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1074) |
| `num_t_steps` | float | 200 | Subdivisions along the tunnel length. | [L1076](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1076) |
| `num_s_steps` | float | 12 | Segments around the circumference. | [L1078](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1078) |
| `min_rotation` | float | -pi | Lower bound of the random twist per control point (radians). | [L1080](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1080) |
| `max_rotation` | float | +pi | Upper bound. | [L1082](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1082) |
| `min_rgb` | int x3 (0..255, /255) | `0, 0, 0` | Lower bound of the random colour offset. Read with `get_value_int`. With `[Fixes] jump_tunnel_blue` of [decomp_extended.ini](decomp_extended.md) on (the default) the blue offset is sampled from the blue curve. Off, it is sampled from the red curve, as in the original, and the third value has no effect. | [L1084](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1084) |
| `max_rgb` | int x3 (0..255, /255) | `0, 0, 0` | Upper bound. | [L1095](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1095) |

### 3.2 `[layer]`

A third layer for the same tunnel logs "more than two layers specified in gate tunnel %s" and is skipped.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `color` | int x3 (0..255, /255) | `0.5, 0.5, 0.5` | Layer colour. | [L1149](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1149) |
| `near_alpha` | float | 1.0 | Alpha at the near end. | [L1159](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1159) |
| `far_alpha` | float | 0 | Alpha at the far end. | [L1161](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1161) |
| `radius_factor` | float | 1.0 | Multiplier of the tunnel radius for this layer. | [L1163](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1163) |
| `u_offset` | float | 0 | Initial texture U offset. | [L1165](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1165) |
| `v_offset` | float | 0 | Initial texture V offset. | [L1167](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1167) |
| `du` | float | 0.09 | Texture scroll per second in U. | [L1169](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1169) |
| `dv` | float | 0.07 | Texture scroll per second in V. | [L1171](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1171) |
| `v_scale` | float | 10 | Texture repeats along the tunnel length. | [L1173](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1173) |
| `texture` | str (whole value) | none | Shape name in the effect shape library (`[Data] effect_shapes`). A miss logs the library's warning and "Couldn't find Effect shape %s for the Gate Tunnel"; the layer then has no texture. | [L1175](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1175) |

Example (synthetic):

```ini
[gate_tunnel]
nickname = demo_tunnel
num_spline_control_points = 12
z_range = 800
min_radius = 40
max_radius = 60
min_rgb = 20, 20, 60
max_rgb = 80, 60, 160

[layer]
color = 200, 200, 255
texture = demo_tunnel_shape
```

## 4. Jump effects (`[Data] jump_effect`)

[JumpEffectINILoad, JumpEffect.cpp:207](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L207). Two section kinds. The descriptor is chosen at run time: a jump gate solar uses the `jump_effect` key of its `[Object]` ([client-world-fx.md](client-world-fx.md#18-object-client-half)) as the `nickname` of a `[JumpGateEffect]`; when the key is absent it uses the nickname `jump_effect_default`; a missing descriptor logs "Missing jump effect: %s" ([JumpEffect.cpp:107](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L107)).

### 4.1 `[JumpGateEffect]`

Up to five "glow rings" are created on the gate at timed moments. **State carries over between sections of the same file:** the record is not cleared between `[JumpGateEffect]` sections except for the nickname, the ring effect/hardpoint ids, `jump_tunnel_effect` and `jump_tunnel`; the three per-ring counters are never reset. A later section that omits a key therefore inherits the earlier section's value for it.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `nickname` | id (`str`) | empty | Descriptor key. | [L246](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L246) |
| `glow_ring_effect` | up to five ids (`str[0..4]`) | empty | `[Effect]` nicknames of the rings. Every non-empty parameter `i` raises the effect count to `i + 1`. | [L250](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L250) |
| `glow_ring_hp` | up to five names (`str[0..4]`) | empty | Hardpoint of the gate that each ring is attached to. | [L263](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L263) |
| `glow_create_time` | up to five floats | 0 | Seconds after the start at which each ring is created. | [L275](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L275) |
| `jump_out_time` | float | 0 | Duration (seconds) of the jump-out phase. | [L287](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L287) |
| `jump_out_tunnel_time` | float | 0 | Duration (seconds) of the jump-out tunnel phase (the screen fades during the remaining time). | [L291](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L291) |
| `jump_in_tunnel_time` | float | 0 | Duration (seconds) of the jump-in tunnel phase. | [L295](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L295) |
| `jump_in_time` | float | 0 | Duration (seconds) of the arrival phase. | [L299](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L299) |
| `kill_time_before_done` | float | 0 | Seconds before the end of the arrival phase (`jump_in_time`) at which the arrival effects are stopped. | [L303](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L303) |
| `jump_tunnel_effect` | id (`str`) | empty | `[Effect]` nickname of the tunnel particle effect. | [L307](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L307) |
| `jump_tunnel` | id (`str`) | empty | Nickname of a `[gate_tunnel]` (section 3) shown to the player during the jump. A miss logs "gate tunnel '%s' not found." | [L311](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L311) |
| `jump_ambient` | byte x3 | `0, 0, 0` | Ambient RGB during the jump (low 8 bits of the truncated value). | [L315](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L315) |
| `jump_background_color` | byte x3 | `0, 0, 0` | Background RGB during the jump. | [L324](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L324) |

The ring count of a descriptor is the smallest of the three counters (effects, hardpoints, create times). Any other key logs the warning "UNKNOWN jumpeffect parameter". The per-key defaults above are zero in the decomp; in the first section retail leaves them uninitialised.

### 4.2 `[JumpShipEffect]`

Each section replaces the previous one (the descriptor is rebuilt), so the **last** `[JumpShipEffect]` section wins. If the file has none, a default with empty ids is created at first use and the warning "no JumpShipEffectDesc was loaded, creating a default" is logged. Any other key logs "UNKNOWN jump ship effect parameter".

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `jump_out_effect` | id (`str`) | empty | `[Effect]` nickname played on a ship that jumps out. | [L360](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L360) |
| `jump_in_effect` | id (`str`) | empty | Played on a ship that arrives. | [L364](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L364) |
| `jump_done_effect_player` | id (`str`) | empty | Played when the player's jump finishes. | [L368](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L368) |
| `jump_done_effect_nonplayer` | id (`str`) | empty | Played when a non-player ship's jump finishes. | [L372](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L372) |

Example (synthetic):

```ini
[JumpGateEffect]
nickname = jump_effect_default
glow_ring_effect = demo_ring_a, demo_ring_b
glow_ring_hp = HpRing01, HpRing02
glow_create_time = 0.0, 1.5
jump_tunnel = demo_tunnel
jump_ambient = 40, 60, 120

[JumpShipEffect]
jump_out_effect = demo_jump_out
jump_in_effect = demo_jump_in
```

## 5. Client fuses (`[Data] fuses`)

A fuse is a timed script that attaches effects, explosions and impulses to an object when it burns (for example when a ship is dying). The same files are read by the server for its own actions ([server.md](server.md)); the client recognises only the action sections below and silently skips every other header. The database is keyed by the fuse `name` id; a fuse whose name already exists is ignored (the first one wins).

File layout: a `[fuse]` section starts a fuse; every following section up to the next `[fuse]` is an action of that fuse ([CClientFuse::Read, ClientFuse.cpp:89](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L89), [ClientFuseDB::LoadFile, L878](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L878)). Actions are kept sorted by their trigger time `at_t`.

### 5.1 `[fuse]` and keys common to all actions

These are implemented in Common ([Fuse.cpp:260](../../src/Game/Common/Archetypes/Fuse.cpp#L260), [:179](../../src/Game/Common/Archetypes/Fuse.cpp#L179)) and shared with the server; see [world-data.md](world-data.md).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `name` (`[fuse]`) | id (`str`) | empty | Fuse nickname (key of the database). | [Fuse.cpp:270](../../src/Game/Common/Archetypes/Fuse.cpp#L270) |
| `lifetime` (`[fuse]`) | float | -1 | Duration in seconds; the burn progress advances by `dt / lifetime`. Not validated. | [Fuse.cpp:272](../../src/Game/Common/Archetypes/Fuse.cpp#L272) |
| `death_fuse` (`[fuse]`) | bool | false | The fuse is a death fuse. | [Fuse.cpp:274](../../src/Game/Common/Archetypes/Fuse.cpp#L274) |
| `at_t` (every action) | float, optional second float | 0 | Trigger time. With a second value the time is a random choice in the range `[first, second]`. Handled before the action's own keys. | [Fuse.cpp:183](../../src/Game/Common/Archetypes/Fuse.cpp#L183) |

### 5.2 `[start_explosion]`

[CStartExplosionAction::Read, L183](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L183). The action starts only an explosion archetype whose `process` is `none`.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `explosion` | id (`str`) | empty | Nickname of an `[Explosion]` archetype ([archetypes-and-equipment.md](archetypes-and-equipment.md)); looked up when the fuse is loaded and again when it triggers. | [L189](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L189) |
| `hardpoint` | cstr | empty | Hardpoint of the host where the explosion is placed. If it is not found nothing starts. | [L193](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L193) |
| `pos_offset` | float x3 | `0, 0, 0` | Offset, rotated by the hardpoint orientation. | [L197](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L197) |

### 5.3 `[start_cam_particles]`

[L299](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L299): starts a particle effect fixed to the camera.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `effect` | id (`str`) | empty | `[Effect]` nickname (section 1.1). An empty value starts nothing. | [L305](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L305) |

### 5.4 `[start_effect]`

[L399](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L399). `pos_offset` and `ori_offset` apply to the **most recent** `hardpoint` key; before any `hardpoint` they are ignored and log "StartEffectAction::Read() pos_offset precedes any hardpoint.  Ignored." (and the same text for `ori_offset`). At trigger time one hardpoint of the list is tried starting from a random index and the first one that exists is used; the name `ROOT` (case-insensitive) means the host's own origin. Without any `hardpoint` key the effect starts at the host's origin.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `effect` | id (`str`) | empty | `[Effect]` nickname. | [L405](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L405) |
| `attached` | bool | false | `true`: the effect follows the host; `false`: it is placed in the world once and moves with the host's velocity. | [L409](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L409) |
| `hardpoint` | cstr | - | Adds a hardpoint candidate (repeatable). | [L413](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L413) |
| `pos_offset` | float x3 | `0, 0, 0` | Offset of the last hardpoint, rotated by the hardpoint orientation. | [L423](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L423) |
| `ori_offset` | float x3 (degrees) | identity | Orientation of the last hardpoint entry. Value 2 is applied first as a rotation about the Y axis, then value 0 rotates matrix rows 1 and 2, then value 1 rows 0 and 1. Not validated. | [L438](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L438) |

### 5.5 `[impulse]`

[L649](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L649): pushes nearby objects away from a point of the host. Nothing happens unless both `radius` and `force` are above 0.0001.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `hardpoint` | cstr | empty | Hardpoint of the host that is the centre of the push. | [L655](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L655) |
| `force` | float | 0 | Strength at the centre; falls off linearly to 0 at `radius`. | [L659](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L659) |
| `radius` | float | 0 | Reach of the push. | [L663](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L663) |
| `pos_offset` | float x3 | `0, 0, 0` | Offset from the hardpoint (applied with the transposed hardpoint orientation). | [L667](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L667) |

### 5.6 `[ignite_fuse]`

[L789](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L789): starts another fuse.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `fuse` | id (`str`) | empty | Name of another fuse of the client database; it is loaded together with this one. | [L795](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L795) |

Example (synthetic):

```ini
[fuse]
name = demo_death_fuse
lifetime = 4
death_fuse = true

[start_explosion]
at_t = 0.0
explosion = demo_ship_blast
hardpoint = HpEngine01

[start_effect]
at_t = 0.5, 1.5
effect = demo_smoke
attached = true
hardpoint = HpEngine01
pos_offset = 0, 0, -1
```
