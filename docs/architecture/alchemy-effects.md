---
title: Wing contrails and Alchemy particle effects
summary: Swap a Defender's wing trails in effects.ini or shorten them by changing one particle lifetime in li_contrail.ale.
audience:
  - modders
  - contributors
symbols:
  - EffectArch::ParseValue
  - CParticleEffect::CreateAlchemyNodes
  - AlchemyImpl::CFXEffectLibrary::LoadALE
  - AlchemyImpl::CFXEmitterBase::UpdateEmitter
  - AlchemyImpl::CFLBeamAppearance::EvalRingParams
---

The Liberty Defender leaves two thin streaks behind its wing tips. You can swap both streaks for another effect in `effects.ini`. To keep their appearance but shorten them, edit the particle lifetime in `li_contrail.ale`. The two bright exhaust plumes between the wings have separate settings in `engine_equip.ini`.

## Wing trail length

These captures use the same ship, camera and five seconds of acceleration. Only the lifetime of particles emitted by `li_contrail_Cube.emt` changes. At a given speed, cutting the lifetime to a quarter leaves roughly a quarter of the ship's recent path visible.

:::media media/alchemy-effects/wing_trails.png
caption: Follow the faint streak from the lower wing tip. With a 0.1 second lifetime it fades close to the wing, while both engine plumes stay the same length.
alt: Matched rear views of the Defender. Two long wing trails extend past the exhaust on the left. On the right the trails fade just behind the tips.
recipe: tools/harnesses/fl_probe/scenarios/scene_alchemy_contrail.ini
:::

## Hardpoints and equipment nicknames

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

The client looks up `particles` with [[FindEffectArch]] and attaches an instance at each mount. With `use_throttle = true`, [[src/Freelancer/Client/Space/Effects/ClientEquipFX.cpp|the equipment update]] passes the ship's throttle to [[CParticleEffect::SetIntensity]]. The ALE controls how its parameters respond to that input. Check the effect in flight before diagnosing a missing trail at rest.

## Swapping trails in the INI files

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

For a **single loadout**, copy the `[Effect]` and `[AttachedFX]` sections under new nicknames. Point the new `particles` at the new effect and change the two `equip` lines in that loadout to the new equipment. To compare wings in one flight, change just one line.

## ALE files and effect names

[[EffectArch::ParseValue]] resolves `vis_effect` as it reads the INI. In `freelancer.ini`, the `[Data]` entry for `fx\misc\misc_ale.ini` therefore precedes `fx\effects.ini`. A message that an effect “couldn't find [VisEffect]” points to a nickname or load order problem.

Once the effect starts, [[CParticleEffect::CreateAlchemyNodes]] uses a different key.

:::excerpt CParticleEffect::CreateAlchemyNodes
from: unsigned long const key
to: &m_FXEffect\);
caption: Alchemy looks up the effect by its 32-bit name CRC.
:::

`effect_crc` is the case-sensitive [[AlchemyImpl::HashNameCRC|Alchemy hash]] of the effect name **inside** the ALE. Renaming a file changes the `alchemy` path. Renaming an internal effect requires a new CRC. If the log says “could not find alchemy effect”, check the selected file and that name together. Negative INI values are valid signed representations of the same 32 bits.

## Emitter and appearance properties

Open `DATA/FX/MISC/li_contrail.ale` in an ALE editor. Its `ALEffectLib` entry for `li_contrail` pairs node 1 with node 2. `AlchemyNodeLibrary` holds the corresponding properties. The [[AlchemyImpl::CFXEffectObject::BindRec8Associates|node association code]] connects the emitter to the appearance that draws its particles.

| Node | Role | Properties to inspect |
| --- | --- | --- |
| 1 · `li_contrail_Cube.emt` | `FxCubeEmitter` spawns particles around the wing tip. | `Emitter_Frequency` controls emission rate. `Emitter_Pressure` sets initial speed along the emission direction. `Emitter_InitLifeSpan` controls survival time. |
| 2 · `li_contrail.app` | `FLBeamAppearance` joins successive particles into a textured strip. | Width, colour and opacity vary with particle age. The texture name `beam_6` refers to a resource in `fx\beam.txm`. |

For the comparison above, start with the original `vis_effect = li_contrail`. On node 1, open `Emitter_InitLifeSpan` and change the **value** of its only animation key from `0.398498` to `0.1` seconds. Keep the key time and both slopes. If an editor also shows a default of `2`, [[AlchemyImpl::CFXAnimatedSingle::Eval]] uses that fallback only for a track without keys.

[[AlchemyImpl::CFXEmitterBase::UpdateEmitter]] samples lifetime and frequency separately. Lowering frequency spaces the samples farther apart, which can leave corners in a turning trail. Shortening lifetime removes the oldest samples sooner. [[AlchemyImpl::CFLBeamAppearance::EvalRingParams]] divides age by lifetime, so the fade now fits into the shorter distance too.
