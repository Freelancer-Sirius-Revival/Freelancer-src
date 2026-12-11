---
title: Scene rendering, three frames from start to present
summary: How a frame reaches the screen, draw by draw, in three captured scenes - a dogfight inside the Badlands nebula, Planet Manhattan with the sun and a dreadnought, and the Manhattan bar with the job board open - from the client state's Update through the draw buckets, RendComp, Shading, FLMaterials, Deformable and Alchemy down to RP9.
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
  - AlchemyImpl::CAlchemy
  - CRoomRuntime::Draw
  - CDeformInstance::DrawParts
depends_on:
  - d3d8-to-d3d9-pipeline-rp9
pipeline_test: false
---

## Purpose

This guide follows three frames of the game, each recorded draw by draw at 1600x900 by the harness's frame dissection: the main frame, a fight inside the Badlands nebula of New York (Li01) with 305 draw calls in 11 stages; the quiet frame, Planet Manhattan with the sun beyond it, a Liberty Navy dreadnought and a comm call (335 draws, 13 stages); and a base frame, the bar of Planet Manhattan with the job board open (189 draws, 5 stages). For each stage the guide names the code that submits the draws, the render state that gives them their look, and the reason for their place in the order.

Six parts take part in a 3D draw. `freelancer.exe` decides what is visible and in which order ([[CGameCamera]], the draw buckets in [[src/Freelancer/Client/Space/SceneObjDraw.cpp]], [[CClientGameobj]], the base rooms, effects, HUD and interface). `EngBase.dll` holds the instance tree ([[EngBase::CEngineObject]]). `RendComp.dll` culls instances, picks a level of detail and hands mesh parts to their materials ([[CRenderManager]]). `Deformable2.dll` draws skinned characters ([[CDeformInstance::DrawParts]]). `Shading.dll` and `flmaterials.dll` set render state and issue the draw ([[CMaterial]], [[CMaterialBatcher]], [[CEnvMapMaterial]]). `alchemy.dll` builds particle geometry ([[AlchemyImpl::CAlchemy]]). All of them draw through [[IRenderPipeline]] and [[IRPDraw]], which `RP9.dll` implements on Direct3D 9; the [RP9 guide](#/guide/d3d8-to-d3d9-pipeline-rp9) describes that layer, and this guide stops at its entry points.

:::frame media/scene-rendering-frame-anatomy/li01-badlands/frame.json
caption: The main frame: a fight inside the Badlands nebula of New York, 305 draw calls in 11 stages
recipe: tools/harnesses/fl_probe/scenarios/scene_anatomy_badlands.ini
stage: s05
:::

:::media media/scene-rendering-frame-anatomy/li01-badlands/final_annotated.png
caption: The same frame with the effects the probe found on the screen: 31 bolts (yellow), 3 shield hits (cyan) and a ship's explosion with its debris (orange); the target view at the bottom left shows the targeted Rogue's wireframe
alt: A fighter's chase view inside a purple nebula with dark asteroids, bolts, shield hits and an exploding ship, with markers
recipe: tools/harnesses/fl_probe/scenarios/scene_anatomy_badlands.ini
:::

:::media media/scene-rendering-frame-anatomy/li01-badlands/assembly.mp4
caption: The main frame assembled draw by draw: each stage's last picture is held, the draws between are sampled
recipe: tools/harnesses/fl_probe/scenarios/scene_anatomy_badlands.ini
:::

## Frame outline

`WinMain` calls [[TickClientFrame]] once per frame. It runs the timers and the local server and calls the active client state's `Update`, which begins, draws and presents its own frame. In space that is [[CSpaceApp::Update]]. After the simulation half it opens the render bracket: [[BeginClientRenderFrame]] begins the scene, [[CGameCamera::BeginFrame]] clears and applies the viewport, and the camera's virtual `DrawScene` draws the world and the 3D HUD. For the in-flight camera that is [[CHUDCamera::DrawSceneAndHUD]]. The interface follows, [[EndClientRenderScene]] ends the scene, and [[PresentClientRenderFrame]] presents it after the remaining object bookkeeping.

:::excerpt CSpaceApp::Update
from: const bool sceneBegun = BeginClientRenderFrame
to: EndClientRenderScene\(\)
caption: The render bracket of the in-space frame in CSpaceApp::Update
:::

A space frame has two clears:

1. Before draw 1, [[CGameCamera::Clear]] clears colour and depth through [[ClearWin3DBuffers]]. The colour is `m_ClearColor`, which the previous frame's [[CGameCamera::DrawScene]] set from the system's `space_color`, or from the fog colour of the nebula that controls the view once the camera is fully inside it. In the quiet frame it is black; inside the Badlands it is `#0a071e`, the `[Fog] color = 10, 7, 30` of `Li01_Badlands_Nebula.ini`.
2. After the scene (after draw 241 in the main frame, 263 in the quiet frame), [[CHUDCamera::DrawSceneAndHUD]] clears depth only when the HUD option is on. HUD and interface meshes that turn the depth test on ([[CClientMeshHolder::SubmitWin3DEngineInstance]] takes a `depthTested` argument) then test against each other and not against the scene.

`bin/DACOM.INI` `[RenderPipeline]` sets the initial states `ALPHATESTENABLE = true`, `ALPHAREF = 0`, `ALPHAFUNC = 5` (`D3DCMP_GREATER`) and `zfunc = 4` (`D3DCMP_LESSEQUAL`). All draws but one in each frame run with alpha test on, so texels with zero alpha are discarded unless a material raises the reference value.

```mermaid
flowchart TD
  Update["CSpaceApp::Update"] --> Begin["BeginClientRenderFrame"]
  Begin --> Clear1["CGameCamera::Clear: colour and depth"]
  Clear1 --> Scene["CGameCamera::DrawScene"]
  Scene --> Stars["StarSphereDraw (not inside a nebula)"]
  Stars --> Far["DrainBucket2Special: far bucket"]
  Far --> Near["DrainMeshAndAsteroids: near buckets, asteroid fields, nebula"]
  Near --> Fx["SpaceEffectsDrawFrame: effects and bolts"]
  Fx --> Sun["ScaleEnvironmentEffects: sun corona, spikes, flare"]
  Sun --> Clear2["ClearWin3DBuffers: depth"]
  Clear2 --> HudCam["CHUDCamera::DrawScene: 3D HUD"]
  HudCam --> Ui["Win3DDrawAll: interface, text, cursor"]
  Ui --> Present["PresentClientRenderFrame"]
  %% anchor Update -> CSpaceApp::Update
  %% anchor Begin -> BeginClientRenderFrame
  %% anchor Clear1 -> CGameCamera::Clear
  %% anchor Scene -> CGameCamera::DrawScene
  %% anchor Stars -> StarSphereDraw
  %% anchor Far -> DrainBucket2Special
  %% anchor Near -> DrainMeshAndAsteroids
  %% anchor Fx -> SpaceEffectsDrawFrame
  %% anchor Sun -> CGameCamera::ScaleEnvironmentEffects
  %% anchor Clear2 -> ClearWin3DBuffers
  %% anchor HudCam -> CHUDCamera::DrawScene
  %% anchor Ui -> Win3DDrawAll
  %% anchor Present -> PresentClientRenderFrame
```

### Draw buckets

[[CGameCamera::DrawScene]] fills five draw buckets and drains them in a fixed order. [[CGameCamera::SelectFieldControllers]] picks the nebula that controls fog (the field controller) and records how far the camera is inside it (`s_FieldEnclosure`: none, partial or inside). [[CGameCamera::EnqueueAsteroidFarHelpers]] and [[CGameCamera::EnqueueTexturePanelPieces]] queue far asteroid-field pieces and texture-panel pieces into bucket 0 or 2 by distance; fully inside a nebula they do not run. [[EnqueueObject]] queues nearby game objects, large solars, and the ship, projectile, loot and debris lists. It calls [[CClientGameobj::PickLOD]] first and drops objects outside the view or beyond the archetype's LOD pick distance. Objects beyond `s_SpaceDrawRange` are kept only when they are solars (bucket 2), objects inside the controlling nebula go to bucket 1, and `Nomad` archetypes move three buckets up. [[SortBuckets]] sorts each bucket by squared distance, farthest first.

:::excerpt CGameCamera::DrawScene
from: SortBuckets\(\);
to: DrainMeshAndAsteroids\(cam\);
caption: Bucket sort, star sphere and the two bucket drains in CGameCamera::DrawScene
:::

[[DrainBucket]] draws each node of a bucket and flushes the material batcher after every node:

:::excerpt DrainBucket
caption: DrainBucket draws one sorted bucket; the far bucket turns the depth test off before each node
:::

[[DrainMeshAndAsteroids]] has two paths. Outside any nebula (the quiet frame) it draws the controlling nebula's fog shell and bucket 1 when there is a controller, then bucket 0, the texture panels, the asteroid fields and bucket 3. Inside a nebula (the main frame) it draws buckets 0 and 3, the nebula's fog overlay, the sun's glow seen through the fog, bucket 1 (everything inside the nebula), the exclusion shells, the asteroid fields, bucket 4 and the cloud puffs:

:::excerpt DrainMeshAndAsteroids
from: DrainBucket\(cam, 0, false\);\s*$
to: DrawCloudsPanels\(cam\);
caption: The path of DrainMeshAndAsteroids for a camera inside a nebula
:::

## The main frame: a fight inside the Badlands

The player's ship sits in the asteroid field of the Badlands nebula, at (-20000, 0, 65000). Eight Liberty Rogue fighters attack it and three Liberty Navy elites; Rogues that come within 300 m of the player explode. The harness picked this frame by what is on the screen: it waited for a frame with at least six bolts, one shield hit and one ship explosion with their centres in view, waited 0.4 s for the explosion to grow, checked again, and dissected the next frame.

| Stage | Draws | What is drawn | Submitted from |
|---|---|---|---|
| `s01` | 1–2 | The sun's glow through the fog | [[CStarSphere::DrawBillboard]] |
| `s02` | 3–163 | Ships inside the nebula (bucket 1) | [[CClientShipGameobj::SubmitDraw]], [[CFVMeshPart::Draw]], [[SubmitEnvMapGeometry]] |
| `s03` | 164–190 | Asteroid field rocks and drifting asteroids | [[CliAsteroid::DrawNearField]], [[CliDynamicAsteroid::Draw]] |
| `s04` | 191 | Nebula cloud puffs | [[CNebulaEffect::DrawCloudsPanels]] |
| `s05` | 192–241 | Particle effects, bolts, screen quads | [[SpaceEffectsDrawFrame]], [[AlchemyImpl::AlDrawContext::Draw]], [[EffectVertexBatch::Flush]] |
| `s06` | 242–246 | Target reticle and off-screen contact marks | [[CHUDTargetableObjects::Render]] |
| `s07` | 247 | The immediate-mode batch | [[Win3DImmedBatchFlushAll]] |
| `s08` | 248–271 | HUD and interface meshes | [[CNNStaticControl::Draw]], [[CHUDTargetBase::Draw]] |
| `s09` | 272 | The target's wireframe in its own viewport | [[CHUDTarget::DrawViewObject]] |
| `s10` | 273–295 | HUD and interface meshes | [[CHUD_Core::Draw]], [[CWinControl::DrawStaticMesh]] |
| `s11` | 296–305 | Text and mouse cursor | [[UIOverlayPrepPipeline]], [[MouseFrameUpdate]] |

```mermaid
flowchart LR
  Clear["Clear to the fog colour"] --> Glow["s01 sun glow"]
  Glow --> Ships["s02 bucket 1: ships"]
  Ships --> Rocks["s03 asteroid field"]
  Rocks --> Puffs["s04 cloud puffs"]
  Puffs --> Effects["s05 effects and bolts"]
  Effects --> DepthClear["depth clear"]
  DepthClear --> Hud["s06 to s11 HUD and interface"]
  %% anchor Glow -> CStarSphere::DrawBillboard
  %% anchor Ships -> DrainBucket
  %% anchor Rocks -> CliAsteroid::DrawNearField
  %% anchor Puffs -> CNebulaEffect::DrawCloudsPanels
  %% anchor Effects -> SpaceEffectsDrawFrame
  %% anchor Hud -> Win3DDrawAll
```

### No star sphere, a clear in the fog colour

With the camera fully inside the nebula, [[CGameCamera::DrawScene]] skips [[StarSphereDraw]] and the far helpers, and the clear colour is the nebula's fog colour. The far bucket is empty. The first draws come from the star list in [[DrainMeshAndAsteroids]]: [[CStarSphere::DrawBillboard]] draws the sun's glow with the nebula's `[NebulaLight]` values (`sun_burnthrough_intensity = 0.5` times the controller's inside fade, and `sun_burnthrough_scaler = 1.75`), two blended draws with the depth test off.

### s02: ships inside the nebula (draws 3–163)

Every ship in view lies inside the controlling nebula, so all of them are in bucket 1. 159 of the 161 draws run through the environment-map override ([[SubmitEnvMapGeometry]]). The state is opaque: depth test and writes on, blending off, fog on (the nebula's fog) and cull `CW` for 125 draws. [[CSinglePassTwoMaterial::SubmitSecondPass]] draws two-sided materials a second time with cull `CCW` (18 draws), and the 9 glass materials take two [[FlmMeshDrawPass]] passes each: back faces with cull `CCW`, then front faces with `SRCALPHA`/`INVSRCALPHA` blending. Stage 1 of every draw holds the 64x64 `A8R8G8B8` environment map. 47 of the 161 draws change no pixel of the final picture: they are hidden behind nearer hulls or covered later.

:::media media/scene-rendering-frame-anatomy/li01-badlands/overlays/s02.jpg
caption: Stage s02: the pixels the ships' draws changed, bright and outlined; everything else darkened
alt: The main frame darkened except the ships
:::

### s03 and s04: the asteroid field and the cloud puffs (draws 164–191)

[[CliAsteroidTickFields]] ticks every asteroid field the camera is in. [[CliAsteroid::DrawNearField]] draws the rocks of the field's cubes around the camera ([[CliAsteroid::DrawCube]], 17 draws) and [[CliDynamicAsteroid::Draw]] the small drifting rocks of `[DynamicAsteroids]` (10 draws), all from the dynamic vertex buffer (`DrawIndexedPrimitiveVB`), lit, fogged and depth-tested. The asteroids come after the ships, so a rock in front of a ship is tested against the ship's depth and covers it.

The last draw of the scene is the nebula's cloud puffs: [[CNebulaEffect::DrawCloudsPanels]] calls [[NebulaClouds::DrawClouds]], which draws every puff of `[Clouds]` near the camera in one `DrawPrimitiveVB`, blended, with the depth test on and depth writes off.

:::media media/scene-rendering-frame-anatomy/li01-badlands/overlays/s03.jpg
caption: Stage s03: the asteroid field's rocks around the camera
alt: The main frame darkened except the asteroids
:::

### s05: effects and bolts (draws 192–241)

With `SCENE_LAYER_EFFECTS` set, [[CGameCamera::DrawScene]] turns lighting off; inside a nebula it sets the fog to black with the controller's range, so effects fade into the fog without taking its colour. It then calls [[SpaceEffectsDrawFrame]] for every effect type. That function sets `ZFUNC` `D3DCMP_LESSEQUAL`, stops queueing in batcher bin 1 and opens an Alchemy draw. [[AlchemyImpl::CAlchemy::BeginDraw]] saves the states it changes and turns lighting and depth writes off, blending on, culling off, and stage 0 to texture times diffuse. [[EffectTypeBucketWalk]] walks the live effects of each type: [[CParticleEffect::BuildGeometry]] runs [[AlchemyImpl::CFXEffectObject::Draw]], the node tree goes through [[AlchemyImpl::CAlchemy::DrawNodes]], and [[AlchemyImpl::AlDrawContext::Draw]] issues `DrawIndexedPrimitive` from the Alchemy dynamic vertex buffer. These 48 draws are the engine plumes, contrails, muzzle flashes, shield hits, weapon impacts and the explosion with its debris, all additive (`SRCALPHA`/`ONE`).

The bolts are not Alchemy particles. A bolt's visual is a code beam (effect type `EFT_CODE_PROJ_EFFECT`), and the beam types are walked after the Alchemy draw: each live beam adds its quads to one vertex batch, and [[EffectVertexBatch::Flush]] draws every bolt in view in one `DrawIndexedPrimitiveUp` (draw 240, 372 triangles, `ONE`/`ONE`). [[ScreenQuadFlush]] then draws the `effects` screen-quad list (draw 241). Effects come after all opaque geometry: the depth test stays on, so hulls and rocks hide them, and depth writes are off, so effects do not hide each other.

:::media media/scene-rendering-frame-anatomy/li01-badlands/overlays/s05.jpg
caption: Stage s05: the effects; the long streaks are the bolts of draw 240
alt: The main frame darkened except the effects, bolts and the explosion
:::

### s06 to s11: the HUD (draws 242–305)

The depth clear starts the HUD. [[CHUDCamera::DrawScene]] calls [[HUDElementListRender]]; here [[CHUDTargetableObjects::Render]] draws the target reticle, the off-screen contact arrows and the target's bars (s06, five draws through [[Win3DEnd]]), and [[Win3DImmedBatchFlushAll]] draws the queued immediate-mode batch (s07). [[Win3DDrawAll]] then draws the interface roots by `DrawLayer` and `DrawSubLayer`, after [[Win3DBeginDraw]] has turned lighting, texturing, culling, the depth test and fog off and set batcher bin 1 to draw at once. Control meshes ([[CNNStaticControl::Draw]], [[CWinControl::DrawStaticMesh]]) go through [[CClientMeshHolder::SubmitWin3DEngineInstance]] to [[CRenderManager::RenderInstance]], the same mesh path as the scene.

The target panel draws its view object into a viewport of its own: [[CHUDTarget::DrawViewObject]] sets a 193x193 viewport at the panel's place (the event after draw 271), and [[PartCache::Draw]] draws the targeted ship's wireframe in one `DrawIndexedPrimitiveVB` of 1316 primitives (s09); the full viewport comes back after draw 272. [[UIOverlayPrepPipeline]] pushes an orthographic projection ([[Win3DSetOrtho2D]]), forces point filtering while `s_UIOverlayForceTss` is set, and flushes the font screen-quad list from `A1R5G5B5` glyph atlases; [[MouseFrameUpdate]] draws the cursor last (s11).

:::media media/scene-rendering-frame-anatomy/li01-badlands/overlays/s09.jpg
caption: Stage s09: the target's wireframe, one draw into the target panel's own viewport
alt: The main frame darkened except the wireframe in the target panel
:::

## The quiet frame: Manhattan, the sun and a dreadnought

The player's ship idles 9.5 km from Planet Manhattan, turned so that the planet and the sun are both in view. A Liberty Navy dreadnought and two wings of three fighters fly towards the planet, and King, the leader of the first wing, is speaking: the comm window at the top left shows his face. This frame takes the path outside any nebula.

:::frame media/scene-rendering-frame-anatomy/li01-planet/frame.json
caption: The quiet frame: Planet Manhattan, the sun, a dreadnought and a comm call, 335 draw calls in 13 stages
recipe: tools/harnesses/fl_probe/scenarios/scene_anatomy_planet.ini
stage: s03
:::

:::media media/scene-rendering-frame-anatomy/li01-planet/final_annotated.png
caption: The quiet frame with its objects named: the planet's surface and atmosphere are stages s03 and s04, the ships s05, the sun's corona and spikes s07
alt: Planet Manhattan with the sun's flare at its edge, a dreadnought in front of it and King's face in the comm window
recipe: tools/harnesses/fl_probe/scenarios/scene_anatomy_planet.ini
:::

| Stage | Draws | What is drawn | Submitted from |
|---|---|---|---|
| `s01` | 1–15 | Star sphere layers | [[StarSphereDraw]], [[CBackdropMaterial::DrawBackdrop]] |
| `s02` | 16–26 | Far asteroid band pieces, a nebula's fog shell (far bucket) | [[DrainBucket2Special]], [[AsteroidBand::DrawPiece]], [[CNebulaEffect::DrawFillSheets]] |
| `s03` | 27–94 | Solars, then the planet's surface | [[CClientSolarGameobj::SubmitDraw]], [[CSphereAnim::Draw]], [[CMasked2DetailMapMaterial::Submit]] |
| `s04` | 95–98 | Planet atmosphere | [[CAtmosphereMaterial::SubmitAtmosphereLock]] |
| `s05` | 99–248 | The dreadnought, the fighters and the player's ship | [[CClientShipGameobj::SubmitDraw]], [[SubmitEnvMapGeometry]] |
| `s06` | 249–259 | Engine plumes and other effects | [[SpaceEffectsDrawFrame]] |
| `s07` | 260–263 | The sun's spikes, corona and flare | [[CSpaceCamera::EnvFXBeginCockpitPass]], [[CSpaceCamera::EnvFXEndCockpitPass]] |
| `s08` | 264 | The immediate-mode batch | [[Win3DImmedBatchFlushAll]] |
| `s09` | 265–273 | Interface meshes and the NeuroNet buttons | [[CNNMainButton::Draw]] |
| `s10` | 274–284 | King's face in the comm window | [[CHUD_Receiver::Draw]], [[CommChannel::DrawPortrait]] |
| `s11` | 285 | The comm window's static | [[CommDrawStatic]] |
| `s12` | 286–325 | HUD and interface meshes | [[CHUD_Core::Draw]] |
| `s13` | 326–335 | Text and mouse cursor | [[UIOverlayPrepPipeline]], [[MouseFrameUpdate]] |

### s01 and s02: star sphere and far bucket (draws 1–26)

[[StarSphereDraw]] runs before any bucket unless the camera is fully inside a nebula or the background is switched off. [[StarSphereBackground::Render]] draws the star layers before the nebula layer, each through [[CFLAppearanceBase::DrawStarsphere]]. That function builds a view transform from the camera orientation with zero translation, so the sphere stays centred on the camera, and renders the layer through [[CRenderManager::RenderInstance]] with `DRAW_KEEP_CURRENT` and a [[CBackdropMaterial]] override. For every face group the override turns the depth test and depth writes off, sets `ZFUNC` to `D3DCMP_ALWAYS`, and submits the face group's own material:

:::excerpt CBackdropMaterial::DrawBackdrop
from: FlmRenderStateRestore depth\(
to: depthFunction.Active = true;
caption: The star sphere override forces depth off around the wrapped material
:::

Draws 1–10 are opaque and lit (`R5G6B5` textures); draws 11–15 blend, four of them additively (`SRCALPHA`/`ONE`). [[DrainBucket2Special]] then sets the far plane to 250000 and drains bucket 2 with the depth test and depth writes off before each node: far asteroid band pieces ([[CFZItemAsteroidField::Draw]], [[CliAsteroid::DrawFarPiece]], [[AsteroidBand::DrawPiece]]) and the fog shell of a distant nebula ([[CFZItemNebula::Draw]], [[CNebulaEffect::DrawFogShell]], [[CNebulaEffect::DrawFillSheets]]). Both go through the immediate-mode emulator in [[src/Freelancer/Client/Common/Graphics/OpenGL.cpp]], whose [[Win3DEnd]] issues `DrawPrimitive` and `DrawIndexedPrimitiveUp`. Four of the eleven far draws change no pixel.

### s03 and s04: solars, planet surface and atmosphere (draws 27–98)

[[DrainMeshAndAsteroids]] restores the far plane and turns the depth test and depth writes on with `ZFUNC` `D3DCMP_LESSEQUAL`. Without a nebula around the camera every object in range is in bucket 0, sorted farthest first: the stations and the docking ring, then the planet, whose distance counts from its surface ([[EnqueueObject]] subtracts the squared radius of a planet), then the ships. [[CFZItemGameObject::Draw]] calls [[CClientSolarGameobj::SubmitDraw]], which reaches [[CRenderManager::RenderInstance]] and, for the planet, the sphere plugin ([[CSphereMeshPlugin]]).

[[CSphereAnim::Draw]] draws the planet as six cube faces projected onto a sphere. It draws the face pointing most directly at the camera and the faces that share one of its visible corners; here four faces with 1024 triangles each, through `DrawIndexedPrimitiveVB`. [[CMasked2DetailMapMaterial::Submit]] draws every face twice (draws 87–94): first with `ALPHAFUNC` `D3DCMP_LESS` against `0xFE` and blending off, then with `D3DCMP_GREATER` against `1` and blending on. Stage 0 holds a 256x256 `DXT5` texture and stage 1 a 256x256 `R5G6B5` texture.

After the surface, [[CSphereAnim::Draw]] repeats the face test against the atmosphere radius and submits the four faces with [[CAtmosphereMaterial]] (s04). [[CAtmosphereMaterial::SubmitAtmosphereLock]] writes per-vertex texture coordinates from the angle between each normal and the camera direction and from the camera's distance to the shell, scales the world transform by the atmosphere scale, and draws with depth writes off and `SRCALPHA`/`INVSRCALPHA` blending. The shell blends over the surface drawn just before it and hides nothing drawn later.

:::media media/scene-rendering-frame-anatomy/li01-planet/overlays/s04.jpg
caption: Stage s04: the four atmosphere faces of Planet Manhattan
alt: The quiet frame darkened except the planet's atmosphere
:::

### s05 and s06: ships and effects (draws 99–259)

The rest of bucket 0 is the ships, nearer than the planet's surface: the dreadnought, the six fighters and the player's ship, 150 draws in the opaque state of the main frame's s02 but without fog. The effects stage is short in a quiet scene: ten Alchemy draws for the engine plumes and contrails, and the `effects` screen quads (draw 259).

### s07: the sun (draws 260–263)

The sun is not drawn with the scene's objects. After the effects, [[CGameCamera::DrawScene]] calls [[CGameCamera::ScaleEnvironmentEffects]], which runs [[CSpaceCamera::EnvFXBeginCockpitPass]] and [[CSpaceCamera::EnvFXEndCockpitPass]] when the effects, sun and sun-effects options are all on. The first draws every star of the system's star list: [[CStarSphere::Draw]] draws the spikes of `med_white_sun` (draw 260) and the corona ([[SunEffectBody::DrawCorona]], draws 261 and 262). The second draws the lens flare ([[CStarSphere::DrawFlare]], draw 263). All four blend additively with the depth test off, so the sun's light lies over the planet's edge.

:::media media/scene-rendering-frame-anatomy/li01-planet/overlays/s07.jpg
caption: Stage s07: the sun's spikes, corona and flare, drawn after the effects with the depth test off
alt: The quiet frame darkened except the sun's spikes and corona
:::

### s10 and s11: the comm window (draws 274–284)

A comm call adds a face to the HUD. [[CHUD_Receiver::Draw]] draws the comm window, and [[CommChannel::DrawPortrait]] draws the speaker's head into a 98x98 viewport at the window's place (the viewport event after draw 273). The head is a skinned character mesh: seven of the stage's eleven draws come from [[CDeformable::Draw]] and [[CDeformInstance::DrawParts]], the path of the characters in a base. [[CommDrawStatic]] lays the window's static over the face (draw 285).

## The bar frame: a base room with the job board

Docked at a base, the client state is the base's game flow, and its frame is drawn by [[UpdateGameflowBaseFrame]]. It has no star sphere, no buckets and no effects pass; the room draws itself, and the interface panes cover it.

:::frame media/scene-rendering-frame-anatomy/li01-bar/frame.json
caption: The bar of Planet Manhattan with the job board open, 189 draw calls in 5 stages
recipe: tools/harnesses/fl_probe/scenarios/scene_anatomy_bar.ini
stage: s01
:::

:::media media/scene-rendering-frame-anatomy/li01-bar/final_annotated.png
caption: The bar with the job board (NN_MissionVendor) and the navigation bar (NavBar) framed; the first offer is selected
alt: The Manhattan bar behind the job board, which lists five offers and the description of the first
recipe: tools/harnesses/fl_probe/scenarios/scene_anatomy_bar.ini
:::

:::excerpt UpdateGameflowBaseFrame
from: if \(BeginClientRenderFrame\(\)\)
to: PresentClientRenderFrame\(\);
caption: The base frame: clear, room, depth clear, interface, fade
:::

| Stage | Draws | What is drawn | Submitted from |
|---|---|---|---|
| `s01` | 1–122 | The room, its props and the characters | [[CRoomRuntime::Draw]], [[CCharacterObject::DrawOpaque]], [[CDeformInstance::DrawParts]] |
| `s02` | 123–165 | The navigation bar and the job board's meshes | [[CNNMissionVendor::Draw]], [[CNNStaticControl::Draw]] |
| `s03` | 166 | The picture next to the offer list | [[CBaseRichTextWin::Draw]] |
| `s04` | 167–168 | The NeuroNet buttons and the immediate-mode batch | [[NNMontageFlushButtons]], [[Win3DImmedBatchFlushAll]] |
| `s05` | 169–189 | Text and mouse cursor | [[UIOverlayPrepPipeline]], [[MouseFrameUpdate]] |

### s01: the room (draws 1–122)

[[DrawClientLocation]] reaches [[CRoomRuntime::Draw]]. It applies the room camera, turns the depth test, depth writes, culling and blending on, and gathers the room's lights ([[CRoomRuntime::CollectLights]]) and fog before the first object; then it draws every room object by layer, opaque first, translucent second, effects last:

:::excerpt CRoomRuntime::Draw
from: CollectLights\(m_Camera\);
to: RoomBatcherEnd\(\);
caption: The opaque pass of a base room, by layer
:::

Of the 122 draws, 48 are the room's meshes and props ([[CRoomRuntime::DrawObject]] through [[CRenderManager::RenderInstance]]), 67 are the body parts of the bar's characters, skinned by `Deformable2.dll` ([[CDeformable::Draw]], [[CDeformInstance::DrawParts]]), and 7 are the characters' blob shadows ([[CCharacterObject::DrawOpaque]] through `DrawFixedShadows`), blended with depth writes off. All are lit by the room's lights and fogged. 22 of them change no pixel of the final picture.

### s02 to s05: the interface panes (draws 123–189)

The depth clear after draw 122 separates the room from the interface. [[Win3DDrawAll]] draws the navigation bar and the job board ([[CNNMissionVendor::Draw]]): its frames and rows are meshes through [[CClientMeshHolder::SubmitWin3DEngineInstance]] like the HUD in space, the picture next to the offer list is one screen quad of a 1024x256 `A1R5G5B5` image ([[CBaseRichTextWin::Draw]], s03), and the offer list, the description and the reward are text ([[UIOverlayPrepPipeline]], s05).

## From engine object to DrawIndexedPrimitive

Most opaque draws of a space frame follow this path; child parts of compound objects add nested `RenderInstance` calls.

```mermaid
flowchart TD
  Node["CFZItemGameObject::Draw"] --> Submit["CClientGameobj::SubmitDraw"]
  Submit --> Render["CRenderManager::RenderInstance"]
  Render --> Plugin["CFVMeshPlugin::RenderInstance"]
  Plugin --> Part["CFVMeshPart::Draw"]
  Part --> Env["CEnvMapMaterial::Submit"]
  Env --> Geo["SubmitEnvMapGeometry"]
  Geo --> Single["CSinglePassMaterial::Submit"]
  Single --> Kernel["CMaterial::SubmitKernel"]
  Kernel --> Rp9["CDirectX9::DrawIndexedPrimitive"]
  %% anchor Node -> CFZItemGameObject::Draw
  %% anchor Submit -> CClientGameobj::SubmitDraw
  %% anchor Render -> CRenderManager::RenderInstance
  %% anchor Plugin -> CFVMeshPlugin::RenderInstance
  %% anchor Part -> CFVMeshPart::Draw
  %% anchor Env -> CEnvMapMaterial::Submit
  %% anchor Geo -> SubmitEnvMapGeometry
  %% anchor Single -> CSinglePassMaterial::Submit
  %% anchor Kernel -> CMaterial::SubmitKernel
  %% anchor Rp9 -> CDirectX9::DrawIndexedPrimitive
```

### Instance and LOD selection in RendComp

[[CClientGameobj::PickLOD]] classifies the bounding sphere against the view. The low word of the result is the sphere class (below `SPHERE_STRADDLING` means not visible); the high word is 0 inside `distance_render`, 1 beyond it and 2 beyond the archetype's LOD pick distance. [[CClientGameobj::SubmitDraw]] skips the object when it is not visible or the high word is 2. When the environment-map option is on, the high word is 0 and the archetype names an `envmap_material`, it attaches the environment-map override and passes it to [[CRenderManager::RenderInstance]] as the `extra` material.

[[CRenderManager::RenderInstance]] reads the transform and extent from [[EngBase::CEngineObject]], culls the sphere against the camera unless `DRAW_NO_CULL` is set, and picks one entry of the archetype's LOD set. With `DRAW_PICK_SWITCH` it converts the view depth into a distance and lets the set pick the entry whose range contains it; the ranges come from `LODranges` through [[CRenderManager::SetArchetypeLODRange]]. It then binds the mesh to its render plugin, renders it, and recurses into the child instances.

:::excerpt CRenderManager::RenderInstance
from: if \(\(flags & DRAW_KEEP_CURRENT\) != 0\)
to: entry->Plugin->RenderInstance
caption: Level-of-detail selection and plugin dispatch in CRenderManager::RenderInstance
:::

[[CFVMeshPlugin::RenderInstance]] calls [[CFVMeshPart::Draw]], which sets the transforms and walks the face groups, one material each. With an override, the face group's material moves into `context.ReplacedMaterial` and the override binds, submits and tears down:

:::excerpt CFVMeshPart::Draw
from: for \(unsigned int index = 0; index < facegroupCount
to: material->Teardown
caption: One material bind, submit and teardown per face group in CFVMeshPart::Draw
:::

### Materials in Shading and FLMaterials

`Shading.dll` creates materials by type name. [[CMaterialLibrary::ParseMaterialMap]] reads `[MaterialMap]`, which renames types and assigns classes by material name. [[CMaterialBatcher::ParseBatchedMaterials]] reads `[BatchedMaterials]`; matching materials are wrapped in a [[CBatchedMaterial]]. Every Shading material ends in [[CMaterial::SubmitKernel]]:

:::excerpt CMaterial::SubmitKernel
caption: The common draw routine of Shading materials
:::

The batcher has two bins. [[CBatchedMaterial::ApplyVerify]] puts a material in bin 1 when its render flags report alpha blending, otherwise in bin 0. [[CMaterialBatcher::Submit]] draws at once when the bin's order key is negative and otherwise queues the draw; [[CMaterialBatcher::FlushAll]] later binds each material once and draws its records. Bin 0 has order key -1. Bin 1 queues during the scene and [[DrainBucket]] flushes it after every node; [[SpaceEffectsDrawFrame]] and [[Win3DBeginDraw]] set its key to -1.

`flmaterials.dll` adds appearance override materials that the caller installs per draw: [[CBackdropMaterial]] for the star sphere and [[CEnvMapMaterial]] for environment-mapped objects. [[SubmitEnvMapGeometry]] forwards to the wrapped material, or draws two [[FlmMeshDrawPass]] passes when the wrapped material's class is `GlassMaterial`:

:::excerpt SubmitEnvMapGeometry
from: if \(envMapFlag == 0\)
to: pipeline->SetRenderState\(D3DRS_CULLMODE, D3DCULL_CW\);
caption: Forwarding and the glass back-face pass in SubmitEnvMapGeometry
:::

### Alchemy and the pipeline

Alchemy draws outside RendComp. [[AlchemyImpl::CAlchemy::BeginDraw]] and [[AlchemyImpl::CAlchemy::EndDraw]] bracket every effect walk, in space and in a base room. [[SpaceEffectsDrawFrame]] sets Alchemy's batching flag from the batch-particles option each frame; with the flag set, appearances queue into batch lists that `EndDraw` flushes.

Every path ends in one of five entry points, each of which calls [[CDirectX9::FlushDrawState]] before the Direct3D 9 call: [[CDirectX9::DrawIndexedPrimitive]] for retained buffers through [[IRPDraw]], [[CDirectX9::DrawIndexedPrimitiveVB]] and `DrawPrimitiveVB` for the dynamic vertex buffer, and [[CDirectX9::DrawPrimitive]] and [[CDirectX9::DrawIndexedPrimitiveUp]] for user-memory vertices. The [RP9 guide](#/guide/d3d8-to-d3d9-pipeline-rp9) covers the rest.

| Entry point | Main frame | Quiet frame | Bar frame |
|---|---|---|---|
| `DrawIndexedPrimitive` | 249 | 299 | 173 |
| `DrawIndexedPrimitiveVB` | 46 | 16 | 1 |
| `DrawPrimitiveVB` | 1 | 0 | 7 |
| `DrawPrimitive` | 4 | 12 | 3 |
| `DrawIndexedPrimitiveUp` | 5 | 8 | 5 |

## Data files and modding hooks

- System INI `[Background]`: `basic_stars`, `complex_stars` and `nebulae` name the star sphere layer models ([[src/Freelancer/Client/Space/Environment/StarSys.cpp]]); the detail setting chooses which load ([[StarSphereApplyDetail]]).
- Nebula files (`DATA/SOLAR/NEBULA`): `[Fog]` gives the fog colour and range and, fully inside, the clear colour; `[NebulaLight]` `sun_burnthrough_intensity` and `sun_burnthrough_scaler` give the sun's glow through the fog; `[Clouds]` gives the cloud puffs (`puff_count`, `puff_radius`, `puff_shape`); `[Exterior]` gives the fog shell pieces seen from outside.
- Asteroid field files (`DATA/SOLAR/ASTEROIDS`): `[Field]` `cube_size` and `fill_dist`, `[Cube]` asteroids, `[DynamicAsteroids]` the drifting rocks.
- Archetype keys read by [[Archetype::CCliObjArchetype::Read]]: `LODranges` (RendComp LOD ranges), `distance_render` (high word 1 in [[CClientGameobj::PickLOD]]), `envmap_material` (texture looked up by [[CEnvMapMaterial::Bind]]).
- `bin/DACOM.INI` `[MaterialMap]`: `name = <regex> = <type>` assigns a class by material name, for example `^anim_hud.*$ = HUDAnimMaterial`; `<type> = <type>` renames a type.
- `bin/DACOM.INI` `[BatchedMaterials]`: `Type = .*OcOt` wraps every material whose type ends in `OcOt` in [[CBatchedMaterial]].
- `bin/DACOM.INI` `[RenderPipeline]`: the initial alpha-test and depth-function states.
- `bin/DACOM.INI` `[Alchemy]`: appearance pool sizes. `Alchemy.useMaterialBatcher` is read and its value discarded.

## How the captures were made

The `fl_probe` harness (`tools/harnesses/README.md`) ran one scenario per frame, each with the frame dissection, the annotated final picture and the stage overlays:

- `scene_anatomy_badlands.ini`: the fight of `anatomy/badlands_msn.ini`. The player targets the first contact of the contact list and switches the target panel to the target's view; the scenario waits until the probe counts at least six bolts (`EFT_CODE_PROJ_EFFECT`), one shield hit (`EFT_DAMAGE_SHIELD`) and one ship explosion or debris burst (`EFT_EXPLOSION_SHIP`, `EFT_EXPLOSION_DEBRIS`) with their centres on the screen, and dissects the next frame. The fight differs from run to run, so the frame is picked by these conditions and a new capture differs in draw count and stage boundaries.
- `scene_anatomy_planet.ini`: `anatomy/planet_msn.ini` spawns the dreadnought and the two wings; the dissection runs 0.5 s after King's second comm line.
- `scene_anatomy_bar.ini`: a save docked at Manhattan whose base opens in the bar; the job board, the first offer, the dissection.

`fl_probe.dll` hooks the draw slots of [[IRenderPipeline]], [[IRPDraw]] and `IRPVertexBuffer`. For each draw it records the entry point, counts, FVF, render states and their change, textures, transforms, viewport, changed pixels (thumbnail and mask), and a call stack of up to twelve frames outside `RP9.dll` and `fl_probe.dll`, resolved with DbgHelp. Clears and viewport changes are recorded as events. A stage ends at a clear or where the render target, projection, viewport, depth state or calling subsystem changes; the stage's label names the functions its draws' stacks hold, and the three `dominantCallers` per stage come from the stacks too. The explorer links both to symbol pages. An overlay (`overlays/sNN.jpg`) keeps the pixels the stage's draws changed bright and outlines them.

To repeat a capture, build the client and the probe and run the scenario:

```powershell
python -m tools.harnesses.fl_probe build
python -m tools.harnesses.fl_probe run tools/harnesses/fl_probe/scenarios/scene_anatomy_badlands.ini
```

Each bundle goes to `docs/architecture/media/scene-rendering-frame-anatomy/<frame>/`: `frame.json`, `final.png`, `final_annotated.png`, `stages/`, `overlays/`, `thumbs/`, `masks/` and `assembly.mp4`, which replays the frame draw by draw.
