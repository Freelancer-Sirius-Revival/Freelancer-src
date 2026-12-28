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
| `NPCRank` (in `[RankAndFormationSizeToDifficulty]`) | 0: NPC rank<br>1...: difficulty per formation size | int<br>float | - | Value 1 is the difficulty of one ship of this rank, value 2 that of two ships, and so on. The parser stops at the first empty value. Repeating a rank appends values to its existing list. |

## `Diff2Money.ini`

Maps a mission difficulty to a base reward.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `Diff2Money` (in `[Diff2Money]`) | 0: difficulty<br>1: money | float<br>int | - | One difficulty and reward pair. For duplicate difficulties the first reward wins. |

The generator interpolates linearly between neighbouring rewards and drops the fractional part. Above 100 credits it keeps the first two digits and zeroes the rest. If the first digit is below 5 and the third is at least 5, it sets the third digit to 5. For example, 12,789 becomes 12,500 and 52,789 becomes 52,000.

**Set the last difficulty above the highest difficulty you want to reward.** The decomp returns 0 at or above the last point. Below the first point it interpolates from (0, 0). The original has no defined result in either case.

## `RMLootInfo.ini`

Bonus loot dropped by random-mission NPCs.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `[Global]` `BonusLootDropChance` | 0 | float | 0 (also when the file is missing) | Chance that an NPC drops bonus loot; clamped to 0..1 (a value <= 0 or NaN gives 0, >= 1 gives 1). |
| `[RMBonusLoot]` `archetype` | 0: equipment nickname | str | 0 | Item dropped. |
| `num_to_drop` | 0: min<br>1: max (optional) | int | 0, 0 | Quantity range; max defaults to min. |
| `faction` | 0...: faction nicknames, or `all` | str | none | `all` (case-insensitive, checked on value 0 only) registers the record for every faction; otherwise each listed faction gets its own copy. **A section without `faction` is discarded**, because records are stored per faction. |
| `difficulty_range` | 0: min<br>1: max | float | 0, 0 | The record is a candidate for mission difficulties inside the closed range. |
| `weight` | 0 | int (read as `GetValueInt`, stored as float) | 0 | The generator picks from eligible `all` and faction-specific records in proportion to their weights. A total weight of 0 yields no drop. |

## `SolarFormations.ini`

Named groups of solar objects (stations, defensive turrets, ...) placed around a battle.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `nickname` | 0 | id | 0 | Formation id; a duplicate keeps the first formation. |
| `type` | 0 | str | - | No effect. |
| `pos` | 0: `mandatory` or `optional`<br>1: solar type<br>2,3,4: x,y,z<br>5..8: quaternion W,X,Y,Z (optional) | str<br>str<br>float | - | One solar slot (repeatable, in order). Solar type is one of `big_solar` (0), `defensive_solar` (1), `killable_neutral` (2), `background_solar` (3). **An unknown word in value 0 or 1 reuses the value of the previous `pos` line** (the first line in the file starts with 0 / 0). The quaternion is normalised; without it the slot has identity orientation. `0, 0, 0, 0` logs an error and gives the identity. |

## `KillableSolars.ini`

Killable solar objects the generator may place, selected by faction, solar type, difficulty and the zone they are in.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `nickname` (in `[KillableSolar]`) | 0 | id | empty | Entry id. **Required**: an entry with no nickname is dropped. |
| `solar_type` | 0 | str | -1 | `big_solar`, `defensive_solar`, `killable_neutral`, `background_solar` (0–3). **Required** (an unset type drops the entry). |
| `string_id` | 0 | int | 0 | Display name string id. |
| `faction` | 0...: faction nicknames or `all` | str | none | Factions that may use this solar; `all` (case-insensitive, value 0) = any. **Required** (an empty list without `all` drops the entry). |
| `archetype` | 0 | nick | 0 | Solar archetype. **Required** (0 drops the entry). |
| `loadout` | 0 | str | 0 | Loadout. **Required**. |
| `hitpoints` | 0: min<br>1: max (optional) | int | 0 | Hit-point range; max defaults to min. Must satisfy `0 < min <= max` or the entry is dropped. If max is above the hit points of the archetype, both values become the hit points of the archetype. |
| `difficulty` | 0: min<br>1: max | float | 0, 0 | Mission difficulty range; must satisfy `0 <= min <= max` with max at most `[RandomMission] max_difficulty` of [decomp_extended.ini](decomp_extended.md#randommission) (default 100), or the entry is dropped. |
| `only_allowed_in_zone_type` | 0...: `rock`, `debris`, `ice`, `lava`, `crystal` | str | 0 (any zone) | Restricts the entry to positions in zones that have **every** listed property. Unknown words are ignored. |
| `pilot_choices` | 0 | int | 1 | The pilot is one of the first `pilot_choices` entries of `pilot_rm_solar_easiest`, `pilot_rm_solar_easy`, `pilot_rm_solar_hard`, `pilot_rm_solar_hardest`. Values outside 1 to 4 are limited with an error line. |

A duplicate `nickname` keeps the first entry that passed validation.

## `VignetteCriticalLoot.ini`

Loot items that the player is asked to destroy, tractor or return.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `faction` (in `[critical_loot]`) | 0...: faction nicknames, or `all` | str | none | Offering factions. |
| `archetype` | 0 | str | 0 | Loot item (`pub::GetEquipmentID`). |
| `name` | 0: string id | int | 0 | Display name. |
| `why_desired` | 0, 1: string ids | int | 0, 0 | Two texts explaining why the loot is wanted. Not used. |
| `type` | 0...: `destroy`, `tractor`, `return` | str | none | Mission kinds the item may be used for (1, 2, 3); other words are ignored. |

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
| `node_id` | 0 | int | -1 | ID of the node (key of the table). |
| `child_node` | 0 | int | none | ID of a child node. Repeatable; a decision node has two children. The probability of the first child is `1 / child count`. |
| `implemented` | 0 | bool | true | `false` disables the node and its subtree. |
| `nickname`, `documentation` | 0 | id | empty | Node name (both keys set the same field). Names listed in [node names](#node-names) select the parts of the mission. Other names have no effect. |
| `weight` | 0 | float | 1.0 | Relative weight when the generator chooses a leaf. Only the weights of leaves count. 0 becomes 1.0. |
| `difficulty` | 0: min<br>1: max | float | 0, 0 | The generator adds the minimums and the maximums of all nodes on a path. It uses the path only for mission difficulties between the two sums. |
| `offer_group` | 0...: faction nicknames, or `all` | str | none | Factions that may offer missions through this node. `all` (value 0, case-insensitive) = every reputation group. A leaf without the offering faction is never chosen; any other node without this key allows every faction. |
| `hostile_group` | 0...: faction nicknames, or `all` | str | none | Factions the NPCs of the mission may belong to. A leaf without the hostile faction is never chosen. Has no effect in other nodes. |
| `allowable_zone_types` | 0...: `open`, `field`, `exclusion` | str | all three | Kinds of zone usable for the battle. If the key is present, only the listed kinds are allowed; without a valid word none is. |
| `offer_text` | see below | | | Texts of the offer (repeatable). If a node has several lines, one is chosen at random. |
| `objective_text` | see below | | | Per-objective texts (repeatable). |
| `failure_text` | 0: string id<br>1...: parameter names | int<br>str | 0 | Text shown when the mission fails. |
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
| `nickname` (in `[ShipClass]`) | 0 | id | 0 | Class id; a duplicate class keeps its first definition. |
| `member` | 0: ship nickname or earlier class nickname | id | none | Adds a member. If the name is the nickname of an **earlier** class that class's members are added instead (flattened). Each member is stored once. Repeatable. |

## `ships\shiparch.ini` (second pass: mission properties)

A second pass over [ship archetypes](archetypes-ships-solars-asteroids.md) reads only the mission properties of `[Ship]` sections ([RandomMissionDB.cpp](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp)).

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `nickname` | 0 | str | 0 | Ship archetype (`pub::GetShipID`). |
| `mission_property` | 0 | str | none | `can_use_berths`, `can_use_med_moors` (stored as the medium-moors property) or `can_use_large_moors` (case-insensitive); other words are ignored. Repeatable; each property is stored once. Kind of dock at which the generator can spawn the ship. |

## `RankDiff.ini`

In single player, the [job board](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp) and [NPCs offering work](../../src/Game/Content/Bases/GenericScripts.cpp) use the same [story stage lookup](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp). A job's difficulty depends on the story stage and the range allowed by the base. The NPC compares the offer with the stage difficulty when choosing a line of dialogue. In multiplayer the file has no effect: the difficulty is a random value in the range of the base, see `[RandomMission] mp_even_difficulty` in [decomp_extended.ini](decomp_extended.md#randommission).

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `rank_diff` (in `[RankDiffDB]`) | 0: story stage name<br>1: difficulty | str<br>float | none | Use a [story stage name](missions-support.md#story-stage-names). A line with an unknown name is left out with an error line. The game limits the difficulty to the range from 0 to `[RandomMission] max_difficulty` (default 100) and sorts entries by stage. |

A missing stage uses the nearest lower entry. Stages below the first entry use that entry. Without any entry the difficulty is 0 and an error line is written. The game scales the stage difficulty down and up by a factor of `1.3689^3` before applying the vendor's limits.

For example, the stock `FreeTime_05_06` entry sets the difficulty to 0.657737 at stage 18. That value stays in effect through Mission 6 and Mission 7 until `FreeTime_07_08` at stage 24.

## `[RandomMission]` save section

The random-mission controller (`DestroyMission`) saves itself with `[RandomMission]`, `type = DestroyMission` followed by the keys below ([RandomMission.cpp](../../src/Game/Content/RandomMissions/RandomMission.cpp)); loading is in `CContentPlayerState::Load` ([ContentPlayerStateLoad.cpp](../../src/Game/Content/Core/ContentPlayerStateLoad.cpp)) and `CRandomMissionLoader::Load`. The loader rebuilds the mission from these values and uses `random_seed` so that the generator picks the same path and texts without a saved path.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `type` | 0: controller name | str (up to 60 chars) | - | Always `DestroyMission` (any case). A section without this line is ignored. |
| `offer_group` | 0 | int | -1 | Offering faction (reputation group id). |
| `offer_base` | 0 | uint | 0 | Base that offered the mission. |
| `offer_ids` | 0 | int | 0 | Offer string id. |
| `reward` | 0 | int | 0 | Cash reward. |
| `rep_reward` | 0 | float | 0 | Reputation gained. |
| `rep_hit` | 0 | float | 0 | Reputation lost with the hostile group. |
| `difficulty` | 0 | float | 0 | Mission difficulty. |
| `jump_pref` | 0 | int | 0 | Route preference passed to the jump-route search (gate/hole preference). |
| `enemy_group` | 0 | uint | `0xFFFFFFFF` | Hostile faction. |
| `dest_sys` | 0 | uint | 0 | Destination system id. |
| `objective_pos` | 0,1,2 | **int** | 0,0,0 | Objective position; fractions are cut off on load. |
| `objective_zone` | 0 | uint | 0 | Zone id; added to the global list of used objective zones. |
| `random_seed` | 0 | uint | 0 | Seed used to re-create the same vignette. |

The loader takes the first matching key on each line and ignores unknown keys. The game writes this section only in single player.
