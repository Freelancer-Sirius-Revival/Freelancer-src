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

The loader reads `[Time]`, `[System]` and `[Base]` and silently skips all other headers. If it finds no systems, it logs "could not create universe".

### 2.1 `[Time]`

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `seconds_per_day` | float | 60 (built-in days-per-second is 1/60) | `[0]`; the stored days-per-second value is `1.0 / seconds_per_day`. Not validated (0 divides by zero). Only the first occurrence in the block is used (the loop stops after it). |

### 2.2 `[System]` (one block per star system)

Repeated blocks add systems; a block whose `nickname` hashes to an id that already exists, or to an invalid id (`id & 0x3fffffff == 0`), is rejected with an error and not inserted. After the block, a system whose `msg_id_prefix` is empty is reported as an error unless its nickname is one of `St01 St02 St03 St02b St02c St03b Tut Ew05 FP7_system Ew06` (exact, case-sensitive).

Read by `ReadSystemValues`; `CWatchable::ReadCommINIData` in [Watchable.cpp](../../src/Game/Common/Core/Watchable.cpp) reads `msg_id_prefix`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | id + string | none | Whole value. Hashed with `CreateID`; the text is also kept. Must come before `file` (the zones read from the system file take the nickname known at that moment as their system id). |
| `msg_id_prefix` | string | empty | Voice-line name of the system, such as `gcs_refer_system_Li01`. NPC voice lines that name the destination of a jump gate or jump hole play `<prefix>-` ([GcsLines.cpp](../../src/Game/Content/Comms/GcsLines.cpp)). Whole value, truncated to 63 characters. |
| `file` | path | none | System file, relative to the **directory of `universe.ini`** (not the data path). The file is opened and parsed immediately, in the middle of the block (section 2.4). A file that cannot be opened is skipped silently. |
| `strid_name` | int | 0 | `[0]`; string-resource id of the display name. Not validated. |
| `ids_info` | int | 0 | `[0]`; infocard resource id. |
| `visit` | int | 0 | `[0]` cast to an 8-bit value (visit flags). |
| `NavMapScale` | float | 0 | `[0]`; navigation-map scale. |
| `links` | none | n/a | Recognised and ignored (the value is not read). |
| `pos` | float x,y[,z] | previous block's position | `[0]`,`[1]` required, `[2]` optional (0.0 when empty). Map position of the system. |
| `real_pos` | float x,y,z | see `pos` | `[0..2]`; writes the same position field as `pos`, so whichever of the two appears last in the block wins. |

Specify `pos` or `real_pos` in every `[System]`. If both are missing, the decomp uses the previous system's position. The original leaves the field uninitialised.

### 2.3 `[Base]` (universe base list)

Read by `ReadBaseValues`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | id + string | none | Whole value; hashed. An invalid id or a duplicate id is an error and the block is dropped. |
| `strid_name` | int | 0 | `[0]`. |
| `file` | path | none | Base file, **relative to the data path** (read later by `BaseData::ReadFromINI`, section 3). |
| `system` | id | 0 | Whole value, hashed: system the base belongs to. |
| `BGCS_base_run_by` | string | empty | Whole value (faction that runs the base, for the BGCS voice system). |
| `ship_sml_01..03`, `ship_mdm_01..03`, `ship_lrg_01..03` | id | 0 | Whole value, hashed: ship nickname placed in the base's small/medium/large ship slots 1..3. |
| `terrain_tiny`, `terrain_sml`, `terrain_mdm`, `terrain_lrg`, `terrain_dyna_01`, `terrain_dyna_02` | id | 0 | Whole value, hashed: terrain/background solar nicknames per size class. |
| `autosave_forbidden` | bool | false | `[0]`. |

### 2.4 System file (`Systems\Xx01\Xx01.ini`, as read by Common)

`LoadSystemFile` opens the file named by `[System] file` and reads it twice.

1. `LoadObjectVibesFromSystemINI` reads each `[Object]` for the reputation table.
2. The loader rewinds and reads `[Zone]`, `[Music]` and `[Object]` for universe data.

Section [2.5](#25-object) describes `[Object]`. The server, Content and client read the other headers, see [systems and bases](systems-and-bases.md) and [system visuals](client-world-fx.md).

**`[Zone]`** (one per zone; read by `ReadZoneValues`). A zone with an empty nickname id is dropped; a second zone with an equal id is silently discarded.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname`, `name` | id | 0 | Either key; hashed (text is not kept). |
| `pos` | float x,y,z | zone constructor value | `[0..2]`. |
| `rotate` | float x,y,z | zone constructor value | `[0..2]` Euler angles, converted with `EulerMatrix`. |
| `shape` | enum | invalid | `[0]`, case-insensitive: `sphere`, `ellipsoid`, `BOX`, `CYLINDER`, `RING`, `MESH`. Any other text logs "invalid ZoneShape" and stores the invalid shape. |
| `size` | float x[,y[,z]] | y,z = 0 | `[0]` required; `[1]`,`[2]` default to 0.0 when empty. |
| `mesh` | string | none | `[0]`; archetype (mesh) name loaded with `Archetype::Load`, used by `MESH` shapes. |
| `edge_fraction` | float | zone constructor value | `[0]`, clamped into 0.0..1.0 (below 0 gives 0, 1 or more gives 1). |
| `property_flags` | int | 0 | `[0]` OR-ed into the zone's property bit field (repeats accumulate). |
| `property_fog_color` | float r,g,b | zone constructor value | `[0..2]` in 0..255; each divided by 255. |
| `drag_modifier` | float | 1.0 | `[0]`. Unless `[Zones] allow_drag_modifier_below_one = true` in [decomp_extended.md](decomp_extended.md#zones), a value below 1.0 logs an error naming the zone and file and is stored as 1.0. A value above 1.0 also sets property bit `0x80000`. |
| `damage` | float | 0 | `[0]`; a value above 0 sets bit `0x40000`. |
| `interference` | float | 0 | `[0]`; any non-zero value sets bit `0x100000`. |
| `music` | id | none | Whole value, hashed; sets bit `0x400000`. |
| `spacedust` | string | none | Whole value; space-dust effect name; sets bit `0x200000`. |
| `spacedust_maxparticles` | int | 0 | `[0]`. |
| `faction` | id + float | none | Repeatable. `[0]` faction nickname (`MakeID`), `[1]` weight. Each line appends one pair to the zone's population list. |
| `path_label` | flag | false | Presence only. |
| `visit` | int | 0 | `[0]`, OR-ed with `0x20` by the zone setter. |
| `ids_name`, `ids_info` | int | 0 | `[0]` resource ids. |

**`[Music]`**: `space` (whole value, hashed) sets the system's default space music id. Other keys are ignored. If `space` repeats, the last one wins.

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
| `nickname` | id | none | client, server, Content | Name and id of the object. Without it `CSolar::ReadObj` logs an error and does not create the object, and the object gets no reputation entry. For a solar NPC at most 47 characters. |
| `archetype` | solar nickname | none | client, server, Content | `[Solar]` archetype. An unknown name logs a warning and the object is not created. Its `toughness` is the rank of the reputation entry; its object type decides whether a `goto` is a jump gate, a jump hole or an airlock. Content records the object as a lane ring, gate or hole only if the name is `Trade_Lane_Ring`, `jumpgate` or `jumphole`; it leaves out all others. |
| `pos` | float x3 | 0, 0, 0 | client, server, Content | Position in metres. Content takes a ring without `prev_ring` or `next_ring` as an end of its lane (`BuildTradeLanes`), and measures the distances of random missions through the position of a gate or hole (`CollectZonesThroughJumps`). |
| `rotate` | float x3, degrees | 0, 0, 0 | client, server, Content | Euler angles about x, y and z. |
| `spin` | float x3 | 0, 0, 0 | client, server | Angular velocity. |
| `ids_name` | int | 0 | client, server | String id of the display name. The object is the space object of its `base` only if this equals the `strid_name` of the base in `universe.ini`. |
| `ids_info` or `infocard_ids` | int | 0 | client, server | String id of the infocard. The nav map also accepts `ids_info_card`. |
| `visit` | int (low 8 bits) | 0 | client, server | Visit flags. With [`[NavMap] tradelane_rings_visited`](decomp_extended.md#navmap) a `next_ring` line sets it to 1. |
| `parent` | id | 0 | client, server | Nickname of the parent object. |
| `goto` | `[0]` system nickname, `[1]` object nickname | none | client, server, Content | Destination of a jump gate or jump hole. An unknown system logs "Jumpgate has invalid destination". Each object with a `goto` adds one connection to its system. Further values are not read. |
| `base` | base nickname | none | client, server, Content | Base the object leads to; an unknown base logs an error. It makes the object a solar NPC; Content uses only the first `base` of a section. |
| `dock_with` | base nickname | none | client, server | Base the object docks with; an unknown base logs an error. |
| `reputation` | group nickname | none | client, Content | Faction of the object: the solar NPC sets the affiliation of the object's reputation to this group (`CSolarNpcReputation`), and the dealers compare the player's standing with the group of the object whose `dock_with` names the base. It makes the object a solar NPC. |
| `group` | string (up to 15 characters) | empty | client, server | Reputation group in the reputation entry, for example a group of [`InitialWorld.ini`](saves-and-initial-world.md). |
| `loadout` | id | the archetype's | client, server | `[Loadout]` of the object. An unknown name logs "Unable to find [Loadout] %s"; the object is created without it. |
| `atmosphere_range` | float | 0 | client, server | Radius of the atmosphere in metres. A value below the archetype's `solar_radius` logs an error. |
| `anim` | string | none | client, server | Animation that plays all the time. Repeated keys append. |
| `prev_ring`, `next_ring` | object nickname | 0 | client, server, Content | Neighbouring trade lane rings. `BuildTradeLanes` chains the rings to lanes from the `prev_ring` end to the `next_ring` end; a system with encounters replaces these lanes with lanes of the live rings (`RebuildTradeLanes`). |
| `tradelane_space_name` | int | 0 | client, server | String id of the name of the trade lane. |
| `destructible` | bool | the archetype's | client, server | Overrides the archetype's flag. |
| `space_costume` | `[0]` head, `[1]` body, `[2..]` accessories | none | client, server | Body parts of the object's character, from `bodyparts.ini`. An unknown head or body and a missing body log an error. Unknown accessories and those after the eighth are ignored; the original faults on an unknown one. |
| `comm_appr` | costume nickname | none | client, server | The same as a whole costume from `costumes.ini`. |
| `voice` | id | 0 | client, server | Voice nickname. |
| `pilot` | id | none | Content | [Pilot](ai-and-encounters.md#1-pilot-personalities-missionspilots_populationini-missionspilots_storyini) of the solar NPC, applied if it exists. It does not make the object an NPC by itself. |
| `behavior` | string | none | Content | Leader state graph from `AI\state_graph.db` (case-insensitive) of the solar NPC. It makes the object a solar NPC, but is used only if the object also has a `reputation`. An unknown name counts as none. |
| `msg_id_prefix` | string (up to 63 characters) | empty | Content | Makes the object a solar NPC. No code reads the value: voice lines about a jump gate use the `msg_id_prefix` of the target system in `universe.ini`, lines about a base that of the `[MBase]`. |
| `ring` | `[0]` zone nickname, `[1]` ini file | none | client | Creates a [texture-panel ring](client-audio-misc.md) around the zone; the file is relative to the data folder. Repeated keys create several rings. A ring whose zone is not in the system is left out with an error in the log. |
| `burn_color` | float x3 | unset | client | Burn colour, 0 to 255 per channel. |
| `dock_script` | string (up to 259 characters) | empty | client | Name of the dock script. |
| `jump_effect` | id | `jump_effect_default` | client | [`[JumpGateEffect]`](client-world-fx-effects.md) of a jump. |
| `star` | string | none | client | `[star]` of `solar\StarArch.ini` ([system visuals](client-world-fx.md#21-star)) drawn at the object. The nav map shows the object as visited whatever `visit` says; with `[NavMap] star_forces_visit = false` a later `visit` line wins. |

An object becomes a solar NPC when it has a `nickname` and a `behavior`, a `base`, a `reputation`, a `msg_id_prefix` or a docking target of the object itself.

The original stops reading the reputation entry once it has the name, nickname and group, so it skips later infocard and archetype lines ([CO-027](../retail_bugs_fixed.md)).

---

## 3. Base files (`BaseData`)

Read by `BaseData::ReadFromINI` in [BaseData.cpp](../../src/Game/Common/Bases/BaseData.cpp). One file per universe base, named by the `[Base] file =` value in `universe.ini` and resolved against the data path. A base whose `file` is empty is reported as an error. If the file cannot be opened, an error with the resolved path is logged. Headers other than `Base`/`BaseInfo`/`Room` log "Invalid ini block".

**`[Base]` or `[BaseInfo]`** (`ReadBaseBlock`). Unknown keys log `Invalid ini data` and loading continues.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | ignored | n/a | Skipped without checking. |
| `start_room` | id | 0 | Whole value. The stored start-room id is `CreateID("<BASEID in hex>_<value>")`, that is, the room nickname made unique per base. Missing (id stays 0) logs "No start room in base ini file". |
| `price_variance` | float | 0.0 | `[0]`. Not validated. |
| `ship_repair_cost` | float | 0.33 (`[Bases] default_ship_repair_cost`) | `[0]`. Not validated. |

**`[Room]`** (`ReadRoomBlock`). Define one block per room.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | string | none | Whole value. Room id = `CreateID("<BASEID in hex>_<nickname>")`. |
| `file` | path | none | Room file (section 5), relative to the data path. |

A room block missing `nickname` or `file` logs an error and leaves an uninitialised `RoomData` in the base's room list (as in the original); any other key logs "Invalid ini data". Room files themselves are read lazily by `RoomData::Load` the first time the room is entered.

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

`BaseDataList::LoadMarketData` in [BaseData.cpp](../../src/Game/Common/Bases/BaseData.cpp) reads one file per `markets =` key into the per-base market maps. A file that cannot be opened logs an error and is skipped. Any header other than `BaseGood` logs a warning and is skipped. Inside a block, every key other than `base` and `MarketGood` logs "Unknown ini data".

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `base` | nickname | none | Whole value. Selects the base the following `MarketGood` lines belong to. An unknown base nickname logs a warning and leaves the previously selected base unchanged (a block starts with no base selected, so lines before a valid `base` are dropped). |
| `MarketGood` | positional list | n/a | Repeatable. `MarketGood = good, level, rep, min_stock, max_stock, type, price_mult[, ignored]`: see below. Lines for unknown goods, with no selected base, or with every value at its default are dropped. A later line for the same good replaces the earlier entry. |

`MarketGood` parameters (all after `[0]` optional; an empty parameter keeps the default):

| Index | Meaning | Type | Default | Notes |
|---|---|---|---|---|
| 0 | good nickname | string | none | Looked up with `GoodList::FindByNickname`; an unknown good drops the line (no message). |
| 1 | required level (`MinLevel`) | float | 0.0 | |
| 2 | required reputation (`MinRep`) | float | -1.0 | |
| 3 | minimum inventory | int | 0 | |
| 4 | maximum inventory | int | 0 | |
| 5 | transaction type | int | 0 | Stored cast to `TransactionType`; not validated. Values that the code uses: 0 buy-and-sell, 1 demand only (base buys), 2 sale only (base sells). |
| 6 | price multiplier | float | 1.0 | Stored price = `(int)(good base price * multiplier)`. |
| 7 | read and discarded | float | n/a | |

The loader drops a line whose parameters 1 to 6 all have their default values, so such a line does not remove an earlier entry for the good.

---

## 5. Room files (`RoomData`)

`RoomData::ReadFromINI(path)` in [RoomData.cpp](../../src/Game/Common/Bases/RoomData.cpp) opens room files relative to the Data directory. If opening fails, it silently returns an empty room. `EnumerateCharacterPlacementINI` reopens the file and passes each `[CharacterPlacement]` to the client.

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
| anything else | ignored silently |

### 5.1 `[Room]` / `[Room_Info]`

Defaults come from `RoomData::Clear()`: both loop flags true, ambient colour (1,1,1), no shadow/glare light, default camera (FOV 35, near 0.25, far 1e6). Read by `ReadRoomInfoBlock`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `set_script` | path | none | Whole value; a Thorn scene script (`.thn`, not INI) loaded with `ThornScriptLoad`. Its entities supply the room's props, lights, cameras and setpoints (placements for characters whose setpoint names follow the `zs`/`zg` convention). No script means no props at all. |
| `animation` | string | none | Repeatable. Appends a looping animation name. `animation` and `animation_oneshot` share 32 slots. The decomp logs an error for each further line and drops it, the original writes past the array. |
| `animation_oneshot` | string | none | Repeatable. As `animation`, played once. |
| `goodscart_script` | path[, priority] | none | `[0]` script, optional `[1]` priority name (hashed). |
| `cutoff_shadow_z` | float | off | Not used. |
| `extra_shadow_height_offset` | float | 0.0 | Not used. |
| `scene` | list | none | Repeatable ambient script: `scene = [all,] ambient\|traffic\|once, script.thn [, priority]`. A leading `all` (case-insensitive) is dropped. After that exactly 2 or 3 values are required (else an error is logged and the line ignored). Type: `ambient` = 1, `traffic` = 2 (logged as obsolete but stored), `once` = 3; any other word logs an error and the line is ignored. Third value = priority name (hashed). Values are copied into 256-byte buffers without a length check. |
| `mesh`, `background_script`, `background_script_oneshot`, `mission_vendor_type`, `goodscart_script_fighter`, `goodscart_script_elite`, `goodscart_script_freighter`, `is_outside` | any | n/a | Obsolete: warning only. |
| `news_material` | any | n/a | Obsolete: logged as an **error**. |

### 5.2 `[Camera]`

Read by `ReadCameraBlock`.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `name` | string | none | Camera name chosen for the room. The names `debug_detailtest`, `debug_straight_up`, `debug_anim` install fixed built-in poses; any other name selects the first camera of that name found in the `set_script` scene. |
| `index`, `near_plane`, `far_plane` | any | n/a | Obsolete: warning only. |

### 5.3 `[Room_Sound]` / `[Sound]`

Read by `ReadSoundBlock`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `music` | id[, word] | none | `[0]` music id (hashed). `[1]`, if present and equal to `oneshot` (case-insensitive), turns looping off; any other `[1]` leaves looping on. |
| `ambient` | id[, word] | none | As `music`, for the ambient sound. |

### 5.4 `[CharacterPlacement]`

This section assigns a start script to an existing placement. Define its setpoint in the room's Thorn scene first. Read by `ReadCharacterPlacementBlock`.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `name` | string | none | Setpoint name (case-insensitive match; the last match wins). Missing logs an error. |
| `start_script` | string | none | Script name stored on the placement (replaces an earlier one). |
| `zoom_in`, `zoom_out` | any | n/a | Obsolete: logged as errors. |

If `name` matches no setpoint an error "refers to setpoint ... which does not exist" is logged.

### 5.5 `[PlayerShipPlacement]` / `[ForSaleShipPlacement]`

Every block appends one placement (even an empty one). Read by `ReadPlayerShipPlacementBlock` and `ReadForSaleShipPlacementBlock`.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `name` | string | none | Setpoint name; its frame and name are copied into the placement. An unknown setpoint is an error. Both headers. |
| `landing_script` | string | none | Player-ship only. |
| `launching_script` | string | none | Player-ship only. |

### 5.6 `[Hotspot]`

Every block appends one hotspot (button), even an empty one. Read by `ReadHotspotBlock`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `name` | string | none | Hotspot name. |
| `behavior` | enum | -1 | Case-insensitive; only the first token (split at `,` `;` `/` space) is compared. Values: `ExitDoor`=1, `NewsVendor`=2, `MissionVendor`=3, `Launch`=4, `StartDealer`=5, `FrontDesk`=6, `StartShipDealer`=7, `StartEquipDealer`=8, `MoveRight`=9, `MoveLeft`=10, `VirtualRoom`=11, `Repair`=12. An unknown word stores -1 without any message. |
| `room_switch` | string | none | Room to switch to. |
| `virtual_room` | string | none | Virtual room name. |
| `set_virtual_room` | string | none | Virtual room to set. |
| `state_send` | int | 0 | Not used. |
| `state_read` | int | 0 | `[0]` truncated; OR-ed into the read mask. |
| `state_transition` | string | none | Repeatable; the first four fill four slots in order; a fifth and later are dropped. |
| `zoom_in`, `zoom_out` | any | n/a | Obsolete: logged as errors. |

### 5.7 `[FlashlightSet]` / `[FlashlightLine]`

Each block appends a flashlight group (`Mode` 1 for `FlashlightSet`, 2 for `FlashlightLine`). Read by `ReadFlashLightKeys`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `color` | float r,g,b | 0 | `[0..2]` used as given. |
| `icolor` | float r,g,b | 0 | `[0..2]`, each divided by 255; same destination as `color`, last one wins. |
| `scale`, `gap`, `blink`, `endpause` | float | 0 | `[0]`. |
| `hardpoint` | string | none | Repeatable; appends a hardpoint name. `hardpoint` and `setpoint` share one counter and a 64-slot array that is not bounds-checked. |
| `setpoint` | string | none | Repeatable; appends a setpoint name (shares the counter with `hardpoint`). |
| `numlights` | int | 0 | `[0]` truncated, at most 64. A single light is at the start of the line. Accepted in `[FlashlightLine]` only. |

---

## 6. Costumes: `bodyparts` and `costumes`

Read in [CostumeDescriptions.cpp](../../src/Game/Common/Reputation/CostumeDescriptions.cpp).

### 6.1 `[Data] bodyparts` (`CostumeDescriptions::LoadBodyparts`)

Each body part takes the `sex` of the most recent `[Skeleton]`, the most recent `[DetailSwitchTable]` and the most recent `[PetalAnimations]` list. The loader logs an error if it cannot open the file.

| Section | Handling |
|---|---|
| `[Skeleton]` | Resets the remembered sex to `none`, then reads `sex` and `nomotion`. |
| `[Animations]` | `anim` and `preload` names (below). |
| `[PetalAnimations]` | Only `anim` is read; each section is stored as one separate list. |
| `[DetailSwitchTable]` | Switch table (6.2). Each section appends a table and becomes the "current" table. |
| `[Accessory]` | Accessory definition (6.3). |
| `[Body]`, `[Head]`, `[LeftHand]`, `[RightHand]` | Body-part definition (6.4); header compared case-insensitively. Any other header logs "Unknown header ... in bodyparts.ini". |

| Section.Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `[Skeleton] sex` | enum | `none` | `none` (0), `male` (1), `female` (2), case-insensitive. An unknown word leaves the previous value (0 after the header reset). |
| `[Skeleton] nomotion` | any | n/a | Obsolete: warning only. |
| `[Animations] anim` | string | none | Repeatable; adds an animation name to the global list unless already present (case-insensitive). |
| `[Animations] preload` | string | none | Repeatable; adds to the preload list (same de-duplication). |
| `[PetalAnimations] anim` | string | none | Repeatable, de-duplicated within the section. `preload` is not accepted here. |

### 6.2 `[DetailSwitchTable]`

Read by `DetailSwitchTable::ReadFromINI`.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `switch` | float, float | none | Repeatable `switch = distance, level`; appended to the table in file order. The keys must be in descending order (the evaluator assumes it); a table without lines evaluates to 1 at every distance. Not validated. |
| `fovx` | float | 40 (stored as 20.0 = half) | `[0]` full horizontal FOV in degrees; stored halved. |
| `sizex` | float | n/a | Ignored (the value is not read). |

### 6.3 `[Accessory]` (inside `bodyparts`)

Read by `LoadAccessory`.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `nickname` | string / number | empty | Whole value. ID = the text parsed as a number if it parses to non-zero, otherwise `CreateID(text)`. An accessory without a nickname is still stored under the id of the empty string. |
| `mesh` | string | empty | Mesh name. |
| `hardpoint` | string | empty | Hardpoint on the accessory. |
| `body_hardpoint` | string | empty | Hardpoint on the character it attaches to. |
| `material_library` | string | none | Repeatable; each line appends one material library. |

For duplicate accessory IDs, the loader keeps the first definition.

### 6.4 `[Body]`, `[Head]`, `[LeftHand]`, `[RightHand]`

Read by `LoadBodypart`.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `nickname` | string / number | none | ID as for accessories. |
| `mesh` | string | none | Mesh name. A part with an empty `nickname` or empty `mesh` is dropped silently. |
| `multilevel` | any | n/a | Obsolete: warning only. |

Within each body-part type, the first definition of an ID wins.

### 6.5 `[Data] costumes` (`CostumeDescriptions::LoadCostumes`)

The loader logs an error if it cannot open the file. It reads only `[Costume]` sections and warns about other headers.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | string / number | 0 | ID as for accessories. A block without `nickname` is inserted with id 0. |
| `accessory` | nickname | none | Repeatable; up to 8 accessories (the decomp drops the ninth, the original overruns the record). An unknown accessory logs a warning. |
| `Body`, `Head`, `LeftHand`, `RightHand` | nickname | none | The key is the body-part type (compared case-insensitively); the value is the nickname of a part of that type defined in `bodyparts`. An unknown type logs "Invalid part type"; an unknown part logs a warning. The first part with a non-zero sex fixes the costume's gender. |

A costume whose id already exists keeps the first definition. Warning texts always print an empty costume name, as in the original.

---

## 7. New-character templates (`[Data] NewCharDB`)

`NewChar::CDatabase::Load` in [NewCharDB.cpp](../../src/Game/Common/Archetypes/NewCharDB.cpp) uses `CreateID` hashes and keeps the first record for each ID. If it cannot open the file, it logs an error and returns false.

**`[Faction]`**

| Key | Type | Default | Meaning |
|---|---|---|---|
| `nickname` | id | 0 | Whole value. |
| `rep_group` | string | empty | Reputation group the new player starts in. |
| `base` | nickname | none | Repeatable; each value adds a selectable home base (the record `{CreateID(name), name}` goes into a global table used for `%%Home_Base%%`). |
| `package` | id | none | Repeatable; adds a package nickname to the faction's set. |
| `pilot` | id | none | Repeatable; adds a pilot nickname to the faction's set. |

**`[Package]`**

| Key | Type | Default | Meaning |
|---|---|---|---|
| `nickname` | id | 0 | Whole value. |
| `strid_name` | int | previous package's value (0 for the first) | `[0]` converted from float by truncation. |
| `strid_desc` | int | previous package's value | as above. |
| `ship` | string | empty | Ship (hull) nickname. |
| `loadout` | string | empty | Loadout nickname. |
| `money` | int | previous package's value | `[0]` truncated; starting credits. |

A `[Package]` that omits `strid_name`, `strid_desc` or `money` inherits the previous package's value, as in the original.

**`[Pilot]`**

| Key | Type | Default | Meaning |
|---|---|---|---|
| `nickname` | id | 0 | Whole value. |
| `body` | string | empty | Body costume nickname. |
| `body.anim` | list | empty | Comma list of animation names (every parameter up to the first empty one); a repeated key replaces the list. |
| `comm` | string | empty | Comm (head) costume nickname. |
| `comm.anim` | list | empty | As `body.anim`. |
| `voice` | string | empty | Voice nickname. |
| `thumb` | string | empty | Thumbnail image name. |

Any other header or key is ignored.

---

## 8. Petal database (`[Data] PetalDB`)

`PetalInterfaceDatabase::LoadFromINI` in [PetalInterfaceDatabase.cpp](../../src/Game/Common/Archetypes/PetalInterfaceDatabase.cpp) reads only `[ObjectTable]` sections and logs an error if it cannot open the file. The keys are `room` (category 0), `cart` (category 5, equipment cart) and `prop` (category 6), case-insensitive. For unknown keys, the parser logs "Invalid category", reads the value and discards it.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `room`, `cart`, `prop` | list | none | Repeatable `key = nickname, mesh [, extra ...]`. `[0]` nickname (hashed), `[1]` mesh name, `[2..]` up to 16 extra names (the decomp drops further extras, the original overruns). A line missing nickname or mesh logs "Invalid PetalDB entry" but is still stored. The first record per nickname within a category stays. |

---

## 9. Reputation groups (`[Data] Groups`, `InitialWorld.ini`)

`Reputation::Startup(path)` in [Reputation.cpp](../../src/Game/Common/Reputation/Reputation.cpp) reads the faction definitions in [`InitialWorld.ini`](saves-and-initial-world.md). It skips headers other than `[Group]`. **Keep the four lines in the order shown.** The loader reads the first two by position regardless of the key names. It consumes lines three and four even if the key names are wrong, in which case the corresponding IDs stay at 0.

| Position | Expected key | Type | Default | Meaning |
|---|---|---|---|---|
| 1 | `nickname` | string (<= 15 chars) | empty | Group nickname; hashed with the 16-bit `MakeID`. A group with an id already present reuses the existing record. |
| 2 | `ids_name` | int | n/a | `[0]` truncated from float. |
| 3 | `ids_info` | int | 0 | `[0]`. |
| 4 | `ids_short_name` | int | 0 | `[0]`. |

Remaining lines of the block (for example `rep`) are ignored by `Startup`. The `rep` lines are read later by `Reputation::LoadFeelings` when a save game or the initial world is loaded (called by the server loader with an already open reader):

| Key | Type | Default | Meaning |
|---|---|---|---|
| `rep` | float, nickname | none | Repeatable `rep = value, other_group`: the group's feeling towards `other_group` (`MakeID`). A pair already present keeps its first value. A `[Group]` block with no `rep` line logs "save game has corrupted reputation data"; a group name that matches no loaded group skips its lines. |

Saved games store `nickname` followed by one `rep = <value>, <group>` line per relation.

---

## 10. Fuse files (`[Data] fuses`)

`DataConfig` queues the resolved paths (`FuseDB::AddFuseINIFile`). The client and the server read the files later; see [fuses](client-world-fx-effects.md#5-fuses-data-fuses).

---

## 11. Weapon-modifier table (`[Data] WeaponModDB`)

`WeaponModDBLoad` in [WeaponModDB.cpp](../../src/Game/Common/Archetypes/WeaponModDB.cpp) reads only `[WeaponType]` sections. Each section starts with no type selected. The loader logs an error if it cannot open the file.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `nickname` | id | none | Whole value; creates (or reuses) the weapon-type entry and makes it current. |
| `shield_mod` | id, float | n/a | Repeatable `shield_mod = shield_type, multiplier`. Ignored while no `nickname` has been seen in the block. The first value per shield type wins. A pair that is absent at query time yields a multiplier of 1.0. |

Example (synthetic): `shield_mod = shield_type_a, 0.75`.

---

## 12. Real-time-cutscene performance slider (`[Data] RtcSlider`)

`RtcSlider::Load(path)` in [RTCSlider.cpp](../../src/Game/Common/Core/RTCSlider.cpp) reads `set` and `set_less` in `[RtcSlider]` sections. It warns about other headers and keys and logs an error if it cannot open the file.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `set` | name, float | none | Repeatable `set = feature, threshold`. Both parameters required (else a warning, line ignored). The feature is enabled when the slider value is greater than or equal to the threshold. The first definition of a name wins. |
| `set_less` | name, float | none | As `set`, but the feature is enabled when the slider value is strictly below the threshold. |

Room files can use slider setting names as priorities (section 5). The loader accepts any name. Looking up an undefined feature later logs a warning and treats it as enabled.

The original limits the frame rate on bases to 20 or 30 fps with `fps_20_cap` and `fps_30_cap`. The [decomp ignores these limits](../deviations.md#built-in-client-and-server-changes), so `[Graphics] max_fps` in `decomp_extended.ini` (default 200) applies.

## See also

* [parsers.md](parsers.md): `INIReader` grammar and number parsing.
* [freelancer-ini.md](freelancer-ini.md): the file that names all others, and its `[Error]` section.
* [systems-and-bases.md](systems-and-bases.md), [archetypes-and-equipment.md](archetypes-and-equipment.md), [data-driven-files.md](data-driven-files.md), [saves-and-initial-world.md](saves-and-initial-world.md).
