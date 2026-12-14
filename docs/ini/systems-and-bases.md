# Per-system and per-base content data (Content.dll)

`Content.dll` reads system and base data to populate zones, plan routes, place NPCs and choose missions and news for each base. The code is in `src/Game/Content/`. See [world data](world-data.md) for keys that Common, Server and Client read from the same files.

In [`freelancer.ini`](freelancer-ini.md), `[Data] universe` points to [`universe\universe.ini`](world-data.md). Each `[system] file` entry names a path relative to the universe directory, typically `Systems\<Xx##>\<Xx##>.ini`.

Content asks the server to open the system file with `pub::BuildSystemReader` ([PubMisc.cpp:576](../../src/Game/Server/PubMisc.cpp#L576)) and enumerate its zones with `pub::System::EnumerateZones` ([Pub.cpp:376](../../src/Game/Server/Pub.cpp#L376)).

All other files on this page have fixed names and are opened with `OpenContentDataINI` ([DataPath.cpp:16](../../src/Game/Content/Core/DataPath.cpp#L16)). The name is joined to the Data directory (`data path` in `[Freelancer]` of `freelancer.ini`).

[parsers.md](parsers.md) describes the grammar, the case rules, the `get_value_*` accessors and the text and BINI formats. The conventions of the key tables (types, "not validated", "first definition wins", hashed ids) are the same as in [ai-and-encounters.md](ai-and-encounters.md#conventions-used-by-every-table-below).

## 1. Loading order

| Step | Trigger | What is read |
|---|---|---|
| Game tables | `GameSupport` controller constructor | The fixed-name tables of [ai-and-encounters.md](ai-and-encounters.md) and `missions\news.ini` (section 6). |
| Load game | `LOAD_GAME` message with the save-file reader | `LoadDynBaseInfo` rebuilds the base table and reads the `[BaseFaction]` data of every base from `missions\mBases.ini` (`BuildContentBases`, [BaseDB.cpp:426](../../src/Game/Content/Bases/BaseDB.cpp#L426)); `LoadDynSysInfo` rebuilds the system table; the `[DynBaseInfo]` / `[DynSysInfo]` sections are scanned (section 7); then the path tables (section 4). |
| Player enters a base | `BASE_ENTER` message (`CContentBase::Load`, [BaseDB.cpp:243](../../src/Game/Content/Bases/BaseDB.cpp#L243)) | The base's `[MVendor]`, `[GF_NPC]` and `[mRoom]` sections of `mBases.ini` (reference counted: read when the first player enters, dropped when the last leaves). |
| System with encounters | `SYSTEM_LOADED` message (`CSystemInfo::LoadFull`, [SystemInfo.cpp:361](../../src/Game/Content/Universe/SystemInfo.cpp#L361)) | The system file: solar NPCs, `[EncounterParameters]`, `[Object]`, zones with population keys. |
| System without encounters | route planning and random missions (`CSystemInfo::Load(false)`) | The same file with encounters off: only `[System]`/`[SystemInfo]`, `[Object]` and the zone keys that do not belong to the population block. |

`CSystemInfo::LoadFromReader` reads the file only when the first caller requests it. Subsequent callers share the data until the reference count returns to zero.

---

## 2. `universe.ini` and the system file: Content's share

[Common](world-data.md) reads `universe\universe.ini`. Content reopens it only to collect `[System]` nicknames for `WriteSystemPathTables` (section 4).

Within a system file, Content reads `[System]` or `[SystemInfo]`, `[EncounterParameters]`, `[Object]` and `[Zone]`. See [world data](world-data.md) and [client visual effects](client-world-fx.md) for `[Music]`, `[Ambient]`, `[Background]`, `[Asteroids]` and `[Nebula]`.

## 3. System files (Content's view)

### 3.1 `[EncounterParameters]`

Read by `CSystemInfo::LoadFromReader` ([SystemInfo.cpp:55](../../src/Game/Content/Universe/SystemInfo.cpp#L55)) only when encounters are enabled. **Put the encounter ID first and the file name second.** The loader reads these values by position, ignoring the key names.

```
[EncounterParameters]
nickname = example_enc_01
filename = missions\encounters\example_enc_01.ini
```

| Line | Key (not checked) | Type | Meaning |
|---|---|---|---|
| 1 | `nickname` | id | Encounter id: `CreateID(value 0)`. Zones refer to it with `encounter = id, level, chance` (section 3.4). |
| 2 | `filename` | string | Path relative to the Data path (copied into a 259-character buffer). The file is opened with `OpenContentDataINI`; if it cannot be opened the section is skipped silently. Format: [ai-and-encounters.md](ai-and-encounters.md#3-encounter-parameter-files). |

Repeating an ID replaces its parameters in the same slot. Each zone copies the parameters it needs during system loading. Later edits to the file do not affect a loaded system.

### 3.2 `[System]` / `[SystemInfo]`

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `local_faction` | string | group 0 | Reputation group nickname of the system's local faction. Both header spellings `[System]` and `[SystemInfo]` are accepted. | [SystemInfo.cpp:84](../../src/Game/Content/Universe/SystemInfo.cpp#L84) |
| `rpop_solar_detection` | bool | true | Only read from `[SystemInfo]` (by `LoadSolarNpcs`, single player only passes it on to the random-population module): whether solar objects are used to detect the player for random population. | [SystemInfo.cpp:350](../../src/Game/Content/Universe/SystemInfo.cpp#L350) |

### 3.3 `[Object]` sections: solar NPC keys

Two independent passes read every `[Object]` section.

**Pass A: jump gates, jump holes and trade-lane rings** (`LoadFromReader`, [SystemInfo.cpp:55](../../src/Game/Content/Universe/SystemInfo.cpp#L55)). The loader reads keys in file order. If `archetype` names anything other than a ring, gate or hole, this pass skips the remaining keys and omits the object.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `nickname` | string | 0 | Object nickname, converted with `GetNicknameID`. |
| `pos` | 3 floats | 0, 0, 0 | Position. |
| `rotate` | 3 floats | 0, 0, 0 | Euler angles in degrees (values 0, 1, 2 = x, y, z), converted to a rotation matrix. |
| `archetype` | string | none | `Trade_Lane_Ring`, `jumpgate` or `jumphole` (case-insensitive). Others end the section. A ring is recorded with nickname, position, rotation, `prev_ring`, `next_ring`, `reputation`; a gate or hole as a jump (type 1 / 2) with `goto`. |
| `prev_ring`, `next_ring` | string | 0 | Neighbouring ring nicknames. |
| `goto` | string system, string object | 0, 0 | Destination system nickname (value 0) and destination object nickname (value 1). |
| `reputation` | string | uninitialised in retail | Reputation group nickname of the ring. |

**Pass B: solar NPCs** (`LoadSolarNpcs`, [SystemInfo.cpp:311](../../src/Game/Content/Universe/SystemInfo.cpp#L311), keys in [SolarNpc.cpp:21](../../src/Game/Content/NPCs/SolarNpc.cpp#L21)). A solar object becomes an NPC when it has a `nickname` and at least one of: a `behavior`, a `base`, a docking target on the object itself, a `reputation`, or a `msg_id_prefix`.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `nickname` | string | empty | Object nickname (at most 47 characters). |
| `base` | string | none | Base nickname (`GetBaseID`); only the first `base` key of a section is used. The base must already be in the content-base table. |
| `reputation` | string | -1 | The solar object's faction. |
| `pilot` | id | none | Pilot personality id ([ai-and-encounters.md](ai-and-encounters.md#1-pilot-personalities-missionspilots_populationini-missionspilots_storyini)); applied only if that pilot exists. |
| `behavior` | string | -1 | Leader state graph name from `AI\state_graph.db` (case-insensitive); unknown names give -1, which stops the NPC from receiving an AI state. |
| `msg_id_prefix` | string | empty | Comm message prefix (at most 63 characters). |

### 3.4 Zone sections (`SystemZoneEnumerator.cpp` and `ZonePopulation.cpp`)

For every zone the server enumerates, the reader is placed on that zone's section and `SystemZone::Parse` ([SystemZoneEnumerator.cpp:151](../../src/Game/Content/Universe/SystemZoneEnumerator.cpp#L151)) reads the rest of it. Keys it does not know are passed to the population parser `ZonePopulation::ParseValue` ([SystemZoneEnumerator.cpp:252](../../src/Game/Content/Universe/SystemZoneEnumerator.cpp#L252)) (only when encounters are loaded) and otherwise ignored. Zone geometry keys (`pos`, `rotate`, `shape`, `size`, `property_flags` and so on) belong to Common ([world-data.md](world-data.md)).

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | string | none | `CreateID(value 0)` gives the zone ID. Two **case-sensitive** substring checks (`strstr`) affect the zone. `vignette` marks it lawful. `Tradelane` marks a trade-lane zone only for `BOX` (shape code 3) with both x and y sizes below one tenth of the z size. |
| `path_label` | string label, ints | none | Patrol/trade path label: value 0 the label id, values 1.. path indices (duplicates removed, first-seen order). The zone then belongs to a path. |
| `usage` | list of words | 0 | `trade` (flag 0x10) and `patrol` (flag 0x01), case-insensitive, any number of values; other words are ignored. Applies to the zone's path label. |
| `mission_eligible` | bool | false | Whether random missions may use the path. |
| `faction` | - | - | Recognised and ignored at zone level (the faction lines that matter follow an `encounter` key, below). |
| `density` | int | 0 | Maximum number of NPC ships near the zone. |
| `repop_time` | float | 10 | Repopulation time in seconds; a value of 0 or less is replaced by 1. |
| `mission_type` | list of words | zone is lawful | Resets the lawful flag, then `lawful` / `unlawful` (case-insensitive, any count) set the matching flag; if neither is present the zone is lawful. |
| `vignette_type` | string | 1 | `field` -> 2, `exclusion` -> 4, any other text -> 1 (case-insensitive). |

A zone is **dropped** when it has no `path_label`, is neither lawful nor unlawful, and (with encounters loaded) has none of the population keys below.

Population keys (read only when encounters are loaded; any of them marks the zone as populated):

| Key | Type | Default | Meaning |
|---|---|---|---|
| `encounter` | id, float, float | none | Repeatable. Use `encounter = id, level, weight`. Each line copies the named `[EncounterParameters]`. Unknown IDs cause the loader to skip the encounter and its following `faction` lines. The loader truncates `level` to an integer and adds `diff<level>` to the [ship classes](ai-and-encounters.md#31-encounterformation). The weight is relative to the zone's other encounters. |
| `faction` (after `encounter`) | string, float | none | Directly following lines `faction = group, weight` are consumed by the preceding `encounter` key (the first non-`faction` line ends the run and is processed normally). They give the encounter its faction weights. |
| `density_restriction` | int, id | none | Repeatable; maximum count (value 0) of ships of a type (value 1, hashed id) allowed near the zone. |
| `population_additive` | bool | true | |
| `tradelane_attack` | float | 0 | Trade-lane attack probability for the zone, written as a percentage (stored divided by 100). |
| `max_battle_size` | int | 0 | |
| `relief_time` | float | 15 | Forced to 0 if `repop_time` is negative at that moment. |

---

## 4. Shortest-path tables between systems

Three tables store the shortest routes between systems.

- `Universe\systems_shortest_path.ini`: every connection.
- `Universe\shortest_legal_path.ini`: jump gates only.
- `Universe\shortest_illegal_path.ini`: jump holes only.

`LoadSystemPathTables` ([SystemConnections.cpp:336](../../src/Game/Content/Universe/SystemConnections.cpp#L336)) reads them on `LOAD_GAME`. The game normally generates them itself.

`InitSystemPathTables` ([SystemConnections.cpp:372](../../src/Game/Content/Universe/SystemConnections.cpp#L372)) tests whether `systems_shortest_path.ini` can be opened under the Data path. If it cannot, the tables are computed from the system connections (a search over the connections of each system that skips locked gates) and written by `WriteSystemPathTables` ([:450](../../src/Game/Content/Universe/SystemConnections.cpp#L450)).

The writer saves text files to `..\data\Universe\<name>.ini` relative to the **working directory**, even if `freelancer.ini` specifies another Data path.

The writer takes the system names from the `nickname` of every `[System]` section of `Universe\universe.ini` (cut to 15 characters).

Format (each of the three files):

```
[SystemConnections]

Path = from_system, to_system, system_1, system_2

```

One `[SystemConnections]` section per source system, one `Path` line per destination ([SystemConnections.cpp:306](../../src/Game/Content/Universe/SystemConnections.cpp#L306)):

| Key | Type | Meaning |
|---|---|---|
| `Path` | string, string, strings... | Value 0 source system nickname, value 1 destination system nickname, values 2.. the systems of the route, each resolved with `GetSystemID`. The route length is what the tables return. |

A section is stored under its last `from`; a section whose `from` resolves to no system id is dropped. A line with any key other than `Path` makes the loader insert an empty route for the previous destination (or for system 0), so no other key should appear. If a table is missing or empty, route lookups find nothing. The first of the three files is the only one tested for existence.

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
...

[mRoom]
nickname = Bar
fixture = example_npc, placement_name, fidget_script, role
```

* **Pass 1** (`BuildContentBases`, [BaseDB.cpp:426](../../src/Game/Content/Bases/BaseDB.cpp#L426); `CContentBase::LoadFactions`, [:168](../../src/Game/Content/Bases/BaseDB.cpp#L168)). **Put `nickname` first in every `[MBase]`.** The loader passes the first value to `GetBaseID` regardless of the key name. It reads the rest of the section and any `[BaseFaction]` sections before the next `[MBase]`. An unknown base ends the entire scan unless another `[MBase]` follows immediately.
* **Pass 2** (`CContentBase::Load`, [:243](../../src/Game/Content/Bases/BaseDB.cpp#L243)). When the first player enters a base, the loader reopens the file and matches the `[MBase]` nickname without regard to case. It reads `[MVendor]`, `[GF_NPC]` and `[mRoom]` until the next `[MBase]`, skipping `[BaseFaction]`.

### 5.1 `[MBase]` (pass 1, rest of the section after the nickname line)

| Key | Type | Default | Meaning |
|---|---|---|---|
| `local_faction` | string | -1 | Reputation group nickname of the base's local faction. |
| `diff` | int | 10 | Difficulty level of the base. |
| `msg_id_prefix` | string | empty | Comm message prefix. |

### 5.2 `[BaseFaction]` (pass 1)

| Key | Type | Default | Meaning |
|---|---|---|---|
| `faction` | string | -1 | Reputation group nickname. |
| `weight` | float | -1 | Selection weight among the base's factions. |
| `mission_type` | string, float, float, [float] | none | Repeatable. **Value 0 is not read** (the type is always `DestroyMission`); value 1 minimum and value 2 maximum difficulty (not clamped here); optional value 3 weight (default 1.0). The entry is stored only if the build flag for the current game mode is set; both flags are always true in the decomp. |
| `npc` | id | none | Repeatable; a `[GF_NPC]` nickname of this base that belongs to this faction. After loading, every NPC named here gets this section's faction as affiliation (overriding the NPC's own `affiliation`). Duplicates are ignored. |

### 5.3 `[MVendor]` (pass 2)

| Key | Type | Default | Meaning |
|---|---|---|---|
| `num_offers` | int min, int max | 0, 0 | Number of mission offers shown by the mission vendor. |

### 5.4 `[GF_NPC]` (pass 2)

Source: [BaseDB.cpp:52](../../src/Game/Content/Bases/BaseDB.cpp#L52).

A bar/base character. Stored under `CreateID(nickname)` (first definition wins). The loader computes whether the record is complete (nickname, a body from `body` or from a `base_appr` costume, a voice and an `individual_name`) but its caller does not test the result, so incomplete records are stored too. These keys are the character-description keys of [ai-and-encounters.md](ai-and-encounters.md#62-missionsspecific_npcini---npc): `nickname`, `base_appr`, `head`, `body`, `lefthand`, `righthand`, `accessory`, `voice`, `individual_name`, `affiliation`. In addition:

| Key | Type | Default | Meaning |
|---|---|---|---|
| `misn` | string, float, float | none | Repeatable mission offer: value 0 mission type text (stored, not validated here), values 1 and 2 minimum and maximum difficulty, each clamped to `0..[RandomMission] max_difficulty` (default 100 in [decomp_extended.md](decomp_extended.md#randommission)). |
| `bribe` | string, int, int | none | Repeatable. Value 0 reputation group nickname, value 1 cost, value 2 text id. Dropped if the group is unknown or the cost is 0. Offered while the player's standing with the group is below `[Bar] bribe_target_reputation` (default 0.6; [BaseNpcRecords.cpp:64](../../src/Game/Content/Bases/BaseNpcRecords.cpp#L64)). |
| `know` | int, int, int, int | none | Repeatable. Value 0 and value 1 are resource ids (value 1 is also the key under which the player's "already heard" record is kept), value 2 the price, value 3 the required reputation tier 0-3. Dropped when value 3 is 4 or more ([BaseNpcRecords.cpp:95](../../src/Game/Content/Bases/BaseNpcRecords.cpp#L95)). |
| `rumor`, `rumor_type2` | string, string, int, ints... | none | Repeatable (both keys give the same record kind). Value 0 and value 1 are mission-stage names (first and last stage in which the rumour is told), value 2 the required reputation tier, values 3.. rumour ids (the decomp stores at most 8). Stage names are matched case-insensitively against a table of 42 named stages (`base_0_rank`, `mission_01a_loaded`, `mission_01a_accepted`, ... `freetime_NN_MM`, ... `mission_end`; slot 6 unused, followed by a null terminator); an unknown name keeps the previous value. Tier values index a four-entry threshold table (`[Bar] rumor_reputation_level_0..3`, defaults 0.0, 0.2, 0.4, 0.6) and are not validated ([BaseNpcRecords.cpp:105](../../src/Game/Content/Bases/BaseNpcRecords.cpp#L105), table at [ContentStageNames.cpp:11](../../src/Game/Content/Core/ContentStageNames.cpp#L11)). |
| `room` | string | none | Repeatable; a room (location) nickname of this base (`FindLocation`) where the character may appear. |

### 5.5 `[mRoom]` (pass 2)

| Key | Type | Default | Meaning |
|---|---|---|---|
| `nickname` | string | none | Location nickname of the room inside the base (`FindLocation`). A room whose id resolves to nothing is dropped. |
| `character_density` | int | 0 | Number of characters placed in the room. |
| `fixture` | string npc, string placement, string fidget, string role | none | Repeatable. Use `fixture = npc, placement, fidget, role`. Define the `[GF_NPC]` **before** the fixture and the placement in the room file. The loader skips fixtures missing either definition. Leave `fidget` empty for a random script. RTC scripts match the free-text role, such as `bartender` or `trader`. The loader does not validate it. |

---

## 6. `missions\news.ini`

Read by `LoadNewsItems` ([BaseSupport.cpp:158](../../src/Game/Content/Bases/BaseSupport.cpp#L158)); each `[NewsItem]` section is appended to the list in file order (no duplicate check). Which items a base shows depends on `base` and `rank`.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `base` | string | none | Repeatable; base nickname (`GetBaseID`) the item is shown at; duplicates ignored. |
| `rank` | string, string | stages 0 to 42 | First and last mission-stage name (same 42-stage table as for rumours) between which the item is shown. An unknown name keeps the previous stage value. |
| `breaking` | flag | off | Presence alone sets the "breaking" flag; no value is read. |
| `autoselect` | flag | off | Presence alone sets the "autoselect" flag. |
| `icon` | string | category 0 | `critical` (1), `world` (2), `mission` (3), `system` (4), `faction` (5), `universe` (6); other text leaves the category. |
| `category` | int | none | Resource id of the mad-lib template stored in the item's headline slot (first parameter only). |
| `headline` | int | none | Resource id of a mad-lib template stored in the item's text slot. |
| `text` | int, ints... | none | Value 0 the mad-lib resource id, the following values the string ids appended to it (stored in the item's audio-text slot). |
| `logo` | string | none | Logo texture name (allocated once; not validated). |
| `audio` | string | none | Audio name. |

Use the INI keys `category`, `headline` and `text` as listed. The corresponding internal field names may not describe where the game displays the text.

---

## 7. Save-game sections `[DynBaseInfo]` and `[DynSysInfo]`

On `LOAD_GAME` the Content module receives a reader on the save text and calls `LoadDynBaseInfo` ([BaseDB.cpp:459](../../src/Game/Content/Bases/BaseDB.cpp#L459)) and `LoadDynSysInfo` ([SystemInfo.cpp:1402](../../src/Game/Content/Universe/SystemInfo.cpp#L1402)). Each first rebuilds the whole base or system table from the universe, then scans for its section. The `nickname` value of the section is resolved and looked up in the table, but the result is discarded: no dynamic state is restored from these sections. The matching save-time functions (`SaveContentBases`, `VisitSystemInfos`) walk their tables with empty bodies, so nothing is written for them either.

| Section | Key | Type | Meaning |
|---|---|---|---|
| `[DynBaseInfo]` | `nickname` | string | Base nickname (`GetBaseID`); first one per section only. |
| `[DynSysInfo]` | `nickname` | string | System nickname (`GetSystemID`); first one per section only. |

Related Content sections of the same save text (`[locked_gates]`, mission and player state) are covered in [missions-saves.md](missions-saves.md) and [saves-and-initial-world.md](saves-and-initial-world.md).
