# Deformable2.dll

Deformable2 implements the skeletons, animation, deformable meshes and materials of characters. This page documents its component wiring, mesh loading, skinning and inverse kinematics. DACOM registers the `Deformable` component, and EngBase attaches it as a child engine component. [IDeformable.h](../../src/include/Deformable2/IDeformable.h) defines the part and aim descriptions. [EngBase.h](../../src/include/EngBase/EngBase.h) defines the channel bindings and playback parameters. The internal models are in `src/Engine/Deformable2/`. EyeMaterial is a separate `IMaterial` implementation in the same module.

## Component and dependencies

`CDeformableObject` inherits the `IDeformable` and `IEngineComponent` implementations from `CDeformable`. The outer QueryInterface, AddRef and Release go to the controlling component. The nested `CDeformableInner : IDAComponent` serves the non-delegating side of aggregation. The factory creates the component. `IDeformable::Create` creates a separate `CDeformInstance` with parts and a queue of animation and IK events.

The constructor acquires the system container and the engine. Initialisation connects the render pipeline (`IRenderPipeline`), the material library, the VB and IB managers, animation, channels and the RendComp renderer. `CDeformable::Initialize` keeps its references to the render pipeline, the material library and the VB and IB managers. It releases the animation, channel and renderer references right after each query, and `ApplyCreateInstanceInit` does the same with the engine, so `g_Engine`, `g_Animation`, `g_Channel` and `g_Renderer` are borrowed pointers.

## Loading parts and meshes

Deformable2 traverses the UTF archive through ReadFile's `IFileSystem`. After a child node is processed, the `".."` transition returns the file system to the parent. The open descriptor uses the published `FileSystemDesc` and keeps the size of the prefix that is passed. It does not assume additional fields of other file system modes.

A part description specifies the file source, the LODs and their fractions. Loading joins the `DFMSkeleton` skeleton, the face groups, the geometry and the weight tables.

The mesh cache is indexed by the CRC of the name and holds a shared `CDeformMesh`. This is either the module's own DFM mesh `CMeshArchetype`, or a `CVmeshWrapper` with a VMesh library that is obtained through the engine. The cache holds no reference: `LoadDeformMesh` returns a hit with one added reference and its skinning flag unchanged, and the last `CDeformMesh::Release` removes the entry.

| UTF nodes | Data |
|---|---|
| `DFMSkeleton`, `Bone to root` | Bone hierarchy and initial transforms |
| `Geometry`, `Points`, `Vertex_normals` | Positions and normals |
| `Point_indices`, `UV0`, `UV0_indices` | Position indices and UV streams |
| `Face_groups`, `Material_name`, `Face_indices`, `Tristrip_indices` | Material groups and triangles |
| `Point_bone_count`, `Bone_id_chain`, `Bone_weight_chain` | Vertex-to-bone links and weights |
| `UV_bone_id` and related UV parameters | UV deformation records for the material |

## Transforms and drawing

`FLodHolder` links the skeleton to `CBoneRuntime : IEngineInstance` and to the EngBase bone instances. The local pose and the skinning matrix are separate areas of the runtime bone. `CBoneRuntime::JointChanged` is the `IEngineInstance` slot that EngBase calls when a joint changes. When the pose-changed flag is already set, it returns false; otherwise it sets the flag and returns true unless the bone has `BONE_FLAG_TRACK_SETTERS`.

A part holds a list of LOD meshes, CPU data and GPU buffer descriptors. Skinning transforms positions and normals by the weights. Remap distributes the result among the vertices that share a position index. The VB listing passes the chosen buffer and the base vertex to the material. The IB holds the face group indices.

When drawing, `MaterialSubmitContext` links the geometry, the VB listing, the world matrix, the view and the material. `FaceGroup::UVBinding` borrows the UV deformation record, the runtime bone and the counter of applied transforms for the duration of Bind, Draw and Teardown. EyeMaterial uses this context for the texture matrix. It is registered by the pattern `^eye*`. The skinning and UV counters can be read through the mesh statistics query.

The original leaves the context's `ReplacedMaterial` and `MaterialContext` uninitialised; the decomp sets both to null. Only the override materials of FLMaterials (cloak, shadow, colorize, environment map, backdrop) read `ReplacedMaterial`, and RendComp sets it before they draw. Stock character files use `DcDt`, `DcDtEt`, `DcDtTwo` and `DcDtEc` only. Before the first draw of a part, the original's `GetBoundSphere` returns an uninitialised centre; the decomp's root bone transform starts zeroed, so the centre is then the origin.

## Animation and IK

`CDeformInstance` keeps animation handles and inverse kinematics (IK) events in one list. It forwards channel notifications to the caller's sink. `DeformRate` is read from the DACOM profile and stored in the instance cookie.

When a Thorn scene asks a character to aim at a target, `StartIk` passes the transition duration in seconds to `StartAim`. The event borrows the target position and orientation until `StopAim`.

1. `AllocAimEvent` creates one quaternion channel per joint. Aim flag `0x100` becomes mixer flag `0x80`, allowing a [blend back to the previous animation](engbase.md#animation-playback-and-mixing).
2. The first `CIkEvent::Apply` callback in each round solves the chain. A single joint uses `SolveSingleJoint`. Longer chains use damped least squares and an SVD pseudo-inverse. Each callback uses its channel key to pick one quaternion from the solution.
3. `StopAimNode` unregisters the joints immediately. The mixer can still call the event during the transition. A stopped event returns the current joint parameters without solving again. `SweepExpiredList` deletes the stopped event once its first channel has left the mixer.

The module computes `sin`, `cos` and `atan2` with the x87 instructions, as the original does (`X87Trig.h`). `acos` is `X87Acos`, the x87 code of msvcrt.dll's `_CIacos` at the current precision control. With the UCRT `acos`, the IK pull towards the bind pose differed from the original in the last bits from the second solve on.

## Memory

Arrays of objects are typed: `new T[n]` with constructors (character parts, part meshes, bone slots, IK joint arrays) or `std::vector` (face groups, per-bone vertex lists, the vertex remap). The original's count headers in front of arrays and its hand-written vector copies are gone. Meshes, LOD holders and materials are still released last to first, as in the original, because their releases free engine handles and mesh cache entries. The mesh's vertices are `DeformVertex` records (position, normal); `GetBoundSphere` still reads them as flat floats with a three-float stride (EN-012).

The component factory has no destructor: `CDacomComponentFactory::Release` frees it with `operator delete` when the count reaches zero.

Addresses and slot mappings are in the comments at the functions in `src/Engine/Deformable2/`. See [fixed bugs](../retail_bugs_fixed.md) and [preserved bugs](../retail_bugs_kept.md). The deliberate differences in behaviour from the original are in [deviations.md](../deviations.md).
