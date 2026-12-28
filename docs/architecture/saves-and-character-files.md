---
title: Saved games and character files
summary: Where the .fl files of single player and multiplayer are, how they are named, what the server writes into them and when, how they are loaded, and how to edit one.
cover: media/saves-and-character-files/cover.svg
schematic: media/saves-and-character-files/schematic.svg
tags: [Multiplayer, Modding, Architecture]
audience:
  - contributors
  - modders
symbols:
  - PlayerData::SerializeToFile
  - PlayerData::WritePlayerSection
  - PlayerData::WriteSaveLocation
  - PlayerData::AutoSave
  - PlayerData::SaveGame
  - PlayerData::MissionSave
  - PlayerData::ReadCharacterFile
  - PlayerData::StartSelectedCharacter
  - PlayerData::ApplySavedCharacter
  - PlayerData::CreateNewCharacter
  - PlayerDB::CreateRestartFile
  - SaveFileBuffer
  - CSaveGameWriter
  - CharacterNameIndex
  - CNNLoadSave
depends_on: []
pipeline_test: false
---

## Scope

This guide documents the `.fl` files in which `Server.dll` stores a saved game of single player or a character of a multiplayer server: their folders and names, their sections, the moments at which they are written, the steps of a save and of a load, and what an edited file must contain.

| Part | Code | Decomp difference |
|---|---|---|
| Folders, names, encoding | [[Server_BuildAccountDir]], [[Server_HashedName]], [[SaveFileBuffer]], [[CSaveGameWriter]] in `Server.dll` | Plain text by default (`[Saves] encrypt_saves`) |
| Writing | [[PlayerData::SerializeToFile]] in `Server.dll`, the `PLAYER_SAVE` handlers in `Content.dll` | [GA-212](../retail_bugs_fixed.md#ga-212): the new file replaces the old one in one step. Plugins can add lines |
| Reading | [[PlayerData::ReadCharacterFile]], [[PlayerData::StartSelectedCharacter]] | Unknown entries are left out or reported ([list](#/guide/saves-and-character-files?section=wrong-entries-in-a-file)) |
| Load and save window | [[CNNLoadSave]] in `freelancer.exe` | none for the files |
| Character names at the server start | [[CharacterNameIndex]] | `character_names.txt` (`[Accounts] character_name_index`) |

[Save games and templates](../ini/saves-and-initial-world.md) is the reference of the `[Player]`, `[Time]` and `[Group]` keys and of the templates, [mission saves](../ini/missions-saves.md) that of the sections of `Content.dll`. [The connection guide](#/guide/server-connection-lifecycle) documents the login and the logout.

## Folders and file names

All files are below the user data folder, `My Games\Freelancer` in the user's documents by default ([`[Paths]`](../ini/decomp_extended.md#paths)).

| File | Single player | Multiplayer server |
|---|---|---|
| Account folder | `Accts\SinglePlayer` | `Accts\MultiPlayer\<length>-<CRC>` |
| Saved game or character | `Save<4 hex digits>.fl` | `<length>-<CRC>.fl` |
| Automatic save | `AutoSave.fl` | the file of the character |
| Start of a new game | `Restart.fl` | - |

**Single player.** The client logs in with the account name `SinglePlayer`, and the folder has the name of the account. [[PlayerData::SaveGame]] takes a random number for a new save and counts up to a free name. The name that the player types is not part of the file name. It is the `description` in the file. The game loads each `.fl` file of the folder, whatever its name is, so a save can be copied or renamed in the folder.

**Multiplayer.** [[Server_HashedName]] makes both names, that of the folder from the account name and that of the file from the character name: the length in hexadecimal, a hyphen and a CRC of the name in lower case. The character `Trent` has the file `05-754e3a0f.fl` on each server. `TRENT` gives the same file name, so the two cannot exist on one server. The other files of an account folder are described in [Account folder](#/guide/server-connection-lifecycle?section=account-folder).

:::excerpt Server_HashedName
caption: The name of an account folder and of a character file.
:::

### Plain and encoded files

[[SaveFileBuffer::Load]] reads both forms. A file that starts with `FLS1` is decoded, any other file is read as INI text ([container format](../ini/saves-and-initial-world.md#container-format-of-fl-files)).

| Program | Writes | Reads |
|---|---|---|
| Original game and server | `FLS1` | both |
| Decomp | plain text, `FLS1` with `[Saves] encrypt_saves = true` | both |
| Decomp server with FLHook | as the decomp. `disableCharfileEncryption` in `FLHook.json` replaces the setting when the file has the key | both |

Loading does not change a file. The next save writes the form of the program that runs, so the characters of an original server become plain text one after the other, and the original can load all of them again. A tool has to test the first four bytes of each file.

## Sections and their writers

A multiplayer character has the sections `[Player]` and `[mPlayer]`. The other sections of the table belong to single player.

| Section | Written by | Content |
|---|---|---|
| `[Player]` | [[PlayerData::WritePlayerSection]] | name, time, rank, reputation, money, costumes, location, ship, equipment, cargo, weapon groups, visited objects, mission log |
| `[mPlayer]` | [[CContentPlayerState::Save]] | statistics, docking permissions, rumours, visited systems and bases |
| `[StoryInfo]` | [[CStory::OnSave]] | story mission and stage |
| `[MissionState]` to `[BStoryMissionDone]` | [[CMissionScript::SaveMissionState]] | the running story mission |
| `[RandomMission]` | [[CDestroyMission::OnPlayerSave]] | the accepted random mission |
| `[Time]`, `[Group]` | [[Server_SaveSinglePlayerState]] | game time and the relations between the factions |
| `[locked_gates]` | `Content.dll` at `SAVE_GAME` | locked jump gates and holes |
| `[flhook]` | FLHook, only while it runs | settings of FLHook's plugins per character |

These `[Player]` keys decide where and with what the character starts:

| Key | Meaning |
|---|---|
| `base` | The character is docked at this base. The base also decides the system, and `system` is not used. For an unknown base see [Wrong entries in a file](#/guide/saves-and-character-files?section=wrong-entries-in-a-file). |
| `system`, `pos`, `rotate` | The place in space when the file has no `base`. The load window and the character list show the system of this key, also for a docked character. |
| `location` | The room of the base, single player only |
| `ship_archetype`, `equip`, `cargo` | Ship, mounted equipment, cargo. The game writes numeric IDs and reads numbers and nicknames. |
| `hull_status`, `collision_group` | Damage of the hull and of the parts of the ship. Without the keys the ship is undamaged. |
| `last_base`, `base_equip`, `base_cargo`, `base_hull_status`, `base_collision_group` | Multiplayer only: the base at which a destroyed ship starts again, with the equipment, cargo and damage of the last save at a base |
| `rank` | [[CContentPlayerState::RecalculateRank]] computes it again from money and ship at each load, so a changed value has no lasting effect. After the end of the story the rank can only rise. |

`name` and `description` are written as four hexadecimal digits per character. The reader also accepts plain text, unless it consists of hexadecimal digits only.

## When the server saves

`Server.dll` writes the files of both modes. In single player it runs in the process of the game.

| Event | Single player | Multiplayer |
|---|---|---|
| **Save Game** in the pause menu, only in a base | `Save<4 digits>.fl` or the selected file | - |
| Leaving a base | `AutoSave.fl` | character file |
| Arrival in another system | `AutoSave.fl` | character file |
| Landing at a base | - | character file |
| Return to the character list | - | character file |
| Disconnect, kick, server shutdown | - | character file |
| `Act_Save` of a mission script | `AutoSave.fl`, or a new save and a copy of it as `AutoSave.fl` when the action has a text | - |
| `SaveCharacter` of a [server plugin](../plugins.md#server-functions-decompserverapi) | - | character file |

The save at the launch has the `base`, so in single player the automatic save starts in the base that the player has left.

[[PlayerData::AutoSave]] writes no `AutoSave.fl`

- in a base with `autosave_forbidden = true` in `universe.ini` ([reference](../ini/world-data.md)),
- once after the player loads the automatic save, because the player leaves the present base for the load, and
- once after the message of a failed mission.

:::excerpt PlayerData::AutoSave
from: bool allowed = true
to: AutosaveSkipPending = false
caption: The conditions of the automatic save in single player.
:::

### Steps of one save

```mermaid
flowchart TD
  Cheat{"Multiplayer, docked:<br/>cheat detector"} -- fails --> Stop["no save, disconnect"]
  Cheat -- passes --> Dead["destroyed ship in multiplayer:<br/>ship of the last base"]
  Dead --> Open["open the file<br/>(multiplayer: temp.fl)"]
  Open --> Player["[Player]"]
  Player --> Content["PLAYER_SAVE:<br/>sections of Content.dll"]
  Content --> SP["single player:<br/>[Time], [Group], SAVE_GAME"]
  SP --> Plug["lines of plugins"]
  Plug --> Close["close, encode if FLS1"]
  Close --> Move["multiplayer: temp.fl<br/>replaces the character file"]
  %% anchor Cheat -> PlayerData::CheckForCheats
  %% anchor Dead -> PlayerData::ReloadShipData
  %% anchor Open -> PlayerData::SerializeToFile
  %% anchor Player -> PlayerData::WritePlayerSection
  %% anchor SP -> Server_SaveSinglePlayerState
  %% anchor Plug -> ServerPluginsCharacterSave
  %% anchor Close -> CSaveGameWriter::Close
  %% anchor Move -> PlayerData::SerializeToFile
```

Each save writes the whole file from the state in memory. Comments, unknown keys and unknown sections of the old file are lost.

[[PlayerData::WriteSaveLocation]] writes either `base` or `pos` and `rotate`. [Save at disconnect](#/guide/server-connection-lifecycle?section=save-at-disconnect) lists the cases of multiplayer. The [original cheat detector](../security.md#original-cheat-detector) tests only a docked character.

A save that fails leaves one of these lines in the log. In multiplayer the old character file stays, in single player the target file is lost after an error while writing.

| Log line | Cause |
|---|---|
| `Failed to open <file> for writing` | The file is locked or the folder cannot be written |
| `Error writing <file>` | The disk is full, for example |
| `Failed to replace <file> (Windows error <n>)` | Another program has the character file open |

## How a file is loaded

A file is read twice, at the login and at the selection of the character.

1. **Login.** [[PlayerData::LoginAccount]] reads all `.fl` files of the account folder. [[PlayerData::ReadCharacterFile]] turns each `[Player]` section into a record in memory. A file that it cannot read is missing in the list, with the line `Failed to load saved game <file>` in the log.
2. **List.** The client receives the records. The load window shows them with the newest `tstamp` first and `AutoSave.fl` before all others, the character list shows them by the column that the player sorts.
3. **Selection.** [[PlayerData::StartSelectedCharacter]] takes the `[Player]` data from the record and reads the file again for the other sections. [[PlayerData::ApplySavedCharacter]] makes the record the state of the player. `Content.dll` then loads its sections at `PLAYER_LOAD`.

After each save the server updates the record, so the record is equal to the file as long as no other program changes the file. A change of `[Player]` during a session has no effect, and the next save overwrites it.

In single player each load is a new login: the client closes the connection to its server, connects again and selects the save. `Restart.fl` is written anew at each login ([Restart.fl](../ini/saves-and-initial-world.md#restartfl-and-autosavefl)).

:::media media/saves-and-character-files/load_window_keys.png
caption: The load window with one selected save. The list shows the description, the frame on the left four keys of the file.
alt: Load window with the save SpacePilot. Frames mark the fields location, credits, level and ship, with the labels system, money, rank and ship_archetype.
symbols: [CNNLoadSave]
recipe: tools/harnesses/fl_probe/scenarios/scene_load_window.ini
:::

The save window has the same list. The game overwrites a save when the player selects it and keeps its name. With another name it writes a new file. An empty name gives the next number. The automatic save cannot be selected for this.

## Missions in a save

The state of missions exists only in single-player saves.

- **Story mission.** `[StoryInfo]` holds the name of the mission and the stage of the story. `[MissionState]` and the sections after it hold the active triggers, the ships, the objectives and the scenes that have not ended. A saved scene starts again from its beginning. [Trigger state in a save](#/guide/mission-scripting?section=trigger-state-in-a-save) describes what happens when the mission file has changed since the save.
- **`Act_Save`.** The save holds the trigger of the action as the only active trigger and no mission ships. The mission continues from this trigger.
- **Random mission.** `[RandomMission]` holds the offer: system, place, enemies, reward and the seed of the random numbers. The mission starts again from its beginning. A mission that has ended is not written. [The section](../ini/random-missions.md#randommission-save-section) lists the keys.

> **Original bugs, fixed in the decomp:** [GA-016](../retail_bugs_fixed.md#ga-016), [GA-014](../retail_bugs_fixed.md#ga-014), [GA-281](../retail_bugs_fixed.md#ga-281)
>
> Three bugs damage the save of a mission:
>
> - **GA-016.** After loading a mission with meta behaviours for several ships, each ship has the behaviour of the first one.
> - **GA-014.** A `%` in an `MB_GotoGuide` or `MB_DockGuide` line is taken as a format, so the save is damaged or the game crashes.
> - **GA-281.** After a save in space, a formation with a new leader flies with the order of the mission file, not with the present one.

## State that is not saved

| State | After the load |
|---|---|
| NPC ships, loot and shots | The population of the system is created anew. The ships of a story mission are saved with the mission. |
| Speed of the player's ship, charge of the shield and the power plant | The file has no keys for them. |
| Group, trade in progress | Both end with the logout. |
| Missions in multiplayer | The character has no mission. |
| Game time, relations between factions and locked gates in multiplayer | The server reads `InitialWorld.ini` at its start. |
| Options and key map | They are in other files of the user data folder and apply to all saves. |

## New characters and new games

Both templates are in the folder of the program (`bin` in the decomp, `EXE` in the original).

| Template | Used for | Copied by |
|---|---|---|
| `NewPlayer.fl` | `Restart.fl`, the start of the single-player campaign, together with the file `initial_world` | [[PlayerDB::CreateRestartFile]] |
| `MPNewCharacter.fl` | each new multiplayer character, on the server | [[PlayerData::CreateNewCharacter]] |

`MPNewCharacter.fl` contains placeholders such as `%%MONEY%%` and `%%PACKAGE%%`. Their values are in `DATA\CHARACTERS\newcharacter.ini`: `[Faction]` names the home base, `[Package]` the ship, its loadout and the money, `[Pilot]` the costume ([placeholders](../ini/saves-and-initial-world.md#new-character-templates)). A change of the start therefore belongs in one of two places:

- Ship, equipment, money and base: `newcharacter.ini`. Client and server read the file, because the client shows the choices.
- Reputation (`house`), known systems (`visit`), voice, rank: `MPNewCharacter.fl` on the server.

The stock template has the line `;initial_rep = %%FACTION%%` as a comment and a `house` line for each faction. `initial_rep` deletes all `house` lines before it.

`NewPlayer.fl` is encoded in the original and in the decomp. A plain text file in its place works too.

## Characters on a server

| Action | Effect on the files |
|---|---|
| Server start | [[PlayerDB::Init]] reads the names of all accounts and characters. The log has the line `<n> accounts with <n> characters in <n> ms, <n> names from the index`. |
| New character | A new file from the template. The server refuses a name whose file name exists in any account. |
| Delete, by the player or in FLServer | The file is deleted. FLServer computes the file name from the character name. |
| Ban | A file `banned` in the account folder. The server looks for it at its start, so a file made by hand works after a restart. |

FLServer's dialogs, the kick and the deletion of an account are described in [Kick, ban and account deletion](#/guide/server-connection-lifecycle?section=kick-ban-and-account-deletion-in-flserver).

**Name index.** The names are needed to refuse a name that exists. [[CharacterNameIndex]] keeps them in `Accts\MultiPlayer\character_names.txt`, one line per character: write time and size of the file, name in hexadecimal, folder and file name. At the start the server opens only the files whose time or size differs from the line. The index can be deleted at any time and is then made anew. It has no data that is not in the character files, so a backup does not need it.

```ini
character names 1: time size name save
1798335084 3962 0066006c005f00700072006f00620065005f00700069006c006f0074 23-0b74333b\0e-aa5dab02.fl
```

## Editing a file

1. Single player: leave the game. Multiplayer: the player must be logged out, or the server stopped. [A server plugin](../plugins.md#server-functions-decompserverapi) can read and write the files of a running server.
2. Copy the file.
3. If the file starts with `FLS1`, decode it, or let the decomp save it once.
4. Change the text. Keep the encoding of the file: ANSI, without a byte order mark.
5. Load the character and look for errors in the log: `FLSpew.txt` in single player, the console of FLServer in multiplayer.

To rename a multiplayer character, change `name` and the file name together. With an old file name the character can be played, but FLServer does not find its file when it deletes the character, and the name is not protected against a second character.

### Example: a character moves to another base with another ship

The character is docked at Planet Manhattan with a Patriot. The edited file puts it on Planet New London with a Cavalier.

```ini
; before
system = Li01
base = Li01_01_Base
ship_archetype = 2151746432
; after
system = Br01
base = Br01_01_Base
ship_archetype = br_fighter
```

These lines change with them:

- `equip`: all lines are replaced. The hardpoints and the engine and power plant belong to one ship. The `addon` lines of the ship's package in `DATA\EQUIPMENT\goods.ini` have the internal equipment, the shield and the lights, here those of `bf_package`. Guns are added on the `HpWeapon` hardpoints.
- `last_base` and all `base_` lines: they are deleted. The launch writes them again. For a character in space they are changed instead: when its ship is destroyed, the server takes the equipment from `base_equip`, and without these lines the character loses all mounted equipment.
- `location`, `hull_status`, `collision_group`: they are deleted. They belong to the old base and to the old ship.
- `wg`: the lines are deleted when the new ship has other weapon hardpoints.

The new `equip` lines, without the thruster and the other lights:

```ini
equip = ge_bf_engine_01
equip = br_fighter_power01
equip = ge_s_scanner_01
equip = ge_s_tractor_01
equip = shield01_mark03_lf, HpShield01
equip = br_gun01_mark01, HpWeapon01
equip = br_gun01_mark01, HpWeapon02
equip = LargeWhiteSpecial, HpHeadlight
equip = contrail01, HpContrail02
```

:::media media/saves-and-character-files/moved_character.png
caption: The same character after loading, on the left with the original file, on the right with the edited one.
alt: On the left the city view of Planet Manhattan, on the right that of Planet New London.
symbols: [PlayerData::ApplySavedCharacter]
recipe: tools/harnesses/fl_probe/scenarios/scene_character_edit.ini
:::

At the launch the server saves the character. The new file has numeric IDs for the ship and the equipment, `last_base = Br01_01_Base` and the `base_` lines.

The cheat detector compares ship, equipment and worth with those at the entry of the base, so it accepts an item that the base does not sell and any amount of money. It still tests the class of guns and shields and the size of the cargo. When a test fails at the launch, the server disconnects the player and saves nothing.

## Wrong entries in a file

| Entry | Effect | Log line |
|---|---|---|
| No `[Player]`, or a file that starts with `FLSG` | Not in the list | `Failed to load saved game <file>` |
| Unknown `ship_archetype` | Not in the list | `[Player] ship_archetype = <name> names no ship; the character is not loaded` |
| Unknown `base` | The character is docked at `last_base`. If this base is unknown too or missing, the character is docked at the home base of new characters, `Li01_01_Base` in the original data. The base decides the system. The file keeps the unknown name until the next save. | `[Player] base = <name> is no base of the game; the character is docked at <base>` |
| Unknown `system` | No effect with a valid `base`. Without one the character is in the list but cannot be selected | `has invalid system name (<name>) in player file` |
| Unknown `equip` or `cargo` | The item is left out | `[Player] equip = <name> names no equipment; the item is left out` |
| `collision_group` before `ship_archetype`, or of another ship | The line is skipped | `collision_group <name> specified BEFORE ship. Skipping.` or `collision_group(<name>) not found on ship(<ship>). Skipping.` |
| Unknown costume part or accessory | The part is missing | `invalid costume part (<name>)` or `invalid accessory (<name>)` |
| `location` that is no room | The start room of the base. Multiplayer ignores each `location`. | `Location <id> of the player is no room of any base` or `Invalid non-empty location <id> in multiplayer` |
| `[Group]` with an unknown faction | Its `rep` lines are ignored | `[Group] <name> names no group of the [Data] groups file` |

The next save writes the character without the entries that were left out. The server does not test numbers: `money`, `hull_status` and the counters are taken as they are.

> **Original bugs, fixed in the decomp:** [GA-236](../retail_bugs_fixed.md#ga-236), [GA-012](../retail_bugs_fixed.md#ga-012), [CB-135](../retail_bugs_fixed.md#cb-135), [CA-014](../retail_bugs_fixed.md#ca-014), [GA-250](../retail_bugs_fixed.md#ga-250)
>
> In the original an unknown `base` puts the character into space in `system` at `pos` (GA-250). A docked character has no `pos` and starts at the centre of the system, where most systems have their sun, so the ship is destroyed. These entries crash the game or the server:
>
> - **GA-236.** More `house` lines than there are factions.
> - **GA-012.** A `Mission` name of 32 or more characters in `[StoryInfo]`.
> - **CB-135.** A save with an unknown ship, when it is selected in the load window.
> - **CA-014.** A destroyed `collision_group` that the ship does not have, when the ship is shown in a base.
