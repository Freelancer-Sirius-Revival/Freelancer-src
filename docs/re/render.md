# Render stack: RP9, RendComp, ximage

`RP9.dll` implements the Direct3D 9 pipeline, `RendComp.dll` handles meshes and rendering, and `ximage.dll` tiles large images. This page documents how these DLLs and `Shading.dll` and `flmaterials.dll` are composed and initialised, the pipeline interfaces, the mesh plugins and their file formats, and `BigImage`.

Materials, textures and their factories are described in [shading.md](shading.md). Effects and particles are in [alchemy.md](alchemy.md).

Function comments in `src/Engine/RP9`, `src/Engine/RendComp`, `src/Engine/Shading`, `src/Engine/FLMaterials` and `src/Engine/XImage` include original addresses. The interface headers in `src/include/Render/` document vtable slots.

The only pipeline built from `src/` is `RP9.dll`, the [Direct3D 9 pipeline](rp9.md). It replaces the original Direct3D 8 implementation in `rp8.dll`. See [intentional changes](../deviations.md), [fixed bugs](../retail_bugs_fixed.md) and [preserved bugs](../retail_bugs_kept.md).

## Composition

| DLL | Sources | Responsibility |
|-----|---------|--------------|
| `RP9.dll` | `src/Engine/RP9/` | Direct3D 9 wrapper (the original's `rp8.dll` is the Direct3D 8 original): device, textures, VB/IB, states, lights, draw. The `DirectX9` factory |
| `Shading.dll` | `src/Engine/Shading/` | Texture and material libraries, batcher, material animation: see [shading.md](shading.md) |
| `RendComp.dll` | `src/Engine/RendComp/` | `RenderManager` (the `IRenderer` interface), mesh plugins `VMesh` / `TriMesh` / `SphereMesh`, `VMeshLibrary`, `VMeshWire` |
| `ximage.dll` | `src/Engine/XImage/` | `BigImage`: cuts a raster into texture tiles and passes them to the client callback |
| `flmaterials.dll` | `src/Engine/FLMaterials/` | Freelancer game materials and `FLAppearance`: see [shading.md](shading.md) |

All five components register as DACOM plugins. RP9 and RendComp also export [settings functions](../../src/include/Decomp/EngineSettings.h). `DllMain` only registers factories (`RegisterComponent`), and objects are created later through `CreateInstance` by name. The DLLs do not link against each other. They connect through DACOM `QueryInterface` with string IIDs (the `IID_` constants of `src/include/DACOM/IIDs.h`). The public interfaces are declared once, in `src/include/Render/` (`IRenderPipeline.h`, `IMaterial.h`, `IFLAppearance.h`, `IMesh.h`), `src/include/Shading/Shading.h`, `src/include/RendComp/RendComp.h` and `src/include/XImage/XImage.h`.

## Stack initialisation

`bin/DACOM.INI` loads `[Libraries]` in this order: `ReadFile`, `x86math`, `EngBase`, `system`, `RP9`, `SoundStreamer`, `SoundManager`, `Deformable2`, `Thorn`, `Shading`, `RendComp`, `alchemy`, `ximage`, `flmaterials` (all from `bin\`). Then `DALib::Startup` creates two aggregates, which read their INI sections:

```
SystemContainer  ([System])
  VMeshLibrary                      RendComp   IVMeshLibrary
  DirectX9                          RP9        IRenderPipeline, IVertexBufferManager, ...
  TextureLibrary                    Shading    ITextureLibrary2
  MaterialAnimation                 Shading    IMatAnimLibrary
  MaterialBatcher                   Shading    IMaterialBatcher2 + nested IMaterialLibrary
  Alchemy, FxRuntime                alchemy

Engine           ([Engine])
  RenderManager   ([RenderManager] -> VMesh, TriMesh, SphereMesh)      RendComp   IRenderer2
  FLAppearance                                                         flmaterials
  VMeshWire                                                            RendComp
  Animation, Hardpoint, Deformable                                     EngBase / Deformable2

On demand (not in [System]/[Engine]):
  BigImage         ximage       created by the client's Intro / RichDisplay
  <material type>  Shading / flmaterials   creates a MaterialLibrary per [MaterialMap]
```

On the client, `[System]` has no separate `MaterialLibrary` entry because `MaterialBatcher` contains the material library (QI `IMaterialLibrary` returns the nested object). The server INI lists `MaterialLibrary` separately.

During `Initialize`, each component requests the interfaces below. The names come from `src/include/DACOM/IIDs.h`. The pipeline IID is `1.11_IRenderPipeline8B`.

| Component | Interfaces requested during initialisation |
|-----------|-------|
| `DALib` | `IRenderPipeline` (then, from the pipeline, `IRPDraw`, `IRPIndexBuffer`, `IRPVertexBuffer`) and `IVertexBufferManager` from the container |
| `RenderManager` | from the parent `IRenderPipeline`, `IVertexBufferManager`, `IMaterialLibrary`; from the pipeline `IRPVertexBuffer`, `IRPIndexBuffer`, `IRPDraw`; from itself `IEngine`. A miss on `IVertexBufferManager`, VB/IB/Draw or `IEngine` makes `Initialize` return `-1`; without `IMaterialLibrary` it only writes `FDUMP` |
| Materials (`IMaterial::Initialize`) | `TextureLibraryA`, `IRenderPipeline`, `IRPDraw`, `IVertexBufferManager` |
| `FLAppearance` | `IMaterialLibrary`, `IRenderPipeline`, `IVertexBufferManager`, `TextureLibraryA`, `IRenderer` |
| `BigImage` | from the pipeline in the descriptor: `QueryDeviceAbility`, `TextureLibraryA` (SystemContainer forwards the request to Shading) |

## RP9: the Direct3D 9 pipeline

A single `DirectX9` object (`CDirectX9`, `src/Engine/RP9/RP9Internal.h`) provides eight interfaces at once. Each is its own sub-object with its own vtable: `IRenderPipeline`, `IVertexBufferManager`, `IRPDraw`, `IRPIndexBuffer`, `IRPVertexBuffer`, `IGammaControl`, `IRPTexture` and `IAggregateComponent`.

`src/include/Render/IRenderPipeline.h` declares the pipeline methods. For the differences between Direct3D 9 and what `rp8.dll` does with Direct3D 8, see [rp9.md](rp9.md).

Device lifecycle:

- `Startup` (slot 3) creates `IDirect3D9`, enumerates the adapters, and reads the `[RenderPipeline]` section and MGSDB. It does not create the device.
- `CreateBuffers` (slot 12) is the only place where `IDirect3DDevice9` is created or reset. The mode-selection code of the client calls it (`RenderMgrCreateBuffers`, `FUN_004249c0` in the original). DALib does not call it.
- Device readiness is a bit in the pipeline state. Methods that need the device check it under three different conditions, each with its own `FDUMP` text: outside of startup, outside of create_buffers, and outside of the device lifetime.
- Frame: the client calls `BeginScene` and `EndScene`. `SwapBuffers` does `Present`.
- Slot 4 shuts the pipeline down (DALib `Shutdown`). Slot 14 releases GPU resources without touching the device.

The `[RenderPipeline]` keys configure the device: `DeviceId`, `DeviceType`, the vertex processing flags, `FPU_PRESERVE`, `MULTITHREADED` and the default state keys. The MGSDB file (`FLConfigDatabase.txt`) is a list of "bad" drivers and cards. The pipeline uses it to set workaround flags (`FL_BAD_*`, `NoAlphaTest`, `DefaultBltNotFlip`, and others) and the array of device capabilities.

`QueryDeviceAbility(index)` reads the capabilities. ximage uses the indices 5, 6 and 7 (`TEXTURE_SQUARE_ONLY`, `TEXTURE_MAX_WIDTH`, `TEXTURE_MAX_HEIGHT`). Cubemap loading checks `TEXTURE_CUBEMAPS`.

**RP9 implementation details**

- **Textures.** A texture handle is an 8-byte wrapper `{IDirect3DTexture9* | cube, kind}` (`Rp9TextureHandle`). File loading (`IRPTexture`) goes through `src/Engine/RP9/Image.*`. It replaces the D3DX 8.1 that the original links statically (the original has no `d3dx8.dll` import). The decomp needs no D3DX library or DLL. The file bytes are read through the supplied `IFileSystem` (map and view) and are not copied.
- **States.** Requests for render and texture-stage states are deferred and merged in `FlushDrawState` before every draw, as in the original. `GetPipelineState` reads a separate mirror and does not read the queue. The light manager (`StateCache`) works as in the original: light entries, a pool of 64 indices and a deferred `LightEnable`.
- **Vertex buffers.** `CreateVB` with the pool flag returns buffers by FVF from the shared pool of `IVertexBufferManager` (a `DISCARD` / `NOOVERWRITE` ring). The index buffer for `DrawIndexedPrimitiveVB` is an internal scratch IB. It is not the one `CreateIB` creates.
- **Draw.** The four draw calls (`DrawPrimitive`, `DrawIndexedPrimitiveUp`, `DrawPrimitiveVB`, `DrawIndexedPrimitiveVB`) and `IRPDraw` slot 3 flush the deferred state before every draw (`FlushDrawState`: streams, matrices, lights). The matrices (`SetWorld`, `SetView`, `SetModelview`, `SetProjection`) accept 12 or 16 floats. `SetView` and `SetModelview` apply ZFlip.

## RendComp: renderer and meshes

`RenderManager` implements `IRenderer` and `IRenderer2`. It owns the list of `IRenderComponent` plugins read from `[RenderManager]` in INI order: VMesh, TriMesh, SphereMesh.

For a new archetype the engine asks the plugins in turn (slot 3 of each is a "claim"). The first plugin that does not return `-1` gets the archetype and creates the instances. The LOD tables `Switch2`, `MultiLevel` and `Level<N>` in the UTF are supported as well.

`IRenderer2::RenderInstance` draws the mesh through `IRenderComponent::BindMeshInstance` and `RenderInstance`. The material handles binding, primitive submission and teardown.

Before submit, the plugin sets the matrices. If pipeline state 7 (`VIEWSPACE_LIGHTS`) is zero, it calls `SetWorld(world)`. Otherwise it computes `view × world` through `3DMathEngine` (`x86math.dll`) and calls `SetModelview`.

The material is found by the CRC of its name in `IMaterialLibrary` (`FindMaterialByCRC`, which does not create one). When the plugin claims an archetype, it loads `Texture library` and `Material library` from the same UTF.

**Submitting primitives to the GPU**

- `VMesh` and `SphereMesh` do not draw primitives themselves. The submit slot (10) of the material goes to `IRenderPipeline::DrawIndexedPrimitiveVB`. If the submit has the flag `0x100` set (`VMesh` adds `0x10C`), it goes to `IRPDraw` slot 3.
- Only `VMeshWire` (wireframe and collision, primitive `2`) and the client callback of `BigImage` (screen tiles) call `IRPDraw` directly.
- The submit context is the structure `MaterialSubmitContext` (0x24 bytes). Its fields are indices, the VB listing, an 8-byte scratch with the index base, and the replaced material. They are declared in `src/include/Render/IMaterial.h` and filled by the plugins in the layout of the original.

**Face group edits**

Both TriMesh and VMesh handles and instances answer `IID_IMeshRead`. Use `OpenFaceGroup(index)` to read a group's primitive type, material and channels. The material comes with a reference. `GetFaceGroupData` returns a borrowed `MeshStreamView` with byte stride, element size and count. VMesh interleaves its channels. Read-only close leaves the stream valid until the mesh changes or is destroyed. Lock channels before reading their 16-bit indices through `MeshIndexView`. Unlock or close ends the lifetime of temporary indices.

Only TriMesh answers `IID_IMeshEdit`. Its `IMeshEdit` extends `IMeshRead` with group, material and channel edits. Use `OpenFaceGroupForEdit(index)` for geometry changes. Channel edits use private streams, with up to four extra channels. `CloseFaceGroup` writes back locked indices and compacts the streams. An instance follows its current level of detail. Close the group before switching levels.

The old `1.11_IMesh` query fails. Tools and plugins using the old interface need the new headers and a rebuild. The original TriMesh could also split a mesh by a plane; the decomp does not have that split, and `IRenderComponent` has no `SplitByPlane` slot.

`ResetMesh` clears the TriMesh selection so a tool can add the first group again. `AddFaceGroup` gives the new group an empty vertex descriptor. A tool can write a position channel before assigning any triangle corners. `python -I tools/harnesses/trimesh_tests editor` checks both operations, reopens the new group and compares the first group's positions after removing the new one.

### Vertex layout

The HUD wireframe, asteroid billboard and nebula paths use [FvfSize.h](../../src/include/Render/FvfSize.h) to find the start of each vertex and its colour and texture coordinates. The original client calculates position size at `0x00552440`, colour size at `0x00552480` and texture coordinate size at `0x004061a0`.

### HUD target wireframes

The target panel temporarily selects LOD 3 and builds a [part cache](../../src/Freelancer/Client/Common/Graphics/PartCache.cpp) with the root transform set to identity. Each part uses its authored wireframe if available. Otherwise the client counts eligible mesh edges, then copies their vertices and indices. The cache owns the copied buffers. The engine retains the instances.

The original client copies a transform at `0x00406880`. The cache and pilot model use ordinary `Transform` copies here.

### Mesh formats read by RendComp

All are UTF nodes (`.cmp`, `.3db`, `.vms`), read through `IFileSystem` (ReadFile.dll).

**VMesh.** The `VMeshPart` node points to a `VMeshRef` record (0x3C bytes: start vertex and index, vertex count, facegroup range, bounding data). The vertices and indices are in `VMeshData` from `VMeshLibrary` (a cache keyed by the CRC32 of the name). The `VMeshData` header:

- `+0x00`: flags. Bit 0 means "new format". Without it, FDUMP reports "mesh in old format".
- `+0x08`: facegroup count.
- `+0x0A`: index count.
- `+0x0C`: FVF bit mask.
- `+0x0E`: vertex count.

After the header come the facegroups of 0xC bytes (material CRC, vertex range, index length), the `uint16` indices, and the vertices. The layout of the FVF mask and the offset tables are in `src/include/RendComp/RendComp.h` and `src/Engine/RendComp/FVMeshLibrary.cpp`.

**TriMesh.** The `Mesh` node is required. Inside `Geometry` are the pools `Points` (3 floats), `Vertex_normals`, `UV0` and `UV1` (2 floats), `Color0` (ARGB), and the paired `*_indices`. The `*_indices` are `uint32` arrays of "corners" with a common count (a corner is an index into each pool). In `Face_groups`, `Count` is followed by `Group<N>`. Each group has `Material_name` (the CRC of the lower-cased name), `Tristrip_indices` (checked first) or `Face_indices` (`uint16`, corner numbers), and optionally `Edge_indices` and `Edge_angles`. UV animation uses `UV0_anim_lookup`, `UV0_frame_count`, `UV0_anim`, `UV0_fps` and `UV0_interpolate`. `[TriMesh] tristrips = 0` converts strips into triangle lists. 39 stock `.3db` files use this branch: the 36 ship shield meshes (for example `DATA/SHIPS/BORDER_WORLD/BW_ELITE/bw_elite_shield.3db`), `no_thruster.3db`, `tlrtube.3db` and `m10_navbouy.3db`. Vertices are drawn from the locked memory of `IVertexBufferManager` (`CopyVertexData` every frame). TriMesh has no VB or IB of its own.

**SphereMesh.** The `Sphere` node has `Radius`, `Sides` (the number of `M<N>` materials) and optionally `M0..`. The mesh is built at runtime (cube to sphere, six faces, limited level of detail). If `Sides > 6`, the second loop draws the atmosphere with the `AtmosphereMaterial` material.

## ximage: BigImage

Shading decodes TGA and DDS files before passing the raster to ximage.

`BigImage` accepts a raster (a raw buffer or an `IBigImageSource`) and cuts it into tiles by the device limits (`QueryDeviceAbility` 6 and 7). Without `TEXTURE_SQUARE_ONLY`, the trailing tiles are rounded up to a power of two. It creates one texture per tile through the pipeline (`CreateTexture`, `SetTextureLevelData`) and stores UV quads (8 floats per tile).

`Draw` computes UVs for a pair of rectangles. For each tile it calls the cdecl callback of the client (`FBigImageDrawTile`: handle, packed ARGB, 4 screen coordinates with a shift of `-0.5`, 8 UVs). The 2D batcher of the client does the drawing.

The creation descriptor is `BigImageDesc` (0x2C bytes). It is not the common 0x14-byte `AGGDESC`. See `src/include/XImage/XImage.h`. `IBigImage2` has 12 slots, and `IBigImage` is the same object. In the client, `Intro` (logo) and `RichDisplay` use it.

## Known limits

- The repository has no pixel comparison with the original.
- `jflp.dll` and `HudShift.dll` must not be added to `bin/DACOM.INI`. They patch fixed addresses (including inside RendComp) and crash an exe that is not the original.
