---
title: Frame rendering and Direct3D 9 translation
summary: How the client builds and renders a space or base frame layer by layer, and how RP9.dll translates Direct3D 8 state, buffers and materials to Direct3D 9.
cover: media/d3d8-to-d3d9-pipeline-rp9/cover.svg
audience:
  - contributors
  - modders
symbols:
  - CDirectX9
  - IRenderPipeline
  - IRPTexture
  - IRPIndexBuffer
  - IRPVertexBuffer
  - IVertexBufferManager
  - Rp9RenderStateCache
  - MgsdbDatabase
  - CGameCamera::DrawScene
  - CHUDCamera::DrawSceneAndHUD
  - CRenderManager
  - EngBase::CEngineObject
  - CFVMeshPart
  - CMaterialBatcher
  - CBackdropMaterial
  - CEnvMapMaterial
  - CAtmosphereMaterial::SubmitAtmosphereLock
  - AlchemyImpl::CAlchemy
  - CRoomRuntime::Draw
  - CDeformInstance::DrawParts
depends_on: []
pipeline_test: false
---

Freelancer still asks for Direct3D 8 render states. In the decomp, `RP9.dll` translates those requests for a Direct3D 9 device. Planet Manhattan's atmosphere shows why the timing matters. Four draws blend the atmosphere over the surface without writing depth. The very next draw needs depth writes back on for a ship.

## Manhattan frame dissection

Select **End of stage s03**, then step through draws **95–99**. Watch the planet's rim change. **Mask** highlights the pixels changed by one draw. **Trace draws** lets you pick a spot on the finished frame and inspect earlier draws in that area, including ones covered later.

:::frame media/scene-rendering-frame-anatomy/li01-planet/frame.json
caption: A 335-draw frame near Manhattan. Compare the surface at draw 94, atmosphere at 98 and ship geometry starting at 99.
recipe: tools/harnesses/fl_probe/scenarios/scene_anatomy_planet.ini
stage: s03
:::

### Planet surface and atmosphere

[[CSphereAnim::Draw]] projects six cube faces onto a sphere. Four faces are visible from this camera. Each has 1,024 triangles. [[CMasked2DetailMapMaterial::Submit]] draws each surface face twice, switching the alpha test and blending between passes.

| Draws | Material operation | Depth test | Depth writes | Blending |
|---|---|---|---|---|
| 87, 89, 91, 93 | Surface, alpha below 254 | On | On | Off |
| 88, 90, 92, 94 | Surface, alpha above 1 | On | On | On |
| 95–98 | Atmosphere, one pass per visible face | On | Off | On |
| 99 | First ship mesh | On | On | Off |

[[CAtmosphereMaterial::SubmitAtmosphereLock]] scales the shell and computes texture coordinates from the camera distance and the angle between the view direction and each normal. It keeps the depth test, so nearer surfaces can hide the atmosphere. Disabling writes keeps the shell from hiding later geometry.

:::excerpt CAtmosphereMaterial::SubmitAtmosphereLock
from: int savedZFunc
to: SetRenderState\(D3DRS_ZWRITEENABLE, savedZWrite\)
caption: The material saves two depth states, draws a face and restores both values.
:::

### Deferred state changes in RP9

Draw 95 records `ZWRITEENABLE = 0`. Draws 96–98 show no state changes, even though the material restores the previous value after **each** face. The explanation is in [[Rp9RenderStateCache::MarkDirty]].

1. [[CDirectX9::SetRenderState]] records the requested value in `Pending`. [[CDirectX9::GetRenderState]] reads that value immediately. `Cached` holds the last value applied to the device.
2. After draw 95 the material requests writes on. Before draw 96 it requests writes off again. The same state occupies one entry in the dirty list.
3. At draw 96, [[CDirectX9::FlushDrawState]] finds that `Pending` and `Cached` both say off. It skips the device write. At draw 99 the restored value survives until the flush, so RP9 enables writes.

:::excerpt Rp9RenderStateCache::Flush
caption: Each dirty state reaches the device only if its final value differs from the cached value.
:::

The same four draws also illustrate how the index buffer changed between APIs. [[CDirectX9::DrawIndexedPrimitiveVB]] copies the caller's 16-bit indices into a scratch buffer. Direct3D 8 passed a base vertex to `SetIndices`. Direct3D 9 takes it at draw time. RP9 remembers the offset when the buffer bind succeeds and passes it to `DrawIndexedPrimitive`.

:::excerpt CDirectX9::DrawIndexedPrimitiveVB
from: m_StreamCache.SelectVertexStream
to: numVerts, lockOffset, primCount
caption: RP9 selects the streams and flushes state before the Direct3D 9 indexed draw.
:::

## Space frame order

In the [game loop](#/guide/game-loop), [[TickClientFrame]] calls the active client state's update. In space, [[CSpaceApp::Update]] runs simulation before opening the scene with [[BeginClientRenderFrame]]. [[CGameCamera::BeginFrame]] applies the viewport and clears colour and depth. The in-flight camera draws the world and HUD, then the interface draws its windows.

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
  %% anchor Stars -> DrainBucket2Special
  %% anchor Near -> DrainMeshAndAsteroids
  %% anchor Fx -> SpaceEffectsDrawFrame
  %% anchor Sun -> CGameCamera::ScaleEnvironmentEffects
  %% anchor Hud -> CHUDCamera::DrawSceneAndHUD
  %% anchor UI -> Win3DDrawAll
  %% anchor Present -> PresentClientRenderFrame
```

### Star sphere and distant geometry

[[CGameCamera::SelectFieldControllers]] determines which nebula controls fog and whether the camera is fully inside it. In open space, [[StarSphereDraw]] draws the background before any object bucket. [[CFLAppearanceBase::DrawStarsphere]] uses the camera's orientation and zero translation so the sphere stays centred on the camera. [[CBackdropMaterial::DrawBackdrop]] disables depth tests and writes.

[[EnqueueObject]] checks visibility and distance with [[CClientGameobj::PickLOD]]. Beyond `s_SpaceDrawRange` only eligible solar objects enter the far bucket. Nearby objects normally enter bucket 0, and those in the controlling nebula enter bucket 1. Equipment-bearing objects with the `Nomad` archetype flag move up three buckets. [[SortBuckets]] sorts each bucket by squared distance, farthest first.

:::excerpt CGameCamera::DrawScene
from: SortBuckets\(\)
to: DrainMeshAndAsteroids\(cam\)
caption: Background rendering depends on the camera's position in the nebula and the enabled scene layers.
:::

In the Manhattan capture the first 15 draws build the star sphere. [[DrainBucket2Special]] extends the far plane to 250,000 m and draws the distant asteroid band and nebula shell with depth testing off (16–26). [[DrainMeshAndAsteroids]] restores the near scene's depth settings. Stations and the docking ring precede the planet in the sorted list. For a planet, the sort key subtracts the squared radius from the squared distance to its centre.

The `[Space] distant_far_plane` setting in `decomp_extended.ini` applies to distant passes. Ships still use the ordinary draw range. For a system with `space_farclip`, [[SpaceSetFarClip]] sets that range 1,000 m short of the far plane. Without it, [[SpaceResetFarClip]] uses `[Space] default_draw_range` (60,000 m by default).

### Ships, sun and comm portrait

| Stage | Draws | Source and visible change |
|---|---|---|
| `s05` | 99–248 | [[CClientShipGameobj::SubmitDraw]] draws the dreadnought, two wings of fighters and the player's ship. |
| `s06` | 249–259 | [[SpaceEffectsDrawFrame]] adds ten Alchemy draws and one screen-quad batch. |
| `s07` | 260–263 | [[CStarSphere::Draw]] adds the sun's spikes and corona. [[CStarSphere::DrawFlare]] adds the lens flare. These additive draws have depth testing off, so the glow extends over the planet's rim. |
| `s08–s09` | 264–273 | [[Win3DImmedBatchFlushAll]] and [[CNNMainButton::Draw]] start the interface after the depth clear. |
| `s10–s11` | 274–285 | [[CommChannel::DrawPortrait]] draws King's head in a 98 × 98 viewport. [[CommDrawStatic]] overlays static after the full viewport returns. |
| `s12–s13` | 286–335 | [[CHUD_Core::Draw]] finishes the HUD meshes. [[UIOverlayPrepPipeline]] draws text and [[MouseFrameUpdate]] draws the cursor. |

[[CHUDCamera::DrawSceneAndHUD]] clears only depth after draw 263 when the HUD is enabled. This lets the parts of King's face depth-test against each other while keeping the planet and ships out of that test. Seven portrait draws pass through [[CDeformInstance::DrawParts]], the same character renderer used in the bar.

### Fog and asteroids in the Badlands

Inside the Badlands nebula, [[CGameCamera::DrawScene]] skips the star sphere and distant helpers. It takes the next frame's clear colour from `[Fog] color = 10, 7, 30` in `Li01_Badlands_Nebula.ini`. The [lighting dissection](#/guide/object-lights-and-beam-lights) opens on the ships in this frame. The [Alchemy dissection](#/guide/alchemy-effects) opens on the explosion.

| Draws | Change from open space |
|---|---|
| 1–2 | [[CStarSphere::DrawBillboard]] blends the sun's glow over `#0a071e`. `[NebulaLight]` sets `sun_burnthrough_intensity = 0.5` and `sun_burnthrough_scaler = 1.75`. |
| 3–163 | [[DrainBucket]] draws ships and fragments in bucket 1 with fog enabled. |
| 164–190 | [[CliAsteroid::DrawCube]] submits 17 draws of field rocks. [[CliDynamicAsteroid::Draw]] adds ten for drifting rocks. Depth testing hides the parts behind ships. |
| 191 | [[CNebulaEffect::DrawCloudsPanels]] sends all nearby cloud puffs in one blended draw with depth writes off. |
| 192–241 | The camera changes the fog colour to black for additive effects. [[SpaceEffectsDrawFrame]] draws particles, a batch of beams and the screen quads. |
| 242–305 | After the depth clear, [[CHUDTargetableObjects::Render]] adds contact markers. [[CHUDTarget::DrawViewObject]] sets a 193 × 193 viewport for the target panel at draw 272. |

In a system mod, `[Background]` selects the star sphere models. The nebula's `[Clouds]` section controls puff count, radius and shape. The asteroid field's `[Field]`, `[Cube]` and `[DynamicAsteroids]` sections control the two groups of rocks. See [system zones and fields](#/guide/system-anatomy) for their placement.

## Bar and job board frame dissection

Docking changes the client state. [[UpdateGameflowBaseFrame]] draws a room and its interface panes. Compare **s01** with **s02** to see how much of the room the client renders behind the job board. Select draw **166** to isolate the picture beside the offer list.

:::frame media/scene-rendering-frame-anatomy/li01-bar/frame.json
caption: Manhattan bar before and after the job board. The client clears depth after draw 122 and keeps the room's colour image.
recipe: tools/harnesses/fl_probe/scenarios/scene_anatomy_bar.ini
stage: s01
:::

[[CRoomRuntime::Draw]] sets up the room camera and gathers lights and fog. Within each layer it draws opaque geometry, translucent geometry and effects in order. The first 122 draws include 48 room and prop meshes, 67 skinned body parts and seven blended character shadows. The shadows test depth but leave it unchanged.

:::excerpt CRoomRuntime::Draw
from: CollectLights\(m_Camera\)
to: RoomBatcherEnd\(\)
caption: Light collection and opaque room geometry by layer.
:::

[[CNNMissionVendor::Draw]] and the navigation controls use meshes for their borders and rows (123–165). [[CBaseRichTextWin::Draw]] submits the picture as one quad from a 1024 × 256 `A1R5G5B5` image (166). The button and immediate-mode batches follow (167–168). Text and cursor draws finish the frame (169–189). A missing picture and missing text lead to different callers even though they occupy the same pane.

## Mesh submission and material selection

The ship at draw 99 and the job board both use [[CRenderManager::RenderInstance]]. The caller supplies the instance and any material override. The mesh plugin supplies face groups. Each group can generate several draws, for example when glass needs a back-face pass.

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
  %% anchor Glass -> SubmitEnvMapGeometry
  %% anchor Plain -> CSinglePassMaterial::Submit
  %% anchor Kernel -> CMaterial::SubmitKernel
  %% anchor Rp9 -> CDirectX9::FlushDrawState
```

### Visibility and level of detail

[[CClientGameobj::PickLOD]] packs the bounding sphere's visibility class into the low word. The high word separates objects within `distance_render` (0), objects beyond it (1) and objects beyond the archetype's LOD pick distance (2). [[CClientGameobj::SubmitDraw]] rejects invisible objects and those in the last group. With environment mapping enabled, only the first group can receive the archetype's `envmap_material` override.

`RendComp.dll` reads the transform and extent from [[EngBase::CEngineObject]]. With `DRAW_PICK_SWITCH`, it converts view depth into a distance and selects the mesh according to `LODranges` supplied through [[CRenderManager::SetArchetypeLODRange]]. It dispatches the selected plugin and repeats the process for child instances.

:::excerpt CRenderManager::RenderInstance
from: if \(\(flags & DRAW_KEEP_CURRENT\) != 0\)
to: drawMatrix, extra\);
caption: A caller can keep the current mesh or ask RendComp to select a level of detail.
:::

### Face groups, overrides and batching

[[CFVMeshPlugin::RenderInstance]] calls [[CFVMeshPart::Draw]] once it has the selected mesh. With an override, the original face group's material becomes `context.ReplacedMaterial`. [[SubmitEnvMapGeometry]] can forward to that material or submit two [[FlmMeshDrawPass]] passes for glass, first the back faces and then the blended front faces.

:::excerpt CFVMeshPart::Draw
from: for \(unsigned int index = 0; index < facegroupCount
to: material->Teardown
caption: Each face group binds, submits and releases its material state.
:::

Two sections in `bin/DACOM.INI` affect this path. [[CMaterialLibrary::ParseMaterialMap]] reads `[MaterialMap]`, which remaps types or assigns a class by material name. [[CMaterialBatcher::ParseBatchedMaterials]] reads `[BatchedMaterials]`. The entry `Type = .*OcOt` wraps matching materials in [[CBatchedMaterial]].

[[CBatchedMaterial::ApplyVerify]] assigns alpha-blended materials to bin 1 and the rest to bin 0. A negative order key makes [[CMaterialBatcher::Submit]] draw immediately. Bin 0 uses this setting. During the scene, bin 1 queues work until [[DrainBucket]] flushes it after each node. [[SpaceEffectsDrawFrame]] and [[Win3DBeginDraw]] switch bin 1 to immediate submission for effects and UI.

## Direct3D 8 interfaces on Direct3D 9

[[CRp9Factory]] registers `DirectX9` with DACOM. Both `bin/DACOM.INI` and `bin/dacomsrv.ini` load `RP9.dll` and request `DirectX9` in `[System]`. [[DALib::Startup]] obtains the interfaces through [[CDirectX9::QueryLocal]]. The server satisfies queries from Shading and RendComp during startup without creating a graphics device.

The public contracts remain in [[src/include/SDK/D3D8Min.h]] and [[src/include/Render/IRenderPipeline.h]]. The original `1.11_IRenderPipeline8B` identifier still selects [[IRenderPipeline]]. [[IRPDraw]] exposes indexed draws against the active streams. [[IVertexBufferManager]], [[IRPIndexBuffer]] and [[IRPVertexBuffer]] provide the pooled and retained buffers. [[IRPTexture]] handles textures and surfaces, [[IGammaControl]] sets gamma ramps and `IAggregateComponent` handles DACOM initialization.

### Draw calls by buffer type

These are counts from the three captured frames. A call can change no colour pixels and still count as a submission. For example, 22 of the 122 room draws in the bar have an empty mask.

| RP9 entry point | Input | Manhattan | Badlands | Bar |
|---|---|---|---|---|
| [[CDirectX9::DrawIndexedPrimitive]] | Selected vertex and index streams | 299 | 249 | 173 |
| [[CDirectX9::DrawIndexedPrimitiveVB]] | Vertex buffer and caller's indices | 16 | 46 | 1 |
| [[CDirectX9::DrawPrimitiveVB]] | Vertex buffer | 0 | 1 | 7 |
| [[CDirectX9::DrawPrimitive]] | Vertices in caller memory | 12 | 4 | 3 |
| [[CDirectX9::DrawIndexedPrimitiveUp]] | Vertices and indices in caller memory | 8 | 5 | 5 |
| **Total** | | **335** | **305** | **189** |

[[CDirectX9::SelectVB]] and [[CDirectX9::SelectIB]] update [[Rp9StreamCache]]. The shared vertex handle (`SHARED_VB`, −1) selects a dynamic ring buffer by flexible vertex format (FVF). The scratch index handle (`SCRATCH_IB`, −1) selects `m_ScratchIB`. [[src/Engine/RP9/Buffers.cpp]] manages the allocations. [[CDirectX9::CopyVertexData]] in [[src/Engine/RP9/VertexConvert.cpp]] converts vertex layouts.

On submission [[CDirectX9::FlushDrawState]] flushes pending render states, binds dirty index and vertex streams, sets the FVF and commits projection, view and world matrices through [[Rp9TransformCache::Commit]]. Finally [[Rp9LightManager::Flush]] maps active light handles to pooled device indices.

### Render states and samplers

[[Rp9SendRenderState]] passes unchanged state numbers straight to `IDirect3DDevice9::SetRenderState`. Six Direct3D 8 states need special handling.

| Direct3D 8 request | RP9 behaviour |
|---|---|
| `EDGEANTIALIAS` | Sets `ANTIALIASEDLINEENABLE`. |
| `PATCHSEGMENTS` | Calls `SetNPatchMode`. |
| `SOFTWAREVERTEXPROCESSING` | Calls `SetSoftwareVertexProcessing`. On failure the cached device value stays unchanged. |
| `LINE_PATTERN` and `Z_VISIBLE` | Keeps the values in the cache. Neither has a device equivalent. |
| `ZBIAS` | Approximates an integer bias with a signed floating-point `DEPTHBIAS`. |

A positive `ZBIAS` pulls geometry toward the viewer. RP9 negates it and scales it by one depth-buffer step, using the bit width recorded in [[CDirectX9::CreateBuffers]]. For a 24-bit buffer a request of 1 becomes `−1 / 16777216`. The original unit depended on the driver.

:::excerpt Rp9SendRenderState
from: case D3D8_RS_Z_BIAS
to: return device->SetRenderState\(D3DRS_DEPTHBIAS
caption: Integer depth bias converted to the Direct3D 9 floating-point representation.
:::

Texture-stage changes follow a different path. In the Manhattan frame, draw 99 switches sampler 0's U and V addressing to `WRAP` and texture stage 1's colour operation to `ADD`. Both arrive through [[CDirectX9::SetTextureStageState]]. [[Rp9SamplerStateFromTss]] recognises sampler properties (IDs 13–21 and 25). [[Rp9SetStageState]] sends those to `SetSamplerState` and leaves colour operations on `SetTextureStageState`. [[Rp9DeviceStateCaches]] suppresses duplicate requests.

### Texture formats and image loading

[[src/Engine/RP9/Image.cpp]] replaces the original D3DX 8.1 image helpers. It includes DDS, TGA and BMP codecs, Windows Imaging Component support, resampling and mip-chain construction. [[src/Engine/RP9/Texture.cpp]] connects these to textures, cubemaps and `IFileSystem`. [[CDirectX9::PopulateFormatCatalog]] reads `[TextureFormatClasses]` for replacement format lists such as `DAA8` or `DXT1`. The `clear` directive resets the lists.

## Device creation and display settings

[[StartupRenderPipeline]] calls [[CDirectX9::Startup]], which creates `IDirect3D9`, reads `[RenderPipeline]` in `bin/DACOM.INI` and enumerates adapters and modes. [[Rp9Caps8FromCaps9]] maps capabilities back into [[Rp9Caps8]] for existing callers. [[RenderMgrCreateBuffers]] passes the selected [[RenderMode]] to [[CDirectX9::CreateBuffers]].

### Adapter rules and overrides

[[CDirectX9::ApplyDeviceCaps]] evaluates the database named by `MGSDB`. [[MgsdbDatabase::Load]] reads property sets, leading `applytoall` blocks, a matching vendor and device block or `unknown` fallback, then trailing `applytoall` blocks. [[CDirectX9::ApplyMgsdbFlags]] converts matching rules to restrictions.

| Database flag | Observable result |
|---|---|
| `NoAlphaTest` | Locks the alpha comparison to `ALWAYS`, overriding material requests. |
| `NoTriLinear`, `FL_BAD_ENVMAP`, `FL_BAD_WFOG` | Disable trilinear filtering, cubemaps or W fog respectively. |
| `LimitTextureSize`, `ForceSquareTextures` | Limit both dimensions to 256 or require square textures. |
| `Disable1600x1200` | Excludes modes at least 1600 pixels wide. |
| `Bad8888`, `FL_BAD_DXTN` | Disable 32-bit or DXT texture formats. |
| `UnknownHardware`, `UnsupportedDriver`, `UnsupportedHardware` | Select hardware warning levels 1, 2 and 3. |

[[CDirectX9::ApplyAbilityOverrides]] then applies explicit ability keys such as `TEXTURE_MAX_WIDTH` and `TEXTURE_CUBEMAPS`. For a missing material feature, inspect the matching database rule and any explicit override before changing the material.

### Resolution and vertex processing

[[CDirectX9::GetDisplayModeEnum]] lists 16-bit `R5G6B5` modes followed by 32-bit `X8R8G8B8` modes. [[BuildWidescreenModeTable]] and [[CNNPreferences::FindVideoMode]] retain classic 4:3 modes and add resolutions within 1% of the desktop aspect ratio. The original client only accepted 4:3. [[SelectInitialRenderMode]] chooses the initial fullscreen resolution when no saved selection exists.

`SOFTWARE_VERTEXPROCESSING` takes precedence over `MIXED_VERTEXPROCESSING`. Hardware processing is the default. If hardware or mixed device creation fails, RP9 retries with software processing. `FPU_PRESERVE` keeps the calling thread's x87 precision across device creation. [[CDirectX9::ApplyPostDeviceHelpers]] restores default states, transforms and the initial viewport after creation or reset.

### Presentation and back-buffer capture

[[EndClientRenderScene]] closes the scene. [[PresentClientRenderFrame]] reaches [[CDirectX9::SwapBuffers]]. In a window, RP9 translates `COPY_VSYNC` to `COPY` with interval `ONE` and uses `IMMEDIATE` for unsynchronised `COPY`. If `HANDLE_SWAPLOSS = 1` and both `Present` and `TestCooperativeLevel` return `D3DERR_DEVICELOST`, RP9 calls `CreateBuffers` with the saved mode.

Two RP9 behaviours affect comparisons between a capture and the game window.

- Windowed gamma correction (`WindowGamma.cpp`) is always on in windowed and borderless modes on devices supporting pixel shader 2.0, applying the gamma ramp just before `Present`.
- `[Graphics] multisample_count` in `decomp_extended.ini` (sent to RP9 by [[src/Freelancer/Client/Core/EngineSettings.cpp]]) requests four samples per pixel by default. RP9 chooses the highest count up to that request supported by both colour and depth formats. With `[RenderPipeline] LOCKABLE_BACKBUFFER = 1` in `DACOM.INI`, RP9 disables multisampling.

[[CDirectX9::LockBuffer]] requires the lockable flag. It copies the full target into system memory with `GetRenderTargetData`, or a subrectangle through [[Rp9LoadSurfaceFromSurface]] for a window override. The read-only pixels remain valid until [[CDirectX9::UnlockBuffer]]. [[CDirectX9::PrintScreen]] reads the front buffer separately.

## Reproducing the frame captures

The probe records the call stack, render state, textures, transforms, viewport and colour changes at each draw. Clears and viewport switches appear as events. The viewer groups successive draws into stages when the caller or rendering setup changes. A mask records a change in a small area of the image at that step. It cannot say which earlier pixels survive later draws.

Run the scenario for the desired frame with a built client and probe.

```powershell
python -m tools.harnesses.fl_probe run tools/harnesses/fl_probe/scenarios/scene_anatomy_planet.ini
```

| Scenario | Capture condition |
|---|---|
| `scene_anatomy_planet.ini` | Half a second after King's second comm line. |
| `scene_anatomy_bar.ini` | Manhattan bar with the job board open and the first offer selected. |
| `scene_anatomy_badlands.ini` | At least six bolts, one shield hit and a ship explosion or debris burst in view. Combat timing varies, so draw numbers can change on a new run. |
