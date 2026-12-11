# Client archetype companions (`Archetype::ICliObj`)

Every archetype record that `Common.dll` loads on the client gets a "companion". This is a client-side object with data that only `freelancer.exe` needs: materials and LODs, hit effects, ship camera settings, sounds and equipment lights.

The factory and all companions are code of the exe (`src/Freelancer/Client/Common/CliArch.*`, with the LOD ranges in `Graphics/ArchLod.*` and the material cache in `Graphics/MaterialLib.*`; `Client\cmn\CliArch.cpp`, `ArchLod.cpp` and `MaterialLib.cpp` in the original). Only the `ICliObj` interfaces (`src/include/Common/Archetype.h`) and `ICliObjFactory` (`src/include/Common/ICliObjFactory.h`) cross the boundary between the exe and Common. [common_archetype.md](common_archetype.md) describes the Common side: which `typeID` belongs to which section, and when which slot is called.

The exe has another `Cli*` family: runtime objects in space (`CClientEquip`, `CCliGunFX`, `CCliLauncherFX`, `SpaceDust`, and others; `Client\Space\*.cpp` in the original). These are live objects and not `Root+0x04` companions (see [equip_fx_factory.md](equip_fx_factory.md)).

## Hierarchy

```
ICliObj
├── CliRoot                      base, 0x54 bytes
├── CliShip, CliSolar            0x88: ship camera / DEFAULT_TEXTURE
├── CliProj ── CliMunition       projectiles (0x60 / 0x84)
├── CliAsteroid, CliDynamicAsteroid
└── CliEQEngine, CliEQShieldGenerator, CliEQThruster, CliEQLauncher, CliEQGun, CliEQLight,
    CliEQTractor, CliEQAttachedFX, CliEQInternalFX, CliEQTradeLane, CliEQRepairDroid, CliEQShield
ICliObjFactory ── CliFactory     singleton (DAT_006164a0), slot 0 = Create(TypeId, ICliObj**)
```

RTTI and `__RTDynamicCast` in `Inherit` confirm the class names. The factory creates an object of the size that belongs to the `typeID` (list in common_archetype.md):

- `CCliShipArchetype` and `CCliSolarArchetype`: 0x88.
- `CCliEngineArchetype`: 0xAC.
- `CCliGunArchetype`: 0x88.
- `CCliLauncherArchetype` (mine and countermeasure droppers): 0x84.
- `CCliEQLightArchetype`: 0x98.
- `CCliTradeLaneArchetype`: 0xC8.
- `CCliMunitionArchetype`: 0x84.
- The rest: 0x54 to 0x70.

In the decomp, every class of the original is its own class (`CCliShipArchetype`, `CCliMunitionArchetype`, `CCliEngineArchetype`, `CCliGunArchetype`, `CCliEQLightArchetype`, `CCliTradeLaneArchetype`, and others). There are no shared `FCliSized<N>` placeholders.

## Base slots (14, vtable `005c7734`)

| Slot | Role |
|---:|---|
| 0, 1 | `AddRef`, `Release` (at zero: `ReleaseResources`, then the destructor) |
| 2 | `Read` — a key unknown to `CRootArchetype::Read` |
| 3 | `Lod` — the `[LOD]` section |
| 4 | `Redefine` — copy the donor companion |
| 5 | `Bind` — after the record is inserted into `ArchDB` |
| 6 | `FreeResources` (→ `ReleaseResources`) |
| 7 | `Inherit` — `inherit =`; the base is almost empty, subclasses override it |
| 8 | `Load` — resource loading (during `CRootArchetype::Load`) |
| 9 | `ScalarDeletingDtor` |
| 10 | `RealizeMaterials` — force-realize the resolved materials, unload the engine components of the bound record |
| 11 | `ReleaseResources` — release the resolved materials, then `ReleaseHitEffects` |
| 12, 13 | `LoadHitEffects`, `ReleaseHitEffects` — walk the distance records |

The names of slots 2–13 are the decomp's own, because the PE has no strings. The call sites in `Archetype::Load*` confirm the roles.

## Base (`CCliObjArchetype`, 0x54 bytes)

| Field | Contents |
|---|---|
| `+0x04` | head of the `[LOD]` list (0x34 nodes: `obj` hash, up to 8 `LODranges` ranges, `MinSpecLOD`) |
| `+0x08`, `+0x0C` | `m_DistanceRender` and the `m_LODPick` cache (default −1) |
| `+0x10` | `CacheString envmap_material` |
| `+0x14`, `+0x18` | `Root*` (after `Bind`) and the reference count |
| `+0x20…+0x3C` | material paths (`{path, libID}`, stride 8) and the vector of resolved material records |
| `+0x40…+0x4C` | `surface_hit_effects` distance records (stride 0x24: threshold, effect IDs, live `EffectArch*`) |
| `+0x50` | state flags (cache built, materials realized, engine side, hit effects loaded, `m_LODPick` computed) |

Base keys (`Read`): `material_library` (path [, number]), `LODranges`, `MinSpecLOD`, `distance_render`, `envmap_material` and `surface_hit_effects` (threshold and a list of effect IDs). An unknown key gives `false`, and a subclass may continue.

The decomp reproduces a quirk of the original: if `Root` is not loaded, recomputing `m_LODPick` exits early and does not change the old value.

## Subclasses

- **`CCliShipArchetype`** (0x88): `camera_offset` (2 floats), `camera_angular_acceleration`, `camera_angular_slerp_multiplier`, turn angles (radians after clamping), `camera_turn_look_ahead_slerp_amount` (default 0.5), and the cockpit ini as a `CacheString`. `Redefine` copies the LODs and the camera fields. `Inherit` calls the base.
- **`CCliSolarArchetype`** (0x88): `DEFAULT_TEXTURE` (inline, up to 31 characters).
- **`CCliProjArchetype` and `CCliMunitionArchetype`**: `const_effect_delay`, `const_effect`, `one_shot_sound`, `HP_trail_parent`, the `munition_hit_effect` list and a vector of live `EffectArch*`. `Load` resolves effects by ID (`FindEffectArch`). `ReleaseResources` drops them. `CCliMunitionArchetype::PickLiveEffect` chooses a live effect.
- **`CliEQ*`**: each class reads its own keys of the equipment section. Engine reads thrust effects and sounds. `Light` reads light and glow parameters. `TradeLane` reads ring scrolling. `ShieldGenerator` reads `shield_hit_effects`. `Launcher` and `Gun` load the projectile companion.

## Lifecycle

1. `DataConfig::Startup` calls `Archetype::Load*`.
2. `Factory->Create` returns a companion, and a `Root` descendant is created with it.
3. The INI is read (`Read`, `Lod`).
4. The record is inserted into `ArchDB`, then `Bind` is called.
5. `inherit =` calls `Inherit(donor)`.
6. `CRootArchetype::Load` calls `Load(mode)`.
7. `CRootArchetype::FreeResources` calls `FreeResources` and `Release`.

The record copy `CRootArchetype::operator=` must call `AddRef` on the new companion and `Release` on the old one. Otherwise the first heir destroys the companion of the donor.

## Known gaps

- The first load of a VisEffect `.ale` (`ALELibLoad`) belongs to VisEffectArch and alchemy. EffectArch only follows the reference counting.
- Types `0x20` and `0x21` (`Mine`, `CounterMeasure`) get a plain `CCliProjArchetype`, like the shared case of the original. Notes on `Inherit` and `Load` of the individual `CliEQ*` classes are in the comments in `src/Freelancer/Client/Common/CliArch.cpp`.
