---
module: alchemy
subjects: [effects-and-lights]
---
Alchemy loads particle effects from `.ale` files. Each effect uses a tree of emitters, fields and appearances that Alchemy updates and draws.

## Entry points
- [[AlchemyImpl::CAlchemy]]: the effect engine.
- [[AlchemyImpl::CFXEffectLibrary]]: the library of effect archetypes.
- [[src/Engine/Alchemy/Emitters.cpp]]: the emitters that spawn particles.
