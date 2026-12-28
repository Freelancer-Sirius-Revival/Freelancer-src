# FLServer.exe and Server.dll configuration

This page documents the startup settings that `FLServer.exe` reads and the world data, controllers and characters that `Server.dll` reads. Single player runs the same `Server.dll` inside the client. The settings that the decomp adds are in [decomp_extended.ini](decomp_extended.md); FLServer loads [FLHook](../../plugins/flhook/README.md) by default. See [DACOM settings](engine-dacom.md), the [shared data file list](freelancer-ini.md) and [INI parsing rules](parsers.md) for settings shared with other modules.

`ServerControl.SetINIPath(<path of FLServer.exe>)` looks for `freelancer.ini` and `SrvLocal-freelancer.ini` beside `FLServer.exe` ([ServerControl.cpp](../../src/FLServer/ServerControl.cpp)). `DALib::Startup` ([FLServerApp.cpp](../../src/FLServer/FLServerApp.cpp)) loads [`DACOMsrv.ini`](engine-dacom.md#13-dacomsrvini-server) from the working directory; if DACOM fails to initialise, the server does not start. `Server.dll` receives the `freelancer.ini` path from the host in `StartupInfo::INIPath` ([IServerImpl.cpp](../../src/Game/Server/IServerImpl.cpp)). In single player, the client supplies the path to its own `freelancer.ini`.

---

## `freelancer.ini` as read by `FLServer.exe`

`CFLServerApp::ReadFreelancerINI` in [FLServerApp.cpp](../../src/FLServer/FLServerApp.cpp) reads `[Freelancer] Data path` and `AppGUID`, `[ListServer]` and `[Resources]`. It reads `freelancer.ini` first and then `SrvLocal-freelancer.ini` (skipped if missing), so the second file overrides the first. The page of [freelancer.ini](freelancer-ini.md) describes the keys and their defaults on the server.

### Other startup configuration that is not INI

* **Command line** ([FLServerCommandLineInfo.cpp](../../src/FLServer/FLServerCommandLineInfo.cpp)). Start each switch with `-` or `/`. Letters are case-insensitive. The server logs and ignores invalid values.

  | Switch | Argument | Effect (default) |
  |---|---|---|
  | `B` | optional path | Write a bandwidth log; without a path `FLServerBWLog-<unix time>.txt`. |
  | `P` | decimal port | Game port. Not range-checked. Without the switch DirectPlay chooses the port, normally 2302. |
  | `L` | file name | Write the console to this text file as well. There is no error message if the file cannot be created. |
  | `S` | decimal level | Log level, accepted range 1..7 (default 4). |
  | `M` | decimal | Maximum lines kept in the console, 1..100000 (default 100000). |
  | `T` | decimal | Lines trimmed when the console is full, 1 .. `M`-1 (default 200). |
  | `H` | float | No effect. The server only checks that the number is in the range 1..60. It always runs at most 30 updates per second. |
  | `E` | one character | Add a log category. |
  | `X` | `+` (or none) / `-` | Unmask / mask FPU exceptions (default masked). |
  | `C` | none | Accept the saved server configuration without waiting in the startup dialog. |

* **`FLServer.cfg`** in the user-data directory is a **binary** file written by the startup dialog (version 3; server name, description, password as wide strings, flags for new players / internet reporting / PvP, `MaxPlayers` int). Values: max players 1..128 (dialog default 16), server name up to 32 characters, description up to 128, password up to 16 ([ServerConfigDlg.cpp](../../src/FLServer/ServerConfigDlg.cpp)). It is not an INI file.
* **`motd.dat`** in the user-data directory: UTF-16 text (at most 0x13FF characters) shown to players on login, set in the server window with the command for the server news, which takes at most 2,559 characters ([GA-283](../retail_bugs_fixed.md#ga-283)).

---

## `freelancer.ini` as read by `Server.dll`

`IServerImpl::Startup` ([IServerImpl.cpp](../../src/Game/Server/IServerImpl.cpp)) runs, in order, with the ini path it was given:

1. `DataConfig::Startup(iniPath)` - reads every `[Data]` key ([freelancer-ini.md](freelancer-ini.md)); if it fails the following steps are skipped and `Startup` returns false.
2. `ReadWorldINI(iniPath)` - [`[Freelancer] initial_world`](freelancer-ini.md#freelancer).
3. `Server_LoadInitialDlls(iniPath)` - [`[Initial SP DLLs]`](freelancer-ini.md#initial-sp-dlls-and-initial-mp-dlls) in single player, `[Initial MP DLLs]` in multiplayer.
4. Multiplayer only: `LoadWorldState()` - reads the initial-world file named in step 2.

### `[Time]` and reputation in `InitialWorld.ini` / save files

`LoadWorldState` (multiplayer) opens `<data directory>\<initial_world>`. `Server_LoadSinglePlayerState` (single player, after a character is selected) uses the open reader of the character save file. Both perform the same three steps:

1. Use the first value in `[Time]` as the server clock in seconds, regardless of the key name. Saves use `seconds = <float>`. If the section is absent the clock starts at 0.
2. `Reputation::LoadFeelings` reads the `[Group]` reputation data from the same reader ([saves-and-initial-world.md](saves-and-initial-world.md)).
3. The reader, still open, is passed to all controller DLLs as the `LOAD_GAME` message. Every controller reads its own sections from it ([missions.md](missions.md), [ai-and-encounters.md](ai-and-encounters.md), [saves-and-initial-world.md](saves-and-initial-world.md)).

A missing initial-world file is not reported at the open call.

---

## System and base files on the server

* `pub::BuildSystemReader` / `pub::BuildBaseReader` / `pub::System::EnumerateZones` only **open** the system file or base file for the calling controller DLL and pass the reader (or one reader per zone) to it; they read no key themselves ([PubMisc.cpp](../../src/Game/Server/PubMisc.cpp), [Pub.cpp](../../src/Game/Server/Pub.cpp)). The system file path is `universe.ini` `[system] file` made absolute against the universe directory (an unopenable file logs "missing System file"); the base file path is the data directory plus `[Base] file` (no message when it cannot be opened). See [systems-and-bases.md](systems-and-bases.md).
* **Multiplayer system load** (`CStarSystem::Load`, [StarSystem.cpp](../../src/Game/Server/Space/StarSystem.cpp)): the system file is opened and every `[Object]` section is created as a solar via `CSolar::ReadObj` ([keys](world-data.md#25-object)). This happens for all systems at the server's start, or with [`[Server] preload_systems = false`](decomp_extended.md) when the first player enters the system. In single player the server reuses the solars and asteroid fields the client already built and reads nothing from the system file.

### Asteroid fields on the server

`SrvAsteroidSystem::Load` ([SrvAsteroid.cpp](../../src/Game/Server/Space/SrvAsteroid.cpp), multiplayer system load only) reads every `[Asteroids]` section of the system file:

| Key | Type | Default | Meaning |
|---|---|---|---|
| `file` | str (whole value, up to 255 chars) | empty | Asteroid-field file, relative to the data directory. |
| `zone` | str (whole value, up to 63 chars) | empty | Nickname of the zone that the field fills. |

The server skips sections missing either value without a message. If `zone` names a zone outside this system or one that does not exist, the server logs an error and skips the field. If `file` cannot be opened, the server logs an error and the field has no asteroids.

[`SrvAsteroidField::Load`](../../src/Game/Server/Space/SrvAsteroid.cpp) truncates `cube_size` and `fill_dist` to integers. The original server also truncates `empty_cube_frequency`, so `0.5` becomes 0. The decomp [preserves the fraction](../retail_bugs_fixed.md#ga-074) so the server and client agree on which cubes are empty (GA-074).

| Key | Type | Default | Meaning |
|---|---|---|---|
| `cube_size` | int | 250 (or the field's current size) | Edge length of a grid cube. |
| `fill_dist` | int | 0 | Distance around a player within which cubes are filled with asteroids. |
| `empty_cube_frequency` | float | 0 | Fraction of cubes left empty. |

`AsteroidField::Load` reads the file again for `[Cube]`, `[Exclusion Zones]` and `[LootableZone]` ([archetypes-ships-solars-asteroids.md](archetypes-ships-solars-asteroids.md#asteroid-field-files-asteroidfieldload)).

---

## Fuse files

`ServerFuseDB::LoadFile` in [ServerFuse.cpp](../../src/Game/Server/ServerFuse.cpp) reads the files of the `[Data] fuses` keys. See [fuses](client-world-fx-effects.md#5-fuses-data-fuses) for the actions of client and server.

---

## Character save files (`.fl`) and templates

Character saves, `Restart.fl`, `AutoSave.fl`, the new-character templates (`NewCharacter.fl`, `MPNewCharacter.fl`) and `NewPlayer.fl` are INI **text** parsed by `Server.dll` with `INIReader::OpenMemory` (`FLS1` XOR-scrambled or plain text; `FLSG` rejected; BINI not recognised).

See [save files and templates](saves-and-initial-world.md) for the `[Player]` keys, file encoding and template placeholders, and [Saved games and character files](../architecture/saves-and-character-files.md) for the moments of a save and for editing a file.

- **Locations.** The server stores character saves under `<user data>\Accts[\MultiPlayer]\<account directory>`. Single player also stores the restart file and autosave there. Templates are in the directory of the executable. See [save locations and overrides](saves-and-initial-world.md).
- **Reading `[Player]`.** `PlayerData::ReadCharacterFile` ([CharacterFile.cpp](../../src/Game/Server/CharacterFile.cpp)) reads only `[Player]` sections; `PlayerDB::ReadCharacterName` ([PlayerDB.cpp](../../src/Game/Server/PlayerDB.cpp)) scans only `name` from the first `[Player]` section to populate the character list.
- **New-character templates.** `PlayerData::CreateNewCharacter` fills placeholders from `[Data] NewCharDB` ([world-data.md](world-data.md)). If all four lookups fail (faction, package, home base and pilot), the server creates no file. If only some fail, or the template is unreadable or `FLSG`, it leaves an empty file. `PlayerDB::CreateRestartFile` copies `NewPlayer.fl` to `Restart.fl` and appends the initial-world file. If either cannot be read, there is no `Restart.fl`.
