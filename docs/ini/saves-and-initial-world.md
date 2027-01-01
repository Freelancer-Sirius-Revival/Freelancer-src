# Initial world, save games and new-character templates

`InitialWorld.ini` sets the starting faction relations and gate locks. Character templates supply the initial player data, and `.fl` saves record the state of each character. All three are INI text; saves can be [encoded](#container-format-of-fl-files). The guide [Saved games and character files](../architecture/saves-and-character-files.md) describes when the game saves and loads and how to edit a file.

**File locations**

The default user directory is `<Documents>\My Games\Freelancer`. [`[Paths]`](decomp_extended.md#paths) sets its folder names and whether the root is Documents or the folder above `EXE`.

| File | Where | Found by |
|---|---|---|
| `InitialWorld.ini` | Data folder | `freelancer.ini` `[Freelancer] initial_world` (server) and `[Data] Groups` (reputation); see [freelancer-ini.md](freelancer-ini.md) |
| Character saves `<name>.fl` | `Accts\<account folder>\` under the user directory in single player, `Accts\MultiPlayer\<account folder>\` on a multiplayer server | The account folder is the account name in single player and a hash of it in multiplayer. |
| `character_names.txt` | `Accts\MultiPlayer\` on a multiplayer server | Fixed name. The names of all characters, written by the server at its start ([`[Accounts] character_name_index`](decomp_extended.md#accounts)). |
| `Restart.fl`, `AutoSave.fl` | Single-player account folder | Reserved names by default (see below) |
| `NewCharacter.fl` (single-player), `MPNewCharacter.fl` (multiplayer), `NewPlayer.fl` | **directory of the running executable** | fixed names. The repository's `bin` folder contains `MPNewCharacter.fl` and `NewPlayer.fl`, but no `NewCharacter.fl`. |

## Container format of `.fl` files

All `.fl` loaders check the first four bytes to decide how to read the file.

| First bytes | Meaning |
|---|---|
| `FLS1` | The rest of the file is the INI text, encoded with a fixed position-dependent XOR ([SaveGame.cpp](../../src/Game/Server/SaveGame.cpp)). The original writes all saves in this form, the decomp only with [`[Saves] encrypt_saves = true`](decomp_extended.md#saves). |
| `FLSG` | The file is rejected. |
| anything else | Plain INI text. By default the game writes its saves in this form, and the templates such as `MPNewCharacter.fl` use it. |

After decoding, `INIReader::OpenMemory` applies the [text parsing rules](parsers.md). It does not accept BINI. In `[Player]`, a line with only `/*` starts a comment and a line with only `*/` ends it. The reader skips the lines between them. Comments can be nested. Saves store names and descriptions in hexadecimal (see `name` below).

## `InitialWorld.ini`

`InitialWorld.ini` is the only text INI in the original `DATA`. A new game or multiplayer character starts with the faction relations and gate locks defined here. Saves use the same section names to store subsequent changes.

| Reader | When | What it reads |
|---|---|---|
| `Reputation::Startup` ([Reputation.cpp](../../src/Game/Common/Reputation/Reputation.cpp)) | at startup, from `[Data] Groups = ...` (client and server) | the `[Group]` headers: group identity and string IDs |
| `LoadWorldState` ([IServerImpl.cpp](../../src/Game/Server/IServerImpl.cpp)) | multiplayer server startup; in single-player the same step runs on the loaded character save instead | `[Time]`, then `Reputation::LoadFeelings` (`rep` lines of `[Group]`), then the open reader is passed to all controllers with the *LoadGame* message |
| Content `GameSupport` (message *LoadGame*) | right after the above | `[DynBaseInfo]`, `[locked_gates]`, `[DynSysInfo]` (see below) |
| `PlayerDB::CreateRestartFile` ([PlayerDB.cpp](../../src/Game/Server/PlayerDB.cpp)) | creating `Restart.fl` | the whole file is copied verbatim behind the `NewPlayer.fl` template |

### `[Group]` (repeated, one per faction group)

**Keep the first four lines in this order.** `ReadGroupBlock` in [Reputation.cpp](../../src/Game/Common/Reputation/Reputation.cpp) reads the first two by position and checks the key names only on the third and fourth.

| Line (in this order) | Type | Default | Meaning / allowed values |
|---|---|---|---|
| 1. `nickname` | string (max 15 characters) | none | Nickname of the group. It must be the first line of the section, because the key name is not checked. If a nickname occurs again, the string IDs and the `visit` of the later section count. Two nicknames can in rare cases get the same 16-bit ID. Then choose another name. |
| 2. `ids_name` | int | 0 | String ID of the group's name. It must be the second line of the section, because the key name is not checked. |
| 3. `ids_info` | int | 0 | String ID of the infocard. It must be the third line of the section. A line with another key in this place is skipped and the ID is 0. |
| 4. `ids_short_name` | int | 0 | String ID of the short name. It must be the fourth line of the section. A line with another key in this place is skipped and the ID is 0. |
| `visit` | int | 0 | What the player knows about the group from the start, for the faction list of the player status. 0: the group is listed once the player has met it. 1: it is listed from the start. 128: it is never listed, even if a save has it as met. It can still become the affiliation of a player. It must be below the first four lines. The client reads it. New key of the decomp. |
| `rep` (repeated) | `[float, string]` | none | Relation of this group to another group: `rep = value, group`. Value goes from -1 (hostile) to 1 (friendly) and is not checked. Repeatable. Of two lines for the same group the first one counts. A group without a `rep` line logs "save game has corrupted reputation data". |

When loading a save, `LoadFeelings` treats the first value in each `[Group]` as the nickname regardless of the key name. A nickname that `InitialWorld.ini` does not define logs an error and its `rep` lines are ignored.

```ini
[Group]
nickname = grp_a
ids_name = 100001
ids_info = 100002
ids_short_name = 100003
visit = 1
rep = 0.5, grp_a
rep = -0.3, grp_b
```

### `[Time]`

Read by `LoadServerState` in [IServerImpl.cpp](../../src/Game/Server/IServerImpl.cpp).

| Key | Type | Default | Meaning |
|---|---|---|---|
| (first value) `seconds` | float | 0.0 | Elapsed game time in seconds. A new multiplayer world starts at 0, because `InitialWorld.ini` has no `[Time]`. Single player saves contain this line. First line of the section counts, whatever its key name is. |

### `[locked_gates]`

Jump gates and holes that are closed at the start of the game. The keys are those of the [same section in saves](missions-saves.md#locked_gates).

### `[DynBaseInfo]` and `[DynSysInfo]`

`LoadDynBaseInfo` ([BaseDB.cpp](../../src/Game/Content/Bases/BaseDB.cpp)) and `LoadDynSysInfo` ([SystemInfo.cpp](../../src/Game/Content/Universe/SystemInfo.cpp)) rebuild their tables from the universe when a game is loaded. `LoadDynBaseInfo` also looks up the first `nickname` of a `[DynBaseInfo]` section and discards the result; nothing reads `[DynSysInfo]`. The sections restore no state and can be omitted. The save functions of the original and the decomp write neither section.

| Section | Key | Type | Default | Meaning |
|---|---|---|---|---|
| `[DynBaseInfo]`, `[DynSysInfo]` | `nickname` | string | none | No effect. |

## Character save files (`[Player]`)

Every character file needs a `[Player]` section. `PlayerData::ReadCharacterFile` ([CharacterFile.cpp](../../src/Game/Server/CharacterFile.cpp)) reads each `[Player]` section into a record later copied to the live player. It resets defaults for each section, so the last values win. Key names are case-insensitive. Unknown keys are ignored.

Per-section defaults set at the start of every `[Player]`: position `0,0,0`, identity orientation, no system/base/location, empty description, `money = 1968`, `interface = 3`, empty weapon groups and visit table.

| Key | Type | Default | Meaning / allowed values | Written by saves |
|---|---|---|---|---|
| `name` | hex wide string | none | Name of the character. A name of only hexadecimal digits is read as UTF-16 with four digits per character. Any other name is read as plain text. | yes (hex) |
| `description` | hex wide string | empty | Description of the save, written like `name`. | when given |
| `descrip_strid` | int | 0 | String ID of the description. It replaces a text description. | when non-zero |
| `tstamp` | `[int, int]` | 0, 0 | Time of the save: high and low half of a Windows FILETIME. If one half is missing, both are 0. | yes |
| `ship_archetype` | id or nickname | none | Ship of the character: ID or nickname. An unknown ship logs an error and the character is not loaded. Line must come before `collision_group`. | yes |
| `system` | string | none | System in which the character is. An unknown name logs an error. | yes |
| `base` | string | none | Base at which the character is docked. An unknown name logs an error. Character is then docked at `last_base`, or at the home base of new characters. | when docked |
| `last_base` | string | none | Base that the character visited last. An unknown name logs an error. | multiplayer only |
| `location` | int | 0 | Room of the base in which the character is: ID of the room as a decimal number. `Deck2` becomes `Deck` after loading. | yes |
| `rank` | int | 0 | Rank of the character. | yes |
| `money` | float, stored as int | 1968 | Money in credits. | yes |
| `num_kills` | float, stored as int | 0 | Number of kills. | yes |
| `num_misn_successes` | float, stored as int | 0 | Number of missions completed. | yes |
| `num_misn_failures` | float, stored as int | 0 | Number of missions failed. | yes |
| `pos` | `[float, float, float]` | 0,0,0 | Position in the system in metres. | when in space |
| `rotate` | `[float, float, float]` | identity | Rotation of the ship about x, y and z in degrees. | when in space |
| `starting_ring` | id | none | Object of `system` at which the ship starts, such as a trade lane ring or docking ring. An unknown name logs an error and the ship starts at `pos`. | no |
| `group` / `initial_rep` | string | none | Character gets the reputation of a member of this group: each faction has the same attitude as towards the group. Values of 1.0 or higher become 0.95. **All earlier `house` lines are deleted.** | no |
| `rep_group` | string | `""` | Group to which the character belongs. Empty or unknown: no group. | yes |
| `house` | `[float, string]` (repeated) | none | Reputation of the character with one faction: `house = value, group`. Repeatable. | yes |
| `voice` | string (max 31 chars) | none | Voice of the character. | yes |
| `<part>` and `com_<part>` | string | none | Costume parts of the worn costume and of the comm (conversation) costume. `<part>` is one of `body`, `head`, `lefthand`, `righthand` (looked up in the body-part table), `accessory` (repeated, at most 8 per costume, looked up in the accessory table), `costume` (a whole costume nickname) or `hair` (obsolete: warns and is ignored). Matching is case-sensitive. A name that is not in the tables logs a warning and gives ID 0. | Appearance of the character: `<part>` on a base, `com_<part>` in the comm window. `<part>` is `body`, `head`, `lefthand`, `righthand`, `accessory` (at most 8) or `costume` (a whole costume). `hair` is obsolete and has no effect. Write the names in lower case. An unknown name logs a warning and the part is missing. |
| `equip` | `[arch, hardpoint, health]` (repeated) | none | Mounted equipment: `equip = equipment, hardpoint, health`. Repeatable. Equipment is an ID or a nickname. Without a hardpoint the item is inside the ship. Health is optional, 1 means undamaged. A line with unknown equipment is ignored and logged. | yes |
| `cargo` | `[arch, count, hardpoint, health, mission]` (repeated) | none | Item in the cargo hold: `cargo = item, count, hardpoint, health, mission`. Repeatable. Count is optional. `true` as last value marks a mission item. A line with an unknown item is ignored and logged. | yes |
| `base_equip`, `base_cargo` | as `equip`, `cargo` | none | Equipment and cargo that the character has stored at the base. Written like `equip` and `cargo`. | multiplayer only |
| `collision_group` | `[group nickname, health]` (repeated) | none | Damage of one part of the ship: `collision_group = group, health`. Repeatable. Line must come after `ship_archetype`. A line before it, or with a group that the ship does not have, is ignored and logs a warning. | yes |
| `base_collision_group` | as above | none | Damage of one part of the ship that is stored at the base. Written like `collision_group`. | multiplayer only |
| `hull_status` / `base_hull_status` | float | 1.0 | Hull health of the ship, from 0 to 1. `base_hull_status`: ship that is stored at the base. | `hull_status` when below 1, `base_hull_status` in multiplayer only |
| `wg` | raw line (repeated) | none | Weapon group of the character. Repeatable. Server sends the line to the client unchanged. | yes |
| `visit` | `[int, int]` (repeated) | none | System, object, zone or faction that the character has discovered: `visit = ID, flags`. Repeatable. ID is the ID of the nickname as a decimal number. For a faction it is the 16-bit ID of the group and the flags are 65 (1 discovered + 64 faction). Stock templates list systems. | yes |
| `log` | `[int, count, (data, tag, flags)*]` (repeated) | none | Entry of the mission log: ID of a text, number of values, then data, tag and flags of each value. Repeatable. Tag `0x21`: a further entry follows here instead of the data. Do not write this line by hand. | yes |
| `interface` | int | 3 | State of the client interface. Not validated. Client saves its own value here. | yes |

The loader checks neither the ranges of `rank`, `money`, counters and health values nor whether `location` belongs to `base`.

### Other sections of single-player saves

After `[Player]`, the server writes the Content controllers' *PlayerSave* sections, `[Time]`, one `[Group]` per faction, then the controllers' *SaveGame* sections. `Reputation::Save` writes the faction `nickname` followed by one `rep = <feeling>, <group>` line per relation.

The sections of the controllers are described on the page of [mission saves](missions-saves.md).

## New-character templates

`PlayerData::CreateNewCharacter` ([CharacterFile.cpp](../../src/Game/Server/CharacterFile.cpp)) copies `NewCharacter.fl` in single player or `MPNewCharacter.fl` in multiplayer, replacing placeholders in each section. It writes `<hash of the character name>.fl` in the account folder in the same form as a save.

The faction, package, home base and pilot must all exist in [`NewCharDB`](world-data.md). If all four lookups fail, the game creates no file. If only some fail, character creation leaves an empty file.

* Every line is copied as `key = value1, value2, ...`; a line with no value repeats the previous line's joined text, as in the original.
* A **value** that starts with `%` and equals one of the placeholders below (case-insensitive) is replaced; anything else is copied unchanged.
* A **key** `%%Package%%` is replaced by a `ship_archetype` line plus one `equip` / `cargo` line per entry of the package's loadout.

| Placeholder | Replaced by |
|---|---|
| `%%Name%%` | the chosen character name, hex-encoded as in `name` |
| `%%Faction%%` | the faction's reputation-group nickname |
| `%%Money%%` | the package's starting cash |
| `%%Base_Costume%%`, `%%Comm_Costume%%` | the pilot's body and comm costume nicknames |
| `%%Voice%%` | the pilot's voice nickname |
| `%%Home_System%%`, `%%Home_Base%%` | the nicknames of the home base's system and of the base (if the lookup fails the placeholder text stays) |

```ini
[Player]
name = %%NAME%%
rank = 0
money = %%MONEY%%
costume = %%BASE_COSTUME%%
com_costume = %%COMM_COSTUME%%
system = %%HOME_SYSTEM%%
base = %%HOME_BASE%%
house = 0.5, grp_a
%%PACKAGE%%
```

## `Restart.fl` and `AutoSave.fl`

* `PlayerDB::CreateRestartFile` appends the initial-world file (`initial_world`) to the decoded `NewPlayer.fl` template. By default, single player writes `Restart.fl` anew at every login.
* Single player saves automatically to `AutoSave.fl`. Multiplayer updates the selected character's own file.
* Under [`[Saves]`](decomp_extended.md#saves), set `reuse_restart_file = true` to keep an existing `Restart.fl`, as the original does. `restart_file_name` changes the reserved name without the `.fl` extension. The old name then counts as an ordinary save.

## Writers

`PlayerData::SerializeToFile` in [CharacterFile.cpp](../../src/Game/Server/CharacterFile.cpp) writes the `[Player]` section. In single player, `Server_SaveSinglePlayerState` adds `[Time]` and `[Group]`. Content controllers append their mission sections during `PLAYER_SAVE`. `PlayerData::CreateNewCharacter` and `PlayerDB::CreateRestartFile` use templates.

Multiplayer saves go to `temp.fl` first. The server replaces the character file only after the final write and close succeed. If the replacement fails, the server logs the error and keeps the previous save. Single player writes directly to the chosen slot.

## See also

* [parsers.md](parsers.md) for the reader grammar and the `FileMap`/`OpenMemory` behaviour.
* [server.md](server.md) for the server-side view of character files and templates.
* [world-data.md](world-data.md) for the `NewCharDB` table and the reputation groups.
* [missions-saves.md](missions-saves.md) and [missions.md](missions.md) for the mission and trigger sections stored in a save.
