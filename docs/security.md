# Server security and anti-cheat

This page documents, for server operators and contributors, the checks FLServer applies to
network packets, player reports, transactions and connections that never log in. The
[packet reference](network_hardening.md) lists the packets that are refused.
[Log contents and locations](#log-contents-and-locations) lists the log lines.

## Scope

The original server accepts many gameplay events and transaction amounts as the client reports
them. The decomp rejects malformed packets and commands for another player's ship. It also
calculates transaction amounts when it has enough information.

The decomp's checks log suspicious reports with the character name and account ID. They
do not kick or ban players. Administrators can review the log and kick or ban a player with FLServer's
Accounts dialog or the admin commands of [FLHook](../plugins/flhook/README.md), which FLServer loads by default. The [original cheat detector](#original-cheat-detector)
disconnects players who fail a check when the server saves their character.

A client that sends too many messages is [disconnected](#pending-connections-and-login-timeouts).
The packet format is unchanged, so the original client can connect. Report checks, server-side transaction calculations and
connection limits apply only in multiplayer.

## Packet validation

The decomp checks lengths, counts, strings and IDs before it uses them.

| Where | Invalid input | Response |
|---|---|---|
| Server decoder | Malformed packet | The server disconnects the sender and drops its queued messages. |
| Server decoder | A server-only packet, one of eight unused client packet types or any packet other than LOGIN before login succeeds | The server disconnects the sender. |
| Server, game code | Unknown object ID or invalid request | The server ignores the request. |
| Server, game code | A command for another player's ship | The server ignores the command ([list of commands](network_hardening.md#serverdll-and-contentdll)). |
| Client decoder | Malformed packet or client-only packet | The client drops the packet and the rest of the received block. |
| Client, game code | Missing data such as an archetype, base or script | The client leaves out the affected item or action. In [five cases](network_hardening.md#freelancerexe), such as a launch from an object that the client does not have, the session ends. |

Single player passes packets in memory, so only the checks in the game code run there. Unmodified
game data passes these checks.

## Player reports

The client simulates the player's ship and reports events such as collisions, hits and landings.
The original server accepts most of these reports without a check. The decomp checks them in
`src/Game/Server/AntiCheat.cpp` and classifies discrepancies by how certain the server can be.

| Category | Meaning | Server response |
|---|---|---|
| Impossible | A report the stock client cannot send: it contradicts known IDs, ownership, equipment, system data or loot tables, or contains an invalid number. | Rejects and logs the report, or logs it and uses the server's own value. A rejected report changes nothing on the server. |
| Measured | A rate, speed or distance exceeds the calculated limit plus a tolerance ([Settings](#settings)). | Accepts the report and logs it if `log_measured` is enabled. |
| Observed | The report could be legitimate, or the server calculated a different transaction amount. | Logs the discrepancy and accepts the report or substitutes the calculated amount. |

The second column gives the check name of the [log line](#log-contents-and-locations). The
[packet reference](network_hardening.md#multiplayer-report-validation) gives further conditions for
some reports.

| Report | Check names | Reasons for rejection | Measurements and observations |
|---|---|---|---|
| Collision damage | `obj_collision` | The sender does not own the damaged object, or the damage is negative or non-finite. | |
| Badlands asteroid collision | `badlands_collision` | The sender does not own the destroyed object. | |
| Projectile hit | `munition_hit`, `munition_source`, `hit_rate`, `hit_range`, `hit_position` | The sender owns neither the attacking ship nor the target, or the sender's ship lacks a compatible launcher. | The server compares hit rate over ten seconds with firing rate. It checks range to the target's collision sphere and measures the impact from its centre. It logs missing launchers on other attackers as observed. |
| Mined asteroid | `mining`, `mining_rate` | The player is docked or in another system, the position is invalid or beyond `mining_report_distance`, or nearby zones cannot supply the reported loot or quantity. | The server compares reports over ten seconds with the ship's firing rate. |
| Ship position | `obj_update`, `speed`, `teleport` | The sender does not own the ship or reports an invalid position, time or orientation. | The server compares average speed over two seconds and movement between reports with cruise speed. |
| Landing | `dock` | The ship is not in a docking queue inside the assigned port's docking sphere. The server lands the ship at that port's base and ignores the base ID in the report. Missions can still force a landing. | |
| Hail | `hail` | The hailing ship is not the sender's ship. | |
| End of a launch or jump | `launch_complete`, `jump_in_complete` | The object is not in the sender's system. The server uses only the first report about the sender's own ship. The original client also reports the other ships that it sees; the server ignores these reports without a log line. After 120 seconds without a report the server ends the launch or arrival and its invincibility itself. The way out through a jump gate or hole has no time limit: until the client reports the switch of the system, the ship stays invincible, and the other players do not see it. | |
| Entering a base | `base_enter` | The player's ship is in space. After a landing or a character selection the server enters the base that it knows and ignores the base ID in the report. After a base exit without a launch, the player can return to the same base or enter one to which a script behavior of the server leads. | |
| Launch | `launch` | The player has not left the base. Unless it refuses the launch, the server leaves the base itself and then launches the ship, so base transactions are not possible in space. | |
| Invincibility during a camera scene | `invincibility` | The server has not started a camera scene on this client since the character selection. | |
| End of a comm | `comm_complete` | | Neither ship of the comm is the sender's ship (observed). |
| Hull health | `repair` | | Hull health increased without a cash request in the preceding five seconds (observed). |
| Player trade | `trade_item`, `trade_health`, `trade_distance` | The count of an item that the sender offers or takes back is 0 or negative. The trade fails when the sender does not have an offered item, or it is mounted or a mission item. | Both players see the health of the item in the sender's hold. The server logs a higher reported health (observed). The server compares the distance between ships at the end of the trade with 1,500 m (measured). |
| Transactions at a base | `cash_buy`, `cash_sale`, `cash_no_sale`, `set_cash`, `buy_reputation`, `buy_unannounced`, `mount` | See [cash](#cash), [required reputation](#required-reputation) and [mounted equipment](#mounted-equipment). | |

The original client uses the server's docking queue in multiplayer and sends a landing report
only in single player, so the landing check does not affect it.

An administrator account can move its ship with the chat command `/teleport` ([Nav map
teleport](architecture/dormant-features.md#nav-map-teleport-nav_map_teleport)). After such a move, and
after a jump to another system, the server ignores position reports far from the destination for up to
ten seconds, or as long as the ship is in the jump tunnel. It accepts the first report near the
destination without a `teleport` line. Other accounts get a refusal line, and their ship stays.

For ten seconds after a death, landing or jump, the server accepts delayed reports from
before the event or ignores them without a log line. Counters reset at login and character selection.

## Cash

The original server accepts the client's prices for purchases, sales and repairs at a base.
The decomp calculates or limits the amount where possible. After each change the client
displays the balance returned by the server.

| Transaction | How the server calculates the amount |
|---|---|
| Goods other than ships and hulls | At a fixed-price base, multiply the local price by the quantity for goods priced up to 9,999,999 credits. For goods without ammunition, correct and log discrepancies (`cash_buy`, observed). |
| Items sold with ammunition | Charge for the item at purchase. Charge for the ammunition when it is added, at its price times the quantity added, up to the quantity purchased, if its purchase follows within two seconds of the cash request. A purchase that stops before the ammunition arrives (base exit, disconnect, another request) has paid for the item only, and later ammunition is a separate purchase. |
| Sale | Wait for the sale announcement and until the item leaves the inventory. For stackable goods, pay the base price times the quantity, but not for more units than the player has. For other items, cap the requested payment at the higher of the full price and the used price at full health. Log discrepancies (`cash_sale`, observed). Refuse the sale when the base, good or quantity differs from the announcement (`cash_sale`, impossible) or the player does not have the item (`cash_sale`, observed): pay nothing, remove nothing and send the client its equipment list. |
| Incomplete sale | Cancel the payment and log `cash_no_sale` (observed) if another request arrives first, the player leaves the base or the connection closes. |
| Ship purchase | Accept a new balance only immediately after a ship package purchase at the current base. Cap it at the old balance plus the full local value of the old hull, inventory and package equipment. Resale fractions below 1 count as 1, and at a base with a price variance v the prices count 1 + \|v\| times, the highest price the client can draw there. Log a reduction as `set_cash` (observed) and reject other balance changes as `set_cash` (impossible). |
| Mission rewards, bribes, player trades | The server's amount, as in the original. |

### Amounts the client still controls

- The client calculates repair prices. The server logs unexplained increases in hull health (`repair`).
- The client supplies prices at bases with variable prices and for goods above 9,999,999 credits.
  All unmodified bases use fixed prices.
- The client sets resale prices for non-stackable items and the balance after buying a ship,
  subject to the limits above.

The server accepts the docked client's inventory, ship and hull health. The original cheat
detector checks these values when the server saves the character.

### Client settings the server assumes

The server assumes the client uses the default price ceiling of 9,999,999 credits
([`[Market] max_good_price`](ini/decomp_extended.md#market)) and trade distance of 1,500 m
([`[Trade] max_distance`](ini/decomp_extended.md#trade)). Changing these can trigger
`cash_buy` or `trade_distance` entries during normal play.

The client calculates hull repair costs with
[`[Repair] hull_cost_from_ship_price`](ini/decomp_extended.md#repair), and the server does not
check them. Both sides must use the same
[`[Economy]`](ini/decomp_extended.md#economy) resale fractions because the server uses its
own configuration to calculate prices.

## Required reputation

A base can sell a good only from a certain reputation (the third value of `MarketGood`). In the
original only the client checks this. The decomp's server checks it too, at the moment of each
purchase, for ships, equipment and commodities. It compares the requirement with the player's
current reputation with the faction that owns the base, as the client's dealers do.

| Request | Response when the reputation is too low |
|---|---|
| Purchase | Refuse it with its payment, items and package ammunition, or with the new ship, its equipment and its balance. Log `buy_reputation` (observed). |
| Item, larger quantity, equipment list or ship with no purchase before it | Ignore it and log `buy_unannounced` (impossible). |

After a refusal the server sends the client its current balance, equipment and ship, so the
player keeps the credits and the old ship. Equipment that comes with a ship package and the ammunition sold with
a launcher need no reputation of their own. The server does not check the required rank.

`buy_reputation` alone does not prove cheating. The client's copy of the reputation can be up to
ten seconds old. The original client's ship dealer does not know the player's reputation in
multiplayer and can offer ships that this server refuses.

## Mounted equipment

In the original only the client checks whether an item fits a hardpoint. In multiplayer this server
checks it too. Weapons, shield generators, thrusters and internal equipment such as engines must be
on a hardpoint whose types in the ship's `hp_type` lines include the item's
[`hp_type`](ini/world-data.md#13-hardpoint-types-data-hardpoint_types). Items without `hp_type` fit
nowhere. Lights and attached effects are not checked.

| Request | Response when the item does not fit |
|---|---|
| Add a mounted item | Put it into the hold and log `mount` (impossible). |
| Mount an item the player has | Ignore it, send the client its equipment and log `mount` (impossible). |
| Equipment list | Accept it. The [cheat detector](#original-cheat-detector) checks it at launch, because the list of a new ship arrives before the ship itself. |

An item that was already mounted the same way on landing passes until it is moved or the ship
changes. Characters of older versions have engines and other internal equipment without a
hardpoint. NPCs, stations and the loadouts of missions are not checked, as in the original.

## Original cheat detector

In multiplayer, both versions run the original cheat detector when the server saves a docked
character at launch, on disconnect and at server shutdown. The saves on landing and system changes skip the
detector.

The server checks these conditions in table order. The first column gives the exact reason
text of the log message.

| Reason | Condition |
|---|---|
| Equipment exceeds ship specs | A mounted item is not on a hardpoint of the ship that takes its `hp_type` (see [mounted equipment](#mounted-equipment)). The original only compares the special classes of guns and shields with the best ones of the ship. |
| Ship or Equipment not sold on base | The player acquired a ship or item the base does not sell. The check accounts for inventory on arrival and, up to the number bought, the equipment of each ship package bought during the visit. |
| Ship Related | The player's net worth exceeds its value on arrival plus server payments such as mission rewards and trades. |
| Ship capacity exceeded | Cargo exceeds the ship's capacity. |

The server values the hull at its resale fraction and items at the local dealer's prices.
Stackable goods and items covered by the dealer's commodity filter count at full price.
Other items count at their used price.

If a check fails, the server rejects the save, disconnects the player and announces the character
name in chat. The server reads the prefix from `CheatMessage.txt` beside `FLServer.exe`. The
default prefix is "Possible cheating detected: ".

The server writes `LOG: Possible cheating detected (<reason>) by <character> (<account>)!` to
the console and records the incident in `Accts\MultiPlayer\cheaters.log` under the server's
user data folder. The decomp adds a second console entry with the client ID, excess value and
items acquired during the visit.

`LOG: anticheat detector by <character> (<account>) client <id>: <reason>, worth over earned <n>, items added since base entry: <archetype> x<count>, ...`

The decomp fixes four [false positives](retail_bugs_fixed.md). Players can repurchase their
current ship (GA-160), buy two ships in one visit (GA-209), sell random mission loot or
leave it with the ship dealer (GA-210), and pay a bribe with a net worth above 999,999,999
(GA-237).

## Pending connections and login timeouts

In the original, a client can occupy a player slot indefinitely by connecting through
DirectPlay without logging in. The decomp limits these *pending connections*. A connection
counts as pending until the server accepts the login (`CClientImpl::SendServerLoginResponse`,
status 3).

Configure the limits in `[Connections]` in `decomp_extended.ini`. Set a limit to 0 to disable it.
RemoteClient.dll reads these settings in `src/Network/RemoteClient/Transport.cpp` before
hosting starts. DALib tracks connections in `src/Engine/DALib/ConnectionTable.cpp` and
`DPServer.cpp`.

| Rule | Key (default) | Server response |
|---|---|---|
| Login timeout | `login_seconds` (15) | Close the connection if the client has not logged in within this many seconds. The timer starts when the server queues the connection response after DirectPlay creates the player. |
| Pending per address | `max_pending_per_address` (3) | Reject new connections once the address reaches this many pending logins. |
| Total per address | `max_connections_per_address` (16) | Count both pending and logged-in clients towards this limit. |
| Pending across all addresses | `max_pending` (16) | Accept the new connection and close the oldest pending connection from the address with the most pending logins. Break ties by age. |
| Temporary block | `block_after_timeouts` (3), `block_seconds` (60) | Block new connections from the address after this many login timeouts in 60 seconds. Closing a connection to free a slot does not count. Blocks are kept in memory only. |
| Messages of one client | `max_messages_per_second` (1000) | Disconnect a client that sends more than this on average over 10 seconds. |

DirectPlay rejects a connection before creating a player, so RemoteClient and Server.dll get
no event for it. The client displays its standard connection error.

On each tick the server processes incoming logins before it checks the timeouts. Incomplete joins
count towards the limits until DirectPlay cancels them.

### Shared addresses

DirectPlay derives the address from the incoming datagrams and supplies it in the `hostname`
field of `DPNMSG_INDICATE_CONNECT::pAddressPlayer`. The limits ignore the port. Players behind
the same NAT router or carrier gateway can share one address. Local connections to `127.0.0.1`
appear under a network adapter address because DirectPlay sends requests from each adapter.

The server also joins the IPv6 enumeration group `ff02::130`. In `ConnectionTable.cpp`,
`ConnectionAddressKey` groups IPv6 addresses by /64 and preserves the zone
(`fe80::1%4` becomes `fe80::%4/64`). Link-local hosts on the same LAN share `fe80::/64`.
IPv4-mapped addresses such as `::ffff:a.b.c.d` count as IPv4. For IPv4 and unrecognised
address strings, the table compares the full address.

### Gameplay effects

- The original client logs in after the server list closes (`CLoginMgr::Login`), normally
  within 15 seconds. The timer stops at login, before character selection.
- A stalled client that misses the deadline loses its connection and can reconnect.
- With the defaults, three players sharing an address can log in simultaneously. A fourth can
  retry once a login completes. A temporary block prevents everyone at that address from
  connecting or reconnecting. Players already logged in stay connected.
- Single player uses no DirectPlay session, so these limits have no effect.

### Suggested values

| Server | `login_seconds` | `max_pending_per_address` | `max_connections_per_address` | `max_pending` | `block_after_timeouts` |
|---|---|---|---|---|---|
| On the internet (the defaults) | 15 | 3 | 16 | 16 | 3 |
| A LAN party behind one public address | 15 | 8 | the number of players plus 4 | 16 | 0 |
| Reachable only on a LAN | 15 | 0 | 0 | 0 | 0 (`block_seconds` has no effect) |

With a nonzero `max_connections_per_address`, more than 16 players behind one address need a
value above 16.

## DirectPlay signing

By default, `[Connections] signed_session` enables DirectPlay's fast signing
(`DPNSESSION_FAST_SIGNED`). DirectPlay then allocates connection state only after the client
returns a signed response, so a forged source address cannot complete the handshake. Signing
does not change Freelancer's packet format.

Clients need DirectPlay from DirectX 9 or later. Both `freelancer.exe` and the decomp's
[list server](listserver.md#session) use the system's `dpnet.dll`. Compatibility with Wine's
DirectPlay is unverified. Set `signed_session = false` to
restore the original unsigned session.

## Settings

Edit the server's `decomp_extended.ini`. [`[AntiCheat]`](ini/decomp_extended.md#anticheat) sets
the measured limits below; margin is the key's percentage. The `[Connections]` keys are listed
with their rules in [pending connections](#pending-connections-and-login-timeouts) and
[DirectPlay signing](#directplay-signing), and their types and valid ranges in
[`[Connections]`](ini/decomp_extended.md#connections).

| Key | Default | What it sets |
|---|---|---|
| `log_measured` | true | Whether measured findings are logged. |
| `hit_rate_margin` | 100% | Hits by the player's ship in 10 s are logged when they exceed 11 s × the projectiles per second of all its launchers × (1 + margin). |
| `hit_range_margin` | 100% | A hit is logged when the distance from the ship to the hit object's surface exceeds the longest range of the ship's guns for the munition × (1 + margin) + 100 m, or when the impact point lies farther from the hit object's centre than its radius × (1 + margin) + 100 m. |
| `mining_rate_margin` | 100% | Mining reports in 10 s are logged when they exceed 11 s × the projectiles per second of all the ship's launchers × (1 + margin). |
| `speed_margin` | 100% | The ship's average speed over at least 2 s is logged when it exceeds cruise speed × (1 + margin). |
| `teleport_margin` | 100% | The distance between two position reports is logged when it exceeds cruise speed × their time difference × (1 + margin) + 50 m. |
| `trade_distance_margin` | 100% | The distance between the ships at the end of a trade is logged when it exceeds 1,500 m × (1 + margin). |
| `mining_report_distance` | 2,000 m | Farthest a mined asteroid may lie from the ship and outside its lootable zone. |

Checks for impossible reports, transaction calculations and docking rules are always active.

## Log contents and locations

The server writes its log to the `FLServer.exe` console and, when started with `-l<file>`, to that
file. As in the original, it also appends error and fatal messages to `c:\fl-server-errors.log`.
The `LOG:` entries below count as errors.

| Line | Written when | Limit |
|---|---|---|
| `LOG: anticheat <check> by <character> (<account>) client <id>: <kind>, hit <n>: <detail>` | The server flags a player report | First occurrence and every 100th for each check. All checks together can log five lines per second per session. |
| `LOG: anticheat log_limit by <character> (<account>) client <id>: <n> lines suppressed` | Logging resumes after the session exceeded its limit | |
| `LOG: Possible cheating detected (<reason>) by <character> (<account>)!`, then `LOG: anticheat detector ...` | The original detector's finding; also a line in `cheaters.log` | Once per finding; the player is disconnected. |
| `Connections: login_seconds ..., signed_session ...` | Once, when the server starts hosting: the values in effect | |
| `Connections: connect from A refused: blocked`, `... refused: max_pending_per_address`, `... refused: max_connections_per_address` | The server refuses a connection | Up to 20 connection events per second. A separate line counts suppressed events each second. |
| `Connections: connection from A closed: no login within S s`, `... closed: pending limit, oldest of the address with the most` | A pending connection closed | As above |
| `Connections: address A blocked for S s after K connections without login`, `address A unblocked` | A block starts or ends | As above |
| `Client <id> is disconnected: more than <n> messages per second for 10 seconds ([Connections] max_messages_per_second)` | A client sends too many messages | Once; the client is disconnected. |
| `Client <id> (<character>, A) is disconnected: <packet type> cannot be read: <reason>`, `... <packet type> before the login`, `... no client sends <packet type>`, `... unknown packet type, channel <c>, number <n>`, `... a single byte after the last packet of a message` | A client sends a packet that the server [does not accept](network_hardening.md#server-receive-loop-and-client-connections) | Once per connection; the client is disconnected. Up to 20 lines per second for all clients; the next line counts the clients left out. |

`A` is the IPv4 address or IPv6 /64 prefix used for connection limits. A line about a refused
packet contains the client id, the name of the character (`no character` before one is selected), `A`,
the packet type and the reason, but nothing of the content of the packet.

A `hit_position` entry records a projectile impact. Ship collisions have a separate check, `obj_collision`. The server uses the target's physical bounds when available and falls back to the model radius otherwise. A large station can extend hundreds of metres from its origin.

The server replaces non-printable and non-ASCII characters in `anticheat` names with `?`.
The original log formats, including `cheaters.log`, login, logout and account or character
changes, allow a wider character set. `Server_LogName` in `PlayerDB.cpp` replaces control
characters and line separators, including characters that become control codes during conversion
to a single byte, so each entry stays on one line.

## Security limitations

- Traffic: `max_messages_per_second` is an average over 10 seconds, so a client can send up to ten
  times as many messages in a burst. The limit does not count the messages of DirectPlay itself, which `dpnet.dll` handles.
- Inventory and movement: the server relies on the docked client's inventory and repair
  reports, subject to the [original detector](#original-cheat-detector) and [cash checks](#cash).
  It logs unusual speeds and position changes without correcting the ship's position.
- Accounts: the pending connection limit ends at login. With "Allow New Players" enabled,
  the server creates an account folder for each new account name.
- IPv6: the limits apply separately to each /64 within a larger network.
- String storage: a client can fill the pool of hardpoint names. New names are then empty until the
  server restarts ([limit and log line](network_hardening.md#limits-for-mods)).
