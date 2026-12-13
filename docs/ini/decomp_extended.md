# decomp_extended.ini

`decomp_extended.ini` holds values that the original game keeps in its code: distances, speeds, times and limits that modders change by patching the binaries. Only the decomp reads it. Without the file or without a key every value is the default the tables below give. Most defaults are the original's values; the section "Defaults that differ from the original" of [deviations.md](../deviations.md) lists the others.

*File location:* `decomp_extended.ini` in the data folder, beside the EXE (`freelancer.exe`, `FLServer.exe`), or both. When both exist both are read: the data folder's first, then the one beside the EXE, whose values take precedence for a key both set (a mod ships its values in the data folder, a player overrides them beside the EXE). A rejected value in the file beside the EXE leaves the data folder's value. Errors name the file they are in. The line `decomp_extended = <name or path>` in `[Data]` of `freelancer.ini` is optional: it names another file, a relative name looked for in the same two folders and read in the same order, an absolute path read alone; `decomp_extended = none` or an empty value reads no file. A log line at start names the files read (full paths), or says that none was found. The template [bin/decomp_extended.ini](../../bin/decomp_extended.ini) lists every key at its default, commented out; read as it is, it overrides nothing.

Numbers are plain numbers in the unit given below; `bool` takes `true` or `false`; `text` takes the text as it is, without quotes; `colour` takes `r, g, b` or `r, g, b, a` with each component from 0 to 255, as the data files write colours (a colour without alpha in its range keeps its alpha; `r, g, b` for a key with alpha keeps the default's); `enum` takes one of the names in its range; `flags` takes any of the names in its range separated by commas, or nothing; `int list` takes whole numbers separated by commas. Names are not case-sensitive. A value outside its range, of the wrong type, or under an unknown section or key is logged once through FDUMP as an error (file, section, key, value and what is allowed) and the default stays. A key given twice takes the last line. *Read by* names the side that uses the value; *must match* means client and server each read their own file and have to hold the same value for the game to stay in step.

*When it is read:* once, at process start. `freelancer.exe` reads it right after `[Freelancer] data path`, before the error log, the spew log, the window, the engine DLLs and the performance options; `FLServer.exe` reads it once it has opened the data folder. A DLL that loads later takes the values when it loads. Its log lines reach the game's log once the log is set up (`[Error]` in `freelancer.ini`; on the server, when the server starts).

This page, the template and `src/Game/Common/Core/DecompExtendedNames.inc` are written by `tools/decomp_extended/generate.py` from the key tables in the code ([DecompExtended.h](../../src/include/Common/DecompExtended.h)).

## `[Accounts]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `max_characters` | int | 5 | characters | 1 to 15 | client and server, must match | Most characters one account holds on a multiplayer server. The server sends the whole list in one packet; 15 characters at their largest (longest names, 255 equipment and cargo lines) fit the default [Network] max_server_packet_size. | [AccountLimits.h](../../src/include/Common/AccountLimits.h) |

## `[AI]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `max_circumvent_radius` | float | 20000 | m | at least 100 | client and server | Largest radius (physical radius or atmosphere range) of an object that NPCs and the player's autopilot fly around; larger planets and suns are not avoided. Objects below 100 m are never avoided. | [ObstacleAvoidance.cpp](../../src/Game/Common/AI/ObstacleAvoidance.cpp) |
| `circumvent_margin_scale` | float | 0.15 | factor of the obstacle radius | at least 0 | client and server | Margin kept around an obstacle that is flown around, as a part of its radius; at least 250 m, 750 m for planets and suns. | [ObstacleAvoidance.cpp](../../src/Game/Common/AI/ObstacleAvoidance.cpp) |
| `max_cruise_throttle` | float | 1.2 | fraction of cruise speed | at least 0 | client and server | Highest cruise throttle an NPC or the player's autopilot flies at; every higher request is cut to it. | [ThrustManager.cpp](../../src/Game/Common/AI/ThrustManager.cpp) |
| `trail_as_follow` | bool | false | - | true, false | server | Trail directives (mission ObjList Trail lines, the approach of a cargo scan) are flown as Follow directives with the same target and distance (offset 0): the ship follows the target as its leader instead of trailing it. | [MissionObjList.cpp](../../src/Game/Content/Missions/MissionObjList.cpp) |

## `[AntiCheat]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `log_measured` | bool | true | - | true, false | server | Logs a client whose hit rate, hit range, mining rate, speed, position jumps or trade distance exceed what the server computes by more than the margin of that measure. Such reports are never refused. | [AntiCheat.cpp](../../src/Game/Server/AntiCheat.cpp) |
| `hit_rate_margin` | double | 100 | percent | at least 0 | server | Hits of the player's own shots over ten seconds beyond the shots its launchers can fire before the rate is logged. | [AntiCheat.cpp](../../src/Game/Server/AntiCheat.cpp) |
| `hit_range_margin` | double | 100 | percent | at least 0 | server | Distance from the shooting ship to the hit object beyond the gun's range, and of the reported impact point from the hit object beyond its radius, before the hit is logged (plus 100 m for lag). | [AntiCheat.cpp](../../src/Game/Server/AntiCheat.cpp) |
| `mining_rate_margin` | double | 100 | percent | at least 0 | server | Mining reports over ten seconds beyond the shots the player's launchers can fire before the rate is logged. | [AntiCheat.cpp](../../src/Game/Server/AntiCheat.cpp) |
| `speed_margin` | double | 100 | percent | at least 0 | server | Average speed of a player ship over two seconds beyond the cruise speed before it is logged. Trade lanes and the seconds after a launch, a jump or a lane are not measured. | [AntiCheat.cpp](../../src/Game/Server/AntiCheat.cpp) |
| `teleport_margin` | double | 100 | percent | at least 0 | server | Distance between two position reports of a player ship beyond cruise speed times the time between them (plus 50 m) before the jump is logged. | [AntiCheat.cpp](../../src/Game/Server/AntiCheat.cpp) |
| `trade_distance_margin` | double | 100 | percent | at least 0 | server | Distance between two trading ships beyond 1500 m when the trade completes before it is logged. 1500 m is the default of the client's [Trade] max_distance; the server expects its clients to keep that value. | [AntiCheat.cpp](../../src/Game/Server/AntiCheat.cpp) |
| `mining_report_distance` | float | 2000 | m | at least 0 | server | Farthest a mined asteroid may lie from the reporting ship and outside the lootable zone it was mined in; a report beyond it is ignored. | [AntiCheat.cpp](../../src/Game/Server/AntiCheat.cpp) |

## `[ArrivalText]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `typewriter` | bool | true | - | true, false | client | The arrival caption types itself out letter by letter; off, it appears whole. | [NNArrivalText.cpp](../../src/Freelancer/Client/NeuroNet/NNArrivalText.cpp) |
| `show_system_arrival` | bool | true | - | true, false | client | A caption names the system on arrival in space. Base arrival captions stay. | [NNArrivalText.cpp](../../src/Freelancer/Client/NeuroNet/NNArrivalText.cpp) |
| `show_region` | bool | true | - | true, false | client | The system arrival caption of the original systems names the region ('<system> System, <region> Space'); off, it names the system alone. | [NNArrivalText.cpp](../../src/Freelancer/Client/NeuroNet/NNArrivalText.cpp) |
| `region_source` | enum | table | - | one of table, system_name_plus_one | client | Region name of the system arrival caption: table (one of four region strings for the original systems by their strid_name, none for other systems) or system_name_plus_one (the string after each system's strid_name, which every system then needs). | [NNArrivalText.cpp](../../src/Freelancer/Client/NeuroNet/NNArrivalText.cpp) |
| `system_name_ids_offset` | int | 0 | string ids | -1048575 to 1048575 | client | Added to a system's strid_name for the name its arrival caption shows; 1 shows the string after it. | [NNArrivalText.cpp](../../src/Freelancer/Client/NeuroNet/NNArrivalText.cpp) |
| `show_zone_names` | bool | false | - | true, false | client | The arrival caption names each zone with a name (nebulae, asteroid fields) the player's ship enters or leaves: 'Entering <zone>', 'Leaving <zone>'. Checked once a second. | [GameCam.cpp](../../src/Freelancer/Client/Space/Cameras/GameCam.cpp) |
| `zone_names_caps` | bool | false | - | true, false | client | The show_zone_names captions are in capitals, as the system arrival caption is. | [GameCam.cpp](../../src/Freelancer/Client/Space/Cameras/GameCam.cpp) |

## `[AsteroidField]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `near_field_margin_scale` | float | 1.74 | factor | at least 0 | client and server, must match | A point is near an asteroid field, so that the field fills its asteroid cubes round it, within the zone's radius plus (cube_size + fill_dist) times this. Larger values fill cubes farther out (more work per frame). | [AsteroidField.cpp](../../src/Game/Common/Objects/AsteroidField.cpp) |
| `cube_id_cell_shift` | int list | 7, 7, 7 | log2 of metres | 3 values, each 0 to 31 | client and server, must match | Cell size of the asteroid cube id along x, y and z, as a power of two (7: 128 m). The id reaches 1024 cells along x and z and 512 along y each way from the system's centre (7: 131 km and 65 km). Cubes in one cell share an id and only one of them is filled: keep the cell at or below the fields' cube_size. | [AsteroidSystem.cpp](../../src/Game/Common/Objects/AsteroidSystem.cpp) |
| `cube_id_range_check` | bool | true | - | true, false | client and server, must match | On: asteroid cubes beyond the reach of the cube id (see cube_id_cell_shift) get no id and no asteroids. Off: they get an id whose high bits overflow into the neighbouring fields, so far cubes repeat the layouts of other cubes. | [AsteroidSystem.cpp](../../src/Game/Common/Objects/AsteroidSystem.cpp) |

## `[Asteroids]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `distance_scale` | float | 1 | factor | at least 0 | client | Factor on the fill_dist of every asteroid field, on top of the asteroid detail option: above 1 the static asteroids and the billboards round the camera reach farther, at a cost in frame rate. In multiplayer this gives the player asteroids drawn farther away; servers that forbid it need their own check. | [CliAsteroid.cpp](../../src/Freelancer/Client/Space/Environment/CliAsteroid.cpp) |
| `cube_view_test` | bool | true | - | true, false | client | Each asteroid cube of a field's near field is tested against the view and drawn only in it, and the cubes near the edge of the near field fade in; otherwise every cube in reach is drawn and none fades. | [CliAsteroid.cpp](../../src/Freelancer/Client/Space/Environment/CliAsteroid.cpp) |
| `blend_switch` | bool | true | - | true, false | client | Each asteroid cube of a field's near field switches to blended render states while it fades in and to opaque ones otherwise; otherwise the cubes keep the render states the draw before left. | [CliAsteroid.cpp](../../src/Freelancer/Client/Space/Environment/CliAsteroid.cpp) |
| `draw_near_field` | bool | true | - | true, false | client | The static asteroids around the camera in an asteroid field are drawn; otherwise only the field's dynamic asteroids, billboards and bands. In multiplayer this gives the player a clear view through asteroid fields when off; servers that forbid it need their own check. | [CliAsteroid.cpp](../../src/Freelancer/Client/Space/Environment/CliAsteroid.cpp) |

## `[Bar]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `rumor_reputation_level_0` | float | 0 | reputation | -1 to 1 | server | Reputation with a bar character's faction that its rumors and know lines of level 0 (mbases.ini) need. | [BaseNpcRecords.cpp](../../src/Game/Content/Bases/BaseNpcRecords.cpp) |
| `rumor_reputation_level_1` | float | 0.2 | reputation | -1 to 1 | server | Reputation that rumors and know lines of level 1 need. | [BaseNpcRecords.cpp](../../src/Game/Content/Bases/BaseNpcRecords.cpp) |
| `rumor_reputation_level_2` | float | 0.4 | reputation | -1 to 1 | server | Reputation that rumors and know lines of level 2 need. | [BaseNpcRecords.cpp](../../src/Game/Content/Bases/BaseNpcRecords.cpp) |
| `rumor_reputation_level_3` | float | 0.6 | reputation | -1 to 1 | server | Reputation that rumors and know lines of level 3 need. | [BaseNpcRecords.cpp](../../src/Game/Content/Bases/BaseNpcRecords.cpp) |
| `bribe_target_reputation` | float | 0.6 | reputation | -1 to 1 | server | Reputation a bar bribe raises the player to with its faction; a bribe is offered only below it, and its price is the bribe's cost times ten times the raise. | [BaseNpcRecords.cpp](../../src/Game/Content/Bases/BaseNpcRecords.cpp) |
| `offer_min_reputation` | float | 0 | reputation | -1 to 1 | server | Reputation with a bar character's faction from which it offers missions and rumours; -1 makes every bar character offer them. Bartenders and shop keepers offer regardless. | [GenericScripts.cpp](../../src/Game/Content/Bases/GenericScripts.cpp) |
| `npc_records_per_base` | bool | true | - | true, false | server | A bar character's talk count and mission state are kept per base; false shares them across every base the character stands in. | [ContentPlayerState.cpp](../../src/Game/Content/Core/ContentPlayerState.cpp) |

## `[Bases]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `default_ship_repair_cost` | float | 0.33 | credits per hit point | at least 0 | client | ship_repair_cost of a base whose [BaseInfo] section does not give one: the price of one missing hit point of hull or ship part at the repair dealer. | [BaseData.cpp](../../src/Game/Common/Bases/BaseData.cpp) |

## `[Camera]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `screen_shake` | bool | true | - | true, false | client | Hull hits, shield hits and jumps shake the camera; otherwise nothing starts a shake. In multiplayer this gives the player a steady camera under fire when off; servers that forbid it need their own check. | [GameCam.cpp](../../src/Freelancer/Client/Space/Cameras/GameCam.cpp) |
| `hull_hit_shake` | float | 0.02 | radians | at least 0 | client | Camera shake amplitude a hull hit sets; it decays by 0.001 per frame. | [GameCam.cpp](../../src/Freelancer/Client/Space/Cameras/GameCam.cpp) |
| `shield_hit_shake` | float | 0.005 | radians | at least 0 | client | Camera shake amplitude a shield hit raises a smaller shake to. | [GameCam.cpp](../../src/Freelancer/Client/Space/Cameras/GameCam.cpp) |
| `chase_look_ahead_time` | float | 0.05 | s | any | client | The chase camera looks ahead of the ship by the ship's speed times this (metres per m/s). | [ThirdPersonCamera.cpp](../../src/Freelancer/Client/Space/Cameras/ThirdPersonCamera.cpp) |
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
| `show_incoming_chat` | bool | true | - | true, false | client | Chat messages from the server are shown; false drops every one of them, also the server's own messages and those of the console (group invitations still arrive). | [IClientImpl.cpp](../../src/Freelancer/Client/Network/IClientImpl.cpp) |
| `history_y` | float | 0.215 | screen units | any | client | Vertical position of the chat history pane in the Chat window; its title moves with it. | [ChatControl.cpp](../../src/Freelancer/Client/NeuroNet/Chat/ChatControl.cpp) |
| `notice_colour` | colour | 191, 29, 29 | - | r, g, b, each 0 to 255 | client | Colour of the chat notices, such as the joining and departing player messages. | [ChatInit.cpp](../../src/Freelancer/Client/NeuroNet/Chat/ChatInit.cpp) |
| `history_lines` | int | 127 | messages | 1 to 1024 | client | Number of chat messages the chat history keeps; a new message replaces the oldest. Every entry is allocated at start-up, and the store needs at least one. | [ChatInit.cpp](../../src/Freelancer/Client/NeuroNet/Chat/ChatInit.cpp) |
| `recent_lines` | int | 33 | messages | 0 to 1024 | client | Most messages the recent chat on screen shows; 0 shows none. It cannot show more than history_lines. | [ChatInit.cpp](../../src/Freelancer/Client/NeuroNet/Chat/ChatInit.cpp) |
| `display_time` | int | 10000 | ms | 0 to 86400000 | client | Time a message stays in the recent chat on screen; message times count in whole seconds. | [ChatInit.cpp](../../src/Freelancer/Client/NeuroNet/Chat/ChatInit.cpp) |
| `show_new_player_messages` | bool | true | - | true, false | client | A chat notice names each player who joins the server. | [ChatInit.cpp](../../src/Freelancer/Client/NeuroNet/Chat/ChatInit.cpp) |
| `show_departing_player_messages` | bool | true | - | true, false | client | A chat notice names each player who leaves the server. | [ChatInit.cpp](../../src/Freelancer/Client/NeuroNet/Chat/ChatInit.cpp) |
| `input_y` | float | -0.265 | screen units | any | client | Vertical position of the chat input line on the screen. | [ChatInit.cpp](../../src/Freelancer/Client/NeuroNet/Chat/ChatInit.cpp) |
| `input_width` | float | 0.46 | screen units | at least 0 | client | Width of the chat input line; the line stays centred. | [ChatInit.cpp](../../src/Freelancer/Client/NeuroNet/Chat/ChatInit.cpp) |
| `input_height` | float | 0.065 | screen units | at least 0 | client | Height of the chat input line. | [ChatInit.cpp](../../src/Freelancer/Client/NeuroNet/Chat/ChatInit.cpp) |
| `input_max_chars` | int | 127 | characters | 1 to 400 | client | Most characters a chat message takes. The server joins the sender's name and the message in a 1024-byte buffer, which sets the limit. | [ChatInit.cpp](../../src/Freelancer/Client/NeuroNet/Chat/ChatInit.cpp) |
| `input_history_keys` | bool | true | - | true, false | client | In the chat input line Ctrl+Up and Ctrl+Down step back and forth through the lines sent in this session (of two characters or more) that start with the text left of the cursor; false lets them switch the chat target as Up and Down do. | [ChatTextInputDisplay.cpp](../../src/Freelancer/Client/NeuroNet/Chat/ChatTextInputDisplay.cpp) |

## `[Cinematics]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `escape_skips_all` | bool | true | - | true, false | client | Escape skips every playing letterboxed sequence, also those the story marks unskippable; false skips only the skippable ones. | [ScriptSequence.cpp](../../src/Freelancer/Client/GameFlow/Thorn/ScriptSequence.cpp) |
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
| `npc_chatter` | bool | true | - | true, false | server | NPCs talk to each other and to players in space (combat calls, traffic, dock chatter); false silences every such line, also where a mission opens it. | [Gcs.cpp](../../src/Game/Content/Comms/Gcs.cpp) |
| `base_name_separator` | text | - | - | any text, up to 15 characters | server | Appended to a base's msg_id_prefix where NPC voice lines name the base as a place; the voice lines have to exist under the new names. | [GcsLines.cpp](../../src/Game/Content/Comms/GcsLines.cpp) |
| `jump_target_separator` | text | - | - | any text, up to 15 characters | server | Appended to a jump gate's or jump hole's target system msg_id_prefix where NPC voice lines name it as a place. | [GcsLines.cpp](../../src/Game/Content/Comms/GcsLines.cpp) |
| `short_faction_suffix` | text | _short | - | any text, up to 31 characters | server | Appended to a faction's msg_id_prefix (faction_prop.ini), or to short_faction_fallback, for the short faction name in NPC voice lines. | [GcsLines.cpp](../../src/Game/Content/Comms/GcsLines.cpp) |
| `short_faction_fallback` | text | gcs_refer_faction_player | - | any text, up to 63 characters | server | Voice line name for a faction without a msg_id_prefix, before short_faction_suffix. | [GcsLines.cpp](../../src/Game/Content/Comms/GcsLines.cpp) |
| `player_faction` | text |  | - | any text, up to 63 characters | server | Faction NPCs name in the player's call sign (Freelancer Alpha 1-1): a faction nickname of faction_prop.ini such as li_n_grp, or player for the short_faction_fallback line (Freelancer); empty names the faction the player is affiliated with. On a multiplayer server every player gets it. | [GcsLines.cpp](../../src/Game/Content/Comms/GcsLines.cpp) |
| `player_formation` | int | 1 | formation designation | 1 to 99 | server | Formation designation in the player's call sign: the number NN of the gcs_refer_formationdesig_NN voice lines (1 Alpha, 2 Beta, ... 13 Omega, 14 Red to 21 Yellow, 22 Matsu to 29 Yanagi). | [GcsLines.cpp](../../src/Game/Content/Comms/GcsLines.cpp) |
| `player_number` | int | -1 | number | -1 to 20 | server | First number of the player's call sign (Alpha 1-1); -1 takes it from the player's id (1 to 20). | [GcsLines.cpp](../../src/Game/Content/Comms/GcsLines.cpp) |
| `player_second_number` | int | 1 | number | 0 to 20 | server | Number after the dash in the player's call sign (Alpha 1-1). | [GcsLines.cpp](../../src/Game/Content/Comms/GcsLines.cpp) |
| `broadcast_distance` | float | 10000 | m | at least 0 | server | Distance from the sender within which players hear a broadcast comm. | [StarSystemEvents.cpp](../../src/Game/Server/Space/StarSystemEvents.cpp) |

## `[Connections]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `login_seconds` | int | 15 | s | 0 to 600 | server | Time a new connection has to log in, counted from the server's answer to its connect; a connection that has not logged in by then is closed. A stock client logs in right after that answer, once its server list page has closed. 0: no limit. A server reachable only on a LAN keeps 15 and sets the other limits of this section to 0. | [Transport.cpp](../../src/Network/RemoteClient/Transport.cpp) |
| `max_pending_per_address` | int | 3 | connections | 0 to 128 | server | Connections of one IP address that have not logged in yet; a further connect from the address is refused. An IPv6 address counts by its /64 prefix. 0: no limit. Suggested: 8 for a LAN party behind one public address, 0 for a server reachable only on a LAN. | [Transport.cpp](../../src/Network/RemoteClient/Transport.cpp) |
| `max_connections_per_address` | int | 16 | connections | 0 to 128 | server | Connections of one IP address, logged in or not; a further connect from the address is refused. 0: no limit. Suggested: the number of players plus 4 for a LAN party behind one public address, 0 for a server reachable only on a LAN. | [Transport.cpp](../../src/Network/RemoteClient/Transport.cpp) |
| `max_pending` | int | 16 | connections | 0 to 128 | server | Connections of all addresses that have not logged in yet. A connect at the limit is accepted, and the oldest such connection of the address with the most of them is closed. 0: no limit. Suggested: 0 for a server reachable only on a LAN. | [Transport.cpp](../../src/Network/RemoteClient/Transport.cpp) |
| `block_after_timeouts` | int | 3 | connections | 0 to 100 | server | Connections of one IP address closed by login_seconds within 60 s that block the address for block_seconds. 0: no block. Suggested: 0 for a LAN party behind one public address and for a server reachable only on a LAN. | [Transport.cpp](../../src/Network/RemoteClient/Transport.cpp) |
| `block_seconds` | int | 60 | s | 10 to 86400 | server | Time the connects of a blocked address are refused. Blocks are kept in memory only and end with the server. | [Transport.cpp](../../src/Network/RemoteClient/Transport.cpp) |
| `signed_session` | bool | true | - | true, false | server | The session is DirectPlay's fast-signed session: a connect from a forged source address gets no connection, so the per-address limits hold. The game packets are unchanged. Clients need DirectPlay of DirectX 9 or later, which every current Windows has. Whether clients that run on Wine's DirectPlay connect to a signed session is not known; off for clients that cannot connect. | [Transport.cpp](../../src/Network/RemoteClient/Transport.cpp) |

## `[ContactList]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `rebuild_interval` | float | 1.5 | s | at least 0 | client | Time between two rebuilds of the contact list (which objects it lists, their order and range); 0 rebuilds every frame. | [HUD_ContactList.cpp](../../src/Freelancer/Client/Space/HUD/HUD_ContactList.cpp) |
| `solar_range` | float | 14000 | m | at least 0 | client | Range within which the list shows stations, planets, jump gates and the other solars that are not large solars; lane rings, platforms, depots and nomads keep a 14000 m limit. In multiplayer this gives the player solars in the contact list at a longer range; servers that forbid it need their own check. | [HUD_ContactList.cpp](../../src/Freelancer/Client/Space/HUD/HUD_ContactList.cpp) |
| `range_metres_limit` | int | 2000 | m | at least 0 | client | A range below this shows in whole metres; from it on in kilometres. | [HUD_ContactList.cpp](../../src/Freelancer/Client/Space/HUD/HUD_ContactList.cpp) |
| `range_decimal_limit` | int | 10000 | m | at least 0 | client | A kilometre range below this shows one decimal (5.2K); from it on whole kilometres (12K). | [HUD_ContactList.cpp](../../src/Freelancer/Client/Space/HUD/HUD_ContactList.cpp) |
| `range_far_limit` | int | 999999 | m | at least 0 | client | A range from this on shows as the far text instead of a number. | [HUD_ContactList.cpp](../../src/Freelancer/Client/Space/HUD/HUD_ContactList.cpp) |
| `important_shows_ships` | bool | true | - | true, false | client | The Important filter lists hostile ships and other players. | [HUD_ContactList.cpp](../../src/Freelancer/Client/Space/HUD/HUD_ContactList.cpp) |
| `important_shows_solars` | bool | true | - | true, false | client | The Important filter lists near hostile solars and nomads. | [HUD_ContactList.cpp](../../src/Freelancer/Client/Space/HUD/HUD_ContactList.cpp) |
| `important_shows_hostile_freighters` | bool | true | - | true, false | client | The Important filter lists hostile freighters and miners. | [HUD_ContactList.cpp](../../src/Freelancer/Client/Space/HUD/HUD_ContactList.cpp) |
| `important_shows_hostile_fighters` | bool | true | - | true, false | client | The Important filter lists hostile fighters (ships that are not freighters, miners, transports, capital ships or nomads). | [HUD_ContactList.cpp](../../src/Freelancer/Client/Space/HUD/HUD_ContactList.cpp) |
| `ships_filter_shows_players` | bool | true | - | true, false | client | The Ships filter lists other players too (Important and All always do). | [HUD_ContactList.cpp](../../src/Freelancer/Client/Space/HUD/HUD_ContactList.cpp) |
| `all_players_show_faction` | bool | false | - | true, false | client | Every player's row starts with the faction short name; otherwise only a player on the watch list gets it. | [HUD_ContactList.cpp](../../src/Freelancer/Client/Space/HUD/HUD_ContactList.cpp) |
| `initial_filter` | enum | important | - | one of important, ships, solars, loot, all | client | Filter the contact list starts on whenever it is created: important, ships, solars, loot or all. | [HUD_ContactList.cpp](../../src/Freelancer/Client/Space/HUD/HUD_ContactList.cpp) |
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
| `mark_objects` | bool | true | - | true, false | client | Objects in space get contact records; false leaves every object without one, so none gets a bracket, lead mark or name label. | [HUDTargetableObjects.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjects.cpp) |
| `player_name_distance` | float | 3000 | m | at least 0 | client | Distance within which another player's ship shows its name above its bracket. In multiplayer this gives the player other players' names at a longer range; servers that forbid it need their own check. | [HUDTargetableObjects.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjects.cpp) |

## `[Controls]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `held_fire_launches_missiles` | bool | false | - | true, false | client | Holding the fire key also fires the active missile launchers every frame; otherwise it fires the guns only. In multiplayer this gives the player missiles fired every frame while the fire key is held; servers that forbid it need their own check. | [GameCam.cpp](../../src/Freelancer/Client/Space/Cameras/GameCam.cpp) |
| `level_camera_toggle` | bool | true | - | true, false | client | The level-camera key switches the level camera on and off; otherwise it keeps the current state. | [ThirdPersonCamera.cpp](../../src/Freelancer/Client/Space/Cameras/ThirdPersonCamera.cpp) |
| `radio_key_hails` | bool | true | - | true, false | client | The RADIO key of keymap.ini (USER_RADIO, P in the stock file) hails the target ship as the target panel's comm button does; false leaves the key without effect. keylist.ini needs a USER_RADIO entry for the key to show in the controls options. | [HUDTarget.cpp](../../src/Freelancer/Client/Space/HUD/HUDTarget.cpp) |
| `diagonal_strafe` | bool | false | - | true, false | client | A left or right strafe key held together with an up or down strafe key strafes diagonally, with the force of one strafe; otherwise the last key pressed decides. In multiplayer this gives the player diagonal strafing, which the stock game does not allow. | [HUD_Maneuvers.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Maneuvers.cpp) |
| `auto_level_toggle` | bool | true | - | true, false | client | The auto-level key switches auto-level on and off; otherwise it keeps the current state. | [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp) |
| `roll_in_mouse_flight` | bool | false | - | true, false | client | The roll keys roll the ship also while it is steered by mouse flight; otherwise mouse flight holds the roll at zero. In multiplayer this gives the player rolling while steering with the mouse, which the stock game does not allow. | [PlayerBehavior.cpp](../../src/Freelancer/Client/Space/PlayerBehavior.cpp) |

## `[Countermeasure]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `fire_with_weapons` | bool | true | - | true, false | client | The fire weapons command also drops countermeasures from every active countermeasure dropper; false leaves them to the countermeasure command. | [EquippedObj.cpp](../../src/Freelancer/Client/Space/Objects/EquippedObj.cpp) |
| `watch_when_inactive` | bool | false | - | true, false | client and server | On: a countermeasure dropper that is switched off still drops a countermeasure by itself when a missile comes at its ship within the dropper's AI range; a disabled or destroyed dropper does not. | [EDroppers.cpp](../../src/Game/Common/Equipment/EDroppers.cpp) |

## `[Crash]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `run_dxdiag` | bool | true | - | true, false | client and server | After a crash, the game and the server run dxdiag.exe (up to 60 seconds) and add its report to the crash report. | [CrashReportKeys.h](../../src/include/Common/CrashReportKeys.h) |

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
| `explosion_hull_falloff` | bool | true | - | true, false | server | Explosion damage to the hull falls off with distance in three steps. Off: every object the blast reaches takes the full hull damage; shields, equipment and power keep the falloff. | [SrvEqObjDamage.cpp](../../src/Game/Server/Space/SrvEqObjDamage.cpp) |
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
| `show_reputation_requirement` | bool | false | - | true, false | client | The equipment and ship dealers' message for a good or ship whose required reputation the base does not meet names that reputation (-100 to 100), in place of reputation_too_low_ids. The text is English in every language version of the game. | [NNDealer.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNDealer.cpp) |

## `[Display]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `window_gamma` | bool | true | - | true, false | client | The gamma slider of the options takes effect in a window too: the picture is drawn through the gamma ramp before it is shown. Full screen uses the display's gamma ramp either way. false leaves a window without gamma, as the original does. Needs pixel shader 2.0; without it the renderer logs one line and the window stays without. | [EngineSettings.cpp](../../src/Freelancer/Client/Core/EngineSettings.cpp) |
| `window_frame` | enum | title_bar | - | one of title_bar, none, none_with_menu | client | Frame of the game window when it runs in a framed window ([Display] mode = window, -w): title_bar (a title bar with the window menu and the minimize button), none (no frame), none_with_menu (no frame; the window keeps its window menu and minimize styles). | [RenderMgr.cpp](../../src/Freelancer/Client/Core/RenderMgr.cpp) |
| `mode` | enum | borderless | - | one of fullscreen, window, borderless | client | Display mode at start. borderless: a window without a frame that covers the whole monitor of [Graphics] adapter at the desktop's resolution; the display mode is not switched and other programs are one Alt+Tab away. window: a window with a frame at the resolution of the options. fullscreen: exclusive full screen at the resolution of the options, the original's mode. -w or +f on the command line start in the framed window, -f in full screen. Alt+Enter switches between the framed window and borderless, or between the framed window and full screen when this says fullscreen or the game started in full screen. | [RenderMgr.cpp](../../src/Freelancer/Client/Core/RenderMgr.cpp) |
| `draw_when_inactive` | bool | false | - | true, false | client | A game in a window keeps drawing while the window is inactive, in single player and multiplayer; single player keeps its simulation running as well. A full-screen game stops as before. freelancer.ini [Developer] run_when_inactive does the same for single player only; a multiplayer picture stops with it. | [Window.cpp](../../src/Freelancer/Client/Core/Window.cpp) |

## `[Docking]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `max_request_distance` | float | 10000 | m | at least 0 | client | Distance to the dock object beyond which a player's dock request fails at once with the 'dock too far' voice. | [DockBehavior.cpp](../../src/Game/Common/AI/Behaviors/DockBehavior.cpp) |
| `approach_range` | float | 1000 | m | at least 1 | client and server | Distance from the dock object at which a docking ship ends its flight there and starts the approach; the approach goes on while the ship stays within 1.05 times it. | [DockBehavior.cpp](../../src/Game/Common/AI/Behaviors/DockBehavior.cpp) |
| `bay_approach_speed` | float | 18 | m/s | at least 1 | client and server | Speed limit of a docking ship on the last legs into the bay of a station, base or ship. | [DockBehavior.cpp](../../src/Game/Common/AI/Behaviors/DockBehavior.cpp) |
| `ignore_freighters` | bool | true | - | true, false | client | The Dock maneuver is not offered with a freighter targeted; false offers it for a freighter that has dock hardpoints. | [DockBehavior.cpp](../../src/Game/Common/AI/Behaviors/DockBehavior.cpp) |
| `ignore_capital_ships` | bool | true | - | true, false | client | The Dock maneuver is not offered with a capital ship targeted; false offers it for a capital ship that has dock hardpoints. | [DockBehavior.cpp](../../src/Game/Common/AI/Behaviors/DockBehavior.cpp) |
| `hostile_attitude` | float | -0.6 | attitude | -1 to 1 | server | Attitude of a dock target towards a ship at or below which it refuses the ship (players and NPCs). | [DockQueues.cpp](../../src/Game/Content/SpaceSupport/DockQueues.cpp) |
| `jump_gates_ignore_reputation` | bool | true | - | true, false | server | Jump gates take every ship; false makes them refuse ships they are hostile to, like bases. | [DockQueues.cpp](../../src/Game/Content/SpaceSupport/DockQueues.cpp) |
| `jump_holes_ignore_reputation` | bool | true | - | true, false | server | Jump holes take every ship; false makes them refuse ships they are hostile to, like bases. | [DockQueues.cpp](../../src/Game/Content/SpaceSupport/DockQueues.cpp) |

## `[Economy]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `max_cash` | int | 999999999 | credits | 0 to 1073741823 | server | Most credits a player can hold; also the cap of the net worth the multiplayer cheat check compares. At most 1073741823, so that two capped sums still fit a signed 32-bit number. | [PlayerData.cpp](../../src/Game/Server/PlayerData.cpp) |
| `ship_resale_fraction` | float | 0.8 | fraction of the price | at least 0 | client and server, must match | Part of a ship's price the dealer pays for it, scaled by the ship's condition. | [ResaleFractions.h](../../src/include/Common/ResaleFractions.h) |
| `used_equipment_resale_fraction` | float | 0.3 | fraction of the price | at least 0 | client and server, must match | Part of the market price a used item of equipment (not a commodity, not stackable) sells for, scaled by its health. | [ResaleFractions.h](../../src/include/Common/ResaleFractions.h) |

## `[Effects]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `gun_light_every_camera` | bool | false | - | true, false | client | The muzzle light of a gun's light_anim on the player's own ship shows in every camera, together with the gun's flash particle. Off: the light only from the cockpit camera, in place of the particle. | [CliLauncher.cpp](../../src/Freelancer/Client/Space/Effects/CliLauncher.cpp) |
| `distance_scale` | float | 1 | factor | at least 0 | client | Factor on both pbubble distances of every effect type (effects.ini): above 1 particle and beam effects such as shots, engine trails, explosions and jump holes are drawn from farther away. In multiplayer this gives the player effects seen from farther away; servers that forbid it need their own check. | [EffectTypes.cpp](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp) |
| `max_time_after_stop` | float | 1 | s | at least 0.01 | client | A particle effect that is stopped emits no more particles and is removed after this time at most, with the particles it still draws; a shorter remaining run time is kept. | [ParticleEffect.cpp](../../src/Freelancer/Client/Space/Effects/ParticleEffect.cpp) |

## `[Equipment]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `armor_is_attached` | bool | false | - | true, false | client | On: armour counts as attached equipment, so a good of armour takes its equipment's DA_archetype as its model in the dealers. | [ArchetypeEquipment.cpp](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp) |
| `armor_hp_type` | enum | internal | - | one of none, internal, hp_gun, hp_turret, hp_torpedo, hp_mine_dropper, hp_countermeasure_dropper, hp_thruster, hp_shield_generator | client | Hardpoint type armour reports to the dealer, inventory, repair and ship view screens: it decides the list tab the good shows under, the class shown with its name and the hardpoints the ship view marks. The server does not read it. | [ArchetypeEquipment.cpp](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp) |
| `cloaking_device_hp_type` | enum | none | - | one of none, internal, hp_gun, hp_turret, hp_torpedo, hp_mine_dropper, hp_countermeasure_dropper, hp_thruster, hp_shield_generator | client | Hardpoint type a cloaking device reports to the dealers and the inventory, as armor_hp_type. | [ArchetypeEquipment.cpp](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp) |
| `light_hp_type` | enum | none | - | one of none, internal, hp_gun, hp_turret, hp_torpedo, hp_mine_dropper, hp_countermeasure_dropper, hp_thruster, hp_shield_generator | client | Hardpoint type a light reports to the dealers and the inventory, as armor_hp_type. | [ArchetypeEquipment.cpp](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp) |
| `attached_fx_hp_type` | enum | none | - | one of none, internal, hp_gun, hp_turret, hp_torpedo, hp_mine_dropper, hp_countermeasure_dropper, hp_thruster, hp_shield_generator | client | Hardpoint type attached effect equipment reports to the dealers and the inventory, as armor_hp_type. | [ArchetypeEquipment.cpp](../../src/Game/Common/Archetypes/ArchetypeEquipment.cpp) |
| `heal_item_round_up_fraction` | float | 0.05 | fraction of one item | 0 to 1 | server | Nanobots and shield batteries: the missing hit points are divided by one item's, and one more item is used when the rest is above this fraction of an item. 0 uses an item for any rest. | [SrvEqObj.cpp](../../src/Game/Server/Space/SrvEqObj.cpp) |

## `[EquipmentDealer]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `require_capable_hardpoint` | bool | true | - | true, false | client | Under the weapons and equipment filters a good no hardpoint of the ship can take is greyed and refused; false leaves the refusal to require_free_hardpoint, and with both false it goes into the cargo hold. | [NNDealer.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNDealer.cpp) |
| `require_free_hardpoint` | bool | true | - | true, false | client | Under the weapons and equipment filters a good whose hardpoints are all taken (or that none takes) is refused; false sells it into the cargo hold. | [NNDealer.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNDealer.cpp) |
| `mount_ignores_hold_space` | bool | true | - | true, false | client | A good bought onto a free hardpoint needs no room in the cargo hold; false applies the hold-space limit to it too. | [NNDealer.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNDealer.cpp) |
| `mount_internal_on_buy` | bool | true | - | true, false | client | A single bought internal item (cargo-bay equipment other than nanobots and shield batteries) is mounted when nothing of its class is; false puts it into the cargo hold. | [NNInventory.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNInventory.cpp) |

## `[EquipmentLights]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `flare_glow_scale` | float | 1 | factor | at least 0 | client | Factor on the glow colour of a light equipment's flare (running lights) where its flare cone does not fade it. A glow colour component above 1 after it overflows. | [ClientEquipFX.cpp](../../src/Freelancer/Client/Space/Effects/ClientEquipFX.cpp) |
| `light_sources_on_every_ship` | bool | false | - | true, false | client | The light equipment of every ship is a light source that lights what is near it (a spot light with lightsource_cone, else a point light; the light source does not blink). False leaves the light equipment of the other ships as flares only; the player's ship lights its surroundings only with [Fixes] player_ship_lights, as the original never recognises it in time. | [ClientEquipFX.cpp](../../src/Freelancer/Client/Space/Effects/ClientEquipFX.cpp) |

## `[Fixes]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `effect_mesh_name` | bool | true | - | true, false | client | The original never passes an effect's mesh name to the mesh loader, so the mesh appearances of effects show nothing. On, the named mesh is loaded (names of up to 19 characters). Nothing changes in the stock game, whose only such effect is unused; modded effects show their meshes. | [FLFXMesh.cpp](../../src/Freelancer/Client/Common/Graphics/FLFXMesh.cpp) |
| `effect_colour_ramp_blend` | bool | true | - | true, false | client | The original blends the colour keys of an effect's colour ramp by the particle's age instead of the effect's time. On, the effect's time decides: the engine glow of the Kusari battleship takes one colour set by the throttle, where each puff of the original turns from white to orange as it ages. Other stock effects look the same. | [EngineSettings.cpp](../../src/Freelancer/Client/Core/EngineSettings.cpp) |
| `effect_transform_all_keys` | bool | true | - | true, false | client | The original examines only the first key of each channel of an effect's animated transform, so a channel whose later keys move it stays still. On, every key is examined: the smoke of the Rheinland gunboat, cruiser and battleship engines starts farther behind the ship as the throttle rises. | [EngineSettings.cpp](../../src/Freelancer/Client/Core/EngineSettings.cpp) |
| `shield_capacity_infocard` | bool | true | - | true, false | client | The original gives a shield generator's max_capacity as its capacity in the inventory and dealer windows, while the shield goes offline when it falls to its offline_threshold. On, the card shows the capacity above that threshold, the part the shield can lose before it goes offline. | [DealerEquipStats.cpp](../../src/Freelancer/Client/NeuroNet/Economy/DealerEquipStats.cpp) |
| `blank_faction_name` | bool | true | - | true, false | client | The original shows an empty faction in the information window for a ship of no faction (fc_uk_grp, whose name is a blank). On, the faction reads None. | [NNHelp.cpp](../../src/Freelancer/Client/NeuroNet/NNHelp.cpp) |
| `mission_solar_infocards` | bool | true | - | true, false | client | The original shows no infocard in the information window for a solar a mission creates (a story base) or one without a reputation infocard. On, such a solar shows the ids_info of its MissionCreatedSolars.ini section, or else its archetype's infocard or name. | [NNHelp.cpp](../../src/Freelancer/Client/NeuroNet/NNHelp.cpp) |
| `camera_motion_any_frame_rate` | bool | true | - | true, false | client | The original limits the turn of the third-person camera per frame, so the camera follows the ship faster at a higher frame rate. On, the limits are scaled to the frame time: the camera sways at every frame rate as it does at 60 frames per second. | [ThirdPersonCamera.cpp](../../src/Freelancer/Client/Space/Cameras/ThirdPersonCamera.cpp) |
| `muzzle_flash_every_barrel` | bool | true | - | true, false | client | The original plays the muzzle flash of a gun or launcher at its first barrel only. On, every barrel flashes. | [CliLauncher.cpp](../../src/Freelancer/Client/Space/Effects/CliLauncher.cpp) |
| `player_ship_lights` | bool | true | - | true, false | client | The original never recognises the player's ship when its light equipment is activated, so its lights do not light what is near it. On, the ship is recognised and its lights (spot lights with lightsource_cone, else point lights) light their surroundings. | [ClientEquipFX.cpp](../../src/Freelancer/Client/Space/Effects/ClientEquipFX.cpp) |
| `jump_tunnel_blue` | bool | true | - | true, false | client | The original takes the blue of the jump tunnel's walls from its red colour curve, so the blue range of gate_tunnel.ini has no effect. On, the blue curve is used: the tunnel walls are a brighter blue, and the blue varies along the tunnel. | [GateTunnel.cpp](../../src/Freelancer/Client/Space/Effects/GateTunnel.cpp) |
| `trade_lane_lights_restore` | bool | true | - | true, false | client | The original removes the lights of a trade lane ring when the lane is disrupted and never brings them back. On, the lights go off while the lane is disrupted and on again when it is restored. | [TradeLaneRingRuntime.cpp](../../src/Freelancer/Client/Space/Effects/TradeLaneRingRuntime.cpp) |
| `nebula_shell_untinted` | bool | false | - | true, false | client | A nebula's exclusion zone shell without an exclusion_tint line gets no colour in the original and is drawn black, so it does not show. On, it is drawn untinted: inside the exclusion zones of five Kusari nebulas (systems Ku02 and Ku04) whitish, mottled wisps cover the view. | [NebulaEffect.cpp](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp) |
| `sun_zone_occlusion_fade` | bool | true | - | true, false | client | The original stores zone_occlusion_fade_in and _out of stararch.ini into a sun's intensity fades, so its zone fades stay at 2 s. On, the keys set the zone fades: in 36 of the 38 stock suns the lens flare follows an object that passes in front of the sun at once, and the glare fades in 1 s instead of 2 s in trade lanes, nebulas and asteroid fields. | [StarSphere.cpp](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp) |
| `waypoint_names` | bool | true | - | true, false | client | The original calls a waypoint Unknown Object in the target view and the information window, names a mission waypoint Waypoint, numbers a player waypoint by its place in the list and shows a random mission's waypoint without its objective. On, waypoints show their names, a mission waypoint is Mission Waypoint, a player waypoint shows its own number and a random mission's waypoint its objective. | [HUDTargetBase.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetBase.cpp) |
| `multi_barrel_fire_sound` | bool | true | - | true, false | client | The original damps a launcher's one_shot_sound by its number of barrels, as if several launchers fired, and plays it off the launcher. On, each launcher counts once: a multi-barrel launcher plays the sound at full volume and at the launcher. | [EquippedObj.cpp](../../src/Freelancer/Client/Space/Objects/EquippedObj.cpp) |
| `npc_loot_scan_skips_unwanted` | bool | false | - | true, false | server | The original ends an NPC's search for loot at the first crate its pilot does not want or cannot take, so the wanted crates after it in the scanner's list stay floating. On, only that crate is skipped: NPCs with a tractor beam collect every wanted crate in range, and the player loses more dropped loot to them. | [LootBehavior.cpp](../../src/Game/Common/AI/Behaviors/LootBehavior.cpp) |
| `npc_attack_candidate_check` | bool | false | - | true, false | server | When an NPC passes over a player that more than player_enemy_clamp_max enemies target, the original does not examine the next candidate, so that player escapes both clamp limits. On, he is examined: in multiplayer with several players, attackers spread a little more evenly between them. | [TargetManager.cpp](../../src/Game/Common/AI/TargetManager.cpp) |
| `turret_aim_wraparound` | bool | false | - | true, false | client and server | The original counts a turret with an unlimited joint as aimed for any error below 180 degrees while its target is behind the mount. On, the real error is tested: NPC turrets of large ships fire a little less while the player circles behind them, and a missile lock timer stops while the barrel is off target. Each side uses its own value: the server's decides NPC fire, the client's the lock timer of the player's own guns. | [EGun.cpp](../../src/Game/Common/Equipment/EGun.cpp) |
| `population_sphere_per_system` | bool | true | - | true, false | server | The original keeps random NPC traffic out of a 10 km sphere around a random mission's targets at those coordinates in every system. On, the sphere applies only in the mission's system: in multiplayer, players in other systems near the same coordinates get traffic again. Story missions' spheres apply everywhere either way. | [SpacePop.cpp](../../src/Game/Content/SpaceSupport/SpacePop.cpp) |
| `mission_zones_skip_exclusions` | bool | true | - | true, false | server | The original makes every zone with vignette in its nickname a lawful random mission zone, also the 72 asteroid field exclusion zones of the vignettes. On, exclusion zones are left out: lawful random missions no longer sit in the holes cut into asteroid fields. Takes effect when the universe is loaded. | [SystemZoneEnumerator.cpp](../../src/Game/Content/Universe/SystemZoneEnumerator.cpp) |
| `launch_copy_on_path` | bool | true | - | true, false | server | In multiplayer the client of a player who launches from a docking ring starts the ship 240 m behind the launch point and moves it out along the launch path. The original server places its copy of the ship at the launch point, and at the client's first position report the copy slides about 190 m backwards within a tenth of a second; other players see the ship appear at the launch point and jump back the same way. On, the server places its copy where the client starts the launch, and the ship moves out of the ring for everyone as it does for its pilot. Launches from stations and capital ships start at the launch point either way. | [IServerS.cpp](../../src/Game/Server/Space/IServerS.cpp) |
| `ammo_per_barrel` | bool | false | - | true, false | server | The original takes one round of ammunition from the player's cargo per shot, however many barrels a launcher fires. On, one round per projectile: multi-barrel launchers use up their ammunition two or more times as fast. | [ServerEquip.cpp](../../src/Game/Server/Space/ServerEquip.cpp) |
| `near_objects_update_once` | bool | true | - | true, false | server | Each server step updates the objects near the players' ships and the docking solars. The original updates an object listed three or more times (near several players, or a station or planet with several queued dock requests) two or more times per step, which runs its gun refire, AI and other timers faster. On, every object is updated once per step. | [StarSystem.cpp](../../src/Game/Server/Space/StarSystem.cpp) |

## `[FLServer]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `legal_notice_ids` | int | 61485 | string id | 0 to 65535 | server | Text of ServerResources.dll shown as the legal notice in FLServer's configuration dialog. | [ServerConfigDlg.cpp](../../src/FLServer/ServerConfigDlg.cpp) |

## `[Follow]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `ring_radius` | float | 50 | m per ring | at least 0 | client and server | Distance from the leader's axis of a following ship's place, per ring; four followers share a ring, ring n sits n times this far out. | [Ship.cpp](../../src/Game/Common/Objects/Ship.cpp) |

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
| `leader_waits_for_escorts` | bool | true | - | true, false | client and server | A formation leader slows down for escorts that fall behind and outside cruise enters cruise only with its formation closed up; false keeps it at the slowest escort's full speed and lets it cruise at any time. | [SystemManagerFormationLeader.cpp](../../src/Game/Common/AI/SystemManagerFormationLeader.cpp) |
| `leader_min_speed_fraction` | double | 0.5 | fraction | 0 to 1 | client and server | Part of the slowest escort's speed and turn rate a formation leader keeps at least while it waits for its escorts. | [SystemManagerFormationLeader.cpp](../../src/Game/Common/AI/SystemManagerFormationLeader.cpp) |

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
| `speed_text_max` | int | 99999 | m/s | any | client | Highest speed the speed read-out shows as a number; above it shows dashes. | [HUD_Core.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Core.cpp) |
| `cruise_speed_text_cap` | float | 99999 | m/s | at least 0 | client | While cruise is active, a forward speed above this shows as this value. | [HUD_Core.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Core.cpp) |

## `[Goto]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `cruise_min_distance` | float | 1750 | m | at least 0 | client and server | Clearance to the destination above which a goto, a dock approach or the player's autopilot engages cruise. | [GotoBehavior.cpp](../../src/Game/Common/AI/Behaviors/GotoBehavior.cpp) |
| `default_tether_near_range` | float | 200 | m | 0 to 500 | server | Near range of the tether of a goto order that names a tether object but no ranges of its own; a guide also keeps its escort within it. At most the far range, 500. | [DirectiveOps.cpp](../../src/Game/Common/AI/DirectiveOps.cpp) |

## `[Graphics]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `lod_range_scale` | float | 1 | factor | at least 0 | client | Factor on every LODranges distance of the ship, solar and equipment archetypes as they are read: above 1 the detailed models stay longer and objects are drawn farther away. The level of detail option does not scale these ranges as a whole: it scales only the distance at which a model's first level begins, and the far cut-off. When the option times a model's last range exceeds 15000 m while that range itself is below 15000 m, every range whose product with the option exceeds 15000 m is set to 15000 m, so the model is drawn out to 15000 m. | [ArchLod.cpp](../../src/Freelancer/Client/Common/Graphics/ArchLod.cpp) |
| `low_detail_texture_size` | int | 128 | pixels | at least 0 | client | Largest width and height of a model texture while the high detail textures option is off; a larger texture loads halved until it fits. 0 loads every texture at full size. | [MaterialLib.cpp](../../src/Freelancer/Client/Common/Graphics/MaterialLib.cpp) |
| `single_lod_draw_distance` | float | 1000000 | m | at least 0 | client | Distance up to which an object with a single level of detail (sphere planets, suns) is drawn. In multiplayer this gives the player planets and suns drawn farther away; servers that forbid it need their own check. | [EngineSettings.cpp](../../src/Freelancer/Client/Core/EngineSettings.cpp) |
| `sphere_detail_by_distance` | bool | false | - | true, false | client | Planets and suns are tessellated less finely the farther away they are; false always uses the finest level. | [EngineSettings.cpp](../../src/Freelancer/Client/Core/EngineSettings.cpp) |
| `texture_mag_filter` | enum | anisotropic | - | one of point, linear, anisotropic | client | Default filter for magnified textures; materials that set their own keep it. A card without anisotropic filtering uses linear. | [EngineSettings.cpp](../../src/Freelancer/Client/Core/EngineSettings.cpp) |
| `texture_min_filter` | enum | anisotropic | - | one of point, linear, anisotropic | client | Default filter for minified textures; materials that set their own keep it. A card without anisotropic filtering uses linear. | [EngineSettings.cpp](../../src/Freelancer/Client/Core/EngineSettings.cpp) |
| `texture_mip_filter` | enum | linear | - | one of none, point, linear | client | Filter between mipmap levels (linear: trilinear filtering; point: the nearest level). | [EngineSettings.cpp](../../src/Freelancer/Client/Core/EngineSettings.cpp) |
| `max_anisotropy` | int | 16 | - | 1 to 16 | client | Default degree of anisotropic filtering; takes effect with an anisotropic filter. A value above the card's maximum uses that maximum. | [EngineSettings.cpp](../../src/Freelancer/Client/Core/EngineSettings.cpp) |
| `tga_24bit_source_format` | bool | true | - | true, false | client | 24-bit TGA textures get the texture format the renderer picks for 24-bit images; false gives them the 32-bit one. | [EngineSettings.cpp](../../src/Freelancer/Client/Core/EngineSettings.cpp) |
| `adapter` | int | 0 | adapter number | at least 0 | client | Display adapter (monitor) the game renders on, 0 the main one; a number without an adapter uses 0. Full screen and the borderless window show on that monitor; a framed window stays where Windows places it. The video memory check at start-up measures the main adapter whatever this says. | [EngineSettings.cpp](../../src/Freelancer/Client/Core/EngineSettings.cpp) |
| `multisample_count` | int | 4 | samples per pixel | 0 to 16 | client | Anti-aliasing: the picture is drawn with this many samples per pixel (2, 4, 8 or 16 on most cards); 0 or 1 draws without. A count the card does not offer for the display mode is logged, and the highest lower count it offers is used, or none. Takes effect when the display mode is set. | [EngineSettings.cpp](../../src/Freelancer/Client/Core/EngineSettings.cpp) |
| `frame_cap_sleep` | bool | true | - | true, false | client | While the frame-rate cap holds the next frame back, the game sleeps 1 ms between its checks of the time; false checks without sleeping, which keeps one processor core fully busy. | [FrameTimer.cpp](../../src/Freelancer/Client/Core/FrameTimer.cpp) |
| `defaults_by_cpu_speed` | bool | false | - | true, false | client | The graphics settings the game picks without saved options (first start) are lowered for a CPU of 1000 MHz or less; false rates every CPU as fast and skips the speed test at the first start. | [PerfOptions.cpp](../../src/Freelancer/Client/Core/PerfOptions.cpp) |
| `gamma_min` | double | 1 | gamma | at least 0.1 | client | Display gamma with the gamma slider of the options at its lowest setting; the slider adds 0 to 1. Takes effect in full screen, and in a window with [Display] window_gamma. | [RenderMgr.cpp](../../src/Freelancer/Client/Core/RenderMgr.cpp) |
| `character_detail_scale` | float | 15 | factor | at least 0.01 | client | Factor on the distances at which the characters of bases and cutscenes switch to a coarser level of detail and stop being drawn: above 1 they keep their detail farther away. | [CharacterObject.cpp](../../src/Freelancer/Client/GameFlow/CharacterObject.cpp) |
| `base_fps_cap_from_slider` | bool | false | - | true, false | client | In a base, and in its cutscenes, the frame rate is capped at 20 or 30 frames per second while the performance setting fps_20_cap or fps_30_cap of rtcslider.ini is in force; false keeps max_fps there as in space. | [GF.cpp](../../src/Freelancer/Client/GameFlow/GF.cpp) |
| `max_fps` | float | 200 | frames per second | at least 1 | client | Frame-rate limit of the client while neither of the performance settings fps_20_cap and fps_30_cap (rtcslider.ini) is in force. The client waits between frames until 1/max_fps seconds have passed. | [RTCSlider.cpp](../../src/Game/Common/Core/RTCSlider.cpp) |

## `[Group]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `hostile_members_shown_neutral` | bool | true | - | true, false | client | Players of the player's group whose reputation makes them hostile are shown and treated as neutral: contact and cursor colour, attack marks, battle music, the information window and the key that targets the nearest enemy; false shows them hostile. | [StarSys.cpp](../../src/Freelancer/Client/Space/Environment/StarSys.cpp) |
| `formation_with_hostile_members` | bool | false | - | true, false | client | In multiplayer the player can join the formation of a member of his group whose reputation makes him hostile; false refuses a hostile leader as the original does. | [FormationBehavior.cpp](../../src/Game/Common/AI/Behaviors/FormationBehavior.cpp) |
| `max_members` | int | 8 | players | at least 1 | server | Most players in one multiplayer group. | [FLChatServer.cpp](../../src/Game/Server/FLChatServer.cpp) |
| `block_invites_on_mission` | bool | true | - | true, false | server | A player on a group mission can neither be invited into a group nor accept an invitation. Off: both are allowed, and one group can hold members of different missions. | [FLChatServer.cpp](../../src/Game/Server/FLChatServer.cpp) |

## `[Hud]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `hide_key` | int | 0 | virtual-key code | 0 to 254 | client | Key that hides the interface for screenshots, pressed without Shift, Ctrl or Alt: the first press hides the HUD (on a base the whole interface with the cursor), the second the cursor, the third shows both again. A Windows virtual-key code, for example 123 for F12; 0 for none. A key bound in keymap.ini loses that binding. | [KeyMap.cpp](../../src/Freelancer/Client/Interface/KeyMap.cpp) |
| `other_buttons_through_windows` | bool | false | - | true, false | client | Mouse buttons other than the left one are not taken by the HUD or menu window under the cursor and reach their key bindings, so the fire button fires over the HUD. A window that holds the mouse (a dragged slider, an open list) still gets them. In multiplayer this gives the player fire while the mouse is over a HUD window; servers that forbid it need their own check. | [Win3D.cpp](../../src/Freelancer/Client/Interface/Win3D.cpp) |
| `player_cursor_colours` | bool | true | - | true, false | client | The targeting cursor over another player's ship takes the colour the contact list gives him: purple when he has asked to trade, pink when he is in the player's group; otherwise the attitude colours. | [HUDTargetableObjects.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjects.cpp) |
| `offscreen_arrow_fade_distance` | float | 1500 | m | at least 0 | client | Distance beyond which the off-screen arrow of a contact that is neither the target nor loot fades out, by 0.001 per metre. | [HUDTargetableObjectsOffScreen.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjectsOffScreen.cpp) |
| `default_radar_range` | float | 2500 | m | at least 0 | client | Radar range of a ship without a scanner. A scanner whose range is below it limits the contact list, the cursor and the pick to its range; a scanner at or above it does not. | [HUD_ContactList.cpp](../../src/Freelancer/Client/Space/HUD/HUD_ContactList.cpp) |
| `player_name_drop` | double | 0.004 | interface units | any | client | How far a player's name sits lower than other names, in the contact list rows and in the target window's name lines. | [HUD_ContactList.cpp](../../src/Freelancer/Client/Space/HUD/HUD_ContactList.cpp) |

## `[InfoCard]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `group_member_attitude` | bool | true | - | true, false | client | The information window gives GROUP MEMBER (string 1551) as the attitude of a player of the player's group instead of his attitude towards the player. | [NNHelp.cpp](../../src/Freelancer/Client/NeuroNet/NNHelp.cpp) |
| `base_commodities` | bool | true | - | true, false | client | The information window and the nav map's info card list the commodities a visited base sells and buys. | [NNHelp.cpp](../../src/Freelancer/Client/NeuroNet/NNHelp.cpp) |
| `base_equipment` | bool | true | - | true, false | client | The information window and the nav map's info card list the equipment a visited base sells. | [NNHelp.cpp](../../src/Freelancer/Client/NeuroNet/NNHelp.cpp) |
| `base_ships` | bool | true | - | true, false | client | The information window and the nav map's info card list the ships a visited base sells. | [NNHelp.cpp](../../src/Freelancer/Client/NeuroNet/NNHelp.cpp) |

## `[Interface]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `sector_letter_first` | bool | false | - | true, false | client | Sector names put the column letter before the row number ('Sector C4'); false writes the number first ('Sector 4C'). | [MiscUtil.cpp](../../src/Freelancer/Client/Common/MiscUtil.cpp) |
| `base_bar_animation_time` | float | 0.3 | s | 0.001 to 60 | client | Time the navigation bar on a base takes to slide and scale its buttons and service tabs in and out. | [NavBar.cpp](../../src/Freelancer/Client/GameFlow/NavBar.cpp) |
| `icon_texture_inset` | float | 0.00390625 | texture coordinates | at least 0 | client | Amount cut from each side of a button icon's texture tile before it is drawn; at half the tile's size or more the icon turns mirrored. | [ButtonMontage.cpp](../../src/Freelancer/Client/Interface/Controls/ButtonMontage.cpp) |
| `pulse_only_while_hovered` | bool | true | - | true, false | client | Buttons that pulse on mouse-over (the NeuroNet icons and others) pulse only while the mouse is over them; false makes them pulse all the time. | [NNButtonControl.cpp](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp) |
| `button_selected_colour` | colour | 255, 255, 0, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Colour of a selected 3D button (or one lit while pressed); its glow stays yellow. | [NNButtonControl.cpp](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp) |
| `action_button_selected_colour` | colour | 255, 255, 0, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Colour of a selected 3D button marked action_button (in its control's ini or by the code that creates it); its glow stays yellow. | [NNButtonControl.cpp](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp) |
| `typing_sound` | bool | true | - | true, false | client | Typed-out texts (arrival captions, target names) play the looped typing sound while they type; false types them silently. | [NNTextControl.cpp](../../src/Freelancer/Client/Interface/Controls/NNTextControl.cpp) |
| `smooth_text_blink` | bool | true | - | true, false | client | A blinking text (such as the highlighted buttons of the menus) pulses smoothly like the other highlighted controls instead of switching between two colours every second. | [NNTextControl.cpp](../../src/Freelancer/Client/Interface/Controls/NNTextControl.cpp) |
| `hud_colour` | colour | 135, 195, 224, 192 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Colour of the HUD frames, the steering arrows, the target view tint and the tool tip and rollover borders. | [UIPulse.cpp](../../src/Freelancer/Client/Interface/Controls/UIPulse.cpp) |
| `main_colour` | colour | 135, 195, 224, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Main colour of the NeuroNet interface: idle buttons and texts, and one end of the hover pulse. | [UIPulse.cpp](../../src/Freelancer/Client/Interface/Controls/UIPulse.cpp) |
| `highlight_colour` | colour | 245, 234, 82, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Highlight colour of the NeuroNet interface: selected entries, highlighted texts and the other end of the hover pulse. | [UIPulse.cpp](../../src/Freelancer/Client/Interface/Controls/UIPulse.cpp) |
| `disabled_colour` | colour | 128, 128, 128, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Colour of inactive buttons and texts of the NeuroNet interface. | [UIPulse.cpp](../../src/Freelancer/Client/Interface/Controls/UIPulse.cpp) |
| `wire_line_width` | float | 0.003 | screen units | at least 0 | client | Width of the lines that frame the NeuroNet panels (the wire boxes). | [WireControls.cpp](../../src/Freelancer/Client/Interface/Controls/WireControls.cpp) |
| `menu_button_text_colour` | colour | 135, 195, 224 | - | r, g, b, each 0 to 255 | client | Text colour of the text buttons of the start menu pages while the mouse is not over them. | [UITextMsgButton.cpp](../../src/Freelancer/Client/Interface/UIPage/UITextMsgButton.cpp) |
| `menu_button_disabled_text_colour` | colour | 128, 128, 128 | - | r, g, b, each 0 to 255 | client | Text colour of the text buttons of the start menu pages that cannot be chosen. | [UITextMsgButton.cpp](../../src/Freelancer/Client/Interface/UIPage/UITextMsgButton.cpp) |
| `wheel_scrolls_lists` | bool | true | - | true, false | client | The mouse wheel scrolls the list or text under the cursor by two lines a notch (dealer and inventory lists, the job board, info cards, the chat history and the other windows with a scroll bar). A window that uses the wheel itself (the ship preview) keeps it. In space the wheel works the throttle as before unless a window such as the inventory or the nav map is open. | [Win3D.cpp](../../src/Freelancer/Client/Interface/Win3D.cpp) |
| `load_save_button_half_width` | float | 0.13 | screen units | at least 0 | client | Half the width of the area that takes clicks on each button of the load and save page. | [NNLoadSave.cpp](../../src/Freelancer/Client/NeuroNet/NNLoadSave.cpp) |
| `neuronet_bar_animation_time` | float | 0.3 | s | 0.001 to 60 | client | Time the NeuroNet button bar in space takes to slide and scale its buttons in and out. | [NNMainButton.cpp](../../src/Freelancer/Client/NeuroNet/NNMainButton.cpp) |
| `pause_menu_in_space_multiplayer` | bool | true | - | true, false | client | The pause menu opens in space in multiplayer; off, it opens only while docked there. Single player is not affected. | [NNPause.cpp](../../src/Freelancer/Client/NeuroNet/NNPause.cpp) |

## `[Inventory]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `equipment_stats` | bool | true | - | true, false | client | An item's info card in the inventory and dealer windows lists the values of its archetype (damage, range, capacity, ...); false leaves them out. | [DealerEquipStats.cpp](../../src/Freelancer/Client/NeuroNet/Economy/DealerEquipStats.cpp) |
| `extra_equipment_stats` | bool | false | - | true, false | client | Those info cards also list the values of power plants (capacity, charge rates), engines (top speed with the player's ship, cruise charge time), scanners (range, cargo scan range), tractor beams (range, reach speed) and armour (hull bonus). An item whose name holds a non-breaking space shows n/a for them. The text is English in every language version of the game. | [DealerEquipStats.cpp](../../src/Freelancer/Client/NeuroNet/Economy/DealerEquipStats.cpp) |
| `cargo_space_decimals` | bool | false | - | true, false | client | The cargo bar's tool tip shows free and total cargo space with decimals (as 12.5) instead of cut to whole units; the text of string 1179 stays, its %d are shown as decimals. | [NNInventory.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNInventory.cpp) |
| `class_in_item_name` | bool | true | - | true, false | client | Weapon and equipment rows of the inventory and dealer lists add " (Class n)" to the item's name, n from its hardpoint type. | [NNInventory.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNInventory.cpp) |
| `class_number_in_item_name` | bool | true | - | true, false | client | The class text of class_in_item_name holds the number; false leaves " (Class )". | [NNInventory.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNInventory.cpp) |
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
| `exit_bay_throttle_scale` | float | 15 | factor | at least 0.01 | server | Throttle scale of an NPC flying out of a bay on a launch path that is not straight. | [LaunchBehavior.cpp](../../src/Game/Common/AI/Behaviors/LaunchBehavior.cpp) |
| `berth_exit_throttle` | float | 0.5 | fraction of full throttle | 0 to 1 | server | Engine throttle an NPC launched from a station berth sets as it leaves the fly-out point. | [LaunchBehavior.cpp](../../src/Game/Common/AI/Behaviors/LaunchBehavior.cpp) |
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
| `object_light_count` | int | 8 | lights | 1 to 8 | client | Most lights that light one object at a time: the system's light sources and the effect lights in reach, largest range first. Weapon and explosion lights have the smallest range and are left out first. | [SceneObjDraw.cpp](../../src/Freelancer/Client/Space/SceneObjDraw.cpp) |

## `[Log]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `stream_source_errors` | bool | true | - | true, false | client | A failed vertex stream bind in the renderer is written to FLSpew.txt. | [EngineSettings.cpp](../../src/Freelancer/Client/Core/EngineSettings.cpp) |
| `spew_log` | bool | true | - | true, false | client | The game writes its log FLSpew.txt into the user's local data folder; false writes none, and crash reports then carry no log. | [Main.cpp](../../src/Freelancer/Client/Core/Main.cpp) |
| `spew_file` | text | FLSpew.txt | - | a file or folder name, no path, up to 63 characters | client | File name of the game's log in the user's local data folder. | [Main.cpp](../../src/Freelancer/Client/Core/Main.cpp) |
| `spew_to_console` | bool | false | - | true, false | client | The game opens a console window at start and writes its log lines there too, whether or not spew_log writes the file. Closing that window ends the game. | [Main.cpp](../../src/Freelancer/Client/Core/Main.cpp) |
| `warn_missing_start_location` | bool | true | - | true, false | client | Entering a base for which the server set no start room writes the warning 'Failed to get start location' to FLSpew.txt (with a local server only); false leaves the line out. | [LocationController.cpp](../../src/Freelancer/Client/GameFlow/LocationController.cpp) |
| `warn_internal_on_hardpoint` | bool | true | - | true, false | client and server | On: a loadout item of internal equipment that names a hardpoint writes a warning to the log. | [EqObj.cpp](../../src/Game/Common/Objects/EqObj.cpp) |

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
| `version_format_ids` | int | 1271 | string id | 0 to 1048575 | client | Format of the version line of the main menu and the server list; the string has to hold two %d (major and minor version). | [MenuNavState.cpp](../../src/Freelancer/Client/Interface/Pages/MenuNavState.cpp) |
| `intro_bases` | int | 3 | bases | 0 to 99 | client | Number of intro bases the main menu picks its scene from at random: Intro1_Base up to IntroN_Base of universe.ini. 0 counts them from Intro1_Base on up to the first that is missing. | [MenuNavState.cpp](../../src/Freelancer/Client/Interface/Pages/MenuNavState.cpp) |
| `new_intro_each_visit` | bool | false | - | true, false | client | Each return to the main menu picks a new intro scene at random; false keeps the one picked at start-up for the whole session. | [MenuNavState.cpp](../../src/Freelancer/Client/Interface/Pages/MenuNavState.cpp) |
| `show_online_notice` | bool | false | - | true, false | client | MULTIPLAYER in the main menu shows the online-play notice until it has been accepted once per run; false goes on without it. | [TypeSelect.cpp](../../src/Freelancer/Client/Interface/Pages/TypeSelect.cpp) |
| `multiplayer_server_list` | enum | ask | - | one of ask, lan, internet | client | Server list MULTIPLAYER opens: ask (the LAN or INTERNET prompt), lan or internet (without the prompt). | [TypeSelect.cpp](../../src/Freelancer/Client/Interface/Pages/TypeSelect.cpp) |

## `[Market]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `max_good_price` | float | 9999999 | credits | at least 0 | client | Highest unit price of a good at a base; a higher price (base price times the base's price variance) is cut to it. The server prices the player's worth without this limit. A multiplayer server computes purchase prices with the default value; client and server are expected to use the same value. | [BaseMarket.cpp](../../src/Freelancer/Client/NeuroNet/Economy/BaseMarket.cpp) |
| `default_stock` | int | 2130706432 | units | at least 0 | client | Stock the client gives a good whose market entry has a minimum stock other than 0 and a maximum stock above 0; buying lowers it until the next docking. 0 hides such goods. | [BaseMarket.cpp](../../src/Freelancer/Client/NeuroNet/Economy/BaseMarket.cpp) |
| `stock_from_market_file` | bool | false | - | true, false | client | Such a good's stock is the maximum stock of its market entry in place of default_stock. The client refills it at every docking; the server does not count stock. | [BaseMarket.cpp](../../src/Freelancer/Client/NeuroNet/Economy/BaseMarket.cpp) |
| `base_price_list` | bool | true | - | true, false | client | A commodity's info card and trade route window list every visited base with a market for it, with its price and whether it sells the commodity; false leaves both lists empty. | [NNCommodityByBase.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNCommodityByBase.cpp) |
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
| `play_space_scripts` | bool | true | - | true, false | server | Missions play their in-space cutscenes (scripted camera, effects and sounds). Off: the server sends none; the mission's own steps round each cutscene (an invincible player ship, silent NPCs) still run. | [PubSpace.cpp](../../src/Game/Server/Space/PubSpace.cpp) |

## `[Mouse]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `speed_min` | float | 0.25 | factor | at least 0 | client | Mouse speed multiplier with the mouse speed slider of the options at its lowest setting. | [Mouse.cpp](../../src/Freelancer/Client/Common/Mouse.cpp) |
| `speed_span` | float | 1.75 | factor | at least 0 | client | How much the mouse speed multiplier rises from the lowest to the highest setting of the mouse speed slider (speed_min + speed_span at the top). | [Mouse.cpp](../../src/Freelancer/Client/Common/Mouse.cpp) |
| `cursor_speed` | double | 0.00125 | surface widths per count | at least 0 | client | Cursor movement per mouse count as a fraction of the screen width, multiplied by the mouse speed option (0.00125 moves 1 pixel per count at 800 pixels). | [Mouse.cpp](../../src/Freelancer/Client/Common/Mouse.cpp) |
| `hide_cursor_outside_window` | bool | false | - | true, false | client | In a window the game's cursor is not drawn while it is outside the window, and the Windows cursor is shown only outside it, which stops it flickering at the window's edges. | [Mouse.cpp](../../src/Freelancer/Client/Common/Mouse.cpp) |
| `touchpad_scrolling` | bool | false | - | true, false | client | The game also takes the wheel messages of its window, which carry the scrolling of touchpads that DirectInput does not see; the mouse wheel keeps working. | [Mouse.cpp](../../src/Freelancer/Client/Common/Mouse.cpp) |
| `confine_cursor` | bool | false | - | true, false | client | In a framed window the game's cursor stops at the window's edge; false lets it leave the window for the desktop there. Full screen and the borderless window keep it inside either way. | [Mouse.cpp](../../src/Freelancer/Client/Common/Mouse.cpp) |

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
| `label_bottom_limit` | float | 0.192 | screen units | any | client | An object name label is left out when its height less its y exceeds this value (it would stick out of the map's bottom). | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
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
| `clamp_items_to_map` | bool | true | - | true, false | client | Systems and objects beyond the map extent are pinned to the map's edge; false draws them where they are, outside the frame. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `player_marker_limit` | float | 112000 | map units | at least 0 | client | Beyond this distance from the map centre on either axis the player marker is pinned to the edge and turns into an arrow. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `group_position_poll_interval` | float | 1 | s | at least 1 | client | In multiplayer the open nav map asks the server for the group members' positions this often. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `universe_star_tint` | enum | random | - | one of random, red, green, blue, cyan, magenta, yellow, grey | client | Colour the stars of the universe map pulse in: random (each star its own), or one of red, green, blue, cyan, magenta, yellow, grey for all. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `filter_tooltip_ids` | int list | 1235, 1236, 1313, 1358, 1359, 967 | string id | values, each 0 to 1048575 | client | Tool tips of the nav map's filter buttons, 6 values: physical, political, patrol paths, legend, mineable zones, known bases. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `hide_filters_when_unavailable` | bool | false | - | true, false | client | Opened over a system whose map is not available ("NavMap not available"), the nav map keeps its filter buttons hidden and shows only the universe button. | [NNNavMap.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp) |
| `jump_link_colour` | colour | 0, 64, 128, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Colour of a jump connection on the universe map along its centre line; the band fades to jump_link_edge_colour at its sides. | [NNNavMapDraw.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMapDraw.cpp) |
| `jump_link_edge_colour` | colour | 0, 16, 32, 0 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Colour of a jump connection on the universe map at the sides of its band. | [NNNavMapDraw.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMapDraw.cpp) |
| `filter_title_ids` | int list | 1338, 1339, 1340, 1341, 1360, 1361, 1, 968 | string id | 8 values, each 0 to 1048575 | client | Title of the nav map per filter, 8 values: physical, political, patrol paths, missions, legend, mineable zones, info card, known bases. | [NNNavMapPanels.cpp](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMapPanels.cpp) |
| `sector_row_offset` | float | 2700 | nav map units | -10000000 to 10000000 | client | Added to a position's scaled z before its sector row is looked up for the sector text (target info, nav map); the drawn grid stays. | [HUDTargetBase.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetBase.cpp) |
| `sector_start` | float | -99999 | nav map units | -10000000 to 10000000 | client | Lower edge of the first sector row and column of the sector text. | [HUDTargetBase.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetBase.cpp) |
| `sector_size` | float | 33333 | nav map units | 1 to 10000000 | client | Width of a sector row and column of the sector text; eight bands follow sector_start, positions past them name the last. | [HUDTargetBase.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetBase.cpp) |
| `tradelane_rings_start_known` | bool | true | - | true, false | client | On: trade lane rings, like suns, count as visited in space from the start, whatever their visit line says. Off: only suns do; a ring counts as visited once the player has come near it. In multiplayer this gives the player the names of trade lane rings not yet visited; servers that forbid it need their own check. | [Solar.cpp](../../src/Game/Common/Objects/Solar.cpp) |
| `tradelane_rings_visited` | bool | false | - | true, false | client | On: every trade lane ring that names a next ring starts as visited on the nav map (a later visit line of the object still counts). In multiplayer this gives the player the trade lane network on the nav map before flying it; servers that forbid it need their own check. | [Universe.cpp](../../src/Game/Common/Universe/Universe.cpp) |
| `star_forces_visit` | bool | true | - | true, false | client | On: an object with a star line is visited on the nav map whatever its visit line says. Off: a visit line after the star line wins. | [Universe.cpp](../../src/Game/Common/Universe/Universe.cpp) |

## `[Network]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `max_server_packet_size` | int | 102400 | bytes | 10240 to 16777216 | server | Largest packet the server sends to a client; a larger one (a character with very many cargo or visit entries) is not sent. | [Transport.cpp](../../src/Network/RemoteClient/Transport.cpp) |
| `max_client_packet_size` | int | 10240 | bytes | 10240 to 16777216 | client | Largest packet the game sends to the server; a larger one is not sent. | [RemoteServerConnection.cpp](../../src/Network/RemoteServer/RemoteServerConnection.cpp) |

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
| `persist_distance_sp` | float | 2500 | m | at least 0 | server | Single player: distance from the player within which an NPC ship never runs out of lifetime; beyond it the lifetime runs out faster the farther the ship is. | [SystemInfo.cpp](../../src/Game/Content/Universe/SystemInfo.cpp) |
| `persist_distance_mp` | float | 2500 | m | at least 0 | server | Multiplayer: distance from any player within which an NPC ship never runs out of lifetime; beyond it the lifetime runs out faster the farther the ship is. | [SystemInfo.cpp](../../src/Game/Content/Universe/SystemInfo.cpp) |
| `lane_end_persist_distance_sp` | float | 4000 | m | at least 0 | server | Single player: distance from the end ring of a trade lane the player travels within which an NPC ship never runs out of lifetime. | [SystemInfo.cpp](../../src/Game/Content/Universe/SystemInfo.cpp) |
| `lane_end_persist_distance_mp` | float | 4000 | m | at least 0 | server | Multiplayer: distance from the end ring of a trade lane a player travels within which an NPC ship never runs out of lifetime. | [SystemInfo.cpp](../../src/Game/Content/Universe/SystemInfo.cpp) |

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
| `patrol_path_step` | float | 200 | m | at least 0 | server | Step of the 15-step walk along a patrol path that looks for the spawn point of a patrol_path leader. | [SpawnPlacement.cpp](../../src/Game/Content/SpaceSupport/SpawnPlacement.cpp) |
| `patrol_path_min_distance` | float | 2500 | m | at least 0 | server | Nearest distance from the player at which a patrol_path leader that is not arriving appears on its path; keep it below 14 times patrol_path_step. | [SpawnPlacement.cpp](../../src/Game/Content/SpaceSupport/SpawnPlacement.cpp) |
| `tradelane_arrival_offset` | float | 3750 | m | any | server | Distance past the entry ring at which a formation arriving by trade lane leaves the lane (formations for the zones ahead of the player use 0). | [SpawnPlacement.cpp](../../src/Game/Content/SpaceSupport/SpawnPlacement.cpp) |
| `tradelane_entry_min_distance` | int | 5000 | m | at least 0 | server | Nearest distance from the spawn point of a trade lane ring that becomes the entry ring of a formation arriving by trade lane; nearer rings are passed over. | [SpawnPlacement.cpp](../../src/Game/Content/SpaceSupport/SpawnPlacement.cpp) |
| `cruise_band_height` | float | 500 | m | at least 0 | server | Height of the band around the player's height in which cruising formations appear, and of the cylinder their destination lies in. | [SpawnPlacement.cpp](../../src/Game/Content/SpaceSupport/SpawnPlacement.cpp) |
| `cruise_destination_radius` | float | 2000 | m | at least 0 | server | Horizontal reach around the player of the point a cruising formation flies to after it appears. | [SpawnPlacement.cpp](../../src/Game/Content/SpaceSupport/SpawnPlacement.cpp) |
| `spawn_height_band` | bool | true | - | true, false | server | Cruising and buzzing formations appear only within a height band around the player; false lets them appear anywhere on their sphere. | [SpawnPlacement.cpp](../../src/Game/Content/SpaceSupport/SpawnPlacement.cpp) |
| `destination_near_player` | bool | true | - | true, false | server | Cruising and buzzing formations fly to a point near the player; false makes them fly to a point near where they appear. | [SpawnPlacement.cpp](../../src/Game/Content/SpaceSupport/SpawnPlacement.cpp) |

## `[Paths]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `user_folder` | text | Freelancer | - | a file or folder name, no path, up to 63 characters | client and server | Folder of the game in the user's local application data (FLSpew.txt) and in documents_folder (saves, accounts, PerfOptions.ini, the key map); it is created when missing. | [CmnMisc.cpp](../../src/Game/Common/Core/CmnMisc.cpp) |
| `documents_folder` | text | My Games | - | a file or folder name, no path, up to 63 characters | client and server | Folder in the user's Documents folder that holds user_folder; it is created when missing. | [CmnMisc.cpp](../../src/Game/Common/Core/CmnMisc.cpp) |
| `screenshot_folder` | text | FreelancerShots | - | a file or folder name, no path, up to 31 characters | client | Folder in the user's Pictures folder that screenshots go into; it is created when missing. | [CmnMisc.cpp](../../src/Game/Common/Core/CmnMisc.cpp) |
| `folders_beside_game` | bool | false | - | true, false | client and server | Saves, accounts and settings (documents_folder\\user_folder) and screenshots (screenshot_folder) go into the folder that holds the EXE folder instead of the user's Documents and Pictures folders. That folder has to be writable. FLSpew.txt stays in the local application data. | [CmnMisc.cpp](../../src/Game/Common/Core/CmnMisc.cpp) |

## `[PatrolPath]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `dock_object_distance` | float | 5000 | m | at least 0 | server | Distance from a patrol path point within which a ring, gate, station, jump hole or other dockable object becomes a dock target of the NPCs on that path. | [PatrolPath.cpp](../../src/Game/Content/Encounters/PatrolPath.cpp) |

## `[Physics]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `collision_tolerance` | float | 0.01 | m | 0.0001 to 1 | client and server, must match | Collision tolerance of the physics; the contact, friction and impact distances follow from it. Changes how contacts feel everywhere. | [PhysicalSystem.cpp](../../src/Game/Common/Physics/PhysicalSystem.cpp) |
| `slow_motion_extra_damping` | bool | true | - | true, false | client and server, must match | Objects moving slowly get 0.1 extra linear and angular damping, so they come to rest (ships, loot, planets alike). | [PhysicalSystem.cpp](../../src/Game/Common/Physics/PhysicalSystem.cpp) |
| `freeze_resting_objects` | bool | true | - | true, false | client and server, must match | Objects that have not moved for a while leave the simulation until something touches them; false keeps every object simulated (costs time). | [PhysicalSystem.cpp](../../src/Game/Common/Physics/PhysicalSystem.cpp) |

## `[Player]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `auto_level` | bool | true | - | true, false | client | The player's ship starts with auto-level on, and the HUD's auto-level toggle with it. | [PlayerStartStates.h](../../src/include/Common/PlayerStartStates.h) |
| `level_camera` | bool | true | - | true, false | client | The player's ship and the chase camera start with the level camera on. | [PlayerStartStates.h](../../src/include/Common/PlayerStartStates.h) |

## `[PlayerInfo]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `show_worth_in_multiplayer` | bool | true | - | true, false | client | The player information page shows the player's worth in multiplayer too. | [NNPlayerInfo.cpp](../../src/Freelancer/Client/NeuroNet/NNPlayerInfo.cpp) |
| `always_listed_factions` | text | li_p_grp | - | names separated by commas, up to 255 characters | client | Groups the reputation screen lists from the start, by nickname of at most 15 characters: the client marks them visited and tells the server, which keeps the mark in the save. | [NNPlayerInfo.cpp](../../src/Freelancer/Client/NeuroNet/NNPlayerInfo.cpp) |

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
| `formation_size_weights_sp` | int list | 0, 0, 3, 9, 6, 2, 1, 1, 1 | weight per ship count | up to 32 values, each 0 to 1000000 | server | Single player: the chance weight of a random mission ship group of each size, from 0 ships on; sizes past the list are not picked. npcranktodiff.ini gives the sizes a rank can have. | [RandomMissionGen.cpp](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp) |
| `formation_size_weights_mp` | int list | 0, 0, 2, 3, 9, 6, 4, 2, 1 | weight per ship count | up to 32 values, each 0 to 1000000 | server | Multiplayer: the chance weight of a random mission ship group of each size, from 0 ships on; sizes past the list are not picked. | [RandomMissionGen.cpp](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp) |
| `assassinate_target_distance` | float | 6000 | m | at least 500 | server | Greatest distance from the objective at which an assassination mission's target ships are placed; the least is 500 m less. | [RandomMissionGen.cpp](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp) |
| `npc_ship_class` | text | class_fighter | - | any text, up to 63 characters | server | NPC ship class (npcships.ini) of the ships random missions spawn; its ships need levels in npcranktodiff.ini. | [RandomMissionGen.cpp](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp) |
| `return_to_battle_time_sp` | float | 30 | s | at least 2 | server | Time the player has in single player to return to the combat area of a random mission before it fails. | [RandomMissionMachine.cpp](../../src/Game/Content/RandomMissions/RandomMissionMachine.cpp) |
| `return_to_battle_time_mp` | float | 45 | s | at least 2 | server | Time the players have in multiplayer to return to the combat area of a random mission before it fails. | [RandomMissionMachine.cpp](../../src/Game/Content/RandomMissions/RandomMissionMachine.cpp) |
| `wave_spawn_distance` | float | 2625 | m | at least 0 | server | Start radius of the search for a free place for every ship group of a random mission after the first. | [RandomMissionMachine.cpp](../../src/Game/Content/RandomMissions/RandomMissionMachine.cpp) |
| `npc_leash_range` | float | 2000 | m | at least 0 | server | Distance random mission NPCs stay within around their group's spawn point or the main battle; they attack ships within twice this. | [RandomMissionMachine.cpp](../../src/Game/Content/RandomMissions/RandomMissionMachine.cpp) |
| `npc_weapons_vs_fighters` | flags | GUNS | - | any of GUNS, GUIDED, UNGUIDED, TORPEDO, separated by commas, or nothing | server | Weapons random mission NPCs use against fighters; against weapons platforms, solars and anything else they use all four. | [RandomMissionMachine.cpp](../../src/Game/Content/RandomMissions/RandomMissionMachine.cpp) |
| `ship_spawn_range` | float | 2500 | m | at least 0 | server | Distance from a random mission's pre-battle or main battle at which a player makes its ships spawn. | [RandomMissionVignette.cpp](../../src/Game/Content/RandomMissions/RandomMissionVignette.cpp) |
| `solar_spawn_range` | float | 7500 | m | at least 0 | server | Distance from a random mission's main battle at which a player makes its solars spawn. | [RandomMissionVignette.cpp](../../src/Game/Content/RandomMissions/RandomMissionVignette.cpp) |
| `combat_area_radius` | float | 3500 | m | at least 0 | server | Radius of a random mission's combat area up to the main battle; from the main battle on the area is 6000 m wider. Keep it above combat_area_margin. | [RandomMissionVignette.cpp](../../src/Game/Content/RandomMissions/RandomMissionVignette.cpp) |
| `combat_area_margin` | float | 250 | m | at least 0 | server | A player leaves a random mission's combat area this far outside its radius and is back in it this far inside. | [RandomMissionVignette.cpp](../../src/Game/Content/RandomMissions/RandomMissionVignette.cpp) |
| `return_to_battle_tick` | float | 5 | s | at least 0.1 | server | Interval at which the return-to-battle countdown of a random mission updates its remaining time. | [RandomMissionVignette.cpp](../../src/Game/Content/RandomMissions/RandomMissionVignette.cpp) |

## `[Rank]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `max_level` | int | 40 | level | at least 1 | server | Highest rank a ptough_graph_pt line of [PlayerToughnessScale] gives; higher levels are lowered to it. | [ContentPlayerStateLoad.cpp](../../src/Game/Content/Core/ContentPlayerStateLoad.cpp) |
| `from_worth` | bool | true | - | true, false | server | The player's rank and the money needed for the next rank follow the player's worth; false leaves both as they are once the worth reaches the first ptough_graph_pt point. | [ContentPlayerStateLoad.cpp](../../src/Game/Content/Core/ContentPlayerStateLoad.cpp) |

## `[Repair]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `hull_cost_from_ship_price` | bool | false | - | true, false | client | Hull repair costs the ship's price (the first good whose ship is the player's ship, normally the hull) times the damage times the base's ship_repair_cost, instead of the hull hit points times the damage times ship_repair_cost. A ship without such a good keeps the hit points. In multiplayer this gives the player another hull repair price, which the client computes; servers that forbid it need their own check. | [NNRepair.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNRepair.cpp) |
| `equipment_cost_fraction` | float | 0.3 | fraction of the price | at least 0 | client | Repair cost of an item of equipment: its market price times this, times its damage (1 - health) and its count. | [NNRepair.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNRepair.cpp) |
| `list_unnamed_equipment` | bool | false | - | true, false | client | The repair list also shows damaged equipment whose archetype has no ids_name, with an empty name. | [NNRepair.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNRepair.cpp) |

## `[Reputation]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `story_factions` | text | fc_ln_grp,fc_kn_grp,fc_rn_grp,fc_n_grp,fc_or_grp,fc_f_grp,fc_q_grp,fc_ouk_grp,fc_uk_grp | - | names separated by commas, up to 511 characters | client and server | Factions the reputation screen does not list and the server never makes a player's affiliation, by group nickname. | [Reputation.cpp](../../src/Game/Common/Reputation/Reputation.cpp) |
| `affiliation_join_feeling` | float | 0.9 | feeling (-1 to 1) | -1 to 1 | client and server | Feeling towards a faction (not a story faction) above which it becomes the player's affiliation, once the player's feeling towards the current one is 0.65 or less. Keep it above 0.65. | [Vibe.cpp](../../src/Game/Common/Reputation/Vibe.cpp) |
| `friendly_threshold` | float | 0.2 | reputation | -1 to 1 | server | Reputation at or above which one faction counts as friendly to another: job board offers, encounter factions, random encounter and trade lane attack hostility. | [Cargo.cpp](../../src/Game/Content/NPCs/Cargo.cpp) |
| `hostile_threshold` | float | -0.2 | reputation | -1 to 1 | server | Reputation at or below which one faction counts as hostile to another for the same choices (between it and friendly_threshold: neutral); keep it below friendly_threshold. | [Cargo.cpp](../../src/Game/Content/NPCs/Cargo.cpp) |
| `depot_destroyed_change` | float | -0.1 | reputation | -2 to 2 | server | Reputation change with the owner (and its friends) when a player destroys a cargo pod of a destroyable depot. | [CombatReputation.cpp](../../src/Game/Content/NPCs/CombatReputation.cpp) |
| `max_reputation` | double | 0.9 | reputation | 0 to 1 | server | Highest reputation (and, negated, lowest) that kills, damage, bribes, mission rewards and empathy can take a faction standing to; a reputation that is set directly is not limited. | [FactionProps.cpp](../../src/Game/Content/NPCs/FactionProps.cpp) |

## `[Saves]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `save_costume_accessories` | bool | false | - | true, false | server | Saved characters keep the accessories of their costume and comm costume as accessory and com_accessory lines; otherwise they are lost at the next save. Older builds and the original game read these lines too. | [CharacterFile.cpp](../../src/Game/Server/CharacterFile.cpp) |
| `reuse_restart_file` | bool | true | - | true, false | server | Single player loads the existing Restart.fl at login. Off: the old Restart.fl is skipped and written anew from the new-game template at every login. | [PlayerData.cpp](../../src/Game/Server/PlayerData.cpp) |
| `restart_file_name` | text | Restart | - | a file or folder name, no path, up to 63 characters | server | Name, without .fl, of the save in each account folder that a new single player game starts from; it is never offered for deletion. A save of the old name counts as an ordinary save. | [PlayerData.cpp](../../src/Game/Server/PlayerData.cpp) |
| `encrypt_saves` | bool | true | - | true, false | server | Character files (saves, Restart.fl, multiplayer characters) are written in the FLS1 cipher. Off: they stay plain text; both forms load. | [SaveGame.cpp](../../src/Game/Server/SaveGame.cpp) |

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
| `direct_servers` | text |  | - | names separated by commas, up to 511 characters | client | Servers, as host:port separated by commas, that the multiplayer server list asks directly at every start, as the -s switch of the command line does for one server. | [Main.cpp](../../src/Freelancer/Client/Core/Main.cpp) |
| `version_filter_starts_on` | bool | false | - | true, false | client | The multiplayer server list opens the first time with its filter on servers of this client's version switched on; false starts it off. The filter dialog changes it as before. | [PageServerSelect.cpp](../../src/Freelancer/Client/Interface/Pages/PageServerSelect.cpp) |

## `[ShipDealer]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `classes_left_on_old_ship` | flags | engine, scanner, tractor, power | - | any of commodity, power, engine, shield_generator, thruster, gun, mine_dropper, countermeasure_dropper, scanner, light, tractor, attached_fx, internal_fx, repair_droid, repair_kit, shield_battery, cloaking_device, munition, mine, countermeasure, armor, separated by commas, or nothing | client | Equipment classes of the old ship that do not move over to a new ship the player buys; the rest moves to a free hardpoint of the new ship, else into its hold. | [NNDealer.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNDealer.cpp) |
| `select_ship_button` | bool | true | - | true, false | client | The ship dealer's "Select Ship" button opens the dealer with the selected ship; false makes the button do nothing (a double click on a buyable row still does). | [NNShipTrader.cpp](../../src/Freelancer/Client/NeuroNet/Economy/NNShipTrader.cpp) |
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
| `zoom_speed` | float | 3 | m per wheel notch | at least 0 | client | Distance one notch of the mouse wheel moves the camera of a ship preview (ship dealer, ship trader, inventory) towards the ship, the other way away from it; 0 leaves the wheel to the interface. | [ShipViewControl.cpp](../../src/Freelancer/Client/Interface/Controls/ShipViewControl.cpp) |
| `zoom_inverse` | bool | false | - | true, false | client | The mouse wheel zooms a ship preview the other way round. | [ShipViewControl.cpp](../../src/Freelancer/Client/Interface/Controls/ShipViewControl.cpp) |
| `zoom_min_distance` | float | 0 | m | any | client | Nearest the wheel zoom brings the camera to the ship's centre; below 0 the camera passes through the ship. | [ShipViewControl.cpp](../../src/Freelancer/Client/Interface/Controls/ShipViewControl.cpp) |
| `zoom_max_distance` | float | 100 | m | any | client | Farthest the wheel zoom moves the camera from the ship's centre. | [ShipViewControl.cpp](../../src/Freelancer/Client/Interface/Controls/ShipViewControl.cpp) |

## `[Sound]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `mute_when_inactive` | bool | true | - | true, false | client | Sound effects and music fall silent while the game window is not active. | [EngineSettings.cpp](../../src/Freelancer/Client/Core/EngineSettings.cpp) |
| `load_sound_effects` | bool | true | - | true, false | client | Sound effects, voices and interface sounds load; false leaves the game without them (streamed music stays). | [EngineSettings.cpp](../../src/Freelancer/Client/Core/EngineSettings.cpp) |
| `interface_volume_follows_sfx` | bool | true | - | true, false | client | The sound effects volume slider also sets the interface volume; off, the interface volume keeps its value from PerfOptions.ini. | [NNPreferences.cpp](../../src/Freelancer/Client/NeuroNet/NNPreferences.cpp) |
| `ambience_volume_follows_music` | bool | true | - | true, false | client | The music volume slider also sets the ambience volume; off, the ambience volume keeps its value from PerfOptions.ini. | [NNPreferences.cpp](../../src/Freelancer/Client/NeuroNet/NNPreferences.cpp) |
| `sound_elements_min` | int | 8 | sounds | 8 to 128 | client | Lowest setting of the total sound elements slider. The mixer plays at least 8 and at most 128 sounds. | [NNPreferences.cpp](../../src/Freelancer/Client/NeuroNet/NNPreferences.cpp) |
| `sound_elements_max` | int | 120 | sounds | 8 to 128 | client | Highest setting of the total sound elements slider. The mixer plays at least 8 and at most 128 sounds. | [NNPreferences.cpp](../../src/Freelancer/Client/NeuroNet/NNPreferences.cpp) |

## `[Space]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `default_draw_range` | float | 20000 | m | at least 0 | client | Draw range of a system whose ini sets no space_farclip: ships and small solars beyond it are not drawn. The far clip is this plus 1000. In multiplayer this gives the player ships and solars drawn farther away in systems without space_farclip; servers that forbid it need their own check. | [SceneObjDraw.cpp](../../src/Freelancer/Client/Space/SceneObjDraw.cpp) |
| `object_query_range` | float | 10000 | m | at least 0 | client | Radius around the camera within which ships and solars are collected for drawing each frame. In multiplayer this gives the player ships and solars drawn farther away; servers that forbid it need their own check. | [SceneObjDraw.cpp](../../src/Freelancer/Client/Space/SceneObjDraw.cpp) |
| `distant_far_plane` | float | 250000 | m | at least 1000 | client | Far plane of the passes that draw distant solars, the star sphere and asteroid bands, and of the level-of-detail pick of distant solars. The far clip still ends the ordinary object pass. In multiplayer this gives the player distant solars, the star sphere and asteroid bands drawn farther away; servers that forbid it need their own check. | [SceneObjDraw.cpp](../../src/Freelancer/Client/Space/SceneObjDraw.cpp) |
| `clamp_field_far_plane` | bool | true | - | true, false | client | Deep inside a nebula the far plane its fog gives is cut back to the system's far clip; otherwise the nebula's far plane is kept. In multiplayer this gives the player a longer view deep inside a nebula when off; servers that forbid it need their own check. | [SceneObjDraw.cpp](../../src/Freelancer/Client/Space/SceneObjDraw.cpp) |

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
| `lane_end_populate_distance` | float | 1200 | m | any | server | Distance past a trade lane's end ring of the point that is populated when a player enters the lane. | [SpacePop.cpp](../../src/Game/Content/SpaceSupport/SpacePop.cpp) |

## `[Startup]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `play_movies` | bool | false | - | true, false | client | The movies that the [Startup] movie_file lines of freelancer.ini name (the intro movies) play at start; false skips them. | [EngineInit.cpp](../../src/Freelancer/Client/Core/EngineInit.cpp) |

## `[StatusPanel]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `refresh_interval` | float | 0.1 | s | at least 0 | client | Time between two refreshes of the weapon list and the panel's states; 0 refreshes every frame. | [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp) |
| `animation_time` | float | 0.3 | s | at least 0 | client | Duration of each stage of the panel's open and close animations. | [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp) |
| `nanobot_count_max` | int | 999 | count | at least 0 | client | Highest nanobot count the panel shows; a larger count shows as this. | [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp) |
| `battery_count_max` | int | 999 | count | at least 0 | client | Highest shield battery count the panel shows; a larger count shows as this. | [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp) |
| `nanobot_button_clickable` | bool | true | - | true, false | client | A click on the nanobot icon uses nanobots (the key always does). | [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp) |
| `battery_button_clickable` | bool | true | - | true, false | client | A click on the shield battery icon uses a battery (the key always does). | [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp) |
| `show_nanobot_count` | bool | true | - | true, false | client | Shows the nanobot count. | [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp) |
| `show_battery_count` | bool | true | - | true, false | client | Shows the shield battery count. | [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp) |
| `show_nanobot_icon` | bool | true | - | true, false | client | Shows the nanobot icon. | [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp) |
| `show_battery_icon` | bool | true | - | true, false | client | Shows the shield battery icon. | [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp) |
| `special_mode_captions` | bool | true | - | true, false | client | Shows the mouse flight, turret view and rear view captions and the key hint under them (the docking and trade lane captions stay). | [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp) |
| `show_refire_delay` | bool | true | - | true, false | client | The weapon list shows the seconds until each weapon with a refire delay of 1 s or more can fire again, after its ammunition count (12--3.5); the list refreshes every refresh_interval. | [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp) |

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
| `next_mission_worth` | int list | 3500, 5200, 7000, 10000, 16000, 0, 36000, 30000, 0, 0, 0, 0, 0 | credits | 13 values, each 0 to 100000000 | server | Worth (cash and assets) the player has to gain between story missions, 13 values in story order (chapters 5, 9, 12 to 42 in steps of 3); 0 starts the next mission at once. | [Story.cpp](../../src/Game/Content/Missions/Story.cpp) |
| `ship_purchase_sets_reputation` | bool | true | - | true, false | server | Buying a ship in story chapters 15 to 22 sets the player's reputation with ship_purchase_reputation_group to ship_purchase_reputation (once); joining chapter 23 sets it regardless. | [Story.cpp](../../src/Game/Content/Missions/Story.cpp) |
| `ship_purchase_reputation_group` | text | gd_bh_grp | - | any text, up to 63 characters | server | Group nickname whose reputation ship_purchase_sets_reputation and chapter 23 set; a name that is no group sets nothing. | [Story.cpp](../../src/Game/Content/Missions/Story.cpp) |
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
| `name_typewriter` | bool | false | - | true, false | client | The target panel types the target's name and sub-target name out at 20 ms per character; false shows them whole at once. | [HUDTarget.cpp](../../src/Freelancer/Client/Space/HUD/HUDTarget.cpp) |
| `subtarget_buttons_capital_only` | bool | false | - | true, false | client | The previous and next sub-target buttons of the target panel show for capital ships only among ships; false shows them for every ship with sub-targets (fighters' weapons and equipment as well). | [HUDTarget.cpp](../../src/Freelancer/Client/Space/HUD/HUDTarget.cpp) |
| `animation_time` | float | 0.3 | s | 0.01 to 10 | client | Length of the target panel's minimize and maximize animation. | [HUDTarget.cpp](../../src/Freelancer/Client/Space/HUD/HUDTarget.cpp) |
| `subtarget_flash_duration` | float | 0.6 | s | 0.01 to 10 | client | Length of the shrinking red bracket round a newly selected sub-target in the target panel's view. | [HUDTarget.cpp](../../src/Freelancer/Client/Space/HUD/HUDTarget.cpp) |
| `always_show_wireframe` | bool | false | - | true, false | client | The expanded target panel draws the target's wireframe behind the contact list and formation list too; the target view button is hidden and a double click on a contact no longer switches to it. | [HUDTarget.cpp](../../src/Freelancer/Client/Space/HUD/HUDTarget.cpp) |
| `switch_to_target_toggles_top_down` | bool | false | - | true, false | client | The switch-to-target key and button flip the target view between the view from behind and the top-down view while the expanded panel shows the target (with always_show_wireframe: whatever it shows). The view starts as the TARGET WINDOW LOCK option of freelancer.ini [Developer] sets it. | [HUDTarget.cpp](../../src/Freelancer/Client/Space/HUD/HUDTarget.cpp) |
| `catch_mouse` | bool | true | - | true, false | client | The expanded target panel catches the mouse over its view; false lets clicks there through to the flight view and stops sub-target picking in the panel. | [HUDTargetBase.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetBase.cpp) |
| `zero_health_part_colour` | enum | flashing | - | one of flashing, blue, amber, chrome | client | Colour of a piece of equipment at zero health (destroyed or with hit_pts = 0) in the target view: flashing (the damage colour), blue (the undamaged colour), amber or chrome (the HUD colour). | [HUDTargetBase.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetBase.cpp) |

## `[Tooltip]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `background_colour` | colour | 67, 97, 112, 255 | - | r, g, b, a or r, g, b, each 0 to 255 | client | Background colour of the tool tips of the menus and the HUD. | [NNToolTipControl.cpp](../../src/Freelancer/Client/Interface/Controls/NNToolTipControl.cpp) |
| `text_colour` | colour | 185, 247, 255 | - | r, g, b, each 0 to 255 | client | Text colour of the tool tips of the menus and the HUD. | [NNToolTipControl.cpp](../../src/Freelancer/Client/Interface/Controls/NNToolTipControl.cpp) |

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
| `exit_ramp_factor` | double | 0.4 | factor | 0 to 1 | client and server | Shapes the slow-down after the exit ring: per second the speed falls by the speed at the exit minus this times the end speed (parts of the travel speed). 1 or less keeps the fall positive, so the slow-down always ends. | [LaneAction.cpp](../../src/Game/Common/Objects/LaneAction.cpp) |

## `[TradeLaneAttack]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `attacker_distance` | int | 1400 | m | at least 0 | server | Distance from the disrupted trade lane ring along its axis (the side follows the player's travel direction) at which the lane attackers appear. | [SystemInfoTradeLanes.cpp](../../src/Game/Content/Universe/SystemInfoTradeLanes.cpp) |

## `[TurretView]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `camera_pitch_max` | float | 60 | degrees | 0 to 90 | client | Highest pitch the turret camera turns up to. | [TurretCamera.cpp](../../src/Freelancer/Client/Space/Cameras/TurretCamera.cpp) |
| `camera_pitch_min` | float | -60 | degrees | -90 to 0 | client | Lowest pitch the turret camera turns down to. | [TurretCamera.cpp](../../src/Freelancer/Client/Space/Cameras/TurretCamera.cpp) |
| `wheel_zoom` | bool | false | - | true, false | client | In the turret view the mouse wheel moves the camera nearer to the ship (wheel down) or farther away (wheel up) in place of the throttle: by a factor of 1.5 a notch up to 5000 m, by 1.1 beyond; with Shift by 10000 m, Ctrl 1000 m, Alt 100 m, Shift+Ctrl 10 m, Ctrl+Alt 1 m. The distance returns to the camera file's tether when the view closes. In multiplayer this gives the player a view of the surroundings from far away; servers that forbid it need their own check. | [TurretCamera.cpp](../../src/Freelancer/Client/Space/Cameras/TurretCamera.cpp) |
| `wheel_zoom_max_distance` | float | 200000 | m | at least 0 | client | Farthest the wheel_zoom moves the turret camera behind the ship. | [TurretCamera.cpp](../../src/Freelancer/Client/Space/Cameras/TurretCamera.cpp) |
| `wheel_zoom_inverse` | bool | false | - | true, false | client | Reverses the wheel_zoom directions: wheel up moves the camera nearer. | [TurretCamera.cpp](../../src/Freelancer/Client/Space/Cameras/TurretCamera.cpp) |
| `steering_keys_turn_camera` | bool | true | - | true, false | client | In the turret view the steering keys turn the camera; otherwise they steer the ship. | [HUD_Status.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Status.cpp) |
| `mouse_flies_ship` | bool | false | - | true, false | client | In the turret view mouse flight steers the ship and the mouse no longer turns the turret camera; otherwise the mouse turns the camera. | [PlayerBehavior.cpp](../../src/Freelancer/Client/Space/PlayerBehavior.cpp) |
| `suspend_auto_level` | bool | false | - | true, false | client | Auto level is off while the turret view is up, so the ship does not roll back level under the turning camera; leaving the view restores the player's auto level setting. | [SpaceApp.cpp](../../src/Freelancer/Client/Space/SpaceApp.cpp) |

## `[Visibility]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `npc_view_distance` | float | 2500 | m | at least 0 | server | Distance within which a multiplayer client sees an object no player owns (NPC ships, solars, loot). | [Observer.cpp](../../src/Game/Server/Space/Observer.cpp) |
| `player_view_distance` | float | 5000 | m | at least 0 | server | Distance within which a multiplayer client sees the objects of another player. | [Observer.cpp](../../src/Game/Server/Space/Observer.cpp) |
| `group_view_distance` | float | 10000 | m | at least 0 | server | Distance within which a multiplayer client sees the objects of a group mate; beyond it player_view_distance applies. | [Observer.cpp](../../src/Game/Server/Space/Observer.cpp) |
| `object_events_in_view_only` | bool | true | - | true, false | server | A multiplayer client hears of events (damage, comms, explosions, jumps, group changes) only for objects within its view distances. Off: every event of the system reaches every player in it, also for objects the client was never sent; network traffic grows with the system's population. | [Observer.cpp](../../src/Game/Server/Space/Observer.cpp) |

## `[Wander]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `min_waypoint_distance` | float | 1500 | m | at least 0 | server | Nearest distance of the next point a wandering NPC flies to. When no point is free the guide halves both distances while this one is above 100 m. | [Guides.cpp](../../src/Game/Content/Guides/Guides.cpp) |
| `max_waypoint_distance` | float | 3000 | m | at least 0 | server | Farthest distance of the next point a wandering NPC flies to; keep it above min_waypoint_distance. | [Guides.cpp](../../src/Game/Content/Guides/Guides.cpp) |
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
