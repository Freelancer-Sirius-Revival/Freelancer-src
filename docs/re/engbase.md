# EngBase.dll: instances, hardpoints and animation

`EngBase.dll` stores the archetypes and instances of the engine, connects them with joints and plays animations. This page documents its components, the nodes that it reads from model files, the format of animation channels and the blending of animations. The interfaces are in `src/include/EngBase/EngBase.h`.

`DALib::Startup` creates the component `Engine`. Its `LoadEngineComponents` creates the components listed in [`[Engine]`](../ini/engine-dacom.md#6-engine), initialises them and removes each one that fails. A component that implements `IEngineComponent` is called for each new archetype and instance, for example to load the mesh of a part.

| Component | Interfaces | Task |
|---|---|---|
| `Engine` | `IEngine` | Archetypes, instances, joints, transforms |
| `Hardpoint` | `IHardpoint` | Named points of a part, connection of two instances |
| `Animation` | `IAnimation2`, `IChannel` | Animation scripts, channels, blending |
| `ChannelArchetype` | `IChannelArchetype` | The keys of one channel; created while a script is loaded |

## Archetypes and instances

- The CRC of the name identifies an archetype. A second request for the same name returns the loaded one.
- `CreateInstanceTree` creates all parts, then connects them. A part without a joint is not below the root.
- An instance index is an address that is used again after the instance is destroyed. A stale index can therefore name another instance.
- `DestroyInstance` destroys the attached children first.
- `GetInstanceExtent` returns the sphere of a part, or with `INSTANCE_EXTENT_SUBTREE` that of the part and all parts below it. Code that moves a joint must set the sphere of the part again, even if it is the same, because this marks the cached spheres up to the root as outdated.
- Quaternions are stored as W, X, Y, Z.

### Compound files

A `.cmp` file has the folder `Cmpnd`. A file without it is loaded as a single part.

| Node | Content |
|---|---|
| `Root`, `Part*` | Folders, one per part: `Object name` is the name of the part, `File name` the `.3db` in the same file (or on disk) |
| `Cons\<type>` | Joint records of one type, in sequence |

A joint record starts with the names of the parent and the child part, 64 bytes each. All other fields are floats.

| Type | Bytes | Fields after the names |
|---|---|---|
| `Fix`, `Trans`, `Loose` | 176 | Position of the child, 3x3 matrix |
| `Pris`, `Rev` | 208 | Position of the parent, position of the child, matrix, axis, minimum, maximum |
| `Cyl` | 216 | As `Rev`, then a second minimum and maximum |
| `Sphere` | 212 | Position of the parent, position of the child, matrix, minimum and maximum of yaw, pitch and roll |

### Hardpoints

The folder `Hardpoints` of a part has the folders `Fixed`, `Revolute` and `Prismatic` with one folder per hardpoint. Its files are `Position` and `Orientation` and, for the two movable types, `Axis`, `Min` and `Max`. Hardpoint names are not case-sensitive.

## Animation files

The folder `Animation\Script` of a file has a folder for each animation:

| Node | Content |
|---|---|
| `Joint map*` | Folder: `Parent name`, `Child name`, `Channel`. The channel moves the joint between the two parts |
| `Object map*` | Folder: `Parent name`, `Channel`. The channel moves the object |
| `Root height` | One float, optional |
| `Event map*` | Not read |

### Channel format

`Channel` has the files `Header` and `Frames`. `Header` is 12 bytes:

| Offset | Type | Field |
|---|---|---|
| 0x00 | uint32 | Number of frames |
| 0x04 | float | Seconds between two frames. A negative value means that each frame starts with its time (float) |
| 0x08 | uint32 | Flags: what a frame stores |

A frame stores the time, the position and the orientation, in this order and as far as they are present:

| Flag | Data in the file | Value |
|---|---|---|
| 0x001 | Float | Value of a joint with one axis |
| 0x002 | Three floats | Position |
| 0x004 | Four floats | Orientation |
| 0x008 | Float | Keys for the caller, not a movement |
| 0x010 | None | Position 0 |
| 0x020 | None | No rotation |
| 0x040 | Three int16 | X, Y and Z of a unit quaternion; W is computed and never negative |
| 0x080 | Three int16 | Rotation axis; its length is the angle in half turns |
| 0x100 | Four int16 | Quaternion, normalised after reading |

An int16 of 32,767 is 1.0. Flags 0x010 to 0x100 are unpacked while the file is loaded. A channel can use only one form of position and one of orientation. The size of `Frames` must match the header, except with flag 0x008.

## Animation playback and mixing

The caller plays an animation with a `ChannelPlayHeader`: start time, rate, scale and blend duration. The start time `CHANNEL_TIME_END` starts at the end, for example to play backwards with a negative rate. `CHANNEL_TIME_RESUME` keeps the present time. A looping movement continues from the position that it reached.

All channels of one joint or object are in one list:

1. A new channel without a blend duration replaces the list.
2. With a blend duration the new channel fades in over the present pose. Its weight is `(1 - cos(pi * t)) / 2`, with `t` from 0 to 1.
3. After the blend the older channel is removed. With `LOOP_FLAG_KEEP_OUTGOING` it stays, and the pose fades back to it when the new channel ends.

`Scale` multiplies each value of a channel, and `TranslationScale` also multiplies positions. Neither depends on the blend.

[Deformable2](deformable2.md#animation-and-ik) uses the same lists for inverse kinematics. The [animation harness](../../tools/harnesses/README.md#animation-channels-and-joint-blocks) prints the values of a channel.
