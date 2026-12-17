---
title: Multiplayer authority, client reports and server checks
summary: Which multiplayer events the player's client decides and reports to the server, which events the server simulates, and which checks the decomp server applies to each client report in addition to the original cheat detector.
cover: media/netcode-authority/cover.svg
tags: [Multiplayer, Architecture]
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
  - AntiCheat::CashChange
  - Server::IServerImpl::Dock
depends_on: []
pipeline_test: false
---

## Scope

In multiplayer, the player's client decides the movement of its own ship, the hits of its own gun rounds, collisions and direct missile hits on its own objects, mined asteroid drops and the amounts of base transactions, and reports them to `Server.dll`. The server simulates NPCs, server rounds, missiles, explosions, zone damage, docking, loot, trades, missions and chat, and applies all damage. This guide lists for each event which side decides it, which function reports or simulates it and which check the server applies; it is for contributors who change a client report or a server handler, and for modders who run a server and need to know which client data it accepts.

The decomp server differs from the original in these points. All are server-side only and active only in multiplayer.

| Difference | Code | Section |
|---|---|---|
| The server checks client reports. It rejects reports that a stock client cannot send and logs values above a tolerance. It disconnects no player. | [[src/Game/Server/AntiCheat.cpp]] | [Report checks](#/guide/netcode-authority?section=report-checks-in-anticheat-cpp) |
| Ship commands (fire, tractor, target, equipment, cruise, thrusters, jettison and others) apply only to the sender's own ship. The original executes them for any object the client names. | [[Server::IServerImpl::FireWeapon]] | [Gun hits](#/guide/netcode-authority?section=gun-hits-client-detection-for-player-rounds-server-detection-for-npc-rounds) |
| A landing request lands the ship only inside the docking sphere of the port it is queued for. | [[Server::IServerImpl::Dock]] | [Docking](#/guide/netcode-authority?section=docking-launch-and-trade-lanes) |
| For a purchase at a base without `price_variance`, the server charges its own price times the count. It holds sale payments until the item is removed and caps the balance after a ship purchase. | [[AntiCheat::CashChange]] | [Purchases](#/guide/netcode-authority?section=purchases-sales-and-player-trades) |
| The original cheat detector writes a second log line with the excess value and the items added since base entry. | [[PlayerData::CheckForCheats]] | [Cheat detector](#/guide/netcode-authority?section=original-cheat-detector) |

[Packet validation](../network_hardening.md) lists the original behaviour and the decomp check of every packet; [server security](../security.md) describes the log lines and their settings.

## Authority by event

| Event | Decided by | Recipients | Server checks |
|---|---|---|---|
| Player movement | The player's client | The server sends the position to the other players in the system. | Rejects reports for another object and invalid position, time or orientation values. Logs speeds above cruise speed, as a two-second average and between two reports. Destroys a ship beyond `[Server] max_distance_from_origin`. |
| NPC movement | Server (AI and physics) | Clients that see the object | - |
| Player gunfire | The player's client | The server notifies players who see the ship. | Ignores the request for another object. Checks the launcher and the ammunition and deducts ammunition and power. |
| Player gun round hit | The shooter's client | The server applies damage. | Rejects hits on objects of other players by rounds not fired by the sender's ship and hits with a munition that the sender's ship cannot fire. Logs hit rate, range and impact point above a tolerance. |
| NPC gun round hit | Server | Clients draw the rounds and receive damage updates. | - |
| Missile or torpedo hit | Server, except direct hits on player-owned objects | The owner's client reports direct hits on its objects. | Rejects reports for objects of other players. Logs an attacker that carries no launcher for the munition. |
| Missile, mine or countermeasure explosion | Server | Clients | - |
| Player collision | The player's client, from speeds and masses | Server | Rejects reports for objects of other players and negative or non-finite damage values. |
| NPC collision | Server | Clients | - |
| Destruction by an instant-kill asteroid | The ship owner's client | Server | Rejects reports for objects of other players. |
| Radiation and cloud damage | Server, from its copy of the ship's position | Clients | - |
| Shield, hull and equipment damage; destruction | Server | Clients that see the object | - |
| Wreck loot | Server | Clients | - |
| Tractor beam pickup | Server (range, hold space, pickup) | Clients | Ignores requests for another object. |
| Asteroid mining | The miner's client selects the asteroid, rolls for the drop and sets the quantity. | The server creates the loot. | Checks system, position, loot type, quantity and report rate. |
| Docking | Server (dock queue, docking sphere) | Client | Ignores landing requests outside the assigned docking sphere. |
| Launch | Server (launch point, new ship) | Clients | - |
| Trade lane entry | The player's client | The server notifies the other players. | Ignores requests for another object. |
| Purchases and sales at a base | The client sets the amount; the server replaces or caps it where it can calculate the price. | The server updates credits and inventory. | [Recalculates or caps amounts](../security.md#cash) and logs differences. |
| Equipment, cargo and hull health while docked | Client | The server stores the reported values. | [[PlayerData::CheckForCheats]] checks them when the character is saved. Logs hull health increases without a cash request. |
| Player trade | Server | Both clients | Checks funds, cargo and hold space. Logs a distance above 1,500 m plus `[AntiCheat] trade_distance_margin`. |
| Missions (offers, objectives, rewards) | Server (`Content.dll`) | Clients | - |
| Chat and groups | Server (routes chat, keeps groups) | Clients | The sender of a chat line is the session of the connection it arrives on. |

The owner's client is the only source of collision damage, instant-kill asteroid destruction and direct missile hits on its objects: the server skips these events in its own collision handlers, so without the client's report they have no effect on the server.

```mermaid
flowchart LR
  subgraph CL["Client simulation"]
    Fly["Own ship's flight"]
    Hit["Hits of own gun rounds"]
    Own["Missile hits and collisions on own objects"]
    Mine["Mined asteroid drops"]
    Base["Prices, equipment and hull at a base"]
  end
  subgraph SV["Server simulation"]
    Test["AntiCheat checks"]
    Apply["Damage, destruction, loot"]
    Npc["NPC flight, NPC rounds, explosions, zones"]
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

## Report checks in AntiCheat.cpp

Each server handler calls a check in [[src/Game/Server/AntiCheat.cpp]] before it processes a client report: hits ([[AntiCheat::AcceptMunitionCollision]]), collisions ([[AntiCheat::AcceptObjCollision]]), instant-kill asteroids ([[AntiCheat::AcceptBadLandsCollision]]), mining ([[AntiCheat::AcceptMineAsteroid]]), movement ([[AntiCheat::AcceptObjUpdate]]), docking ([[AntiCheat::QueuedDockBase]]) and transactions ([[AntiCheat::CashChange]], [[AntiCheat::AcceptSetCash]]). Every check returns at once in single player.

| Category | Meaning | Server response |
|---|---|---|
| Impossible | A report that the stock client cannot send: it contradicts ownership, equipment, system or loot data, or contains an invalid number. | Rejects and logs the report. |
| Measured | A rate, speed or distance exceeds the calculated limit plus a tolerance. | Accepts the report. Logs it when `[AntiCheat] log_measured` is true (default). |
| Observed | The report can be legitimate, or the server calculated a different transaction amount. | Logs the difference and accepts the report or substitutes the calculated amount. |

A rejected report changes nothing on the server. No check disconnects a player, and the stock client sends none of the reports that are rejected. [Server security](../security.md) gives the log format and its rate limits.

[[AntiCheat::AcceptMunitionCollision]] rejects a hit when the sender owns neither the attacking ship nor the hit object. For a hit by the sender's own ship, it rejects a munition that no launcher the ship carried since launch fires, and it counts valid hits for the rate and range measurements.

:::excerpt AntiCheat::AcceptMunitionCollision
from: bool const ownShipAttacks
to: return false;
caption: A hit report is rejected when the sender owns neither the attacker nor the hit object.
:::

## Gun hits: client detection for player rounds, server detection for NPC rounds

The shooter's client detects the hits of its own gun rounds; the server detects the hits of NPC rounds. The client processes [gunfire](#/trail/firing-a-gun) in the frame of the player's input and draws the impact at once; the target's health bar changes when the server's `DAMAGEOBJECT` arrives.

```mermaid
sequenceDiagram
  participant C as Shooter's client
  participant S as Server
  participant O as Other clients
  C->>C: fire key: launcher rules, rounds created
  C->>S: FIREWEAPON (hardpoints, aim point)
  S->>S: Check launcher, deduct ammunition and power
  S->>O: FIREWEAPON (players who see the ship)
  O->>O: Draw rounds
  C->>C: Detect collision with target
  C->>S: SPMUNITIONCOLLISION (munition, attacker, object, point)
  S->>S: AntiCheat check, damage list applied
  S->>C: DAMAGEOBJECT
  S->>O: DAMAGEOBJECT
```

```mermaid
sequenceDiagram
  participant C as Player's client
  participant S as Server
  participant O as Other clients
  S->>S: NPC fires: launcher rules, server rounds created
  S->>C: FIREWEAPON
  S->>O: FIREWEAPON
  C->>C: Draw rounds and hit effects, no hit report
  S->>S: Collision pass: a server round touches a ship
  S->>S: Damage list applied
  S->>C: DAMAGEOBJECT
  S->>O: DAMAGEOBJECT
```

### Server rounds for NPC shots

[[CSrvGun::Fire]] handles shots that the server starts (NPC ships and solar guns). It applies the launcher rules, then creates a guided munition for a seeking munition, and bullets for any other munition only in multiplayer.

:::excerpt CSrvGun::Fire
from: if \(launcher->Fire\(target\) != FIRE_OK\)
to: LaunchBullets\(target\);
caption: CSrvGun::Fire checks the launcher, then creates guided munitions in both modes and bullets only in multiplayer.
:::

[[CSrvBullet::OnCollision]] fills the same `SPMunitionCollisionInfo` record as a client hit report and passes it to [[CStarSystem::MunitionCollision]], which builds the damage list for both paths.

:::excerpt CSrvBullet::OnCollision
caption: A server round fills the same impact record as a client hit report.
:::

### Player shots and client hit reports

[[Server::IServerImpl::FireWeapon]] ignores the request when the named object is not the sender's ship. For a client's shot, [[CSrvEqObj::FireWeapons]] calls [[CSrvGun::FireUnchecked]]: [[CSrvLauncher::UseAmmo]] returns false when the launcher or the ship is destroyed or, in multiplayer, when the ammunition is missing; otherwise it deducts ammunition and power in multiplayer. `FireUnchecked` creates a guided munition for a seeking munition and no bullets. The client applies the refire delay and the other [[CELauncher::CanFire]] rules.

:::excerpt CSrvGun::FireUnchecked
caption: For a player shot the server deducts ammunition and creates only guided munitions.
:::

All rounds use the same client collision code. In multiplayer, [[CClientBeamGameobj::ReportCollisionToServer]] reports a hit only when the round's owner is the local player's ship; rounds of NPCs and other players produce effects only.

:::excerpt CClientBeamGameobj::ReportCollisionToServer
from: if \(!SinglePlayer\(\)\)
to: return;
caption: In multiplayer the client reports a gun hit only for rounds of the player's own ship.
:::

[[Server::IServerImpl::SPMunitionCollision]] passes the report through [[AntiCheat::AcceptMunitionCollision]] to [[CStarSystem::MunitionCollision]]. For hits of the sender's own ship, the check logs as measured:

| Measurement | Logged when | Setting |
|---|---|---|
| Hit rate | Hits in 10 s exceed 11 s times the projectiles per second of all the ship's launchers, times (1 + margin). | `[AntiCheat] hit_rate_margin` (100%) |
| Range | The distance from the ship to the hit object's surface on the server exceeds the range of the ship's guns for this munition times (1 + margin), plus 100 m. | `[AntiCheat] hit_range_margin` (100%) |
| Impact point | The reported point is farther from the hit object's centre than its radius times (1 + margin), plus 100 m. | `[AntiCheat] hit_range_margin` (100%) |

:::media media/netcode-authority/fight_deciders.png
caption: Multiplayer fight with a weapons platform that the server spawns. Green: rounds of the player's ship; the player's client detects their hits. Red: rounds of the platform; the server detects their hits.
alt: A ship trading fire with a weapons platform; green and red callouts identify who checks each projectile for impact.
recipe: tools/harnesses/fl_probe/scenarios/scene_netcode_fight.ini
:::

## Missiles, mines and countermeasures

The server simulates missiles and torpedoes of all shooters; for a player shot, [[CSrvGun::FireUnchecked]] creates them. The server steers them and tests their proximity fuses. [[CSrvGuided::Destroy]] calls [[CStarSystem::Explode]], which applies the blast to all objects in its radius, unless a countermeasure destroyed the missile.

[[CSrvGuided::OnCollision]] reports direct hits on objects without an owner player and skips hits on player-owned objects. For these, the owner's client reports the hit through [[CClientGuidedGameobj::ReportCollisionToServer]], which in multiplayer reports only hits on objects of the local player. [[AntiCheat::AcceptMunitionCollision]] accepts such a report and logs it as observed when the attacker carries no launcher of the munition; the launcher can have been destroyed while the missile flew.

:::excerpt CSrvGuided::OnCollision
from: A player-owned object
to: return;
caption: The server skips missile hits on player-owned objects; the owner's client reports them.
:::

Mines and countermeasures of players and NPCs are server objects: `CSrvMineDropper::Launch` and `CSrvCounterMeasureDropper::Launch` create them, and the server simulates their explosions.

## Collisions, instant-kill asteroids and zone damage

The player's client detects collisions with NPCs, asteroids, stations and other players. [[CClientGameobj::ReportCollisionToServer]] calculates the damage from the relative speed and the masses of both objects and, in multiplayer, reports only damage to objects of the local player. [[AntiCheat::AcceptObjCollision]] rejects a report for an object of another player and a negative or non-finite damage value. On the server, [[CSrvGameObject::OnCollision]] calculates collision damage between server objects and skips collisions with player-owned objects.

An asteroid whose `asteroid` line in the `[Cube]` section of an asteroid field file has the flag `instant_kill` destroys a ship on contact. The ship owner's client reports the destruction through [[CCliMedAsteroidGameobj::ReportCollisionToServer]], and [[CStarSystem::BadlandsCollision]] destroys the object unless it is invincible. No stock asteroid field sets the flag.

The server calculates radiation and nebula cloud damage from its copy of the ship's position. Each update, [[CSrvShip::TickZoneDamage]] adds the zone's damage rate times the ship's immersion times the update time to a total. When the ship has existed for more than one second and the total exceeds 1% of its total hit points, it applies the total and clears it. An invincible ship takes no zone damage. `[Damage] armor_reduces_zone_damage` (default true) divides the hull share by the armour's hit point scale.

## Movement reports

[[ClientObjDB_UpdateRemotePhysics]] sends the player ship's position, orientation, throttle and timestamp at the intervals described in [ship updates](#/guide/netcode-ship-updates). [[Server::IServerImpl::SPObjUpdate]] passes the report through [[AntiCheat::AcceptObjUpdate]] and `PlayerData::CheckPositionBound`, which destroys a ship farther than `[Server] max_distance_from_origin` from the system centre. [[CStarSystem::SPObjUpdate]] moves the server's copy and sends the update to the other players in the system that have the ship created. The owner keeps flying locally. For NPCs, loot and missiles, the server runs the simulation and clients predict motion between updates.

[[AntiCheat::AcceptObjUpdate]] rejects a report for an object that is not the sender's ship and a report with a non-finite position or time or an orientation quaternion whose squared length is outside 0.81 to 1.21. It logs as measured:

| Measurement | Logged when | Setting |
|---|---|---|
| Speed | The average speed over at least 2 s exceeds cruise speed times (1 + margin). | `[AntiCheat] speed_margin` (100%) |
| Step | The distance between two reports exceeds cruise speed times their time difference times (1 + margin), plus 50 m. | `[AntiCheat] teleport_margin` (100%) |

The server measures neither in a trade lane nor for 10 s after a launch, a trade lane, a jump or a landing.

[[CObserver::Update]] stops sending updates to a client while its link saturation is 0.9 or more, which is an average of 1,800 queued bytes over three one-second samples ([bandwidth limit](#/guide/netcode-ship-updates?section=bandwidth-limit-per-client)).

## Damage, destruction and loot

The server applies all damage. [[CStarSystem::MunitionCollision]] and [[CStarSystem::CollisionDamage]] build a [[DamageList]]. The target's [server wrapper](#/tree/server-objects) assigns projectile damage to an active shield or, when the shield is down, to the hull, a part or equipment. [[CObserver::DamageObject]] sends the result to each player in the system who sees the object. When the object has no hit points left, [[CObserver::OnObjectDestroyed]] sends its destruction.

With PvP off in FLServer's configuration dialog (`g_AllowPvp`), [[CStarSystem::MunitionCollision]], [[CStarSystem::CollisionDamage]] and [[CStarSystem::Explode]] skip damage from a player's object to another player's object.

The server creates wreck loot through [[CSrvEqObj::DropLoot]]. For a tractor beam, [[CETractor::VerifyTarget]] checks range and hold space for one unit. When the tractor arm's time is up, [[CSrvTractor::Notify]] calls [[CStarSystem::TractorLoot]], which moves the loot into the hold and notifies the clients.

## Mining

Each client creates small breakable asteroids near its camera. When a round of the local player's ship destroys one, [[CCliDynamicAsteroidGameobj::OnCollision]] takes the lootable zone at the camera position, rolls for a drop with probability 1 / `dynamic_loot_difficulty` and sends `MineAsteroid`. The quantity is the `dynamic_loot_count` minimum plus a random share of the range divided by the asteroid detail scale (0.5 to 1, from the client's asteroid detail option), so below full detail it can exceed the maximum, up to twice the maximum less the minimum.

:::excerpt CCliDynamicAsteroidGameobj::OnCollision
from: double const roll
to: unsigned const quantity
caption: The mining client rolls for the drop and calculates the quantity.
:::

[[AntiCheat::AcceptMineAsteroid]] rejects the report unless the player is in space in the reported system, the asteroid is within `[AntiCheat] mining_report_distance` (2,000 m) of the ship, and a lootable zone of the system within that distance drops the reported loot in a quantity from its minimum to twice its maximum less the minimum. [[CStarSystem::SpawnMinedLoot]] then creates the drop. Because the server cannot repeat the client's roll, it logs as measured when the reports in 10 s exceed the ship's firing rate by more than `[AntiCheat] mining_rate_margin`.

## Docking, launch and trade lanes

In multiplayer, `Content.dll` assigns a port and adds the ship to the [docking queue](#/trail/docking-at-a-base), and the server lands the ship when its mount point enters the docking sphere of that port. A docking ring has two 40 m spheres at `HpDockMountA` and `HpDockMountB` (`dock_ring` in `DATA/SOLAR/solararch.ini`). The original client sends a landing request only in single player. In multiplayer, [[Server::IServerImpl::Dock]] calls [[AntiCheat::QueuedDockBase]], which accepts the request only when the ship is inside the docking sphere of a port it is queued for, and lands the ship at that solar's base instead of the base in the request.

:::media media/netcode-authority/dock_sphere.png
caption: Docking ring of Planet Manhattan with the 40 m docking spheres at HpDockMountA and HpDockMountB. The ship is 357 m from the sphere of HpDockMountA. Captured in single player; the spheres are the same in multiplayer.
alt: Two cyan spheres mark HpDockMountA and HpDockMountB. The approaching ship is 357 m away.
recipe: tools/harnesses/fl_probe/scenarios/scene_dock_sphere.ini
:::

[[Server::IServerImpl::PlayerLaunch]] selects the base's launch point, creates the ship from the saved character and, for a launch from an object, grants launch invincibility. The client flies the launch; [ship updates](#/guide/netcode-ship-updates) gives the initial position of the server's copy. At trade lane entry, the client reports the lane; [[Server::IServerImpl::GoTradelane]] ignores a report for another ship, notifies the other players and stops the speed measurements until 10 s after the lane exit.

## Purchases, sales and player trades

When a player [buys a commodity](#/trail/buying-a-commodity), [[CNNInventory::BuyFromDealer]] sends three requests in this order: the purchase, the cargo and the cash change. The original server applies the client's amount. The decomp server records the purchase in [[AntiCheat::OnGoodBuy]], and [[AntiCheat::CashChange]] replaces the client's amount with the base price times the count when the base has no `price_variance` (no stock base sets it) and the price is at most 9,999,999 credits.

```mermaid
sequenceDiagram
  participant C as Player's client (dealer screen)
  participant S as Server
  C->>C: price = market price x count
  C->>S: GFGOODBUY (base, good, count)
  S->>S: purchase recorded (AntiCheat::OnGoodBuy)
  C->>S: REQADDITEM (good, cargo bay, count)
  S->>S: item added to the player's list
  S->>C: SETADDITEM
  C->>S: REQCHANGECASH (minus the client's price)
  S->>S: amount = base price x count (AntiCheat::CashChange)
  S->>C: SETCASH (the server's balance)
```

For a sale, the server holds the cash gain until the client's `GFGOODSELL` and the removal of the item. It pays a stackable good at the base price times the count and caps other items at the higher of the full and the used price. [[AntiCheat::AcceptSetCash]] accepts a new balance only directly after the purchase of a ship package and caps it. The client still calculates repairs and used prices within these limits and reports equipment, cargo and hull health. [Transaction checks](../security.md#cash) gives the details.

For a player trade, [[Server::IServerImpl::AcceptTrade]] checks, once both players have accepted, that each offer is within the player's cash and cargo and that both holds have space.

## Equipment, missions, chat and groups

While docked, the client sets the equipment list through [[Server::IServerImpl::ReqEquipment]] and [[Server::IServerImpl::ReqAddItem]]. In multiplayer the server accepts these requests only after the player entered a base, stores the list, and checks it in [[PlayerData::CheckForCheats]] when it saves the character.

On the server, `Content.dll` manages mission offers, objectives, confirmed kills and rewards through [mission triggers](#/trail/a-mission-trigger-fires). The client reports acceptance, cancellation and the end of cutscenes and dialogue.

[[Server_SubmitChat]] puts the sender's name in front of the text and sends it to the private, local, system, universe or group recipients. The network layer passes the session of the connection that the packet arrived on as the sender, so a player cannot send under another name. The server keeps the groups; `[Group] max_members` (8) and `[Group] block_invites_on_mission` (true) set their limits.

## Original cheat detector

[[PlayerData::CheckForCheats]] runs in the original and the decomp in multiplayer when the server saves a docked character, at launch, disconnect or server shutdown. It checks equipment compatibility, local availability, cargo capacity and the change in net worth since arrival, allowing for payments the server made during the visit. When a check fails, the server writes `Possible cheating detected` to the server log and `cheaters.log`, sends a message to all players and disconnects the player. The decomp writes a second log line with the value above the earned cash and the items added since base entry. See [original cheat detector](../security.md#original-cheat-detector).

## Latency effects of client authority

Position reports arrive after the ship has moved, so the position used for a hit depends on who fired.

- **Player rounds.** The shooter's client tests against the target position it draws; a turn of the target that is still in transit is not included. At the default `[AntiCheat] hit_range_margin` of 100%, the server logs hits beyond twice the gun range plus 100 m.
- **NPC rounds.** The server tests against its predicted player position. The client's copy of the round only draws effects, so a near miss on the client can be a hit on the server.
- **Zone damage and tractor beams.** Both use the server's position, so zone damage can continue after the ship has left the zone on the client.

Distance between the client's position and the server's copy after 5 s of the same steering inputs ([test capture](#/guide/netcode-ship-updates?section=test-capture-one-position-report-per-second)):

| Report timing | Distance |
|---|---|
| Normal timing | 1.8 m |
| At most one report per second (test setting) | 58.3 m |

## Single player

Single player runs the server in the client process and passes messages through `rpclocal.dll`. [[CSrvGun::Fire]] creates bullets only in multiplayer, so the single-player client reports every gun hit, including NPC hits. The checks in `AntiCheat.cpp`, the server's price calculation and [[PlayerData::CheckForCheats]] return at once in single player.

## Multiplayer settings

| Setting | Where | Effect |
|---|---|---|
| PvP | FLServer's configuration dialog (`FLServer.cfg`) | Off: no damage from a player's object to another player's object |
| `[AntiCheat] log_measured`, `hit_rate_margin`, `hit_range_margin`, `mining_rate_margin`, `speed_margin`, `teleport_margin`, `trade_distance_margin` | Server's `decomp_extended.ini` | Whether the server logs measured values and how far they can exceed the limits ([reference](../ini/decomp_extended.md#anticheat)) |
| `[AntiCheat] mining_report_distance` (2000 m) | Server | Maximum distance of a mined asteroid from the ship and from its loot zone |
| `[Server] max_distance_from_origin` (750 000 m) | Server | Distance from the system centre beyond which the server destroys a player's ship |
| `[Server] object_update_radius` (10 000 m) | Server | Distance from a player ship within which the server updates NPCs, guns and timers |
| `[Damage] armor_reduces_zone_damage` (true) | Server | Armour reduces zone damage to the hull |
| `[Group] max_members` (8), `block_invites_on_mission` (true) | Server | Group size; no invitation for a player on a group mission |
| `[Trade] max_distance` (1500 m), `[Market] max_good_price` (9 999 999 credits) | Client | The server assumes the defaults; other values produce log lines on a decomp server |

[Server objects](#/tree/server-objects) lists the classes that handle these events. The [commodity purchase](#/trail/buying-a-commodity) and [docking](#/trail/docking-at-a-base) trails follow single requests across the network.
