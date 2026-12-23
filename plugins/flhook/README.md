# FLHook for the decomp

HD Edition's fork of FLHook (4.0.33 line), ported to the decomp's server plugin interface
([docs/plugins.md](../../docs/plugins.md)). FLHook runs inside `FLServer.exe` as the server plugin
`flhook` (`bin/flhook_server.dll`); its own plugins live in `bin/plugins/`. This folder is under
FLHook's licence, the GNU GPL version 3 ([LICENSE](LICENSE)); [NOTICE](NOTICE) names the source
commit and lists every change made to FLHook's files.

The port exists only for feature parity with HD Edition and is no sign of further work on FLHook. New
server extensions belong in a framework that is better integrated into the open-source game. FLHook
says so at every start, in its console and in the log.

So far it has FLHook's start, its settings and logs, its user commands with `/help`, its events of
players, damage, death and docking, and the `afk` plugin. Most of FLHook is not ported yet (see "Not ported").

## What runs

- FLHook starts when the server attaches the plugin. It reads `FLHook.json` beside the EXE (and
  writes it with every setting the first time), writes its logs under `logs/`, and loads every DLL
  in `plugins/`.
- Its console window opens as in HD Edition. `"consoleWindow": false` in the `general` section of
  `FLHook.json` keeps it closed. Each console line also goes to the server's log
  (`FLSpew.txt`, `Plugin flhook: <line>`).
- Chat: FLHook sees every chat line before the server (`SUBMIT_CHAT`), runs its user commands and
  those of its plugins, echoes commands, and reformats or drops messages to a player
  (`CHAT_DELIVER`; `/ignore`, `/set chatfont`). The server's own commands (`/invite`, `/join`,
  `/teleport` and the others) keep working: FLHook asks the server which commands it knows, so
  `suppressInvalidCommands` drops only lines nobody handles.
- Player events: FLHook and its plugins see 26 calls of a client (login, character, base, launch,
  jump, target, equipment, cruise, trade lane, cargo, trade) before and after the server, and can
  refuse them. FLHook's event lines (`login`, `baseenter`, `launch`, `kill` and others) come from
  them; with `debugMode` they are in the log too.
- Damage: no damage from or to a player in the first `antiDockKill` milliseconds after a launch,
  none between players in `noPVPSystems`, `changeCruiseDisruptorBehaviour`,
  `torpMissileBaseDamageMultiplier`, and the `basedestroy` event.
- Death: FLHook's death message replaces the server's while `dieMsg` is on.
- Docking: `dockingMessages` tells the players within 15 km when a ship may dock.
- Call signs: NPCs call each player by a random formation and numbers and by the player's faction
  (`callsign` section).
- The helpers for FLHook's plugins that read and change players: money, cargo, equipment, reputation,
  rank, ship value, groups, targets, beam, kill, and those for ships, bases and coordinates. Money,
  rank and value of a character who is offline need the character files, which are not ported yet.
- `afk.dll`: `/afk` and `/back`; a player away gets back with the next chat line.
- Only plugins compiled for this port load. FLHook refuses each DLL in `plugins/` that imports
  `FLHook.dll`, with an `ERR` line.
- `maxGroupSize` of `FLHook.json` replaces `[Group] max_members` of `decomp_extended.ini` while
  FLHook runs. `disableCharfileEncryption` replaces `[Saves] encrypt_saves` only when
  `FLHook.json` has the key; FLHook does not write it, so character files stay plain text by default.

## Turning it on

FLHook is off by default. In `bin/decomp_extended.ini`:

```ini
[Plugins]
server = flhook
```

Then start `FLServer.exe`. The log gets `Plugin: flhook_server.dll attached (API 1.1, host
DEDICATED_SERVER)` and, once FLHook has started, `Plugin flhook: INFO: FLHook Ready`.

## Building

Build the decomp first (Release, `src/Freelancer.sln`): FLHook links against its import libraries
in `bin/` and compiles against its headers. A changed header under `src/include` changes the build
stamp, and the server refuses an FLHook built against other headers, so FLHook is rebuilt with the
decomp.

Then open `plugins/flhook/FLHook.sln` and build Release|x86, or:

```
MSBuild plugins/flhook/FLHook.sln -p:Configuration=Release -p:Platform=x86
```

Output: `bin/flhook_server.dll` and `bin/plugins/afk.dll`.

The libraries (nlohmann-json, refl-cpp, magic-enum, spdlog with fmt) come from vcpkg in manifest
mode (`vcpkg.json`). The first build runs `vcpkg_install.cmd`, which uses the vcpkg that Visual
Studio installs (or the one the environment variable `VCPKG_EXE` names) and needs network access
once. Everything vcpkg writes stays in this folder: the packages in `vcpkg_installed/`, its
downloads, build trees and binary cache in `.vcpkg/` (both git-ignored). Nothing is installed
machine-wide. The triplet `triplets/x86-windows-decomp.cmake` builds the libraries with the decomp's
Release setting `_ITERATOR_DEBUG_LEVEL=1`; FLHook shares `std` containers with the decomp's DLLs,
so every part must use the same layout.

The port compiles with C++20 and the decomp's compiler settings (`src/Directory.Build.props` and
`src/Directory.Build.targets`).

## How the port is built up

- `port/GameTypes.hpp` replaces the four headers of FLHook's SDK with the decomp's headers and
  gives the decomp's types the names FLHook uses (`Players`, `CHAT_ID`, `INI_Reader`).
- `port/DecompHost.cpp` holds the plugin's exports and registers FLHook's handlers for the hooks
  `STARTUP_COMPLETE`, `UPDATE`, `SUBMIT_CHAT`, `CHAT_DELIVER` and `CONNECT`, for the calls of a client
  (`LOGIN` to `TERMINATE_TRADE`), and for `DAMAGE_ENTRY`, `EXPLOSION_HIT`, `SHIP_DESTROYED`, `DOCK` and
  `CALL_SIGN`.
- `port/DecompApi.cpp` wraps the host's functions for FLHook's helpers (chat, RDL, log).
- `source/Hooks/ServerHooks.cpp` holds FLHook's handlers of those hooks, taken from
  `HkClientServerInterface.cpp`; `source/Hooks/ServerCalls.cpp` those of a client's calls;
  `HkIEngine*.cpp` and `source/Hooks/SendComm.cpp` those of damage, death, docking and call signs.
- Code that is not ported stays in FLHook's files inside `#if FLHOOK_PORT_FULL`, which is never
  defined. `port/PilotStubs.cpp` stands in for the helpers that are compiled but whose files are
  not: each logs once that it is not ported and fails.

## Not ported

- FLHook's plugins other than `afk`.
- Admin commands (console, socket and in-game): each answers `ERR admin commands not ported yet`.
- Mail and temporary bans (SQLite), the kick, NPC and F1 timers, the cheat
  detection that reads FLServer's memory.
- The plugin hooks no plugin of HD Edition uses: `Startup` (its argument is FLServer's start-up
  structure), the other 44 calls of a client, the calls to a client, `CShip` creation and
  removal, `UpdateTime`, `ElapseTime`, `LaunchPosition` and `DamageHit`.
- FLHook's memory patches of the original DLLs. The undocking lines of a station reach only players
  who can see it, as in the original game.
- Helpers of `source/Helpers/Player.cpp`, `Admin.cpp` and `Ini.cpp` for kick, ban, character files,
  renaming, reserved slots and player addresses.
