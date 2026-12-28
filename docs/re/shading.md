# Shading: textures, materials, FLAppearance

`Shading.dll` loads textures and materials and sorts translucent draws. `flmaterials.dll` adds the materials of Freelancer and the component `FLAppearance`. This page documents the material types, the nodes of material and texture files and the rules for a new material. [render.md](render.md) documents the meshes, and [engine configuration](../ini/engine-dacom.md#12-shading-materialbatcher-batchedmaterials-materialmap-texturelibrary-textureformatmaps) the INI sections.

All materials use the fixed-function states of Direct3D. There are no shader files. A material sets the states in `Bind`, draws in `Submit` and restores them in `Teardown` (`src/include/Render/IMaterial.h`).

## Material creation

1. A mesh names its material by the CRC of the name.
2. `MaterialLibrary` reads the type of the material from its file `Type`.
3. The rules in `[MaterialMap]` can replace the type by the type or the name of the material.
4. The library creates the DACOM component with the name of the type.
5. If a rule in `[BatchedMaterials]` matches, a `BatchedMaterial` that contains the material is created instead.

A material whose name is already in the library is not loaded again.

## Material types

A type name lists the colours and textures of the material: `Dc` and `Dt` are the diffuse colour and texture, `Ec` and `Et` the emissive ones, `Oc` and `Ot` the opacity, `Bt` a detail texture. The suffix `Two` stands for a two-sided material.

| DLL | Types |
|---|---|
| `Shading.dll` | `DcDt`, `DcDtEc`, `DcDtOcOt`, `DcDtEcOcOt`, `EcEt`, `Nebula`, each also with `Two`; `BtDetailMapMaterial`, `BtDetailMapTwoMaterial`, `DcDtEt`, `AtmosphereMaterial`, `NullMaterial`, `LightMap`, `DetailMapMaterial`, `DetailMap2Dm1Msk2PassMaterial`, `IllumDetailMapMaterial`, `Masked2DetailMapMaterial` |
| `flmaterials.dll` | `NomadMaterial`, `NomadMaterialNoBendy`, `HUDIconMaterial`, `HUDAnimMaterial`, `ColorizeMaterial`, `CloakMaterial`, `WireMaterial`, `WireMaterial2`, `ExclusionZoneMaterial`, `GlassMaterial`, `HighGlassMaterial`, `GFGlassMaterial`, `EnvMapMaterial`, `BackdropMaterial`, `StarsphereMaterial`, `ShadowMaterial`, `EngineGlowMaterial`, `VisibleCounterMaterial`, `PlanetWaterMaterial` |
| `Deformable2.dll` | `EyeMaterial` |

`DcDtEtTwo`, `EcEtOcOt` and `DcDtEcEt` exist only as type names in files. `[MaterialMap]` must replace them.

A two-sided material is drawn twice, first its front and then its back.

> **Original bug, fixed in the decomp:** [EN-254](../retail_bugs_fixed.md#en-254)
>
> The back of a two-sided material with holes in its texture is drawn with other limits for the holes than the front, which gives the holes black edges. In the decomp both sides have the same holes.

### Material files

Each material is a folder below `Material library` with `Type` and the values of its type. A value that is missing keeps its default.

| File | Content |
|---|---|
| `Ac`, `Dc`, `Ec`, `Sc` | Ambient, diffuse, emissive and specular colour, three floats |
| `Oc`, `Sp` | Opacity and specular power, one float |
| `Dt_name`, `Et_name`, `Bt_name`, `Dm_name`, `Dm0_name`, `Dm1_name` | Texture name |
| `Dt_flags` and the same for each texture | uint32: bits 0-1 addressing in U, bits 2-3 in V (`D3DTEXTUREADDRESS` less 1), bits 4-7 wrap mode |
| `TileRate`, `TileRate0`, `TileRate1` | Repetitions of a detail texture, float |
| `Bin` | uint32, bin of the batcher |

The parameter tables in the files `src/Engine/Shading/*Material.cpp` and in `src/Engine/FLMaterials/FLMaterialsInternal.h` list the values and defaults of each type.

### Adding a material type

1. Derive a class from `CMaterial` and write `Bind`, `Submit` and `Teardown`.
2. Return a parameter table from `GetParameterTable`. Loading, saving and range checks use it.
3. Register the class with its type name in `Shading.cpp` or `FLMaterials.cpp`.
4. Restore in `Teardown` each state that other materials do not set.

## Texture files

`TextureLibrary` reads the node `Texture library`. Each texture is a folder with one of these forms:

| File | Content |
|---|---|
| `MIPS` | A DDS file: DXT1 to DXT5 or 16, 24 or 32 bits per pixel |
| `MIP0` to `MIP9` | A TGA file per level: with palette, colour or greyscale. Run-length coding is not supported: such a file loads, but looks wrong |
| `CUBE` | A cube map as DDS |
| `Texture count`, `Frame count`, `FPS`, `Frame rects` | An animated texture. Its images are the textures `<name>_0`, `<name>_1` and so on. `Frame rects` has 20 bytes per frame: the number of the image (uint32) and four floats, the two corners of the part to draw |

The CRC of the name identifies a texture. The format on the graphics card is the first match in the table of `[TextureFormatMaps]`.

## Batching

`MaterialBatcher` collects the draws of batched materials. Bin 0 draws at once. Bin 1 is sorted by depth and drawn by a flush. Without the file `Bin`, a translucent material is in bin 1 and any other in bin 0.

A queued draw refers to the material until the flush. The vertices and indices are copied unless the caller sets `MATERIAL_SUBMIT_KEEP_VERTICES` or `MATERIAL_SUBMIT_KEEP_INDICES`; it must then keep them until the flush. The depth is that of the caller with `MATERIAL_SUBMIT_SORT_DEPTH`, otherwise the average of the vertices.

## Material animation

`MaterialAnimation` moves and scales the texture coordinates of a material. It reads the folders below `MaterialAnim`, each with the name of a material:

| File | Content |
|---|---|
| `MACount` | uint32, number of steps |
| `MAFlags` | uint32 |
| `MADeltas` | 20 bytes per step: duration in seconds and the change per second of U offset, V offset, U scale and V scale |
| `MAKeys` | 16 bytes per step after the first: the four values at its start |

## FLAppearance

`IFLAppearance` draws with override materials, which replace the materials of a mesh: cloak, environment map, colouring, wire, shadow, backdrop and starsphere. It stores one value per root instance. The environment map uses it as a texture name, cloak and Nomad as an opacity.
