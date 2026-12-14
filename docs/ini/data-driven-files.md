# INI files that are found through other INI files

Many INI files refer to other files. For example, `universe.ini` lists each system file, and the system file then lists asteroid fields and nebulae. The table maps each reference to the key and loader that follow it.

[Paths](parsers.md#file-path-resolution) usually start in the data folder. System paths start in the folder containing `universe.ini`. Most readers silently skip files they cannot open, though some log an error. For fixed paths, see the relevant subsystem reference or the [`[Data]` list](freelancer-ini.md).

## Data-driven references

| File(s) | Named by | Key | Opened by |
|---|---|---|---|
| System files `Systems\<Sys>\<Sys>.ini` | `universe.ini`, each `[System]` section | `file` (relative to the folder of `universe.ini`) | `Universe` loader in [Universe.cpp](../../src/Game/Common/Universe/Universe.cpp) (`LoadSystemFile`, `LoadSystemObjectPool`); the server re-reads them in [StarSystem.cpp](../../src/Game/Server/Space/StarSystem.cpp) (`CStarSystem::Load`) and [Pub.cpp](../../src/Game/Server/Pub.cpp) (`pub::System::EnumerateZones`); Content in [SystemInfo.cpp](../../src/Game/Content/Universe/SystemInfo.cpp) (`CSystemInfo::LoadFromReader`); the client in [StarSys.cpp](../../src/Freelancer/Client/Space/Environment/StarSys.cpp) (`StarSysLoadINI`) |
| Base files `Universe\Systems\<Sys>\Bases\<base>.ini` | `universe.ini`, each `[Base]` section | `file` | `BaseData::ReadFromINI` in [BaseData.cpp](../../src/Game/Common/Bases/BaseData.cpp); the server uses the same Common loader |
| Room files `...\Bases\Rooms\*.ini` | a base file, each `[Room]` section (with `nickname`) | `file` | `RoomData::ReadFromINI` in [RoomData.cpp](../../src/Game/Common/Bases/RoomData.cpp). A `[Room]` needs both `nickname` and `file`, otherwise it is dropped; other keys in the block log "Invalid ini data". |
| Asteroid-field files `solar\asteroids\*.ini` | a system file, each `[Asteroids]` section (the key `file`, with `zone` naming the zone it fills) | `file` | server `SrvAsteroidSystem::Load` / `SrvAsteroidField::Load` in [SrvAsteroid.cpp](../../src/Game/Server/Space/SrvAsteroid.cpp); client `CliAsteroid::LoadFieldINI` in [CliAsteroid.cpp](../../src/Freelancer/Client/Space/Environment/CliAsteroid.cpp); Common `AsteroidField::Load` in [AsteroidField.cpp](../../src/Game/Common/Objects/AsteroidField.cpp) |
| Nebula files `solar\nebula\*.ini` | a system file, each `[Nebula]` section (each `file` creates one nebula; `zone` names its zone) | `file` | `CNebulaEffect::Load` in [NebulaEffect.cpp](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp) (client only) |
| Shape / texture-panel tables (for example `universe\heavens\shapes.ini`, `solar\asteroids\*_shapes.ini`) | a system file, an asteroid-field file or a nebula file, `[TexturePanels]` section (repeated) | `file` | `CTexturePanels::Load` in [TexturePanels.cpp](../../src/Freelancer/Client/Space/Environment/TexturePanels.cpp), which feeds `ShapeDB::Load` in [ShapeDB.cpp](../../src/Freelancer/Client/Common/Graphics/ShapeDB.cpp); the system and field/nebula readers call `ShapeDB::Load` directly with `GetFullFilename` |
| Ring texture panels `solar\rings\*.ini` | a system file, an `[Object]` section | `ring = <zone>, <file>` (two parameters) | `CClientSolarGameobj::ReadINI` in [ClientSolarGameobj.cpp](../../src/Freelancer/Client/Space/Objects/ClientSolarGameobj.cpp) |
| Cockpit files `cockpits\<nation>\*.ini` | `ships\shiparch.ini`, `[Ship]` | `cockpit` | the client stores the name in [CliArch.cpp](../../src/Freelancer/Client/Common/CliArch.cpp) (`CCliShipArchetype::Read`); [CockpitLoad.cpp](../../src/Freelancer/Client/Space/CockpitLoad.cpp) resolves it against the Data path (`InitPlayerCockpitSlice`) when the player's ship is created and hands it to `CSpaceApp::LoadCockpitCameras` in [SpaceCamera.cpp](../../src/Freelancer/Client/Space/Cameras/SpaceCamera.cpp), which calls the four camera loaders. A ship without the key logs a warning and uses `cockpits\cockpit.ini`. |
| Encounter-parameter files `missions\encounters\*.ini` | a system file, each `[EncounterParameters]` section | two consecutive lines, `nickname` (encounter ID) then `filename` | `CSystemInfo::LoadFromReader` in [SystemInfo.cpp](../../src/Game/Content/Universe/SystemInfo.cpp) via `OpenContentDataINI`, which constructs `EncounterParameters` ([EncounterParameters.cpp](../../src/Game/Content/Encounters/EncounterParameters.cpp)). The two lines are read **positionally**; the key names are not checked. They are loaded only by the full system load (`CSystemInfo::LoadFull`), not by the lighter `Load(false)` used for path queries. |
| NPC ship tables `missions\m##\npcships.ini` | a mission file, `[Mission]` | `npc_ship_file` | `LoadMissionHeaderValues` in [MissionObjectLoad.cpp](../../src/Game/Content/Missions/MissionObjectLoad.cpp) via `OpenContentDataINI`, then `LoadNpcShipArchs` ([NpcArchetypes.cpp](../../src/Game/Content/NPCs/NpcArchetypes.cpp)) |
| Real-time-cutscene ("RTC") scripts `missions\m##\*_nrml.ini`, `*_offer.ini`, `*_reoffer.ini` | a mission file, trigger lines | `Act_AddRTC = <path>[, repeatable]`, `Act_RemoveRTC = <path>`, `Cnd_RTCDone = <path>` | `CharacterEncounter::Load` in [RTCScripts.cpp](../../src/Game/Content/Bases/RTCScripts.cpp), started from [MissionScript.cpp](../../src/Game/Content/Missions/MissionScript.cpp) (`StartRTCScript`); a script is also re-created from the `rtc` lines of a saved `[MissionState]` |
| Story mission files (for example `Missions\M01a\m01a.ini`) and generic missions | the story controllers, or for a generic mission the creation parameters (a save records them as the second value of `Mission` in `[StoryInfo]`) | path passed to the mission constructor | `CMissionScript::LoadMissionINI` in [MissionScript.cpp](../../src/Game/Content/Missions/MissionScript.cpp), see [missions.md](missions.md) |
| HUD shape table `interface\HUD\hud_txm.ini` | `interface\hud.ini`, `[HUD]` | `shapes` | `LoadHUDElementsFromINI` in [HUD.cpp](../../src/Freelancer/Client/Space/HUD/HUD.cpp), which feeds `ShapeDB::Load` |
| DACOM includes of the development version of the original: `FL_Dev.ini`, `FL_DevOnlyLibs.ini` | `DACOM.INI` / `dacomsrv.ini` | `@include <file>` | the DACOM parser, [INIParser.cpp](../../src/Engine/DACOM/INIParser.cpp). A missing include is ignored silently. The file `bin\dacomsrv.ini` still starts with `@include FL_Dev.ini`, a file that does not exist in `bin`. |

Except for DACOM includes, the files use [`INI_Reader`](parsers.md) and support both text and BINI. The following references describe the individual file formats.

* system, base and room files: [world-data.md](world-data.md) (Common's view) and [systems-and-bases.md](systems-and-bases.md) (Content's view)
* encounter parameters: [ai-and-encounters.md](ai-and-encounters.md)
* mission files, NPC ship tables and RTC scripts: [missions.md](missions.md)
* asteroid fields, nebulae, rings: [client-world-fx.md](client-world-fx.md)
* shape and texture-panel tables: [client-audio-misc.md](client-audio-misc.md)
* cockpit files: [client-ui-config.md](client-ui-config.md)

## Fixed-name files that are generated at run time

When Content.dll rebuilds the system route tables, it writes `systems_shortest_path.ini`, `shortest_legal_path.ini` and `shortest_illegal_path.ini` under `..\data\Universe\` relative to the **working directory**. It reads them back through `OpenContentDataINI` using the configured data path. See [systems and bases](systems-and-bases.md).

## Files with no reader in the source

These INI files of the original game data have no reader in `src`: `concave.ini` (in the Data root), `MISSIONS\factionsets.ini`, `MISSIONS\mshipprops.ini` and `INTERFACE\HUD\hudtarget.ini`. Their names do not occur as literals in the source, and no data file names them. The decomp does not read them. It is not known whether the original executable does (the `freelancer.ini` of the original lists `concave.ini`, see [freelancer-ini.md](freelancer-ini.md)).

## Modules without INI files and non-INI formats

Some modules receive settings from their host or use other configuration formats.

* Engine and support libraries without any INI access: `ximage`, `x86math`, `ReadFile`, `SoundStreamer`, `flmaterials`, `Thorn`, `IVP`, `qhull`, `zlib`, `imeui`, `movie`, `Editor`.
* Networking: `RemoteClient`, `RemoteServer`, `RemoteCommon` and `rpclocal` take their settings from the `SStartupInfo` structure the client or server fills in, not from files.
* `luaprofile.dll` implements the `IProfileParser` interface over Lua globals; it does not parse INI text.
* The Win32 profile functions (`GetPrivateProfileString` and relatives) are not used anywhere in the project.
* `bin\flconfigdatabase.txt` (hardware-quirk list of the render pipeline) is not an INI file.

Modules that read `DACOM.INI` through the DACOM parser rather than `INI_Reader` (`dacom`, `EngBase`, `RendComp`, `RP9`, `Shading`, `SoundManager`, `system`, `alchemy`, `Deformable2`) are covered in [engine-dacom.md](engine-dacom.md).
