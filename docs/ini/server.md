# FLServer.exe and Server.dll configuration

This page lists every place where the dedicated server (`FLServer.exe`) and the game-logic library (`Server.dll`, also used as the local server in single player) read INI-style files or other start-up configuration: `DACOMsrv.ini`, `freelancer.ini` (and its `SrvLocal-` twin), `InitialWorld.ini`, the character save files (`.fl`), new-character templates, fuse files, system/asteroid-field files opened on the server side, and the command line. Engine settings inside `DACOMsrv.ini` are described in [engine-dacom.md](engine-dacom.md); the shared `[Data]` table is in [freelancer-ini.md](freelancer-ini.md); the reader itself is in [parsers.md](parsers.md).

**File location / how it is found.** `FLServer.exe` computes the ini path from its own location: `ServerControl.SetINIPath(<path of FLServer.exe>)` keeps the directory and sets the file names `freelancer.ini` and `SrvLocal-freelancer.ini` in the same directory ([ServerControl.cpp:103](../../src/FLServer/ServerControl.cpp#L103)). `DACOMsrv.ini` is passed to `DALib::Startup(NULL, "DACOMsrv.ini")` ([FLServerApp.cpp:595](../../src/FLServer/FLServerApp.cpp#L595)) and resolved by the DACOM loader (current directory). `Server.dll` receives the `freelancer.ini` path from the host in `SStartupInfo.IniPath` ([IServerImpl.cpp:753](../../src/Game/Server/IServerImpl.cpp#L753)); for the single-player local server the host is the game client and the path is the client's `freelancer.ini`.

---

## `DACOMsrv.ini` (FLServer only)

`FLServer.exe` starts the DACOM engine from `DACOMsrv.ini` instead of `DACOM.INI` ([FLServerApp.cpp:595](../../src/FLServer/FLServerApp.cpp#L595)); a failure to start returns from `InitInstance` and the server does not run. The file has the same grammar and sections as the client's `DACOM.INI` and is consumed only by the engine modules (`[DACOM]`, `[Libraries]`, `[System]`, `[Engine]`, `[RenderManager]`): see [engine-dacom.md](engine-dacom.md). No server code reads any key from it directly. The file `bin\dacomsrv.ini` starts with `@include FL_Dev.ini`; that file does not exist in the repository and a missing include is silently ignored.

---

## `freelancer.ini` as read by `FLServer.exe`

`CFLServerApp::ReadFreelancerINI` is called twice at start-up, first for `freelancer.ini` and then for `SrvLocal-freelancer.ini` (a missing file is silently skipped), so values in the second file override the first ([FLServerApp.cpp:599](../../src/FLServer/FLServerApp.cpp#L599), [reader L600](../../src/FLServer/FLServerApp.cpp#L600)). Only the sections below are read here; the rest of the file (`[Data]`, `[Initial MP DLLs]`, ...) is read later by `Server.dll`.

| Section | Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `[Freelancer]` | `Data path` | str (whole value) | none | Data directory; opened with `DALib::OpenData` as the game's data root (`DALib::g_DataFileSystem`). The file in `bin\` spells it `data path`; matching is case-insensitive. | [L816](../../src/FLServer/FLServerApp.cpp#L816) |
| `[Freelancer]` | `AppGUID` | GUID text `{xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx}` | all zero | Application GUID that the server's connection to the list server names; `FLServer.exe` uses it for nothing else. A list server hosts its session with this GUID (the stock value is `{A690F026-26F0-4E57-ACA0-ECF868E48D21}`). Parsed by `ParseGUID` (the all-zero text gives a zero GUID). | [L821](../../src/FLServer/FLServerApp.cpp#L821) |
| `[ListServer]` | `hostname` | str (whole value) | `localhost` | Host name or address of the Gun (list) server the server reports to. The connection is made by the list server library `gundll.dll` (see [gundll.md](../re/gundll.md)); a replacement list server needs only this key changed. | [L832](../../src/FLServer/FLServerApp.cpp#L832) |
| `[ListServer]` | `port` | float truncated to int (`[0]`) | 39304 (0x9988) | UDP port of the list server (DirectPlay 8). Not range-checked; the library uses its low 16 bits. | [L836](../../src/FLServer/FLServerApp.cpp#L836) |
| `[Server]` | `death_penalty` | - | - | The key is tested and the answer discarded, as in retail; it has no effect in this decomp. (`name` and `description` are commented out in the file in `bin\` and are not read anywhere; the server name and description come from the start-up dialog.) | [L847](../../src/FLServer/FLServerApp.cpp#L847) |
| `[Resources]` | `DLL` | str (whole value) | none | Resource DLL loaded with `LoadLibraryA` and registered for string lookup (`AddResourceDll`). Repeated keys load several. | [L854](../../src/FLServer/FLServerApp.cpp#L854) |

The function returns whether a `Data path` was found; the start-up code does not use the result.

### Other start-up configuration that is not INI

* **Command line** ([FLServerCommandLineInfo.cpp:48](../../src/FLServer/FLServerCommandLineInfo.cpp#L48)). A switch introduced by `-` or `/`; the letter is case-insensitive. A value that is rejected is logged and ignored.

  | Switch | Argument | Effect (default) |
  |---|---|---|
  | `B` | optional path | Write a bandwidth log; without a path `FLServerBWLog-<unix time>.txt`. |
  | `P` | decimal port | Game port (default 14041, 0x36D9). Not range-checked. |
  | `L` | file name | Open a text log file (reports an error if it cannot be created). |
  | `S` | decimal level | Log level, accepted range 1..7 (default 4). |
  | `M` | decimal | Maximum lines kept in the console, 1..100000 (default 100000). |
  | `T` | decimal | Lines trimmed when the console is full, 1 .. `M`-1 (default 200). |
  | `H` | float | Server update rate in updates per second, accepted range 1..60; stored as the period `1/rate` (default period 0.05 s, i.e. 20 per second). |
  | `E` | one character | Add a log category. |
  | `X` | `+` (or none) / `-` | Unmask / mask FPU exceptions (default masked). |
  | `C` | none | Accept the saved server configuration without showing the start-up dialog. (Also falls through into the "unknown switch" message, as in retail.) |

* **`FLServer.cfg`** in the user-data directory is a **binary** file written by the start-up dialog (version 3; server name, description, password as wide strings, flags for new players / internet reporting / PvP, `MaxPlayers` int). Values: max players 1..128 (dialog default 16), server name up to 32 characters, description up to 128, password up to 16 ([ServerConfigDlg.cpp:63](../../src/FLServer/ServerConfigDlg.cpp#L63)). It is not an INI file.
* **`motd.dat`** in the user-data directory: UTF-16 text (at most 0x13FF characters) shown to players on login; read by the server thread ([FLServerApp.cpp:372](../../src/FLServer/FLServerApp.cpp#L372)).

---

## `freelancer.ini` as read by `Server.dll`

`IServerImpl::Startup` ([IServerImpl.cpp:126](../../src/Game/Server/IServerImpl.cpp#L126)) runs, in order, with the ini path it was given:

1. `DataConfig::Startup(iniPath)` - walks every `[Data]` key ([freelancer-ini.md](freelancer-ini.md)); if it fails the following steps are skipped and `Startup` returns false.
2. `Server_ReadWorldIni(iniPath)` - `[Freelancer] initial_world`.
3. `Server_LoadInitialDlls(iniPath)` - `[Initial SP DLLs]` / `[Initial MP DLLs]`.
4. Multiplayer only: `Server_LoadWorldState()` - reads the initial-world file named in step 2.

### `[Freelancer] initial_world`

Source: [IServerImpl.cpp:753](../../src/Game/Server/IServerImpl.cpp#L753).

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `initial_world` | str (whole value, up to 259 chars) | empty | File name of the initial world, relative to the data directory (`bin\freelancer.ini` uses `InitialWorld.ini`). The first occurrence wins; later ones are ignored. Used by `Server_LoadWorldState` (multiplayer start-up) and by the restart-file creation (see below). | [L760](../../src/Game/Server/IServerImpl.cpp#L760) |

### `[Initial SP DLLs]` and `[Initial MP DLLs]`

Source: [Dlls.cpp:319](../../src/Game/Server/Dlls.cpp#L319).

The section matching the running mode is used: `[Initial SP DLLs]` when `SinglePlayer()` is true, otherwise `[Initial MP DLLs]`. The other section is skipped. They list the **controller DLLs** (the mission/AI/population modules, all in `Content.dll` in the shipped configuration) in creation order.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `path` | str (whole value, up to 259 chars) | empty | Directory prepended to relative controller DLL names (`pub::DLLLoadLibrary`). Remains set for the whole session. | [L347](../../src/Game/Server/Dlls.cpp#L347) |
| `DLL` | `[0]` DLL file, `[1]` exported interface name, `[2]` priority | none | One controller per line; repeated keys create controllers in file order. `[0]` and `[1]` are copied with a 259-character limit, `[2]` with a 31-character limit. `[2]` is one of `HIGHEST` (0), `ABOVE_NORMAL` (1), `NORMAL` (2), `BELOW_NORMAL` (3), `LOWEST` (4), case-insensitive. **A missing or unknown priority keeps the priority of the previous `DLL` line** (HIGHEST/0 for the first line). The priority orders the controllers in the dispatch list. | [L355](../../src/Game/Server/Dlls.cpp#L355) |

Example (synthetic):

```ini
[Initial MP DLLs]
path = .
DLL = Content.dll, GameSupport, HIGHEST
DLL = Content.dll, SpaceSupport, NORMAL
DLL = Content.dll, SpacePop, LOWEST   ; priority tokens, comments after ';'
```

### `[Time]` and reputation in `InitialWorld.ini` / save files

Source: [IServerImpl.cpp:87](../../src/Game/Server/IServerImpl.cpp#L87), [:776](../../src/Game/Server/IServerImpl.cpp#L776).

`Server_LoadWorldState` (multiplayer) opens `<data directory>\<initial_world>`. `Server_LoadSinglePlayerState` (single player, after a character is selected) uses the open reader of the character save file. Both perform the same three steps:

1. Find the first `[Time]` section and take the first value line of it as the server clock base, whatever its key is called (`float` `[0]`; saved games write `seconds = <float>`; the default is 0 when there is no `[Time]` section).
2. `Reputation::LoadFeelings` reads the `[Group]` reputation data from the same reader ([saves-and-initial-world.md](saves-and-initial-world.md)).
3. The reader, still open, is passed to all controller DLLs as the `LOAD_GAME` message. Every controller reads its own sections from it ([missions.md](missions.md), [ai-and-encounters.md](ai-and-encounters.md), [saves-and-initial-world.md](saves-and-initial-world.md)).

A missing initial-world file is not reported at the open call.

---

## System and base files on the server

* `pub::BuildSystemReader` / `pub::BuildBaseReader` / `pub::System::EnumerateZones` only **open** the system file or base file for the calling controller DLL and hand the reader (or one reader per zone) to it; they read no key themselves ([PubMisc.cpp:576](../../src/Game/Server/PubMisc.cpp#L576), [:592](../../src/Game/Server/PubMisc.cpp#L592), [:376](../../src/Game/Server/Pub.cpp#L376)). The system file path is `universe.ini` `[system] file` made absolute against the universe directory (an unopenable file logs "missing System file"); the base file path is the data directory plus `[Base] file` (no message when it cannot be opened). See [systems-and-bases.md](systems-and-bases.md).
* **Multiplayer system load** (`CStarSystem::Load`, [StarSystem.cpp:146](../../src/Game/Server/Space/StarSystem.cpp#L146)): the system file is opened and every `[Object]` section is created as a solar via `CSolar::ReadObj` (keys in [archetypes-ships-solars-asteroids.md](archetypes-ships-solars-asteroids.md#system-file-object-sections-through-the-solar-archetypes-csolarreadobj)). In single player the server reuses the solars and asteroid fields the client already built and reads nothing from the system file.

### Asteroid fields on the server

`SrvAsteroidSystem::Load` ([SrvAsteroid.cpp:225](../../src/Game/Server/Space/SrvAsteroid.cpp#L225), multiplayer system load only) reads every `[Asteroids]` section of the system file:

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `file` | str (whole value, up to 255 chars) | empty | Asteroid-field file, relative to the data directory. | [L244](../../src/Game/Server/Space/SrvAsteroid.cpp#L244) |
| `zone` | str (whole value, up to 63 chars) | empty | Nickname of the zone the field fills. | [L252](../../src/Game/Server/Space/SrvAsteroid.cpp#L252) |

If either value is empty the section is silently skipped. A field whose zone does not exist in the system is left out with an error in the log.

`SrvAsteroidField::Load` ([SrvAsteroid.cpp:348](../../src/Game/Server/Space/SrvAsteroid.cpp#L348)) then opens the field file and makes a first pass over its `[Field]` section(s), reading these keys as **integers** (the number is parsed as a float and truncated, so `0.5` becomes 0):

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `cube_size` | int | 250 (or the field's current size) | Edge length of a grid cube. | [L364](../../src/Game/Server/Space/SrvAsteroid.cpp#L364) |
| `fill_dist` | int | 0 | Distance around the player within which cubes are populated. (The value of the file is always applied, so an absent key gives 0.) | [L366](../../src/Game/Server/Space/SrvAsteroid.cpp#L366) |
| `empty_cube_frequency` | int | 0 | Share of empty cubes; truncated to an integer on the server. | [L368](../../src/Game/Server/Space/SrvAsteroid.cpp#L368) |

and then re-reads the file from the start with `AsteroidField::Load` for the `[Cube]`, `[Exclusion Zones]` and `[LootableZone]` sections ([archetypes-ships-solars-asteroids.md](archetypes-ships-solars-asteroids.md#asteroid-field-files-asteroidfieldload)).

---

## Fuse files

The repeated `[Data] fuses` keys (`bin\freelancer.ini`: `fx\fuse.ini` and `fx\fuse_*.ini`) are queued by `DataConfig` and loaded by `ServerFuseDB::LoadFile` in list order ([ServerFuse.cpp:1116](../../src/Game/Server/ServerFuse.cpp#L1116)); the client loads the same files with its own reader ([client-world-fx-effects.md](client-world-fx-effects.md)). Fuses are referenced by nickname from the `fuse` keys of ship/solar archetypes and collision groups ([archetypes-ships-solars-asteroids.md](archetypes-ships-solars-asteroids.md)).

**Structure.** A file is a series of `[fuse]` sections each followed by *action* sections, until the next `[fuse]` ([CServerFuse::Read, L80](../../src/Game/Server/ServerFuse.cpp#L80)). Headers other than `fuse` that appear outside a fuse are skipped. The fuse is stored under its `name`; if a fuse with the same name was already loaded the later one is discarded (first wins). An action section whose header is not in the list below is ignored. Actions are ordered by their trigger time `at_t`.

### `[fuse]`

Source: [Fuse.cpp:261](../../src/Game/Common/Archetypes/Fuse.cpp#L261).

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `name` | id (whole value) | 0 | Fuse nickname. | [L271](../../src/Game/Common/Archetypes/Fuse.cpp#L271) |
| `lifetime` | float | -1.0 | Duration of the fuse in seconds; the burn position advances by `dt / lifetime`. Not validated (a value of 0 or less is used as is). | [L273](../../src/Game/Common/Archetypes/Fuse.cpp#L273) |
| `death_fuse` | bool | false | The fuse is a death fuse. | [L275](../../src/Game/Common/Archetypes/Fuse.cpp#L275) |

### Keys of every action section

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `at_t` | float `[0]`, optional float `[1]` | -1.0 (unset) | Trigger position along the fuse timeline (0..1 of the lifetime). With a second value the position is a **random** value between the two, picked when the fuse ignites. | [Fuse.cpp:184](../../src/Game/Common/Archetypes/Fuse.cpp#L184) |

### Action sections

Each section reads `at_t` plus the keys below; unknown keys are ignored. Names are case-insensitive unless a comparison is called out as case-sensitive.

| Section | Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `[ignite_fuse]` | `fuse` | id (whole value) | 0 | Fuse to light. | [L210](../../src/Game/Server/ServerFuse.cpp#L210) |
| | `fuse_t` | float | 0.0 | Start position given to the lit fuse. | [L212](../../src/Game/Server/ServerFuse.cpp#L212) |
| `[destroy_root]` | - | - | - | No own keys; destroys the object. | [L266](../../src/Game/Server/ServerFuse.cpp#L266) |
| `[damage_root]` | `damage_type` | `absolute` or other | can kill | `absolute` (case-insensitive) means the damage cannot kill the object; any other text means it can. | [L306](../../src/Game/Server/ServerFuse.cpp#L306) |
| | `hitpoints` | int | 0 | Hit points removed. | [L314](../../src/Game/Server/ServerFuse.cpp#L314) |
| `[destroy_group]` | `group_name` | cstr | empty | Collision-group name (`obj` of a `[CollisionGroup]`); the text `random` (case-insensitive) picks a random living group. | [L368](../../src/Game/Server/ServerFuse.cpp#L368) |
| | `fate` | `debris` \| `disappear` | 0 | Case-sensitive, at most 31 chars. `debris` = 2, `disappear` = 3; any other value leaves 0. | [L372](../../src/Game/Server/ServerFuse.cpp#L372) |
| `[damage_group]` | `group_name` | cstr | empty | As above (no `random` handling). | [L475](../../src/Game/Server/ServerFuse.cpp#L475) |
| | `damage_type` | `absolute` or other | can kill | `absolute` (case-sensitive here) = cannot kill. | [L479](../../src/Game/Server/ServerFuse.cpp#L479) |
| | `hitpoints` | int | 0 | Hit points removed. | [L489](../../src/Game/Server/ServerFuse.cpp#L489) |
| `[destroy_hp_attachment]` | `hardpoint` | cstr | empty | Hardpoint whose attachment is destroyed; `random` (case-insensitive) picks one. | [L546](../../src/Game/Server/ServerFuse.cpp#L546) |
| | `fate` | `debris` \| `disappear` \| `loot` | 0 | Case-sensitive: `debris` = 2, `disappear` = 3, `loot` = 5; others leave 0. | [L550](../../src/Game/Server/ServerFuse.cpp#L550) |
| `[damage_hp_attachment]` | `hardpoint` | cstr | empty | Hardpoint whose attachment is damaged. | [L661](../../src/Game/Server/ServerFuse.cpp#L661) |
| | `damage_type` | `absolute` or other | can kill | `absolute` (case-sensitive) = cannot kill. | [L665](../../src/Game/Server/ServerFuse.cpp#L665) |
| | `hitpoints` | int | 0 | Hit points removed. | [L675](../../src/Game/Server/ServerFuse.cpp#L675) |
| `[impulse]` | `hardpoint` | cstr | empty | Hardpoint the impulse is applied at. | [L736](../../src/Game/Server/ServerFuse.cpp#L736) |
| | `force` | float | 0.0 | Impulse magnitude. | [L740](../../src/Game/Server/ServerFuse.cpp#L740) |
| | `radius` | float | 0.0 | Radius of effect. | [L744](../../src/Game/Server/ServerFuse.cpp#L744) |
| | `damage` | float | 0.0 | Damage dealt. | [L748](../../src/Game/Server/ServerFuse.cpp#L748) |
| | `pos_offset` | float x3 | 0, 0, 0 | Offset from the hardpoint. | [L752](../../src/Game/Server/ServerFuse.cpp#L752) |
| `[tumble]` | `ang_drag_scale` | float | 1.0 | Scale of angular drag while tumbling. | [L860](../../src/Game/Server/ServerFuse.cpp#L860) |
| | `turn_throttle_x`, `_y`, `_z` | float `[0]` low, float `[1]` high | 0..1 | Random range of the turn input on that axis. | [L864](../../src/Game/Server/ServerFuse.cpp#L864), [L869](../../src/Game/Server/ServerFuse.cpp#L869), [L874](../../src/Game/Server/ServerFuse.cpp#L874) |
| | `throttle` | float `[0]` low, float `[1]` high | 0, 0 | Random range of the throttle. | [L879](../../src/Game/Server/ServerFuse.cpp#L879) |
| | `engine_kill` | bool | false | Engine is disabled. | [L884](../../src/Game/Server/ServerFuse.cpp#L884) |
| `[make_invincible]` | `turn_on` | bool | true | Switch invincibility on or off. | [L996](../../src/Game/Server/ServerFuse.cpp#L996) |
| `[dump_cargo]` | `origin_hardpoint` | cstr (`[0]`) | empty | Hardpoint cargo is ejected from. | [L1050](../../src/Game/Server/ServerFuse.cpp#L1050) |

(The `Tumble` clone of an action keeps the constructor's turn-throttle ranges; this only matters to code that copies fuses.)

---

## Character save files (`.fl`) and templates

Character saves, `Restart.fl`, `AutoSave.fl`, the new-character templates (`NewCharacter.fl`, `MPNewCharacter.fl`) and `NewPlayer.fl` are INI **text** parsed by `Server.dll` with `INIReader::OpenMemory` (`FLS1` XOR-scrambled or plain text; `FLSG` rejected; BINI not recognised).

The canonical `[Player]` key table, container scrambling details, and template placeholder table live in [saves-and-initial-world.md](saves-and-initial-world.md). Server-side notes:

- **Locations.** Character saves live at `<hash>.fl` under `<user data>\Accts[\MultiPlayer]\<account directory>` alongside `Restart.fl` and `AutoSave.fl`; templates (`NewCharacter.fl`, `MPNewCharacter.fl`, `NewPlayer.fl`) are read beside the executable (`bin\`).
- **Reading `[Player]`.** `PlayerData::LoadSaveRecord` ([CharacterFile.cpp:334](../../src/Game/Server/CharacterFile.cpp#L334)) reads only `[Player]` sections (passing the reader on to controllers via `PLAYER_LOAD`); `PlayerDB::ReadCharacterName` ([PlayerDB.cpp:1186](../../src/Game/Server/PlayerDB.cpp#L1186)) scans only `name` from the first `[Player]` section to populate the character list.
- **New-character templates.** `PlayerData::CreateNewCharacter` ([CharacterFile.cpp:1671](../../src/Game/Server/CharacterFile.cpp#L1671)) fills placeholders from `[Data] NewCharDB` ([world-data.md](world-data.md)). Only when **all four** choices (faction, package, home base, pilot) are missing is no file created; an unreadable or `FLSG` template writes an empty file. `PlayerDB::CreateRestartFile` ([PlayerDB.cpp:1331](../../src/Game/Server/PlayerDB.cpp#L1331)) copies `NewPlayer.fl` to `Restart.fl` and appends the initial-world file.
