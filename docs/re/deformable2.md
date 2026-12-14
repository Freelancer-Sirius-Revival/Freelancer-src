# Deformable2.dll

Deformable2 combines the skeleton, animation, deformable meshes and character materials. DACOM registers the `Deformable` component, and EngBase attaches it as a child engine component. The shared interfaces and part descriptions are in `src/include/EngBase/EngBase.h`. The internal models are in `src/Engine/Deformable2/`. EyeMaterial is a separate `IMaterial` implementation in the same module.

## Component and dependencies

`CDeformableObject` implements `IDeformable` and `IEngineComponent`. The outer QueryInterface, AddRef and Release go to the controlling component. The nested `CDeformableInner : IDAComponent` serves the non-delegating side of aggregation. The factory creates the component. `IDeformable::Create` creates a separate `CDeformInstance` with parts and a queue of animation and IK events.

The constructor acquires the system container and the engine. Initialization connects the render pipeline (`IRenderPipeline`), the material library, the VB and IB managers, animation, channels and the RendComp renderer. Each cache has its own ownership rule. Some QueryInterface results are released at once, and the pointers stay borrowed. Changing such fields to concrete types adds no references and does not extend the lifetime of objects.

## Loading parts and meshes

Deformable2 traverses the UTF archive through ReadFile's `IFileSystem`. After a child node is processed, the `".."` transition returns the file system to the parent. The open descriptor uses the published `FileSystemDesc` and keeps the size of the prefix that is passed. It does not assume additional fields of other file system modes.

A part description specifies the file source, the LODs and their fractions. Loading joins the `DFMSkeleton` skeleton, the face groups, the geometry and the weight tables.

The mesh cache is indexed by the CRC of the name and holds a shared `CDeformMesh`. This is either the module's own DFM mesh `CMeshArchetype`, or a `CVmeshWrapper` with a VMesh library that is obtained through the engine. A cache hit keeps the reference counting of the original.

| UTF nodes | Data |
|---|---|
| `DFMSkeleton`, `Bone to root` | Bone hierarchy and initial transforms |
| `Geometry`, `Points`, `Vertex_normals` | Positions and normals |
| `Point_indices`, `UV0`, `UV0_indices` | Position indices and UV streams |
| `Face_groups`, `Material_name`, `Face_indices`, `Tristrip_indices` | Material groups and triangles |
| `Point_bone_count`, `Bone_id_chain`, `Bone_weight_chain` | Vertex-to-bone links and weights |
| `UV_bone_id` and related UV parameters | UV deformation records for the material |

## Transforms and drawing

`FLodHolder` links the skeleton to `CBoneRuntime : IEngineInstance` and to the EngBase bone instances. The local pose and the skinning matrix are separate areas of the runtime bone. `CBoneRuntime::JointChanged` is the `IEngineInstance` slot that EngBase calls when a joint changes. It sets the pose-changed flag and keeps the flag transition and the return value of the original.

A part holds a list of LOD meshes, CPU data and GPU buffer descriptors. Skinning transforms positions and normals by the weights. Remap distributes the result among the vertices that share a position index. The VB listing passes the chosen buffer and the base vertex to the material. The IB holds the face group indices.

When drawing, `MaterialSubmitContext` links the geometry, the VB listing, the world matrix, the view and the material. `FaceGroup::UVBinding` borrows the UV deformation record, the runtime bone and the counter of applied transforms for the duration of Bind, Draw and Teardown. EyeMaterial uses this context for the texture matrix. It is registered by the pattern `^eye*`. The skinning and UV counters can be read through the mesh statistics query.

## Animation and IK

`CDeformInstance : IChannelSink` receives channel notifications and forwards them to the sink that the caller stored. Typed `IkListNode` entries link events. The payload is either an animation handle or a `CIkEvent`. Removing a node frees the corresponding event or animation in the order of the original.

Each IK event owns its typed channels and receives their callbacks. The single-joint branch and the DLS solvers use EngBase and 3DMathEngine transforms, shared static current and trial poses, and an SVD pseudo-inverse matrix. Float storage and double intermediate computations are kept apart as in the original. `DeformRate` is set through the DACOM profile and is part of the instance cookie.

## Memory

The decomp allocates scalar objects with `new` and initializes them as in the original. Counted buffers use `new unsigned char[]` and `delete[]`. The code casts the pointer when writing, preserving the original byte count, header, trailing bytes and cleanup order without rounding the size or constructing an array of C++ objects.

The `malloc`, `calloc` and `realloc` calls retain their original failure behaviour. The factory interface lacks a virtual destructor, so the shared factory base needs separate cleanup.

Addresses and slot mappings are in the comments at the functions in `src/Engine/Deformable2/`. See [fixed defects](../retail_bugs_fixed.md) and [preserved defects](../retail_bugs_kept.md). The deliberate differences in behaviour from the original are in [deviations.md](../deviations.md).
