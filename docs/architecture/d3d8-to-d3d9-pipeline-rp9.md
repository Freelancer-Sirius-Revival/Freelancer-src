---
title: "RP9: the Direct3D 8 render pipeline interface on Direct3D 9"
summary: How RP9.dll executes the Direct3D 8 render pipeline interface on a Direct3D 9 device (draw functions, deferred render states, removed render states, samplers and texture formats), and how it creates the device, applies the MGSDB adapter rules, lists display modes and presents the frame.
cover: media/d3d8-to-d3d9-pipeline-rp9/cover.svg
schematic: media/d3d8-to-d3d9-pipeline-rp9/schematic.svg
tags: [Rendering, Architecture]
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
depends_on: []
pipeline_test: false
---

## Scope

This guide documents how `RP9.dll` executes the Direct3D 8 render pipeline interface [[IRenderPipeline]] on a Direct3D 9 device, and how it creates the device, lists display modes and presents the frame.

| Part | Code | Section |
|---|---|---|
| Direct3D 8 interfaces, draw functions, deferred render states, removed render states, samplers and texture formats | [[CDirectX9]], [[Rp9RenderStateCache]], [[Rp9SendRenderState]] | [Direct3D 8 interfaces](#/guide/d3d8-to-d3d9-pipeline-rp9?section=direct3d-8-interfaces-on-direct3d-9) |
| Device creation, adapter rules, display modes and presentation | [[CDirectX9::Startup]], [[CDirectX9::CreateBuffers]], [[CDirectX9::SwapBuffers]] | [Device creation](#/guide/d3d8-to-d3d9-pipeline-rp9?section=device-creation-and-display-settings) |

The draw counts and draw numbers refer to the three frames captured in [Frame draw order](#/guide/frame-draw-order), which documents the order in which the client issues these draws.

Differences from the original:

- `RP9.dll` replaces `rp8.dll`, the render pipeline of the original on Direct3D 8.
- [[src/Engine/RP9/Image.cpp]] replaces the D3DX 8.1 image helpers of the original.
- In a window, RP9 applies the gamma ramp before `Present` (`WindowGamma.cpp`).
- `[Graphics] multisample_count` in `decomp_extended.ini` requests multisampling.
- The resolution list adds the resolutions of the desktop's aspect ratio to the five fixed 4:3 resolutions of the original.

## Direct3D 8 interfaces on Direct3D 9

`RP9.dll` registers the component `DirectX9`, [[CDirectX9]], with DACOM. `bin/DACOM.INI` and `bin/dacomsrv.ini` both load `RP9.dll` and list `DirectX9` in `[System]`. [[DALib::Startup]] obtains the interfaces through [[CDirectX9::FindInterface]]. The server answers the queries of Shading and RendComp during startup without creating a graphics device.

The interfaces are declared in [[src/include/SDK/D3D8Min.h]] and [[src/include/Render/IRenderPipeline.h]]. The original identifier `1.11_IRenderPipeline8B` selects [[IRenderPipeline]].

| Interface | Function |
|---|---|
| [[IRenderPipeline]] | Render states, transforms, lights, device and buffer lifetime |
| [[IRPDraw]] | Indexed draws from the selected streams |
| [[IVertexBufferManager]], [[IRPIndexBuffer]], [[IRPVertexBuffer]] | Pooled and retained vertex and index buffers |
| [[IRPTexture]] | Textures and surfaces |
| [[IGammaControl]] | Gamma ramps |
| `IAggregateComponent` | DACOM initialisation |

### Draw calls by buffer type

All five draw functions of RP9 call [[CDirectX9::FlushDrawState]] before the Direct3D 9 draw. The counts include draws that change no pixel.

| RP9 function | Input | Manhattan | Badlands | Bar |
|---|---|---|---|---|
| [[CDirectX9::DrawIndexedPrimitive]] | Selected vertex and index streams | 299 | 249 | 173 |
| [[CDirectX9::DrawIndexedPrimitiveVB]] | Vertex buffer and the caller's indices | 16 | 46 | 1 |
| [[CDirectX9::DrawPrimitiveVB]] | Vertex buffer | 0 | 1 | 7 |
| [[CDirectX9::DrawPrimitive]] | Vertices in caller memory | 12 | 4 | 3 |
| [[CDirectX9::DrawIndexedPrimitiveUp]] | Vertices and indices in caller memory | 8 | 5 | 5 |
| Total | | 335 | 305 | 189 |

[[CDirectX9::SelectVB]] and [[CDirectX9::SelectIB]] update [[Rp9StreamCache]]; the device receives the streams at the next draw. The handle `SHARED_VB` (-1) names the pooled vertex buffer of an FVF in `CopyVertices` and the selected vertex buffer in `SelectVB`. The handle `SCRATCH_IB` (-1) names `m_ScratchIB`. [[src/Engine/RP9/Buffers.cpp]] manages the buffers, and [[CDirectX9::CopyVertexData]] in [[src/Engine/RP9/VertexConvert.cpp]] converts vertex layouts.

[[CDirectX9::FlushDrawState]] applies the pending render states, binds changed index and vertex streams, sets the FVF, commits the projection, view and world matrices through [[Rp9TransformCache::Commit]], and calls [[Rp9LightManager::Flush]], which maps light handles to pooled device light indices.

Direct3D 8 takes the base vertex in `SetIndices`; Direct3D 9 takes it in `DrawIndexedPrimitive`. [[CDirectX9::FlushDrawState]] stores the base vertex of the stream cache when `SetIndices` succeeds, and the draw functions pass it to `DrawIndexedPrimitive`. [[CDirectX9::DrawIndexedPrimitiveVB]], used by the planet and atmosphere draws 87 to 98 of the Manhattan frame, copies the caller's 16-bit indices into the scratch index buffer first.

:::excerpt CDirectX9::DrawIndexedPrimitiveVB
from: m_StreamCache.SelectVertexStream
to: numVerts, lockOffset, primCount
caption: DrawIndexedPrimitiveVB selects the streams, flushes the state and passes the stored base vertex to the Direct3D 9 indexed draw.
:::

### Deferred state changes in RP9

[[CDirectX9::SetRenderState]] does not call the device. [[Rp9RenderStateCache::MarkDirty]] stores the requested value in `Pending` and adds the state to the dirty list once per draw, when the value differs from `Cached`, the last value sent to the device. [[CDirectX9::GetRenderState]] returns `Pending`. At the next draw, [[Rp9RenderStateCache::Flush]] sends each state of the dirty list whose `Pending` differs from `Cached`, so the device receives only the last value of each state.

:::excerpt Rp9RenderStateCache::Flush
caption: A dirty state is sent to the device only when its last requested value differs from the cached value.
:::

The [atmosphere draws 95 to 98](#/guide/frame-draw-order?section=planet-surface-and-atmosphere) of the Manhattan frame show the effect. Draw 95 sends `ZWRITEENABLE = 0`. After each face the material restores `ZWRITEENABLE = 1` and sets it to 0 again before the next face. At draws 96 to 98, `Pending` and `Cached` are both 0, so RP9 sends nothing. At draw 99, `Pending` is 1 and RP9 sends it.

### Render states and samplers

[[Rp9SendRenderState]] passes a Direct3D 8 render state that Direct3D 9 kept unchanged to `IDirect3DDevice9::SetRenderState`. It translates the six states that Direct3D 9 removed:

| Direct3D 8 state | RP9 |
|---|---|
| `EDGEANTIALIAS` | Sets `ANTIALIASEDLINEENABLE`. |
| `PATCHSEGMENTS` | Calls `SetNPatchMode`. |
| `SOFTWAREVERTEXPROCESSING` | Calls `SetSoftwareVertexProcessing`, which works only on a device with mixed vertex processing. |
| `LINEPATTERN`, `ZVISIBLE` | Keeps the value in the cache only. Direct3D 9 has no equivalent. |
| `ZBIAS` | Sets `DEPTHBIAS` to the negated request times one depth-buffer step. |

A positive `ZBIAS` moves geometry towards the viewer and a positive `DEPTHBIAS` away from it, so RP9 negates the value. The step is 2^-n for the depth-buffer width n that [[CDirectX9::CreateBuffers]] records: a request of 1 becomes -1/16777216 with a 24-bit depth buffer. The unit of the original `ZBIAS` depends on the driver, so this conversion is an approximation.

:::excerpt Rp9SendRenderState
from: case D3D8_RS_Z_BIAS
to: return device->SetRenderState\(D3DRS_DEPTHBIAS
caption: The integer ZBIAS converted to the Direct3D 9 floating-point DEPTHBIAS.
:::

Direct3D 9 moved the sampler properties out of the texture stage states. [[CDirectX9::SetTextureStageState]] receives Direct3D 8 texture stage states. [[Rp9SamplerStateFromTss]] identifies the sampler properties (state IDs 13–21 and 25: addressing, border colour, filters, mip bias, maximum mip level, maximum anisotropy), and [[Rp9SetStageState]] sends them to `SetSamplerState` and every other state to `SetTextureStageState`. [[Rp9DeviceStateCaches]] skips repeated values. Draw 99 of the Manhattan frame sets sampler 0's U and V addressing to `WRAP` (sampler state) and texture stage 1's colour operation to `ADD` (texture stage state).

### Texture formats and image loading

[[src/Engine/RP9/Image.cpp]] contains DDS and TGA decoders, Windows Imaging Component loading for BMP, PNG, JPG and other formats, pixel format conversion and resampling. It selects the format and mip levels in which a texture file is created. [[src/Engine/RP9/Texture.cpp]] connects these functions to textures, cubemaps and `IFileSystem`. [[CDirectX9::LoadFormatClasses]] reads `[TextureFormatClasses]`, which replaces the candidate formats of a format class such as `DAA8` or `DXT1`. A `clear` line empties all lists.

### Other calls that differ

| Direct3D 8 | RP9 |
|---|---|
| `SetVertexShader` with a vertex format | `SetFVF`. RP9 sets no shader for the game's draws. |
| `GetDeviceCaps` | The capabilities in the Direct3D 8 layout. `ZBIAS` is reported for `DEPTHBIAS` and `ANTIALIASEDGES` for antialiased lines, and `CANRENDERWINDOWED` is always set. |
| `GetAdapterIdentifier` | The identifier in the Direct3D 8 layout, without the device name |
| `CreateImageSurface` | `CreateOffscreenPlainSurface` in system memory |
| D3DX 8.1 functions for images, textures and error texts | Functions of `Image.cpp` with the same arguments |

The render state and texture stage caches use the Direct3D 8 numbers, and `Get` functions return the Direct3D 8 values. The translation happens when RP9 sends a value to the device.

### What Direct3D 9 cannot reproduce

`RP9-GAP:` in the comments of `src/Engine/RP9` marks these places:

- The step of `ZBIAS`, `LINEPATTERN` and `ZVISIBLE` (see [Render states and samplers](#/guide/d3d8-to-d3d9-pipeline-rp9?section=render-states-and-samplers)).
- The texture filters `FLATCUBIC` and `GAUSSIANCUBIC` are passed on, but Direct3D 9 has none.
- The indices of the display modes differ, because Direct3D 9 lists the modes per format.
- The device capabilities can contain bits that only Direct3D 9 defines. No caller reads them.
- `Image.cpp`, not D3DX, chooses the format and the mip levels of a loaded texture.
- The texts of unknown error codes differ.
- `SetPipelineState` with an unknown ID does nothing. In the original it overwrites other members.

## Device creation and display settings

[[StartupRenderPipeline]] calls [[CDirectX9::Startup]], which creates `IDirect3D9`, reads `[RenderPipeline]` in `bin/DACOM.INI` and enumerates adapters and modes. [[Rp9Caps8FromCaps9]] converts the Direct3D 9 capabilities into the Direct3D 8 layout [[Rp9Caps8]] that the callers read. [[RenderMgrCreateBuffers]] passes the selected [[RenderMode]] to [[CDirectX9::CreateBuffers]].

### Adapter rules and overrides

[[CDirectX9::ApplyDeviceCaps]] evaluates the database named by `MGSDB` (`FLConfigDatabase.txt`). [[MgsdbDatabase::Load]] reads the property sets, the leading `applytoall` blocks, the block of the matching vendor and device or the `unknown` block, then the trailing `applytoall` blocks. [[CDirectX9::ApplyMgsdbFlags]] applies the flags of the matching rules:

| Database flag | Effect |
|---|---|
| `NoAlphaTest` | Sets alpha test off, `ALPHAREF` 0 and `ALPHAFUNC` `ALWAYS` as defaults and ignores later requests for these three states. |
| `NoTriLinear`, `FL_BAD_ENVMAP`, `FL_BAD_WFOG` | Disable trilinear filtering, cubemaps and W fog. |
| `LimitTextureSize`, `ForceSquareTextures` | Limit both texture dimensions to 256, or allow only square textures. |
| `Disable1600x1200` | Excludes display modes 1600 pixels wide or wider. |
| `Bad8888`, `FL_BAD_DXTN` | Disable 32-bit and DXT texture formats. |
| `UnknownHardware`, `UnsupportedDriver`, `UnsupportedHardware` | Set hardware support level 1, 2 and 3. |

[[CDirectX9::ApplyAbilityOverrides]] then applies the ability keys of the INI, such as `TEXTURE_MAX_WIDTH` and `TEXTURE_CUBEMAPS`, over these results. When a material feature is missing on one adapter, the matching database rule or an ability key is the first place to check.

### Resolution and vertex processing

[[CDirectX9::GetDisplayModeEnum]] lists the 16-bit `R5G6B5` modes, then the 32-bit `X8R8G8B8` modes. [[BuildWidescreenModeTable]] and [[CNNPreferences::FindVideoMode]] keep the original 4:3 resolutions and add the resolutions whose aspect ratio is within 1% of the desktop's. Without a saved resolution, [[SelectInitialRenderMode]] starts exclusive fullscreen at the desktop resolution when the desktop is 4:3 or wider, and a framed window at 1024 × 768.

> **Original bug, fixed in the decomp:** [EN-205](../retail_bugs_fixed.md#en-205)
>
> With more than 4032 MB of video memory, the options offer only 16-bit modes, the first start does not use the desktop resolution and high-detail textures are off. The decomp treats such a device like any other.

[[CDirectX9::Startup]] reads the device creation flags from `[RenderPipeline]`:

| Key | Effect |
|---|---|
| `SOFTWARE_VERTEXPROCESSING` | Software vertex processing. Takes precedence over `MIXED_VERTEXPROCESSING`. |
| `MIXED_VERTEXPROCESSING` | Mixed vertex processing. |
| neither | Hardware vertex processing. RP9 does not read `HARDWARE_VERTEXPROCESSING`. |
| `FPU_PRESERVE` | Keeps the x87 precision of the calling thread; without it device creation sets 24-bit precision. |

When device creation with hardware or mixed vertex processing fails, [[CDirectX9::CreateBuffers]] retries with software vertex processing. [[CDirectX9::ApplyPostDeviceHelpers]] restores the default states, transforms and viewport after device creation or reset.

### Presentation and back buffer capture

[[EndClientRenderScene]] closes the scene and [[PresentClientRenderFrame]] calls [[CDirectX9::SwapBuffers]]. In a window, the present interval is `ONE` with `[Graphics] vsync = true` (default) and `IMMEDIATE` with `false`. The swap effect is `DISCARD` with multisampling and `COPY` without. The shipped `bin/DACOM.INI` sets `HANDLE_SWAPLOSS = false`. When it is on and `Present` returns `D3DERR_DEVICELOST`, RP9 calls `CreateBuffers` with the saved mode as soon as `TestCooperativeLevel` returns `D3DERR_DEVICENOTRESET`.

> **Original bug, fixed in the decomp:** [EN-049](../retail_bugs_fixed.md#en-049)
>
> In a window, the picture tears and the frame rate is no longer limited to the display after a change of the resolution, or after another full-screen program or the lock screen was active. In the decomp the window keeps its vertical synchronisation.

Two RP9 functions make the game window differ from a capture of the back buffer:

- In windowed and borderless mode, [[CDirectX9::SwapBuffers]] draws the back buffer through the gamma ramp before `Present` (`WindowGamma.cpp`, a pixel shader 2.0 pass). The pass is off for an identity ramp and on a device where its objects cannot be created. Exclusive fullscreen uses the device gamma ramp.
- `[Graphics] multisample_count` in `decomp_extended.ini` (default 4) is passed to RP9 by [[src/Freelancer/Client/Core/EngineSettings.cpp]]. RP9 uses the highest sample count up to this value that the adapter supports for both the colour and the depth format. With `[RenderPipeline] LOCKABLE_BACKBUFFER = 1` in `DACOM.INI`, RP9 uses no multisampling.

[[CDirectX9::LockBuffer]] requires `LOCKABLE_BACKBUFFER`. It copies the full back buffer into system memory with `GetRenderTargetData`, or the window override rectangle with [[Rp9LoadSurfaceFromSurface]]. The read-only pixels stay valid until [[CDirectX9::UnlockBuffer]]. [[CDirectX9::PrintScreen]] reads the front buffer.
