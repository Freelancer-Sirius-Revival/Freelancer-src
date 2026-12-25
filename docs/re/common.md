# Common.dll: shared game data and object library

The client, the server and Content use `Common.dll` for IDs, INI files, game data (archetypes, goods, the universe, reputation, costumes, rooms), the classes of space objects and equipment, physics and the AI. This page documents its conventions, the formats of its IDs and data files and the archetype databases.

[INI reference](../ini/README.md) lists the keys of each file. [common_physys.md](common_physys.md) covers physics, [ship anatomy](../architecture/ship-anatomy.md) the ship and its equipment, [NPC AI](../architecture/npc-ai.md) the AI and [rooms](../architecture/base-interiors-and-characters.md) the bases.

## Conventions

- Common is not a DACOM component and is not in `[Libraries]` of `DACOM.INI`. The other modules link `Common.lib`.
- `src/include/Common/<Subsystem>.h` has the public interface (`COMMON_API`). Declarations that only the files of one subsystem share are in `<Subsystem>Internal.h` beside those files in `src/Game/Common`.
- Exported free functions are `__cdecl` and methods are `__thiscall`.
- `DllMain` loads nothing. The client and `Server.dll` call `DataConfig::Startup` and `PhySys::Startup`.
- `SinglePlayer()` is true until `SetMultiPlayer(true)`.

## Loading order

`DataConfig::Startup` reads the `[Data]` section of `freelancer.ini` and calls the loader of each key ([key table](../ini/freelancer-ini.md)). Three rules matter when you add a file or a key:

- The keys are processed in the order of the file. `solar` must be before `universe`, because `Universe` reads the type of each solar archetype.
- Each `Startup` needs a `Shutdown`. Only the first `Startup` loads, and only the last `Shutdown` frees the data.
- The client passes an `ICliObjFactory` and a progress callback. The callback receives each value before Common loads it, handles the keys of the client (`HUD`, fonts, sounds) and can stop the loading. The server passes `nullptr` for both.

After the last key, `Startup` loads `AI\state_graph.db`.

## Identifiers

| Function | Result |
|---|---|
| `CreateID(nickname)` | ID of a nickname in saves, packets and databases. The nickname is hashed in lower case (A to Z only). An empty name gives `0x80000000`, `nullptr` gives 0. |
| `CreateNicknameID(nickname)` | The same ID. The log shows the name for this ID. |
| `MakeID(name)` | 16-bit ID of a faction, from the first 127 characters in lower case. It uses the table of CRC-16-CCITT (`0x1021`) with a right shift and the start value `0xFFFF`, so other implementations of this CRC give other values. |
| `MakeLocationID(base, name)` | ID of a room: `CreateID` of the text `<base ID in hexadecimal>_<name>` |
| `FLIDMaker::AllocateObjectID()` | ID of a new object, a counter of 30 bits |
| `DACOM_CRC::GetCRC32(name)` | ID of engine names: hardpoints, model parts, animations, materials. `CreateID` gives other values. |

`CreateID` is a table CRC with reflected input: 32-bit register, 30-bit CRC, polynomial `0x8005`, start value 0. The bytes of the result are swapped, the value is shifted right by 2 and bit 31 is set. Use these values to test another implementation:

| Nickname | ID |
|---|---|
| `li_elite` | `0xB746B147` |
| `Li01` | `0x83A78E4F` |
| `ge_fighter` | `0x80410B80` |
| `player` | `0x8ABCE14E` |

## Archetypes

An archetype is the record of one INI section that describes a ship, solar, asteroid, item of equipment, simple object, motor or explosion. The [archetype reference](../ini/archetypes-and-equipment.md) lists the sections and keys. The classes are declared in `Archetype.h`, `EqObjArchetype.h`, `EquipmentArchetype.h`, `AsteroidArchetype.h` and `Explosion.h`:

```
CRootArchetype            nickname, model, type, hit points, mass; also the class of [Simple]
 ├─ CEqObjArchetype       object with equipment: CShipArchetype, CSolarArchetype
 ├─ CAsteroidArchetype, CDynamicAsteroidArchetype
 └─ CEquipmentArchetype   volume, units per container, loot
     ├─ internal and simple equipment: engine, power, scanner, tractor, armor, light, commodity, ...
     ├─ CAttachedEquipmentArchetype   on a hardpoint: launcher and gun, shield generator, thruster, ...
     └─ CProjectileArchetype          munition, mine, countermeasure
MotorData, Explosion      separate records without a base class
```

### Databases

Each kind has its own database, so a ship and a gun can have the same nickname. The key is `CreateID(nickname)`.

- A section without a nickname is not stored, and the log gets an error.
- A second section with the same nickname is ignored with a warning. A second `[Motor]` changes the first one.
- `Get...` functions log an unknown ID and return `nullptr`. `Find` and `GetExplosion` do not log.

Every archetype except an explosion also gets a 16-bit ID in the order of loading. Packets contain it (`LargeIDToSmallID`, `SmallIDToLargeID`), so the client and the server must load the same archetypes in the same order.

### Client companions

The client attaches an `ICliObj` with materials, detail levels and camera settings to each ship, solar, asteroid, item of equipment and simple object. The `ICliObjFactory` passed to `DataConfig::Startup` creates it; on the server `Companion` is null. Keys that the archetype does not read are passed to `ICliObj::Read`. `ICliObj` is declared in `src/include/Common/Archetype.h`, the classes of the client in `src/Freelancer/Client/Common/CliArch.h`.

A new kind of equipment needs a value of `AClassType`, a row in `EQUIPMENT_KINDS` and a case in `MakeEquipmentRecord` (`ArchetypeLoader.cpp`), and a case in the factory of the client (`CliArch.cpp`). The `operator=` of its class must copy the new members, because `inherit` uses it.

## Collision file (.sur)

The `.sur` file beside a model contains the collision hull of each part. `PhyArch::LoadSurfaces` reads it when the model is loaded, except for `.sph` models. All numbers are little-endian.

| Field | Content |
|---|---|
| `vers`, float | Must be 2.0 |
| per part: uint32 | CRC of the part name |
| per part: int32 | Number of chunks |

| Chunk | Data |
|---|---|
| `surf` | uint32 size, then an `IVP_Compact_Surface` of this size |
| `exts` | Minimum and maximum of the part, six floats |
| `!fxd` | None. A child part with this chunk becomes a `CObject` with its own physical body; other child parts belong to the body of their parent. |
| `hpid` | int32 count, then the CRC of each hardpoint whose equipment has no physical body of its own |

An unknown chunk ends the loading. The parts before it stay.

## State graphs of the AI

`AI\state_graph.db` is a text file: a word and the number of graphs, a word and the number of behaviours (must be 21), then for each graph a name, `LEADER` or `ESCORT`, and 21 rows of 21 weights. Rows and columns are in the order of the behaviour numbers. `pub::StateGraph::LoadFromFile` reads it.

## Texts with values

`FmtStr` is a text resource ID with typed values (names of systems, bases, goods, numbers). Server and client exchange its flat form; `src/include/Common/FmtStr.h` has the type tags and the layout.

## Costume order

A `Costume` in a packet or a save has its parts in the order head, body, left hand, right hand. `CostumeEntry` starts with the body. Swap the first two when you copy between them.
