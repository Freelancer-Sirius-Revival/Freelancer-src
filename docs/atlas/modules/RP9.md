---
module: RP9
subjects: [rendering]
---
[[CDirectX9]] implements the original Direct3D 8 pipeline interface on Direct3D 9. It manages devices, buffers, textures, state caches, lighting and vertex conversion, with a database of hardware quirks.

## Entry points
- [[CDirectX9]]: the pipeline implementation.
- [[IRenderPipeline]]: the interface it implements.
- [[src/Engine/RP9/StateCache.cpp]]: the render-state and light caches.
