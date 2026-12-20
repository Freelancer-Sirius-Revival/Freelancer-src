# Shading: textures, materials, FLAppearance

`Shading.dll` manages texture and material libraries, batching, animation and base material types. `flmaterials.dll` adds Freelancer-specific materials and the `FLAppearance` component. This page documents material creation, the factories, the `IMaterial` interface, the texture library, batching and `FLAppearance`. See [render.md](render.md) for the full rendering pipeline.

Function comments in `src/Engine/Shading` and `src/Engine/FLMaterials` include original addresses and vtable slots. See [intentional changes](../deviations.md), [fixed bugs](../retail_bugs_fixed.md) and [preserved bugs](../retail_bugs_kept.md).

The public material interfaces are in `src/include/Render/`, with texture and batching interfaces in `src/include/Shading/Shading.h`. `Deformable2.dll` implements its own `IMaterial` for eyes (`src/Engine/Deformable2/EyeMaterial.*`).

## Model: fixed-function pipeline

`shading.dll` and `flmaterials.dll` contain no HLSL and no vertex or pixel shaders. When a material is bound, it sets Direct3D states through the pipeline (`SetMaterial`, `SetRenderState`, `SetTextureStageState`, `SetTextureStageTexture`, `SetTextureStageTransform`). Submitting the material issues the draw call.

The material type takes the place of a "technique". It is the name of a registered DACOM factory (`DcDt`, `Nebula`, `NomadMaterial`, and others).

The original binaries do not expand the abbreviations in the names (`Dc`, `Dt`, `Ec`, `Et`, `Oc`, `Ot`, `Bt`). From the property names, `Dc` and `Dt` are diffuse colour and texture, `Ec` and `Et` are emissive, `Bt` is detail texture, and `Oc` and `Ot` are probably opacity. The suffix `Two` is a separate registered type, probably a two-sided variant.

## Material creation

1. A mesh or room refers to a material by name. The CRC of the name is the key in `IMaterialLibrary`.
2. `IMaterialLibrary` loads the UTF node `Material library` (`Material count`, then child directory nodes; each has a `Type` field) through `IFileSystem`. It creates the object through `CreateInstance` with the type name.
3. The `[MaterialMap]` section in `DACOM.INI` can override the type. The line `Type = Type` renames a type. The line `name = <regex> = Type` substitutes a type by material name. For example, `^nomad.*$` gives `NomadMaterialNoBendy`, `^ui_.*` gives `HUDIconMaterial` and `^sea_anim.*$` gives `PlanetWaterMaterial`. The factories of Shading and flmaterials register in one shared DACOM registry, so the map does not tell which DLL a type belongs to.
4. `[BatchedMaterials]` (`Type = .*OcOt`, `Name = ...`) holds the rules of `MaterialBatcher`. The selected bin determines whether matching materials draw immediately or wait for a flush.
5. `FLAppearance.Initialize` creates the override materials through the library and registers them by name CRC. They are `ColorizeMaterial`, `WireMaterial`, `WireMaterial2`, `CloakMaterial`, `EnvMapMaterial`, `BackdropMaterial`, `StarsphereMaterial`, `ShadowMaterial` and `VisibleCounterMaterial`. The engine accesses them by index (`IFLAppearance::GetOverrideMaterial`).

## Factories

**Shading** (`RegisterComponent`, priority `0x80000000`):

- Services: `TextureLibrary`, `MaterialLibrary`, `MaterialBatcher`, `MaterialAnimation`, `BatchedMaterial`.
- Materials: `DcDt`, `DcDtEc`, `DcDtOcOt`, `DcDtEcOcOt`, their `...Two` variants, `DcDtEt`, `EcEt`, `EcEtTwo`, `AtmosphereMaterial`, `Nebula`, `NebulaTwo`, `NullMaterial`, `LightMap`, `DetailMapMaterial`, `DetailMap2Dm1Msk2PassMaterial`, `IllumDetailMapMaterial`, `Masked2DetailMapMaterial`, `BtDetailMapMaterial`, `BtDetailMapTwoMaterial`.

The names `DcDtEtTwo`, `EcEtOcOt` and `DcDtEcEt` have no factories. They only appear as source names in `[MaterialMap]`.

**flmaterials** has 19 material types: `NomadMaterial`, `NomadMaterialNoBendy`, `HUDIconMaterial`, `HUDAnimMaterial`, `ColorizeMaterial`, `CloakMaterial`, `WireMaterial`, `WireMaterial2`, `ExclusionZoneMaterial`, `GlassMaterial`, `HighGlassMaterial`, `GFGlassMaterial`, `EnvMapMaterial`, `BackdropMaterial`, `StarsphereMaterial`, `ShadowMaterial`, `EngineGlowMaterial`, `VisibleCounterMaterial` and `PlanetWaterMaterial`. It also has the `FLAppearance` component (an engine aggregate, `[Engine]`).

Several names map to one class: Backdrop and Starsphere, Glass, HighGlass and GFGlass, and Nomad and NomadNoBendy. The last two differ only in a flag that the initialisation slot sets from the name in the descriptor.

All material factories require an `AGGDESC` of size `0x14` with the type name at `+4`. `FLAppearance` requires `0x18`.

## `IMaterial` interface

`src/include/Render/IMaterial.h` declares all 32 slots in the original vtable order. The original omits method names, so the decomp names them by function. Shading, flmaterials and Deformable2 implement the interface. RendComp, Alchemy and the client call it.

Main lifecycle:

1. `Initialize(outer)` (slot 3) queries `TextureLibraryA`, `IRenderPipeline`, `IRPDraw` and `IVertexBufferManager` on the outer object.
2. `LoadFromFileSystem` (slot 4) reads the properties from UTF.
3. Per frame: `Bind` (8), `Submit` (10), `Teardown` (9).

`ApplyVerify` (6) wraps bind and the pipeline state check (`VerifyState`).

`Submit` takes a context, the primitive type, the vertex start and count, the index start and length, and flags (7 arguments). The flag `0x100` sends drawing to `IRPDraw`. Without it, drawing goes to the pipeline slot `DrawIndexedPrimitiveVB`. The context is `MaterialSubmitContext` (0x24 bytes), declared in `IMaterial.h`.

**Calling conventions differ within one table.**

- Slots 3..19 (including bind, submit and teardown, 8, 9 and 10) are `__stdcall` with an explicit `this` (DACOM style, `DACOM_API`).
- Slots 20..28 are `__thiscall` in the original (`this` in ECX), and the header declares them that way. They are: class name, destructor, `InitializeFromDescriptor`, `ApplyInitialRenderStates`, `Setup`, property range check, value write, parameter table, property address.
- Slots 29..31 are the internal QI, AddRef and Release of the aggregate.

The conventions follow from the calling side, because `RET n` alone does not distinguish them. `ResolveTextures(float Delta)` takes `float` by value.

**Parameter system.** Most materials describe their properties with a table of records of `0x4C` bytes (`ShadingPropertyRecord`: flags, file name, description and metadata, then three typed values (`ShadingPropertyValue`) of `0x14` bytes each: the default, the minimum and the maximum of the range check).

- The type tag of a value: 1, 8, 9 and 10 are a 32-bit word. 2 is a float. 3 and 4 are a vector of three or four floats. 5 and 7 are an owned string (process heap). 6 is `IDAComponent*` with `AddRef` and `Release`.
- Slots 16, 17, 18 and 19 are the parameter count, the descriptor, and reading and writing a value by index. Slot 27 returns the table and the record count, 25 is the range check, 26 writes a value into a table record, and 28 returns a field address.
- The parameter loader reads typed UTF leaves (`Dc`, `Ac`, `Dt_name`, `Dt_flags`, `Opacity`, `Texture Name`, `NomadTexture Name`, and others) through `IFileSystem::OpenByDesc`, `Read` and `CloseFile`. `SaveProperties` writes them back.

**The common bind prefix** in the DcDt, LightMap, Nebula and Atmosphere family is: `SetMaterial(this+0x20)`, `COLORVERTEX` when vertex colours are present, binding of the stage-0 texture, `TEXCOORDINDEX`, and U/V addressing from the texture block. After that, each family sets its own RS/TSS (blend mode, `LIGHTING`, a second stage for detail maps). The tables of concrete values are in the `Bind` bodies of the material classes (`src/Engine/Shading/Material.cpp`, `src/Engine/FLMaterials/FLMaterialClasses.cpp`, `src/Engine/FLMaterials/Wire2Material.cpp`).

## TextureLibrary

`TextureLibrary` (`TextureLibraryA` and `ITextureLibrary2`) stores named textures and groups.

It loads from the UTF node `Texture library` (`.txm`). For each child entry it reads one of these:

- `MIPS`: DDS, DXT1–5 and uncompressed 16, 24 and 32 bit.
- `MIP0..MIP9`: uncompressed TGA types 2 and 3, 8 to 32 bit (RLE-compressed types 10 and 11 are not decoded and are rejected).
- `CUBE`: `IRPTexture` loads cubemaps through [RP9](rp9.md). The original RP8 uses D3DX 8.1.

TGA levels are uploaded in the original pixel format (with a palette for 8-bit) through `CreateTexture` and `SetTextureLevelData`.

Each load creates a new group with a sequential ID. An entry can be animated (several frames, FPS, frame rectangles: "Texture count", "Frame count", "Frame rects"). The library then keeps the playback state separate from the canonical entry.

A table chooses the pixel format. It is filled with 8 default rows and the `TextureFormatMaps` section from the INI (FourCC and mask pairs give an internal format id; `DXT1–5`, `DAOP`, `DAOT`, `DAAA`, `DAAL`, `DAA1`, `DAA4`, `DAA8`). The keys `[TextureLibrary] TEXTURE_LOD_LOAD` and `TEXTURE_LOD_LOAD_MIN` limit the loaded levels.

Lookup is by name CRC. `FindTextureByCRC` returns an entry with a reference. `GetTextureFrame` returns the GPU handle and the frame UVs.

## MaterialBatcher and MaterialAnimation

`CBatchedMaterial` uses the material file's `Bin` when present. Otherwise it selects bin 1 for translucent materials and bin 0 for the rest. By default, bin 0 draws immediately and bin 1 queues draws for sorting. `BufferSize` sets the scratch space for copies and sort data. `Bin1SortOrder` controls the sort direction and whether to sort individual triangles.

`CMaterialBatcher::Submit` copies the transforms into each queued record. It borrows the material and any replaced material until the draw completes. It copies vertex and index data into scratch space unless the caller sets `MATERIAL_SUBMIT_KEEP_VERTICES` or `MATERIAL_SUBMIT_KEEP_INDICES` for the corresponding buffer. Triangle sorting writes a separate index list when the original indices belong to the caller.

During a flush, consecutive draws can share a material binding. `MATERIAL_RENDER_REBIND` forces a fresh bind for each draw. With `MATERIAL_SUBMIT_SORT_DEPTH`, the batcher sorts by the negative of the supplied depth. Otherwise it averages the camera-space Z coordinates of all positions in the vertex stream.

`MaterialAnimation` (`IMatAnimLibrary`) loads UV animation data from `MaterialAnim` nodes (`MACount`, `MAFlags`, `MADeltas`, `MAKeys`) and creates instances that the tick updates. A material with an active animation enables the texture coordinate transform (`TEXTURETRANSFORMFLAGS`).

## FLAppearance (`IFLAppearance`)

`FLAppearance` stores one value per root instance. EnvMap reads a borrowed texture name. Cloak and Nomad read the same slot as a floating-point opacity. `CEnvMapMaterial` retains the texture record until the name changes or the material is destroyed. It resolves the frame handle on each bind.

The component also stores the directional light and override materials. It draws backdrops (`DrawBackdrop`), skies (`DrawStarsphere`) and shadows (`DrawFadingShadows`, `DrawFixedShadows`). `CountVisibleGeometry` counts visible vertices and indices.

The shadow texture is `efxshadow` from `DATA/FX/efx.txm`.

## Known limits

- Every material family has its parameter table (`GetParameterTable`, slots 16–19 and 25–28) in `src/Engine/Shading/Material.cpp` and `src/Engine/FLMaterials/FLMaterialsInternal.h`. The render state and texture stage values of each family are not compared with a render of the original.
- The component-factory base that this module shares with other modules is `CDacomComponentFactory` in `src/include/DACOM/DacomComponentFactory.h`.
