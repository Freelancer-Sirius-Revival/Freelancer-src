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
| `nickname` | id (`str`) | 0 | Nickname of the effect. Other files name the effect by it. |
| `effect_type` | str (whole value), exact match | `EFT_NONE` (index 0) | Type of the effect: one of the built-in names ([list](client-audio-misc.md#4-effect-types-and-lod-effecttype-effectlod)), with matching upper and lower case. A line with an unknown name is ignored and logged. If `run_time` of the type is negative, the effect runs until it is stopped. |
| `vis_effect` | str (whole value) | none | Nickname of a `[VisEffect]` that is defined before this section. An unknown nickname logs "[Effect] %s couldn't find [VisEffect] %s." |
| `vis_generic` | str (whole value) | none | Nickname of a second `[VisEffect]` for lower effect detail. It replaces `vis_effect` when the `priority` of the effect type is too low for the current detail and its `generic_priority` is not ([ParticleEffect.cpp](../../src/Freelancer/Client/Space/Effects/ParticleEffect.cpp)). An unknown nickname logs the same message as for `vis_effect`. |
| `vis_beam` | str (whole value) | none | Nickname of a `[BeamSpear]` or `[BeamBolt]` that is defined before this section. An unknown nickname logs "[Effect] %s couldn't find [VisBeam] %s." |
| `snd_effect` | id (`str`) | none | Nickname of a sound. An unknown nickname logs "[Effect] %s couldn't find [Sound] %s." |
| `lgt_effect` | str (whole value), max 31 chars | empty | Light animation played with the effect: `name` of a `[LightAnim]`. An unknown name is noticed only when the effect runs, not at load time. |
| `lgt_range_scale` | float | 1.0 | Multiplier of the `intensity` of each `lgt_effect` frame. While the animation runs, the light range in metres is `intensity * lgt_range_scale * lgt_radius` ([GameLight.cpp](../../src/Freelancer/Client/Common/Graphics/GameLight.cpp)). |
| `lgt_time_scale` | float | 1.0 | Multiplier of the `time` of each `lgt_effect` frame, so values above 1 play the animation slower. |
| `lgt_radius` | float | 0 | Range in metres of the point light that the effect creates. `0` or less: no light, so `lgt_effect` and `lgt_color` have no effect. |
| `lgt_color` | byte x3 (`float[0..2]`) | `255, 255, 255` | Colour of the point light, 0 to 255 per channel. While the animation runs, the frames of `lgt_effect` replace it. |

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
| `nickname` | str (whole value) | - | Nickname of this entry. Upper and lower case do not matter. |
| `effect_crc` | int (`atoi`) | 0 | Selects the effect inside the `.ale` file: hash (CRC) of its name, which is case-sensitive. Negative values are valid ([CreateAlchemyNodes](../../src/Freelancer/Client/Space/Effects/ParticleEffect.cpp)). |
| `has_alpha` | bool | false | Not used. |
| `alchemy` | str (whole value), max 259 chars | empty | Path of the alchemy effect library (`.ale`) that contains the effect. |
| `textures` | str (whole value) | - | Texture library that the effect needs, one name per key. Repeatable. A library that cannot be loaded logs "[VisEffect] ...: Failed to load texture library: %s. Removing from txm list." and is skipped. |

### 1.3 `[BeamSpear]` and `[BeamBolt]`

Both headers use `BeamEffectLoadSection` ([VisEffectArch.cpp](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp)); the header decides the kind. Keys before the first `nickname` are dropped; a nickname that already exists (case-insensitive) updates the existing entry. All numeric fields start at 1.0, the two texture modes at 0. When the section ends, the values are corrected: `tip_length` is raised to at least `core_width`; `tail_length` to at least `core_width` for a spear and at least `sec_core_width` for a bolt; `head_width` to at least `core_width`; `head_brightness` and `trail_brightness` are clamped to `0.01..1.0`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | str (whole value) | - | Nickname of this entry. `vis_beam` of `[Effect]` names it. |
| `tip_color` | float x3 (0..255, /255) | `1, 1, 1` | Colour of the front point of the trail, `tip_length` ahead of the projectile, scaled by `trail_brightness` ([BeamEffect.cpp](../../src/Freelancer/Client/Space/Effects/BeamEffect.cpp)). |
| `tail_color` | float x3 (/255) | `1, 1, 1` | Colour of the rear point of the trail, at the end of `tail_length`, scaled by `trail_brightness`. |
| `core_color` | float x3 (/255) | `1, 1, 1` | Colour at the projectile position, the centre of the head and of the trail. `head_brightness` scales it for the head, `trail_brightness` for the trail. |
| `sec_core_color` | float x3 (/255) | `1, 1, 1` | Bolt only: colour of the trail axis at the rear end of the core section, `core_length` behind the projectile. `trail_brightness` scales it. |
| `outter_color` | float x3 (/255) | `1, 1, 1` | Colour of the outer edges at the projectile position: corners of the head and sides of the trail. `head_brightness` scales it for the head, `trail_brightness` for the trail. The key is spelled with two `t`. |
| `sec_outter_color` | float x3 (/255) | `1, 1, 1` | Bolt only: colour of the trail sides at the rear end of the core section, scaled by `trail_brightness` (two `t`). |
| `tip_length` | float | 1.0 | Length in metres of the front part of the trail, ahead of the projectile. After a shot it grows from `core_width` to this value. The minimum is `core_width`. |
| `tail_length` | float | 1.0 | Length in metres of the rear part of the trail. For a spear it starts at the projectile, for a bolt at the rear end of the core section. After a shot it grows from `core_width` to this value. The minimum is `core_width` for a spear and `sec_core_width` for a bolt. |
| `core_length` | float | 1.0 | Bolt: length in metres of the middle trail section behind the projectile, with the constant width `core_width`. For both kinds, the beam has its full length `(core_length + tail_length + 7.5) / speed` seconds after a shot, with the munition speed in m/s. |
| `core_width` | float | 1.0 | Half the width of the trail in metres at the projectile position. It is also the minimum of `tip_length`, `head_width` and, for a spear, `tail_length`. |
| `sec_core_width` | float | 1.0 | Bolt: minimum of `tail_length`. It does not change the drawn width. |
| `head_brightness` | float | 1.0 | Multiplier of the head colours (`core_color` at the centre, `outter_color` at the corners), clamped to `0.01..1.0`. |
| `trail_brightness` | float | 1.0 | Multiplier of all trail colours, clamped to `0.01..1.0`. |
| `flash_size` | float | 1.0 | Radius in metres of the flash in the first frame of a shot and at a hit, where it replaces `core_width`. It applies to the player's own shots outside the first-person camera. |
| `head_width` | float | 1.0 | Radius in metres of the head, a cross at the projectile position at right angles to the flight direction. The minimum is `core_width`. |
| `head_texture` | enum | mode 0 | Shape of the head: `ball` or `star`. Any text other than lower case `ball` gives `star`. `ball` uses region U 0.5..1, V 0..0.5 of texture `code_beam`, `star` uses U 0.5..1, V 0.5..1. |
| `trail_texture` | enum | mode 0 | Shape of the trail: `thin` or `wide`. Any text other than lower case `thin` gives `wide`. `thin` uses region U 0..0.25, V 0..0.45 of texture `code_beam`, `wide` uses U 0..0.25, V 0.55..1. |

### 1.4 `[EffectType]` and `[EffectLOD]`

`EffectArchLoadINI` also dispatches `[EffectType]` (`LoadEffectTypeSection`) and `[EffectLOD]` (`LoadEffectLODSection`) from `[Data] effects` files. See [client-audio-misc.md](client-audio-misc.md#4-effect-types-and-lod-effecttype-effectlod) for both key tables and the built-in 47-row type table.

## 2. Light animations: `fx\lightanim.ini`

`LightAnimationLoad` in [GameLight.cpp](../../src/Freelancer/Client/Common/Graphics/GameLight.cpp). Each `[LightAnim]` section is one animation. Animations are looked up by name (case-insensitive) from the launcher key `light_anim` ([client-world-fx-archetypes.md](client-world-fx-archetypes.md)) and by `lgt_effect` of `[Effect]`. A section without `frame`, or with a single frame whose time is above 0, is left out with an error line.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `name` | str (whole value), max 31 chars | empty | Name of the animation. `light_anim` of a launcher and `lgt_effect` of an `[Effect]` use it. |
| `frame` | float, byte x3, float | - | One step of the animation: `frame = <time>, <r>, <g>, <b>, <intensity>`. Repeatable. Write the frames in order of time, because the game does not sort them. `r`, `g`, `b` are 0 to 255. An `intensity` of 0 or less counts as 0.01. |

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

The random paths (radius, rotation, colour offsets, brightness) are generated once when the section ends.

Read by `CGateTunnel::ReadTunnelSection`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | id (`str`) | id of `default` | Nickname of the tunnel. `jump_tunnel` of a `[JumpGateEffect]` names it. |
| `write_depth_buffer` | float, tested for 0 | on | Tunnel writes to the depth buffer. `0`: it does not. |
| `num_spline_control_points` | float, truncated to int | 11 | Number of random control points of the tunnel path. At least 9; a lower value counts as 9, with a warning in the log. |
| `x_range` | float | 0 | Sideways range of the random control points: each lies at most half this value to the left or right. |
| `y_range` | float | 0 | Vertical range of the random control points: each lies at most half this value up or down. |
| `z_range` | float | 0 | Length of the tunnel. Control points are spread evenly along it. |
| `min_radius` | float | 50 | Smallest random radius of the tunnel at a control point. |
| `max_radius` | float | 50 | Largest random radius of the tunnel at a control point. |
| `far_radius_factor` | float | 1.0 | Factor for the tunnel radius at the far end. Above 1 the tunnel gets wider with distance, below 1 narrower. |
| `min_speed` | float | 3e-5 | Travel speed at the start, as a share of the tunnel length per second. |
| `max_speed` | float | 0.06 | Travel speed after `time_to_max_speed`, in the same unit as `min_speed`. |
| `time_to_max_speed` | float | 8 | Seconds to accelerate from `min_speed` to `max_speed`. |
| `num_t_steps` | float | 200 | Number of steps along the tunnel. Higher values make it smoother. |
| `num_s_steps` | float | 12 | Number of segments around the tunnel. Higher values make it rounder. |
| `min_rotation` | float | -pi | Smallest random twist at a control point, in radians. |
| `max_rotation` | float | +pi | Largest random twist at a control point, in radians. |
| `min_rgb` | int x3 (0..255, /255) | `0, 0, 0` | Lower limit of the random colour offset, 0 to 255 per channel. The original uses the red offset for blue too (CB-016 in [retail_bugs_fixed.md](../retail_bugs_fixed.md)). |
| `max_rgb` | int x3 (0..255, /255) | `0, 0, 0` | Upper limit of the random colour offset, 0 to 255 per channel. |
| `fade_distance` | float | - | No effect. The original's file contains this key, but the game does not read it. |
| `near_alpha`, `far_alpha` | float | - | No effect here. The original's file contains these keys in this section, but the game reads them only in `[layer]`. |

### 3.2 `[layer]`

A third layer for the same tunnel logs "more than two layers specified in gate tunnel %s" and is skipped.

Read by `CGateTunnel::ReadLayerSection`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `color` | int x3 (0..255, /255) | half brightness (0.5 after /255) | Base colour of the layer, 0 to 255 per channel. At each control point a random offset from `min_rgb` to `max_rgb` is added. The sum is multiplied by a random brightness of 0.5 to 1. |
| `near_alpha` | float | 1.0 | Alpha at the near end of the visible tunnel. It changes evenly to `far_alpha`. The result is cubed, so 0.5 looks like 0.125. |
| `far_alpha` | float | 0 | Alpha at the far end of the drawn tunnel, cubed like `near_alpha`. |
| `radius_factor` | float | 1.0 | Multiplier of the tunnel radius for this layer. |
| `u_offset` | float | 0 | Initial texture U offset. |
| `v_offset` | float | 0 | Initial texture V offset. |
| `du` | float | 0.09 | Texture scroll per second in U. |
| `dv` | float | 0.07 | Texture scroll per second in V. |
| `v_scale` | float | 10 | Texture repeats along the tunnel length. |
| `texture` | str (whole value) | none | Texture of the layer: name of a shape in the effect shape library (`[Data] effect_shapes`). An unknown name logs "Couldn't find Effect shape %s for the Gate Tunnel", and the layer has no texture. |
| `near_alpha_factor`, `far_alpha_factor` | float | - | No effect. The original's file contains these keys, but the game does not read them. Use `near_alpha` and `far_alpha`. |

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
| `nickname` | id (`str`) | empty | Nickname of the jump effect. `jump_effect` of a jump gate names it. |
| `glow_ring_effect` | up to five ids (`str[0..4]`) | empty | `[Effect]` nicknames of the glow rings, up to five. A ring appears only if it also has a hardpoint in `glow_ring_hp` and a time in `glow_create_time`. |
| `glow_ring_hp` | up to five names (`str[0..4]`) | empty | Hardpoint of the gate that each ring is attached to. |
| `glow_create_time` | up to five floats | 0 | Seconds after the start at which each ring is created. |
| `jump_out_time` | float | 0 | Seconds from the start of the jump until the ship enters the tunnel. A jump hole always uses 0. |
| `jump_out_tunnel_time` | float | 0 | Seconds that the ship spends in the first part of the tunnel. In the last 1.5 seconds the screen fades to white. |
| `jump_in_tunnel_time` | float | 0 | Shortest time in seconds that the ship spends in the second part of the tunnel. This part lasts at least until the server has reported the arrival. |
| `jump_in_time` | float | 0 | Seconds from the end of the tunnel to the end of the jump. |
| `kill_time_before_done` | float | 0 | Seconds before the end of the arrival (`jump_in_time`) at which `jump_tunnel_effect` stops. |
| `jump_tunnel_effect` | id (`str`) | empty | `[Effect]` nickname of the particle effect that starts at the gate and then moves with the player's ship. It needs a valid `jump_tunnel`. |
| `jump_tunnel` | id (`str`) | empty | Tunnel that the player sees during a jump: nickname of a `[gate_tunnel]`. An unknown nickname logs "gate tunnel '%s' not found." |
| `jump_ambient` | byte x3 | `0, 0, 0` | Ambient light during a jump: red, green, blue, 0 to 255. |
| `jump_background_color` | byte x3 | `0, 0, 0` | Background colour during a jump: red, green, blue, 0 to 255. |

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
| `lifetime` (`[fuse]`) | float | -1 | Duration in seconds. In this time the burn position moves from 0 to 1. Without `lifetime`, or with 0 or less, an error is logged and the fuse burns at once. |
| `death_fuse` (`[fuse]`) | bool | false | `true`: while this fuse burns, hits do not destroy the object or its collision groups. This includes collisions, guns, missiles, mines, explosions and zone damage. Damage from fuses can still destroy them. Nothing [repairs](../deviations.md#weapons-equipment-and-objects) the object in this time. |
| `at_t` (every action) | float, optional second float | -1 | Burn position from 0 to 1 at which this action starts. With a second value, a random position between the two is chosen when the fuse is lit. Without `at_t` the action never starts. |

### 5.2 `[start_explosion]`

`CStartExplosionAction::Read`. The action starts only an explosion archetype whose `process` is `none`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `explosion` | id (`str`) | empty | Nickname of an `[Explosion]` archetype ([archetypes-and-equipment.md](archetypes-and-equipment.md)). |
| `hardpoint` | cstr | empty | Hardpoint of the host where the explosion is placed. If it is not found nothing starts. |
| `pos_offset` | float x3 | `0, 0, 0` | Offset, rotated by the hardpoint orientation. |

### 5.3 `[start_cam_particles]`

Starts a particle effect fixed to the camera.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `effect` | id (`str`) | empty | `[Effect]` nickname. An empty value starts nothing. |

### 5.4 `[start_effect]`

Place `pos_offset` and `ori_offset` after the `hardpoint` they modify. Offsets before the first hardpoint are ignored. When the effect starts, the client searches the list from a random index and uses the first hardpoint it finds. Use `ROOT` (case-insensitive) or omit `hardpoint` to start at the host's origin.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `effect` | id (`str`) | empty | `[Effect]` nickname. `particles` is the same key. The original ignores `particles`, although a fuse in its `fuse.ini` uses it ([CB-294](../retail_bugs_fixed.md#cb-294)). |
| `attached` | bool | false | `true`: effect moves with the host. `false`: it starts at the position of the host and flies on with the velocity that the host had. |
| `hardpoint` | cstr | - | Hardpoint at which the effect starts. Repeatable: one that exists on the host is picked at random. `ROOT`, or no `hardpoint`: origin of the host. |
| `pos_offset` | float x3 | `0, 0, 0` | Offset from the `hardpoint` of the line above, rotated by its orientation. |
| `ori_offset` | float x3 (degrees) | identity | Rotation of the effect at the `hardpoint` of the line above. The values are angles about the X, Z and Y axes, in this order. The rotation about Y is applied first, then X, then Z. |

### 5.5 `[impulse]`

Read by client and server. The server pushes and damages nearby objects, the client pushes nearby debris away from a point of the host. The client does nothing unless `radius` and `force` are both above 0.0001. The server runs it as an [explosion](archetypes-and-equipment.md#explosion-equipment-solar-ship-and-explosion-files) with this `radius`, `impulse` and `hull_damage`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `hardpoint` | cstr | empty | Hardpoint of the host from which objects are pushed away. If it does not exist, nothing happens. |
| `force` | float | 0 | Strength of the push at the centre. It falls evenly to 0 at `radius`. The client multiplies it by [`fuse_impulse_scale`](decomp_extended.md#effects) (0.1). |
| `radius` | float | 0 | Objects within this distance of the centre, in metres, are pushed. |
| `damage` | float | 0 | Server only: hull damage. |
| `pos_offset` | float x3 | `0, 0, 0` | Offset from the `hardpoint`. It is rotated the opposite way to `pos_offset` of the other actions, because the inverse orientation of the hardpoint is used. |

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
| `[damage_root]` | `damage_type` | `absolute` or other | other | `absolute` in `[damage_root]`: damage that would destroy the object is not applied. `absolute` in `[damage_group]` and `[damage_hp_attachment]`: the part loses all hit points above `hitpoints`; write it in lower case there. Any other value: damage can destroy the object or part. |
| | `hitpoints` | int | 0 | Damage in hit points: to the hull in `[damage_root]`, to the part in `[damage_group]` and `[damage_hp_attachment]`. With `damage_type = absolute`, the last two use it as the hit points that remain. |
| `[destroy_group]` | `group_name` | cstr | empty | Collision group that is destroyed or damaged: `obj` of a `[CollisionGroup]`. `random`: an intact group is picked at random. Not in `[damage_group]`. |
| | `fate` | `debris` \| `disappear` | none | What happens to the destroyed part. `debris`: it breaks off. `disappear`: it vanishes. `loot`: equipment becomes loot, only in `[destroy_hp_attachment]`. Write lower case, because other spellings have no effect. |
| `[damage_group]` | `group_name` | cstr | empty | Collision group to damage. `random` is not supported. |
| | `damage_type` | `absolute` or other | other | See the note below. Case-sensitive. |
| | `hitpoints` | int | 0 | Damage. |
| `[destroy_hp_attachment]` | `hardpoint` | cstr | empty | Hardpoint whose equipment is destroyed or damaged. `random`: intact equipment is picked at random. Not in `[damage_hp_attachment]`. |
| | `fate` | `debris` \| `disappear` \| `loot` | none | What happens to the equipment. Case-sensitive; other words have no effect. |
| `[damage_hp_attachment]` | `hardpoint` | cstr | empty | Hardpoint whose equipment is damaged. `random` is not supported. |
| | `damage_type` | `absolute` or other | other | See the note below. Case-sensitive. |
| | `hitpoints` | int | 0 | Damage. |
| `[tumble]` | `ang_drag_scale` | float | 1.0 | Factor on the angular drag. |
| | `turn_throttle_x`, `turn_throttle_y`, `turn_throttle_z` | float, float | 0, 1 | Turn input on this axis: a random value between the two numbers. Original: always 0 to 1 ([GA-225](../retail_bugs_fixed.md#ga-225)). |
| | `throttle` | float, float | 0, 0 | Throttle: a random value between the two numbers. |
| | `engine_kill` | bool | false | `true`: engine is switched off. |
| `[make_invincible]` | `turn_on` | bool | true | `true`: object becomes invincible. `false`: it can be damaged again. |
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
