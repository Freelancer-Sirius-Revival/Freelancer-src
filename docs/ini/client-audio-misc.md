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
| `nickname` | nickname | none | Name of the sound. |
| `file` | string | none | Audio file. If a section has several `file` lines, the last one counts. A missing file is logged only when the sound is loaded. |
| `attenuation` | number -> int | `0` | Volume of the sound in decibels, from `-96` to `0` (full volume). Values outside this range are limited and log `attenuation out of valid range (0, -96)`. Values below `-128` or above `127` give a wrong result. |
| `range` | number [, number] | `-1, -1` (unset) | Distance range of the sound: `range = <min>[, <max>]`. Beyond `max` it is not heard. Without `max` it is `min * 30`. Negative `min` sets both to `-1` (no range). `min >= max` logs `invalid range`. |
| `persistent` | string | not persistent | Sound stays loaded during one phase of the game: `space` or `gameflow` (case-insensitive). Any other value logs `unknown 'persistent' value` and is ignored. |
| `type` | string | `normal` | Category of the sound. It selects the volume option in `PerfOptions.ini`: `normal` (`audio_sfx`), `interface` (`audio_interface`), `voice` (`audio_voice`), `music` (`audio_music`) or `ambience` (`audio_ambient`), case-insensitive. Any other value logs `unknown 'type' value`. |
| `streamer` | bool | `false` | `true`: file is streamed instead of loaded as a whole. |
| `is_2d` | bool | `false` | `true`: sound has no position in space (2D). |
| `pitch_bendable` | bool | `false` | `true`: Doppler effect and engine can change the pitch of the sound. |
| `crv_pitch` | number -> int | off | Random pitch in percent: each time the sound plays, its pitch changes by a whole number between `-N` and `+N` (`N` from `1` to `127`). `0` or negative: no change. This key also switches `pitch_bendable` on. |
| `lod1` | nickname | none | Nickname of the sound that is played instead at lower sound detail (`sound_level_of_detail`). This key **also** sets `lod2`. An unknown name is noticed only when the sound is played. |
| `lod2` | nickname | none | Nickname of the sound that is played instead at the lowest sound detail. Write it after `lod1`, because `lod1` overwrites it. |

---

## 2. Voice profiles (`[Voice]`, `[Sound]`)

`[Data] voices = <file>`; `LoadClientVoicesINI` ([Voice.cpp](../../src/Freelancer/Client/Common/Audio/Voice.cpp)). A `[Voice]` section opens a profile; the `[Sound]` (alias `[VoiceSound]`) sections that follow it describe that profile's messages.

### 2.1 `[Voice]`

Read by `CVoiceProfile::ReadVoiceSection`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | nickname | none | Name of the voice. |
| `extend` | string (<=127 chars) | none | Adds the following `[Sound]` sections to an existing voice with this name. **This `[Voice]` section then does not create a voice.** If the name is unknown, the following sections are ignored and log `[Sound] listed outside [Voice] block`. |
| `script` | string, **repeated** | none | Adds a script name to this voice. |

A profile whose nickname is already registered is dropped together with the `[Sound]` sections that follow it (the first definition wins). For a new profile the loader looks for `<Data>\audio\<nickname>.utf`; when that file exists, the loader takes the audio of every message from it by message id and ignores the per-message `file` keys below.

### 2.2 `[Sound]` / `[VoiceSound]` (inside a profile)

Read by `CVoiceProfile::ReadSoundSection`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `msg` | nickname | none (required) | Name of the voice line. Scripts and missions use it to play the line. Section without `msg` is ignored and logs `missing [Sound] msg parameter`. If a voice has the same name twice, the **first** line counts. |
| `file` | string | none | Audio file of the voice line. **Write `msg` before `file`**, because the file belongs to the last `msg` before it. Without one, the file is stored under message id 0. |
| `priority` | int | `0` | Priority of the voice line. Possible values are -128 to 127. Value is not checked. |
| `attenuation` | int | `0` | Attenuation of the voice line. Possible values are -128 to 127. Value is not checked. |
| `duration` | - | - | No effect. |

---

## 3. `SoundCFG.ini`

Fixed name `audio\SoundCFG.ini`, loaded at the end of `LoadClientINIData` ([DataConfigProgress.cpp](../../src/Freelancer/Client/Core/DataConfigProgress.cpp)) by `LoadClientSoundCfgINI` ([SoundConfig.cpp](../../src/Freelancer/Client/Common/Audio/SoundConfig.cpp)). Only the `[CFG]` section is read; other sections of the file (for example reverb definitions) are ignored here. The "ducking" settings lower sound effects, music, ambience and ducked voice sources while a real-time cutscene (RTC) or a message to the player plays in the comm window. `ducking_comm_*` lowers only comm messages between others while such a message plays ([ClientSoundMixer.cpp](../../src/Freelancer/Client/Common/Audio/ClientSoundMixer.cpp)). Levels are in decibels (`0` = unchanged, negative = quieter), times in seconds. Every value is a number; none is validated.

| Key | Default | Meaning |
|---|---|---|
| `COCKPIT_ATTENUATION` | `0` | Volume change in dB of effects and ambient sounds from outside the cockpit during flight. A negative value makes them quieter. |
| `ducking_rtc_down_by` | `-10` | Volume change in dB of music, ambient sounds and script sounds during real-time cutscenes. A negative value makes them quieter. |
| `ducking_rtc_down_time` | `0.25` | Seconds in which volume changes at the start of a cutscene. Volume also returns to normal in this time. |
| `ducking_rtc_up_time` | `1` | No effect, because the return to normal volume uses `ducking_rtc_down_time`. |
| `ducking_spaceflight_down_by` | `-6` | Volume change in dB of effects, music and ambient sounds while comm window plays a message to the player. A negative value makes them quieter. |
| `ducking_spaceflight_down_time` | `0.2` | Seconds in which volume changes at the start of the message. |
| `ducking_spaceflight_up_time` | `0.75` | Seconds in which volume returns to normal after the message. |
| `ducking_comm_down_by` | `-6` | Volume change in dB of messages between others while comm window plays a message to the player. A negative value makes them quieter. |
| `ducking_comm_down_time` | `0.25` | Seconds in which volume changes at the start of the message. |
| `ducking_comm_up_time` | `0.25` | Seconds in which volume returns to normal after the message. |
| `music_fade_time` | `3` | Default music fade time in seconds. |
| `cross_fade_silence` | `-96` | Level in dB to which old music fades when new music starts. |
| `spaceflight_dialogue_pan_range` | `90` | How far a comm voice is panned towards its speaker. A higher value pans it more. `180`: full angle to the speaker is used. `90`: half of it ([HUDComm.cpp](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp)). |
| `spaceflight_dialogue_pan_factor` | `20` | Strength of the pan of a comm voice. A higher value pans it more at the same angle. |
| `ear_doppler_factor` | none | Strength of the Doppler effect. Without this key the game does not set it. |
| `ear_rolloff_factor` | none | How quickly sounds get quieter with distance. A higher value makes them quieter sooner. Without this key the game does not set it. |

No program reads these keys of the original's file: `default_crv_attenuation`, `default_crv_pitch`, `default_loop_style`, `default_reverb`, `master_ambient`, `master_interface`, `master_music`, `master_sfx` and `master_voice` in `[CFG]`, and the section `[reverb]`.

---

## 4. Effect types and LOD (`[EffectType]`, `[EffectLOD]`)

These two sections are part of the visual-effects file named by `[Data] effects`; the other sections of that file (`[Effect]`, `[VisEffect]`, `[BeamSpear]`, `[BeamBolt]`) are described in [client-world-fx-effects.md](client-world-fx-effects.md). The dispatcher is `EffectArchLoadINI` ([EffectArch.cpp](../../src/Freelancer/Client/Common/Graphics/EffectArch.cpp)); the parsers are in [EffectTypes.cpp](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp).

### 4.1 `[EffectType]`

Overrides the built-in parameters of one effect type. The built-in values (table 4.3) apply to every type not mentioned.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | string | none | Effect type that the following keys change: one of the 47 `EFT_*` names of table 4.3 (case-sensitive). Write it first, because keys before it are ignored. An unknown name logs `EffectTypes: unknown type`, and the following keys then change the type of the section before, if there is one. |
| `priority` | number | per type | Effects of this type are drawn if this value is at least `1 - generic_effect_perf` (see [client-ui-config.md](client-ui-config.md#32-performance-option-keys)). A higher value shows them at lower effect detail too. |
| `generic_priority` | number | per type | Priority of the simple form of a particle effect. If `priority` is too low for the effect detail and this value is not, the effect starts with the generic visual of its archetype instead of the full one. |
| `lod_type` | string | per type | Row of `[EffectLOD]` that sets at which size effects of this type fade: `EFT_LOD_TRAIL`, `EFT_LOD_WEAPON`, `EFT_LOD_SMALL`, `EFT_LOD_MEDIUM`, `EFT_LOD_LARGE` or `EFT_LOD_SMALL_DISTANT` (case-insensitive). Any other value, also `EFT_LOD_NONE`, changes nothing. |
| `radius` | number | per type | Radius of the effect for visibility and level of detail. A negative value logs an error and counts as `1.0`. |
| `visibility` | string | per type | `EXIST_OFFSCREEN`: effect continues while it is off screen. Any other word: it ends when it is off screen. |
| `update` | string | per type | `UPDATE_OFFSCREEN`: effect is also updated while it is off screen. Any other word: it is updated only while visible. |
| `run_time` | number | per type | Run time in seconds. With a negative value, such as `-1` of continuous effects, the effect runs until it is ended. |
| `fps` | number | - | No effect. |
| `pbubble` | number, number | per type | Range in which effects of this type are drawn, `near, far`. Effect is drawn up to a distance of `near + (far - near) * generic_effect_perf`, measured to its edge. `[Effects] distance_scale` multiplies both values. If far is below near, `pbubble ranges backwards` is logged and the values still count. |

### 4.2 `[EffectLOD]`

[EffectTypes.cpp](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp). The **first key must be `type`**; if it is not, the section is ignored.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `type` | string | none | Row to define: `lod_type_trail`, `lod_type_weapon`, `lod_type_small`, `lod_type_medium`, `lod_type_large` or `lod_type_small_distant` (case-insensitive). `none` is not accepted. An unknown name logs `invalid LOD type` and ends the section. |
| `max_lod_screen_size` | number | `-1` | Size on screen from which the effect has full intensity. Size is radius / distance, scaled by the camera. |
| `min_lod_screen_size` | number | `-1` | Size on screen at which the effect starts to fade in. Intensity rises evenly from 0 at this size to 1 at `max_lod_screen_size`. |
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
| `file` | string | none | Texture archive (`.txm`) that is loaded. Empty value, or the same name as in the previous `file` (case-insensitive), is ignored. If the archive cannot be opened, `file not found` is logged. After `file`, select a texture again with `texture_name`. |
| `name` or `texture_name` (synonyms) | string | none | Selects the texture by name inside the loaded archives (CRC-32 of the name). A texture that is not found logs `missing texture`; the current texture is then empty. Logs `shape definition never followed texture` if the previous texture selection was not followed by a shape. |
| `shape_name` | string (<=23 chars) | none | Starts a new shape on the selected texture. Without a following `dim` it covers the whole texture. If no texture is selected, `'shape_name' field must be preceeded by valid 'texture_name' field` is logged. |
| `tex_shape` | string | none | Creates a shape that has the name of this texture and covers the whole texture. Texture is not selected for the following lines. Missing texture is skipped. |
| `dim` | 4 numbers | none | Rectangle of the shape that `shape_name` has just started: `dim = x, y, w, h` (see 5.3). All four values are required, further values have no effect. Only one `dim` per `shape_name` is possible. A `dim` without `shape_name` before it logs an error and is ignored. |

### 5.2 `[Shape]` section (repeated)

Each `[Shape]` defines a region on the most recent `[Texture]`. Without a selected texture the loader logs `bad texture id`.

Read by `ShapeDB::ReadShapeSection`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `name` or `shape_name` | string (<=23 chars) | none (required) | Shape name. A section without a name logs `no shape name was specified`. |
| `x`, `y` | number | `0` | Top left corner of the rectangle. |
| `w`, `h` | number | `0` | Size of the rectangle. |
| `upper_left`, `lower_right` | number, number | - | No effect. |
| `dim` | 4 numbers | - | Sets `x`, `y`, `w` and `h` together. Omitted values are `0`, further values have no effect. |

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
| `nickname` | nickname | none (required) | Name of this debris type for other files, for example explosion definitions. |
| `trail` | nickname | none | Trail effect of each piece. |
| `lifetime` | number [, number] | min `0`, max `3.4e38` | `lifetime = <min>[, <max>]` in seconds. Each piece gets a random value between them. With one value both are the same. A second value below the first counts as the first. |
| `explosion` | nickname | none | Explosion that is played when a piece ends by exploding. |
| `death_method` | string | `vanishing` | How a piece ends: `exploding` plays `explosion`, `vanishing` removes the piece (case-insensitive). Any other value changes nothing. A vanishing piece that has once been out of view or beyond its LOD distance is removed as soon as its minimum lifetime is over. |
| `linear_drag` | number | `0` | Linear drag. Value is not checked. |
| `angular_drag` | number ×3 | `0, 0, 0` | Angular drag per axis. Values are not checked. |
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
| `nickname` | string (<=127 chars) | none | Name of the curve (case-insensitive). Duplicate name is an error, and the curve is not created. |
| `type` | string | none | Type of the values: `FLOAT`, `COLOR` or `INTEGER` (case-insensitive). Any other value shows an error box, and this section is skipped. |
| `point` | **repeated**; `x, value` | none | One point of the curve. `x`: position along the curve, normally rising (not checked). `value`: number for `FLOAT`. For `INTEGER` and `COLOR` the value is cut to a 32-bit integer. Curve can have up to 1024 points, further points are ignored. |

---

## 9. Mission-created solars: `Universe\MissionCreatedSolars.ini`

Fixed name, relative to the Data path; loaded once, on first use ([MissionCreatedSolars.cpp](../../src/Freelancer/Client/Space/Environment/MissionCreatedSolars.cpp)). It gives position and info-card text for bases that missions create at runtime and which therefore have no `[Object]` in a system file; the nav map uses it ([NNNavMapUpdate.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMapUpdate.cpp)). A missing file means no entries.

`[MissionCreatedSolar]` (repeated section):

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `base` | nickname | none | Nickname of the base. |
| `ids_info` | number -> int | none | String-resource id of the infocard. |
| `pos` | number ×3 | none | Position in the system: `x, y, z`. |

Each record requires `base`, `ids_info` and `pos` in any order. Repeat all three for another base in the same section. If a base occurs more than once, the first record is used.

`[MissionCreatedNonDockableSolar]` (repeated section) gives the info-card text of a mission solar that has no base. The stock file has no such section.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | nickname | none | Nickname of its `[MsnSolar]`. |
| `ids_info` | number -> int | none | String-resource id of the infocard. |

---

## 10. Planet-ring file (`CPlanetRing::Load`)

A solar object in a system file can name a ring with `ring = <zone nickname>, <file>` ([ClientSolarGameobj.cpp](../../src/Freelancer/Client/Space/Objects/ClientSolarGameobj.cpp), see [`[Object]`](world-data.md#25-object)). The `<file>` is read by `CPlanetRing::Load` ([PlanetRing.cpp](../../src/Freelancer/Client/Space/Environment/PlanetRing.cpp)); the zone must exist in the active system (without it the log reads `planet ring must have zone` and no ring is built). The ring is a flat band between the zone's two sizes, drawn as a mesh.

### 10.1 `[TexturePanels]`

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `file` | string, **repeated** | none | Shape database ([section 5](#5-shape-databases-texture-and-shape)) with ring textures, relative to Data. |

### 10.2 `[Exterior]`

Read by `CPlanetRing::ParseExteriorSection`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `color` | number ×3 | `255, 255, 255` | Colour of the ring: R, G, B, each `0 ... 255`. |
| `shape` | string | none | Shape of the ring, from the `[TexturePanels]` databases. An unknown name logs `shape ... not found for rings`. |
| `detail_shape` | string | none | Optional second shape that is drawn over the first as detail. It is left out if the texture detail option of the game is low. |
| `detail_tile` | number, number | `10, 2` | How often the detail shape repeats across and along the ring. Fractions of the second value are cut off. |
| `opacity` | number | `1.0` | Opacity of the ring. |
| `thickness_edge`, `inner_edge`, `outer_edge` | number | - | Set in the original's files, not read. |
| `fade_range` | number, number | - | Set in the original's files, not read. |
| `num_segments` | number -> int | `32` | Number of segments around the ring. With more segments it looks rounder. `0` or less: ring is not drawn. |
| `transition_dist` | number | `150` | Ring clouds fade out over this distance outside the ring: above, below, beyond its outer radius and inside its inner radius. |

### 10.3 `[Clouds]` (repeated)

Each section adds one cloud layer to the ring. [NebulaClouds.cpp](../../src/Freelancer/Client/Space/Environment/NebulaClouds.cpp) reads the same keys as a [nebula `[Clouds]` section](client-world-fx.md).

---

## 11. Territory captions: `universe\territory.ini`

Decomp only, from HD Edition. The file is not in the stock game. It replaces the arrival caption, the text with the name of the system that the client shows after a jump or launch. `LoadTerritoryCaptions` ([NNArrivalText.cpp](../../src/Freelancer/Client/NeuroNet/NNArrivalText.cpp)) reads it before the first caption. A system without an entry keeps the normal caption.

A `format` is text with at most two `%s`: the first is the name of the system, the second the name of the house. `%%` is a percent sign. With another `%` the caption is left out and the log has an error. Commas are allowed; behind each the game puts one blank.

| Section | Key | Type | Default | Meaning |
|---|---|---|---|---|
| `[Settings]` | `caps` | bool | `true` | Captions are in capital letters. |
| | `codepage` | string or int | code page of Windows | Code page of the texts in this file: `utf-8`, `oem`, `mac` or a number. Write it before the first `format`. |
| `[Systems]` | `format` | string | none | Caption for the `systems` lines below it. New `format` applies to the lines after it. |
| | `systems` | list of nicknames (repeated) | none | Systems with this caption. `li01-li05` is a range. Its numbers have as many digits as the first one. |
| `[Houses]` | `format` | string | none | Caption for all systems of the section. The last one counts, and it can follow the systems. |
| | `house_id` | int | 0 | String id of the house name for the `systems` lines below it. `0`: no name. |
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
