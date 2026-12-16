---
title: Star system configuration (New York, Li01)
summary: How New York (Li01) uses system INI entries to place objects, define zones, spawn patrols and traffic, connect trade lanes and render the environment.
cover: media/system-anatomy/cover.svg
tags: [Star systems, AI, Modding]
audience:
  - modders
  - contributors
symbols:
  - CSystemInfo
  - Universe::IZone
  - CZone::ReadZoneValues
  - SystemZone::Parse
  - ZonePopulation
  - CSpacePop
  - PlaceSpawnFormation
  - PatrolPath
  - CStarSystem::Load
  - StarSysLoadINI
depends_on: []
pipeline_test: false
---

New York has 414 zones. A patrol can cross several of them, but the game decides where to spawn ships by checking the zones around each player every three seconds. On the recorded flight past Newark, 33 NPCs appear and only seven remain by the end.

The maps show how `DATA/UNIVERSE/SYSTEMS/LI01/li01.ini` places patrol paths, trade lanes, fields and mission clearings. The same file also defines the planets, stations and lights that you see from the cockpit.

:::media media/system-anatomy/system_zones_annotated.png
caption: All 414 zones in li01.ini. Grey marks 267 path cylinders, green population zones and orange the fields near Pittsburgh and in the Badlands. Cyan marks eight trade lane zones and their rings. Dashed yellow outlines mark 56 mission spheres, red 38 exclusion zones and magenta seven damage zones.
alt: A top-down map of the system with hundreds of overlapping outlines in grey, green, orange, cyan, yellow, red and magenta, the planets, stations and gates named, a legend with the count of each kind
recipe: tools/harnesses/fl_probe/scenarios/scene_system_overview.ini
:::

## System INI readers

| Section | Count in Li01 | Runtime data | Readers |
|---|---|---|---|
| `[SystemInfo]` | 1 | space colour, far clip, the local faction | client ([[StarSysLoadINI]]), Content |
| `[Archetype]` | 1 | the ships, solars, equipment and sounds loaded on system entry | client |
| `[EncounterParameters]` | 36 | the encounter files the zones may name | Content |
| `[TexturePanels]` | 1 | the shape table of the background and fields | client |
| `[Dust]` | 1 | [system and zone dust](#/guide/flight-response?section=space-dust-and-zone-boundaries) | client |
| `[Music]` | 1 | the space, danger and battle tracks | client |
| `[Asteroids]` | 9 | an asteroid or debris field in a zone | client, server |
| `[Nebula]` | 2 | a nebula in a zone | client |
| `[Ambient]` | 1 | the ambient light colour, here `30, 50, 80` | client |
| `[Background]` | 1 | the three meshes of the star sphere | client |
| `[LightSource]` | 4 | the system's lights | client |
| `[Object]` | 140 | a solar: sun, planet, station, ring, gate, hole, wreck | Common, client, server, Content |
| `[zone]` | 414 | a zone | Common, Content |

The stock file starts with `BINI`, the binary INI signature. `INIReader` also accepts a text file with the same sections.

```mermaid
flowchart LR
  File["li01.ini"] --> Common["Common.dll: zones and object table"]
  File --> Content["Content.dll: population, paths, lanes, solar NPCs"]
  File --> Server["Server.dll: solars of a multiplayer server"]
  File --> Client["freelancer.exe: solars, lights, star sphere, fields, dust, music"]
  Common --> Zone["CZone::ReadZoneValues"]
  Content --> Info["CSystemInfo::LoadFull"]
  Content --> Parse["SystemZone::Parse"]
  Server --> SrvLoad["CStarSystem::Load"]
  Client --> CliLoad["StarSysLoadINI"]
  CliLoad --> Solar["SpawnWorldSolarFromObjectSection"]
  %% anchor Zone -> CZone::ReadZoneValues
  %% anchor Info -> CSystemInfo::LoadFull
  %% anchor Parse -> SystemZone::Parse
  %% anchor SrvLoad -> CStarSystem::Load
  %% anchor CliLoad -> StarSysLoadINI
  %% anchor Solar -> SpawnWorldSolarFromObjectSection
```

`Common.dll` reads every system when the universe loads, calling [[CZone::ReadZoneValues]] for each `[zone]`. The other three readers load one system at a time.

The client reads the file on entry. The server loads the system when its first player arrives ([[CStarSystem::AddPlayer]]). In multiplayer, [[CStarSystem::Load]] reads the `[Object]` sections. In single player, client and server share an object database, so the server wraps the solars the client already created.

The server's `SYSTEM_LOADED` event calls [[CSystemInfo::LoadFull]] in `Content.dll`. It reads station and ring pilots, reputations and voices, along with zone populations, patrol paths and trade lanes.

### Planets, stations and other solars

Each `[Object]` defines a solar in the [object hierarchy](#/tree/objects). Its archetype in `DATA/SOLAR/solararch.ini` supplies the mesh, type and docking spheres. The system file supplies the position, name, faction (`reputation`), base (`base`, `dock_with`), pilot and loadout. Gates and rings also link to other objects through `goto`, `prev_ring` and `next_ring`.

| Objects | Count | Archetype |
|---|---|---|
| Trade lane rings, in 10 lanes | 78 | `Trade_Lane_Ring` |
| Jump gates / jump holes | 5 / 4 | `jumpgate` / `jumphole` |
| Sun | 1 | `sun_2000` with `star = med_white_sun` |
| Planets (Manhattan, Pittsburgh, a moon) | 3 | `planet_*` |
| Docking rings and docking fixtures | 2 + 2 | `dock_ring`, `docking_fixture` |
| Stations, depots, weapon platforms, wrecks and the rest | 45 | various |

```ini
[Object]
nickname = Li01_01
pos = -33270, 0, -33039
Archetype = planet_earthgrncld_4000
spin = 0, 0.001, 0
atmosphere_range = 4200
base = Li01_01_Base
reputation = li_p_grp

[Object]
nickname = Dock_Ring_Li01_01
pos = -33267, 0, -28810
archetype = dock_ring
dock_with = Li01_01_Base
reputation = li_p_grp
loadout = docking_ring_li_01
pilot = pilot_solar_easiest
```

Planet Manhattan hosts the base. Ships land through a docking ring 4.2 km from the planet's centre (`dock_with`). The client creates each solar in [[SpawnWorldSolarFromObjectSection]] using [[CSolar::ReadObj]], the same reader as Common. In multiplayer, [[CStarSystem::SyncSolarsToPlayer]] sends the arriving player damage updates for static solars and creates dynamic solars spawned by missions.

## Zones

Each `[zone]` defines a volume with `pos`, `rotate`, `size` and a shape. The reader accepts `SPHERE`, `ELLIPSOID`, `BOX`, `CYLINDER`, `RING` and `MESH`. Li01 uses 267 cylinders for paths, 113 spheres, 19 ellipsoids and 15 boxes.

`edge_fraction` sets the width of the transition from zero immersion at the boundary to full immersion inside. Each subsystem decides how to use the value returned by `GetImmersion` on [[Universe::IZone]].

Each module reads a different set of `[zone]` keys.

| Kind | Keys | Read by | What they do |
|---|---|---|---|
| Physical | `damage`, `drag_modifier`, `interference` | Common, Server | Damage per second, drag multiplier and scanner interference |
| Look and sound | `spacedust`, `spacedust_maxparticles`, `music`, `property_fog_color`, `edge_fraction` | Common, client | Dust inside the zone, the zone's music track, the fog colour |
| Field and exclusion | `property_flags` and the zone references in `[Asteroids]` or `[Nebula]` | Common, client, server | Field boundaries and clearings. The field file lists the zones to clear in `[Exclusion Zones]` |
| Population | `encounter` with its `faction` lines, `density`, `repop_time`, `relief_time`, `max_battle_size`, `density_restriction`, `population_additive`, `tradelane_attack` | Content | Which formations spawn and how often |
| Path | `path_label`, `usage`, `mission_eligible` | Content | The zone is one leg of a patrol or trade path |
| Trade lane | a nickname containing `Tradelane` on a `BOX` more than ten times longer than wide | Content | Traffic emerging from a lane |
| Mission | `mission_type`, `vignette_type`, a nickname containing `vignette` | Content | A place a random mission may use |
| Name and map | `ids_name`, `ids_info`, `visit` | Common, client | Name, infocard and nav map visibility |

The game ignores the editor fields `toughness`, `pop_type`, `faction_weight`, `attack_ids`, `lane_id`, `tradelane_down`, `sort` and `comment`.

### Physical zones

[[CSimple::UpdateZones]] selects the smallest physical zone containing the ship. Damage scales with immersion. [Ship damping](#/guide/flight-response?section=engine-kill-and-zone-drag) uses the full `drag_modifier` as soon as the zone applies.

[[CSrvShip::TickZoneDamage]] applies damage once its timer exceeds one second and accumulated damage exceeds 1% of the ship's total maximum hit points. [[CEqObj::GetTotalMaxHitPts]] includes equipment and surviving damage groups. Applying damage resets the accumulated amount but leaves the timer running.

| Zone | Shape | Damage per second |
|---|---|---|
| `Zone_Li01_sun_death` | sphere, 10,000 m | 10,000 |
| `Zone_Li01_Manhattan_death`, `_Pittsburgh_death`, `_Maine_death` | spheres 50 to 100 m larger than the planets | 2,000,000 |
| `Zone_li01_badlands_radiation`, `1`, `2` | spheres of 1,200 to 2,000 m in the Badlands | 40 to 50, with interference 0.4 to 0.5 |

Death zones also set `density = 0`. When a death zone is the smallest zone containing the player, no ambient traffic spawns around the ship.

### Asteroid fields, nebulae and exclusion zones

Each `[Asteroids]` or `[Nebula]` section names a field file and a zone. An asteroid exclusion can clear rocks while a nebula exclusion can extend visibility. See [asteroid fields, billboards and nebulae](#/guide/asteroid-fields-and-nebulae) for the two exclusion lists in Tau-37.

The Badlands file `li01_badlands_asteroids.ini` lists 14 exclusions. They include the low-density region, a jump hole, the gate to Iw03, a trade lane zone, two stations and four `ZONE_Li01_vignetteNN_exclusion` clearings for random missions. Seven `Zone_Li01_Exclusion_Tradelane_NNN` spheres of radius 850 m keep Pittsburgh debris clear of lane rings.

See the [Badlands frame dissection](#/guide/d3d8-to-d3d9-pipeline-rp9?section=fog-and-asteroids-in-the-badlands) for fog and puffs. Nebula `[Lightning]` is incomplete and never renders ([Dormant features](#/guide/dormant-features)).

### Population keys

The eastern Badlands zone defines the following encounters.

```ini
[zone]
nickname = Zone_Li01_pop_badlands_east
pos = 21387, 0, 64091
shape = ELLIPSOID
size = 25000, 10000, 25000
density = 6
repop_time = 17
max_battle_size = 4
relief_time = 30
encounter = area_scout, 4, 0.59
faction = fc_lr_grp, 0.31
faction = fc_ou_grp, 0.69
encounter = area_bh_assault, 4, 0.04
faction = gd_bh_grp, 1
```

[[ZonePopulation::ParseValue]] reads `encounter = name, level, chance`. The name selects an `[EncounterParameters]` entry, here `missions\encounters\area_scout.ini`. The level sets ship difficulty and the chance sets the encounter's relative weight. Subsequent `faction` lines name the participating factions and their weights. If the entry is missing, the loader logs the error and skips the encounter and its factions.

| Key | Meaning |
|---|---|
| `density` | Stop spawning when this many NPC ships are within 3,750 m (single player) or 9,200 m (multiplayer) of the spawn point |
| `repop_time` | A larger value reduces the chance of a spawn on each population check |
| `max_battle_size` | While the player is in combat, a formation spawns only while fewer hostiles than this are in contact |
| `relief_time` | Seconds after combat before the zone spawns again |
| `density_restriction = count, class` | Limit each class within 3,750 m. Li01's path zones allow one patroller of each kind, four lawfuls and four unlawfuls |
| `population_additive` | When `true` (default), the zone can spawn traffic for a player just outside it. Death zones set `false` |
| `tradelane_attack` | Percentage chance that a hostile patrol attacks a trade lane |

## NPC spawning

[[CSpacePop]] in `Content.dll` checks traffic around each player in flight every 3 s. A separate arrival pass fills nearby zones immediately when a player launches, jumps into a system or enters a trade lane.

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

[[CollectSpacePopZones]] groups zones by their position relative to the player.

- **At the ship.** Include every path zone containing the ship and the smallest other populated zone. A trade lane zone counts as smallest. Any selected zone with `density = 0` blocks this pass.
- **Nearby.** Include up to 20 `population_additive` zones within 2,000 m (`[SpacePop] near_zone_distance`).
- **Ahead, single player only.** Include `population_additive` zones in a 70 by 55 degree view cone extending 4,000 m. Use a point 5,000 m ahead of the ship and one third of each zone's density.

### Formation spawn probability

[[CSpacePop::PopulateZones]] tries each zone in turn and stops after the first formation spawns. The highest density among zones at the ship sets the local population limit. [[ZonePopulation::RollSpawnChance]] counts nearby NPC ships and converts the remaining capacity into a spawn probability.

:::excerpt ZonePopulation::RollSpawnChance
from: unsigned int limit = \*maxDensity;
to: \(double\)chance;
caption: Spawn probability from unused density and zone repopulation settings
:::

For a single zone at the ship, the chance per pass is `(density − nearby ships) / repop_time`, clamped to 0–1. With four NPCs in the eastern Badlands, the chance drops from 6/17 to 2/17. The table assumes an empty zone, a 3 s interval and successful placement on each winning roll.

| Li01 zone | density | repop_time | Chance per pass | Mean wait for the first formation |
|---|---|---|---|---|
| `Zone_Li01_Tradelane_3` (a lane) | 6 | 15 | 0.40 | 7.5 s |
| `Zone_Li01_pop_badlands_east` | 6 | 17 | 0.35 | 8.5 s |
| `Zone_Li01_Badlands_Nebula` | 5 | 20 | 0.25 | 12 s |
| `Zone_Li01_path_navy6_1` (a patrol path) | 3 | 90 | 0.033 | 90 s |

After a successful roll, [[ZonePopulation::Populate]] selects encounters by weight until one spawns. [[EncounterParameters::Spawn]] enforces `max_battle_size`, `relief_time` and `density_restriction` ([[EncounterParameters::CheckDensityRestrictions]]). In single player it also skips hostile factions while a mission sets the hostile clamp to 0.

### NPC spawning on arrival

On launch, arrival through a gate or hole, or trade lane entry, [[CSpacePop::PopulateArrival]] divides the population limit among zones according to `repop_time`. [[ZonePopulation::PopulateUpTo]] checks the count between formations. The last formation can take a zone over its share.

For trade lanes the arrival point lies 1,200 m beyond the last ring (`[SpacePop] lane_end_populate_distance`). In single player, formation leaders start with a 76 s lifetime on arrival.

### Formation placement

An encounter file names the arrival methods of each formation (`arrival = all, -tradelane, -object_jump_gate` in `area_defend.ini`). [[PlaceSpawnFormation]] starts at a random slot and scans forward to the next enabled method, wrapping at the end. A failed launch rules out all dock types for this attempt. If every method fails, the formation stays unplaced.

| Method | `arrival` value | Where the formation appears |
|---|---|---|
| Trade lane | `tradelane` | Out of a lane, 3,750 m past an entry ring at least 5,000 m from the spawn point |
| Dock launch | `object_station`, `object_docking_ring`, `object_jump_gate`, `object_capital` (`object_all`) | Launched from such an object within 2,700 m of the spawn point (4,000 m for ships that use moorings) |
| Cruise | `cruise` | During flight, 2,500–2,550 m from the player's predicted position 5 s ahead, within 250 m vertically. On arrival, 100–1,875 m from the player |
| Buzz | `buzz` | 2,500 m away on a flyby course |

For a heartbeat spawn, [[PlaceCruising]] rejects points inside any population exclusion sphere or within 2,500 m of any player. The point must also clear every ship by about 300 m.

:::excerpt PlaceCruising
from: radius = \(float\)\(\(double\)rand\(\) \* RAND_SCALE \* 50\.0 \+ s_SpawnRadius\);
to: spheres\.push_back\(around\);
caption: Cruise formations spawn between 2,500 and 2,550 m from the player's predicted position on a heartbeat.
:::

Multiplayer clients see NPCs within 2,500 m (`[Visibility] npc_view_distance`), so these ships enter view near the visibility limit.

:::media media/system-anatomy/spawn_bubble.mp4
caption: During this 40 s flight south along the Manhattan lane, the test uses a 1 s heartbeat instead of 3 s ([SpacePop] heartbeat_interval). White rings mark new formations near 2,500 m. White dots mark individual NPC spawn positions.
recipe: tools/harnesses/fl_probe/scenarios/scene_spawn_bubble.ini
:::

### Patrol paths

Li01 groups 267 cylinders by `path_label` into 51 patrol routes and four trade routes. Each cylinder has a radius of 750 m. The ten legs of `navy6` form a 183 km loop east of the sun.

```ini
[zone]
nickname = Zone_Li01_path_navy6_1
pos = 54653, 0, -1861
rotate = -90, -37, 0
shape = CYLINDER
size = 750, 21184
density = 3
repop_time = 90
path_label = navy6, 1
usage = patrol
mission_eligible = True
density_restriction = 1, patroller
encounter = patrolp_assault, 2, 0.29
faction = li_n_grp, 1
```

[[CSystemInfo::BuildPatrolPaths]] groups cylinders by label. The [[PatrolPath]] constructor joins their endpoints in index order. Each endpoint lies half a cylinder length from the centre along its axis. Matching first and last points close the loop. Ships can dock at rings, gates, stations and holes within 5,000 m of a path point (`[PatrolPath] dock_object_distance`).

For `behavior = patrol_path`, the game picks a random leg and searches along it in 15 steps of 200 m. The formation leader must spawn at least 2,500 m from the player (200 m on arrival), then flies from point to point.

:::media media/system-anatomy/patrol_navy6_annotated.png
caption: Navy6 patrol order across ten cylindrical zones
alt: Ten yellow bands forming a closed loop east of the sun, numbered 1 to 10 with arrows along each
recipe: tools/harnesses/fl_probe/scenarios/scene_system_overview.ini
:::

### Trade lane traffic and lane attacks

Li01's `tradelane_trade_transport`, `tradelane_trade_freighter` and `tradelane_armored_prisoner` encounters use `arrival = tradelane` and `behavior = trade`. Transports leave a lane and visit targets near its far end. They can then return to the opposite end or move to another lane within 20 km.

On lane entry, [[CSystemInfo::SpawnTradeLaneAttack]] may send a hostile formation ahead of the player. Each lane rolls at most once every 180 s. The highest `tradelane_attack` value among nearby hostile patrol zones sets the chance (5–60% in Li01).

The target ring must be at least two rings ahead, with no player within 5,000 m. Attackers spawn 1,400 m from the ring along the lane (`[TradeLaneAttack] attacker_distance`). Missions can disable attacks with `Act_RpopTLAttacksEnabled`.

### Mission spawns

[Story missions](#/guide/mission-scripting) create ships and stations with `Act_SpawnShip`, `Act_SpawnFormation` and `Act_SpawnSolar`. They can suspend ambient traffic with `Act_RandomPop` or restrict hostile encounters with `Act_HostileClamp` and `Act_RpopAttClamp`.

[Random missions](#/guide/random-mission-spawn-fixes) spawn ships within 2,500 m of the pre-battle or main battle and solars within 7,500 m. The distances come from `[RandomMission] ship_spawn_range` and `solar_spawn_range`.

### Population exclusion spheres

A population exclusion sphere blocks heartbeat and arrival passes for players inside it. Spawn points must also fall outside every sphere. Story scripts create a sphere with `Act_RandomPopSphere ... off` and remove it with `... on`. Once a player comes within 10 km, [[CRmProximityTrigger]] adds a sphere of radius 10,000 m around the random mission target or main battle.

The original game also blocks spawns at the same coordinates in other systems. [[SpacePopSpheresOfSystem]] limits each sphere to its own system in the decomp (GA-054). Setting `[NpcSpawn] exclusion_spheres = false` disables sphere checks altogether.

:::media media/system-anatomy/exclusion_gap_annotated.png
caption: No white spawn points fall inside the 1,200 m exclusion sphere 2,500 m east of the stationary player. The test ran for 180 s with density 40 and a 1 s heartbeat.
alt: A cyan circle around the player ringed with white dots except where an orange circle overlaps it on the right, NPC ships scattered inside
recipe: tools/harnesses/fl_probe/scenarios/scene_exclusion_gap.ini
:::

## NPC lifetimes and despawning

A separate **one-second timer** controls NPC lifetimes. Changing the three-second spawn interval leaves this timer alone. With the default formation `longevity` of 24 s, encounter ships start with 48 s of life. A single-player arrival leader starts with 76 s. Each second, [[CSystemInfo::UpdateNpcShipLives]] raises a protected ship's remaining lifetime to at least 24 s.

A ship is protected while it travels in a trade lane or stays within 2,500 m of a player (`[NpcLife] persist_distance_sp` or `persist_distance_mp`). When a player rides a lane, the same protection extends 2,500 m around the lane segment and 4,000 m around the final ring. In single player it also covers ships within 4,000 m in the player's 70-degree view cone.

:::excerpt CSystemInfo::GetNpcShipLifeRate
from: float const laneEndRadius
to: return rate > NPC_MAX_DECAY_RATE
caption: Beyond the protection radius, each extra 100 m adds one second of decay per second, up to 15.
:::

Outside those areas, distance from the nearest player determines how fast the timer runs down. Removal requires a **negative** timer. A ship that reaches zero survives until the next heartbeat.

| Distance | Time deducted per 1 s heartbeat | First heartbeat below zero from 48 s |
|---|---|---|
| 2,500 m or less | None | Never |
| 3,000 m | 6 s | 9th |
| 3,900 m or more | 15 s | 4th |

A formation expires with its leader. Setting `longevity = -1` prevents expiry. A player in the formation prevents removal. In single player, targeting any member also keeps the formation present. Once the player switches targets, the server can remove it on the next heartbeat.

Docking in single player removes every NPC ship in the system ([[CSystemInfo::DestroyObjectsIfUnoccupied]]). [[CSystemInfo::DestroyFlaggedObjectsAwayFromPlayers]] removes flagged mission objects once no player is within 10 km.

[[CStarSystem::UpdateNearShips]] runs AI, guns, fuses and timers for objects within 10,000 m of a player (`[Server] object_update_radius`) and for solars with pending dock requests. Multiplayer servers keep systems loaded but only advance physics in occupied systems ([[CStarSystem::Update]]). In single player, docking shuts down the system.

:::media media/system-anatomy/ships_track_annotated.png
caption: White dots mark 33 NPC spawns along the Newark route. Seven ships remained near the player at the end.
alt: A dotted track from a start point west, then diagonally south-east past Newark Station and across the lane rings, white dots around it, labelled ship boxes of two factions inside the cyan circle around the end point
recipe: tools/harnesses/fl_probe/scenarios/scene_system_overview.ini
:::

:::media media/system-anatomy/ships_player_annotated.png
caption: Cyan marks the 2,500 m spawn radius. Orange marks the 1,875 m arrival limit.
alt: Two circles around the player's ship, labelled formation boxes near the circles and white dots just outside the outer circle
recipe: tools/harnesses/fl_probe/scenarios/scene_system_overview.ini
:::

## Trade lanes, jump gates and docking rings

### Trade lanes

A lane is a chain of `Trade_Lane_Ring` objects linked by `prev_ring` and `next_ring`. Content builds the chains in [[CSystemInfo::BuildTradeLanes]]. Li01 has 10 lanes of 5 to 12 rings, 30 to 82.5 km long. The rings stand 7,500 m apart (one lane has legs of 7,164 and 7,839 m). The end rings carry `tradelane_space_name`, the name of the place at that end shown on the lane's target and arrival text (196766 at ring 147 is Planet Manhattan).

```ini
[Object]
nickname = Li01_Trade_Lane_Ring_147
pos = -33356, 0, -25834
rotate = 0, 178, 0
archetype = Trade_Lane_Ring
next_ring = Li01_Trade_Lane_Ring_148
tradelane_space_name = 196766
reputation = li_p_grp
loadout = trade_lane_ring_li_01
```

A ship requests docking at the first ring. [[HandleTradelaneRequest]] grants entry and [[CLaneAction]] moves the ship between rings at 2,500 m/s (`[TradeLane] travel_speed`). A 7.5 km leg takes 3 s at full speed. See the [trade lane trail](#/trail/riding-a-trade-lane).

:::media media/system-anatomy/lane_rings_annotated.png
caption: Manhattan trade lane between rings 148 and 149. Faction colours identify nearby NPCs.
alt: A trade lane ring with its four arms at the right, a line labelled 7499 m from it to a second ring far to the left, the player's ship and NPC ship boxes beyond it
recipe: tools/harnesses/fl_probe/scenarios/scene_lane_environment.ini
:::

### Jump gates and jump holes

A gate's `goto = Li02, Li02_to_Li01, gate_tunnel_bretonia` names the target system, the object a ship comes out of and the tunnel effect. Content keeps the gates and holes of each system as its jump list, and Common turns each `goto` into a connection record of the system. The `jumpgate` archetype docks through one sphere of 225 m radius at `HpDockMountA`, the `jumphole` through one of 150 m. An arriving ship appears on a 500 m ring 350 m behind the target gate or hole (`[JumpGate] arrival_ring_radius`, `arrival_distance_behind`) and glides in.

### Docking rings

A `dock_ring` has two docking spheres of 40 m (`HpDockMountA`, `HpDockMountB`) and leads with `dock_with` to the base of its planet. The [docking trail](#/trail/docking-at-a-base) follows a dock request.

## Client environment rendering

[[StarSysLoadINI]] loads the background and dust in file order.

:::excerpt src/Freelancer/Client/Space/Environment/StarSys.cpp
from: else if \(reader\.IsHeader\("Background"\)\)
to: SpaceDustSetSystemDust\(&dust\);
caption: Star sphere meshes and system dust settings
:::

- **Star sphere meshes.** In Li01, `[Background]` assigns `basic_stars`, `complex_stars` and `nebulae` to `starsphere_stars_basic.cmp`, `starsphere_li01_stars.cmp` and `starsphere_li01.cmp` respectively. [[StarSphereBackground::Render]] draws loaded meshes in that order. Above 0.75 detail the client loads complex stars and nebulae. Between 0.5 and 0.75 it substitutes basic stars. At 0.5 or below it loads only nebulae, and at 0.001 or below it loads nothing.
- **Sun rendering.** The `[Object]` `Sun_Li01` has the solar archetype `sun_2000` (radius 2,000 m) and `star = med_white_sun`, an entry of `DATA/SOLAR/stararch.ini` that names the glow, centre, lens flare, lens glow and spines and a radius of 3,000 m. [[CStarSphere]] draws them. The `[Sun]` keys of `decomp_extended.ini` fade them out in a lane, behind a nebula or behind an asteroid field.
- **System light sources.** `System_LIGHT` is a white directional light near the sun with a 120,000 m range. With `atten_curve = DYNAMIC_DIRECTION`, [[CEngineLight::ComputeDirection]] aims it at each object separately. Even planets on opposite sides of the sun show the correct sunlit face. The three point lights at Manhattan, Pittsburgh and Pittsburgh's moon reach 8,000, 5,000 and 3,000 m respectively.
- **Light selection.** [[StarSysApplyObjectLighting]] combines ambient colour with up to eight lights (four in the original). The [selection algorithm](#/guide/object-lights-and-beam-lights?section=light-selection-by-range) can leave slots empty.
- **Nebulae and asteroid fields.** Each `[Nebula]` and `[Asteroids]` section assigns a field file to a zone. The client logs and skips nebulae with missing zones.
- **Dust and music.** `[Dust]` defines dust in open space. At high detail the client samples zone `spacedust` [60 m ahead of the camera](#/guide/flight-response?section=space-dust-and-zone-boundaries). `[Music]` selects the space, danger and battle tracks. A zone can override the track with `music`.

:::media media/system-anatomy/environment_annotated.png
caption: View towards the sun from west of Planet Manhattan. Labels identify the sun's star entry, the planet's sunlit side and point light, the docking ring, lane ring 147 and the star sphere.
alt: Planet Manhattan at the edge of the frame, the docking ring and a lane ring in front of it, the sun's glare to the left, labels with leader lines
recipe: tools/harnesses/fl_probe/scenarios/scene_lane_environment.ini
:::

## System files and population settings

| File | Settings |
|---|---|
| `DATA/UNIVERSE/SYSTEMS/<system>/<system>.ini` | Objects, zones, encounters per zone, density and repop times, paths, lanes, lights, background, music |
| `DATA/MISSIONS/ENCOUNTERS/*.ini` | The formations of an encounter: ship classes, behaviour, arrival methods, `longevity` |
| `DATA/MISSIONS/faction_prop.ini`, `npcships.ini` | The formations and ship types of each faction |
| `DATA/SOLAR/solararch.ini`, `stararch.ini` | Solar meshes, docking spheres, suns |
| `DATA/SOLAR/ASTEROIDS/*.ini`, `NEBULA/*.ini` | Field contents and their exclusion zones |

These [decomp_extended.ini](../ini/decomp_extended.md) settings control different parts of the same encounter.

| Goal | Setting | Effect |
|---|---|---|
| Fill empty space faster | `[SpacePop] heartbeat_interval` | Reducing 3 s to 1 s triples the number of attempts without changing the chance per attempt. |
| Move cruise arrivals farther away during flight | `[NpcSpawn] spawn_radius` | Increasing the default 2,500 m can put ships beyond the multiplayer visibility limit (`[Visibility] npc_view_distance`). |
| Keep ships alive farther from the player | `[NpcLife] persist_distance_sp` or `persist_distance_mp` | Increasing the default 2,500 m keeps more ships active and raises server load. It leaves the visibility limit unchanged. |

## Mission clearings and missing encounter data

In Li01 the original game considers 56 mission spheres and 13 small asteroid clearings for job-board missions because all 69 names contain `vignette`. [[SystemZone::Parse]] now excludes the `*_exclusion` clearings (GA-055). The [New London maps](#/guide/random-mission-spawn-fixes?section=new-london-mission-offers) show a clearing dropping out of the list after the fix.

The decomp logs missing data in `FLSpew.txt` and continues where the original could crash. An `encounter` with no matching `[EncounterParameters]` entry is skipped. A `patrol_path` encounter without a path skips path placement. If the first ship selection returns no ship, the formation never spawns. [crash_offsets.md](../crash_offsets.md) lists the original crash offsets.
