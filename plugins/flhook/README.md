# FLHook for the decomp

HD Edition's fork of FLHook (4.0.33 line), ported to the decomp's server plugin interface
([docs/plugins.md](../../docs/plugins.md)). FLHook runs inside `FLServer.exe` as the server plugin
`flhook` (`bin/flhook_server.dll`); its plugins are in `bin/plugins/`. This folder is under
FLHook's licence, the GNU GPL version 3 ([LICENSE](LICENSE)); [NOTICE](NOTICE) names the source
commit and lists every change made to FLHook's files.

The port exists only for feature parity with HD Edition, and no further work on FLHook is planned. New
server extensions belong in a framework that is better integrated into the open-source game. FLHook
writes a notice about this to its console and the log at every start.

## What runs

- FLHook starts with the server, whose console then has the line `Plugin flhook: INFO: FLHook Ready`. It reads `FLHook.json` beside the EXE (and
  writes it with every setting the first time), writes its logs under `logs/`, and loads every DLL
  in `plugins/`. The list `plugins` in the section `plugins` of `FLHook.json` names DLLs that it leaves
  out. With `"loadAllPlugins": false` it loads only the DLLs of this list.
- A JSON file that cannot be read counts as missing, with an `ERR` line in the log. The first
  save of the file keeps the unreadable one as `<file>.unreadable`.
- Its console window opens as in HD Edition. `"consoleWindow": false` in the `general` section of
  `FLHook.json` keeps it closed. Each of its lines is also in the console of FLServer's own window, as
  `Plugin flhook: <line>`. The window also shows the errors (red) and warnings (yellow) that the server
  logs after FLHook's start, for example those in system files. Closing the window or Ctrl+C in it shuts the server down like
  its main window. Windows ends the process after five seconds, so close the main window of a full
  server.
- Chat: FLHook gets every chat line before the server (`SUBMIT_CHAT`), runs its user commands (`/help`
  lists them) and those of its plugins, echoes commands, and reformats or drops messages to a player
  (`CHAT_DELIVER`; `/ignore`, `/set chatfont`). The server's own commands (`/invite`, `/join`,
  `/teleport` and the others) keep working: `suppressInvalidCommands` drops only
  commands that neither FLHook, its plugins nor the server handles.
- Admin commands: typed in the console window, as a chat line `.command` in the game, or sent over
  the socket. In the game a player needs the file `flhookadmin.ini` in the account's folder, with
  `rights = ...` in the section `[admin]` (`.setadmin <player> <rights>` writes it). FLHook checks the
  right at every command. This file and the server's own admin flag of an account are separate.
  `help` lists the commands the admin has the right for.
  `rehash` (right `settings`) reads `FLHook.json` again.
- The socket is off by default (`"activated": true` in the section `socket` turns it on). It listens on
  every address of the machine, or only on the one in `bindAddress`, for example `127.0.0.1`. Set your
  own `passRightsMap` first: with FLHook's published default password the socket opens only on an
  address of the machine itself (`127.x.x.x`). The ports `port`
  and `wPort` send passwords unencrypted. `ePort` and `eWPort` encrypt with `encryptionKey`, whose
  default is published too, so set your own. FLHook warns at the start when one of the two is open
  with the default.
- Timers of the section `general`: `antiBaseIdle` and `antiCharMenuIdle` (seconds in a base or in the
  character menu until a player is kicked), `antiF1` (milliseconds that a ship stays in space after
  its player chooses the character menu), `disconnectDelay` (a ship stays in space this many milliseconds after its connection is lost; the account cannot log in again
  until then), `disableNPCSpawns` (from this server load in milliseconds on, no
  random NPC encounters appear; `[SpacePop] random_encounters`).
- Temporary bans (`tempban <player> <minutes>`): the account is refused at the login until the time is
  over. They end with the server.
- Host names: FLHook asks Windows for the host name of each player's address (reverse DNS). The
  patterns in `banWildcardsAndIPs` are compared with the address and this name, and the
  lines of the cheat log contain both.
- Player events: FLHook and its plugins get 26 calls of a client (login, character, base, launch,
  jump, target, equipment, cruise, trade lane, cargo, trade) before and after the server, and can
  refuse them. FLHook's event lines (`login`, `baseenter`, `launch`, `kill` and others) go to
  the socket connections in event mode, with `debugMode` also to the log.
- Damage: players cause each other no damage in the first `antiDockKill` milliseconds after a launch
  of one of them, and none in the systems of `noPVPSystems`. `torpMissileBaseDamageMultiplier` changes the hull damage of
  missiles and torpedoes to objects other than ships. With `changeCruiseDisruptorBehaviour`, a player's cruise
  disruptor disrupts another player's ship only while its cruise engine is on. FLHook sends the event line
  `basedestroy` when a player destroys a station, docking ring or weapons platform.
- Death: FLHook's death message replaces the server's while `dieMsg` is on.
- Docking: `dockingMessages` tells the players within 15 km when a ship may dock.
- Call signs: NPCs call each player by a random formation and numbers and by the player's faction
  (`callsign` section).
- FLHook's helper functions for its plugins work: money, cargo, equipment, reputation,
  rank, ship value, groups, targets, beam, kill, and those for ships, bases and coordinates. Money,
  rank and value also work for a character who is offline.
- Only plugins compiled for this port load. FLHook refuses each DLL in `plugins/` that imports
  `FLHook.dll`, with an `ERR` line.
- `maxGroupSize` of `FLHook.json` replaces `[Group] max_members` of `decomp_extended.ini` while
  FLHook runs. `disableCharfileEncryption` replaces `[Saves] encrypt_saves` only when
  `FLHook.json` has the key; FLHook does not write it, so character files stay plain text by default.
- Settings that plugins store per character are in the section `[flhook]` of the character file, in the
  format of HD Edition's FLHook, so characters of an HD server keep them. The server writes the section with
  every save while FLHook runs, also with the saves at shutdown; the first save without FLHook leaves it out.
- Character files and accounts: FLHook's helpers read and write files (plain and encoded), rename,
  move, create and delete characters. A rename disconnects a player who is in the game. If it fails,
  the old character stays.
- Mail: `/maillist`, `/mailread`, `/maildel`, in the SQLite database `mail.sqlite` in the server's
  user folder (`My Games/Freelancer`).

## Plugins

FLHook loads every DLL in `bin/plugins/`. A plugin with settings writes its file `config/<name>.json`
with the default values at its first start.

| Plugin | What it does | Commands |
|---|---|---|
| `afk` | Marks a player as away until the player's next chat line. Players who write to them get a notice. | `/afk`, `/back` |
| `autobuy` | At each landing it repairs the ship and fills up nanobots, shield batteries and ammunition, as far as the base sells them. Every player switches it on for their character. | `/autobuy <type> on\|off`, `/autobuy info` |
| `betting` | Duels and free-for-alls for credits. The last one who is not destroyed, does not dock and does not leave wins. The loser of a duel pays at its end, at most what is left then. | `/duel <credits>` to the targeted player, `/acceptduel`, `/ffa <credits>` to everyone in the system, `/acceptffa`, `/cancel` |
| `bountyhunt` | Credits for destroying a player. The killer gets them, the victim when the time is over, the initiator when the victim leaves the game or the server ends. The credits go to the name of the character: after a rename or deletion they are lost, and the log names the amount. | `/bountyhunt <player> <credits> [minutes]`, `/bountyhuntid <id> <credits> [minutes]` |
| `cash_manager` | A bank for each account. With the identifier and the password of a bank another account can withdraw from it. The banks are in `banks.sqlite` in the server's user folder. | `/bank deposit`, `withdraw`, `transfer`, `identifier`, `password`, `info`, `transactions`; `/bank` alone explains them |
| `condata` | Ping, packet loss and lag of every player. It can kick and ban for an hour above a limit; all limits are off by default. Its `kick` replaces FLHook's: it takes effect at once and tells the player no reason. | `/ping`; admin: `getstats`, `kick` |
| `crash_catcher` | Saves a character 60 seconds after it jettisons or tractors cargo. Its `npcVisibilityDistance` and `npcPersistDistance` replace `[Visibility] npc_view_distance` and `[NpcLife] persist_distance_mp` of `decomp_extended.ini`, if they are not 0 (the default). The crashes it caught in the original game are fixed in the decomp. | none |
| `kill_tracker` | Counts the players a character has destroyed (`num_kills` of the character file) and tells the system about kill streaks and milestones. The kills of NPC ships and the message about the most damage are off by default. | `/kills [player]` |
| `mark` | Puts targets into the important contacts, for the player or the group. Marks stay after a launch or jump, until the object is gone. | `/mark`, `/unmark`, `/unmarkall`, `/groupmark`, `/groupunmark`, `/ignoregroupmarks on\|off` |
| `message` | Private messages; one to a character that is offline becomes mail. Preset messages (`enableSetMessage`), banners, time stamps. A line with a word of `swearWords` is dropped, the third one gives a temporary ban. | `/pm <player>`, `/pm$ <id>`, `/r` (last sender), `/t` (last target), `/lastpm`, `/fm <tag>`, `/me`, `/do`, `/time`, `/set chattime on\|off`, `/setmsg`, `/showmsgs`, `/0` to `/9` |
| `misc_commands` | Small commands: position, a stuck ship, lights, shields, a lower reputation for a price, dice and coin, ship value. | `/pos`, `/stuck`, `/togglelights`, `/shields`, `/droprep`, `/dice [sides]`, `/coin`, `/value`; admin (superadmin): `smiteall [die]` |
| `rename` | Renames a character, moves one from another account, and protects name tags. Each part is off by default and has a price. The player is disconnected for a rename or a move. | `/rename <name> [password]`, `/movecode <code>`, `/movechar <name> <code>`, `/maketag`, `/droptag`, `/tagpass`; admin (superadmin): `setaccmovecode`, `showtags`, `addtag`, `droptag` |
| `restarts` | Replaces the player's character by the template `config/restarts/<name>.fl`, a character file. Name and money stay. The player must be in a base and is disconnected. | `/showrestarts`, `/restart <name>` |
| `sound_manager` | Plays one of `sounds` to a player who logs in. | none |
| `stats` | Writes the players (name, rank, group, ship, system) and the server load to `EXPORTS/stats.json` when a player selects a character, launches or leaves. | none |

- The settings of `crash_catcher` are in `config/crashcatcher.json`, those of `kill_tracker` in
  `config/killtracker.json`. `afk` and `betting` have none.
- `bountyhunt` and `betting` register a death only when `dieMsg` of `FLHook.json` is on (the default).
  A payment above `[Economy] max_cash` of `decomp_extended.ini` is cut to that limit. A message to the
  player and a log line give the lost amount.
  They load only with the server and may not be unloaded. If the server crashes, open bounties and
  pots are lost.
- `cash_manager`: `transferFee`, `minimumTransfer`, `maximumTransfer`, `cashThreshold` (no withdrawal with
  a ship value above it), `depositSurplusOnDock` (stores the credits above it in the bank), `minimumTime`
  (seconds online before a character can use the bank), `blockedSystems`. `cheatDetection` has no
  effect, as in HD Edition. If the server crashes during a deposit or withdrawal, bank and character can
  differ by the amount.
- `rename`: `enableRename`, `enableMoveChar` and `enableTagProtection` turn on its three parts. The tags are
  in `Accts/MultiPlayer/tags.json` in the server's user folder.
- `restarts`: `maxCash` (1000000) and `maxRank` (5), above which nobody can restart; `availableRestarts`, the
  names and prices; `enableRestartCost` (`false`). A template that is not in the list costs nothing.
- `misc_commands`: `repDropCost` (0) is the price of `/droprep`.
- `/automark` of `mark` stores its setting but marks no ships, as in the fork.

## Turning it off

FLHook is on by default, as in HD Edition, and has the settings of HD Edition. To turn it off, write in
`decomp_extended.ini` beside `FLServer.exe`:

```ini
[Plugins]
server =
```

## Settings that change the game for players

These settings of `FLHook.json`, which the first start writes, are active by default:

| Setting | Default | Effect |
|---|---|---|
| `antiBaseIdle` | 7200 | A player is kicked 2 hours after landing on a base. 0: never. |
| `antiCharMenuIdle` | 600 | A player is kicked after 10 minutes in the character menu. 0: never. |
| `antiDockKill` | 4000 | A player's ship takes no damage from other players and causes them none in the first 4 seconds after a launch. 0: off. |
| `dieMsg` | true | FLHook's death messages replace those of the server. |
| `dockingMessages` | true | Players within 15 km get a message when a ship may dock. |
| `consoleWindow` | true | The server opens a second window for FLHook's admin commands. |

## Building

Build the decomp first (Release, `src/Freelancer.sln`): FLHook links against its import libraries
in `bin/` and compiles against its headers. The server refuses an FLHook built
against other headers, so rebuild FLHook after a change to a header under `src/include`.

Then open `plugins/flhook/FLHook.sln` and build Release|x86, or in a Developer Command Prompt from the
repository root:

```
MSBuild plugins/flhook/FLHook.sln -p:Configuration=Release -p:Platform=x86
```

Output: `bin/flhook_server.dll` and the plugins in `bin/plugins/`.

The libraries (nlohmann-json, refl-cpp, magic-enum, spdlog with fmt, SQLiteCpp with SQLite) come from vcpkg in manifest
mode (`vcpkg.json`). The first build runs `vcpkg_install.cmd`, which uses the vcpkg that Visual
Studio installs (or the one the environment variable `VCPKG_EXE` names) and needs network access
once, also for CMake and other build tools. Everything vcpkg writes stays in this folder: the packages in `vcpkg_installed/`, its
downloads, build trees and binary cache in `.vcpkg/`, about 1 GB (both git-ignored). The triplet
`triplets/x86-windows-decomp.cmake` builds the libraries with the decomp's Release setting `_ITERATOR_DEBUG_LEVEL=1`; FLHook shares `std` containers with the decomp's DLLs,
so every part must use the same layout.

The port compiles with C++20 and the decomp's compiler settings (`src/Directory.Build.props` and
`src/Directory.Build.targets`).

## How the port is built up

- `port/GameTypes.hpp` replaces the four headers of FLHook's SDK with the decomp's headers and
  gives the decomp's types the names FLHook uses (`Players`, `CHAT_ID`, `INI_Reader`).
- `port/DecompHost.cpp` holds the plugin's exports and registers FLHook's handlers for the hooks
  `STARTUP_COMPLETE`, `UPDATE`, `SUBMIT_CHAT`, `CHAT_DELIVER`, `CONNECT`, `CONNECTION_LOST` and
  `CHARACTER_SAVE`, for the calls of a client (`LOGIN` to `TERMINATE_TRADE`), and for `DAMAGE_ENTRY`,
  `EXPLOSION_HIT`, `SHIP_DESTROYED`, `DOCK` and `CALL_SIGN`.
- `port/DecompApi.cpp` wraps the host's functions for FLHook's helpers (chat, RDL, log).
- `port/CharacterText.cpp` reads and writes the text of character files through the server.
- `source/Hooks/ServerHooks.cpp` holds FLHook's handlers of those hooks, taken from
  `HkClientServerInterface.cpp`; `source/Hooks/ServerCalls.cpp` those of a client's calls;
  `HkIEngine*.cpp` and `source/Hooks/SendComm.cpp` those of damage, death, docking and call signs.
- `NOTICE` lists the changes to each of FLHook's files, with the parts that were removed.

### Examples

The original FLHook changes the running server: it writes the addresses of its functions into the
memory of FLServer's DLLs. The decomp's server calls its plugins itself, and FLHook registers for
these calls. The code of `src/` contains no part of FLHook.

**Damage.** FLHook replaced an entry of `server.dll` by an assembler function:

```cpp
// original FLHook
{ 0x6D641EC, &Naked__AddDamageEntry, 4, 0, false },

__declspec(naked) void Naked__AddDamageEntry()
{
    __asm {
        push [esp+0Ch]
        push [esp+0Ch]
        push [esp+0Ch]
        push ecx
        call AddDamageEntry
        mov eax, [esp]
        add esp, 10h
        jmp eax
    }
}

// this port, port/DecompHost.cpp
Register(DECOMP_SERVER_DAMAGE_ENTRY, DECOMP_HOOK_BEFORE, OnDamageEntryBefore)
```

The server asks its plugins at that place (`src/Game/Server/Space/SrvGameObject.cpp`). They can
change the new hit points or refuse the damage:

```cpp
// before
damage.AddDamageEntry(SUBOBJ_ID_ROOT, newHitPts, DamageEntry::SubObjFate::NONE);

// now
if (!ServerPluginsAddDamageEntry(*this, damage, SUBOBJ_ID_ROOT, current, newHitPts))
    return false;
```

**Calls of a client.** Login, launch, trade and the other calls that FLHook uses have the same form
(`src/Game/Server/ServerPluginCalls.cpp`). Without a plugin they only do what they did before:

```cpp
void BaseEnter(UniverseBaseID baseID, GameClientID sessionID) override
{
    CClientCall const call(DECOMP_SERVER_BASE_ENTER, sessionID, (unsigned int)baseID, 0, 0, nullptr);
    if (!call.IsRefused())
        IServerImpl::BaseEnter(baseID, sessionID);
}
```

**Renaming a character.** FLHook copied the character file, deleted the character, logged in a player
that does not exist, created a new character and replaced its file by the copy, in about 100 lines. The
server now has a function for it, which keeps the old character if a step fails:

```cpp
// original FLHook
Players.DeleteCharacterFromName(str);
Players.login(logindata, MaxClientId + 1);
newcharinfo.iDunno[7] = 1058642330;
// 11 more fields
Server.CreateNewCharacter(newcharinfo, MaxClientId + 1);

// this port, source/Helpers/Player.cpp
if (!DecompApi::Server().MoveCharacter(oldCharName.c_str(), wscNewCharname.c_str(), nullptr))
    return cpp::fail(Error::UnknownError);
```

**Names.** `port/GameTypes.hpp` gives the decomp's types the names of FLHook's headers, so most of
FLHook's code is unchanged:

```cpp
using CHAT_ID = ChatID;
using INI_Reader = INIReader;
```

## Not ported

- The cheat detection that reads FLServer's memory.
- The plugin hooks no plugin of HD Edition uses: `Startup` (its argument is FLServer's start-up
  structure), the other 44 calls of a client, the calls to a client, `CShip` creation and
  removal, `UpdateTime`, `ElapseTime`, `LaunchPosition` and `DamageHit`.
- FLHook's memory patches of the original DLLs. The undocking lines of a station reach only players
  who can see it, as in the original game.
