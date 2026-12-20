# system.dll: SystemContainer

`system.dll` is a DACOM aggregate that owns the components of the `[System]` section of `DACOM.INI` (the render pipeline, sound, textures, Alchemy and others). `DALib::Startup` creates one instance and obtains the engine interfaces from it through `QueryInterface`. This page documents the descriptor, the object layout, the interfaces and the loading of the `[System]` components.

Function comments in `src/Engine/System/SystemContainer.cpp` list the original slot addresses.

The DLL has no named PE exports. `DllMain` registers the `"SystemContainer"` factory with `ICOManager` at priority `0x40000000`. The factory answers QI only for `"1.11_IComponentFactory"` (case-sensitive comparison, including the NUL).

## Creation descriptor (`0x14` bytes)

`CreateInstance` requires size `0x14` and the name `"SystemContainer"`. An invalid size or name returns `0xFFFFFFFD`.

- `+8`: the outer (controlling) `IUnknown`.
- `+0xC`: output pointer (`IUnknown**`) for the inner object when the caller provides an outer object.
- `+0x10`: reserved. If it equals `"SystemContainer"`, creation refuses with `-1`.

Out of memory gives `0xFFFFFFFC`.

This is `AggregatedComponentDesc` from `src/include/DACOM/DACOM.h`, the 0x14 descriptor that every aggregating factory reads. The two-field `ComponentDesc` is for ordinary factories.

## Object (`0x28` bytes, `calloc`)

| Offset | Field |
|----------|------|
| `+0x00` | vptr of `ISystemContainer` / `IAggregateComponent` / `ISystemComponent` (one pointer for all three) |
| `+0x04` | vptr of `IDAConnectionPointContainer` (not in the decomp) |
| `+0x08` / `+0x0C` | head / tail of the child component list |
| `+0x10` | inner non-delegating `IUnknown` (vptr, counter, back reference) |
| `+0x1C` | controlling unknown (the inner one by default) |
| `+0x20` | `bAggregated` (an outer unknown is set) |
| `+0x24` | `m_Loaded` (after a successful `LoadSystemComponents`) |

QI for `ISystemContainer`, `IAggregateComponent` and `ISystemComponent` returns the same pointer (offset 0). QI for `IDAConnectionPointContainer` returns offset 4; the decomp's container does not answer it. An unknown IID is forwarded to the inner unknowns of the children. If none answers, the result is `0xFFFFFFFD` and `*out = 0`.

A child node (`0x14` bytes) holds `Next`, the inner `IUnknown*`, the created object, and the cached `ISystemComponent*` and `IAggregateComponent*` (without AddRef).

## Interfaces

- `IAggregateComponent::Initialize` and `Shutdown` walk the children. If `Initialize` fails, the child is removed from the list. The original child DLLs implement only `IAggregateComponent`. None contains the string `ISystemComponent`, so `Shutdown` has no effect in Freelancer. `DALib::Shutdown` releases Pipeline and Sound and calls `ICOManager::Shutdown`.
- `ISystemContainer` has `LoadSystemComponents`, `UnloadSystemComponents` and `AddComponent(AGGDESC*)`.
- `IDAConnectionPointContainer` has two methods with two pointer arguments each. They are not `Advise` and `Unadvise`, and not OLE `EnumConnectionPoints`. Both iterate over the children and stop at the first success. If none succeeds, the lookup gives `-1` and the second method gives `1`. No child has such a facet, and nothing in Freelancer calls them. The purpose of the second method is unknown. No component of the decomp has this face, so the decomp's container does not have it either.

## Loading components

`DALib::Startup` creates the container (`CreateInstance("SystemContainer", 0x14)`), calls `Initialize` (there are no children yet), takes `ISystemContainer` and calls `LoadSystemComponents`. That function does these steps:

1. QI on `ICOManager` for `"1.11_IProfileParser"` (the built-in parser of dacom, see [dacom.md](dacom.md)).
2. `OpenSection("System", 3)`, then `ReadLine` by index.
3. For each non-empty line, `CreateInstance(name)` with the container as the outer unknown, and a NOTICE through `FDUMP` ("Loading '%s' [%s] returned %s").
4. If the container is not aggregated, its `Initialize` is called at the end. It initialises the children.

The original does not call `CloseSection`. If QI or `OpenSection` fails, the function returns OK, creates no children and does not set `m_Loaded`, so the Pipeline and Sound pointers of `DALib` stay null.

The components of the `[System]` section are set in `bin/DACOM.INI` (VMeshLibrary, DirectX9, SoundManager, SoundStreamer, TextureLibrary, MaterialAnimation, MaterialBatcher, Alchemy, FxRuntime).

## Component ownership and shutdown

- `LinkAndProbeNode` keeps a reference to the inner `IUnknown`. It borrows `ISystemComponent` and `IAggregateComponent` until that reference is released.
- If the last child fails `Initialize`, removing its node leaves `m_Tail` pointing to the old node.
- `Shutdown` calls each child that implements `ISystemComponent`. It returns the last child's result, `GR_OK` if that child lacks the interface, or the container pointer value if the list is empty.
- `AddComponent` restores `Outer` and `InnerOut` on both success and failure.
