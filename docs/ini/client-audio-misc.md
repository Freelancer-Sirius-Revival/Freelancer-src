# Client configuration: sound, voices, effect types, shape databases and other tables

This page documents the client files for sound archetypes, voice profiles, `SoundCFG.ini`, effect types and LOD, shape databases, debris, dynamic asteroids, graphs, mission-created solars and planet rings. The guide [Sound, music and voice](../architecture/sound-and-voice.md) documents how the client uses the sound files and has examples for a mod. For other client settings, see [input and display](client-ui-config.md), [windows and HUD](client-ui-config-windows.md) and [system visuals](client-world-fx.md).

## File locations and loading order

The client resolves paths under `[Data]` in `Freelancer.ini` against the [Data directory](parsers.md#file-path-resolution) (default `..\Data`). The table also lists files the client opens by name.

On this page a *number* is a [`float`](parsers.md#conventions-used-in-the-other-pages) and a *nickname* an `id`.

| File | Located by | Read by | Section |
|---|---|---|---|
| sound archetypes | `[Data] sounds` | `LoadClientSoundArchINI` | 1 |
| voice profiles | `[Data] voices` | `LoadClientVoicesINI` | 2 |
| `audio\SoundCFG.ini` | fixed name | `LoadClientSoundCfgINI` | 3 |
| effect type and LOD tables | inside the `[Data] effects` file | `LoadEffectTypeSection`, `LoadEffectLODSection` | 4 |
| shape databases | various | `ShapeDB::Load` | 5 |
| debris | `[Data] debris` | `LoadDebrisArchFile` | 6 |
| dynamic asteroids | `[DynamicAsteroids]` sections of asteroid-field files | `CliDynamicAsteroid::ParseINI` | 7 |
| graphs | `[Data] igraph` | `GraphLibraryLoad` | 8 |
| `Universe\MissionCreatedSolars.ini` | fixed name | `LoadMissionCreatedSolars` | 9 |
| planet-ring file | solar `ring` key | `CPlanetRing::Load` | 10 |
| `universe\territory.ini` | fixed name | `LoadTerritoryCaptions` | 11 |

---

## 1. Sound archetypes (`[Sound]`)

`[Data] sounds = <file>`; loaded by `LoadClientSoundArchINI` ([ClientSoundArch.cpp](../../src/Freelancer/Client/Common/Audio/ClientSoundArch.cpp)), keys parsed by `CClientSoundArch::ParseValue`. Only `[Sound]` sections are read; each defines one sound archetype. The `[Data] sounds` key may be repeated to load several files.

A section without `nickname` (or whose nickname is empty) is skipped with `Sound has no nickname`. If the same nickname is defined again, the earlier archetype is **redefined** from the new section (warning `Redefining sound`); two different spellings with the same hash are a collision error and the second is dropped.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | nickname | none | Name of the sound archetype; the hash is the lookup key (also kept as text). |
| `file` | string | none | Audio file passed to the sound manager. A later `file` in the same section replaces the earlier one. Not validated here (a missing file is only reported when the sound is loaded). |
| `attenuation` | number -> int | `0` | Attenuation in decibels, from `-96` to `0` (full volume). Values outside this range are limited to it with the warning `attenuation out of valid range (0, -96)`; values below `-128` or above `127` give a wrong result. |
| `range` | number [, number] | `-1, -1` (unset) | Audible distance: `range = <min>[, <max>]`. If `max` is omitted it is `min * 30`. A negative `min` resets both to `-1` (unset). A warning `invalid range` is logged when `min >= max`. |
| `persistent` | string | not persistent | `space` or `gameflow` (case-insensitive): keep the loaded sound across the space / game-flow phase. Any other value logs `unknown 'persistent' value` and is ignored. |
| `type` | string | `normal` | Volume category: `normal`, `interface`, `voice`, `music`, `ambience` (case-insensitive; the spelling is `ambience`). The category selects which user volume (`audio_sfx`, `audio_interface`, `audio_voice`, `audio_music`, `audio_ambient` in `PerfOptions.ini`) applies. Other values log `unknown 'type' value`. |
| `streamer` | bool | `false` | Stream the file instead of loading it. |
| `is_2d` | bool | `false` | Play as a non-positional (2D) sound. |
| `pitch_bendable` | bool | `false` | Allow Doppler/engine pitch bending of the sound. |
| `crv_pitch` | number -> int | off | Random pitch variation in percent: each time the sound plays, its pitch changes by a whole number between `-N` and `+N` (`N` from `1` to `127`; `0` or negative = no variation). Also turns `pitch_bendable` on. |
| `lod1` | nickname | none | Nickname of another sound archetype used as the lower-detail variant; sets **both** LOD slots. Not validated (an unknown name is resolved at play time). |
| `lod2` | nickname | none | Second LOD slot only. |

---

## 2. Voice profiles (`[Voice]`, `[Sound]`)

`[Data] voices = <file>`; `LoadClientVoicesINI` ([Voice.cpp](../../src/Freelancer/Client/Common/Audio/Voice.cpp)). A `[Voice]` section opens a profile; the `[Sound]` (alias `[VoiceSound]`) sections that follow it describe that profile's messages.

### 2.1 `[Voice]`

Read by `CVoiceProfile::ReadVoiceSection`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | nickname | none | Profile name (hash is the key; the text is kept). |
| `extend` | string (<=127 chars) | none | Name of an existing profile. When present, **this `[Voice]` section does not create a profile**: the following `[Sound]` sections are added to the named profile instead (an unknown name means the following sections are rejected with `[Sound] listed outside [Voice] block`). |
| `script` | string, **repeated** | none | A script name appended to the profile's script list. |

A profile whose nickname is already registered is dropped together with the `[Sound]` sections that follow it (the first definition wins). For a new profile the loader looks for `<Data>\audio\<nickname>.utf`; when that file exists, the loader takes the audio of every message from it by message id and ignores the per-message `file` keys below.

### 2.2 `[Sound]` / `[VoiceSound]` (inside a profile)

Read by `CVoiceProfile::ReadSoundSection`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `msg` | nickname | none (required) | Message id of the line (the nickname that scripts and missions use to request this voice line). A section without `msg` is dropped with `missing [Sound] msg parameter`. A message id already defined in the profile keeps its **first** definition. |
| `file` | string | none | Audio file for the message. **Order matters:** the file is attached to the message id known at the time the `file` line is read, so `msg` must come **before** `file`; a `file` before `msg` is stored under message id 0. |
| `priority` | int | `0` | Playback priority, stored as a signed byte. Not validated. |
| `attenuation` | int | `0` | Volume attenuation, stored as a signed byte. Not validated. |
| `duration` | - | - | Accepted and ignored. |

---

## 3. `SoundCFG.ini`

Fixed name `audio\SoundCFG.ini`, loaded at the end of `LoadClientINIData` ([DataConfigProgress.cpp](../../src/Freelancer/Client/Core/DataConfigProgress.cpp)) by `LoadClientSoundCfgINI` ([SoundConfig.cpp](../../src/Freelancer/Client/Common/Audio/SoundConfig.cpp)). Only the `[CFG]` section is read; other sections of the file (for example reverb definitions) are ignored here. The "ducking" settings lower sound effects, music, ambience and ducked voice sources while a real-time cutscene (RTC) or a message to the player plays in the comm window. `ducking_comm_*` lowers only comm messages between others while such a message plays ([ClientSoundMixer.cpp](../../src/Freelancer/Client/Common/Audio/ClientSoundMixer.cpp)). Levels are in decibels (`0` = unchanged, negative = quieter), times in seconds. Every value is a number; none is validated.

| Key | Default | Meaning |
|---|---|---|
| `COCKPIT_ATTENUATION` | `0` | Level added to every sound-effect and ambient source that is not a cockpit source while an in-flight camera sets the HUD audio mode. |
| `ducking_rtc_down_by` | `-10` | Ducking level during real-time cutscenes. |
| `ducking_rtc_down_time` | `0.25` | Time to reach the ducked level in a cutscene. |
| `ducking_rtc_up_time` | `1` | Time to return to normal after a cutscene. |
| `ducking_spaceflight_down_by` | `-6` | Ducking level of effects, music and ambience while a message to the player plays in the comm window. |
| `ducking_spaceflight_down_time` | `0.2` | Time to duck. |
| `ducking_spaceflight_up_time` | `0.75` | Time to recover. |
| `ducking_comm_down_by` | `-6` | Level added to comm messages between others while a message to the player plays in the comm window. |
| `ducking_comm_down_time` | `0.25` | Time to duck. |
| `ducking_comm_up_time` | `0.25` | Time to recover. |
| `music_fade_time` | `3` | Default music fade time in seconds. |
| `cross_fade_silence` | `-96` | Level treated as silence when music is cross-faded. |
| `spaceflight_dialogue_pan_range` | `90` | Scale of the comm-voice pan angle: the angle is the speaker's bearing from the listener times `range / 180` (`CommVoice::Pan`, [HUDComm.cpp](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp)). |
| `spaceflight_dialogue_pan_factor` | `20` | Pan value of a comm voice: `factor * 100 * -sin(angle) / max(cos(angle), factor * 0.01)`. |
| `ear_doppler_factor` | none | Doppler factor passed to the sound manager (`SetDopplerFactor`) when the key is present and the sound manager exists. |
| `ear_rolloff_factor` | none | Distance rolloff factor (`SetRolloffFactor`), same conditions. |

No program reads these keys of the original's file: `default_crv_attenuation`, `default_crv_pitch`, `default_loop_style`, `default_reverb`, `master_ambient`, `master_interface`, `master_music`, `master_sfx` and `master_voice` in `[CFG]`, and the section `[reverb]`.

---

## 4. Effect types and LOD (`[EffectType]`, `[EffectLOD]`)

These two sections are part of the visual-effects file named by `[Data] effects`; the other sections of that file (`[Effect]`, `[VisEffect]`, `[BeamSpear]`, `[BeamBolt]`) are described in [client-world-fx-effects.md](client-world-fx-effects.md). The dispatcher is `EffectArchLoadINI` ([EffectArch.cpp](../../src/Freelancer/Client/Common/Graphics/EffectArch.cpp)); the parsers are in [EffectTypes.cpp](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp).

### 4.1 `[EffectType]`

Overrides the built-in parameters of one effect type. The built-in values (table 4.3) apply to every type not mentioned.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | string | none | One of the 47 `EFT_*` names of table 4.3 (case-sensitive). All following keys of the section change that type. An unknown name logs `EffectTypes: unknown type` and the section's keys then modify the **previously selected** type (or nothing if there was none). Keys before the first valid `nickname` are ignored. |
| `priority` | number | per type | Compared with the effect-detail level (`1 - generic_effect_perf`, see [client-ui-config.md](client-ui-config.md#32-performance-option-keys)): an effect is allowed when the level is not above its priority. `EffectTypeWithinPerf` applies the test to splash-hit effects; particle and beam effects apply it each frame ([ParticleEffect.cpp](../../src/Freelancer/Client/Space/Effects/ParticleEffect.cpp), [BeamEffect.cpp](../../src/Freelancer/Client/Space/Effects/BeamEffect.cpp)). |
| `generic_priority` | number | per type | When `priority` is below the effect-detail level and `generic_priority` is not, a particle effect of the type starts with the archetype's generic visual instead of the full one and uses `generic_priority` as its priority. |
| `lod_type` | string | per type | `EFT_LOD_TRAIL`, `EFT_LOD_WEAPON`, `EFT_LOD_SMALL`, `EFT_LOD_MEDIUM`, `EFT_LOD_LARGE`, `EFT_LOD_SMALL_DISTANT` (case-insensitive). Any other value (including `EFT_LOD_NONE`) leaves the type unchanged. Selects the row of `[EffectLOD]` used for distance fading. |
| `radius` | number | per type | Bounding radius for visibility/LOD. A negative value logs an error and is replaced by `1.0`. |
| `visibility` | string | per type | `EXIST_OFFSCREEN` keeps the effect alive off screen; any other word sets the flag off. |
| `update` | string | per type | `UPDATE_OFFSCREEN` keeps updating off screen; any other word sets the flag off. |
| `run_time` | number | per type | Run time in seconds; table entries use `-1` for continuous effects (a negative value sets a flag on the effect archetype, see [EffectTypes.h](../../src/Freelancer/Client/Space/Effects/EffectTypes.h)). |
| `fps` | number | - | No effect. |
| `pbubble` | number, number | per type | Near and far distance (both multiplied by the effect distance scale). The per-frame visibility test of particle and beam effects passes only while the distance to the effect's near edge is below `near + (far - near) * generic_effect_perf`. A warning `pbubble ranges backwards` is logged when far < near (the values are still stored). |

### 4.2 `[EffectLOD]`

[EffectTypes.cpp](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp). The **first key must be `type`**; if it is not, the section is ignored.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `type` | string | none | Row to define: `lod_type_trail`, `lod_type_weapon`, `lod_type_small`, `lod_type_medium`, `lod_type_large`, `lod_type_small_distant` (case-insensitive). `none` is not accepted. An unknown name logs `invalid LOD type` and ends the section. |
| `max_lod_screen_size` | number | `-1` | Screen size (radius / distance, scaled by the camera) at and above which the effect is at full intensity. |
| `min_lod_screen_size` | number | `-1` | Screen size at which the fade-in starts (blend = `(size - min_lod) / (max_lod - min_lod)`, clamped to `0 ... 1`). |
| `min_screen_size` | number | `-1` | Effects smaller than this on screen are not drawn. |

### 4.3 Built-in effect types

`[EffectType]` overrides the defaults in [`s_EffectTypeTable`](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp).

| Type | priority | generic | LOD type | radius | visibility | update | run_time | pbubble |
|---|---|---|---|---|---|---|---|---|
| `EFT_NONE` | 0 | 0 | EFT_LOD_NONE | 10 | - | - | 15 | 100, 500 |
| `EFT_EXPLOSION_SMALL` | 1 | 0.5 | EFT_LOD_SMALL | 10 | - | - | 15 | 100, 500 |
| `EFT_EXPLOSION_MEDIUM` | 1 | 0.5 | EFT_LOD_MEDIUM | 50 | EXIST_OFFSCREEN | UPDATE_OFFSCREEN | 15 | 100, 500 |
| `EFT_EXPLOSION_LARGE` | 1 | 0.5 | EFT_LOD_LARGE | 100 | EXIST_OFFSCREEN | UPDATE_OFFSCREEN | 15 | 100, 500 |
| `EFT_EXPLOSION_DEBRIS` | 0 | 0 | EFT_LOD_SMALL | 10 | - | - | 15 | 100, 500 |
| `EFT_EXPLOSION_SHIP` | 1 | 0.5 | EFT_LOD_MEDIUM | 50 | - | - | 15 | 100, 500 |
| `EFT_EXPLOSION_MISSILE` | 0 | 0 | EFT_LOD_SMALL_DISTANT | 7.5 | - | - | 15 | 100, 500 |
| `EFT_EXPLOSION_MINE` | 0 | 0 | EFT_LOD_SMALL_DISTANT | 7.5 | - | - | 15 | 100, 500 |
| `EFT_MUZZLE_FLASH` | 0 | 0 | EFT_LOD_SMALL_DISTANT | 5 | - | - | 15 | 100, 500 |
| `EFT_MUZZLE_LARGE_FLASH` | 1 | 0.5 | EFT_LOD_SMALL_DISTANT | 7.5 | - | - | 15 | 100, 500 |
| `EFT_MISSILE_DRIVE` | 0.5 | 0.5 | EFT_LOD_WEAPON | 100 | EXIST_OFFSCREEN | - | -1 | 100, 500 |
| `EFT_WEAPON_PROJ` | 1 | 0.5 | EFT_LOD_WEAPON | 15 | EXIST_OFFSCREEN | - | -1 | 100, 500 |
| `EFT_WEAPON_LARGE_PROJ` | 1 | 0.5 | EFT_LOD_LARGE | 50 | EXIST_OFFSCREEN | - | -1 | 100, 500 |
| `EFT_WEAPON_IMPACT` | 0.5 | 0.5 | EFT_LOD_SMALL_DISTANT | 7.5 | - | - | 15 | 100, 500 |
| `EFT_WEAPON_LARGE_IMPACT` | 1 | 0.5 | EFT_LOD_MEDIUM | 20 | - | - | 15 | 100, 500 |
| `EFT_WEAPON_COUNTER_MEASURE` | 1 | 0.5 | EFT_LOD_SMALL_DISTANT | 7.5 | - | - | 15 | 100, 500 |
| `EFT_WEAPON_MINE` | 1 | 0.5 | EFT_LOD_MEDIUM | 20 | - | - | 15 | 100, 500 |
| `EFT_DAMAGE_HULL` | 0.5 | 0.5 | EFT_LOD_SMALL_DISTANT | 7.5 | - | - | 15 | 100, 500 |
| `EFT_DAMAGE_LARGE_SHIELD` | 1 | 0.5 | EFT_LOD_LARGE | 100 | - | - | 15 | 100, 500 |
| `EFT_DAMAGE_SHIELD` | 0.5 | 0.5 | EFT_LOD_SMALL | 5 | - | - | 15 | 100, 500 |
| `EFT_DAMAGE_CRUISE` | 0.5 | 0.5 | EFT_LOD_SMALL_DISTANT | 7.5 | - | - | 15 | 100, 500 |
| `EFT_DAMAGE_SMOKE` | 0.5 | 0.5 | EFT_LOD_MEDIUM | 20 | EXIST_OFFSCREEN | - | -1 | 100, 500 |
| `EFT_DAMAGE_LARGE_SMOKE` | 0.5 | 0.5 | EFT_LOD_LARGE | 20 | EXIST_OFFSCREEN | - | -1 | 100, 500 |
| `EFT_DEBRIS_TRAIL` | 0.5 | 0.5 | EFT_LOD_SMALL | 5 | EXIST_OFFSCREEN | - | -1 | 100, 500 |
| `EFT_ENGINE_CONTRAIL` | 0 | 0 | EFT_LOD_SMALL | 5 | EXIST_OFFSCREEN | UPDATE_OFFSCREEN | -1 | 100, 500 |
| `EFT_ENGINE_TRAIL` | 1 | 0.5 | EFT_LOD_TRAIL | 100 | EXIST_OFFSCREEN | UPDATE_OFFSCREEN | -1 | 100, 500 |
| `EFT_ENGINE_LARGE_TRAIL` | 1 | 0.5 | EFT_LOD_TRAIL | 100 | EXIST_OFFSCREEN | UPDATE_OFFSCREEN | -1 | 500, 2000 |
| `EFT_ENGINE_FIRE` | 0.5 | 0.5 | EFT_LOD_SMALL_DISTANT | 7.5 | EXIST_OFFSCREEN | - | -1 | 100, 500 |
| `EFT_ENGINE_LARGE_FIRE` | 0.5 | 0.5 | EFT_LOD_SMALL_DISTANT | 25 | EXIST_OFFSCREEN | - | -1 | 250, 1000 |
| `EFT_ENGINE_THRUSTER` | 0 | 0 | EFT_LOD_SMALL_DISTANT | 7.5 | EXIST_OFFSCREEN | - | -1 | 100, 500 |
| `EFT_EQUIP_CLOAK` | 1 | 0.5 | EFT_LOD_SMALL | 5 | - | - | -1 | 100, 500 |
| `EFT_EQUIP_LARGE_CLOAK` | 1 | 0.5 | EFT_LOD_MEDIUM | 100 | - | - | -1 | 500, 1500 |
| `EFT_EQUIP_ATTACHED` | 1 | 0.5 | EFT_LOD_LARGE | 100 | EXIST_OFFSCREEN | - | -1 | 100, 500 |
| `EFT_EQUIP_ATTACHED_LARGE` | 1 | 0.5 | EFT_LOD_LARGE | 500 | EXIST_OFFSCREEN | - | -1 | 1000, 5000 |
| `EFT_EQUIP_ATTACHED_INSANELY_LARGE` | 1 | 0.5 | EFT_LOD_LARGE | 500 | EXIST_OFFSCREEN | - | -1 | 1000, 5000 |
| `EFT_MISC_DUST` | 0.5 | 0.5 | EFT_LOD_NONE | 500 | EXIST_OFFSCREEN | UPDATE_OFFSCREEN | -1 | 100, 500 |
| `EFT_MOTION_DUST` | 1 | 1 | EFT_LOD_NONE | 500 | EXIST_OFFSCREEN | UPDATE_OFFSCREEN | -1 | 100, 500 |
| `EFT_JUMP_EFFECTS` | 1 | 0.5 | EFT_LOD_NONE | 0 | EXIST_OFFSCREEN | UPDATE_OFFSCREEN | -1 | 100, 500 |
| `EFT_JUMP_GATE_EFFECTS` | 1 | 0.5 | EFT_LOD_NONE | 0 | EXIST_OFFSCREEN | UPDATE_OFFSCREEN | -1 | 1000, 2500 |
| `EFT_LANE_ACTIVE` | 0.5 | 0.5 | EFT_LOD_NONE | 50 | EXIST_OFFSCREEN | - | -1 | 100, 500 |
| `EFT_LANE_TUBE` | 1 | 0.5 | EFT_LOD_NONE | 50 | EXIST_OFFSCREEN | - | -1 | 100, 500 |
| `EFT_LANE_SHIP` | 0.5 | 0.5 | EFT_LOD_MEDIUM | 50 | - | - | 15 | 100, 500 |
| `EFT_LANE_SHIP_TRAVEL` | 0.5 | 0.5 | EFT_LOD_MEDIUM | 50 | EXIST_OFFSCREEN | - | -1 | 100, 500 |
| `EFT_CUSTOM_EFFECTS` | 0 | 0 | EFT_LOD_LARGE | -1 | - | - | 15 | 100, 500 |
| `EFT_CODE_PROJ_EFFECT` | 1 | 0.5 | EFT_LOD_WEAPON | 15 | EXIST_OFFSCREEN | - | -1 | 100, 500 |
| `EFT_TRACTORBEAM` | 1 | 1 | EFT_LOD_NONE | -1 | EXIST_OFFSCREEN | UPDATE_OFFSCREEN | -1 | 100, 500 |
| `EFT_FLASHLIGHT` | 1 | 1 | EFT_LOD_NONE | -1 | EXIST_OFFSCREEN | - | -1 | 100, 500 |

---

## 5. Shape databases (`[Texture]` and `[Shape]`)

A *shape database* assigns names to rectangular regions of a texture. The UI, HUD, cursors, star glows and visual effects use these regions. [ShapeDB::Load(path, baseDir)](../../src/Freelancer/Client/Common/Graphics/ShapeDB.cpp) resolves paths against the supplied base directory, or uses the path unchanged if none is supplied. A failed load logs `unable to load ShapeDB file`.

Shape names are case-insensitive and limited to 23 characters. Duplicate names trigger `shape name already found` and keep the first definition. A missing shape logs `unable to find shape` when the game requests it.

| File | Named by |
|---|---|
| `mouse.ini` (also holds `[Cursor]`, see [client-ui-config.md](client-ui-config.md#6-mouse-cursors-mouseini)) | fixed name ([Mouse.cpp](../../src/Freelancer/Client/Common/Mouse.cpp)) |
| `Interface\ButtonTextures.ini` | fixed name ([ButtonMontage.cpp](../../src/Freelancer/Client/Interface/Controls/ButtonMontage.cpp)) |
| `Interface\NeuroNet\NavMap\NewNavMap\NavMapTextures.ini` | fixed name ([NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp)) |
| `Interface\UI\UITextures.ini` | fixed name ([UIScroll.cpp](../../src/Freelancer/Client/Interface/UIPage/UIScroll.cpp)) |
| `solar\StarArch.ini` | fixed name (also holds the star sections, see [client-world-fx.md](client-world-fx.md#21-star)) ([StarSphere.cpp](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp)) |
| the `shapes` file of `[HUD]` in `hud.ini` | [client-ui-config-windows.md](client-ui-config-windows.md#41-hud) |
| every `[Data] effect_shapes` file | `Freelancer.ini` |
| every `file =` of a `[TexturePanels]` section in system, nebula and asteroid-field files | [client-world-fx.md](client-world-fx.md) |

### 5.1 `[Texture]` section (repeated)

Select the texture before naming a shape. Each `dim` applies to the immediately preceding shape.

```ini
[Texture]
file         = textures\example_atlas.txm       ; texture archive to load
texture_name = example_atlas_tex                ; texture inside the archive
shape_name   = button_normal
dim          = 0, 0, 64, 64
shape_name   = button_pressed
dim          = 64, 0, 64, 64
tex_shape    = example_full_tex                 ; use the entire texture as a shape
```

Read by `ShapeDB::ReadTextureSection`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `file` | string | none | Texture archive (`.txm`) to load; the path goes to the data file system. An empty value, or the same name as the previous `file` (case-insensitive), is ignored. If the archive cannot be opened the game logs `file not found`. After `file`, select a texture again with `texture_name`. |
| `name` or `texture_name` (synonyms) | string | none | Selects the texture by name inside the loaded archives (CRC-32 of the name). A texture that is not found logs `missing texture`; the current texture is then empty. Logs `shape definition never followed texture` if the previous texture selection was not followed by a shape. |
| `shape_name` | string (<=23 chars) | none | Starts a new shape on the current texture (it covers the whole texture until a `dim` follows). Error `'shape_name' field must be preceeded by valid 'texture_name' field` without a current texture. |
| `tex_shape` | string | none | Creates a shape with the name of this texture that covers the whole texture. The texture is not selected for the following lines. A missing texture is skipped. |
| `dim` | 4 numbers | none | `dim = x, y, w, h`: sets the rectangle of the shape just started by `shape_name` (see 5.3). All four values are required; further values have no effect. A `dim` without a preceding `shape_name` logs an error and is ignored; it ends the shape (a second `dim` needs a new `shape_name`). |

### 5.2 `[Shape]` section (repeated)

Each `[Shape]` defines a region on the most recent `[Texture]`. Without a selected texture the loader logs `bad texture id`.

Read by `ShapeDB::ReadShapeSection`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `name` or `shape_name` | string (<=23 chars) | none (required) | Shape name. A section without a name logs `no shape name was specified`. |
| `x`, `y` | number | `0` | Top-left corner of the rectangle. |
| `w`, `h` | number | `0` | Size of the rectangle. |
| `upper_left`, `lower_right` | number, number | - | No effect. |
| `dim` | 4 numbers | - | Sets `x`, `y`, `w` and `h` at once. Omitted values are `0`; further values have no effect. |

### 5.3 Rectangle rules

Applied by `TexShape::SetRect` to every shape:

* `x`, `y`: if both are `<= 1` they are taken as fractions of the texture size and multiplied by the texture width/height; otherwise they are texel positions.
* `w`, `h`: if either is `0`, **both** become the full texture size. If both are `<= 1` (and non-zero) they are fractions of the texture size; otherwise texels.
* The texture coordinates are inset by `0.01` texel on every edge so that neighbouring shapes in an atlas do not bleed.

---

## 6. Debris (`[Debris]`)

`[Data] debris = <file>`; loaded by `LoadDebrisArchFile` ([Debris.cpp](../../src/Freelancer/Client/Space/Objects/Debris.cpp)); only `[Debris]` sections are read, each parsed by `ReadDebrisArch`. A file that cannot be opened logs `Failed to open debris file`. A section without `nickname` is dropped. When a nickname already exists, the **first** definition is kept and the later one is discarded with an error line.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | nickname | none (required) | Name by which other files (for example explosion definitions) refer to this debris type. |
| `trail` | nickname | none | Effect archetype attached as a trail to each piece. |
| `lifetime` | number [, number] | min `0`, max `3.4e38` | `lifetime = <min>[, <max>]` in seconds. One value sets min and max to it; if the second value is below the first, max becomes min. |
| `explosion` | nickname | none | Explosion archetype created when a piece dies by exploding. |
| `death_method` | string | `vanishing` | `exploding` or `vanishing` (case-insensitive). Any other value leaves the previous setting (the default, `vanishing`). Once a draw pass has found a vanishing piece outside the view or beyond its LOD distance, the piece is removed as soon as its remaining time is below the maximum minus the minimum lifetime. |
| `linear_drag` | number | `0` | Linear drag. Not validated. |
| `angular_drag` | number ×3 | `0, 0, 0` | Angular drag per axis. Not validated. |
| `rotation_inertia` | number ×3 | - | Set in the original's file, not read. |

---

## 7. Dynamic asteroids (`[DynamicAsteroids]`)

`[DynamicAsteroids]` is a section of asteroid-field files (`CliDynamicAsteroid::ParseINI`, [CliDynamicAsteroidGameobj.cpp](../../src/Freelancer/Client/Space/Environment/CliDynamicAsteroidGameobj.cpp)) and is documented with the rest of the asteroid-field sections in [client-world-fx.md](client-world-fx.md#35-dynamicasteroids). Dynamic asteroids are simulated only while the game option `DYN_ASTEROIDS` is on.

---

## 8. Graph library (`[IGraph]`)

`[Data] igraph = <file>`; `GraphLibraryLoad` ([GraphLibrary.cpp](../../src/Freelancer/Client/Common/Graphics/GraphLibrary.cpp)). Defines named piecewise curves (`IGraph`) that other systems sample (colour-over-time and similar). **Errors in this file raise a Windows message box** (`unable to open IGraph file`, `invalid IGraph::ElemType`, `unknown IGraph parameter`, `unable to create IGraph object (duplicate?)`).

In each `[IGraph]` section, put `nickname` first and `type` second. **Only `point` keys can follow `type`.**

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | string (<=127 chars) | none | Curve name (case-insensitive; a duplicate name is an error and the curve is not created). |
| `type` | string | none | Element type: `FLOAT`, `COLOR` or `INTEGER` (case-insensitive). Anything else shows an error box and the section is skipped. |
| `point` | **repeated**; `x, value` | none | One key of the curve. `x` is a number (the position along the curve, normally increasing; not validated). `value` is a number for `FLOAT`; for `INTEGER` and `COLOR` it is truncated to a 32-bit integer. A curve holds at most 1024 points; further points are ignored. |

---

## 9. Mission-created solars: `Universe\MissionCreatedSolars.ini`

Fixed name, relative to the Data path; loaded once, on first use ([MissionCreatedSolars.cpp](../../src/Freelancer/Client/Space/Environment/MissionCreatedSolars.cpp)). It gives position and info-card text for bases that missions create at runtime and which therefore have no `[Object]` in a system file; the nav map uses it ([NNNavMapUpdate.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMapUpdate.cpp)). A missing file means no entries.

`[MissionCreatedSolar]` (repeated section):

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `base` | nickname | none | Base nickname (hashed). |
| `ids_info` | number -> int | none | String-resource id of the infocard. |
| `pos` | number ×3 | none | System position `x, y, z`. |

Each record requires `base`, `ids_info` and `pos` in any order. Repeat all three for another base in the same section. If a base occurs more than once, the first record is used.

`[MissionCreatedNonDockableSolar]` (repeated section) gives the info-card text of a mission solar that has no base. The stock file has no such section.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | nickname | none | Nickname of the `[MsnSolar]`. |
| `ids_info` | number -> int | none | String-resource id of the infocard. |

---

## 10. Planet-ring file (`CPlanetRing::Load`)

A solar object in a system file can name a ring with `ring = <zone nickname>, <file>` ([ClientSolarGameobj.cpp](../../src/Freelancer/Client/Space/Objects/ClientSolarGameobj.cpp), see [`[Object]`](world-data.md#25-object)). The `<file>` is read by `CPlanetRing::Load` ([PlanetRing.cpp](../../src/Freelancer/Client/Space/Environment/PlanetRing.cpp)); the zone must exist in the active system (without it the log reads `planet ring must have zone` and no ring is built). The ring is a flat band between the zone's two sizes, drawn as a mesh.

### 10.1 `[TexturePanels]`

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `file` | string, **repeated** | none | Shape database ([section 5](#5-shape-databases-texture-and-shape)) holding the ring textures, resolved against the Data path. |

### 10.2 `[Exterior]`

Read by `CPlanetRing::ParseExteriorSection`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `color` | number ×3 | `255, 255, 255` | R, G, B of the ring, each `0 ... 255` (divided by 255). |
| `shape` | string | none | Shape (from the `[TexturePanels]` databases) used for the ring. An unknown name logs `shape ... not found for rings`. |
| `detail_shape` | string | none | Optional second shape drawn as detail over the first. It is left out when the texture detail option of the game is low. |
| `detail_tile` | number, number | `10, 2` | Tiling of the detail shape across and along the ring; the second value is truncated to an integer. |
| `opacity` | number | `1.0` | Ring opacity. |
| `thickness_edge`, `inner_edge`, `outer_edge` | number | - | Set in the original's files, not read. |
| `fade_range` | number, number | - | Set in the original's files, not read. |
| `num_segments` | number -> int | `32` | Number of segments around the ring (the mesh has `2 * num_segments` vertices). With `0` or less the ring is not drawn. |
| `transition_dist` | number | `150` | Width of the fade band above and below the ring zone, outside its outer radius and inside its inner radius, over which a point's immersion falls from 1 to 0; the camera's immersion sets the visibility of the ring's cloud layers. |

### 10.3 `[Clouds]` (repeated)

Each section adds one cloud layer to the ring. [NebulaClouds.cpp](../../src/Freelancer/Client/Space/Environment/NebulaClouds.cpp) reads the same keys as a [nebula `[Clouds]` section](client-world-fx.md).

---

## 11. Territory captions: `universe\territory.ini`

Decomp only, from HD Edition. The file is not in the stock game. It replaces the arrival caption, the text with the name of the system that the client shows after a jump or launch. `LoadTerritoryCaptions` ([NNArrivalText.cpp](../../src/Freelancer/Client/NeuroNet/NNArrivalText.cpp)) reads it before the first caption. A system without an entry keeps the normal caption.

A `format` is text with at most two `%s`: the first is the name of the system, the second the name of the house. `%%` is a percent sign. With another `%` the caption is left out and the log has an error. Commas are allowed; behind each the game puts one blank.

| Section | Key | Type | Default | Meaning |
|---|---|---|---|---|
| `[Settings]` | `caps` | bool | `true` | Shows the captions in capital letters. |
| | `codepage` | string or int | code page of Windows | Code page of the texts in the file: `utf-8`, `oem`, `mac` or a number. Put it before the first `format`. |
| `[Systems]` | `format` | string | none | Caption for the `systems` lines below it. A new `format` replaces it for the lines after that. |
| | `systems` | list of nicknames (repeated) | none | Systems with this caption. `li01-li05` is a range. The numbers have as many digits as the first one. |
| `[Houses]` | `format` | string | none | Caption for all systems of the section. The last one counts, and it can follow the systems. |
| | `house_id` | int | 0 | String id of the name of the house, for the `systems` lines below it. 0 shows no name. |
| | `systems` | list of nicknames (repeated) | none | Systems of the house, as in `[Systems]`. |

Example (synthetic):

```ini
[Settings]
caps = false

[Houses]
format = %s, %s
house_id = 1201
systems = li01-li04
```
