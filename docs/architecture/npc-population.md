---
title: NPC population spawning and lifetimes (New York, Li01)
summary: How Content.dll spawns NPC formations around players from the encounter entries of the zones in a system INI file, where it places them, and when it removes them. New York (Li01) is the example throughout.
cover: media/npc-population/cover.svg
schematic: media/npc-population/schematic.svg
tags: [AI, Star systems, Modding]
audience:
  - modders
  - contributors
symbols:
  - CSpacePop
  - CSpacePop::PopulateArrival
  - CollectSpacePopZones
  - ZonePopulation::RollSpawnChance
  - PlaceSpawnFormation
  - CSystemInfo::SpawnTradeLaneAttack
  - SpacePopSpheresOfSystem
  - CSystemInfo::UpdateNpcShipLives
depends_on: []
pipeline_test: false
---

## Scope

This guide documents how `Content.dll` spawns NPC ships around players from the `encounter` entries of the zones in a system INI file and when it removes them, with New York (`LI01/li01.ini`) as example. [Population keys](#/guide/system-anatomy?section=population-keys) in the system INI guide documents the zone keys that set the population.

| Part | Code | Section |
|---|---|---|
| Heartbeat and arrival passes around players | [[CSpacePop]], [[ZonePopulation::RollSpawnChance]], [[CSpacePop::PopulateArrival]] | [NPC spawning](#/guide/npc-population?section=npc-spawning) |
| Spawn positions of a formation | [[PlaceSpawnFormation]] | [Formation placement](#/guide/npc-population?section=formation-placement) |
| Trade lane traffic, lane attacks and mission spawns | [[CSystemInfo::SpawnTradeLaneAttack]] | [Trade lane traffic](#/guide/npc-population?section=trade-lane-traffic-and-lane-attacks) |
| Population exclusion spheres | [[SpacePopSpheresOfSystem]] | [Population exclusion spheres](#/guide/npc-population?section=population-exclusion-spheres) |
| Flight of a trader or patrol after the spawn | [[CTradeGuide::Start]], [[CPatrolGuide::Start]] | [Guides](#/guide/npc-population?section=guides-after-the-spawn) |
| NPC lifetimes and removal | [[CSystemInfo::UpdateNpcShipLives]] | [NPC lifetimes](#/guide/npc-population?section=npc-lifetimes-and-despawning) |

The decomp fixes [GA-054](#/guide/random-mission-spawn-fixes) in this code (server-side only, always active): in the original, a population exclusion sphere blocks spawns at its coordinates in every system.

Where the original can crash on missing encounter data, the decomp logs an error and continues ([Missing encounter data](#/guide/npc-population?section=missing-encounter-data)). The `[SpacePop]`, `[NpcSpawn]`, `[NpcLife]`, `[TradeLaneAttack]`, `[RandomMission]`, `[Visibility]` and `[Server]` keys in this guide are settings of [decomp_extended.ini](../ini/decomp_extended.md).

## NPC spawning

[[CSpacePop]] in `Content.dll` spawns the population, the NPC ships that the `encounter` entries of the zones around each player create independently of missions. It runs two kinds of pass:

- **Heartbeat pass**: every 3 s (`[SpacePop] heartbeat_interval`), [[CSpacePop::PopulatePlayers]] runs one pass for each player in flight outside a trade lane.
- **Arrival pass**: when a player launches, arrives through a gate or hole, or enters a trade lane, [[CSpacePop::PopulateArrival]] fills the zones around the arrival point.

```mermaid
sequenceDiagram
  participant Timer as Heartbeat (3 s)
  participant Pop as CSpacePop
  participant Zones as CollectSpacePopZones
  participant ZP as ZonePopulation
  participant Enc as EncounterParameters
  participant Place as PlaceSpawnFormation
  participant Sys as CSystemInfo
  Timer->>Pop: PopulatePlayers, for each player in flight
  Pop->>Zones: zones at the ship, near it, ahead of it
  Zones-->>Pop: lists, or blocked by a density 0 zone
  Pop->>Pop: player outside every exclusion sphere?
  Pop->>ZP: Populate, zone by zone until one spawns
  ZP->>ZP: RollSpawnChance
  ZP->>Enc: Spawn, encounter drawn by chance
  Enc->>Enc: faction, battle and density checks
  Enc->>Place: where the formation appears
  Place-->>Enc: plan and positions
  Enc->>Sys: CreateNpcShips
```

### Eligible population zones

[[CollectSpacePopZones]] builds three lists of populated zones around the player.

| List | Zones | Pass |
|---|---|---|
| At the ship | Every path zone that contains the ship, and the smallest other zone that contains it. A trade lane zone counts as the smallest. | When a zone of this list has `density = 0`, the pass stops. |
| Nearby | `population_additive` zones within 2,000 m (`[SpacePop] near_zone_distance`) that are not in the first list, up to 20 | |
| Ahead | `population_additive` zones in a 70 by 55 degree view cone within 4,000 m | Single player and heartbeat passes only. The pass uses a point 5,000 m ahead of the ship and one third of each zone's `density` as the limit. |

### Formation spawn probability

[[CSpacePop::PopulateZones]] tries the zones of the three lists in order and stops after the first zone that spawns a formation. The population limit is the highest `density` among the zones at the ship; a nearby zone replaces it with its own `density` when the limit is below 0.6 times that density. [[ZonePopulation::RollSpawnChance]] counts the NPC ships near the player and converts the remaining capacity into a spawn probability.

:::excerpt ZonePopulation::RollSpawnChance
from: unsigned int limit = maxDensity;
to: RandomUnit\(\) < chance;
caption: Spawn probability from unused density and zone repopulation settings
:::

For a single zone at the ship, the chance per pass is `(density - nearby ships) / repop_time`, clamped to 0–1. With four NPCs in the eastern Badlands, the chance drops from 6/17 to 2/17. The mean wait is computed as the 3 s heartbeat interval divided by the chance per pass, for an empty zone and successful placement on each winning roll.

| Li01 zone | density | repop_time | Chance per pass | Mean wait for the first formation (computed) |
|---|---|---|---|---|
| `Zone_Li01_Tradelane_3` (a lane) | 6 | 15 | 0.40 | 7.5 s |
| `Zone_Li01_pop_badlands_east` | 6 | 17 | 0.35 | 8.5 s |
| `Zone_Li01_Badlands_Nebula` | 5 | 20 | 0.25 | 12 s |
| `Zone_Li01_path_navy6_1` (a patrol path) | 3 | 90 | 0.033 | 90 s |

After a successful roll, [[ZonePopulation::Populate]] selects encounters by weight until one spawns. [[EncounterParameters::Spawn]] enforces `max_battle_size`, `relief_time` and `density_restriction` ([[EncounterParameters::CheckDensityRestrictions]]). In single player it also skips factions that are hostile to the player while a mission has set `Act_HostileClamp = true`.

### NPC spawning on arrival

[[CSpacePop::PopulateArrival]] uses the highest `density` among the zones at the ship or 0.6 times the `density` of a nearby zone as the limit, whichever is higher; in multiplayer it subtracts the NPC ships within 9,200 m. It divides the limit among the zones in inverse proportion to their `repop_time`. [[ZonePopulation::PopulateUpTo]] checks the count between formations, so the last formation can take a zone over its share.

For a trade lane entry the arrival point is 1,200 m beyond the exit ring (`[SpacePop] lane_end_populate_distance`). In single player, the leader of a formation spawned by an arrival pass starts with a 76 s lifetime.

### Formation placement

An encounter file lists the arrival methods of each formation (`arrival = all, -tradelane, -object_jump_gate` in `area_defend.ini`). [[PlaceSpawnFormation]] draws a random slot and scans forward to the next enabled method, wrapping at the end. Each method is tried once; a dock launch attempt disables all dock methods. When every method fails, the formation is not spawned. An arrival pass allows `cruise` for every formation. For a formation without `behavior = patrol_path` it also allows `buzz` and excludes `tradelane`.

| Method | `arrival` value | Where the formation appears |
|---|---|---|
| Trade lane | `tradelane` | Out of a lane, 3,750 m past an entry ring at least 5,000 m from the spawn point |
| Dock launch | `object_station`, `object_docking_ring`, `object_jump_gate`, `object_capital` (`object_all`) | Launched from such an object within 2,700 m of the spawn point (4,000 m for ships that use moorings) |
| Cruise | `cruise` | During flight, 2,500–2,550 m from the player's predicted position 5 s ahead, within 250 m vertically. On arrival, 100–1,875 m from the player |
| Buzz | `buzz` | 2,500 m away on a flyby course |

For a heartbeat spawn, [[PlaceCruising]] rejects points inside any population exclusion sphere or within 2,500 m of any player. The point must also clear every ship by about 300 m. A formation with `behavior = patrol_path` is placed on the zone's [patrol path](#/guide/system-anatomy?section=patrol-paths).

:::excerpt FindSphereCruiseRoute
from: radius = \(float\)\(RandomUnit\(\) \* SPAWN_RADIUS_JITTER \+ s_SpawnRadius\);
to: spheres->push_back\(around\);
caption: Cruise formations spawn between 2,500 and 2,550 m from the player's predicted position on a heartbeat.
:::

Multiplayer clients see NPC ships within 6,500 m (`[Visibility] npc_view_distance`), so a player can see the ships of a heartbeat pass appear. With the original's 2,500 m they come into view at the visibility limit.

:::media media/system-anatomy/ships_player_annotated.png
caption: 6 km around the player at the end of a flight. Cyan: the 2,500 m spawn radius of heartbeat passes. Orange: the 1,875 m outer limit of arrival passes.
alt: Two circles around the player's ship, labelled formation boxes near the circles and white dots just outside the outer circle
recipe: tools/harnesses/fl_probe/scenarios/scene_system_overview.ini
:::

:::media media/system-anatomy/spawn_bubble.mp4
caption: 40 s flight south beside the Manhattan lane with a 1 s heartbeat ([SpacePop] heartbeat_interval, default 3 s). White rings mark NPC ships created in the last 3 s, near the 2,500 m sphere. White dots mark the points where NPC ships were created.
recipe: tools/harnesses/fl_probe/scenarios/scene_spawn_bubble.ini
:::

### Trade lane traffic and lane attacks

Li01's `tradelane_trade_transport`, `tradelane_trade_freighter` and `tradelane_armored_prisoner` encounters use `arrival = tradelane` and `behavior = trade`. Transports leave a lane and visit targets near its far end. They can then return to the opposite end or move to another lane within 20 km.

On lane entry, [[CSystemInfo::SpawnTradeLaneAttack]] can spawn a hostile formation ahead of the player. Each lane rolls at most once every 180 s, with the highest `tradelane_attack` value among the nearby patrol zones with hostile factions as the chance (5–60% in Li01). The target ring must be at least two rings ahead, with no player within 5,000 m. The attackers spawn 1,400 m from the ring along the lane (`[TradeLaneAttack] attacker_distance`). Missions disable attacks with `Act_RpopTLAttacksEnabled`.

### Mission spawns

[Story missions](#/guide/mission-scripting) create ships and stations with `Act_SpawnShip`, `Act_SpawnFormation` and `Act_SpawnSolar`. They suspend the population with `Act_RandomPop` and restrict hostile encounters with `Act_HostileClamp` and `Act_RpopAttClamp`.

[Random missions](#/guide/random-mission-spawn-fixes) spawn their ships when a mission player is within 2,500 m of the target or main battle position (`[RandomMission] ship_spawn_range`) and their solars within 7,500 m (`solar_spawn_range`).

A story mission can also own encounters: a [`[MsnRandEnc]`](../ini/missions.md#msnrandenc) section creates ships near the player while the encounter is enabled. `Act_EnableEnc` resets and enables it, and `Act_DisableEnc` disables it.

### Guides after the spawn

`behavior` in an [encounter file](../ini/ai-and-encounters.md) selects the guide of the ships. A guide gives its ship orders, and each time the ship has finished them, [[CContentGuide::OnDirectivesDone]] asks for the next ones. The code is in `src/Game/Content/Guides`.

| `behavior` | Class | Flight |
|---|---|---|
| `trade` | [[CTradeGuide]] | Flies to its destination through the trade lanes, docks, waits 20 to 30 s, launches and flies back with another good. The states are `TradeGuideState`. |
| `patrol_path` | [[CPatrolGuide]] | Flies along the points of a patrol path, docks at the end, waits and flies back. The states are `PatrolGuideState`. |
| `wander` | [[CWanderGuide]] | Flies to random free points around it, inside the zone of the encounter. |
| `nothing` | [[CNothingGuide]] | Waits. |

A guide without a dock at its destination turns back at once. During the flight, the [[CCargoScanRoute]] of a patrol can interrupt the route: it follows a ship nearby, scans its cargo and demands the goods in `scan_for_cargo` of the patrol's faction. Its steps are `CargoScanState`.

> **Original bug, fixed in the decomp:** [GA-280](../retail_bugs_fixed.md#ga-280)
>
> The leader of a patrol with several ships scans no cargo after its first landing.

Missions use two more guides, which a [`[MetaBehavior]`](../ini/missions.md#metabehavior) section creates: [[CGotoGuide]] leads the player to a point and [[CDockGuide]] leads the player to a dock and docks there.

### Population exclusion spheres

A population exclusion sphere stops heartbeat and arrival passes for a player inside it, and the spawn point of a formation must lie outside every sphere. Story scripts add a sphere with `Act_RandomPopSphere ... off` and remove it with `... on`. When a mission player comes within 10 km of a random mission's target or main battle position, [[CRmProximityTrigger]] adds a sphere of radius 10,000 m around it.

Random missions store their system ID in the sphere. [[SpacePopSpheresOfSystem]] returns the spheres of the player's system and the spheres with system ID 0, which `Act_RandomPopSphere` adds. [GA-054](#/guide/random-mission-spawn-fixes?section=ga-054-population-exclusion-spheres-have-no-system-id) documents the fix and its test capture. `[NpcSpawn] exclusion_spheres = false` disables all sphere tests.

> **Original bug, fixed in the decomp:** [GA-054](../retail_bugs_fixed.md#ga-054)
>
> A sphere has no system ID, so it blocks population spawns at its coordinates in every system.

:::media media/system-anatomy/exclusion_gap_annotated.png
caption: Spawn points of 180 s of population around a stationary player, with a 1,200 m exclusion sphere 2,500 m east of the player. No white spawn point lies inside the sphere. Test zone with density 40 and a 1 s heartbeat.
alt: A cyan circle around the player ringed with white dots except where an orange circle overlaps it on the right, NPC ships scattered inside
recipe: tools/harnesses/fl_probe/scenarios/scene_exclusion_gap.ini
:::

### Missing encounter data

> **Original bugs, fixed in the decomp:** [crash offsets](../crash_offsets.md)
>
> The game can crash when encounter data is missing.

The decomp logs an error in `FLSpew.txt` and continues.

| Data | Decomp behaviour |
|---|---|
| `encounter` with no matching `[EncounterParameters]` entry | [[ZonePopulation::ParseValue]] skips the encounter and its `faction` lines. |
| `patrol_path` formation without a path | The formation is not spawned ([Patrol paths](#/guide/system-anatomy?section=patrol-paths)). |
| First ship line of a formation gives no ship | [[EncounterParameters::SpawnFormation]] spawns nothing, because no block can lead the formation. |

## NPC lifetimes and despawning

[[CSystemInfo::UpdateNpcShipLives]] updates NPC lifetimes once per second, independently of `[SpacePop] heartbeat_interval`. An encounter ship starts with twice the formation's `longevity` (48 s for the default 24 s); the leader of a single-player arrival formation starts with 76 s. While a ship is protected, each update raises its remaining lifetime to at least its `longevity`.

A ship is protected while it travels in a trade lane or is near a player: within 2,500 m in single player (`[NpcLife] persist_distance_sp`) and 6,500 m in multiplayer (`persist_distance_mp`). While a player travels in a lane, protection also covers 2,500 m around the lane segment and 4,000 m around the exit ring (`lane_end_persist_distance_sp`, `lane_end_persist_distance_mp`). In single player it also covers ships within 4,000 m in the player's 70-degree view cone.

:::excerpt CSystemInfo::GetNpcShipLifeRate
from: float const laneEndRadius
to: return rate > NPC_MAX_DECAY_RATE
caption: Beyond the protection radius, each extra 100 m adds one second of decay per second, up to 15.
:::

Outside those areas, the distance to the nearest player sets how fast the lifetime runs down. A ship is removed when its lifetime is **negative**, so a ship at exactly zero survives until the next update.

| Distance to the nearest player in single player, outside the view cone | Lifetime deducted per 1 s update | First update below zero from 48 s |
|---|---|---|
| 2,500 m or less | None | Never |
| 3,000 m | 6 s | 9th |
| 3,900 m or more | 15 s | 4th |

A formation expires with its leader: the lifetimes of the other members are refilled on every update, and when the leader expires, all members are removed. `longevity = -1` prevents expiry. A player in the formation prevents removal, and in single player so does a player's target on any member; after the player changes target, the next update can remove the formation.

In single player, docking shuts down the system and removes every NPC ship in it ([[CSystemInfo::DestroyObjectsIfUnoccupied]]). [[CSystemInfo::DestroyFlaggedObjectsAwayFromPlayers]] removes flagged mission objects once no player is within 10 km.

The server updates the NPC ships of a system at any distance from the players, but only while a player is in the system ([[CStarSystem::Update]]). It updates solars, such as stations and weapon platforms, within 10,000 m of a player (`[Server] object_update_radius`) and solars with a pending dock request ([[CStarSystem::UpdateNearSolars]]).

:::media media/system-anatomy/ships_track_annotated.png
caption: Two-leg flight past Newark Station. White dots: the 33 points where NPC ships were created. Boxes: the seven NPC ships that exist at the end; the others have expired behind the player.
alt: A dotted track from a start point west, then diagonally south-east past Newark Station and across the lane rings, white dots around it, labelled ship boxes of two factions inside the cyan circle around the end point
recipe: tools/harnesses/fl_probe/scenarios/scene_system_overview.ini
:::

## Population settings

[decomp_extended.ini](../ini/decomp_extended.md) settings for common changes to the population:

| Goal | Setting | Effect |
|---|---|---|
| Fill empty space faster | `[SpacePop] heartbeat_interval` | 1 s instead of 3 s triples the number of heartbeat passes; the chance per pass is unchanged. |
| Move heartbeat spawns farther from the player | `[NpcSpawn] spawn_radius` | The default is 2,500 m. More than 6,500 m places ships beyond the multiplayer visibility limit (`[Visibility] npc_view_distance`) and beyond the distance that protects their lifetime in multiplayer. |
| Keep ships alive farther from the player | `[NpcLife] persist_distance_sp` or `persist_distance_mp` | More than the default (2,500 m in single player, 6,500 m in multiplayer) keeps more ships active and raises the server load. The visibility limit is unchanged. |
