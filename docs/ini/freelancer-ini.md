# freelancer.ini

`freelancer.ini` sets the data folder, resource DLLs, server connections and log channels. Its `[Data]` section lists the game files to load at startup, in load order.

**File locations**

- The client always reads `Freelancer.ini` from the working directory and gives the path to the in-process server of single player.
- The dedicated server reads `freelancer.ini` and `SrvLocal-freelancer.ini` beside `FLServer.exe` using the same reader.
- Edit `bin\freelancer.ini` in this repository. Debug and ASan builds copy it to their output folders.

See [INI parsing](parsers.md) for the text format.

## Section readers

| Section | Read by | Notes |
|---|---|---|
| `[Freelancer]` | client `DisplaySettings::LoadStartupConfig` ([Config.cpp](../../src/Freelancer/Client/Core/Config.cpp)) and `CLoginMgr::LoadConfig` ([LoginMgr.cpp](../../src/Freelancer/Client/Network/LoginMgr.cpp)), FLServer `CFLServerApp::ReadFreelancerINI` ([FLServerApp.cpp](../../src/FLServer/FLServerApp.cpp)), server `Server_ReadWorldIni` ([IServerImpl.cpp](../../src/Game/Server/IServerImpl.cpp)) | see the column "Read by" below |
| `[Startup]` | client `DisplaySettings::LoadStartupConfig` | intro movies |
| `[ListServer]` | client `CLoginMgr::LoadConfig`, FLServer `ReadFreelancerINI` | list server address |
| `[Login]` | client `CLoginMgr::LoadConfig` | optional auto-login values |
| `[Server]` | none | no key has an effect |
| `[Initial SP DLLs]` / `[Initial MP DLLs]` | server `Server_LoadInitialDlls` ([Dlls.cpp](../../src/Game/Server/Dlls.cpp)) | controllers to start |
| `[Resources]` | client `LoadClientINIData` ([DataConfigProgress.cpp](../../src/Freelancer/Client/Core/DataConfigProgress.cpp)), FLServer `ReadFreelancerINI` | resource DLLs |
| `[Data]` | client and server `DataConfig::Startup` ([DataConfig.cpp](../../src/Game/Common/Core/DataConfig.cpp)), client `LoadClientINIData` and `DisplaySettings::LoadStartupConfig` | all other INI files |
| `[Error]` | client `ErrorHandler::Activate` ([ErrorHandler.cpp](../../src/Game/Common/Core/ErrorHandler.cpp)) | log channels |
| `[Developer]` | client `ClientAllowsMultipleInstances` ([Main.cpp](../../src/Freelancer/Client/Core/Main.cpp)) and `LoadDeveloperSwitches` ([DeveloperSwitches.cpp](../../src/Freelancer/Client/Core/DeveloperSwitches.cpp)), Content `ContentMissionsCannotFail` ([Developer.cpp](../../src/Game/Content/Core/Developer.cpp)), FLServer `ReadServerTrafficPanesSwitch` ([MainFrame.cpp](../../src/FLServer/MainFrame.cpp)) | decomp-only switches, see [developer_switches.md](../developer_switches.md) |

The client reads the file at least three times: `DisplaySettings::LoadStartupConfig`, `CLoginMgr::LoadConfig`, then `LoadClientINIData` during engine initialisation. `FLServer.exe` reads its keys from `freelancer.ini` first and then from `SrvLocal-freelancer.ini`, so the second file overrides the first.

Sections not listed here (for example the commented-out `[;Display]` block of the original file) are not read from `freelancer.ini`. The client reads display options from `PerfOptions.ini` (see [client-ui-config.md](client-ui-config.md)).

## `[Freelancer]`

| Key | Read by | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `data path` | client, FLServer | path (directory) | client `..\Data`; FLServer none | Root folder of the game data, up to 259 characters on the client. A relative path starts at the working directory of the process. Without the key FLServer sets up no data file system. |
| `local_server` | client | string (up to 31 characters) | `Server.dll` | DLL that implements the in-process (single-player) server; the file in `bin\` uses `rpclocal.dll`. A wrong name fails when the module is loaded. Multiplayer always loads `remoteserver.dll`. |
| `initial_world` | server | path (relative to Data path, up to 259 characters) | empty | World description file (normally `InitialWorld.ini`, see [saves-and-initial-world.md](saves-and-initial-world.md)). **The first occurrence wins.** Used at server startup in multiplayer and when the server creates the restart file. |
| `AppGUID` | client, FLServer | `{GUID}` | client none; FLServer all zero | Application GUID of a DirectPlay connection, parsed with `ParseGUID`. FLServer names it in its connection to the list server, so it must match the GUID of the session that the list server hosts (stock `{A690F026-26F0-4E57-ACA0-ECF868E48D21}`). The client applies it, if present, to its game connection only and connects to the list server with the stock GUID. |

## `[Developer]`

Decomp-only section. How to enable the keys, which process reads each key and when, and the log lines: [developer switches](../developer_switches.md).

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `allow_multiple_instances` | bool (`true`/`false`/`1`/`0`) | `false` | Client only. `true` lets several clients run on one machine. With the key absent or false a second client exits with code 1. Read time and the original single-instance mutex: [developer switches](../developer_switches.md#keys). See also [deviations.md](../deviations.md). |
| `nav_map_teleport` | bool | `false` | Client. The nav map shows a TELEPORT button that arms one click on the system map; the click moves the ship (in multiplayer through the server, for administrator accounts only). |
| `nav_map_zone_outlines` | bool | `false` | Client. Red outlines of all zones on the system map. |
| `run_when_inactive` | bool | `false` | Client. A windowed single-player game keeps running while its window is inactive. |
| `menu_layout_frames` | bool | `false` | Client. Red frames round the elements of the `PAGE_*` menu screens. |
| `option` | `<name>, <int>` (repeated) | none | Client. Sets the value of an entry of the developer option table. |
| `missions_cannot_fail` | bool | `false` | Content.dll (the server side of the process). Ignores requests to mark story missions as failed. |
| `server_traffic_panes` | bool | `false` | FLServer.exe only. Five traffic panes in the status bar of the server window (traffic, connects, throughput, packets out, packets in). |

## `[Startup]`

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `movie_file` | path (repeated) | none | Intro movies, played in order at engine start when `[Startup] play_movies` of [decomp_extended.ini](decomp_extended.md) is on (default off). Only the **first three** occurrences in the file count. The path is joined as `<data path>\<value>`. |

## `[ListServer]`

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `hostname` | string | client `FLListServer2`; server `localhost` | Host name or IP of the list server ("GUN") that multiplayer servers report to and clients query. Both programs pass it to the list server library [`gundll.dll`](../re/list_server_protocol.md#gundlldll-in-the-game), which does not authenticate the list server, so a replacement list server on the same port needs only this key changed. |
| `port` | int | client `28810` (0x708a); server `39304` (0x9988) | List-server port (UDP, DirectPlay 8). The fraction is dropped. Not range-checked; the library uses the low 16 bits. |

## `[Login]`

Optional; absent from the shipped files.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `name` | wide string | `SinglePlayer` | Account name for the login manager. |
| `pwd` | wide string | empty | Account password, stored as plain text in the file. |
| `char` | wide string | empty | Character name to select. |

## `[Server]`

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `death_penalty` | int | n/a | No effect, in the original too. The comment in the file describes it as a percentage of cargo lost on death in multiplayer. |
| `name`, `description` | string | n/a | Commented out in the file in `bin\` and not read. Set them in the startup dialog of `FLServer.exe`. |

## `[Initial SP DLLs]` and `[Initial MP DLLs]`

The server reads the section that matches the current mode (single-player or multiplayer); the other is skipped. Each `DLL` line creates one *controller*: a plug-in object that receives server messages. All the shipped entries point into `Content.dll`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `path` | path (directory) | empty | Directory prepended to relative DLL names (`.` in the file in `bin\`). Kept for the rest of the session. |
| `DLL` | `[dll file, instance name, priority]` (repeated) | none | One controller per line: the DLL to load, the name passed to its `CreateInstance`, and its priority. `Content.dll` recognises 23 instance names; the shipped `StoryLauncher`, `GameSupport`, `SpaceSupport`, `BaseSupport`, `SpacePop` and `BasePop` are among them, while `AISandbox` and `TestAutomation` are not, so those two lines create nothing (the half-created controller is removed and no error is raised). |
| priority (third value of `DLL`) | enum | the previous line's, at first `HIGHEST` | `HIGHEST`=0, `ABOVE_NORMAL`=1, `NORMAL`=2, `BELOW_NORMAL`=3, `LOWEST`=4, compared case-insensitively. An unknown or empty word keeps the priority of the **previous** `DLL` line. Controllers are kept sorted by this number, lowest first. |

## `[Resources]`

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `DLL` | string (repeated) | none | Resource DLL loaded with `LoadLibrary` (string tables, infocards). The order defines the resource-module index the game uses to look up string IDs, so reordering the lines changes which DLL a string ID resolves to. A DLL that does not load keeps its index; the client logs an error. |

## `[Error]`

At startup the client reads the channels to which `g_Fdump` writes its messages. FLServer does not read the section.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `log` | `[where, kind, severity]` (repeated) | none | One output channel per line. |

* **where**: `$Text` for debugger output, `$Window` for a message box (both case-insensitive), or the name of a log file. The file is emptied at each start; if it cannot be opened the channel is dropped. At most 127 characters.
* **kind**: only messages of this kind, a number or a character such as `'c'`. The default -1 takes all kinds. The kinds in the comment of the file in `bin\` (`R` render, `n` network, `w` warning, `i` instance creation, `r` reputation, `a` archetypes, `c` controllers, `m` missions, `s` second thread, `f` file I/O, `e` explosion/fuse, `d` damage, `A` reload console) are those of the calls that write the messages; the reader does not check them.
* **severity**: messages with a higher number are dropped; default 100. 0 fatal, 1 error, 2 warning, 3 notice, 4 and above trace.

In this example the message box shows only errors, the file receives all messages.

```ini
[Error]
log = messages.log, -1
log = $Window, -1, 1
```

The client also writes `FLSpew.txt` in the user's local data folder (all kinds, severity 7). The [`[Log]` keys](decomp_extended.md#log) of `decomp_extended.ini` set whether it writes this file, its name, timestamps and the collapsing of repeated messages. They do not change the channels of `[Error]`.

## `[Data]`

**List files in load order.** The client and server must load archetype tables in the same order to assign matching IDs. Place `solar` before `universe`, and list `effects = fx\effect_types.ini` and `beam_effects.ini` before other effect files.

Each key specifies a path relative to the data folder except `bases`, which marks when to load base files. Unknown keys are skipped without a message. A repeated key loads another file.

1. `DataConfig::Startup` ([DataConfig.cpp](../../src/Game/Common/Core/DataConfig.cpp)) runs on **both** client and server. It reads the keys marked *both* below. See [world data](world-data.md#1-data-dispatcher-dataconfig).
2. The client then runs `LoadClientINIData` ([DataConfigProgress.cpp](../../src/Freelancer/Client/Core/DataConfigProgress.cpp)) for the keys marked *client*. `gate_tunnels` and `jump_effect` are read earlier by `DisplaySettings::LoadStartupConfig` and loaded by their own modules later.

A file of `equipment`, `solar`, `ships`, `asteroids`, `explosions` or `loadouts` without new definitions logs a warning.

| Key | Count in `bin\freelancer.ini` | Side | Contents | Loader | Documented in |
|---|---|---|---|---|---|
| `solar` | 1 | both | Solar-object archetypes (planets, stations, gates, ...) | `Archetype::LoadSolar` | [archetypes-ships-solars-asteroids.md](archetypes-ships-solars-asteroids.md) |
| `universe` | 1 | both | `universe.ini`: the list of star systems and bases and the files that describe them | `Universe::Startup` | [world-data.md](world-data.md) |
| `constants` | 1 | both | Global gameplay constants | `ReadConstants` | [goods-loadouts-constants.md](goods-loadouts-constants.md) |
| `equipment` | 7 | both | Equipment archetypes (lights, engines, weapons, shields, tractors and so on); every file may contain any equipment section kind. | `Archetype::LoadEquipment` | [archetypes-and-equipment.md](archetypes-and-equipment.md) |
| `ships` | 2 | both | Ship archetypes (`shiparch.ini`, `rtc_shiparch.ini`) | `Archetype::LoadShips` | [archetypes-ships-solars-asteroids.md](archetypes-ships-solars-asteroids.md) |
| `asteroids` | 1 | both | Asteroid archetypes (`solar\asteroidarch.ini`) | `Archetype::LoadAsteroids` | [archetypes-ships-solars-asteroids.md](archetypes-ships-solars-asteroids.md) |
| `explosions` | 1 | both | Explosion and debris archetypes (`fx\explosions.ini`) | `Archetype::LoadSimples` | [archetypes-and-equipment.md](archetypes-and-equipment.md) |
| `loadouts` | 4 | both | Default ship and solar loadouts | `Loadout::Load` | [goods-loadouts-constants.md](goods-loadouts-constants.md) |
| `bodyparts` | 1 | both | Character body-part definitions | `LoadBodypartDescriptions` | [world-data.md](world-data.md) |
| `costumes` | 1 | both | Character costume definitions | `LoadCostumeDescriptions` | [world-data.md](world-data.md) |
| `bases` | 1, **no value** | both | Loads the base files listed in `universe.ini` at this point. | `BaseDataListLoad` | [world-data.md](world-data.md) |
| `goods` | 5 | both | Trade goods and prices (commodities, equipment, ships) | `GoodListLoad` | [goods-loadouts-constants.md](goods-loadouts-constants.md) |
| `markets` | 3 | both | What each base sells (misc, ships, commodities) | `BaseDataListLoadMarketData` | [world-data.md](world-data.md) |
| `PetalDB` | 1 | both | Petal (interface) database | `PetalDBLoad` | [world-data.md](world-data.md) |
| `Groups` | 1 | both | Faction groups and their reputation matrix: points at `InitialWorld.ini` (the same file as `initial_world`) | `Reputation::Startup` | [saves-and-initial-world.md](saves-and-initial-world.md) |
| `fuses` | 16 | both | Fuse definitions (scripted effect sequences); queued here, parsed later by the server and client fuse databases | `FuseDB::AddFuseINIFile` | [client-world-fx-effects.md](client-world-fx-effects.md#5-fuses-data-fuses) |
| `WeaponModDB` | 1 | both | Weapon-modifier table | `WeaponModDBLoad` | [world-data.md](world-data.md) |
| `NewCharDB` | 1 | both | New-character table: factions, packages and pilots offered at character creation | `NewChar::CDatabase::Load` | [world-data.md](world-data.md) |
| `RtcSlider` | 1 (spelled `rtcslider`) | both | Slider table for real-time-cutscene scripts | `RtcSlider::Load` | [world-data.md](world-data.md) |
| `decomp_extended` | 0 (a commented-out line) | both | Decomp-only, optional: names the settings file to read in place of `decomp_extended.ini`; `none` or an empty value reads none. Read once at start, before every other `[Data]` entry; the last such line counts | `DecompExtended::LoadAtStart` | [decomp_extended.md](decomp_extended.md) |
| `fonts` | 1 | client | Font definitions | `LoadFonts` | [client-ui-config.md](client-ui-config.md) |
| `rich_fonts` | 1 | client | Rich-text font definitions | `LoadRichFontsFromINI` | [client-ui-config.md](client-ui-config.md) |
| `sounds` | 7 | client | Sound archetype tables (ambience, sfx, engines, interface, music, story, gameflow) | `LoadClientSoundArchINI` | [client-audio-misc.md](client-audio-misc.md) |
| `voices` | 18 | client | Voice profiles and dialogue line tables | `LoadClientVoicesINI` | [client-audio-misc.md](client-audio-misc.md) |
| `effects` | 12 | client | Visual-effect type tables and effect libraries; `effect_types.ini` and `beam_effects.ini` first | `EffectArchLoadINI` | [client-world-fx-effects.md](client-world-fx-effects.md) |
| `effect_shapes` | 1 | client | Texture-shape table for effects; queued and parsed at the end of engine startup | `AddEffectShapesFile` | [client-audio-misc.md](client-audio-misc.md) |
| `debris` | 1 | client | Debris archetypes: normally the same file as `explosions` | `LoadDebrisArchFile` | [client-audio-misc.md](client-audio-misc.md) |
| `intro` | 1 | client | Intro screen configuration (`[Images]` section) | `LoadIntroConfigFromINI` | [client-ui-config.md](client-ui-config.md) |
| `HUD` | 1 | client | HUD element list; the path is stored and the elements are built later | `SetHUDINIPath` | [client-ui-config-windows.md](client-ui-config-windows.md) |
| `igraph` | 1 | client | Named keyframe curves (`[IGraph]` sections) that light sources refer to by nickname | `GraphLibraryLoad` | [client-audio-misc.md](client-audio-misc.md) |
| `gate_tunnels` | 1 | client | Jump-gate tunnel effect parameters | `CGateTunnel::LoadINI` | [client-world-fx-effects.md](client-world-fx-effects.md) |
| `jump_effect` | 1 | client | Jump effect parameters | `JumpEffectINILoad` | [client-world-fx-effects.md](client-world-fx-effects.md) |

The client passes an object factory to `DataConfig::Startup`, so the archetype files marked *both* produce client-side subclasses with extra per-record keys (read through `Read`); the server passes none. See [client-world-fx-archetypes.md](client-world-fx-archetypes.md).

### Keys in the original file that the decomp ignores

The decomp ignores three original `[Data]` keys, `fonts_dir` (font directory), `concave` (`concave.ini`) and `stars`. The client loads `solar\StarArch.ini` by its fixed path when preparing the space scene. It also loads [`audio\SoundCFG.ini`](client-audio-misc.md) by its fixed path after processing `[Data]`.

## Example

Selected entries from [`bin\freelancer.ini`](../../bin/freelancer.ini) in file order.

```ini
[Freelancer]
data path = ..\DATA
local_server = rpclocal.dll
initial_world = InitialWorld.ini      ;relative to Data path
AppGUID = {A690F026-26F0-4e57-ACA0-ECF868E48D21}

[Developer]
;allow_multiple_instances = true

[Startup]
movie_file = movies\MGS_Logo_Final.wmv
[ListServer]
hostname = gun.fllistserver.com
port = 2300

[Initial SP DLLs]
path = .
DLL = Content.dll, GameSupport, HIGHEST
DLL = Content.dll, SpaceSupport, NORMAL
DLL = Content.dll, BasePop, LOWEST

[Resources]
DLL = InfoCards.dll
[Data]
       solar = solar\solararch.ini
    universe = universe\universe.ini
   constants = constants.ini
       bases                        ; no file name, the key sets the load order
     markets = equipment\market_misc.ini
[Error]
log = freelancer_messages.log,-1
log = $Window,65540
log = $Text, 65536, 5
log = $Text, 'c'
```

The repository copy uses `path = .` in both DLL sections. The original points to `..\dlls\bin`. The decomp also sets `hostname` to a community list server and adds a first `[Error]` channel that records all messages in `freelancer_messages.log`. It omits `[;Display]`, `fonts_dir`, `concave`, `stars` and the commented milestone snapshots.

## Command line of freelancer.exe

A switch is `+` or `-` and a letter in either case. A value follows the letter without a space.

| Switch | Effect |
|---|---|
| `-W`, `+W`, `+F` | Framed window. |
| `-F` | Exclusive full screen. Without `W` or `F`, `[Display] mode` of [decomp_extended.ini](decomp_extended.md) decides. |
| `-M<width>`, `+M<width>` | Resolution 320×240, 512×384, 800×600 or 1024×768, chosen by the width. Any other width gives 640×480. |
| `+B` | Full screen: frames are copied to the screen instead of flipped. Window: frames are shown without vertical sync. `-B` is the default. |
| `-S<host>:<port>`, `+S<host>:<port>` | Adds a server that the multiplayer server list queries directly, like `[ServerList] direct_servers` of `decomp_extended.ini`. |
| `-P<port>`, `+P<port>` | Local UDP port of the connection to a server. |
| `-G`, `+G` | Single player: the player's ship takes no damage. |
| `+X` | An invalid floating-point operation, a division by zero or an overflow ends the game with a crash report. `-X` is the default. |

`FLServer.exe` has [its own switches](server.md).

## See also

* [parsers.md](parsers.md) for the reader grammar and path resolution.
* [server.md](server.md) for the server's view of this file, including `SrvLocal-freelancer.ini` and the startup sequence.
* [client-ui-config.md](client-ui-config.md) for the client's own configuration files.
* [engine-dacom.md](engine-dacom.md) for `DACOM.INI`, which is a different file with a different parser.
