---
title: Rendering
summary: From the game's draw buckets through the engine instances, the render manager and the materials down to the Direct3D 9 pipeline.
icon: render
order: 11
guides: [scene-rendering-frame-anatomy, d3d8-to-d3d9-pipeline-rp9]
---
freelancer.exe decides what is visible and in which order; the engine DLLs draw it. Objects are instances of [[EngBase::CEngineObject]]; [[CRenderManager]] in RendComp.dll culls them, picks a level of detail and hands mesh parts such as [[CFVMeshPart]] to their materials; Shading.dll and flmaterials.dll set render state and batch the draws; RP9.dll implements [[IRenderPipeline]] on Direct3D 9 ([[CDirectX9]]).

## Start here
- [[CGameCamera::DrawScene]]: the camera's draw of the world in space.
- [[CClientGameobj::SubmitDraw]]: how one game object submits its instance for drawing.
- [[EngBase::CEngineObject]]: the engine component: archetypes, instances and the joint tree.
- [[CRenderManager]]: the renderer: mesh plugins, culling and levels of detail.
- [[CFVMeshPart]]: one part of a mesh: hook-up to materials, prepare and draw.
- [[CMaterialBatcher]]: queues and sorts the submits of batched materials.
- [[IRenderPipeline]]: the interface every draw goes through.
- [[CDirectX9]]: the Direct3D 9 implementation of the pipeline.

## Where it lives
- Freelancer: the scene draw and draw queue in [[src/Freelancer/Client/Space/SceneObjDraw.cpp]], meshes and materials of the client in `src/Freelancer/Client/Common/Graphics`.
- EngBase: engine instances, hardpoints and animation.
- RendComp: the render manager and the mesh plugins.
- Shading: materials, textures and the batcher.
- flmaterials: the game's own materials and appearances.
- RP9: the Direct3D 9 pipeline.
- Deformable2: the deformable meshes of characters.

## Data files
- DATA/FX/effect_types.ini [EffectType]: the draw order classes of effects.
- DATA/SOLAR/stararch.ini [star] [star_glow] [lens_flare]: the stars and their glows.
