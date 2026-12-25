---
title: Rendering
summary: Draw order, engine instances, materials and the Direct3D 9 pipeline.
icon: render
order: 11
guides: [game-loop, thorn-scenes, alchemy-effects, asteroid-fields-and-nebulae, frame-draw-order, d3d8-to-d3d9-pipeline-rp9]
---
freelancer.exe selects visible objects and sets the draw order. [[EngBase::CEngineObject]] stores model archetypes and instances. In RendComp.dll, [[CRenderManager]] culls instances, selects a level of detail and submits mesh parts such as [[CFVMeshPart]] to their materials. Shading.dll and flmaterials.dll set render state and batch draw calls. RP9.dll implements [[IRenderPipeline]] using Direct3D 9 ([[CDirectX9]]).

## Entry points
- [[CGameCamera::DrawScene]]: renders the space scene from the current camera.
- [[EnqueueObject]]: checks visibility and assigns objects to draw buckets.
- [[DrainBucket2Special]]: draws distant objects with depth testing and writes disabled.
- [[DrainMeshAndAsteroids]]: restores depth testing and orders nearby meshes, fog and asteroid fields.
- [[CClientGameobj::SubmitDraw]]: submits one object instance to the renderer.
- [[EngBase::CEngineObject]]: archetypes, instances and joint hierarchy.
- [[CRenderManager]]: mesh plugins, culling and level selection.
- [[CFVMeshPart]]: binds materials, prepares and draws one mesh part.
- [[CMaterialBatcher]]: queues and sorts draw requests by material.
- [[CDirectX9]]: implements `IRenderPipeline` on Direct3D 9.

## Modules
- Freelancer: scene queues in [[src/Freelancer/Client/Space/SceneObjDraw.cpp]] and client meshes and materials in `src/Freelancer/Client/Common/Graphics`.
- EngBase: engine instances, hardpoints and animation.
- RendComp: the render manager and the mesh plugins.
- Shading: materials, textures and the batcher.
- flmaterials: the game's own materials and appearances.
- RP9: the Direct3D 9 pipeline.
- Deformable2: character mesh deformation.

## Data files
- DATA/FX/effect_types.ini [EffectType]: size, priority and update rules of each effect type.
- DATA/SOLAR/stararch.ini [star] [star_glow] [lens_flare]: the stars and their glows.
