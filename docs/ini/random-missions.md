# Random missions: tables and vignette generator (Content.dll)

`Content.dll` generates random missions by choosing a path through the decision tree in `VignetteParams.ini`. The path determines the mission type, objectives, dialogue and difficulty range. Other tables map difficulty to rewards, define eligible ships, solars and loot, and adjust difficulty as the story progresses. The [save section](#randommission-save-section) records the seed needed to recreate the mission.

## File location / how it is found

* All paths are relative to the game Data directory (`[Freelancer] data path` from `freelancer.ini`, see [freelancer-ini.md](freelancer-ini.md)) and are opened with `OpenContentDataINI` ([DataPath.cpp:16](../../src/Game/Content/Core/DataPath.cpp#L16)).
* When `Content.dll` loads, its global `CRandomMissionGenerator` constructor reads seven files under `RandomMissions\` ([RandomMissionGen.cpp:320](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L320)). Missing files leave their tables empty.
* `missions\shipclasses.ini`, the second pass over `ships\shiparch.ini` and `missions\RankDiff.ini` are read by `LoadContentGameTables` ([GameTables.cpp:37](../../src/Game/Content/Core/GameTables.cpp#L37)). The open result is not tested there either.
* Parsing is by `INI_Reader` (see [parsers.md](parsers.md)): case-insensitive keys and headers, repeated keys delivered in file order, positional comma-separated values. Types are as in [missions.md](missions.md#conventions-used-in-the-tables). Faction values are faction (reputation group) nicknames resolved with `pub::Reputation::GetReputationGroup`; archetypes with `pub::GetEquipmentID` / `pub::GetNicknameID`. An unknown name resolves to 0/-1 silently (not validated) unless a row below says otherwise.

| File | Header(s) | Reader |
|---|---|---|
| `RandomMissions\NpcRankToDiff.ini` | `[RankAndFormationSizeToDifficulty]` | [`LoadNpcRankToDifficulty`](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L176) |
| `RandomMissions\Diff2Money.ini` | `[Diff2Money]` | [generator ctor](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L338) |
| `RandomMissions\RMLootInfo.ini` | `[Global]`, `[RMBonusLoot]` | [`LoadRmLootInfo`](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L150) |
| `RandomMissions\SolarFormations.ini` | `[SolarFormation]` | [`LoadSolarFormations`](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp#L452) |
| `RandomMissions\KillableSolars.ini` | `[KillableSolar]` | [`LoadKillableSolars`](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L234) |
| `RandomMissions\VignetteCriticalLoot.ini` | `[critical_loot]` | [`LoadVignetteCriticalLoot`](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L430) |
| `RandomMissions\VignetteParams.ini` | `[DecisionNode]`, `[DocumentationNode]`, `[DataNode]` | [`CRandomMissionGenerator::Load`](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L408) |
| `missions\shipclasses.ini` | `[ShipClass]` | [`LoadShipClasses`](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp#L303) |
| `ships\shiparch.ini` (second pass) | `[Ship]` | [`LoadShipMissionProperties`](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp#L385) |
| `missions\RankDiff.ini` | `[RankDiffDB]` | [`LoadRankDifficulties`](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp#L83) |

## `NpcRankToDiff.ini`

Maps an NPC rank to a list of difficulty values (one per formation size).

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `NPCRank` (in `[RankAndFormationSizeToDifficulty]`) | 0: NPC rank<br>1...: difficulty per formation size | int<br>float | - | The parser stops at the first empty value. Repeating a rank appends values to its existing list. | [RandomMissionGen.cpp:184](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L184) |

## `Diff2Money.ini`

Maps a mission difficulty to a base reward.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `Diff2Money` (in `[Diff2Money]`) | 0: difficulty<br>1: money | float<br>int | - | One difficulty and reward pair. For duplicate difficulties the first reward wins. | [RandomMissionGen.cpp:338](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L338) |

The generator interpolates linearly between neighbouring rewards and drops the fractional part. Above 100 credits it keeps the first two digits and zeroes the rest. If the first digit is below 5 and the third is at least 5, it sets the third digit to 5. For example, 12,789 becomes 12,500 and 52,789 becomes 52,000.

**Set the last difficulty above the highest difficulty you want to reward.** The decomp returns 0 at or above the last point. Below the first point it interpolates from (0, 0). Retail has no defined result in either case.

## `RMLootInfo.ini`

Bonus loot dropped by random-mission NPCs.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `[Global]` `BonusLootDropChance` | 0 | float | 0 (also when the file is missing) | Chance that an NPC drops bonus loot; clamped to 0..1 (a value <= 0 or NaN gives 0, >= 1 gives 1). | [RandomMissionLoot.cpp:158](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L158) |
| `[RMBonusLoot]` `archetype` | 0: equipment nickname | str | 0 | Item dropped. | [L96](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L96) |
| `num_to_drop` | 0: min<br>1: max (optional) | int | 0, 0 | Quantity range; max defaults to min. | [L100](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L100) |
| `faction` | 0...: faction nicknames, or `all` | str | none | `all` (case-insensitive, checked on value 0 only) registers the record for every faction; otherwise each listed faction gets its own copy. **A section without `faction` is discarded**, because records are stored per faction. | [L108](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L108) |
| `difficulty_range` | 0: min<br>1: max | float | 0, 0 | The record is a candidate for mission difficulties inside the closed range. | [L126](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L126) |
| `weight` | 0 | int (read as `get_value_int`, stored as float) | 0 | The generator picks from eligible `all` and faction-specific records in proportion to their weights. A total weight of 0 yields no drop. | [L131](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L131) |

## `SolarFormations.ini`

Named groups of solar objects (stations, defensive turrets, ...) placed around a battle.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `nickname` | 0 | id | 0 | Formation id; a duplicate keeps the first formation. | [RandomMissionDB.cpp:476](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp#L476) |
| `type` | 0 | str | -1 | One of `big_solar_formation` (0), `battle_background_formation` (1), `defensive_outpost_formation` (2), `loot_group_formation` (3); other words keep -1. | [L480](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp#L480) |
| `pos` | 0: `mandatory` or `optional`<br>1: solar type<br>2,3,4: x,y,z<br>5..8: quaternion W,X,Y,Z (optional) | str<br>str<br>float | - | One solar slot (repeatable, in order). Solar type is one of `big_solar` (0), `defensive_solar` (1), `killable_neutral` (2), `background_solar` (3). **An unknown word in value 0 or 1 silently reuses the value of the previous `pos` line** (the first line in the file starts with 0 / 0). The quaternion is normalised; without it the slot has identity orientation. | [L486](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp#L486) |

## `KillableSolars.ini`

Killable solar objects the generator may place, selected by faction, solar type, difficulty and the zone they are in.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `nickname` (in `[KillableSolar]`) | 0 | id | empty | Entry id. **Required**: an entry with no nickname is dropped. | [RandomMissionLoot.cpp:262](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L262) |
| `solar_type` | 0 | str | -1 | `big_solar`, `defensive_solar`, `killable_neutral`, `background_solar` (0-3). **Required** (an unset type drops the entry). | [L266](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L266) |
| `string_id` | 0 | int | 0 | Display name string id. | [L281](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L281) |
| `faction` | 0...: faction nicknames or `all` | str | none | Factions that may use this solar; `all` (case-insensitive, value 0) = any. **Required** (an empty list without `all` drops the entry). | [L285](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L285) |
| `archetype` | 0 | nick | 0 | Solar archetype. **Required** (0 drops the entry). | [L302](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L302) |
| `loadout` | 0 | str | 0 | Loadout. **Required**. | [L306](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L306) |
| `hitpoints` | 0: min<br>1: max (optional) | int | 0 | Hit-point range; max defaults to min. Must satisfy `0 < min <= max` or the entry is dropped; values above the archetype's maximum are replaced by that maximum. | [L310](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L310) |
| `difficulty` | 0: min<br>1: max | float | 0, 0 | Mission difficulty range; must satisfy `0 <= min <= max <= 100` or the entry is dropped. | [L319](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L319) |
| `only_allowed_in_zone_type` | 0...: `rock`, `debris`, `ice`, `lava`, `crystal` | str | 0 (any zone) | Restricts the entry to zones of these kinds (flags 0x40, 0x80, 0x100, 0x200, 0x800). A trailing `all` is compared but has no effect; unknown words are ignored. | [L324](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L324) |
| `pilot_choices` | 0 | int | 1 | Number of pilot variants. | [L343](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L343) |

A duplicate `nickname` keeps the first entry that passed validation.

## `VignetteCriticalLoot.ini`

Loot items that the player is asked to destroy, tractor or return.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `faction` (in `[critical_loot]`) | 0...: faction nicknames, or `all` | str | none | Offering factions. | [RandomMissionLoot.cpp:453](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L453) |
| `archetype` | 0 | str | 0 | Loot item (`pub::GetEquipmentID`). | [L470](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L470) |
| `name` | 0: string id | int | 0 | Display name. | [L474](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L474) |
| `why_desired` | 0, 1: string ids | int | 0, 0 | Two texts explaining why the loot is wanted. | [L478](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L478) |
| `type` | 0...: `destroy`, `tractor`, `return` | str | none | Mission kinds the item may be used for (1, 2, 3); other words are ignored. | [L483](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L483) |

No validation is performed; incomplete records are kept as they are.

## `VignetteParams.ini` (the mission decision tree)

The generator builds a binary decision tree of "vignette" nodes. Each path from a leaf to the root decides the mission type, the texts, the comm sequences and the difficulty window. `CRandomMissionGenerator::Load` loads it ([RandomMissionGen.cpp:408](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L408)).

Every header creates one node. `[DecisionNode]`, `[DocumentationNode]` and `[DataNode]` read the keys below. Any other header still inserts an empty default node keyed by `node_id` -1. Nodes are stored by `node_id`, and a repeated id keeps the first node.

After reading the nodes, the generator builds the tree.

1. For each `child_node`, it appends the current node's ID to the child's parent list. A missing child ID creates an empty node.
2. Starting at the smallest node ID, it follows the first parent at each step until it reaches a node with no parents. That node is the root.
3. It disables all descendants of nodes with `implemented = false`.
4. It treats implemented nodes with no children as leaves.

### Node keys

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `node_id` | 0 | int | -1 | Id of the node (key of the table). | [RandomMissionGen.cpp:1029](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L1029) |
| `child_node` | 0 | int | none | Id of a child node. Repeatable; a decision node has two children (the first is followed for a `T` decision in a tree path, the second for `F`). The probability of the first child is `1 / child count` (the "first child chance" is not readable from the INI). | [L1034](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L1034) |
| `implemented` | 0 | bool | true | `false` disables the node and its subtree. | [L1040](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L1040) |
| `nickname`, `documentation` | 0 | id | empty | Node name (both keys set the same field). The generator recognises the names `random_mission`, `destroy_solars_mission`, `assassinate_mission`, `destroy_ships_mission` and `loot_item_mission` (compared by `CreateID`) as the mission-type markers when it walks a path; other names are only documentation. | [L1045](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L1045) |
| `weight` | 0 | float | 1.0 | Relative weight when choosing a path through this node. A missing or zero weight becomes 1.0. | [L942](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L942) |
| `difficulty` | 0: min<br>1: max | float | 0, 0 | Mission difficulty window the node applies to. | [L969](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L969) |
| `offer_group` | 0...: faction nicknames, or `all` | str | none | Factions that may offer missions through this node. `all` (value 0, case-insensitive) = every reputation group. Duplicates removed. | [L974](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L974) |
| `hostile_group` | 0...: faction nicknames, or `all` | str | none | Factions the NPCs of the mission may belong to. | [L979](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L979) |
| `allowable_zone_types` | 0...: `open`, `field`, `exclusion` | str | all three (7) | Zone kinds usable for the battle (flags 1, 2, 4). If the key is present the set is rebuilt from the listed words only (unknown words ignored; a key with no valid word leaves 0). | [L990](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L990) |
| `offer_text` | see below | | | Offer description fragments (repeatable). | [L947](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L947) |
| `objective_text` | see below | | | Per-objective texts (repeatable). | [L954](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L954) |
| `failure_text` | 0: string id<br>1...: parameter names | int<br>str | 0 | Text shown when the mission fails. | [L959](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L959) |
| `reward_text` | 0: string id<br>1...: parameter names | int<br>str | 0 | Text for the reward. | [L964](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L964) |
| `comm_sequence` | see below | | | Scripted radio chatter (repeatable). | [L984](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L984) |

Any other key in a node section is ignored.

### Text parameters

Words usable after a string id in `offer_text`, `objective_text`, `failure_text` and `reward_text` (`RM_TEXT_PARAM_NAMES`, case-insensitive; [RandomMissionRuntime.cpp:82](../../src/Game/Content/RandomMissions/RandomMissionRuntime.cpp#L82)). Each is substituted into the string (`%s`/`%d` slots, in order) when the text is built: `FSTRING_PARAM_NONE` (0), `OFFER_GROUP` (1), `HOSTILE_GROUP` (2), `BIG_SOLAR` (3), `OTHER_SOLAR` (4), `CRITICAL_LOOT` (5), `TARGET_FULL_NAME` (6), `REWARD_MONEY` (7), `FACTION_REWARD` (8), `FACTION_HIT` (9), `TIME_TO_RETURN_TO_BATTLE` (10), `MISSION_DIFFICULTY` (11), `OFFER_BASE` (12), `TARGET_ZONE` (13), `TARGET_SYSTEM` (14). In `failure_text`/`reward_text`/`objective_text` a word that is not in the table silently repeats the previous parameter (0 for the first); in `offer_text` the first unknown word ends the entry. Which parameters a mission type supports is fixed in code (e.g. a destroy-solars path supports 1-3 and 9-13).

### `offer_text`

`offer_text = <mode>, [singular|plural,] <string id>, PARAM, PARAM, ..., [singular|plural,] <string id>, ...` ([RandomMissionGen.cpp:658](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L658)).

* `append` adds to the parent node's text. `replace` replaces it. The parser ignores case and defaults to `replace` for other values.
* Start each entry with an optional `singular` or `plural`, then a nonzero string ID and its [text parameters](#text-parameters). The parser skips other nonnumeric words before the ID. After the ID, it treats the first unrecognised parameter as the start of the next entry.
* Omit the form to include the entry unconditionally. For `singular` or `plural`, the generator checks the faction's nickname form in `faction_prop.ini`. The entry appears if either `OFFER_GROUP` or `HOSTILE_GROUP` is present and matches the requested form. Without either group parameter, the entry never appears.

### `objective_text`

`objective_text = <objective>, <string id>, PARAM, ...` ([RandomMissionGen.cpp:762](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L762)). Objective names (case-insensitive) and the numeric objective they select: `guide_to_pre_battle` 1, `guide_to_main_battle` 2, `guide_to_main_from_pre` 3, `kill_big_solar` 4, `kill_other_solars` 5, `return_to_battle` 9, `destroy_loot` 10, `tractor_loot` 11, `return_loot` 12, `jettison_loot` 13, `pb_kill_ships` 19, `pb_kill_big_ships` 20, `pb_dont_kill_ships` 21, `mb_kill_ships` 22, `mb_kill_big_ships` 23, `mb_dont_kill_ships` 24. An unknown objective name is stored under an unusable key (never looked up). A repeated objective re-parses the existing text, i.e. the later line wins.

### `comm_sequence`

`comm_sequence = <trigger>, <target>, <float>, <min delay>, <max delay>, [<speaker>, <text>]...` ([RandomMissionGen.cpp:826](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L826)).

| Index | Type | Default | Meaning |
|---|---|---|---|
| 0 | str | `NONE` (0) | Trigger (case-insensitive): `NONE` 0, `IN_SPACE_IN_SYSTEM` 1, `IN_SPACE_NOT_IN_SYSTEM` 2, `PLAYER_IN_PRE_BATTLE_SPAWN_RANGE` 3, `SUCCESS_KILLED_ALL_GOING_TO_MAIN` 4, `SUCCESS_NOT_KILLED_ALL_GOING_TO_MAIN` 5, `PLAYER_IN_MAIN_BATTLE_SOLAR_SPAWN_RANGE` 6, `PLAYER_IN_MAIN_BATTLE_SHIP_SPAWN_RANGE` 7, `FIRST_FRIENDLY_SPAWN` 8, `FIRST_DEFENSIVE_SHIP_SPAWN` 9, `FIRST_BIG_SHIP_SPAWN` 10, `LEFT_COMBAT_AREA` 11, `REENTERED_COMBAT_AREA` 12, `GLOBAL_SUCCESS` 13, `GLOBAL_FAIL_COMBAT_RANGE` 14, `GLOBAL_FAIL_DESTROYED_CRITICAL_LOOT` 15, `GLOBAL_FAIL_OTHER` 16. An unknown word keeps the default. |
| 1 | str | `BASE` (1) | Receiver: `NONE` 0, `BASE` 1, `BIG_SOLAR` 2, `BIG_SHIP` 3, `DEFENSIVE_SHIP` 4, `FRIENDLY_SHIP` 5, `PLAYER` 6, `ALL_PLAYERS` 7, `PLAYERS_IN_RANGE` 8, `PLAYERS_OUT_OF_RANGE` 9, `PLAYERS_IN_SYSTEM` 10, `PLAYERS_OUT_OF_SYSTEM` 11. |
| 2 | float | 0 | Stored; its role is not named in the source. |
| 3, 4 | float | 0, 0 | Minimum and maximum delay in seconds. For the four `GLOBAL_*` triggers a maximum above 5.0 is cut to 5.0 and then the minimum is also set to 5.0 if it is not below 5.0. |
| 5... | str, str | - | Pairs `speaker, text`: speaker is a receiver word from the table above (unknown = `BASE`); text is a string kept up to 63 characters (a literal comm line name). Pairs are read until the first empty value. |

## `shipclasses.ini`

Named groups of ship archetypes used by the encounter generator. Read by `LoadShipClasses` ([RandomMissionDB.cpp:303](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp#L303)).

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `nickname` (in `[ShipClass]`) | 0 | id | 0 | Class id; a duplicate class keeps its first definition. | [L316](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp#L316) |
| `member` | 0: ship nickname or earlier class nickname | id | none | Adds a member. If the name is the nickname of an **earlier** class that class's members are added instead (flattened). Each member is stored once. Repeatable. | [L320](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp#L320) |

## `ships\shiparch.ini` (second pass: mission properties)

A second pass over [ship archetypes](archetypes-ships-solars-asteroids.md) reads only the mission properties of `[Ship]` sections ([RandomMissionDB.cpp:385](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp#L385)).

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `nickname` | 0 | str | 0 | Ship archetype (`pub::GetShipID`). | [L400](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp#L400) |
| `mission_property` | 0 | str | none | `can_use_berths`, `can_use_med_moors` (stored as the medium-moors property) or `can_use_large_moors` (case-insensitive); other words are ignored. Repeatable; each property is stored once. Tells the generator at which docks the ship can be spawned. | [L404](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp#L404) |

## `RankDiff.ini`

In single player, the [job board](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp#L178) and [NPCs offering work](../../src/Game/Content/Bases/GenericScripts.cpp#L265) use the same [story stage lookup](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp#L141). A job's difficulty depends on the story stage and the range allowed by the base. The NPC compares the offer with the stage difficulty when choosing a line of dialogue.

For example, the stock `FreeTime_05_06` entry sets the difficulty to 0.657737 at stage 18. That value stays in effect through Mission 6 and Mission 7 until `FreeTime_07_08` at stage 24.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `rank_diff` (in `[RankDiffDB]`) | 0: story stage name<br>1: difficulty | str<br>float | stage of the previous line | Use a [story stage name](missions-support.md#story-stage-names). An unknown name reuses the previous line's stage, so the first name must be valid. The game limits the difficulty to 0 through `[RandomMission] max_difficulty` (default 100) and sorts entries by stage. | [RandomMissionDB.cpp:97](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp#L97) |

A missing stage uses the nearest lower entry. Stages below the first entry use that entry. The game scales the stage difficulty down and up by a factor of `1.3689^3` before applying the vendor's limits.

## `[RandomMission]` save section

The random-mission controller (`DestroyMission`) saves itself with `[RandomMission]`, `type = DestroyMission` followed by the keys below ([RandomMission.cpp:177](../../src/Game/Content/RandomMissions/RandomMission.cpp#L177), [RandomMission.cpp:751](../../src/Game/Content/RandomMissions/RandomMission.cpp#L751)); loading is in `CContentPlayerState::Load` ([ContentPlayerStateLoad.cpp:283](../../src/Game/Content/Core/ContentPlayerStateLoad.cpp#L283)) and `CRandomMissionLoader::Load` ([RandomMission.cpp:262](../../src/Game/Content/RandomMissions/RandomMission.cpp#L262)). The loader rebuilds the mission from these values. It restores `random_seed` so the generator picks the same path and text without saving the path itself.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `type` | 0: controller name | str (up to 60 chars) | - | Written `DestroyMission`. The section is only processed through its `type` line; the value is used as the controller name for `pub::Controller::Create` (matched with `stricmp` against the Content controller table; `DestroyMission` is the only random-mission controller), while the data is always loaded as destroy-mission data. | [ContentPlayerStateLoad.cpp:351](../../src/Game/Content/Core/ContentPlayerStateLoad.cpp#L351) |
| `offer_group` | 0 | int | -1 | Offering faction (reputation group id). | [RandomMission.cpp:766](../../src/Game/Content/RandomMissions/RandomMission.cpp#L766) |
| `offer_base` | 0 | uint | 0 | Base that offered the mission. | [L771](../../src/Game/Content/RandomMissions/RandomMission.cpp#L771) |
| `offer_ids` | 0 | int | 0 | Offer string id. | [L776](../../src/Game/Content/RandomMissions/RandomMission.cpp#L776) |
| `reward` | 0 | int | 0 | Cash reward. | [L781](../../src/Game/Content/RandomMissions/RandomMission.cpp#L781) |
| `rep_reward` | 0 | float | 0 | Reputation gained. | [L786](../../src/Game/Content/RandomMissions/RandomMission.cpp#L786) |
| `rep_hit` | 0 | float | 0 | Reputation lost with the hostile group. | [L791](../../src/Game/Content/RandomMissions/RandomMission.cpp#L791) |
| `difficulty` | 0 | float | 0 | Mission difficulty. | [L796](../../src/Game/Content/RandomMissions/RandomMission.cpp#L796) |
| `jump_pref` | 0 | int | 0 | Route preference passed to the jump-route search (gate/hole preference). | [L801](../../src/Game/Content/RandomMissions/RandomMission.cpp#L801) |
| `enemy_group` | 0 | uint | `0xFFFFFFFF` | Hostile faction. | [RandomMission.cpp:195](../../src/Game/Content/RandomMissions/RandomMission.cpp#L195) |
| `dest_sys` | 0 | uint | 0 | Destination system id. | [L200](../../src/Game/Content/RandomMissions/RandomMission.cpp#L200) |
| `objective_pos` | 0,1,2 | **int** | 0,0,0 | Objective position; written as `%g,%g,%g` but read back with `get_value_int`, so fractions are truncated. | [L205](../../src/Game/Content/RandomMissions/RandomMission.cpp#L205) |
| `objective_zone` | 0 | uint | 0 | Zone id; added to the global list of used objective zones. | [L212](../../src/Game/Content/RandomMissions/RandomMission.cpp#L212) |
| `random_seed` | 0 | uint | 0 | Seed used to re-create the same vignette. | [L218](../../src/Game/Content/RandomMissions/RandomMission.cpp#L218) |

The loader takes the first matching key on each line and ignores unknown keys. The generator also has a `tree_path = T/F string` reader and writer (`CRmTreePath::Load`/`Save`, [RandomMissionGen.cpp:1099](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L1099)), but nothing in the decomp calls them, so `tree_path` does not occur in saves. The game writes this section only in single player and only when the mission's first state machine allows saving.
