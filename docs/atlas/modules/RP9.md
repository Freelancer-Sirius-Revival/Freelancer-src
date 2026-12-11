---
module: RP9
subjects: [rendering]
---
The render pipeline on Direct3D 9: [[CDirectX9]] implements the engine's render pipeline interface, which the original built on Direct3D 8: devices, buffers, textures, state caches, lights and vertex conversion, with a database of hardware quirks.

## Entry points
- [[CDirectX9]]: the pipeline implementation.
- [[IRenderPipeline]]: the interface it implements.
- [[src/Engine/RP9/StateCache.cpp]]: the render-state and light caches.
