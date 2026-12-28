# Plugin interface

The plugin interface loads HD Edition's single player console and its FLHook fork
([plugins/flhook](../plugins/flhook/README.md)) as plugins. It is not a general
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
| `[Plugins] server` | `flhook` | `FLServer.exe` (`N_server.dll`) |

To turn a plugin off, remove its name from the list. An empty value (`game =`) loads no plugin.

For each name the host checks the file before it runs any code of it. It maps the DLL as an image
resource and reads the data export `DecompPluginInfoData`. The host refuses the DLL, with a
warning in the log, when:

- the export is missing;
- its API major version differs from the host's, or its API minor version is newer;
- its build stamp is not empty and differs from the host's build stamp.

Then the host loads the DLL and calls `DecompPluginAttach`. A plugin that returns 0 declines the
host and is unloaded without a warning. The log gets `Plugin: N_client.dll attached (API 1.1,
host GAME)` for each plugin attached.

`DecompPluginDetach` runs when the host shuts down (the game at exit, the server at shutdown after
it has logged out the players).
The plugin's hooks are removed before it is called, so no hook runs during or after it. The host
then unloads the DLL.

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
and its static libraries are built with the same setting. FLHook in `plugins/flhook` does both
(its vcpkg triplet `x86-windows-decomp`).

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
| `RdlFromXml` | Encodes chat XML (`<RDL>` text as FLHook writes it) into the binary display list of a chat message. |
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
| `IsChatCommand` | Whether the server handles a chat line (the text after its `/`) as one of its own commands, such as `invite`, `join` or `teleport`. For a plugin that drops the commands it does not know. |
| `GetCharacterFileName` | The name of a character's file, without folder and `.fl`. |
| `GetGoodsForSale` | The ids of all goods a base sells, equipment and ships too. |
| `GetConnection` | A copy of the state of a client's connection: IP address, round trip time, counters of sent, repeated, lost and received data, send queue and link saturation. |
| `GetFrameTime` | The time of FLServer's last frame, the server load of its window. |
| `AddEquipment` | Gives a player on a base an item, mounted or as cargo. The client is told, and the cheat test before a save takes the item as rightly owned. |
| `SetEquipment` | Replaces the whole equipment and cargo of a player on a base in the same way. |
| `SaveCharacter` | Saves the selected character of a player now. |
| `ReadCharacterFile` | The decoded text of a character file, by the name from `GetCharacterFileName`. |
| `WriteCharacterFile` | Replaces the text of an existing character file. The next save of a character in the game overwrites it. |
| `MoveCharacter` | Gives a character another name, another account or both. The file, the account's list and the server's index change together; on a failure the character is unchanged. Nobody may be logged in on the accounts. |
| `CreateCharacter` | Creates a character in an account on which nobody is logged in. |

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
| `DECOMP_SERVER_SHUTDOWN` | `BEFORE` | The server is about to shut down. The logout and save of the players come after it, with all hooks. | no |
| `DECOMP_SERVER_UPDATE` | `BEFORE`, `AFTER` | Every server frame. | no |
| `DECOMP_SERVER_SUBMIT_CHAT` | `BEFORE`, `AFTER` | A chat line arrives, before slash commands and routing. A hook may change the target. `AFTER` runs also for a dropped line, with `Skipped` set. `Text` is null for a group control (0x10004). | yes: the line is dropped |
| `DECOMP_SERVER_CHAT_DELIVER` | `BEFORE` | One chat message goes to one client. `Partner` is the other player of a private message, else the channel id. | yes: this delivery is dropped |
| `DECOMP_SERVER_CONNECT` | `BEFORE`, `AFTER` | A client has connected. | no |
| `DECOMP_SERVER_CHARACTER_SAVE` | `BEFORE` | The server has written a character file, except for the lines that the hooks add with `WriteLine`, and has not replaced the previous file yet. The server ignores sections it does not know, and a save without the plugin has none of the added lines. | no |
| `DECOMP_SERVER_CONNECTION_LOST` | `BEFORE` | The connection of a logged in client is gone. A hook can set `DelayMs`: the player stays, with its ship in space, for that time, and `DECOMP_SERVER_DISCONNECT` and the logout follow. No other client gets the client id in the meantime. Not called when the server itself ends the session (a kick). | no |

Chat calls nest: a hook may call `SubmitChat` or `SendChat`, and the hooks run again for that
line inside the outer call.

The calls of a client have hooks, `BEFORE` and `AFTER`. They also run when the server makes the
same call for a client, for example to end a trade. A `BEFORE` hook can refuse the call; the
`AFTER` hooks then run with `Skipped` set. The payload is `DecompServerCallArgs`: `ClientID`, and
the fields of this table. `Info` points to a record of `Server/IServerTypes.h`.

| Hook id | Fields |
|---|---|
| `DECOMP_SERVER_LOGIN` | Info LoginInfo. |
| `DECOMP_SERVER_DISCONNECT` | Value FLConnection. In `BEFORE` the player is still there. |
| `DECOMP_SERVER_CHARACTER_INFO_REQUEST` | The client asks for its list of characters. Value 1: an empty list. |
| `DECOMP_SERVER_CHARACTER_SELECT` | Info CharacterID. |
| `DECOMP_SERVER_CREATE_CHARACTER` | Info CreateCharacterInfo. |
| `DECOMP_SERVER_DESTROY_CHARACTER` | Info CharacterID. |
| `DECOMP_SERVER_BASE_ENTER` | ObjectID the base. Not for a [refused report](security.md#player-reports). |
| `DECOMP_SERVER_BASE_EXIT` | ObjectID the base. |
| `DECOMP_SERVER_GOOD_SELL` | Info GFGoodSellInfo. |
| `DECOMP_SERVER_PLAYER_LAUNCH` | ObjectID the new ship. |
| `DECOMP_SERVER_LAUNCH_COMPLETE` | ObjectID the ship, Value the object it left. ClientID 0. In multiplayer once per launch, from the owner of the ship. |
| `DECOMP_SERVER_JUMP_IN_COMPLETE` | ObjectID the ship, Value the system. ClientID 0. In multiplayer once per jump, from the owner of the ship. |
| `DECOMP_SERVER_SYSTEM_SWITCH_OUT_COMPLETE` | ObjectID the ship. |
| `DECOMP_SERVER_SHIP_UPDATE` | ObjectID the ship, Info SPObjUpdateInfo. |
| `DECOMP_SERVER_MUNITION_COLLISION` | Info SPMunitionCollisionInfo. |
| `DECOMP_SERVER_SET_TARGET` | ObjectID the ship, Info SetTargetInfo. |
| `DECOMP_SERVER_ACTIVATE_EQUIP` | ObjectID the ship, Info ActivateEquipInfo. |
| `DECOMP_SERVER_ACTIVATE_CRUISE` | ObjectID the ship, Info ActivateCruiseInfo. |
| `DECOMP_SERVER_ACTIVATE_THRUSTERS` | ObjectID the ship, Info ActivateThrustersInfo. |
| `DECOMP_SERVER_GO_TRADELANE` | ObjectID the ship, Info GoTradelaneInfo. |
| `DECOMP_SERVER_STOP_TRADELANE` | ObjectID the ship, Value and SecondValue the rings. |
| `DECOMP_SERVER_TRACTOR_OBJECTS` | ObjectID the ship, Info TractorObjectsInfo. |
| `DECOMP_SERVER_JETTISON_CARGO` | ObjectID the ship, Info JettisonCargoInfo. |
| `DECOMP_SERVER_REQUEST_BEST_PATH` | Info the request, Value its size in bytes. |
| `DECOMP_SERVER_INITIATE_TRADE` | ObjectID the other client. |
| `DECOMP_SERVER_TERMINATE_TRADE` | Value TradeEndReason. |

The hooks of damage, death, docking and call signs run for objects of players and of NPCs.
`Damage` points to a `DamageList` (`Common/DamageList.h`) that is valid only during the call.

| Hook id | Step | When | Can refuse |
|---|---|---|---|
| `DECOMP_SERVER_DAMAGE_ENTRY` | `BEFORE`, `AFTER` | A hit or an explosion lowers the hull or a shield of a ship or solar. A `BEFORE` hook may change `HitPts`. `AFTER` does not run for refused damage. Payload `DecompServerDamageArgs`. | yes: this damage is left out |
| `DECOMP_SERVER_EXPLOSION_HIT` | `BEFORE` | An explosion (missile, mine, cruise disruptor) reaches a ship or solar. A hook may change the cause. Payload `DecompServerDamageArgs` without the fields of a part. | yes: it does no damage there |
| `DECOMP_SERVER_SHIP_DESTROYED` | `BEFORE` | A ship explodes or is removed. `Damage` is null when no damage destroys it. `HideDeathMessage` keeps the server from telling the players of the death. Payload `DecompServerShipDestroyedArgs`. | no |
| `DECOMP_SERVER_DOCK` | `BEFORE`, `AFTER` | A dock answers a ship that wants to dock. Payload `DecompServerDockArgs`. | no |
| `DECOMP_SERVER_CALL_SIGN` | `BEFORE` | An NPC line needs the formation, a number or the faction of a player. A hook may change them for this line. Payload `DecompServerCallSignArgs`. | no |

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
