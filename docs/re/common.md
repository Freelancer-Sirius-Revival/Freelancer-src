# Common.dll: shared game data and object library

The client and server both use `Common.dll` to generate IDs, read INI files and load game data (archetypes, goods, the universe, reputation, costumes and rooms). The library defines ships and equipment, wraps the physics engine and exposes a shared AI interface to Server and Content. This page documents its linking conventions, source layout, loaders and data formats.

Function comments in `src/Game/Common` include implementation details and original addresses. See [fixed bugs](../retail_bugs_fixed.md) and [kept bugs](../retail_bugs_kept.md).

Related pages: [common_archetype.md](common_archetype.md) (archetypes and client companions), [common_physys.md](common_physys.md) (physics), [cross_dll_protocol.md](../cross_dll_protocol.md). The `IBehaviorManager` and `IObjInspect` interfaces are declared in `src/include/Common/IBehaviorManager.h` and `IObjInspect.h` (both reached through `IObjInspectImpl.h`).

## Linking and conventions

- Common is not a DACOM component. It does not call `RegisterComponent`, and it is not in `[Libraries]` of `bin/DACOM.INI`. `freelancer.exe`, `Server.dll`, `Content.dll`, `rpclocal.dll`, `RemoteClient.dll` and `FLServer.exe` link `Common.lib` through an ordinary import. The original exports about 3860 names, and the exe uses about 830 of them.
- Free functions are `__cdecl` and class methods are `__thiscall`. DACOM `__stdcall` is not used here.
- The public interface is in flat headers `src/include/Common/<Subsystem>.h` (`COMMON_API`). Declarations that are shared only between several translation units of one subsystem are in `<Subsystem>Internal.h`, next to those files in the subdirectory of `src/Game/Common/`.
- The decomp does not reproduce the VC6 STL layouts or the heap of the original. Containers are modern. Field offsets are kept wherever other modules read them; `static_assert` checks them where code still handles the record as raw memory. Offsets that lie after a container are correct only with the `std::` size in Debug and with `_ITERATOR_DEBUG_LEVEL=1` in Release (see `src/Directory.Build.targets`).
- `DllMain` only disables thread notifications (`DisableThreadLibraryCalls`). The executable or Server initialises Common by calling `Timing::Init`, `DataConfig::Startup` and `PhySys::Startup`.

## Source layout

Each translation unit covers one class or a group of classes that shared a `.cpp` file in the original game. The files are grouped in subdirectories of `src/Game/Common/`: `Core`, `Ini`, `Text`, `Archetypes`, `Bases`, `Universe`, `Reputation`, `Objects`, `Equipment`, `Physics` and `AI` (with `AI/Behaviors` and `AI/Ideas`). The table below names files without the subdirectory.

| Subsystem | `src/Game/Common/` files |
|---|---|
| Time, async, heap, errors | `Timing`, `Async`, `Heap`, `ErrorHandler`, `Constants` (`ReadConstants`), `CmnMisc` (paths, `SinglePlayer`, math, `DllMain`), `CallDacomStricmp`, `MsvcrtAtof` |
| IDs and INI | `FLIDMaker`, `INIReader`, `File`, `TextFile` (`FileMap`, `LineParser32`, `TextFile32`), `StringCache`, `FmtStr` |
| Data loading | `DataConfig`, `ArchetypeLoader`, `GoodList`, `Loadout`, `EquipDesc`, `BaseData`, `BaseProperties`, `RoomData`, `RoomInfo`, `ThornScript` (the Thorn glue of rooms), `ScriptBehavior` (a base character behaviour record), `FlashLightSetInfo` (all in `Bases`), `Universe*`, `Zone`, `ZoneCull`, `Reputation`, `Vibe`, `SolarReps`, `CostumeDescriptions` (the last four in `Reputation`), `Fuse`, `PetalInterfaceDatabase`, `WeaponModDB`, `NewCharDB`, `RtcSlider`, `PubStateGraph` |
| Archetypes | `Archetype`, `ArchetypeShips/Equipment/Weapons/Misc`, `PhyArch` |
| Objects | `Object`, `EngineObject`, `Simple`, `EqObj`, `Ship`, `Solar`, `Loot`, `Mine`, `Projectile`, `AttachmentObj`, `ArchGroupManager`, `Asteroid*`, `Hierarchy` (instance hierarchy and `CHardpointSummary`) |
| Equipment | `Equip` (`CEquip`, manager, traversal) and one file per class: `E*.cpp`, `AttachedEquip`, `TractorArm`, `Steering`, `LaneAction`, `LaunchAction`, `DamageList`, `SubObjectID` |
| Physics | `PhySys*`, `Collision`, `PhysicalSystem`, `PhyController`, `PhyCollisionStateManager`, `AnimDB`, `Csys`, `Spatial`, `ICRSplineSegment`, `FLControllerGolem`, `Phantom`, `SphereIntruderChecker`; IVP is in `src/ThirdParty/IVP/` |
| AI and the `pub::` interface | `Behavior*`, `IBehaviorManager`, `*Behavior.cpp`, `ProximityWatcher`, `*Idea.cpp`, `AI*`, `AITargetList` (also the `AITarget` record), `SystemManagerFormationLeader`, `ObstacleAvoidance`, `ThrustManager`, `SystemManager*`, `TargetManager`, `RepairManager`, `PathfindManager`, `AISteer`, `Personality` and `DirectiveOps` (the `pub::AI` structures and operations), `IObjInspectImpl`, `ActionDB` |
| Text and RDL | `Rect`, `TextRenderContext`, `RDLNodes`, `RenderDisplayList`, `XMLReader`, `BinaryRDLReader` |
| Network-related | `MarshalBuffer`, `StateMachine`, `Watchable` (`Watchable`, `BaseWatcher`, `CCommReferrable`), `MPCritSec`, `PlayerAccount`, `ExclusionZoneMgr`, `DeadReckonedVector`, `RemotePhysics`, `PlayerTradeOffer` |

## Data loading: `DataConfig`

`DataConfig::Startup(iniPath, ICliObjFactory*, CProgressCB*)` opens `freelancer.ini` and its `[Data]` section, and calls a loader for every key.

- DataConfig processes keys in file order through a chain of case-insensitive `IsValue` tests. The stock `freelancer.ini` lists `solar` before `universe` because `Universe` reads the `OBJECT_TYPE` of solar archetypes.
- A return value of `0` is success. `1` means that `CProgressCB` asked to abort the loading.
- A repeated `startup` only increments the reference count.
- DataConfig calls `CProgressCB` before dispatching each `[Data]` value. The client passes an `ICliObjFactory` and uses the callback to handle `HUD=`, fonts and sounds outside Common. Server passes `nullptr` for both.
- After a successful `open`, `AI\state_graph.db` is always loaded.

| `[Data]` key | Loader | Note |
|---|---|---|
| `universe` | `Universe::Startup` | relative path, `GetFileSysPath` inside |
| `constants` | `ReadConstants` | same |
| `equipment`, `solar`, `ships`, `asteroids`, `explosions` | `Archetype::LoadEquipment/LoadSolar/LoadShips/LoadAsteroids/LoadSimples` | several files per key; zero new records is a warning and does not abort |
| `loadouts` | `Loadout::Load` | |
| `bodyparts`, `costumes` | `LoadBodypartDescriptions`, `LoadCostumeDescriptions` | |
| `bases` | `BaseDataListLoad` | key without a file: walks the `Universe` bases |
| `goods`, `markets` | `GoodListLoad`, `BaseDataListLoadMarketData` | |
| `PetalDB` | `PetalDBLoad` | |
| `Groups` | `Reputation::Startup` | |
| `fuses` | `FuseDB::AddFuseINIFile` | only remembers the path |
| `WeaponModDB` | loading of `[WeaponType]` | |
| `NewCharDB`, `RtcSlider` | `NewChar::g_TheDB->Load`, `RtcSlider::Load` | |

DataConfig ignores the other keys (`fonts`, `sounds`, `voices`, `effects`, `HUD`, and so on). `shutdown` runs in the reverse order: state graph, loadouts, archetypes, explosions, costumes, goods, Petal, bases, universe, reputation, fuse, WeaponMod, NewChar.

## Identifiers

- **`CreateID(nickname)`** is the main nickname hash. `FLIDMaker` (a singleton, `s_TheMaker`) builds a table of 256 words when first used. It computes a CRC-16-IBM extended to 30 bits (32-bit register, width 30, polynomial `0x8005`, reflect-in). The result is then byte-swapped, shifted and given the high bit: `id | 0x80000000`. The nickname is lower-cased (ASCII only in the decomp). Examples: `li_elite` gives `0xB746B147`, `Li01` gives `0x83A78E4F`, `ge_fighter` gives `0x80410B80`, `player` gives `0x8ABCE14E`, the empty string gives `0x80000000`, and `nullptr` gives `0`. Dynamic object IDs (`AllocateObjectID`) use 30 bits (`& 0x3FFFFFFF`).
- `DACOM_CRC::GetCRC32` hashes engine names such as hardpoints, animations and materials. Use `CreateID` for game nicknames.
- **`MakeID(name)`** is the 16-bit faction hash: CRC-16-CCITT (`0x1021`, initial value `0xFFFF`) over the lower-cased string, up to 127 bytes. `Reputation` uses it. `MakeLocationID(base, name)` is `CreateID("%X_%s")`.
- `IDString` stores one `unsigned` ID. `GetString` formats the ID as `0x<hex>` in a rotating buffer of four strings. The original nickname cannot be recovered from this representation.

## Text and binary INI files

[`INIReader`](../../src/include/Common/INIReader.h) reads text INI and binary INI (`'BINI'`, 12-byte header). A BINI parameter is a type plus 4 bytes: 0 byte, 1 int32, 2 float, 3 offset in the string table. `Open` detects the format automatically. `OpenMemory` always treats the buffer as text.

- Section and key names are compared case-insensitively.
- The parameters of a value are a comma-separated list (`GetValueString(i)`). `IsValueEmpty(i)` checks for an empty parameter.
- The pointer from `GetValueString` is valid only until the next `ReadValue()`, so loaders copy the string before reading the next value.
- The original writes into several 0x100-byte buffers without bounds. The decomp keeps whole strings and truncates only beyond large limits (see the comments on the buffers in `src/Game/Common/INI/INIReader.cpp`).
- In the original `INI_Reader`, the text reader starts at `+0`, the binary reader at `+0x1428` and the format flag at `+0x1564`. In the decomp, use `m_Text`, `m_Bini` and `m_BiniFlag`.

## File system and paths

`GetFileSysPath(dest, relOrAbs, IFileSystem*)` resolves paths using three rules.

- `nullptr` gives an empty string.
- A path that starts with `\` or with `X:` is copied as it is. `/` does not make a path absolute.
- Otherwise the file system root is taken through slot `+0x84` (`GetFileSysPath(char*, unsigned)`) and joined with `_makepath`. The root is `DALib::g_DataFileSystem`, unless another one is passed.

Related functions:

- `GetFullFilename`.
- `GetUserDataPath` (`Documents\My Games\Freelancer`).
- `GetUserLocalDataPath` (`%LOCALAPPDATA%\Freelancer`).
- `GetScreenShotPath` (`Pictures\FreelancerShots`).
- `DAEngine_create_filesystem`, `release_filesystem` and `open_filesystem` (a child `IFileSystem` of `Data`; the DOS implementation passes `.utf` and `.ale` files to the UTF implementation).

## Archetypes

See [common_archetype.md](common_archetype.md) for details. In short:

- `Archetype::Load*` parse the INI into `ArchDB` databases keyed by `CreateID(nickname)`.
- On the client, `ICliObjFactory` gives each ship, solar, equipment, asteroid and simple record a client companion (`ICliObj`).
- The mesh is loaded later through `CRootArchetype::Load`.
- The `.sur` file next to the mesh holds the physical parts (`PhyArch`): `"vers"`/float 2.0, then for each part an id and the chunks `surf` (IVP shell), `exts` (min/max), `!fxd` and `hpid` (hardpoint list).

## Goods, loadouts, bases, markets, constants

- **Goods** (`[Good]`): `CGoodInfo` is keyed by `CreateID(nickname)` and `ArchID`. The categories are `Commodity`, `Equipment`, `ShipHull` and `Ship`. The keys are the prices (`price`, `good_*`/`bad_*`), `hull`, `addon` (`low|mid|high`), `combinable`, `free_ammo` and `ids_name`/`ids_info`. A duplicate nickname aborts the block.
- **Loadouts** (`[Loadout]`): `nickname`, `equip` (equipment on a hardpoint) and `cargo` (arch, count, hardpoint). The `EquipDesc` instance identifiers (0x20 bytes) are issued starting from `0x21`. Combinable cargo is summed.
- **Bases and markets**: `BaseDataList` is built by walking the `Universe` bases. The sections `[Base]`/`[BaseInfo]` hold `start_room`, `price_variance` and `ship_repair_cost` (default 0.33). `[Room]` holds `nickname` and `file`; the room ID is `CreateID("%X_%s")` of the base ID. The market is `[BaseGood]` (`base`, parameters 0–6). A record with default values is skipped.
- **Constants** (`ReadConstants`): the sections `Constants`, `EngineEquipConsts`, `ShieldEquipConsts`, `ThrusterEquipConsts`, `PhySysConsts`, `CommConsts` and `CollisionConsts` (`damage`, `max_impact_speed`). An unknown key gives the warning "Unknown Constant definition".

## Universe

`Universe::Startup(universe.ini)` creates a child file system on the directory of `universe.ini` (via `DALib::g_Dacom`). It reads these sections:

- `[Time]`: `seconds_per_day` sets `DaysPerSecond`.
- `[Base]`: `nickname`, `file`, `system`, `strid_name`, `BGCS_base_run_by`, `ship_*`, `terrain_*`, `autosave_forbidden`.
- `[System]`: `nickname`, `file`, `pos`/`real_pos`, `NavMapScale`, `visit`, `msg_id_prefix`, `strid_name`, `ids_info`.

For each system, the loader resolves `file=` relative to the universe directory and reads two sections.

- `[Zone]`: `nickname`, `pos`, `rotate`, `shape` (sphere, ellipsoid, box, cylinder, ring or mesh), `size`, `edge_fraction`, `property_flags`, `drag_modifier`, `damage`, `interference`, `music`, `spacedust`, `path_label`, `visit`, `ids_name`/`ids_info`.
- `[Object]`: `nickname`, `archetype`, `pos`, `base`, `dock_with`, `goto`, `reputation`, `next_ring`/`prev_ring`, `star`, `visit`.

`goto` puts the object into the gate map (`get_gate_system`). The gate type is taken from the `OBJECT_TYPE` of the solar archetype. The zones of a system are gathered into a BSP partition (`ISpatialPartition`, `Spatial.cpp`, built in `CSystem::BuildZoneTree`).

Queries: `get_system`, `get_base`, `get_zone` (+`_id`), `GetFirst/NextSystem/Base`, `first_zone/next_zone`.

## Reputation, costumes

- **Reputation** (`Groups = InitialWorld.ini`): the file has `[Group]` sections. The group key is `MakeID(nickname)` (`TString<16>`), followed by `ids_name`, `ids_info` and `ids_short_name`. The relations `rep = float, nickname` are not read by `Startup`. `Reputation::LoadFeelings` reads them, and Server calls it when it loads a world or save. The relation of a group to itself is always 1.0. `IsStoryFaction` is a fixed list `fc_ln_grp ... fc_uk_grp`. `CleanUpDatabases` frees the dynamic `Reputation::Vibe` records (stride 0x90).
- **Costumes**: `bodyparts.ini` has the types `Body/Head/LeftHand/RightHand`, `[Skeleton] sex` and `[Accessory]`. `costumes.ini` has `[Costume]` with `nickname`, parts and `accessory`. The shared `Costume` stores IDs in the order head, body, lefthand, righthand. The internal maps and `costume::Parts` use body, head, lefthand, righthand. At the boundary the first two are swapped. Server, Content and the client follow the same rule.

## Rooms and bases

`RoomData` reads the room INI when first used (`load()` runs once). The sections are `[Room]`/`[Room_Info]`, `[Camera]`, `[Sound]`, `[CharacterPlacement]`, `[PlayerShipPlacement]`, `[ForSaleShipPlacement]`, `[Hotspot]` and `[FlashlightSet]`.

The Thorn scene named by `set_script` defines the room objects. The entity types are COMPOUND=1, DEFORMABLE=2, CAMERA=3, LIGHT=5 and SETPOINT=7. A setpoint name has the form `zs|zg _ pc|npc|rpc|none _ segment _ zone [_ suffix]`, for example `zs_pc_MainHall_00_Desk`.

Old sections and keys (`mesh`, `background_script*`, `[Light]`, `[Fog]`, and others) are accepted with a warning.

`ThornScriptLoad` obtains an `IScriptEngine` by `"1.11_IScriptEngine"`. This is the only IID that Common requests itself. `CHardpointSummary` uses `DALib::g_Engine` slots to list the hardpoints of a compound mesh.

## Fuse, Petal, WeaponMod

- **FuseDB**: Common holds only the base classes `Fuse` and `CFuseAction` and a list of paths (`s_FuseINIFiles`). The fuse files themselves are read by the client (`ClientFuse.*`) and by Server.
- **PetalDB** (`[ObjectTable]`): the value name decides the category (`room`=0, `cart`=5, `prop`=6). Parameter 0 is the nickname, parameter 1 the mesh, and up to 16 more follow. `PetalInterfaceDatabase::GetCategory` accepts the case-sensitive names `Room/Spaceship/Solar/Asteroid/Equipment/Equipment Cart/Prop`.
- **WeaponModDB** (`[WeaponType]`): `nickname`, then `shield_mod = shield_nick, float`. A lookup that finds nothing returns 1.0.

## NewChar, RtcSlider, StateGraph

- **NewCharDB** (`NewChar::g_TheDB`): the sections are `[Faction]` (`nickname`, `rep_group`, `base`, `package`, `pilot`), `[Package]` (`nickname`, `strid_name/desc`, `ship`, `loadout`, `money`) and `[Pilot]` (`nickname`, `body`, `comm`, `*.anim`, `voice`, `thumb`). There are four maps keyed by `CreateID`. On a duplicate the first entry is kept. `Server.dll` uses it to create a character from the `NewCharacter.fl` template, and the client uses it on the selection screen.
- **RtcSlider** (`[RtcSlider]`): `set = name, threshold` and `set_less`. `IsEnabled(name)` compares the threshold with the slider. `GetFpsCap` returns 20 when `fps_20_cap` is enabled or missing, otherwise 30 when `fps_30_cap` is enabled or missing, otherwise `[Graphics] max_fps` of `decomp_extended.ini` (default 200, the value of the original).
- **`pub::StateGraph`** (`AI\state_graph.db`, text): the number of graphs, then the number of behaviours (must be 21), then per record a name, a type (`LEADER` or `ESCORT`) and a 21×21 matrix.

## Text and RDL

`FmtStr` is a linked list of values with type tags. A `flatten/unflatten` format carries it over the network. The tags are:

| Tag | Content |
|---|---|
| 0x21 | nested `FmtStr` |
| 0x4E | block of 5 dwords |
| 0x42 | base |
| 0x46 | group |
| 0x47 | good |
| 0x49 | installation |
| 0x4C | loot |
| 0x4F | object |
| 0x52 | reputation instance |
| 0x53 | system |
| 0x5A | zone |
| 0x64 | int |
| 0x73 | string |

`RenderDisplayList` is a list of `RDLNode` nodes (`CTextNode`, `TRANode`, `CPositionNode`, `CJustifyNode`, `CImageNode`, `CStyleNode`, `CClipNode`, `RDLRefNode`, and others). They are executed on `TextRenderContext` and `CDeviceTRC` (GDI). `StyleCollection` stores the registered styles. `BinaryRDLReader/Writer` and `XMLReader/Writer` are abstract interfaces.

## Parsing and matrix helpers

- **`ParseGUID`** (`0631b9c3..0631bb64`, `src/Game/Common/Core/CmnMisc.cpp`) parses the text form of a GUID. It returns NULL when the text starts with the text form of the null GUID (`NULL_GUID_TEXT`) or when the parsed GUID equals the null GUID. At `0631b9c3` and `0631bb4d` the original compares the result with 16 zero bytes (`DAT_06401750`, `CMPSD.REPE`, then `SETZ`/`DEC`/`AND`). Data1 is kept at `[S+0x18]`, Data2 at `[S+0x14]`, Data4 at `[S+0xc..0x13]` and the pair buffer at `[S+8]`. The `strcpy` of the rest of the string into the stack buffer at `[S+0x1c]` (`0631b9e7`) is not rebuilt; it belongs to the [guards against faults the original also has](../deviations.md#all-modules-guards-against-faults-the-original-also-has).
- **`ValueNum`** (`0631bee0`) converts with `MsvcrtAtof` (`src/Game/Common/Core/MsvcrtAtof.cpp`), a decimal emulation of MSVCRT `atof`. `"0x10"` gives 0, as in the original.
- **`RotateMatrix`** (`src/Game/Common/Physics/Csys.cpp`, `06303fe0`) multiplies the axis rotations with `MultiplyMatrices` of [x86math.dll](x86math.md).

## Objects and equipment

The class hierarchy:

- `CObject` (a pool per class, `Alloc/Find`) -> `CSimple` -> `CEqObj` -> `CShip` and `CSolar`.
- `CProjectile` -> `CMunition`, `CGuided`, `CBeam`, `CMine`, `CCounterMeasure`.
- `CLoot` and `CAsteroid`.

`EngineObject` ties an object to an engine instance (EngBase).

Equipment: `CEquip` -> `CInternalEquip` (power, engine, scanner, armour, trade lane) and `CExternalEquip` -> `CAttachedEquip` (`CELauncher` -> `CEGun`, `CEShieldGenerator`, `CEThruster`, `CECargoPod`, and others).

- `CAttachedEquip::Connect` chooses `CNonPhysAttachment` (the hardpoint is in the parent's list) or `CPhysAttachment` (a physical body on IVP).
- `EquipManager::Traverse` walks equipment by a type mask: external first, then internal.
- `Reputation::Vibe` defines the directed relation between objects. The relation of A to B and of B to A may differ. The HUD and `USER_CLOSEST_ENEMY` use the relation of the contact to the player.
- Scanner: `CSimple::m_ZoneImmersion` stores the immersion in a zone. `GetScannerInterference()` returns the resulting interference, with the zone coefficient and an upper limit. The scanner range, the radar and the HUD use it.

## AI and the `pub::` interface

`IBehaviorManager` (behaviours, ideas, `SystemManager`) and `pub::AI::*` (the `Personality` structures, the `Directive*Op` operations, `CContentCallback` and `CDirectiveCallback`) are shared by Common, Server and Content. They are declared in `src/include/Common/PubAI.h` (the umbrella of `PubTypes.h`, `Personality.h` and `DirectiveOps.h`) and in `IBehaviorManager.h`.

Content supplies its own `CContentCallback` (see [content.md](content.md)). Server calls `set_content_callback` from `pub::AI::SubmitState`.

## Network-related code and miscellaneous

`rpclocal`, `RemoteClient` and `Server` handle transport. Common supplies the shared data structures and helpers.

- `MarshalBuffer`: a serialisation buffer of 0x18 bytes with put and get for primitives, strings, `FmtStr` and costumes.
- `StateMachine*` and `MessageHandler`: a two-state machine and a message router on `IMessageRouter`.
- `Watchable` and `BaseWatcher`.
- `MPCritSec`.
- `CPlayerAccount`: an MD5 account key in the registry.
- `Exclusion::*ZoneMgr`: the exclusion zones of asteroids and nebulae.
- `CDeadReckonedVector` and `CRemotePhysicsSimulation`.

`SinglePlayer()` returns a flag that starts as `true`. `SetMultiPlayer(multiPlayer)` sets it to `!multiPlayer`.

`Timing::*` is a QPC clock (`read`, `seconds`, global time). `Timing::Delta` is the frame delta (0x28 bytes, no vtable). When QPC and `GetTickCount` differ by more than 50 ms, `GetTickCount` is used.

## Physics and differences from the original

- Physics: the Ipion physics library (IVP), which the original links statically into `Common.dll`, is rebuilt from the original's code in `src/ThirdParty/IVP` (see [common_physys.md](common_physys.md)).
- The deliberate differences in behaviour from the original are in [deviations.md](../deviations.md). See [fixed bugs](../retail_bugs_fixed.md) and [kept bugs](../retail_bugs_kept.md).
