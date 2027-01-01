# World-data INI files read by Common.dll

This page documents the world-data files that `Common.dll` loads from the `[Data]` entries of [`freelancer.ini`](freelancer-ini.md): systems, zones, bases, rooms, markets, costumes, character templates and reputation groups, and the weapon-modifier, petal and cutscene-slider tables. [`[Object]`](#25-object) covers all readers of that section.

See [common conventions](parsers.md#conventions-used-in-the-other-pages) for value types and paths. Factions and groups use the 16-bit `MakeID` hash. Whether a repeated key appends, replaces or is ignored depends on the loader. Examples use synthetic data.

---

## 1. `[Data]` dispatcher (`DataConfig`)

`DataConfig::Startup` in [DataConfig.cpp](../../src/Game/Common/Core/DataConfig.cpp) opens the caller's `freelancer.ini` and reads all `[Data]` sections in file order. Before each key it passes the value to the optional progress callback; a nonzero return stops loading. Afterwards [PubStateGraph.cpp](../../src/Game/Common/AI/PubStateGraph.cpp) reads the names, types and numeric weights in `AI\state_graph.db` as whitespace-separated text. A second call only increments a reference count.

**Put `universe` before `bases`, and both `goods` and `bases` before `markets`.** The base list depends on the universe. Each market entry looks up its base and goods as soon as the loader reads it.

The page of `freelancer.ini` lists [all `[Data]` keys](freelancer-ini.md#data) with their loaders and the pages that describe the files.

---

## 2. `universe.ini` and the system files (`Universe`)

`Universe::Startup(path)` in [Universe.cpp](../../src/Game/Common/Universe/Universe.cpp) loads the universe only when the reference count is zero. It clears the system, base, zone and gate tables, resolves `path` against the Data directory and creates a DOS file system rooted in the folder containing `universe.ini`.

The loader reads `[Time]`, `[System]`, `[Base]` and `[Territory]` and skips all other headers. If it finds no systems, it logs "could not create universe".

### 2.1 `[Time]`

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `seconds_per_day` | float | 60 | No effect: length of a game day in real seconds, which nothing in the game uses. A value of 0 or less logs an error. |

### 2.2 `[System]` (one block per star system)

Repeated blocks add systems; a block whose `nickname` hashes to an id that already exists, or to an invalid id (`id & 0x3fffffff == 0`), is rejected with an error and not inserted. After the block, a system whose `msg_id_prefix` is empty is reported as an error unless its nickname is one of `St01 St02 St03 St02b St02c St03b Tut Ew05 FP7_system Ew06` (exact, case-sensitive).

Read by `ReadSystemValues`; `CCommReferrable::ReadCommINIData` in [Watchable.cpp](../../src/Game/Common/Core/Watchable.cpp) reads `msg_id_prefix`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | id + string | none | Name of the system. It must come before `file`, because zones of the system file are assigned to the system named so far. |
| `msg_id_prefix` | string | empty | Voice line with the name of the system, such as `gcs_refer_system_Li01`. NPCs say it when they name the destination of a jump gate or jump hole. It is played as `<prefix>-`. At most 63 characters. |
| `file` | path | none | System file, relative to the folder of `universe.ini`, **not** to the data folder. Put it after `nickname`, because the file is read at this line. If it cannot be opened, an error is logged. |
| `strid_name` | int | 0 | String ID of the name. Not validated. |
| `ids_info` | int | 0 | String ID of the infocard. |
| `visit` | int | 0 | What the player knows about the system from the start. Sum of: 1 (nav map shows the system), 128 (it is never discovered). |
| `NavMapScale` | float | 1 | Scale of the system on nav map. With a larger value objects are farther apart and the map covers less space. Sector names such as D4 follow this scale. |
| `nav_map` | bool | true | `false`: nav map of the system stays empty. It shows no objects, zones or trade lanes, and "Nav Map not available" in place of the system name. New key of the decomp; the original does this only for `St02`, `St03`, `St03b` and `St02c`. |
| `links` | none | n/a | No effect. |
| `pos` | float x,y[,z] | previous block's position | Position of the system on the map of all systems: `pos = x, y`. Without `pos` and `real_pos` the system gets the position of the system before it, and an error is logged. |
| `real_pos` | float x,y,z | see `pos` | Same as `pos`. If both are present, the later one counts. |

Specify `pos` or `real_pos` in every `[System]`. If both are missing, the loader logs an error and uses the previous system's position.

### 2.3 `[Base]` (universe base list)

Read by `ReadBaseValues`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | id + string | none | Name of the base. If it is missing or used twice, an error is logged and the base does not exist. |
| `strid_name` | int | 0 | String ID of the name of the base. `ids_name` of its `[Object]` must have the same value. |
| `file` | path | none | Base file, relative to the data folder. |
| `system` | id | 0 | System in which the base is. |
| `BGCS_base_run_by` | string | empty | Voice line with which bar characters name the faction that runs the base. Stock: `W02bF35`. |
| `ship_sml_01..03`, `ship_mdm_01..03`, `ship_lrg_01..03` | id | 0 | Ships in rooms of the base: nickname of the ship that replaces the prop names `$ship_sml_01` to `$ship_lrg_03` in its room scripts. |
| `terrain_tiny`, `terrain_sml`, `terrain_mdm`, `terrain_lrg`, `terrain_dyna_01`, `terrain_dyna_02` | id | 0 | Terrain in rooms of the base: nickname that replaces the prop names `$terrain_tiny` to `$terrain_dyna_02` in its room scripts. |
| `autosave_forbidden` | bool | false | `true`: no automatic save at this base. |

### 2.4 System file (`Systems\Xx01\Xx01.ini`, as read by Common)

`LoadSystemFile` opens the file named by `[System] file` and reads it twice.

1. `LoadObjectVibesFromSystemINI` reads each `[Object]` for the reputation table.
2. The loader rewinds and reads `[Zone]`, `[Music]` and `[Object]` for universe data.

Section [2.5](#25-object) describes `[Object]`. The server, Content and client read the other headers, see [systems and bases](systems-and-bases.md) and [system visuals](client-world-fx.md).

**`[Zone]`** (one per zone; read by `ReadZoneValues`). A zone with an empty nickname id is dropped; a second zone with an equal id is discarded without a message.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname`, `name` | id | 0 | Name of the zone. Both spellings are accepted. |
| `pos` | float x,y,z | 0, 0, 0 | Centre of the zone in metres. |
| `rotate` | float x,y,z | 0, 0, 0 | Rotation of the zone about x, y and z in degrees. |
| `shape` | enum | invalid | Shape of the zone, in any letter case: `sphere`, `ellipsoid`, `BOX`, `CYLINDER`, `RING` or `MESH`. An unknown word logs "invalid ZoneShape" and the zone has no shape. No point is inside a `MESH` zone. |
| `size` | float x[,y[,z]] | 0, 0, 0 | Size in metres. `sphere`: radius. `ellipsoid`: radius along x, y and z. `BOX`: full length along x, y and z. `CYLINDER`: radius, height along y. `RING`: outer radius, inner radius, height along y. A `RING` has a hole that is more than twice as wide as the inner radius, because the game uses the radius `y + sqrt(y² + z²/4)`: 1,407 m for `size = 3000, 700, 200`. |
| `mesh` | string | none | Mesh of a `MESH` zone. It has no effect in the game, because no point is inside a `MESH` zone. |
| `edge_fraction` | float | 0 | Share of the zone, from its edge inwards, in which its effects rise from 0 to full strength. `0`: full strength in the whole zone. Values are limited to 0 to 1. |
| `property_flags` | int | 0 | Kind of field that nav map shows. Sum of: 64 rock, 128 debris, 256 ice, 512 lava, 1024 Nomad asteroids, 2048 crystal, 4096 mines, 8192 badlands, 16384 volatile gases, 32768 nebula. 65536 and 131072 mark an exclusion zone. Several lines are combined. |
| `property_fog_color` | float r,g,b | 255, 255, 255 | Colour of a nebula zone on nav map: red, green and blue from 0 to 255. |
| `drag_modifier` | float | 1.0 | Factor for the linear drag of ships in the zone. A value below 1.0 logs an error and counts as 1.0. With `[Zones] allow_drag_modifier_below_one = true` in [decomp_extended.md](decomp_extended.md#zones) it is accepted, and only 0 or less counts as 1.0. |
| `damage` | float | 0 | Damage per second to ships in the zone, in hit points. Near the edge of the zone it is lower (`edge_fraction`). A negative value [repairs](../deviations.md#weapons-equipment-and-objects) the ships. |
| `interference` | float | 0 | Share by which the zone shortens scanner ranges, from 0 to 1. `0.3`: 30% shorter. Near the edge of the zone the effect is weaker (`edge_fraction`). |
| `music` | id | none | Music that plays in the zone. |
| `spacedust` | string | none | Space dust effect in the zone. `pacedust` is the same key. |
| `spacedust_maxparticles` | int | 0 | Strength of the `spacedust` effect: a higher value gives a stronger effect. Without this key the client uses 50. `spacedust _maxparticles` (with a space), `spacedusr_maxparticles`, `spacedust_masparticles` and `spacedust_maxdust` are the same key. |
| `faction` | id + float | none | Faction in the zone for nav map: `faction = faction, weight`. Repeatable. Political map and patrol paths show the zone by the player's reputation with these factions, averaged by weight. |
| `path_label` | flag | false | Nav map shows the zone among patrol paths instead of on the political map. Its value has no effect here. |
| `visit` | int | 0 | What nav map shows of this zone before the player discovers it. Sum of: 1 (the zone), 4 (the zone in the filter for mining zones), 8 (its infocard), 128 (the zone is never discovered). 32 is always added. |
| `ids_name`, `ids_info` | int | 0 | String IDs of name and infocard. |

**`[Music]`**: `space` (whole value, hashed) sets the system's default space music id. The client reads the other keys. If `space` repeats, the last one wins.

**Misspelt keys.** The names that the tables call the same key as another are typing errors in the original's files. The original ignores them ([CB-291](../retail_bugs_fixed.md#cb-291), [CB-292](../retail_bugs_fixed.md#cb-292)). If a section has several names of a key, the last line counts.

**Keys that no program reads.** The original's system files set them. They have no effect and give no warning.

| Section | Key | Value in the original's files |
|---|---|---|
| `[Zone]` | `sort` | number |
| `[Zone]` | `toughness` | number |
| `[Zone]` | `faction_weight` | faction, number |
| `[Zone]` | `pop_type` | words |
| `[Zone]` | `attack_ids`, `lane_id` | numbers or names |
| `[Zone]` | `tradelane_down` | number |
| `[Zone]` | `comment` | text |
| `[Zone]` | `zone_creation_distance` | `false` or 0. The key counts only in [encounter files](ai-and-encounters.md). |
| `[Object]` | `difficulty_level` | number |
| `[Object]` | `burn_color`, `ambient_color` | colour |

### 2.5 `[Object]`

Each `[Object]` section of a system file describes one solar object: a station, planet, sun, jump gate, jump hole or trade lane ring. Several functions read the section, each for its own keys. A function skips the keys it does not use.

| Reader | Function | Purpose |
|---|---|---|
| client and server, at universe load | `LoadOneObjectSection` in [SolarReps.cpp](../../src/Game/Common/Reputation/SolarReps.cpp) | Creates the reputation entry of the object. |
| client and server, at universe load | `ReadSystemFileObject` in [Universe.cpp](../../src/Game/Common/Universe/Universe.cpp) | Records the connections between systems and the space object of each base. |
| client, when a system loads | `PreloadSystemObjectArchetypes` in [StarSys.cpp](../../src/Freelancer/Client/Space/Environment/StarSys.cpp) | Loads the archetypes. |
| client, and the server in multiplayer, when a system loads | `CSolar::ReadObj` in [Solar.cpp](../../src/Game/Common/Objects/Solar.cpp) | Creates the object. In single player the server uses the client's objects. |
| client, after `CSolar::ReadObj` | `CClientSolarGameobj::ReadINI` in [ClientSolarGameobj.cpp](../../src/Freelancer/Client/Space/Objects/ClientSolarGameobj.cpp) | Reads the visual keys. |
| client, on demand | `ReadSystemObject` in [Universe.cpp](../../src/Game/Common/Universe/Universe.cpp) | Fills the object list of the nav map, the dealers and the base screens. |
| Content, when a system loads | `LoadLaneRingOrJump` in [SystemInfo.cpp](../../src/Game/Content/Universe/SystemInfo.cpp) | Records trade lane rings, jump gates and jump holes. |
| Content, when a system with encounters loads | `ParseSolarNpcKey` in [SolarNpc.cpp](../../src/Game/Content/NPCs/SolarNpc.cpp) | Makes the object a solar NPC. |

In the column "Read by", *Content* is `Content.dll` in the server.

| Key | Type | Default | Read by | Meaning / allowed values |
|---|---|---|---|---|
| `nickname` | id | none | client, server, Content | Name of the object. Without it an error is logged and the object does not exist. For a solar NPC at most 47 characters. |
| `archetype` | solar nickname | none | client, server, Content | Type of the object: nickname of a `[Solar]`. An unknown name logs a warning and the object does not exist. With `goto`, the type of this archetype decides whether the object is a jump gate, a jump hole or an airlock. NPCs and random missions know trade lane rings, jump gates and jump holes only with the archetypes `Trade_Lane_Ring`, `jumpgate` and `jumphole`. |
| `pos` | float x3 | 0, 0, 0 | client, server, Content | Position in metres. |
| `rotate` | float x3, degrees | 0, 0, 0 | client, server, Content | Rotation about x, y and z in degrees. |
| `spin` | float x3 | 0, 0, 0 | client, server | Rotation speed of the object in radians per second, about its own axes x, y and z. |
| `ids_name` | int | 0 | client, server | String ID of the name. For the object of a base it must be the same as `strid_name` of the base in `universe.ini`. Otherwise the game does not find the object of this base. |
| `ids_info` or `infocard_ids` | int | 0 | client, server | String ID of the infocard. `info_ids`, `info_card_ids` and `info_card` are the same key. Nav map also accepts `ids_info_card`. |
| `visit` | int (low 8 bits) | 0 | client, server | What the player knows about the object from the start. Sum of: 1 (nav map shows it), 16 (it is discovered only within 7,000 m of its surface), 128 (it is never discovered). With [`[NavMap] tradelane_rings_visited`](decomp_extended.md#navmap) a `next_ring` line sets it to 1. |
| `parent` | id | 0 | client, server | Object to which this one belongs. Contact list does not show an object with a parent. |
| `goto` | `[0]` system nickname, `[1]` object nickname | none | client, server, Content | Destination of a jump gate or jump hole: `goto = system, object`. It counts as a connection between the two systems. An unknown system logs "Jumpgate has invalid destination". Further values have no effect. |
| `base` | base nickname | none | client, server, Content | Base to which the object leads. It makes the object a solar NPC (see `reputation`). Of several `base` lines, NPCs and missions use only the first one. An unknown base logs an error. |
| `dock_with` | base nickname | none | client, server | Base at which a player docks with this object. An unknown base logs an error. |
| `reputation` | group nickname | none | client, Content | Faction of the object. Object becomes a solar NPC: like an NPC ship, it has a faction and a pilot and hails ships. If `dock_with` names a base, its dealers compare the reputation of the player with this faction. |
| `group` | string (up to 15 characters) | empty | client, server | Reputation group of the object, such as a group of [`InitialWorld.ini`](saves-and-initial-world.md). |
| `loadout` | id | the archetype's | client, server | Equipment of the object: nickname of a `[Loadout]`. With an unknown name the object has no equipment and an error is logged. |
| `atmosphere_range` | float | 0 | client, server | Radius of the atmosphere in metres. NPCs fly around it. A value below `solar_radius` of the archetype logs an error. |
| `anim` | string | none | client, server | Animation of the object that plays all the time. Repeatable. |
| `prev_ring`, `next_ring` | object nickname | 0 | client, server, Content | Neighbouring rings of a trade lane. First ring has no `prev_ring`, the last one no `next_ring`. |
| `tradelane_space_name` | int | 0 | client, server | String ID of the name of the trade lane. |
| `destructible` | bool | the archetype's | client, server | `true`: object can be destroyed. `false`: it cannot. Without this key the archetype decides. |
| `space_costume` | `[0]` head, `[1]` body, `[2..]` accessories | none | client, server | Appearance of the character in this object: `space_costume = head, body, accessory, ...`. Names are from `bodyparts.ini`. At most 8 accessories count. An unknown head or body, or a missing body, logs an error. An unknown accessory is ignored. Original: the game crashes on it. |
| `comm_appr` | costume nickname | none | client, server | Appearance of the character in this object: nickname of a costume from `costumes.ini`, instead of the single parts of `space_costume`. |
| `voice` | id | 0 | client, server | Voice of the character in this object. |
| `pilot` | id | none | Content | [Pilot](ai-and-encounters.md#1-pilot-personalities-missionspilots_populationini-missionspilots_storyini) of a solar NPC. An unknown pilot logs an error. This key alone does not make the object a solar NPC. |
| `behavior` | string | none | Content | Behaviour of a solar NPC: name from `AI\state_graph.db`, in any letter case. This key also makes the object a solar NPC, but it has an effect only together with `reputation`. An unknown name has no effect. |
| `msg_id_prefix` | string (up to 63 characters) | empty | Content | Its value has no effect, but the line makes the object a solar NPC. Voice lines use `msg_id_prefix` of the target system in `universe.ini` for a jump gate, and `msg_id_prefix` of the `[MBase]` for a base. |
| `ring` | `[0]` zone nickname, `[1]` ini file | none | client | Ring around a zone: `ring = zone, file`. Repeatable. File describes a [texture-panel ring](client-audio-misc.md) and is relative to the data folder. A ring of an unknown zone is left out and an error is logged. |
| `jump_effect` | id | `jump_effect_default` | client | [`[JumpGateEffect]`](client-world-fx-effects.md) of a jump at this object. |
| `star` | string | none | client | Star at the place of the object: nickname of a `[star]` in `solar\StarArch.ini` ([system visuals](client-world-fx.md#21-star)). An unknown star is not visible and an error is logged. Nav map always shows such an object, whatever `visit` says. With `[NavMap] star_forces_visit = false`, a `visit` line after this key decides. |

An object becomes a solar NPC when it has a `nickname` and a `behavior`, a `base`, a `reputation`, a `msg_id_prefix` or a docking target of the object itself.

The original stops reading the reputation entry once it has the name, nickname and group, so it skips later infocard and archetype lines ([CO-027](../retail_bugs_fixed.md)).

### 2.6 `[Territory]` (names on the universe map and arrival captions)

New section of the decomp, read by `ReadTerritoryValues`. It can occur any number of times, at any place in the file. All keys are optional.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `territory_strid` | int | 0 | String ID of a name on the universe map. Without it the territory has no name there. The name appears when the universe map shows at least one of the `systems`: one that the player has visited, or one with `visit = 1`. In multiplayer the same text stands in the player list of the chat window for a player in one of the `systems`, also without `nav_map_pos`; a player elsewhere is listed with the name of the system. The server's file decides that, and the client shows its own text of the ID. If several territories with this key have the same system, the first one counts. |
| `nav_map_pos` | float x,y | none | Place of the upper left corner of the name, in the units of `pos` in `[System]`. Without it the territory has no name on the map. |
| `system_arrival_strid` | int | 0 | String ID of the caption on arrival in the `systems`, such as 1374 (`%s System, %s Space.`). The first `%s` is the name of the system, the second the text of `territory_strid`. Without the key, and in a system without a territory, the caption is string 1373 (`%s System.`). If several territories with this key have the same system, the first one counts. |
| `systems` | list of nicknames (repeated) | none | Systems of the territory. |

Nothing about Liberty, Bretonia, Kusari and Rheinland is built in. These sections give them their original places on the map and their original captions:

```ini
[Territory]
territory_strid = 1249
nav_map_pos = 5.53, 10.36
system_arrival_strid = 1374
systems = Li01, Li02, Li03, Li04, Li05

[Territory]
territory_strid = 1250
nav_map_pos = -1.3, 11.54
system_arrival_strid = 1374
systems = Br01, Br02, Br03, Br04, Br05, Br06

[Territory]
territory_strid = 1251
nav_map_pos = 7.68, 2.78
system_arrival_strid = 1374
systems = Ku01, Ku02, Ku03, Ku04, Ku05, Ku06, Ku07

[Territory]
territory_strid = 1252
nav_map_pos = 9.83, 12.51
system_arrival_strid = 1374
systems = Rh01, Rh02, Rh03, Rh04, Rh05
```

---

## 3. Base files (`BaseData`)

Read by `BaseData::ReadFromINI` in [BaseData.cpp](../../src/Game/Common/Bases/BaseData.cpp). One file per universe base, named by the `[Base] file =` value in `universe.ini` and resolved against the data path. A base whose `file` is empty is reported as an error. If the file cannot be opened, an error with the resolved path is logged. Headers other than `Base`/`BaseInfo`/`Room` log "Invalid ini block".

**`[Base]` or `[BaseInfo]`** (`ReadBaseBlock`).

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | ignored | n/a | No effect: the game does not read this line. |
| `start_room` | id | 0 | Room in which a player arrives at the base: `nickname` of a `[Room]` in this file. Without this key the log has the line "No start room in base ini file". |
| `price_variance` | float | 0.0 | Random spread of prices at this base: each good costs between `1 - value` and `1 + value` times its price. With a value other than 0 the server cannot check purchase prices, because the client draws the random factor. Not validated. |
| `ship_repair_cost` | float | 0.33 (`[Bases] default_ship_repair_cost`) | Repair price at this base: credits per missing hit point of the hull or of a ship part. Not validated. |

**`[Room]`** (`ReadRoomBlock`). Define one block per room.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | string | none | Whole value. Room id = `CreateID("<BASEID in hex>_<nickname>")`. |
| `file` | path | none | Room file, relative to the data folder. |

A room block missing `nickname` or `file` is left out with an error line. Room files themselves are read lazily by `RoomData::Load` the first time the room is entered.

Example (synthetic):

```ini
[BaseInfo]
start_room = Deck
price_variance = 0.1
ship_repair_cost = 0.25

[Room]
nickname = Deck
file = rooms\xx01_deck.ini
```

---

## 4. Market files (`[Data] markets`)

`BaseDataList::LoadMarketData` in [BaseData.cpp](../../src/Game/Common/Bases/BaseData.cpp) reads one file per `markets =` key into the per-base market maps. A file that cannot be opened logs an error and is skipped. It reads `base` and `MarketGood` in `[BaseGood]` sections. [Goods, prices and dealers](../architecture/economy-and-dealers.md) documents the effect of a market line at the dealers.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `base` | nickname | none | Base to which the following `MarketGood` lines belong. An unknown base logs a warning, and the lines after it still belong to the base before. Lines before the first valid `base` are ignored. |
| `MarketGood` | positional list | n/a | Good that the base trades: `MarketGood = good, level, rep, min_stock, max_stock, type, price_mult`. Repeatable. Of two lines for the same good the later one counts. A line is ignored if the good is unknown, no base is selected or all values are defaults. |

`MarketGood` parameters (all after `[0]` optional; an empty parameter keeps the default):

| Index | Meaning | Type | Default | Notes |
|---|---|---|---|---|
| 0 | good nickname | string | none | Looked up with `GoodList::FindByNickname`; an unknown good drops the line with an error line. A `shiphull` good and equipment without `ids_name` also give an error line, because the dealers do not list them. |
| 1 | required level (`MinLevel`) | float | 0.0 | |
| 2 | required reputation (`MinRep`) | float | -1.0 | |
| 3 | minimum inventory | int | 0 | The base sells the good only if this is not 0 and the maximum is above 0. |
| 4 | maximum inventory | int | 0 | Stock of the base with `[Market] stock_from_market_file = true` in [decomp_extended.ini](decomp_extended.md). Otherwise the stock is `[Market] default_stock`. |
| 5 | transaction type | int | 0 | Stored cast to `TransactionType`; not validated. Values that the code uses: 0 buy-and-sell, 1 demand only (base buys), 2 sale only (base sells). |
| 6 | price multiplier | float | 1.0 | Stored price = `(int)(good base price * multiplier)`. |
| 7 | read and discarded | float | n/a | |

The loader drops a line whose parameters 1 to 6 all have their default values, so such a line does not remove an earlier entry for the good.

---

## 5. Room files (`RoomData`)

`RoomData::ReadFromINI(path)` in [RoomData.cpp](../../src/Game/Common/Bases/RoomData.cpp) opens room files relative to the Data directory. If opening fails, it returns an empty room and logs an error line. `EnumerateCharacterPlacementINI` reopens the file and passes each `[CharacterPlacement]` to the client.

Headers are case-insensitive. Obsolete sections and keys only produce warnings or errors.

| Header | Handling |
|---|---|
| `Room`, `Room_Info` | room information block (5.1) |
| `Room_Sound`, `Sound` | sound block (5.3) |
| `Camera` | camera block (5.2) |
| `CharacterPlacement` | start-script binding (5.4) |
| `PlayerShipPlacement`, `ForSaleShipPlacement` | ship placements (5.5) |
| `Hotspot` | clickable areas (5.6) |
| `FlashlightSet`, `FlashlightLine` | flashlight groups (5.7) |
| `Cloud`, `Fog`, `GoodsCartPlacement`, `RepairRobotPlacement`, `GoodsPilePlacement`, `ShipPlacement`, `MonitorPlacement`, `Effect`, `AvailableShip`, `Billboard`, `Light`, `Lighting` | obsolete: warning only, contents ignored |
| `Spiels` | in the original's files, not read |

### 5.1 `[Room]` / `[Room_Info]`

Defaults come from `RoomData::Clear()`: both loop flags true, ambient colour (1,1,1), no shadow/glare light, default camera (FOV 35, near 0.25, far 1e6). Read by `ReadRoomInfoBlock`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `set_script` | path | none | Scene of the room: a Thorn script (`.thn`). It contains its props, lights, cameras and places for characters (names with `zs` or `zg`). Without it the room is empty. |
| `animation` | string | none | Animation of the room that plays all the time. Repeatable. A room can have at most 32 `animation` and `animation_oneshot` lines. Further lines are ignored and logged. In the original they overwrite other memory. |
| `animation_oneshot` | string | none | Animation of the room that plays once. Repeatable. Limit as for `animation`. |
| `goodscart_script` | path[, priority] | none | Script that plays when the player enters the room with the ship. Value 1 is an `[RtcSlider]` setting: script plays only if this setting is on. |
| `cutoff_shadow_z` | float | - | No effect. |
| `extra_shadow_height_offset` | float | - | No effect. |
| `scene` | list | none | Background scene of the room: `scene = ambient, script.thn, setting`. Repeatable. `ambient` plays all the time, `once` plays once. `traffic` is obsolete, but still works and logs a warning. A word `all` before it has no effect. A third value is an `[RtcSlider]` setting: scene plays only if this setting is on. A line with another word, another number of values or a value of more than 255 characters is ignored and logged. |
| `mesh`, `background_script`, `background_script_oneshot`, `mission_vendor_type`, `goodscart_script_fighter`, `goodscart_script_elite`, `goodscart_script_freighter`, `is_outside` | any | n/a | Obsolete: no effect, logs a warning. |
| `news_material` | any | n/a | Obsolete: no effect, logs an error. |

### 5.2 `[Camera]`

Read by `ReadCameraBlock`.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `name` | string | none | Camera that shows the room: name of a camera in the scene of `set_script`. If several cameras have this name, the first one is used. `debug_detailtest`, `debug_straight_up` and `debug_anim` are fixed test views. |
| `index`, `near_plane`, `far_plane` | any | n/a | Obsolete: no effect, logs a warning. |

### 5.3 `[Room_Sound]` / `[Sound]`

Read by `ReadSoundBlock`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `music` | id[, word] | none | Music of the room. It repeats. With `oneshot` as second value it plays once. |
| `ambient` | id[, word] | none | Background sound of the room. It repeats. With `oneshot` as second value it plays once. |

### 5.4 `[CharacterPlacement]`

This section assigns a start script to an existing placement. Define its setpoint in the room's Thorn scene first. Read by `ReadCharacterPlacementBlock`.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `name` | string | none | Place for a character: name of a setpoint in the scene, in any letter case. If several have this name, the last one is used. Without this key an error is logged. |
| `start_script` | string | none | Script that plays when the player enters the room and a character is at this place. |
| `zoom_in`, `zoom_out` | any | n/a | Obsolete: no effect, logs an error. |

If `name` matches no setpoint an error "refers to setpoint ... which does not exist" is logged.

### 5.5 `[PlayerShipPlacement]` / `[ForSaleShipPlacement]`

Every block appends one placement (even an empty one). Read by `ReadPlayerShipPlacementBlock` and `ReadForSaleShipPlacementBlock`.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `name` | string | none | Place of the ship in the room: name of a setpoint in the scene. An unknown name logs an error. |
| `landing_script` | string | none | Script that plays when the player's ship lands. Only in `[PlayerShipPlacement]`. |
| `launching_script` | string | none | Script that plays when the player's ship launches. Only in `[PlayerShipPlacement]`. |

### 5.6 `[Hotspot]`

Every block appends one hotspot (button), even an empty one. Read by `ReadHotspotBlock`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `name` | string | none | Name of the button and also its label (stock: `IDS_HOTSPOT_...`). |
| `behavior` | enum | -1 | Function of the button: `ExitDoor`, `NewsVendor`, `MissionVendor`, `Launch`, `StartDealer`, `FrontDesk`, `StartShipDealer`, `StartEquipDealer`, `MoveRight`, `MoveLeft`, `VirtualRoom` or `Repair`, in any letter case. Without this key, or with another word, the button is missing and an error is logged. |
| `room_switch` | string | none | Room to which the button leads. A hotspot without this key is a tab of the current room. |
| `virtual_room` | string | none | Virtual room in which the button is visible. With `Deck` and `Planetscape` it is also visible outside of virtual rooms. |
| `set_virtual_room` | string | none | Virtual room to which the button leads, together with `room_switch`. Empty: it has the name of the room. |
| `state_send` | int | - | No effect. |
| `state_read` | int | 0 | Number of the button for camera moves (`state_transition`). Camera starts at the button with number 1. `0`: button acts at once, without a camera move. |
| `state_transition` | string | none | Script that moves the camera from this button to another one: `state_transition = number, script`. Number is `state_read` of the other button. Repeatable, at most 4. Further lines are ignored. |
| `zoom_in`, `zoom_out` | any | n/a | Obsolete: no effect, logs an error. |

### 5.7 `[FlashlightSet]` / `[FlashlightLine]`

Each block defines a group of lights that blink one after the other. A `[FlashlightSet]` has one light at each `hardpoint` and `setpoint`, a `[FlashlightLine]` spreads `numlights` lights evenly between the first two. Read by `ReadFlashLightKeys`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `color` | float r,g,b | 1, 1, 1 | Colour of the lights: red, green and blue from 0 to 1. |
| `icolor` | float r,g,b | 0 | Colour of the lights: red, green and blue from 0 to 255. Of `color` and `icolor` the later line counts. |
| `scale` | float | 2.0 | Size of one light. |
| `gap` | float | 0.1 | Seconds between two lights of the row. `:gap` is the same key, because a room of the original contains this typing error. Original: it is ignored ([CB-293](../retail_bugs_fixed.md#cb-293)). |
| `blink` | float | 0.2 | Seconds for which one light is on. |
| `endpause` | float | 1.0 | Seconds between the last light and the next round. |
| `hardpoint` | string | none | Hardpoint at which a light is. Repeatable. One block can have at most 64 `hardpoint` and `setpoint` lines. Further lines are ignored and logged. |
| `setpoint` | string | none | Setpoint at which a light is. Repeatable. Limit as for `hardpoint`. |
| `numlights` | int | 0 | Number of lights between the two ends of the line, at most 64. A single light is at the start of the line. Only in `[FlashlightLine]`. |

---

## 6. Costumes: `bodyparts` and `costumes`

Read in [CostumeDescriptions.cpp](../../src/Game/Common/Bases/CostumeDescriptions.cpp).

### 6.1 `[Data] bodyparts` (`CostumeDescriptions::LoadBodyparts`)

Each body part takes the `sex` of the most recent `[Skeleton]`, the most recent `[DetailSwitchTable]` and the most recent `[PetalAnimations]` list. The loader logs an error if it cannot open the file.

| Section | Handling |
|---|---|
| `[Skeleton]` | Resets the current sex to `none`, then reads `sex` and `nomotion`. |
| `[Animations]` | `anim` and `preload` names (below). |
| `[PetalAnimations]` | Only `anim` is read; each section is stored as one separate list. |
| `[DetailSwitchTable]` | Switch table (6.2). Each section appends a table and becomes the "current" table. |
| `[Accessory]` | Accessory definition (6.3). |
| `[Body]`, `[Head]`, `[LeftHand]`, `[RightHand]` | Body-part definition (6.4); header compared case-insensitively. |

| Section.Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `[Skeleton] sex` | enum | `none` | Sex of the body parts that follow in the file: `none`, `male` or `female`, in any letter case. An unknown word has no effect: an earlier `sex` line of the section stays valid, without one the sex is `none`. |
| `[Skeleton] nomotion` | any | n/a | Obsolete: no effect, logs a warning. |
| `[Animations] anim` | string | none | Name of a character animation that the game can use. Repeatable. A name that is already in the list is ignored, in any letter case. |
| `[Animations] preload` | string | none | Name of an animation script that the client loads in advance. Repeatable. A name that is already in the list is ignored, in any letter case. |
| `[PetalAnimations] anim` | string | none | Repeatable, de-duplicated within the section. `preload` is not accepted here. |

### 6.2 `[DetailSwitchTable]`

Read by `DetailSwitchTable::ReadFromINI`.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `switch` | float, float | none | Detail of a character by distance: `switch = detail, distance`. Up to `distance` metres the character shows the detail level with `detail` percent of its mesh (100: full detail). Repeatable, sorted by descending `detail`. Values between two lines are interpolated. A table without lines gives distance 1 for every level. Not validated. |
| `fovx` | float | 40 | Horizontal field of view in degrees for which these distances are given. |
| `sizex` | float | n/a | No effect: value is not read. |

### 6.3 `[Accessory]` (inside `bodyparts`)

Read by `LoadAccessory`.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `nickname` | string / number | empty | Name of the accessory, used by `accessory` lines of costumes. A number other than 0 is used directly as ID. |
| `mesh` | string | empty | Mesh of the accessory. |
| `hardpoint` | string | empty | Hardpoint on the accessory that is joined to `body_hardpoint`. |
| `body_hardpoint` | string | empty | Hardpoint on the character to which the accessory is attached. |
| `material_library` | string | none | Material library with textures of the accessory. Repeatable. |

For duplicate accessory IDs, the loader keeps the first definition.

### 6.4 `[Body]`, `[Head]`, `[LeftHand]`, `[RightHand]`

Read by `LoadBodypart`.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `nickname` | string / number | none | Name of the body part, used by costumes. A number other than 0 is used directly as ID. |
| `mesh` | string | none | Mesh of the body part. A part without `nickname` or without `mesh` is left out without a message. |
| `multilevel` | any | n/a | Obsolete: no effect, logs a warning. |

Within each body-part type, the first definition of an ID wins.

### 6.5 `[Data] costumes` (`CostumeDescriptions::LoadCostumes`)

The loader logs an error if it cannot open the file. It reads only `[Costume]` sections.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | string / number | 0 | Name of the costume. A number other than 0 is used directly as ID. Always set it, because a costume without `nickname` gets ID 0. |
| `accessory` | nickname | none | Accessory that the character wears. Repeatable, at most 8. Further lines are ignored. In the original a ninth line overwrites other memory. An unknown accessory logs a warning. |
| `Body`, `Head`, `LeftHand`, `RightHand` | nickname | none | Nickname of a body part of this type in `bodyparts`. An unknown part logs a warning. First part with a sex other than `none` sets the sex of the costume. |

A costume whose id already exists keeps the first definition.

---

## 7. New-character templates (`[Data] NewCharDB`)

`NewChar::CDatabase::Load` in [NewCharDB.cpp](../../src/Game/Common/Archetypes/NewCharDB.cpp) uses `CreateID` hashes and keeps the first record for each ID. If it cannot open the file, it logs an error and returns false.

**`[Faction]`**

| Key | Type | Default | Meaning |
|---|---|---|---|
| `nickname` | id | 0 | Name of the faction entry. |
| `rep_group` | string | empty | Reputation group to which a new character belongs. |
| `base` | nickname | none | Home base on which a new character can start. Repeatable. Its name also replaces `%%Home_Base%%` in texts. |
| `package` | id | none | Start package that this faction offers: nickname of a `[Package]`. Repeatable. |
| `pilot` | id | none | Pilot that this faction offers: nickname of a `[Pilot]`. Repeatable. |

**`[Package]`**

| Key | Type | Default | Meaning |
|---|---|---|---|
| `nickname` | id | 0 | Name of the package. `package` of a `[Faction]` refers to it. |
| `strid_name` | int | previous package's value (0 for the first) | String ID of the name of the package. |
| `strid_desc` | int | previous package's value | String ID of the description of the package. |
| `ship` | string | empty | Ship of the package. |
| `loadout` | string | empty | Loadout of the ship. |
| `money` | int | previous package's value | Starting credits. |

A `[Package]` that omits `strid_name`, `strid_desc` or `money` inherits the previous package's value, as in the original.

**`[Pilot]`**

| Key | Type | Default | Meaning |
|---|---|---|---|
| `nickname` | id | 0 | Name of the pilot. `pilot` of a `[Faction]` refers to it. |
| `body` | string | empty | Costume of the character on a base. |
| `body.anim` | list | empty | Animations of the character on a base, separated by commas. Of two lines the later one counts. |
| `comm` | string | empty | Costume of the character in the comm window. |
| `comm.anim` | list | empty | Animations of the character in the comm window, separated by commas. Of two lines the later one counts. |
| `voice` | string | empty | Voice of the character. |
| `thumb` | string | empty | Small picture of the character. |

Any other header or key is ignored.

---

## 8. Petal database (`[Data] PetalDB`)

`PetalInterfaceDatabase::LoadFromINI` in [PetalInterfaceDatabase.cpp](../../src/Game/Common/Archetypes/PetalInterfaceDatabase.cpp) reads only `[ObjectTable]` sections and logs an error if it cannot open the file. The keys are `room` (category 0), `cart` (category 5, equipment cart) and `prop` (category 6), case-insensitive.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `room`, `cart`, `prop` | list | none | Model for objects in rooms: `room`, `cart` or `prop` = nickname, mesh, extra names. Repeatable. Scenes of rooms refer to the nickname. At most 16 extra names count. In the original further ones overwrite other memory. Of two lines with the same nickname the first one counts. A line without nickname or mesh logs an error. |

---

## 9. Reputation groups (`[Data] Groups`, `InitialWorld.ini`)

`Reputation::Startup` reads the `[Group]` sections of [`InitialWorld.ini`](saves-and-initial-world.md#group-repeated-one-per-faction-group), which define the factions and their relations.

---

## 10. Fuse files (`[Data] fuses`)

`DataConfig` queues the resolved paths (`FuseDB::AddFuseINIFile`). The client and the server read the files later; see [fuses](client-world-fx-effects.md#5-fuses-data-fuses).

---

## 11. Weapon-modifier table (`[Data] WeaponModDB`)

`WeaponModDBLoad` in [WeaponModDB.cpp](../../src/Game/Common/Archetypes/WeaponModDB.cpp) reads only `[WeaponType]` sections. Each section starts with no type selected. The loader logs an error if it cannot open the file.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `nickname` | id | none | Weapon type to which the following `shield_mod` lines belong. |
| `shield_mod` | id, float | n/a | Factor for the damage of this weapon type to one shield type: `shield_mod = shield type, factor`. Repeatable. Of two lines for the same shield type the first one counts. Without a line the factor is 1.0. Lines before the first `nickname` are ignored. |

Example (synthetic): `shield_mod = shield_type_a, 0.75`.

---

## 12. Real-time-cutscene performance slider (`[Data] RtcSlider`)

`RtcSlider::Load(path)` in [RTCSlider.cpp](../../src/Game/Common/Core/RTCSlider.cpp) reads `set` and `set_less` in `[RtcSlider]` sections. It logs an error if it cannot open the file.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `set` | name, float | none | Switches a cutscene feature on from this position of the performance slider: `set = feature, threshold`. Repeatable. A line with only one value is ignored and logs a warning. Of two lines for one feature the first one counts. |
| `set_less` | name, float | none | Same as `set`, but the feature is on only below this position of the slider. |

Room files can use slider setting names as priorities (section 5). The loader accepts any name. Looking up an undefined feature later logs a warning and treats it as enabled.

The original limits the frame rate on bases to 20 or 30 fps with `fps_20_cap` and `fps_30_cap`. The [decomp ignores these limits](../deviations.md#built-in-client-and-server-changes), so `[Graphics] max_fps` in `decomp_extended.ini` (default 200) applies.

---

## 13. Hardpoint types (`[Data] hardpoint_types`)

Not in the original. `HardpointTypesLoad` in [HardpointTypes.cpp](../../src/Game/Common/Archetypes/HardpointTypes.cpp) reads the sections `[HardpointTypes]` and `[HpTypeCombinedDisplay]` of `hardpoint_types.ini`. Equipment stores the id of its type and ships the ids of the types of each hardpoint (`hp_type`), and the inventory, the equipment dealer, the ship view and the weapon list of the HUD work with them. In multiplayer the server checks the equipment of players with them ([mounted equipment](../security.md#mounted-equipment)). The loader logs an error if it cannot open the file or finds an unknown inventory filter, and leaves out a line with an unknown filter.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `[HardpointTypes] hp_type` | id, filter, int, int, int | none | Repeatable `hp_type = key, inventory filter, ids name, ids info, class ids`. The filter is `Filter_Weapons`, `Filter_Equipment`, `Filter_Ammo` or `Filter_Internal` (the cargo bay page). A name of 0 hides the hardpoint and what is mounted on it in the inventory. The class text, without brackets, follows the item's name in brackets and is a line of its own on the item's info card; 0 shows none. The hardpoints are listed in the order of the lines. Items in the hold are on the page of their own type. |
| `[HpTypeCombinedDisplay] hp_combination` | filter, int, int, id... | none | Repeatable `hp_combination = inventory filter, ids name, ids info, key, key, ...`: the display of a hardpoint that has exactly these types. The last line of the same types counts. |

Two functions answer the questions the game asks about a hardpoint:

* `CShipArchetype::CanMount`: a hardpoint takes an item when the ship lists the item's `hp_type` for it. An item without `hp_type` fits nowhere. The player's inventory, the dealer and in multiplayer the server ask; loadouts are not checked.
* `HardpointDisplayFind`: a hardpoint shows as the `hp_combination` line of exactly its types, else as the type whose line comes last in the file.

Example (synthetic): `hp_type = hp_type_a, Filter_Weapons, 1525, 907, 0`.

---

## 14. Collision group types (`[Data] collision_groups`)

Not in the original. `CollisionGroupTypesLoad` in [CollisionGroupTypes.cpp](../../src/Game/Common/Archetypes/CollisionGroupTypes.cpp) reads the `[CollisionGroupType]` sections of `collision_groups.ini`, one per type. The loader logs an error if it cannot open the file. The `type` of a [`[CollisionGroup]`](archetypes-ships-solars-asteroids.md#collisiongroup-after-ship-or-solar) names one of them. The original has a fixed list of 19 types, and only `engine_critical` for the six engine types below 0.05.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `nickname` | id | 0 | Name of the type, case-insensitive. |
| `ids_name` | int | 0 | String id of the name in the target window and the repair menu. 0 shows "Component", as for a group without a type. |
| `damage_notification` | id, float | none | Repeatable. An `NNVoice` message and a share of the hit points (0 to 1). The message plays when a hit takes a group of the player's ship below the share, and again only after a repair. A hit that crosses several shares plays the message of the lowest one. A hit that destroys the group plays none of them. |
| `destruction_notification` | id | none | An `NNVoice` message that plays when a group of the player's ship is destroyed, by damage, a fuse or together with the part it belongs to. It does not play when the ship itself is destroyed. |

The messages are the `msg` entries of `NNVoice` in `audio\voices_recognizable.ini`. The voice queue holds four messages and leaves out one that is already waiting, so several parts lost at once with the same message play it once.

Example (synthetic):

```ini
[CollisionGroupType]
nickname = part_a
ids_name = 1809
damage_notification = message_a, 0.5
damage_notification = message_b, 0.05
destruction_notification = message_c
```

## See also

* [parsers.md](parsers.md): `INIReader` grammar and number parsing.
* [freelancer-ini.md](freelancer-ini.md): the file that names all others, and its `[Error]` section.
* [systems-and-bases.md](systems-and-bases.md), [archetypes-and-equipment.md](archetypes-and-equipment.md), [data-driven-files.md](data-driven-files.md), [saves-and-initial-world.md](saves-and-initial-world.md).
