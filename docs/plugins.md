# Plugin interface

The plugin interface loads HD Edition's single player console as a plugin. It is not a general
modding API (see [features beyond the original](MISSION.md#features-beyond-the-original)).

The headers are `src/include/Decomp/Plugin.h` (loading, the host table),
`src/include/Decomp/PluginClient.h` (the game) and `src/include/Decomp/PluginServer.h` (the
server). The console plugin in `plugins/console/` uses all three.

## What a plugin is

A plugin named `N` is one or two DLLs beside the EXE:

- `N_client.dll`, loaded by `freelancer.exe` (host `GAME`).
- `N_server.dll`, loaded by `Server.dll`: host `LOCAL_SERVER` in the single player server of
  `freelancer.exe`, host `DEDICATED_SERVER` in `FLServer.exe`.

A plugin may have only one of the two files.

## How the game finds and loads a plugin

Two keys of [`decomp_extended.ini`](ini/decomp_extended.md) list plugin names, separated by
commas:

| Key | Default | Read by |
|---|---|---|
| `[Plugins] game` | `console` | `freelancer.exe` (`N_client.dll`) and its single player server (`N_server.dll`) |
| `[Plugins] server` | empty | `FLServer.exe` (`N_server.dll`) |

To turn a plugin off, remove its name from the list. An empty value (`game =`) loads no plugin.

For each name the host checks the file before it runs any code of it. It maps the DLL as an image
resource and reads the data export `DecompPluginInfoData`. The host refuses the DLL, with a
warning in the log, when:

- the export is missing;
- its API major version differs from the host's, or its API minor version is newer;
- its build stamp is not empty and differs from the host's build stamp.

Then the host loads the DLL and calls `DecompPluginAttach`. A plugin that returns 0 declines the
host and is unloaded without a warning. The log gets `Plugin: N_client.dll attached (API 2.0,
host GAME)` for each plugin attached.

`DecompPluginDetach` runs when the host shuts down (the game at exit, the server before it logs
out the players). The plugin's hooks are removed before it is called, so no hook runs during or
after it. The host then unloads the DLL.

### Build stamp

A plugin that uses only the C functions of the interface leaves its stamp empty and runs with
every build of the same API version.

A plugin that also includes the decomp's C++ headers or imports its classes (for example
`pub::` functions from `Server.lib`) runs only with the build whose headers it was compiled with. Its project
imports `src/BuildStamp.targets`, which writes `DecompBuildStamp.h` with `DECOMP_BUILD_STAMP` (a
hash of every header under `src/include`) into the project's intermediate folder. The plugin
passes `DECOMP_BUILD_STAMP` as its stamp. Any change to a header under `src/include` changes the
stamp, so such a plugin is rebuilt with the game.
For C++ plugins, `DecompBuildStamp.h` checks that `_ITERATOR_DEBUG_LEVEL` matches the decomp
(1 in Release, 2 in Debug and DebugASan).

Such a plugin also uses the decomp's compiler settings. In Release the decomp compiles with
`_ITERATOR_DEBUG_LEVEL=1` (`src/Directory.Build.targets`), which gives every `std` container
one more pointer; a plugin built without it reads every field after a container (in `DamageList`,
`PlayerDB` and others) at the wrong offset. The project imports `src/Directory.Build.targets`,
and its static libraries are built with the same setting.

## Exports

| Export | Kind | Content |
|---|---|---|
| `DecompPluginInfoData` | data, `DecompPluginInfo` | `Size`, `ApiMajor`, `ApiMinor`, `BuildStamp`, `Name` (the name of the plugin's log lines) |
| `DecompPluginAttach` | `int __cdecl (const DecompPluginHost*)` | Registers hooks and keeps the host table. Returns 1 to stay loaded, 0 to decline the host. |
| `DecompPluginDetach` | `void __cdecl (void)` | Releases what the plugin holds. |

The macro `DECOMP_PLUGIN_DECLARE(name, stamp)` in one source file defines the data export and
declares the two functions.

The interface is C: `__cdecl` functions, structs that start with their size, and tables of
function pointers. No C++ object, memory ownership or exception crosses it. A text passed to a
plugin is valid only during that call. Every call is on the host's main thread (the server's
thread for the server hosts).

## The host table (`DecompPluginHost`)

| Member | Use |
|---|---|
| `Host` | `DECOMP_HOST_GAME`, `DECOMP_HOST_LOCAL_SERVER` or `DECOMP_HOST_DEDICATED_SERVER`. |
| `Plugin` | The plugin's handle for `Log` and `RegisterHook`. |
| `Log` | Writes one line after `Plugin <name>: ` to the log: `FLSpew.txt` in `freelancer.exe`, the console in `FLServer.exe`. |
| `RegisterHook` | Calls a function at a hook id and step (`BEFORE`, `AFTER`), by ascending priority. |
| `GetSetting` | Reads a `decomp_extended.ini` key as text. |
| `SetSetting` | Sets a `decomp_extended.ini` key with the file's rules for its type. |
| `RdlFromXml` | Encodes chat XML (`<RDL>` text) into the binary display list of a chat message. |
| `Client` | The game's functions (host `GAME`), else null. |
| `Server` | The server's functions (server hosts), else null. |

A hook function is `int __cdecl fn(void* context, void* args)`. `args` points to the payload of
the hook id. It returns `DECOMP_CONTINUE`, or `DECOMP_SKIP` in a `BEFORE` hook of a hook id that
can refuse: the remaining hooks of that step and the host's own action are then skipped.

## Game functions (`DecompClientApi`)

| Function | Use |
|---|---|
| `SetChatInSinglePlayer` | Opens the chat input and shows the chat window in single player, as in multiplayer. |
| `PostChat` | Shows a binary display list in the chat window. |
| `SubmitChat` | Sends text to the server as a chat line (target 0: the server's console channel). |
| `GetPlayerState` | Single player or not, ship in space or not, and the position of a targeted waypoint. |
| `GetValue`, `SetValue` | Reads or sets a runtime value by name: `collisions_off`, `no_damage`, `cruise_speed`, `cruise_accel_time`, `anomaly_max_velocity`, `visit_all`, `house_labels`, `patrol_path_filter`. |
| `LoadGame` | Single player: loads a save of the player's save folder, or the autosave. |
| `Launch` | Docked: launches as the nav bar's launch button does. |
| `PlayGameSound` | Plays a `sounds.ini` sound, or a voice's message. |
| `ShipAnimation` | In space: opens or closes the bay of the player's ship, or plays one of its animation scripts. |
| `NicknameID` | The id the game gives a nickname. |
| `EnterBase` | Single player, docked: goes to another base's start room, in another system too. |

## Server functions (`DecompServerApi`)

| Function | Use |
|---|---|
| `SendChat` | Sends a binary display list to one client, with no name before it and no hooks. |
| `SubmitChat` | Submits a chat line as if the sender had typed it, with routing and hooks. |
| `NextPlayer` | Walks the connected players by client id. |
| `GetPlayer` | Client id, system, base, ship, group, admin right and character name of a player. |
| `SaveGame` | Saves a player's game under a file name, with a description. |
| `MovePlayer` | Moves a player's ship in space to a position and orientation. |
| `GetLoadoutArchetype` | The ship archetype a loadout's `archetype` line names. |

## Hooks

### Game (`PluginClient.h`)

| Hook id | Step | When | Can refuse |
|---|---|---|---|
| `DECOMP_CLIENT_CHAT_SUBMIT` | `BEFORE` | Enter in the chat input with a non-empty line, before it is sent. A hook may change the target. | yes: the line is not sent |
| `DECOMP_CLIENT_SESSION_START` | `AFTER` | A single player or multiplayer session has started. | no |
| `DECOMP_CLIENT_SESSION_END` | `BEFORE` | The session ends; its server module is still loaded. | no |
| `DECOMP_CLIENT_FRAME` | `AFTER` | The end of every client frame, with the frame time. | no |

### Server (`PluginServer.h`)

| Hook id | Step | When | Can refuse |
|---|---|---|---|
| `DECOMP_SERVER_STARTUP_COMPLETE` | `AFTER` | The end of the server's startup. | no |
| `DECOMP_SERVER_UPDATE` | `BEFORE`, `AFTER` | Every server frame. | no |
| `DECOMP_SERVER_SUBMIT_CHAT` | `BEFORE`, `AFTER` | A chat line arrives, before slash commands and routing. A hook may change the target. `AFTER` runs also for a dropped line, with `Skipped` set. `Text` is null for a group control (0x10004). | yes: the line is dropped |
| `DECOMP_SERVER_CHAT_DELIVER` | `BEFORE` | One chat message goes to one client. `Partner` is the other player of a private message, else the channel id. | yes: this delivery is dropped |
| `DECOMP_SERVER_CONNECT` | `BEFORE`, `AFTER` | A client has connected. | no |

Chat calls nest: a hook may call `SubmitChat` or `SendChat`, and the hooks run again for that
line inside the outer call.

Two calls of a client have hooks, `BEFORE` and `AFTER`. A `BEFORE` hook can refuse the call; the
`AFTER` hooks then run with `Skipped` set. The payload is `DecompServerCallArgs`: `ClientID`, and
the fields of this table. `Info` points to a record of `Server/IServerTypes.h`.

| Hook id | Fields |
|---|---|
| `DECOMP_SERVER_GOOD_SELL` | Info GFGoodSellInfo. |
| `DECOMP_SERVER_LAUNCH_COMPLETE` | ObjectID the ship, Value the object it left. ClientID 0. In multiplayer once per launch, from the owner of the ship. |

The hook of damage runs for objects of players and of NPCs. `Damage` points to a `DamageList`
(`Common/DamageList.h`) that is valid only during the call.

| Hook id | Step | When | Can refuse |
|---|---|---|---|
| `DECOMP_SERVER_DAMAGE_ENTRY` | `BEFORE`, `AFTER` | A hit or an explosion lowers the hull or a shield of a ship or solar. A `BEFORE` hook may change `HitPts`. `AFTER` does not run for refused damage. Payload `DecompServerDamageArgs`. | yes: this damage is left out |

## Multiplayer

The console changes the game's state in single player. A multiplayer session must not inherit
those changes, so at the start of a multiplayer session, before the `SESSION_START` hooks, the
game writes back the original value of every key a plugin set with `SetSetting` and every value
it set with `SetValue`. Each restored value is logged (`Plugin value restored: ...`).

`SetSetting` refuses a key that client and server must agree on, except during
`DecompPluginAttach`.

## A minimal plugin

`hello_client.dll` answers the chat line `hello` in single player and keeps it from being sent.

```c
#include "Decomp/PluginClient.h"
#include <wchar.h>

DECOMP_PLUGIN_DECLARE("hello", "");

static const DecompPluginHost* s_Host;

static int __cdecl OnChatSubmit(void* context, void* args)
{
    const DecompChatSubmitArgs* chat = (const DecompChatSubmitArgs*)args;
    DecompClientPlayerState state = {sizeof(state)};
    s_Host->Client->GetPlayerState(&state);
    if (!state.SinglePlayer || wcscmp(chat->Text, L"hello") != 0)
        return DECOMP_CONTINUE;
    char rdl[256];
    unsigned int size = 0;
    if (s_Host->RdlFromXml(L"<RDL><PUSH/><TEXT>Hello.</TEXT><POP/></RDL>", rdl, sizeof(rdl), &size))
        s_Host->Client->PostChat(rdl, size);
    return DECOMP_SKIP;
}

int __cdecl DecompPluginAttach(const DecompPluginHost* host)
{
    if (host->Host != DECOMP_HOST_GAME || host->Client == 0)
        return 0;
    s_Host = host;
    host->Client->SetChatInSinglePlayer(1);
    host->RegisterHook(host->Plugin, DECOMP_CLIENT_CHAT_SUBMIT, DECOMP_HOOK_BEFORE, 0,
                       OnChatSubmit, 0);
    return 1;
}

void __cdecl DecompPluginDetach(void)
{
    s_Host = 0;
}
```

Build it as a 32-bit DLL with `src/include` on the include path, copy it beside the EXE and add
`hello` to `[Plugins] game`.
