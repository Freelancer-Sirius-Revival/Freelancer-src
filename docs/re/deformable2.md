# Deformable2: character meshes and inverse kinematics

`Deformable2.dll` draws characters: meshes whose vertices follow the bones of a skeleton. It also turns joints towards a target, for example the head. This page documents the character files, the drawing and the rules for inverse kinematics (IK). The interface is `src/include/Deformable2/IDeformable.h`, the sources are in `src/Engine/Deformable2/`.

[Base interiors](../architecture/base-interiors-and-characters.md) describes how the client combines body, head and hands.

## Files

`IDeformable::Create` gets a description for each part: the file and its levels of detail. Skeleton and mesh are in the same UTF archive (`.dfm`).

| Node | Content |
|---|---|
| `MultiLevel\Fractions` | Floats: the limits of the levels of detail. Without `MultiLevel` there is one level |
| `*.3db` | One folder per bone, with the file `Bone to root` (also in a folder `DFMSkeleton`): the transform from the bone to the root |
| `Cmpnd` | The bones and their joints, see [EngBase](engbase.md#compound-files) |

The mesh of each level is in a folder `MultiLevel\Mesh*`, or `Mesh*` without levels:

| Node | Content |
|---|---|
| `Face_groups\Count` | int32, number of groups |
| `Face_groups\Group*` | `Material_name` and the triangles as uint16: `Tristrip_indices`, or `Face_indices` |
| `Geometry\Points`, `Vertex_normals` | Three floats per point |
| `Geometry\Point_indices` | uint32 per vertex: its point |
| `Geometry\UV0`, `UV0_indices` | Texture coordinates and their index per vertex |
| `Geometry\Point_bone_count` | uint32 per point: number of its bones |
| `Geometry\Bone_id_chain`, `Bone_weight_chain` | Bone number (int32) and weight (float) for each point and bone, in the order of the points |
| `Geometry\UV_bone_id`, `UV_vertex_count`, `UV_plane_distance`, `Bone_X_to_U_scale`, `Bone_Y_to_V_scale`, `Min_du`, `Max_du`, `Min_dv`, `Max_dv` | One entry per moved texture (eyes): the bone and how its direction moves the texture coordinates, with limits |

A group whose material does not exist is not drawn.

The CRC of the mesh name identifies a mesh in the cache. The cache holds no reference: the mesh is removed with its last user.

## Drawing

1. EngBase moves the bones and calls `CBoneRuntime::JointChanged` for each change.
2. Before drawing, each point is transformed by its bones and weights. This is done on the CPU.
3. The result is copied to a vertex buffer for each vertex of the point.
4. Each group is drawn with its material. `EyeMaterial` gets the bone in `MaterialSubmitContext::MaterialContext` and moves the texture. `BindEyeMaterials` registers it with the material library for material names that match `^eye*`, that is, that start with `ey`.

[`DeformRate`](../ini/engine-dacom.md#11-deformable) limits how often the points are transformed.

## Animation and IK

`CDeformInstance` plays animations and aims on one skeleton. Both use the [channel lists of EngBase](engbase.md#animation-playback-and-mixing), so an aim fades in and out like an animation.

- `StartAim` turns a chain of up to four joints to a target. The caller must keep the position and orientation of the target valid until `StopAim`.
- One joint is computed directly, a longer chain with damped least squares. The chain is solved once per frame.
- With `IK_AIM_KEEP_OUTGOING` the animation before the aim goes on and returns after it.
- `StopAim` frees the joints at once, so that a new aim can use them. The old aim keeps its last pose until it has faded out.

The trigonometric functions use the x87 unit (`X87Trig.h`). With the functions of the C library, the result differs from the original after the second step.
