# alchemy.dll: effects system

Alchemy creates and updates effect graphs, stores node prototypes and archetypes, manages particle pools and passes geometry to the render pipeline. This page documents its startup, ownership rules, object model, the ALE file formats and the pools. The sources are in `src/Engine/Alchemy/`. The public types are in [`src/include/Alchemy/Alchemy.h`](../../src/include/Alchemy/Alchemy.h).

Function comments in `src/Engine/Alchemy/` map source code to original addresses and interface slots. See [fixed bugs](../retail_bugs_fixed.md), [preserved bugs](../retail_bugs_kept.md), [intentional changes](../deviations.md) and [cross-module interface rules](../cross_dll_protocol.md).

## Loading and shared state

DACOM loads the decomp's `bin/alchemy.dll`. The original DLL is not used as a fallback when loading fails. The DLL has no exports. Its components are reachable through DACOM factory registration.

When the process loads Alchemy, the DLL performs six steps.

1. Disable thread notifications.
2. Choose the CPU and math dispatch.
3. Register Alchemy and FxRuntime.
4. Read `[Alchemy]`.
5. Create the eight appearance pools.
6. Register the remaining components.

Alchemy obtains DACOM's built-in INI parser through `IProfileParser`. It does not use luaprofile. `CAlchemy::Initialize` only acquires the pipeline interfaces and links the first node.

On process detach, Alchemy frees the pools in this order: Oriented, Mesh, Rect, Perp, Particle, Basic, Dust, Beam. The owners of the pipeline, effects and drawing resources handle their own cleanup.

The DLL owns the callbacks, runtime bindings, pipeline cache, draw flags and batch lists. All Alchemy instances share them. `CFXRuntime` stores each of its four bindings (`BindAlchemy`, `BindUnknown`, `BindEffectLibrary`, `BindMeshFactory`) in its own global without AddRef, also when a caller passes the same pointer to two of them.

`Shared3DMath` and `Acquire3DMath` keep separate 3DMathEngine caches, and each creates its own engine instance on first use.

Where an external callback (AddRef, Release, an initialisation callback) can change a cache, a property set or a link, the code reads it again after the callback returns: the `CFXRuntime` getters reload the binding after AddRef, and `InitNodeFromArchetype` reads the archetype's property set after releasing its own. The billboard and particle appearances derive their typed cache (`m_Descriptor`, `m_ParticlePropertySet`) in `OnPropertySetChanged` whenever the owning `m_PropertySet` changes, and each appearance's `CloneNode` then copies the prototype's cache again.

Alchemy and FxRuntime have an inner unknown with its own reference counter and a reference to the owner. The public facets pass QI, AddRef and Release to the controlling outer object. For a standalone object, its own inner object is the controlling outer object. The aggregation descriptor uses the shared type from `DACOM.h`. The creation descriptor of FxEffect is a different structure: archetype and root parent.

The effect library binding stores `IAlchemy*` for tree operations and `IFxNodeLibrary*` for prototype lookup, separately. The public header declares the shared node library interface, which is the base of `IAlchemy`. Load and save take `IFileSystem*`. The chunk uses the file descriptor from `ReadFile.h`.

## Object model

The node library maps the hash of an instance name to a prototype. Creation from a prototype goes through its `CloneNode`. The instance name is not the name of a DACOM factory.

The effect library maps a key to an archetype. `CreateEffect` receives a ready 32-bit key and passes it to `FindByHash` without a lookup by name. Name hashing uses the Alchemy/DACOM CRC table without case folding.

The node loader, the node library and the effect library each have their own static buffer of resolved names. A returned borrowed string stays valid until the next name is generated in the same buffer. The other two generators use separate buffers.

Both libraries keep an owning map by hash and a separate chain in insertion order. Traversal and saving walk the chain. After a callback, the current Next link is read again. Cleanup first breaks the chain, then frees the map in reverse key order.

An archetype stores node records and association pairs. An effect instance creates or clones the nodes and links parents and sibling lists. Then it links the emitter with its appearance, and the appearance with its fields. Each link owns its reference.

In an effect instance, the root records form a separate prefix, ordered by the node sort key. The number of roots differs from the total number of records. Linked appearance fields have separate public methods for count with Out and for index with Out. Internal traversal uses borrowed references.

A node and its property set are different objects with different interfaces. Typed property sets hold values and real ramp and animation objects. The class tables describe names, hashes, kinds and bounds of properties. Enumeration walks the base set first and then the set of the specific class, and keeps the short-circuit of the callback.

Private C++ classes and containers use the modern CRT and STL. The cross-module interfaces (`IAlchemy`, `IFxNodeLibrary`, `IFxEffectLibrary`, `IFxEffectArchetype`, `IFxEffect`, `IFxRuntime`, `IFxMesh`, `IFxMeshFactory`) are declared once, in `src/include/Alchemy/Alchemy.h`, which Alchemy and its callers include.

## ALE formats

In the UTF container, the catalogs `ALEffectLib` and `AlchemyNodeLibrary` contain data leaves of the same name. Load and save enter the catalogue with `OpenNode`, then open the leaf as a chunk from inside it. On a normal exit the library moves to `..` before it closes the chunk. Error exits have their own cleanup order. The `FileSystem` that is passed in serves the whole operation, including errors and cleanup.

`ALEffectLib` starts with a float version and a signed effect count. An effect record contains:

- the name,
- for version 1.1, an additional 16-byte header (`ALEEffectHeader`), which the archetype keeps for the save and nothing else reads,
- a count and an array of 16-byte node records,
- a count and an array of 8-byte associations.

The public `ALERec16` and `ALERec8` describe the record values: IDs, links and prototype keys. `ALERec16` has the file order Kind, NameHash, ParentID, ID; `CFXEffectArchetype` stores a node as ParentID, ID, Kind, NameHash, and `AddRec16` and `GetRec16` convert between the two orders.

Each string starts with a uint16 byte count that includes the terminating NUL. The string bytes follow. An odd length is padded with one byte. Numeric fields are little-endian.

The node property stream is a sequence of records. Each record starts with a uint16 Type. Zero ends the stream. Otherwise a uint32 Hash and the payload follow. `Kind = Type & 0x7fff`. For the bool type, the high bit of Type holds the value, with no additional bytes.

| Kind | Payload |
|------|---------|
| 1 | Bool in the high bit of Type |
| 2, 3 | Four-byte scalar value |
| 0x100, 0x101 | Mode, key count, scalar/colour ramp keys |
| 0x102 | AnimatedSingle track |
| 0x103 | String with length and padding |
| 0x104 | Pair of 32-bit values |
| 0x105 | AnimatedTransform and its nested tracks |
| 0x200–0x202 | Nested ramp/animation data, version-dependent |

The remapping of hashes and kinds from older files is applied before the typed accessor is chosen. An unknown type takes an error path; the reader does not guess its payload size to read on.

The loader reads directly from the chunk. Reset, setters and key additions are interleaved with the file reads. Temporary references to targets and children are released on normal exits and on a short read. Cleanup on exceptions matches the exception handling chain of the original.

## Pools, simulation and drawing

Basic, Particle, Rect, Perp, Mesh, Oriented, Dust and Beam have separate pools. A pool owns the item storage, the free and used lists, and the counters. Spawn, reclaim, unlink, re-creation and teardown keep the owner of the record. A Mesh item holds the `IFxMesh` that `IFxMeshFactory::CreateMesh` returned, with its own reference; the factory itself stays the borrowed binding `g_FXMeshFactory`. `ReleaseAppearancePoolItem` calls `Destroy` on a Mesh item's mesh and `DestroyNodes` on a Particle item's life and death effects, then releases them.

Issuing and returning pool memory does not release the COM references of the record. The eraser first breaks the list and cleans up the objects of the record, then returns the memory to the pool. Temporary owners of these references keep the cleanup order when a callback throws an exception. The memory of the COM object itself is freed after a successful destructor.

The emitter computes the frequency and the number of new items. The appearance applies fields, integration and its own transform and rotation rules. Begin, Apply and End of fields, and the order of ramp evaluation, are part of the graph.

Small numeric operations are in `MathKernels.cpp`. In all configurations it is built with `/O2 /Oi /fp:fast /arch:IA32`. The compiler then emits direct x87 instructions and a single final `float` store. The rest of the arithmetic keeps the precise floating-point mode of the project. A conversion to integer changes only the x87 rounding to truncation for the moment, and restores it after a successful conversion. MXCSR is not touched.

`BeginDraw` and `EndDraw` manage the draw protocol, VB recovery, saving and restoring of render states, the four batch lists and the counters. The material state block defines render states and texture-stage states. It is not a vertex-format declaration. `BeginDraw` sets `g_InDraw` before `SelectVB`; when `SelectVB` fails, it recreates the vertex buffer without selecting it again, and when the recreation fails, it returns an error with `g_InDraw` still set.

Each appearance builds its own geometry. Mesh obtains the object that the client created through the public `IFxMeshFactory`. The camera, the textures and the pipeline belong to other modules. When no mesh factory is bound or `CreateMesh` returns no mesh, the Mesh appearance emits no item.
