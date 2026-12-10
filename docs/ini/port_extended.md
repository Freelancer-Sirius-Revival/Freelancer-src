# port_extended.ini

`port_extended.ini` holds values that the original game keeps in its code: distances, speeds, times and limits that modders change by patching the binaries. Only the port reads it. `freelancer.ini` names it in `[Data]` like the other data files, `port_extended = port_extended.ini`, relative to the data folder; without that line or without a key every value is the original one.

*File location:* any path relative to the data folder, as `freelancer.ini` names it. The template [bin/port_extended.ini](../../bin/port_extended.ini) lists every key at its default, commented out.

Values are plain numbers in the unit given below; `bool` takes `true` or `false`. A value outside its range, of the wrong type, or under an unknown section or key is logged once through FDUMP as an error (file, section, key, value and what is allowed) and the default stays. A key given twice takes the last line. *Read by* names the side that uses the value; *must match* means client and server each read their own file and have to hold the same value for the game to stay in step. The client reads the file at start-up; Server.dll and Content.dll take the values when they load.

This page, the template and `src/Game/Common/Core/PortExtendedNames.inc` are written by `tools/port_extended/generate.py` from the key tables in the code ([PortExtended.h](../../src/include/Common/PortExtended.h)).

## `[Chat]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `history_lines` | int | 32 | messages | 1 to 1024 | client | Number of chat messages the chat history keeps; a new message replaces the oldest. Every entry is allocated at start-up, and the store needs at least one. | [ChatInit.cpp](../../src/Freelancer/Client/NeuroNet/Chat/ChatInit.cpp) |

## `[Comm]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `broadcast_distance` | float | 10000 | m | at least 0 | server | Distance from the sender within which players hear a broadcast comm. | [StarSystemEvents.cpp](../../src/Game/Server/Space/StarSystemEvents.cpp) |

## `[Damage]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `weapons_offline_recovery_time` | double | 60 | s | at least 0 | server | Time after its last damage that a hull at zero health or a disabled launcher of an object with its weapons offline is repaired to full. | [SrvEqObj.cpp](../../src/Game/Server/Space/SrvEqObj.cpp) |

## `[Docking]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `max_request_distance` | float | 10000 | m | at least 0 | client | Distance to the dock object beyond which a player's dock request fails at once with the 'dock too far' voice. | [DockBehavior.cpp](../../src/Game/Common/AI/Behaviors/DockBehavior.cpp) |

## `[Economy]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `ship_resale_fraction` | float | 0.8 | fraction of the price | at least 0 | client and server, must match | Part of a ship's price the dealer pays for it, scaled by the ship's condition. | [ResaleFractions.h](../../src/include/Common/ResaleFractions.h) |
| `used_equipment_resale_fraction` | float | 0.3 | fraction of the price | at least 0 | client and server, must match | Part of the market price a used item of equipment (not a commodity, not stackable) sells for, scaled by its health. | [ResaleFractions.h](../../src/include/Common/ResaleFractions.h) |

## `[Hud]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `offscreen_arrow_fade_distance` | float | 1500 | m | at least 0 | client | Distance beyond which the off-screen arrow of a contact that is neither the target nor loot fades out, by 0.001 per metre. | [HUDTargetableObjectsOffScreen.cpp](../../src/Freelancer/Client/Space/HUD/HUDTargetableObjectsOffScreen.cpp) |
| `default_radar_range` | float | 2500 | m | at least 0 | client | Radar range of a ship without a scanner. A scanner whose range is below it limits the contact list, the cursor and the pick to its range; a scanner at or above it does not. | [HUD_ContactList.cpp](../../src/Freelancer/Client/Space/HUD/HUD_ContactList.cpp) |

## `[Mouse]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `cursor_speed` | double | 0.00125 | surface widths per count | at least 0 | client | Cursor movement per mouse count as a fraction of the screen width, multiplied by the mouse speed option (0.00125 moves 1 pixel per count at 800 pixels). | [Mouse.cpp](../../src/Freelancer/Client/Common/Mouse.cpp) |

## `[RandomMission]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `return_to_battle_time_sp` | float | 30 | s | at least 2 | server | Time the player has in single player to return to the combat area of a random mission before it fails. | [RandomMissionMachine.cpp](../../src/Game/Content/RandomMissions/RandomMissionMachine.cpp) |
| `return_to_battle_time_mp` | float | 45 | s | at least 2 | server | Time the players have in multiplayer to return to the combat area of a random mission before it fails. | [RandomMissionMachine.cpp](../../src/Game/Content/RandomMissions/RandomMissionMachine.cpp) |

## `[Server]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `max_distance_from_origin` | double | 750000 | m | at least 0 | server | Distance from the system origin beyond which the server destroys a player ship in multiplayer. | [PlayerData.cpp](../../src/Game/Server/PlayerData.cpp) |

## `[Trade]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `max_distance` | float | 1500 | m | at least 0 | client | Distance to another player's ship within which the trade button is enabled; beyond it a trade request or an open trade is withdrawn. | [HUDTarget.cpp](../../src/Freelancer/Client/Space/HUD/HUDTarget.cpp) |

## `[TradeLane]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `travel_speed` | float | 2500 | m/s | at least 1 | client and server | Speed of a ship in a trade lane once it has spun up. | [LaneAction.cpp](../../src/Game/Common/Objects/LaneAction.cpp) |
| `spin_up_rate` | double | 0.125 | 1/s | at least 0.001 | client and server | Part of the travel speed a ship gains per second after it entered the lane. | [LaneAction.cpp](../../src/Game/Common/Objects/LaneAction.cpp) |
| `last_leg_end_speed` | float | 400 | m/s | at least 0 | client and server | Speed a ship slows to over the last leg before the exit ring. | [LaneAction.cpp](../../src/Game/Common/Objects/LaneAction.cpp) |

## `[Visibility]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `npc_view_distance` | float | 2500 | m | at least 0 | server | Distance within which a multiplayer client sees an object no player owns (NPC ships, solars, loot). | [Observer.cpp](../../src/Game/Server/Space/Observer.cpp) |
| `player_view_distance` | float | 5000 | m | at least 0 | server | Distance within which a multiplayer client sees the objects of another player. | [Observer.cpp](../../src/Game/Server/Space/Observer.cpp) |
| `group_view_distance` | float | 10000 | m | at least 0 | server | Distance within which a multiplayer client sees the objects of a group mate; beyond it player_view_distance applies. | [Observer.cpp](../../src/Game/Server/Space/Observer.cpp) |

## `[Wander]`

| Key | Type | Default | Unit | Range | Read by | Description | Declared in |
|---|---|---|---|---|---|---|---|
| `min_waypoint_distance` | float | 1500 | m | at least 0 | server | Nearest distance of the next point a wandering NPC flies to. When no point is free the guide halves both distances while this one is above 100 m. | [Guides.cpp](../../src/Game/Content/Guides/Guides.cpp) |
| `max_waypoint_distance` | float | 3000 | m | at least 0 | server | Farthest distance of the next point a wandering NPC flies to; keep it above min_waypoint_distance. | [Guides.cpp](../../src/Game/Content/Guides/Guides.cpp) |
