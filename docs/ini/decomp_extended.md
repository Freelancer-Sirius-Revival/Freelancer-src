# decomp_extended.ini

Use `decomp_extended.ini` to adjust settings such as distances, speeds and time limits. Freelancer 1.1 hardcodes these values. The decomp uses the defaults below for any missing keys. See [differences from the original](../deviations.md#defaults-that-differ-from-the-original) for changed defaults, including display mode and object lighting.

**File locations and overrides**

The game reads `decomp_extended.ini` from the data folder first, then applies overrides from the file beside `freelancer.exe` or `FLServer.exe`. A mod can supply defaults in `DATA`. To override one setting, uncomment the key in the [local template](../../bin/decomp_extended.ini) and edit its value. An invalid override leaves the data folder's value in effect.

To change the filename, set `decomp_extended = <name or path>` under `[Data]` in `freelancer.ini`. A relative path uses both folders in the same order. An absolute path loads only that file. Set the value to `none` or leave it empty to skip both files.

**Syntax and validation**

Names are case-insensitive. If a key appears more than once, the last entry wins. The game logs unknown keys, invalid types and out-of-range values once via `g_Fdump`. Invalid entries leave the previous value or default in effect.

- Enter numbers (`int`, `float`) in the units shown in the table.
- Use `true` or `false` for `bool` and unquoted text for `text`.
- For `colour`, enter `r, g, b` or `r, g, b, a` with values from 0 to 255. Omit alpha to keep its default.
- For `enum`, choose one name from the Range column. For `flags`, enter comma-separated names or leave the value empty.
- For `int list`, separate whole numbers with commas.

**Client and server settings**

The *Read by* column identifies which process uses the setting. For *must match* entries, set the same value on the client and the server.

Restart after editing. The client reads settings immediately after `[Freelancer] data path`, before it creates the window, loads engine DLLs or applies performance options. The server reads settings after opening the data folder. DLLs loaded later receive their values at load time.

The startup log lists the full paths of loaded files or reports that no file was found. Errors identify the affected file. Early messages appear once logging starts (`[Error]` in `freelancer.ini` on the client, server startup on FLServer).

`tools/decomp_extended/generate.py` builds this reference, the template and `src/Game/Common/Core/DecompExtendedNames.inc` from the [key declarations](../../src/include/Common/DecompExtended.h).

## Sections

[`[Accounts]`](#accounts) · [`[AI]`](#ai) · [`[AntiCheat]`](#anticheat) · [`[ArrivalText]`](#arrivaltext) · [`[AsteroidField]`](#asteroidfield) · [`[Asteroids]`](#asteroids) · [`[Bar]`](#bar) · [`[Bases]`](#bases) · [`[Camera]`](#camera) · [`[Cargo]`](#cargo) · [`[CargoScan]`](#cargoscan) · [`[Chat]`](#chat) · [`[Cinematics]`](#cinematics) · [`[Cloak]`](#cloak) · [`[Comm]`](#comm) · [`[Connections]`](#connections) · [`[ContactList]`](#contactlist) · [`[ContactMarkers]`](#contactmarkers) · [`[Controls]`](#controls) · [`[Countermeasure]`](#countermeasure) · [`[Credits]`](#credits) · [`[Cruise]`](#cruise) · [`[CruiseProgress]`](#cruiseprogress) · [`[Damage]`](#damage) · [`[DamageIndicator]`](#damageindicator) · [`[Dealer]`](#dealer) · [`[Display]`](#display) · [`[Docking]`](#docking) · [`[Economy]`](#economy) · [`[Effects]`](#effects) · [`[Equipment]`](#equipment) · [`[EquipmentDealer]`](#equipmentdealer) · [`[EquipmentLights]`](#equipmentlights) · [`[Fixes]`](#fixes) · [`[FLServer]`](#flserver) · [`[Follow]`](#follow) · [`[Fonts]`](#fonts) · [`[Formation]`](#formation) · [`[Gates]`](#gates) · [`[Gauges]`](#gauges) · [`[Goto]`](#goto) · [`[Graphics]`](#graphics) · [`[Group]`](#group) · [`[Hud]`](#hud) · [`[InfoCard]`](#infocard) · [`[Interface]`](#interface) · [`[Inventory]`](#inventory) · [`[JumpGate]`](#jumpgate) · [`[Launch]`](#launch) · [`[LeadMarks]`](#leadmarks) · [`[Lighting]`](#lighting) · [`[Log]`](#log) · [`[Loot]`](#loot) · [`[MainMenu]`](#mainmenu) · [`[Market]`](#market) · [`[Mine]`](#mine) · [`[Missiles]`](#missiles) · [`[Missions]`](#missions) · [`[Mouse]`](#mouse) · [`[NavMap]`](#navmap) · [`[Network]`](#network) · [`[NPC]`](#npc) · [`[NpcLife]`](#npclife) · [`[NpcNames]`](#npcnames) · [`[NpcReputation]`](#npcreputation) · [`[NpcSpawn]`](#npcspawn) · [`[Paths]`](#paths) · [`[PatrolPath]`](#patrolpath) · [`[Physics]`](#physics) · [`[Player]`](#player) · [`[PlayerInfo]`](#playerinfo) · [`[Plugins]`](#plugins) · [`[PopUpDialog]`](#popupdialog) · [`[RandomMission]`](#randommission) · [`[Rank]`](#rank) · [`[Repair]`](#repair) · [`[Reputation]`](#reputation) · [`[Saves]`](#saves) · [`[Scanner]`](#scanner) · [`[Screenshots]`](#screenshots) · [`[Server]`](#server) · [`[ServerList]`](#serverlist) · [`[ShipDealer]`](#shipdealer) · [`[ShipPreview]`](#shippreview) · [`[Sound]`](#sound) · [`[Space]`](#space) · [`[SpaceDust]`](#spacedust) · [`[SpacePop]`](#spacepop) · [`[Startup]`](#startup) · [`[StatusPanel]`](#statuspanel) · [`[Steering]`](#steering) · [`[SteeringArrows]`](#steeringarrows) · [`[Story]`](#story) · [`[Sun]`](#sun) · [`[TargetBracket]`](#targetbracket) · [`[Targeting]`](#targeting) · [`[TargetPanel]`](#targetpanel) · [`[Tooltip]`](#tooltip) · [`[Tractor]`](#tractor) · [`[Trade]`](#trade) · [`[TradeLane]`](#tradelane) · [`[TradeLaneAttack]`](#tradelaneattack) · [`[TurretView]`](#turretview) · [`[Visibility]`](#visibility) · [`[Wander]`](#wander) · [`[Waypoint]`](#waypoint) · [`[WeaponGroups]`](#weapongroups) · [`[Weapons]`](#weapons) · [`[Zones]`](#zones)

## `[Accounts]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `max_characters` | int | 5 | characters | 1 to 15 | client and server, must match | Maximum characters per multiplayer account. The server sends the list in one packet. Even with the longest names and 255 equipment and cargo entries each, 15 characters fit the default [Network] max_server_packet_size. | [AccountLimits.h](../../src/include/Common/AccountLimits.h) |

## `[AI]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `max_circumvent_radius` | float | 20000 | m | at least 100 | client and server | Largest radius (physical radius or atmosphere range) of an object that NPCs and the player's autopilot fly around; larger planets and suns are not avoided. Objects below 100 m are never avoided. | [ObstacleAvoidance.cpp](../../src/Game/Common/AI/ObstacleAvoidance.cpp) |
| `circumvent_margin_scale` | float | 0.15 | factor of the obstacle radius | at least 0 | client and server | Clearance around obstacles as a fraction of their radius. The minimum is 750 m for planets and suns and 250 m for other objects. | [ObstacleAvoidance.cpp](../../src/Game/Common/AI/ObstacleAvoidance.cpp) |
| `max_cruise_throttle` | float | 1.2 | fraction of cruise speed | at least 0 | client and server | Caps the cruise throttle requested by NPCs and the player's autopilot. | [ThrustManager.cpp](../../src/Game/Common/AI/ThrustManager.cpp) |
| `trail_as_follow` | bool | false | - | true, false | server | Trail directives (mission ObjList Trail lines, the approach of a cargo scan) are flown as Follow directives with the same target and distance (offset 0): the ship follows the target as its leader instead of trailing it. | [MissionObjList.cpp](../../src/Game/Content/Missions/MissionObjList.cpp) |

## `[AntiCheat]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `log_measured` | bool | true | - | true, false | server | Log reports that exceed the server's tolerance for hit rate, hit range, mining rate, speed, position changes or trade distance. The server still accepts these reports. | [AntiCheat.cpp](../../src/Game/Server/AntiCheat.cpp) |
| `hit_rate_margin` | double | 100 | percent | at least 0 | server | Percentage by which reported hits may exceed the number of shots the ship can fire in ten seconds before the server logs the discrepancy. | [AntiCheat.cpp](../../src/Game/Server/AntiCheat.cpp) |
| `hit_range_margin` | double | 100 | percent | at least 0 | server | Distance from the shooting ship to the hit object beyond the gun's range, and of the reported impact point from the hit object beyond its radius, before the hit is logged (plus 100 m for lag). | [AntiCheat.cpp](../../src/Game/Server/AntiCheat.cpp) |
| `mining_rate_margin` | double | 100 | percent | at least 0 | server | Percentage by which mining reports may exceed the number of shots the ship can fire in ten seconds before the server logs the discrepancy. | [AntiCheat.cpp](../../src/Game/Server/AntiCheat.cpp) |
| `speed_margin` | double | 100 | percent | at least 0 | server | Tolerance above cruise speed for the two-second average. The server skips trade lanes and the first few seconds after a launch, jump or lane exit. | [AntiCheat.cpp](../../src/Game/Server/AntiCheat.cpp) |
| `teleport_margin` | double | 100 | percent | at least 0 | server | Tolerance for movement between position reports. The server compares the distance with cruise speed times elapsed time and allows an extra 50 m before logging. | [AntiCheat.cpp](../../src/Game/Server/AntiCheat.cpp) |
| `trade_distance_margin` | double | 100 | percent | at least 0 | server | Tolerance above 1500 m when a trade completes. The server logs larger distances and assumes the client uses the default [Trade] max_distance. | [AntiCheat.cpp](../../src/Game/Server/AntiCheat.cpp) |
| `mining_report_distance` | float | 2000 | m | at least 0 | server | Maximum distance from the reported asteroid to the ship and from the asteroid to its loot zone. The server ignores reports beyond this limit. | [AntiCheat.cpp](../../src/Game/Server/AntiCheat.cpp) |

## `[ArrivalText]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `typewriter` | bool | true | - | true, false | client | Display the arrival caption one letter at a time. Disable to show the full caption immediately. | [NNArrivalText.cpp](../../src/Freelancer/Client/NeuroNet/NNArrivalText.cpp) |
| `show_system_arrival` | bool | true | - | true, false | client | Show the system name on entering space. Base arrival captions are independent. | [NNArrivalText.cpp](../../src/Freelancer/Client/NeuroNet/NNArrivalText.cpp) |
| `show_region` | bool | true | - | true, false | client | The system arrival caption of the original systems names the region ('<system> System, <region> Space'); off, it names the system alone. | [NNArrivalText.cpp](../../src/Freelancer/Client/NeuroNet/NNArrivalText.cpp) |
| `region_source` | enum | table | - | one of table, system_name_plus_one | client | Region name of the system arrival caption: table (one of four region strings for the original systems by their strid_name, none for other systems) or system_name_plus_one (the string after each system's strid_name, which every system then needs). | [NNArrivalText.cpp](../../src/Freelancer/Client/NeuroNet/NNArrivalText.cpp) |
| `system_name_ids_offset` | int | 0 | string ids | -1048575 to 1048575 | client | Added to a system's strid_name for the name its arrival caption shows; 1 shows the string after it. | [NNArrivalText.cpp](../../src/Freelancer/Client/NeuroNet/NNArrivalText.cpp) |
| `show_zone_names` | bool | true | - | true, false | client | Show 'Entering <zone>' or 'Leaving <zone>' for named zones such as nebulae and asteroid fields. The client checks once per second. | [GameCam.cpp](../../src/Freelancer/Client/Space/Cameras/GameCam.cpp) |
| `zone_names_caps` | bool | true | - | true, false | client | The show_zone_names captions are in capitals, as the system arrival caption is. | [GameCam.cpp](../../src/Freelancer/Client/Space/Cameras/GameCam.cpp) |

## `[AsteroidField]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `near_field_margin_scale` | float | 1.74 | factor | at least 0 | client and server, must match | Generate asteroid cubes around a point within the zone radius plus (cube_size + fill_dist) times this factor. Larger margins increase the work per frame. | [AsteroidField.cpp](../../src/Game/Common/Objects/AsteroidField.cpp) |
| `cube_id_cell_shift` | int list | 7, 7, 7 | log2 of metres | 3 values, each 0 to 31 | client and server, must match | Cell size of the asteroid cube id along x, y and z, as a power of two (7: 128 m). The id reaches 1024 cells along x and z and 512 along y each way from the system's centre (7: 131 km and 65 km). Cubes in one cell share an id and only one of them is filled: keep the cell at or below the fields' cube_size. | [AsteroidSystem.cpp](../../src/Game/Common/Objects/AsteroidSystem.cpp) |

## `[Asteroids]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `distance_scale` | float | 1 | factor | at least 0 | client | Factor on the fill_dist of every asteroid field, on top of the asteroid detail option: above 1 the static asteroids and the billboards round the camera reach farther, at a cost in frame rate. In multiplayer this gives the player asteroids drawn farther away; servers that forbid it need their own check. | [CliAsteroid.cpp](../../src/Freelancer/Client/Space/Environment/CliAsteroid.cpp) |
| `draw_near_field` | bool | true | - | true, false | client | The static asteroids around the camera in an asteroid field are drawn; otherwise only the field's dynamic asteroids, billboards and bands. In multiplayer this gives the player a clear view through asteroid fields when off; servers that forbid it need their own check. | [CliAsteroid.cpp](../../src/Freelancer/Client/Space/Environment/CliAsteroid.cpp) |

## `[Bar]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `rumor_reputation_level_0` | float | 0 | reputation | -1 to 1 | server | Reputation with a bar character's faction that its rumors and know lines of level 0 (mbases.ini) need. | [BaseNpcRecords.cpp](../../src/Game/Content/Bases/BaseNpcRecords.cpp) |
| `rumor_reputation_level_1` | float | 0.2 | reputation | -1 to 1 | server | Reputation that rumors and know lines of level 1 need. | [BaseNpcRecords.cpp](../../src/Game/Content/Bases/BaseNpcRecords.cpp) |
| `rumor_reputation_level_2` | float | 0.4 | reputation | -1 to 1 | server | Reputation that rumors and know lines of level 2 need. | [BaseNpcRecords.cpp](../../src/Game/Content/Bases/BaseNpcRecords.cpp) |
| `rumor_reputation_level_3` | float | 0.6 | reputation | -1 to 1 | server | Reputation that rumors and know lines of level 3 need. | [BaseNpcRecords.cpp](../../src/Game/Content/Bases/BaseNpcRecords.cpp) |
| `bribe_target_reputation` | float | 0.6 | reputation | -1 to 1 | server | A bribe raises faction reputation to this value. The offer appears only below the target and costs the base bribe price times ten times the reputation gain. | [BaseNpcRecords.cpp](../../src/Game/Content/Bases/BaseNpcRecords.cpp) |
| `offer_min_reputation` | float | 0 | reputation | -1 to 1 | server | Minimum faction reputation for a bar NPC to offer missions and rumours. Set to -1 for all NPCs. Bartenders and shopkeepers ignore this limit. | [GenericScripts.cpp](../../src/Game/Content/Bases/GenericScripts.cpp) |
| `npc_records_per_base` | bool | true | - | true, false | server | Track conversations and mission progress separately at each base. Disable to share the same NPC's state across bases. | [ContentPlayerState.cpp](../../src/Game/Content/Core/ContentPlayerState.cpp) |

## `[Bases]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `default_ship_repair_cost` | float | 0.33 | credits per hit point | at least 0 | client | ship_repair_cost of a base whose [BaseInfo] section does not give one: the price of one missing hit point of hull or ship part at the repair dealer. | [BaseData.cpp](../../src/Game/Common/Bases/BaseData.cpp) |

## `[Camera]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `screen_shake` | bool | true | - | true, false | client | Hull hits, shield hits and jumps shake the camera; otherwise nothing starts a shake. In multiplayer this gives the player a steady camera under fire when off; servers that forbid it need their own check. | [GameCam.cpp](../../src/Freelancer/Client/Space/Cameras/GameCam.cpp) |
| `hull_hit_shake` | float | 0.02 | radians | at least 0 | client | Initial camera shake after a hull hit. The amplitude drops by 0.001 per frame. | [GameCam.cpp](../../src/Freelancer/Client/Space/Cameras/GameCam.cpp) |
| `shield_hit_shake` | float | 0.005 | radians | at least 0 | client | Minimum camera shake amplitude after a shield hit. | [GameCam.cpp](../../src/Freelancer/Client/Space/Cameras/GameCam.cpp) |
| `chase_look_ahead_time` | float | 0.05 | s | any | client | The chase camera looks ahead by the ship's speed multiplied by this time. | [ThirdPersonCamera.cpp](../../src/Freelancer/Client/Space/Cameras/ThirdPersonCamera.cpp) |
| `jump_shake` | float | 0.015 | radians | at least 0 | client | Camera shake amplitude in a jump: it grows to this while the ship jumps out, holds it in the tunnel and falls to 0 while the ship jumps in. | [JumpEffect.cpp](../../src/Freelancer/Client/Space/Effects/JumpEffect.cpp) |

## `[Cargo]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `external_equipment_uses_hold` | bool | false | - | true, false | client and server, must match | On: mounted external equipment (guns, shields, thrusters, lights, ...) takes its volume from the cargo hold. Loadouts that already fill the hold can then exceed it. | [Ship.cpp](../../src/Game/Common/Objects/Ship.cpp) |

## `[CargoScan]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `drop_cargo_notice_time` | float | 20 | s | at least 0 | client | Time the notice of a cargo scan (drop the cargo) stays on screen; it closes at once when the scanner is gone or hostile. | [NNMissionMessage.cpp](../../src/Freelancer/Client/NeuroNet/Missions/NNMissionMessage.cpp) |
| `scan_range` | int | 500 | m | at least 0 | server | Range at which NPCs scan a ship's cargo; an NPC scans only when the cargo scan range of its scanner is above it. | [PatrolGuides.cpp](../../src/Game/Content/Guides/PatrolGuides.cpp) |
| `search_range` | float | 2500 | m | at least 0 | server | Distance within which a cargo-scanning NPC picks a ship to scan (at most 16 ships count). | [PatrolGuides.cpp](../../src/Game/Content/Guides/PatrolGuides.cpp) |
| `jettison_time` | float | 20 | s | at least 0 | server | Time a scanned ship has to jettison the demanded cargo before the scanning NPC turns hostile (counted in whole seconds). | [PatrolGuides.cpp](../../src/Game/Content/Guides/PatrolGuides.cpp) |

## `[Chat]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `show_incoming_chat` | bool | true | - | true, false | client | Display incoming chat. Disabling this also hides server and console messages. Group invitations still arrive. | [IClientImpl.cpp](../../src/Freelancer/Client/Network/IClientImpl.cpp) |
| `history_y` | float | 0.215 | screen units | any | client | Vertical position of the chat history pane in the Chat window; its title moves with it. | [ChatControl.cpp](../../src/Freelancer/Client/NeuroNet/Chat/ChatControl.cpp) |
| `notice_colour` | colour | 191, 29, 29 | - | r, g, b, each 0 to 255 | client | Colour of the chat notices, such as the joining and departing player messages. | [ChatInit.cpp](../../src/Freelancer/Client/NeuroNet/Chat/ChatInit.cpp) |
| `history_lines` | int | 127 | messages | 1 to 1024 | client | Number of chat messages the chat history keeps; a new message replaces the oldest. Every entry is allocated at startup, and the store needs at least one. | [ChatInit.cpp](../../src/Freelancer/Client/NeuroNet/Chat/ChatInit.cpp) |
| `recent_lines` | int | 33 | messages | 0 to 1024 | client | Maximum messages visible in recent chat, capped at history_lines. Set to 0 to hide recent chat. | [ChatInit.cpp](../../src/Freelancer/Client/NeuroNet/Chat/ChatInit.cpp) |
| `display_time` | int | 10000 | ms | 0 to 86400000 | client | Time a message stays in the recent chat on screen; message times count in whole seconds. | [ChatInit.cpp](../../src/Freelancer/Client/NeuroNet/Chat/ChatInit.cpp) |
| `show_new_player_messages` | bool | true | - | true, false | client | A chat notice names each player who joins the server. | [ChatInit.cpp](../../src/Freelancer/Client/NeuroNet/Chat/ChatInit.cpp) |
| `show_departing_player_messages` | bool | true | - | true, false | client | A chat notice names each player who leaves the server. | [ChatInit.cpp](../../src/Freelancer/Client/NeuroNet/Chat/ChatInit.cpp) |
| `input_y` | float | -0.265 | screen units | any | client | Vertical position of the chat input line on the screen. | [ChatInit.cpp](../../src/Freelancer/Client/NeuroNet/Chat/ChatInit.cpp) |
| `input_width` | float | 0.46 | screen units | at least 0 | client | Width of the chat input line; the line stays centred. | [ChatInit.cpp](../../src/Freelancer/Client/NeuroNet/Chat/ChatInit.cpp) |
| `input_height` | float | 0.065 | screen units | at least 0 | client | Height of the chat input line. | [ChatInit.cpp](../../src/Freelancer/Client/NeuroNet/Chat/ChatInit.cpp) |
| `input_max_chars` | int | 127 | characters | 1 to 400 | client | Maximum characters per chat message. The server stores the sender's name and message together in a 1024-byte buffer. | [ChatInit.cpp](../../src/Freelancer/Client/NeuroNet/Chat/ChatInit.cpp) |
| `input_history_keys` | bool | true | - | true, false | client | In the chat input line Ctrl+Up and Ctrl+Down step back and forth through the lines sent in this session (of two characters or more) that start with the text left of the cursor; false lets them switch the chat target as Up and Down do. | [ChatTextInputDisplay.cpp](../../src/Freelancer/Client/NeuroNet/Chat/ChatTextInputDisplay.cpp) |

## `[Cinematics]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `escape_skips_all` | bool | true | - | true, false | client | Allow Escape to skip any letterboxed cutscene. Disable to respect the mission's skip restrictions. | [ScriptSequence.cpp](../../src/Freelancer/Client/GameFlow/Thorn/ScriptSequence.cpp) |
| `letterbox_aspect` | float | 1.85 | width / height | at least 0.1 | client | Aspect ratio of the picture between the letterbox bars of a cutscene; a screen at least this wide gets no bars. | [Letterbox.cpp](../../src/Freelancer/Client/Space/Letterbox.cpp) |

## `[Cloak]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `starts_active` | bool | true | - | true, false | client and server, must match | On: a cloaking device starts switched on, its ship fully cloaked, when the ship is built. Off: it starts switched off. | [ECloakingDevice.cpp](../../src/Game/Common/Equipment/ECloakingDevice.cpp) |

## `[Comm]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `show_window_on_nav_map` | bool | false | - | true, false | client | The comm window stays visible while the nav map is open; false hides it there. | [HUDComm.cpp](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp) |
| `report_complete_in_multiplayer` | bool | false | - | true, false | client | The client tells a multiplayer server when a comm line finishes or is cancelled, as it always does in single player; mission scripts that wait for Cnd_CommComplete need it in multiplayer. | [HUDComm.cpp](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp) |
| `static_noise_step` | float | 0.00390625 | texture coordinates | at least 0 | client | Step of the random offset of the static noise texture in the comm window; each frame shifts the texture by 0 to 255 steps horizontally and 0 to 252 vertically. | [HUDComm.cpp](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp) |
| `npc_chatter` | bool | true | - | true, false | server | Enable NPC radio traffic in space, including combat, docking and mission calls. Disable to silence these conversations. | [Gcs.cpp](../../src/Game/Content/Comms/Gcs.cpp) |
| `base_name_separator` | text | - | - | any text, up to 15 characters | server | Appended to a base's msg_id_prefix where NPC voice lines name the base as a place; the voice lines have to exist under the new names. | [GcsLines.cpp](../../src/Game/Content/Comms/GcsLines.cpp) |
| `jump_target_separator` | text | - | - | any text, up to 15 characters | server | Appended to a jump gate's or jump hole's target system msg_id_prefix where NPC voice lines name it as a place. | [GcsLines.cpp](../../src/Game/Content/Comms/GcsLines.cpp) |
| `short_faction_suffix` | text | _short | - | any text, up to 31 characters | server | Appended to a faction's msg_id_prefix (faction_prop.ini), or to short_faction_fallback, for the short faction name in NPC voice lines. | [GcsLines.cpp](../../src/Game/Content/Comms/GcsLines.cpp) |
| `short_faction_fallback` | text | gcs_refer_faction_player | - | any text, up to 63 characters | server | Voice line name for a faction without a msg_id_prefix, before short_faction_suffix. | [GcsLines.cpp](../../src/Game/Content/Comms/GcsLines.cpp) |
| `player_faction` | text | player | - | any text, up to 63 characters | server | Faction NPCs name in the player's call sign (Freelancer Alpha 1-1): a faction nickname of faction_prop.ini such as li_n_grp, or player for the short_faction_fallback line (Freelancer); empty names the faction the player is affiliated with. On a multiplayer server every player gets it. | [GcsLines.cpp](../../src/Game/Content/Comms/GcsLines.cpp) |
| `player_formation` | int | 1 | formation designation | 1 to 99 | server | Formation designation in the player's call sign: the number NN of the gcs_refer_formationdesig_NN voice lines (1 Alpha, 2 Beta, ... 13 Omega, 14 Red to 21 Yellow, 22 Matsu to 29 Yanagi). | [GcsLines.cpp](../../src/Game/Content/Comms/GcsLines.cpp) |
| `player_number` | int | 1 | number | -1 to 20 | server | First number of the player's call sign (Alpha 1-1); -1 takes it from the player's id (1 to 20). | [GcsLines.cpp](../../src/Game/Content/Comms/GcsLines.cpp) |
| `player_second_number` | int | 1 | number | 0 to 20 | server | Number after the dash in the player's call sign (Alpha 1-1). | [GcsLines.cpp](../../src/Game/Content/Comms/GcsLines.cpp) |
| `broadcast_distance` | float | 10000 | m | at least 0 | server | Distance from the sender within which players hear a broadcast comm. | [StarSystemEvents.cpp](../../src/Game/Server/Space/StarSystemEvents.cpp) |

## `[Connections]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `login_seconds` | int | 15 | s | 0 to 600 | server | Login deadline after the server responds to a connection request. The original client logs in as soon as the server list closes. Set to 0 for no timeout. For LAN-only games, keep 15 and disable the other limits in this section. | [Transport.cpp](../../src/Network/RemoteClient/Transport.cpp) |
| `max_pending_per_address` | int | 3 | connections | 0 to 128 | server | Maximum pending logins per IPv4 address or IPv6 /64 prefix. The server rejects additional connections. Use 8 for a LAN party sharing one public IP. Set to 0 to disable the limit on a LAN. | [Transport.cpp](../../src/Network/RemoteClient/Transport.cpp) |
| `max_connections_per_address` | int | 16 | connections | 0 to 128 | server | Maximum connections per address, including pending logins. The server rejects additional connections. For players sharing one public address, allow the player count plus 4. Set to 0 to disable the limit on a LAN. | [Transport.cpp](../../src/Network/RemoteClient/Transport.cpp) |
| `max_pending` | int | 16 | connections | 0 to 128 | server | Maximum pending logins across all addresses. At the limit the server accepts the new connection and closes the oldest pending one from the address with the most pending logins. Use 0 for no limit on a LAN. | [Transport.cpp](../../src/Network/RemoteClient/Transport.cpp) |
| `block_after_timeouts` | int | 3 | connections | 0 to 100 | server | Number of login timeouts from one address in 60 seconds that triggers a block lasting block_seconds. Use 0 to disable blocks for LAN-only games or players sharing a public address. | [Transport.cpp](../../src/Network/RemoteClient/Transport.cpp) |
| `block_seconds` | int | 60 | s | 10 to 86400 | server | How long the server rejects new connections from a blocked address. Restarting the server clears all blocks. | [Transport.cpp](../../src/Network/RemoteClient/Transport.cpp) |
| `signed_session` | bool | true | - | true, false | server | The session is DirectPlay's fast-signed session: a connect from a forged source address gets no connection, so the per-address limits hold. The game packets are unchanged. Clients need DirectPlay of DirectX 9 or later, which every current Windows has. Whether clients that run on Wine's DirectPlay connect to a signed session is not known; off for clients that cannot connect. | [Transport.cpp](../../src/Network/RemoteClient/Transport.cpp) |

## `[ContactList]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `rebuild_interval` | float | 1.5 | s | at least 0 | client | Time between two rebuilds of the contact list (which objects it lists, their order and range); 0 rebuilds every frame. | [HUD_ContactList.cpp](../../src/Freelancer/Client/Space/HUD/HUD_ContactList.cpp) |
| `solar_range` | float | 14000 | m | at least 0 | client | Range within which the list shows stations, planets, jump gates and the other solars that are not large solars; lane rings, platforms, depots and nomads keep a 14000 m limit. In multiplayer this gives the player solars in the contact list at a longer range; servers that forbid it need their own check. | [HUD_ContactList.cpp](../../src/Freelancer/Client/Space/HUD/HUD_ContactList.cpp) |
| `range_metres_limit` | int | 2000 | m | at least 0 | client | Display shorter distances in metres. At this distance, switch to kilometres. | [HUD_ContactList.cpp](../../src/Freelancer/Client/Space/HUD/HUD_ContactList.cpp) |
| `range_decimal_limit` | int | 10000 | m | at least 0 | client | Round kilometre readings to whole kilometres (12K) at this distance. Shorter readings use one decimal place (5.2K). | [HUD_ContactList.cpp](../../src/Freelancer/Client/Space/HUD/HUD_ContactList.cpp) |
| `range_far_limit` | int | 999999 | m | at least 0 | client | Replace the numeric distance with 'Far' at this range. | [HUD_ContactList.cpp](../../src/Freelancer/Client/Space/HUD/HUD_ContactList.cpp) |
| `important_shows_ships` | bool | true | - | true, false | client | The Important filter lists hostile ships and other players. | [HUD_ContactList.cpp](../../src/Freelancer/Client/Space/HUD/HUD_ContactList.cpp) |
| `important_shows_solars` | bool | true | - | true, false | client | The Important filter lists near hostile solars and nomads. | [HUD_ContactList.cpp](../../src/Freelancer/Client/Space/HUD/HUD_ContactList.cpp) |
| `important_shows_hostile_freighters` | bool | true | - | true, false | client | The Important filter lists hostile freighters and miners. | [HUD_ContactList.cpp](../../src/Freelancer/Client/Space/HUD/HUD_ContactList.cpp) |
| `important_shows_hostile_fighters` | bool | true | - | true, false | client | The Important filter lists hostile fighters (ships that are not freighters, miners, transports, capital ships or nomads). | [HUD_ContactList.cpp](../../src/Freelancer/Client/Space/HUD/HUD_ContactList.cpp) |
| `all_players_show_faction` | bool | false | - | true, false | client | Prefix every player's name with their faction abbreviation. Otherwise only players on the watch list get the prefix. | [HUD_ContactList.cpp](../../src/Freelancer/Client/Space/HUD/HUD_ContactList.cpp) |
| `initial_filter` | enum | important | - | one of important, ships, solars, loot, all | client | Default filter when the contact list opens. | [HUD_ContactList.cpp](../../src/Freelancer/Client/Space/HUD/HUD_ContactList.cpp) |
| `large_solar_radius` | float | 200 | m | any | client | A solar with a radius above this (and not a lane ring) is a large solar: the contact list shows it at any range, and the client updates it every frame wherever the camera is. In multiplayer this gives the player more solars in the contact list at any range; servers that forbid it need their own check. | [ClientObjDB.cpp](../../src/Freelancer/Client/Space/Objects/ClientObjDB.cpp) |

## `[ContactMarkers]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `far_size_factor` | float | 3000 | pixels x 100 | at least 0 | client | Bracket size of a contact farther than ten of its own radii: the screen radius is this x radius / (10 x distance), clamped to [min_screen_radius, 100]; 3000 joins the near formula without a step. | [HUDTargetableObjects.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjects.cpp) |
| `min_screen_radius` | float | 10 | pixels | 0 to 99 | client | Smallest screen radius of a contact bracket; from this radius up to 100 the bracket's corner arms shorten. | [HUDTargetableObjects.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjects.cpp) |
| `alpha_at_zero_distance` | float | 1.25 | alpha | any | client | Alpha of an idle contact's bracket at distance 0 before the clamp to 1 (halved for loot); at the defaults the bracket is opaque up to 625 m and gone at 3125 m. | [HUDTargetableObjects.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjects.cpp) |
| `alpha_loss_per_metre` | float | 0.0004 | alpha per m | any | client | Alpha an idle contact's bracket loses per metre of distance; 0 keeps it from fading. | [HUDTargetableObjects.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjects.cpp) |
| `show_unhovered` | bool | true | - | true, false | client | Contacts other than the target and the one under the mouse show their bracket; false draws it fully transparent. | [HUDTargetableObjects.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjects.cpp) |
| `draw_markers` | bool | true | - | true, false | client | Contacts other than the target get brackets and lead marks; false draws none. | [HUDTargetableObjects.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjects.cpp) |
| `mark_objects` | bool | true | - | true, false | client | Create contact records for objects in space. Disabling this removes brackets, lead marks and name labels. | [HUDTargetableObjects.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjects.cpp) |
| `player_name_distance` | float | 3000 | m | at least 0 | client | Distance within which another player's ship shows its name above its bracket. In multiplayer this gives the player other players' names at a longer range; servers that forbid it need their own check. | [HUDTargetableObjects.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjects.cpp) |

## `[Controls]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `held_fire_launches_missiles` | bool | false | - | true, false | client | Holding the fire key also fires the active missile launchers every frame; otherwise it fires the guns only. In multiplayer this gives the player missiles fired every frame while the fire key is held; servers that forbid it need their own check. | [GameCam.cpp](../../src/Freelancer/Client/Space/Cameras/GameCam.cpp) |
| `level_camera_toggle` | bool | true | - | true, false | client | The level-camera key switches the level camera on and off; otherwise it keeps the current state. | [ThirdPersonCamera.cpp](../../src/Freelancer/Client/Space/Cameras/ThirdPersonCamera.cpp) |
| `radio_key_hails` | bool | true | - | true, false | client | The RADIO key of keymap.ini (USER_RADIO, P in the stock file) hails the target ship as the target panel's comm button does; false leaves the key without effect. keylist.ini needs a USER_RADIO entry for the key to show in the controls options. | [HUDTarget.cpp](../../src/Freelancer/Client/Space/HUD/HUDTarget.cpp) |
| `diagonal_strafe` | bool | true | - | true, false | client | A left or right strafe key held together with an up or down strafe key strafes diagonally, with the force of one strafe; otherwise the last key pressed decides. In multiplayer this gives the player diagonal strafing, which the stock game does not allow. | [HUD_Maneuvers.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Maneuvers.cpp) |
| `auto_level_toggle` | bool | true | - | true, false | client | The auto-level key switches auto-level on and off; otherwise it keeps the current state. | [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp) |
| `roll_in_mouse_flight` | bool | true | - | true, false | client | The roll keys roll the ship also while it is steered by mouse flight; otherwise mouse flight holds the roll at zero. In multiplayer this gives the player rolling while steering with the mouse, which the stock game does not allow. | [PlayerBehavior.cpp](../../src/Freelancer/Client/Space/PlayerBehavior.cpp) |

## `[Countermeasure]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `fire_with_weapons` | bool | false | - | true, false | client | The fire weapons command also drops countermeasures from every active countermeasure dropper; false leaves them to the countermeasure command. | [EquippedObj.cpp](../../src/Freelancer/Client/Space/Objects/EquippedObj.cpp) |
| `watch_when_inactive` | bool | false | - | true, false | client and server | On: a countermeasure dropper that is switched off still drops a countermeasure by itself when a missile comes at its ship within the dropper's AI range; a disabled or destroyed dropper does not. | [EDroppers.cpp](../../src/Game/Common/Equipment/EDroppers.cpp) |

## `[Credits]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `text_ids` | int list | 393279, 393280, 393281, 393282, 393283, 393284, 393285, 393286, 393287, 393288 | string id | up to 64 values, each 0 to 1048575 | client | Texts of the credits page in the options menu, shown one after another; up to 64. | [NNPreferences.cpp](../../src/Freelancer/Client/NeuroNet/NNPreferences.cpp) |

## `[Cruise]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `zero_throttle_on_exit` | bool | false | - | true, false | client | Leaving cruise sets the player's throttle to 0, so the ship slows down (by drag) instead of flying on at full throttle. | [PlayerBehavior.cpp](../../src/Freelancer/Client/Space/PlayerBehavior.cpp) |
| `enabled` | bool | true | - | true, false | client and server, must match | On: ships cruise. Off: no ship, player or NPC, can engage its cruise engine. | [EEngine.cpp](../../src/Game/Common/Equipment/EEngine.cpp) |
| `drop_on_empty_power` | bool | false | - | true, false | client and server, must match | A ship, player or NPC, whose power runs out while it charges or flies cruise drops out of cruise. Off: it stays in cruise without thrust until the power is back. | [EEngine.cpp](../../src/Game/Common/Equipment/EEngine.cpp) |
| `compensates_zone_drag` | bool | true | - | true, false | client and server, must match | On: the cruise force grows with a zone's drag_modifier, so cruise speed is the same in every zone. Off: cruise is slower in zones of higher drag. | [Ship.cpp](../../src/Game/Common/Objects/Ship.cpp) |

## `[CruiseProgress]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `show_charge_text` | bool | true | - | true, false | client | Shows the cruise engine's countdown and charge percentage under the crosshair. | [HUD_CruiseProgress.cpp](../../src/Freelancer/Client/Space/HUD/HUD_CruiseProgress.cpp) |

## `[Damage]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `cloak_counts_in_total_hit_points` | bool | true | - | true, false | server | On: a cloaking device's hit points count in a ship's total hit points, against which the server scales the damage of hazard zones. | [EqObj.cpp](../../src/Game/Common/Objects/EqObj.cpp) |
| `weapons_offline_recovery_time` | double | 60 | s | at least 0 | server | Time after its last damage that a hull at zero health or a disabled launcher of an object with its weapons offline is repaired to full. | [SrvEqObj.cpp](../../src/Game/Server/Space/SrvEqObj.cpp) |
| `player_equipment_fixed_damage` | float | 0 | hit points | at least 0 | server | Above 0: every hit on mounted equipment of a player's ship (weapons, zones, collisions alike) deals this fixed amount, divided by PLAYER_ATTACHED_EQUIP_HIT_PTS_SCALE and scaled by the difficulty, instead of the hit's own damage. 0: the hit's damage. | [SrvEqObjDamage.cpp](../../src/Game/Server/Space/SrvEqObjDamage.cpp) |
| `explosion_hull_falloff` | bool | false | - | true, false | server | Explosion damage to the hull falls off with distance in three steps. Off: every object the blast reaches takes the full hull damage; shields, equipment and power keep the falloff. | [SrvEqObjDamage.cpp](../../src/Game/Server/Space/SrvEqObjDamage.cpp) |
| `energy_damage_drains_power` | bool | true | - | true, false | server | Energy damage of munitions and explosions drains the target's power. Off: power takes no damage. | [SrvEqObjDamage.cpp](../../src/Game/Server/Space/SrvEqObjDamage.cpp) |
| `armor_reduces_zone_damage` | bool | true | - | true, false | server | Armour upgrades reduce the hull damage of damaging zones (radiation, nebula clouds) as they reduce every other hull damage. Off: zone damage ignores armour. | [SrvShip.cpp](../../src/Game/Server/Space/SrvShip.cpp) |

## `[DamageIndicator]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `fade_time` | float | 0.7 | s | 0.01 to 1000 | client | Time a hit arrow takes to fade out. A hit adds this much flash, up to 1 s in all. | [HUD_DamageIndicator.cpp](../../src/Freelancer/Client/Space/HUD/HUD_DamageIndicator.cpp) |
| `max_alpha` | float | 0.8 | fraction | 0 to 1 | client | Highest opacity of a hit arrow. | [HUD_DamageIndicator.cpp](../../src/Freelancer/Client/Space/HUD/HUD_DamageIndicator.cpp) |

## `[Dealer]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `rank_requirement` | bool | true | - | true, false | client | Equipment and ships whose market entry asks for a higher rank than the player's cannot be bought (single player; multiplayer with rank_requirement_in_multiplayer). The server does not check rank. | [NNDealer.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNDealer.cpp) |
| `rank_requirement_in_multiplayer` | bool | false | - | true, false | client | rank_requirement applies in multiplayer too; the client keeps the rank the server reports for the player. | [NNDealer.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNDealer.cpp) |
| `unsellable_classes` | flags | engine | - | any of commodity, power, engine, shield_generator, thruster, gun, mine_dropper, countermeasure_dropper, scanner, light, tractor, attached_fx, internal_fx, repair_droid, repair_kit, shield_battery, cloaking_device, munition, mine, countermeasure, armor, separated by commas, or nothing | client | Equipment classes the commodity and equipment dealers refuse to buy from the player. The refusal shows the engine message for every class. Without engine, an engine can be sold and the ship is then without one; the server has no engine rule. | [NNDealer.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNDealer.cpp) |
| `untransferable_classes` | flags | engine | - | any of commodity, power, engine, shield_generator, thruster, gun, mine_dropper, countermeasure_dropper, scanner, light, tractor, attached_fx, internal_fx, repair_droid, repair_kit, shield_battery, cloaking_device, munition, mine, countermeasure, armor, separated by commas, or nothing | client | Equipment classes the ship dealer refuses to move between the old and the new ship. The refusal shows the engine message for every class. | [NNDealer.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNDealer.cpp) |
| `reputation_too_low_ids` | int | 1564 | string id | 0 to 1048575 | client | Message the equipment and ship dealers show for a good or ship whose required reputation the base does not meet. | [NNDealer.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNDealer.cpp) |
| `show_reputation_requirement` | bool | true | - | true, false | client | The equipment and ship dealers' message for a good or ship whose required reputation the base does not meet names that reputation (-100 to 100), in place of reputation_too_low_ids. The text is English in every language version of the game. | [NNDealer.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNDealer.cpp) |

## `[Display]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `window_frame` | enum | title_bar | - | one of title_bar, none, none_with_menu | client | Frame of the game window when it runs in a framed window ([Display] mode = window, -w): title_bar (a title bar with the window menu and the minimise button), none (no frame), none_with_menu (no frame; the window keeps its window menu and minimise styles). | [RenderMgr.cpp](../../src/Freelancer/Client/Core/RenderMgr.cpp) |
| `mode` | enum | borderless | - | one of fullscreen, window, borderless | client | Display mode at start. borderless: a window without a frame that covers the whole monitor of [Graphics] adapter at the desktop's resolution; the display mode is not switched and other programs are one Alt+Tab away. window: a window with a frame at the resolution of the options. fullscreen: exclusive full screen at the resolution of the options, the original's mode. -w or +f on the command line start in the framed window, -f in full screen. Alt+Enter switches between the framed window and borderless, or between the framed window and full screen when this says fullscreen or the game started in full screen. | [RenderMgr.cpp](../../src/Freelancer/Client/Core/RenderMgr.cpp) |
| `draw_when_inactive` | bool | false | - | true, false | client | Keep rendering while a windowed game is in the background. Single player also keeps simulating. Exclusive full screen still pauses. The [Developer] run_when_inactive switch in freelancer.ini affects single player only. | [Window.cpp](../../src/Freelancer/Client/Core/Window.cpp) |

## `[Docking]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `max_request_distance` | float | 0 | m | at least 0 | client | Distance to the dock object beyond which a player's dock request fails at once with the 'dock too far' voice. 0 sets no limit. The original's limit is 10000. | [DockBehavior.cpp](../../src/Game/Common/AI/Behaviors/DockBehavior.cpp) |
| `approach_range` | float | 1000 | m | at least 1 | client and server | Distance from the docking target where the final approach starts. The ship stays on approach while within 1.05 times this distance. | [DockBehavior.cpp](../../src/Game/Common/AI/Behaviors/DockBehavior.cpp) |
| `bay_approach_speed` | float | 18 | m/s | at least 1 | client and server | Speed limit of a docking ship on the last legs into the bay of a station, base or ship. | [DockBehavior.cpp](../../src/Game/Common/AI/Behaviors/DockBehavior.cpp) |
| `ignore_freighters` | bool | true | - | true, false | client | The Dock maneuver is not offered with a freighter targeted; false offers it for a freighter that has dock hardpoints. | [DockBehavior.cpp](../../src/Game/Common/AI/Behaviors/DockBehavior.cpp) |
| `ignore_capital_ships` | bool | true | - | true, false | client | The Dock maneuver is not offered with a capital ship targeted; false offers it for a capital ship that has dock hardpoints. | [DockBehavior.cpp](../../src/Game/Common/AI/Behaviors/DockBehavior.cpp) |
| `hostile_attitude` | float | -0.6 | attitude | -1 to 1 | server | Refuse docking when the target's attitude towards the approaching ship is at or below this value. Applies to players and NPCs. | [DockQueues.cpp](../../src/Game/Content/SpaceSupport/DockQueues.cpp) |
| `jump_gates_ignore_reputation` | bool | true | - | true, false | server | Jump gates take every ship; false makes them refuse ships they are hostile to, like bases. | [DockQueues.cpp](../../src/Game/Content/SpaceSupport/DockQueues.cpp) |
| `jump_holes_ignore_reputation` | bool | true | - | true, false | server | Jump holes take every ship; false makes them refuse ships they are hostile to, like bases. | [DockQueues.cpp](../../src/Game/Content/SpaceSupport/DockQueues.cpp) |

## `[Economy]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `max_cash` | int | 999999999 | credits | 0 to 1073741823 | server | Maximum player balance and net worth used by the multiplayer cheat detector. The upper limit of 1073741823 keeps the sum of two capped amounts within a signed 32-bit integer. | [PlayerData.cpp](../../src/Game/Server/PlayerData.cpp) |
| `ship_resale_fraction` | float | 0.8 | fraction of the price | at least 0 | client and server, must match | Part of a ship's price the dealer pays for it, scaled by the ship's condition. | [ResaleFractions.h](../../src/include/Common/ResaleFractions.h) |
| `used_equipment_resale_fraction` | float | 0.3 | fraction of the price | at least 0 | client and server, must match | Part of the market price a used item of equipment (not a commodity, not stackable) sells for, scaled by its health. | [ResaleFractions.h](../../src/include/Common/ResaleFractions.h) |

## `[Effects]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `gun_light_every_camera` | bool | false | - | true, false | client | The muzzle light of a gun's light_anim on the player's own ship shows in every camera, together with the gun's flash particle. Off: the light only from the cockpit camera, in place of the particle. | [CliLauncher.cpp](../../src/Freelancer/Client/Space/Effects/CliLauncher.cpp) |
| `distance_scale` | float | 15 | factor | at least 0 | client | Factor on both pbubble distances of every effect type (effects.ini): above 1 particle and beam effects such as shots, engine trails, explosions and jump holes are drawn from farther away. In multiplayer this gives the player effects seen from farther away; servers that forbid it need their own check. | [EffectTypes.cpp](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp) |
| `max_time_after_stop` | float | 1 | s | at least 0.01 | client | Maximum time that existing particles remain after emission stops. If the effect expires sooner, the client removes it at the original time. | [ParticleEffect.cpp](../../src/Freelancer/Client/Space/Effects/ParticleEffect.cpp) |

## `[Equipment]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `armor_is_attached` | bool | false | - | true, false | client | On: armour counts as attached equipment, so a good of armour takes its equipment's DA_archetype as its model in the dealers. | [ArchetypeEquipment.cpp](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp) |
| `armor_hp_type` | enum | internal | - | one of none, internal, hp_gun, hp_turret, hp_torpedo, hp_mine_dropper, hp_countermeasure_dropper, hp_thruster, hp_shield_generator | client | Hardpoint type armour reports to the dealer, inventory, repair and ship view screens: it decides the list tab the good shows under, the class shown with its name and the hardpoints the ship view marks. The server does not read it. | [ArchetypeEquipment.cpp](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp) |
| `cloaking_device_hp_type` | enum | none | - | one of none, internal, hp_gun, hp_turret, hp_torpedo, hp_mine_dropper, hp_countermeasure_dropper, hp_thruster, hp_shield_generator | client | Hardpoint type a cloaking device reports to the dealers and the inventory, as armor_hp_type. | [ArchetypeEquipment.cpp](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp) |
| `light_hp_type` | enum | none | - | one of none, internal, hp_gun, hp_turret, hp_torpedo, hp_mine_dropper, hp_countermeasure_dropper, hp_thruster, hp_shield_generator | client | Hardpoint type a light reports to the dealers and the inventory, as armor_hp_type. | [ArchetypeEquipment.cpp](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp) |
| `attached_fx_hp_type` | enum | none | - | one of none, internal, hp_gun, hp_turret, hp_torpedo, hp_mine_dropper, hp_countermeasure_dropper, hp_thruster, hp_shield_generator | client | Hardpoint type attached effect equipment reports to the dealers and the inventory, as armor_hp_type. | [ArchetypeEquipment.cpp](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp) |
| `heal_item_round_up_fraction` | float | 0.05 | fraction of one item | 0 to 1 | server | After applying whole nanobots or shield batteries, use one more if the remaining damage exceeds this fraction of one item's capacity. Set to 0 to repair any remainder. | [SrvEqObj.cpp](../../src/Game/Server/Space/SrvEqObj.cpp) |

## `[EquipmentDealer]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `require_capable_hardpoint` | bool | true | - | true, false | client | Grey out and reject items without a compatible hardpoint in the weapons and equipment tabs. If disabled, require_free_hardpoint still applies. Disable both to allow purchases into the cargo hold. | [NNDealer.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNDealer.cpp) |
| `require_free_hardpoint` | bool | true | - | true, false | client | Under the weapons and equipment filters a good whose hardpoints are all taken (or that none takes) is refused; false sells it into the cargo hold. | [NNDealer.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNDealer.cpp) |
| `mount_ignores_hold_space` | bool | true | - | true, false | client | A good bought onto a free hardpoint needs no room in the cargo hold; false applies the hold-space limit to it too. | [NNDealer.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNDealer.cpp) |
| `mount_internal_on_buy` | bool | true | - | true, false | client | A single bought internal item (cargo-bay equipment other than nanobots and shield batteries) is mounted when nothing of its class is; false puts it into the cargo hold. | [NNInventory.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNInventory.cpp) |

## `[EquipmentLights]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `flare_glow_scale` | float | 1 | factor | at least 0 | client | Scale the glow colour of running lights where the flare cone does not attenuate it. Colour channels above 1 overflow. | [ClientEquipFX.cpp](../../src/Freelancer/Client/Space/Effects/ClientEquipFX.cpp) |
| `light_sources_on_every_ship` | bool | false | - | true, false | client | Let equipment lights on all ships illuminate nearby surfaces. With lightsource_cone they act as spotlights, otherwise as point lights. Illumination stays steady even if the flare blinks. By default only the player's ship lights its surroundings. | [ClientEquipFX.cpp](../../src/Freelancer/Client/Space/Effects/ClientEquipFX.cpp) |

## `[Fixes]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `nebula_cloud_dest_blend` | bool | false | - | true, false | client | Nebula clouds whose puff texture has no alpha channel get their source blend factor set twice in the original and keep the destination factor of whatever was drawn before them. On, they blend as source plus destination times the inverse source colour, the factors the original meant to set. | [NebulaClouds.cpp](../../src/Freelancer/Client/Space/Environment/NebulaClouds.cpp) |
| `nebula_shell_untinted` | bool | false | - | true, false | client | A nebula's exclusion zone shell without an exclusion_tint line gets no colour in the original and is drawn black, so it does not show. On, it is drawn untinted: inside the exclusion zones of five Kusari nebulas (systems Ku02 and Ku04) whitish, mottled wisps cover the view. | [NebulaEffect.cpp](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp) |
| `npc_loot_scan_skips_unwanted` | bool | false | - | true, false | server | The original ends an NPC's search for loot at the first crate its pilot does not want or cannot take, so the wanted crates after it in the scanner's list stay floating. On, only that crate is skipped: NPCs with a tractor beam collect every wanted crate in range, and the player loses more dropped loot to them. | [LootBehavior.cpp](../../src/Game/Common/AI/Behaviors/LootBehavior.cpp) |
| `npc_attack_candidate_check` | bool | false | - | true, false | server | When an NPC passes over a player that more than player_enemy_clamp_max enemies target, the original does not examine the next candidate, so that player escapes both clamp limits. On, he is examined: in multiplayer with several players, attackers spread a little more evenly between them. | [TargetManager.cpp](../../src/Game/Common/AI/TargetManager.cpp) |
| `turret_aim_wraparound` | bool | false | - | true, false | client and server | The original counts a turret with an unlimited joint as aimed for any error below 180 degrees while its target is behind the mount. On, the real error is tested: NPC turrets of large ships fire a little less while the player circles behind them, and a missile lock timer stops while the barrel is off target. Each side uses its own value: the server's decides NPC fire, the client's the lock timer of the player's own guns. | [EGun.cpp](../../src/Game/Common/Equipment/EGun.cpp) |
| `ammo_per_barrel` | bool | true | - | true, false | server | The original takes one round of ammunition from the player's cargo per shot, however many barrels a launcher fires. On, one round per projectile: multi-barrel launchers use up their ammunition two or more times as fast. | [ServerEquip.cpp](../../src/Game/Server/Space/ServerEquip.cpp) |

## `[FLServer]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `log_timestamps` | bool | true | - | true, false | server | Prefix each line of FLServer's console and of its log file with the local date and time. | [FLServerView.cpp](../../src/FLServer/FLServerView.cpp) |
| `legal_notice_ids` | int | 61485 | string id | 0 to 65535 | server | Text of ServerResources.dll shown as the legal notice in FLServer's configuration dialog. | [ServerConfigDlg.cpp](../../src/FLServer/ServerConfigDlg.cpp) |

## `[Follow]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `ring_radius` | float | 50 | m per ring | at least 0 | client and server | Radial spacing between rings of followers around the leader's axis. Each ring holds four ships. Ring n has a radius of n times this value. | [Ship.cpp](../../src/Game/Common/Objects/Ship.cpp) |

## `[Fonts]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `default_face` | text | Vibrocentric | - | any text, up to 31 characters | client | Font face of the text styles that fonts.ini does not set, in the two of every four styles that do not use Arial Unicode MS. | [TextRenderContext.cpp](../../src/Game/Common/Text/TextRenderContext.cpp) |
| `quality` | enum | antialiased | - | one of system, antialiased, cleartype | client | Smoothing of the interface and text fonts: antialiased, cleartype, or system (the font smoothing Windows is set to). | [FontQuality.h](../../src/include/Common/FontQuality.h) |

## `[Formation]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `join_range` | float | 5000 | m | at least 0 | client and server | Distance within which a ship accepts its target as the leader of its formation. | [FormationBehavior.cpp](../../src/Game/Common/AI/Behaviors/FormationBehavior.cpp) |
| `look_ahead` | float | 200 | m | at least 0 | client and server | Distance beyond its own radius at which an escort that has passed its formation slot aims, outside cruise and in trade lanes. | [FormationBehavior.cpp](../../src/Game/Common/AI/Behaviors/FormationBehavior.cpp) |
| `cruise_look_ahead` | float | 500 | m | at least 0 | client and server | Distance beyond its own radius at which an escort that has passed its formation slot aims while it cruises outside a trade lane. | [FormationBehavior.cpp](../../src/Game/Common/AI/Behaviors/FormationBehavior.cpp) |
| `catch_up_range` | float | 500 | m | at least 0 | client and server | Distance from its slot beyond which a formation member or follower catches up in cruise at catch_up_cruise_throttle instead of matching its leader's throttle. Trail orders use 1500. | [MatchThrottle2Idea.cpp](../../src/Game/Common/AI/Ideas/MatchThrottle2Idea.cpp) |
| `catch_up_cruise_throttle` | float | 1.2 | fraction of cruise speed | at least 0 | client and server | Cruise throttle of a formation member or follower that catches up; [AI] max_cruise_throttle caps it. | [MatchThrottle2Idea.cpp](../../src/Game/Common/AI/Ideas/MatchThrottle2Idea.cpp) |
| `follower_min_cruise_throttle` | float | 0.8 | fraction of cruise speed | at least 0 | client and server | Cruise throttle a formation member or follower keeps at least while its leader cruises at a matching throttle above 0.8. | [MatchThrottle2Idea.cpp](../../src/Game/Common/AI/Ideas/MatchThrottle2Idea.cpp) |
| `catch_up_thrusters_npc_only` | bool | true | - | true, false | client | Only NPC followers switch their thrusters on to catch up; false lets the formation and follow autopilot of the player's ship use them too. | [MatchThrottle2Idea.cpp](../../src/Game/Common/AI/Ideas/MatchThrottle2Idea.cpp) |
| `leader_waits_for_escorts` | bool | true | - | true, false | client and server | Slow down when escorts fall behind and wait for them before engaging cruise. Disable to let the leader cruise at any time and fly at the slowest escort's full speed. | [SystemManagerFormationLeader.cpp](../../src/Game/Common/AI/SystemManagerFormationLeader.cpp) |
| `leader_min_speed_fraction` | double | 0.5 | fraction | 0 to 1 | client and server | Minimum speed and turn rate while waiting for escorts, as a fraction of the slowest escort's speed and turn rate. | [SystemManagerFormationLeader.cpp](../../src/Game/Common/AI/SystemManagerFormationLeader.cpp) |

## `[Gates]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `player_gate_locks` | bool | true | - | true, false | server | A gate locked for one player (by a mission or the player's saved game) refuses that player's ship; false lets the ship through (gates locked for every player stay locked). | [GateLocks.cpp](../../src/Game/Content/SpaceSupport/GateLocks.cpp) |

## `[Gauges]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `power_colour` | colour | 167, 161, 94, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Colour of the power (energy) gauge. | [HUD_Core.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Core.cpp) |
| `shield_colour` | colour | 62, 61, 181, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Colour of the shield gauge. | [HUD_Core.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Core.cpp) |
| `hull_colour` | colour | 120, 42, 51, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Colour of the hull gauge. | [HUD_Core.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Core.cpp) |
| `chip_half_height` | double | 0.00520833333 | screen heights | 0 to 1 | client | Half the height of the power, shield and hull gauge chips. | [HUD_Core.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Core.cpp) |
| `chip_step` | double | 0.0106811523 | 4:3 screen widths | 0 to 1 | client | Distance from one gauge chip to the next; a gauge is 16 steps long. | [HUD_Core.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Core.cpp) |
| `chip_fill` | double | 0.8 | steps | at least 0 | client | Width of a gauge chip as a fraction of the step; 1 leaves no gap. | [HUD_Core.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Core.cpp) |
| `speed_text_max` | int | 99999 | m/s | any | client | Display dashes above this speed. | [HUD_Core.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Core.cpp) |
| `cruise_speed_text_cap` | float | 99999 | m/s | at least 0 | client | Cap the displayed forward speed during cruise. The ship's actual speed is unchanged. | [HUD_Core.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Core.cpp) |

## `[Goto]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `cruise_min_distance` | float | 1750 | m | at least 0 | client and server | Clearance to the destination above which a goto, a dock approach or the player's autopilot engages cruise. | [GotoBehavior.cpp](../../src/Game/Common/AI/Behaviors/GotoBehavior.cpp) |
| `default_tether_near_range` | float | 200 | m | 0 to 500 | server | Near range of the tether of a goto order that names a tether object but no ranges of its own; a guide also keeps its escort within it. At most the far range, 500. | [DirectiveOps.cpp](../../src/Game/Common/AI/DirectiveOps.cpp) |

## `[Graphics]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `lod_range_scale` | float | 15 | factor | at least 0 | client | Multiply all LODranges distances for ships, solars and equipment when loading the data. Values above 1 keep detailed models visible farther away. The detail slider normally scales only the start of the first level and the far cutoff. If the last range is below 15000 m but the slider would raise it above 15000 m, the game caps every range that would exceed 15000 m at that distance. | [ArchLod.cpp](../../src/Freelancer/Client/Common/Graphics/ArchLod.cpp) |
| `low_detail_texture_size` | int | 8192 | pixels | at least 0 | client | Maximum texture width and height with high detail textures disabled. Halve larger textures repeatedly until they fit. Set to 0 to load all textures at full size. | [MaterialLib.cpp](../../src/Freelancer/Client/Common/Graphics/MaterialLib.cpp) |
| `single_lod_draw_distance` | float | 1000000 | m | at least 0 | client | Distance up to which an object with a single level of detail (sphere planets, suns) is drawn. In multiplayer this gives the player planets and suns drawn farther away; servers that forbid it need their own check. | [EngineSettings.cpp](../../src/Freelancer/Client/Core/EngineSettings.cpp) |
| `texture_mag_filter` | enum | anisotropic | - | one of point, linear, anisotropic | client | Default filter for magnified textures; materials that set their own keep it. A card without anisotropic filtering uses linear. | [EngineSettings.cpp](../../src/Freelancer/Client/Core/EngineSettings.cpp) |
| `texture_min_filter` | enum | anisotropic | - | one of point, linear, anisotropic | client | Default filter for minified textures; materials that set their own keep it. A card without anisotropic filtering uses linear. | [EngineSettings.cpp](../../src/Freelancer/Client/Core/EngineSettings.cpp) |
| `texture_mip_filter` | enum | linear | - | one of none, point, linear | client | Filter between mipmap levels (linear: trilinear filtering; point: the nearest level). | [EngineSettings.cpp](../../src/Freelancer/Client/Core/EngineSettings.cpp) |
| `max_anisotropy` | int | 16 | - | 1 to 16 | client | Default degree of anisotropic filtering; takes effect with an anisotropic filter. A value above the card's maximum uses that maximum. | [EngineSettings.cpp](../../src/Freelancer/Client/Core/EngineSettings.cpp) |
| `adapter` | int | 0 | adapter number | at least 0 | client | Monitor for fullscreen and borderless modes. Use 0 for the primary display. Invalid indices fall back to 0. Windows positions framed windows independently. The startup memory test always checks the primary adapter. | [EngineSettings.cpp](../../src/Freelancer/Client/Core/EngineSettings.cpp) |
| `multisample_count` | int | 4 | samples per pixel | 0 to 16 | client | Anti-aliasing: the picture is drawn with this many samples per pixel (2, 4, 8 or 16 on most cards); 0 or 1 draws without. A count the card does not offer for the display mode is logged, and the highest lower count it offers is used, or none. Takes effect when the display mode is set. | [EngineSettings.cpp](../../src/Freelancer/Client/Core/EngineSettings.cpp) |
| `vsync` | bool | true | - | true, false | client | Frames are shown on the monitor's vertical blank. false shows each frame at once, which allows tearing and a frame rate above the monitor's refresh rate. Takes effect when the display mode is set. | [EngineSettings.cpp](../../src/Freelancer/Client/Core/EngineSettings.cpp) |
| `frame_cap_sleep` | bool | false | - | true, false | client | While the frame-rate cap holds the next frame back, the game sleeps 1 ms between its checks of the time; false checks without sleeping, which keeps one processor core fully busy. | [FrameTimer.cpp](../../src/Freelancer/Client/Core/FrameTimer.cpp) |
| `gamma_min` | double | 0.75 | gamma | at least 0.1 | client | Display gamma with the gamma slider of the options at its lowest setting; the slider adds 0 to 1. Takes effect in full screen and in a window. | [RenderMgr.cpp](../../src/Freelancer/Client/Core/RenderMgr.cpp) |
| `character_detail_scale` | float | 15 | factor | at least 0.01 | client | Scale the distances at which characters in bases and cutscenes switch to simpler models or disappear. Higher values preserve detail farther away. | [CharacterObject.cpp](../../src/Freelancer/Client/GameFlow/CharacterObject.cpp) |
| `max_fps` | float | 200 | frames per second | at least 1 | client | Frame-rate limit of the client while neither of the performance settings fps_20_cap and fps_30_cap (rtcslider.ini) is in force. The client waits between frames until 1/max_fps seconds have passed. | [RTCSlider.cpp](../../src/Game/Common/Core/RTCSlider.cpp) |

## `[Group]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `formation_with_hostile_members` | bool | true | - | true, false | client | Allow players to join a group member's formation even if faction reputation makes the leader hostile. The original game refuses these requests. | [FormationBehavior.cpp](../../src/Game/Common/AI/Behaviors/FormationBehavior.cpp) |
| `max_members` | int | 8 | players | at least 1 | server | Most players in one multiplayer group. | [FLChatServer.cpp](../../src/Game/Server/FLChatServer.cpp) |
| `block_invites_on_mission` | bool | true | - | true, false | server | A player on a group mission can neither be invited into a group nor accept an invitation. Off: both are allowed, and one group can hold members of different missions. | [FLChatServer.cpp](../../src/Game/Server/FLChatServer.cpp) |

## `[Hud]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `hide_key` | int | 0 | virtual-key code | 0 to 254 | client | Key that hides the interface for screenshots, pressed without Shift, Ctrl or Alt: the first press hides the HUD (on a base the whole interface with the cursor), the second the cursor, the third shows both again. A Windows virtual-key code, for example 123 for F12; 0 for none. A key bound in keymap.ini loses that binding. | [KeyMap.cpp](../../src/Freelancer/Client/Interface/KeyMap.cpp) |
| `other_buttons_through_windows` | bool | false | - | true, false | client | Mouse buttons other than the left one are not taken by the HUD or menu window under the cursor and reach their key bindings, so the fire button fires over the HUD. A window that holds the mouse (a dragged slider, an open list) still gets them. In multiplayer this gives the player fire while the mouse is over a HUD window; servers that forbid it need their own check. | [Win3D.cpp](../../src/Freelancer/Client/Interface/Win3D.cpp) |
| `jump_hole_voice` | bool | true | - | true, false | client | The ship's computer says "Anomaly detected" when the player discovers a jump hole; false is silent, as in the original. | [HUDHazardWarning.cpp](../../src/Freelancer/Client/Space/HUD/HUDHazardWarning.cpp) |
| `offscreen_arrow_fade_distance` | float | 1500 | m | at least 0 | client | Distance beyond which the off-screen arrow of a contact that is neither the target nor loot fades out, by 0.001 per metre. | [HUDTargetableObjectsOffScreen.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjectsOffScreen.cpp) |
| `default_radar_range` | float | 2500 | m | at least 0 | client | Radar range of a ship without a scanner. A scanner whose range is below it limits the contact list, the cursor and the pick to its range; a scanner at or above it does not. | [HUD_ContactList.cpp](../../src/Freelancer/Client/Space/HUD/HUD_ContactList.cpp) |
| `player_name_drop` | double | 0.004 | interface units | any | client | Vertical offset below other names for player names in the contact list and target panel. | [HUD_ContactList.cpp](../../src/Freelancer/Client/Space/HUD/HUD_ContactList.cpp) |

## `[InfoCard]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `base_commodities` | bool | true | - | true, false | client | The information window and the nav map's infocard list the commodities a visited base sells and buys. | [NNHelp.cpp](../../src/Freelancer/Client/NeuroNet/NNHelp.cpp) |
| `base_equipment` | bool | true | - | true, false | client | The information window and the nav map's infocard list the equipment a visited base sells. | [NNHelp.cpp](../../src/Freelancer/Client/NeuroNet/NNHelp.cpp) |
| `base_ships` | bool | true | - | true, false | client | The information window and the nav map's infocard list the ships a visited base sells. | [NNHelp.cpp](../../src/Freelancer/Client/NeuroNet/NNHelp.cpp) |

## `[Interface]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `sector_letter_first` | bool | true | - | true, false | client | Sector names put the column letter before the row number ('Sector C4'); false writes the number first ('Sector 4C'). | [MiscUtil.cpp](../../src/Freelancer/Client/Common/MiscUtil.cpp) |
| `base_bar_animation_time` | float | 0.3 | s | 0.001 to 60 | client | Time the navigation bar on a base takes to slide and scale its buttons and service tabs in and out. | [NavBar.cpp](../../src/Freelancer/Client/GameFlow/NavBar.cpp) |
| `icon_texture_inset` | float | 0.00390625 | texture coordinates | at least 0 | client | Amount cut from each side of a button icon's texture tile before it is drawn; at half the tile's size or more the icon turns mirrored. | [ButtonMontage.cpp](../../src/Freelancer/Client/Interface/Controls/ButtonMontage.cpp) |
| `button_selected_colour` | colour | 255, 255, 0, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Colour of a selected 3D button (or one lit while pressed); its glow stays yellow. | [NNButtonControl.cpp](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp) |
| `action_button_selected_colour` | colour | 255, 255, 0, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Colour of a selected 3D button marked action_button (in its control's ini or by the code that creates it); its glow stays yellow. | [NNButtonControl.cpp](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp) |
| `typing_sound` | bool | true | - | true, false | client | Loop the typing sound while arrival captions and target names appear letter by letter. | [NNTextControl.cpp](../../src/Freelancer/Client/Interface/Controls/NNTextControl.cpp) |
| `smooth_text_blink` | bool | true | - | true, false | client | A blinking text (such as the highlighted buttons of the menus) pulses smoothly like the other highlighted controls instead of switching between two colours every second. | [NNTextControl.cpp](../../src/Freelancer/Client/Interface/Controls/NNTextControl.cpp) |
| `hud_colour` | colour | 135, 195, 224, 192 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Colour of the HUD frames, the steering arrows, the target view tint and the tooltip and rollover borders. | [UIPulse.cpp](../../src/Freelancer/Client/Interface/Controls/UIPulse.cpp) |
| `main_colour` | colour | 135, 195, 224, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Main colour of the NeuroNet interface: idle buttons and texts, and one end of the hover pulse. | [UIPulse.cpp](../../src/Freelancer/Client/Interface/Controls/UIPulse.cpp) |
| `highlight_colour` | colour | 245, 234, 82, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Highlight colour of the NeuroNet interface: selected entries, highlighted texts and the other end of the hover pulse. | [UIPulse.cpp](../../src/Freelancer/Client/Interface/Controls/UIPulse.cpp) |
| `disabled_colour` | colour | 128, 128, 128, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Colour of inactive buttons and texts of the NeuroNet interface. | [UIPulse.cpp](../../src/Freelancer/Client/Interface/Controls/UIPulse.cpp) |
| `wire_line_width` | float | 0.003 | screen units | at least 0 | client | Width of the lines that frame the NeuroNet panels (the wire boxes). | [WireControls.cpp](../../src/Freelancer/Client/Interface/Controls/WireControls.cpp) |
| `menu_button_text_colour` | colour | 135, 195, 224 | - | r, g, b, each 0 to 255 | client | Start menu button text colour when the pointer is elsewhere. | [UITextMsgButton.cpp](../../src/Freelancer/Client/Interface/UIPage/UITextMsgButton.cpp) |
| `menu_button_disabled_text_colour` | colour | 128, 128, 128 | - | r, g, b, each 0 to 255 | client | Text colour for disabled start menu buttons. | [UITextMsgButton.cpp](../../src/Freelancer/Client/Interface/UIPage/UITextMsgButton.cpp) |
| `neuronet_bar_animation_time` | float | 0.3 | s | 0.001 to 60 | client | Time the NeuroNet button bar in space takes to slide and scale its buttons in and out. | [NNMainButton.cpp](../../src/Freelancer/Client/NeuroNet/NNMainButton.cpp) |
| `pause_menu_in_space_multiplayer` | bool | true | - | true, false | client | Allow the multiplayer pause menu to open in space. Disable to limit it to bases. Single player is unaffected. | [NNPause.cpp](../../src/Freelancer/Client/NeuroNet/NNPause.cpp) |

## `[Inventory]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `equipment_stats` | bool | true | - | true, false | client | An item's infocard in the inventory and dealer windows lists the values of its archetype (damage, range, capacity, ...); false leaves them out. | [DealerEquipStats.cpp](../../src/Freelancer/Client/NeuroNet/Economy/DealerEquipStats.cpp) |
| `extra_equipment_stats` | bool | true | - | true, false | client | Those infocards also list the values of power plants (capacity, charge rates), engines (top speed with the player's ship, cruise charge time), scanners (range, cargo scan range), tractor beams (range, reach speed) and armour (hull bonus). An item whose name holds a non-breaking space shows n/a for them. The text is English in every language version of the game. | [DealerEquipStats.cpp](../../src/Freelancer/Client/NeuroNet/Economy/DealerEquipStats.cpp) |
| `cargo_space_decimals` | bool | false | - | true, false | client | The cargo bar's tooltip shows free and total cargo space with decimals (as 12.5) instead of cut to whole units; the text of string 1179 stays, its %d are shown as decimals. | [NNInventory.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNInventory.cpp) |
| `class_in_item_name` | bool | true | - | true, false | client | Weapon and equipment rows of the inventory and dealer lists add " (Class n)" to the item's name, n from its hardpoint type. | [NNInventory.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNInventory.cpp) |
| `mount_toggle` | bool | true | - | true, false | client | Rows of the inventory list have a toggle that mounts or unmounts the item; false hides it. | [NNInventory.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNInventory.cpp) |

## `[JumpGate]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `arrival_glide_per_second` | float | 2000 | m per s of jump-in time | at least 0 | client and server | Distance behind the arrival point, per second of the jump-in, from which an arriving ship glides in, slowing to rest at the point. | [LaunchAction.cpp](../../src/Game/Common/Objects/LaunchAction.cpp) |
| `arrival_distance_behind` | float | 350 | m | at least 0 | server | Distance behind a jump gate or jump hole at which a ship arriving through it appears. Too small a value places ships inside the gate's hull. | [SrvSolar.cpp](../../src/Game/Server/Space/SrvSolar.cpp) |
| `arrival_ring_radius` | double | 500 | m | at least 0 | server | Radius of the ring round a jump gate's or jump hole's axis on which an arriving ship appears at a random point. 0 puts every arrival on the same point. | [SrvSolar.cpp](../../src/Game/Server/Space/SrvSolar.cpp) |

## `[Launch]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `exit_bay_throttle_scale` | float | 15 | factor | at least 0.01 | client and server | Throttle scale of a ship flying out of a bay on a launch path that is not straight. | [LaunchBehavior.cpp](../../src/Game/Common/AI/Behaviors/LaunchBehavior.cpp) |
| `berth_exit_throttle` | float | 0.5 | fraction of full throttle | 0 to 1 | client and server | Engine throttle a ship launched from a station berth sets as it leaves the fly-out point. | [LaunchBehavior.cpp](../../src/Game/Common/AI/Behaviors/LaunchBehavior.cpp) |
| `manual_launch` | bool | false | - | true, false | client and server | A ship launching from a station or capital ship is controlled by its pilot at once, inside the bay, instead of being flown out by the launch autopilot. The launch counts as complete at that moment (missions waiting for it go on, the bay is free again). In multiplayer this gives the player control of the ship inside the bay at once; servers that forbid it need their own check. | [LaunchAction.cpp](../../src/Game/Common/Objects/LaunchAction.cpp) |
| `ring_exit_throttle` | float | 1 | fraction of full throttle | 0 to 1 | client and server | Throttle a ship has when its launch from a docking ring ends. | [LaunchAction.cpp](../../src/Game/Common/Objects/LaunchAction.cpp) |

## `[LeadMarks]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `selected_target` | enum | not_solars | - | one of always, not_solars, never | client | Lead mark of the selected target: always (solars too), not_solars (ships, loot, missiles, mines and other objects that are no solar), never. | [HUDTargetableObjects.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjects.cpp) |
| `other_contacts` | enum | hostile | - | one of all, hostile, missiles_only | client | Lead marks of on-screen contacts: hostile (hostile ships and mines), all (every ship and every object that is not a missile), missiles_only. Each setting marks a missile that homes in on the player. In multiplayer this gives the player lead marks on every ship (all); servers that forbid it need their own check. | [HUDTargetableObjects.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjects.cpp) |
| `line_width` | float | 2 | pixels | 0 to 100 | client | Width of the horizontal and the vertical line of a lead-fire mark's cross. | [HUDTargetableObjectsAlerts.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjectsAlerts.cpp) |
| `colour` | colour | 191, 29, 29, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Colour of the lead-fire marks' crosses; their edges take the same colour at alpha 0. | [HUDTargetableObjectsAlerts.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjectsAlerts.cpp) |

## `[Lighting]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `ambient_tint` | colour | 255, 255, 255 | - | r, g, b, each 0 to 255 | client | Tint of the ambient light the game sets for cutscenes, the ship views of the dealers, the jump tunnel, asteroid fields and the comm window: each channel is scaled by the tint's value / 255. | [EngineLight.cpp](../../src/Freelancer/Client/Common/Graphics/EngineLight.cpp) |
| `room_ambient_scale` | double | 1 | factor | 0 to 100 | client | Brightness factor of the ambient light of lit objects in base rooms: the room's ambient plus the ambient parts of the nearest lights; each colour channel stays at most 255. | [EngineLight.cpp](../../src/Freelancer/Client/Common/Graphics/EngineLight.cpp) |
| `object_light_count` | int | 10 | lights | 1 to 10 | client | Maximum lights per object. The graphics device lowers it to the number of lights it can have active at once, 8 on most devices. The client prioritises nearby system and effect lights by range, longest first. Short-range lights from shots and explosions drop out first. | [SceneObjDraw.cpp](../../src/Freelancer/Client/Space/SceneObjDraw.cpp) |

## `[Log]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `stream_source_errors` | bool | true | - | true, false | client | A failed vertex stream bind in the renderer is written to FLSpew.txt. | [EngineSettings.cpp](../../src/Freelancer/Client/Core/EngineSettings.cpp) |
| `spew_log` | bool | true | - | true, false | client | The game writes its log FLSpew.txt into the user's local data folder; false writes none, and crash reports then carry no log. | [Main.cpp](../../src/Freelancer/Client/Core/Main.cpp) |
| `spew_file` | text | FLSpew.txt | - | a file or folder name, no path, up to 63 characters | client | File name of the game's log in the user's local data folder. | [Main.cpp](../../src/Freelancer/Client/Core/Main.cpp) |
| `spew_collapse_repeats` | bool | true | - | true, false | client | Summarise repeated messages or pairs in FLSpew.txt and the optional console. Errors and fatal messages always appear in full. | [Main.cpp](../../src/Freelancer/Client/Core/Main.cpp) |
| `spew_timestamps` | bool | true | - | true, false | client | Prefix each client log message in FLSpew.txt and the optional console with the local date and time, including milliseconds. | [Main.cpp](../../src/Freelancer/Client/Core/Main.cpp) |
| `spew_to_console` | bool | false | - | true, false | client | The game opens a console window at start and writes its log lines there too, whether or not spew_log writes the file. Closing that window ends the game. | [Main.cpp](../../src/Freelancer/Client/Core/Main.cpp) |
| `warn_missing_start_location` | bool | false | - | true, false | client | Warn when the local server supplies no start room and the client uses the base's default room. | [LocationController.cpp](../../src/Freelancer/Client/GameFlow/LocationController.cpp) |
| `warn_internal_on_hardpoint` | bool | false | - | true, false | client and server | Warn when the game ignores a hardpoint on internal equipment. | [EqObj.cpp](../../src/Game/Common/Objects/EqObj.cpp) |

## `[Loot]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `phantom_loot_excludes_nomads` | bool | true | - | true, false | server | NPC ships of the Nomads (fc_n_grp) drop no phantom loot; false gives them phantom loot like every other NPC ship. | [SpaceSupport.cpp](../../src/Game/Content/SpaceSupport/SpaceSupport.cpp) |
| `wreck_loot_once` | bool | true | - | true, false | server | A wreck a player has already looted drops no cargo for that player again. Off: only the wreck's own visit value decides, so story wrecks can be looted again in later sessions. | [PlayerData.cpp](../../src/Game/Server/PlayerData.cpp) |

## `[MainMenu]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `show_single_player_buttons` | bool | true | - | true, false | client | The main menu shows NEW GAME and LOAD GAME; false leaves their places in the column empty. | [MenuNavState.cpp](../../src/Freelancer/Client/Interface/Pages/MenuNavState.cpp) |
| `show_multiplayer_button` | bool | true | - | true, false | client | The main menu shows MULTIPLAYER; false leaves its place in the column empty. | [MenuNavState.cpp](../../src/Freelancer/Client/Interface/Pages/MenuNavState.cpp) |
| `version_format_ids` | int | 1271 | string id | 0 to 1048575 | client | Format string for the main menu and server list version. Include two %d placeholders for the major and minor numbers. | [MenuNavState.cpp](../../src/Freelancer/Client/Interface/Pages/MenuNavState.cpp) |
| `intro_bases` | int | 3 | bases | 0 to 99 | client | Number of intro bases the main menu picks its scene from at random: Intro1_Base up to IntroN_Base of universe.ini. 0 counts them from Intro1_Base on up to the first that is missing. | [MenuNavState.cpp](../../src/Freelancer/Client/Interface/Pages/MenuNavState.cpp) |
| `new_intro_each_visit` | bool | true | - | true, false | client | Each return to the main menu picks a new intro scene at random; false keeps the one picked at startup for the whole session. | [MenuNavState.cpp](../../src/Freelancer/Client/Interface/Pages/MenuNavState.cpp) |
| `show_online_notice` | bool | false | - | true, false | client | MULTIPLAYER in the main menu shows the online-play notice until it has been accepted once per run; false goes on without it. | [TypeSelect.cpp](../../src/Freelancer/Client/Interface/Pages/TypeSelect.cpp) |
| `multiplayer_server_list` | enum | ask | - | one of ask, lan, internet | client | Server list MULTIPLAYER opens: ask (the LAN or INTERNET prompt), lan or internet (without the prompt). | [TypeSelect.cpp](../../src/Freelancer/Client/Interface/Pages/TypeSelect.cpp) |

## `[Market]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `max_good_price` | float | 9999999 | credits | at least 0 | client | Highest unit price of a good at a base; a higher price (base price times the base's price variance) is cut to it. The server prices the player's worth without this limit. A multiplayer server computes purchase prices with the default value; client and server are expected to use the same value. | [BaseMarket.cpp](../../src/Freelancer/Client/NeuroNet/Economy/BaseMarket.cpp) |
| `default_stock` | int | 2130706432 | units | at least 0 | client | Stock the client gives a good whose market entry has a minimum stock other than 0 and a maximum stock above 0; buying lowers it until the next docking. 0 hides such goods. | [BaseMarket.cpp](../../src/Freelancer/Client/NeuroNet/Economy/BaseMarket.cpp) |
| `stock_from_market_file` | bool | false | - | true, false | client | Use the maximum stock in each market entry instead of default_stock. The client restocks on docking. The server does not track stock. | [BaseMarket.cpp](../../src/Freelancer/Client/NeuroNet/Economy/BaseMarket.cpp) |
| `base_price_list` | bool | true | - | true, false | client | A commodity's infocard and trade route window list every visited base with a market for it, with its price and whether it sells the commodity; false leaves both lists empty. | [NNCommodityByBase.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNCommodityByBase.cpp) |
| `hidden_base_name_ids` | int list | 261159, 261166, 261160, 60225, 60223, 196842, 196690, 196764, 196765, 196799 | string id | up to 64 values, each 0 to 1048575 | client | Bases, by the string id of their name, that a commodity's info card and trade route window leave out; bases without a name are always left out. Up to 64 values. | [NNCommodityByBase.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNCommodityByBase.cpp) |

## `[Mine]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `inherit_angular_velocity` | bool | true | - | true, false | client and server, must match | On: a dropped mine spins with the angular velocity of the ship that dropped it. Off: it leaves without spin. | [Mine.cpp](../../src/Game/Common/Objects/Mine.cpp) |

## `[Missiles]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `seeker_fov_check` | bool | true | - | true, false | server | On: a guided missile keeps its target only while the target is inside its seeker cone (seeker_fov_deg) and range. Off: the range alone counts, so a missile turns back for a target behind it. | [Projectile.cpp](../../src/Game/Common/Objects/Projectile.cpp) |

## `[Missions]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `nav_path_target_margin` | float | 200 | m | at least 0 | server | Distance added to the target radius of a story mission's path objective; a player nearer the target than the sum gets no path. | [MissionNNPath.cpp](../../src/Game/Content/Missions/MissionNNPath.cpp) |
| `fail_on_friendly_fire` | bool | true | - | true, false | server | A story mission fails when the player attacks a friendly or neutral object the mission does not exempt. | [MissionScript.cpp](../../src/Game/Content/Missions/MissionScript.cpp) |
| `play_space_scripts` | bool | true | - | true, false | server | Play mission cutscenes in space, including camera movements, effects and audio. Disabling them leaves related mission actions active, such as temporary invulnerability and NPC silence. | [PubSpace.cpp](../../src/Game/Server/Space/PubSpace.cpp) |

## `[Mouse]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `speed_min` | float | 0.25 | factor | at least 0 | client | Mouse speed multiplier with the mouse speed slider of the options at its lowest setting. | [Mouse.cpp](../../src/Freelancer/Client/Common/Mouse.cpp) |
| `speed_span` | float | 1.75 | factor | at least 0 | client | How much the mouse speed multiplier rises from the lowest to the highest setting of the mouse speed slider (speed_min + speed_span at the top). | [Mouse.cpp](../../src/Freelancer/Client/Common/Mouse.cpp) |
| `cursor_speed` | double | 0.00125 | surface widths per count | at least 0 | client | Cursor movement per mouse count as a fraction of the screen width, multiplied by the mouse speed option (0.00125 moves 1 pixel per count at 800 pixels). | [Mouse.cpp](../../src/Freelancer/Client/Common/Mouse.cpp) |
| `hide_cursor_outside_window` | bool | true | - | true, false | client | In a window the game's cursor is not drawn while it is outside the window, and the Windows cursor is shown only outside it, which stops it flickering at the window's edges. | [Mouse.cpp](../../src/Freelancer/Client/Common/Mouse.cpp) |
| `touchpad_scrolling` | bool | false | - | true, false | client | Use Windows wheel events to support touchpads that DirectInput misses. Mouse wheel scrolling still works. | [Mouse.cpp](../../src/Freelancer/Client/Common/Mouse.cpp) |
| `confine_cursor` | bool | false | - | true, false | client | In a framed or borderless window, false keeps the cursor inside only during mouse flight. Set true to keep it inside whenever the game has focus. Exclusive full screen always keeps it inside. | [Mouse.cpp](../../src/Freelancer/Client/Common/Mouse.cpp) |

## `[NavMap]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `view_switch_time` | float | 0.4 | s | at least 0.001 | client | Length of the fade between the universe and a system view. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `zoom_in_time` | float | 1.5 | s | at least 0.001 | client | Length of the zoom into the system map on a click. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `zoom_out_time` | float | 1.5 | s | at least 0.001 | client | Length of the zoom back out to the whole system map. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `zoom_factor` | double | 8.6 | times | at least 0.001 | client | Magnification of the zoomed system map; the map mesh, the items and the grid labels follow it. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `zoomed_pan_limit` | float | 0.5 | map sizes | at least 0 | client | How far the zoomed system map can be dragged from its centre, as a fraction of the map's size. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `grid_letter_start_x` | float | -0.279 | screen units | any | client | x of the grid letter A under the system map; the letters B to H follow at grid_label_spacing. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `grid_number_start_y` | float | 0.252 | screen units | any | client | y of the grid number 1 left of the system map; the numbers 2 to 8 follow downwards at grid_label_spacing. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `grid_label_spacing` | float | 0.07 | screen units | any | client | Distance between neighbouring grid letters and grid numbers. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `grid_letter_y` | float | -0.294 | screen units | any | client | y of the row of grid letters under the system map. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `grid_number_x` | float | -0.309 | screen units | any | client | x of the column of grid numbers left of the system map. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `grid_letter_min_x` | float | -0.31 | screen units | any | client | A grid letter moved left of this x by zoom or drag is hidden. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `grid_letter_max_x` | float | 0.23 | screen units | any | client | A grid letter moved right of this x by zoom or drag is hidden. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `grid_number_min_y` | float | -0.257 | screen units | any | client | A grid number moved below this y by zoom or drag is hidden. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `grid_number_max_y` | float | 0.274 | screen units | any | client | A grid number moved above this y by zoom or drag is hidden. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `pick_box_half_width` | float | 0.35 | screen units | at least 0 | client | Half width of the nav map window's click area; clicks inside it do not reach the space view behind it. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `pick_box_half_height` | float | 0.33 | screen units | at least 0 | client | Half height of the nav map window's click area. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `system_name_x` | float | -0.274 | screen units | any | client | x of the system or universe name under the map. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `system_name_y` | float | -0.252 | screen units | any | client | y of the system or universe name under the map. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `label_top_limit` | float | -0.198 | screen units | any | client | Top bound for object name labels on the map: a label whose y is greater than minus this value is left out. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `label_bottom_limit` | float | 0.192 | screen units | any | client | Hide map labels that extend below the map. The client compares label height minus its y coordinate with this limit. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `universe_map_stretch_x` | double | 1.175 | factor | any | client | Horizontal stretch of the universe map's background mesh and of the legend mesh. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `universe_map_stretch_y` | double | 1.5 | factor | any | client | Vertical stretch of the universe map's background mesh and of the legend mesh. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `universe_pos_scale` | float | 0.06666667 | per pos unit | any | client | Scale from a universe.ini [system] pos to a fraction of universe_map_span on the universe map. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `universe_map_span` | float | 200000 | map units | any | client | Universe map width that the scaled [system] positions span. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `universe_map_offset` | float | 100000 | map units | any | client | Shift subtracted from a system's scaled x and y on the universe map, for the systems and the player marker. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `universe_map_lift` | float | 5000 | map units | any | client | Extra shift added to a system's vertical place on the universe map, for the systems and the player marker. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `universe_map_extent` | float | 112000 | map units | at least 1 | client | Half width and half height of the universe map in map units; systems outside it are pinned to its edge. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `universe_map_scale` | float | 1 | factor | at least 0.001 | client | Scale of the item positions on the universe map. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `jump_link_width` | float | 0.005 | screen units | at least 0 | client | Half width of a jump connection band on the universe map (route bands keep their width). | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `universe_star_size_min` | int | 3000 | map units | 0 to 2000000000 | client | Smallest rest size of a system's star on the universe map. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `universe_star_size_range` | int | 2000 | map units | 0 to 65537 | client | Random spread added to universe_star_size_min per star. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `universe_star_pulse` | bool | true | - | true, false | client | The stars on the universe map pulse in size, each at a random phase and rate; false keeps them still. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `universe_star_pulse_rate` | float | 0.01 | cycles per second | at least 0 | client | Pulse speed per step of a star's random rate (1 to 100 steps). | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `universe_star_highlight_moves` | bool | true | - | true, false | client | The flickering highlight moves to another random star of the universe map every 0.1 to 2.1 s; false keeps it where it starts. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `system_map_extent` | float | 112000 | map units | at least 1 | client | Half width and half height of the system map in map units; objects outside it are pinned to its edge. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `draw_trade_lanes` | bool | true | - | true, false | client | The system map draws the trade lanes as animated bands. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `trade_lane_frame_time` | float | 0.06666667 | s | at least 0 | client | Time per frame of the trade lane band animation on the system map. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `player_marker_limit` | float | 112000 | map units | at least 0 | client | Beyond this distance from the map centre on either axis the player marker is pinned to the edge and turns into an arrow. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `group_position_poll_interval` | float | 1 | s | at least 1 | client | Interval between requests for group members' positions while the multiplayer nav map is open. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `universe_star_tint` | enum | random | - | one of random, red, green, blue, cyan, magenta, yellow, grey | client | Colour the stars of the universe map pulse in: random (each star its own), or one of red, green, blue, cyan, magenta, yellow, grey for all. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `filter_tooltip_ids` | int list | 1235, 1236, 1313, 1358, 1359, 967 | string id | 6 values, each 0 to 1048575 | client | Tool tips of the nav map's filter buttons, 6 values: physical, political, patrol paths, legend, mineable zones, known bases. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `jump_link_colour` | colour | 0, 64, 128, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Colour of a jump connection on the universe map along its centre line; the band fades to jump_link_edge_colour at its sides. | [NNNavMapDraw.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMapDraw.cpp) |
| `jump_link_edge_colour` | colour | 0, 16, 32, 0 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Colour of a jump connection on the universe map at the sides of its band. | [NNNavMapDraw.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMapDraw.cpp) |
| `filter_title_ids` | int list | 1338, 1339, 1340, 1341, 1360, 1361, 1, 968 | string id | 8 values, each 0 to 1048575 | client | Title of the nav map per filter, 8 values: physical, political, patrol paths, missions, legend, mineable zones, infocard, known bases. | [NNNavMapPanels.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMapPanels.cpp) |
| `sector_row_offset` | float | 2700 | nav map units | -10000000 to 10000000 | client | Added to a position's scaled z before its sector row is looked up for the sector text (target info, nav map); the drawn grid stays. | [HUDTargetBase.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetBase.cpp) |
| `sector_start` | float | -99999 | nav map units | -10000000 to 10000000 | client | Lower edge of the first sector row and column of the sector text. | [HUDTargetBase.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetBase.cpp) |
| `sector_size` | float | 33333 | nav map units | 1 to 10000000 | client | Width of a sector row and column of the sector text; eight bands follow sector_start, positions past them name the last. | [HUDTargetBase.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetBase.cpp) |
| `tradelane_rings_start_known` | bool | true | - | true, false | client | On: trade lane rings, like suns, count as visited in space from the start, whatever their visit line says. Off: only suns do; a ring counts as visited once the player has come near it. In multiplayer this gives the player the names of trade lane rings not yet visited; servers that forbid it need their own check. | [Solar.cpp](../../src/Game/Common/Objects/Solar.cpp) |
| `tradelane_rings_visited` | bool | false | - | true, false | client | On: every trade lane ring that names a next ring starts as visited on the nav map (a later visit line of the object still counts). In multiplayer this gives the player the trade lane network on the nav map before flying it; servers that forbid it need their own check. | [Universe.cpp](../../src/Game/Common/Universe/Universe.cpp) |
| `star_forces_visit` | bool | true | - | true, false | client | On: an object with a star line is visited on the nav map whatever its visit line says. Off: a visit line after the star line wins. | [Universe.cpp](../../src/Game/Common/Universe/Universe.cpp) |

## `[Network]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `max_server_packet_size` | int | 102400 | bytes | 10240 to 16777216 | server | Maximum size of an outgoing server packet. The server skips larger packets, for example character records with extensive cargo or visit lists. | [Transport.cpp](../../src/Network/RemoteClient/Transport.cpp) |
| `max_client_packet_size` | int | 10240 | bytes | 10240 to 16777216 | client | Maximum size of a packet sent by the client. The client skips larger packets. | [RemoteServerConnection.cpp](../../src/Network/RemoteServer/RemoteServerConnection.cpp) |

## `[NPC]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `gun_burst_pauses` | bool | true | - | true, false | server | NPC guns rest between bursts for the pilot's gun_fire_no_burst_interval_time; false lets them fire on every refire tick. | [AIFireControl.cpp](../../src/Game/Common/AI/AIFireControl.cpp) |
| `gun_fire_cone_angle` | float | 3 | degrees | 0.001 to 180 | server | Half-angle of the cone around a gun's direction in which an NPC gun or auto turret counts as pointing at its target and fires. | [AIFireControl.cpp](../../src/Game/Common/AI/AIFireControl.cpp) |
| `buzz_target_types` | flags | fighter, freighter | - | any of fighter, freighter, gunboat, cruiser, transport, capital, mining, separated by commas, or nothing | server | Ship types of a target NPCs make head-on and pass-by runs at (the buzz behaviour); nothing turns the runs off. | [BuzzBehavior.cpp](../../src/Game/Common/AI/Behaviors/BuzzBehavior.cpp) |
| `hostile_attitude` | float | -0.6 | attitude (-1 to 1) | -1 to 1 | client and server | Attitude at or below which a ship counts as hostile when a ship picks a formation leader and when a capital ship gathers the positions of hostile ships. The other hostility tests keep -0.6. | [FormationBehavior.cpp](../../src/Game/Common/AI/Behaviors/FormationBehavior.cpp) |
| `target_scan_range` | float | 5000 | m | at least 0 | server | Radius within which an NPC looks for hostile ships to attack; attack_preference ranges apply only to ships inside it. A pilot's range threshold uses two thirds or one third of it. | [TargetManager.cpp](../../src/Game/Common/AI/TargetManager.cpp) |
| `player_enemy_clamp_min` | int | 2 | ships | at least 0 | server | An NPC attacks a player outright when fewer than this many enemies target him. Act_PlayerEnemyClamp of a mission replaces the value for the rest of the session. | [TargetManager.cpp](../../src/Game/Common/AI/TargetManager.cpp) |
| `player_enemy_clamp_max` | int | 2 | ships | at least 0 | server | An NPC passes over a player that more than this many enemies target while it has other candidates. Act_PlayerEnemyClamp of a mission replaces the value for the rest of the session. | [TargetManager.cpp](../../src/Game/Common/AI/TargetManager.cpp) |
| `player_enemy_clamp` | bool | true | - | true, false | server | NPCs apply player_enemy_clamp_min and player_enemy_clamp_max when they choose a player to attack; false picks among the candidates at random. | [TargetManager.cpp](../../src/Game/Common/AI/TargetManager.cpp) |
| `player_matches_as_fighter_freighter` | bool | true | - | true, false | server | A player's ship matches an NPC's attack_preference entries as a fighter or freighter whatever it is; false matches it by its own ship type. | [TargetManager.cpp](../../src/Game/Common/AI/TargetManager.cpp) |
| `fire_only_when_aimed` | bool | true | - | true, false | server | On: an NPC fires a gun or launches a missile only while the weapon has a lock target inside its fire cone (a turret: inside its joint limits). Off: every weapon counts as aimed at the NPC's target. | [EGun.cpp](../../src/Game/Common/Equipment/EGun.cpp) |

## `[NpcLife]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `persist_distance_sp` | float | 2500 | m | at least 0 | server | In single player, NPC lifetimes stop counting down within this radius of the player. Outside it, the countdown accelerates with distance. | [SystemInfo.cpp](../../src/Game/Content/Universe/SystemInfo.cpp) |
| `persist_distance_mp` | float | 6500 | m | at least 0 | server | In multiplayer, NPC lifetimes stop counting down within this radius of any player. Outside it, the countdown accelerates with distance. | [SystemInfo.cpp](../../src/Game/Content/Universe/SystemInfo.cpp) |
| `lane_end_persist_distance_sp` | float | 4000 | m | at least 0 | server | Keep NPCs alive within this radius of the exit ring while the player travels through the trade lane in single player. | [SystemInfo.cpp](../../src/Game/Content/Universe/SystemInfo.cpp) |
| `lane_end_persist_distance_mp` | float | 4000 | m | at least 0 | server | Keep NPCs alive within this radius of the exit ring while any player travels through the trade lane in multiplayer. | [SystemInfo.cpp](../../src/Game/Content/Universe/SystemInfo.cpp) |

## `[NpcNames]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `freighters_named_like_fighters` | bool | true | - | true, false | server | NPC freighters get pilot names like fighters; false gives them the ship name, large ship designation and large ship name of capital ships (only in factions with large_ship_names). | [NpcNames.cpp](../../src/Game/Content/NPCs/NpcNames.cpp) |

## `[NpcReputation]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `ally_hostility_range` | float | 5000 | m | at least 0 | server | Reach of the scan that turns NPCs hostile to whoever is hostile to their friends: objects within this of a player ship (at most 32), and friends and foes within this of each other. | [CombatReputation.cpp](../../src/Game/Content/NPCs/CombatReputation.cpp) |
| `ally_attitude` | float | 0.6 | attitude | -1 to 1 | server | Attitude at or above which that scan counts an NPC as the friend of another. | [CombatReputation.cpp](../../src/Game/Content/NPCs/CombatReputation.cpp) |
| `ally_hostility_immune_attitude` | float | 1 | attitude | -1 to 2 | server | Attitude at or above which that scan never turns an NPC hostile to a party; above 1 no attitude protects. | [CombatReputation.cpp](../../src/Game/Content/NPCs/CombatReputation.cpp) |
| `friendly_fire_attitude` | float | 1 | attitude | -1 to 2 | server | Attitude of a damaged ship or base towards the attacker at or above which the damage does not provoke it; above 1 every hit provokes. | [CombatReputation.cpp](../../src/Game/Content/NPCs/CombatReputation.cpp) |

## `[NpcSpawn]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `exclusion_spheres` | bool | true | - | true, false | server | NPC spawns keep out of the exclusion spheres around players, spawn points, missions and random-mission vignettes; false lets them appear inside every such sphere. | [SpaceSupport.cpp](../../src/Game/Content/SpaceSupport/SpaceSupport.cpp) |
| `arrival_radius_min` | double | 100 | m | at least 0 | server | Nearest distance from the player at which an arriving cruise formation appears; also the sphere around the player that no arrival may enter. | [SpawnPlacement.cpp](../../src/Game/Content/SpaceSupport/SpawnPlacement.cpp) |
| `arrival_radius_max` | double | 1875 | m | at least 0 | server | Farthest distance from the player at which an arriving cruise formation appears; below arrival_radius_min it counts as equal. | [SpawnPlacement.cpp](../../src/Game/Content/SpaceSupport/SpawnPlacement.cpp) |
| `spawn_radius` | double | 2500 | m | at least 0 | server | Distance from the player (plus up to 50 m) at which cruising and buzzing formations appear; also the sphere around the player they may not appear in. | [SpawnPlacement.cpp](../../src/Game/Content/SpaceSupport/SpawnPlacement.cpp) |
| `other_player_exclusion_radius` | float | 2500 | m | at least 0 | server | Distance from every other player's ship within which cruising, buzzing and launching formations do not appear. | [SpawnPlacement.cpp](../../src/Game/Content/SpaceSupport/SpawnPlacement.cpp) |
| `patrol_path_step` | float | 200 | m | at least 0 | server | Distance between the 15 positions checked along a patrol path when placing a patrol_path leader. | [SpawnPlacement.cpp](../../src/Game/Content/SpaceSupport/SpawnPlacement.cpp) |
| `patrol_path_min_distance` | float | 2500 | m | at least 0 | server | Nearest distance from the player at which a patrol_path leader that is not arriving appears on its path; keep it below 14 times patrol_path_step. | [SpawnPlacement.cpp](../../src/Game/Content/SpaceSupport/SpawnPlacement.cpp) |
| `tradelane_arrival_offset` | float | 3750 | m | any | server | Distance along the lane from the first ring to the formation spawn point. Formations in zones ahead of the player start at the ring. | [SpawnPlacement.cpp](../../src/Game/Content/SpaceSupport/SpawnPlacement.cpp) |
| `tradelane_entry_min_distance` | int | 5000 | m | at least 0 | server | Minimum distance from the spawn point to the entry ring for an arriving formation. The game skips closer rings. | [SpawnPlacement.cpp](../../src/Game/Content/SpaceSupport/SpawnPlacement.cpp) |
| `cruise_band_height` | float | 500 | m | at least 0 | server | Height of the band around the player's height in which cruising formations appear, and of the cylinder their destination lies in. | [SpawnPlacement.cpp](../../src/Game/Content/SpaceSupport/SpawnPlacement.cpp) |
| `cruise_destination_radius` | float | 2000 | m | at least 0 | server | Maximum horizontal distance from the player to the destination of a newly spawned cruise formation. | [SpawnPlacement.cpp](../../src/Game/Content/SpaceSupport/SpawnPlacement.cpp) |
| `spawn_height_band` | bool | true | - | true, false | server | Cruising and buzzing formations appear only within a height band around the player; false lets them appear anywhere on their sphere. | [SpawnPlacement.cpp](../../src/Game/Content/SpaceSupport/SpawnPlacement.cpp) |
| `destination_near_player` | bool | true | - | true, false | server | Cruising and buzzing formations fly to a point near the player; false makes them fly to a point near where they appear. | [SpawnPlacement.cpp](../../src/Game/Content/SpaceSupport/SpawnPlacement.cpp) |

## `[Paths]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `user_folder` | text | Freelancer | - | a file or folder name, no path, up to 63 characters | client and server | Folder of the game in the user's local application data (FLSpew.txt) and in documents_folder (saves, accounts, PerfOptions.ini, the key map); it is created when missing. | [CmnMisc.cpp](../../src/Game/Common/Core/CmnMisc.cpp) |
| `documents_folder` | text | My Games | - | a file or folder name, no path, up to 63 characters | client and server | Folder in the user's Documents folder that holds user_folder; it is created when missing. | [CmnMisc.cpp](../../src/Game/Common/Core/CmnMisc.cpp) |
| `screenshot_folder` | text | FreelancerShots | - | a file or folder name, no path, up to 31 characters | client | Screenshot subfolder under screenshot_root. Created when missing. | [CmnMisc.cpp](../../src/Game/Common/Core/CmnMisc.cpp) |
| `screenshot_root` | enum | auto | - | one of auto, pictures, game | client | Choose where to create screenshot_folder. Auto follows folders_beside_game. Pictures uses the user's Pictures folder. Game uses the folder above EXE. Changing this setting leaves saves and settings in place. | [CmnMisc.cpp](../../src/Game/Common/Core/CmnMisc.cpp) |
| `folders_beside_game` | bool | false | - | true, false | client and server | Saves, accounts and settings (documents_folder\\user_folder) and screenshots (when screenshot_root is auto) go into the folder that holds the EXE folder instead of the user's Documents and Pictures folders. That folder has to be writable. FLSpew.txt stays in the local application data. | [CmnMisc.cpp](../../src/Game/Common/Core/CmnMisc.cpp) |

## `[PatrolPath]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `dock_object_distance` | float | 5000 | m | at least 0 | server | Distance from a patrol path point within which a ring, gate, station, jump hole or other dockable object becomes a dock target of the NPCs on that path. | [PatrolPath.cpp](../../src/Game/Content/Encounters/PatrolPath.cpp) |

## `[Physics]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `collision_tolerance` | float | 0.01 | m | 0.0001 to 1 | client and server, must match | Base distance used to calculate contact, friction and impact thresholds throughout the physics simulation. | [PhysicalSystem.cpp](../../src/Game/Common/Physics/PhysicalSystem.cpp) |
| `slow_motion_extra_damping` | bool | true | - | true, false | client and server, must match | Objects moving slowly get 0.1 extra linear and angular damping, so they come to rest (ships, loot, planets alike). Off, planets keep turning, as in Freelancer: HD Edition. On by default, because an original client or server has it on. | [PhysicalSystem.cpp](../../src/Game/Common/Physics/PhysicalSystem.cpp) |

## `[Player]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `auto_level` | bool | true | - | true, false | client | The player's ship starts with auto-level on, and the HUD's auto-level toggle with it. | [PlayerStartStates.h](../../src/include/Common/PlayerStartStates.h) |
| `level_camera` | bool | true | - | true, false | client | The player's ship and the chase camera start with the level camera on. | [PlayerStartStates.h](../../src/include/Common/PlayerStartStates.h) |

## `[PlayerInfo]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `always_listed_factions` | text | li_p_grp | - | names separated by commas, up to 255 characters | client | Groups the reputation screen lists from the start, by nickname of at most 15 characters: the client marks them visited and tells the server, which keeps the mark in the save. | [NNPlayerInfo.cpp](../../src/Freelancer/Client/NeuroNet/NNPlayerInfo.cpp) |

## `[Plugins]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `game` | text | console | - | names separated by commas, up to 255 characters | client and server | The plugins of the game and of its single player server, separated by commas, loaded in this order. A plugin N is the file N_client.dll beside freelancer.exe, the file N_server.dll beside it, or both. Empty: no plugin. The console is the single player console. | [PluginHost.cpp](../../src/Game/Common/Core/PluginHost.cpp) |
| `server` | text |  | - | names separated by commas, up to 255 characters | server | The plugins of FLServer, separated by commas, loaded in this order: the file N_server.dll beside FLServer.exe for each name N. Empty: no plugin. | [PluginHost.cpp](../../src/Game/Common/Core/PluginHost.cpp) |

## `[PopUpDialog]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `pause_in_space` | bool | true | - | true, false | client | A mission pop-up dialog in space pauses the game until it closes. | [NNMissionMessage.cpp](../../src/Freelancer/Client/NeuroNet/Missions/NNMissionMessage.cpp) |
| `lock_controls` | bool | true | - | true, false | client | A mission pop-up dialog takes the flight controls until a button closes it. | [NNMissionMessage.cpp](../../src/Freelancer/Client/NeuroNet/Missions/NNMissionMessage.cpp) |

## `[RandomMission]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `zone_range_scale` | float | 300 | m per range unit | at least 1 | server | Metres per unit of the range (90, plus 30 per other player in multiplayer, at most 300) within which a random mission looks for objective zones near the base, along trade lanes and through jumps. | [RandomMission.cpp](../../src/Game/Content/RandomMissions/RandomMission.cpp) |
| `excluded_enemy_groups` | text | fc_n_grp | - | names separated by commas, up to 511 characters | server | Groups, by nickname, that a random mission never picks as the enemy from the zone populations. | [RandomMission.cpp](../../src/Game/Content/RandomMissions/RandomMission.cpp) |
| `mp_even_difficulty` | bool | false | - | true, false | server | In multiplayer a job's difficulty is drawn evenly between the base's minimum and maximum difficulty (mbases.ini). Off: two jobs in three get a raised maximum, and the draw leans towards the minimum. | [RandomMissionDB.cpp](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp) |
| `max_difficulty` | float | 100 | difficulty | at least 0 | server | Highest random mission difficulty: rank_diff lines, mbases.ini misn lines and picked jobs are clamped to it, offers and bonus loot entries above it are dropped. Difficulties above the last Diff2Money.ini line pay nothing, so such offers are dropped too. | [RandomMissionDB.cpp](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp) |
| `formation_size_weights_sp` | int list | 0, 0, 3, 9, 6, 2, 1, 1, 1 | weight per ship count | up to 32 values, each 0 to 1000000 | server | Relative weights for single-player formation sizes, starting at zero ships. Larger sizes than the list covers are excluded. npcranktodiff.ini limits the available sizes by rank. | [RandomMissionGen.cpp](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp) |
| `formation_size_weights_mp` | int list | 0, 0, 2, 3, 9, 6, 4, 2, 1 | weight per ship count | up to 32 values, each 0 to 1000000 | server | Relative weights for multiplayer formation sizes, starting at zero ships. The server excludes sizes beyond the list. | [RandomMissionGen.cpp](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp) |
| `assassinate_target_distance` | float | 6000 | m | at least 500 | server | Greatest distance from the objective at which an assassination mission's target ships are placed; the least is 500 m less. | [RandomMissionGen.cpp](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp) |
| `npc_ship_class` | text | class_fighter | - | any text, up to 63 characters | server | NPC ship class (npcships.ini) of the ships random missions spawn; its ships need levels in npcranktodiff.ini. | [RandomMissionGen.cpp](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp) |
| `return_to_battle_time_sp` | float | 30 | s | at least 2 | server | Time the player has in single player to return to the combat area of a random mission before it fails. | [RandomMissionMachine.cpp](../../src/Game/Content/RandomMissions/RandomMissionMachine.cpp) |
| `return_to_battle_time_mp` | float | 45 | s | at least 2 | server | Time the players have in multiplayer to return to the combat area of a random mission before it fails. | [RandomMissionMachine.cpp](../../src/Game/Content/RandomMissions/RandomMissionMachine.cpp) |
| `wave_spawn_distance` | float | 2625 | m | at least 0 | server | Initial search radius for a clear spawn location for each wave after the first. | [RandomMissionMachine.cpp](../../src/Game/Content/RandomMissions/RandomMissionMachine.cpp) |
| `npc_leash_range` | float | 2000 | m | at least 0 | server | Distance random mission NPCs stay within around their group's spawn point or the main battle; they attack ships within twice this. | [RandomMissionMachine.cpp](../../src/Game/Content/RandomMissions/RandomMissionMachine.cpp) |
| `npc_weapons_vs_fighters` | flags | GUNS | - | any of GUNS, GUIDED, UNGUIDED, TORPEDO, separated by commas, or nothing | server | Weapons random mission NPCs use against fighters; against weapons platforms, solars and anything else they use all four. | [RandomMissionMachine.cpp](../../src/Game/Content/RandomMissions/RandomMissionMachine.cpp) |
| `ship_spawn_range` | float | 2500 | m | at least 0 | server | Spawn mission ships when the player comes within this distance of a preliminary encounter or the main battle. | [RandomMissionVignette.cpp](../../src/Game/Content/RandomMissions/RandomMissionVignette.cpp) |
| `solar_spawn_range` | float | 7500 | m | at least 0 | server | Spawn mission structures when the player comes within this distance of the main battle. | [RandomMissionVignette.cpp](../../src/Game/Content/RandomMissions/RandomMissionVignette.cpp) |
| `combat_area_radius` | float | 3500 | m | at least 0 | server | Radius of a random mission's combat area up to the main battle; from the main battle on the area is 6000 m wider. Keep it above combat_area_margin. | [RandomMissionVignette.cpp](../../src/Game/Content/RandomMissions/RandomMissionVignette.cpp) |
| `combat_area_margin` | float | 250 | m | at least 0 | server | Distance the player must travel beyond the combat boundary to leave the area or back inside it to return. | [RandomMissionVignette.cpp](../../src/Game/Content/RandomMissions/RandomMissionVignette.cpp) |
| `return_to_battle_tick` | float | 5 | s | at least 0.1 | server | Interval at which the return-to-battle countdown of a random mission updates its remaining time. | [RandomMissionVignette.cpp](../../src/Game/Content/RandomMissions/RandomMissionVignette.cpp) |

## `[Rank]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `max_level` | int | 40 | level | at least 1 | server | Cap ranks from [PlayerToughnessScale] ptough_graph_pt entries at this level. | [ContentPlayerStateLoad.cpp](../../src/Game/Content/Core/ContentPlayerStateLoad.cpp) |
| `from_worth` | bool | true | - | true, false | server | The player's rank and the money needed for the next rank follow the player's worth; false leaves both as they are once the worth reaches the first ptough_graph_pt point. | [ContentPlayerStateLoad.cpp](../../src/Game/Content/Core/ContentPlayerStateLoad.cpp) |

## `[Repair]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `hull_cost_from_ship_price` | bool | false | - | true, false | client | Hull repair costs the ship's price (the first good whose ship is the player's ship, normally the hull) times the damage times the base's ship_repair_cost, instead of the hull hit points times the damage times ship_repair_cost. A ship without such a good keeps the hit points. In multiplayer this gives the player another hull repair price, which the client computes; servers that forbid it need their own check. | [NNRepair.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNRepair.cpp) |
| `equipment_cost_fraction` | float | 0.3 | fraction of the price | at least 0 | client | Repair cost equals market price times this fraction, the damage fraction (1 - health) and the item count. | [NNRepair.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNRepair.cpp) |
| `list_unnamed_equipment` | bool | false | - | true, false | client | The repair list also shows damaged equipment whose archetype has no ids_name, with an empty name. | [NNRepair.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNRepair.cpp) |

## `[Reputation]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `story_factions` | text | fc_ln_grp,fc_kn_grp,fc_rn_grp,fc_n_grp,fc_or_grp,fc_f_grp,fc_q_grp,fc_ouk_grp,fc_uk_grp | - | names separated by commas, up to 511 characters | client and server | Faction nicknames hidden on the reputation screen and excluded from player affiliations. | [Reputation.cpp](../../src/Game/Common/Reputation/Reputation.cpp) |
| `affiliation_join_feeling` | float | 0.9 | feeling (-1 to 1) | -1 to 1 | client and server | Feeling towards a faction (not a story faction) above which it becomes the player's affiliation, once the player's feeling towards the current one is 0.65 or less. Keep it above 0.65. | [Vibe.cpp](../../src/Game/Common/Reputation/Vibe.cpp) |
| `friendly_threshold` | float | 0.2 | reputation | -1 to 1 | server | Reputation at or above which one faction counts as friendly to another: job board offers, encounter factions, random encounter and trade lane attack hostility. | [Cargo.cpp](../../src/Game/Content/NPCs/Cargo.cpp) |
| `hostile_threshold` | float | -0.2 | reputation | -1 to 1 | server | Reputation at or below which one faction counts as hostile to another for the same choices (between it and friendly_threshold: neutral); keep it below friendly_threshold. | [Cargo.cpp](../../src/Game/Content/NPCs/Cargo.cpp) |
| `depot_destroyed_change` | float | -0.1 | reputation | -2 to 2 | server | Reputation change with the owner (and its friends) when a player destroys a cargo pod of a destroyable depot. | [CombatReputation.cpp](../../src/Game/Content/NPCs/CombatReputation.cpp) |
| `max_reputation` | double | 0.9 | reputation | 0 to 1 | server | Cap the resulting faction reputation from kills, damage, bribes, mission rewards and empathy at plus or minus this value. Direct assignments bypass the limit. | [FactionProps.cpp](../../src/Game/Content/NPCs/FactionProps.cpp) |

## `[Saves]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `reuse_restart_file` | bool | false | - | true, false | server | Single player loads the existing Restart.fl at login. Off: the old Restart.fl is skipped and written anew from the new-game template at every login. | [PlayerData.cpp](../../src/Game/Server/PlayerData.cpp) |
| `restart_file_name` | text | Restart | - | a file or folder name, no path, up to 63 characters | server | Name, without .fl, of the save in each account folder that a new single player game starts from; it is never offered for deletion. A save of the old name counts as an ordinary save. | [PlayerData.cpp](../../src/Game/Server/PlayerData.cpp) |
| `encrypt_saves` | bool | false | - | true, false | server | Character files (saves, Restart.fl, multiplayer characters) are written in the FLS1 cipher. Off: they stay plain text; both forms load. | [SaveGame.cpp](../../src/Game/Server/SaveGame.cpp) |

## `[Scanner]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `always_scan` | bool | false | - | true, false | client and server | On: every ship's scanner refreshes its contact list each tick, also on NPC ships in the server and on the ships a process updates in reduced form; NPC countermeasure droppers then see incoming missiles. Costs one range query per ship per tick. | [EScanner.cpp](../../src/Game/Common/Equipment/EScanner.cpp) |

## `[Screenshots]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `format` | enum | png | - | one of bmp, png, jpg | client | File format of the screen shots: bmp, png or jpg. | [MainCommandHandler.cpp](../../src/Freelancer/Client/Core/MainCommandHandler.cpp) |
| `name_with_place` | bool | false | - | true, false | client | The file name of a screen shot carries the player's ship, base and system after the number (screen12 - Patriot - Manhattan - New York); false names it screen12 only. | [MainCommandHandler.cpp](../../src/Freelancer/Client/Core/MainCommandHandler.cpp) |

## `[Server]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `max_distance_from_origin` | double | 750000 | m | at least 0 | server | Distance from the system origin beyond which the server destroys a player ship in multiplayer. | [PlayerData.cpp](../../src/Game/Server/PlayerData.cpp) |
| `object_update_radius` | float | 10000 | m | at least 0 | server | Distance from a player ship within which the server runs objects (AI, solar guns, fuses, timers); objects further from every player, docking solars excepted, are not updated. One scan holds at most 2048 objects, so a larger radius in a crowded system drops objects from the update. | [StarSystem.cpp](../../src/Game/Server/Space/StarSystem.cpp) |

## `[ServerList]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `direct_servers` | text | 127.0.0.1:2302 | - | names separated by commas, up to 511 characters | client | Comma-separated host:port entries to query directly whenever the multiplayer server browser starts. The -s command-line switch specifies a single server. | [Main.cpp](../../src/Freelancer/Client/Core/Main.cpp) |
| `version_filter_starts_on` | bool | false | - | true, false | client | Initially show only servers matching the client's version. Players can change this in the filter dialog. | [PageServerSelect.cpp](../../src/Freelancer/Client/Interface/Pages/PageServerSelect.cpp) |

## `[ShipDealer]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `classes_left_on_old_ship` | flags | engine, scanner, tractor, power | - | any of commodity, power, engine, shield_generator, thruster, gun, mine_dropper, countermeasure_dropper, scanner, light, tractor, attached_fx, internal_fx, repair_droid, repair_kit, shield_battery, cloaking_device, munition, mine, countermeasure, armor, separated by commas, or nothing | client | Equipment classes of the old ship that do not move over to a new ship the player buys; the rest moves to a free hardpoint of the new ship, else into its hold. | [NNDealer.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNDealer.cpp) |
| `preview_spin_yaw` | float | 0 | degrees per second | any | client | Turn rate of the ship in the ship dealer's view about its vertical axis. | [NNShipTrader.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNShipTrader.cpp) |
| `preview_spin_pitch` | float | 0 | degrees per second | any | client | Turn rate of the ship in the ship dealer's view about its side axis. | [NNShipTrader.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNShipTrader.cpp) |
| `preview_spin_roll` | float | 0 | degrees per second | any | client | Turn rate of the ship in the ship dealer's view about its long axis. | [NNShipTrader.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNShipTrader.cpp) |
| `preview_yaw` | float | 162.581 | degrees | any | client | Turn about the vertical axis of a ship selected in the ship dealer's view. | [NNShipTrader.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNShipTrader.cpp) |
| `preview_pitch` | float | -71.6442 | degrees | any | client | Turn about the side axis of a ship selected in the ship dealer's view. | [NNShipTrader.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNShipTrader.cpp) |
| `preview_roll` | float | 0 | degrees | any | client | Turn about the long axis of a ship selected in the ship dealer's view. | [NNShipTrader.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNShipTrader.cpp) |

## `[ShipPreview]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `fixed_camera_distance` | bool | true | - | true, false | client | The ship previews of the ship dealer, the ship trader and the inventory frame every ship at camera_distance; false frames each ship to its own size. | [ShipViewControl.cpp](../../src/Freelancer/Client/Interface/Controls/ShipViewControl.cpp) |
| `camera_distance` | float | 14 | m | at least 0 | client | Radius those ship previews frame while fixed_camera_distance is on; a larger value moves the camera further out. | [ShipViewControl.cpp](../../src/Freelancer/Client/Interface/Controls/ShipViewControl.cpp) |
| `zoom_speed` | float | 3 | m per wheel notch | at least 0 | client | Camera movement per wheel notch in dealer and inventory ship previews. Set to 0 to let the interface handle scrolling. | [ShipViewControl.cpp](../../src/Freelancer/Client/Interface/Controls/ShipViewControl.cpp) |
| `zoom_inverse` | bool | false | - | true, false | client | Reverse the mouse wheel direction in ship previews. | [ShipViewControl.cpp](../../src/Freelancer/Client/Interface/Controls/ShipViewControl.cpp) |
| `zoom_min_distance` | float | 0 | m | any | client | Minimum zoom distance from the ship's centre. Negative values let the camera pass through the ship. | [ShipViewControl.cpp](../../src/Freelancer/Client/Interface/Controls/ShipViewControl.cpp) |
| `zoom_max_distance` | float | 100 | m | any | client | Maximum zoom distance from the ship's centre. | [ShipViewControl.cpp](../../src/Freelancer/Client/Interface/Controls/ShipViewControl.cpp) |

## `[Sound]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `inactive_volume` | float | 0 | - | 0 to 1 | client | Volume while another window has focus. 0 mutes the game, 0.5 halves the signal level and 1 keeps the normal volume. Overrides mute_when_inactive. | [EngineSettings.cpp](../../src/Freelancer/Client/Core/EngineSettings.cpp) |
| `mute_when_inactive` | bool | true | - | true, false | client | Legacy setting used only when inactive_volume is absent. True mutes background audio and false keeps full volume. | [EngineSettings.cpp](../../src/Freelancer/Client/Core/EngineSettings.cpp) |
| `load_sound_effects` | bool | true | - | true, false | client | Sound effects, voices and interface sounds load; false leaves the game without them (streamed music stays). | [EngineSettings.cpp](../../src/Freelancer/Client/Core/EngineSettings.cpp) |
| `interface_volume_follows_sfx` | bool | true | - | true, false | client | The sound effects volume slider also sets the interface volume; off, the interface volume keeps its value from PerfOptions.ini. | [NNPreferences.cpp](../../src/Freelancer/Client/NeuroNet/NNPreferences.cpp) |
| `ambience_volume_follows_music` | bool | true | - | true, false | client | The music volume slider also sets the ambience volume; off, the ambience volume keeps its value from PerfOptions.ini. | [NNPreferences.cpp](../../src/Freelancer/Client/NeuroNet/NNPreferences.cpp) |
| `sound_elements_min` | int | 32 | sounds | 8 to 128 | client | Lowest setting of the total sound elements slider. The mixer plays at least 8 and at most 128 sounds. | [NNPreferences.cpp](../../src/Freelancer/Client/NeuroNet/NNPreferences.cpp) |
| `sound_elements_max` | int | 120 | sounds | 8 to 128 | client | Highest setting of the total sound elements slider. The mixer plays at least 8 and at most 128 sounds. | [NNPreferences.cpp](../../src/Freelancer/Client/NeuroNet/NNPreferences.cpp) |

## `[Space]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `default_draw_range` | float | 40000 | m | at least 0 | client | Maximum draw distance for ships and small solars in systems without space_farclip. The camera far plane is 1000 m farther out. Multiplayer servers that restrict visibility must enforce their own limit. | [SceneObjDraw.cpp](../../src/Freelancer/Client/Space/SceneObjDraw.cpp) |
| `object_query_range` | float | 150000 | m | at least 0 | client | Search radius around the camera for small solars to draw each frame. Ships, projectiles, loot and debris are not limited by it. | [SceneObjDraw.cpp](../../src/Freelancer/Client/Space/SceneObjDraw.cpp) |
| `distant_far_plane` | float | 250000 | m | at least 1000 | client | Far plane of the passes that draw distant solars, the star sphere and asteroid bands, and of the level-of-detail pick of distant solars. The far clip still ends the ordinary object pass. In multiplayer this gives the player distant solars, the star sphere and asteroid bands drawn farther away; servers that forbid it need their own check. | [SceneObjDraw.cpp](../../src/Freelancer/Client/Space/SceneObjDraw.cpp) |
| `clamp_field_far_plane` | bool | true | - | true, false | client | Limit the fog distance deep inside a nebula to the system's far clip. Disabling this can increase visibility. Multiplayer servers must enforce their own limits. | [SceneObjDraw.cpp](../../src/Freelancer/Client/Space/SceneObjDraw.cpp) |

## `[SpaceDust]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `system_dust` | int | 80 | amount | 0 to 500 | client | Amount of a system's space dust at full dust detail; the dust effect's intensity is the amount times 0.002 (500 is full intensity), blended with system_dust_low_detail by the dust detail. | [SpaceDust.cpp](../../src/Freelancer/Client/Space/Environment/SpaceDust.cpp) |
| `system_dust_low_detail` | int | 30 | amount | 0 to 500 | client | Amount of a system's space dust at the lowest dust detail. | [SpaceDust.cpp](../../src/Freelancer/Client/Space/Environment/SpaceDust.cpp) |

## `[SpacePop]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `density_radius_sp` | float | 3750 | m | at least 0 | server | Single player: distance from the spawn point within which NPC ships count against a zone's density; also the reach of the density_restriction counts in single player and multiplayer. | [ZonePopulation.cpp](../../src/Game/Content/Encounters/ZonePopulation.cpp) |
| `density_radius_mp` | float | 9200 | m | at least 0 | server | Multiplayer: distance from the spawn point within which NPC ships count against a zone's density and the population budget. | [ZonePopulation.cpp](../../src/Game/Content/Encounters/ZonePopulation.cpp) |
| `heartbeat_interval` | float | 3 | s | at least 0.1 | server | Interval of the ambient population pass; the spawn chance per pass stays the same, so a shorter interval spawns more often. | [SpacePop.cpp](../../src/Game/Content/SpaceSupport/SpacePop.cpp) |
| `near_zone_distance` | float | 2000 | m | at least 0 | server | Distance from a player (or from the point past a lane end) within which population_additive zones spawn their encounters; at most 20 such zones count. | [SpacePop.cpp](../../src/Game/Content/SpaceSupport/SpacePop.cpp) |
| `lane_end_populate_distance` | float | 1200 | m | any | server | When the player enters a trade lane, the server populates an area this far beyond the exit ring. | [SpacePop.cpp](../../src/Game/Content/SpaceSupport/SpacePop.cpp) |

## `[Startup]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `play_movies` | bool | false | - | true, false | client | Play the intro videos listed under [Startup] as movie_file entries in freelancer.ini. | [EngineInit.cpp](../../src/Freelancer/Client/Core/EngineInit.cpp) |

## `[StatusPanel]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `refresh_interval` | float | 0.1 | s | at least 0 | client | Time between two refreshes of the weapon list and the panel's states; 0 refreshes every frame. | [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp) |
| `animation_time` | float | 0.3 | s | at least 0 | client | Duration of each stage of the panel's open and close animations. | [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp) |
| `nanobot_count_max` | int | 999 | count | at least 0 | client | Maximum displayed nanobot count. Higher counts still display this value. | [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp) |
| `battery_count_max` | int | 999 | count | at least 0 | client | Maximum displayed shield battery count. Higher counts still display this value. | [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp) |
| `nanobot_button_clickable` | bool | true | - | true, false | client | A click on the nanobot icon uses nanobots (the key always does). | [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp) |
| `battery_button_clickable` | bool | true | - | true, false | client | A click on the shield battery icon uses a battery (the key always does). | [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp) |
| `show_nanobot_count` | bool | true | - | true, false | client | Shows the nanobot count. | [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp) |
| `show_battery_count` | bool | true | - | true, false | client | Shows the shield battery count. | [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp) |
| `show_nanobot_icon` | bool | true | - | true, false | client | Shows the nanobot icon. | [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp) |
| `show_battery_icon` | bool | true | - | true, false | client | Shows the shield battery icon. | [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp) |
| `special_mode_captions` | bool | true | - | true, false | client | Shows the mouse flight, turret view and rear view captions and the key hint under them (the docking and trade lane captions stay). | [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp) |
| `show_weapon_groups` | bool | true | - | true, false | client | Show one group number per weapon. Yellow marks the active group. Otherwise show the most recently used group in grey. | [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp) |
| `show_refire_delay` | bool | true | - | true, false | client | Show a countdown after the ammunition count for delays of at least one second. For example, 12--3.5 means 12 rounds and 3.5 seconds remaining. Updates follow refresh_interval. | [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp) |

## `[Steering]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `nudge_change_threshold` | float | 0.0001 | fraction of the full nudge | at least 0 | client and server | Change on every axis below which a ship's nudge engine keeps its current nudge vector. | [Steering.cpp](../../src/Game/Common/Equipment/Steering.cpp) |

## `[SteeringArrows]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `clamp_length` | bool | true | - | true, false | client | The mouse-flight steering arrows end at max_length; false lets them reach the cursor, with more arrows the farther it is. | [HUD.cpp](../../src/Freelancer/Client/Space/HUD/HUD.cpp) |
| `max_length` | float | 1 | steering ranges | 0 to 100 | client | Longest row of mouse-flight steering arrows, in units of the steering circle's range. | [HUD.cpp](../../src/Freelancer/Client/Space/HUD/HUD.cpp) |
| `spacing` | float | 0.15 | steering ranges | 0.01 to 10 | client | Distance of the first steering arrow from the centre and between two arrows. | [HUD.cpp](../../src/Freelancer/Client/Space/HUD/HUD.cpp) |
| `size_per_length` | float | 0.5 | scale per steering range | 0 to 100 | client | Growth of a steering arrow's size with its distance from the centre (size = distance x this + 0.1). | [HUD.cpp](../../src/Freelancer/Client/Space/HUD/HUD.cpp) |

## `[Story]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `next_mission_worth` | int list | 3500, 5200, 7000, 10000, 16000, 0, 36000, 30000, 0, 0, 0, 0, 0 | credits | 13 values, each 0 to 100000000 | server | Net worth to gain after each of the 13 missions. Only missions 1 to 5, 7 and 8 use these values. Set a gain to 0 to skip the wait on completion or when loading a save between missions. | [Story.cpp](../../src/Game/Content/Missions/Story.cpp) |
| `ship_purchase_sets_reputation` | bool | true | - | true, false | server | Buying a ship in story chapters 15 to 22 sets the player's reputation with ship_purchase_reputation_group to ship_purchase_reputation (once); joining chapter 23 sets it regardless. | [Story.cpp](../../src/Game/Content/Missions/Story.cpp) |
| `ship_purchase_reputation_group` | text | gd_bh_grp | - | any text, up to 63 characters | server | Faction affected by ship_purchase_sets_reputation and the chapter 23 reputation change. Unknown nicknames have no effect. | [Story.cpp](../../src/Game/Content/Missions/Story.cpp) |
| `ship_purchase_reputation` | float | -0.2 | feeling | -1 to 1 | server | Reputation the player gets with ship_purchase_reputation_group. | [Story.cpp](../../src/Game/Content/Missions/Story.cpp) |

## `[Sun]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `flare_scale` | double | 1 | factor | at least 0 | client | Size factor of a sun's lens flare while nothing hides the sun; a nebula, an asteroid field or a trade lane that hides it takes up to 1 off it, so above 1 part of the flare stays. | [StarSphere.cpp](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp) |
| `flare_alpha` | float | 1 | factor | at least 0 | client | Alpha factor of the lens flare's beads while the sun is away from the screen centre; near the centre they fade out. | [StarSphere.cpp](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp) |
| `hidden_in_tradelane` | bool | true | - | true, false | client | A sun's glow, spines and lens flare fade out while the player travels in a trade lane. | [StarSphere.cpp](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp) |
| `hidden_by_nebula` | bool | true | - | true, false | client | A sun's glow, spines and lens flare fade out while a nebula lies between the camera and the sun, and go out while the camera is deep inside a nebula. | [StarSphere.cpp](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp) |
| `hidden_by_asteroid_field` | bool | true | - | true, false | client | A sun's glow, spines and lens flare fade out while an asteroid field lies between the camera and the sun. | [StarSphere.cpp](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp) |

## `[TargetBracket]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `select_pulse_time` | float | 0.3 | s | 0 to 10 | client | Length of the target bracket's expansion after a target change; 0 shows the bracket at once, without the lock sound. | [HUDTargetableObjects.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjects.cpp) |
| `range_metres_limit` | int | 2000 | m | at least 0 | client | The range under the target bracket is shown in metres up to this distance and in kilometres above it. | [HUDTargetableObjects.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjects.cpp) |
| `show_top_right_corner` | bool | true | - | true, false | client | The target bracket draws its top right corner. | [HUDTargetableObjects.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjects.cpp) |
| `show_bottom_left_corner` | bool | true | - | true, false | client | The target bracket draws its bottom left corner. | [HUDTargetableObjects.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjects.cpp) |
| `show_top_left_corner` | bool | true | - | true, false | client | The target bracket draws its top left corner. | [HUDTargetableObjects.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjects.cpp) |
| `show_bottom_right_corner` | bool | true | - | true, false | client | The target bracket draws its bottom right corner. | [HUDTargetableObjects.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjects.cpp) |

## `[Targeting]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `max_target_distance` | float | 10000 | m | at least 0 | client | The selected target is deselected when it is farther than this from the player's ship, unless it is on the watch list. In multiplayer this gives the player a target held at a longer range; servers that forbid it need their own check. | [HUDTarget.cpp](../../src/Freelancer/Client/Space/HUD/HUDTarget.cpp) |
| `mouse_pick_distance` | float | 10000000 | m | 1 to 1000000000 | client | Length of the ray under the mouse cursor that picks an object in space. In multiplayer this gives the player objects picked with the mouse at a longer range; servers that forbid it need their own check. | [HUDTargetableObjectsPick.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjectsPick.cpp) |
| `hostile_attitude` | float | -0.6 | attitude (-1 to 1) | -1 to 1 | client | Attitude towards the player at or below which an object counts as an enemy for the closest, next and previous enemy target keys. In multiplayer this gives the player enemy target keys that also pick less hostile objects; servers that forbid it need their own check. | [Ship.cpp](../../src/Game/Common/Objects/Ship.cpp) |

## `[TargetPanel]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `name_typewriter` | bool | false | - | true, false | client | Reveal target and sub-target names one character every 20 ms. Disable to display full names immediately. | [HUDTarget.cpp](../../src/Freelancer/Client/Space/HUD/HUDTarget.cpp) |
| `animation_time` | float | 0.3 | s | 0.01 to 10 | client | Length of the target panel's minimise and maximise animation. | [HUDTarget.cpp](../../src/Freelancer/Client/Space/HUD/HUDTarget.cpp) |
| `subtarget_flash_duration` | float | 0.6 | s | 0.01 to 10 | client | Time the red bracket takes to shrink around a newly selected sub-target. | [HUDTarget.cpp](../../src/Freelancer/Client/Space/HUD/HUDTarget.cpp) |
| `always_show_wireframe` | bool | false | - | true, false | client | The expanded target panel draws the target's wireframe behind the contact list and formation list too; the target view button is hidden and a double click on a contact no longer switches to it. | [HUDTarget.cpp](../../src/Freelancer/Client/Space/HUD/HUDTarget.cpp) |
| `switch_to_target_toggles_top_down` | bool | true | - | true, false | client | The switch-to-target key and button flip the target view between the view from behind and the top-down view while the expanded panel shows the target (with always_show_wireframe: whatever it shows). The view starts as the TARGET WINDOW LOCK option of freelancer.ini [Developer] sets it. | [HUDTarget.cpp](../../src/Freelancer/Client/Space/HUD/HUDTarget.cpp) |
| `catch_mouse` | bool | true | - | true, false | client | The expanded target panel catches the mouse over its view; false lets clicks there through to the flight view and stops sub-target picking in the panel. | [HUDTargetBase.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetBase.cpp) |
| `zero_health_part_colour` | enum | flashing | - | one of flashing, blue, amber, chrome | client | Colour of a piece of equipment at zero health (destroyed or with hit_pts = 0) in the target view: flashing (the damage colour), blue (the undamaged colour), amber or chrome (the HUD colour). | [HUDTargetBase.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetBase.cpp) |

## `[Tooltip]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `background_colour` | colour | 67, 97, 112, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Background colour for menu and HUD tooltips. | [NNToolTipControl.cpp](../../src/Freelancer/Client/Interface/Controls/NNToolTipControl.cpp) |
| `text_colour` | colour | 185, 247, 255 | - | r, g, b, each 0 to 255 | client | Text colour for menu and HUD tooltips. | [NNToolTipControl.cpp](../../src/Freelancer/Client/Interface/Controls/NNToolTipControl.cpp) |

## `[Tractor]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `beam_quad_scale` | float | 1.25 | factor | at least 0 | client | Length and width of each quad of the straight tractor beam, as a multiple of half its segment (the width also times the beam's width); above 1 the quads overlap. | [OpenGL.cpp](../../src/Freelancer/Client/Common/Graphics/OpenGL.cpp) |
| `spark_quad_scale` | float | 1.2 | factor | at least 0 | client | Length and width of each quad of the curved spark arcs the tractor beam draws round the loot it pulls, as a multiple of half its segment. | [OpenGL.cpp](../../src/Freelancer/Client/Common/Graphics/OpenGL.cpp) |
| `collect_all_range` | float | 1000 | m | at least 0 | client | Loot within this distance makes the tractor-all button available and is pulled in by it; each item still needs to be within the tractor's own reach. | [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp) |

## `[Trade]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `max_distance` | float | 1500 | m | at least 0 | client | Distance to another player's ship within which the trade button is enabled; beyond it a trade request or an open trade is withdrawn. A multiplayer server measures trades against the default value ([AntiCheat] trade_distance_margin); client and server are expected to use the same value. | [HUDTarget.cpp](../../src/Freelancer/Client/Space/HUD/HUDTarget.cpp) |

## `[TradeLane]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `travel_speed` | float | 2500 | m/s | at least 1 | client and server | Speed of a ship in a trade lane once it has spun up. | [LaneAction.cpp](../../src/Game/Common/Objects/LaneAction.cpp) |
| `spin_up_rate` | double | 0.125 | 1/s | at least 0.001 | client and server | Part of the travel speed a ship gains per second after it entered the lane. | [LaneAction.cpp](../../src/Game/Common/Objects/LaneAction.cpp) |
| `last_leg_end_speed` | float | 400 | m/s | at least 0 | client and server | Speed a ship slows to over the last leg before the exit ring. | [LaneAction.cpp](../../src/Game/Common/Objects/LaneAction.cpp) |
| `exit_ramp_factor` | double | 0.4 | factor | 0 to 1 | client and server | Braking after leaving the lane. Each second the ship loses its speed at the start of braking minus this factor times its target speed. Higher values slow the ship more gradually. | [LaneAction.cpp](../../src/Game/Common/Objects/LaneAction.cpp) |

## `[TradeLaneAttack]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `attacker_distance` | int | 1400 | m | at least 0 | server | Distance from the disrupted trade lane ring along its axis (the side follows the player's travel direction) at which the lane attackers appear. | [SystemInfoTradeLanes.cpp](../../src/Game/Content/Universe/SystemInfoTradeLanes.cpp) |

## `[TurretView]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `camera_pitch_max` | float | 60 | degrees | 0 to 90 | client | Maximum upward angle of the turret camera. | [TurretCamera.cpp](../../src/Freelancer/Client/Space/Cameras/TurretCamera.cpp) |
| `camera_pitch_min` | float | -60 | degrees | -90 to 0 | client | Lower pitch limit of the turret camera. | [TurretCamera.cpp](../../src/Freelancer/Client/Space/Cameras/TurretCamera.cpp) |
| `wheel_zoom` | bool | true | - | true, false | client | In the turret view the mouse wheel moves the camera nearer to the ship (wheel down) or farther away (wheel up) in place of the throttle: by a factor of 1.5 a notch up to 5000 m, by 1.1 beyond; with Shift by 10000 m, Ctrl 1000 m, Alt 100 m, Shift+Ctrl 10 m, Ctrl+Alt 1 m. The distance returns to the camera file's tether when the view closes. In multiplayer this gives the player a view of the surroundings from far away; servers that forbid it need their own check. | [TurretCamera.cpp](../../src/Freelancer/Client/Space/Cameras/TurretCamera.cpp) |
| `wheel_zoom_max_distance` | float | 1000 | m | at least 0 | client | Maximum distance behind the ship when wheel_zoom is enabled. | [TurretCamera.cpp](../../src/Freelancer/Client/Space/Cameras/TurretCamera.cpp) |
| `wheel_zoom_inverse` | bool | true | - | true, false | client | Reverses the wheel_zoom directions: wheel up moves the camera nearer. | [TurretCamera.cpp](../../src/Freelancer/Client/Space/Cameras/TurretCamera.cpp) |
| `steering_keys_turn_camera` | bool | true | - | true, false | client | In the turret view the steering keys turn the camera; otherwise they steer the ship. | [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp) |
| `mouse_flies_ship` | bool | false | - | true, false | client | In the turret view mouse flight steers the ship and the mouse no longer turns the turret camera; otherwise the mouse turns the camera. | [PlayerBehavior.cpp](../../src/Freelancer/Client/Space/PlayerBehavior.cpp) |
| `suspend_auto_level` | bool | false | - | true, false | client | Auto level is off while the turret view is up, so the ship does not roll back level under the turning camera; leaving the view restores the player's auto level setting. | [SpaceApp.cpp](../../src/Freelancer/Client/Space/SpaceApp.cpp) |

## `[Visibility]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `npc_view_distance` | float | 6500 | m | at least 0 | server | Distance within which a multiplayer client sees an object no player owns (NPC ships, solars, loot). | [Observer.cpp](../../src/Game/Server/Space/Observer.cpp) |
| `player_view_distance` | float | 5000 | m | at least 0 | server | Distance within which a multiplayer client sees the objects of another player. | [Observer.cpp](../../src/Game/Server/Space/Observer.cpp) |
| `group_view_distance` | float | 10000 | m | at least 0 | server | Distance within which a multiplayer client sees the objects of a group mate; beyond it player_view_distance applies. | [Observer.cpp](../../src/Game/Server/Space/Observer.cpp) |

## `[Wander]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `min_waypoint_distance` | float | 1500 | m | at least 0 | server | Minimum distance to the next waypoint for a wandering NPC. If no point is free and the minimum exceeds 100 m, the guide halves both distance limits and retries. | [Guides.cpp](../../src/Game/Content/Guides/Guides.cpp) |
| `max_waypoint_distance` | float | 3000 | m | at least 0 | server | Maximum distance to the next waypoint for a wandering NPC. Keep this above min_waypoint_distance. | [Guides.cpp](../../src/Game/Content/Guides/Guides.cpp) |
| `random_directions` | bool | false | - | true, false | server | The candidate points a ship with behavior = wander picks from lie in random directions of the level plane at its wander height, each at the usual random distance; off: in 16 fixed directions 22.5 degrees apart. | [SpacePaths.cpp](../../src/Game/Content/SpaceSupport/SpacePaths.cpp) |

## `[Waypoint]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `player_waypoint_label_ids` | int | 1125 | string id | 0 to 1048575 | client | Label of a player waypoint's information text, followed by the waypoint's number. | [NNHelp.cpp](../../src/Freelancer/Client/NeuroNet/NNHelp.cpp) |
| `reached_distance` | float | 150 | m | at least 0 | client | The waypoint the player flies to counts as reached within this distance: the voice plays and the next waypoint follows. | [HUD_Waypoint.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Waypoint.cpp) |
| `inactive_reached_distance` | float | 300 | m | at least 0 | client | While no waypoint object is shown, the first player waypoint within this distance counts as reached and is removed with every waypoint before it. | [HUD_Waypoint.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Waypoint.cpp) |

## `[WeaponGroups]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `ammo_guns_join_on_mount` | bool | false | - | true, false | client | A gun mounted at a dealer or from the cargo hold joins the first weapon group also when its munition needs ammo (missile and torpedo launchers); guns whose munition needs none always join. | [NNInventory.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNInventory.cpp) |
| `explicit_assignment` | bool | true | - | true, false | client | In flight, only Assign Weapon Group saves a selection. Toggling a weapon clears the yellow group indicator. Activate Weapon Group restores the saved selection. Set to false to edit the selected group automatically. | [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp) |

## `[Weapons]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `mines_drop_in_cruise` | bool | false | - | true, false | client and server, must match | On: mine droppers drop mines while the ship cruises. | [EDroppers.cpp](../../src/Game/Common/Equipment/EDroppers.cpp) |
| `guns_fire_in_cruise` | bool | false | - | true, false | client and server, must match | On: guns fire while the ship cruises. | [EGun.cpp](../../src/Game/Common/Equipment/EGun.cpp) |
| `fire_in_trade_lane` | bool | false | - | true, false | client and server, must match | On: guns, missile launchers, mine and countermeasure droppers fire while the ship travels in a trade lane. | [ELauncher.cpp](../../src/Game/Common/Equipment/ELauncher.cpp) |

## `[Zones]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `allow_drag_modifier_below_one` | bool | false | - | true, false | client and server, must match | On: a zone's drag_modifier may lie between 0 and 1 (less drag than open space) and any value other than 1 marks the zone as a drag zone. Values of 0 or less are still logged and taken as 1. | [Universe.cpp](../../src/Game/Common/Universe/Universe.cpp) |
