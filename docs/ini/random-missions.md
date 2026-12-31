# Random missions: tables and vignette generator (Content.dll)

This page documents the files `Content.dll` reads for random missions: the decision tree in `VignetteParams.ini`, whose path selects the mission type, objectives, dialogue and difficulty range, the tables for rewards, ships, solars, loot and story-stage difficulty, and the [`[RandomMission]` save section](#randommission-save-section).

## File locations and loading order

* When `Content.dll` loads, its global `CRandomMissionGenerator` constructor reads seven files under `RandomMissions\` ([RandomMissionGen.cpp](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp)). Missing files leave their tables empty.
* `missions\shipclasses.ini`, the second pass over `ships\shiparch.ini` and `missions\RankDiff.ini` are read by `LoadContentGameTables` ([GameTables.cpp](../../src/Game/Content/Core/GameTables.cpp)). Missing files leave these tables empty as well.
* See [mission value types](missions.md#conventions-used-in-the-tables) for argument syntax. `pub::Reputation::GetReputationGroup` resolves faction nicknames. `pub::GetEquipmentID` and `pub::GetNicknameID` resolve archetypes. Unknown names return 0 or -1 unless stated otherwise.

| File | Header(s) | Reader |
|---|---|---|
| `RandomMissions\NpcRankToDiff.ini` | `[RankAndFormationSizeToDifficulty]` | [`LoadNpcRankToDifficulty`](../../src/Game/Content/RandomMissions/RandomMissionFilters.cpp) |
| `RandomMissions\Diff2Money.ini` | `[Diff2Money]` | [generator ctor](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp) |
| `RandomMissions\RMLootInfo.ini` | `[Global]`, `[RMBonusLoot]` | [`LoadRmLootInfo`](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp) |
| `RandomMissions\SolarFormations.ini` | `[SolarFormation]` | [`LoadSolarFormations`](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp) |
| `RandomMissions\KillableSolars.ini` | `[KillableSolar]` | [`LoadKillableSolars`](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp) |
| `RandomMissions\VignetteCriticalLoot.ini` | `[critical_loot]` | [`LoadVignetteCriticalLoot`](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp) |
| `RandomMissions\VignetteParams.ini` | `[DecisionNode]`, `[DocumentationNode]`, `[DataNode]` | [`CRandomMissionGenerator::Load`](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp) |
| `missions\shipclasses.ini` | `[ShipClass]` | [`LoadShipClasses`](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp) |
| `ships\shiparch.ini` (second pass) | `[Ship]` | [`LoadShipMissionProperties`](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp) |
| `missions\RankDiff.ini` | `[RankDiffDB]` | [`LoadRankDifficulties`](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp) |

## `NpcRankToDiff.ini`

Maps an NPC rank to a list of difficulty values (one per formation size).

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `NPCRank` (in `[RankAndFormationSizeToDifficulty]`) | 0: NPC rank<br>1...: difficulty per formation size | int<br>float | - | Difficulty of NPC ships of one rank. Value 0 is the rank, value 1 the difficulty of one ship, value 2 that of two ships, and so on. List ends at the first empty value. A second line for the same rank adds its values to the first. |

## `Diff2Money.ini`

Maps a mission difficulty to a base reward.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `Diff2Money` (in `[Diff2Money]`) | 0: difficulty<br>1: money | float<br>int | - | Reward for a mission of this difficulty: value 0 is the difficulty, value 1 the reward in credits. If a difficulty occurs twice, the first line counts. |

The generator interpolates linearly between neighbouring rewards and drops the fractional part. Above 100 credits it keeps the first two digits and zeroes the rest. If the first digit is below 5 and the third is at least 5, it sets the third digit to 5. For example, 12,789 becomes 12,500 and 52,789 becomes 52,000.

**Set the last difficulty above the highest difficulty you want to reward.** The decomp returns 0 at or above the last point. Below the first point it interpolates from (0, 0). The original has no defined result in either case.

## `RMLootInfo.ini`

Bonus loot dropped by random-mission NPCs.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `[Global]` `BonusLootDropChance` | 0 | float | 0 (also when the file is missing) | Chance that an NPC drops bonus loot, from 0 to 1. Values outside this range are limited to it. |
| `[RMBonusLoot]` `archetype` | 0: equipment nickname | str | 0 | Item that is dropped. |
| `num_to_drop` | 0: min<br>1: max (optional) | int | 0, 0 | Number of units: minimum and maximum. With one value both are the same. |
| `faction` | 0...: faction nicknames, or `all` | str | none | Factions whose NPCs drop this loot. `all` as value 0 (case-insensitive) = every faction. **Section without `faction` is ignored**, because records are stored per faction. |
| `difficulty_range` | 0: min<br>1: max | float | 0, 0 | Range of mission difficulty in which this loot is possible, limits included. |
| `weight` | 0 | int (read as `GetValueInt`, stored as float) | 0 | How often this loot is chosen compared with other possible loot of the faction. If all weights are 0, nothing is dropped. Fractions are cut off. |

## `SolarFormations.ini`

Named groups of solar objects (stations, defensive turrets, ...) placed around a battle.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `nickname` | 0 | id | 0 | Name of the formation. If a name occurs twice, the first formation counts. |
| `type` | 0 | str | - | No effect. |
| `pos` | 0: `mandatory` or `optional`<br>1: solar type<br>2,3,4: x,y,z<br>5..8: quaternion W,X,Y,Z (optional) | str<br>str<br>float | - | One solar of the formation. Repeatable. Kinds of solar: `big_solar` (0), `defensive_solar` (1), `killable_neutral` (2) and `background_solar` (3). **Unknown word in value 0 or 1 is not logged and uses the value of the previous `pos` line** (0 in the first line of the file). Without a quaternion the solar is not rotated. `0, 0, 0, 0` logs an error and gives no rotation. |

## `KillableSolars.ini`

Killable solar objects the generator may place, selected by faction, solar type, difficulty and the zone they are in.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `nickname` (in `[KillableSolar]`) | 0 | id | empty | Name of the entry. **Required**: entry without it is ignored. |
| `solar_type` | 0 | str | -1 | Kind of solar: `big_solar` (0), `defensive_solar` (1), `killable_neutral` (2) or `background_solar` (3). **Required**: without a valid kind the entry is ignored. |
| `string_id` | 0 | int | 0 | Display name string id. |
| `faction` | 0...: faction nicknames or `all` | str | none | Factions that may use this solar. `all` as value 0 (case-insensitive) = any faction. **Required**: empty list without `all` makes the entry invalid, and it is ignored. |
| `archetype` | 0 | nick | 0 | Solar archetype. **Required**: without a known archetype the entry is ignored. |
| `loadout` | 0 | str | 0 | Loadout. **Required**. |
| `hitpoints` | 0: min<br>1: max (optional) | int | 0 | Range of hit points. With one value, maximum and minimum are equal. Entry is ignored unless `0 < min <= max`. A maximum above the hit points of the archetype sets both values to the hit points of the archetype. |
| `difficulty` | 0: min<br>1: max | float | 0, 0 | Range of mission difficulty in which this solar can appear. Entry is ignored unless `0 <= min <= max` and max is at most `[RandomMission] max_difficulty` of [decomp_extended.ini](decomp_extended.md#randommission) (default 100). |
| `only_allowed_in_zone_type` | 0...: `rock`, `debris`, `ice`, `lava`, `crystal` | str | 0 (any zone) | Solar appears only in zones that have **every** listed property. Unknown words are ignored. |
| `pilot_choices` | 0 | int | 1 | Number of pilots from which the game chooses the pilot of this solar. It counts from the start of this list: `pilot_rm_solar_easiest`, `pilot_rm_solar_easy`, `pilot_rm_solar_hard`, `pilot_rm_solar_hardest`. Values outside 1 to 4 are limited and logged. |

A duplicate `nickname` keeps the first entry that passed validation.

## `VignetteCriticalLoot.ini`

Loot items that the player is asked to destroy, tractor or return.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `faction` (in `[critical_loot]`) | 0...: faction nicknames, or `all` | str | none | Factions whose missions can use this item. |
| `archetype` | 0 | str | 0 | Item that is the loot. |
| `name` | 0: string id | int | 0 | String id of the item's name. |
| `why_desired` | 0, 1: string ids | int | 0, 0 | Not used. Two texts that explain why the loot is wanted. |
| `type` | 0...: `destroy`, `tractor`, `return` | str | none | Kinds of mission in which the item can be used (1, 2, 3). Other words are ignored. |

The loader keeps incomplete records.

## `VignetteParams.ini` (the mission decision tree)

[`CRandomMissionGenerator::Load`](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp) builds the tree from the following sections.

Each `[DecisionNode]`, `[DocumentationNode]` and `[DataNode]` section creates one node; the three names have the same meaning. A repeated `node_id` keeps the first node.

After reading the nodes, the generator builds the tree.

1. For each `child_node`, it appends the current node's ID to the child's parent list. A missing child ID creates an empty node.
2. Starting at the smallest node ID, it follows the first parent at each step until it reaches a node with no parents. That node is the root.
3. It disables all descendants of nodes with `implemented = false`.
4. It treats implemented nodes with no children as leaves.

### Node keys

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `node_id` | 0 | int | -1 | Id of the node. `child_node` refers to it. |
| `child_node` | 0 | int | none | Id of a child node. Repeatable. Decision node has two children. Its first child has the probability `1 / child count`. |
| `implemented` | 0 | bool | true | `false`: this node and all nodes below it are not used. |
| `nickname`, `documentation` | 0 | id | empty | Name of the node (both keys set the same value). Names listed in [node names](#node-names) select parts of the mission. Other names have no effect. |
| `weight` | 0 | float | 1.0 | How often this leaf is chosen compared with other leaves. In other nodes the key has no effect. `0` counts as 1.0. |
| `difficulty` | 0: min<br>1: max | float | 0, 0 | Range of mission difficulty for this node. Game adds up the minimums and the maximums of all nodes on a path. It uses the path only for missions whose difficulty is between the two sums. |
| `offer_group` | 0...: faction nicknames, or `all` | str | none | Factions that can offer missions through this node. `all` as value 0 (case-insensitive) = every faction. Leaf without the offering faction is never chosen. In any other node, a missing key allows every faction. |
| `hostile_group` | 0...: faction nicknames, or `all` | str | none | Factions that NPCs of the mission can belong to. Leaf without the hostile faction is never chosen. In other nodes the key has no effect. |
| `allowable_zone_types` | 0...: `open`, `field`, `exclusion` | str | all three | Kinds of zone in which the battle can take place. Without this key all three are allowed. If the key has no valid word, no zone is allowed. |
| `offer_text` | see below | | | Text of the offer. Repeatable. If a node has several lines, one is chosen at random. |
| `objective_text` | see below | | | Text for one objective. Repeatable. |
| `failure_text` | 0: string id<br>1...: parameter names | int<br>str | 0 | Text that is shown when the mission fails. |
| `reward_text` | 0: string id<br>1...: parameter names | int<br>str | 0 | Text for the reward. |
| `comm_sequence` | see below | | | Scripted radio chatter (repeatable). |

Any other key in a node section is ignored.

### Node names

A name selects its part of the mission only when the path continues with the first child of that node.

* `random_mission` is the name of the root. Below it, `destroy_solars_mission` and `assassinate_mission` select the type of the mission. `destroy_ships_mission` and `loot_item_mission` are recognised but give no offer.
* Below `destroy_solars_mission`: `big_solar`, `pk_big_solar`, `defensive_solars`, `pk_defensive_solars`, `cavalry`, `hostile_ships`, `pk_hostile_ships`, `hostile_ships_at_installation`, `hostile_ships_after_30_s`, `hostile_waves`, `friendly_ships`, `friendly_ships_at_installation`, `friendly_ships_after_30_s`, `friendly_waves`.
* Below `assassinate_mission`: `assassinate_ship`, `assassinate_solar`, `target_drops_critical_loot`, `bring_back_loot`, `tractor_in_loot`, `destroy_loot`, `target_spawns_with_wave`, `pre_battle`, `target_spawns_at_pre_battle`, `pre_battle_non_target_wave`, `pre_battle_wave_runs`, `pk_pre_battle_wave`, `target_runs_to_main_battle`, `main_battle`, `defensive_solars_at_main_battle`, `target_spawns_at_main_battle`, `main_battle_non_target_wave`, `wave_just_after_main_battle_starts`, `continuous_reenforcements`, `pk_all_ships`, `pre_battle_wave_1`, `pre_battle_wave_2`, `main_battle_wave_1`, `main_battle_wave_2`, `friendly_ships_at_main_battle`, `friendly_ships_after_30_s`, `friendly_ships_come_in_to_whoop_up`.

### From the tree to an offer

[`CRandomMissionLoader::CreateMission`](../../src/Game/Content/RandomMissions/RandomMission.cpp) picks the zone and the hostile faction. `PickRmMissionDifficulty` draws the difficulty from the range of the offering base. The story stage narrows this range in single player; in multiplayer its upper end can be raised. `CRandomMissionGenerator::BuildOffer` then builds the offer in these steps:

1. **Leaf.** `PickOfferNode` collects the leaves with the offering faction in `offer_group`, the hostile faction in `hostile_group` and a path whose difficulty range contains the difficulty of the mission. It draws one by `weight`.
2. **Path.** `CollectTreePaths` finds all ways from this leaf to the root that fit the difficulty and the `offer_group` of each node on the way. `PickTreePath` draws one of them. The weight of a path is the product of the probabilities of its decisions.
3. **Mission parts.** `BuildOfferFromPath` follows the path from the root. A node whose `allowable_zone_types` lacks the kind of the zone ends the attempt without an offer; the last node is not tested. Each [node name](#node-names) sets a flag in a filter. After `destroy_solars_mission` or `assassinate_mission`, `CRmDestroySolarsFilter` or `CRmAssassinateFilter` takes over and knows the names below that node.
4. **Ships and solars.** `CreateOffer` of the filter reads the flags, splits the difficulty between the groups of ships and solars and chooses their formations and ship types. There is no offer when a group cannot be built, for example because the faction has no ship of the needed level.
5. **Texts.** `BuildOfferTexts` and `BuildCommSequences` collect the texts and the radio messages of all nodes on the path.

The save has the seed of the random numbers, and the offer is built again from it when the game is loaded. A change of `VignetteParams.ini` can therefore change a saved mission.

### Text parameters

After the string ID, supply [parameter names](../../src/Game/Content/RandomMissions/RandomMissionRuntime.cpp) in the order of the `%s` and `%d` slots. Names ignore case.

| Value | Parameter | Value | Parameter |
|---|---|---|---|
| 0 | `FSTRING_PARAM_NONE` | 8 | `FACTION_REWARD` |
| 1 | `OFFER_GROUP` | 9 | `FACTION_HIT` |
| 2 | `HOSTILE_GROUP` | 10 | `TIME_TO_RETURN_TO_BATTLE` |
| 3 | `BIG_SOLAR` | 11 | `MISSION_DIFFICULTY` |
| 4 | `OTHER_SOLAR` | 12 | `OFFER_BASE` |
| 5 | `CRITICAL_LOOT` | 13 | `TARGET_ZONE` |
| 6 | `TARGET_FULL_NAME` | 14 | `TARGET_SYSTEM` |
| 7 | `REWARD_MONEY` | | |

In `failure_text`, `reward_text` and `objective_text`, an unknown parameter repeats the previous one, or 0 in the first position. In `offer_text` it ends the entry. Each mission type supports a fixed subset. For example, a destroy-solars mission supports 1 to 3 and 9 to 13.

### `offer_text`

`offer_text = <mode>, [singular|plural,] <string id>, PARAM, PARAM, ..., [singular|plural,] <string id>, ...`.

* `append` adds to the parent node's text. `replace` replaces it. The parser ignores case and defaults to `replace` for other values.
* Start each entry with an optional `singular` or `plural`, then a nonzero string ID and its [text parameters](#text-parameters). The parser skips other nonnumeric words before the ID. After the ID, it treats the first unrecognised parameter as the start of the next entry.
* Omit the form to include the entry unconditionally. For `singular` or `plural`, the generator checks the faction's nickname form in `faction_prop.ini`. The entry appears if either `OFFER_GROUP` or `HOSTILE_GROUP` is present and matches the requested form. Without either group parameter, the entry never appears.

### `objective_text`

`objective_text = <objective>, <string id>, PARAM, ...` uses a [case-insensitive objective name](../../src/Game/Content/RandomMissions/RandomMissionVignetteParams.cpp). A line with an unknown name has no effect. If an objective repeats, the last line's string ID replaces the earlier one and its parameters are appended to the earlier parameters.

| ID | Objective | ID | Objective |
|---|---|---|---|
| 1 | `guide_to_pre_battle` | 12 | `return_loot` |
| 2 | `guide_to_main_battle` | 13 | `jettison_loot` |
| 3 | `guide_to_main_from_pre` | 19 | `pb_kill_ships` |
| 4 | `kill_big_solar` | 20 | `pb_kill_big_ships` |
| 5 | `kill_other_solars` | 21 | `pb_dont_kill_ships` |
| 9 | `return_to_battle` | 22 | `mb_kill_ships` |
| 10 | `destroy_loot` | 23 | `mb_kill_big_ships` |
| 11 | `tractor_loot` | 24 | `mb_dont_kill_ships` |

### `comm_sequence`

`comm_sequence = <trigger>, <target>, <float>, <min delay>, <max delay>, [<speaker>, <text>]...`.

| Index | Type | Default | Meaning |
|---|---|---|---|
| 0 | str | `NONE` (0) | Trigger (case-insensitive): `NONE` 0, `IN_SPACE_IN_SYSTEM` 1, `IN_SPACE_NOT_IN_SYSTEM` 2, `PLAYER_IN_PRE_BATTLE_SPAWN_RANGE` 3, `SUCCESS_KILLED_ALL_GOING_TO_MAIN` 4, `SUCCESS_NOT_KILLED_ALL_GOING_TO_MAIN` 5, `PLAYER_IN_MAIN_BATTLE_SOLAR_SPAWN_RANGE` 6, `PLAYER_IN_MAIN_BATTLE_SHIP_SPAWN_RANGE` 7, `FIRST_FRIENDLY_SPAWN` 8, `FIRST_DEFENSIVE_SHIP_SPAWN` 9, `FIRST_BIG_SHIP_SPAWN` 10, `LEFT_COMBAT_AREA` 11, `REENTERED_COMBAT_AREA` 12, `GLOBAL_SUCCESS` 13, `GLOBAL_FAIL_COMBAT_RANGE` 14, `GLOBAL_FAIL_DESTROYED_CRITICAL_LOOT` 15, `GLOBAL_FAIL_OTHER` 16. An unknown word keeps the default. |
| 1 | str | `BASE` (1) | Receiver: `NONE` 0, `BASE` 1, `BIG_SOLAR` 2, `BIG_SHIP` 3, `DEFENSIVE_SHIP` 4, `FRIENDLY_SHIP` 5, `PLAYER` 6, `ALL_PLAYERS` 7, `PLAYERS_IN_RANGE` 8, `PLAYERS_OUT_OF_RANGE` 9, `PLAYERS_IN_SYSTEM` 10, `PLAYERS_OUT_OF_SYSTEM` 11. |
| 2 | float | 0 | No effect. |
| 3, 4 | float | 0, 0 | Minimum and maximum delay in seconds. For the four `GLOBAL_*` triggers a maximum above 5.0 is cut to 5.0 and then the minimum is also set to 5.0 if it is not below 5.0. |
| 5... | str, str | - | Pairs `speaker, text`: speaker is a receiver word from the table above (unknown = `BASE`); text is a string kept up to 63 characters (a literal comm line name). Pairs are read until the first empty value. |

## `shipclasses.ini`

Named groups of ship archetypes used by the encounter generator. Read by `LoadShipClasses` ([RandomMissionDB.cpp](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp)).

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `nickname` (in `[ShipClass]`) | 0 | id | 0 | Name of the class. If a name occurs twice, the first class counts. |
| `member` | 0: ship nickname or earlier class nickname | id | none | Ship that belongs to this class. If the name is an **earlier** class, all ships of that class are added instead. Each ship is added only once. Repeatable. |

## `ships\shiparch.ini` (second pass: mission properties)

A second pass over [ship archetypes](archetypes-ships-solars-asteroids.md) reads only the mission properties of `[Ship]` sections ([RandomMissionDB.cpp](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp)).

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `nickname` | 0 | str | 0 | Ship archetype that the properties belong to. |
| `mission_property` | 0 | str | none | Kind of dock at which random missions can create this ship: `can_use_berths`, `can_use_med_moors` (medium moors) or `can_use_large_moors` (case-insensitive). Other words are ignored. Repeatable. The ship may also dock only at these kinds. Unlike in the original, [players land at moors too](../deviations.md#mooring-points-for-players). |

## `RankDiff.ini`

In single player, the [job board](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp) and [NPCs offering work](../../src/Game/Content/Bases/GenericScripts.cpp) use the same [story stage lookup](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp). A job's difficulty depends on the story stage and the range allowed by the base. The NPC compares the offer with the stage difficulty when choosing a line of dialogue. In multiplayer the file has no effect: the difficulty is a random value in the range of the base, see `[RandomMission] mp_even_difficulty` in [decomp_extended.ini](decomp_extended.md#randommission).

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `rank_diff` (in `[RankDiffDB]`) | 0: story stage name<br>1: difficulty | str<br>float | none | Difficulty of random missions from this [story stage](missions-support.md#story-stage-names) on, in single player. It is limited to the range from 0 to `[RandomMission] max_difficulty` (default 100). A line with an unknown stage name is ignored and logged. Lines can be in any order. |

A missing stage uses the nearest lower entry. Stages below the first entry use that entry. Without any entry the difficulty is 0 and an error line is written. The game scales the stage difficulty down and up by a factor of `1.3689^3` before applying the vendor's limits.

For example, the stock `FreeTime_05_06` entry sets the difficulty to 0.657737 at stage 18. That value stays in effect through Mission 6 and Mission 7 until `FreeTime_07_08` at stage 24.

## `[RandomMission]` save section

The random-mission controller (`DestroyMission`) saves itself with `[RandomMission]`, `type = DestroyMission` followed by the keys below ([RandomMission.cpp](../../src/Game/Content/RandomMissions/RandomMission.cpp)); loading is in `CContentPlayerState::Load` ([ContentPlayerStateLoad.cpp](../../src/Game/Content/Core/ContentPlayerStateLoad.cpp)) and `CRandomMissionLoader::Load`. The loader rebuilds the mission from these values and uses `random_seed` so that the generator picks the same path and texts without a saved path.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `type` | 0: controller name | str (up to 60 chars) | - | Always `DestroyMission` (case-insensitive). Section without this line is ignored. |
| `offer_group` | 0 | int | -1 | Faction that offers the mission (reputation group id). |
| `offer_base` | 0 | uint | 0 | Base that offered the mission. |
| `offer_ids` | 0 | int | 0 | String id of the offer. |
| `reward` | 0 | int | 0 | Cash reward. |
| `rep_reward` | 0 | float | 0 | Reputation gained. |
| `rep_hit` | 0 | float | 0 | Change of reputation with the hostile faction. Value is negative. |
| `difficulty` | 0 | float | 0 | Mission difficulty. |
| `jump_pref` | 0 | int | 0 | Connections that the route to the mission uses: `0` = all, `1` = jump gates, `2` = jump holes. |
| `enemy_group` | 0 | uint | `0xFFFFFFFF` | Hostile faction. |
| `dest_sys` | 0 | uint | 0 | Destination system id. |
| `objective_pos` | 0,1,2 | **int** | 0,0,0 | Position of the objective. Fractions are lost when the save is loaded. |
| `objective_zone` | 0 | uint | 0 | Zone of the objective. No other random mission uses this zone at the same time. |
| `random_seed` | 0 | uint | 0 | Seed that creates the same vignette again when the save is loaded. |

The loader takes the first matching key on each line and ignores unknown keys. The game writes this section only in single player.
