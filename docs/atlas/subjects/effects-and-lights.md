---
title: Effects and lights
summary: Particle effects of the Alchemy engine, the client's effect objects on ships and equipment, explosions and fuses, beams, and the lights of systems and bases.
icon: effect
order: 12
guides: [dormant-features]
---
Particle effects are Alchemy effects: alchemy.dll reads `.ale` effect libraries ([[AlchemyImpl::CFXEffectLibrary]]) and updates and draws their node trees ([[AlchemyImpl::CAlchemy]]). The client wraps each running effect in a [[CEffectBase]] attached to a game object, picked by nickname from the effect archetypes ([[EffectArch]]). Explosions, hit effects and fuse actions start such effects; lights are engine lights the client places for systems, bases and equipment.

## Start here
- [[CEffectBase]]: the base of the client's effects: reference count, attachment to an object, world transform.
- [[EffectArch]]: one effect archetype of the effects ini files.
- [[FindEffectArch]]: the lookup of an effect archetype by id.
- [[CParticleEffect]]: the family of Alchemy particle effects on the client.
- [[AlchemyImpl::CAlchemy]]: the effect engine: node trees, update, draw.
- [[AlchemyImpl::CFXEffectLibrary]]: loads `.ale` files and creates effects from them.
- [[CAction_Explode]]: an exploding object: effects, debris and shatter.
- [[ClientFuseDB]]: the client's fuses, the effect side of destroyed parts.
- [[CEngineLight]]: a light for the engine: the Direct3D light and its attenuation curve.

## Where it lives
- Freelancer: effects in `src/Freelancer/Client/Space/Effects`, effect archetypes and lights in `src/Freelancer/Client/Common/Graphics`.
- alchemy: the particle engine.
- flmaterials: the appearances that draw backdrops, beams and glows.
- Server: the fuse database that decides when the effects run.

## Data files
- DATA/FX/effects.ini [Effect] [EffectLOD]: the effect archetypes.
- DATA/FX/effect_types.ini [EffectType]: effect classes and their limits.
- DATA/FX/beam_effects.ini [BeamSpear] [BeamBolt]: the look of beams and bolts.
- DATA/FX/explosions.ini [Explosion] [Debris]: explosions and debris.
- DATA/FX/fuse.ini [fuse] [start_effect]: fuses and the effects they start.
- DATA/UNIVERSE/SYSTEMS/LI01/li01.ini [LightSource]: the lights of a system.
