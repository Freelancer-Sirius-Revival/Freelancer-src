# Server security and anti-cheat

FLServer validates network packets, checks player reports and limits connections that never
log in. See the [packet reference](network_hardening.md) for individual checks and the
[server log](#log-contents-and-locations) for examples.

## Scope

The original Freelancer server trusted clients to report many gameplay events and transaction
amounts. The decomp rejects malformed packets and commands for another player's ship. It also
calculates transaction amounts when it has enough information.

The additional checks log suspicious reports with the character name and account ID. They
don't automatically kick or ban players. Administrators can review the log and use FLServer's
Accounts dialog to kick or ban a player. The [original cheat detector](#original-cheat-detector)
still disconnects players who fail a check when the server saves their character.

Automated moderation and flood protection require separate tools. The packet format is unchanged,
so players can still connect with the original client. Report checks, server-side transaction
calculations and connection limits apply only in multiplayer.

## Packet validation

The decomp validates lengths, counts, strings and IDs before using them. Valid packets follow
the same code paths as in the original game. The module interfaces (`IServer`, `IClient`) and
the order of calls stay the same.

| Where | Invalid input | Response |
|---|---|---|
| Server decoder | Malformed packet | The server disconnects the sender as in the original game. It also discards queued messages from that client. |
| Server decoder | A server-only packet, one of eight unused client packet types or any packet other than LOGIN before login succeeds | The server disconnects the sender. |
| Server, game code | Unknown object ID or invalid request | The server ignores the request. |
| Server, game code | A command for another player's ship | The server ignores the command. This includes equipment, targeting, cargo scans, docking, formation and trade lane requests. See [ship commands](network_hardening.md#serverdll-and-contentdll) for the full list. |
| Client decoder | Malformed packet or client-only packet | The client drops the packet and the rest of the received block. |
| Client, game code | Missing data such as an archetype, base or script | The original client can crash. The decomp skips the affected item or action. If character selection, space entry or launch fails, the session ends. |

Single player hands packets over in memory (`rpclocal.dll`), so the checks in the decoders and the
receive loops do not run there. The checks in the game code (Common.dll, Server.dll, Content.dll,
freelancer.exe) also run in single player. Unmodified game data passes these checks.

## Player reports

The client simulates the player's ship and reports events such as collisions, hits and landings.
The original server usually accepts these reports at face value. The decomp checks them in
`src/Game/Server/AntiCheat.cpp` and classifies discrepancies by how certain the server can be.

| Category | Meaning | Server response |
|---|---|---|
| Impossible | The report contradicts known IDs, ownership, system data or loot tables. | Rejects and logs the report. |
| Measured | A rate, speed or distance exceeds the calculated limit plus a tolerance. | Accepts the report and logs it if `log_measured` is enabled. |
| Observed | The report could be legitimate, or the server calculated a different transaction amount. | Logs the discrepancy and accepts the report or substitutes the calculated amount. |

| Report | Reasons for rejection | Measurements and observations |
|---|---|---|
| Collision damage | The sender doesn't own the damaged object, or the damage is negative or non-finite. | |
| Badlands asteroid collision | The sender doesn't own the destroyed object. | |
| Projectile hit | The sender owns neither the attacking ship nor the target, or the sender's ship lacks a compatible launcher. | The server compares hit rate over ten seconds with firing rate. It checks range to the target's collision sphere and measures the impact from its centre. It logs missing launchers on other attackers as observed. |
| Mined asteroid | The player is docked or in another system, the position is invalid or beyond `mining_report_distance`, or nearby zones cannot supply the reported loot or quantity. | The server compares reports over ten seconds with the ship's firing rate. |
| Ship position | The sender doesn't own the ship or reports an invalid position, time or orientation. | The server compares average speed over two seconds and movement between reports with cruise speed. |
| Landing | See [docking](#docking). | |
| Hail, comm, launch or jump-in | | The sender's ship is absent from the hail or comm, or the launch or jump-in completes in another system (observed). |
| Hull health | | Hull health increased without a cash request in the preceding five seconds (observed). |
| Player trade | | The server compares the distance between ships at the end of the trade with 1500 m (measured). |
| Transactions at a base | See [cash](#cash). | |

For ten seconds after a death, landing or jump, the server accepts or silently ignores delayed
reports from before the event. Counters reset at login and character selection. See the
[packet reference](network_hardening.md) for the effect of each check on the original client.

### Docking

In multiplayer the server decides where the player lands. It accepts a landing report only if
the ship is in the docking queue and inside the assigned port's docking sphere. The station,
planet or docking ring determines the destination base. The server ignores the base ID in the
report.

The original client already uses the server's docking queue in multiplayer. It sends a landing
report only in single player. Missions can still force a landing.

## Cash

The original server accepts the client's prices for purchases, sales and repairs at a base.
The decomp calculates or limits the amount where possible. After each change the client
displays the balance returned by the server.

| Transaction | How the server calculates the amount |
|---|---|
| Goods other than ships and hulls | At a fixed-price base, multiply the local price by the quantity for goods priced up to 9,999,999 credits. Correct and log discrepancies (`cash_buy`, observed). |
| Items sold with ammunition | Charge for the item at purchase and for the ammunition when added, up to the quantity purchased. |
| Sale | Wait until the item leaves the inventory. For stackable goods, pay the base price times the quantity. For other items, cap the requested payment at the higher of the full price and the used price at full health. Log discrepancies (`cash_sale`, observed). |
| Incomplete sale | Cancel the payment and log `cash_no_sale` (observed) if another request arrives first, the player leaves the base or the connection closes. |
| Ship purchase | Accept a new balance only immediately after a ship package purchase at the current base. Cap it at the old balance plus the full local value of the old hull, inventory and package equipment. Log a reduction as `set_cash` (observed) and reject other balance changes as `set_cash` (impossible). |
| Mission rewards, bribes, player trades | The server's amount, as in the original. |

**Amounts the client still controls**

- The client calculates repair prices. The server logs unexplained increases in hull health (`repair`).
- The client supplies prices at bases with variable prices and for goods above 9,999,999 credits.
  All unmodified bases use fixed prices.
- The client sets resale prices for non-stackable items and the balance after buying a ship,
  subject to the limits above.
- If the base, item, good or quantity differs from the announced sale, the server pays the
  requested amount and logs `cash_sale`.

The server accepts the docked client's inventory, ship and hull health. The original cheat
detector checks these values when the server saves the character.

**Settings for modded servers**

The server assumes the client uses the default price ceiling of 9,999,999 credits
([`[Market] max_good_price`](ini/decomp_extended.md#market)) and trade distance of 1500 m
([`[Trade] max_distance`](ini/decomp_extended.md#trade)). Changing these can trigger
`cash_buy` or `trade_distance` entries during normal play.

The client calculates hull repair costs using
[`[Repair] hull_cost_from_ship_price`](ini/decomp_extended.md#repair). Enforcing a particular
value requires a separate server check. Both sides must use the same
[`[Economy]`](ini/decomp_extended.md#economy) resale fractions because the server uses its
own configuration to calculate prices.

## Original cheat detector

Both versions run the original cheat detector when the server saves a character who is still
docked. This happens at launch, on disconnect while docked and at server shutdown while docked.
The server also saves characters on landing and system changes, but those saves skip the detector.

The server checks these conditions in order. The first column gives the exact log message.

| Reason | Condition |
|---|---|
| Equipment exceeds ship specs | A gun, turret or shield exceeds its hardpoint's class limit. |
| Ship or Equipment not sold on base | The player acquired a ship or item the base does not sell. The check accounts for inventory on arrival and equipment included in ship packages bought during the visit. |
| Ship Related | The player's net worth exceeds its value on arrival plus server payments such as mission rewards and trades. |
| Ship capacity exceeded | Cargo exceeds the ship's capacity. |

The server values the hull at its resale fraction and items at the local dealer's prices.
Stackable goods and items covered by the dealer's commodity filter count at full price.
Other items count at their used price.

If a check fails, the server rejects the save, disconnects the player and announces the character
name in chat. The prefix comes from `CheatMessage.txt` beside `FLServer.exe` and defaults to
"Possible cheating detected: ".

The server writes `LOG: Possible cheating detected (<reason>) by <character> (<account>)!` to
the console and records the incident in `Accts\MultiPlayer\cheaters.log` under the server's
user data folder. The decomp adds a second console entry with the client ID, excess value and
items acquired during the visit.

`LOG: anticheat detector by <character> (<account>) client <id>: <reason>, worth over earned <n>, items added since base entry: <archetype> x<count>, ...`

The decomp fixes three [false positives](retail_bugs_fixed.md). Players can repurchase their
current ship (GA-160), buy two ships in one visit (GA-209) and sell random mission loot or
leave it with the ship dealer (GA-210).

## Pending connections and login timeouts

In the original game, a client could occupy a player slot indefinitely by connecting through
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
| Temporary block | `block_after_timeouts` (3), `block_seconds` (60) | Block new connections from the address after this many login timeouts in 60 seconds. Closing a connection to free a slot does not count. Blocks last only in memory. |

DirectPlay rejects a connection before creating a player, so RemoteClient and Server.dll never
see rejected attempts. The client displays its standard connection error.

On each server tick, `IServer::Update` calls `CDPServer::DispatchMsgs`. The server processes
incoming logins before checking timeouts. To disconnect a player who times out, it calls
`CDPClientProxy::Disconnect`. DirectPlay removes the player, then RemoteClient decrements the
client count and calls `IServer::DisConnect`. Incomplete joins count towards the limits until
DirectPlay cancels them.

**Shared addresses**

DirectPlay derives the address from the incoming datagrams and supplies it in the `hostname`
field of `DPNMSG_INDICATE_CONNECT::pAddressPlayer`. The port is ignored. Players behind the same
NAT router or carrier gateway can share one address. Even local connections to `127.0.0.1`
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

More than 16 players behind one address need a higher `max_connections_per_address` in any case.

## DirectPlay signing

By default, `[Connections] signed_session` enables DirectPlay's fast signing
(`DPNSESSION_FAST_SIGNED`). DirectPlay waits for the client to return a signed response before
allocating connection state. This prevents a forged source address from completing the handshake.
DirectPlay handles signing without changing Freelancer's packet format.

Clients need DirectPlay from DirectX 9 or later. Both `freelancer.exe` and the decomp's
[list server](listserver.md#session) use the system's `dpnet.dll` through their networking
code. Compatibility with Wine's DirectPlay is unverified. Set `signed_session = false` to
restore the original unsigned session.

## Settings

Edit the server's `decomp_extended.ini`. Each section links to the types and valid ranges.

| Section | Key | Default | What it sets |
|---|---|---|---|
| [`[AntiCheat]`](ini/decomp_extended.md#anticheat) | `log_measured` | true | Measured findings are logged. |
| | `hit_rate_margin` | 100 % | Tolerance above the expected hit rate. |
| | `hit_range_margin` | 100 % | Extra range and target radius allowed for lag. At the default, each limit doubles, then gains 100 m. |
| | `mining_rate_margin` | 100 % | Tolerance above the expected mining rate. |
| | `speed_margin` | 100 % | Tolerance above cruise speed. |
| | `teleport_margin` | 100 % | Tolerance for distance between position reports, plus 50 m. |
| | `trade_distance_margin` | 100 % | Tolerance above the trade distance limit. |
| | `mining_report_distance` | 2000 m | Farthest a mined asteroid may lie from the ship and outside its lootable zone. |
| [`[Connections]`](ini/decomp_extended.md#connections) | `login_seconds` | 15 s | Time a new connection has to log in. |
| | `max_pending_per_address` | 3 | Pending logins per address. |
| | `max_connections_per_address` | 16 | Total connections per address. |
| | `max_pending` | 16 | Total pending logins. |
| | `block_after_timeouts` | 3 | Login timeouts within 60 s that block an address. |
| | `block_seconds` | 60 s | Length of a block. |
| | `signed_session` | true | DirectPlay's fast-signed session. |

Checks for impossible reports, transaction calculations and docking rules are always active.

## Log contents and locations

The server writes its log to the `FLServer.exe` console and, when started with `-l<file>`, to that
file. The original server also appends error and fatal messages to `c:\fl-server-errors.log`.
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

`A` is the IPv4 address or IPv6 /64 prefix used for connection limits.

A `hit_position` entry records a projectile impact. Ship collisions have a separate check, `obj_collision`. The server uses the target's physical bounds when available and falls back to the model radius otherwise. A large station can extend hundreds of metres from its origin.

The server replaces non-printable and non-ASCII characters in `anticheat` names with `?`.
The original log formats, including `cheaters.log`, login, logout and account or character
changes, allow a wider character set. `Server_LogName` in `PlayerDB.cpp` replaces control
characters and line separators, including characters that become control codes during conversion
to a single byte. This keeps each entry on one line.

## Security limitations

- **Traffic.** The server processes packets from logged-in clients without a rate limit.
  DirectPlay handles its own frames inside the system's `dpnet.dll`.
- **Inventory and movement.** The server relies on the docked client's inventory and repair
  reports, subject to the [original detector](#original-cheat-detector) and [cash checks](#cash).
  It logs unusual speeds and position changes without correcting the ship's position.
- **Accounts.** The pending connection limit ends at login. With "Allow New Players" enabled,
  the server creates an account folder for each new account name.
- **IPv6.** The limits apply separately to each /64 within a larger network.
- **String storage.** The original limit on the pool of hardpoint names still applies.
  See the [packet reference](network_hardening.md) for the effect of exhaustion and the log entry.
