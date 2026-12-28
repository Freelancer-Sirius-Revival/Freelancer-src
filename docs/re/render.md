# Renderer: RendComp, meshes and ximage

`RendComp.dll` draws meshes through the [Direct3D 9 pipeline](../architecture/d3d8-to-d3d9-pipeline-rp9.md) of `RP9.dll`. `ximage.dll` draws large images. This page documents the render components, the mesh interfaces and the mesh formats.

[shading.md](shading.md) covers materials and textures, [alchemy.md](alchemy.md) effects and [frame draw order](../architecture/frame-draw-order.md) the passes of a frame.

## Components

| DLL | Components |
|---|---|
| `RP9.dll` | `DirectX9`: device, buffers, textures, states, lights, draw calls |
| `Shading.dll` | Texture and material libraries, batches, material animation |
| `flmaterials.dll` | Materials of Freelancer, `FLAppearance` |
| `RendComp.dll` | `RenderManager`, the mesh plugins `VMesh`, `TriMesh` and `SphereMesh`, `VMeshLibrary`, `VMeshWire` |
| `ximage.dll` | `BigImage` |

The DLLs do not link to each other. A component gets the interfaces of the others through `QueryInterface` on its parent, with the names of `src/include/DACOM/IIDs.h`. `src/include/Render`, `Shading`, `RendComp` and `XImage` declare the interfaces.

[`DACOM.INI`](../ini/engine-dacom.md) lists the components: `[System]` the libraries and the pipeline, `[Engine]` the renderer and `[RenderManager]` the mesh plugins. The pipeline must be in `[System]`, because `RenderManager` needs it with its vertex buffer manager. Without a material library it only writes an error to the log.

`Startup` of the pipeline selects the adapter and reads `[RenderPipeline]` and `FLConfigDatabase.txt`. `CreateBuffers` creates or resets the device; the client calls it when it sets the display mode.

## Meshes

For each new archetype `RenderManager` tries the mesh plugins in the order of `[RenderManager]`. The first one that finds its node in the file loads the archetype. In a model with `MultiLevel` the last one that finds its node loads the level. The client loads the textures and materials of the file (`Client/Common/Graphics/MaterialLib.cpp`). A mesh finds its materials by the CRC of the name, which ignores case, so a material with this name must be loaded.

A model can have levels of detail: `RenderManager` reads the nodes `MultiLevel`, `Level<N>` and `Switch2` and selects the level by distance.

### Reading and editing face groups

`TriMesh` and `VMesh` archetypes and instances answer `IID_IMeshRead` (`src/include/Render/IMesh.h`), which gives the type, material and vertex channels of a face group. Only `TriMesh` answers `IID_IMeshEdit`, which changes them.

- `GetFaceGroupData` returns a borrowed view with a stride. It is valid until the mesh changes or is deleted.
- Lock a channel before you read its indices. They are valid until you unlock or close the group.
- An instance uses its current level of detail. Close the group before you change the level.
- `CloseFaceGroup` writes the changed channels back.
- After `ResetMesh` or `AddFaceGroup`, write the positions before the triangles.

After a change in this code, run `python -I tools/harnesses/trimesh_tests editor`.

### Vertex layout

Use `src/include/Render/FvfSize.h` for the size of the parts of a vertex. The order in a vertex is position, normal, colour, texture coordinates.

### Target wireframes

The target panel of the HUD draws level of detail 3, or the last level of a model with fewer, as a wireframe (`src/Freelancer/Client/Common/Graphics/PartCache.cpp`). A part with a `VMeshWire` node uses its lines. For other parts the client selects edges of the mesh.

## Mesh formats

The mesh files (`.3db`, `.cmp`, `.vms`) are [UTF files](readfile.md). These are the nodes that `RendComp.dll` reads. All numbers are little-endian.

### VMesh

`VMeshLibrary` has one folder for each mesh with a `VMeshData` leaf. `VMeshPart` has a `VMeshRef` leaf, which names the mesh by the CRC of the folder name and selects a range of it.

`VMeshData`:

| Offset | Type | Content |
|---|---|---|
| `0x00` | uint8 | Bit 0 must be set: the indices are relative to their face group |
| `0x04` | uint32 | `D3DPRIMITIVETYPE` |
| `0x08` | uint16 | Number of face groups |
| `0x0A` | uint16 | Number of indices |
| `0x0C` | uint16 | Vertex format (`D3DFVF_...`) |
| `0x0E` | uint16 | Number of vertices |
| `0x10` | | Face groups, then the uint16 indices, then the vertices |

Face group (12 bytes): uint32 CRC of the material, uint16 first vertex, uint16 last vertex, uint16 number of indices, uint16 not used.

`VMeshRef` (60 bytes):

| Offset | Type | Content |
|---|---|---|
| `0x00` | uint32 | Size of this record, 60. Not read |
| `0x04` | uint32 | CRC of the mesh name |
| `0x08` | uint16 × 6 | First vertex, vertices, first index, indices, first face group, face groups |
| `0x14` | float × 6 | Bounding box |
| `0x2C` | float × 4 | Centre and radius |

`VMeshWire` has a `VWireData` leaf with the lines of a wireframe:

| Offset | Type | Content |
|---|---|---|
| `0x00` | uint16 | Size of this header, 16. Not read |
| `0x04` | uint32 | CRC of the mesh name |
| `0x08` | uint16 | First vertex in the mesh |
| `0x0A` | uint16 | Number of different vertices that the lines use |
| `0x0C` | uint16 | Number of indices |
| `0x0E` | uint16 | Number of vertices |
| `0x10` | uint16 | Indices, two for each line |

### TriMesh

The `Mesh` folder has:

- `Geometry`: the arrays `Points` and `Vertex_normals` (3 floats), `UV0` and `UV1` (2 floats) and `Color0` (ARGB). Each has an index array (`Point_indices`, `Vertex_normal_indices`, `UV0_indices`, ...) with one uint32 for each corner. All index arrays have the same length.
- `Geometry`, animated texture coordinates: `UV0_anim_lookup`, `UV0_frame_count`, `UV0_anim`, `UV0_fps`, `UV0_interpolate`.
- `Face_groups`: `Count` and the folders `Group0`, `Group1` and so on. Each has `Material_name` and the corner numbers as uint16, in `Tristrip_indices` or else in `Face_indices`. `Edge_indices` and `Edge_angles` are optional.

The ship shields use this format. The vertices are copied to a dynamic buffer in every frame, so use `VMesh` for large meshes.

### SphereMesh

The `Sphere` folder has `Radius`, `Sides` and the material names `M0` to `M<Sides - 1>`. The mesh is a cube with rounded faces, one material for each face. A seventh material of the class `AtmosphereMaterial` draws the atmosphere.

## BigImage

`BigImage` cuts an image into tiles of the texture sizes that the device allows. The caller passes pixels or an `IBigImageSource` in a `BigImageDesc` (`src/include/XImage/XImage.h`), and a function that draws one tile. The client uses it for the start images and `RichDisplay`.
