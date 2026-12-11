---
module: Shading
subjects: [rendering]
---
Materials and textures of the engine: the texture library, the material library that creates materials by type name, material animation, and the batcher that queues and sorts material submits.

## Entry points
- [[CTextureLibrary]]: loads and serves textures.
- [[CMaterialLibrary]]: loads and creates materials.
- [[CMaterialBatcher]]: batches material submits.
