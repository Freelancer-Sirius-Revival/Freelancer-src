---
module: Shading
subjects: [rendering]
---
Shading manages textures, creates materials by type name and animates them. Its batcher queues and sorts draw requests by material.

## Entry points
- [[CTextureLibrary]]: loads textures and finds them by name.
- [[CMaterialLibrary]]: loads and creates materials.
- [[CMaterialBatcher]]: groups draw requests by material.
