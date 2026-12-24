# decomp_extended.ini

This page lists the settings of `decomp_extended.ini`: values that Freelancer 1.1 hardcodes, such as distances, speeds and time limits, and options that the decomp adds. A missing key has the default listed below. Where a default differs from the original, the description gives the value or behaviour of the original. [Differences from the original](../deviations.md#defaults-that-differ-from-the-original) lists these defaults together.

**File locations and overrides**

The game reads `decomp_extended.ini` from the data folder first, then applies overrides from the file beside `freelancer.exe` or `FLServer.exe`. A mod can supply defaults in `DATA`. To override one setting, uncomment the key in the [local template](../../bin/decomp_extended.ini) and edit its value.

To change the file name, set `decomp_extended = <name or path>` under `[Data]` in `freelancer.ini`. A relative path uses both folders in the same order. An absolute path loads only that file. Set the value to `none` or leave it empty to skip both files.

**Syntax and validation**

Restart the game or the server after editing.

Names are case-insensitive. If a key appears more than once, the last entry wins. An unknown key, a value of the wrong type or a value out of range is ignored and logged. The log also gives the full paths of the files read. The client's log is `%LOCALAPPDATA%\Freelancer\FLSpew.txt`, FLServer writes to its console.

- Enter numbers (`int`, `float`) in the units shown in the table.
- Use `true` or `false` for `bool` and unquoted text for `text`.
- For `colour`, enter `r, g, b` or `r, g, b, a` with values from 0 to 255. Omit alpha to keep its default.
- For `enum`, choose one name from the Range column. For `flags`, enter comma-separated names or leave the value empty.
- For `int list`, separate whole numbers with commas.
- *Screen units* measure the interface: a 4:3 screen is 1.03 units wide and 0.77 high. x points right and y up from the centre.
- A *string ID* is the number of a text in the resource DLLs.

**Client and server settings**

The *Read by* column says which program uses the setting: *client* is the game, *server* is FLServer. In single player the game also does the work of the server, so it uses the server settings of its own files. With *client and server*, each program uses its own value. With *must match*, set the same value on both.

*Multiplayer advantage* in a description names what the setting can give a player over others. The server does not check these settings.

`tools/decomp_extended/generate.py` builds this reference, the template and `src/Game/Common/Core/DecompExtendedNames.inc` from the [key declarations](../../src/include/Common/DecompExtended.h).

## Sections

[`[Accounts]`](#accounts) · [`[AI]`](#ai) · [`[AntiCheat]`](#anticheat) · [`[ArrivalText]`](#arrivaltext) · [`[AsteroidField]`](#asteroidfield) · [`[Asteroids]`](#asteroids) · [`[Bar]`](#bar) · [`[Bases]`](#bases) · [`[Camera]`](#camera) · [`[Cargo]`](#cargo) · [`[CargoScan]`](#cargoscan) · [`[Chat]`](#chat) · [`[Cinematics]`](#cinematics) · [`[Cloak]`](#cloak) · [`[Comm]`](#comm) · [`[Connections]`](#connections) · [`[ContactList]`](#contactlist) · [`[ContactMarkers]`](#contactmarkers) · [`[Controls]`](#controls) · [`[Countermeasure]`](#countermeasure) · [`[Credits]`](#credits) · [`[Cruise]`](#cruise) · [`[CruiseProgress]`](#cruiseprogress) · [`[Damage]`](#damage) · [`[DamageIndicator]`](#damageindicator) · [`[Dealer]`](#dealer) · [`[Display]`](#display) · [`[Docking]`](#docking) · [`[Economy]`](#economy) · [`[Effects]`](#effects) · [`[Equipment]`](#equipment) · [`[EquipmentDealer]`](#equipmentdealer) · [`[EquipmentLights]`](#equipmentlights) · [`[Fixes]`](#fixes) · [`[FLServer]`](#flserver) · [`[Follow]`](#follow) · [`[Fonts]`](#fonts) · [`[Formation]`](#formation) · [`[Gates]`](#gates) · [`[Gauges]`](#gauges) · [`[Goto]`](#goto) · [`[Graphics]`](#graphics) · [`[Group]`](#group) · [`[Hud]`](#hud) · [`[InfoCard]`](#infocard) · [`[Interface]`](#interface) · [`[Inventory]`](#inventory) · [`[JumpGate]`](#jumpgate) · [`[Launch]`](#launch) · [`[LeadMarks]`](#leadmarks) · [`[Lighting]`](#lighting) · [`[Log]`](#log) · [`[Loot]`](#loot) · [`[MainMenu]`](#mainmenu) · [`[Market]`](#market) · [`[Mine]`](#mine) · [`[Missiles]`](#missiles) · [`[Missions]`](#missions) · [`[Mouse]`](#mouse) · [`[NavMap]`](#navmap) · [`[Network]`](#network) · [`[NPC]`](#npc) · [`[NpcLife]`](#npclife) · [`[NpcNames]`](#npcnames) · [`[NpcReputation]`](#npcreputation) · [`[NpcSpawn]`](#npcspawn) · [`[Paths]`](#paths) · [`[PatrolPath]`](#patrolpath) · [`[Physics]`](#physics) · [`[Player]`](#player) · [`[PlayerInfo]`](#playerinfo) · [`[Plugins]`](#plugins) · [`[PopUpDialog]`](#popupdialog) · [`[RandomMission]`](#randommission) · [`[Rank]`](#rank) · [`[Repair]`](#repair) · [`[Reputation]`](#reputation) · [`[Saves]`](#saves) · [`[Scanner]`](#scanner) · [`[Screenshots]`](#screenshots) · [`[Server]`](#server) · [`[ServerList]`](#serverlist) · [`[ShipDealer]`](#shipdealer) · [`[ShipPreview]`](#shippreview) · [`[Sound]`](#sound) · [`[Space]`](#space) · [`[SpaceDust]`](#spacedust) · [`[SpacePop]`](#spacepop) · [`[Startup]`](#startup) · [`[StatusPanel]`](#statuspanel) · [`[Steering]`](#steering) · [`[SteeringArrows]`](#steeringarrows) · [`[Story]`](#story) · [`[Sun]`](#sun) · [`[TargetBracket]`](#targetbracket) · [`[Targeting]`](#targeting) · [`[TargetPanel]`](#targetpanel) · [`[Tooltip]`](#tooltip) · [`[Tractor]`](#tractor) · [`[Trade]`](#trade) · [`[TradeLane]`](#tradelane) · [`[TradeLaneAttack]`](#tradelaneattack) · [`[TurretView]`](#turretview) · [`[Visibility]`](#visibility) · [`[Wander]`](#wander) · [`[Waypoint]`](#waypoint) · [`[WeaponGroups]`](#weapongroups) · [`[Weapons]`](#weapons) · [`[Zones]`](#zones)

## `[Accounts]`

Declared in [PlayerDB.cpp](../../src/Game/Server/PlayerDB.cpp), [AccountLimits.h](../../src/include/Common/AccountLimits.h).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `character_name_index` | bool | true | - | true, false | server | Server starts faster: it stores character names in character_names.txt and opens only new or changed character files. false: it opens every character file at each start, as in the original. |
| `max_characters` | int | 5 | characters | 1 to 15 | client and server, must match | Maximum number of characters per multiplayer account. Server sends all characters of an account in one packet. With 15 characters it still fits the default [Network] max_server_packet_size. |

## `[AI]`

Declared in [PathfindManager.cpp](../../src/Game/Common/AI/PathfindManager.cpp), [ThrustManager.cpp](../../src/Game/Common/AI/ThrustManager.cpp), [MissionObjList.cpp](../../src/Game/Content/Missions/MissionObjList.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `max_circumvent_radius` | float | 20000 | m | at least 100 | client and server | NPCs and the player's autopilot fly around objects up to this radius (physical radius or atmosphere range). They do not avoid larger planets and suns, and never objects below 100 m. |
| `circumvent_margin_scale` | float | 0.15 | factor of the obstacle radius | at least 0 | client and server | Clearance that NPCs and the player's autopilot leave around an obstacle, as a fraction of its radius. Minimum: 750 m for planets and suns, 250 m for other objects. |
| `max_cruise_throttle` | float | 1.2 | fraction of cruise speed | at least 0 | client and server | Highest cruise throttle that NPCs and the player's autopilot use. |
| `trail_as_follow` | bool | false | - | true, false | server | true: NPCs with a Trail order fly as with a Follow order. Target becomes their leader, the distance stays the same and the offset is 0. Trail orders come from Trail lines of a mission ObjList and from the approach of a cargo scan. |

## `[AntiCheat]`

Declared in [AntiCheat.cpp](../../src/Game/Server/AntiCheat.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `log_measured` | bool | true | - | true, false | server | Server logs reports that exceed its tolerance for hit rate, hit range, mining rate, speed, position changes or trade distance. It still accepts these reports. |
| `hit_rate_margin` | double | 100 | percent | at least 0 | server | How far reported hits may exceed the shots that the ship can fire in ten seconds. 100: twice as many. Server logs more hits than that. |
| `hit_range_margin` | double | 100 | percent | at least 0 | server | Tolerance for two distances in a reported hit: from the shooting ship to the hit object (compared with the gun range), and from the impact point to the hit object (compared with its radius). 100: twice as far. Another 100 m are added for lag. Server logs hits above this. |
| `mining_rate_margin` | double | 100 | percent | at least 0 | server | How far mining reports may exceed the shots that the ship can fire in ten seconds. 100: twice as many. Server logs more reports than that. |
| `speed_margin` | double | 100 | percent | at least 0 | server | How far the average speed of a ship over two seconds may exceed cruise speed. 100: twice cruise speed. Server logs higher speeds. It does not check in trade lanes and in the first seconds after a launch, jump or lane exit. |
| `teleport_margin` | double | 100 | percent | at least 0 | server | How far a ship may move between two position reports, compared with cruise speed times elapsed time. 100: twice as far. Another 50 m are added. Server logs longer distances. |
| `trade_distance_margin` | double | 100 | percent | at least 0 | server | How far the distance between two trading ships may exceed 1,500 m when their trade completes. 100: 3,000 m. Server logs longer distances. It assumes that clients use the default [Trade] max_distance. |
| `mining_report_distance` | float | 2000 | m | at least 0 | server | Maximum distance from a reported asteroid to the ship and to its loot zone. Server ignores mining reports beyond it. |

## `[ArrivalText]`

Declared in [NNArrivalText.cpp](../../src/Freelancer/Client/NeuroNet/NNArrivalText.cpp), [GameCam.cpp](../../src/Freelancer/Client/Space/Cameras/GameCam.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `typewriter` | bool | true | - | true, false | client | Arrival caption appears letter by letter. false: it appears at once. |
| `show_system_arrival` | bool | true | - | true, false | client | System name is shown on entering space. Arrival captions of bases do not change. |
| `show_region` | bool | true | - | true, false | client | System arrival caption also names the region: '<system> System, <region> Space'. Systems without a region show only their name (see region_source). false: caption names only the system. |
| `region_source` | enum | table | - | one of table, system_name_plus_one | client | Source of the region name in the system arrival caption. table: built-in names Liberty, Bretonia, Rheinland and Kusari, chosen by strid_name. Only original systems of these four houses have one. system_name_plus_one: string after strid_name. Every system then needs such a string. |
| `system_name_ids_offset` | int | 0 | string ids | -1048575 to 1048575 | client | System name in the arrival caption is the string with id strid_name plus this value. 1: string after the system name. |
| `show_zone_names` | bool | true | - | true, false | client | Named zones such as nebulae and asteroid fields show 'Entering <zone>' and 'Leaving <zone>'. Client checks once per second. There are no such captions in the original. |
| `zone_names_caps` | bool | true | - | true, false | client | Zone captions (show_zone_names) are in capitals, like the system arrival caption. |

## `[AsteroidField]`

Declared in [AsteroidField.cpp](../../src/Game/Common/Objects/AsteroidField.cpp), [AsteroidSystem.cpp](../../src/Game/Common/Objects/AsteroidSystem.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `near_field_margin_scale` | float | 1.74 | factor | at least 0 | client and server, must match | Asteroids are created around ships inside a field and up to this distance outside it: (cube_size + fill_dist) times this factor. Larger values cost frame rate. |
| `cube_id_cell_shift` | int list | 7, 7, 7 | log2 of metres | 3 values, each 0 to 31 | client and server, must match | Cell size for numbering asteroid cubes, as a power of two along x, y and z (7: 128 m). Each cell can contain only one cube, so cells must not be larger than cube_size. Numbers cover 1,024 cells from the centre of the system along x and z, and 512 along y. Farther out there are no asteroids. |

## `[Asteroids]`

Declared in [CliAsteroid.cpp](../../src/Freelancer/Client/Space/Environment/CliAsteroid.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `distance_scale` | float | 1 | factor | at least 0 | client | Factor on fill_dist of every asteroid field, multiplied with the asteroid detail option. Above 1, static asteroids and billboards are visible from farther away and cost frame rate. Multiplayer advantage: asteroids drawn farther away. |
| `draw_near_field` | bool | true | - | true, false | client | Static asteroids are drawn around the camera. false: fields show only their dynamic asteroids, billboards and bands. Multiplayer advantage (false): clear view through asteroid fields. |

## `[Bar]`

Declared in [BaseNpcRecords.cpp](../../src/Game/Content/Bases/BaseNpcRecords.cpp), [GenericScripts.cpp](../../src/Game/Content/Bases/GenericScripts.cpp), [ContentPlayerState.cpp](../../src/Game/Content/Core/ContentPlayerState.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `rumor_reputation_level_0` | float | 0 | reputation | -1 to 1 | server | Reputation with the faction of a bar character from which the character offers rumours and know lines of level 0 (mbases.ini). |
| `rumor_reputation_level_1` | float | 0.2 | reputation | -1 to 1 | server | Reputation from which a bar character offers rumours and know lines of level 1. |
| `rumor_reputation_level_2` | float | 0.4 | reputation | -1 to 1 | server | Reputation from which a bar character offers rumours and know lines of level 2. |
| `rumor_reputation_level_3` | float | 0.6 | reputation | -1 to 1 | server | Reputation from which a bar character offers rumours and know lines of level 3. |
| `bribe_target_reputation` | float | 0.6 | reputation | -1 to 1 | server | Bribe raises reputation with the faction to this value. It is offered only below this value. Price: reputation gain times 10 times the price in the bribe line of mbases.ini. |
| `offer_min_reputation` | float | 0 | reputation | -1 to 1 | server | Lowest reputation with the faction of a bar NPC at which the NPC offers missions and rumours. -1: every NPC offers them. Bartenders and shopkeepers ignore this limit. |
| `npc_records_per_base` | bool | true | - | true, false | server | Progress of conversations and missions with a bar NPC is stored for each base. false: NPCs who appear on several bases have the same progress on all of them. |

## `[Bases]`

Declared in [BaseData.cpp](../../src/Game/Common/Bases/BaseData.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `default_ship_repair_cost` | float | 0.33 | credits per hit point | at least 0 | client | Repair price per missing hit point of hull and ship parts on a base whose [BaseInfo] has no ship_repair_cost. |

## `[Camera]`

Declared in [GameCam.cpp](../../src/Freelancer/Client/Space/Cameras/GameCam.cpp), [ThirdPersonCamera.cpp](../../src/Freelancer/Client/Space/Cameras/ThirdPersonCamera.cpp), [JumpEffect.cpp](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `screen_shake` | bool | true | - | true, false | client | Hull hits, shield hits and jumps shake the camera. Multiplayer advantage (false): steady camera under fire. |
| `hull_hit_shake` | float | 0.02 | radians | at least 0 | client | Strength of camera shake after a hull hit. It drops by 0.001 per frame. |
| `shield_hit_shake` | float | 0.005 | radians | at least 0 | client | Minimum strength of camera shake after a shield hit. |
| `chase_look_ahead_time` | float | 0.05 | s | any | client | Chase camera looks ahead of the ship by its speed times this time. |
| `jump_shake` | float | 0.015 | radians | at least 0 | client | Strength of camera shake during a jump. It rises to this value while the ship jumps out, stays there in the tunnel and drops to 0 while the ship jumps in. |

## `[Cargo]`

Declared in [Ship.cpp](../../src/Game/Common/Objects/Ship.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `external_equipment_uses_hold` | bool | false | - | true, false | client and server, must match | true: mounted external equipment (guns, shields, thrusters, lights and so on) also uses cargo space. Loadouts that already fill the hold can then exceed it. |

## `[CargoScan]`

Declared in [NNMissionMessage.cpp](../../src/Freelancer/Client/NeuroNet/Missions/NNMissionMessage.cpp), [PatrolGuides.cpp](../../src/Game/Content/Guides/PatrolGuides.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `drop_cargo_notice_time` | float | 20 | s | at least 0 | client | Time the notice of a cargo scan (drop the cargo) stays on screen. It closes earlier if the scanning ship is gone or hostile. |
| `scan_range` | int | 500 | m | at least 0 | server | Distance at which NPCs scan the cargo of a ship. They scan only if the cargo scan range of their scanner is larger than this value. |
| `search_range` | float | 2500 | m | at least 0 | server | Radius in which an NPC looks for ships to scan. It checks at most 16 ships. |
| `jettison_time` | float | 20 | s | at least 0 | server | Time a scanned ship has to jettison the demanded cargo before the scanning NPC turns hostile. Counted in whole seconds. |

## `[Chat]`

Declared in [IClientImpl.cpp](../../src/Freelancer/Client/Network/IClientImpl.cpp), [ChatControl.cpp](../../src/Freelancer/Client/NeuroNet/Chat/ChatControl.cpp), [ChatInit.cpp](../../src/Freelancer/Client/NeuroNet/Chat/ChatInit.cpp), [ChatTextInputDisplay.cpp](../../src/Freelancer/Client/NeuroNet/Chat/ChatTextInputDisplay.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `show_incoming_chat` | bool | true | - | true, false | client | Incoming chat is shown. false: chat, server messages and console messages are hidden. Group invitations still arrive. |
| `history_y` | float | 0.215 | screen units | any | client | Vertical position of the chat history in the Chat window. Its title moves with it. |
| `notice_colour` | colour | 191, 29, 29 | - | r, g, b, each 0 to 255 | client | Colour of chat notices, such as messages about joining and departing players. |
| `history_lines` | int | 127 | messages | 1 to 1024 | client | Number of messages in the chat history. New message replaces the oldest. Original: 32. |
| `recent_lines` | int | 33 | messages | 0 to 1024 | client | Maximum number of messages in the recent chat on screen, at most history_lines. 0: no recent chat. |
| `display_time` | int | 10000 | ms | 0 to 86400000 | client | Time a message stays in the recent chat on screen. Message times are rounded to whole seconds. |
| `show_new_player_messages` | bool | true | - | true, false | client | A chat notice names each player who joins the server. |
| `show_departing_player_messages` | bool | true | - | true, false | client | A chat notice names each player who leaves the server. |
| `input_y` | float | -0.265 | screen units | any | client | Vertical position of the chat input line on screen. |
| `input_max_chars` | int | 127 | characters | 1 to 400 | client | Maximum number of characters per chat message. Original: 80. |
| `input_width` | float | 0.46 | screen units | at least 0 | client | Width of the chat input line. It stays centred. |
| `input_height` | float | 0.065 | screen units | at least 0 | client | Height of the chat input line. |
| `input_history_keys` | bool | true | - | true, false | client | Ctrl+Up and Ctrl+Down in the chat input line show lines sent earlier in this session. If there is text left of the cursor, only lines that start with it are shown. false: both keys switch the chat target like Up and Down, as in the original. |

## `[Cinematics]`

Declared in [ScriptSequence.cpp](../../src/Freelancer/Client/GameFlow/Thorn/ScriptSequence.cpp), [Letterbox.cpp](../../src/Freelancer/Client/Space/Letterbox.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `escape_skips_all` | bool | true | - | true, false | client | Escape skips every cutscene with letterbox bars. false: only cutscenes that the mission allows to be skipped, as in the original. |
| `letterbox_aspect` | float | 1.85 | width / height | at least 0.1 | client | Aspect ratio of a cutscene picture. Narrower screens get bars at top and bottom. Wider screens get bars at the sides, but only with original_picture. 1.333: whole 4:3 picture. |
| `original_picture` | bool | true | - | true, false | client | Cutscenes on a wide screen show the same part of the scene as on 4:3, with bars at the sides if the screen is wider than letterbox_aspect. false: they show more at both sides. Scenes are made for 4:3, so people can then appear, vanish or wait at the edges, and near objects can be cut open. |

## `[Cloak]`

Declared in [ECloakingDevice.cpp](../../src/Game/Common/Equipment/ECloakingDevice.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `starts_active` | bool | true | - | true, false | client and server, must match | Cloaking device is switched on when its ship appears, so the ship is fully cloaked. false: it is switched off. |

## `[Comm]`

Declared in [HUDComm.cpp](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp), [Gcs.cpp](../../src/Game/Content/Comms/Gcs.cpp), [GcsLines.cpp](../../src/Game/Content/Comms/GcsLines.cpp), [StarSystemEvents.cpp](../../src/Game/Server/Space/StarSystemEvents.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `show_window_on_nav_map` | bool | false | - | true, false | client | true: comm window stays visible while nav map is open. false: it is hidden. |
| `report_complete_in_multiplayer` | bool | false | - | true, false | client | true: client also tells a multiplayer server when a comm line finishes or is cancelled. Mission scripts that wait for Cnd_CommComplete need this in multiplayer. In single player it always happens. |
| `static_noise_step` | float | 0.00390625 | texture coordinates | at least 0 | client | Step of the random movement of static noise in the comm window. Each frame moves the texture by 0 to 255 steps horizontally and 0 to 252 steps vertically. |
| `npc_chatter` | bool | true | - | true, false | server | NPCs talk over the radio in space, including combat, docking and mission calls. |
| `base_name_separator` | text | - | - | any text, up to 15 characters | server | Text added to msg_id_prefix of a base in NPC voice lines that name the base as a place. Voice lines must exist under the resulting names. |
| `jump_target_separator` | text | - | - | any text, up to 15 characters | server | Text added to msg_id_prefix of the target system in NPC voice lines that name a jump gate or jump hole as a place. Voice lines must exist under the resulting names. |
| `short_faction_suffix` | text | _short | - | any text, up to 31 characters | server | Text added for the short faction name in NPC voice lines. It follows msg_id_prefix of the faction (faction_prop.ini) or short_faction_fallback. |
| `short_faction_fallback` | text | gcs_refer_faction_player | - | any text, up to 63 characters | server | Name of the voice line for a faction without msg_id_prefix. short_faction_suffix is added to it. |
| `player_faction` | text | player | - | any text, up to 63 characters | server | Faction in the call sign that NPCs use for every player. player: voice line of short_faction_fallback (Freelancer). Nickname from faction_prop.ini, such as li_n_grp: that faction. Empty: affiliation of the player, as in the original. |
| `player_formation` | int | 1 | formation designation | 1 to 99 | server | Formation name in the call sign of a player: number NN of the voice lines gcs_refer_formationdesig_NN (1 Alpha, 2 Beta, ... 13 Omega, 14 Red to 21 Yellow, 22 Matsu to 29 Yanagi). |
| `player_number` | int | 1 | number | -1 to 20 | server | First number in the call sign of a player (Alpha 1-1). -1: taken from the player ID (1 to 20), as in the original. |
| `player_second_number` | int | 1 | number | 0 to 20 | server | Second number in the call sign of a player (Alpha 1-1). |
| `broadcast_distance` | float | 10000 | m | at least 0 | server | Players hear a broadcast up to this distance from its sender. |

## `[Connections]`

Declared in [Transport.cpp](../../src/Network/RemoteClient/Transport.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `login_seconds` | int | 15 | s | 0 to 600 | server | Time a client has to log in after it has connected. 0: no limit. Original client logs in only after the player closes the server list. For LAN games keep 15 and set the other limits of this section to 0. |
| `max_pending_per_address` | int | 3 | connections | 0 to 128 | server | Maximum number of pending logins from one address (IPv4 address or IPv6 /64 prefix). Server refuses more. For a LAN party behind one public address, use 8. 0: no limit (LAN). |
| `max_connections_per_address` | int | 16 | connections | 0 to 128 | server | Maximum number of connections from one address, including pending logins. Server refuses more. If several players share a public address, use their number plus 4. 0: no limit (LAN). |
| `max_pending` | int | 16 | connections | 0 to 128 | server | Maximum number of pending logins from all addresses together. At the limit, a new connection closes the oldest pending login of the address that has the most. 0: no limit (LAN). |
| `block_after_timeouts` | int | 3 | connections | 0 to 100 | server | After this many login timeouts within 60 seconds an address is blocked for block_seconds. 0: no blocks (LAN, or players who share a public address). |
| `block_seconds` | int | 60 | s | 10 to 86400 | server | Time for which the server refuses new connections from a blocked address. Server restart clears all blocks. |
| `signed_session` | bool | true | - | true, false | server | Server refuses connections with forged sender addresses, so the limits per address work. It uses the signed session of DirectPlay. Clients need DirectX 9 or later. Not tested with Wine. If clients cannot connect, use false. |
| `max_messages_per_second` | int | 1000 | messages | 0 to 100000 | server | Clients that send more messages per second (average over 10 s) are disconnected. 0: no limit. For comparison, a ship that fires eight of the fastest original guns sends about 130. Server log names the highest value of each client. |

## `[ContactList]`

Declared in [HUD_ContactList.cpp](../../src/Freelancer/Client/Space/HUD/HUD_ContactList.cpp), [HUD_ContactListContents.cpp](../../src/Freelancer/Client/Space/HUD/HUD_ContactListContents.cpp), [ClientObjDB.cpp](../../src/Freelancer/Client/Space/Objects/ClientObjDB.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `rebuild_interval` | float | 1.5 | s | at least 0 | client | Time between two updates of the contact list: which objects it shows, their order and distance. 0: every frame. Original: 3. |
| `range_metres_limit` | int | 2000 | m | at least 0 | client | Distances below this value are shown in metres, others in kilometres. |
| `range_decimal_limit` | int | 10000 | m | at least 0 | client | From this distance on, kilometres are shown without decimals (12K). Below it they have one decimal (5.2K). |
| `range_far_limit` | int | 999999 | m | at least 0 | client | From this distance on, the contact list shows 'Far' instead of a number. Original: 99999. |
| `all_players_show_faction` | bool | false | - | true, false | client | true: name of every player starts with the short name of their faction. false: only names of players on the watch list do. |
| `initial_filter` | enum | important | - | one of important, ships, solars, loot, all | client | Filter that is selected when the contact list opens. |
| `solar_range` | float | 14000 | m | at least 0 | client | Distance up to which stations, planets, jump gates and similar objects (solars) are listed. Solars above large_solar_radius are listed at any distance. Trade lane rings, platforms, depots and Nomad objects are listed up to 14,000 m at most. Multiplayer advantage: solars listed at a longer distance. |
| `important_shows_ships` | bool | true | - | true, false | client | Filter Important lists hostile ships and other players. |
| `important_shows_solars` | bool | true | - | true, false | client | Filter Important lists hostile solars within 14,000 m, including Nomad ones. |
| `important_shows_hostile_freighters` | bool | true | - | true, false | client | Filter Important lists hostile freighters and miners. Needs important_shows_ships. |
| `important_shows_hostile_fighters` | bool | true | - | true, false | client | Filter Important lists hostile fighters: ships that are not freighters, miners, transports, capital ships or Nomads. Needs important_shows_ships. |
| `large_solar_radius` | float | 200 | m | any | client | Solars (stations, planets and similar objects) with a larger radius are listed at any distance, except trade lane rings. Multiplayer advantage: more solars listed at any distance. |

## `[ContactMarkers]`

Declared in [HUDTargetableObjects.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjects.cpp), [HUDTargetableObjectsReticle.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjectsReticle.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `far_size_factor` | float | 3000 | pixels x 100 | at least 0 | client | Size of brackets of distant contacts. Larger values give larger brackets. With 3000, the size does not jump when a contact comes closer than ten times its own radius. Brackets always stay between min_screen_radius and 100 pixels. |
| `min_screen_radius` | float | 10 | pixels | 0 to 99 | client | Smallest radius of a contact bracket. In larger brackets, up to 100 pixels, the corner lines cover a smaller part of the sides. |
| `alpha_at_zero_distance` | float | 1.25 | alpha | any | client | Opacity of a contact bracket at distance 0. Above 1, brackets stay fully opaque at short distance: with the defaults up to 625 m. They are gone at 3,125 m. Loot uses half the value. Brackets under the mouse do not fade. |
| `alpha_loss_per_metre` | float | 0.0004 | alpha per m | any | client | Opacity that a contact bracket loses per metre of distance. 0: brackets do not fade. |
| `show_unhovered` | bool | true | - | true, false | client | Brackets of all contacts are visible. false: only those of the target and of the contact under the mouse. |
| `draw_markers` | bool | true | - | true, false | client | Contacts other than the target get brackets and lead marks. false: they get none. |
| `mark_objects` | bool | true | - | true, false | client | Objects in space get brackets, lead marks and names. false: they get none of these. |
| `player_name_distance` | float | 3000 | m | at least 0 | client | Ships of other players show their name above the bracket within this distance. Multiplayer advantage: names at a longer distance. |

## `[Controls]`

Declared in [GameCam.cpp](../../src/Freelancer/Client/Space/Cameras/GameCam.cpp), [ThirdPersonCamera.cpp](../../src/Freelancer/Client/Space/Cameras/ThirdPersonCamera.cpp), [HUDTarget.cpp](../../src/Freelancer/Client/Space/HUD/HUDTarget.cpp), [HUD_Maneuvers.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Maneuvers.cpp), [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp), [PlayerBehavior.cpp](../../src/Freelancer/Client/Space/PlayerBehavior.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `held_fire_launches_missiles` | bool | false | - | true, false | client | true: active missile launchers keep firing while the fire key is held. false: only guns do. Multiplayer advantage (true): missiles fired without pause. |
| `level_camera_toggle` | bool | true | - | true, false | client | Level camera key switches level camera on and off. false: key does not change it. |
| `radio_key_hails` | bool | true | - | true, false | client | USER_RADIO key of keymap.ini (P in the original file) hails the target ship, like the comm button of the target panel. false: key has no effect, as in the original. To show the key in the controls options, add USER_RADIO to keylist.ini. |
| `diagonal_strafe` | bool | true | - | true, false | client | Left or right strafe key held together with an up or down key strafes diagonally, with the force of one strafe. false: key pressed last counts, as in the original. Multiplayer advantage: diagonal strafing. |
| `auto_level_toggle` | bool | true | - | true, false | client | Auto-level key switches auto-level on and off. false: key does not change it. |
| `roll_in_mouse_flight` | bool | true | - | true, false | client | Roll keys also work in mouse flight. false: they do not, as in the original. Multiplayer advantage: rolling in mouse flight. |

## `[Countermeasure]`

Declared in [EquippedObj.cpp](../../src/Freelancer/Client/Space/Objects/EquippedObj.cpp), [EDroppers.cpp](../../src/Game/Common/Equipment/EDroppers.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `fire_with_weapons` | bool | false | - | true, false | client | true: Fire Weapons command also drops countermeasures from every active dropper, as in the original. false: only the countermeasure command drops them. |
| `watch_when_inactive` | bool | false | - | true, false | client and server | true: countermeasure droppers that are switched off still drop countermeasures by themselves when a missile comes within their AI range. Disabled or destroyed droppers do not. |

## `[Credits]`

Declared in [NNPreferences.cpp](../../src/Freelancer/Client/NeuroNet/NNPreferences.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `text_ids` | int list | 393279, 393280, 393281, 393282, 393283, 393284, 393285, 393286, 393287, 393288 | string id | up to 64 values, each 0 to 1048575 | client | Texts of the credits page in the options menu, shown one after another. At most 64. |

## `[Cruise]`

Declared in [PlayerBehavior.cpp](../../src/Freelancer/Client/Space/PlayerBehavior.cpp), [EEngine.cpp](../../src/Game/Common/Equipment/EEngine.cpp), [ShipMotion.cpp](../../src/Game/Common/Objects/ShipMotion.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `zero_throttle_on_exit` | bool | false | - | true, false | client | true: throttle is 0 after leaving cruise, so the ship slows down. false: ship flies on at full throttle. |
| `enabled` | bool | true | - | true, false | client and server, must match | Ships can use their cruise engines. false: no ship can, neither player nor NPC. |
| `drop_on_empty_power` | bool | false | - | true, false | client and server, must match | true: ships leave cruise when their power runs out, also while the cruise engine charges. false: they stay in cruise without thrust until they have power again. |
| `compensates_zone_drag` | bool | true | - | true, false | client and server, must match | Cruise speed is the same in every zone, because the cruise force grows with drag_modifier of the zone. false: cruise is slower in zones with more drag. |

## `[CruiseProgress]`

Declared in [HUD_CruiseProgress.cpp](../../src/Freelancer/Client/Space/HUD/HUD_CruiseProgress.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `show_charge_text` | bool | true | - | true, false | client | Countdown and charge percentage of the cruise engine are shown under the crosshair. |

## `[Damage]`

Declared in [EqObj.cpp](../../src/Game/Common/Objects/EqObj.cpp), [SrvEqObj.cpp](../../src/Game/Server/Space/SrvEqObj.cpp), [SrvEqObjDamage.cpp](../../src/Game/Server/Space/SrvEqObjDamage.cpp), [SrvShip.cpp](../../src/Game/Server/Space/SrvShip.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `cloak_counts_in_total_hit_points` | bool | true | - | true, false | server | Hit points of a cloaking device count towards the total hit points of its ship. Damage of hazard zones depends on that total. |
| `weapons_offline_recovery_time` | double | 60 | s | at least 0 | server | On an object whose weapons are offline, a hull at zero health and disabled launchers are repaired to full this long after their last damage. |
| `player_equipment_fixed_damage` | float | 0 | hit points | at least 0 | server | Above 0: every hit on mounted equipment of a player ship deals this damage, no matter how strong the shot is. It is still divided by PLAYER_ATTACHED_EQUIP_HIT_PTS_SCALE and scaled by difficulty. 0: damage of the shot counts. |
| `explosion_hull_falloff` | bool | false | - | true, false | server | true: hull damage of an explosion drops with distance in three steps, as in the original. false: every object in range takes full hull damage. Damage to shields, equipment and power drops with distance in both cases. |
| `energy_damage_drains_power` | bool | true | - | true, false | server | Energy damage of shots and explosions reduces the power of the target. false: it does not. |
| `armor_reduces_zone_damage` | bool | true | - | true, false | server | Armour upgrades also reduce hull damage of zones (radiation, nebula clouds). false: they reduce only other hull damage. |

## `[DamageIndicator]`

Declared in [HUD_DamageIndicator.cpp](../../src/Freelancer/Client/Space/HUD/HUD_DamageIndicator.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `fade_time` | float | 0.7 | s | 0.01 to 1000 | client | Time until a hit arrow has faded out. Each further hit adds the same time, up to 1 s in total. |
| `max_alpha` | float | 0.8 | fraction | 0 to 1 | client | Highest opacity of a hit arrow. |

## `[Dealer]`

Declared in [NNDealer.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNDealer.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `rank_requirement` | bool | true | - | true, false | client | Equipment and ships that need a higher rank than the player has cannot be bought. This applies to single player. For multiplayer see rank_requirement_in_multiplayer. Server does not check the rank. |
| `rank_requirement_in_multiplayer` | bool | false | - | true, false | client | true: rank_requirement also applies in multiplayer, with the rank that the server reports. |
| `unsellable_classes` | flags | engine | - | any of commodity, power, engine, shield_generator, thruster, gun, mine_dropper, countermeasure_dropper, scanner, light, tractor, attached_fx, internal_fx, repair_droid, repair_kit, shield_battery, cloaking_device, munition, mine, countermeasure, armor, separated by commas, or an empty value | client | Equipment classes that commodity and equipment dealers do not buy. For all of them the dealer shows the text about engines. Without engine in the list, players can sell the engine of their ship. Server does not check this. |
| `untransferable_classes` | flags | engine | - | any of commodity, power, engine, shield_generator, thruster, gun, mine_dropper, countermeasure_dropper, scanner, light, tractor, attached_fx, internal_fx, repair_droid, repair_kit, shield_battery, cloaking_device, munition, mine, countermeasure, armor, separated by commas, or an empty value | client | Equipment classes that the ship dealer does not move between the old and the new ship. For all of them the dealer shows the text about engines. |
| `reputation_too_low_ids` | int | 1564 | string id | 0 to 1048575 | client | Text of equipment and ship dealers when the reputation of the player is too low for a good or a ship. Used only with show_reputation_requirement = false. |
| `show_reputation_requirement` | bool | true | - | true, false | client | If the reputation of the player is too low for a good or a ship, dealers show the required value (-100 to 100). This text is English in every language version. false: they show the text reputation_too_low_ids, as in the original. |

## `[Display]`

Declared in [RenderMgr.cpp](../../src/Freelancer/Client/Core/RenderMgr.cpp), [Window.cpp](../../src/Freelancer/Client/Core/Window.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `window_frame` | enum | title_bar | - | one of title_bar, none, none_with_menu | client | Frame of the game window in window mode ([Display] mode = window, or -w). title_bar: title bar with window menu and minimise button. none: no frame. none_with_menu: no frame, but the window menu and minimising still work. |
| `mode` | enum | borderless | - | one of fullscreen, window, borderless | client | Display mode until the player chooses another one in Options (WINDOWED, BORDERLESS FULL SCREEN) or with Alt+Enter. PerfOptions.ini stores that choice. borderless: whole monitor at desktop resolution, no mode switch. window: window at the resolution of the options. fullscreen: exclusive full screen at the resolution of the options, as in the original. Command line: -w or +f window, -f full screen. |
| `draw_when_inactive` | bool | false | - | true, false | client | true: game keeps drawing while its window is in the background, and single player goes on. Exclusive full screen still pauses. [Developer] run_when_inactive in freelancer.ini affects only single player. |

## `[Docking]`

Declared in [DockBehavior.cpp](../../src/Game/Common/AI/Behaviors/DockBehavior.cpp), [DockQueues.cpp](../../src/Game/Content/SpaceSupport/DockQueues.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `max_request_distance` | float | 0 | m | at least 0 | client | Dock request of a player from farther away fails at once with the voice message that the dock is too far. 0: no limit. Original: 10000. |
| `approach_range` | float | 1000 | m | at least 1 | client and server | Final approach starts at this distance from the docking target. It continues while the ship is within 1.05 times this distance. |
| `bay_approach_speed` | float | 18 | m/s | at least 1 | client and server | Speed limit of a docking ship on the last part of the way into the bay of a station, base or ship. |
| `ignore_freighters` | bool | true | - | true, false | client | Docking is not offered if a freighter is targeted. false: it is offered for a freighter with dock hardpoints. |
| `ignore_capital_ships` | bool | true | - | true, false | client | Docking is not offered if a capital ship is targeted. false: it is offered for a capital ship with dock hardpoints. |
| `hostile_attitude` | float | -0.6 | attitude | -1 to 1 | server | Docking is refused if the attitude of the target towards the ship is at or below this value. Applies to players and NPCs. |
| `jump_gates_ignore_reputation` | bool | true | - | true, false | server | Jump gates let every ship through. false: a gate refuses ships that its faction is hostile to, like a base. |
| `jump_holes_ignore_reputation` | bool | true | - | true, false | server | Jump holes let every ship through. false: a jump hole refuses ships that its faction is hostile to, like a base. |

## `[Economy]`

Declared in [PlayerData.cpp](../../src/Game/Server/PlayerData.cpp), [ResaleFractions.h](../../src/include/Common/ResaleFractions.h).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `max_cash` | int | 999999999 | credits | 0 to 1073741823 | server | Maximum credits of a player. Higher values than 1073741823 are not possible, because the sum of two such amounts must fit into a 32-bit number. |
| `ship_resale_fraction` | float | 0.8 | fraction of the price | at least 0 | client and server, must match | Part of the ship price that a dealer pays for the ship of a player. Damage lowers it further. |
| `used_equipment_resale_fraction` | float | 0.3 | fraction of the price | at least 0 | client and server, must match | Part of the market price that a dealer pays for used equipment. Used is what the player had before the dealer window opened. Damage lowers the price further. Commodities and stackable items sell at full price. |

## `[Effects]`

Declared in [CliLauncher.cpp](../../src/Freelancer/Client/Space/Effects/CliLauncher.cpp), [ClientFuse.cpp](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp), [EffectTypes.cpp](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp), [ParticleEffect.cpp](../../src/Freelancer/Client/Space/Effects/ParticleEffect.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `gun_light_every_camera` | bool | false | - | true, false | client | true: muzzle light of guns (light_anim) on the player ship is visible in every camera, together with the flash particle. false: only in the cockpit camera, where it replaces the particle. |
| `fuse_impulse_scale` | float | 0.1 | factor | at least 0 | client | Strength of the blasts that push debris away from exploding large ships and stations ([impulse] in the fuse files). 0: no blasts, as in the original. 1: full strength of the files, which throws light parts out of view at once. |
| `distance_scale` | float | 15 | factor | at least 0 | client | Factor on both pbubble distances of every effect type (effects.ini). Above 1, shots, engine trails, explosions and other effects are drawn from farther away. Original: 1. Multiplayer advantage: effects seen from farther away. |
| `max_time_after_stop` | float | 1 | s | at least 0.01 | client | Maximum time that existing particles stay after an effect stops emitting. Effects that would end sooner still end at their normal time. |

## `[Equipment]`

Declared in [ArchetypeEquipment.cpp](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp), [SrvEqObj.cpp](../../src/Game/Server/Space/SrvEqObj.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `armor_is_attached` | bool | false | - | true, false | client | true: dealers show armour with the model of its equipment (DA_archetype), unless the good has its own. |
| `armor_hp_type` | enum | internal | - | one of none, internal, hp_gun, hp_turret, hp_torpedo, hp_mine_dropper, hp_countermeasure_dropper, hp_thruster, hp_shield_generator | client | Hardpoint type of armour in dealer, inventory, repair and ship view screens. It decides in which tab armour is listed, which class is shown with its name and which hardpoints the ship view marks. |
| `cloaking_device_hp_type` | enum | none | - | one of none, internal, hp_gun, hp_turret, hp_torpedo, hp_mine_dropper, hp_countermeasure_dropper, hp_thruster, hp_shield_generator | client | Hardpoint type of cloaking devices in dealer, inventory, repair and ship view screens. It has the same effect as armor_hp_type. |
| `light_hp_type` | enum | none | - | one of none, internal, hp_gun, hp_turret, hp_torpedo, hp_mine_dropper, hp_countermeasure_dropper, hp_thruster, hp_shield_generator | client | Hardpoint type of lights in dealer, inventory, repair and ship view screens. It has the same effect as armor_hp_type. |
| `attached_fx_hp_type` | enum | none | - | one of none, internal, hp_gun, hp_turret, hp_torpedo, hp_mine_dropper, hp_countermeasure_dropper, hp_thruster, hp_shield_generator | client | Hardpoint type of attached effects in dealer, inventory, repair and ship view screens. It has the same effect as armor_hp_type. |
| `heal_item_round_up_fraction` | float | 0.05 | fraction of one item | 0 to 1 | server | Nanobots and shield batteries are used as whole items. If the damage left over is larger than this fraction of one item, one more is used. 0: any damage left over uses one more. |

## `[EquipmentDealer]`

Declared in [NNDealer.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNDealer.cpp), [NNInventoryTrade.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNInventoryTrade.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `require_capable_hardpoint` | bool | true | - | true, false | client | Items that need a hardpoint are greyed out and cannot be bought if the ship has none for their hp_type. false: only require_free_hardpoint applies. With both false, items can be bought into the cargo hold. |
| `require_free_hardpoint` | bool | true | - | true, false | client | Items that need a hardpoint cannot be bought if no hardpoint for them is free. false: they go into the cargo hold. |
| `mount_ignores_hold_space` | bool | true | - | true, false | client | Items bought onto a free hardpoint need no cargo space. false: they need free cargo space like any other good. |
| `mount_internal_on_buy` | bool | true | - | true, false | client | Single cargo bay item that needs no hardpoint is mounted when bought if no item of its class is mounted. Nanobots and shield batteries are excluded. false: it goes into the cargo hold. |

## `[EquipmentLights]`

Declared in [CliLightEquipFX.cpp](../../src/Freelancer/Client/Space/Effects/CliLightEquipFX.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `flare_glow_scale` | float | 1 | factor | at least 0 | client | Factor on the glow of running lights. Above 1, colours can overflow. |
| `light_sources_on_every_ship` | bool | false | - | true, false | client | true: lights of all ships light up nearby surfaces. false: only those of the player ship. Lights with lightsource_cone act as spotlights, others as point lights. Their light is steady even if the flare blinks. |

## `[Fixes]`

Declared in [LootBehavior.cpp](../../src/Game/Common/AI/Behaviors/LootBehavior.cpp), [PilotPersonalities.cpp](../../src/Game/Content/NPCs/PilotPersonalities.cpp), [ServerEquip.cpp](../../src/Game/Server/Space/ServerEquip.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `npc_loot_scan_skips_unwanted` | bool | true | - | true, false | server | NPCs skip loot that they do not want or cannot take and collect all other loot in range. Players lose more loot this way. false: they stop searching at the first such loot, as in the original. |
| `npc_loot_scan_skips_oversized` | bool | true | - | true, false | server | NPCs skip loot if not even one unit of it fits into their cargo hold. false: they can choose such loot, cannot pull it in and stay beside it, as in the original. |
| `npc_loot_preference` | bool | true | - | true, false | server | NPCs collect only kinds of loot that loot_preference of their pilot allows. Commodities are limited to scan_for_cargo goods of their faction, if it has any. false: NPCs collect nothing, as in the original, because the original files write loot_preference in lower case and only upper case is recognised. |
| `ammo_per_barrel` | bool | true | - | true, false | server | Launchers with several barrels use one round per barrel, so they run empty faster. false: they use one round per shot, as in the original. |

## `[FLServer]`

Declared in [FLServerView.cpp](../../src/FLServer/FLServerView.cpp), [ServerConfigDlg.cpp](../../src/FLServer/ServerConfigDlg.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `log_timestamps` | bool | true | - | true, false | server | Each line of the FLServer console and log file starts with the local date and time. In the original, lines have neither. |
| `legal_notice_ids` | int | 61485 | string id | 0 to 65535 | server | Text of ServerResources.dll that FLServer shows as the legal notice in its configuration dialog. |

## `[Follow]`

Declared in [Ship.cpp](../../src/Game/Common/Objects/Ship.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `ring_radius` | float | 50 | m per ring | at least 0 | client and server | Distance between rings of followers around the leader. Each ring has four ships. Radius of ring n is n times this value. |

## `[Fonts]`

Declared in [TextRenderContext.cpp](../../src/Game/Common/Text/TextRenderContext.cpp), [FontQuality.h](../../src/include/Common/FontQuality.h).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `default_face` | text | Vibrocentric | - | any text, up to 31 characters | client | Font of the text styles 2, 3, 6, 7, 10, 11 and so on, unless fonts.ini sets them. Other styles that fonts.ini does not set use Arial Unicode MS. |
| `quality` | enum | antialiased | - | one of system, antialiased, cleartype | client | Smoothing of interface and text fonts. antialiased or cleartype: always this kind. system: font smoothing that is set in Windows. |

## `[Formation]`

Declared in [FormationBehavior.cpp](../../src/Game/Common/AI/Behaviors/FormationBehavior.cpp), [MatchThrottle2Idea.cpp](../../src/Game/Common/AI/Ideas/MatchThrottle2Idea.cpp), [SystemManagerFormationLeader.cpp](../../src/Game/Common/AI/SystemManagerFormationLeader.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `join_range` | float | 5000 | m | at least 0 | client and server | Maximum distance at which a ship can join the formation of its target. |
| `look_ahead` | float | 200 | m | at least 0 | client and server | Escorts steer towards a point this far ahead of their place in the formation. Their own radius is added. Applies outside cruise and in trade lanes. |
| `cruise_look_ahead` | float | 500 | m | at least 0 | client and server | Same as look_ahead, for escorts that cruise outside a trade lane. |
| `catch_up_range` | float | 500 | m | at least 0 | client and server | Formation members and followers farther than this from their leader catch up in cruise with catch_up_cruise_throttle. Closer ones match the speed of the leader. Trail orders use 1500. |
| `catch_up_cruise_throttle` | float | 1.2 | fraction of cruise speed | at least 0 | client and server | Cruise throttle of a formation member or follower that catches up, at most [AI] max_cruise_throttle. |
| `follower_min_cruise_throttle` | float | 0.8 | fraction of cruise speed | at least 0 | client and server | Lowest cruise throttle of a formation member or follower while its leader cruises. Applies only if it needs a throttle above 0.8 to match the speed of the leader. |
| `catch_up_thrusters_npc_only` | bool | true | - | true, false | client | Only NPCs use thrusters to catch up with their leader. false: formation and follow autopilot of the player ship uses them too. |
| `leader_waits_for_escorts` | bool | true | - | true, false | client and server | Leader slows down if escorts fall behind, and waits for them before it starts cruise. false: it can start cruise at any time and flies at the full speed of the slowest escort. |
| `leader_min_speed_fraction` | double | 0.5 | fraction | 0 to 1 | client and server | Minimum speed of a leader that waits for escorts, as a fraction of the speed of the slowest escort. Turn rate has the same minimum while all escorts point within about 11 degrees of its direction. |

## `[Gates]`

Declared in [GateLocks.cpp](../../src/Game/Content/SpaceSupport/GateLocks.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `player_gate_locks` | bool | true | - | true, false | server | Gates that are locked for one player (by a mission or the saved game) refuse the ship of this player. false: they let the ship through. Gates that are locked for all players stay locked. |

## `[Gauges]`

Declared in [HUD_Core.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Core.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `power_colour` | colour | 167, 161, 94, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Colour of the power gauge (energy). |
| `shield_colour` | colour | 62, 61, 181, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Colour of the shield gauge. |
| `hull_colour` | colour | 120, 42, 51, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Colour of the hull gauge. |
| `chip_half_height` | double | 0.00520833333 | screen heights | 0 to 1 | client | Half the height of one segment of the power, shield and hull gauges. |
| `chip_step` | double | 0.0106811523 | 4:3 screen widths | 0 to 1 | client | Distance from one gauge segment to the next. Each gauge has 16 segments. |
| `chip_fill` | double | 0.8 | steps | at least 0 | client | Width of a gauge segment as a part of chip_step. 1: no gap between segments. |
| `speed_text_max` | int | 99999 | m/s | any | client | Highest speed that is shown as a number. Above it the display shows dashes. Original: 999. |
| `cruise_speed_text_cap` | float | 99999 | m/s | at least 0 | client | Highest speed shown in cruise. Faster ships also show this value. Original: 300. |

## `[Goto]`

Declared in [GotoBehavior.cpp](../../src/Game/Common/AI/Behaviors/GotoBehavior.cpp), [DirectiveOps.cpp](../../src/Game/Common/AI/DirectiveOps.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `cruise_min_distance` | float | 1750 | m | at least 0 | client and server | Ships on their way to a destination (Go To, docking, autopilot) use cruise only if the destination is farther away than this. |
| `default_tether_near_range` | float | 200 | m | 0 to 500 | server | Near distance for Go To orders that name an object to stay near (tether) but no distances. Farther away from this object the ship slows down, and at 500 m it stops. Orders in mission files give their own distances. |

## `[Graphics]`

Declared in [ArchLod.cpp](../../src/Freelancer/Client/Common/Graphics/ArchLod.cpp), [MaterialLib.cpp](../../src/Freelancer/Client/Common/Graphics/MaterialLib.cpp), [EngineSettings.cpp](../../src/Freelancer/Client/Core/EngineSettings.cpp), [FrameTimer.cpp](../../src/Freelancer/Client/Core/FrameTimer.cpp), [RenderMgr.cpp](../../src/Freelancer/Client/Core/RenderMgr.cpp), [CharacterObject.cpp](../../src/Freelancer/Client/GameFlow/CharacterObject.cpp), [RTCSlider.cpp](../../src/Game/Common/Core/RTCSlider.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `lod_range_scale` | float | 15 | factor | at least 0 | client | Factor on the LODranges distances of ships, solars and equipment. Above 1, detailed models stay visible farther away. Original: 1. If the detail slider would raise the last range of a model from below 15,000 m to above it, its ranges end at 15,000 m. |
| `low_detail_texture_size` | int | 8192 | pixels | at least 0 | client | Maximum width and height of textures while high detail textures are switched off in Options. Larger textures are halved until they fit. 0: no limit. Original: 128. |
| `single_lod_draw_distance` | float | 1000000 | m | at least 0 | client | Draw distance of objects that have only one model (planets drawn as spheres, suns). Multiplayer advantage: planets and suns drawn farther away. |
| `texture_mag_filter` | enum | anisotropic | - | one of point, linear, anisotropic | client | Filter for textures seen from close up, unless a material sets its own. Graphics cards without anisotropic filtering use linear. Original: linear. |
| `texture_min_filter` | enum | anisotropic | - | one of point, linear, anisotropic | client | Filter for textures seen from far away, unless a material sets its own. Graphics cards without anisotropic filtering use linear. Original: linear. |
| `texture_mip_filter` | enum | linear | - | one of none, point, linear | client | Transition between the sizes of a texture (mipmaps) with growing distance. linear: smooth (trilinear filtering). point: visible steps. none: only the full size is used. Original: point. |
| `max_anisotropy` | int | 16 | - | 1 to 16 | client | Degree of anisotropic filtering, at most what the graphics card supports. It only has an effect if texture_mag_filter or texture_min_filter is anisotropic. Original: 1. |
| `adapter` | int | 0 | adapter number | at least 0 | client | Number of the monitor for full screen and borderless mode. 0: primary monitor, also used for an invalid number. In window mode Windows chooses the monitor. |
| `multisample_count` | int | 4 | samples per pixel | 0 to 16 | client | Anti-aliasing samples per pixel (2, 4, 8 or 16 on most graphics cards). 0 or 1: no anti-aliasing. Original: 0. If the graphics card does not offer the number, the game uses the next lower one and logs this. Takes effect when the display mode is set. |
| `vsync` | bool | true | - | true, false | client | Frames are shown in step with the refresh of the monitor. false: each frame is shown at once, which can cause tearing and allows more frames per second than the refresh rate. Takes effect when the display mode is set. |
| `frame_cap_sleep` | bool | false | - | true, false | client | true: game sleeps while it waits for the next frame of the frame-rate limit (max_fps), as in the original. false: it waits without sleeping, which keeps one processor core fully busy. |
| `gamma_min` | double | 0.75 | gamma | at least 0.1 | client | Brightness (gamma) at the lowest position of the gamma slider in Options. This slider adds 0 to 1. Works in full screen and in a window. Original: 1. |
| `character_detail_scale` | float | 15 | factor | at least 0.01 | client | Factor on the distances at which characters in bases and cutscenes change to simpler models or disappear. Above 1, detailed characters stay visible farther away. Original: 1. |
| `max_fps` | float | 200 | frames per second | at least 1 | client | Frame-rate limit in space, in bases and in cutscenes. In the original, bases and cutscenes are limited to 20 or 30 frames per second (fps_20_cap and fps_30_cap in rtcslider.ini). These two settings have no effect in the decomp. |

## `[Group]`

Declared in [FormationBehavior.cpp](../../src/Game/Common/AI/Behaviors/FormationBehavior.cpp), [FLChatServer.cpp](../../src/Game/Server/FLChatServer.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `formation_with_hostile_members` | bool | true | - | true, false | client | Players can join the formation of a group member even if the reputation makes this member hostile. false: they cannot, as in the original. |
| `max_members` | int | 8 | players | at least 1 | server | Maximum number of players in a group. |
| `block_invites_on_mission` | bool | true | - | true, false | server | Players on a group mission cannot be invited to a group or accept an invitation. false: both are possible, so a group can have members on different missions. |

## `[Hud]`

Declared in [KeyMap.cpp](../../src/Freelancer/Client/Interface/KeyMap.cpp), [Win3D.cpp](../../src/Freelancer/Client/Interface/Win3D.cpp), [HUDHazardWarning.cpp](../../src/Freelancer/Client/Space/HUD/HUDHazardWarning.cpp), [HUDTargetableObjectsOffScreen.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjectsOffScreen.cpp), [HUD_ContactList.cpp](../../src/Freelancer/Client/Space/HUD/HUD_ContactList.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `hide_key` | int | 0 | virtual-key code | 0 to 254 | client | Key that hides the HUD, or the whole interface on a base, as a Windows virtual-key code (123: F12). 0: no key. Second press also hides the cursor, third press shows everything again. Press it without Shift, Ctrl or Alt. If keymap.ini binds the same key, that binding has no effect. |
| `other_buttons_through_windows` | bool | false | - | true, false | client | true: only the left mouse button acts on HUD and menu windows. Other buttons act on the space view behind them, except while a window uses the mouse (a dragged slider, an open list). false: all buttons act on the windows. Multiplayer advantage (true): firing over a HUD window. |
| `jump_hole_voice` | bool | true | - | true, false | client | Ship's computer says "Anomaly detected" when the player discovers a jump hole. false: no voice, as in the original. |
| `offscreen_arrow_fade_distance` | float | 1500 | m | at least 0 | client | Beyond this distance the arrow of a contact outside the screen fades out; 1,000 m farther away it is gone. Arrow of the target does not fade. Loot has its own fixed distance. |
| `default_radar_range` | float | 2500 | m | at least 0 | client | Up to this distance a ship without a scanner has NPC ships in its contact list. With a scanner, the range of the scanner counts instead. If it is shorter than this value, it also limits other contacts and selection with the mouse. |
| `player_name_drop` | double | 0.004 | interface units | any | client | How far lower player names are drawn than other names in the contact list and target panel. |

## `[InfoCard]`

Declared in [NNHelp.cpp](../../src/Freelancer/Client/NeuroNet/NNHelp.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `base_commodities` | bool | true | - | true, false | client | Infocards in the information window and on the nav map list the commodities that a visited base sells and buys. |
| `base_equipment` | bool | true | - | true, false | client | Infocards in the information window and on the nav map list the equipment that a visited base sells. |
| `base_ships` | bool | true | - | true, false | client | Infocards in the information window and on the nav map list the ships that a visited base sells. |

## `[Interface]`

Declared in [MiscUtil.cpp](../../src/Freelancer/Client/Common/MiscUtil.cpp), [NavBar.cpp](../../src/Freelancer/Client/GameFlow/NavBar.cpp), [ButtonMontage.cpp](../../src/Freelancer/Client/Interface/Controls/ButtonMontage.cpp), [NNButtonControl.cpp](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp), [NNTextControl.cpp](../../src/Freelancer/Client/Interface/Controls/NNTextControl.cpp), [UIPulse.cpp](../../src/Freelancer/Client/Interface/Controls/UIPulse.cpp), [WireControls.cpp](../../src/Freelancer/Client/Interface/Controls/WireControls.cpp), [UITextMsgButton.cpp](../../src/Freelancer/Client/Interface/UIPage/UITextMsgButton.cpp), [NNMainButton.cpp](../../src/Freelancer/Client/NeuroNet/NNMainButton.cpp), [NNPause.cpp](../../src/Freelancer/Client/NeuroNet/NNPause.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `sector_letter_first` | bool | true | - | true, false | client | Sectors are written with the letter first ('Sector C4'). false: number first ('Sector 4C'), as in the original. |
| `base_bar_animation_time` | float | 0.3 | s | 0.001 to 60 | client | Duration of the animation in which buttons and service windows of the navigation bar on a base open and close. |
| `icon_texture_inset` | float | 0.00390625 | texture coordinates | at least 0 | client | Width of the edge that is cut off each side of a button icon. If it is half the size of the icon or more, the icon is mirrored. |
| `button_selected_colour` | colour | 255, 255, 0, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Colour of a selected 3D button, and of a button that lights up while it is pressed. Glow stays yellow. |
| `action_button_selected_colour` | colour | 255, 255, 0, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Like button_selected_colour, but for 3D buttons that are marked with action_button (in the INI file of the button or in the source code). Glow stays yellow. |
| `typing_sound` | bool | true | - | true, false | client | Typing sound plays while arrival captions and target names appear letter by letter. |
| `smooth_text_blink` | bool | true | - | true, false | client | Blinking text (such as highlighted menu buttons) changes its colour smoothly, like other highlighted controls. false: it switches between two colours every second, as in the original. |
| `hud_colour` | colour | 135, 195, 224, 192 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Colour of HUD frames, of steering arrows and of borders around tooltips and rollover texts. It also tints the target view. |
| `main_colour` | colour | 135, 195, 224, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Main colour of the interface: idle buttons and texts. Buttons under the mouse change between this colour and highlight_colour. |
| `highlight_colour` | colour | 245, 234, 82, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Highlight colour of the interface: selected entries and highlighted texts. Buttons under the mouse change between main_colour and this colour. |
| `disabled_colour` | colour | 128, 128, 128, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Colour of inactive parts of the interface, such as frames, locked options and manoeuvre buttons. Other inactive 3D buttons and some texts are always grey. |
| `wire_line_width` | float | 0.003 | screen units | at least 0 | client | Width of the lines around the windows of the interface. |
| `menu_button_text_colour` | colour | 135, 195, 224 | - | r, g, b, each 0 to 255 | client | Text colour of main menu buttons while the mouse is not over them. |
| `menu_button_disabled_text_colour` | colour | 128, 128, 128 | - | r, g, b, each 0 to 255 | client | Text colour of disabled main menu buttons. |
| `neuronet_bar_animation_time` | float | 0.3 | s | 0.001 to 60 | client | Duration of the animation in which buttons and windows of the button bar in space open and close. |
| `pause_menu_in_space_multiplayer` | bool | true | - | true, false | client | Pause menu can be opened in space in multiplayer. false: only on bases. |

## `[Inventory]`

Declared in [DealerEquipStats.cpp](../../src/Freelancer/Client/NeuroNet/Economy/DealerEquipStats.cpp), [NNInventory.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNInventory.cpp), [NNInventoryItemList.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNInventoryItemList.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `equipment_stats` | bool | true | - | true, false | client | Infocard of an item in the inventory and at dealers shows its values (damage, range, capacity and so on). false: no values. |
| `extra_equipment_stats` | bool | true | - | true, false | client | Infocards also show values of power plants, engines, scanners, tractor beams and armour. In the original they do not. This setting needs equipment_stats. Items with a non-breaking space in their name show n/a. Text is English in every language version. |
| `cargo_space_decimals` | bool | false | - | true, false | client | true: tooltip of the cargo bar shows free and total cargo space with decimals (12.5). false: whole units. |
| `class_in_item_name` | bool | true | - | true, false | client | Items in the inventory and at dealers show the class text of their hp_type (hardpoint_types.ini) in brackets after the name. |
| `mount_toggle` | bool | true | - | true, false | client | Items in the inventory have a button that mounts or unmounts them. false: no button. |

## `[JumpGate]`

Declared in [LaunchAction.cpp](../../src/Game/Common/Objects/LaunchAction.cpp), [SrvSolar.cpp](../../src/Game/Server/Space/SrvSolar.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `arrival_glide_per_second` | float | 2000 | m per s of jump-in time | at least 0 | client and server | How far behind the arrival point an arriving ship starts, for each second of the jump-in. It slows down on the way and stops at the arrival point. |
| `arrival_distance_behind` | float | 350 | m | at least 0 | server | Distance from a jump gate or jump hole at which arriving ships appear, on the side that the gate faces. In the original systems this is towards the centre of the system. Too small a value puts ships inside the gate. |
| `arrival_ring_radius` | double | 500 | m | at least 0 | server | Arriving ships appear at a random point of a ring around the axis of the jump gate or jump hole. This is the radius of the ring. 0: always the same point. |

## `[Launch]`

Declared in [LaunchBehavior.cpp](../../src/Game/Common/AI/Behaviors/LaunchBehavior.cpp), [LaunchAction.cpp](../../src/Game/Common/Objects/LaunchAction.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `exit_bay_throttle_scale` | float | 15 | m/s | at least 0.01 | client and server | Speed of a ship that flies out of a bay, if its launch path is not straight. |
| `berth_exit_throttle` | float | 0.5 | fraction of full throttle | 0 to 1 | client and server | Throttle of a ship at the end of its launch from a berth of a station. |
| `manual_launch` | bool | false | - | true, false | client and server | true: pilot controls the ship from the start, already inside the bay. false: autopilot flies it out. With true the launch counts as complete at once, so missions go on and the bay is free. Multiplayer advantage (true): control of the ship inside the bay. |
| `ring_exit_throttle` | float | 1 | fraction of full throttle | 0 to 1 | client and server | Throttle of a ship at the end of its launch from a docking ring. |

## `[LeadMarks]`

Declared in [HUDTargetableObjects.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjects.cpp), [HUDTargetableObjectsAlerts.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjectsAlerts.cpp), [HUDTargetableObjectsReticle.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjectsReticle.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `other_contacts` | enum | hostile | - | one of all, hostile, missiles_only | client | Contacts on screen that get a lead mark. hostile: hostile ships and all mines. all: every ship and object except missiles. missiles_only: no others. Missiles that follow the player always get one. Multiplayer advantage (all): marks on every ship. |
| `line_width` | float | 2 | pixels | 0 to 100 | client | Width of the two lines of a lead mark's cross. |
| `colour` | colour | 191, 29, 29, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Colour of lead marks. Their edges fade to transparent. |
| `selected_target` | enum | not_solars | - | one of always, not_solars, never | client | When the selected target gets a lead mark. always: every target. not_solars: ships, loot, missiles and mines, but not stations, planets and other solars. never: no target. |

## `[Lighting]`

Declared in [EngineLight.cpp](../../src/Freelancer/Client/Common/Graphics/EngineLight.cpp), [ObjectLighting.cpp](../../src/Freelancer/Client/Space/ObjectLighting.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `ambient_tint` | colour | 255, 255, 255 | - | r, g, b, each 0 to 255 | client | Tint of the ambient light in cutscenes, ship views of dealers, the jump tunnel, asteroid fields and the comm window. 255, 255, 255: unchanged. Lower values make the red, green or blue part darker. |
| `room_ambient_scale` | double | 1 | factor | 0 to 100 | client | Brightness of the ambient light on objects in the rooms of a base. 1: unchanged. |
| `object_light_count` | int | 10 | lights | 1 to 10 | client | Maximum number of lights on one object, at most what the graphics card supports (often 8). Lights with the longest range are used first, so the light of shots and explosions is dropped first. Original: 4. |

## `[Log]`

Declared in [EngineSettings.cpp](../../src/Freelancer/Client/Core/EngineSettings.cpp), [Main.cpp](../../src/Freelancer/Client/Core/Main.cpp), [LocationController.cpp](../../src/Freelancer/Client/GameFlow/LocationController.cpp), [UnknownNames.cpp](../../src/Game/Common/INI/UnknownNames.cpp), [EqObj.cpp](../../src/Game/Common/Objects/EqObj.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `stream_source_errors` | bool | true | - | true, false | client | Errors of the renderer when it sets a vertex buffer are written to FLSpew.txt. |
| `spew_log` | bool | true | - | true, false | client | Log FLSpew.txt is written into the local data folder of the user. false: no log file, and crash reports contain no log. |
| `spew_file` | text | FLSpew.txt | - | a file or folder name, no path, up to 63 characters | client | File name of the game's log in the local data folder of the user. |
| `spew_collapse_repeats` | bool | true | - | true, false | client | Repeated messages and repeated pairs of messages are summarised in FLSpew.txt and in the console window. Errors and fatal messages are always written in full. false: every message is written, as in the original. |
| `spew_timestamps` | bool | true | - | true, false | client | Each message in FLSpew.txt and in the console window starts with the local date and time, including milliseconds. false: no time, as in the original. |
| `spew_to_console` | bool | false | - | true, false | client | true: game opens a console window at the start and writes its log there too, even if spew_log is false. Closing this window ends the game. |
| `warn_missing_start_location` | bool | false | - | true, false | client | true: warning is logged when the local server gives no start room for a base, as in the original. In both cases the client uses the default room of the base. |
| `warn_unknown_ini_names` | bool | true | - | true, false | client and server | Warning is logged when a game data file has a section or key that the game does not know, usually a typing error in a mod. It names the file and the line. false: such lines are skipped without a message, as in the original. |
| `warn_internal_on_hardpoint` | bool | false | - | true, false | client and server | true: warning is logged when internal equipment is given a hardpoint, as in the original. In both cases the game ignores this hardpoint. |

## `[Loot]`

Declared in [SpaceSupport.cpp](../../src/Game/Content/SpaceSupport/SpaceSupport.cpp), [PlayerData.cpp](../../src/Game/Server/PlayerData.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `phantom_loot_excludes_nomads` | bool | true | - | true, false | server | NPC ships of the Nomads (fc_n_grp) drop no phantom loot. false: they drop it like other NPC ships. |
| `wreck_loot_once` | bool | true | - | true, false | server | Wrecks drop their cargo only once for each player. false: only the visit value of a wreck in the system file decides, so story wrecks can be looted again in later sessions. |

## `[MainMenu]`

Declared in [MenuNavState.cpp](../../src/Freelancer/Client/Interface/Pages/MenuNavState.cpp), [TypeSelect.cpp](../../src/Freelancer/Client/Interface/Pages/TypeSelect.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `show_single_player_buttons` | bool | true | - | true, false | client | Main menu shows NEW GAME and LOAD GAME. false: their places stay empty. |
| `show_multiplayer_button` | bool | true | - | true, false | client | Main menu shows MULTIPLAYER. false: its place stays empty. |
| `version_format_ids` | int | 1271 | string id | 0 to 1048575 | client | String ID of the version text in the main menu and server list. Text needs two %d, for the major and the minor version number. |
| `intro_bases` | int | 3 | bases | 0 to 99 | client | Number of scenes from which the main menu chooses one at random: Intro1_Base, Intro2_Base and so on in universe.ini. 0: all of them, up to the first missing number. |
| `new_intro_each_visit` | bool | true | - | true, false | client | Main menu shows a new random scene each time the player returns to it. false: always the scene from the start of the game, as in the original. |
| `show_online_notice` | bool | false | - | true, false | client | true: MULTIPLAYER shows a notice about online play until the player has accepted it once since the start of the game, as in the original. false: no notice. |
| `multiplayer_server_list` | enum | ask | - | one of ask, lan, internet | client | Server list that MULTIPLAYER opens. ask: player chooses LAN or INTERNET. lan or internet: this list opens without a question. |

## `[Market]`

Declared in [BaseMarket.cpp](../../src/Freelancer/Client/NeuroNet/Economy/BaseMarket.cpp), [NNCommodityByBase.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNCommodityByBase.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `max_good_price` | float | 9999999 | credits | at least 0 | client | Highest price of a good at a base. Higher prices are lowered to it, but not when the worth of the player is calculated. Keep the default in multiplayer, because the server checks purchases with the default value. |
| `default_stock` | int | 2130706432 | units | at least 0 | client | Stock of each good that a base sells. Buying lowers it until the player docks again. 0: bases sell none of these goods. |
| `stock_from_market_file` | bool | false | - | true, false | client | true: stock is the maximum stock in the market files. false: stock is default_stock. In both cases it is full again at each docking, and the server does not track it. |
| `base_price_list` | bool | true | - | true, false | client | Infocard and trade route window of a commodity list every visited base with its price and whether the base sells the commodity. false: both lists are empty. |
| `hidden_base_name_ids` | int list | 261159, 261166, 261160, 60225, 60223, 196842, 196690, 196764, 196765, 196799 | string id | up to 64 values, each 0 to 1048575 | client | Bases that are left out of the lists in the infocard and the trade route window of a commodity, by the string ID of their name. Up to 64 values. Bases without a name are always left out. |

## `[Mine]`

Declared in [Mine.cpp](../../src/Game/Common/Objects/Mine.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `inherit_angular_velocity` | bool | true | - | true, false | client and server, must match | Dropped mines rotate like the ship that dropped them. false: they do not rotate. |

## `[Missiles]`

Declared in [Projectile.cpp](../../src/Game/Common/Objects/Projectile.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `seeker_fov_check` | bool | true | - | true, false | server | Guided missiles lose their target when it leaves their seeker cone (seeker_fov_deg) or their range. false: only the range counts, so a missile turns back for a target behind it. |

## `[Missions]`

Declared in [MissionNNPath.cpp](../../src/Game/Content/Missions/MissionNNPath.cpp), [MissionScript.cpp](../../src/Game/Content/Missions/MissionScript.cpp), [PubSpace.cpp](../../src/Game/Server/Space/PubSpace.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `nav_path_target_margin` | float | 200 | m | at least 0 | server | Story missions show no path to their target when the player is closer to it than the target radius plus this distance. |
| `fail_on_friendly_fire` | bool | true | - | true, false | server | Story missions fail when the player attacks a friendly or neutral object, except objects that a mission allows. |
| `play_space_scripts` | bool | true | - | true, false | server | Mission cutscenes in space play, with camera movements, effects and sound. false: they do not play, but their mission actions still happen, such as temporary invulnerability and silent NPCs. |

## `[Mouse]`

Declared in [Mouse.cpp](../../src/Freelancer/Client/Common/Mouse.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `speed_min` | float | 0.25 | factor | at least 0 | client | Mouse speed at the lowest position of the mouse speed slider in Options. |
| `speed_span` | float | 1.75 | factor | at least 0 | client | How much the mouse speed rises from the lowest to the highest position of the mouse speed slider. Highest speed: speed_min + speed_span. |
| `cursor_speed` | double | 0.00125 | surface widths per count | at least 0 | client | Cursor movement for each step that the mouse reports, as a part of the screen width. Mouse speed from Options multiplies it. 0.00125: 1 pixel at a width of 800 pixels. |
| `hide_cursor_outside_window` | bool | true | - | true, false | client | In window mode only one cursor is visible: game cursor inside the window, Windows cursor outside. This stops flickering at the edges of the window. false: game cursor is also drawn outside, as in the original. |
| `touchpad_scrolling` | bool | false | - | true, false | client | true: scrolling also works with touchpads that the game does not detect otherwise. Mouse wheel works in both cases. |
| `confine_cursor` | bool | false | - | true, false | client | true: cursor stays inside the window while the game has focus. false: only in mouse flight. In exclusive full screen it always stays inside. |

## `[NavMap]`

Declared in [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp), [NNNavMapDraw.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMapDraw.cpp), [NNNavMapPanels.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMapPanels.cpp), [HUDTargetBase.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetBase.cpp), [Solar.cpp](../../src/Game/Common/Objects/Solar.cpp), [Universe.cpp](../../src/Game/Common/Universe/Universe.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `view_switch_time` | float | 0.4 | s | at least 0.001 | client | Duration of the change between the universe map and the system map. |
| `zoom_in_time` | float | 1.5 | s | at least 0.001 | client | Duration of the zoom into the system map after a click. |
| `zoom_out_time` | float | 1.5 | s | at least 0.001 | client | Duration of the zoom back to the whole system map. |
| `zoom_factor` | double | 8.6 | times | at least 0.001 | client | Magnification of the zoomed system map, with its objects and grid labels. |
| `zoomed_pan_limit` | float | 0.5 | map sizes | at least 0 | client | How far the zoomed system map can be moved from its centre, as a part of the map size. |
| `grid_letter_start_x` | float | -0.279 | screen units | any | client | x position of grid letter A below the system map. B to H follow to the right, grid_label_spacing apart. |
| `grid_number_start_y` | float | 0.252 | screen units | any | client | y position of grid number 1 to the left of the system map. 2 to 8 follow downwards, grid_label_spacing apart. |
| `grid_label_spacing` | float | 0.07 | screen units | any | client | Distance between two grid letters or two grid numbers. |
| `grid_letter_y` | float | -0.294 | screen units | any | client | y position of the row of grid letters below the system map. |
| `grid_number_x` | float | -0.309 | screen units | any | client | x position of the column of grid numbers to the left of the system map. |
| `grid_letter_min_x` | float | -0.31 | screen units | any | client | Left limit (x) for grid letters. Letters to the left of it are hidden when the map is moved or zoomed. |
| `grid_letter_max_x` | float | 0.23 | screen units | any | client | Right limit (x) for grid letters. Letters to the right of it are hidden when the map is moved or zoomed. |
| `grid_number_min_y` | float | -0.257 | screen units | any | client | Lower limit (y) for grid numbers. Numbers below it are hidden when the map is moved or zoomed. |
| `grid_number_max_y` | float | 0.274 | screen units | any | client | Upper limit (y) for grid numbers. Numbers above it are hidden when the map is moved or zoomed. |
| `pick_box_half_width` | float | 0.35 | screen units | at least 0 | client | Half the width of the area in which the nav map receives mouse clicks. Clicks outside it act on the space view behind. |
| `pick_box_half_height` | float | 0.33 | screen units | at least 0 | client | Half the height of the area in which the nav map receives mouse clicks. |
| `system_name_x` | float | -0.274 | screen units | any | client | x position of the system or universe name below the map. |
| `system_name_y` | float | -0.252 | screen units | any | client | y position of the system or universe name below the map. |
| `label_top_limit` | float | -0.198 | screen units | any | client | Upper limit for names of objects on the map. Names above it are moved a few pixels or left out. Enter y with the opposite sign: -0.198 means y = 0.198. |
| `label_bottom_limit` | float | 0.192 | screen units | any | client | Lower limit for names of objects on the map. Names below it are moved a few pixels or left out. Enter y with the opposite sign: 0.192 means y = -0.192. |
| `universe_map_stretch_x` | double | 1.175 | factor | any | client | Horizontal stretch of the background and the legend of the universe map. |
| `universe_map_stretch_y` | double | 1.5 | factor | any | client | Vertical stretch of the background and the legend of the universe map. |
| `universe_pos_scale` | float | 0.06666667 | per pos unit | any | client | Factor on the pos of a [system] in universe.ini. Result: its place on the universe map, as a part of universe_map_span. |
| `universe_map_span` | float | 200000 | map units | any | client | Width and height of the area of the universe map on which the systems are placed. universe_pos_scale gives the place inside it. |
| `universe_map_offset` | float | 100000 | map units | any | client | Moves the systems and the player marker on the universe map to the left and up by this amount. |
| `universe_map_lift` | float | 5000 | map units | any | client | Moves the systems and the player marker on the universe map down by this amount, in addition to universe_map_offset. |
| `universe_map_extent` | float | 112000 | map units | at least 1 | client | Half the width and height of the universe map. Systems beyond it are shown at its edge. |
| `universe_map_scale` | float | 1 | factor | at least 0.001 | client | Factor on the positions of systems on the universe map. |
| `jump_link_width` | float | 0.005 | screen units | at least 0 | client | Half the width of a jump connection on the universe map. Routes have their own fixed width. |
| `universe_star_size_min` | int | 3000 | map units | 0 to 2000000000 | client | Smallest size of a star on the universe map, without the change in size from universe_star_pulse. |
| `universe_star_size_range` | int | 2000 | map units | 0 to 65537 | client | Each star on the universe map is larger than universe_star_size_min by a random amount up to this. |
| `universe_star_pulse` | bool | true | - | true, false | client | Stars on the universe map grow and shrink, each at its own speed. false: they do not. |
| `universe_star_pulse_rate` | float | 0.01 | cycles per second | 0 to 10 | client | Speed at which stars on the universe map grow and shrink. For each star it is multiplied by a random number from 1 to 100. |
| `universe_star_highlight_moves` | bool | true | - | true, false | client | Flickering highlight moves to another random star of the universe map every 0.1 to 2.1 s. false: it stays where it starts. |
| `system_map_extent` | float | 112000 | map units | at least 1 | client | Half the width and height of the system map. Objects beyond it are shown at its edge. |
| `draw_trade_lanes` | bool | true | - | true, false | client | System map shows trade lanes as animated lines. |
| `trade_lane_frame_time` | float | 0.06666667 | s | at least 0 | client | Duration of one frame of the trade lane animation on the system map. |
| `player_marker_limit` | float | 112000 | map units | at least 0 | client | If the player is farther than this from the centre of the map, horizontally or vertically, the player marker becomes an arrow at the edge. |
| `group_position_poll_interval` | float | 1 | s | at least 1 | client | Multiplayer: time between two requests for positions of group members while the nav map is open. Original: 30. |
| `universe_star_tint` | enum | random | - | one of random, red, green, blue, cyan, magenta, yellow, grey | client | Colour of stars on the universe map. random: random colour for each star. red, green, blue, cyan, magenta, yellow or grey: this colour for all stars. |
| `filter_tooltip_ids` | int list | 1235, 1236, 1313, 1358, 1359, 967 | string id | 6 values, each 0 to 1048575 | client | String IDs of the tooltips of the filter buttons on the nav map. 6 values: physical, political, patrol paths, legend, mineable zones, known bases. |
| `jump_link_colour` | colour | 0, 64, 128, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Colour of a jump connection on the universe map along its middle. Towards its sides it changes to jump_link_edge_colour. |
| `jump_link_edge_colour` | colour | 0, 16, 32, 0 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Colour of a jump connection on the universe map at its sides. |
| `filter_title_ids` | int list | 1338, 1339, 1340, 1341, 1360, 1361, 1, 968 | string id | 8 values, each 0 to 1048575 | client | String IDs of the title of the nav map for each filter. 8 values: physical, political, patrol paths, missions, legend, mineable zones, infocard, known bases. |
| `sector_row_offset` | float | 2700 | nav map units | -10000000 to 10000000 | client | Correction for the sector number in texts (target info, nav map). It is added to the north-south position (z) of an object before its row is chosen. Drawn grid does not change. |
| `sector_start` | float | -99999 | nav map units | -10000000 to 10000000 | client | Position at which the first row and column end and the second ones start, for sector names in texts (target info, nav map). Drawn grid does not change. |
| `sector_size` | float | 33333 | nav map units | 1 to 10000000 | client | Width of a row and column for sector names in texts (target info, nav map). Rows and columns after the first start at sector_start, each this far from the last. |
| `tradelane_rings_start_known` | bool | true | - | true, false | client | Names of trade lane rings are known from the start, like those of suns. false: names are shown only after the player was near the ring. Multiplayer advantage: names of rings not yet visited. |
| `tradelane_rings_visited` | bool | false | - | true, false | client | true: trade lanes are on the nav map from the start. If the section of a ring has a visit line after next_ring, that line overrides this. Multiplayer advantage (true): trade lanes are on the map before the player has used them. |
| `star_forces_visit` | bool | true | - | true, false | client | Objects with a star line (suns) are on the nav map from the start, whatever their visit line says. false: visit line overrides this if it follows the star line. |

## `[Network]`

Declared in [Transport.cpp](../../src/Network/RemoteClient/Transport.cpp), [RemoteServerConnection.cpp](../../src/Network/RemoteServer/RemoteServerConnection.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `max_server_packet_size` | int | 102400 | bytes | 10240 to 16777216 | server | Maximum size of a packet that the server sends. Larger packets are not sent, for example for characters with very much cargo or very long visit lists. |
| `max_client_packet_size` | int | 10240 | bytes | 10240 to 16777216 | client | Maximum size of a packet that the client sends. Larger packets are not sent. |

## `[NPC]`

Declared in [AIFireControl.cpp](../../src/Game/Common/AI/AIFireControl.cpp), [BuzzBehavior.cpp](../../src/Game/Common/AI/Behaviors/BuzzBehavior.cpp), [FormationBehavior.cpp](../../src/Game/Common/AI/Behaviors/FormationBehavior.cpp), [TargetManager.cpp](../../src/Game/Common/AI/TargetManager.cpp), [EGun.cpp](../../src/Game/Common/Equipment/EGun.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `gun_burst_pauses` | bool | true | - | true, false | server | NPC guns pause between bursts (gun_fire_no_burst_interval_time of the pilot). false: they fire without pauses. |
| `gun_fire_cone_angle` | float | 3 | degrees | 0.001 to 180 | server | NPC guns and automatic turrets fire when their target is within this angle of the direction in which they point. |
| `buzz_target_types` | flags | fighter, freighter | - | any of fighter, freighter, gunboat, cruiser, transport, capital, mining, separated by commas, or an empty value | server | NPCs fly head-on attacks and close passes (buzz) only against targets of these ship types. Empty: against none. |
| `hostile_attitude` | float | -0.6 | attitude (-1 to 1) | -1 to 1 | client and server | Ships with this attitude or a lower one count as hostile when a ship chooses a formation leader. This also applies when a capital ship looks for hostile ships nearby. All other checks use -0.6. |
| `target_scan_range` | float | 5000 | m | at least 0 | server | Radius in which an NPC looks for hostile ships to attack. Ranges in attack_preference only have an effect inside it. |
| `player_enemy_clamp_min` | int | 2 | ships | at least 0 | server | If fewer enemies than this target a player, an NPC chooses this player before other targets. Act_PlayerEnemyClamp in a mission replaces the value until the end of the session. |
| `player_enemy_clamp_max` | int | 2 | ships | at least 0 | server | If more enemies than this target a player, an NPC chooses another target if there is one. Act_PlayerEnemyClamp in a mission replaces the value until the end of the session. |
| `player_enemy_clamp` | bool | true | - | true, false | server | NPCs use player_enemy_clamp_min and player_enemy_clamp_max when they choose a target. false: they choose among possible targets at random. |
| `player_matches_as_fighter_freighter` | bool | true | - | true, false | server | In attack_preference a player ship always counts as fighter or freighter. false: its real ship type counts. |
| `fire_only_when_aimed` | bool | true | - | true, false | server | NPCs fire a weapon only if the target is inside its fire cone (turrets: inside their turning range). false: they also fire weapons that do not point at the target. |

## `[NpcLife]`

Declared in [SystemInfo.cpp](../../src/Game/Content/Universe/SystemInfo.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `persist_distance_sp` | float | 2500 | m | at least 0 | server | Single player: NPCs within this distance of the player do not disappear. Farther away they disappear after a time, which gets shorter with distance. |
| `persist_distance_mp` | float | 6500 | m | at least 0 | server | Multiplayer: NPCs within this distance of a player do not disappear. Farther away they disappear after a time, which gets shorter with distance. Original: 2500. |
| `lane_end_persist_distance_sp` | float | 4000 | m | at least 0 | server | Single player: while the player is in a trade lane, NPCs within this distance of its exit ring do not disappear. |
| `lane_end_persist_distance_mp` | float | 4000 | m | at least 0 | server | Multiplayer: while a player is in a trade lane, NPCs within this distance of its exit ring do not disappear. |

## `[NpcNames]`

Declared in [NpcNames.cpp](../../src/Game/Content/NPCs/NpcNames.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `freighters_named_like_fighters` | bool | true | - | true, false | server | NPC freighters have names of pilots, like fighters. false: they have ship names like capital ships, if their faction has large_ship_names. |

## `[NpcReputation]`

Declared in [CombatReputation.cpp](../../src/Game/Content/NPCs/CombatReputation.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `ally_hostility_range` | float | 5000 | m | at least 0 | server | NPCs become hostile to ships that are hostile to their friends. This setting is the maximum distance between player and NPC, between NPC and friend, and between friend and enemy. At most 32 objects around a player are checked. |
| `ally_attitude` | float | 0.6 | attitude | -1 to 1 | server | NPCs count a ship as their friend for ally_hostility_range if their attitude towards this ship is at least this value. |
| `ally_hostility_immune_attitude` | float | 1 | attitude | -1 to 2 | server | NPCs do not become hostile to a ship through ally_hostility_range if their attitude towards this ship is at least this value. Above 1: no exception. |
| `friendly_fire_attitude` | float | 1 | attitude | -1 to 2 | server | Damaged ships and bases do not become hostile to an attacker if their attitude towards the attacker is at least this value. Above 1: no exception. |

## `[NpcSpawn]`

Declared in [SpacePop.cpp](../../src/Game/Content/SpaceSupport/SpacePop.cpp), [SpawnPlacement.cpp](../../src/Game/Content/SpaceSupport/SpawnPlacement.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `exclusion_spheres` | bool | true | - | true, false | server | NPCs do not appear close to players, missions and random missions (exclusion spheres). false: they can appear there too. |
| `arrival_radius_min` | double | 100 | m | at least 0 | server | When a player arrives (launch, jump, end of a trade lane), cruising formations appear at least this far away. |
| `arrival_radius_max` | double | 1875 | m | at least 0 | server | When a player arrives (launch, jump, end of a trade lane), cruising formations appear at most this far away. Values below arrival_radius_min count as equal to it. |
| `spawn_radius` | double | 2500 | m | at least 0 | server | Distance from the player (plus up to 50 m) at which cruising and buzzing formations appear (arrival = cruise or buzz in encounter files). They never appear closer. When a player arrives, arrival_radius_min and arrival_radius_max apply to cruising formations instead. |
| `other_player_exclusion_radius` | float | 2500 | m | at least 0 | server | Cruising, buzzing and launching formations do not appear within this distance of other players. |
| `patrol_path_step` | float | 200 | m | at least 0 | server | 15 positions along a patrol path, starting near the player, are checked for a free place where a patrol can appear. This is the distance between two of them. |
| `patrol_path_min_distance` | float | 2500 | m | at least 0 | server | Smallest distance from the player at which a patrol appears on its patrol path. When a player arrives (launch, jump, end of a trade lane), it is 200 m instead. Keep it below 14 times patrol_path_step, because no checked position is farther away. |
| `tradelane_arrival_offset` | float | 3750 | m | any | server | Formations in a trade lane appear this far along the lane from the ring where they enter it. In zones ahead of the player they appear at the ring. |
| `tradelane_entry_min_distance` | int | 5000 | m | at least 0 | server | Formations enter a trade lane only at rings farther than this from the player. |
| `cruise_band_height` | float | 500 | m | at least 0 | server | Cruising formations appear and fly at most half this height above or below the player. |
| `cruise_destination_radius` | float | 2000 | m | at least 0 | server | Largest horizontal distance from the player to the point that a new cruising formation flies to. |
| `spawn_height_band` | bool | true | - | true, false | server | Cruising and buzzing formations appear at about the height of the player. false: at any height. |
| `destination_near_player` | bool | true | - | true, false | server | Cruising and buzzing formations fly to a point near the player. false: they fly to a point near the place where they appear. |

## `[Paths]`

Declared in [CmnMisc.cpp](../../src/Game/Common/Core/CmnMisc.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `user_folder` | text | Freelancer | - | a file or folder name, no path, up to 63 characters | client and server | Name of the folder for files of the game. It is created in the local application data (FLSpew.txt) and in documents_folder (saves, accounts, PerfOptions.ini, key map). |
| `documents_folder` | text | My Games | - | a file or folder name, no path, up to 63 characters | client and server | Folder in Documents that contains user_folder. It is created if missing. |
| `screenshot_folder` | text | FreelancerShots | - | a file or folder name, no path, up to 31 characters | client | Folder for screenshots below screenshot_root. It is created if missing. |
| `screenshot_root` | enum | auto | - | one of auto, pictures, game | client | Where screenshot_folder is. auto: decided by folders_beside_game. pictures: Pictures folder of the user. game: folder above EXE. Saves and settings are not affected. |
| `folders_beside_game` | bool | false | - | true, false | client and server | true: saves, accounts, settings and screenshots (with screenshot_root = auto) go into the folder above EXE instead of Documents and Pictures. This folder must be writable. FLSpew.txt stays in the local application data. |

## `[PatrolPath]`

Declared in [PatrolPath.cpp](../../src/Game/Content/Encounters/PatrolPath.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `dock_object_distance` | float | 5000 | m | at least 0 | server | NPCs on a patrol path can dock at rings, gates, stations, jump holes and other dockable objects within this distance of a point of the path. |

## `[Physics]`

Declared in [PhysicalSystem.cpp](../../src/Game/Common/Physics/PhysicalSystem.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `collision_tolerance` | float | 0.01 | m | 0.0001 to 1 | client and server, must match | Base distance for collisions in the physics simulation. Thresholds for contact, friction and impact are calculated from it. |
| `slow_motion_extra_damping` | bool | true | - | true, false | client and server, must match | Slow objects (ships, loot, planets) are slowed down additionally, so they come to rest. false: planets keep turning, as in Freelancer: HD Edition. Original clients and servers always slow them down. |

## `[Player]`

Declared in [PlayerStartStates.h](../../src/include/Common/PlayerStartStates.h).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `auto_level` | bool | true | - | true, false | client | Auto-level is on when the game starts. |
| `level_camera` | bool | true | - | true, false | client | Level camera is on when the game starts. |

## `[PlayerInfo]`

Declared in [NNPlayerInfo.cpp](../../src/Freelancer/Client/NeuroNet/NNPlayerInfo.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `always_listed_factions` | text | li_p_grp | - | names separated by commas, up to 255 characters | client | Factions that the reputation screen lists from the start (nicknames of at most 15 characters, separated by commas). They are stored in the save as visited. |

## `[Plugins]`

Declared in [PluginHost.cpp](../../src/Game/Common/Core/PluginHost.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `game` | text | console | - | names separated by commas, up to 255 characters | client and server | Plugins of the game and its single player server, in load order. Empty: none, as in the original. Plugin N consists of N_client.dll, N_server.dll or both in the folder of freelancer.exe. console is the single player console. |
| `server` | text | flhook | - | names separated by commas, up to 255 characters | server | Plugins of FLServer, separated by commas, in load order. Empty: none, as in the original. Plugin N is the file N_server.dll in the folder of FLServer.exe. flhook is FLHook. |

## `[PopUpDialog]`

Declared in [NNMissionMessage.cpp](../../src/Freelancer/Client/NeuroNet/Missions/NNMissionMessage.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `pause_in_space` | bool | true | - | true, false | client | Mission pop-up dialog in space pauses the game until it closes. |
| `lock_controls` | bool | true | - | true, false | client | Mission pop-up dialog blocks flight controls until a button closes it. |

## `[RandomMission]`

Declared in [RandomMission.cpp](../../src/Game/Content/RandomMissions/RandomMission.cpp), [RandomMissionDB.cpp](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp), [RandomMissionFilters.cpp](../../src/Game/Content/RandomMissions/RandomMissionFilters.cpp), [RandomMissionMachine.cpp](../../src/Game/Content/RandomMissions/RandomMissionMachine.cpp), [RandomMissionVignette.cpp](../../src/Game/Content/RandomMissions/RandomMissionVignette.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `zone_range_scale` | float | 300 | m per range unit | at least 1 | server | Length of one range unit in the search for target zones of a random mission. Search starts at the base and follows trade lanes and jumps. Its range is 90 units, in multiplayer plus 30 for each other player in the system, at most 300. |
| `excluded_enemy_groups` | text | fc_n_grp | - | names separated by commas, up to 511 characters | server | Factions that are never the enemy of a random mission (nicknames separated by commas). |
| `mp_even_difficulty` | bool | false | - | true, false | server | true: in multiplayer every difficulty between the minimum and the maximum of the base (mbases.ini) is equally likely. false: easy missions are more likely, but two of three missions can be harder than the maximum. |
| `max_difficulty` | float | 100 | difficulty | at least 0 | server | Highest difficulty of random missions. Higher values in rank_diff, in misn lines of mbases.ini and in chosen missions are lowered to it. Offers and extra loot above it are left out, and so are offers above the last line of Diff2Money.ini. |
| `formation_size_weights_sp` | int list | 0, 0, 3, 9, 6, 2, 1, 1, 1 | weight per ship count | up to 32 values, each 0 to 1000000 | server | Weights of formation sizes in single player: 0, 1, 2 and more ships in this order. Higher weights make a size more frequent. Larger formations than the list covers are not used. npcranktodiff.ini also limits sizes by rank. |
| `formation_size_weights_mp` | int list | 0, 0, 2, 3, 9, 6, 4, 2, 1 | weight per ship count | up to 32 values, each 0 to 1000000 | server | Weights of formation sizes in multiplayer: 0, 1, 2 and more ships in this order. Higher weights make a size more frequent. Larger formations than the list covers are not used. npcranktodiff.ini also limits sizes by rank. |
| `assassinate_target_distance` | float | 6000 | m | at least 500 | server | Largest distance from the objective at which target ships of an assassination mission appear. Smallest distance is 500 m less. |
| `npc_ship_class` | text | class_fighter | - | any text, up to 63 characters | server | NPC ship class (npcships.ini) for ships of random missions. These ships need levels in npcranktodiff.ini. |
| `return_to_battle_time_sp` | float | 30 | s | at least 2 | server | Single player: time to return to the combat area of a random mission before it fails. |
| `return_to_battle_time_mp` | float | 45 | s | at least 2 | server | Multiplayer: time to return to the combat area of a random mission before it fails. |
| `wave_spawn_distance` | float | 2625 | m | at least 0 | server | Each wave after the first appears at a free place. Search for this place starts at this distance from the planned position of the wave. |
| `npc_leash_range` | float | 2000 | m | at least 0 | server | NPCs of a random mission stay within this distance of the place where their group appears or of the main battle. They attack ships within twice this distance. |
| `npc_weapons_vs_fighters` | flags | GUNS | - | any of GUNS, GUIDED, UNGUIDED, TORPEDO, separated by commas, or an empty value | server | Weapons that NPCs of a random mission use against fighters. Against all other targets they use every type. |
| `ship_spawn_range` | float | 2500 | m | at least 0 | server | Ships of a random mission appear when the player comes within this distance of a preliminary encounter or the main battle. |
| `solar_spawn_range` | float | 7500 | m | at least 0 | server | Structures of a random mission appear when the player comes within this distance of the main battle. |
| `combat_area_radius` | float | 3500 | m | at least 0 | server | Radius of the combat area of a random mission. On the way to the main battle it is 6,000 m larger. Keep it above combat_area_margin. |
| `combat_area_margin` | float | 250 | m | at least 0 | server | Player has left the combat area when this far outside its edge, and has returned when this far inside it. |
| `return_to_battle_tick` | float | 5 | s | at least 0.1 | server | Time between two updates of the countdown for returning to the combat area of a random mission. |

## `[Rank]`

Declared in [ContentPlayerStateLoad.cpp](../../src/Game/Content/Core/ContentPlayerStateLoad.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `max_level` | int | 40 | level | at least 1 | server | Highest rank of a player. Higher ranks in ptough_graph_pt lines ([PlayerToughnessScale]) count as this one. |
| `from_worth` | bool | true | - | true, false | server | Rank and money for the next rank follow the worth of the player. false: both stay as they are once the worth reaches the first ptough_graph_pt line. |

## `[Repair]`

Declared in [NNRepair.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNRepair.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `hull_cost_from_ship_price` | bool | false | - | true, false | client | true: price of a hull repair depends on the price of the ship: damage times ship_repair_cost times the price of the first good for the ship (normally its hull). false, or without such a good: hit points of the hull replace the price. Multiplayer advantage: different repair price, because only the client calculates it. |
| `equipment_cost_fraction` | float | 0.3 | fraction of the price | at least 0 | client | Repair price of equipment: market price times this value times the damaged part (0 to 1) times the number of items. |
| `list_unnamed_equipment` | bool | false | - | true, false | client | true: repair list also shows damaged equipment without ids_name, with an empty name. |

## `[Reputation]`

Declared in [Reputation.cpp](../../src/Game/Common/Reputation/Reputation.cpp), [Vibe.cpp](../../src/Game/Common/Reputation/Vibe.cpp), [CombatReputation.cpp](../../src/Game/Content/NPCs/CombatReputation.cpp), [FactionFeelings.cpp](../../src/Game/Content/NPCs/FactionFeelings.cpp), [FactionProps.cpp](../../src/Game/Content/NPCs/FactionProps.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `story_factions` | text | fc_ln_grp,fc_kn_grp,fc_rn_grp,fc_n_grp,fc_or_grp,fc_f_grp,fc_q_grp,fc_ouk_grp,fc_uk_grp | - | names separated by commas, up to 511 characters | client and server | Factions that the reputation screen does not show and that cannot become the affiliation of a player (nicknames separated by commas). |
| `affiliation_join_feeling` | float | 0.9 | feeling (-1 to 1) | -1 to 1 | client and server | Factions with a reputation above this value can become the affiliation of the player, if the reputation with the current affiliation is 0.65 or lower. Of several factions, the one with the highest reputation is chosen. Story factions are excluded. Keep the value above 0.65. |
| `depot_destroyed_change` | float | -0.1 | reputation | -2 to 2 | server | Change of the reputation with the owner of a depot and its friends when a player destroys one of its cargo pods. |
| `friendly_threshold` | float | 0.2 | reputation | -1 to 1 | server | From this reputation upwards a faction counts as friendly to another faction or to a player. Used for job offers, for the choice of factions in encounters, and for attacks in random encounters and on trade lanes. |
| `hostile_threshold` | float | -0.2 | reputation | -1 to 1 | server | From this reputation downwards a faction counts as hostile to another faction or to a player. Used in the same places as friendly_threshold. Between the two values it is neutral. Keep it below friendly_threshold. |
| `max_reputation` | double | 0.9 | reputation | 0 to 1 | server | Kills, damage, bribes, mission rewards and their effect on other factions (empathy) cannot raise a reputation above this value or lower it below its negative. Reputation that is set directly is not limited. |

## `[Saves]`

Declared in [PlayerData.cpp](../../src/Game/Server/PlayerData.cpp), [SaveGame.cpp](../../src/Game/Server/SaveGame.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `reuse_restart_file` | bool | false | - | true, false | server | true: single player loads an existing Restart.fl at login, as in the original. false: Restart.fl is created anew from the new-game template at every login. |
| `restart_file_name` | text | Restart | - | a file or folder name, no path, up to 63 characters | server | Name (without .fl) of the save that a new single player game starts from. There is one in each account folder. Game does not offer it for deletion. After a change of the name, the old file counts as an ordinary save. |
| `encrypt_saves` | bool | false | - | true, false | server | true: character files (saves, Restart.fl, multiplayer characters) are encrypted (FLS1), as in the original. false: they are plain text. Both kinds can be loaded. |

## `[Scanner]`

Declared in [EScanner.cpp](../../src/Game/Common/Equipment/EScanner.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `always_scan` | bool | false | - | true, false | client and server | true: scanners of all ships look for contacts all the time, also those of NPCs. NPCs then notice missiles and use countermeasures. This costs processing time for each ship. |

## `[Screenshots]`

Declared in [MainCommandHandler.cpp](../../src/Freelancer/Client/Core/MainCommandHandler.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `format` | enum | png | - | one of bmp, png, jpg | client | File format of screenshots: bmp, png or jpg. Original: bmp. |
| `name_with_place` | bool | false | - | true, false | client | true: file name of a screenshot also contains the ship, the base and the system (screen12 - Patriot - Manhattan - New York). false: only screen12. |

## `[Server]`

Declared in [PlayerData.cpp](../../src/Game/Server/PlayerData.cpp), [StarSystem.cpp](../../src/Game/Server/Space/StarSystem.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `max_distance_from_origin` | double | 750000 | m | at least 0 | server | Multiplayer: server destroys a player ship farther than this from the centre of the system. |
| `object_update_radius` | float | 10000 | m | at least 0 | server | Server updates stations and other solars (guns, fuses, timers) within this distance of a player. Solars with docking and NPC ships are updated at any distance. At most 2,048 solars per system are updated, so a very large radius in a crowded system can leave some out. |
| `preload_systems` | bool | true | - | true, false | server | Server loads all systems when it starts. Errors in their files are then logged at once, and there is no pause when the first player enters a system. false: systems are loaded when their first player enters, as in the original. |

## `[ServerList]`

Declared in [Main.cpp](../../src/Freelancer/Client/Core/Main.cpp), [PageServerSelect.cpp](../../src/Freelancer/Client/Interface/Pages/PageServerSelect.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `direct_servers` | text | 127.0.0.1:2302 | - | names separated by commas, up to 511 characters | client | Servers that the client always asks when the server list opens, in addition to the list server and the local network. Entries are host:port, separated by commas. Original: empty. Command line switch -s adds one server. |
| `version_filter_starts_on` | bool | false | - | true, false | client | true: server list first shows only servers with the version of the client. Players can change this in the filter dialog. |

## `[ShipDealer]`

Declared in [NNDealer.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNDealer.cpp), [NNShipTrader.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNShipTrader.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `classes_left_on_old_ship` | flags | engine, scanner, tractor, power | - | any of commodity, power, engine, shield_generator, thruster, gun, mine_dropper, countermeasure_dropper, scanner, light, tractor, attached_fx, internal_fx, repair_droid, repair_kit, shield_battery, cloaking_device, munition, mine, countermeasure, armor, separated by commas, or an empty value | client | Equipment classes that stay on the old ship when the player buys a new one. All other equipment moves to a free hardpoint of the new ship, or into its hold if there is none. |
| `preview_spin_yaw` | float | 0 | degrees per second | any | client | Speed at which the ship in the view of the ship dealer turns about its vertical axis. 0: it does not turn. |
| `preview_spin_pitch` | float | 0 | degrees per second | any | client | Speed at which the ship in the view of the ship dealer turns about its side axis. 0: it does not turn. |
| `preview_spin_roll` | float | 0 | degrees per second | any | client | Speed at which the ship in the view of the ship dealer turns about its long axis. 0: it does not turn. |
| `preview_yaw` | float | 162.581 | degrees | any | client | Angle by which a selected ship in the view of the ship dealer is turned about its vertical axis. |
| `preview_pitch` | float | -71.6442 | degrees | any | client | Angle by which a selected ship in the view of the ship dealer is turned about its side axis. |
| `preview_roll` | float | 0 | degrees | any | client | Angle by which a selected ship in the view of the ship dealer is turned about its long axis. |

## `[ShipPreview]`

Declared in [ShipViewControl.cpp](../../src/Freelancer/Client/Interface/Controls/ShipViewControl.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `fixed_camera_distance` | bool | true | - | true, false | client | Ship previews (ship dealer, ship trader, inventory) show all ships from the same distance, so their sizes can be compared. false: each ship fills the preview. |
| `camera_distance` | float | 14 | m | at least 0 | client | Ship size that fills the preview with fixed_camera_distance, as a radius. Larger values move the camera away, so ships look smaller. |
| `zoom_speed` | float | 3 | m per wheel notch | at least 0 | client | Distance that the camera of ship previews (dealers, inventory) moves for each step of the mouse wheel. 0: mouse wheel has no effect, as in the original. |
| `zoom_inverse` | bool | false | - | true, false | client | true: mouse wheel works in the opposite direction in ship previews. |
| `zoom_min_distance` | float | 0 | m | any | client | Smallest zoom distance from the centre of the ship in ship previews. With negative values the camera can pass through the ship. |
| `zoom_max_distance` | float | 100 | m | any | client | Largest zoom distance from the centre of the ship in ship previews. |

## `[Sound]`

Declared in [EngineSettings.cpp](../../src/Freelancer/Client/Core/EngineSettings.cpp), [NNPreferencesOptions.cpp](../../src/Freelancer/Client/NeuroNet/NNPreferencesOptions.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `inactive_volume` | float | 0 | - | 0 to 1 | client | Volume while another window has focus. 0: no sound. 0.5: half the signal level. 1: normal volume. mute_when_inactive is then ignored. |
| `mute_when_inactive` | bool | true | - | true, false | client | Only used if inactive_volume is missing. true: no sound while another window has focus. false: normal volume. |
| `load_sound_effects` | bool | true | - | true, false | client | Sound effects, voices and interface sounds are loaded. false: none of them, only music plays. |
| `interface_volume_follows_sfx` | bool | true | - | true, false | client | Slider for sound effects also changes interface volume. false: interface volume stays as set in PerfOptions.ini. |
| `ambience_volume_follows_music` | bool | true | - | true, false | client | Slider for music also changes ambience volume. false: ambience volume stays as set in PerfOptions.ini. |
| `sound_elements_min` | int | 32 | sounds | 8 to 128 | client | Lowest value of the slider for total sound elements. At least 8 and at most 128 sounds can play at once. Original: 8. |
| `sound_elements_max` | int | 120 | sounds | 8 to 128 | client | Highest value of the slider for total sound elements. At least 8 and at most 128 sounds can play at once. Original: 32. |

## `[Space]`

Declared in [SceneObjDraw.cpp](../../src/Freelancer/Client/Space/SceneObjDraw.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `default_draw_range` | float | 40000 | m | at least 0 | client | Distance up to which ships and small solars are drawn in systems without space_farclip. Original: 20000. Multiplayer advantage: ships drawn farther away. |
| `object_query_range` | float | 150000 | m | at least 0 | client | Small solars are drawn only within this distance of the camera. Ships, projectiles, loot and debris do not depend on it. Original: 10000. |
| `distant_far_plane` | float | 250000 | m | at least 1000 | client | Distance up to which distant solars, the star sphere, asteroid bands and nebulae from outside are drawn. Detail level of distant solars also depends on it. Other objects depend on the far clip of the system. Multiplayer advantage: these are drawn farther away. |
| `clamp_field_far_plane` | bool | true | - | true, false | client | Inside a nebula, objects are drawn at most as far as elsewhere in the system. false: they are drawn up to the end of the fog, which can be farther. Multiplayer advantage with false: farther view inside nebulae. |

## `[SpaceDust]`

Declared in [SpaceDust.cpp](../../src/Freelancer/Client/Space/Environment/SpaceDust.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `system_dust` | int | 80 | amount | 0 to 500 | client | Amount of space dust in a system at the highest dust detail. 500 is the full strength of the effect. At lower detail the amount moves towards system_dust_low_detail. |
| `system_dust_low_detail` | int | 30 | amount | 0 to 500 | client | Amount of space dust in a system at the lowest dust detail. |

## `[SpacePop]`

Declared in [ZonePopulation.cpp](../../src/Game/Content/Encounters/ZonePopulation.cpp), [SpacePop.cpp](../../src/Game/Content/SpaceSupport/SpacePop.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `random_encounters` | bool | true | - | true, false | server | Random encounters appear in the zones around a player. false: only formations whose number has a star in the encounter file appear. Existing ships stay. |
| `density_radius_sp` | float | 3750 | m | at least 0 | server | Single player: NPC ships within this distance of the player count for the density of a zone. Ships ahead of the player count up to 3,750 m even with a smaller value. Limits of density_restriction use the same distance, also in multiplayer. |
| `density_radius_mp` | float | 9200 | m | at least 0 | server | Multiplayer: NPC ships within this distance of a player count for the density of a zone. When a player arrives, they also reduce the number of new NPCs. |
| `heartbeat_interval` | float | 3 | s | at least 0.1 | server | Time between two checks for new NPCs. Shorter times create more of them, because the chance for each check stays the same. |
| `near_zone_distance` | float | 2000 | m | at least 0 | server | Zones with population_additive create their encounters within this distance of a player or of the point behind the end of a trade lane. At most 20 such zones count. |
| `lane_end_populate_distance` | float | 1200 | m | any | server | When a player enters a trade lane, NPCs are created around a point this far behind the last ring of the lane. |

## `[Startup]`

Declared in [EngineInit.cpp](../../src/Freelancer/Client/Core/EngineInit.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `play_movies` | bool | false | - | true, false | client | true: intro videos play at start, as in the original. They are the movie_file lines of [Startup] in freelancer.ini. |

## `[StatusPanel]`

Declared in [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `refresh_interval` | float | 0.1 | s | at least 0 | client | Time between two updates of the weapon list and the states in the panel. 0: every frame. Original: 1. |
| `animation_time` | float | 0.3 | s | at least 0 | client | Duration of each step of the opening and closing animation of the panel. |
| `nanobot_count_max` | int | 999 | count | at least 0 | client | Highest number of nanobots shown. Larger numbers are shown as this one. |
| `battery_count_max` | int | 999 | count | at least 0 | client | Highest number of shield batteries shown. Larger numbers are shown as this one. |
| `nanobot_button_clickable` | bool | true | - | true, false | client | Clicking the nanobot icon uses nanobots. false: only the key does. |
| `battery_button_clickable` | bool | true | - | true, false | client | Clicking the shield battery icon uses shield batteries. false: only the key does. |
| `show_nanobot_count` | bool | true | - | true, false | client | Panel shows the number of nanobots. |
| `show_battery_count` | bool | true | - | true, false | client | Panel shows the number of shield batteries. |
| `show_nanobot_icon` | bool | true | - | true, false | client | Panel shows the nanobot icon. |
| `show_battery_icon` | bool | true | - | true, false | client | Panel shows the shield battery icon. |
| `special_mode_captions` | bool | true | - | true, false | client | Panel shows a text in mouse flight, turret view and rear view, with a key hint below it. false: no such text. Texts for docking and trade lanes are always shown. |
| `show_weapon_groups` | bool | true | - | true, false | client | Panel shows the number of its weapon group to the left of each weapon. Yellow: weapon is in the active group. Grey: last used group that contains the weapon. Original: no number. |

## `[Steering]`

Declared in [Steering.cpp](../../src/Game/Common/Equipment/Steering.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `nudge_change_threshold` | float | 0.0001 | fraction of the full nudge | at least 0 | client and server | Small steering engines (nudge engines) of a ship change their thrust only if the change is larger than this on at least one axis. |

## `[SteeringArrows]`

Declared in [HUD.cpp](../../src/Freelancer/Client/Space/HUD/HUD.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `clamp_length` | bool | true | - | true, false | client | Steering arrows of mouse flight end at max_length. false: they reach up to the cursor, with more arrows the farther away it is. |
| `max_length` | float | 1 | steering ranges | 0 to 100 | client | Largest length of the row of steering arrows in mouse flight. 1 is the range of the steering circle. |
| `spacing` | float | 0.15 | steering ranges | 0.01 to 10 | client | Distance from the centre to the first steering arrow, and from one arrow to the next. |
| `size_per_length` | float | 0.5 | scale per steering range | 0 to 100 | client | How much larger steering arrows get with their distance from the centre. Size is distance times this value plus 0.1. |

## `[Story]`

Declared in [Story.cpp](../../src/Game/Content/Missions/Story.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `next_mission_worth` | int list | 3500, 5200, 7000, 10000, 16000, 0, 36000, 30000, 0, 0, 0, 0, 0 | credits | 13 values, each 0 to 100000000 | server | Net worth that the player must gain after each of the 13 missions before the story continues. Only the values for missions 1 to 5, 7 and 8 are used. 0: story continues at once, also when a save between two missions is loaded. |
| `ship_purchase_sets_reputation` | bool | true | - | true, false | server | First ship purchase between mission 4 and mission 7 (story chapters 15 to 22) sets the reputation with ship_purchase_reputation_group to ship_purchase_reputation. false: purchases do not change it. Start of mission 7 (chapter 23) always sets it. |
| `ship_purchase_reputation_group` | text | gd_bh_grp | - | any text, up to 63 characters | server | Faction for ship_purchase_sets_reputation and for the change at the start of mission 7. Unknown nicknames have no effect. |
| `ship_purchase_reputation` | float | -0.2 | feeling | -1 to 1 | server | Reputation that the player then has with ship_purchase_reputation_group. |

## `[Sun]`

Declared in [StarSphere.cpp](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `flare_scale` | double | 1 | factor | at least 0 | client | Size of the lens flare of a sun. Nebulae, asteroid fields and trade lanes that hide the sun lower it by up to 1. With values above 1 a part of the flare therefore stays visible. |
| `flare_alpha` | float | 1 | factor | at least 0 | client | Opacity of the spots of a lens flare while the sun is away from the centre of the screen. Near the centre they fade out. |
| `hidden_in_tradelane` | bool | true | - | true, false | client | Sun fades out (glow, rays and lens flare) while the player is in a trade lane. |
| `hidden_by_nebula` | bool | true | - | true, false | client | Sun fades out (glow, rays and lens flare) when a nebula is in front of it, and is not visible from deep inside a nebula. |
| `hidden_by_asteroid_field` | bool | true | - | true, false | client | Sun fades out (glow, rays and lens flare) when an asteroid field is in front of it. |

## `[TargetBracket]`

Declared in [HUDTargetableObjectsReticle.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjectsReticle.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `select_pulse_time` | float | 0.3 | s | 0 to 10 | client | Duration of the target bracket animation after a target change. 0: bracket appears at once and without its sound. |
| `range_metres_limit` | int | 2000 | m | at least 0 | client | Range under the target bracket is shown in metres up to this distance, and in kilometres above it. |
| `show_top_right_corner` | bool | true | - | true, false | client | Top right corner of the target bracket is shown. |
| `show_bottom_left_corner` | bool | true | - | true, false | client | Bottom left corner of the target bracket is shown. |
| `show_top_left_corner` | bool | true | - | true, false | client | Top left corner of the target bracket is shown. |
| `show_bottom_right_corner` | bool | true | - | true, false | client | Bottom right corner of the target bracket is shown. |

## `[Targeting]`

Declared in [HUDTarget.cpp](../../src/Freelancer/Client/Space/HUD/HUDTarget.cpp), [HUDTargetableObjectsPick.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjectsPick.cpp), [ShipTargets.cpp](../../src/Game/Common/Objects/ShipTargets.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `max_target_distance` | float | 10000 | m | at least 0 | client | Targets farther away than this are deselected, unless they are on the watch list. Multiplayer advantage: targets stay selected at a longer range. |
| `mouse_pick_distance` | float | 10000000 | m | 1 to 1000000000 | client | Distance up to which the mouse cursor can select an object in space. Multiplayer advantage: objects can be selected at a longer range. |
| `hostile_attitude` | float | -0.6 | attitude (-1 to 1) | -1 to 1 | client | Ships whose attitude towards the player is this value or lower count as enemies for the keys closest, next and previous enemy. Multiplayer advantage: these keys also select less hostile ships. |

## `[TargetPanel]`

Declared in [HUDTarget.cpp](../../src/Freelancer/Client/Space/HUD/HUDTarget.cpp), [HUDTargetBase.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetBase.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `name_typewriter` | bool | false | - | true, false | client | true: names of targets and sub-targets appear letter by letter (20 ms each), as in the original. false: they appear at once. |
| `animation_time` | float | 0.3 | s | 0.01 to 10 | client | Duration of the opening and closing animation of the target panel. |
| `subtarget_flash_duration` | float | 0.6 | s | 0.01 to 10 | client | Time in which the red bracket shrinks around a newly selected sub-target. |
| `always_show_wireframe` | bool | false | - | true, false | client | true: expanded target panel also shows the wireframe of the target behind the contact list and the formation list. Button for the target view is then hidden, and a double click on a contact does not open this view. |
| `switch_to_target_toggles_top_down` | bool | true | - | true, false | client | Key and button for the target view switch between the rear view and the top view while the expanded panel shows the target (always with always_show_wireframe). false: they only show the target in the expanded panel, as in the original. [Developer] TARGET WINDOW LOCK in freelancer.ini sets the first view. |
| `catch_mouse` | bool | true | - | true, false | client | Mouse clicks on the expanded target panel act on the panel, for example to select a sub-target. false: they act on the space view behind it. |
| `zero_health_part_colour` | enum | flashing | - | one of flashing, blue, amber, chrome | client | Colour of equipment with zero health (destroyed or with hit_pts = 0) in the target view. flashing: damage colour. blue: colour of undamaged equipment. amber: amber. chrome: HUD colour. |

## `[Tooltip]`

Declared in [NNToolTipControl.cpp](../../src/Freelancer/Client/Interface/Controls/NNToolTipControl.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `background_colour` | colour | 67, 97, 112, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Background colour of tooltips in menus and HUD. |
| `text_colour` | colour | 185, 247, 255 | - | r, g, b, each 0 to 255 | client | Text colour of tooltips in menus and HUD. |

## `[Tractor]`

Declared in [OpenGL.cpp](../../src/Freelancer/Client/Common/Graphics/OpenGL.cpp), [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `beam_quad_scale` | float | 1.25 | factor | at least 0 | client | Size of the pieces that the straight tractor beam consists of. Above 1 they overlap. |
| `spark_quad_scale` | float | 1.2 | factor | at least 0 | client | Size of the pieces that the sparks around pulled loot consist of. Above 1 they overlap. |
| `collect_all_range` | float | 1000 | m | at least 0 | client | Button for collecting all loot is available and works for loot within this distance. Each item must also be in range of the tractor beam. |

## `[Trade]`

Declared in [HUDTarget.cpp](../../src/Freelancer/Client/Space/HUD/HUDTarget.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `max_distance` | float | 1500 | m | at least 0 | client | Largest distance at which players can trade. Farther away a request or an open trade ends. Keep the default in multiplayer, because the server logs trades from farther away ([AntiCheat] trade_distance_margin). |

## `[TradeLane]`

Declared in [LaneAction.cpp](../../src/Game/Common/Objects/LaneAction.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `travel_speed` | float | 2500 | m/s | at least 1 | client and server | Speed of a ship in a trade lane after it has accelerated. |
| `spin_up_rate` | double | 0.125 | 1/s | at least 0.001 | client and server | How fast a ship accelerates in a trade lane: part of travel_speed gained per second. With 0.125 it reaches full speed after 8 seconds. |
| `last_leg_end_speed` | float | 400 | m/s | at least 0 | client and server | Speed to which a ship slows down on the last section before the exit ring of a trade lane. |
| `exit_ramp_factor` | double | 0.4 | factor | 0 to 1 | client and server | How gently a ship brakes after a trade lane. Higher values make it brake more slowly. |

## `[TradeLaneAttack]`

Declared in [SystemInfoTradeLanes.cpp](../../src/Game/Content/Universe/SystemInfoTradeLanes.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `attacker_distance` | int | 1400 | m | at least 0 | server | Attackers in a trade lane appear at this distance from the disrupted ring, on the side the player comes from. |

## `[TurretView]`

Declared in [TurretCamera.cpp](../../src/Freelancer/Client/Space/Cameras/TurretCamera.cpp), [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp), [PlayerBehavior.cpp](../../src/Freelancer/Client/Space/PlayerBehavior.cpp), [SpaceApp.cpp](../../src/Freelancer/Client/Space/SpaceApp.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `camera_pitch_max` | float | 60 | degrees | 0 to 90 | client | Largest angle by which the turret camera can turn up. |
| `camera_pitch_min` | float | -60 | degrees | -90 to 0 | client | Largest angle by which the turret camera can turn down, as a negative value. |
| `wheel_zoom` | bool | true | - | true, false | client | Mouse wheel moves the turret camera closer or farther (direction: wheel_zoom_inverse). Leaving the view resets it. false: mouse wheel changes the throttle, as in the original. One step multiplies or divides the distance by 1.5, beyond 5,000 m by 1.1. With keys a step is fixed: Shift 10,000 m, Ctrl 1,000 m, Alt 100 m, Shift+Ctrl 10 m, Ctrl+Alt 1 m. Multiplayer advantage: view from far away. |
| `wheel_zoom_max_distance` | float | 1000 | m | at least 0 | client | Largest distance of the turret camera behind the ship with wheel_zoom. |
| `wheel_zoom_inverse` | bool | true | - | true, false | client | Direction of wheel_zoom. true: wheel up moves the camera closer. false: wheel up moves it farther away. |
| `steering_keys_turn_camera` | bool | true | - | true, false | client | Steering keys turn the camera in turret view. false: they steer the ship. |
| `mouse_flies_ship` | bool | false | - | true, false | client | true: mouse flight steers the ship in turret view, and the mouse does not turn the camera. false: mouse turns the camera. |
| `suspend_auto_level` | bool | false | - | true, false | client | true: auto-level is off in turret view, so the ship does not roll while the camera turns. After the view it has its previous state again. |

## `[Visibility]`

Declared in [Observer.cpp](../../src/Game/Server/Space/Observer.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `npc_view_distance` | float | 6500 | m | at least 0 | server | Multiplayer: distance up to which a client sees objects that belong to no player (NPC ships, solars, loot). Original: 2500. |
| `player_view_distance` | float | 5000 | m | at least 0 | server | Multiplayer: distance up to which a client sees objects of other players. |
| `group_view_distance` | float | 10000 | m | at least 0 | server | Multiplayer: distance up to which a client sees objects of group members. If it is smaller than player_view_distance, that value applies. |

## `[Wander]`

Declared in [Guides.cpp](../../src/Game/Content/Guides/Guides.cpp), [SpacePaths.cpp](../../src/Game/Content/SpaceSupport/SpacePaths.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `min_waypoint_distance` | float | 1500 | m | at least 0 | server | Smallest distance to the next point that a wandering NPC flies to. If no point is free, this distance and max_waypoint_distance are halved and the search is repeated. |
| `max_waypoint_distance` | float | 3000 | m | at least 0 | server | Largest distance to the next point that a wandering NPC flies to. Keep it above min_waypoint_distance. |
| `random_directions` | bool | false | - | true, false | server | true: wandering NPCs (behavior = wander) fly in random directions. false: they fly in one of 16 fixed directions, 22.5 degrees apart. |

## `[Waypoint]`

Declared in [NNHelp.cpp](../../src/Freelancer/Client/NeuroNet/NNHelp.cpp), [HUD_Waypoint.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Waypoint.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `player_waypoint_label_ids` | int | 1125 | string id | 0 to 1048575 | client | String ID of the text before the number of a player waypoint in its information text. |
| `reached_distance` | float | 150 | m | at least 0 | client | Waypoints count as reached within this distance. Then the voice plays and the next waypoint follows. |
| `inactive_reached_distance` | float | 300 | m | at least 0 | client | Used while no waypoint is shown in space. First player waypoint within this distance counts as reached and is removed together with all waypoints before it. |

## `[WeaponGroups]`

Declared in [NNInventory.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNInventory.cpp), [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `ammo_guns_join_on_mount` | bool | false | - | true, false | client | true: guns that need ammunition (missile and torpedo launchers) also join the first weapon group when they are mounted at a dealer or from the cargo hold. false: only guns without ammunition do. |
| `explicit_assignment` | bool | true | - | true, false | client | Weapon groups change only with Assign Weapon Group. Switching a weapon on or off does not change its group, and Activate Weapon Group restores the saved group. false: switching a weapon changes the selected group, as in the original. |

## `[Weapons]`

Declared in [EDroppers.cpp](../../src/Game/Common/Equipment/EDroppers.cpp), [EGun.cpp](../../src/Game/Common/Equipment/EGun.cpp), [ELauncher.cpp](../../src/Game/Common/Equipment/ELauncher.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `mines_drop_in_cruise` | bool | false | - | true, false | client and server, must match | true: mines can be dropped in cruise. |
| `guns_fire_in_cruise` | bool | false | - | true, false | client and server, must match | true: guns can fire in cruise. |
| `fire_in_trade_lane` | bool | false | - | true, false | client and server, must match | true: guns, missile launchers, mines and countermeasures can be used in a trade lane. |

## `[Zones]`

Declared in [Universe.cpp](../../src/Game/Common/Universe/Universe.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `allow_drag_modifier_below_one` | bool | false | - | true, false | client and server, must match | true: drag_modifier of a zone can be between 0 and 1, so ships have less drag there than in open space. Values of 0 or less are logged and count as 1. false: all values below 1 are logged and count as 1. |
