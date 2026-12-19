---
title: Effects and lights
summary: Alchemy particles, explosions, fuses, beams and lighting in space and on bases.
icon: effect
order: 12
guides: [alchemy-effects, object-lights-and-beam-lights, dormant-features, ship-explosions-and-debris]
---
Explosions, hits and fuse actions can start particle effects. The client looks up an [[EffectArch]] by nickname and attaches a [[CEffectBase]] instance to the game object. In alchemy.dll, [[AlchemyImpl::CFXEffectLibrary]] reads `.ale` libraries and [[AlchemyImpl::CAlchemy]] updates and draws the effect nodes. The client also places lights for systems, bases and equipment.

## Entry points
- [[CEffectBase]]: tracks references, object attachment and world transform for client effects.
- [[EffectArch]]: effect definition from an INI file.
- [[FindEffectArch]]: looks up an effect archetype by ID.
- [[CParticleEffect]]: the family of Alchemy particle effects on the client.
- [[AlchemyImpl::CAlchemy]]: updates and draws effect trees.
- [[AlchemyImpl::CFXEffectLibrary]]: loads `.ale` files and creates effects from them.
- [[CAction_Explode]]: plays the effects, debris and shattering of an `[Explosion]` on a client object.
- [[ClientFuseDB]]: client effects for destroyed parts.
- [[CEngineLight]]: Direct3D light and its attenuation curve.

## Modules
- Freelancer: effects in `src/Freelancer/Client/Space/Effects`, effect archetypes and lights in `src/Freelancer/Client/Common/Graphics`.
- alchemy: the particle engine.
- flmaterials: the appearances that draw backdrops, beams and glows.
- Server: the fuse database and the lighting of fuses on server objects.

## Data files
- DATA/FX/effects.ini [Effect] [EffectLOD]: the effect archetypes.
- DATA/FX/effect_types.ini [EffectType]: effect classes and their limits.
- DATA/FX/beam_effects.ini [BeamSpear] [BeamBolt]: the look of beams and bolts.
- DATA/FX/explosions.ini [Explosion] [Debris]: explosions and debris.
- DATA/FX/fuse.ini [fuse] [start_effect]: fuses and the effects they start.
- DATA/UNIVERSE/SYSTEMS/LI01/li01.ini [LightSource]: the lights of a system.
