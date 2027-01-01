# freelancer.ini

`freelancer.ini` sets the data folder, resource DLLs, server connections and log channels. Its `[Data]` section lists the game files to load at startup, in load order.

**File locations**

- The client reads the `freelancer.ini` beside `freelancer.exe` and gives the path to the in-process server of single player.
- The dedicated server reads `freelancer.ini` and `SrvLocal-freelancer.ini` beside `FLServer.exe` using the same reader.
- Edit `bin\freelancer.ini` in this repository. Debug and DebugASan builds copy it to their output folders.

See [INI parsing](parsers.md) for the text format.

## Section readers

| Section | Read by | Notes |
|---|---|---|
| `[Freelancer]` | client `DisplaySettings::LoadStartupConfig` ([Config.cpp](../../src/Freelancer/Client/Core/Config.cpp)) and `CLoginMgr::LoadConfig` ([LoginMgr.cpp](../../src/Freelancer/Client/Network/LoginMgr.cpp)), FLServer `CFLServerApp::ReadFreelancerINI` ([FLServerApp.cpp](../../src/FLServer/FLServerApp.cpp)), server `ReadWorldINI` ([IServerImpl.cpp](../../src/Game/Server/IServerImpl.cpp)) | see the column "Read by" below |
| `[Startup]` | client `DisplaySettings::LoadStartupConfig` | intro movies |
| `[ListServer]` | client `CLoginMgr::LoadConfig`, FLServer `ReadFreelancerINI` | list server address |
| `[Login]` | client `CLoginMgr::LoadConfig` | optional auto-login values |
| `[Server]` | none | no key has an effect |
| `[Initial SP DLLs]` / `[Initial MP DLLs]` | server `Server_LoadInitialDlls` ([Dlls.cpp](../../src/Game/Server/Dlls.cpp)) | controllers to start |
| `[Resources]` | client `LoadClientINIData` ([DataConfigProgress.cpp](../../src/Freelancer/Client/Core/DataConfigProgress.cpp)), FLServer `ReadFreelancerINI` | resource DLLs |
| `[Data]` | client and server `DataConfig::Startup` ([DataConfig.cpp](../../src/Game/Common/Core/DataConfig.cpp)), client `LoadClientINIData` and `DisplaySettings::LoadStartupConfig` | game data files |
| `[Error]` | client `ErrorHandler::Activate` ([ErrorHandler.cpp](../../src/Game/Common/Core/ErrorHandler.cpp)) | log channels |
| `[Developer]` | client `ClientAllowsMultipleInstances` ([Main.cpp](../../src/Freelancer/Client/Core/Main.cpp)) and `LoadDeveloperSwitches` ([DeveloperSwitches.cpp](../../src/Freelancer/Client/Core/DeveloperSwitches.cpp)), Content `ContentMissionsCannotFail` ([Developer.cpp](../../src/Game/Content/Core/Developer.cpp)), FLServer `ReadServerTrafficPanesSwitch` ([MainFrame.cpp](../../src/FLServer/MainFrame.cpp)) | decomp-only switches, see [developer_switches.md](../developer_switches.md) |

The client opens the file more than once: in `DisplaySettings::LoadStartupConfig`, in `CLoginMgr::LoadConfig`, then in `LoadClientINIData` during engine initialisation. `FLServer.exe` reads its keys from `freelancer.ini` first and then from `SrvLocal-freelancer.ini`, so the second file overrides the first.

Sections not listed here (for example the commented-out `[;Display]` block of the original file) are not read from `freelancer.ini`. The client reads display options from `PerfOptions.ini` (see [client-ui-config.md](client-ui-config.md)).

## `[Freelancer]`

| Key | Read by | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `data path` | client, FLServer | path (directory) | client `..\Data`; FLServer none | Root folder of game data, up to 259 characters on the client. A relative path starts at the working directory of the process. FLServer needs this key, because without it no data folder is opened. |
| `local_server` | client | string (up to 31 characters) | `Server.dll` | DLL of the server that runs inside the client in single player. File in `bin\` uses `rpclocal.dll`. With a wrong name the DLL does not load. Multiplayer always uses `remoteserver.dll`. |
| `initial_world` | server | path (relative to Data path, up to 259 characters) | empty | World description file (normally `InitialWorld.ini`, see [saves-and-initial-world.md](saves-and-initial-world.md)). It is used at server start in multiplayer and when the server creates the restart file. **Only the first line counts.** |
| `AppGUID` | client, FLServer | `{GUID}` | client none; FLServer all zero | GUID that identifies the game in DirectPlay connections. FLServer sends it to the list server, so it must match the GUID of the list server session (stock `{A690F026-26F0-4E57-ACA0-ECF868E48D21}`). Client uses it only for its game connection. To the list server the client always connects with the stock GUID. |

## `[Developer]`

Decomp-only section for tests and unused features. [Developer switches](../developer_switches.md#keys) lists its keys.

## `[Startup]`

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `movie_file` | path (repeated) | none | Intro movies, played in order at game start if `[Startup] play_movies` of [decomp_extended.ini](decomp_extended.md) is on (default off). Only the **first three** lines count. Path is relative to `Data path`. |

## `[ListServer]`

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `hostname` | string | client `FLListServer2`; server `localhost` | Host name or IP address of the list server ("GUN"). Multiplayer servers report to it, and clients ask it for servers. For another list server on the same port, only this key has to change, because [`gundll.dll`](../re/list_server_protocol.md#gundlldll-in-the-game) does not authenticate the list server. |
| `port` | int | client `28810` (0x708a); server `39304` (0x9988) | Port of the list server (UDP, DirectPlay 8). A fraction is dropped. Range is not checked: only the low 16 bits count. |

## `[Login]`

Optional; absent from the shipped files.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `name` | wide string | `SinglePlayer` | Account name that the client logs in with. |
| `pwd` | wide string | empty | Account password. It is stored as plain text. |
| `char` | wide string | empty | Character that the client selects automatically after login. In single player `AutoSave` is the autosave and `Restart` a new game, as with the [switches](#command-line-of-freelancerexe) `-A` and `-N`. |

## `[Server]`

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `death_penalty` | int | n/a | No effect, as in the original. A comment in the file describes it as a percentage of cargo lost on death in multiplayer. |
| `name`, `description` | string | n/a | Not read, and commented out in the file in `bin\`. Set them in the startup dialog of `FLServer.exe`. |

## `[Initial SP DLLs]` and `[Initial MP DLLs]`

The server reads the section that matches the current mode (single-player or multiplayer); the other is skipped. Each `DLL` line creates one *controller*: a plug-in object that receives server messages. All shipped entries name `Content.dll`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `path` | path (directory) | empty | Folder of DLLs that are named without a full path (`.` in the file in `bin\`). It stays in effect until the server ends. |
| `DLL` | `[dll file, instance name, priority]` (repeated) | none | Loads one controller: a module that receives server messages. Repeatable. Values: DLL, instance name, priority. `Content.dll` has 23 instance names, among them the shipped `StoryLauncher`, `GameSupport`, `SpaceSupport`, `BaseSupport`, `SpacePop` and `BasePop`. Shipped lines `AISandbox` and `TestAutomation` do nothing, because `Content.dll` has no such instances. No error is reported. |
| priority (third value of `DLL`) | enum | the previous line's, at first `HIGHEST` | Order in which controllers receive server messages: `HIGHEST` (0) first, then `ABOVE_NORMAL` (1), `NORMAL` (2), `BELOW_NORMAL` (3) and `LOWEST` (4). Case does not matter. An unknown or empty word counts as the priority of the **previous** `DLL` line. |

## `[Resources]`

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `DLL` | string (repeated) | none | DLL with string tables and infocards. Repeatable. A string ID is `index * 65536 + number`. Index 0 is the EXE, 1 the first `DLL` line. `number` is the number of the string in the DLL. Add new DLLs at the end, because another order changes which DLL a string ID belongs to. A DLL that does not load still counts, and the client logs an error. An infocard ID names an HTML resource (type 23) with RDL text, or a string if the DLL has no such resource. Guide [Adding a gun](../architecture/adding-a-gun.md#step-6-texts-in-your-own-dll) has an example. |

## `[Error]`

At startup the client reads the channels to which `g_Fdump` writes its messages. FLServer does not read the section.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `log` | `[where, kind, severity]` (repeated) | none | Destination for log messages: where they go, which kind and up to which severity. Repeatable, one destination per line. |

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

Each key specifies a path relative to the data folder except `bases`, which marks when to load base files. A repeated key loads another file.

1. `DataConfig::Startup` ([DataConfig.cpp](../../src/Game/Common/Core/DataConfig.cpp)) runs on **both** client and server. It reads the keys marked *both* below. See [world data](world-data.md#1-data-dispatcher-dataconfig).
2. The client then runs `LoadClientINIData` ([DataConfigProgress.cpp](../../src/Freelancer/Client/Core/DataConfigProgress.cpp)) for the keys marked *client*. `gate_tunnels` and `jump_effect` are read earlier by `DisplaySettings::LoadStartupConfig` and loaded by their own modules later.

A file of `equipment`, `solar`, `ships`, `asteroids`, `explosions` or `loadouts` without new definitions logs a warning.

| Key | Count in `bin\freelancer.ini` | Side | Contents | Loader | Documented in |
|---|---|---|---|---|---|
| `solar` | 1 | both | Solar-object archetypes (planets, stations, gates, ...) | `Archetype::LoadSolar` | [archetypes-ships-solars-asteroids.md](archetypes-ships-solars-asteroids.md) |
| `universe` | 1 | both | `universe.ini`: list of star systems and bases, and files that describe them | `Universe::Startup` | [world-data.md](world-data.md) |
| `constants` | 1 | both | Global gameplay constants | `ReadConstants` | [goods-loadouts-constants.md](goods-loadouts-constants.md) |
| `equipment` | 7 | both | Equipment archetypes (lights, engines, weapons, shields, tractors and so on); every file may contain any equipment section kind. | `Archetype::LoadEquipment` | [archetypes-and-equipment.md](archetypes-and-equipment.md) |
| `ships` | 2 | both | Ship archetypes (`shiparch.ini`, `rtc_shiparch.ini`) | `Archetype::LoadShips` | [archetypes-ships-solars-asteroids.md](archetypes-ships-solars-asteroids.md) |
| `asteroids` | 1 | both | Asteroid archetypes (`solar\asteroidarch.ini`) | `Archetype::LoadAsteroids` | [archetypes-ships-solars-asteroids.md](archetypes-ships-solars-asteroids.md) |
| `explosions` | 1 | both | Explosion and debris archetypes (`fx\explosions.ini`) | `Archetype::LoadSimples` | [archetypes-and-equipment.md](archetypes-and-equipment.md) |
| `loadouts` | 4 | both | Default ship and solar loadouts | `Loadout::Load` | [goods-loadouts-constants.md](goods-loadouts-constants.md) |
| `bodyparts` | 1 | both | Character body-part definitions | `LoadBodypartDescriptions` | [world-data.md](world-data.md) |
| `costumes` | 1 | both | Character costume definitions | `LoadCostumeDescriptions` | [world-data.md](world-data.md) |
| `bases` | 1, **no value** | both | Loads base files listed in `universe.ini` at this point. | `BaseDataListLoad` | [world-data.md](world-data.md) |
| `goods` | 5 | both | Trade goods and prices (commodities, equipment, ships) | `GoodListLoad` | [goods-loadouts-constants.md](goods-loadouts-constants.md) |
| `markets` | 3 | both | What each base sells (misc, ships, commodities) | `BaseDataListLoadMarketData` | [world-data.md](world-data.md) |
| `PetalDB` | 1 | both | Models of base rooms, equipment carts and props (`room`, `cart`, `prop`) | `PetalDBLoad` | [world-data.md](world-data.md) |
| `Groups` | 1 | both | Faction groups and their reputation matrix: `InitialWorld.ini` (the same file as `initial_world`) | `Reputation::Startup` | [saves-and-initial-world.md](saves-and-initial-world.md) |
| `fuses` | 16 | both | Fuse definitions (scripted effect sequences) | `FuseDB::AddFuseINIFile` | [client-world-fx-effects.md](client-world-fx-effects.md#5-fuses-data-fuses) |
| `WeaponModDB` | 1 | both | Weapon-modifier table | `WeaponModDBLoad` | [world-data.md](world-data.md) |
| `hardpoint_types` | 1 | both | Not in the original: hardpoint types and their display in the inventory; put it before `equipment` and `ships` | `HardpointTypesLoad` | [world-data.md](world-data.md) |
| `collision_groups` | 1 | both | Not in the original: collision group types with their names and voice lines; put it before `solar` and `ships` | `CollisionGroupTypesLoad` | [world-data.md](world-data.md) |
| `NewCharDB` | 1 | both | New-character table: factions, packages and pilots offered at character creation | `NewChar::CDatabase::Load` | [world-data.md](world-data.md) |
| `RtcSlider` | 1 (spelled `rtcslider`) | both | Slider table for real-time-cutscene scripts | `RtcSlider::Load` | [world-data.md](world-data.md) |
| `decomp_extended` | 0 (a commented-out line) | both | Decomp only, optional. Settings file that is read instead of `decomp_extended.ini`. `none` or an empty value: no file is read. It is read at start, before every other `[Data]` entry. Only the last such line counts | `DecompExtended::LoadAtStart` | [decomp_extended.md](decomp_extended.md) |
| `fonts` | 1 | client | Font definitions | `LoadFonts` | [client-ui-config.md](client-ui-config.md) |
| `rich_fonts` | 1 | client | Rich-text font definitions | `LoadRichFontsFromINI` | [client-ui-config.md](client-ui-config.md) |
| `sounds` | 7 | client | Sound archetype tables (ambience, sfx, engines, interface, music, story, gameflow) | `LoadClientSoundArchINI` | [client-audio-misc.md](client-audio-misc.md) |
| `voices` | 18 | client | Voice profiles and dialogue line tables | `LoadClientVoicesINI` | [client-audio-misc.md](client-audio-misc.md) |
| `effects` | 12 | client | Visual-effect type tables and effect libraries; `effect_types.ini` and `beam_effects.ini` first | `EffectArchLoadINI` | [client-world-fx-effects.md](client-world-fx-effects.md) |
| `effect_shapes` | 1 | client | Texture-shape table for effects | `AddEffectShapesFile` | [client-audio-misc.md](client-audio-misc.md) |
| `debris` | 1 | client | Debris archetypes: normally the same file as `explosions` | `LoadDebrisArchFile` | [client-audio-misc.md](client-audio-misc.md) |
| `intro` | 1 | client | Intro screen configuration (`[Images]` and `[IntroBases]` sections) | `LoadIntroConfigFromINI` | [client-ui-config.md](client-ui-config.md) |
| `HUD` | 1 | client | HUD element list | `SetHUDINIPath` | [client-ui-config-windows.md](client-ui-config-windows.md) |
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

The repository copy uses `path = .` in both DLL sections. The original uses `..\dlls\bin`. The decomp also sets `hostname` to a community list server and adds a first `[Error]` channel that records all messages in `freelancer_messages.log`. It omits `[;Display]`, `fonts_dir`, `concave` and `stars`.

## Command line of freelancer.exe

A switch is `+` or `-` and a letter in either case. A value follows the letter without a space.

| Switch | Effect |
|---|---|
| `-W`, `+W`, `+F` | Framed window. |
| `-F` | Exclusive full screen. Without `W` or `F`, the [options for the display mode](../deviations.md#display-modes-and-gamma-correction) decide. |
| `-M<width>`, `+M<width>` | Resolution 320×240, 512×384, 800×600 or 1024×768, chosen by the width. Any other width gives 640×480. |
| `+B` | Full screen: frames are copied to the screen instead of flipped. Window: frames are shown without vertical sync. `-B` is the default. |
| `-S<host>:<port>`, `+S<host>:<port>` | Adds a server that the multiplayer server list queries directly, like `[ServerList] direct_servers` of `decomp_extended.ini`. |
| `-I[[<character>]@][<server>[:<password>]]`, `-L...`, also with `+` | Joins a server from the main menu on its own. `-I` opens the list of internet and LAN servers, `-L` only that of the LAN. [Details](#joining-a-server-at-the-start). |
| `-A`, `+A` | Loads the autosave without the main menu. Without an autosave the game ends. |
| `-N`, `+N` | Starts a new game without the main menu. |
| `-P<port>`, `+P<port>` | Local UDP port of the connection to a server. |
| `-G`, `+G` | Single player: the player's ship takes no damage. |
| `+X` | An invalid floating-point operation, a division by zero or an overflow ends the game with a crash report. `-X` is the default. |

`FLServer.exe` has [its own switches](server.md).

### Joining a server at the start

```text
freelancer.exe -LTrent@MyServer:secret
freelancer.exe "-ITrent@My Server"
freelancer.exe -S192.168.0.5:2302 -I@192.168.0.5
```

- `<server>` is the start of the server's name or address, without regard to case. The client joins the first server of its own version that matches, as soon as it is in the list. Without `<server>` any server matches. The address is without the port, because the text after `:` is the password. It is the one that the server list shows: a server on the same PC can have the LAN address of the PC there instead of `127.0.0.1`.
- A server that is neither on the LAN nor known to the list server needs `-S` too.
- `<password>` is used when the server has one. Without `<password>` the client asks for it.
- `<character>` is the start of the character's name. With only `@` the client loads the first character of the list. Without `@`, or when no shown character matches, the player chooses.
- Quotation marks around the whole switch allow spaces in the names.

The client does each step only once. After a failed connection the server list stays open, and the player goes on as usual. As long as the server has not appeared, the client joins it at a later visit of the list too.

## See also

* [parsers.md](parsers.md) for the reader grammar and path resolution.
* [server.md](server.md) for the server's view of this file, including `SrvLocal-freelancer.ini` and the startup sequence.
* [client-ui-config.md](client-ui-config.md) for the client's own configuration files.
* [engine-dacom.md](engine-dacom.md) for `DACOM.INI`, which is a different file with a different parser.
