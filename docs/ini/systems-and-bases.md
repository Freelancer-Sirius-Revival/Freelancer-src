# Per-system and per-base content data (Content.dll)

This page documents the system and base data that `Content.dll` (`src/Game/Content/`) reads for zone population, route planning, solar NPCs and the missions, characters and news of each base. See [world data](world-data.md) for keys that Common, Server and Client read from the same files.

In [`freelancer.ini`](freelancer-ini.md), `[Data] universe` names [`universe\universe.ini`](world-data.md). Each `[system] file` entry names a path relative to the universe directory, typically `Systems\<Xx##>\<Xx##>.ini`.

Content opens the system file with the server function `pub::BuildSystemReader` ([PubMisc.cpp](../../src/Game/Server/PubMisc.cpp)) and enumerates its zones with `pub::System::EnumerateZones` ([Pub.cpp](../../src/Game/Server/Pub.cpp)).

All other files on this page have fixed names in the [Data directory](parsers.md#file-path-resolution).

See [common conventions](parsers.md#conventions-used-in-the-other-pages) for value types and [AI and encounter conventions](ai-and-encounters.md#conventions-used-by-every-table-below) for nickname matching and duplicate records.

## 1. Loading order

| Step | Trigger | What is read |
|---|---|---|
| Game tables | `GameSupport` controller constructor | The fixed-name tables of [ai-and-encounters.md](ai-and-encounters.md) and `missions\news.ini` (section 6). |
| Load game | `LOAD_GAME` message with the save-file reader | `LoadDynBaseInfo` rebuilds the base table and reads the `[BaseFaction]` data of every base from `missions\mBases.ini` (`BuildContentBases`, [BaseDB.cpp](../../src/Game/Content/Bases/BaseDB.cpp)); `LoadDynSysInfo` rebuilds the system table; the `[DynBaseInfo]` / `[DynSysInfo]` sections are scanned (section 7); then the path tables (section 4). |
| Player enters a base | `BASE_ENTER` message (`CContentBase::Load`) | The base's `[MVendor]`, `[GF_NPC]` and `[mRoom]` sections of `mBases.ini` (reference counted: read when the first player enters, dropped when the last leaves). |
| System with encounters | `SYSTEM_LOADED` message (`CSystemInfo::LoadFull`, [SystemInfo.cpp](../../src/Game/Content/Universe/SystemInfo.cpp)) | The system file: solar NPCs, `[EncounterParameters]`, `[Object]`, zones with population keys. |
| System without encounters | route planning and random missions (`CSystemInfo::Load(false)`) | The same file with encounters off: only `[System]`/`[SystemInfo]`, `[Object]` and the zone keys that do not belong to the population block. |

`CSystemInfo::LoadFromReader` reads the file only when the first caller requests it. Subsequent callers share the data until the reference count returns to zero.

---

## 2. `universe.ini` and the system file: Content's share

[Common](world-data.md) reads `universe\universe.ini`. Content reopens it only to collect `[System]` nicknames for `WriteSystemPathTables` (section 4).

Within a system file, Content reads `[System]` or `[SystemInfo]`, `[EncounterParameters]`, `[Object]` and `[Zone]`. See [world data](world-data.md) and [client visual effects](client-world-fx.md) for `[Music]`, `[Ambient]`, `[Background]`, `[Asteroids]` and `[Nebula]`.

## 3. System files (Content's view)

### 3.1 `[EncounterParameters]`

Read by `CSystemInfo::LoadFromReader` ([SystemInfo.cpp](../../src/Game/Content/Universe/SystemInfo.cpp)) only when encounters are enabled. **Put the encounter ID first and the file name second.** The loader reads these values by position, ignoring the key names.

```
[EncounterParameters]
nickname = example_enc_01
filename = missions\encounters\example_enc_01.ini
```

| Line | Key (not checked) | Type | Meaning |
|---|---|---|---|
| 1 | `nickname` | id | Name of the encounter. `encounter = id, level, weight` of a zone refers to it. |
| 2 | `filename` | string | Encounter file, relative to the data folder. If it cannot be opened, the section is ignored and an error is logged. Format: [ai-and-encounters.md](ai-and-encounters.md#3-encounter-parameter-files). |

Repeating an ID replaces its parameters in the same slot. Each zone copies the parameters it needs during system loading. Later edits to the file do not affect a loaded system.

### 3.2 `[System]` / `[SystemInfo]`

| Key | Type | Default | Meaning |
|---|---|---|---|
| `local_faction` | string | group 0 | No effect: reputation group of the system's local faction. `[System]` and `[SystemInfo]` are both accepted as section name. |
| `rpop_solar_detection` | bool | true | Single player: random population spawns only where no ship or solar is within 200 m, and its paths avoid solars. `false`: both checks are off. Works only in `[SystemInfo]`. |

### 3.3 `[Object]` sections: solar NPC keys

Content records trade lane rings, jump gates and jump holes, and makes solar NPCs of objects with certain keys. [`[Object]`](world-data.md#25-object) describes all keys of the section.

### 3.4 Zone sections (`SystemZoneEnumerator.cpp` and `ZonePopulation.cpp`)

[`SystemZone::Parse`](../../src/Game/Content/Universe/SystemZoneEnumerator.cpp) reads each zone. When encounters are enabled, [`ZonePopulation::ParseValue`](../../src/Game/Content/Encounters/ZonePopulation.cpp) reads the remaining population keys. [Common.dll](world-data.md) reads zone geometry and property flags.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | string | none | Name of the zone. Two words in it have an effect, only in this spelling. `Tradelane`: a `BOX` zone is a trade lane if its x and y sizes are below a tenth of its z size. `vignette`: zone is lawful for random missions (see `mission_type`), unless it is an exclusion zone. In the original exclusion zones are lawful too ([GA-055](../retail_bugs_fixed.md#ga-055)). |
| `path_label` | string label, ints | none | Makes the zone part of a patrol or trade path: `path_label = label, index, ...`. All zones with the same label are one path. Its indices must run from 1 without a gap. Zones after a gap are left out and an error is logged. |
| `usage` | list of words | 0 | Use of the path in `path_label`: `trade`, `patrol` or both, in any letter case. Other words are ignored. |
| `mission_eligible` | bool | false | No effect. |
| `faction` | - | - | No effect on ships: for them, only `faction` lines after an `encounter` line count. Nav map uses this line. |
| `density` | int | 0 | Largest number of NPC ships near the zone. |
| `repop_time` | float | 10 | Higher value: new NPC ships appear more slowly. Chance per spawn check is the number of missing ships (`density` minus NPC ships near the zone) divided by this value. `0` or less counts as 1. |
| `mission_type` | list of words | see text | Decides which random missions can use the zone: `lawful` zones for lawful factions, `unlawful` zones for unlawful ones. Both words are possible, in any letter case. A line with neither word means lawful. Without this key only zones with `vignette` in the nickname are lawful. |
| `vignette_type` | string | 1 | Kind of random mission that can use the zone: `field`, `exclusion` or any other word for all the rest, in any letter case. A part of the mission tree is used only if its `allowable_zone_types` allows this kind. |

A zone is **dropped** when it has no `path_label`, is neither lawful nor unlawful, and (with encounters loaded) has none of the population keys below.

Population keys (read only when encounters are loaded; any of them marks the zone as populated):

| Key | Type | Default | Meaning |
|---|---|---|---|
| `encounter` | id, float, float | none | Encounter that can spawn in the zone: `encounter = id, level, weight`. Repeatable. ID is the nickname of an `[EncounterParameters]`. Level is a whole number and adds `diff<level>` to the [ship classes](ai-and-encounters.md#31-encounterformation). Weight is relative to other encounters of the zone. Without a weight an error is logged, and only formations with a star spawn. With an unknown ID the line and its `faction` lines are ignored. |
| `faction` (after `encounter`) | string, float | none | Directly following lines `faction = group, weight` are consumed by the preceding `encounter` key (the first non-`faction` line ends the run and is processed normally). They give the encounter its faction weights. An unknown faction has no ships and gives an error line. |
| `density_restriction` | int, id | none | Largest number of ships of one type near the zone: `density_restriction = count, type`. Repeatable. |
| `population_additive` | bool | true | `true`: zone also spawns ships for a player outside it. He must be within `[SpacePop] near_zone_distance` (2,000 m), or within 4,000 m with the zone in view. `false`: it spawns ships only for players inside it. |
| `tradelane_attack` | float | 0 | Chance of an attack on a trade lane in this zone, in percent. It counts only for zones of a patrol path with a faction that is hostile to the player. |
| `max_battle_size` | int | 0 | Limits new ships while a player fights: zone spawns an encounter for that player only if there are fewer hostile contacts than this value. `0`: none during combat. |
| `relief_time` | float | 15 | Seconds after a player's fight before the zone spawns an encounter for this player again. |

---

## 4. Shortest-path tables between systems

Three tables store the shortest routes between systems.

- `Universe\systems_shortest_path.ini`: every connection.
- `Universe\shortest_legal_path.ini`: jump gates only.
- `Universe\shortest_illegal_path.ini`: jump holes only.

`LoadSystemPathTables` ([SystemConnections.cpp](../../src/Game/Content/Universe/SystemConnections.cpp)) reads them on `LOAD_GAME`. The stock data includes all three files.

`InitSystemPathTables` tests whether `systems_shortest_path.ini` can be opened under the Data path. If it cannot, the tables are computed from the system connections (a search over the connections of each system that skips locked gates) and written by `WriteSystemPathTables`.

The writer saves text files to `..\data\Universe\<name>.ini` relative to the **working directory**, even if `freelancer.ini` specifies another Data path.

The writer takes the system names from the `nickname` of every `[System]` section of `Universe\universe.ini` (cut to 15 characters).

Format (each of the three files):

```
[SystemConnections]

Path = from_system, to_system, system_1, system_2

```

One `[SystemConnections]` section per source system, one `Path` line per destination:

| Key | Type | Meaning |
|---|---|---|
| `Path` | string, string, strings... | Shortest route between two systems: `Path = start, destination, system, system, ...`. Only the number of systems in the route counts. |

Use only `Path` lines and keep `from` the same throughout each section. The last `from` identifies the section. An unknown source system discards the entire section. Other keys insert an empty route for the previous destination or system 0. A missing or empty table supplies no routes.

---

## 5. `missions\mBases.ini`

`mBases.ini` defines which factions run a base, which missions its bar offers and which characters appear in each room. Each `[MBase]` starts a group of sections.

```
[MBase]
nickname = example_base
local_faction = example_group
diff = 12
msg_id_prefix = example_prefix

[BaseFaction]
faction = example_group
weight = 1.0
mission_type = DestroyMission, 5, 20, 2.0
npc = example_npc

[MVendor]
num_offers = 2, 5

[GF_NPC]
nickname = example_npc
; Additional character keys omitted

[mRoom]
nickname = Bar
fixture = example_npc, placement_name, fidget_script, role
```

* **Pass 1** (`BuildContentBases`, [BaseDB.cpp](../../src/Game/Content/Bases/BaseDB.cpp); `CContentBase::LoadFactions`). **Put `nickname` first in every `[MBase]`.** The loader passes the first value to `GetBaseID` regardless of the key name. It reads the rest of the section and any `[BaseFaction]` sections before the next `[MBase]`. The sections of an unknown base are ignored with a warning in the log.
* **Pass 2** (`CContentBase::Load`). When the first player enters a base, the loader reopens the file and matches the `[MBase]` nickname without regard to case. It reads `[MVendor]`, `[GF_NPC]` and `[mRoom]` until the next `[MBase]`, skipping `[BaseFaction]`.

### 5.1 `[MBase]` (pass 1)

| Key | Type | Default | Meaning |
|---|---|---|---|
| `nickname` | string | none | Nickname of the base in `universe.ini`. It must be the first key of the section. |
| `local_faction` | string | -1 | Faction to which the base belongs. In the first talk, a bar character of this faction greets with other words (script segment `D07AG`) than a character of another faction (`D07BG`). Bartenders and shopkeepers do not use it. |
| `diff` | int | 10 | No effect. |
| `msg_id_prefix` | string | empty | Voice line with the name of the base, such as `gcs_refer_base_Li01_01_Base`. NPCs say it when they name the base as a place. It is played as `<prefix>-` (separator [`[Comm] base_name_separator`](decomp_extended.md#comm)). Without this key the station or capital ship of the base does not hail NPC ships that come within 2,500 m. At most 63 characters. |

### 5.2 `[BaseFaction]` (pass 1)

| Key | Type | Default | Meaning |
|---|---|---|---|
| `faction` | string | -1 | Faction that is present at the base. With at least one `mission_type` it offers missions at the mission vendor. A player who is hostile to it gets no offers. All `npc` characters of this section belong to it. An unknown faction logs an error and offers no missions. |
| `weight` | float | -1 | How often the base picks this faction for random characters and missions, relative to its other factions. A faction with weight 0 or less, or without this key, has no random characters. |
| `mission_type` | string, float, float, [float] | none | Difficulty of missions that this faction offers: `mission_type = DestroyMission, min, max, weight`. Repeatable. **First value has no effect**, because the type is always `DestroyMission`. Weight sets how often this line is used, relative to the others. Without it the weight is 1.0. Limits of difficulty are not checked here. |
| `npc` | id | none | Character of this base that belongs to this faction: nickname of a `[GF_NPC]`. Repeatable. It replaces `affiliation` of the character. |

### 5.3 `[MVendor]` (pass 2)

| Key | Type | Default | Meaning |
|---|---|---|---|
| `num_offers` | int min, int max | 0, 0 | Number of missions that the mission vendor offers: lowest and highest number. A random number between them is chosen each time. |

### 5.4 `[GF_NPC]` (pass 2)

Source: [BaseDB.cpp](../../src/Game/Content/Bases/BaseDB.cpp).

Define one base character per section. The loader keeps the first definition of each nickname. A record without nickname, body, voice or individual_name is left out with an error line. A complete record needs `nickname`, `voice`, `individual_name` and a body supplied by `body` or `base_appr`. Use the [character appearance keys](missions-support.md#specific_npcini) plus the keys below.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `misn` | string, float, float | none | Mission that the character offers: `misn = type, min, max`. Repeatable. Lowest and highest difficulty are limited to 0 and `[RandomMission] max_difficulty` (default 100 in [decomp_extended.md](decomp_extended.md#randommission)). Type is not checked. |
| `bribe` | string, int, int | none | Bribe that the character offers: `bribe = group, cost, text`. Repeatable. It is offered while reputation with the group is below `[Bar] bribe_target_reputation` (default 0.6) and raises reputation to this value. Price is cost × missing reputation × 10. A line with an unknown group or cost 0 is ignored. |
| `know` | int, int, int, int | none | Information that the character sells: `know = question, text, price, level`. Repeatable. Question and text are resource IDs. Level is the required reputation from 0 to 3 (`[Bar] rumor_reputation_level_0` to `_3`). A line with a higher level is ignored. Each text is sold only once. |
| `rumor`, `rumor_type2` | string, string, int, ints... | none | Rumour that the character tells: `rumor = first stage, last stage, level, text, ...`. Repeatable. Both keys do the same. Stages are parts of the story, such as `base_0_rank`, `mission_01a_accepted` or `mission_end` ([list](../../src/Game/Content/Core/ContentStageNames.cpp)), in any letter case. Level is the required reputation from 0 to 3 (`[Bar] rumor_reputation_level_0` to `_3`, defaults 0.0, 0.2, 0.4 and 0.6). At most 8 text IDs count. With an unknown last stage only the first stage counts. A line with an unknown first stage or another level is left out and an error is logged. |
| `room` | string | none | Room of this base in which the character can appear. Repeatable. An unknown room logs an error. |

### 5.5 `[mRoom]` (pass 2)

| Key | Type | Default | Meaning |
|---|---|---|---|
| `nickname` | string | none | Nickname of the room in the files of the base. Section is ignored if the base has no such room. |
| `character_density` | int | 0 | Largest number of characters in the room, fixtures included. Random characters are added up to this number, one for each free `Zg/NPC/m.../A` place. |
| `fixture` | string npc, string placement, string fidget, string role | none | Character that always stands at one place of the room: `fixture = npc, placement, fidget, role`. Repeatable. Its `[GF_NPC]` must come **before** this section, and the room file must define the placement. Otherwise the line is skipped and an error is logged. An empty fidget means a random script. Role is a free text, such as `bartender` or `trader`, by which RTC scripts find the character. It is not checked. |

### 5.6 Set in the original data, not read

| Section | Key | Example |
|---|---|---|
| `[BaseFaction]` | `offers_missions` | no value |
| `[GF_NPC]` | `knowdb` | `li01_10` |
| `[GF_NPC]` | `rumorknowdb` | `li01_13` |

---

## 6. `missions\news.ini`

Read by `LoadNewsItems` ([BaseSupport.cpp](../../src/Game/Content/Bases/BaseSupport.cpp)); each `[NewsItem]` section is appended to the list in file order (no duplicate check). Which items a base shows depends on `base` and `rank`.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `base` | string | none | Base that shows this item. Repeatable. |
| `rank` | string, string | all stages | Part of the story in which the item is shown: first and last stage, as in `rumor`. An unknown name logs an error and changes nothing. |
| `breaking` | flag | off | Headline also runs in the moving text line of the base. In the news window the item comes after items with `autoselect` or icon `critical`, but before all others. Key needs no value. |
| `autoselect` | flag | off | Item comes first in the news window, which opens with the first item selected. Key needs no value. |
| `icon` | string | category 0 | Icon of the item in the news window: `critical`, `world`, `mission`, `system`, `faction` or `universe`. `critical` items come before others. Any other word is ignored. |
| `category` | int | none | No effect: news window does not show this text. |
| `headline` | int | none | String ID of the headline in the list of the news window. |
| `text` | int, ints... | none | Text of the article. Value 0 is its string ID. Each further value is the string ID of a text that is added to it. |
| `logo` | string | `genericnews` | Picture of the item in the news window: texture name in `Interface\NeuroNet\NewsVendor\NewsVendor.txm`. An unknown name logs an error when the player selects the item. |
| `audio` | string | none | No effect. Stock files contain `audio = true`. |

---

## 7. Save-game sections `[DynBaseInfo]` and `[DynSysInfo]`

Content reads both sections on `LOAD_GAME`, but they have no effect; see [`[DynBaseInfo]` and `[DynSysInfo]`](saves-and-initial-world.md#dynbaseinfo-and-dynsysinfo).
