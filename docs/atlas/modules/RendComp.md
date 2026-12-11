---
module: RendComp
subjects: [rendering]
---
The renderer component: [[CRenderManager]] loads the mesh plugins, culls instances, picks levels of detail and hands mesh parts to their materials. The plugins are the VMesh, sphere and tri-mesh formats.

## Entry points
- [[CRenderManager]]: the renderer.
- [[CFVMeshPart]]: one part of a VMesh.
- [[src/Engine/RendComp/FVMeshLibrary.cpp]]: loading and packing of mesh data.
