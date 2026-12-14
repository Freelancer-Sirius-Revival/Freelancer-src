# Server security and anti-cheat

This page is for people who run a multiplayer server with the decomp's `FLServer.exe`. It describes
what the server checks in the packets it receives and in what logged-in players report, how it
handles cash, what it logs, which settings control it, and what it does not do. The packet-by-packet
reference, with the original's behaviour, the decomp's check and the effect on stock clients for each
packet, is [network_hardening.md](network_hardening.md).

## Scope

The decomp is a basic reimplementation of the game. Its server fixes the most glaring weaknesses of
the original server, but is not a full anti-cheat or administration suite. It refuses packets that would crash it or corrupt its
memory, reports that let a client act on objects that are not its own, cash claims it can compute
itself, and idle connections that would hold every player slot. A proper anti-cheat system, server
management (kicking, banning, administration tools) and protection against attack traffic are out of
scope. A server that needs them runs its own tools; the server log described below names each
player the checks find.

Every check leaves the game as the original plays it. A stock client, the original `freelancer.exe`
or the decomp's, is handled as before; the packet format does not change; the original client plays
on a decomp server. The checks on reports, the server's cash computation and the connection limits
run only on a multiplayer server.

## Checks on packets

Where the original uses a value a peer sends (a length, a count, a size, a string, an id) without the
test that makes the use safe, the decomp tests it first. The standard every check meets:

- Every packet a stock client or server sends is accepted and handled as before: the same bytes, the
  same values reaching the game, the same calls in the same order.
- Invalid input is rejected the way the code already rejects bad input at that place.
- The packet format and the interfaces between the game's modules (`IServer`, `IClient`) are
  unchanged.

What happens to a packet that fails:

| Where | Packet | What happens |
|---|---|---|
| Server, receive path | A packet that fails to decode | The client that sent it is disconnected, as in the original; nothing more from that client is decoded. |
| Server, receive path | A packet type that only a server sends, one of the eight client packet types no stock client sends, or anything but the login packet before the server has accepted the login | The client is disconnected. |
| Server, game code | A request that names something the server does not have or a value its handler cannot use | The request is ignored, as an unknown object is; nobody is disconnected and nothing is logged. |
| Server, game code | A ship command (fire, equipment on and off, cruise, thrusters, target, tractor, jettison, repair kit or shield battery, dock, formation and trade-lane requests and their cancellation, maneuver, cargo scan) naming a ship other than the one the server launched for the sender | Ignored. |
| Client | A packet that fails to decode, or a packet type that only a client sends | The packet and the rest of the received block are dropped. |
| Client, game code | A value that names data the client does not have (an archetype, a base, a script) | The object, item or step is left out; the original client faults there. A refused character selection, space entry or launch ends the session as when the server does not answer. |

Single player hands packets over in memory (`rpclocal.dll`), so the checks in the decoders and the
receive loops do not run there. The checks in the game code (Common.dll, Server.dll, Content.dll,
freelancer.exe) run in single player too; the values of the stock game pass them.

## Checks on what a logged-in player reports

The client flies its own ship and reports to the server what happens to it: collisions, hits of its
shots, mined asteroids, its position, its landing. The original server acts on these reports as
they come. The decomp's server tests each report first (`src/Game/Server/AntiCheat.cpp`). A finding
is one of three kinds:

| Kind | What it is | What the server does |
|---|---|---|
| Impossible | A test against the server's own data (ids, owners, systems, loot tables) that a stock client cannot fail | Ignores the report and logs it. |
| Measured | A rate, range, speed or distance more than a margin above what the server computes | Keeps the report; logs it while `log_measured` is on. |
| Observed | A report the server cannot rule out for a stock client, or a cash claim it corrects | Keeps the report, or applies its own amount, and logs it. |

| Report | Impossible: ignored | Measured or observed: kept and logged |
|---|---|---|
| Collision damage | Damage to an object that is not the sender's; damage that is not a finite, non-negative number | |
| Collision with a badlands asteroid | Destruction of an object that is not the sender's | |
| Hit of a munition | A hit where neither the attacker is the sender's ship nor the hit object is the sender's; a hit by the sender's ship with a munition none of its launchers fires | The hit rate over ten seconds against the fire rate of the ship's launchers; the hit object's distance against the gun's range; the impact point's distance from the hit object against its radius; a hit by another object that carries no launcher of that munition (observed) |
| Mined asteroid | A report for another system or from a base; a position that is not finite or that lies farther than `mining_report_distance` from the ship; loot or a quantity that no lootable zone near the position drops | The report rate over ten seconds against the fire rate of the ship's launchers |
| Position of the ship | A position for an object that is not the sender's ship; a position, time or orientation that is not valid | The average speed over two seconds, and each step between two reports, against cruise speed |
| Landing | See "Docking" below | |
| Hail, end of a comm line, end of a launch or jump-in | | A hail or comm naming a ship that is not the sender's, a launch or jump-in completed for an object in another system (observed) |
| Hull health | | A higher hull health with no cash request in the five seconds before (observed) |
| Player trade | | The distance between the two ships when the trade completes, against 1500 m (measured) |
| Cash in a base | See "Cash" below | |

Reports a player sent just before a death, a landing or a jump that arrive after it are accepted, or
ignored without a line, for ten seconds. The counts of findings start again when a player logs in or
selects a character. No finding disconnects the player.

Each report, the server's test and its effect on a stock client are listed in
[network_hardening.md](network_hardening.md), "Reports of logged-in clients".

### Docking

In multiplayer the server decides where a player lands. A landing report is taken only when the
player's ship is in the dock queue of a solar (a station, planet or docking ring) and inside the
docking sphere of its landing port, the test the server makes before it lands a ship itself; the player lands at that
object's base, whatever base the report names. Landings a mission forces are unchanged. The stock
client lands through the server's dock queue in multiplayer and sends the landing report only in
single player, so a stock player is never refused.

## Cash

The client shows the balance the server sends after every change. In a base the client computes the
amount of each purchase, sale, repair and ship purchase and asks the server to apply it; the
original server applies what it is asked. The decomp's server computes the amount itself where it
can:

| Transaction | Amount the server applies |
|---|---|
| Purchase of a good that is not a ship or a hull, at the player's base, where the base has no price variance and the price is at most 9,999,999 credits | The base's price times the count. A different claim is replaced and logged (`cash_buy`, observed). |
| Purchase of an item that comes with ammunition (a launcher or dropper with an ammo package) | The item when it is bought; the ammunition when it is added, at most the count bought. |
| Sale | Paid when the sold item is removed: the client sends the payment request, the sale and the removal together, and the server holds the payment until the removal. A stackable item: the base's price times the count. Any other item: the claim, at most the higher of the full price and the used price at full health. A difference from the claim is logged (`cash_sale`, observed). A payment request that no sale completes (another request comes first, or the player leaves the base or disconnects) is not paid and is logged (`cash_no_sale`, observed). |
| Ship purchase | The client sets its new balance. The server takes it only right after the purchase of a ship package at the player's base, and at most the old balance plus the full value, at the base's prices, of the old hull, of every item the player holds and of the package's equipment. A higher balance is cut to that value (`set_cash`, observed); a balance set outside a ship purchase is ignored (`set_cash`, impossible). |
| Mission rewards, bribes, player trades | The server's amount, as in the original. |

Where the client's number still counts:

- Repairs. The client computes the price. The server only logs a hull that becomes healthier without
  a payment (`repair`).
- Purchases and sales at a base with a price variance (no stock base has one), and goods priced
  above 9,999,999 credits.
- The used price of an item that is not stackable, up to the cap above, and a ship purchase up to its
  cap.
- A sale whose removed item, good or count do not match the sale the client announced, or that
  names another base: logged (`cash_sale`) and paid as claimed.
- What the player holds: the equipment, cargo, ship and hull health a docked client reports are taken
  as reported. The original cheat detector, below, tests them.

The server assumes that its clients keep the defaults of two client keys:
[`[Market] max_good_price`](ini/decomp_extended.md#market) (9,999,999, the highest price a client
charges) and [`[Trade] max_distance`](ini/decomp_extended.md#trade) (1500 m, the trade distance).
A client with another value gets `cash_buy` or `trade_distance` lines. The client key
[`[Repair] hull_cost_from_ship_price`](ini/decomp_extended.md#repair) gives another hull repair
price, which the client computes; a server that forbids it needs a check of its own. The resale
fractions of [`[Economy]`](ini/decomp_extended.md#economy) are read by both sides and must match;
the server prices with its own values.

## Original cheat detector

The original server runs a cheat detector inside the save of a character, for a player who is on a
base at that moment. A multiplayer server saves a character when the player leaves a base (a launch,
or a disconnect while docked), when the player's ship lands, when it arrives in another system,
and when the session ends. Of these, the save at the base exit finds
the player on a base, and so does the save at the end of the session when the server shuts down
while the player is docked. The detector therefore tests a player at every launch from a base, at a
disconnect while docked, and at a server shutdown while docked. The decomp keeps this detector. Its
four tests, in order, with the reason each writes:

| Reason | The test finds |
|---|---|
| Equipment exceeds ship specs | A gun, turret or shield of a better class than the ship's hardpoints take. |
| Ship or Equipment not sold on base | A ship, or more of an item than at base entry, that this base does not sell and that comes neither with the ship's package nor, up to their count, with the packages of the ships bought during the visit. |
| Ship Related | The player's worth at this base's prices (cash, the hull at its resale fraction, items at what the client's dealers credit for them: stackable goods and goods of the dealers' commodity filter at the full price, other items at the used fraction) above the worth at base entry plus the cash the server paid since (mission rewards, trades). |
| Ship capacity exceeded | More cargo than the hold takes. |

On a finding the server refuses the save, writes `LOG: Possible cheating detected (<reason>) by
<character> (<account>)!` to the server log and a line to `Accts\MultiPlayer\cheaters.log` in the
server's user data folder, sends every player a chat message (the text of `CheatMessage.txt` beside
`FLServer.exe`, default "Possible cheating detected: ", followed by the character's name), and
disconnects the player. The decomp adds one line after the original's:
`LOG: anticheat detector by <character> (<account>) client <id>: <reason>, worth over earned <n>,
items added since base entry: <archetype> x<count>, ...`. The original also reports honest players
in three cases, which the decomp's detector no longer reports
([retail_bugs_fixed.md](retail_bugs_fixed.md)): a player who buys the ship he already flies again
(GA-160), one who buys a second ship in the same visit (GA-209), and one who leaves random-mission
loot with the ship dealer or sells it (GA-210).

## Connections that have not logged in

Every connection the server's DirectPlay session accepts holds a player slot until it ends, and the
original server closes none that stays silent: a sender that completes DirectPlay's join and then
sends nothing keeps its slot for as long as DirectPlay keeps the link. The decomp's server limits
such connections. A connection is *pending* from DirectPlay's connect indication until the server
accepts its login (`CClientImpl::SendServerLoginResponse` with status 3, the same point that opens
the connection to every client packet type); an address is the remote IP address without the port,
for IPv6 its /64 prefix (below). DALib's `CDPServer` keeps the pending connections in a table
(`src/Engine/DALib/ConnectionTable.cpp`, `DPServer.cpp`). The `[Connections]` keys of
`decomp_extended.ini` set the limits; RemoteClient.dll declares them
(`src/Network/RemoteClient/Transport.cpp`) and hands them to the host before it starts hosting. A
limit of 0 is off.

| Rule | Key (default) | What happens |
|---|---|---|
| Login time | `login_seconds` (15) | A pending connection is closed when the server answered its connect this long ago. The time starts when the server handles DirectPlay's player creation and queues the connect response. |
| Pending per address | `max_pending_per_address` (3) | A connect from an address that has this many pending connections is refused. |
| Connections per address | `max_connections_per_address` (16) | A connect from an address that has this many connections, pending or logged in, is refused. |
| Pending in all | `max_pending` (16) | A connect while this many connections are pending is accepted, and the oldest pending connection of the address with the most pending connections is closed (among addresses with equally many, the oldest connection of them). |
| Block | `block_after_timeouts` (3), `block_seconds` (60) | When this many connections of one address are closed by the login time within 60 s, the address's connects are refused for `block_seconds`. Connections closed to make room do not count. Blocks are kept in memory only. |

- A refused connect gets a failure from the connect handler: DirectPlay creates no player,
  RemoteClient and Server.dll never see the connection, and the client's connect fails (the stock
  client shows its connect-failed message).
- The login time and the closes run on the server's thread in `CDPServer::DispatchMsgs`, which
  `IServer::Update` calls on every server tick, after the messages of that tick, so a login that has
  arrived counts first. A close is `CDPClientProxy::Disconnect`, the path of every other drop:
  DirectPlay destroys the player, RemoteClient lowers the client count and calls
  `IServer::DisConnect`.
- Only a connection whose player DirectPlay has created can be closed. One that DirectPlay has not
  created yet counts toward the limits; DirectPlay ends it itself when its join does not complete.
- The address is the `hostname` component of the connect's player address
  (`DPNMSG_INDICATE_CONNECT::pAddressPlayer`). DirectPlay fills it from the source address of the
  link's datagrams; in a client/server session the connecting client's own data does not set it.
  Players behind one NAT router therefore share one address, and so do the users of a carrier's
  shared address. DirectPlay on a client binds a socket on each network adapter and sends its
  connect from them; on the server's own machine every DirectPlay client appears under one of the
  machine's adapter addresses, the same for all of them, also when it connects to `127.0.0.1`. The
  server's DirectPlay also listens on IPv6 (it joins the IPv6 enumeration group `ff02::130`).
- An IPv6 address counts by its /64 prefix: every address of one /64 is the same address for the
  per-address limits and the block. An IPv4-mapped IPv6 address (`::ffff:a.b.c.d`) counts as its
  IPv4 address; a zone stays with the prefix (`fe80::1%4` counts as `fe80::%4/64`); an IPv4
  address, and text that does not read as an IP address, count whole. `ConnectionAddressKey`
  (`ConnectionTable.cpp`) forms this address where `DPServer.cpp` reads the connect's address; the
  table compares the resulting text only. Hosts that reach the server by link-local IPv6 addresses
  on one LAN share `fe80::/64`.

### Gameplay effects

- A stock client sends its login once the connect response has arrived and the server list page has
  closed (`CLoginMgr::Login`, after the page's leave animation), well within 15 s, and is logged in
  from then on for the life of the connection: the character selection, the bases and space are not
  affected. A refused login ends the connection as before.
- A client that is held between connect and login for longer than `login_seconds` (a stalled
  process) is closed. The stock client then loses the connection as when a server goes away, and
  the player can connect again.
- Players behind one shared address: three can connect in the same moment, a fourth is refused and
  can connect a moment later. A player who shares an address with a sender whose connections time
  out is blocked together with it for `block_seconds`; the log names the address. A block refuses
  connects only: players of the address who are logged in stay, but one who drops and connects
  again during the block is refused. A refused player sees the client's general connect-failed
  message.
- Single player hosts no DirectPlay session: none of this runs there.

### Suggested values

| Server | `login_seconds` | `max_pending_per_address` | `max_connections_per_address` | `max_pending` | `block_after_timeouts` |
|---|---|---|---|---|---|
| On the internet (the defaults) | 15 | 3 | 16 | 16 | 3 |
| A LAN party behind one public address | 15 | 8 | the number of players plus 4 | 16 | 0 |
| Reachable only on a LAN | 15 | 0 | 0 | 0 | 0 (`block_seconds` has no effect) |

More than 16 players behind one address need a higher `max_connections_per_address` in any case.

## DirectPlay signing

With `[Connections] signed_session` on (the default) the server's session is DirectPlay's
fast-signed session (`DPNSESSION_FAST_SIGNED`). DirectPlay answers a connect frame once, with a
signed answer, and keeps no state for the sender until the sender returns the signature; every later
frame of a link carries a value of that link. A sender with a forged source address therefore gets
no connection, and the per-address limits count real senders. The game packets are unchanged;
DirectPlay's own frames carry the signature. Clients need DirectPlay of DirectX 9 or later, which
every current Windows has; `freelancer.exe` uses the system's `dpnet.dll`, as `gundll.dll` does for
the decomp's list server, which is signed as well ([listserver.md](listserver.md#session)).
Whether clients that run on Wine's DirectPlay connect to a signed session is not known;
`signed_session = false` gives the unsigned session of the original.

## Settings

All keys are in `decomp_extended.ini` on the server; the reference gives their types, ranges and
full descriptions.

| Section | Key | Default | What it sets |
|---|---|---|---|
| [`[AntiCheat]`](ini/decomp_extended.md#anticheat) | `log_measured` | true | Measured findings are logged. |
| | `hit_rate_margin` | 100 % | Margin of the hit rate. |
| | `hit_range_margin` | 100 % | Margin of the hit distance and the impact point (plus 100 m). |
| | `mining_rate_margin` | 100 % | Margin of the mining report rate. |
| | `speed_margin` | 100 % | Margin of the average speed. |
| | `teleport_margin` | 100 % | Margin of the step between two position reports (plus 50 m). |
| | `trade_distance_margin` | 100 % | Margin of the trade distance. |
| | `mining_report_distance` | 2000 m | Farthest a mined asteroid may lie from the ship and outside its lootable zone. |
| [`[Connections]`](ini/decomp_extended.md#connections) | `login_seconds` | 15 s | Time a new connection has to log in. |
| | `max_pending_per_address` | 3 | Pending connections of one address. |
| | `max_connections_per_address` | 16 | Connections of one address. |
| | `max_pending` | 16 | Pending connections of all addresses. |
| | `block_after_timeouts` | 3 | Login timeouts within 60 s that block an address. |
| | `block_seconds` | 60 s | Length of a block. |
| | `signed_session` | true | DirectPlay's fast-signed session. |

The impossible findings, the cash computation and the docking rule have no key.

## Log contents and locations

The server writes its log to the `FLServer.exe` console and, when started with `-l<file>`, to that
file. The original server also appends every line of the error and fatal levels to
`c:\fl-server-errors.log`; the `LOG:` lines below are of the error level.

| Line | Written when | Limit |
|---|---|---|
| `LOG: anticheat <check> by <character> (<account>) client <id>: <kind>, hit <n>: <detail>` | A finding of a report check | The first hit of each check in a session and every 100th after it; at most five lines per second for each session across all checks. |
| `LOG: anticheat log_limit by <character> (<account>) client <id>: <n> lines suppressed` | The session's first line in a later second, after lines were held back | |
| `LOG: Possible cheating detected (<reason>) by <character> (<account>)!`, then `LOG: anticheat detector ...` | The original detector's finding; also a line in `cheaters.log` | Once per finding; the player is disconnected. |
| `Connections: login_seconds ..., signed_session ...` | Once, when the server starts hosting: the values in effect | |
| `Connections: connect from A refused: blocked`, `... refused: max_pending_per_address`, `... refused: max_connections_per_address` | A refused connect | At most 20 `Connections:` event lines a second; one line a second gives the number of lines over that. |
| `Connections: connection from A closed: no login within S s`, `... closed: pending limit, oldest of the address with the most` | A pending connection closed | As above |
| `Connections: address A blocked for S s after K connections without login`, `address A unblocked` | A block starts or ends | As above |

A is the address the connect counts under: an IPv4 address, or for IPv6 its prefix
(`2001:db8:1:2::/64`).

Names in the `anticheat` lines keep printable ASCII only; every other character, line breaks
included, is written as `?`. The original's lines that name a player (the detector's line in the log
and in `cheaters.log`, login, logout, and the creation and deletion of accounts and characters)
write each control character and line separator of a name, and each character that the narrowing
to one byte turns into a control character, as `?` (`Server_LogName`, `PlayerDB.cpp`). A player
cannot break or forge a log line through a name.

## Security limitations

- It does not kick or ban on its own. No finding disconnects a player; only the original detector
  does. The administration tools are those of the original `FLServer.exe`: its accounts dialog
  kicks and bans an account by hand.
- It does not limit the rate of packets. Nothing limits how many packets a logged-in client sends,
  and there is no protection against high-rate floods; the server handles every packet it
  receives.
- It does not filter DirectPlay's own frames. They are handled inside the system's `dpnet.dll`,
  below the game's code, which the decomp does not change.
- It does not compute what a docked player holds. Equipment, cargo, ship and repairs are the client's
  claims, tested by the original detector; see [Cash](#cash) for the amounts the client still decides.
- It does not correct movement. Speeds and position steps are logged; the client's position stays.
- It does not limit logged-in connections. A connection that sends a login is no longer pending.
  With "Allow New Players" set, every new account name a login names creates an account folder.
- It counts IPv6 senders by /64. A sender with a larger IPv6 network of its own (a /56 or a /48)
  has more /64 prefixes than the limits can count.
- It does not limit the string pool. A peer can fill the pool of hardpoint names, as in the
  original; see [network_hardening.md](network_hardening.md) for the effect and the log line.
