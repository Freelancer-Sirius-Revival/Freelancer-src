---
title: Frame draw order, draw buckets and mesh submission
summary: The order in which the client draws a space frame and a base room frame, the near and distant draw buckets, and the selection of meshes and materials for each draw, with captured frames near Planet Manhattan, in the Badlands and in the Manhattan bar.
cover: media/frame-draw-order/cover.svg
schematic: media/frame-draw-order/schematic.svg
tags: [Rendering, Cameras]
audience:
  - contributors
  - modders
symbols:
  - CGameCamera::DrawScene
  - CHUDCamera::DrawSceneAndHUD
  - CRenderManager
  - EngBase::CEngineObject
  - CFVMeshPart
  - CMaterialBatcher
  - CBackdropMaterial
  - CEnvMapMaterial
  - CAtmosphereMaterial::Submit
  - CRoomRuntime::Draw
  - CDeformInstance::DrawParts
  - EnqueueObject
  - CSpaceApp::DrawSpaceFrame
depends_on: []
pipeline_test: false
---

## Scope

This guide documents the order in which the client draws a space frame and a base room frame, and how it selects the mesh and the materials of each draw.

| Part | Code | Section |
|---|---|---|
| Draw order of a space frame, near and distant draw buckets | [[CGameCamera::DrawScene]], [[EnqueueObject]], [[CHUDCamera::DrawSceneAndHUD]] | [Space frame order](#/guide/frame-draw-order?section=space-frame-order) |
| Captured space frames near Planet Manhattan and inside the Badlands nebula | [[CSphereAnim::Draw]], [[CAtmosphereMaterial::Submit]] | [Manhattan](#/guide/frame-draw-order?section=manhattan-frame-dissection), [Badlands](#/guide/frame-draw-order?section=fog-and-asteroids-in-the-badlands) |
| Draw order of a base room frame, captured in the Manhattan bar | [[CRoomRuntime::Draw]] | [Bar and job board](#/guide/frame-draw-order?section=bar-and-job-board-frame-dissection) |
| Level of detail, face groups and material batching | [[CRenderManager::RenderInstance]], [[CFVMeshPart::Draw]], [[CMaterialBatcher]] | [Mesh submission](#/guide/frame-draw-order?section=mesh-submission-and-material-selection) |

`RP9.dll` executes each draw on a Direct3D 9 device; the [RP9 guide](#/guide/d3d8-to-d3d9-pipeline-rp9) documents its render states, streams and draw functions.

Difference from the original: `[Space] default_draw_range` is 40 km (original 20 km) and `[Space] object_query_range` is 150 km (original 10 km). [Deviations](../deviations.md) lists both.

The frame captures in this guide are draw-by-draw dissections. The viewer groups consecutive draws into **stages** by caller and render state. **Mask** shows the pixels one draw changes. **Trace draws** lists the earlier draws at a picked point of the finished frame, including draws that later draws cover.

## Space frame order

[[TickClientFrame]] calls the update of the active client state ([game loop](#/guide/game-loop)). In space, [[CSpaceApp::Update]] runs the simulation, opens the scene with [[BeginClientRenderFrame]] and calls [[CSpaceApp::DrawSpaceFrame]]. [[CGameCamera::BeginFrame]] clears colour and depth and applies the viewport. The camera draws the world and the HUD, then [[Win3DDrawAll]] draws the interface windows, text and cursor, and [[PresentClientRenderFrame]] presents the frame.

```mermaid
flowchart TD
  Begin["CSpaceApp starts rendering"] --> Clear["Clear colour and depth"]
  Clear --> Scene["Select visible objects and sort draw buckets"]
  Scene --> Stars["Star sphere and distant geometry"]
  Stars --> Near["Nearby meshes, asteroids and fog"]
  Near --> Fx["Particles and screen effects"]
  Fx --> Sun["Sun corona and flare"]
  Sun --> Hud["Clear depth for the HUD"]
  Hud --> UI["Interface, text and cursor"]
  UI --> Present["Present frame"]
  %% anchor Begin -> CSpaceApp::Update
  %% anchor Clear -> CGameCamera::Clear
  %% anchor Scene -> CGameCamera::DrawScene
  %% anchor Stars -> DrawDistantBucket
  %% anchor Near -> DrawNearBuckets
  %% anchor Fx -> SpaceEffectsDrawFrame
  %% anchor Sun -> CGameCamera::ScaleEnvironmentEffects
  %% anchor Hud -> CHUDCamera::DrawSceneAndHUD
  %% anchor UI -> Win3DDrawAll
  %% anchor Present -> PresentClientRenderFrame
```

[[CHUDCamera::DrawSceneAndHUD]] calls [[CGameCamera::DrawScene]] for the world, sun and flare, clears only the depth buffer when the HUD option is on, and then draws the HUD. HUD meshes therefore depth-test against each other but not against the world. The [flight HUD guide](#/guide/flight-hud?section=two-ways-of-drawing) lists the parts of the HUD that are drawn here and those that [[Win3DDrawAll]] draws.

### Near and distant draw buckets

[[CGameCamera::DrawScene]] passes each candidate object to [[EnqueueObject]], which puts it into one of five lists called **draw buckets** or rejects it. The candidates are:

- small solars within `[Space] object_query_range` (150 km) of the camera, found in the spatial partition of solars;
- every large solar and the object of the HUD waypoint;
- every ship, guided missile, mine, countermeasure, loot item and debris object of the client object lists, each class behind its scene layer and game option.

| Condition in [[EnqueueObject]] | Bucket |
|---|---|
| Distance at least the draw range (`[Space] default_draw_range`, 40 km): only a solar, only when the camera is not fully inside a nebula, the object is not inside a nebula, and [[CClientGameobj::PickLOD]] with the far plane `[Space] distant_far_plane` (250 km) returns a visible object that is not in the group `LOD_GROUP_CULLED` | 2 |
| Distance below the draw range, object inside the fog of the nebula that controls the camera's fog | 1 |
| Distance below the draw range, otherwise | 0 |
| Distance below 200 m | 0, or 1 when the camera is inside or partly inside a nebula |
| Equipped object whose archetype has the `Nomad` flag | Bucket above plus 3: 0 becomes 3, 1 becomes 4 |

[[EnqueueObject]] rejects objects that fog hides. When the camera is fully inside a nebula, these are all objects outside it. When the camera is outside, these are the objects deep inside a nebula.

For a moon, planet or sun without a star sphere, [[EnqueueObject]] subtracts the squared radius from the squared distance. [[SortBuckets]] sorts each bucket by this value, farthest first, so a large planet can be drawn after a station whose centre is closer.

[[CGameCamera::SelectFieldControllers]] selects the nebula that controls the fog and puts the other nebulae into bucket 2. Asteroid bands within the draw range go into bucket 0, farther ones into bucket 2. For planet rings this limit is 5 km shorter. [[CGameCamera::DrawScene]] then draws:

1. [[StarSphereDraw]]: the star sphere, unless the camera is fully inside a nebula. [[CFLAppearance::DrawStarsphere]] applies the camera rotation and no translation, so the star sphere stays centred on the camera. [[CBackdropMaterial::Submit]] turns depth test and depth writes off.
2. [[DrawDistantBucket]]: bucket 2 at the distant far plane, with depth test and depth writes off for each object. Distant planets add colour and leave no depth value.
3. [[DrawNearBuckets]]: the ordinary far plane with depth test and depth writes on. Outside a nebula it draws the fog shell of the controlling nebula, bucket 1, the nebula exterior, bucket 0, the cloud panels of planet rings, asteroid fields and bucket 3. Inside a nebula it draws buckets 0 and 3, the fog overlay, the sun billboards, bucket 1, the shell of the exclusion zone, asteroid fields, bucket 4 and the cloud panels. Partly inside, the fog shell comes before the overlay and the nebula exterior after the sun billboards.
4. [[SpaceEffectsDrawFrame]]: particles and screen effects. Inside a nebula the fog colour is black for these draws.
5. [[CGameCamera::ScaleEnvironmentEffects]]: sun spikes, corona and lens flare.

In a jump tunnel, [[CGameCamera::DrawScene]] draws only the tunnel, the player's ship and its effects.

:::excerpt CGameCamera::DrawScene
from: SortBuckets\(\)
to: DrawNearBuckets\(cam\)
caption: DrawScene sorts the buckets, draws the star sphere unless the camera is fully inside a nebula, then the distant and the near pass.
:::

:::media media/frame-draw-order/draw-buckets.svg
caption: Bucket assignment with the default ranges in open space. The Defender at 2 km and Newark Station at 12 km are in bucket 0. The planet at 90 km is in bucket 2. The second Defender at 90 km is beyond the draw range and not drawn. Draw order: star sphere, planet, station, Defender.
alt: A Defender at 2 km and Newark Station at 12 km enter bucket 0. At 90 km the planet enters bucket 2 and a second Defender is excluded. Draw order is star sphere, distant planet, station, then nearby ship.
symbols: [EnqueueObject, SortBuckets, DrawDistantBucket, DrawNearBuckets]
:::

In a system without `space_farclip`, [[SpaceResetFarClip]] sets the draw range to `[Space] default_draw_range` and the ordinary far plane 1 km beyond it. With `space_farclip`, [[SpaceSetFarClip]] sets the far plane to that value and the draw range 1 km short of it. `[Space] distant_far_plane` applies to bucket 2, the star sphere, asteroid bands, and the fog shell and exterior of nebulae. The [Space settings](../ini/decomp_extended.md#space) describe the `[Space]` keys.

## Manhattan frame dissection

The capture is a 335-draw frame near Planet Manhattan in New York (Li01).

:::frame media/scene-rendering-frame-anatomy/li01-planet/frame.json
caption: A 335-draw frame near Manhattan. Draw 94 completes the planet surface, draws 95 to 98 add the atmosphere and draw 99 is the first ship mesh.
recipe: tools/harnesses/fl_probe/scenarios/scene_anatomy_planet.ini
stage: s03
:::

| Stage | Draws | Caller and content |
|---|---|---|
| `s01` | 1–15 | [[CBackdropMaterial::Submit]]: star sphere. |
| `s02` | 16–26 | Distant asteroid band, nebula fog shell and glow billboards of distant suns, depth test off. |
| `s03` | 27–94 | Solars in bucket 0: stations and docking ring, then the Manhattan surface (87–94). |
| `s04` | 95–98 | Manhattan atmosphere. |
| `s05` | 99–248 | [[CClientShipGameobj::SubmitDraw]]: the dreadnought, two wings of fighters and the player's ship. |
| `s06` | 249–259 | [[SpaceEffectsDrawFrame]]: ten Alchemy draws and one screen-quad batch. |
| `s07` | 260–263 | [[CStarSphere::Draw]]: sun spikes and corona. [[CStarSphere::DrawFlare]]: lens flare. Depth test is off, so the glow covers the planet's rim. |
| `s08`, `s09` | 264–273 | [[Win3DImmedBatchFlushAll]] and [[CNNMainButton::Draw]]: first interface draws after the depth clear. |
| `s10`, `s11` | 274–285 | [[CommChannel::DrawPortrait]]: King's head in a 98 × 98 viewport. [[CommDrawStatic]]: static over the portrait in the full viewport. |
| `s12`, `s13` | 286–335 | [[CHUD_Core::Draw]]: HUD meshes. [[UIOverlayPrepPipeline]]: text. [[MouseFrameUpdate]]: cursor. |

Manhattan is within the draw range and in bucket 0. Its surface is drawn after the stations and the docking ring because of the radius subtraction in [[EnqueueObject]].

[[CHUDCamera::DrawSceneAndHUD]] clears the depth buffer after draw 263. [[CDeformInstance::DrawParts]], which also draws the bar characters, issues seven of the portrait draws. They depth-test against each other and not against the planet and the ships.

### Planet surface and atmosphere

[[CSphereAnim::Draw]] projects six cube faces onto a sphere and draws the face that faces the camera most and its visible neighbours: four faces here, 1,024 triangles each. The material `Masked2DetailMapMaterial` ([[CDetailPassMaterial::Submit]]) draws each face twice, with different alpha test and blending.

| Draws | Material pass | Depth test | Depth writes | Blending |
|---|---|---|---|---|
| 87, 89, 91, 93 | Surface, alpha below 254 | On | On | Off |
| 88, 90, 92, 94 | Surface, alpha above 1 | On | On | On |
| 95–98 | Atmosphere, one draw per visible face | On | Off | On |
| 99 | First ship mesh | On | On | Off |

[[CAtmosphereMaterial::Submit]] scales the shell and computes the texture coordinates from the camera distance and the angle between the view direction and each normal. It keeps the depth test, so nearer geometry hides the atmosphere, and turns depth writes off, so the shell does not hide later geometry. [Deferred state changes](#/guide/d3d8-to-d3d9-pipeline-rp9?section=deferred-state-changes-in-rp9) shows how RP9 handles the depth-write requests of these four draws.

:::excerpt CAtmosphereMaterial::Submit
from: const SavedRenderState depthFunc
to: indexSpan, 0\)
caption: The two SavedRenderState objects set the depth states for this draw and restore them at the end of the function.
:::

## Fog and asteroids in the Badlands

The camera is fully inside the Badlands nebula, so [[CGameCamera::DrawScene]] draws no star sphere and no bucket 2. Because the nebula's inside fade is complete, it sets the next frame's clear colour to the nebula fog colour, `[Fog] color = 10, 7, 30` in `Li01_Badlands_Nebula.ini`. The [lighting guide](#/guide/object-lights-and-beam-lights) and the [Alchemy guide](#/guide/alchemy-effects) dissect the ships and the explosion of this frame.

| Draws | Caller and content |
|---|---|
| 1–2 | [[CStarSphere::DrawBillboard]]: the sun's glow over `#0a071e`. The intensity is the nebula's inside fade times `[NebulaLight] sun_burnthrough_intensity = 0.5`, the scale `sun_burnthrough_scaler = 1.75`. |
| 3–163 | [[DrainBucket]]: ships and fragments in bucket 1, with fog. |
| 164–190 | [[CliAsteroid::DrawCubes]]: 17 draws of field rocks. [[CliDynamicAsteroid::Draw]]: 10 draws of drifting rocks. The depth test hides the parts behind ships. |
| 191 | [[CNebulaEffect::DrawCloudsPanels]]: all nearby cloud puffs in one blended draw with depth writes off. |
| 192–241 | [[SpaceEffectsDrawFrame]] with black fog colour: particles, a beam batch and the screen quads. |
| 242–305 | After the depth clear: [[CHUDTargetableObjects::Render]] draws contact markers. [[CHUDTarget::DrawViewObject]] sets a 193 × 193 viewport for the target view at draw 272. |

[Asteroid field layers, billboard fades and nebula fog](#/guide/asteroid-fields-and-nebulae) dissects asteroid meshes in Tau-31 and fog and cloud puffs in Tau-37. [System INI files, zones, trade lanes and environment](#/guide/system-anatomy) covers their placement.

## Bar and job board frame dissection

On a base, [[UpdateGameflowBaseFrame]] draws the room and then the interface panes. It clears colour and depth before the room and only the depth buffer after draw 122, so the interface draws over the room's colour image.

:::frame media/scene-rendering-frame-anatomy/li01-bar/frame.json
caption: Manhattan bar with the job board. Stage s01 is the room, s02 to s05 the interface. The client clears depth after draw 122 and keeps the room's colour image.
recipe: tools/harnesses/fl_probe/scenarios/scene_anatomy_bar.ini
stage: s01
:::

[[CRoomRuntime::Draw]] applies the room camera, collects the lights and applies the fog. It draws the opaque geometry of all layers in layer order, then the translucent geometry of all layers, then flashlight flares, then the effects of all layers.

:::excerpt CRoomRuntime::Draw
from: CollectLights\(m_Camera\)
to: RoomBatcherEnd\(\)
caption: Light collection and the opaque pass over all layers.
:::

| Draws | Caller and content |
|---|---|
| 1–122 | Room: 48 room and prop meshes, 67 skinned body parts and 7 blended character shadows. The shadows test depth and do not write it. 22 of the 122 draws change no pixel. |
| 123–165 | [[CNNMissionVendor::Draw]] and the navigation controls: meshes for borders and rows. |
| 166 | [[CBaseRichTextWin::Draw]]: the picture beside the offer list, one quad from a 1024 × 256 `A1R5G5B5` image. |
| 167–168 | Button batch and immediate-mode batch. |
| 169–189 | [[UIOverlayPrepPipeline]]: text. [[MouseFrameUpdate]]: cursor. |

## Mesh submission and material selection

Ships, stations and interface meshes all reach [[CRenderManager::RenderInstance]]. The caller supplies the instance and an optional material override. The mesh plugin supplies the face groups, and each face group can produce several draws, for example a back-face and a front-face draw for glass.

```mermaid
flowchart TD
  Ship["Ship or station"] --> Render["RendComp selects an instance and LOD"]
  Panel["HUD or job board mesh"] --> Render
  Render --> Part["Mesh plugin walks face groups"]
  Part --> Env["Environment map override"]
  Part --> Plain["Face group material"]
  Env --> Glass["Glass back and front faces"]
  Env --> Plain
  Plain --> Kernel["Shading submits geometry"]
  Kernel --> Rp9["RP9 flushes state and draws"]
  %% anchor Ship -> CClientGameobj::SubmitDraw
  %% anchor Panel -> CClientMeshHolder::SubmitWin3DEngineInstance
  %% anchor Render -> CRenderManager::RenderInstance
  %% anchor Part -> CFVMeshPart::Draw
  %% anchor Env -> CEnvMapMaterial::Submit
  %% anchor Glass -> CEnvMapMaterial::Submit
  %% anchor Plain -> CSinglePassMaterial::Submit
  %% anchor Kernel -> CMaterial::SubmitKernel
  %% anchor Rp9 -> CDirectX9::FlushDrawState
```

### Visibility and level of detail

[[CClientGameobj::PickLOD]] returns a [[LodResult]]: `Sphere`, the visibility class of the bounding sphere, and `Group`, a distance group: 0 within the archetype's `distance_render`, 1 beyond it, `LOD_GROUP_CULLED` (2) beyond the archetype's LOD pick distance. [[CClientGameobj::SubmitDraw]] skips invisible objects and objects in group 2. When environment maps are enabled, only objects in group 0 receive the archetype's `envmap_material` as override.

[[CRenderManager::RenderInstance]] reads the transform and extent of the instance from [[EngBase::CEngineObject]]. With `DRAW_PICK_SWITCH`, it converts the view depth into a distance and selects the mesh from the `LODranges` that [[CRenderManager::SetArchetypeLODRange]] stores. It calls the selected mesh plugin and repeats this for each child instance.

:::excerpt CRenderManager::DrawSelectedLOD
from: if \(\(flags & DRAW_KEEP_CURRENT\) != 0\)
to: entry->Plugin->RenderInstance
caption: The caller keeps the current mesh, takes the first one, or lets RendComp select a level of detail.
:::

### Face groups, overrides and batching

[[CFVMeshPlugin::RenderInstance]] calls [[CFVMeshPart::Draw]] for the selected mesh. With an override, the face group's own material is stored in `context.ReplacedMaterial` and the override is submitted. [[CEnvMapMaterial::Submit]] forwards to the replaced material, or, for glass, submits two [[CMaterialImpl::DrawMesh]] draws: back faces first, then the blended front faces.

:::excerpt CFVMeshPart::Draw
from: for \(unsigned int index = 0; index < facegroupCount
to: material->Teardown
caption: Each face group binds, submits and releases its material.
:::

Two sections of `bin/DACOM.INI` control this path. [[CMaterialLibrary::InitializeBase]] reads `[MaterialMap]`, which remaps material types or assigns a class by material name. [[CMaterialBatcher::ParseBatchedMaterials]] reads `[BatchedMaterials]`; the stock entry `Type = .*OcOt` wraps the matching materials in [[CBatchedMaterial]].

[[CBatchedMaterial::ApplyVerify]] assigns a translucent material to bin 1 and every other material to bin 0, unless the material file sets the bin. [[CMaterialBatcher::Submit]] draws immediately when the bin's order key is negative and queues the draw otherwise. Bin 0 has order key -1. Bin 1 queues during the scene pass, and [[DrainBucket]] flushes it after each object. [[SpaceEffectsDrawFrame]] and [[Win3DBeginDraw]] set bin 1 to immediate submission for effects and the interface.

> **Original bug, fixed in the decomp:** [EN-246](../retail_bugs_fixed.md#en-246)
>
> Transparent parts at the same distance are drawn in an order that can change with each start of the game, for example the lamps in the bar on New Tokyo. In the decomp the order is always the same.
