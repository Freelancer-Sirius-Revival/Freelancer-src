---
title: Multiplayer client and server authority
summary: Learn which events the client simulates, which decisions the server makes and how the decomp validates reports.
cover: media/netcode-authority/cover.svg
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

## Client reports and server decisions

In multiplayer, the shooter's client decides whether a player's gun round hits. The server checks impacts from NPC rounds and applies damage in both cases. This split explains how a shot can appear to miss on the target's screen and still cause damage.

The examples follow movement, combat, docking and trade through the client and server. They show which reports the original server trusted and where the decomp rejects invalid requests or logs unusual rates, ranges and speeds.

:::media media/netcode-authority/fight_deciders.png
caption: A player fighting a weapons platform: player rounds (green) use client hit detection, while platform rounds (red) are checked on the server and sent to the client.
alt: A ship trading fire with a weapons platform; green and red callouts identify who checks each projectile for impact.
recipe: tools/harnesses/fl_probe/scenarios/scene_netcode_fight.ini
:::

## Authority by event

In the table, *ignored* means the [server checks](../security.md) reject a report. *Logged* means the server accepts the report and records the discrepancy, subject to the logging settings.

| Event | Authority | Recipients | Server checks |
|---|---|---|---|
| Player movement | The player's client | The server relays positions to nearby players. | Rejects invalid position, time or orientation values and reports for other ships. Logs excessive speed over two seconds or between updates. Destroys ships beyond `[Server] max_distance_from_origin`. |
| An NPC flies | Server (AI and physics) | The clients that see it | - |
| Player gunfire | The player's client | The server notifies players who can see the ship. | Verifies ownership, checks the launcher and ammunition and deducts ammunition and power. |
| Player projectile hit | The shooter's client | The server applies damage. | Rejects unrelated hits and ammunition that the firing player cannot use. Checks hit rate, range and impact point. |
| NPC projectile hit | Server | Clients display projectiles and receive damage updates. | - |
| Missile or torpedo impact | Server, except direct hits on player ships | The affected player's client reports direct hits to the server. | Rejects reports for other players' ships. Logs discrepancies between launcher and munition types. |
| A missile, mine or countermeasure explodes | Server | Clients | - |
| Player collision | The player's client, using speed and mass | Server | Rejects reports for other objects and negative or non-finite damage values. |
| Two NPC objects collide | Server | Clients | - |
| Destruction by a Badlands asteroid | The ship owner's client | Server | Rejects reports for other objects. |
| A damaging zone (radiation, cloud) hurts a ship | Server, from its copy of the ship's position | Clients | - |
| Shield, hull and equipment damage; destruction | Server | Clients that see the object | - |
| Loot drops from a wreck | Server | Clients | - |
| A tractor beam picks up loot | Server (range, hold space, the pull) | Clients | The server ignores requests for another player's ship. |
| Asteroid mining | The miner's client selects the asteroid, rolls for loot and determines quantity. | The server creates the loot. | Checks system, location, loot type, quantity and report rate. |
| A ship docks | Server (dock queue, docking sphere) | Client | The server ignores landing reports outside the assigned docking sphere. |
| A ship launches | Server (launch point, new ship) | Clients | - |
| A ship enters a trade lane | The player's client announces it | Server, which passes it on | The server ignores requests for another player's ship. |
| Purchases and sales at a base | The client proposes a price. The server verifies it when possible. | The server updates credits and inventory. | The server [recalculates or caps amounts](../security.md#cash) and logs discrepancies. |
| Equipment, cargo and hull health while docked | Client | The server stores the reported values. | The original cheat detector checks the next launch. The server logs unexplained increases in hull health. |
| Player trade | Server | Both clients | Checks funds, inventory and cargo space. Monitors distance against the 1,500 m trade limit plus tolerance. |
| Missions (offers, objectives, rewards) | Server (`Content.dll`) | Clients | - |
| Chat and groups | Server (routes chat, keeps groups) | Clients | The sender of a chat line is the connection it came on. |

The server validates incoming reports before applying their effects to the simulation.

```mermaid
flowchart LR
  subgraph CL["Client simulation"]
    Fly["Own ship's flight"]
    Hit["Hits from player gunfire"]
    Own["Missile hits and collisions on own ship"]
    Mine["Mined asteroid drops"]
    Base["Prices, equipment and hull at a base"]
  end
  subgraph SV["Server simulation"]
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

## Latency and server workload

- **Local input response.** The client handles steering, acceleration, collisions and [gunfire](#/trail/firing-a-gun) in the input frame. A player can register a hit before the server receives the report.
- **Server workload.** The server receives player movement and hit reports instead of simulating each player's flight and gun rounds. [[CObserver::Update]] stops adding records when a connection reaches 90% of its bandwidth limit (`BANDWIDTH_CEILING`). See [Ship position synchronisation](#/guide/netcode-ship-updates).

The decomp adds [validation](#server-validation-in-the-decomp) to reports the original server trusted.

## Player and NPC hit detection

For player gunfire, clients simulate the rounds. The shooter's client detects the hit and sends a report to the server, which applies damage.

```mermaid
sequenceDiagram
  participant C as Shooter's client
  participant S as Server
  participant O as Other clients
  C->>C: fire key: launcher rules, rounds drawn
  C->>S: FIREWEAPON (hardpoints, aim point)
  S->>S: Check launcher, deduct ammunition and power
  S->>O: FIREWEAPON (players who see the ship)
  O->>O: Draw projectiles
  C->>C: Detect collision with target
  C->>S: SPMUNITIONCOLLISION (munition, attacker, object, point)
  S->>S: AntiCheat test, damage list applied
  S->>C: DAMAGEOBJECT
  S->>O: DAMAGEOBJECT
```

For NPC gunfire, the server simulates the rounds and detects collisions. Clients draw local copies.

```mermaid
sequenceDiagram
  participant C as Player's client
  participant S as Server
  participant O as Other clients
  S->>S: NPC fires: launcher rules, server rounds created
  S->>C: FIREWEAPON
  S->>O: FIREWEAPON
  C->>C: Draw rounds and play hit effects without reporting hits
  S->>S: collision pass: a server round touches a ship
  S->>S: damage list applied
  S->>C: DAMAGEOBJECT
  S->>O: DAMAGEOBJECT
```

In multiplayer the server creates bullets only for shots it initiates. [[CSrvGun::Fire]] applies the launcher checks for NPCs and turrets, then creates the guided munition or bullets.

:::excerpt CSrvGun::Fire
from: if \(launcher->Fire\(target\) != FIRE_OK\)
to: LaunchBullets\(target\);
caption: Server-side launcher checks and multiplayer projectile creation
:::

For a player shot, [[CSrvGun::FireUnchecked]] skips bullet creation. [[CSrvLauncher::UseAmmo]] checks launcher integrity and ammunition, then deducts ammunition and power. The client handles refire delays and the other [[CELauncher::CanFire]] rules.

:::excerpt CSrvGun::FireUnchecked
caption: The server tracks ammunition and creates guided projectiles for player shots.
:::

All rounds use the same client collision code. In multiplayer, [[CClientBeamGameobj::ReportCollisionToServer]] reports hits only for the local player's rounds. Rounds from NPCs and other players produce visual effects locally.

:::excerpt CClientBeamGameobj::ReportCollisionToServer
from: if \(!SinglePlayer\(\)\)
to: return;
caption: Only the shooter's client reports a gun hit
:::

[[CSrvBullet::OnCollision]] records server-detected hits in the same format as client reports. Both paths call [[CStarSystem::MunitionCollision]] to build the damage list.

:::excerpt CSrvBullet::OnCollision
caption: Server and client hits share the same impact record.
:::

## Missiles, mines and blasts

The server simulates missiles and torpedoes for all shooters. [[CSrvGun::FireUnchecked]] creates guided projectiles for player shots. The server steers them, checks their proximity fuses and applies blast damage to all objects in range through [[CSrvGuided::Destroy]] and [[CStarSystem::Explode]]. For a direct hit on a player ship, [[CSrvGuided::OnCollision]] defers to the owner's client, which reports the impact through [[CClientGuidedGameobj::ReportCollisionToServer]].

:::excerpt CSrvGuided::OnCollision
from: A player-owned object
to: return;
caption: Missile impacts on player-owned objects are checked by the owning client
:::

Mines, countermeasures and their explosions are server objects as well.

## Collisions and hazards

The player's client detects collisions with NPCs, asteroids, stations and other players. [[CClientGameobj::ReportCollisionToServer]] calculates damage from the speeds and masses of both objects and reports only damage to locally owned objects. On the server, [[CSrvGameObject::OnCollision]] handles collisions between server objects and skips collisions involving player objects.

A large Badlands asteroid destroys a ship on contact. The ship owner's client reports the destruction through [[CCliMedAsteroidGameobj::ReportCollisionToServer]].

The server calculates damage from radiation and nebula clouds using its latest estimate of the ship's position. Each tick, [[CSrvShip::TickZoneDamage]] multiplies the zone's damage rate by the ship's immersion and adds the result to a running total. After the first second in space, the server applies accumulated damage whenever it exceeds 1% of the ship's hit points. By default `[Damage] armor_reduces_zone_damage` lets armour reduce this damage.

## Movement and position

In multiplayer, the owning client runs physics for its own ship and sends position, orientation, throttle and timestamp reports ([[ClientObjDB_UpdateRemotePhysics]]) whenever its trajectory diverges from prediction. [[CStarSystem::SPObjUpdate]] moves the server's copy via remote correction and relays the report to observing clients without ever correcting the owner's position; NPCs, loot and missiles are simulated on the server and dead-reckoned on clients. See [Ship position synchronization](#/guide/netcode-ship-updates) for the packet layout, `SPObjUpdate` excerpt, pacing rules and view distances.

## Damage, destruction and loot

The server applies all damage. [[CStarSystem::MunitionCollision]] and [[CStarSystem::CollisionDamage]] build a [[DamageList]]. The target's [server wrapper](#/tree/server-objects) assigns projectile damage to an active shield or, if the shield is down, to the hull, a part or equipment. [[CObserver::DamageObject]] sends the result to clients in view. If the object runs out of hit points, [[CObserver::OnObjectDestroyed]] announces its destruction. Health bars reflect the server's values, so a client-reported hit takes a round trip to appear.

With PvP off in FLServer's configuration dialog (`g_AllowPvp`), [[CStarSystem::MunitionCollision]], [[CStarSystem::CollisionDamage]] and [[CStarSystem::Explode]] drop damage from a player's object to another player's object.

The server creates wreck loot through [[CSrvEqObj::DropLoot]]. For tractor beams, [[CETractor::VerifyTarget]] checks range and available cargo space. Once [[CSrvTractor::Notify]] confirms pickup, [[CStarSystem::TractorLoot]] transfers the crate to the hold and notifies clients.

## Mining

Each client creates small, breakable asteroids near its camera. When a local shot destroys one, [[CCliDynamicAsteroidGameobj::OnCollision]] rolls for a drop using the zone's `dynamic_loot_difficulty`, selects a quantity within `dynamic_loot_count` and reports the result.

:::excerpt CCliDynamicAsteroidGameobj::OnCollision
from: double const roll
to: unsigned const quantity
caption: Mining client rolls for drop probability and quantity
:::

[[AntiCheat::AcceptMineAsteroid]] checks the location and loot against nearby zones before [[CStarSystem::SpawnMinedLoot]] creates the drop. The server cannot reproduce the client's random roll, so it compares the report rate with the ship's firing rate.

## Docking, launching and trade lanes

In multiplayer, `Content.dll` assigns a port and adds the ship to the [docking queue](#/trail/docking-at-a-base). The server lands the ship when its mount point enters the assigned docking sphere. A docking ring has two 40 m spheres centred on `HpDockMountA` and `HpDockMountB` (`dock_ring` in `DATA/SOLAR/solararch.ini`). The original client sends landing reports only in single player. In multiplayer, [[Server::IServerImpl::Dock]] checks both the queue and the assigned sphere and uses the base associated with the port.

:::media media/netcode-authority/dock_sphere.png
caption: Planet Manhattan has two ports. A queued ship must bring its mount point inside the assigned 40 m sphere before the server lands it.
alt: Two cyan spheres mark HpDockMountA and HpDockMountB. The approaching ship is 357 m away.
recipe: tools/harnesses/fl_probe/scenarios/scene_dock_sphere.ini
:::

[[Server::IServerImpl::PlayerLaunch]] selects the base's launch point, creates the ship from the saved character and grants temporary invincibility. The client flies the launch. See [ship updates](#/guide/netcode-ship-updates) for the initial position of the server's copy. At trade lane entry, the client reports the lane. The server verifies ownership, notifies other players and pauses speed measurements during transit.

## Trading, cash and cargo at a base

When a player [buys a commodity](#/trail/buying-a-commodity), the client sends three requests in order. It records the purchase, requests the cargo and asks the server to deduct credits. The original server accepts the client's amount. The decomp records the purchase and calculates its own total for goods sold at a fixed price.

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

The server calculates resale prices for stackable goods and caps payments for other items. It also caps the balance after buying a ship. The client still calculates repairs and used prices within those limits and reports equipment, cargo and hull health. See [transaction checks](../security.md#cash) for details. For player trades, [[Server::IServerImpl::AcceptTrade]] verifies funds, ownership and available cargo space on both sides.

## Equipment, missions, chat and groups

While docked, the client updates mounted equipment through [[Server::IServerImpl::ReqEquipment]] and [[Server::IServerImpl::ReqAddItem]]. The server stores the reported list. The original cheat detector checks it at launch.

On the server, `Content.dll` manages mission offers, objectives, confirmed kills and rewards through [mission triggers](#/trail/a-mission-trigger-fires). The client reports acceptance, cancellation and the end of cutscenes and dialogue.

Chat passes through the server ([[Server_SubmitChat]]), which puts the sender's character name in front of the text and routes it to the private, local, system, universe or group recipients. The sender is the connection the packet came on, so a player cannot speak under another name. Groups are kept on the server; `[Group] max_members` (8) and `[Group] block_invites_on_mission` (true) set their limits.

## Client authority limitations

### Latency and hit detection

Movement reports arrive after the ship has moved. The position used for hit detection depends on who fired.

- **Player fire.** The shooter's client checks against the target it draws. A turn on the target's own screen may still be in transit. At the default `[AntiCheat] hit_range_margin` of 100%, the decomp logs hits beyond twice the gun range plus 100 m.
- **NPC fire.** The server checks its predicted player position. The local projectile supplies visual effects, so a visible near miss can still register as a hit.
- **Zone damage and tractor beams.** Both use the server position. Damage can continue after the player appears to leave a radiation field.

The [ship synchronization comparison](#/guide/netcode-ship-updates) compares normal turns with a probe test that limits outgoing position reports to one per second.

### Trust in client reports

The server relies on the ship owner's client to report collision damage, Badlands asteroid destruction and direct missile hits. Without a report, the server cannot reconstruct these events. The original server also trusted the reported movement, hits and mining results. The decomp rejects reports that contradict server data and logs unusual measurements for administrators to review.

## Server validation in the decomp

Each handler calls a check in [[src/Game/Server/AntiCheat.cpp]] before processing the report. The main checks cover hits ([[AntiCheat::AcceptMunitionCollision]]), collisions ([[AntiCheat::AcceptObjCollision]]), mining ([[AntiCheat::AcceptMineAsteroid]]), movement ([[AntiCheat::AcceptObjUpdate]]), docking ([[AntiCheat::QueuedDockBase]]) and transactions ([[AntiCheat::CashChange]]).

| Category | Meaning | Server response |
|---|---|---|
| Impossible | The report contradicts ownership, equipment, system or loot data, or contains an invalid number. | Rejects and logs the report. |
| Measured | A rate, speed or distance exceeds the calculated limit plus a tolerance. | Accepts the report and logs it if `log_measured` is enabled. |
| Observed | The report could be legitimate, or the server calculated a different transaction amount. | Logs the discrepancy and accepts the report or substitutes the calculated amount. |

For example, the server rejects a hit if the sender owns neither the attacker nor the target. For shots from the sender's own ship, it also checks whether the ship carries a compatible launcher. Valid reports still contribute to rate and distance measurements.

:::excerpt AntiCheat::AcceptMunitionCollision
from: bool const ownShipAttacks
to: return false;
caption: Ownership checks for incoming hit reports
:::

These multiplayer checks preserve compatibility with the original client and do not disconnect players. See [server logs](../security.md) for reporting limits and [packet validation](../network_hardening.md) for the individual checks.

## Original cheat detector

Both versions run [[PlayerData::CheckForCheats]] when saving a docked character at launch, disconnect or server shutdown. It checks equipment compatibility, local availability, cargo capacity and changes in net worth since arrival, allowing for payments the server made during the visit. If a check fails, the server logs `Possible cheating detected` in the server log and `cheaters.log`, alerts all players and disconnects the affected player. The decomp also logs excess value and newly acquired items. See [original cheat detector](../security.md#original-cheat-detector).

## Single player

Single player hosts the server inside the client process and passes messages through `rpclocal.dll`. [[CSrvGun::Fire]] creates bullets only in multiplayer, so the single-player client reports every gun hit, including NPC hits. The multiplayer report checks in `AntiCheat.cpp` and server-side price calculations are disabled.

## Multiplayer settings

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

The packet format determines which side handles each event. This division is fixed to keep decomp clients and servers compatible with their original counterparts.

## Related pages

- Systems: [Network and the server](#/atlas/network-and-server), [Projectiles, damage and shields](#/atlas/projectiles-damage-and-shields); trails [Firing a gun](#/trail/firing-a-gun), [Buying a commodity](#/trail/buying-a-commodity), [Docking at a base](#/trail/docking-at-a-base); the [server object tree](#/tree/server-objects).
- Guide: [ship updates on the wire](#/guide/netcode-ship-updates).
- Documents: [security.md](../security.md), [network_hardening.md](../network_hardening.md), [retail_bugs_fixed.md](../retail_bugs_fixed.md).
