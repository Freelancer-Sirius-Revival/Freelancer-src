---
module: RendComp
subjects: [rendering]
---
[[CRenderManager]] loads plugins for VMesh, sphere and tri-mesh models. It culls instances, selects levels of detail and passes mesh parts to their materials for drawing.

## Entry points
- [[CRenderManager]]: the renderer.
- [[CFVMeshPart]]: one part of a VMesh.
- [[src/Engine/RendComp/FVMeshLibrary.cpp]]: loading and packing of mesh data.
