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
| `character_name_index` | bool | true | - | true, false | server | A server keeps the names of all characters in the file character_names.txt beside the account folders and opens only the character files that are new or have changed since its last start. Off, as in the original, it opens all of them at every start. |
| `max_characters` | int | 5 | characters | 1 to 15 | client and server, must match | Maximum characters per multiplayer account. The server sends the list in one packet; 15 characters with the longest names and 255 items each fit the default [Network] max_server_packet_size. |

## `[AI]`

Declared in [PathfindManager.cpp](../../src/Game/Common/AI/PathfindManager.cpp), [ThrustManager.cpp](../../src/Game/Common/AI/ThrustManager.cpp), [MissionObjList.cpp](../../src/Game/Content/Missions/MissionObjList.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `max_circumvent_radius` | float | 20000 | m | at least 100 | client and server | Largest radius (physical radius or atmosphere range) of an object that NPCs and the player's autopilot fly around; larger planets and suns are not avoided. Objects below 100 m are never avoided. |
| `circumvent_margin_scale` | float | 0.15 | factor of the obstacle radius | at least 0 | client and server | Clearance around obstacles as a fraction of their radius. The minimum is 750 m for planets and suns and 250 m for other objects. |
| `max_cruise_throttle` | float | 1.2 | fraction of cruise speed | at least 0 | client and server | Caps the cruise throttle requested by NPCs and the player's autopilot. |
| `trail_as_follow` | bool | false | - | true, false | server | Fly Trail directives (Trail lines of a mission ObjList, the approach of a cargo scan) as Follow directives with the same target and distance and offset 0: the target becomes the ship's leader. |

## `[AntiCheat]`

Declared in [AntiCheat.cpp](../../src/Game/Server/AntiCheat.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `log_measured` | bool | true | - | true, false | server | Log reports that exceed the server's tolerance for hit rate, hit range, mining rate, speed, position changes or trade distance. The server still accepts these reports. |
| `hit_rate_margin` | double | 100 | percent | at least 0 | server | Percentage by which reported hits may exceed the number of shots the ship can fire in ten seconds before the server logs the discrepancy. |
| `hit_range_margin` | double | 100 | percent | at least 0 | server | Tolerance of two checks of a reported hit: the distance from the shooting ship to the hit object against the range of the gun, and the distance from the impact point to the hit object against its radius. The server allows another 100 m for lag before it logs the hit. |
| `mining_rate_margin` | double | 100 | percent | at least 0 | server | Percentage by which mining reports may exceed the number of shots the ship can fire in ten seconds before the server logs the discrepancy. |
| `speed_margin` | double | 100 | percent | at least 0 | server | Tolerance above cruise speed for the average speed of a ship over two seconds. The server skips trade lanes and the first few seconds after a launch, jump or lane exit. |
| `teleport_margin` | double | 100 | percent | at least 0 | server | Tolerance for movement between position reports. The server compares the distance with cruise speed times elapsed time and allows an extra 50 m before logging. |
| `trade_distance_margin` | double | 100 | percent | at least 0 | server | Tolerance above 1500 m when a trade completes. The server logs larger distances and assumes the client uses the default [Trade] max_distance. |
| `mining_report_distance` | float | 2000 | m | at least 0 | server | Maximum distance from the reported asteroid to the ship and from the asteroid to its loot zone. The server ignores reports beyond this limit. |

## `[ArrivalText]`

Declared in [NNArrivalText.cpp](../../src/Freelancer/Client/NeuroNet/NNArrivalText.cpp), [GameCam.cpp](../../src/Freelancer/Client/Space/Cameras/GameCam.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `typewriter` | bool | true | - | true, false | client | Display the arrival caption one letter at a time. Disable to show the full caption immediately. |
| `show_system_arrival` | bool | true | - | true, false | client | Show the system name on entering space. Does not affect base arrival captions. |
| `show_region` | bool | true | - | true, false | client | The system arrival caption of the original systems names the region ('<system> System, <region> Space'); off, it names the system alone. |
| `region_source` | enum | table | - | one of table, system_name_plus_one | client | Region name in the system arrival caption. table: one of four strings, chosen by strid_name; only the original systems have one. system_name_plus_one: the string after strid_name; every system needs one. |
| `system_name_ids_offset` | int | 0 | string ids | -1048575 to 1048575 | client | Added to a system's strid_name for the name its arrival caption shows; 1 shows the string after it. |
| `show_zone_names` | bool | true | - | true, false | client | Show 'Entering <zone>' or 'Leaving <zone>' for named zones such as nebulae and asteroid fields. The client checks once per second. The original has no such captions. |
| `zone_names_caps` | bool | true | - | true, false | client | The show_zone_names captions are in capitals, as the system arrival caption is. |

## `[AsteroidField]`

Declared in [AsteroidField.cpp](../../src/Game/Common/Objects/AsteroidField.cpp), [AsteroidSystem.cpp](../../src/Game/Common/Objects/AsteroidSystem.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `near_field_margin_scale` | float | 1.74 | factor | at least 0 | client and server, must match | Generate asteroid cubes around a point within the zone radius plus (cube_size + fill_dist) times this factor. Larger margins increase the work per frame. |
| `cube_id_cell_shift` | int list | 7, 7, 7 | log2 of metres | 3 values, each 0 to 31 | client and server, must match | Cell size of the asteroid cube id along x, y and z as a power of two (7: 128 m). Only one cube per cell is filled, so keep cells no larger than cube_size. Ids reach 1024 cells from the centre along x and z, 512 along y. |

## `[Asteroids]`

Declared in [CliAsteroid.cpp](../../src/Freelancer/Client/Space/Environment/CliAsteroid.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `distance_scale` | float | 1 | factor | at least 0 | client | Factor on the fill_dist of every asteroid field, on top of the asteroid detail option. Above 1 static asteroids and billboards reach farther and cost frame rate. Multiplayer advantage: asteroids drawn farther away. |
| `draw_near_field` | bool | true | - | true, false | client | Draw the static asteroids around the camera. Off, a field shows only its dynamic asteroids, billboards and bands. Multiplayer advantage when off: a clear view through asteroid fields. |

## `[Bar]`

Declared in [BaseNpcRecords.cpp](../../src/Game/Content/Bases/BaseNpcRecords.cpp), [GenericScripts.cpp](../../src/Game/Content/Bases/GenericScripts.cpp), [ContentPlayerState.cpp](../../src/Game/Content/Core/ContentPlayerState.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `rumor_reputation_level_0` | float | 0 | reputation | -1 to 1 | server | Reputation with a bar character's faction that its rumours and know lines of level 0 (mbases.ini) need. |
| `rumor_reputation_level_1` | float | 0.2 | reputation | -1 to 1 | server | Reputation that rumours and know lines of level 1 need. |
| `rumor_reputation_level_2` | float | 0.4 | reputation | -1 to 1 | server | Reputation that rumours and know lines of level 2 need. |
| `rumor_reputation_level_3` | float | 0.6 | reputation | -1 to 1 | server | Reputation that rumours and know lines of level 3 need. |
| `bribe_target_reputation` | float | 0.6 | reputation | -1 to 1 | server | A bribe raises the reputation with the faction to this value. It is offered only below this value and costs ten times the reputation gain times the price in the bribe line of mbases.ini. |
| `offer_min_reputation` | float | 0 | reputation | -1 to 1 | server | Lowest reputation with the faction of a bar NPC at which the NPC offers missions and rumours. At -1 every NPC offers them. Bartenders and shopkeepers ignore this limit. |
| `npc_records_per_base` | bool | true | - | true, false | server | Track conversations and mission progress separately at each base. Disable to share the same NPC's state across bases. |

## `[Bases]`

Declared in [BaseData.cpp](../../src/Game/Common/Bases/BaseData.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `default_ship_repair_cost` | float | 0.33 | credits per hit point | at least 0 | client | ship_repair_cost of a base whose [BaseInfo] section does not give one: the price of one missing hit point of hull or ship part at the repair dealer. |

## `[Camera]`

Declared in [GameCam.cpp](../../src/Freelancer/Client/Space/Cameras/GameCam.cpp), [ThirdPersonCamera.cpp](../../src/Freelancer/Client/Space/Cameras/ThirdPersonCamera.cpp), [JumpEffect.cpp](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `screen_shake` | bool | true | - | true, false | client | Hull hits, shield hits and jumps shake the camera. Multiplayer advantage when off: a steady camera under fire. |
| `hull_hit_shake` | float | 0.02 | radians | at least 0 | client | Initial camera shake after a hull hit. The amplitude drops by 0.001 per frame. |
| `shield_hit_shake` | float | 0.005 | radians | at least 0 | client | Minimum camera shake amplitude after a shield hit. |
| `chase_look_ahead_time` | float | 0.05 | s | any | client | The chase camera looks ahead by the ship's speed multiplied by this time. |
| `jump_shake` | float | 0.015 | radians | at least 0 | client | Camera shake amplitude in a jump: it grows to this while the ship jumps out, holds it in the tunnel and falls to 0 while the ship jumps in. |

## `[Cargo]`

Declared in [Ship.cpp](../../src/Game/Common/Objects/Ship.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `external_equipment_uses_hold` | bool | false | - | true, false | client and server, must match | On: mounted external equipment (guns, shields, thrusters, lights, ...) takes its volume from the cargo hold. Loadouts that already fill the hold can then exceed it. |

## `[CargoScan]`

Declared in [NNMissionMessage.cpp](../../src/Freelancer/Client/NeuroNet/Missions/NNMissionMessage.cpp), [PatrolGuides.cpp](../../src/Game/Content/Guides/PatrolGuides.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `drop_cargo_notice_time` | float | 20 | s | at least 0 | client | Time the notice of a cargo scan (drop the cargo) stays on screen; it closes at once when the scanner is gone or hostile. |
| `scan_range` | int | 500 | m | at least 0 | server | Range at which NPCs scan a ship's cargo; an NPC scans only when the cargo scan range of its scanner is above it. |
| `search_range` | float | 2500 | m | at least 0 | server | Distance within which a cargo-scanning NPC picks a ship to scan (at most 16 ships count). |
| `jettison_time` | float | 20 | s | at least 0 | server | Time a scanned ship has to jettison the demanded cargo before the scanning NPC turns hostile (counted in whole seconds). |

## `[Chat]`

Declared in [IClientImpl.cpp](../../src/Freelancer/Client/Network/IClientImpl.cpp), [ChatControl.cpp](../../src/Freelancer/Client/NeuroNet/Chat/ChatControl.cpp), [ChatInit.cpp](../../src/Freelancer/Client/NeuroNet/Chat/ChatInit.cpp), [ChatTextInputDisplay.cpp](../../src/Freelancer/Client/NeuroNet/Chat/ChatTextInputDisplay.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `show_incoming_chat` | bool | true | - | true, false | client | Display incoming chat. Disabling this also hides server and console messages. Group invitations still arrive. |
| `history_y` | float | 0.215 | screen units | any | client | Vertical position of the chat history pane in the Chat window; its title moves with it. |
| `notice_colour` | colour | 191, 29, 29 | - | r, g, b, each 0 to 255 | client | Colour of the chat notices, such as the joining and departing player messages. |
| `history_lines` | int | 127 | messages | 1 to 1024 | client | Number of messages in the chat history; a new message replaces the oldest. Original: 32. |
| `recent_lines` | int | 33 | messages | 0 to 1024 | client | Maximum messages visible in recent chat, capped at history_lines. Set to 0 to hide recent chat. |
| `display_time` | int | 10000 | ms | 0 to 86400000 | client | Time a message stays in the recent chat on screen; message times count in whole seconds. |
| `show_new_player_messages` | bool | true | - | true, false | client | A chat notice names each player who joins the server. |
| `show_departing_player_messages` | bool | true | - | true, false | client | A chat notice names each player who leaves the server. |
| `input_y` | float | -0.265 | screen units | any | client | Vertical position of the chat input line on the screen. |
| `input_width` | float | 0.46 | screen units | at least 0 | client | Width of the chat input line; the line stays centred. |
| `input_height` | float | 0.065 | screen units | at least 0 | client | Height of the chat input line. |
| `input_max_chars` | int | 127 | characters | 1 to 400 | client | Maximum characters per chat message. Original: 80. |
| `input_history_keys` | bool | true | - | true, false | client | Ctrl+Up and Ctrl+Down in the chat input line step through this session's sent lines of two or more characters that start with the text left of the cursor. Off, as in the original, they switch the chat target like Up and Down. |

## `[Cinematics]`

Declared in [ScriptSequence.cpp](../../src/Freelancer/Client/GameFlow/Thorn/ScriptSequence.cpp), [Letterbox.cpp](../../src/Freelancer/Client/Space/Letterbox.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `escape_skips_all` | bool | true | - | true, false | client | Escape skips any letterboxed cutscene. Off, as in the original, only if the mission allows it. |
| `letterbox_aspect` | float | 1.85 | width / height | at least 0.1 | client | Aspect ratio of the picture between the letterbox bars of a cutscene; a screen at least this wide gets no bars. |

## `[Cloak]`

Declared in [ECloakingDevice.cpp](../../src/Game/Common/Equipment/ECloakingDevice.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `starts_active` | bool | true | - | true, false | client and server, must match | On: a cloaking device starts switched on, its ship fully cloaked, when the ship is built. Off: it starts switched off. |

## `[Comm]`

Declared in [HUDComm.cpp](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp), [Gcs.cpp](../../src/Game/Content/Comms/Gcs.cpp), [GcsLines.cpp](../../src/Game/Content/Comms/GcsLines.cpp), [StarSystemEvents.cpp](../../src/Game/Server/Space/StarSystemEvents.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `show_window_on_nav_map` | bool | false | - | true, false | client | The comm window stays visible while the nav map is open; false hides it there. |
| `report_complete_in_multiplayer` | bool | false | - | true, false | client | The client tells a multiplayer server when a comm line finishes or is cancelled, as it always does in single player; mission scripts that wait for Cnd_CommComplete need it in multiplayer. |
| `static_noise_step` | float | 0.00390625 | texture coordinates | at least 0 | client | Step of the random offset of the static noise texture in the comm window; each frame shifts the texture by 0 to 255 steps horizontally and 0 to 252 vertically. |
| `npc_chatter` | bool | true | - | true, false | server | Enable NPC radio traffic in space, including combat, docking and mission calls. |
| `base_name_separator` | text | - | - | any text, up to 15 characters | server | Appended to a base's msg_id_prefix where NPC voice lines name the base as a place; the voice lines have to exist under the new names. |
| `jump_target_separator` | text | - | - | any text, up to 15 characters | server | Appended to a jump gate's or jump hole's target system msg_id_prefix where NPC voice lines name it as a place. |
| `short_faction_suffix` | text | _short | - | any text, up to 31 characters | server | Appended to a faction's msg_id_prefix (faction_prop.ini), or to short_faction_fallback, for the short faction name in NPC voice lines. |
| `short_faction_fallback` | text | gcs_refer_faction_player | - | any text, up to 63 characters | server | Voice line name for a faction without a msg_id_prefix, before short_faction_suffix. |
| `player_faction` | text | player | - | any text, up to 63 characters | server | Faction in the call sign NPCs use for every player: a nickname of faction_prop.ini such as li_n_grp, player for the short_faction_fallback line (Freelancer), or empty, as in the original, for the player's affiliation. |
| `player_formation` | int | 1 | formation designation | 1 to 99 | server | Formation designation in the player's call sign: the number NN of the gcs_refer_formationdesig_NN voice lines (1 Alpha, 2 Beta, ... 13 Omega, 14 Red to 21 Yellow, 22 Matsu to 29 Yanagi). |
| `player_number` | int | 1 | number | -1 to 20 | server | First number of the player's call sign (Alpha 1-1); -1, as in the original, takes it from the player's ID (1 to 20). |
| `player_second_number` | int | 1 | number | 0 to 20 | server | Number after the dash in the player's call sign (Alpha 1-1). |
| `broadcast_distance` | float | 10000 | m | at least 0 | server | Distance from the sender within which players hear a broadcast comm. |

## `[Connections]`

Declared in [Transport.cpp](../../src/Network/RemoteClient/Transport.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `login_seconds` | int | 15 | s | 0 to 600 | server | Login deadline after the server answers a connection request; 0 for none. The original client logs in once the server list closes. For LAN-only games, keep 15 and disable the other limits of this section. |
| `max_pending_per_address` | int | 3 | connections | 0 to 128 | server | Maximum pending logins per IPv4 address or IPv6 /64 prefix. The server rejects additional connections. Use 8 for a LAN party sharing one public IP. Set to 0 to disable the limit on a LAN. |
| `max_connections_per_address` | int | 16 | connections | 0 to 128 | server | Maximum connections per address, including pending logins; the server rejects more. For players who share a public address, use the player count plus 4. 0 for no limit on a LAN. |
| `max_pending` | int | 16 | connections | 0 to 128 | server | Maximum pending logins of all addresses. At the limit a new connection closes the oldest pending login of the address that has the most. 0 for no limit on a LAN. |
| `block_after_timeouts` | int | 3 | connections | 0 to 100 | server | Number of login timeouts from one address in 60 seconds that triggers a block lasting block_seconds. Use 0 to disable blocks for LAN-only games or players sharing a public address. |
| `block_seconds` | int | 60 | s | 10 to 86400 | server | How long the server rejects new connections from a blocked address. Restarting the server clears all blocks. |
| `signed_session` | bool | true | - | true, false | server | Use DirectPlay's fast-signed session, so forged source addresses cannot connect and the per-address limits hold. Clients need DirectX 9 or later. Not tested with Wine's DirectPlay; turn off if clients cannot connect. |
| `max_messages_per_second` | int | 1000 | messages | 0 to 100000 | server | A client that sends more, on average over 10 s, is disconnected; 0 for no limit. A ship that fires eight of the fastest guns of the original sends about 130, one per shot and one per hit. The server's log names the most that each client has sent. |

## `[ContactList]`

Declared in [HUD_ContactList.cpp](../../src/Freelancer/Client/Space/HUD/HUD_ContactList.cpp), [ClientObjDB.cpp](../../src/Freelancer/Client/Space/Objects/ClientObjDB.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `rebuild_interval` | float | 1.5 | s | at least 0 | client | Time between two rebuilds of the contact list (which objects it lists, their order and range); 0 rebuilds every frame. Original: 3. |
| `solar_range` | float | 14000 | m | at least 0 | client | Range of stations, planets, jump gates and other solars that are not large. Lane rings, platforms, depots and nomads keep 14000 m. Multiplayer advantage: solars listed at a longer range. |
| `range_metres_limit` | int | 2000 | m | at least 0 | client | Distances below this limit are shown in metres, from the limit on in kilometres. |
| `range_decimal_limit` | int | 10000 | m | at least 0 | client | Round kilometre readings to whole kilometres (12K) at this distance. Shorter readings use one decimal place (5.2K). |
| `range_far_limit` | int | 999999 | m | at least 0 | client | Distance from which the contact list shows 'Far' instead of the number. Original: 99999. |
| `important_shows_ships` | bool | true | - | true, false | client | The Important filter lists hostile ships and other players. |
| `important_shows_solars` | bool | true | - | true, false | client | The Important filter lists near hostile solars and nomads. |
| `important_shows_hostile_freighters` | bool | true | - | true, false | client | The Important filter lists hostile freighters and miners. |
| `important_shows_hostile_fighters` | bool | true | - | true, false | client | The Important filter lists hostile fighters (ships that are not freighters, miners, transports, capital ships or nomads). |
| `all_players_show_faction` | bool | false | - | true, false | client | Prefix every player's name with their faction abbreviation. Otherwise only players on the watch list get the prefix. |
| `initial_filter` | enum | important | - | one of important, ships, solars, loot, all | client | Default filter when the contact list opens. |
| `large_solar_radius` | float | 200 | m | any | client | Solars with a larger radius, except lane rings, are listed at any range and updated every frame wherever the camera is. Multiplayer advantage: more solars listed at any range. |

## `[ContactMarkers]`

Declared in [HUDTargetableObjects.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjects.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `far_size_factor` | float | 3000 | pixels x 100 | at least 0 | client | Bracket size of a contact farther than ten of its own radii: the screen radius is this x radius / (10 x distance), clamped to [min_screen_radius, 100]; 3000 joins the near formula without a step. |
| `min_screen_radius` | float | 10 | pixels | 0 to 99 | client | Smallest screen radius of a contact bracket; from this radius up to 100 the bracket's corner arms shorten. |
| `alpha_at_zero_distance` | float | 1.25 | alpha | any | client | Alpha of an idle contact's bracket at distance 0 before the clamp to 1 (halved for loot); at the defaults the bracket is opaque up to 625 m and gone at 3125 m. |
| `alpha_loss_per_metre` | float | 0.0004 | alpha per m | any | client | Alpha an idle contact's bracket loses per metre of distance; 0 keeps it from fading. |
| `show_unhovered` | bool | true | - | true, false | client | Contacts other than the target and the one under the mouse show their bracket; false draws it fully transparent. |
| `draw_markers` | bool | true | - | true, false | client | Contacts other than the target get brackets and lead marks; false draws none. |
| `mark_objects` | bool | true | - | true, false | client | Create contact records for objects in space. Disabling this removes brackets, lead marks and name labels. |
| `player_name_distance` | float | 3000 | m | at least 0 | client | Distance within which another player's ship shows its name above its bracket. Multiplayer advantage: names at a longer range. |

## `[Controls]`

Declared in [GameCam.cpp](../../src/Freelancer/Client/Space/Cameras/GameCam.cpp), [ThirdPersonCamera.cpp](../../src/Freelancer/Client/Space/Cameras/ThirdPersonCamera.cpp), [HUDTarget.cpp](../../src/Freelancer/Client/Space/HUD/HUDTarget.cpp), [HUD_Maneuvers.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Maneuvers.cpp), [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp), [PlayerBehavior.cpp](../../src/Freelancer/Client/Space/PlayerBehavior.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `held_fire_launches_missiles` | bool | false | - | true, false | client | Holding the fire key also fires the active missile launchers every frame; off, only the guns. Multiplayer advantage: missiles fired every frame. |
| `level_camera_toggle` | bool | true | - | true, false | client | The level-camera key switches the level camera on and off; otherwise it keeps the current state. |
| `radio_key_hails` | bool | true | - | true, false | client | The USER_RADIO key of keymap.ini (P in the stock file) hails the target ship like the comm button of the target panel. Off, as in the original, the key has no effect. To list the key in the controls options, add USER_RADIO to keylist.ini. |
| `diagonal_strafe` | bool | true | - | true, false | client | A left or right strafe key held with an up or down one strafes diagonally with the force of one strafe. Off, as in the original, the last key pressed decides. Multiplayer advantage: diagonal strafing. |
| `auto_level_toggle` | bool | true | - | true, false | client | The auto-level key switches auto-level on and off; otherwise it keeps the current state. |
| `roll_in_mouse_flight` | bool | true | - | true, false | client | The roll keys also work in mouse flight. Off, as in the original, they have no effect there. Multiplayer advantage: rolling in mouse flight. |

## `[Countermeasure]`

Declared in [EquippedObj.cpp](../../src/Freelancer/Client/Space/Objects/EquippedObj.cpp), [EDroppers.cpp](../../src/Game/Common/Equipment/EDroppers.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `fire_with_weapons` | bool | false | - | true, false | client | The fire weapons command also drops countermeasures from every active countermeasure dropper, as in the original. Off, only the countermeasure command drops them. |
| `watch_when_inactive` | bool | false | - | true, false | client and server | On: a countermeasure dropper that is switched off still drops a countermeasure by itself when a missile comes at its ship within the dropper's AI range; a disabled or destroyed dropper does not. |

## `[Credits]`

Declared in [NNPreferences.cpp](../../src/Freelancer/Client/NeuroNet/NNPreferences.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `text_ids` | int list | 393279, 393280, 393281, 393282, 393283, 393284, 393285, 393286, 393287, 393288 | string id | up to 64 values, each 0 to 1048575 | client | Texts of the credits page in the options menu, shown one after another; up to 64. |

## `[Cruise]`

Declared in [PlayerBehavior.cpp](../../src/Freelancer/Client/Space/PlayerBehavior.cpp), [EEngine.cpp](../../src/Game/Common/Equipment/EEngine.cpp), [Ship.cpp](../../src/Game/Common/Objects/Ship.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `zero_throttle_on_exit` | bool | false | - | true, false | client | Leaving cruise sets the player's throttle to 0, so the ship slows down (by drag) instead of flying on at full throttle. |
| `enabled` | bool | true | - | true, false | client and server, must match | On: ships cruise. Off: no ship, player or NPC, can engage its cruise engine. |
| `drop_on_empty_power` | bool | false | - | true, false | client and server, must match | A ship, player or NPC, whose power runs out while it charges or flies cruise drops out of cruise. Off: it stays in cruise without thrust until the power is back. |
| `compensates_zone_drag` | bool | true | - | true, false | client and server, must match | On: the cruise force grows with a zone's drag_modifier, so cruise speed is the same in every zone. Off: cruise is slower in zones of higher drag. |

## `[CruiseProgress]`

Declared in [HUD_CruiseProgress.cpp](../../src/Freelancer/Client/Space/HUD/HUD_CruiseProgress.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `show_charge_text` | bool | true | - | true, false | client | Shows the cruise engine's countdown and charge percentage under the crosshair. |

## `[Damage]`

Declared in [EqObj.cpp](../../src/Game/Common/Objects/EqObj.cpp), [SrvEqObj.cpp](../../src/Game/Server/Space/SrvEqObj.cpp), [SrvEqObjDamage.cpp](../../src/Game/Server/Space/SrvEqObjDamage.cpp), [SrvShip.cpp](../../src/Game/Server/Space/SrvShip.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `cloak_counts_in_total_hit_points` | bool | true | - | true, false | server | On: a cloaking device's hit points count in a ship's total hit points, against which the server scales the damage of hazard zones. |
| `weapons_offline_recovery_time` | double | 60 | s | at least 0 | server | Time after its last damage that a hull at zero health or a disabled launcher of an object with its weapons offline is repaired to full. |
| `player_equipment_fixed_damage` | float | 0 | hit points | at least 0 | server | Above 0, every hit on mounted equipment of a player's ship deals this damage divided by PLAYER_ATTACHED_EQUIP_HIT_PTS_SCALE and scaled by the difficulty. 0: the damage of the hit. |
| `explosion_hull_falloff` | bool | false | - | true, false | server | Explosion damage to the hull falls off with distance in three steps, as in the original. Off: every object the blast reaches takes the full hull damage; shields, equipment and power keep the falloff. |
| `energy_damage_drains_power` | bool | true | - | true, false | server | Energy damage of munitions and explosions drains the target's power. Off: power takes no damage. |
| `armor_reduces_zone_damage` | bool | true | - | true, false | server | Armour upgrades reduce the hull damage of damaging zones (radiation, nebula clouds) as they reduce every other hull damage. Off: zone damage ignores armour. |

## `[DamageIndicator]`

Declared in [HUD_DamageIndicator.cpp](../../src/Freelancer/Client/Space/HUD/HUD_DamageIndicator.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `fade_time` | float | 0.7 | s | 0.01 to 1000 | client | Time a hit arrow takes to fade out. A hit adds this much flash, up to 1 s in all. |
| `max_alpha` | float | 0.8 | fraction | 0 to 1 | client | Highest opacity of a hit arrow. |

## `[Dealer]`

Declared in [NNDealer.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNDealer.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `rank_requirement` | bool | true | - | true, false | client | Equipment and ships whose market entry requires a higher rank than the player's cannot be bought (single player; multiplayer with rank_requirement_in_multiplayer). The server does not check rank. |
| `rank_requirement_in_multiplayer` | bool | false | - | true, false | client | rank_requirement applies in multiplayer too; the client keeps the rank the server reports for the player. |
| `unsellable_classes` | flags | engine | - | any of commodity, power, engine, shield_generator, thruster, gun, mine_dropper, countermeasure_dropper, scanner, light, tractor, attached_fx, internal_fx, repair_droid, repair_kit, shield_battery, cloaking_device, munition, mine, countermeasure, armor, separated by commas, or an empty value | client | Equipment classes the commodity and equipment dealers do not buy. The message is the engine message for every class. Without engine in the list a player can sell the ship's engine; the server does not check this. |
| `untransferable_classes` | flags | engine | - | any of commodity, power, engine, shield_generator, thruster, gun, mine_dropper, countermeasure_dropper, scanner, light, tractor, attached_fx, internal_fx, repair_droid, repair_kit, shield_battery, cloaking_device, munition, mine, countermeasure, armor, separated by commas, or an empty value | client | Equipment classes the ship dealer does not move between the old and the new ship. The message is the engine message for every class. |
| `reputation_too_low_ids` | int | 1564 | string id | 0 to 1048575 | client | Message the equipment and ship dealers show when the player's reputation with the base's faction is below the one a good or ship requires. |
| `show_reputation_requirement` | bool | true | - | true, false | client | When the player's reputation is too low for a good or ship, the dealers show the reputation it requires (-100 to 100). Off, as in the original, they show the message reputation_too_low_ids. The text is English in every language version. |

## `[Display]`

Declared in [RenderMgr.cpp](../../src/Freelancer/Client/Core/RenderMgr.cpp), [Window.cpp](../../src/Freelancer/Client/Core/Window.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `window_frame` | enum | title_bar | - | one of title_bar, none, none_with_menu | client | Frame of the framed window ([Display] mode = window, -w). title_bar: title bar with window menu and minimise button. none: no frame. none_with_menu: no frame, but window menu and minimising still work. |
| `mode` | enum | borderless | - | one of fullscreen, window, borderless | client | Display mode at start. borderless: whole monitor at the desktop's resolution, no mode switch. window: framed, at the resolution of the options. fullscreen: exclusive, at the resolution of the options, as in the original. Command line: -w or +f window, -f full screen. Alt+Enter switches between window and borderless, or full screen if set here or started with -f. |
| `draw_when_inactive` | bool | false | - | true, false | client | Keep rendering while a window is in the background; single player also keeps simulating. Exclusive full screen still pauses. [Developer] run_when_inactive in freelancer.ini affects single player only. |

## `[Docking]`

Declared in [DockBehavior.cpp](../../src/Game/Common/AI/Behaviors/DockBehavior.cpp), [DockQueues.cpp](../../src/Game/Content/SpaceSupport/DockQueues.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `max_request_distance` | float | 0 | m | at least 0 | client | Distance to the dock object beyond which a player's dock request fails at once with the 'dock too far' voice. 0 sets no limit. The original's limit is 10000. |
| `approach_range` | float | 1000 | m | at least 1 | client and server | Distance from the docking target where the final approach starts. The ship stays on approach while within 1.05 times this distance. |
| `bay_approach_speed` | float | 18 | m/s | at least 1 | client and server | Speed limit of a docking ship on the last legs into the bay of a station, base or ship. |
| `ignore_freighters` | bool | true | - | true, false | client | The Dock manoeuvre is not offered with a freighter targeted; false offers it for a freighter that has dock hardpoints. |
| `ignore_capital_ships` | bool | true | - | true, false | client | The Dock manoeuvre is not offered with a capital ship targeted; false offers it for a capital ship that has dock hardpoints. |
| `hostile_attitude` | float | -0.6 | attitude | -1 to 1 | server | Refuse docking when the target's attitude towards the approaching ship is at or below this value. Applies to players and NPCs. |
| `jump_gates_ignore_reputation` | bool | true | - | true, false | server | Jump gates accept every ship. Off, they refuse ships they are hostile to, as bases do. |
| `jump_holes_ignore_reputation` | bool | true | - | true, false | server | Jump holes accept every ship. Off, they refuse ships they are hostile to, as bases do. |

## `[Economy]`

Declared in [PlayerData.cpp](../../src/Game/Server/PlayerData.cpp), [ResaleFractions.h](../../src/include/Common/ResaleFractions.h).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `max_cash` | int | 999999999 | credits | 0 to 1073741823 | server | Maximum player balance. The upper limit of 1073741823 keeps the sum of two capped amounts within a signed 32-bit integer. |
| `ship_resale_fraction` | float | 0.8 | fraction of the price | at least 0 | client and server, must match | Part of a ship's price the dealer pays for it, scaled by the ship's condition. |
| `used_equipment_resale_fraction` | float | 0.3 | fraction of the price | at least 0 | client and server, must match | Part of the market price a used item of equipment (not a commodity, not stackable) sells for, scaled by its health. |

## `[Effects]`

Declared in [CliLauncher.cpp](../../src/Freelancer/Client/Space/Effects/CliLauncher.cpp), [ClientFuse.cpp](../../src/Freelancer/Client/Space/Effects/ClientFuse.cpp), [EffectTypes.cpp](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp), [ParticleEffect.cpp](../../src/Freelancer/Client/Space/Effects/ParticleEffect.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `gun_light_every_camera` | bool | false | - | true, false | client | The muzzle light of a gun's light_anim on the player's own ship shows in every camera, together with the gun's flash particle. Off: the light only from the cockpit camera, in place of the particle. |
| `fuse_impulse_scale` | float | 0.1 | factor | at least 0 | client | Factor on the force of the [impulse] blasts in the fuse files, which push debris away from exploding large ships and stations. 0: no blasts, as in the original. 1: the full force of the files, which throws light parts out of view at once. |
| `distance_scale` | float | 15 | factor | at least 0 | client | Factor on both pbubble distances of every effect type (effects.ini). Above 1 shots, engine trails, explosions and other effects are drawn from farther away. Original: 1. Multiplayer advantage: effects seen from farther away. |
| `max_time_after_stop` | float | 1 | s | at least 0.01 | client | Maximum time that existing particles remain after emission stops. If the effect expires sooner, the client removes it at the original time. |

## `[Equipment]`

Declared in [ArchetypeEquipment.cpp](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp), [SrvEqObj.cpp](../../src/Game/Server/Space/SrvEqObj.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `armor_is_attached` | bool | false | - | true, false | client | On: armour counts as attached equipment, so a good of armour takes its equipment's DA_archetype as its model in the dealers. |
| `armor_hp_type` | enum | internal | - | one of none, internal, hp_gun, hp_turret, hp_torpedo, hp_mine_dropper, hp_countermeasure_dropper, hp_thruster, hp_shield_generator | client | Hardpoint type of armour in the dealer, inventory, repair and ship view screens. It sets the list tab, the class shown with the name and the hardpoints marked in the ship view. |
| `cloaking_device_hp_type` | enum | none | - | one of none, internal, hp_gun, hp_turret, hp_torpedo, hp_mine_dropper, hp_countermeasure_dropper, hp_thruster, hp_shield_generator | client | Hardpoint type a cloaking device reports to the dealers and the inventory, as armor_hp_type. |
| `light_hp_type` | enum | none | - | one of none, internal, hp_gun, hp_turret, hp_torpedo, hp_mine_dropper, hp_countermeasure_dropper, hp_thruster, hp_shield_generator | client | Hardpoint type a light reports to the dealers and the inventory, as armor_hp_type. |
| `attached_fx_hp_type` | enum | none | - | one of none, internal, hp_gun, hp_turret, hp_torpedo, hp_mine_dropper, hp_countermeasure_dropper, hp_thruster, hp_shield_generator | client | Hardpoint type attached effect equipment reports to the dealers and the inventory, as armor_hp_type. |
| `heal_item_round_up_fraction` | float | 0.05 | fraction of one item | 0 to 1 | server | After applying whole nanobots or shield batteries, use one more if the remaining damage exceeds this fraction of one item's capacity. Set to 0 to repair any remainder. |

## `[EquipmentDealer]`

Declared in [NNDealer.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNDealer.cpp), [NNInventory.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNInventory.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `require_capable_hardpoint` | bool | true | - | true, false | client | Grey out and reject items without a compatible hardpoint in the weapons and equipment tabs. If disabled, require_free_hardpoint still applies. Disable both to allow purchases into the cargo hold. |
| `require_free_hardpoint` | bool | true | - | true, false | client | Under the weapons and equipment filters a good whose hardpoints are all taken (or that none takes) is refused; false sells it into the cargo hold. |
| `mount_ignores_hold_space` | bool | true | - | true, false | client | A good bought onto a free hardpoint needs no room in the cargo hold; false applies the hold-space limit to it too. |
| `mount_internal_on_buy` | bool | true | - | true, false | client | A single bought internal item (cargo-bay equipment other than nanobots and shield batteries) is mounted when nothing of its class is; false puts it into the cargo hold. |

## `[EquipmentLights]`

Declared in [CliLightEquipFX.cpp](../../src/Freelancer/Client/Space/Effects/CliLightEquipFX.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `flare_glow_scale` | float | 1 | factor | at least 0 | client | Scale the glow colour of running lights where the flare cone does not attenuate it. Colour channels above 1 overflow. |
| `light_sources_on_every_ship` | bool | false | - | true, false | client | Equipment lights of all ships light nearby surfaces: spotlights with lightsource_cone, otherwise point lights, steady even if the flare blinks. Off, only the player's ship does. |

## `[Fixes]`

Declared in [NebulaClouds.cpp](../../src/Freelancer/Client/Space/Environment/NebulaClouds.cpp), [NebulaEffect.cpp](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp), [FollowBehavior.cpp](../../src/Game/Common/AI/Behaviors/FollowBehavior.cpp), [LootBehavior.cpp](../../src/Game/Common/AI/Behaviors/LootBehavior.cpp), [SystemManager.cpp](../../src/Game/Common/AI/SystemManager.cpp), [TargetManager.cpp](../../src/Game/Common/AI/TargetManager.cpp), [ArchetypeMisc.cpp](../../src/Game/Common/Archetypes/ArchetypeMisc.cpp), [EGun.cpp](../../src/Game/Common/Equipment/EGun.cpp), [PilotPersonalities.cpp](../../src/Game/Content/NPCs/PilotPersonalities.cpp), [ServerEquip.cpp](../../src/Game/Server/Space/ServerEquip.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `nebula_cloud_dest_blend` | bool | false | - | true, false | client | Nebula clouds whose puff texture has no alpha channel blend as source plus destination times the inverse source colour. Off, as in the original, they keep the destination factor of the previous draw. |
| `nebula_shell_untinted` | bool | false | - | true, false | client | Draw the shell of a nebula exclusion zone without exclusion_tint untinted: whitish wisps in the exclusion zones of five Kusari nebulae (Ku02, Ku04). Off, as in the original, it is black and does not show. |
| `follow_engage_range` | bool | false | - | true, false | server | Value 5 of a Follow directive in a mission sets the distance from the leader within which the ship can fight and evade. In mission 2 the escorts fight up to 50 km away from the player. Off, as in the original, the distance is 400 m. |
| `npc_loot_scan_skips_unwanted` | bool | false | - | true, false | server | An NPC looking for loot skips crates it does not want or cannot take, so it collects all wanted crates in range and the player loses more loot. Off, as in the original, it stops at the first such crate. |
| `npc_loot_scan_skips_oversized` | bool | false | - | true, false | server | An NPC looking for loot skips crates of which not a single unit fits into its free hold. Off, as in the original, it can choose such a crate, cannot pull it in and stays beside it. |
| `damage_reactions_without_scanner` | bool | false | - | true, false | server | An NPC ship without a scanner reacts to damage by the percentages of its pilot. Off, as in the original, it reacts to any damage and does not stop. All stock NPC ships have a scanner. |
| `npc_attack_candidate_check` | bool | false | - | true, false | server | An NPC that passes over a player with more than player_enemy_clamp_max attackers examines the next candidate, which spreads attackers more evenly. Off, as in the original, that candidate is not compared with the clamp limits. |
| `debris_type_weights` | bool | false | - | true, false | client | Read the weights of debris_type lines below 1, so the pieces of exploding ships and stations use the listed debris: they trail smoke, stay longer and explode. Off, as in the original, such a weight counts as 0 and most pieces are plain debris. |
| `turret_aim_wraparound` | bool | false | - | true, false | client and server | Test the real aim error of a turret with an unlimited joint. Off, as in the original, any error below 180 degrees counts as aimed at a target behind the mount. On the server: NPC turrets fire less at a player who circles behind them. On the client: the missile lock timer of the player's guns stops while the barrel is off target. |
| `npc_loot_preference` | bool | true | - | true, false | server | NPCs collect the loot that loot_preference of their pilot names, of the commodities only the scan_for_cargo goods of their faction if it has any. Off, as in the original, only words in upper case count, every pilot that wants any loot also takes equipment, and the goods of the faction do not count. The stock files name loot in lower case, so NPCs then collect nothing. |
| `ammo_per_barrel` | bool | true | - | true, false | server | A shot uses one round of ammunition per projectile, so launchers with several barrels empty faster. Off, as in the original, it uses one round for any number of barrels. |

## `[FLServer]`

Declared in [FLServerView.cpp](../../src/FLServer/FLServerView.cpp), [ServerConfigDlg.cpp](../../src/FLServer/ServerConfigDlg.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `log_timestamps` | bool | true | - | true, false | server | Prefix each line of FLServer's console and of its log file with the local date and time. The original writes no time. |
| `legal_notice_ids` | int | 61485 | string id | 0 to 65535 | server | Text of ServerResources.dll shown as the legal notice in FLServer's configuration dialog. |

## `[Follow]`

Declared in [Ship.cpp](../../src/Game/Common/Objects/Ship.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `ring_radius` | float | 50 | m per ring | at least 0 | client and server | Radial spacing between rings of followers around the leader's axis. Each ring holds four ships. Ring n has a radius of n times this value. |

## `[Fonts]`

Declared in [TextRenderContext.cpp](../../src/Game/Common/Text/TextRenderContext.cpp), [FontQuality.h](../../src/include/Common/FontQuality.h).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `default_face` | text | Vibrocentric | - | any text, up to 31 characters | client | Font face of the text styles 2, 3, 6, 7, 10, 11 and so on, if fonts.ini does not set them. The other styles that fonts.ini does not set use Arial Unicode MS. |
| `quality` | enum | antialiased | - | one of system, antialiased, cleartype | client | Smoothing of the interface and text fonts: antialiased, cleartype, or system (the font smoothing Windows is set to). |

## `[Formation]`

Declared in [FormationBehavior.cpp](../../src/Game/Common/AI/Behaviors/FormationBehavior.cpp), [MatchThrottle2Idea.cpp](../../src/Game/Common/AI/Ideas/MatchThrottle2Idea.cpp), [SystemManagerFormationLeader.cpp](../../src/Game/Common/AI/SystemManagerFormationLeader.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `join_range` | float | 5000 | m | at least 0 | client and server | Distance within which a ship accepts its target as the leader of its formation. |
| `look_ahead` | float | 200 | m | at least 0 | client and server | Distance beyond its own radius at which an escort that has passed its formation slot aims, outside cruise and in trade lanes. |
| `cruise_look_ahead` | float | 500 | m | at least 0 | client and server | Distance beyond its own radius at which an escort that has passed its formation slot aims while it cruises outside a trade lane. |
| `catch_up_range` | float | 500 | m | at least 0 | client and server | Distance from its slot beyond which a formation member or follower catches up in cruise at catch_up_cruise_throttle instead of matching its leader's throttle. Trail orders use 1500. |
| `catch_up_cruise_throttle` | float | 1.2 | fraction of cruise speed | at least 0 | client and server | Cruise throttle of a formation member or follower that catches up; [AI] max_cruise_throttle caps it. |
| `follower_min_cruise_throttle` | float | 0.8 | fraction of cruise speed | at least 0 | client and server | Cruise throttle a formation member or follower keeps at least while its leader cruises at a matching throttle above 0.8. |
| `catch_up_thrusters_npc_only` | bool | true | - | true, false | client | Only NPC followers switch their thrusters on to catch up; false lets the formation and follow autopilot of the player's ship use them too. |
| `leader_waits_for_escorts` | bool | true | - | true, false | client and server | Slow down when escorts fall behind and wait for them before engaging cruise. Disable to let the leader cruise at any time and fly at the slowest escort's full speed. |
| `leader_min_speed_fraction` | double | 0.5 | fraction | 0 to 1 | client and server | Minimum speed and turn rate while waiting for escorts, as a fraction of the slowest escort's speed and turn rate. |

## `[Gates]`

Declared in [GateLocks.cpp](../../src/Game/Content/SpaceSupport/GateLocks.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `player_gate_locks` | bool | true | - | true, false | server | A gate locked for one player (by a mission or the player's saved game) refuses that player's ship; false lets the ship through (gates locked for every player stay locked). |

## `[Gauges]`

Declared in [HUD_Core.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Core.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `power_colour` | colour | 167, 161, 94, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Colour of the power (energy) gauge. |
| `shield_colour` | colour | 62, 61, 181, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Colour of the shield gauge. |
| `hull_colour` | colour | 120, 42, 51, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Colour of the hull gauge. |
| `chip_half_height` | double | 0.00520833333 | screen heights | 0 to 1 | client | Half the height of the power, shield and hull gauge chips. |
| `chip_step` | double | 0.0106811523 | 4:3 screen widths | 0 to 1 | client | Distance from one gauge chip to the next; a gauge is 16 steps long. |
| `chip_fill` | double | 0.8 | steps | at least 0 | client | Width of a gauge chip as a fraction of the step; 1 leaves no gap. |
| `speed_text_max` | int | 99999 | m/s | any | client | Display dashes above this speed. Original: 999. |
| `cruise_speed_text_cap` | float | 99999 | m/s | at least 0 | client | Highest speed shown during cruise; a faster ship shows this value. Original: 300. |

## `[Goto]`

Declared in [GotoBehavior.cpp](../../src/Game/Common/AI/Behaviors/GotoBehavior.cpp), [DirectiveOps.cpp](../../src/Game/Common/AI/DirectiveOps.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `cruise_min_distance` | float | 1750 | m | at least 0 | client and server | Clearance to the destination above which a goto, a dock approach or the player's autopilot engages cruise. |
| `default_tether_near_range` | float | 200 | m | 0 to 500 | server | Near range of the tether of a goto order that names a tether object but no ranges of its own; a guide also keeps its escort within it. At most the far range, 500. |

## `[Graphics]`

Declared in [ArchLod.cpp](../../src/Freelancer/Client/Common/Graphics/ArchLod.cpp), [MaterialLib.cpp](../../src/Freelancer/Client/Common/Graphics/MaterialLib.cpp), [EngineSettings.cpp](../../src/Freelancer/Client/Core/EngineSettings.cpp), [FrameTimer.cpp](../../src/Freelancer/Client/Core/FrameTimer.cpp), [RenderMgr.cpp](../../src/Freelancer/Client/Core/RenderMgr.cpp), [CharacterObject.cpp](../../src/Freelancer/Client/GameFlow/CharacterObject.cpp), [RTCSlider.cpp](../../src/Game/Common/Core/RTCSlider.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `lod_range_scale` | float | 15 | factor | at least 0 | client | Factor on all LODranges distances of ships, solars and equipment, applied at load. Above 1 detailed models stay visible farther away. If the detail slider would raise a last range from below to above 15000 m, all ranges are capped at 15000 m. Original: 1. |
| `low_detail_texture_size` | int | 8192 | pixels | at least 0 | client | Maximum texture width and height with the option for high detail textures off. Larger textures are halved until they fit. 0 loads all textures at full size. Original: 128. |
| `single_lod_draw_distance` | float | 1000000 | m | at least 0 | client | Draw distance of objects with a single level of detail (sphere planets, suns). Multiplayer advantage: planets and suns drawn farther away. |
| `texture_mag_filter` | enum | anisotropic | - | one of point, linear, anisotropic | client | Default filter for magnified textures; materials that set their own keep it. A card without anisotropic filtering uses linear. Original: linear. |
| `texture_min_filter` | enum | anisotropic | - | one of point, linear, anisotropic | client | Default filter for minified textures; materials that set their own keep it. A card without anisotropic filtering uses linear. Original: linear. |
| `texture_mip_filter` | enum | linear | - | one of none, point, linear | client | Filter between mipmap levels (linear: trilinear filtering; point: the nearest level). Original: point. |
| `max_anisotropy` | int | 16 | - | 1 to 16 | client | Default degree of anisotropic filtering; takes effect with an anisotropic filter. A value above the card's maximum uses that maximum. Original: 1. |
| `adapter` | int | 0 | adapter number | at least 0 | client | Monitor of the fullscreen and borderless modes; 0 is the primary display, also used for an invalid index. Windows places framed windows. The memory test at start always checks the primary adapter. |
| `multisample_count` | int | 4 | samples per pixel | 0 to 16 | client | Anti-aliasing samples per pixel (2, 4, 8 or 16 on most cards); 0 (the original) or 1 for none. If the card does not offer the count, the game logs it and uses the next lower one it offers. Applied when the display mode is set. |
| `vsync` | bool | true | - | true, false | client | Frames are shown on the monitor's vertical blank. false shows each frame at once, which allows tearing and a frame rate above the monitor's refresh rate. Takes effect when the display mode is set. |
| `frame_cap_sleep` | bool | false | - | true, false | client | While the frame-rate cap holds the next frame back, the game sleeps 1 ms between its checks of the time; the original sleeps too. false checks without sleeping, which keeps one processor core fully busy. |
| `gamma_min` | double | 0.75 | gamma | at least 0.1 | client | Display gamma with the gamma slider of the options at its lowest setting; the slider adds 0 to 1. Takes effect in full screen and in a window. Original: 1. |
| `character_detail_scale` | float | 15 | factor | at least 0.01 | client | Factor on the distances at which characters in bases and cutscenes switch to simpler models or disappear. Higher values preserve detail farther away. Original: 1. |
| `max_fps` | float | 200 | frames per second | at least 1 | client | Frame-rate limit of the client, in space, in bases and in cutscenes. The original limits bases and cutscenes to 20 or 30 fps (fps_20_cap and fps_30_cap in rtcslider.ini); the decomp ignores these two settings. |

## `[Group]`

Declared in [FormationBehavior.cpp](../../src/Game/Common/AI/Behaviors/FormationBehavior.cpp), [FLChatServer.cpp](../../src/Game/Server/FLChatServer.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `formation_with_hostile_members` | bool | true | - | true, false | client | Allow players to join a group member's formation even if faction reputation makes the leader hostile. The original game refuses these requests. |
| `max_members` | int | 8 | players | at least 1 | server | Most players in one multiplayer group. |
| `block_invites_on_mission` | bool | true | - | true, false | server | A player on a group mission can neither be invited into a group nor accept an invitation. Off: both are allowed, and one group can hold members of different missions. |

## `[Hud]`

Declared in [KeyMap.cpp](../../src/Freelancer/Client/Interface/KeyMap.cpp), [Win3D.cpp](../../src/Freelancer/Client/Interface/Win3D.cpp), [HUDHazardWarning.cpp](../../src/Freelancer/Client/Space/HUD/HUDHazardWarning.cpp), [HUDTargetableObjectsOffScreen.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjectsOffScreen.cpp), [HUD_ContactList.cpp](../../src/Freelancer/Client/Space/HUD/HUD_ContactList.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `hide_key` | int | 0 | virtual-key code | 0 to 254 | client | Virtual-key code (123: F12; 0: none) of the key that hides the HUD, or on a base the whole interface. The second press hides the cursor, the third shows both. Press it without Shift, Ctrl or Alt. It loses any keymap.ini binding. |
| `other_buttons_through_windows` | bool | false | - | true, false | client | Mouse buttons other than the left one pass through HUD and menu windows to their key bindings, unless a window holds the mouse (a dragged slider, an open list). Multiplayer advantage: firing over a HUD window. |
| `jump_hole_voice` | bool | true | - | true, false | client | The ship's computer says "Anomaly detected" when the player discovers a jump hole; false is silent, as in the original. |
| `offscreen_arrow_fade_distance` | float | 1500 | m | at least 0 | client | Distance beyond which the off-screen arrow of a contact that is neither the target nor loot fades out, by 0.001 per metre. |
| `default_radar_range` | float | 2500 | m | at least 0 | client | Radar range of a ship without a scanner. A scanner whose range is below it limits the contact list, the cursor and the pick to its range; a scanner at or above it does not. |
| `player_name_drop` | double | 0.004 | interface units | any | client | Vertical offset below other names for player names in the contact list and target panel. |

## `[InfoCard]`

Declared in [NNHelp.cpp](../../src/Freelancer/Client/NeuroNet/NNHelp.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `base_commodities` | bool | true | - | true, false | client | The information window and the nav map's infocard list the commodities a visited base sells and buys. |
| `base_equipment` | bool | true | - | true, false | client | The information window and the nav map's infocard list the equipment a visited base sells. |
| `base_ships` | bool | true | - | true, false | client | The information window and the nav map's infocard list the ships a visited base sells. |

## `[Interface]`

Declared in [MiscUtil.cpp](../../src/Freelancer/Client/Common/MiscUtil.cpp), [NavBar.cpp](../../src/Freelancer/Client/GameFlow/NavBar.cpp), [ButtonMontage.cpp](../../src/Freelancer/Client/Interface/Controls/ButtonMontage.cpp), [NNButtonControl.cpp](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp), [NNTextControl.cpp](../../src/Freelancer/Client/Interface/Controls/NNTextControl.cpp), [UIPulse.cpp](../../src/Freelancer/Client/Interface/Controls/UIPulse.cpp), [WireControls.cpp](../../src/Freelancer/Client/Interface/Controls/WireControls.cpp), [UITextMsgButton.cpp](../../src/Freelancer/Client/Interface/UIPage/UITextMsgButton.cpp), [NNMainButton.cpp](../../src/Freelancer/Client/NeuroNet/NNMainButton.cpp), [NNPause.cpp](../../src/Freelancer/Client/NeuroNet/NNPause.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `sector_letter_first` | bool | true | - | true, false | client | Sector names put the column letter before the row number ('Sector C4'); false, as in the original, writes the number first ('Sector 4C'). |
| `base_bar_animation_time` | float | 0.3 | s | 0.001 to 60 | client | Time the navigation bar on a base takes to slide and scale its buttons and service tabs in and out. |
| `icon_texture_inset` | float | 0.00390625 | texture coordinates | at least 0 | client | Amount cut from each side of a button icon's texture tile before it is drawn; at half the tile's size or more the icon turns mirrored. |
| `button_selected_colour` | colour | 255, 255, 0, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Colour of a selected 3D button (or one lit while pressed); its glow stays yellow. |
| `action_button_selected_colour` | colour | 255, 255, 0, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Colour of a selected 3D button marked action_button (in its control's ini or by the code that creates it); its glow stays yellow. |
| `typing_sound` | bool | true | - | true, false | client | Loop the typing sound while arrival captions and target names appear letter by letter. |
| `smooth_text_blink` | bool | true | - | true, false | client | A blinking text (such as the highlighted buttons of the menus) pulses smoothly like the other highlighted controls. Off, as in the original, it switches between two colours every second. |
| `hud_colour` | colour | 135, 195, 224, 192 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Colour of the HUD frames, the steering arrows, the target view tint and the tooltip and rollover borders. |
| `main_colour` | colour | 135, 195, 224, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Main colour of the NeuroNet interface: idle buttons and texts, and one end of the hover pulse. |
| `highlight_colour` | colour | 245, 234, 82, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Highlight colour of the NeuroNet interface: selected entries, highlighted texts and the other end of the hover pulse. |
| `disabled_colour` | colour | 128, 128, 128, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Colour of inactive buttons and texts of the NeuroNet interface. |
| `wire_line_width` | float | 0.003 | screen units | at least 0 | client | Width of the lines that frame the NeuroNet panels (the wire boxes). |
| `menu_button_text_colour` | colour | 135, 195, 224 | - | r, g, b, each 0 to 255 | client | Start menu button text colour when the pointer is elsewhere. |
| `menu_button_disabled_text_colour` | colour | 128, 128, 128 | - | r, g, b, each 0 to 255 | client | Text colour for disabled start menu buttons. |
| `neuronet_bar_animation_time` | float | 0.3 | s | 0.001 to 60 | client | Time the NeuroNet button bar in space takes to slide and scale its buttons in and out. |
| `pause_menu_in_space_multiplayer` | bool | true | - | true, false | client | Allow the multiplayer pause menu to open in space. Off, it opens only on bases. |

## `[Inventory]`

Declared in [DealerEquipStats.cpp](../../src/Freelancer/Client/NeuroNet/Economy/DealerEquipStats.cpp), [NNInventory.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNInventory.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `equipment_stats` | bool | true | - | true, false | client | An item's infocard in the inventory and dealer windows lists the values of its archetype (damage, range, capacity, ...); false leaves them out. |
| `extra_equipment_stats` | bool | true | - | true, false | client | With equipment_stats on, the infocards also list values of power plants, engines, scanners, tractor beams and armour; the original does not. Items with a non-breaking space in the name show n/a. The text is English in every language version. |
| `cargo_space_decimals` | bool | false | - | true, false | client | The cargo bar's tooltip shows free and total cargo space with decimals (as 12.5) instead of cut to whole units; the text of string 1179 stays, its %d are shown as decimals. |
| `class_in_item_name` | bool | true | - | true, false | client | Weapon and equipment rows of the inventory and dealer lists add " (Class n)" to the item's name, n from its hardpoint type. |
| `mount_toggle` | bool | true | - | true, false | client | Rows of the inventory list have a toggle that mounts or unmounts the item; false hides it. |

## `[JumpGate]`

Declared in [LaunchAction.cpp](../../src/Game/Common/Objects/LaunchAction.cpp), [SrvSolar.cpp](../../src/Game/Server/Space/SrvSolar.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `arrival_glide_per_second` | float | 2000 | m per s of jump-in time | at least 0 | client and server | Distance behind the arrival point, per second of the jump-in, from which an arriving ship glides in, slowing to rest at the point. |
| `arrival_distance_behind` | float | 350 | m | at least 0 | server | Distance from a jump gate or jump hole at which a ship arriving through it appears, on the side that the gate faces (in stock systems towards the centre of the system). Too small a value places ships inside the gate's hull. |
| `arrival_ring_radius` | double | 500 | m | at least 0 | server | Radius of the ring round a jump gate's or jump hole's axis on which an arriving ship appears at a random point. 0 puts every arrival on the same point. |

## `[Launch]`

Declared in [LaunchBehavior.cpp](../../src/Game/Common/AI/Behaviors/LaunchBehavior.cpp), [LaunchAction.cpp](../../src/Game/Common/Objects/LaunchAction.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `exit_bay_throttle_scale` | float | 15 | factor | at least 0.01 | client and server | Throttle scale of a ship flying out of a bay on a launch path that is not straight. |
| `berth_exit_throttle` | float | 0.5 | fraction of full throttle | 0 to 1 | client and server | Engine throttle a ship launched from a station berth sets as it leaves the fly-out point. |
| `manual_launch` | bool | false | - | true, false | client and server | The pilot controls the ship inside the bay at once; no launch autopilot. The launch counts as complete at that moment, so missions go on and the bay is free. Multiplayer advantage: control of the ship inside the bay. |
| `ring_exit_throttle` | float | 1 | fraction of full throttle | 0 to 1 | client and server | Throttle a ship has when its launch from a docking ring ends. |

## `[LeadMarks]`

Declared in [HUDTargetableObjects.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjects.cpp), [HUDTargetableObjectsAlerts.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjectsAlerts.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `selected_target` | enum | not_solars | - | one of always, not_solars, never | client | Lead mark of the selected target: always (solars too), not_solars (ships, loot, missiles, mines and other objects that are no solar), never. |
| `other_contacts` | enum | hostile | - | one of all, hostile, missiles_only | client | Contacts on screen with a lead mark. hostile: hostile ships and mines. all: every ship and object except missiles. Missiles that home in on the player always have one. Multiplayer advantage (all): marks on every ship. |
| `line_width` | float | 2 | pixels | 0 to 100 | client | Width of the horizontal and the vertical line of a lead-fire mark's cross. |
| `colour` | colour | 191, 29, 29, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Colour of the lead-fire marks' crosses; their edges take the same colour at alpha 0. |

## `[Lighting]`

Declared in [EngineLight.cpp](../../src/Freelancer/Client/Common/Graphics/EngineLight.cpp), [SceneObjDraw.cpp](../../src/Freelancer/Client/Space/SceneObjDraw.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `ambient_tint` | colour | 255, 255, 255 | - | r, g, b, each 0 to 255 | client | Tint of the ambient light the game sets for cutscenes, the ship views of the dealers, the jump tunnel, asteroid fields and the comm window: each channel is scaled by the tint's value / 255. |
| `room_ambient_scale` | double | 1 | factor | 0 to 100 | client | Brightness factor of the ambient light of lit objects in base rooms: the room's ambient plus the ambient parts of the nearest lights; each colour channel stays at most 255. |
| `object_light_count` | int | 10 | lights | 1 to 10 | client | Maximum lights per object, at most what the graphics device supports (8 on most). The client takes nearby system and effect lights by range, longest first, so the light of shots and explosions is dropped first. Original: 4. |

## `[Log]`

Declared in [EngineSettings.cpp](../../src/Freelancer/Client/Core/EngineSettings.cpp), [Main.cpp](../../src/Freelancer/Client/Core/Main.cpp), [LocationController.cpp](../../src/Freelancer/Client/GameFlow/LocationController.cpp), [EqObj.cpp](../../src/Game/Common/Objects/EqObj.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `stream_source_errors` | bool | true | - | true, false | client | A failed vertex stream bind in the renderer is written to FLSpew.txt. |
| `spew_log` | bool | true | - | true, false | client | The game writes its log FLSpew.txt into the user's local data folder; false writes none, and crash reports then contain no log. |
| `spew_file` | text | FLSpew.txt | - | a file or folder name, no path, up to 63 characters | client | File name of the game's log in the user's local data folder. |
| `spew_collapse_repeats` | bool | true | - | true, false | client | Summarise repeated messages or pairs in FLSpew.txt and the optional console. Errors and fatal messages always appear in full. The original writes every message. |
| `spew_timestamps` | bool | true | - | true, false | client | Prefix each client log message in FLSpew.txt and the optional console with the local date and time, including milliseconds. The original writes no time. |
| `spew_to_console` | bool | false | - | true, false | client | The game opens a console window at start and writes its log lines there too, whether or not spew_log writes the file. Closing that window ends the game. |
| `warn_missing_start_location` | bool | false | - | true, false | client | Warn, as the original does, when the local server supplies no start room and the client uses the base's default room. |
| `warn_internal_on_hardpoint` | bool | false | - | true, false | client and server | Warn, as the original does, when the game ignores a hardpoint on internal equipment. |

## `[Loot]`

Declared in [SpaceSupport.cpp](../../src/Game/Content/SpaceSupport/SpaceSupport.cpp), [PlayerData.cpp](../../src/Game/Server/PlayerData.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `phantom_loot_excludes_nomads` | bool | true | - | true, false | server | NPC ships of the Nomads (fc_n_grp) drop no phantom loot; false gives them phantom loot like every other NPC ship. |
| `wreck_loot_once` | bool | true | - | true, false | server | A wreck a player has already looted drops no cargo for that player again. Off: only the wreck's own visit value decides, so story wrecks can be looted again in later sessions. |

## `[MainMenu]`

Declared in [MenuNavState.cpp](../../src/Freelancer/Client/Interface/Pages/MenuNavState.cpp), [TypeSelect.cpp](../../src/Freelancer/Client/Interface/Pages/TypeSelect.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `show_single_player_buttons` | bool | true | - | true, false | client | The main menu shows NEW GAME and LOAD GAME; false leaves their places in the column empty. |
| `show_multiplayer_button` | bool | true | - | true, false | client | The main menu shows MULTIPLAYER; false leaves its place in the column empty. |
| `version_format_ids` | int | 1271 | string id | 0 to 1048575 | client | Format string for the main menu and server list version. Include two %d placeholders for the major and minor numbers. |
| `intro_bases` | int | 3 | bases | 0 to 99 | client | Number of intro bases the main menu picks its scene from at random: Intro1_Base up to IntroN_Base of universe.ini. 0 counts them from Intro1_Base on up to the first that is missing. |
| `new_intro_each_visit` | bool | true | - | true, false | client | Each return to the main menu picks a new intro scene at random; false, as in the original, keeps the one picked at startup for the whole session. |
| `show_online_notice` | bool | false | - | true, false | client | MULTIPLAYER in the main menu shows the online-play notice until it has been accepted once per run, as in the original; false skips the notice. |
| `multiplayer_server_list` | enum | ask | - | one of ask, lan, internet | client | Server list MULTIPLAYER opens: ask (the LAN or INTERNET prompt), lan or internet (without the prompt). |

## `[Market]`

Declared in [BaseMarket.cpp](../../src/Freelancer/Client/NeuroNet/Economy/BaseMarket.cpp), [NNCommodityByBase.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNCommodityByBase.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `max_good_price` | float | 9999999 | credits | at least 0 | client | Highest unit price of a good at a base; higher prices are cut to it, but not in the player's worth. Keep the default in multiplayer: the server checks purchases with the default. |
| `default_stock` | int | 2130706432 | units | at least 0 | client | Stock the client gives a good whose market entry has a minimum stock other than 0 and a maximum stock above 0; buying lowers it until the next docking. 0 hides such goods. |
| `stock_from_market_file` | bool | false | - | true, false | client | Use the maximum stock in each market entry instead of default_stock. The client restocks on docking. The server does not track stock. |
| `base_price_list` | bool | true | - | true, false | client | A commodity's infocard and trade route window list every visited base with a market for it, with its price and whether it sells the commodity; false leaves both lists empty. |
| `hidden_base_name_ids` | int list | 261159, 261166, 261160, 60225, 60223, 196842, 196690, 196764, 196765, 196799 | string id | up to 64 values, each 0 to 1048575 | client | Bases, by the string ID of their name, that a commodity's infocard and trade route window leave out; bases without a name are always left out. Up to 64 values. |

## `[Mine]`

Declared in [Mine.cpp](../../src/Game/Common/Objects/Mine.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `inherit_angular_velocity` | bool | true | - | true, false | client and server, must match | On: a dropped mine spins with the angular velocity of the ship that dropped it. Off: it leaves without spin. |

## `[Missiles]`

Declared in [Projectile.cpp](../../src/Game/Common/Objects/Projectile.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `seeker_fov_check` | bool | true | - | true, false | server | On: a guided missile keeps its target only while the target is inside its seeker cone (seeker_fov_deg) and range. Off: the range alone counts, so a missile turns back for a target behind it. |

## `[Missions]`

Declared in [MissionNNPath.cpp](../../src/Game/Content/Missions/MissionNNPath.cpp), [MissionScript.cpp](../../src/Game/Content/Missions/MissionScript.cpp), [PubSpace.cpp](../../src/Game/Server/Space/PubSpace.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `nav_path_target_margin` | float | 200 | m | at least 0 | server | Distance added to the target radius of a story mission's path objective; a player nearer the target than the sum gets no path. |
| `fail_on_friendly_fire` | bool | true | - | true, false | server | A story mission fails when the player attacks a friendly or neutral object the mission does not exempt. |
| `play_space_scripts` | bool | true | - | true, false | server | Play mission cutscenes in space, including camera movements, effects and audio. Disabling them leaves related mission actions active, such as temporary invulnerability and NPC silence. |

## `[Mouse]`

Declared in [Mouse.cpp](../../src/Freelancer/Client/Common/Mouse.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `speed_min` | float | 0.25 | factor | at least 0 | client | Mouse speed multiplier with the mouse speed slider of the options at its lowest setting. |
| `speed_span` | float | 1.75 | factor | at least 0 | client | How much the mouse speed multiplier rises from the lowest to the highest setting of the mouse speed slider (speed_min + speed_span at the top). |
| `cursor_speed` | double | 0.00125 | surface widths per count | at least 0 | client | Cursor movement per mouse count as a fraction of the screen width, multiplied by the mouse speed option (0.00125 moves 1 pixel per count at 800 pixels). |
| `hide_cursor_outside_window` | bool | true | - | true, false | client | In a window the game's cursor is not drawn while it is outside the window, and the Windows cursor is shown only outside it, which stops it flickering at the window's edges. Off, as in the original, the game's cursor is drawn there too. |
| `touchpad_scrolling` | bool | false | - | true, false | client | Use Windows wheel events to support touchpads that DirectInput misses. Mouse wheel scrolling still works. |
| `confine_cursor` | bool | false | - | true, false | client | In a framed or borderless window, false keeps the cursor inside only during mouse flight. Set true to keep it inside whenever the game has focus. Exclusive full screen always keeps it inside. |

## `[NavMap]`

Declared in [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp), [NNNavMapDraw.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMapDraw.cpp), [NNNavMapPanels.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMapPanels.cpp), [HUDTargetBase.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetBase.cpp), [Solar.cpp](../../src/Game/Common/Objects/Solar.cpp), [Universe.cpp](../../src/Game/Common/Universe/Universe.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `view_switch_time` | float | 0.4 | s | at least 0.001 | client | Length of the fade between the universe and a system view. |
| `zoom_in_time` | float | 1.5 | s | at least 0.001 | client | Length of the zoom into the system map on a click. |
| `zoom_out_time` | float | 1.5 | s | at least 0.001 | client | Length of the zoom back out to the whole system map. |
| `zoom_factor` | double | 8.6 | times | at least 0.001 | client | Magnification of the zoomed system map; the map mesh, the items and the grid labels follow it. |
| `zoomed_pan_limit` | float | 0.5 | map sizes | at least 0 | client | How far the zoomed system map can be dragged from its centre, as a fraction of the map's size. |
| `grid_letter_start_x` | float | -0.279 | screen units | any | client | x of the grid letter A under the system map; the letters B to H follow at grid_label_spacing. |
| `grid_number_start_y` | float | 0.252 | screen units | any | client | y of the grid number 1 left of the system map; the numbers 2 to 8 follow downwards at grid_label_spacing. |
| `grid_label_spacing` | float | 0.07 | screen units | any | client | Distance between neighbouring grid letters and grid numbers. |
| `grid_letter_y` | float | -0.294 | screen units | any | client | y of the row of grid letters under the system map. |
| `grid_number_x` | float | -0.309 | screen units | any | client | x of the column of grid numbers left of the system map. |
| `grid_letter_min_x` | float | -0.31 | screen units | any | client | A grid letter moved left of this x by zoom or drag is hidden. |
| `grid_letter_max_x` | float | 0.23 | screen units | any | client | A grid letter moved right of this x by zoom or drag is hidden. |
| `grid_number_min_y` | float | -0.257 | screen units | any | client | A grid number moved below this y by zoom or drag is hidden. |
| `grid_number_max_y` | float | 0.274 | screen units | any | client | A grid number moved above this y by zoom or drag is hidden. |
| `pick_box_half_width` | float | 0.35 | screen units | at least 0 | client | Half width of the nav map window's click area; clicks inside it do not reach the space view behind it. |
| `pick_box_half_height` | float | 0.33 | screen units | at least 0 | client | Half height of the nav map window's click area. |
| `system_name_x` | float | -0.274 | screen units | any | client | x of the system or universe name under the map. |
| `system_name_y` | float | -0.252 | screen units | any | client | y of the system or universe name under the map. |
| `label_top_limit` | float | -0.198 | screen units | any | client | Upper edge for object names on the map, with the sign reversed (-0.198: y = 0.198). A name whose top is above it is moved a few pixels or left out. |
| `label_bottom_limit` | float | 0.192 | screen units | any | client | Lower edge for object names on the map, with the sign reversed (0.192: y = -0.192). A name whose bottom is below it is moved a few pixels or left out. |
| `universe_map_stretch_x` | double | 1.175 | factor | any | client | Horizontal stretch of the universe map's background mesh and of the legend mesh. |
| `universe_map_stretch_y` | double | 1.5 | factor | any | client | Vertical stretch of the universe map's background mesh and of the legend mesh. |
| `universe_pos_scale` | float | 0.06666667 | per pos unit | any | client | Scale from a universe.ini [system] pos to a fraction of universe_map_span on the universe map. |
| `universe_map_span` | float | 200000 | map units | any | client | Universe map width that the scaled [system] positions span. |
| `universe_map_offset` | float | 100000 | map units | any | client | Shift subtracted from a system's scaled x and y on the universe map, for the systems and the player marker. |
| `universe_map_lift` | float | 5000 | map units | any | client | Extra shift added to a system's vertical place on the universe map, for the systems and the player marker. |
| `universe_map_extent` | float | 112000 | map units | at least 1 | client | Half width and half height of the universe map in map units; systems outside it are pinned to its edge. |
| `universe_map_scale` | float | 1 | factor | at least 0.001 | client | Scale of the item positions on the universe map. |
| `jump_link_width` | float | 0.005 | screen units | at least 0 | client | Half width of a jump connection band on the universe map (route bands keep their width). |
| `universe_star_size_min` | int | 3000 | map units | 0 to 2000000000 | client | Smallest rest size of a system's star on the universe map. |
| `universe_star_size_range` | int | 2000 | map units | 0 to 65537 | client | Random spread added to universe_star_size_min per star. |
| `universe_star_pulse` | bool | true | - | true, false | client | The stars on the universe map pulse in size, each at a random phase and rate; false keeps them still. |
| `universe_star_pulse_rate` | float | 0.01 | cycles per second | 0 to 10 | client | Pulse speed per step of a star's random rate (1 to 100 steps). |
| `universe_star_highlight_moves` | bool | true | - | true, false | client | The flickering highlight moves to another random star of the universe map every 0.1 to 2.1 s; false keeps it where it starts. |
| `system_map_extent` | float | 112000 | map units | at least 1 | client | Half width and half height of the system map in map units; objects outside it are pinned to its edge. |
| `draw_trade_lanes` | bool | true | - | true, false | client | The system map draws the trade lanes as animated bands. |
| `trade_lane_frame_time` | float | 0.06666667 | s | at least 0 | client | Time per frame of the trade lane band animation on the system map. |
| `player_marker_limit` | float | 112000 | map units | at least 0 | client | Beyond this distance from the map centre on either axis the player marker is pinned to the edge and turns into an arrow. |
| `group_position_poll_interval` | float | 1 | s | at least 1 | client | Interval between requests for group members' positions while the multiplayer nav map is open. Original: 30. |
| `universe_star_tint` | enum | random | - | one of random, red, green, blue, cyan, magenta, yellow, grey | client | Colour the stars of the universe map pulse in: random (each star its own), or one of red, green, blue, cyan, magenta, yellow, grey for all. |
| `filter_tooltip_ids` | int list | 1235, 1236, 1313, 1358, 1359, 967 | string id | 6 values, each 0 to 1048575 | client | Tooltips of the nav map's filter buttons, 6 values: physical, political, patrol paths, legend, mineable zones, known bases. |
| `jump_link_colour` | colour | 0, 64, 128, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Colour of a jump connection on the universe map along its centre line; the band fades to jump_link_edge_colour at its sides. |
| `jump_link_edge_colour` | colour | 0, 16, 32, 0 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Colour of a jump connection on the universe map at the sides of its band. |
| `filter_title_ids` | int list | 1338, 1339, 1340, 1341, 1360, 1361, 1, 968 | string id | 8 values, each 0 to 1048575 | client | Title of the nav map per filter, 8 values: physical, political, patrol paths, missions, legend, mineable zones, infocard, known bases. |
| `sector_row_offset` | float | 2700 | nav map units | -10000000 to 10000000 | client | Added to a position's scaled z before its sector row is looked up for the sector text (target info, nav map); the drawn grid stays. |
| `sector_start` | float | -99999 | nav map units | -10000000 to 10000000 | client | Lower edge of the first sector row and column of the sector text. |
| `sector_size` | float | 33333 | nav map units | 1 to 10000000 | client | Width of a sector row and column of the sector text; eight bands follow sector_start, positions past them name the last. |
| `tradelane_rings_start_known` | bool | true | - | true, false | client | Trade lane rings count as visited in space from the start, like suns, whatever their visit line says. Off, only after the player came near. Multiplayer advantage: names of rings not yet visited. |
| `tradelane_rings_visited` | bool | false | - | true, false | client | Every trade lane ring that names a next ring starts as visited on the nav map; a later visit line of the object overrides it. Multiplayer advantage: the lane network is on the map before the player flies it. |
| `star_forces_visit` | bool | true | - | true, false | client | On: an object with a star line is visited on the nav map whatever its visit line says. Off: a visit line after the star line wins. |

## `[Network]`

Declared in [Transport.cpp](../../src/Network/RemoteClient/Transport.cpp), [RemoteServerConnection.cpp](../../src/Network/RemoteServer/RemoteServerConnection.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `max_server_packet_size` | int | 102400 | bytes | 10240 to 16777216 | server | Maximum size of an outgoing server packet. The server skips larger packets, for example character records with extensive cargo or visit lists. |
| `max_client_packet_size` | int | 10240 | bytes | 10240 to 16777216 | client | Maximum size of a packet sent by the client. The client skips larger packets. |

## `[NPC]`

Declared in [AIFireControl.cpp](../../src/Game/Common/AI/AIFireControl.cpp), [BuzzBehavior.cpp](../../src/Game/Common/AI/Behaviors/BuzzBehavior.cpp), [FormationBehavior.cpp](../../src/Game/Common/AI/Behaviors/FormationBehavior.cpp), [TargetManager.cpp](../../src/Game/Common/AI/TargetManager.cpp), [EGun.cpp](../../src/Game/Common/Equipment/EGun.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `gun_burst_pauses` | bool | true | - | true, false | server | NPC guns pause between bursts for the pilot's gun_fire_no_burst_interval_time; false lets them fire on every refire tick. |
| `gun_fire_cone_angle` | float | 3 | degrees | 0.001 to 180 | server | Half-angle of the cone around a gun's direction in which an NPC gun or auto turret counts as pointing at its target and fires. |
| `buzz_target_types` | flags | fighter, freighter | - | any of fighter, freighter, gunboat, cruiser, transport, capital, mining, separated by commas, or an empty value | server | Ship types of a target NPCs make head-on and pass-by runs at (the buzz behaviour); an empty list turns the runs off. |
| `hostile_attitude` | float | -0.6 | attitude (-1 to 1) | -1 to 1 | client and server | Attitude at or below which a ship counts as hostile when a ship picks a formation leader and when a capital ship gathers the positions of hostile ships. The other hostility tests keep -0.6. |
| `target_scan_range` | float | 5000 | m | at least 0 | server | Radius within which an NPC looks for hostile ships to attack; attack_preference ranges apply only to ships inside it. A pilot's range threshold uses two thirds or one third of it. |
| `player_enemy_clamp_min` | int | 2 | ships | at least 0 | server | An NPC attacks a player before its other candidates when fewer than this many enemies target the player. Act_PlayerEnemyClamp of a mission replaces the value for the rest of the session. |
| `player_enemy_clamp_max` | int | 2 | ships | at least 0 | server | An NPC passes over a player that more than this many enemies target while it has other candidates. Act_PlayerEnemyClamp of a mission replaces the value for the rest of the session. |
| `player_enemy_clamp` | bool | true | - | true, false | server | NPCs apply player_enemy_clamp_min and player_enemy_clamp_max when they choose a player to attack; false picks among the candidates at random. |
| `player_matches_as_fighter_freighter` | bool | true | - | true, false | server | A player's ship matches an NPC's attack_preference entries as a fighter or freighter whatever it is; false matches it by its own ship type. |
| `fire_only_when_aimed` | bool | true | - | true, false | server | On: an NPC fires a gun or launches a missile only while the weapon has a lock target inside its fire cone (a turret: inside its joint limits). Off: every weapon counts as aimed at the NPC's target. |

## `[NpcLife]`

Declared in [SystemInfo.cpp](../../src/Game/Content/Universe/SystemInfo.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `persist_distance_sp` | float | 2500 | m | at least 0 | server | In single player, NPC lifetimes stop counting down within this radius of the player. Outside it, the countdown accelerates with distance. |
| `persist_distance_mp` | float | 6500 | m | at least 0 | server | In multiplayer, NPC lifetimes stop counting down within this radius of any player. Outside it, the countdown accelerates with distance. Original: 2500. |
| `lane_end_persist_distance_sp` | float | 4000 | m | at least 0 | server | Keep NPCs alive within this radius of the exit ring while the player travels through the trade lane in single player. |
| `lane_end_persist_distance_mp` | float | 4000 | m | at least 0 | server | Keep NPCs alive within this radius of the exit ring while any player travels through the trade lane in multiplayer. |

## `[NpcNames]`

Declared in [NpcNames.cpp](../../src/Game/Content/NPCs/NpcNames.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `freighters_named_like_fighters` | bool | true | - | true, false | server | NPC freighters get pilot names like fighters; false gives them the ship name, large ship designation and large ship name of capital ships (only in factions with large_ship_names). |

## `[NpcReputation]`

Declared in [CombatReputation.cpp](../../src/Game/Content/NPCs/CombatReputation.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `ally_hostility_range` | float | 5000 | m | at least 0 | server | Reach of the scan that turns NPCs hostile to whoever is hostile to their friends: objects within this of a player ship (at most 32), and friends and foes within this of each other. |
| `ally_attitude` | float | 0.6 | attitude | -1 to 1 | server | Attitude at or above which that scan counts an NPC as the friend of another. |
| `ally_hostility_immune_attitude` | float | 1 | attitude | -1 to 2 | server | Attitude at or above which that scan never turns an NPC hostile to a party; above 1 no attitude protects. |
| `friendly_fire_attitude` | float | 1 | attitude | -1 to 2 | server | Attitude of a damaged ship or base towards the attacker at or above which the damage does not provoke it; above 1 every hit provokes. |

## `[NpcSpawn]`

Declared in [SpaceSupport.cpp](../../src/Game/Content/SpaceSupport/SpaceSupport.cpp), [SpawnPlacement.cpp](../../src/Game/Content/SpaceSupport/SpawnPlacement.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `exclusion_spheres` | bool | true | - | true, false | server | NPC spawns keep out of the exclusion spheres around players, spawn points, missions and random-mission vignettes; false lets them appear inside every such sphere. |
| `arrival_radius_min` | double | 100 | m | at least 0 | server | Nearest distance from the player at which an arriving cruise formation appears; also the sphere around the player that no arrival may enter. |
| `arrival_radius_max` | double | 1875 | m | at least 0 | server | Farthest distance from the player at which an arriving cruise formation appears; below arrival_radius_min it counts as equal. |
| `spawn_radius` | double | 2500 | m | at least 0 | server | Distance from the player (plus up to 50 m) at which cruising and buzzing formations appear; also the sphere around the player they may not appear in. |
| `other_player_exclusion_radius` | float | 2500 | m | at least 0 | server | Distance from every other player's ship within which cruising, buzzing and launching formations do not appear. |
| `patrol_path_step` | float | 200 | m | at least 0 | server | Distance between the 15 positions checked along a patrol path when placing a patrol_path leader. |
| `patrol_path_min_distance` | float | 2500 | m | at least 0 | server | Nearest distance from the player at which a patrol_path leader that is not arriving appears on its path; keep it below 14 times patrol_path_step. |
| `tradelane_arrival_offset` | float | 3750 | m | any | server | Distance along the lane from the first ring to the formation spawn point. Formations in zones ahead of the player start at the ring. |
| `tradelane_entry_min_distance` | int | 5000 | m | at least 0 | server | Minimum distance from the spawn point to the entry ring for an arriving formation. The game skips closer rings. |
| `cruise_band_height` | float | 500 | m | at least 0 | server | Height of the band around the player's height in which cruising formations appear, and of the cylinder their destination lies in. |
| `cruise_destination_radius` | float | 2000 | m | at least 0 | server | Maximum horizontal distance from the player to the destination of a newly spawned cruise formation. |
| `spawn_height_band` | bool | true | - | true, false | server | Cruising and buzzing formations appear only within a height band around the player; false lets them appear anywhere on their sphere. |
| `destination_near_player` | bool | true | - | true, false | server | Cruising and buzzing formations fly to a point near the player; false makes them fly to a point near where they appear. |

## `[Paths]`

Declared in [CmnMisc.cpp](../../src/Game/Common/Core/CmnMisc.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `user_folder` | text | Freelancer | - | a file or folder name, no path, up to 63 characters | client and server | Folder of the game in the user's local application data (FLSpew.txt) and in documents_folder (saves, accounts, PerfOptions.ini, the key map); it is created when missing. |
| `documents_folder` | text | My Games | - | a file or folder name, no path, up to 63 characters | client and server | Folder in the user's Documents folder that holds user_folder; it is created when missing. |
| `screenshot_folder` | text | FreelancerShots | - | a file or folder name, no path, up to 31 characters | client | Screenshot subfolder under screenshot_root. Created when missing. |
| `screenshot_root` | enum | auto | - | one of auto, pictures, game | client | Folder that holds screenshot_folder. auto: as folders_beside_game says. pictures: the user's Pictures folder. game: the folder above EXE. Saves and settings are not affected. |
| `folders_beside_game` | bool | false | - | true, false | client and server | Put saves, accounts, settings and, with screenshot_root = auto, screenshots into the folder above EXE instead of Documents and Pictures. It must be writable. FLSpew.txt stays in the local application data. |

## `[PatrolPath]`

Declared in [PatrolPath.cpp](../../src/Game/Content/Encounters/PatrolPath.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `dock_object_distance` | float | 5000 | m | at least 0 | server | Distance from a patrol path point within which a ring, gate, station, jump hole or other dockable object becomes a dock target of the NPCs on that path. |

## `[Physics]`

Declared in [PhysicalSystem.cpp](../../src/Game/Common/Physics/PhysicalSystem.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `collision_tolerance` | float | 0.01 | m | 0.0001 to 1 | client and server, must match | Base distance used to calculate contact, friction and impact thresholds throughout the physics simulation. |
| `slow_motion_extra_damping` | bool | true | - | true, false | client and server, must match | Slow objects (ships, loot, planets) get 0.1 extra linear and angular damping, so they come to rest. Off, planets keep turning, as in Freelancer: HD Edition. Original clients and servers have it on. |

## `[Player]`

Declared in [PlayerStartStates.h](../../src/include/Common/PlayerStartStates.h).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `auto_level` | bool | true | - | true, false | client | The player's ship starts with auto-level on, and the HUD's auto-level toggle with it. |
| `level_camera` | bool | true | - | true, false | client | The player's ship and the chase camera start with the level camera on. |

## `[PlayerInfo]`

Declared in [NNPlayerInfo.cpp](../../src/Freelancer/Client/NeuroNet/NNPlayerInfo.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `always_listed_factions` | text | li_p_grp | - | names separated by commas, up to 255 characters | client | Groups the reputation screen lists from the start, by nickname of at most 15 characters: the client marks them visited and tells the server, which keeps the mark in the save. |

## `[Plugins]`

Declared in [PluginHost.cpp](../../src/Game/Common/Core/PluginHost.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `game` | text | console | - | names separated by commas, up to 255 characters | client and server | Plugins of the game and its single player server, in load order; empty (as the original) for none. Plugin N is N_client.dll, N_server.dll or both, beside freelancer.exe. console is the single player console. |
| `server` | text | flhook | - | names separated by commas, up to 255 characters | server | The plugins of FLServer, separated by commas, loaded in this order; empty (as the original) for none. Plugin N is N_server.dll beside FLServer.exe. flhook is FLHook. |

## `[PopUpDialog]`

Declared in [NNMissionMessage.cpp](../../src/Freelancer/Client/NeuroNet/Missions/NNMissionMessage.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `pause_in_space` | bool | true | - | true, false | client | A mission pop-up dialog in space pauses the game until it closes. |
| `lock_controls` | bool | true | - | true, false | client | A mission pop-up dialog blocks the flight controls until a button closes it. |

## `[RandomMission]`

Declared in [RandomMission.cpp](../../src/Game/Content/RandomMissions/RandomMission.cpp), [RandomMissionDB.cpp](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp), [RandomMissionGen.cpp](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp), [RandomMissionMachine.cpp](../../src/Game/Content/RandomMissions/RandomMissionMachine.cpp), [RandomMissionVignette.cpp](../../src/Game/Content/RandomMissions/RandomMissionVignette.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `zone_range_scale` | float | 300 | m per range unit | at least 1 | server | Metres per unit of the range (90, plus 30 per other player in multiplayer, at most 300) within which a random mission looks for objective zones near the base, along trade lanes and through jumps. |
| `excluded_enemy_groups` | text | fc_n_grp | - | names separated by commas, up to 511 characters | server | Groups, by nickname, that a random mission never picks as the enemy from the zone populations. |
| `mp_even_difficulty` | bool | false | - | true, false | server | In multiplayer a job's difficulty is drawn evenly between the base's minimum and maximum difficulty (mbases.ini). Off: two jobs in three get a raised maximum, and the draw leans towards the minimum. |
| `max_difficulty` | float | 100 | difficulty | at least 0 | server | Highest random mission difficulty. rank_diff lines, mbases.ini misn lines and picked jobs are clamped to it; offers and bonus loot above it are dropped, as are offers above the last Diff2Money.ini line. |
| `formation_size_weights_sp` | int list | 0, 0, 3, 9, 6, 2, 1, 1, 1 | weight per ship count | up to 32 values, each 0 to 1000000 | server | Relative weights for single-player formation sizes, starting at zero ships. Larger sizes than the list covers are excluded. npcranktodiff.ini limits the available sizes by rank. |
| `formation_size_weights_mp` | int list | 0, 0, 2, 3, 9, 6, 4, 2, 1 | weight per ship count | up to 32 values, each 0 to 1000000 | server | Relative weights for multiplayer formation sizes, starting at zero ships. The server excludes sizes beyond the list. |
| `assassinate_target_distance` | float | 6000 | m | at least 500 | server | Greatest distance from the objective at which an assassination mission's target ships are placed; the least is 500 m less. |
| `npc_ship_class` | text | class_fighter | - | any text, up to 63 characters | server | NPC ship class (npcships.ini) of the ships random missions spawn; its ships need levels in npcranktodiff.ini. |
| `return_to_battle_time_sp` | float | 30 | s | at least 2 | server | Time the player has in single player to return to the combat area of a random mission before it fails. |
| `return_to_battle_time_mp` | float | 45 | s | at least 2 | server | Time the players have in multiplayer to return to the combat area of a random mission before it fails. |
| `wave_spawn_distance` | float | 2625 | m | at least 0 | server | Initial search radius for a clear spawn location for each wave after the first. |
| `npc_leash_range` | float | 2000 | m | at least 0 | server | Distance random mission NPCs stay within around their group's spawn point or the main battle; they attack ships within twice this. |
| `npc_weapons_vs_fighters` | flags | GUNS | - | any of GUNS, GUIDED, UNGUIDED, TORPEDO, separated by commas, or an empty value | server | Weapons random mission NPCs use against fighters; against weapons platforms, solars and anything else they use all four. |
| `ship_spawn_range` | float | 2500 | m | at least 0 | server | Spawn mission ships when the player comes within this distance of a preliminary encounter or the main battle. |
| `solar_spawn_range` | float | 7500 | m | at least 0 | server | Spawn mission structures when the player comes within this distance of the main battle. |
| `combat_area_radius` | float | 3500 | m | at least 0 | server | Radius of a random mission's combat area up to the main battle; from the main battle on the area is 6000 m wider. Keep it above combat_area_margin. |
| `combat_area_margin` | float | 250 | m | at least 0 | server | Distance the player must travel beyond the combat boundary to leave the area or back inside it to return. |
| `return_to_battle_tick` | float | 5 | s | at least 0.1 | server | Interval at which the return-to-battle countdown of a random mission updates its remaining time. |

## `[Rank]`

Declared in [ContentPlayerStateLoad.cpp](../../src/Game/Content/Core/ContentPlayerStateLoad.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `max_level` | int | 40 | level | at least 1 | server | Cap ranks from [PlayerToughnessScale] ptough_graph_pt entries at this level. |
| `from_worth` | bool | true | - | true, false | server | The player's rank and the money needed for the next rank follow the player's worth; false leaves both as they are once the worth reaches the first ptough_graph_pt point. |

## `[Repair]`

Declared in [NNRepair.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNRepair.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `hull_cost_from_ship_price` | bool | false | - | true, false | client | Hull repair costs damage times ship_repair_cost times the price of the first good for the ship (normally its hull). Off, or without such a good, the hull hit points replace the price. Multiplayer advantage: another repair price, which only the client computes. |
| `equipment_cost_fraction` | float | 0.3 | fraction of the price | at least 0 | client | Repair cost equals market price times this fraction, the damage fraction (1 - health) and the item count. |
| `list_unnamed_equipment` | bool | false | - | true, false | client | The repair list also shows damaged equipment whose archetype has no ids_name, with an empty name. |

## `[Reputation]`

Declared in [Reputation.cpp](../../src/Game/Common/Reputation/Reputation.cpp), [Vibe.cpp](../../src/Game/Common/Reputation/Vibe.cpp), [Cargo.cpp](../../src/Game/Content/NPCs/Cargo.cpp), [CombatReputation.cpp](../../src/Game/Content/NPCs/CombatReputation.cpp), [FactionProps.cpp](../../src/Game/Content/NPCs/FactionProps.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `story_factions` | text | fc_ln_grp,fc_kn_grp,fc_rn_grp,fc_n_grp,fc_or_grp,fc_f_grp,fc_q_grp,fc_ouk_grp,fc_uk_grp | - | names separated by commas, up to 511 characters | client and server | Faction nicknames hidden on the reputation screen and excluded from player affiliations. |
| `affiliation_join_feeling` | float | 0.9 | feeling (-1 to 1) | -1 to 1 | client and server | Feeling towards a faction (not a story faction) above which it becomes the player's affiliation, once the player's feeling towards the current one is 0.65 or less. Keep it above 0.65. |
| `friendly_threshold` | float | 0.2 | reputation | -1 to 1 | server | Reputation at or above which one faction counts as friendly to another: job board offers, encounter factions, random encounter and trade lane attack hostility. |
| `hostile_threshold` | float | -0.2 | reputation | -1 to 1 | server | Reputation at or below which one faction counts as hostile to another for the same choices (between it and friendly_threshold: neutral); keep it below friendly_threshold. |
| `depot_destroyed_change` | float | -0.1 | reputation | -2 to 2 | server | Reputation change with the owner (and its friends) when a player destroys a cargo pod of a destroyable depot. |
| `max_reputation` | double | 0.9 | reputation | 0 to 1 | server | Cap the resulting faction reputation from kills, damage, bribes, mission rewards and empathy at plus or minus this value. Direct assignments bypass the limit. |

## `[Saves]`

Declared in [PlayerData.cpp](../../src/Game/Server/PlayerData.cpp), [SaveGame.cpp](../../src/Game/Server/SaveGame.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `reuse_restart_file` | bool | false | - | true, false | server | Single player loads the existing Restart.fl at login, as in the original. Off: the old Restart.fl is skipped and written anew from the new-game template at every login. |
| `restart_file_name` | text | Restart | - | a file or folder name, no path, up to 63 characters | server | Name, without .fl, of the save in each account folder that a new single player game starts from; it is never offered for deletion. A save of the old name counts as an ordinary save. |
| `encrypt_saves` | bool | false | - | true, false | server | Character files (saves, Restart.fl, multiplayer characters) are written in the FLS1 cipher, as in the original. Off: they stay plain text; both forms load. |

## `[Scanner]`

Declared in [EScanner.cpp](../../src/Game/Common/Equipment/EScanner.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `always_scan` | bool | false | - | true, false | client and server | Every ship's scanner updates its contacts each tick, also on NPC ships and ships updated in reduced form, so NPC countermeasure droppers see missiles. Costs one range query per ship and tick. |

## `[Screenshots]`

Declared in [MainCommandHandler.cpp](../../src/Freelancer/Client/Core/MainCommandHandler.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `format` | enum | png | - | one of bmp, png, jpg | client | File format of the screenshots: bmp (the original), png or jpg. |
| `name_with_place` | bool | false | - | true, false | client | The file name of a screenshot includes the player's ship, base and system after the number (screen12 - Patriot - Manhattan - New York); false names it screen12 only. |

## `[Server]`

Declared in [PlayerData.cpp](../../src/Game/Server/PlayerData.cpp), [StarSystem.cpp](../../src/Game/Server/Space/StarSystem.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `max_distance_from_origin` | double | 750000 | m | at least 0 | server | Distance from the system origin beyond which the server destroys a player ship in multiplayer. |
| `object_update_radius` | float | 10000 | m | at least 0 | server | Distance from a player ship within which the server updates solars (guns, fuses, timers). Docking solars and, while a player is in the system, NPC ships are updated at any distance. One scan holds 2048 solars; a larger radius in a crowded system can drop some. |
| `preload_systems` | bool | true | - | true, false | server | Load all systems at the start of a multiplayer server, so that the errors in their files are logged then and the server does not pause when the first player enters a system. false loads a system when its first player arrives, as in the original. |

## `[ServerList]`

Declared in [Main.cpp](../../src/Freelancer/Client/Core/Main.cpp), [PageServerSelect.cpp](../../src/Freelancer/Client/Interface/Pages/PageServerSelect.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `direct_servers` | text | 127.0.0.1:2302 | - | names separated by commas, up to 511 characters | client | Comma-separated host:port entries that the client asks directly each time the multiplayer server list opens, in addition to the list server and the local network. Original: empty. The -s command-line switch adds one server. |
| `version_filter_starts_on` | bool | false | - | true, false | client | Initially show only servers matching the client's version. Players can change this in the filter dialog. |

## `[ShipDealer]`

Declared in [NNDealer.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNDealer.cpp), [NNShipTrader.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNShipTrader.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `classes_left_on_old_ship` | flags | engine, scanner, tractor, power | - | any of commodity, power, engine, shield_generator, thruster, gun, mine_dropper, countermeasure_dropper, scanner, light, tractor, attached_fx, internal_fx, repair_droid, repair_kit, shield_battery, cloaking_device, munition, mine, countermeasure, armor, separated by commas, or an empty value | client | Equipment classes of the old ship that do not move over to a new ship the player buys; the rest moves to a free hardpoint of the new ship, else into its hold. |
| `preview_spin_yaw` | float | 0 | degrees per second | any | client | Turn rate of the ship in the ship dealer's view about its vertical axis. |
| `preview_spin_pitch` | float | 0 | degrees per second | any | client | Turn rate of the ship in the ship dealer's view about its side axis. |
| `preview_spin_roll` | float | 0 | degrees per second | any | client | Turn rate of the ship in the ship dealer's view about its long axis. |
| `preview_yaw` | float | 162.581 | degrees | any | client | Turn about the vertical axis of a ship selected in the ship dealer's view. |
| `preview_pitch` | float | -71.6442 | degrees | any | client | Turn about the side axis of a ship selected in the ship dealer's view. |
| `preview_roll` | float | 0 | degrees | any | client | Turn about the long axis of a ship selected in the ship dealer's view. |

## `[ShipPreview]`

Declared in [ShipViewControl.cpp](../../src/Freelancer/Client/Interface/Controls/ShipViewControl.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `fixed_camera_distance` | bool | true | - | true, false | client | The ship previews of the ship dealer, the ship trader and the inventory frame every ship at camera_distance; false frames each ship to its own size. |
| `camera_distance` | float | 14 | m | at least 0 | client | Radius those ship previews frame while fixed_camera_distance is on; a larger value moves the camera further out. |
| `zoom_speed` | float | 3 | m per wheel notch | at least 0 | client | Distance the mouse wheel moves the camera per notch in the ship previews of dealers and inventory. At 0, as in the original, the wheel does not move it. |
| `zoom_inverse` | bool | false | - | true, false | client | Reverse the mouse wheel direction in ship previews. |
| `zoom_min_distance` | float | 0 | m | any | client | Minimum zoom distance from the ship's centre. Negative values let the camera pass through the ship. |
| `zoom_max_distance` | float | 100 | m | any | client | Maximum zoom distance from the ship's centre. |

## `[Sound]`

Declared in [EngineSettings.cpp](../../src/Freelancer/Client/Core/EngineSettings.cpp), [NNPreferences.cpp](../../src/Freelancer/Client/NeuroNet/NNPreferences.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `inactive_volume` | float | 0 | - | 0 to 1 | client | Volume while another window has focus. 0 mutes the game, 0.5 halves the signal level and 1 keeps the normal volume. Overrides mute_when_inactive. |
| `mute_when_inactive` | bool | true | - | true, false | client | Legacy setting used only when inactive_volume is absent. True mutes background audio and false keeps full volume. |
| `load_sound_effects` | bool | true | - | true, false | client | Sound effects, voices and interface sounds load; false loads none of them (streamed music stays). |
| `interface_volume_follows_sfx` | bool | true | - | true, false | client | The sound effects volume slider also sets the interface volume; off, the interface volume keeps its value from PerfOptions.ini. |
| `ambience_volume_follows_music` | bool | true | - | true, false | client | The music volume slider also sets the ambience volume; off, the ambience volume keeps its value from PerfOptions.ini. |
| `sound_elements_min` | int | 32 | sounds | 8 to 128 | client | Lowest setting of the total sound elements slider. The mixer plays at least 8 and at most 128 sounds. Original: 8. |
| `sound_elements_max` | int | 120 | sounds | 8 to 128 | client | Highest setting of the total sound elements slider. The mixer plays at least 8 and at most 128 sounds. Original: 32. |

## `[Space]`

Declared in [SceneObjDraw.cpp](../../src/Freelancer/Client/Space/SceneObjDraw.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `default_draw_range` | float | 40000 | m | at least 0 | client | Draw distance of ships and small solars in systems without space_farclip; the far plane of the camera is 1000 m behind it. Original: 20000. Multiplayer advantage: ships drawn farther away. |
| `object_query_range` | float | 150000 | m | at least 0 | client | Search radius around the camera for small solars to draw each frame. Ships, projectiles, loot and debris are not limited by it. Original: 10000. |
| `distant_far_plane` | float | 250000 | m | at least 1000 | client | Far plane for distant solars, the star sphere, asteroid bands and the outside of nebulae, also used to pick the detail level of distant solars. The far clip still limits other objects. Multiplayer advantage: these are drawn farther away. |
| `clamp_field_far_plane` | bool | true | - | true, false | client | Inside a nebula, objects are drawn at most as far as elsewhere in the system. Off, the end of the nebula's fog sets the distance, which can be farther. Multiplayer advantage when off: a farther view inside nebulae. |

## `[SpaceDust]`

Declared in [SpaceDust.cpp](../../src/Freelancer/Client/Space/Environment/SpaceDust.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `system_dust` | int | 80 | amount | 0 to 500 | client | Amount of a system's space dust at full dust detail; the dust effect's intensity is the amount times 0.002 (500 is full intensity), blended with system_dust_low_detail by the dust detail. |
| `system_dust_low_detail` | int | 30 | amount | 0 to 500 | client | Amount of a system's space dust at the lowest dust detail. |

## `[SpacePop]`

Declared in [ZonePopulation.cpp](../../src/Game/Content/Encounters/ZonePopulation.cpp), [SpacePop.cpp](../../src/Game/Content/SpaceSupport/SpacePop.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `random_encounters` | bool | true | - | true, false | server | Zones spawn the encounters that they draw by chance around a player. Off: only formations whose count has a star in the encounter file spawn; ships that exist stay. |
| `density_radius_sp` | float | 3750 | m | at least 0 | server | Single player: distance from the spawn point within which NPC ships count against a zone's density; also the reach of the density_restriction counts in single player and multiplayer. |
| `density_radius_mp` | float | 9200 | m | at least 0 | server | Multiplayer: distance from the spawn point within which NPC ships count against a zone's density and the population budget. |
| `heartbeat_interval` | float | 3 | s | at least 0.1 | server | Interval of the ambient population pass; the spawn chance per pass stays the same, so a shorter interval spawns more often. |
| `near_zone_distance` | float | 2000 | m | at least 0 | server | Distance from a player (or from the point past a lane end) within which population_additive zones spawn their encounters; at most 20 such zones count. |
| `lane_end_populate_distance` | float | 1200 | m | any | server | When the player enters a trade lane, the server populates an area this far beyond the exit ring. |

## `[Startup]`

Declared in [EngineInit.cpp](../../src/Freelancer/Client/Core/EngineInit.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `play_movies` | bool | false | - | true, false | client | Play the intro videos at start, as the original does. They are the movie_file entries under [Startup] in freelancer.ini. |

## `[StatusPanel]`

Declared in [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `refresh_interval` | float | 0.1 | s | at least 0 | client | Time between two refreshes of the weapon list and the panel's states; 0 refreshes every frame. Original: 1. |
| `animation_time` | float | 0.3 | s | at least 0 | client | Duration of each stage of the panel's open and close animations. |
| `nanobot_count_max` | int | 999 | count | at least 0 | client | Nanobot counts above this value are shown as this value. |
| `battery_count_max` | int | 999 | count | at least 0 | client | Shield battery counts above this value are shown as this value. |
| `nanobot_button_clickable` | bool | true | - | true, false | client | A click on the nanobot icon uses nanobots (the key always does). |
| `battery_button_clickable` | bool | true | - | true, false | client | A click on the shield battery icon uses a battery (the key always does). |
| `show_nanobot_count` | bool | true | - | true, false | client | Shows the nanobot count. |
| `show_battery_count` | bool | true | - | true, false | client | Shows the shield battery count. |
| `show_nanobot_icon` | bool | true | - | true, false | client | Shows the nanobot icon. |
| `show_battery_icon` | bool | true | - | true, false | client | Shows the shield battery icon. |
| `special_mode_captions` | bool | true | - | true, false | client | Shows the mouse flight, turret view and rear view captions and the key hint under them (the docking and trade lane captions stay). |
| `show_weapon_groups` | bool | true | - | true, false | client | Show a group number to the left of each weapon: yellow if the weapon is in the active group, otherwise grey with the most recently used group that contains it. The original shows none. |
| `show_refire_delay` | bool | true | - | true, false | client | Show a countdown after the ammunition count for delays of at least one second. For example, 12--3.5 means 12 rounds and 3.5 seconds remaining. The original shows only the ammunition. Updates follow refresh_interval. |

## `[Steering]`

Declared in [Steering.cpp](../../src/Game/Common/Equipment/Steering.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `nudge_change_threshold` | float | 0.0001 | fraction of the full nudge | at least 0 | client and server | Change on every axis below which a ship's nudge engine keeps its current nudge vector. |

## `[SteeringArrows]`

Declared in [HUD.cpp](../../src/Freelancer/Client/Space/HUD/HUD.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `clamp_length` | bool | true | - | true, false | client | The mouse-flight steering arrows end at max_length; false lets them reach the cursor, with more arrows the farther it is. |
| `max_length` | float | 1 | steering ranges | 0 to 100 | client | Longest row of mouse-flight steering arrows, in units of the steering circle's range. |
| `spacing` | float | 0.15 | steering ranges | 0.01 to 10 | client | Distance of the first steering arrow from the centre and between two arrows. |
| `size_per_length` | float | 0.5 | scale per steering range | 0 to 100 | client | Growth of a steering arrow's size with its distance from the centre (size = distance x this + 0.1). |

## `[Story]`

Declared in [Story.cpp](../../src/Game/Content/Missions/Story.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `next_mission_worth` | int list | 3500, 5200, 7000, 10000, 16000, 0, 36000, 30000, 0, 0, 0, 0, 0 | credits | 13 values, each 0 to 100000000 | server | Net worth to gain after each of the 13 missions. Only missions 1 to 5, 7 and 8 use these values. Set a gain to 0 to skip the wait on completion or when loading a save between missions. |
| `ship_purchase_sets_reputation` | bool | true | - | true, false | server | Buying a ship in story chapters 15 to 22 sets the player's reputation with ship_purchase_reputation_group to ship_purchase_reputation (once); joining chapter 23 sets it regardless. |
| `ship_purchase_reputation_group` | text | gd_bh_grp | - | any text, up to 63 characters | server | Faction affected by ship_purchase_sets_reputation and the chapter 23 reputation change. Unknown nicknames have no effect. |
| `ship_purchase_reputation` | float | -0.2 | feeling | -1 to 1 | server | Reputation the player gets with ship_purchase_reputation_group. |

## `[Sun]`

Declared in [StarSphere.cpp](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `flare_scale` | double | 1 | factor | at least 0 | client | Size factor of a sun's lens flare while nothing hides the sun; a nebula, an asteroid field or a trade lane that hides it takes up to 1 off it, so above 1 part of the flare stays. |
| `flare_alpha` | float | 1 | factor | at least 0 | client | Alpha factor of the lens flare's beads while the sun is away from the screen centre; near the centre they fade out. |
| `hidden_in_tradelane` | bool | true | - | true, false | client | A sun's glow, spines and lens flare fade out while the player travels in a trade lane. |
| `hidden_by_nebula` | bool | true | - | true, false | client | A sun's glow, spines and lens flare fade out while a nebula lies between the camera and the sun, and go out while the camera is deep inside a nebula. |
| `hidden_by_asteroid_field` | bool | true | - | true, false | client | A sun's glow, spines and lens flare fade out while an asteroid field lies between the camera and the sun. |

## `[TargetBracket]`

Declared in [HUDTargetableObjects.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjects.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `select_pulse_time` | float | 0.3 | s | 0 to 10 | client | Length of the target bracket's expansion after a target change; 0 shows the bracket at once, without the lock sound. |
| `range_metres_limit` | int | 2000 | m | at least 0 | client | The range under the target bracket is shown in metres up to this distance and in kilometres above it. |
| `show_top_right_corner` | bool | true | - | true, false | client | The target bracket draws its top right corner. |
| `show_bottom_left_corner` | bool | true | - | true, false | client | The target bracket draws its bottom left corner. |
| `show_top_left_corner` | bool | true | - | true, false | client | The target bracket draws its top left corner. |
| `show_bottom_right_corner` | bool | true | - | true, false | client | The target bracket draws its bottom right corner. |

## `[Targeting]`

Declared in [HUDTarget.cpp](../../src/Freelancer/Client/Space/HUD/HUDTarget.cpp), [HUDTargetableObjectsPick.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjectsPick.cpp), [Ship.cpp](../../src/Game/Common/Objects/Ship.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `max_target_distance` | float | 10000 | m | at least 0 | client | Distance from the player's ship beyond which the target is deselected, unless it is on the watch list. Multiplayer advantage: targets held at a longer range. |
| `mouse_pick_distance` | float | 10000000 | m | 1 to 1000000000 | client | Range of the mouse cursor for picking an object in space. Multiplayer advantage: objects picked at a longer range. |
| `hostile_attitude` | float | -0.6 | attitude (-1 to 1) | -1 to 1 | client | Highest attitude towards the player that the closest, next and previous enemy target keys count as an enemy. Multiplayer advantage: the keys also pick less hostile objects. |

## `[TargetPanel]`

Declared in [HUDTarget.cpp](../../src/Freelancer/Client/Space/HUD/HUDTarget.cpp), [HUDTargetBase.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetBase.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `name_typewriter` | bool | false | - | true, false | client | Target and sub-target names appear one character every 20 ms, as in the original. Off, the full name appears at once. |
| `animation_time` | float | 0.3 | s | 0.01 to 10 | client | Length of the target panel's minimise and maximise animation. |
| `subtarget_flash_duration` | float | 0.6 | s | 0.01 to 10 | client | Time the red bracket takes to shrink around a newly selected sub-target. |
| `always_show_wireframe` | bool | false | - | true, false | client | The expanded target panel draws the target's wireframe behind the contact list and formation list too; the target view button is hidden and a double click on a contact no longer switches to it. |
| `switch_to_target_toggles_top_down` | bool | true | - | true, false | client | The switch-to-target key and button switch between the rear and top-down view while the expanded panel shows the target (always with always_show_wireframe). Off, as in the original, they only bring the target into the expanded panel. [Developer] TARGET WINDOW LOCK in freelancer.ini sets the first view. |
| `catch_mouse` | bool | true | - | true, false | client | The expanded target panel catches the mouse over its view; false lets clicks there through to the flight view and stops sub-target picking in the panel. |
| `zero_health_part_colour` | enum | flashing | - | one of flashing, blue, amber, chrome | client | Colour of a piece of equipment at zero health (destroyed or with hit_pts = 0) in the target view: flashing (the damage colour), blue (the undamaged colour), amber or chrome (the HUD colour). |

## `[Tooltip]`

Declared in [NNToolTipControl.cpp](../../src/Freelancer/Client/Interface/Controls/NNToolTipControl.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `background_colour` | colour | 67, 97, 112, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Background colour for menu and HUD tooltips. |
| `text_colour` | colour | 185, 247, 255 | - | r, g, b, each 0 to 255 | client | Text colour for menu and HUD tooltips. |

## `[Tractor]`

Declared in [OpenGL.cpp](../../src/Freelancer/Client/Common/Graphics/OpenGL.cpp), [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `beam_quad_scale` | float | 1.25 | factor | at least 0 | client | Length and width of each quad of the straight tractor beam, as a multiple of half its segment (the width also times the beam's width); above 1 the quads overlap. |
| `spark_quad_scale` | float | 1.2 | factor | at least 0 | client | Length and width of each quad of the curved spark arcs the tractor beam draws round the loot it pulls, as a multiple of half its segment. |
| `collect_all_range` | float | 1000 | m | at least 0 | client | Loot within this distance makes the tractor-all button available and is pulled in by it; each item still needs to be within the tractor's own reach. |

## `[Trade]`

Declared in [HUDTarget.cpp](../../src/Freelancer/Client/Space/HUD/HUDTarget.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `max_distance` | float | 1500 | m | at least 0 | client | Distance to another player's ship within which the trade button works; beyond it a request or open trade ends. Use the default in multiplayer: the server logs trades by it ([AntiCheat] trade_distance_margin). |

## `[TradeLane]`

Declared in [LaneAction.cpp](../../src/Game/Common/Objects/LaneAction.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `travel_speed` | float | 2500 | m/s | at least 1 | client and server | Speed of a ship in a trade lane once it has spun up. |
| `spin_up_rate` | double | 0.125 | 1/s | at least 0.001 | client and server | Part of the travel speed a ship gains per second after it entered the lane. |
| `last_leg_end_speed` | float | 400 | m/s | at least 0 | client and server | Speed a ship slows to over the last leg before the exit ring. |
| `exit_ramp_factor` | double | 0.4 | factor | 0 to 1 | client and server | Braking after leaving the lane. Each second the speed falls by the speed at the start of braking minus this factor times the target speed, so higher values slow the ship more gradually. |

## `[TradeLaneAttack]`

Declared in [SystemInfoTradeLanes.cpp](../../src/Game/Content/Universe/SystemInfoTradeLanes.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `attacker_distance` | int | 1400 | m | at least 0 | server | Distance from the disrupted trade lane ring along its axis (the side follows the player's travel direction) at which the lane attackers appear. |

## `[TurretView]`

Declared in [TurretCamera.cpp](../../src/Freelancer/Client/Space/Cameras/TurretCamera.cpp), [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp), [PlayerBehavior.cpp](../../src/Freelancer/Client/Space/PlayerBehavior.cpp), [SpaceApp.cpp](../../src/Freelancer/Client/Space/SpaceApp.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `camera_pitch_max` | float | 60 | degrees | 0 to 90 | client | Maximum upward angle of the turret camera. |
| `camera_pitch_min` | float | -60 | degrees | -90 to 0 | client | Lower pitch limit of the turret camera. |
| `wheel_zoom` | bool | true | - | true, false | client | The mouse wheel moves the turret camera nearer or farther (wheel_zoom_inverse sets the direction); closing the view resets it. Off, as in the original, the wheel sets the throttle. Step: factor 1.5 up to 5000 m, 1.1 beyond; Shift 10000 m, Ctrl 1000 m, Alt 100 m, Shift+Ctrl 10 m, Ctrl+Alt 1 m. Multiplayer advantage: a view from far away. |
| `wheel_zoom_max_distance` | float | 1000 | m | at least 0 | client | Maximum distance behind the ship when wheel_zoom is enabled. |
| `wheel_zoom_inverse` | bool | true | - | true, false | client | Direction of wheel_zoom. true: wheel up moves the camera nearer. false: wheel up moves it farther. |
| `steering_keys_turn_camera` | bool | true | - | true, false | client | In the turret view the steering keys turn the camera; otherwise they steer the ship. |
| `mouse_flies_ship` | bool | false | - | true, false | client | In the turret view mouse flight steers the ship and the mouse no longer turns the turret camera; otherwise the mouse turns the camera. |
| `suspend_auto_level` | bool | false | - | true, false | client | Auto level is off while the turret view is up, so the ship does not roll back level under the turning camera; leaving the view restores the player's auto level setting. |

## `[Visibility]`

Declared in [Observer.cpp](../../src/Game/Server/Space/Observer.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `npc_view_distance` | float | 6500 | m | at least 0 | server | Distance within which a multiplayer client sees an object no player owns (NPC ships, solars, loot). Original: 2500. |
| `player_view_distance` | float | 5000 | m | at least 0 | server | Distance within which a multiplayer client sees the objects of another player. |
| `group_view_distance` | float | 10000 | m | at least 0 | server | Distance within which a multiplayer client sees the objects of a group mate; beyond it player_view_distance applies. |

## `[Wander]`

Declared in [Guides.cpp](../../src/Game/Content/Guides/Guides.cpp), [SpacePaths.cpp](../../src/Game/Content/SpaceSupport/SpacePaths.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `min_waypoint_distance` | float | 1500 | m | at least 0 | server | Minimum distance to the next waypoint for a wandering NPC. If no point is free and the minimum exceeds 100 m, the guide halves both distance limits and retries. |
| `max_waypoint_distance` | float | 3000 | m | at least 0 | server | Maximum distance to the next waypoint for a wandering NPC. Keep this above min_waypoint_distance. |
| `random_directions` | bool | false | - | true, false | server | Ships with behavior = wander pick from points in random directions of the level plane at wander height, at the usual random distance. Off, the points are in 16 fixed directions, 22.5 degrees apart. |

## `[Waypoint]`

Declared in [NNHelp.cpp](../../src/Freelancer/Client/NeuroNet/NNHelp.cpp), [HUD_Waypoint.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Waypoint.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `player_waypoint_label_ids` | int | 1125 | string id | 0 to 1048575 | client | Label of a player waypoint's information text, followed by the waypoint's number. |
| `reached_distance` | float | 150 | m | at least 0 | client | The waypoint the player flies to counts as reached within this distance: the voice plays and the next waypoint follows. |
| `inactive_reached_distance` | float | 300 | m | at least 0 | client | While no waypoint object is shown, the first player waypoint within this distance counts as reached and is removed with every waypoint before it. |

## `[WeaponGroups]`

Declared in [NNInventory.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNInventory.cpp), [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `ammo_guns_join_on_mount` | bool | false | - | true, false | client | A gun mounted at a dealer or from the cargo hold joins the first weapon group also when its munition needs ammo (missile and torpedo launchers); guns whose munition needs none always join. |
| `explicit_assignment` | bool | true | - | true, false | client | In flight, only Assign Weapon Group saves a selection; toggling a weapon clears the yellow group indicator and Activate Weapon Group restores the saved selection. Off, as in the original, toggling edits the selected group. |

## `[Weapons]`

Declared in [EDroppers.cpp](../../src/Game/Common/Equipment/EDroppers.cpp), [EGun.cpp](../../src/Game/Common/Equipment/EGun.cpp), [ELauncher.cpp](../../src/Game/Common/Equipment/ELauncher.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `mines_drop_in_cruise` | bool | false | - | true, false | client and server, must match | On: mine droppers drop mines while the ship cruises. |
| `guns_fire_in_cruise` | bool | false | - | true, false | client and server, must match | On: guns fire while the ship cruises. |
| `fire_in_trade_lane` | bool | false | - | true, false | client and server, must match | On: guns, missile launchers, mine and countermeasure droppers fire while the ship travels in a trade lane. |

## `[Zones]`

Declared in [Universe.cpp](../../src/Game/Common/Universe/Universe.cpp).

| Key | Type | Default | Unit | Range | Read by | Description |
|---|---|---|---|---|---|---|
| `allow_drag_modifier_below_one` | bool | false | - | true, false | client and server, must match | On: a zone's drag_modifier may lie between 0 and 1 (less drag than open space) and any value other than 1 marks the zone as a drag zone. Values of 0 or less are still logged and taken as 1. |
