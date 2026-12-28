# Network input hardening

This page lists the packets that the server and the client refuse, and the limits that packets
set for a mod or a plugin. [Server security and anti-cheat](security.md) describes the settings,
the checks of player reports and the log lines for server operators.

Every length and count is checked against the bytes received, and every ID is resolved before it
is used. The packets of the unmodified game pass every check, so original clients and servers
work with the decomp.

## What happens to a refused packet

| Where | Result |
|---|---|
| Packet decoder of the server (`RemoteClient.dll`) | The client is disconnected, and its queued messages are dropped. |
| Packet decoder of the client (`remoteserver.dll`) | The packet and the rest of the received block are dropped. |
| Game code of server or client | The request is ignored without an answer, unless a table below says otherwise. |

Single player passes packets in memory (`rpclocal.dll`), so only the checks in the game code run.

A client that lacks an archetype, base, system or script named by the server leaves out the
affected object, item or action. The session ends only in the cases listed under
[freelancer.exe](#freelancerexe).

## Limits for mods

| Data | Limit | Above the limit |
|---|---|---|
| Accessories of a costume | 8 | The packet is refused (CREATESHIP, CREATESOLAR, CHARACTERINFO, SENDCOMM, LOADHINT). For a character in a room (GFUPDATECHAR) the first 8 are used. |
| Text IDs of one comm (SENDCOMM) | 16 | The packet is refused. |
| Nested texts in a formatted text (`FmtStr`) | 16 levels; the game uses one | The packet is refused or the text is empty; see [Common.dll](#commondll). |
| Texts and scripts of a script behaviour (GFSCRIPTBEHAVIOR) | 32 each | The first 32 are used. |
| Hardpoint name | 255 characters | The packet is refused. |
| All hardpoint names of the game data and of received packets | 1.5 MB until the program ends, each different name counted once | New names become empty; see below. |
| Weapon group text (SET_WEAPON_GROUP) | Lines `wg = <number>, <hardpoint>` of at most 494 characters without control characters, then one empty line | The server keeps the old groups. The client leaves out a name whose line is too long. |
| Script file name of a space script (REQUESTSPACESCRIPT) | 259 characters | The packet is refused. |
| Mission log entry (SET_MISSION_LOG) | 4,095 characters as formatted text | The server ignores the whole log. |
| Character name | 23 characters | The client cuts the name (CHARACTERINFO). |

Mods use their own hardpoint names, so unknown names are accepted. Common.dll keeps every name
until the program ends. When the pool is full, it logs `StringCache overflow! (1536 KB)`. The
first time it also logs how many bytes came from the game data and from clients, with the three
clients that sent the most. A plugin that adds names for a client calls the Common.dll export
`StringCacheSetSource`, so that they are counted for this client.

Script file names in GFSCRIPTBEHAVIOR, GFUPDATEAMBIENTSCRIPT and GFUPDATECHAR must stay inside the
data folder. The client refuses a name that starts with `\`, `/` or `..`, contains `:`, or leaves
its start folder through `..`. It logs an error, and the script counts as ended.

The size of a whole packet is limited by
[`[Network]`](ini/decomp_extended.md#network): the sender leaves out a larger packet.

## Packets refused by a decoder

The decoders are in `src/Network/RemoteCommon` and serve both directions. Besides the conditions of
the table, they refuse every packet with a field, text or list longer than the received bytes.

| Packet | Refused when |
|---|---|
| CREATESHIP, CREATESOLAR | More than 8 accessories, a bad hardpoint name, or a display name with a length byte of 0x80 or more. |
| CHARACTERINFO | More than 8 accessories, a bad hardpoint name, or a character name of 512 bytes or more. |
| SETEQUIPMENT, SETCARGO, SETADDITEM, REMOTEOBJECTCARGOUPDATE, REQEQUIPMENT, REQCARGO, REQADDITEM, REQMODIFYITEM | A bad hardpoint name. |
| SENDCOMM | More than 8 accessories, more than 16 text IDs, or a negative count. |
| SETGROUPFEELINGS | A name of more than 16 bytes. |
| PLAYERLIST | A name without a terminator. An entry without a name is left out. |
| REQUESTSPACESCRIPT | A name of more than 260 bytes or without a terminator. |
| POP_UP_DIALOG, CREATESHIP, CREATESOLAR, REPLACEMISSIONOBJECTIVE, SETMISSIONOBJECTIVES, SET_MISSION_MESSAGE | A formatted text that is longer than its block or nested more than 16 levels deep. |
| LOADHINT | Not a costume hint, longer than a costume, or more than 8 accessories. |

A hardpoint name is bad when it has more than 256 bytes or no terminator. The last two rows are
checks of the receivers in `src/Network/RemoteServer`: the client drops only this packet and reads
the rest of the block.

## Server receive loop and client connections

`CRemoteClientProxy::OnReceive` disconnects a client that sends

- a packet type that only a server sends (`FLPACKET_SERVER_*`),
- a packet type that no client sends: GFREQUESTSHIPINFO, DBGCREATESHIP, DBGLOADSYSTEM,
  DBGDESTROYOBJECT, DBGCONSOLE, DBGFREESYSTEM, DBGRELOCATE_SHIP or TRADERESPONSE,
- a packet other than LOGIN before the server has accepted the login,
- an unknown packet type, a single left-over byte, or a packet that the decoder refuses,
- more messages than the [limit](security.md#pending-connections-and-login-timeouts), on average over
  10 seconds.

The server's log then has a line with the client, the packet type and the reason
([Log contents and locations](security.md#log-contents-and-locations)).

After a disconnect through `IClient::DisconnectClient` the server reads nothing more from this
client. After `ForceClientLogout`, or `PushToClient` without a packet, it still reads the messages
that are already queued. The client ID is free again when DirectPlay has removed the player, so a
new client never gets the packets of the old one (GA-202 in
[retail_bugs_fixed.md](retail_bugs_fixed.md)).

## Common.dll

| Data | Refused when | Result |
|---|---|---|
| Chat text on the client (CHATMSG) | A record is longer than the text, or a text record has no terminator. | The message is not shown; the log has "Failed to decode a chat message!". |
| Cargo list (REMOTEOBJECTCARGOUPDATE, end of a trade) | An item has an unknown archetype. | This item is left out. |
| Text of the mission computer, a mission offer, a news item or a script behaviour | The text is longer than the bytes left, or nested more than 16 levels deep. | The text is empty. |

## Server.dll and Content.dll

A refused request is ignored, unless the last column says otherwise.

| Packet | Refused when | Result |
|---|---|---|
| FIREWEAPON, ACTIVATEEQUIP, ACTIVATECRUISE, ACTIVATETHRUSTERS, SETTARGET, TRACTOROBJECTS, JETTISONCARGO, REQUEST_USE_ITEM, REQUEST_EVENT, REQUEST_CANCEL, SETMANEUVER, CARGOSCAN, SYSTEM_SWITCH_OUT_COMPLETE, GOTRADELANE, STOPTRADELANE | The ship in the packet is not the sender's ship. For SETMANEUVER this is the ship that asks, for CARGOSCAN the ship that scans. | |
| FIREWEAPON | An item is no gun, mine dropper or countermeasure dropper. | The other items fire. |
| ACTIVATECRUISE, ACTIVATETHRUSTERS | The ship has no engine. | |
| GOTRADELANE | One of the two IDs is no trade lane ring in the ship's system. | |
| MINEASTEROID | The system is unknown. | |
| MUNCOLLISION | The archetype is not a munition. | |
| HAIL | The system is unknown to Content.dll. | |
| LAUNCH | The ship archetype of the player is unknown. | |
| REQSHIPARCH | The ID is no ship. | |
| REQADDITEM | The count is 0 or below, or the player would have more units than an int can count. | |
| REQREMOVEITEM | It follows the announcement of a sale (GFGOODSELL) and differs from it ([cash](security.md#cash), multiplayer). | The sale is not paid, and the client gets its equipment list. |
| REQMODIFYITEM, REQEQUIPMENT | A count is negative. | The equipment stays. |
| ENTERBASE | No character is selected (multiplayer), or the base is unknown. | |
| ENTERLOCATION | The room is not on the player's base (multiplayer). | |
| MISSIONRESPONSE | The player is not on a base. | |
| GFSELECTOBJECT, MISSIONRESPONSE | The server shows the bar character only to another player. | |
| CREATENEWCHAR | The session is not logged in. | |
| PLAYER_TRADE, end of a request | The ID is not the sender's, and its player has no open request to the sender. | |
| PLAYER_TRADE, accept | One side has no ship archetype or no ship in space, or its cargo has no item with the offered count. | The trade ends for both, and nothing is exchanged. |
| CHATMSG | The text is not made of whole records, each with its terminator, or a group command has the wrong size. | The message is not relayed. |
| SET_WEAPON_GROUP | The text does not have the form given in [limits](#limits-for-mods). It is written into the save file, so another text could add keys there. | The old groups stay. |
| SET_MISSION_LOG | An entry is longer than the bytes left, nested too deep or too long as text, or has a nav marker in multiplayer. | The whole log is ignored. |
| SET_VISITED_STATE | The count is negative or larger than the data. | |
| REQUEST_BEST_PATH, SET_INTERFACE_STATE | The data is shorter than 52 bytes or 4 bytes. | |

The server does not check who owns the other objects in the ship commands of the first row, such as
the target, the loot or the scanned ship.

## Multiplayer report validation

In multiplayer the server also checks what a client reports about its ship: collisions, hits, mined
asteroids, position, landing, base entry, launch, trades, hull health and cash. [Player reports](security.md#player-reports)
lists the reasons for a rejection, [Cash](security.md#cash) the amounts and
[Settings](security.md#settings) the limits. A rejected report is ignored and logged. The checks
are in `src/Game/Server/AntiCheat.cpp`; the following conditions are not on that page.

| Report | Condition |
|---|---|
| SPOBJUPDATE | The squared length of the orientation must be between 0.81 and 1.21. Speed and steps are not measured in a trade lane, on the way through a jump gate or hole and for ten seconds after a launch, a lane, a jump or a landing. After the server has moved the ship, positions far from the new place are ignored for up to ten seconds, or as long as the ship is in the tunnel. |
| MINEASTEROID | A lootable zone within `mining_report_distance` of the asteroid must drop this container and commodity. The quantity must be between the minimum of the zone and twice its maximum less the minimum. For ten seconds after a change of system or base, a report for the previous system is accepted without the test of the distance to the ship. |
| SPMUNITIONCOLLISION | A launcher counts as present when the ship had it at any time since its launch. |
| ENTERBASE | Checked only while the player is on no base. |
| LAUNCHCOMPLETE, JUMPINCOMPLETE | The report counts only for the sender's own ship and only while its launch from an object or its arrival through a jump gate or hole lasts, at most 120 seconds. A jump does not extend the time of a report that is still missing. The object left and the system are those of the server. The way out through a gate has no limit, because the client reports its end only after it has loaded the other system. |
| ADDTRADEEQUIP | The server finds the item by its ID and archetype, else by its archetype, and offers it with its own ID and health. If another gun of the same type has taken its place at the end, the trade fails. |
| DOCK | The mount point of the ship must be inside the docking sphere of its port. A mooring point is no landing port. |

## freelancer.exe

The session ends in these cases:

- **Character selection:** the base, the system or the ship archetype of the character is unknown.
  Multiplayer returns to the server list. Single player shows a warning and quits.
- **Space entry:** the archetype of the player's ship is unknown. Multiplayer disconnects and single
  player quits.
- **LAUNCH of the player's ship from an unknown object:** the game stops with a message that names
  the object.
- **LAUNCH of the player's ship from an object that is not a solar:** the packet is ignored, so the
  space entry waits for the launch until its time runs out. Multiplayer then disconnects and single
  player quits.
- **SYSTEM_SWITCH_OUT of the player's ship through an unknown solar:** the game stops with a message
  that names the solar. When the ID names a system instead, the jump starts at once; a server plugin
  uses this to move a player.

All other refused packets are ignored, unless the last column says otherwise.

| Packet | Refused when | Result |
|---|---|---|
| CREATESHIP, CREATESOLAR, CREATEMINE, CREATECOUNTER, CREATEGUIDED | The archetype is unknown, or is no mine, countermeasure or guided munition. | The object is not created. The launcher still shows its effect. |
| CREATESHIP, CREATESOLAR | The loadout is unknown. | The object has only the equipment listed in the packet. |
| CREATELOOT | The container or the contents are unknown. | This item is not created. |
| SETSHIPARCH | The archetype is unknown. | An error is logged; the player keeps the old ship. |
| Ship and equipment of a docked player | The archetype is unknown. | The ship or item is not shown. |
| LAUNCH, SYSTEM_SWITCH_IN, REQUEST_RETURNED | The object is no ship. | |
| SYSTEM_SWITCH_OUT of another ship | The solar is unknown. | An error is logged. |
| LAND | The object is no ship, the dock is no solar, or the base is unknown. | The player stays in space. |
| BURNFUSE | The object is no ship or solar. | |
| DAMAGEOBJECT, USE_ITEM, OBJECTCARGOUPDATE, ITEMTRACTORED | The object has the wrong type. | Its cargo, loot or player record is not changed. |
| FIREWEAPON, TRACTOROBJECTS, ITEMTRACTORED, CREATEMINE, CREATECOUNTER, CREATEGUIDED | The equipment ID names no launcher or no tractor. | This item has no effect. |
| FORMATION_UPDATE | The leader is no ship or solar. | The ship has no leader. |
| GOTRADELANE, STOPTRADELANE, ACTIVATEOBJECT | A ring has no trade lane equipment, or no longer exists. | The command or its effect is left out. A ship that is in the lane leaves it there. |
| ADDTRADEEQUIP | The archetype of the item is unknown. | The trade is cancelled, so that a player cannot accept an offer with an item that is not shown. |
| SETSTARTROOM, GFUPDATECHAR, GFSCRIPTBEHAVIOR, GFUPDATEAMBIENTSCRIPT, GFUPDATEMISSIONCOMPUTER, GFUPDATENEWSBROADCAST | The base or room is unknown. | |
| SET_VISITED_STATE, REQUEST_BEST_PATH, REQUEST_PLAYER_STATS, SET_INTERFACE_STATE, REQUEST_RANK_LEVEL | The data is shorter than its counts say. | |
| SET_MISSION_LOG | One entry is longer than the bytes left, or nested too deep. | The mission log is empty. |
| REPLACEMISSIONOBJECTIVE, SETMISSIONOBJECTIVESTATE | The mission or the objective does not exist. | |

A server that answers the search in the local network without a session name is not listed.

## List server library and server list

The connection and its status stay as they are when `gundll.dll` or `CLoginMgr::Read` refuses
something. [List server protocol](re/list_server_protocol.md) describes the messages.

| Data | Refused when | Result |
|---|---|---|
| Row of a server list page (PageRes) | It has fewer than six columns, one of columns 1 to 5 is empty, the address has more than 131 characters, or the game options have more than 1,023 characters. | The server is not listed. |
| Transport record | It has no length, or is longer than the message. | The rest of the message is dropped. |
| XML text | An end tag is malformed. | The message is dropped. |
| Property of a server (HostData) | Its value has 128 characters or more. | The message is dropped; the old value stays. |
