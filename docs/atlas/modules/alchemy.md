---
module: alchemy
subjects: [effects-and-lights]
---
The particle effect engine: effect libraries read from `.ale` files, node trees of emitters, fields and appearances, and their update and draw.

## Entry points
- [[AlchemyImpl::CAlchemy]]: the effect engine.
- [[AlchemyImpl::CFXEffectLibrary]]: the library of effect archetypes.
- [[src/Engine/Alchemy/Emitters.cpp]]: the emitters that spawn particles.
