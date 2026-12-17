---
title: Alchemy effect lookup, emitter properties and particle draws
summary: How the client resolves an [Effect] nickname to an effect in an .ale file, how emitter and appearance properties depend on throttle and age, and where particles are drawn in the frame, with the Liberty Defender wing trails and a Rogue fighter explosion as examples and the original bugs EN-021 and EN-022.
cover: media/alchemy-effects/cover.svg
tags: [Effects, Rendering, Ships]
audience:
  - modders
  - contributors
symbols:
  - EffectArch::ParseValue
  - CParticleEffect::CreateAlchemyNodes
  - AlchemyImpl::CFXEffectLibrary::LoadALE
  - AlchemyImpl::CFXEmitterBase::UpdateEmitter
  - AlchemyImpl::CFLBeamAppearance::EvalRingParams
  - CAction_Explode::Update
  - AlchemyImpl::AlDrawContext::Draw
  - CParticleEffect::SetIntensity
  - CParticleEffect::Kill
  - AlchemyImpl::CRampColorRamp::EvalPacked
  - AlchemyImpl::CFXAnimatedTransform::UpdateChannelFlags
---

## Scope

This guide documents the client data and code that turn an effect nickname into Alchemy particles.

| Part | Data and code | Section |
|---|---|---|
| Lookup from `[Effect]` to the effect in the `.ale` file | `[Effect]`, `[VisEffect]`, [[EffectArch::ParseValue]], [[CParticleEffect::CreateAlchemyNodes]] | [Effect lookup](#/guide/alchemy-effects?section=effect-lookup-from-ini-nickname-to-alchemy-effect) |
| Evaluation of `.ale` properties by throttle and age | [[CParticleEffect::SetIntensity]], [[AlchemyImpl::CFXEmitterBase::UpdateEmitter]], [[CParticleEffect::Kill]] | [Property evaluation](#/guide/alchemy-effects?section=property-evaluation-by-throttle-and-age) |
| Wing trails | `[AttachedFX] contrail01`, `li_contrail.ale` | [Wing trails](#/guide/alchemy-effects?section=defender-wing-trails) |
| Ship explosions | `[Explosion] explosion_co_fighter`, [[CAction_Explode::Update]], `gf_explosion_co_ship01.ale` | [Explosion](#/guide/alchemy-effects?section=rogue-fighter-explosion) |
| Draw order and render states of particles | [[SpaceEffectsDrawFrame]], [[AlchemyImpl::CAlchemy::BeginDraw]], [[AlchemyImpl::AlDrawContext::Draw]] | [Particle draws](#/guide/alchemy-effects?section=particle-draws-and-scene-depth) |

The decomp fixes two bugs of the original Alchemy ramp code that apply to throttle-dependent effects: [EN-021](../retail_bugs_fixed.md#en-021) and [EN-022](../retail_bugs_fixed.md#en-022). Both fixes are client-side and always active. `[Effects] max_time_after_stop` in `decomp_extended.ini` sets how long the particles of a stopped effect remain (default 1 s).

The guide is for modders who replace effects in the INI files or edit `.ale` files, and for contributors who change Alchemy or the client effect code. The examples are the wing trails of the Liberty Defender and the explosion of the Liberty Rogue fighter `fc_lr_pi_fighter_d1`. All `.ale` values are from the stock files.

## Effect lookup from INI nickname to Alchemy effect

Equipment and explosion data name an `[Effect]`. Its `vis_effect` names a `[VisEffect]`, which names the `.ale` file, the CRC of the effect inside that file and the texture libraries. `snd_effect` and `lgt_effect` of the `[Effect]` select sound and light independently of `vis_effect`.

```mermaid
flowchart TD
  Trail["[AttachedFX] particles"] -->|particles| Eff["[Effect]"]
  Explosion["[Explosion] effect"] -->|effect| Eff
  Eff -->|vis_effect| Vis["[VisEffect]<br/>alchemy, effect_crc, textures"]
  Eff --> Other["snd_effect, lgt_effect"]
  Vis --> Ale["Effect with that CRC in the .ale file"]
  Ale --> Emit["Emitters create particles"]
  Emit --> Draw["Appearances draw sprites, beams or meshes"]
  %% anchor Eff -> EffectArch::ParseValue
  %% anchor Vis -> CParticleEffect::CreateAlchemyNodes
  %% anchor Ale -> AlchemyImpl::CFXEffectLibrary::LoadALE
  %% anchor Emit -> AlchemyImpl::CFXEmitterBase::UpdateEmitter
  %% anchor Draw -> AlchemyImpl::AlDrawContext::Draw
```

| Section | Key | Effect |
|---|---|---|
| `[Effect]` | `vis_effect` | Nickname of a `[VisEffect]`. |
| `[VisEffect]` | `alchemy` | Path of the `.ale` file. |
| `[VisEffect]` | `effect_crc` | Hash of the effect name inside the `.ale` file ([[AlchemyImpl::HashNameCRC]]), as a signed integer. |
| `[VisEffect]` | `textures` | Texture library (`.txm`). The key can repeat. |

### Load order and CRC lookup

[[EffectArch::ParseValue]] looks up the `[VisEffect]` of `vis_effect` while it reads the `[Effect]`, so the files with `[VisEffect]` sections must be loaded first. In the `[Data]` section of `freelancer.ini`, `fx\misc\misc_ale.ini` and the other `*_ale.ini` files precede `fx\effects.ini` and `fx\effects_explosion.ini`. A missing `[VisEffect]` writes "[Effect] <nickname> couldn't find [VisEffect] <nickname>." to the log.

When the effect starts, [[CParticleEffect::CreateAlchemyNodes]] passes `effect_crc` to the effect library, which finds the effect by this hash.

:::excerpt CParticleEffect::CreateAlchemyNodes
from: unsigned long const key
to: &m_FXEffect\);
caption: CreateAlchemyNodes looks up the effect by the 32-bit CRC of its name.
:::

The hash is case-sensitive and covers the effect name inside the `.ale` file, not the file name. Renaming the file changes only `alchemy`; renaming the effect inside the file requires a new `effect_crc`. When no effect of the file has the hash, the log reads "could not find alchemy effect (<VisEffect nickname>) in file (<path>)".

| Effect name | Hash, unsigned | `effect_crc` in the INI |
|---|---|---|
| `li_contrail` | 40189439 | 40189439 |
| `gf_contrail01` | 4127298898 | -167668398 |
| `gf_explosion_co_ship01` | 4136241624 | -158725672 |

### Alchemy node types

[[src/Engine/Alchemy/ComponentFactory.cpp]] registers three kinds of nodes that an `.ale` file can contain.

| Kind | Node class names in `.ale` | Purpose |
|---|---|---|
| Emitters (3) | `FxSphereEmitter`, `FxConeEmitter`, `FxCubeEmitter` | Create particles inside a sphere, cone or box. |
| Fields (7) | `FxAirField`, `FxGravityField`, `FxCollideField`, `FxRadialField`, `FxTurbulenceField`, `FLBeamField`, `FLDustField` | Change live particles: drag, gravity, collisions, radial forces, turbulence, beam and dust rules. |
| Appearances (8) | `FxBasicAppearance`, `FxParticleAppearance`, `FxRectAppearance`, `FxPerpAppearance`, `FxOrientedAppearance`, `FxMeshAppearance`, `FLDustAppearance`, `FLBeamAppearance` | Draw particles as camera-facing sprites, oriented quads, beams, dust streaks or `.3db` meshes. |

The effect library section `ALEffectLib` of the `.ale` file lists the nodes of each effect by ID and pairs each emitter with an appearance. [[AlchemyImpl::CFXEffectObject::BindRec8Associates]] connects the pairs when the effect is created.

## Property evaluation by throttle and age

An animated `.ale` property has two levels: one track per **outer time** key, and each track varies with an inner time.

- **Outer time** is the value of [[CParticleEffect::SetIntensity]], clamped to 0 to 1. For an `[AttachedFX]` with `use_throttle = true`, the equipment update in [[src/Freelancer/Client/Space/Effects/ClientEquipFX.cpp|ClientEquipFX.cpp]] passes the ship's throttle.
- The inner time of an emitter property is the emitter's age in seconds. The inner time of an appearance property such as colour, alpha or size is the particle's age divided by its lifetime.

Between two outer keys, the property interpolates between the values of both tracks with the ramp's mode (step, linear or eased). The single-key tracks in the two example files have the key's value at every age. A track without keys returns its default value ([[AlchemyImpl::CFXAnimatedSingle::Eval]]); ALE editors show the default next to the keys.

[[AlchemyImpl::CFXEmitterBase::UpdateEmitter]] evaluates launch speed (`Emitter_Pressure`), particle lifetime (`Emitter_InitLifeSpan`) and emission rate (`Emitter_Frequency`) at the current outer time and emitter age. `Emitter_LODCurve` scales the number of particles.

:::excerpt AlchemyImpl::CFXEmitterBase::UpdateEmitter
from: m_Pressure = \(float\)set->PressureRamp
to: \(float\)set->FrequencyRamp->Eval
caption: Each update evaluates launch speed, particle lifetime and emission rate at the same outer time and emitter age.
:::

[[CParticleEffect::Kill]] removes the emitters of a stopped effect and reduces its remaining run time to `[Effects] max_time_after_stop` ([setting reference](../ini/decomp_extended.md#effects), default 1 s). Live particles are drawn until then, so a particle lifetime above this value does not lengthen the fade-out of a stopped trail.

## Defender wing trails

### Hardpoints and equipment nicknames

In `DATA/SHIPS/loadouts.ini`, the Navy loadout `li_n_li_elite_loadout01` mounts the same equipment on two [Defender hardpoints](#/guide/ship-anatomy). The second value of each line is a hardpoint of the ship model.

```ini
equip = contrail01, HpContrail01
equip = contrail01, HpContrail02
```

`contrail01` is an `[AttachedFX]` in `DATA/EQUIPMENT/select_equip.ini`:

```ini
[AttachedFX]
nickname = contrail01
particles = li_contrail
use_throttle = true
```

The client finds the `[Effect]` of `particles` with [[FindEffectArch]] and creates one instance at each hardpoint. The engine flames between the wings are the `flame_effect` of the engine in `engine_equip.ini`, not part of this equipment.

### Replacing the trail effect in the INI files

`particles` names this `[Effect]` in `DATA/FX/effects.ini`:

```ini
[Effect]
nickname = li_contrail
effect_type = EFT_ENGINE_CONTRAIL
vis_effect = li_contrail
```

`[Effect]` and `[VisEffect]` nicknames are separate; both are `li_contrail` here. `vis_effect` selects this section in `DATA/FX/MISC/misc_ale.ini`:

```ini
[VisEffect]
nickname = li_contrail
alchemy = fx\misc\li_contrail.ale
effect_crc = 40189439
textures = fx\beam.txm
```

`[VisEffect] gf_contrail01` in the same file is the other stock contrail (`fx\misc\gf_contrail01.ale`, `effect_crc = -167668398`). `vis_effect = gf_contrail01` in `[Effect] li_contrail` changes the trail of every equipment that names `li_contrail`.

To change one trail of one loadout, add a new `[Effect]` and `[AttachedFX]` and replace only the `HpContrail02` line in `li_n_li_elite_loadout01`. NPC ships with this loadout then have `li_contrail` on `HpContrail01` and `gf_contrail01` on `HpContrail02`. A player ship reads its equipment from the save, not from `loadouts.ini` ([save records](#/guide/engine-and-light-upgrades?section=save-records-of-the-two-engines)).

```ini
; DATA/FX/effects.ini
[Effect]
nickname = test_wing_trail
effect_type = EFT_ENGINE_CONTRAIL
vis_effect = gf_contrail01

; DATA/EQUIPMENT/select_equip.ini
[AttachedFX]
nickname = test_wing_fx
particles = test_wing_trail
use_throttle = true

; DATA/SHIPS/loadouts.ini, inside the existing [Loadout]
equip = test_wing_fx, HpContrail02
```

### Emission rate and particle lifetime in li_contrail.ale

The effect `li_contrail` in `DATA/FX/MISC/li_contrail.ale` has two nodes. Node 1 is the `FxCubeEmitter` `li_contrail_Cube.emt`. It is paired with node 2, the `FLBeamAppearance` `li_contrail.app`, which joins the particles into a strip with texture `beam_6` from `fx\beam.txm`. `Emitter_Pressure` is 0, so each particle stays where it is emitted and the strip joins the positions of the hardpoint at the emission times.

`Emitter_Frequency` of node 1 has four throttle keys, each with a constant rate. Between the keys the rate is interpolated with ease-in-out, so it falls from 3.10 to 0 between idle and half throttle and rises to 30 between half throttle and 54%.

| Throttle (outer time) | Particles per second before `Emitter_LODCurve` |
|---|---|
| 0 | 3.10 |
| 0.5 | 0 |
| 0.54054 | 30.07 |
| 1 | 30.02 |

`BasicApp_Alpha` of node 2 has keys for throttle 0 and 1. Over the life of a particle, alpha rises from 0 to a peak at about 20% of the lifetime and falls to 0 at the end. The peak is 0.055 at throttle 0 and 0.357 at throttle 1, so the trail is fainter at low throttle.

`Emitter_InitLifeSpan` has one key, at emitter age 0.002949 s, with the value 0.398498 s; its default 2 applies only without keys. [[AlchemyImpl::CFLBeamAppearance::EvalRingParams]] evaluates width, colour and alpha at the particle's age divided by its lifetime, so the fade-out scales with the lifetime. At the [Defender's speed](#/guide/ship-anatomy) of 80 m/s, the oldest point of the strip is 32 m behind the hardpoint with the stock lifetime and 8 m with a lifetime of 0.1 s. The visible part is shorter because alpha reaches 0 at the end of the lifetime. At 30 particles per second, the strip of each wing has about 12 points with the stock lifetime and about 3 with 0.1 s. A lower `Emitter_Frequency` places the points farther apart.

The comparison changes the value of this key from 0.398498 to 0.1 and keeps its time and slopes.

:::media media/alchemy-effects/wing_trails.png
caption: Defender from behind with the same throttle and camera. Left: stock Emitter_InitLifeSpan of 0.398498 s, both wing trails extend past the engine flames. Right: 0.1 s, the trails end just behind the wing tips. The engine flames are the same in both.
alt: Matched rear views of the Defender. Two long wing trails extend past the exhaust on the left. On the right the trails fade just behind the tips.
recipe: tools/harnesses/fl_probe/scenarios/scene_alchemy_contrail.ini
:::

## Rogue fighter explosion

### Replacing the flash in the INI files

`fc_lr_pi_fighter_d1` in `DATA/MISSIONS/npcships.ini` has `ship_archetype = pi_fighter`. Four sections select the explosion effect of that ship:

| File under `DATA` | Section | Key |
|---|---|---|
| `SHIPS/shiparch.ini` | `[Ship] pi_fighter` | `explosion_arch = explosion_co_fighter` |
| `FX/explosions.ini` | `[Explosion] explosion_co_fighter` | `effect = explosion_co_fighter, 0` |
| `FX/effects_explosion.ini` | `[Effect] explosion_co_fighter` | `vis_effect = gf_explosion_co_ship01` |
| `FX/EXPLOSIONS/explosions_ale.ini` | `[VisEffect] gf_explosion_co_ship01` | `alchemy = fx\explosions\gf_explosion_co_ship01.ale`, `effect_crc = -158725672` |

Changing `vis_effect` in `[Effect] explosion_co_fighter` to `gf_explosion_li_ship01`, the `vis_effect` of `[Effect] explosion_li_fighter`, gives every explosion that uses `explosion_co_fighter` the Liberty particles:

```ini
[Effect]
nickname = explosion_co_fighter
effect_type = EFT_EXPLOSION_SHIP
vis_effect = gf_explosion_li_ship01
snd_effect = med_explosion1
lgt_effect = elite_flash_to_red
lgt_radius = 30
lgt_range_scale = 30
```

`[VisEffect] gf_explosion_li_ship01` names its own `.ale` file, CRC and texture libraries. Sound and [light animation](#/guide/object-lights-and-beam-lights) are unchanged. `num_child_pieces = 20` and `process = shatter` in `[Explosion] explosion_co_fighter` control the breakup of the hull and do not depend on the effect.

### Effect delay in CAction_Explode

The second value of `effect` in `[Explosion]` is a delay in seconds. [[CAction_Explode::Update]] starts each effect in the update in which the elapsed time of the action reaches its delay, as a one-shot effect at the blast position with the ship's orientation and velocity. `CAction_Explode::Create` runs the first update with 0 s, so delay 0 starts the effect at once.

:::excerpt CAction_Explode::Update
from: if \(!DelayReachedThisTick\(effect.Strength\)\)
to: nullptr\);
caption: Update starts a one-shot effect at the blast position with the ship's orientation and velocity.
:::

The action's lifetime is a random value between the two values of `lifetime`, 0 and 0.15 s for `explosion_co_fighter`. The action ends in the update in which the lifetime runs out; with `process = shatter` it shatters the hull in that update. Without a delay value, the effect starts in that last update. A delay longer than the lifetime starts the effect only if the elapsed time of the last update reaches it.

### Emitter lifetimes in gf_explosion_co_ship01.ale

The effect is not attached to the action, so its particles remain after the action ends. `gf_explosion_co_ship01.ale` has four `FxSphereEmitter` nodes, each paired with one appearance. Their names begin with `gf_explosion_co_ship01`.

| Emitter suffix | Texture | Values in the stock file |
|---|---|---|
| `flash_Sphere.emt` | `small-flare` | One initial particle with a lifetime of 0.19 s. `Emitter_Frequency` is 0. |
| `flashbang_Sphere.emt#1.emt` | `hexagon2` | Emission falls from 50 particles/s at age 0 to 0 at 0.806 s. Particles emitted at age 0.125 s live 1.03 s. |
| `flashbang_Sphere.emt#2.emt` | `planetflare` | Emission falls from 100 particles/s to 0 at age 0.603 s. Particles emitted at age 0.147 s live 3.01 s. |
| `sparks_Sphere.emt` | `small-flare` | Launch speed 20. `Emitter_InitLifeSpan` has no keys, so particles live for its default of 2 s. |

The longest-lived particles are those of emitter node 10 (`flashbang_Sphere.emt#2.emt`), paired with appearance node 6 (`flashbang#2`). In its `Emitter_InitLifeSpan`, the key time 0.147278 is the emitter age at which a particle is emitted, and the value 3.008933 is that particle's lifetime. Changing this value to 1 shortens the `planetflare` particles and leaves the other three emitters unchanged.

### Particle draws and scene depth

[[CGameCamera::DrawScene]] calls [[SpaceEffectsDrawFrame]] after the ship and asteroid meshes. [[SpaceEffectsDrawFrame]] calls [[CParticleEffect::BuildGeometry]] for each visible effect. [[AlchemyImpl::CAlchemy::BeginDraw]] turns off lighting and depth writes, and [[AlchemyImpl::AlDrawContext::Draw]] submits the particles with the depth test on. Hull fragments therefore hide the particles behind them, and particles do not hide each other: with additive blending, overlapping particles add their light.

In the Badlands frame capture, `fc_lr_pi_fighter_d1` explodes in the upper left. Draws 192 to 239 of stage `s05` are particle effects with blend factors `SRCALPHA` and `ONE`. Draw 240 uses `ONE` and `ONE`: [[EffectVertexBatch::Flush]] submits the bright lines across the scene in a separate batch. The [RP9 guide](#/guide/d3d8-to-d3d9-pipeline-rp9) documents how these render states reach the graphics device.

:::frame media/scene-rendering-frame-anatomy/li01-badlands/frame.json
caption: Draws 192 to 194 draw the explosion of the Rogue fighter: hexagonal rings, a bright flare and sparks over the hull fragments of stage s02. Draws 223 and 224 add the two long trails to the lower right.
recipe: tools/harnesses/fl_probe/scenarios/scene_anatomy_badlands.ini
stage: s05
:::

## EN-021 and EN-022: throttle keys in colour ramps and transforms

Both bugs are in the evaluation of outer keys. In the stock data they affect only engine effects, whose outer time is the throttle.

### EN-021: colour ramps blended by particle age

Original behaviour: [[AlchemyImpl::CRampColorRamp::EvalPacked]] blends the two colour tracks around the outer time with a weight from the particle's age instead of the position of the outer time between the keys, and from the later key towards the earlier one.

Effect: one stock effect has more than one outer colour key, the engine glow `gf_ku_largeengine03innerglow` of the Kusari battleship engine. From about 1% to 80% throttle, each glow puff starts white and turns orange as it ages.

Fix: `EvalPacked` weights the two tracks by the eased position of the outer time between the keys, as `CRampColorRamp::EvalRGB` does. Each puff has one colour set by the throttle: orange at idle, pale peach at half throttle, white from 81%.

:::media media/alchemy-effects/en021_engine_glow_pair.png
caption: The four engines of a Kusari battleship at half throttle, the same frame of both runs. Left, original: each glow puff starts white and turns orange. Right, EN-021 fixed: every puff is pale peach.
alt: Rear view of a Kusari battleship with four engine glows. On the left the glows have white centres and orange edges. On the right they are pale peach throughout.
recipe: tools/harnesses/fl_probe/scenarios/scene_engine_glow_ku.ini
:::

### EN-022: transform channels tested only at the first key

Original behaviour: [[AlchemyImpl::CFXAnimatedTransform::UpdateChannelFlags]] reads key 0 for every outer key of a channel, so a channel whose first key has the default value is treated as constant.

Effect: four smoke-cone emitters of the Rheinland gunboat, cruiser and battleship engines (`gf_rh_largeengine01` to `03`) have a second key that moves the emitter 10 m along its Z axis with the throttle. In the original, the smoke starts at the engine nozzle at every throttle.

Fix: `UpdateChannelFlags` examines every key. The smoke moves along the emitter's Z axis by about 1.3 m at 25% throttle, 4.3 m at 50% and 9.7 m at full throttle.

:::media media/alchemy-effects/en022_engine_smoke_pair.png
caption: The stern of a Rheinland battleship at full throttle from the side, the same frame of both runs. Left, original: the green smoke starts at the nozzle. Right, EN-022 fixed: it starts about 10 m behind the nozzle.
alt: Side view of a Rheinland battleship engine with green smoke. On the right the smoke begins farther behind the nozzle than on the left.
recipe: tools/harnesses/fl_probe/scenarios/scene_engine_smoke_rh.ini
:::
