---
title: Rendering
summary: Draw order, engine instances, materials and the Direct3D 9 pipeline.
icon: render
order: 11
guides: [game-loop, thorn-scenes, alchemy-effects, asteroid-fields-and-nebulae, d3d8-to-d3d9-pipeline-rp9]
---
freelancer.exe selects visible objects and sets the draw order. [[EngBase::CEngineObject]] manages model instances. In RendComp.dll, [[CRenderManager]] culls instances, selects a level of detail and submits mesh parts such as [[CFVMeshPart]] to their materials. Shading.dll and flmaterials.dll set render state and batch draw calls. RP9.dll implements [[IRenderPipeline]] using Direct3D 9 ([[CDirectX9]]).

## Entry points
- [[CGameCamera::DrawScene]]: renders the space scene from the current camera.
- [[CClientGameobj::SubmitDraw]]: how one game object submits its instance for drawing.
- [[EngBase::CEngineObject]]: archetypes, instances and joint hierarchy.
- [[CRenderManager]]: mesh plugins, culling and level selection.
- [[CFVMeshPart]]: binds materials, prepares and draws one mesh part.
- [[CMaterialBatcher]]: queues and sorts draw requests by material.
- [[IRenderPipeline]]: the interface every draw goes through.
- [[CDirectX9]]: the Direct3D 9 implementation of the pipeline.

## Modules
- Freelancer: the scene draw and draw queue in [[src/Freelancer/Client/Space/SceneObjDraw.cpp]], meshes and materials of the client in `src/Freelancer/Client/Common/Graphics`.
- EngBase: engine instances, hardpoints and animation.
- RendComp: the render manager and the mesh plugins.
- Shading: materials, textures and the batcher.
- flmaterials: the game's own materials and appearances.
- RP9: the Direct3D 9 pipeline.
- Deformable2: the deformable meshes of characters.

## Data files
- DATA/FX/effect_types.ini [EffectType]: draw order by effect type.
- DATA/SOLAR/stararch.ini [star] [star_glow] [lens_flare]: the stars and their glows.
