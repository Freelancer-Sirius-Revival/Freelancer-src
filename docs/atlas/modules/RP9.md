---
module: RP9
subjects: [rendering]
---
[[CDirectX9]] implements the original Direct3D 8 pipeline interface on Direct3D 9. It manages devices, buffers, textures, state caches, lighting and vertex conversion, with a database of hardware quirks.

## Entry points
- [[CDirectX9]]: manages Direct3D 9 devices, buffers, textures and draw calls.
- [[IRenderPipeline]]: defines the graphics calls used by engine components.
- [[src/Engine/RP9/StateCache.cpp]]: the render-state and light caches.
