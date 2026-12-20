# EngBase.dll

`EngBase.dll` is the animation and scene core: archetypes and instance trees, their transforms, animation channels and attachment points (hardpoints). It implements `IEngine`, `IAnimation2`, `IChannel`, `IHardpoint` and `IEngineComponent`. This page documents its components, the loading of `[Engine]`, the instance hierarchy, the channel format and animation mixing.

Function comments in `src/Engine/EngBase/` document original addresses and interface slots.

- `EngBase.cpp`: the factories and the module entry.
- `EngineObject.cpp`: the engine object, its component lists, search path and single-instance accessors.
- `EngineArchetype.cpp`: archetypes and compound loading. `EngineInstance.cpp`: the instance tree and joints. `InstanceTransform.cpp`: the engine-owned transforms and the free list.
- `Anim.cpp`, `AnimationObject.cpp`, `Mixer.cpp`.
- `TypedChannel.cpp`: the typed channels.
- `ChannelArch.cpp`, `HardpointObject.cpp`.
- `EngBaseInternal.h`, `EngineObject.h`, `AnimationObject.h`, `TypedChannel.h`, `HardpointObject.h` and `ChannelArch.h`: the shared declarations.

The public interfaces are in `src/include/EngBase/EngBase.h`.

`DALib::Startup` creates `Engine`. `LoadEngineComponents` then reads the `[Engine]` section through the built-in INI parser of dacom (`luaprofile` is not involved), aggregates the listed components and builds the list of `IEngineComponent`. EngBase calls into other DLLs through `CI3DMathEngine` (x86math) and `IFileSystem` (ReadFile).

## Components and their registration

`DllMain` registers four factories. It calls `Release` on each factory after `RegisterComponent`. The factories are `Animation` (priority `0x40000000`), `ChannelArchetype` (`0x80000000`), `Hardpoint` (`0x80000000`) and `Engine` (`0x40000000`). A factory is a `0xC`-byte object `{vtable, refcount, name}`.

| Component | AGGDESC | Object |
|-----------|---------|--------|
| Animation | `0x18` | `calloc(0x60)`: facets `IAnimation2` (+0), `IAggregateComponent` (+4), `IChannel` (+8), `IRootData` (+0xC); controlling unknown +0x50, inner +0x54 |
| Hardpoint | `0x18` | `calloc(0x44)`: `IHardpoint` (+0), `IEngineComponent` (+4), controlling +0x34, inner +0x38 |
| Engine | `0x08` | `calloc(0x64)`: `IEngine` (+0), refcount +0x60 |
| ChannelArchetype | `0x08` | `operator new(0x20)`, refcount +0x1C, no inner; not in `[Engine]`, created when the `"Channel"` node is read |

The table gives the original's sizes. The decomp creates the objects with `new` and holds the Animation containers as members, so its sizes and the offsets after the facets differ; the facet offsets are the same.

The extended `0x18` descriptor is used for components from `[Engine]`:

- `+4`: factory name (string token).
- `+8`: controlling unknown (the Engine itself).
- `+0xC`: `void**` for the inner object (the factory writes the inner object there).
- `+0x10`: the value after `=` (may be NULL).
- `+0x14`: `ISystemContainer`.

In the Animation and Hardpoint factories, `desc+8 == 0` makes the inner object its own controlling unknown. Otherwise the inner object is written to `*desc+0xC`. The original calls a hook after the constructor that always returns 0; the decomp has no hook.

Inner `QueryInterface` of Animation: `IAnimation2` and `IAnimation` give +0, `IChannel` gives +8, `IRootData` gives +0xC, and `IAggregateComponent` gives +4. Hardpoint: `IHardpoint` gives +0, and `IEngineComponent` and `IAggregateComponent` give +4 (the same facet). Facets at an offset from the start of the object are implemented by `this -= N` thunks.

## `LoadEngineComponents` (`IEngine` slot 3)

1. If it is already initialised, it exits. A null `ISystemContainer` produces a NOTICE through `FDUMP`.
2. It queries `ICOManager` for `"1.11_IProfileParser"`. A failure gives ERROR and `-1`. Hardpoint and Animation in `DALib` are then null.
3. `OpenSection("Engine", 3)`, then `ReadLine` by index (buffer 0x100). An empty section is a success. The original does not call `CloseSection`.
4. For each line: name token (and the value after `=`), AGGDESC `0x18`, `CreateInstance`, NOTICE "aggregation of '%s' [%s] returned %s". The inner object (`*Outer`) is added to the list of all components (+0x4C). The Engine's `QueryInterface` walks this list. Storing the outer object here would make `QueryInterface` recurse into the Engine.
5. Pass 2: QI `IAggregateComponent` on each node and `Initialize`. On failure, WARNING, and the node is dropped from the list (name and pointer are zeroed; the original does not `Release`).
6. Pass 3: for the remaining nodes, QI `IEngineComponent` (with an immediate `Release`). On success the node goes into the separate list at +0x58 (non-owning pointer). Hardpoint implements `IEngineComponent`, and Animation does not.

The components in `[Engine]` are set in `bin/DACOM.INI` (Animation, Hardpoint, Deformable, RenderManager, FLAppearance, VMeshWire). In the original a list node is `0x3C` bytes: Next, Prev, name (up to +0x38), pointer to the component (+0x38); the decomp keeps the name as a whole string.

`SetSearchPath` creates `SearchPath` (`{size 8, "SearchPath"}`) and calls `ISearchPath::SetPath(path)`. The original pushes one more stack argument before the call, which does not belong to this frame. The decomp passes two (`this, path`), as the ReadFile side requires.

## Archetypes and the instance hierarchy

- `CEngineObject` looks up an archetype by the CRC of its name. A zero CRC fails the lookup. `CreateCompoundArchetype` generates a unique name of the form `anonymous-%d` for an unnamed compound.
- The compound loader opens `Cmpnd` in the UTF file and reads `Root`, `Part*` and `Cons`. If it cannot open `Cmpnd`, the engine components load the file as a single `.3db` part.
- `CreateInstanceTree` creates the parts before it connects the joints. The first successfully created part gets the caller's transform. The engine supplies the rest. The last resolved parent determines which tree to follow up to the root. Without a resolved joint, the part with the lowest CRC becomes the root.
- `CreateJoint` and `DestroyJoint` update the hierarchy and the map of roots. A detached part keeps its reference to the compound archetype because its `PartChild` still points into that archetype. `EngineInstance::ComposeWorld` (`0x0661f250`) combines the joint's local transform with the parent's world transform.
- `DestroyInstance` destroys attached children first. Each instance notifies its transform before unlinking, then notifies the engine components. It frees only engine-owned transforms. The pools for archetypes, instances and transforms each keep up to 64 free blocks. Instance IDs are pool addresses, so a stale ID can refer to a different object after the pool reuses the slot.
- EngBase computes forward kinematics for seven joint types (Fixed, Prismatic, Revolute, Cylindrical, Spherical, Translation and Loose). The angular factor `0.5` gives the half-angle. [Deformable2](deformable2.md#animation-and-ik) solves inverse kinematics.
- `GetInstanceExtent` returns a part's own bounding sphere with `INSTANCE_EXTENT_SELF` and includes its descendants with `INSTANCE_EXTENT_SUBTREE`. After moving a joint, physics writes the part's sphere back unchanged, which invalidates the cached bounds from that part up to the root.
- `IEngine::EnumerateArchetypeChildren` calls the callback as cdecl `(parentHandle, childHandle, 0, context)`. `freelancer.exe` (`ArchLod`) depends on this order.
- The original calls `OpenNode("..")` (`DAT_0662a03c`) to return to the parent directory when reading `Hardpoints/<type>` and animation maps. `"."` does not go up a level (see [readfile.md](readfile.md)).

## Hardpoint

Hardpoint holds a `std::map<int handle, std::list<record>>` with an iterator cache. The original also counts lookups and cache hits (+0x08 / +0x0C); nothing reads the counts, and the decomp has none. A record has Crc, a name made with `_strdup` and `_strlwr`, and a `0x48` block (position, orientation, axis, min and max). The point type is read from the `Hardpoints/Fixed|Revolute|Prismatic` directory. Enumeration uses `"*"` outside and `"*.*"` inside, with no `.` and `..` filter. Connecting (`IHardpoint` slot 6) computes the transform through `CI3DMathEngine` (orientation B is transposed) and creates a joint with `IEngine::CreateJoint`. The destructor reports "dangling hardpoints" through `FDUMP`.

## ChannelArchetype (format)

| Offset | Field |
|----------|------|
| +0x04 | frame count |
| +0x08 | rate (`> 0` is uniform, `< 0` means a timestamp at the start of each frame) |
| +0x0C | flags: 1 scalar, 2 position, 4 quaternion, 8 scalar only |
| +0x10 | frame block |
| +0x14 | stride (from the flags; +4 for timestamps) |
| +0x18 | duration |

Frames with flags `& 0x1F0` are unpacked into the shared realloc pool `DAT_0662b104`. The old block is not freed, as in the original. The packed forms are:

- 0x10: zero position.
- 0x20: identity quaternion.
- 0x40: three shorts with `W = sqrt(1-n)`.
- 0x80: axis-angle.
- 0x100: four shorts, scale `1/2(3-|q|^2)`.

Uncompressed frames use `malloc`. Quaternions are WXYZ everywhere. The script loader reads `"Root height"` and skips the `"Event map"` node. Scalar-only channels deliver keys crossed during a tick through `IChannelSink::OnKeys`.

## Animation playback and mixing

`Animation+0x14` maps playback IDs to `AnimPlayback` records. IDs start at `0xED`. The script arguments to `DestroyScript`, `FilterObjects` and the duration query are playback IDs. Animation names are sorted by CRC.

`IChannel::GetTime` reads the playhead. `IChannelArchetype::GetDuration` returns the clip length. A start time of `-1` seeks to the end and `-2` preserves the current time. Each tick advances time by `dt * Rate`. Reverse playback uses a negative rate. For a looping translation, the step adds the motion up to the boundary and the motion after the restart, excluding the jump between endpoints.

`Animation+0x3C` groups channels by mixer root and binding. A list can contain a leaf (0x18), blend (0x48) or overlay (0x34).

1. `MixerWalkAll` clears each channel's tick marker. The mixer marks channels as it visits them. A second pass advances only playing channels the mixer missed.
2. With a positive blend duration, the incoming channel fades in over the previous pose. The index `floor(InvDuration * Time * 255)` selects a weight from a 256-entry table of `(1 - cos(i * pi / 255)) / 2`. Position and orientation channels (type 6) scale translation by `Scale * TranslationScale` independently of the blend weight.
3. By default, finishing the blend discards the outgoing channel from the list. `LOOP_FLAG_KEEP_OUTGOING` leaves it available for a fade back when the incoming channel ends. With no previous channel, the mixer starts from an overlay and clears this flag.

In the original Win32 interface, `Play`, `StopGraph`, `SetTime` and `InMixer` return a single byte. Only `AL` holds the result. `IChannelOwner::Apply` receives the owner in `ECX` and four arguments on the stack. The sink callbacks use DACOM's `__stdcall` convention. `MixerWalk` has no defined return value.

[Compare playback with the original DLL](../../tools/harnesses/README.md#original-client-components) to check callback times, mixer membership and the binding after a seek or stop.

See [Mixer.cpp](../../src/Engine/EngBase/Mixer.cpp) for the list operations and [TypedChannel.cpp](../../src/Engine/EngBase/TypedChannel.cpp) for sampling.

## Differences from the original and known gaps

- The decomp uses the current standard library containers. The original archetype handle occupies `0x38` bytes, with its name at `+0x04`, CRC at `+0x10`, reference count at `+0x14` and children at `+0x1C`. The original instance and transform occupy `0xEC` and `0x48` bytes.
- For forward playback with a finite playhead and a NaN clip duration, `CTypedChannel::Collect` takes the end-of-clip path. The original comparison at `0x0661b228` continues collecting keys instead. No stock clip is known to trigger this difference.
- These functions are not fully compared with the original: the mixer paths `0x0661b120...0x0661d8d0`, the bounding-volume cache `0x0661ed90` and the size of the Sphere node.
- `IEngine` slot 34 (bounding volume): without `CI3DMathEngine`, the vectors are copied without transformation.
- ReadFile handles `CreateInstance` for nested UTF archives. The nested file system's `IEngineComponent` handles meshes. The client handles Thorn menu setup after spawning.
- `IEngine` slots 41 and 43 and `IEngineComponent` slots 7–12 do nothing in the original, and the decomp matches this. Slot 57 always returns `-1`.
