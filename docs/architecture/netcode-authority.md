---
title: Who decides what, client or server
summary: Which side of a multiplayer game decides each thing that happens (flight, hits, collisions, damage, loot, mining, docking, trade, missions, chat), why the original split it that way, where the split causes trouble, and what the decomp's server checks.
audience:
  - contributors
  - modders
symbols:
  - CClientBeamGameobj::ReportCollisionToServer
  - CClientGuidedGameobj::ReportCollisionToServer
  - CClientGameobj::ReportCollisionToServer
  - CSrvBullet::OnCollision
  - CSrvGun::Fire
  - CSrvGun::FireUnchecked
  - CStarSystem::MunitionCollision
  - CStarSystem::SPObjUpdate
  - AntiCheat::AcceptMunitionCollision
  - AntiCheat::AcceptObjUpdate
  - PlayerData::CheckForCheats
depends_on: []
pipeline_test: false
---

## In brief

In a multiplayer game of Freelancer each player's game (the *client*) flies its own ship with its own physics and decides what happens to that ship and to the rounds its guns fire. The server (`FLServer.exe` with `Server.dll` and `Content.dll`) runs everything else: the NPCs and their weapons, damage, destruction, loot, docking, the economy, missions, chat and groups. A client tells the server what it decided in short reports (a position, a hit, a collision, a mined asteroid); the server applies them and tells the other players.

The split makes the player's own flying and shooting take effect at once on his screen, and it spares the server the rounds of every player's guns. Its costs are lag effects (the shooter's picture decides a hit, NPCs shoot at where the server last heard a ship was) and trust: the original server acts on whatever a client reports. The decomp's server tests each report against its own data, ignores reports that a stock client cannot send, and logs reports whose rates, ranges or speeds exceed what the server computes. It keeps the original's cheat detector, which runs when a player leaves a base.

:::media media/netcode-authority/fight_deciders.png
caption: Multiplayer, Li01: the player fires at a hostile weapons platform under the game's camera. The player's rounds (green, 12 in view) exist only on his client, which decides their hits and reports them; the platform's rounds (red, 3 in view) are simulated on the server, which decides their hits, and the client draws copies of them
alt: A chase view of the player's ship firing; green circles mark its rounds flying ahead, red circles mark the platform's rounds on the left, with a callout on one of each
recipe: tools/harnesses/fl_probe/scenarios/scene_netcode_fight.ini
:::

## The split at a glance

The table holds every kind of event; the sections below explain them. "Told to" names who learns of the decision. "Decomp's server" summarises the checks of [security.md](../security.md), which gives each one in full: *ignored* means the server drops the report and logs it, *logged* means it keeps the report and writes a line.

| What happens | Decided by | Told to | Decomp's server |
|---|---|---|---|
| A player's ship flies | That player's client (its own physics) | Server (position reports), which passes them to the players who see the ship | Ignored: a report for a ship not the sender's, a position, time or orientation that is not a valid number. Logged: speed over 2 s and steps between reports above cruise speed. The ship is destroyed beyond `[Server] max_distance_from_origin`. |
| An NPC flies | Server (AI and physics) | The clients that see it | - |
| A player fires a gun | That player's client, at once | Server, which passes the shot to the players who see the ship | Ignored: a ship not the sender's. The server requires the launcher and its ammunition and draws both. |
| A player's gun round hits | The shooter's client | Server (hit report), which applies the damage | Ignored: neither the attacker nor the hit object is the sender's; a munition none of the ship's launchers fires. Logged: hit rate, distance to the target, impact point. |
| An NPC's gun round hits | Server (its own rounds) | Clients (damage); they draw the round as a picture only | - |
| A missile or torpedo hits | Server; a direct hit on a player's ship is reported by that player's client | Clients | Ignored: a report on an object not the sender's. Logged: a shooter that carries no launcher of that munition. |
| A missile, mine or countermeasure explodes | Server | Clients | - |
| A player's ship collides | That player's client (damage from speeds and masses) | Server | Ignored: an object not the sender's; a damage that is not a finite, non-negative number. |
| Two NPC objects collide | Server | Clients | - |
| A Badlands asteroid destroys a ship | The ship owner's client | Server | Ignored: an object not the sender's. |
| A damaging zone (radiation, cloud) hurts a ship | Server, from its copy of the ship's position | Clients | - |
| Shield, hull and equipment damage; destruction | Server | Clients that see the object | - |
| Loot drops from a wreck | Server | Clients | - |
| A tractor beam picks up loot | Server (range, hold space, the pull) | Clients | Ignored: a ship not the sender's. |
| A mined asteroid drops loot | The miner's client (asteroid, chance, count) | Server, which creates the loot | Ignored: another system or a base, a position far from the ship, loot or a count that no zone there drops. Logged: report rate. |
| A ship docks | Server (dock queue, docking sphere) | Client | Ignored: a landing report while the ship is outside a granted docking sphere. |
| A ship launches | Server (launch point, new ship) | Clients | - |
| A ship enters a trade lane | The player's client announces it | Server, which passes it on | Ignored: a ship not the sender's. |
| A purchase or sale at a base | Client computes the price; server prices what it can | Server, which sets cash and items | Replaced or capped and logged where the server can price; see [Cash](../security.md#cash). |
| Equipment, cargo and hull health while docked | Client's claim | Server, which stores it | The original cheat detector at the next launch; a hull that heals without a payment is logged. |
| Two players trade | Server (money and items it holds, hold space) | Both clients | Logged: distance between the ships above 1500 m. |
| Missions (offers, objectives, rewards) | Server (`Content.dll`) | Clients | - |
| Chat and groups | Server (routes chat, keeps groups) | Clients | The sender of a chat line is the connection it came on. |

The same split as a picture: the reports cross from the client side to the server, where the decomp's tests sit in front of the code that applies them.

```mermaid
flowchart LR
  subgraph CL["The player's client decides"]
    Fly["Own ship's flight"]
    Hit["Hits of own gun rounds"]
    Own["Missile hits and collisions on own ship"]
    Mine["Mined asteroid drops"]
    Base["Prices, equipment, hull in a base"]
  end
  subgraph SV["The server decides"]
    Test["AntiCheat tests"]
    Apply["Damage, destruction, loot"]
    Npc["NPC flight, NPC rounds, blasts, zones"]
    Dock["Docking, launch, tractor"]
    Cash["Cash, trades, missions, chat, groups"]
  end
  Fly -- position report --> Test
  Hit -- hit report --> Test
  Own -- hit and collision reports --> Test
  Mine -- mining report --> Test
  Base -- requests --> Cash
  Test --> Apply
  Npc --> Apply
  %% anchor Fly -> ClientObjDB_UpdateRemotePhysics
  %% anchor Hit -> CClientBeamGameobj::ReportCollisionToServer
  %% anchor Own -> CClientGuidedGameobj::ReportCollisionToServer
  %% anchor Mine -> CCliDynamicAsteroidGameobj::OnCollision
  %% anchor Base -> CNNInventory::BuyFromDealer
  %% anchor Test -> src/Game/Server/AntiCheat.cpp
  %% anchor Apply -> CStarSystem::MunitionCollision
  %% anchor Npc -> CSrvBullet::OnCollision
  %% anchor Dock -> AntiCheat::QueuedDockBase
  %% anchor Cash -> AntiCheat::CashChange
```

## What the split gives the player

- **No wait for the player's own actions.** The ship turns, accelerates and collides on the player's machine in the same frame as the input. The fire key launches the rounds at once ([Firing a gun](#/trail/firing-a-gun) follows one shot), and a round that touches a target on the screen counts as a hit. Nothing a player does himself in space waits for a round trip to the server.
- **Little work and traffic per player for the server.** The server runs no rounds for players' guns (below); it learns of a hit through one short report. A player's ship needs no physics of its own on the server: its server copy follows the position reports. What the server sends to each player is limited by that player's link: the observer that decides what a client is told ([[CObserver::Update]]) stops adding records when the link is 90% saturated (`BANDWIDTH_CEILING`). [The guide on ship updates](#/guide/netcode-ship-updates) describes the position reports and the updates in detail.

The price is that the server takes the client's word for the events the client decides. The original server acts on each report without a test; the decomp's tests are described under [What the decomp's server checks](#what-the-decomps-server-checks).

## A player's shot and an NPC's shot

The owner of the gun decides who simulates its rounds. The two diagrams below have the same three columns; the difference is where the round that counts flies.

A player's gun round exists on the clients only. The shooter's client fires, draws the rounds and finds the hit; the server applies it:

```mermaid
sequenceDiagram
  participant C as Shooter's client
  participant S as Server
  participant O as Other clients
  C->>C: fire key: launcher rules, rounds drawn
  C->>S: FIREWEAPON (hardpoints, aim point)
  S->>S: launcher and ammunition drawn, no round created
  S->>O: FIREWEAPON (players who see the ship)
  O->>O: rounds drawn as pictures
  C->>C: a round touches the target on this screen
  C->>S: SPMUNITIONCOLLISION (munition, attacker, object, point)
  S->>S: AntiCheat test, damage list applied
  S->>C: DAMAGEOBJECT
  S->>O: DAMAGEOBJECT
```

An NPC's gun round exists on the server, and every client draws a copy of it:

```mermaid
sequenceDiagram
  participant C as Player's client
  participant S as Server
  participant O as Other clients
  S->>S: NPC fires: launcher rules, server rounds created
  S->>C: FIREWEAPON
  S->>O: FIREWEAPON
  C->>C: rounds drawn; a touch plays a hit effect, no report
  S->>S: collision pass: a server round touches a ship
  S->>S: damage list applied
  S->>C: DAMAGEOBJECT
  S->>O: DAMAGEOBJECT
```

The server's gun creates rounds only for its own shots, and only in multiplayer. [[CSrvGun::Fire]], the path of an NPC's or a turret's shot, applies the launcher rules and then launches either guided munitions or bullets:

:::excerpt CSrvGun::Fire
from: if \(launcher->Fire\(target\) != FIRE_OK\)
to: LaunchBullets\(target\);
caption: The server's own shot: the shared launcher rules, then server rounds (multiplayer only)
:::

A player's shot takes [[CSrvGun::FireUnchecked]], which creates no bullet. [[CSrvLauncher::UseAmmo]] requires an intact launcher and enough ammunition and draws ammunition and power; the refire delay and the other rules of [[CELauncher::CanFire]] are the client's to apply.

:::excerpt CSrvGun::FireUnchecked
caption: A client's shot: ammunition used, a guided munition launched, no bullets
:::

On the client every round runs the same collision code. In multiplayer only a round of the player's own ship reports its hit ([[CClientBeamGameobj::ReportCollisionToServer]]); the rounds of NPCs and of other players play their hit effects and stay silent:

:::excerpt CClientBeamGameobj::ReportCollisionToServer
from: if \(!SinglePlayer\(\)\)
to: return;
caption: Only the shooter's client reports a gun hit
:::

On the server a round of its own reports to the same function that a client's hit report reaches. [[CSrvBullet::OnCollision]] fills the same record a client sends and hands it to [[CStarSystem::MunitionCollision]], which builds the damage list:

:::excerpt CSrvBullet::OnCollision
caption: A server round's hit, filled into the record of a client's hit report
:::

## Missiles, mines and blasts

Missiles and torpedoes are server objects for every shooter: [[CSrvGun::FireUnchecked]] launches the guided munition of a player's launcher on the server as well. The server steers them, and their proximity fuses and blasts happen there ([[CSrvGuided::Destroy]], [[CStarSystem::Explode]]); a blast damages every object in its radius, players' ships included. A missile's direct hit on a ship that a player owns is the exception: [[CSrvGuided::OnCollision]] leaves it to that player's client, which reports it ([[CClientGuidedGameobj::ReportCollisionToServer]]).

:::excerpt CSrvGuided::OnCollision
from: A player-owned object
to: return;
caption: The server leaves a missile's hit on a player's object to that player's client
:::

Mines, countermeasures and their explosions are server objects as well.

## Collisions and hazards

A collision between a player's ship and anything else (an NPC, an asteroid, a station, another player) is decided by that player's client. [[CClientGameobj::ReportCollisionToServer]] computes the damage from the two speeds and masses and reports it only when the object hit belongs to the local player. The server does the opposite: [[CSrvGameObject::OnCollision]] handles collisions between its own objects and skips any whose partner is a player's object.

The large asteroids of the Badlands destroy a ship outright; the ship owner's client reports that too ([[CCliMedAsteroidGameobj::ReportCollisionToServer]]).

Damaging zones (radiation fields, the clouds of some nebulas) are the server's: [[CSrvShip::TickZoneDamage]] adds the zone's damage rate times the ship's immersion in the zone at every step and, after the ship's first second in space, applies the sum whenever it exceeds 1% of the ship's total hit points. The position it uses is the server's copy of the ship, which follows the client's reports. `[Damage] armor_reduces_zone_damage` (default true) decides whether armour reduces this damage.

## Movement and position

A player's client sends the position, orientation, throttle and a time stamp of its own ship ([[ClientObjDB_UpdateRemotePhysics]]) whenever the server's prediction of the ship would drift from where the ship is. The server feeds the report into the remote correction of its copy of the ship and passes it to every other player in the system:

:::excerpt CStarSystem::SPObjUpdate
from: PhySys::RCSet
to: view.SendObjectUpdate
caption: A position report moves the server's copy and goes on to the other players
:::

The server never corrects a player's position. NPCs, loot, missiles and every other object of the server are simulated on the server and sent to the clients, which move them between updates.

## Damage, destruction and loot

All damage is applied on the server, whoever decided the hit: [[CStarSystem::MunitionCollision]] and [[CStarSystem::CollisionDamage]] build a [[DamageList]], the target's wrapper fills it (a shield that is up takes a munition's whole hit; otherwise the hull, a part or a piece of equipment; the [server object tree](#/tree/server-objects) holds the wrappers) and applies it. The server sends the list to every client that sees the object ([[CObserver::DamageObject]]), destroys an object whose hit points are gone and tells the clients ([[CObserver::OnObjectDestroyed]]). A client changes no hit points of its own: the health bars a player sees are the server's numbers, one round trip after the hit.

With PvP off in FLServer's configuration dialog (`g_AllowPvp`), [[CStarSystem::MunitionCollision]], [[CStarSystem::CollisionDamage]] and [[CStarSystem::Explode]] drop damage from a player's object to another player's object.

Loot is the server's from start to end. A wreck drops its loot on the server ([[CSrvEqObj::DropLoot]]); a tractor beam is driven on the server, whose [[CETractor::VerifyTarget]] tests the distance against the tractor's range and the hold space against the server's copy of the ship. When the beam has pulled a crate in ([[CSrvTractor::Notify]]), [[CStarSystem::TractorLoot]] moves it into the cargo and tells the clients.

## Mining

The small asteroids that break when shot are created by each client around its own camera; the server has none of them. When a round of the player's own ship breaks one, the client draws the chance of a drop against the zone's `dynamic_loot_difficulty` and the count between its `dynamic_loot_count` minimum and maximum, and reports the result ([[CCliDynamicAsteroidGameobj::OnCollision]]):

:::excerpt CCliDynamicAsteroidGameobj::OnCollision
from: double const roll
to: unsigned const quantity
caption: The drop chance and the count are drawn on the miner's client
:::

The server creates the loot it is told of ([[CStarSystem::SpawnMinedLoot]]). The decomp's server tests that the report fits the place and a lootable zone ([[AntiCheat::AcceptMineAsteroid]]); the chance itself it cannot see, so it measures how often a player reports against how often his guns can fire.

## Docking, launching and trade lanes

Docking is the server's decision in multiplayer. The client's dock request goes to `Content.dll`, which grants a port and puts the ship in the solar's dock queue ([Docking at a base](#/trail/docking-at-a-base)); the server lands the ship when its mount point is inside the port's docking sphere. A docking ring's ports are spheres of 40 m around `HpDockMountA` and `HpDockMountB` (`dock_ring` in `DATA/SOLAR/solararch.ini`). The stock client sends its own landing report only in single player; the decomp's server takes one in multiplayer only from a ship that is in a dock queue and inside the docking sphere, and lands it at that solar's base ([[Server::IServerImpl::Dock]]).

:::media media/netcode-authority/dock_sphere.png
caption: Planet Manhattan's docking ring from the side, the player's ship 153 m from the landing port on its approach after a dock request (single player; the geometry is the same in multiplayer). The docking spheres of 40 m around HpDockMountA and HpDockMountB lie side by side between the ring's arms; in multiplayer the server lands a ship of its dock queue once the ship's mount point is inside the sphere of its port
alt: A docking ring seen from the side with two overlapping cyan circles between its arms, and a small ship marked you to the left with a yellow arrow labelled 153 m pointing into the circles
recipe: tools/harnesses/fl_probe/scenarios/scene_dock_sphere.ini
:::

Launching is the server's as well: [[Server::IServerImpl::PlayerLaunch]] takes the launch point from the base, creates the ship from the character the server holds and gives it launch invincibility; the client then flies the launch itself, and [the guide on ship updates](#/guide/netcode-ship-updates) describes where the server's copy of the ship starts. A trade lane trip starts with the client's announcement; the server checks that the ship is the sender's, passes the lane on to the other players and stops measuring the ship's speed while it is in the lane.

## Trading, cash and cargo at a base

Inside a base the client drives trade. For a purchase it sends the server three requests in a row: the purchase, the item for the hold and the change of cash ([Buying a commodity](#/trail/buying-a-commodity)). The original server applies the amount the client asks for. The decomp's server remembers the purchase and, for a good the base sells at a fixed price, charges its own price:

```mermaid
sequenceDiagram
  participant C as Player's client (dealer screen)
  participant S as Server
  C->>C: price = market price x count
  C->>S: GFGOODBUY (base, good, count)
  S->>S: purchase noted (AntiCheat::OnGoodBuy)
  C->>S: REQADDITEM (good, cargo bay, count)
  S->>S: item added to the player's list
  S->>C: SETADDITEM
  C->>S: REQCHANGECASH (minus the client's price)
  S->>S: amount = base price x count (AntiCheat::CashChange)
  S->>C: SETCASH (the server's balance)
```

Sales are paid at the server's price for stackable goods and capped for other items; a ship purchase sets the balance, capped at what the old ship and equipment are worth. Repairs, the used price of an item up to its cap, and the equipment, cargo and hull a docked client reports are the client's numbers; [security.md](../security.md#cash) lists each case. Trades between two players are the server's: [[Server::IServerImpl::AcceptTrade]] completes a trade only when both players hold the money and the goods offered and both holds have room.

## Equipment, missions, chat and groups

Equipment is mounted in a base on the client, which tells the server the new list ([[Server::IServerImpl::ReqEquipment]], [[Server::IServerImpl::ReqAddItem]]); the server stores it as reported. The test comes at the next launch, from the original cheat detector (below).

Missions run on the server, in `Content.dll` ([A mission trigger fires](#/trail/a-mission-trigger-fires)): the offers on the job board, the objectives, the kills that count (from the server's own destruction events), and the rewards. The client contributes its acceptance, an abort, the end of a cutscene and the end of a comm line.

Chat passes through the server ([[Server_SubmitChat]]), which puts the sender's character name in front of the text and routes it to the private, local, system, universe or group recipients. The sender is the connection the packet came on, so a player cannot speak under another name. Groups are kept on the server; `[Group] max_members` (8) and `[Group] block_invites_on_mission` (true) set their limits.

## Where the split causes problems

### Lag decides some hits

Every client sees the other ships where they were a moment ago: at least the time a position report takes to reach the server and come back out, plus the time between reports. Each side decides with the picture it has.

- **A player shooting another player** hits the target where the shooter's screen shows it. The target may have turned away on his own screen and still take the hit. The decomp's range test allows for this: it logs a hit only when the target is farther than twice the gun's range plus 100 m (`[AntiCheat] hit_range_margin` 100%).
- **An NPC shooting a player** aims and hits on the server, at the server's copy of the ship, which trails the ship on the player's screen. On the player's screen an NPC's round can pass the ship while the server counts a hit, or touch it while the server counts a miss. The player's own screen has no say: the client's copy of an NPC round only plays effects.
- **Zones and tractor beams** use the server's copy as well, so a ship that has just left a radiation field on its own screen can still take its damage until the next position report reaches the server.

:::media media/netcode-authority/server_copy_lag.png
caption: The server's copy of the player's ship (red) 98 m from the ship as the player's client flies it (green), while the hostile weapons platform above them fires. For the picture only one of the client's position reports a second is let through; with every report sent the gap in the same manoeuvre stays under 2 m at loopback latency. The platform aims at and hits the server's copy
alt: A chase view of a small ship in the middle with a green box, a red box 98 m to its right joined by a red line, the weapons platform's four turrets above
recipe: tools/harnesses/fl_probe/scenarios/scene_netcode_trailing.ini
:::

### The client's word

The server cannot see what a client does not tell it. A collision, a Badlands asteroid or a missile's direct hit that the ship's own client never reports never happens on the server. A report the client does send says what the client decided: a hit at the range and rate the client claims, a position at the speed the client claims, a drop the client says it rolled. The original server acts on each of these as it arrives, and on reports a stock client never sends, such as damage to another player's object. The decomp's server narrows what a report can do to what a stock client sends; it measures the rest, logs it and leaves the judgement to the server's owner.

## What the decomp's server checks

The tests sit at the start of each handler, in [[src/Game/Server/AntiCheat.cpp]] ([[AntiCheat::AcceptMunitionCollision]], [[AntiCheat::AcceptObjCollision]], [[AntiCheat::AcceptMineAsteroid]], [[AntiCheat::AcceptObjUpdate]], [[AntiCheat::QueuedDockBase]], [[AntiCheat::CashChange]]). Each finding is one of three kinds:

| Kind | What it is | What the server does |
|---|---|---|
| Impossible | A report that the server's own data rules out for a stock client: an object that is not the sender's, a munition its ship does not carry, a system it is not in, a loot table that does not exist there, a number that is not a number | Ignores the report and logs it |
| Measured | A rate, range, speed or distance more than its margin above what the server computes | Keeps the report and logs it while `log_measured` is on |
| Observed | A report the server cannot rule out for a stock client, or a cash claim it corrects | Keeps the report, or applies its own amount, and logs it |

The hit report shows both kinds side by side. A hit by a ship that is not the sender's on an object that is not the sender's is ignored; a hit with a munition none of the ship's launchers fires is ignored; the rest is measured:

:::excerpt AntiCheat::AcceptMunitionCollision
from: bool const ownShipAttacks
to: return false;
caption: The ownership test of a hit report
:::

No finding disconnects a player. Every check leaves a stock client's game as the original plays it, and the checks run only on a multiplayer server. [security.md](../security.md) describes every check, the log lines and their limits; [network_hardening.md](../network_hardening.md) gives each report with the original's behaviour and the decomp's test.

## The original cheat detector

The original server has one test of its own: when it saves a character while the player is on a base, it compares what the player holds with what the base sells and with what he had at base entry ([[PlayerData::CheckForCheats]]). That save happens at every launch from a base, at a disconnect while docked and at a server shutdown while docked. It finds equipment better than the ship's hardpoints take, ships or items this base does not sell, a worth above the worth at base entry plus the cash the server paid since, and more cargo than the hold takes. On a finding it writes `Possible cheating detected` to the log and to `cheaters.log`, tells every player and disconnects the player. The decomp keeps it and adds one line that names the worth surplus and the added items; [security.md](../security.md#the-original-cheat-detector) has the details.

## Single player

Single player runs the same server inside the game's process, connected through `rpclocal.dll`. The split differs in two places. The server creates no rounds for any gun ([[CSrvGun::Fire]] launches bullets only in multiplayer), and the client reports every round's hit, an NPC's as well, so all gun hits are decided by the client. The report tests of `AntiCheat.cpp` and the server's cash computation do not run.

## What you can change

| Setting | Where | Effect |
|---|---|---|
| PvP | FLServer's configuration dialog (`FLServer.cfg`) | Off: no damage from a player's object to another player's object |
| `[AntiCheat] log_measured`, `hit_rate_margin`, `hit_range_margin`, `mining_rate_margin`, `speed_margin`, `teleport_margin`, `trade_distance_margin` | Server's `decomp_extended.ini` | Whether and from where measured reports are logged ([reference](../ini/decomp_extended.md#anticheat)) |
| `[AntiCheat] mining_report_distance` (2000 m) | Server | How far a mined asteroid may lie from the ship and its zone |
| `[Server] max_distance_from_origin` (750 000 m) | Server | Distance from the system's centre beyond which a player's ship is destroyed |
| `[Server] object_update_radius` (10 000 m) | Server | Distance from a player within which the server runs NPCs, guns and timers |
| `[Damage] armor_reduces_zone_damage` | Server | Armour against zone damage |
| `[Group] max_members`, `block_invites_on_mission` | Server | Group size and the mission rule |
| `[Trade] max_distance`, `[Market] max_good_price` | Client | The server expects the defaults (1500 m, 9 999 999 credits); other values produce log lines on a decomp server |

The decomp has no key that moves a decision from one side to the other: the split is part of the packets both sides exchange, and a decomp client plays on an original server and the reverse.

## Related pages

- Atlas: [Network and the server](#/atlas/network-and-server), [Projectiles, damage and shields](#/atlas/projectiles-damage-and-shields); trails [Firing a gun](#/trail/firing-a-gun), [Buying a commodity](#/trail/buying-a-commodity), [Docking at a base](#/trail/docking-at-a-base); the [server object tree](#/tree/server-objects).
- Guide: [ship updates on the wire](#/guide/netcode-ship-updates).
- Documents: [security.md](../security.md), [network_hardening.md](../network_hardening.md), [retail_bugs_fixed.md](../retail_bugs_fixed.md).
