# FLHook for the decomp

HD Edition's fork of FLHook (4.0.33 line), ported to the decomp's server plugin interface
([docs/plugins.md](../../docs/plugins.md)). FLHook runs inside `FLServer.exe` as the server plugin
`flhook` (`bin/flhook_server.dll`); its own plugins live in `bin/plugins/`. This folder is under
FLHook's licence, the GNU GPL version 3 ([LICENSE](LICENSE)); [NOTICE](NOTICE) names the source
commit and lists every change made to FLHook's files.

The port exists only for feature parity with HD Edition and is no sign of further work on FLHook. New
server extensions belong in a framework that is better integrated into the open-source game. FLHook
says so at every start, in its console and in the log.

So far it has FLHook's start, its settings and logs, its user commands with `/help`, its admin
commands, timers and temporary bans, and the `afk` plugin. The rest is not ported yet (see "Not
ported").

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
- Admin commands: typed in the console window, as a chat line `.command` in the game, or sent over
  the socket. In the game a player needs the file `flhookadmin.ini` in the account's folder, with
  `rights = ...` in the section `[admin]` (`.setadmin <player> <rights>` writes it). FLHook checks the
  right at every command. This file and the server's own admin flag of an account are separate.
  `rehash` (right `settings`) reads `FLHook.json` again.
- The socket is off by default (`"activated": true` in the section `socket` turns it on). It listens on
  every address of the machine, or only on the one in `bindAddress`, for example `127.0.0.1`. Set your
  own `passRightsMap` first: with FLHook's published default password the socket opens only on an
  address of the machine itself (`127.x.x.x`). The ports `port`
  and `wPort` send passwords unencrypted.
- Timers of the section `general`: `antiBaseIdle` and `antiCharMenuIdle` (seconds until an idle player
  is kicked), `antiF1` (delay of the way to the character menu), `disconnectDelay` (a ship stays in
  space this many milliseconds after its connection is lost; the account cannot log in again
  until then), `disableNPCSpawns` (from this server load in milliseconds on, no
  random NPC encounters appear; `[SpacePop] random_encounters`).
- Temporary bans (`tempban <player> <minutes>`): the account is refused at the login until the time is
  over. They end with the server.
- The helpers for FLHook's plugins that read and change players: money, cargo, equipment, reputation,
  rank, ship value, groups, targets, beam, kill, and those for ships, bases and coordinates. Money,
  rank and value also work for a character who is offline.
- `afk.dll`: `/afk` and `/back`; a player away gets back with the next chat line.
- Only plugins compiled for this port load. FLHook refuses each DLL in `plugins/` that imports
  `FLHook.dll`, with an `ERR` line.
- `maxGroupSize` of `FLHook.json` replaces `[Group] max_members` of `decomp_extended.ini` while
  FLHook runs. `disableCharfileEncryption` replaces `[Saves] encrypt_saves` only when
  `FLHook.json` has the key; FLHook does not write it, so character files stay plain text by default.
- Settings that plugins keep per character: the section `[flhook]` of the character file, as HD
  Edition's FLHook writes it, so characters of an HD server keep theirs. The server writes it with
  every save while FLHook runs; the first save without FLHook leaves it out.
- Character files and accounts: FLHook's helpers read and write files (plain and encoded), rename,
  move, create and delete characters. A rename disconnects a player who is in the game. If it fails,
  the old character stays.
- Mail: `/maillist`, `/mailread`, `/maildel`, in the SQLite database `mail.sqlite` in the server's
  user folder (`My Games/Freelancer`).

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

The libraries (nlohmann-json, refl-cpp, magic-enum, spdlog with fmt, SQLiteCpp with SQLite) come from vcpkg in manifest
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
  `STARTUP_COMPLETE`, `UPDATE`, `SUBMIT_CHAT`, `CHAT_DELIVER`, `CONNECT`, `LOGIN`, `CONNECTION_LOST`
  and `CHARACTER_SAVE`.
- `port/DecompApi.cpp` wraps the host's functions for FLHook's helpers (chat, RDL, log).
- `port/CharacterText.cpp` reads and writes the text of character files through the server.
- `source/Hooks/ServerHooks.cpp` holds FLHook's handlers of those hooks, taken from
  `HkClientServerInterface.cpp`.
- Code that is not ported stays in FLHook's files inside `#if FLHOOK_PORT_FULL`, which is never
  defined.

## Not ported

- FLHook's plugins other than `afk`.
- The death messages, the cheat detection that reads FLServer's memory.
- All hooks but the eight above: no character, launch, dock, damage or death events reach FLHook or
  its plugins, and no `Startup` plugin hook (its argument is FLServer's start-up structure).
- FLHook's memory patches of the original DLLs; the settings that only had a patch, among them the
  death-message switch, do nothing.
