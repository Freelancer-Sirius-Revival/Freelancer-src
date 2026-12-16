---
title: Alchemy effects for wing trails and ship explosions
summary: Trace a wing trail and an explosion from INI nicknames to Alchemy emitters, particle lifetimes and draw calls.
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
---

To swap the Defender's wing trails or the flash of a Rogue fighter's explosion, change `vis_effect` in the INI files. To shorten a trail or keep the flash visible after the hull breaks apart, edit the particle lifetime in the Alchemy file (`.ale`).

## Effect definitions and particle rendering

Equipment or explosion data selects an `[Effect]`. Its `vis_effect` names a `[VisEffect]` that supplies the Alchemy file, the effect's CRC and the textures. Changing this reference leaves the original sound and light settings intact.

```mermaid
flowchart TD
  Trail["Wing trail equipment"] -->|particles| Eff["[Effect]"]
  Explosion["Ship explosion"] -->|effect| Eff
  Eff -->|vis_effect| Vis["[VisEffect]"]
  Eff --> Other["Optional sound and light"]
  Vis --> Ale["Load the named effect from the .ale file"]
  Ale --> Emit["Emit particles"]
  Emit --> Draw["Draw sprites, beams or meshes"]
  %% anchor Eff -> EffectArch::ParseValue
  %% anchor Vis -> CParticleEffect::CreateAlchemyNodes
  %% anchor Ale -> AlchemyImpl::CFXEffectLibrary::LoadALE
  %% anchor Emit -> AlchemyImpl::CFXEmitterBase::UpdateEmitter
  %% anchor Draw -> AlchemyImpl::AlDrawContext::Draw
```

### Alchemy node types

[[src/Engine/Alchemy/ComponentFactory.cpp]] registers three kinds of Alchemy nodes.

| Role | Node names in `.ale` | Purpose |
|---|---|---|
| Emitters (3) | `FxSphereEmitter`, `FxConeEmitter`, `FxCubeEmitter` | Spawn particles inside a sphere, cone or box with ramped pressure, lifespan and frequency. |
| Fields (7) | `FxAirField`, `FxGravityField`, `FxCollideField`, `FxRadialField`, `FxTurbulenceField`, `FLBeamField`, `FLDustField` | Modify live particles with drag, gravity, collisions, radial forces, turbulence or beam/dust rules. |
| Appearances (8) | `FxBasicAppearance`, `FxParticleAppearance`, `FxRectAppearance`, `FxPerpAppearance`, `FxOrientedAppearance`, `FxMeshAppearance`, `FLDustAppearance`, `FLBeamAppearance` | Render particles as camera-facing sprites, oriented quads, ribbons/beams, dust streaks or `.3db` meshes. |

## Defender wing trails

At the [Defender's full engine speed](#/guide/ship-anatomy) of 80 m/s, a wing tip travels about 32 m during the original particle lifetime of 0.398498 s. A lifetime of 0.1 s leaves only the last 8 m of motion to draw. The visible streak fades before that limit.

:::media media/alchemy-effects/wing_trails.png
caption: Follow the faint streak from the lower wing tip. With a 0.1 second lifetime it fades close to the wing, while both engine plumes stay the same length.
alt: Matched rear views of the Defender. Two long wing trails extend past the exhaust on the left. On the right the trails fade just behind the tips.
recipe: tools/harnesses/fl_probe/scenarios/scene_alchemy_contrail.ini
:::

### Hardpoints and equipment nicknames

In `DATA/SHIPS/loadouts.ini`, the Navy loadout `li_n_li_elite_loadout01` mounts the same equipment on two [Defender hardpoints](#/guide/ship-anatomy).

```ini
equip = contrail01, HpContrail01
equip = contrail01, HpContrail02
```

Look up the first name in `DATA/EQUIPMENT/select_equip.ini`. The second name on each line must exist on the ship model.

```ini
[AttachedFX]
nickname = contrail01
particles = li_contrail
use_throttle = true
```

The client looks up `particles` with [[FindEffectArch]] and attaches an instance at each mount. The two bright exhaust plumes between the wings come from the engine's settings in `engine_equip.ini`.

### Swapping one or both trails

`particles` selects this section in `DATA/FX/effects.ini`.

```ini
[Effect]
nickname = li_contrail
effect_type = EFT_ENGINE_CONTRAIL
vis_effect = li_contrail
```

The two names happen to match here. The first identifies the effect that equipment requests. The second selects a visual definition in `DATA/FX/MISC/misc_ale.ini`.

```ini
[VisEffect]
nickname = li_contrail
alchemy = fx\misc\li_contrail.ale
effect_crc = 40189439
textures = fx\beam.txm
```

To try the game's other contrail, change just `vis_effect = gf_contrail01` in the existing `[Effect]`. Its `[VisEffect]` already pairs `gf_contrail01.ale` with CRC `-167668398`. Leave `particles = li_contrail` in the equipment. This changes every use of that effect.

To compare trails **on the same ship**, add these definitions and replace only the `HpContrail02` entry in `li_n_li_elite_loadout01`. Every ship that spawns with this Navy loadout keeps the original trail on `HpContrail01`. The player's [saved equipment](#/guide/engine-and-light-upgrades?section=save-records-before-and-after-the-switch) is separate.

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

### Throttle response and trail length

Restore the original loadout and `vis_effect = li_contrail`, then open `DATA/FX/MISC/li_contrail.ale` in an ALE editor. In `ALEffectLib`, node 1 is the `FxCubeEmitter` named `li_contrail_Cube.emt`. [[AlchemyImpl::CFXEffectObject::BindRec8Associates]] connects it to node 2, the `FLBeamAppearance` named `li_contrail.app`. That node joins the particles into a strip textured with `beam_6` from `fx\beam.txm`.

With `use_throttle = true`, [[src/Freelancer/Client/Space/Effects/ClientEquipFX.cpp|the equipment update]] passes the ship's throttle to [[CParticleEffect::SetIntensity]]. Alchemy calls this input **outer time**. Here it ranges from 0 to 1. Each outer key selects a track that can itself vary with the emitter's age in seconds.

Node 1 has four throttle keys for `Emitter_Frequency`. Each sets a constant emission rate for that throttle setting.

| Throttle input | Particles per second before LOD scaling |
|---|---|
| 0 | 3.10 |
| 0.5 | 0 |
| 0.54054 | 30.07 |
| 1 | 30.02 |

At exactly half throttle the emitter stops adding points. Just above 54% it samples the wing's path about 30 times per second. At that rate the original lifetime covers roughly 12 samples per wing, the shorter one about three. Reducing the frequency instead spaces the points farther apart and can leave corners in turns.

When the client stops a trail, [[CParticleEffect::Kill]] shuts off the emitters first. Existing points can still fade out, but the client limits the remaining effect time to one second by default. If a long trail disappears abruptly, check `max_time_after_stop` under `[Effects]` in `decomp_extended.ini` as well as the particle lifetime in the ALE.

:::excerpt AlchemyImpl::CFXEmitterBase::UpdateEmitter
from: m_Pressure = \(float\)set->PressureRamp
to: \(float\)set->FrequencyRamp->Eval
caption: Each update samples launch speed, particle lifetime and emission rate at the same throttle and emitter age.
:::

To reproduce the comparison, change the **value** of the only `Emitter_InitLifeSpan` key from `0.398498` to `0.1` seconds. Keep the key time and both slopes. If an editor also shows a default of `2`, [[AlchemyImpl::CFXAnimatedSingle::Eval]] uses that fallback only for a track without keys. [[AlchemyImpl::CFLBeamAppearance::EvalRingParams]] samples opacity and width using particle age divided by lifetime, so the fade fits into the shorter distance too.

## Rogue fighter explosion

In the Badlands capture (`scene_anatomy_badlands.ini`), a Liberty Rogue fighter (`fc_lr_pi_fighter_d1`) breaks apart in the upper left. Select stage `s05`, turn on **Mask** and step from draw **192** through **194**. Hexagonal rings, a bright flare and sparks appear over fragments already visible in `s02`.

:::frame media/scene-rendering-frame-anatomy/li01-badlands/frame.json
caption: Draws 192–194 build the explosion. Draws 223 and 224 add the two long trails stretching to the lower right.
recipe: tools/harnesses/fl_probe/scenarios/scene_anatomy_badlands.ini
stage: s05
:::

### Replacing the flash in the INI files

In `DATA/MISSIONS/npcships.ini`, `fc_lr_pi_fighter_d1` uses `ship_archetype = pi_fighter`. Follow the ship's explosion entry to find the particle effect.

| File under `DATA` | Section | Link |
|---|---|---|
| `SHIPS/shiparch.ini` | `[Ship] pi_fighter` | `explosion_arch = explosion_co_fighter` |
| `FX/explosions.ini` | `[Explosion] explosion_co_fighter` | `effect = explosion_co_fighter, 0` |
| `FX/effects_explosion.ini` | `[Effect] explosion_co_fighter` | `vis_effect = gf_explosion_co_ship01` |
| `FX/EXPLOSIONS/explosions_ale.ini` | `[VisEffect] gf_explosion_co_ship01` | `alchemy = fx\explosions\gf_explosion_co_ship01.ale`, `effect_crc = -158725672` |

To give every use of `explosion_co_fighter` the Liberty fighter's ring and flame particles, change only `vis_effect` in the existing `FX/effects_explosion.ini` section.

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

The existing Liberty `[VisEffect]` supplies the matching ALE, CRC and texture libraries. The sound and [light animation](#/guide/object-lights-and-beam-lights) stay the same. The fragment count and breakup still come from `num_child_pieces = 20` and `process = shatter` in `explosions.ini`.

### Breakup delay and particle lifetime

The `0` after `effect = explosion_co_fighter` starts the effect immediately. [[CAction_Explode::Update]] tests that delay before shattering the hull. The action picks a lifetime between 0 and 0.15 s. Omitting the delay starts the effect on the tick the action ends. A positive delay longer than the chosen lifetime can miss the effect entirely.

:::excerpt CAction_Explode::Update
from: if \(!DelayReachedThisTick\(effect.Strength\)\)
to: nullptr\);
caption: The client starts a one-shot effect at the blast position with the ship's orientation and velocity.
:::

Particles can outlive the explosion action. Restore `gf_explosion_co_ship01` and inspect the four `FxSphereEmitter` nodes in its ALE. Their names share the prefix `gf_explosion_co_ship01`.

| Emitter suffix | Texture | Timing in the original ALE |
|---|---|---|
| `flash_Sphere.emt` | `small-flare` | One initial particle lives for 0.19 s. Frequency is zero. |
| `flashbang_Sphere.emt#1.emt` | `hexagon2` | Emission falls from 50 particles/s to zero at 0.806 s. Particles born at 0.125 s live for about 1.03 s. |
| `flashbang_Sphere.emt#2.emt` | `planetflare` | Emission falls from about 100 particles/s to zero at 0.603 s. Particles born at 0.147 s live for about 3.01 s. |
| `sparks_Sphere.emt` | `small-flare` | Initial speed is 20. The unkeyed lifetime track uses its 2 s default. |

To shorten the lingering flare, select emitter 10 (`flashbang_Sphere.emt#2.emt`), paired with appearance 6 (`flashbang#2`). Change its middle `Emitter_InitLifeSpan` key from `3.008933` to `1`. Leave its time at `0.147278`. That time is the emitter's age when the particle is born. The value is how long that particle can survive. This edit leaves the first flash and the sparks alone.

### Particle draws and scene depth

[[SpaceEffectsDrawFrame]] calls [[CParticleEffect::BuildGeometry]] after the ship and asteroid meshes. [[AlchemyImpl::CAlchemy::BeginDraw]] turns off lighting and depth writes. [[AlchemyImpl::AlDrawContext::Draw]] submits the particles with the depth test still on. Fragments can therefore obscure the flash while several translucent layers add light to the same visible area.

In this capture, draws 192–239 use `SRCALPHA` and `ONE`. Draw 240 switches to `ONE` and `ONE`. [[EffectVertexBatch::Flush]] submits the bright lines across the scene in a separate batch. The [RP9 guide](#/guide/d3d8-to-d3d9-pipeline-rp9) traces those state changes to the graphics device.

## Missing effects and CRC errors

[[EffectArch::ParseValue]] resolves `vis_effect` as it reads the INI. In `freelancer.ini`, the `[Data]` entry for `fx\misc\misc_ale.ini` therefore precedes `fx\effects.ini`. A message that an effect “couldn't find [VisEffect]” points to a nickname or load order problem.

At runtime, [[CParticleEffect::CreateAlchemyNodes]] identifies the effect inside the file by CRC.

:::excerpt CParticleEffect::CreateAlchemyNodes
from: unsigned long const key
to: &m_FXEffect\);
caption: Alchemy looks up the effect by its 32-bit name CRC.
:::

`effect_crc` is the case-sensitive [[AlchemyImpl::HashNameCRC|Alchemy hash]] of the effect name **inside** the ALE. Renaming a file changes the `alchemy` path. Renaming an internal effect requires a new CRC. If the log says “could not find alchemy effect”, check the selected file and that name together.

To check a hash tool, enter `li_contrail`. Alchemy's CRC table gives `40189439`. For `gf_explosion_co_ship01` a tool that prints unsigned integers gives `4136241624`, the same 32 bits as `-158725672` in the INI.

## Throttle-dependent effects in the original client

The decomp fixes two throttle-dependent rendering bugs in the original client ([EN-021](../retail_bugs_fixed.md#en-021) and [EN-022](../retail_bugs_fixed.md#en-022)). Both fixes are always active.

| Original symptom | Always-on fix and code path |
|---|---|
| At half throttle, each puff of a Kusari battleship's engine glow turns from white to orange as it ages. | [[AlchemyImpl::CRampColorRamp::EvalPacked]] uses the throttle input to interpolate between the outer colour keys. At half throttle the puffs stay pale peach. |
| A Rheinland battleship's engine smoke stays at the nozzle even though the second key moves the emitter. | [[AlchemyImpl::CFXAnimatedTransform::UpdateChannelFlags]] examines every key before treating a channel as constant. At full throttle the smoke starts about 10 m farther along the emitter's Z axis. |
