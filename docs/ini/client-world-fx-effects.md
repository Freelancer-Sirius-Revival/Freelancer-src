# Client visual effects, light animations, gate/jump effects and fuses

This page documents the client effect files: effect archetypes (`[Effect]`, `[VisEffect]`, beams), light animations in `fx\lightanim.ini`, gate tunnels, jump effects and client fuses. [Archetypes](client-world-fx-archetypes.md) and fuses reference effects by their `[Effect]` nickname. See [system visuals](client-world-fx.md) for stars, asteroids and nebulae.

**File locations.** The `[Data]` section of [freelancer.ini](freelancer-ini.md) lists the effect files.

| `[Data]` key | Read by | When |
|---|---|---|
| `effects` (repeatable) | `EffectArchLoadINI(path, false)` ([EffectArch.cpp](../../src/Freelancer/Client/Common/Graphics/EffectArch.cpp)) via `LoadClientDataValue` ([DataConfigProgress.cpp](../../src/Freelancer/Client/Core/DataConfigProgress.cpp)) | Client startup, in the order the keys appear in `[Data]`. |
| `effect_shapes` | queued, loaded into the effect shape library (format in [client-audio-misc.md](client-audio-misc.md#5-shape-databases-texture-and-shape)) | End of engine initialisation; the shape names of gate tunnel layers are looked up there. |
| `gate_tunnels` | `CGateTunnel::LoadINI` ([GateTunnel.cpp](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp)); the value is read by `DisplaySettings::LoadStartupConfig` ([Config.cpp](../../src/Freelancer/Client/Core/Config.cpp)) | At every system load of the player (space entry), before the system file is read ([SpaceApp.cpp](../../src/Freelancer/Client/Space/SpaceApp.cpp)). |
| `jump_effect` | `JumpEffectINILoad` ([JumpEffect.cpp](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp)); value read as above | Each time a system is entered, before the system file is read. |
| `fuses` (repeatable) | queued by Common (`FuseDB::AddFuseINIFile`), loaded by `ClientFuseDB::LoadAll` ([ClientFuse.cpp](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp)); the server reads the same files ([server.md](server.md)) | At every system load of the player (space entry), before the system file is read. |
| (literal) `fx\lightanim.ini` | `LightAnimationLoad` ([GameLight.cpp](../../src/Freelancer/Client/Common/Graphics/GameLight.cpp)) | At every system load of the player (space entry), before the system file is read. |

The loaders log nothing for a file they cannot open. See [notation](client-world-fx.md#notation) for `byte`.

## 1. Effect archive files (`[Data] effects`)

**Define visuals before referencing them.** `EffectArchLoadINI` reads sections in file order. Put each `[VisEffect]` or beam before the `[Effect]` that references it, either in the same file or in an earlier `effects` file. For `snd_effect`, list the corresponding `sounds` file first in `[Data]`. The client looks up `lgt_effect` when the effect runs.

| Header | Reader | Purpose |
|---|---|---|
| `[Effect]` | `LoadEffectSection` | An effect archetype: one nickname for a visual effect, a sound and a light animation, referenced by weapons, engines, explosions and fuses. |
| `[VisEffect]` | `VisEffectLoadSection` | A particle/alchemy visual effect and its texture libraries. |
| `[BeamSpear]`, `[BeamBolt]` | `BeamEffectLoadSection` | Beam appearance (projectile streaks). |
| `[EffectType]` | `LoadEffectTypeSection` ([EffectTypes.cpp](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp)) | Overrides built-in per-type parameters (priority, LOD, radius, ...). |
| `[EffectLOD]` | `LoadEffectLODSection` | Screen-size thresholds for the LOD classes. |

### 1.1 `[Effect]`

`EffectArch::ParseValue` in [EffectArch.cpp](../../src/Freelancer/Client/Common/Graphics/EffectArch.cpp). The registry is keyed by `nickname`. A nickname that already exists logs "[Effect] nickname = %s value is not unique. Aborted second version." and the second section is discarded. `nickname` has no special position, but an effect without one is registered under id 0.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | id (`str`) | 0 | Registry key. |
| `effect_type` | str (whole value), exact match | `EFT_NONE` (index 0) | One of the built-in type names in the table below, compared with a **case-sensitive** `strcmp`. A line with an unknown name is left out with an error line. If the type's `run_time` is negative, the effect runs until it is stopped. |
| `vis_effect` | str (whole value) | none | Nickname of an already loaded `[VisEffect]`. A miss logs "[Effect] %s couldn't find [VisEffect] %s." |
| `vis_generic` | str (whole value) | none | Second `[VisEffect]`, the "generic" variant: it replaces `vis_effect` when the generic-effects performance level is above the type's `priority` but not above its `generic_priority` ([ParticleEffect.cpp](../../src/Freelancer/Client/Space/Effects/ParticleEffect.cpp)). Same lookup and message as `vis_effect`. |
| `vis_beam` | str (whole value) | none | Nickname of an already loaded `[BeamSpear]`/`[BeamBolt]`. A miss logs "[Effect] %s couldn't find [VisBeam] %s." |
| `snd_effect` | id (`str`) | none | Sound archetype nickname. A miss logs "[Effect] %s couldn't find [Sound] %s." |
| `lgt_effect` | str (whole value), max 31 chars | empty | Name of a light animation (`[LightAnim]` `name`, section 2) played with the effect. The name is looked up when the effect runs, not at load time. |
| `lgt_range_scale` | float | 1.0 | Multiplier of the `intensity` of each `lgt_effect` frame. While the animation runs, the light range in metres is `intensity * lgt_range_scale * lgt_radius` ([GameLight.cpp](../../src/Freelancer/Client/Common/Graphics/GameLight.cpp)). |
| `lgt_time_scale` | float | 1.0 | Multiplier of the `time` of each `lgt_effect` frame, so values above 1 play the animation slower. |
| `lgt_radius` | float | 0 | Range in metres of the point light that the effect creates. The client creates the light only when the value is above 0, so `lgt_effect` and `lgt_color` need it. |
| `lgt_color` | byte x3 (`float[0..2]`) | `255, 255, 255` | Colour of the point light, 0..255 (low 8 bits of the truncated value). The frames of `lgt_effect` replace it while the animation runs. |

The [built-in effect types](client-audio-misc.md#43-built-in-effect-types) appear in [index order](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp), starting with `EFT_NONE` at index 0.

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

`VisEffectLoadSection`. The section is keyed by its **first `nickname`**; keys before it are dropped. Entries are found case-insensitively and an existing entry is **modified, not replaced**: a second section with the same nickname overwrites scalar keys and appends further `textures`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | str (whole value) | - | Entry key (case-insensitive). |
| `effect_crc` | int (`atoi`) | 0 | Case-sensitive Alchemy hash of the effect name inside the ALE. [CreateAlchemyNodes](../../src/Freelancer/Client/Space/Effects/ParticleEffect.cpp) uses the 32-bit pattern, including for negative INI values. |
| `has_alpha` | bool | false | Not used. |
| `alchemy` | str (whole value), max 259 chars | empty | Path of the alchemy effect library (`.ale`) that contains the effect. |
| `textures` | str (whole value) | - | One texture-library name per key; repeatable, the names are kept in order. Each is resolved when the effect is first loaded; one that cannot be loaded logs "[VisEffect] ...: Failed to load texture library: %s. Removing from txm list." and is dropped. |

### 1.3 `[BeamSpear]` and `[BeamBolt]`

Both headers use `BeamEffectLoadSection` ([VisEffectArch.cpp](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp)); the header decides the kind. Keys before the first `nickname` are dropped; a nickname that already exists (case-insensitive) updates the existing entry. All numeric fields start at 1.0, the two texture modes at 0. When the section ends, the values are corrected: `tip_length` is raised to at least `core_width`; `tail_length` to at least `core_width` for a spear and at least `sec_core_width` for a bolt; `head_width` to at least `core_width`; `head_brightness` and `trail_brightness` are clamped to `0.01..1.0`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | str (whole value) | - | Entry key; referenced by `vis_beam` of `[Effect]`. |
| `tip_color` | float x3 (0..255, /255) | `1, 1, 1` | Colour of the front point of the trail, `tip_length` ahead of the projectile, scaled by `trail_brightness` ([BeamEffect.cpp](../../src/Freelancer/Client/Space/Effects/BeamEffect.cpp)). |
| `tail_color` | float x3 (/255) | `1, 1, 1` | Colour of the rear point of the trail, at the end of `tail_length`, scaled by `trail_brightness`. |
| `core_color` | float x3 (/255) | `1, 1, 1` | Colour at the projectile position, the centre of the head and of the trail. The head scales it by `head_brightness`, the trail by `trail_brightness`. |
| `sec_core_color` | float x3 (/255) | `1, 1, 1` | Bolt only: colour of the trail axis at the rear end of the core section, `core_length` behind the projectile, scaled by `trail_brightness`. |
| `outter_color` | float x3 (/255) | `1, 1, 1` | Colour of the outer edges at the projectile position: the four corners of the head (scaled by `head_brightness`) and the sides of the trail (scaled by `trail_brightness`). The key is spelled with two `t`. |
| `sec_outter_color` | float x3 (/255) | `1, 1, 1` | Bolt only: colour of the trail sides at the rear end of the core section, scaled by `trail_brightness` (two `t`). |
| `tip_length` | float | 1.0 | Distance in metres from the projectile position to the front point of the trail, along the flight direction. While the beam extends after the shot, the distance grows from `core_width` to this value. Corrected as above. |
| `tail_length` | float | 1.0 | Distance in metres to the rear point of the trail, measured from the projectile position for a spear and from the rear end of the core section for a bolt. It grows from `core_width` during the extension like `tip_length`. Corrected as above. |
| `core_length` | float | 1.0 | Bolt: length in metres of the trail section of constant width `core_width` behind the projectile. Both kinds: the beam reaches full length `(core_length + tail_length + 7.5) / speed` seconds after the shot, with the munition speed in m/s (`CBeamEffect::SetProgressFromSpeed`). |
| `core_width` | float | 1.0 | Radius in metres of the trail at the projectile position: the two crossed trail planes reach this far from the axis on each side. Lower bound for `tip_length`, `tail_length` (spear) and `head_width`. |
| `sec_core_width` | float | 1.0 | Only the end-of-section correction reads it: it raises `tail_length` of a bolt to at least this value. The draw code does not read it. |
| `head_brightness` | float | 1.0 | Multiplier of the head colours (`core_color` at the centre, `outter_color` at the corners), clamped to `0.01..1.0`. |
| `trail_brightness` | float | 1.0 | Multiplier of all trail colours, clamped to `0.01..1.0`. |
| `flash_size` | float | 1.0 | Trail radius in metres that replaces `core_width` while the beam is drawn at extension 0 (its first frame, or after a hit). It applies to the player's own shots when the first-person camera is not active. |
| `head_width` | float | 1.0 | Radius in metres of the head, a cross perpendicular to the flight direction at the projectile position, raised to at least the trail radius when drawn. Corrected as above. |
| `head_texture` | enum | mode 0 | Exactly `ball` selects mode 1; `star` or any other text selects mode 0 (case-sensitive). Mode 1 draws the head from the region U 0.5..1, V 0..0.5 of the `code_beam` texture, mode 0 from U 0.5..1, V 0.5..1. |
| `trail_texture` | enum | mode 0 | Exactly `thin` selects mode 1; `wide` or any other text selects mode 0 (case-sensitive). Mode 1 draws the trail from the region U 0..0.25, V 0..0.45 of `code_beam`, mode 0 from U 0..0.25, V 0.55..1. |

### 1.4 `[EffectType]` and `[EffectLOD]`

`EffectArchLoadINI` also dispatches `[EffectType]` (`LoadEffectTypeSection`) and `[EffectLOD]` (`LoadEffectLODSection`) from `[Data] effects` files. See [client-audio-misc.md](client-audio-misc.md#4-effect-types-and-lod-effecttype-effectlod) for both key tables and the built-in 47-row type table.

## 2. Light animations: `fx\lightanim.ini`

`LightAnimationLoad` in [GameLight.cpp](../../src/Freelancer/Client/Common/Graphics/GameLight.cpp). Each `[LightAnim]` section is one animation. Animations are looked up by name (case-insensitive) from the launcher key `light_anim` ([client-world-fx-archetypes.md](client-world-fx-archetypes.md)) and by `lgt_effect` of `[Effect]`. A section without `frame`, or with a single frame whose time is above 0, is left out with an error line.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `name` | str (whole value), max 31 chars | empty | Animation name. |
| `frame` | float, byte x3, float | - | `frame = <time>, <r>, <g>, <b>, <intensity>`. Repeatable; frames are kept in file order and the loader does not sort or check the times. `r`, `g`, `b` are 0..255 (low 8 bits of the truncated value). An `intensity` of 0 or less is replaced by 0.01. The last frame of the section is marked as the end. |

Example (synthetic):

```ini
[LightAnim]
name = demo_flash_light
frame = 0.0, 255, 240, 200, 1.0
frame = 0.15, 255, 120, 40, 0.6
frame = 0.4, 0, 0, 0, 0
```

## 3. Gate tunnels (`[Data] gate_tunnels`)

Define each `[gate_tunnel]` before its `[layer]` sections. [`CGateTunnel::LoadINI`](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp) attaches up to two layers to the most recent tunnel. Set `jump_tunnel` in the [jump gate effect](#41-jumpgateeffect) to the tunnel nickname.

### 3.1 `[gate_tunnel]`

If `num_spline_control_points` is above 0 the random paths (radius, rotation, colour offsets, brightness) are generated once when the section ends.

Read by `CGateTunnel::ReadTunnelSection`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | id (`str`) | id of `default` | Tunnel key. |
| `write_depth_buffer` | float, tested for 0 | on | Exactly 0 turns depth writing off; anything else keeps it on. |
| `num_spline_control_points` | float, truncated to int | 11 | Number of random control points of the tunnel path. 0 or less skips path generation. |
| `x_range` | float | 0 | Control points are drawn from `-x_range/2 .. +x_range/2` sideways. |
| `y_range` | float | 0 | The same vertically. |
| `z_range` | float | 0 | Length: control point `i` lies at `-(i * z_range / count) - 5` along the axis. |
| `min_radius` | float | 50 | Lower bound of the random ring radius per control point. |
| `max_radius` | float | 50 | Upper bound. |
| `far_radius_factor` | float | 1.0 | The radius is blended towards `radius * factor` with distance. |
| `min_speed` | float | 3e-5 | Travel speed at time 0, as the share of the tunnel length per second. |
| `max_speed` | float | 0.06 | Speed reached after `time_to_max_speed`, in the same unit. |
| `time_to_max_speed` | float | 8 | Seconds to accelerate from `min_speed` to `max_speed`. |
| `num_t_steps` | float | 200 | Subdivisions along the tunnel length. |
| `num_s_steps` | float | 12 | Segments around the circumference. |
| `min_rotation` | float | -pi | Lower bound of the random twist per control point (radians). |
| `max_rotation` | float | +pi | Upper bound. |
| `min_rgb` | int x3 (0..255, /255) | `0, 0, 0` | Lower bound of the random colour offset. Read with `GetValueInt`. The original samples the blue offset from the red curve (CB-016 in [retail_bugs_fixed.md](../retail_bugs_fixed.md)). |
| `max_rgb` | int x3 (0..255, /255) | `0, 0, 0` | Upper bound. |
| `fade_distance` | float | - | Set in the original's file, not read. |
| `near_alpha`, `far_alpha` | float | - | Set here in the original's file, not read. The keys count in `[layer]`. |

### 3.2 `[layer]`

A third layer for the same tunnel logs "more than two layers specified in gate tunnel %s" and is skipped.

Read by `CGateTunnel::ReadLayerSection`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `color` | int x3 (0..255, /255) | half brightness (0.5 after /255) | Base colour of the layer. `CGateTunnel` adds the tunnel's random `min_rgb`..`max_rgb` offset and multiplies the sum by a random brightness of 0.5..1 per control point. |
| `near_alpha` | float | 1.0 | Alpha at the near end of the drawn tunnel. The alpha is interpolated to `far_alpha` along the tunnel and then cubed. |
| `far_alpha` | float | 0 | Alpha at the far end of the drawn tunnel, cubed like `near_alpha`. |
| `radius_factor` | float | 1.0 | Multiplier of the tunnel radius for this layer. |
| `u_offset` | float | 0 | Initial texture U offset. |
| `v_offset` | float | 0 | Initial texture V offset. |
| `du` | float | 0.09 | Texture scroll per second in U. |
| `dv` | float | 0.07 | Texture scroll per second in V. |
| `v_scale` | float | 10 | Texture repeats along the tunnel length. |
| `texture` | str (whole value) | none | Shape name in the effect shape library (`[Data] effect_shapes`). A miss logs the library's warning and "Couldn't find Effect shape %s for the Gate Tunnel"; the layer then has no texture. |
| `near_alpha_factor`, `far_alpha_factor` | float | - | Set in the original's file, not read. |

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

`JumpEffectINILoad` in [JumpEffect.cpp](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp) reads the file. A jump gate selects its `[JumpGateEffect]` by the `jump_effect` nickname in its [system object](world-data.md#25-object). If the key is absent the gate uses `jump_effect_default`. A failed lookup logs `Missing jump effect: %s`.

### 4.1 `[JumpGateEffect]`

A descriptor has up to five glow rings, each created at its own time. `JumpEffectINILoad` keeps one record for all sections of the file and clears only the nickname, the ring effects and hardpoints, `jump_tunnel_effect` and `jump_tunnel` at each `[JumpGateEffect]`, so a section that omits any other key, including the three ring counters, keeps the previous section's value.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | id (`str`) | empty | Descriptor key. |
| `glow_ring_effect` | up to five ids (`str[0..4]`) | empty | `[Effect]` nicknames of the rings. Every non-empty parameter `i` raises the effect count to `i + 1`. |
| `glow_ring_hp` | up to five names (`str[0..4]`) | empty | Hardpoint of the gate that each ring is attached to. |
| `glow_create_time` | up to five floats | 0 | Seconds after the start at which each ring is created. |
| `jump_out_time` | float | 0 | Duration (seconds) of the jump-out phase. |
| `jump_out_tunnel_time` | float | 0 | Duration (seconds) of the jump-out tunnel phase (the screen fades during the remaining time). |
| `jump_in_tunnel_time` | float | 0 | Duration (seconds) of the jump-in tunnel phase. |
| `jump_in_time` | float | 0 | Duration (seconds) of the arrival phase. |
| `kill_time_before_done` | float | 0 | Seconds before the end of the arrival phase (`jump_in_time`) at which the arrival effects are stopped. |
| `jump_tunnel_effect` | id (`str`) | empty | `[Effect]` nickname of the tunnel particle effect. |
| `jump_tunnel` | id (`str`) | empty | Nickname of a `[gate_tunnel]` (section 3) shown to the player during the jump. A miss logs "gate tunnel '%s' not found." |
| `jump_ambient` | byte x3 | `0, 0, 0` | Ambient RGB during the jump (low 8 bits of the truncated value). |
| `jump_background_color` | byte x3 | `0, 0, 0` | Background RGB during the jump. |

The ring count of a descriptor is the smallest of the three counters (effects, hardpoints, create times).

### 4.2 `[JumpShipEffect]`

Each section replaces the previous one (the descriptor is rebuilt), so the **last** `[JumpShipEffect]` section wins. If the file has none, a default with empty ids is created at first use and the warning "no JumpShipEffectDesc was loaded, creating a default" is logged.

Read by `ReadJumpShipEffectSection`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `jump_out_effect` | id (`str`) | empty | `[Effect]` nickname played on a ship that jumps out. |
| `jump_in_effect` | id (`str`) | empty | Played on a ship that arrives. |
| `jump_done_effect_player` | id (`str`) | empty | Played when the player's jump finishes. |
| `jump_done_effect_nonplayer` | id (`str`) | empty | Played when a non-player ship's jump finishes. |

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

## 5. Fuses (`[Data] fuses`)

A fuse is a timed sequence of actions on an object, for example the explosions and the loss of parts of a dying ship. Client and server read the same files (stock: `fx\fuse.ini` and `fx\fuse_*.ini`), each its own actions, and skip the others. The `fuse` keys of [ships, solars and collision groups](archetypes-ships-solars-asteroids.md) name the fuses.

The action sections up to the next `[fuse]` belong to the `[fuse]` before them. `CClientFuse::Read` in [ClientFuse.cpp](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp) reads the actions of 5.2 to 5.6, `CServerFuse::Read` in [ServerFuse.cpp](../../src/Game/Server/ServerFuse.cpp) those of 5.5 to 5.7. Both keep the first fuse of a name. No program reads these keys of the original's `fuse_suprise_solar.ini`: `dmg_hp`, `dmg_obj` and `separable` in `[destroy_group]`, and `LODranges` in `[fuse]`.

### 5.1 `[fuse]` and `at_t`

Read by `CFuse::ReadFuseValues` and `CFuseAction::ReadFuseActionValue` in [Fuse.cpp](../../src/Game/Common/Archetypes/Fuse.cpp).

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `name` (`[fuse]`) | id | 0 | Nickname of the fuse. |
| `lifetime` (`[fuse]`) | float | -1 | Duration in seconds. The burn position moves from 0 to 1 in this time. A missing lifetime or a value of 0 or less logs an error, and the fuse burns at once. |
| `death_fuse` (`[fuse]`) | bool | false | While the fuse burns, hits from the world (collision, gun, missile, mine, explosion, zone damage) destroy neither the object nor its collision groups. Damage of fuses still does. |
| `at_t` (every action) | float, optional second float | -1 | Burn position, 0 to 1, at which the action triggers. With a second value the position is random between the two, drawn when the fuse is lit. An action without `at_t` does not trigger. |

### 5.2 `[start_explosion]`

`CStartExplosionAction::Read`. The action starts only an explosion archetype whose `process` is `none`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `explosion` | id (`str`) | empty | Nickname of an `[Explosion]` archetype ([archetypes-and-equipment.md](archetypes-and-equipment.md)); looked up when the fuse is loaded and again when it triggers. |
| `hardpoint` | cstr | empty | Hardpoint of the host where the explosion is placed. If it is not found nothing starts. |
| `pos_offset` | float x3 | `0, 0, 0` | Offset, rotated by the hardpoint orientation. |

### 5.3 `[start_cam_particles]`

Starts a particle effect fixed to the camera.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `effect` | id (`str`) | empty | `[Effect]` nickname (section 1.1). An empty value starts nothing. |

### 5.4 `[start_effect]`

Place `pos_offset` and `ori_offset` after the `hardpoint` they modify. Offsets before the first hardpoint are ignored. When the effect starts, the client searches the list from a random index and uses the first hardpoint it finds. Use `ROOT` (case-insensitive) or omit `hardpoint` to start at the host's origin.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `effect` | id (`str`) | empty | `[Effect]` nickname. `particles` is the same key. The original ignores it, although a fuse of its `fuse.ini` has it ([CB-294](../retail_bugs_fixed.md#cb-294)). |
| `attached` | bool | false | `true`: the effect follows the host; `false`: it is placed in the world once and moves with the host's velocity. |
| `hardpoint` | cstr | - | Adds a hardpoint candidate (repeatable). |
| `pos_offset` | float x3 | `0, 0, 0` | Offset of the last hardpoint, rotated by the hardpoint orientation. |
| `ori_offset` | float x3 (degrees) | identity | Orientation of the last hardpoint entry: the angles about the X, Z and Y axis, in this order. The rotation about Y is applied first, then X, then Z. |

### 5.5 `[impulse]`

Read by client and server. The server pushes and damages nearby objects, the client pushes nearby debris away from a point of the host. The client does nothing unless `radius` and `force` are both above 0.0001. The server runs it as an [explosion](archetypes-and-equipment.md#explosion-equipment-solar-ship-and-explosion-files) with this `radius`, `impulse` and `hull_damage`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `hardpoint` | cstr | empty | Hardpoint of the host that is the centre. If it is not found nothing happens. |
| `force` | float | 0 | Strength. The client multiplies it by [`fuse_impulse_scale`](decomp_extended.md#effects) (0.1), and it falls off linearly to 0 at `radius`. |
| `radius` | float | 0 | Distance in metres from the centre within which objects are reached. |
| `damage` | float | 0 | Server only: hull damage. |
| `pos_offset` | float x3 | `0, 0, 0` | Offset from the hardpoint, turned by the transposed orientation of the hardpoint. |

### 5.6 `[ignite_fuse]`

The server lights the named fuse. The client loads it together with this one and does not light it.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `fuse` | id | empty | Fuse to light. |
| `fuse_t` | float | 0 | Server only: burn position at which the fuse starts. |

### 5.7 Server actions

| Section | Key | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `[destroy_root]` | - | - | - | Destroys the object. |
| `[damage_root]` | `damage_type` | `absolute` or other | other | With `absolute` (case-insensitive) the action does nothing if the damage would destroy the object. |
| | `hitpoints` | int | 0 | Damage to the hull. |
| `[destroy_group]` | `group_name` | cstr | empty | Collision group to destroy (`obj` of a `[CollisionGroup]`); `random` (case-insensitive) picks an intact one. |
| | `fate` | `debris` \| `disappear` | none | What happens to the part. Case-sensitive; other words have no effect. |
| `[damage_group]` | `group_name` | cstr | empty | Collision group to damage. `random` is not supported. |
| | `damage_type` | `absolute` or other | other | See the note below. Case-sensitive. |
| | `hitpoints` | int | 0 | Damage. |
| `[destroy_hp_attachment]` | `hardpoint` | cstr | empty | Hardpoint whose equipment is destroyed; `random` (case-insensitive) picks intact equipment. |
| | `fate` | `debris` \| `disappear` \| `loot` | none | What happens to the equipment. Case-sensitive; other words have no effect. |
| `[damage_hp_attachment]` | `hardpoint` | cstr | empty | Hardpoint whose equipment is damaged. `random` is not supported. |
| | `damage_type` | `absolute` or other | other | See the note below. Case-sensitive. |
| | `hitpoints` | int | 0 | Damage. |
| `[tumble]` | `ang_drag_scale` | float | 1.0 | Factor on the angular drag. |
| | `turn_throttle_x`, `turn_throttle_y`, `turn_throttle_z` | float, float | 0, 1 | Range from which the turn input on the axis is drawn. In the original it is always 0 to 1 ([GA-225](../retail_bugs_fixed.md#ga-225)). |
| | `throttle` | float, float | 0, 0 | Range from which the throttle is drawn. |
| | `engine_kill` | bool | false | Switches the engine off. |
| `[make_invincible]` | `turn_on` | bool | true | Switches invincibility on or off. |
| `[dump_cargo]` | `origin_hardpoint` | cstr | empty | Hardpoint at which the cargo is ejected. |

**`damage_type = absolute` of `[damage_group]` and `[damage_hp_attachment]`.** The damage is the current hit points of the part minus `hitpoints`, so a part without armour and without a player keeps `hitpoints`. If the part has no more than `hitpoints` left, nothing happens. Without `absolute` the damage is `hitpoints` and can destroy the part.

**`[tumble]`** acts only on ships without a player and without an AI.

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
