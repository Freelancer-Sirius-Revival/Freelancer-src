# Initial world, save games and new-character templates

`InitialWorld.ini` sets the starting faction relations and gate locks. Character templates supply the initial player data, and `.fl` saves record the state of each character. `INIReader` reads all three as INI text after any decoding.

**File locations**

The default user directory is `<Documents>\My Games\Freelancer`. [`[Paths]`](decomp_extended.md#paths) sets its folder names and whether the root is Documents or the folder above `EXE`.

| File | Where | Found by |
|---|---|---|
| `InitialWorld.ini` | Data folder | `freelancer.ini` `[Freelancer] initial_world` (server) and `[Data] Groups` (reputation); see [freelancer-ini.md](freelancer-ini.md) |
| Character saves `<name>.fl` | `Accts\<account folder>\` under the user directory in single player, `Accts\MultiPlayer\<account folder>\` on a multiplayer server | The account folder is the account name in single player and a hash of it in multiplayer. |
| `Restart.fl`, `AutoSave.fl` | Single-player account folder | Reserved names by default (see below) |
| `NewCharacter.fl` (single-player), `MPNewCharacter.fl` (multiplayer), `NewPlayer.fl` | **directory of the running executable** | fixed names. The repository's `bin` folder contains `MPNewCharacter.fl` and `NewPlayer.fl`; `NewCharacter.fl` is not present in this checkout. |

## Container format of `.fl` files

All `.fl` loaders check the first four bytes to decide how to read the file.

| First bytes | Meaning |
|---|---|
| `FLS1` | the rest of the file is the INI text, obfuscated with a fixed position-dependent XOR (see [SaveGame.cpp](../../src/Game/Server/SaveGame.cpp)). Every save the game writes is stored this way, in single-player and multiplayer alike. |
| `FLSG` | rejected: the file is treated as unreadable. |
| anything else | the file is plain INI text from byte 0. Hand-written templates such as `MPNewCharacter.fl` use this form. |

After decoding, `INIReader::OpenMemory` applies the [text parsing rules](parsers.md). It does not accept BINI. The `[Player]` reader also recognises `/*` and `*/` as keys that start and end nested comments and skips all keys inside them. Saves store names and descriptions in hexadecimal (see `name` below).

## `InitialWorld.ini`

`InitialWorld.ini` is the only text INI in the original `DATA`. A new game or multiplayer character starts with the faction relations and gate locks defined here. Saves use the same section names to store subsequent changes.

| Reader | When | What it reads |
|---|---|---|
| `Reputation::Startup` ([Reputation.cpp](../../src/Game/Common/Reputation/Reputation.cpp)) | at startup, from `[Data] Groups = ...` (client and server) | the `[Group]` headers: group identity and string IDs |
| `Server_LoadWorldState` ([IServerImpl.cpp](../../src/Game/Server/IServerImpl.cpp)) | multiplayer server startup; in single-player the same step runs on the loaded character save instead | `[Time]`, then `Reputation::LoadFeelings` (`rep` lines of `[Group]`), then the open reader is passed to all controllers with the *LoadGame* message |
| Content `GameSupport` (message *LoadGame*) | right after the above | `[DynBaseInfo]`, `[locked_gates]`, `[DynSysInfo]` (see below) |
| `PlayerDB::CreateRestartFile` ([PlayerDB.cpp](../../src/Game/Server/PlayerDB.cpp)) | creating `Restart.fl` | the whole file is copied verbatim behind the `NewPlayer.fl` template |

### `[Group]` (repeated, one per faction group)

**Keep the first four lines in this order.** `Reputation::Startup` reads the first two by position and checks the key names only on the third and fourth.

| Line (in this order) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| 1. `nickname` | string (max 15 characters) | none | Group nickname. Its 16-bit group ID is a lower-cased CRC of the name (`MakeID`), so two nicknames with equal CRC would collide. The key name is not checked. | [Reputation.cpp](../../src/Game/Common/Reputation/Reputation.cpp) (`ReadGroupBlock`) |
| 2. `ids_name` | int | 0 | String-resource ID of the group's name. The key name is not checked. | same |
| 3. `ids_info` | int | 0 | String-resource ID of the group's infocard. Only taken if this line's key is `ids_info`; otherwise 0 (the line is consumed either way). | same |
| 4. `ids_short_name` | int | 0 | String-resource ID of the short name. Same rule as `ids_info`. | same |
| `rep` (repeated) | `[float, string]` | none | `rep = <feeling>, <other group nickname>`: how this group feels about the other (a signed fraction; not range-checked). **Not read at startup**; `LoadFeelings` reads them when a world or save is loaded. For each group the first `rep` towards a given other group wins. A group with no `rep` line logs "save game has corrupted reputation data". | `Reputation::LoadFeelings` |

When loading a save, `LoadFeelings` treats the first value in each `[Group]` as the nickname regardless of the key name. It skips unknown groups and reads only `rep` entries for known groups.

```ini
[Group]
nickname = grp_a
ids_name = 100001
ids_info = 100002
ids_short_name = 100003
rep = 0.5, grp_a
rep = -0.3, grp_b
```

### `[Time]`

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| (first value) `seconds` | float | 0.0 | Elapsed game time. The reader takes the first value of the section and ignores the key name. `InitialWorld.ini` has no `[Time]`, so a new multiplayer world starts at 0; saves written in single-player contain `seconds = <float>`. | [IServerImpl.cpp](../../src/Game/Server/IServerImpl.cpp) |

### `[locked_gates]`

Jump gates and holes that are closed at the start of the game. Read by `LoadContentGateLocks` ([GateLocks.cpp](../../src/Game/Content/SpaceSupport/GateLocks.cpp)) on the *LoadGame* message; the writer in the same file emits the same section into saves.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `locked_gate` | id (repeated) | none | Hashed ID of a gate/hole object, written as a decimal number (values above 2^31 are normal; a trailing `; nickname` comment documents it). Locks the gate for the player. | same |
| `npc_locked_gate` | id (repeated) | none | Same, but the lock applies to NPC ships. | same |

### `[DynBaseInfo]` and `[DynSysInfo]`

Read by `LoadDynBaseInfo` ([BaseDB.cpp](../../src/Game/Content/Bases/BaseDB.cpp)) and `LoadDynSysInfo` ([SystemInfo.cpp](../../src/Game/Content/Universe/SystemInfo.cpp)). Both loaders rebuild their tables from the universe, then look up only the first `nickname` in the section and discard the result. Both sections can be omitted. The save functions of the original and the decomp write neither section. See also [systems-and-bases.md](systems-and-bases.md).

## Character save files (`[Player]`)

Every character file needs a `[Player]` section. `PlayerData::LoadSaveRecord` ([CharacterFile.cpp](../../src/Game/Server/CharacterFile.cpp)) reads each `[Player]` section into a record later copied to the live player. It resets defaults for each section, so the last values win. Key names are case-insensitive. Unknown keys are ignored.

Per-section defaults set at the start of every `[Player]`: position `0,0,0`, identity orientation, no system/base/location, empty description, `money = 1968`, `interface = 3`, empty weapon groups and visit table.

| Key | Type | Default | Meaning / allowed values | Written by saves |
|---|---|---|---|---|
| `name` | hex wide string | none | Character name. If the text consists only of hexadecimal digits it is decoded as four hex digits per UTF-16 code unit; otherwise it is taken as plain multibyte text. | yes (hex) |
| `description` | hex wide string | empty | Save description, same encoding as `name`. | when given |
| `descrip_strid` | int | 0 | String-resource ID used instead of a text description. | when non-zero |
| `tstamp` | `[int, int]` | 0, 0 | Save time as the high and low 32-bit halves of a Windows FILETIME. Both must be present, otherwise both are 0. | yes |
| `ship_archetype` | id or nickname | none | Ship archetype: a decimal ID, or if that parses as 0 a nickname that is hashed and resolved. The ship's undamaged collision-group list is loaded. Must precede `collision_group`. | yes |
| `system` | string | none | System nickname; unknown names log an error. | yes |
| `base` | string | none | Base nickname the character is docked at; unknown names log an error. | yes |
| `last_base` | string | none | Last visited base; unknown names log an error. | yes |
| `location` | id | 0 | Location ID inside the base (hash); a `Deck2` location is replaced by `Deck` after loading. | yes |
| `rank` | int | n/a | Rank. | yes |
| `money` | float, stored as int | 1968 | Cash. | yes |
| `num_kills` | float, stored as int | n/a | Kill counter. | yes |
| `num_misn_successes` | float, stored as int | n/a | Missions succeeded. | yes |
| `num_misn_failures` | float, stored as int | n/a | Missions failed. | yes |
| `pos` | `[float, float, float]` | 0,0,0 | Position in the system. | yes |
| `rotate` | `[float, float, float]` | identity | Orientation as Euler angles, converted to a matrix. | yes |
| `starting_ring` | id | none | Trade lane ring nickname, hashed. | no |
| `group` / `initial_rep` | string | none | Templates use the named group's standing with each faction as the character's initial reputation. Values of 1.0 or higher become 0.95. **This clears all earlier `house` entries.** | no |
| `rep_group` | string | `""` | The character's own affiliation group. An empty value resolves the empty name. | yes |
| `house` | `[float, string]` (repeated) | none | `house = <feeling>, <group nickname>` sets the character's reputation with one faction. | yes |
| `voice` | string (max 31 chars) | none | Voice nickname. | yes |
| `<part>` and `com_<part>` | string | none | Costume parts of the worn costume and of the comm (conversation) costume. `<part>` is one of `body`, `head`, `lefthand`, `righthand` (looked up in the body-part table), `accessory` (repeated, looked up in the accessory table), `costume` (a whole costume nickname) or `hair` (obsolete: warns and is ignored). Matching is case-sensitive. A name the tables do not know warns and yields ID 0. | the four parts only |
| `equip` | `[arch, hardpoint, health]` (repeated) | none | Mounted equipment. `arch` is a decimal ID or a nickname; an empty hardpoint makes the item internal; `health` is optional (float). | yes |
| `cargo` | `[arch, count, hardpoint, health, mission]` (repeated) | none | Cargo item; `count` is optional; `mission` is a bool. | yes |
| `base_equip`, `base_cargo` | as `equip`, `cargo` | none | The same lists for the character's equipment as stored at the base. | yes |
| `collision_group` | `[group nickname, health]` (repeated) | none | Damage state of one of the ship's collision groups. Ignored with a warning when it appears before `ship_archetype` or names a group the ship lacks. | yes |
| `base_collision_group` | as above | none | Same, for the base-stored ship. | yes |
| `hull_status` / `base_hull_status` | float | n/a | Hull health of the current / base-stored ship. | yes |
| `wg` | raw line (repeated) | none | Weapon-group definitions: each whole line is appended to the weapon-group text and sent to the client unparsed. | yes |
| `visit` | `[id, int]` (repeated) | none | `visit = <ID>, <flags byte>`: one entry of the visited table (the shipped templates list star systems). | yes |
| `log` | `[id, count, (data, tag, flags)*]` (repeated) | none | One mission-log entry as a nested format string: a mad-lib ID, the number of values, then three ints per value (data, tag, flag byte). Tag `0x21` means the data is itself a nested entry that follows inline. | yes |
| `interface` | int | 3 | Interface state value passed to the client; not validated. | yes |
| `logid` | n/a | n/a | Tested and ignored. | no |

The loader checks neither the ranges of `rank`, `money`, counters and health values nor whether `location` belongs to `base`.

### Sections the single-player server appends

After `[Player]`, the server writes the Content controllers' *PlayerSave* sections, `[Time]`, one `[Group]` per faction, then the controllers' *SaveGame* sections. `Reputation::Save` writes the faction `nickname` followed by one `rep = <feeling>, <group>` line per relation.

Each controller rewinds the reader on load. The order of sections **within** a controller can still matter. For example, `[NNObjective]` must follow `[MissionState]`. See the [mission save formats](missions-saves.md), [mission scripts](missions.md) and [random missions](random-missions.md) for details.

| Section | Keys as read | Reader |
|---|---|---|
| `[mPlayer]` | `locked_gate` (id, repeated), `vnpc` `[4 ints]` (repeated), `can_dock` (bool), `dock_exception` (int, repeated), `can_tl` (bool), `tlr_exception` `[int, int]` (repeated), `rumor` `[int, int]` (repeated); the statistics keys `ship_type_killed` `[type, count]`, `rm_completed` / `rm_aborted` / `rm_failed` `[mission type, count]`, `total_cash_earned` (float), `total_time_played` (float), `sys_visited`, `base_visited`, `holes_visited` (id, repeated) | `CContentPlayerState::Load`, `ContentPlayerStats::LoadValue` in [ContentPlayerStateLoad.cpp](../../src/Game/Content/Core/ContentPlayerStateLoad.cpp) |
| `[RandomMission]` | `type` (string; selects the random-mission loader, which then reads its own keys) | `CContentPlayerState::Load` |
| `[StoryInfo]` | Put `Mission` (controller name or `No_Mission`) before `MissionNum` (campaign stage). Only [`GenericMission`](../architecture/mission-scripting.md#loading-a-custom-mission-from-a-save) takes a second value, the INI path. Saving in game drops that path. Other keys are `delta_worth` (float), `ship_bought` (bool) and `debug` (bool). | `CStory::OnLoad` and `CStory::OnSave` in [Story.cpp](../../src/Game/Content/Missions/Story.cpp#L373) |
| `[Mission01aSave]`, `[Mission01bSave]` | `MissionStateNum` (int) | [StoryMissions.cpp](../../src/Game/Content/Missions/StoryMissions.cpp) |
| `[MissionState]` | `rtc` `[script path, bool]`, `ambi_scene` `[path, room id, base id]`, `friendly_fire_excused` (label), `mission_accepted` (bool), `att_clamp`, `tradelane_attacks`, `scan_clamp`, `gcs_clamp`, `random_pop`, `hostile_clamp` (bool each), `msn_offer`, `msn_title` (int), `nnpath` (compound line). The writer also emits `story_cue`, which no reader consumes. Reading stops at a `[BStoryMissionDone]` marker. | `CMissionScript::LoadMissionState` in [MissionScript.cpp](../../src/Game/Content/Missions/MissionScript.cpp) |
| `[TriggerSave]` | `trigger` (id, repeated): an active trigger. After it, the trigger's condition reads its own saved state from the same reader; the condition writers emit lines such as `Cnd_Timer` or `Cnd_DistShip` (see [MissionCnd.cpp](../../src/Game/Content/Missions/MissionCnd.cpp)) | same |
| `[NNObjective]` | `nickname` (id), `type` (number or `navmarker`, `base`, `ids`, `rep_inst`, followed by that objective type's own parameters), `state` (number, or `ACTIVE` / `HIDDEN`), `hidden` (bool). Only read after a `[MissionState]` was seen. | `LoadNNObjective` in [MissionObjective.cpp](../../src/Game/Content/Missions/MissionObjective.cpp) |
| `[RandomEncounter]` | `nickname` (string), `enabled` `[bool, npc count]`, `encounter_type` (`TL_Attack` or `SP_Attack`, only for the entry named `RandomMission`; the encounter's own parameters follow) | `CMissionObject::LoadRandEncsSave` in [MissionObjectSave.cpp](../../src/Game/Content/Missions/MissionObjectSave.cpp) |
| `[MObjective]`, `[MetaBehavior]` | objective/behaviour lists in the mission-script directive format | `LoadObjList`, `LoadMetaBehavior` |
| `[MsnShipSave]` | `nickname` (string), `npc` (id), `random_name`, `jumper`, `original_jump_flag` (bool), `label` (id, repeated), `ol_priority`, `hit_pts` (int), `radius` (float) | `LoadMissionSave` in [MissionObjectSave.cpp](../../src/Game/Content/Missions/MissionObjectSave.cpp) |
| `[MsnWingSave]` | `nickname`, `position` `[3 floats]`, `orientation` `[9 floats]`, `arrival_obj` (id), `formation` (id); the writer's `ship` lines are not read here (the ships come from the preceding `[MsnShipSave]` blocks) | same |
| `[MsnRandEncSave]` | `rand_enc_owner` (id), `position` `[3 floats]`, `orientation` `[9 floats]`, `ol_priority`, `hit_pts`, `num_ships` (int), `ship_type` (up to 32 ids, ended by `END`), `names` (up to 32 names, ended by `END`) | same |
| `[MsnSolarSave]` | `solar_name` (string, repeated) | same |
| `[MarkObj]` | `name` (string, repeated) | same |
| `[Invulnerables]` | `invulnerable` `[name, seconds float, bool]` (repeated) | same |
| `[Decloaked]` | `decloaked` (name, repeated) | same |
| `[MsnVibeInfo]` | `vibe` `[name A, name B, rep A id, rep B id, attitude float]` (repeated); the name `empty` leaves that side unnamed | `CMissionObject::LoadVibeInfos` |

## New-character templates

`PlayerData::CreateNewCharacter` ([CharacterFile.cpp](../../src/Game/Server/CharacterFile.cpp)) copies `NewCharacter.fl` in single player or `MPNewCharacter.fl` in multiplayer, replacing placeholders in each section. It writes `<hash of the character name>.fl` in the account folder and encodes it like any other save.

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

* [`PlayerDB::CreateRestartFile`](../../src/Game/Server/PlayerDB.cpp#L1331) appends the initial-world file (`initial_world`) to the decoded `NewPlayer.fl` template. By default, single player writes `Restart.fl` anew at every login.
* Single player saves automatically to `AutoSave.fl`. Multiplayer updates the selected character's own file.
* Under [`[Saves]`](decomp_extended.md#saves), set `reuse_restart_file = true` to keep an existing `Restart.fl`, as the original does. `restart_file_name` changes the reserved name without the `.fl` extension. The old name then counts as an ordinary save.

## Writers

[PlayerData::SerializeToFile](../../src/Game/Server/CharacterFile.cpp) writes the `[Player]` section. In single player, `Server_SaveSinglePlayerState` adds `[Time]` and `[Group]`. Content controllers append their mission sections during `PLAYER_SAVE`. `PlayerData::CreateNewCharacter` and `PlayerDB::CreateRestartFile` use templates.

By default the file stays in plain text. With `[Saves] encrypt_saves = true`, the server reads back the text, applies XOR encoding and writes the `FLS1` prefix followed by the encoded bytes, as the original does.

Multiplayer saves go to `temp.fl` first. The server replaces the character file only after the final write and close succeed. If the replacement fails, the server logs the error and keeps the previous save. Single player writes directly to the chosen slot.

## See also

* [parsers.md](parsers.md) for the reader grammar and the `FileMap`/`OpenMemory` behaviour.
* [server.md](server.md) for the server-side view of character files and templates.
* [world-data.md](world-data.md) for the `NewCharDB` table and the reputation groups.
* [missions-saves.md](missions-saves.md) and [missions.md](missions.md) for the mission and trigger sections stored in a save.
