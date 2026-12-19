# Client visual effects, light animations, gate/jump effects and fuses

This page documents the client effect files: effect archetypes (`[Effect]`, `[VisEffect]`, beams), light animations in `fx\lightanim.ini`, gate tunnels, jump effects and client fuses. [Archetypes](client-world-fx-archetypes.md) and fuses reference effects by their `[Effect]` nickname. See [system visuals](client-world-fx.md) for stars, asteroids and nebulae.

**File locations.** The `[Data]` section of [freelancer.ini](freelancer-ini.md) lists the effect files. `GetFileSysPath(.., nullptr)` resolves each path relative to the data folder.

| `[Data]` key | Read by | When |
|---|---|---|
| `effects` (repeatable) | `EffectArchLoadINI(path, false)` ([VisEffectArch.cpp:313](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L313)) via `LoadClientDataValue` ([DataConfigProgress.cpp:131](../../src/Freelancer/Client/Core/DataConfigProgress.cpp#L131)) | Client startup, in the order the keys appear in `[Data]`. |
| `effect_shapes` | queued, loaded into the effect shape library (format in [client-audio-misc.md](client-audio-misc.md#5-shape-databases-texture-and-shape)) | End of engine initialisation; the shape names of gate tunnel layers are looked up there. |
| `gate_tunnels` | `CGateTunnel::LoadINI` ([GateTunnel.cpp:1018](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1018)); the value is captured by `DisplaySettings::LoadStartupConfig` ([Config.cpp:120](../../src/Freelancer/Client/Core/Config.cpp#L120)) | At every system load of the player (space entry), before the system file is read ([SpaceApp.cpp:855](../../src/Freelancer/Client/Space/SpaceApp.cpp#L855)). |
| `jump_effect` | `JumpEffectINILoad` ([JumpEffect.cpp:206](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L206)); value captured as above | Each time a system is entered, before the system file is read ([SpaceApp.cpp:755](../../src/Freelancer/Client/Space/SpaceApp.cpp#L755)). |
| `fuses` (repeatable) | queued by Common (`FuseDB::AddFuseINIFile`), loaded by `ClientFuseDB::LoadAll` ([ClientFuse.cpp:876](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L876)); the server reads the same files ([server.md](server.md)) | At every system load of the player (space entry), before the system file is read ([SpaceApp.cpp:851](../../src/Freelancer/Client/Space/SpaceApp.cpp#L851)). |
| (literal) `fx\lightanim.ini` | `LightAnimationLoad` ([GameLight.cpp:237](../../src/Freelancer/Client/Common/Graphics/GameLight.cpp#L237)) | At every system load of the player (space entry), before the system file is read ([SpaceApp.cpp:849](../../src/Freelancer/Client/Space/SpaceApp.cpp#L849)). |

The loaders silently skip files they cannot open. See [value types](client-world-fx.md#notation) for `str`, `id` and `float`.

## 1. Effect archive files (`[Data] effects`)

**Define visuals before referencing them.** `EffectArchLoadINI` reads sections in file order and skips unknown headers. Put each `[VisEffect]` or beam before the `[Effect]` that references it, either in the same file or in an earlier `effects` file. For `snd_effect`, list the corresponding `sounds` file first in `[Data]`. The client looks up `lgt_effect` when the effect runs.

| Header | Reader | Purpose |
|---|---|---|
| `[Effect]` | `LoadEffectSection` ([L186](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L186)) | An effect archetype: one nickname for a visual effect, a sound and a light animation, referenced by weapons, engines, explosions and fuses. |
| `[VisEffect]` | `VisEffectLoadSection` ([L252](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L252)) | A particle/alchemy visual effect and its texture libraries. |
| `[BeamSpear]`, `[BeamBolt]` | `LoadBeamSection` ([L149](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L149)) | Beam appearance (projectile streaks). |
| `[EffectType]` | `LoadEffectTypeSection` ([EffectTypes.cpp:149](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L149)) | Overrides built-in per-type parameters (priority, LOD, radius, ...). |
| `[EffectLOD]` | `LoadEffectLODSection` ([EffectTypes.cpp:245](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L245)) | Screen-size thresholds for the LOD classes. |

### 1.1 `[Effect]`

[EffectArch::ParseValue, VisEffectArch.cpp:399](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L399). The registry is keyed by `nickname`. A nickname that already exists logs "[Effect] nickname = %s value is not unique. Aborted second version." and the second section is discarded (the reload/merge path is never selected by the data loader). Unknown keys are ignored without a message. `nickname` has no special position, but an effect without one is registered under id 0.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `nickname` | id (`str`) | 0 | Registry key. | [L401](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L401) |
| `effect_type` | str (whole value), exact match | `EFT_NONE` (index 0) | One of the built-in type names in the table below, compared with a **case-sensitive** `strcmp`. An unknown name logs the error "unknown effect type" (plus an `INIReader` link message) and the effect is stored with the invalid index 47. When the type's `run_time` is negative, bit 0 of the effect's flags is set (cleared otherwise). | [L406](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L406) |
| `vis_effect` | str (whole value) | none | Nickname of an already loaded `[VisEffect]`. A miss logs "[Effect] %s couldn't find [VisEffect] %s." | [L436](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L436) |
| `vis_generic` | str (whole value) | none | Second `[VisEffect]`, the "generic" variant: it replaces `vis_effect` when the generic-effects performance level is above the type's `priority` but not above its `generic_priority` ([ParticleEffect.cpp:269](../../src/Freelancer/Client/Space/Effects/ParticleEffect.cpp#L269)). Same lookup and message as `vis_effect`. | [L450](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L450) |
| `vis_beam` | str (whole value) | none | Nickname of an already loaded `[BeamSpear]`/`[BeamBolt]`. A miss logs "[Effect] %s couldn't find [VisBeam] %s." | [L461](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L461) |
| `snd_effect` | id (`str`) | none | Sound archetype nickname. A miss logs "[Effect] %s couldn't find [Sound] %s." | [L472](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L472) |
| `lgt_effect` | str (whole value), max 31 chars | empty | Name of a light animation (`[LightAnim]` `name`, section 2) played with the effect. The name is looked up when the effect runs, not at load time ([ParticleEffect.cpp:889](../../src/Freelancer/Client/Space/Effects/ParticleEffect.cpp#L889)). | [L487](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L487) |
| `lgt_range_scale` | float | 1.0 | Multiplier of the `intensity` of each `lgt_effect` frame. While the animation runs, the light range in metres is `intensity * lgt_range_scale * lgt_radius` ([GameLight.cpp:426](../../src/Freelancer/Client/Common/Graphics/GameLight.cpp#L426)). | [L504](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L504) |
| `lgt_time_scale` | float | 1.0 | Multiplier of the `time` of each `lgt_effect` frame, so values above 1 play the animation slower ([GameLight.cpp:336](../../src/Freelancer/Client/Common/Graphics/GameLight.cpp#L336)). | [L509](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L509) |
| `lgt_radius` | float | 0 | Range in metres of the point light that the effect creates. The client creates the light only when the value is above 0, so `lgt_effect` and `lgt_color` need it ([ParticleEffect.cpp:844](../../src/Freelancer/Client/Space/Effects/ParticleEffect.cpp#L844)). | [L514](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L514) |
| `lgt_color` | byte x3 (`float[0..2]`) | `255, 255, 255` | Colour of the point light, 0..255 (low 8 bits of the truncated value). The frames of `lgt_effect` replace it while the animation runs ([GameLight.cpp:422](../../src/Freelancer/Client/Common/Graphics/GameLight.cpp#L422)). | [L519](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L519) |

The [built-in effect types](client-audio-misc.md#43-built-in-effect-types) appear in [index order](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L61), starting with `EFT_NONE` at index 0.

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

[VisEffectLoadSection, L252](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L252). The section is keyed by its **first `nickname`**; keys before it are dropped. Entries are found case-insensitively and an existing entry is **modified, not replaced**: a second section with the same nickname overwrites scalar keys and appends further `textures`. Unknown keys are ignored.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `nickname` | str (whole value) | - | Entry key (case-insensitive). | [L259](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L259) |
| `effect_crc` | int (`atoi`) | 0 | Case-sensitive Alchemy hash of the effect name inside the ALE. [CreateAlchemyNodes](../../src/Freelancer/Client/Space/Effects/ParticleEffect.cpp#L186) uses the 32-bit pattern, including for negative INI values. | [L269](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L269) |
| `has_alpha` | bool | false | Read and stored; no code uses it. | [L273](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L273) |
| `alchemy` | str (whole value), max 259 chars | empty | Path of the alchemy effect library (`.ale`) that contains the effect. | [L277](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L277) |
| `textures` | str (whole value) | - | One texture-library name per key; repeatable, the names are kept in order. Each is resolved when the effect is first loaded; one that cannot be loaded logs "[VisEffect] ...: Failed to load texture library: %s. Removing from txm list." and is dropped. | [L283](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L283), [L861](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L861) |

### 1.3 `[BeamSpear]` and `[BeamBolt]`

Both headers use [LoadBeamSection, L149](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L149); the header decides the kind (`BeamSpear` = 0, `BeamBolt` = 1). Keys before the first `nickname` are dropped; a nickname that already exists (case-insensitive) updates the existing entry. All numeric fields start at 1.0, the two texture modes at 0. When the section ends, the values are corrected: `tip_length` is raised to at least `core_width`; `tail_length` to at least `core_width` for a spear and at least `sec_core_width` for a bolt; `head_width` to at least `core_width`; `head_brightness` and `trail_brightness` are clamped to `0.01..1.0` ([L669](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L669)). Unknown keys are ignored.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `nickname` | str (whole value) | - | Entry key; referenced by `vis_beam` of `[Effect]`. | [L155](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L155) |
| `tip_color` | float x3 (0..255, /255) | `1, 1, 1` | Colour of the front point of the trail, `tip_length` ahead of the projectile, scaled by `trail_brightness` ([BeamEffect.cpp:477](../../src/Freelancer/Client/Space/Effects/BeamEffect.cpp#L477)). | [L710](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L710) |
| `tail_color` | float x3 (/255) | `1, 1, 1` | Colour of the rear point of the trail, at the end of `tail_length`, scaled by `trail_brightness`. | [L716](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L716) |
| `core_color` | float x3 (/255) | `1, 1, 1` | Colour at the projectile position, the centre of the head and of the trail. The head scales it by `head_brightness`, the trail by `trail_brightness`. | [L722](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L722) |
| `sec_core_color` | float x3 (/255) | `1, 1, 1` | Bolt only: colour of the trail axis at the rear end of the core section, `core_length` behind the projectile, scaled by `trail_brightness` ([BeamEffect.cpp:723](../../src/Freelancer/Client/Space/Effects/BeamEffect.cpp#L723)). | [L728](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L728) |
| `outter_color` | float x3 (/255) | `1, 1, 1` | Colour of the outer edges at the projectile position: the four corners of the head (scaled by `head_brightness`) and the sides of the trail (scaled by `trail_brightness`). The key is spelled with two `t`. | [L734](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L734) |
| `sec_outter_color` | float x3 (/255) | `1, 1, 1` | Bolt only: colour of the trail sides at the rear end of the core section, scaled by `trail_brightness` (two `t`). | [L740](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L740) |
| `tip_length` | float | 1.0 | Distance in metres from the projectile position to the front point of the trail, along the flight direction. While the beam extends after the shot, the distance grows from `core_width` to this value ([BeamEffect.cpp:355](../../src/Freelancer/Client/Space/Effects/BeamEffect.cpp#L355)). Corrected as above. | [L746](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L746) |
| `tail_length` | float | 1.0 | Distance in metres to the rear point of the trail, measured from the projectile position for a spear and from the rear end of the core section for a bolt. It grows from `core_width` during the extension like `tip_length`. Corrected as above. | [L751](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L751) |
| `core_length` | float | 1.0 | Bolt: length in metres of the trail section of constant width `core_width` behind the projectile ([BeamEffect.cpp:583](../../src/Freelancer/Client/Space/Effects/BeamEffect.cpp#L583)). Both kinds: the beam reaches full length `(core_length + tail_length + 7.5) / speed` seconds after the shot, with the munition speed in m/s (`CBeamEffect::SetProgressFromSpeed`, [BeamEffect.cpp:780](../../src/Freelancer/Client/Space/Effects/BeamEffect.cpp#L780)). | [L756](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L756) |
| `core_width` | float | 1.0 | Radius in metres of the trail at the projectile position: the two crossed trail planes reach this far from the axis on each side. Lower bound for `tip_length`, `tail_length` (spear) and `head_width`. | [L761](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L761) |
| `sec_core_width` | float | 1.0 | Only the end-of-section correction reads it: it raises `tail_length` of a bolt to at least this value. The draw code does not read it. | [L766](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L766) |
| `head_brightness` | float | 1.0 | Multiplier of the head colours (`core_color` at the centre, `outter_color` at the corners), clamped to `0.01..1.0`. | [L771](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L771) |
| `trail_brightness` | float | 1.0 | Multiplier of all trail colours, clamped to `0.01..1.0`. | [L776](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L776) |
| `flash_size` | float | 1.0 | Trail radius in metres that replaces `core_width` while the beam is drawn at extension 0 (its first frame, or after a hit). It applies to the player's own shots when the first-person camera is not active ([BeamEffect.cpp:344](../../src/Freelancer/Client/Space/Effects/BeamEffect.cpp#L344)). | [L781](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L781) |
| `head_width` | float | 1.0 | Radius in metres of the head, a cross perpendicular to the flight direction at the projectile position, raised to at least the trail radius when drawn. Corrected as above. | [L786](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L786) |
| `head_texture` | enum | mode 0 | Exactly `ball` selects mode 1; `star` or any other text selects mode 0 (case-sensitive). Mode 1 draws the head from the region U 0.5..1, V 0..0.5 of the `code_beam` texture, mode 0 from U 0.5..1, V 0.5..1 ([BeamEffect.cpp:409](../../src/Freelancer/Client/Space/Effects/BeamEffect.cpp#L409)). | [L791](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L791) |
| `trail_texture` | enum | mode 0 | Exactly `thin` selects mode 1; `wide` or any other text selects mode 0 (case-sensitive). Mode 1 draws the trail from the region U 0..0.25, V 0..0.45 of `code_beam`, mode 0 from U 0..0.25, V 0.55..1. | [L801](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L801) |

### 1.4 `[EffectType]` and `[EffectLOD]`

`EffectArchLoadINI` also dispatches `[EffectType]` (`LoadEffectTypeSection`, [EffectTypes.cpp:149](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L149)) and `[EffectLOD]` (`LoadEffectLODSection`, [EffectTypes.cpp:245](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L245)) from `[Data] effects` files. See [client-audio-misc.md](client-audio-misc.md#4-effect-types-and-lod-effecttype-effectlod) for both key tables and the built-in 47-row type table.

## 2. Light animations: `fx\lightanim.ini`

[LightAnimationLoad, GameLight.cpp:237](../../src/Freelancer/Client/Common/Graphics/GameLight.cpp#L237). Each `[LightAnim]` section is one animation; other headers are skipped. Animations are looked up by name (case-insensitive) from the launcher key `light_anim` ([client-world-fx-archetypes.md](client-world-fx-archetypes.md)) and by `lgt_effect` of `[Effect]`. A section without frames is still registered.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `name` | str (whole value), max 31 chars | empty | Animation name. | [L252](../../src/Freelancer/Client/Common/Graphics/GameLight.cpp#L252) |
| `frame` | float, byte x3, float | - | `frame = <time>, <r>, <g>, <b>, <intensity>`. Repeatable; frames are kept in file order and the loader does not sort or check the times. `r`, `g`, `b` are 0..255 (low 8 bits of the truncated value). An `intensity` of 0 or less is replaced by 0.01. The last frame of the section is marked as the end. | [L265](../../src/Freelancer/Client/Common/Graphics/GameLight.cpp#L265) |

Example (synthetic):

```ini
[LightAnim]
name = demo_flash_light
frame = 0.0, 255, 240, 200, 1.0
frame = 0.15, 255, 120, 40, 0.6
frame = 0.4, 0, 0, 0, 0
```

## 3. Gate tunnels (`[Data] gate_tunnels`)

Define each `[gate_tunnel]` before its `[layer]` sections. [`CGateTunnel::LoadINI`](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1018) attaches up to two layers to the most recent tunnel. Set `jump_tunnel` in the [jump gate effect](#41-jumpgateeffect) to the tunnel nickname.

### 3.1 `[gate_tunnel]`

If `num_spline_control_points` is above 0 the random paths (radius, rotation, colour offsets, brightness) are generated once when the section ends.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `nickname` | id (`str`) | id of `default` | Tunnel key. | [L1033](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1033) |
| `write_depth_buffer` | float, tested for 0 | on | Exactly 0 turns depth writing off; anything else keeps it on. | [L1035](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1035) |
| `num_spline_control_points` | float, truncated to int | 11 | Number of random control points of the tunnel path. 0 or less skips path generation. | [L1040](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1040) |
| `x_range` | float | 0 | Control points are drawn from `-x_range/2 .. +x_range/2` sideways. | [L1042](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1042) |
| `y_range` | float | 0 | The same vertically. | [L1044](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1044) |
| `z_range` | float | 0 | Length: control point `i` lies at `-(i * z_range / count) - 5` along the axis. | [L1046](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1046) |
| `min_radius` | float | 50 | Lower bound of the random ring radius per control point. | [L1048](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1048) |
| `max_radius` | float | 50 | Upper bound. | [L1050](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1050) |
| `far_radius_factor` | float | 1.0 | The radius is blended towards `radius * factor` with distance. | [L1052](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1052) |
| `min_speed` | float | 3e-5 | Travel speed at time 0. | [L1054](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1054) |
| `max_speed` | float | 0.06 | Speed reached after `time_to_max_speed`. | [L1056](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1056) |
| `time_to_max_speed` | float | 8 | Seconds to accelerate from `min_speed` to `max_speed`. | [L1058](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1058) |
| `num_t_steps` | float | 200 | Subdivisions along the tunnel length. | [L1060](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1060) |
| `num_s_steps` | float | 12 | Segments around the circumference. | [L1062](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1062) |
| `min_rotation` | float | -pi | Lower bound of the random twist per control point (radians). | [L1064](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1064) |
| `max_rotation` | float | +pi | Upper bound. | [L1066](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1066) |
| `min_rgb` | int x3 (0..255, /255) | `0, 0, 0` | Lower bound of the random colour offset. Read with `GetValueInt`. The blue offset is sampled from the blue curve (the original mistakenly sampled the red curve for blue as well; see CB-016 in [retail_bugs_fixed.md](../retail_bugs_fixed.md)). | [L1068](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1068) |
| `max_rgb` | int x3 (0..255, /255) | `0, 0, 0` | Upper bound. | [L1079](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1079) |

### 3.2 `[layer]`

A third layer for the same tunnel logs "more than two layers specified in gate tunnel %s" and is skipped.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `color` | int x3 (0..255, /255) | `0.5, 0.5, 0.5` | Base colour of the layer. `CGateTunnel` adds the tunnel's random `min_rgb`..`max_rgb` offset and multiplies the sum by a random brightness of 0.5..1 per control point ([L895](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L895)). | [L1133](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1133) |
| `near_alpha` | float | 1.0 | Alpha at the near end of the drawn tunnel. The alpha is interpolated to `far_alpha` along the tunnel and then cubed ([L880](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L880)). | [L1143](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1143) |
| `far_alpha` | float | 0 | Alpha at the far end of the drawn tunnel, cubed like `near_alpha`. | [L1145](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1145) |
| `radius_factor` | float | 1.0 | Multiplier of the tunnel radius for this layer. | [L1147](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1147) |
| `u_offset` | float | 0 | Initial texture U offset. | [L1149](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1149) |
| `v_offset` | float | 0 | Initial texture V offset. | [L1151](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1151) |
| `du` | float | 0.09 | Texture scroll per second in U. | [L1153](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1153) |
| `dv` | float | 0.07 | Texture scroll per second in V. | [L1155](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1155) |
| `v_scale` | float | 10 | Texture repeats along the tunnel length. | [L1157](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1157) |
| `texture` | str (whole value) | none | Shape name in the effect shape library (`[Data] effect_shapes`). A miss logs the library's warning and "Couldn't find Effect shape %s for the Gate Tunnel"; the layer then has no texture. | [L1159](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp#L1159) |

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

A jump gate selects its [`JumpGateEffect`](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L206) by the `jump_effect` nickname in its [system object](client-world-fx.md#18-object-client-half). If the key is absent the gate uses `jump_effect_default`. A failed lookup logs [`Missing jump effect: %s`](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L107).

### 4.1 `[JumpGateEffect]`

A descriptor has up to five glow rings, each created at its own time. `JumpEffectINILoad` keeps one record for all sections of the file and clears only the nickname, the ring effects and hardpoints, `jump_tunnel_effect` and `jump_tunnel` at each `[JumpGateEffect]`, so a section that omits any other key, including the three ring counters, keeps the previous section's value.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `nickname` | id (`str`) | empty | Descriptor key. | [L245](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L245) |
| `glow_ring_effect` | up to five ids (`str[0..4]`) | empty | `[Effect]` nicknames of the rings. Every non-empty parameter `i` raises the effect count to `i + 1`. | [L249](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L249) |
| `glow_ring_hp` | up to five names (`str[0..4]`) | empty | Hardpoint of the gate that each ring is attached to. | [L262](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L262) |
| `glow_create_time` | up to five floats | 0 | Seconds after the start at which each ring is created. | [L274](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L274) |
| `jump_out_time` | float | 0 | Duration (seconds) of the jump-out phase. | [L286](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L286) |
| `jump_out_tunnel_time` | float | 0 | Duration (seconds) of the jump-out tunnel phase (the screen fades during the remaining time). | [L290](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L290) |
| `jump_in_tunnel_time` | float | 0 | Duration (seconds) of the jump-in tunnel phase. | [L294](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L294) |
| `jump_in_time` | float | 0 | Duration (seconds) of the arrival phase. | [L298](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L298) |
| `kill_time_before_done` | float | 0 | Seconds before the end of the arrival phase (`jump_in_time`) at which the arrival effects are stopped. | [L302](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L302) |
| `jump_tunnel_effect` | id (`str`) | empty | `[Effect]` nickname of the tunnel particle effect. | [L306](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L306) |
| `jump_tunnel` | id (`str`) | empty | Nickname of a `[gate_tunnel]` (section 3) shown to the player during the jump. A miss logs "gate tunnel '%s' not found." | [L310](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L310) |
| `jump_ambient` | byte x3 | `0, 0, 0` | Ambient RGB during the jump (low 8 bits of the truncated value). | [L314](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L314) |
| `jump_background_color` | byte x3 | `0, 0, 0` | Background RGB during the jump. | [L323](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L323) |

The ring count of a descriptor is the smallest of the three counters (effects, hardpoints, create times). Any other key logs the warning "UNKNOWN jumpeffect parameter". The per-key defaults above are zero in the decomp. In the first section the original leaves them uninitialised.

### 4.2 `[JumpShipEffect]`

Each section replaces the previous one (the descriptor is rebuilt), so the **last** `[JumpShipEffect]` section wins. If the file has none, a default with empty ids is created at first use and the warning "no JumpShipEffectDesc was loaded, creating a default" is logged. Any other key logs "UNKNOWN jump ship effect parameter".

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `jump_out_effect` | id (`str`) | empty | `[Effect]` nickname played on a ship that jumps out. | [L359](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L359) |
| `jump_in_effect` | id (`str`) | empty | Played on a ship that arrives. | [L363](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L363) |
| `jump_done_effect_player` | id (`str`) | empty | Played when the player's jump finishes. | [L367](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L367) |
| `jump_done_effect_nonplayer` | id (`str`) | empty | Played when a non-player ship's jump finishes. | [L371](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp#L371) |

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

A fuse schedules effects, explosions and impulses on an object. The [server](server.md) reads its own actions from the same file. The client skips unrecognised actions and keeps only the first fuse for each `name` ID.

Each `[fuse]` owns the action sections up to the next `[fuse]` ([CClientFuse::Read, ClientFuse.cpp:90](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L90), [ClientFuseDB::LoadFile, L884](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L884)). Actions are kept sorted by their trigger time `at_t`.

### 5.1 `[fuse]` and keys common to all actions

These are implemented in Common ([Fuse.cpp:261](../../src/Game/Common/Archetypes/Fuse.cpp#L261), [L180](../../src/Game/Common/Archetypes/Fuse.cpp#L180)) and shared with the server; see [world-data.md](world-data.md).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `name` (`[fuse]`) | id (`str`) | empty | Fuse nickname (key of the database). | [Fuse.cpp:271](../../src/Game/Common/Archetypes/Fuse.cpp#L271) |
| `lifetime` (`[fuse]`) | float | -1 | Duration in seconds; the burn progress advances by `dt / lifetime`. Not validated. | [Fuse.cpp:273](../../src/Game/Common/Archetypes/Fuse.cpp#L273) |
| `death_fuse` (`[fuse]`) | bool | false | While an unspent death fuse burns on an object, `IsDying` returns true on client and server ([EquippedObj.cpp:629](../../src/Freelancer/Client/Space/Objects/EquippedObj.cpp#L629)). The server then does not let hits from the world destroy the object or its collision groups ([server.md](server.md)). | [Fuse.cpp:275](../../src/Game/Common/Archetypes/Fuse.cpp#L275) |
| `at_t` (every action) | float, optional second float | -1.0 / -1.0 | Normalised burn progress in `[0, 1]` (burn advances by `dt / lifetime`). With a second value, picks a random point in `[first, second]`. Handled before the action's own keys. | [Fuse.cpp:184](../../src/Game/Common/Archetypes/Fuse.cpp#L184) |

### 5.2 `[start_explosion]`

[CStartExplosionAction::Read, L184](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L184). The action starts only an explosion archetype whose `process` is `none`.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `explosion` | id (`str`) | empty | Nickname of an `[Explosion]` archetype ([archetypes-and-equipment.md](archetypes-and-equipment.md)); looked up when the fuse is loaded and again when it triggers. | [L190](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L190) |
| `hardpoint` | cstr | empty | Hardpoint of the host where the explosion is placed. If it is not found nothing starts. | [L194](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L194) |
| `pos_offset` | float x3 | `0, 0, 0` | Offset, rotated by the hardpoint orientation. | [L198](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L198) |

### 5.3 `[start_cam_particles]`

[L300](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L300): starts a particle effect fixed to the camera.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `effect` | id (`str`) | empty | `[Effect]` nickname (section 1.1). An empty value starts nothing. | [L306](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L306) |

### 5.4 `[start_effect]`

Place `pos_offset` and `ori_offset` after the `hardpoint` they modify. The [loader](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L401) warns and skips offsets before the first hardpoint. When the effect starts, the client searches the list from a random index and uses the first hardpoint it finds. Use `ROOT` (case-insensitive) or omit `hardpoint` to start at the host's origin.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `effect` | id (`str`) | empty | `[Effect]` nickname. | [L407](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L407) |
| `attached` | bool | false | `true`: the effect follows the host; `false`: it is placed in the world once and moves with the host's velocity. | [L411](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L411) |
| `hardpoint` | cstr | - | Adds a hardpoint candidate (repeatable). | [L415](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L415) |
| `pos_offset` | float x3 | `0, 0, 0` | Offset of the last hardpoint, rotated by the hardpoint orientation. | [L425](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L425) |
| `ori_offset` | float x3 (degrees) | identity | Orientation of the last hardpoint entry. Value 2 is applied first as a rotation about the Y axis, then value 0 rotates matrix rows 1 and 2, then value 1 rows 0 and 1. Not validated. | [L440](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L440) |

### 5.5 `[impulse]`

[L653](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L653): pushes nearby objects away from a point of the host. Nothing happens unless both `radius` and `force` are above 0.0001.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `hardpoint` | cstr | empty | Hardpoint of the host that is the centre of the push. | [L659](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L659) |
| `force` | float | 0 | Strength at the centre; falls off linearly to 0 at `radius`. | [L663](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L663) |
| `radius` | float | 0 | Distance in metres from the centre within which objects are pushed ([L732](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L732)). | [L667](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L667) |
| `pos_offset` | float x3 | `0, 0, 0` | Offset from the hardpoint (applied with the transposed hardpoint orientation). | [L671](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L671) |

### 5.6 `[ignite_fuse]`

[L794](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L794): the client loads the named fuse together with this one and does not start it. The [server](server.md) starts the fuse when the action triggers.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `fuse` | id (`str`) | empty | Name of another client fuse to load alongside this one. | [L800](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp#L800) |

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
at_t = 0.25, 0.75
effect = demo_smoke
attached = true
hardpoint = HpEngine01
pos_offset = 0, 0, -1
```
