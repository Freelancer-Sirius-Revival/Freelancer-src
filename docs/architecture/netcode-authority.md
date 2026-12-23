---
title: Multiplayer authority, client reports and server checks
summary: Which multiplayer events the player's client decides and reports to the server, which events the server simulates, and which server function checks each client report.
cover: media/netcode-authority/cover.svg
schematic: media/netcode-authority/schematic.svg
tags: [Multiplayer, Architecture]
audience:
  - contributors
  - modders
symbols:
  - CClientBeamGameobj::ReportCollisionToServer
  - CClientGuidedGameobj::ReportCollisionToServer
  - CClientGameobj::ReportCollisionToServer
  - CSrvBullet::OnCollision
  - CSrvLauncher::Fire
  - CSrvGun::Launch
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

This guide lists for each multiplayer event which side decides it, which function reports or simulates it and which function checks it on the server. The player's client decides the movement of its own ship, the hits of its own gun rounds, collisions and direct missile hits on its own objects, mined asteroid drops and the amounts of base transactions, and reports them to `Server.dll`. The server simulates NPCs, server rounds, missiles, explosions, zone damage, docking, loot, trades, missions and chat, and applies all damage.

The decomp server differs from the original in these points. All are server-side only and active only in multiplayer.

| Difference | Code | Section |
|---|---|---|
| The server checks client reports. It rejects reports that a stock client cannot send and logs values above a tolerance. These checks disconnect no player. | [[src/Game/Server/AntiCheat.cpp]] | [Report checks](#/guide/netcode-authority?section=report-checks-in-anticheat-cpp) |
| Ship commands (fire, tractor, target, equipment, cruise, thrusters, jettison and others) apply only to the sender's own ship. The original executes them for any object the client names. | [[Server::IServerImpl::FireWeapon]] | [Gun hits](#/guide/netcode-authority?section=gun-hits-client-detection-for-player-rounds-server-detection-for-npc-rounds) |
| A landing request lands the ship only inside the docking sphere of the port it is queued for. | [[Server::IServerImpl::Dock]] | [Docking](#/guide/netcode-authority?section=docking-launch-and-trade-lanes) |
| For a purchase at a base without `price_variance`, the server charges its own price times the count. It holds sale payments until the item is removed and caps the balance after a ship purchase. | [[AntiCheat::CashChange]] | [Purchases](#/guide/netcode-authority?section=purchases-sales-and-player-trades) |
| The original cheat detector writes a second log line with the excess value and the items added since base entry. | [[PlayerData::CheckForCheats]] | [Cheat detector](#/guide/netcode-authority?section=original-cheat-detector) |

[Network input hardening](../network_hardening.md#multiplayer-report-validation) lists every packet that the server or the client refuses. [Server security](../security.md) gives the finding categories, the reasons for a rejection, the limits and their settings, the cash amounts and the log lines.

## Authority by event

For each event, the tables give the side that decides it, the machines that receive the result and the check of the decomp server. [Server objects](#/tree/server-objects) lists the classes that handle these events.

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

### Flight and combat

| Event | Decided by | Recipients | Server checks |
|---|---|---|---|
| Player movement | The player's client | The server sends the position to the other players in the system. | Rejects reports for another object and invalid values. Logs speeds above cruise speed. Destroys a ship beyond `[Server] max_distance_from_origin`. |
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

The owner's client is the only source of collision damage, instant-kill asteroid destruction and direct missile hits on its objects: the server skips these events in its own collision handlers, so without the client's report they have no effect on the server.

### Loot, mining and travel

| Event | Decided by | Recipients | Server checks |
|---|---|---|---|
| Wreck loot | Server | Clients | - |
| Tractor beam pickup | Server (range, hold space, pickup) | Clients | Ignores requests for another object. |
| Asteroid mining | The miner's client selects the asteroid, rolls for the drop and sets the quantity. | The server creates the loot. | Checks system, position, loot type, quantity and report rate. |
| Docking | Server (dock queue, docking sphere) | Client | Ignores landing requests outside the assigned docking sphere. |
| Launch | Server (launch point, new ship). The owner's client reports the end. | Clients | Leaves the base when the client has not. Ignores reports about other ships and ends the launch after 120 s. |
| Base entry | Server (landing, saved base) | Client | Uses the server's base. Refuses the entry for a ship in space. |
| Trade lane entry | The player's client | The server notifies the other players. | Ignores requests for another object. |

### Bases, trades, missions and chat

| Event | Decided by | Recipients | Server checks |
|---|---|---|---|
| Purchases and sales at a base | The client sets the amount; the server replaces or caps it where it can calculate the price. | The server updates credits and inventory. | [Recalculates or caps amounts](../security.md#cash) and logs differences. |
| Equipment, cargo and hull health while docked | Client | The server stores the reported values. | [[PlayerData::CheckForCheats]] checks them when the character is saved. Logs hull health increases without a cash request. |
| Player trade | Server | Both clients | Checks who ends a request, the offered counts, funds, cargo and hold space. Uses the server's health of an offered item. Logs the distance between the ships. |
| Missions (offers, objectives, rewards) | Server (`Content.dll`) | Clients | - |
| Chat and groups | Server (routes chat, keeps groups) | Clients | The sender of a chat line is the session of the connection it arrives on. |

## Report checks in AntiCheat.cpp

The server calls a check in [[src/Game/Server/AntiCheat.cpp]] before it processes a client report: hits ([[AntiCheat::AcceptMunitionCollision]]), collisions ([[AntiCheat::AcceptObjCollision]]), instant-kill asteroids ([[AntiCheat::AcceptBadLandsCollision]]), mining ([[AntiCheat::AcceptMineAsteroid]]), movement ([[AntiCheat::AcceptObjUpdate]]), docking ([[AntiCheat::QueuedDockBase]]), the end of a launch or jump ([[AntiCheat::AcceptLaunchComplete]], [[AntiCheat::AcceptJumpInComplete]]), base entry and launch ([[AntiCheat::BaseToEnter]], [[AntiCheat::BaseToLeave]]), camera scenes ([[AntiCheat::AcceptCameraScene]]), hails ([[AntiCheat::AcceptHail]]), trades ([[AntiCheat::AcceptStopTradeRequest]], [[AntiCheat::AcceptTradeItem]], [[AntiCheat::ObserveTradeHealth]]) and transactions ([[AntiCheat::OnGoodBuy]], [[AntiCheat::CashChange]], [[AntiCheat::AcceptSetCash]]). Each check classifies a finding as impossible, measured or observed. [Player reports](../security.md#player-reports) defines the three categories and the server's response, and lists the check names of the log.

[[AntiCheat::AcceptMunitionCollision]] rejects a hit when the sender owns neither the attacking ship nor the hit object. For a hit by the sender's own ship, it rejects a munition that no launcher the ship carried since launch fires, and it counts valid hits for the rate and range measurements.

:::excerpt AntiCheat::AcceptMunitionCollision
from: const bool ownShipAttacks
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

[[CSrvLauncher::Fire]] handles shots that the server starts (NPC ships and solar guns). It applies the launcher rules, then [[CSrvGun::Launch]] creates a guided munition for a seeking munition, and bullets for any other munition only in multiplayer.

:::excerpt CSrvGun::Launch
caption: Guided munitions are created in both modes, bullets only in multiplayer.
:::

[[CSrvBullet::OnCollision]] fills the same `SPMunitionCollisionInfo` record as a client hit report and passes it to [[CStarSystem::MunitionCollision]], which builds the damage list for both paths.

:::excerpt CSrvBullet::OnCollision
caption: A server round fills the same impact record as a client hit report.
:::

> **Original bug, fixed in the decomp:** [GA-073](../retail_bugs_fixed.md#ga-073)
>
> A client does not see the shots, lights and effects of a weapons platform or other solar that a mission creates while the player is in the system, but its shots hit. In the decomp the server sends the equipment of the solar, which also works with original clients.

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

[[Server::IServerImpl::SPMunitionCollision]] passes the report through [[AntiCheat::AcceptMunitionCollision]] to [[CStarSystem::MunitionCollision]]. For hits of the sender's own ship, the check logs the hit rate, the range and the impact point as measured; [Settings](../security.md#settings) gives the limits.

:::media media/netcode-authority/fight_deciders.png
caption: Multiplayer fight with a weapons platform that the server spawns. Green: rounds of the player's ship; the player's client detects their hits. Red: rounds of the platform; the server detects their hits.
alt: A ship trading fire with a weapons platform; green and red callouts identify who checks each projectile for impact.
recipe: tools/harnesses/fl_probe/scenarios/scene_netcode_fight.ini
:::

## Missiles, mines and countermeasures

The server simulates missiles and torpedoes of all shooters; for a player shot, [[CSrvGun::FireUnchecked]] creates them. The server steers them and tests their proximity fuses. [[CSrvGuided::Destroy]] calls [[CStarSystem::Explode]], which applies the blast to all objects in its radius, unless a countermeasure destroyed the missile.

> **Original bug, fixed in the decomp:** [GA-206](../retail_bugs_fixed.md#ga-206)
>
> On a multiplayer server with uneven frame times, missiles turn and fly faster than their limits and can miss their target.

[[CSrvGuided::OnCollision]] reports direct hits on objects without an owner player and skips hits on player-owned objects. For these, the owner's client reports the hit through [[CClientGuidedGameobj::ReportCollisionToServer]], which in multiplayer reports only hits on objects of the local player. [[AntiCheat::AcceptMunitionCollision]] accepts such a report and logs it as observed when the attacker carries no launcher of the munition; the launcher can have been destroyed while the missile flew.

:::excerpt CSrvGuided::OnCollision
from: OwnerPlayer\(\) != NO_CLIENT_ID
to: return;
caption: The server skips missile hits on player-owned objects; the owner's client reports them.
:::

Mines and countermeasures of players and NPCs are server objects: `CSrvMineDropper::Launch` and `CSrvCounterMeasureDropper::Launch` create them, and the server simulates their explosions.

## Collisions, instant-kill asteroids and zone damage

The player's client detects collisions with NPCs, asteroids, stations and other players. [[CClientGameobj::ReportCollisionToServer]] calculates the damage from the relative speed and the masses of both objects and, in multiplayer, reports only damage to objects of the local player. [[AntiCheat::AcceptObjCollision]] rejects a report for an object of another player and a negative or non-finite damage value. On the server, [[CSrvGameObject::OnCollision]] calculates collision damage between server objects and skips collisions with player-owned objects.

An asteroid whose `asteroid` line in the `[Cube]` section of an asteroid field file has the flag `instant_kill` destroys a ship on contact. The ship owner's client reports the destruction through [[CCliMedAsteroidGameobj::ReportCollisionToServer]], and [[CStarSystem::BadlandsCollision]] destroys the object unless it is invincible. No stock asteroid field sets the flag.

The server calculates radiation and nebula cloud damage from its copy of the ship's position. Each update, [[CSrvShip::TickZoneDamage]] adds the zone's damage rate times the ship's immersion times the update time to a total. When the ship has existed for more than one second and the total exceeds 1% of its total hit points, it applies the total and clears it. An invincible ship takes no zone damage. `[Damage] armor_reduces_zone_damage` (default true) divides the hull share by the armour's hit point scale.

## Movement reports

[[ClientObjDB_UpdateRemotePhysics]] sends the player ship's position, orientation, throttle and timestamp at the intervals described in [ship updates](#/guide/netcode-ship-updates). [[Server::IServerImpl::SPObjUpdate]] passes the report through [[AntiCheat::AcceptObjUpdate]] and `PlayerData::CheckPositionBound`, which destroys a ship farther than `[Server] max_distance_from_origin` (750,000 m) from the system centre. [[CStarSystem::SPObjUpdate]] moves the server's copy and sends the update to the other players in the system that have the ship created. The owner keeps flying locally. For NPCs, loot and missiles, the server runs the simulation and clients predict motion between updates. The server runs AI, solar guns, fuses and timers for objects within `[Server] object_update_radius` (10,000 m) of a player ship, and for docking solars at any distance ([reference](../ini/decomp_extended.md#server)).

[[AntiCheat::AcceptObjUpdate]] rejects a report for an object that is not the sender's ship or with invalid values, and logs the average speed and the step between two reports as measured. [Player reports](../security.md#player-reports) and the [SPOBJUPDATE row](../network_hardening.md#multiplayer-report-validation) give the conditions and [Settings](../security.md#settings) the limits.

[[CObserver::Update]] stops sending updates to a client while its link saturation is 0.9 or more, which is an average of 1,800 queued bytes over three one-second samples ([bandwidth limit](#/guide/netcode-ship-updates?section=bandwidth-limit-per-client)).

## Damage, destruction and loot

The server applies all damage. [[CStarSystem::MunitionCollision]] and [[CStarSystem::CollisionDamage]] build a [[DamageList]]. The target's [server wrapper](#/tree/server-objects) assigns projectile damage to an active shield or, when the shield is down, to the hull, a part or equipment. [[CObserver::DamageObject]] sends the result to each player in the system who sees the object. When the object has no hit points left, [[CObserver::OnObjectDestroyed]] sends its destruction.

With PvP off in FLServer's configuration dialog (stored in `FLServer.cfg`), [[CStarSystem::MunitionCollision]], [[CStarSystem::CollisionDamage]] and [[CStarSystem::Explode]] skip damage from a player's object to another player's object.

The server creates wreck loot through [[CSrvEqObj::DropLoot]]. For a tractor beam, [[CETractor::VerifyTarget]] checks range and hold space for one unit. When the tractor arm's time is up, [[CSrvTractor::Notify]] calls [[CStarSystem::TractorLoot]], which moves the loot into the hold and notifies the clients.

## Mining

Each client creates small breakable asteroids near its camera. When a round of the local player's ship destroys one, [[CCliDynamicAsteroidGameobj::OnCollision]] takes the lootable zone at the camera position, rolls for a drop with probability 1 / `dynamic_loot_difficulty` and sends `MineAsteroid`. The quantity is the `dynamic_loot_count` minimum plus a random share of the range divided by the asteroid detail scale (0.5 to 1, from the client's asteroid detail option), so below full detail it can exceed the maximum, up to twice the maximum less the minimum.

:::excerpt CCliDynamicAsteroidGameobj::OnCollision
from: const double roll
to: const unsigned quantity
caption: The mining client rolls for the drop and calculates the quantity.
:::

[[AntiCheat::AcceptMineAsteroid]] accepts a quantity up to that bound and checks the system, the distance from the ship and the loot of the zone ([MINEASTEROID row](../network_hardening.md#multiplayer-report-validation)). [[CStarSystem::SpawnMinedLoot]] then creates the drop. Because the server cannot repeat the client's roll, it checks no single drop roll and measures the report rate instead ([limit](../security.md#settings)).

## Docking, launch and trade lanes

In multiplayer, `Content.dll` assigns a port and adds the ship to the [docking queue](#/trail/docking-at-a-base), and the server lands the ship when its mount point enters the docking sphere of that port. A docking ring has two 40 m spheres at `HpDockMountA` and `HpDockMountB` (`dock_ring` in `DATA/SOLAR/solararch.ini`). The original client sends a landing request only in single player. In multiplayer, [[Server::IServerImpl::Dock]] calls [[AntiCheat::QueuedDockBase]], which accepts the request only when the ship is inside the docking sphere of a port it is queued for, and lands the ship at that solar's base instead of the base in the request.

:::media media/netcode-authority/dock_sphere.png
caption: Docking ring of Planet Manhattan with the 40 m docking spheres at HpDockMountA and HpDockMountB. The ship is 357 m from the sphere of HpDockMountA. Captured in single player; the spheres are the same in multiplayer.
alt: Two cyan spheres mark HpDockMountA and HpDockMountB. The approaching ship is 357 m away.
recipe: tools/harnesses/fl_probe/scenarios/scene_dock_sphere.ini
:::

[[Server::IServerImpl::PlayerLaunch]] selects the base's launch point, creates the ship from the saved character and, for a launch from an object, grants launch invincibility. The client flies the launch; [ship updates](#/guide/netcode-ship-updates) gives the initial position of the server's copy. At trade lane entry, the client reports the lane; [[Server::IServerImpl::GoTradelane]] ignores a report for another ship, notifies the other players and stops the speed measurements until 10 s after the lane exit.

## Purchases, sales and player trades

When a player [buys a commodity](#/trail/buying-a-commodity), [[CNNInventory::BuyFromDealer]] sends three requests in this order: the purchase, the cargo and the cash change. The [economy guide](#/guide/economy-and-dealers?section=market-price-of-a-good-at-a-base) documents the price. The original server applies the client's amount. The decomp server records the purchase in [[AntiCheat::OnGoodBuy]], and [[AntiCheat::CashChange]] replaces the client's amount with the base price times the count when it can calculate the price ([conditions](../security.md#cash)).

```mermaid
sequenceDiagram
  participant C as Player's client (dealer screen)
  participant S as Server
  C->>C: price = market price × count
  C->>S: GFGOODBUY (base, good, count)
  S->>S: purchase recorded (AntiCheat::OnGoodBuy)
  C->>S: REQADDITEM (good, cargo bay, count)
  S->>S: item added to the player's list
  S->>C: SETADDITEM
  C->>S: REQCHANGECASH (minus the client's price)
  S->>S: amount = base price × count (AntiCheat::CashChange)
  S->>C: SETCASH (the server's balance)
```

For a sale, [[AntiCheat::CashChange]] holds the cash gain, and [[AntiCheat::AcceptRemoveItem]] pays it when the client's `GFGOODSELL` is followed by the removal of the same item in the same number. The server refuses any other removal after a `GFGOODSELL` and sends the client its equipment list again. [[AntiCheat::AcceptSetCash]] accepts a new balance only directly after the purchase of a ship package and caps it. [Cash](../security.md#cash) gives the amounts and the values the client still controls.

> **Original bug, fixed in the decomp:** [GA-285](../retail_bugs_fixed.md#ga-285)
>
> A changed client can announce the sale of one item and remove another one or a different number of units. The server pays the amount that the client asks for.

A player asks for a trade with `RequestTrade`, and the other player accepts with a `RequestTrade` in return. `StopTradeRequest` ends a request. It names the player whose request ends: the client sends the ID of its own player to withdraw a request and the ID of the other player to refuse one. [[AntiCheat::AcceptStopTradeRequest]] accepts only these two.

[[AntiCheat::AcceptTradeItem]] refuses an offered item with a count of 0 or below. [[Server::IServerImpl::AcceptTrade]] checks, once both players have accepted, that each offer is within the player's cash and cargo and that both holds have space.

> **Original bugs, fixed in the decomp:** [GA-253](../retail_bugs_fixed.md#ga-253), [GA-254](../retail_bugs_fixed.md#ga-254)
>
> A changed client can end the trade request of any player on the server. It can also offer a negative count of a commodity and so receive goods that the other player has not offered. The decomp server refuses both.

## Equipment, missions, chat and groups

While docked, the client sets the equipment list through [[Server::IServerImpl::ReqEquipment]] and [[Server::IServerImpl::ReqAddItem]]. In multiplayer the server accepts these requests only after the player entered a base, stores the list, and checks it in [[PlayerData::CheckForCheats]] when it saves the character. It refuses goods for which the player's reputation is too low ([required reputation](../security.md#required-reputation)).

The decomp server refuses a negative count of a commodity. In Freelancer 1.1 a changed client can use it to hide other goods from this check.

On the server, `Content.dll` manages mission offers, objectives, confirmed kills and rewards through [mission triggers](#/trail/a-mission-trigger-fires). The client reports acceptance, cancellation and the end of cutscenes and dialogue.

[[Server_SubmitChat]] puts the sender's name in front of the text and sends it to the private, local, system, universe or group recipients. The network layer passes the session of the connection that the packet arrived on as the sender, so a player cannot send under another name. The server keeps the groups; `[Group] max_members` (8) and `[Group] block_invites_on_mission` (true) set their limits.

## Original cheat detector

[[PlayerData::CheckForCheats]] runs in the original and the decomp in multiplayer when the server saves a docked character. It checks the equipment, cargo and net worth that the docked client reported and the server stored. When a check fails, the server disconnects the player. [Original cheat detector](../security.md#original-cheat-detector) gives the save points, the conditions and the log lines (the decomp adds one).

> **Original bugs, fixed in the decomp:** [GA-160](../retail_bugs_fixed.md#ga-160), [GA-209](../retail_bugs_fixed.md#ga-209), [GA-210](../retail_bugs_fixed.md#ga-210), [GA-237](../retail_bugs_fixed.md#ga-237)
>
> The detector disconnects honest players in four cases:
>
> - **GA-160.** The player buys the same ship type again.
> - **GA-209.** The player buys two ships in one visit.
> - **GA-210.** The player sells loot of a random mission or leaves it with the ship dealer.
> - **GA-237.** Credits, ship and equipment are worth more than 999,999,999 together and the player has paid a bribe in the bar.

## Latency effects of client authority

Position reports arrive after the ship has moved, so the position used for a hit depends on who fired.

- Player rounds: the shooter's client tests against the target position it draws; a turn of the target that is still in transit is not included. The [range limit](../security.md#settings) of the hit check allows for this difference.
- NPC rounds: the server tests against its predicted player position. The client's copy of the round only draws effects, so a near miss on the client can be a hit on the server.
- Zone damage and tractor beams: both use the server's position, so zone damage can continue after the ship has left the zone on the client.

After 5 s of steering, the server's copy of a ship was 1.8 m from the client's position in a [test](#/guide/netcode-ship-updates?section=test-capture-one-position-report-per-second), and 58.3 m with at most one report per second.

## Single player

Single player runs the server in the client process and passes messages through `rpclocal.dll`. [[CSrvGun::Launch]] creates bullets only in multiplayer, so the single-player client reports every gun hit, including NPC hits. The checks in `AntiCheat.cpp`, the server's price calculation and [[PlayerData::CheckForCheats]] return at once in single player.
