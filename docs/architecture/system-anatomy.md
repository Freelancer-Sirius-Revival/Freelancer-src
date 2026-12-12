---
title: Anatomy of a star system (New York, Li01)
summary: One stock system taken apart: what each section of its file becomes, the zones and their keys, how NPC ships come to be in space and leave it again, trade lanes, jump gates and docking rings, and the environment the client builds.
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

## In brief

A star system is one INI file under `DATA/UNIVERSE/SYSTEMS/`. New York is `LI01/li01.ini`: 140 objects, 414 zones, 36 encounter parameter entries, four light sources, nine asteroid and debris fields and two nebulae. Four readers take the same file apart. Common.dll builds the zones and the object table, the server builds the solars, Content.dll builds the population, the patrol paths and the trade lanes, and the client builds what is seen and heard: the solars again, the star sphere, the sun, the lights, the nebulae, the asteroid fields, the dust and the music.

NPC traffic does not fill the system. Content keeps a bubble of ships around each player: every 3 seconds it looks at the zones the player is in and may spawn one formation, most often just outside 2.5 km from him, and every second it runs down the lifetime of each NPC ship that is farther than 2.5 km from every player. Patrol paths, trade lanes, dock launches and mission scripts decide where in that bubble a formation appears and where it flies.

:::media media/system-anatomy/system_zones_annotated.png
caption: New York from above with the 414 zones of li01.ini outlined by kind: the 267 path cylinders in grey, population zones in green, the fields of the Badlands (south) and around Pittsburgh (north-east) in orange, the 8 trade lane zones and the lane rings in cyan, the 56 random mission spheres dashed in yellow, 38 exclusion zones in red, the 7 damage zones in magenta
alt: A top-down map of the system with hundreds of overlapping outlines in grey, green, orange, cyan, yellow, red and magenta, the planets, stations and gates named, a legend with the count of each kind
recipe: tools/harnesses/fl_probe/scenarios/scene_system_overview.ini
:::

## The system file and its four readers

The file is a list of sections. The table names what each section becomes and which module reads it.

| Section | Count in Li01 | Becomes | Read by |
|---|---|---|---|
| `[SystemInfo]` | 1 | space colour, far clip, the local faction | client ([[StarSysLoadINI]]), Content |
| `[Archetype]` | 1 | the ships, solars, equipment and sounds loaded on system entry | client |
| `[EncounterParameters]` | 36 | the encounter files the zones may name | Content |
| `[TexturePanels]` | 1 | the shape table of the background and fields | client |
| `[Dust]` | 1 | the system's space dust | client |
| `[Music]` | 1 | the space, danger and battle tracks | client |
| `[Asteroids]` | 9 | an asteroid or debris field in a zone | client, server |
| `[Nebula]` | 2 | a nebula in a zone | client |
| `[Ambient]` | 1 | the ambient light colour, here `30, 50, 80` | client |
| `[Background]` | 1 | the three meshes of the star sphere | client |
| `[LightSource]` | 4 | the system's lights | client |
| `[Object]` | 140 | a solar: sun, planet, station, ring, gate, hole, wreck | Common, client, server, Content |
| `[zone]` | 414 | a zone | Common, Content |

The stock file is a binary INI (it starts with `BINI`); `INIReader` reads binary and text files alike, so a modder may replace it with a text file of the same sections.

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

Common.dll reads every system file when the universe loads ([[CZone::ReadZoneValues]] for each `[zone]`); the zones of every system are known from the start. The other three readers work per system. The client reads the file when the player enters the system. The server loads a system when its first player arrives ([[CStarSystem::AddPlayer]]): a multiplayer server reads the `[Object]` sections itself in [[CStarSystem::Load]], while a single-player server wraps the solars the client already built, because both share one object database. The server's `SYSTEM_LOADED` event then makes Content read the file in [[CSystemInfo::LoadFull]]: the solar NPCs (the pilots, reputations and voices of the stations and rings), the zones with their population, the patrol paths and the trade lanes.

### Objects

An `[Object]` becomes a solar of the [object tree](#/tree/objects). Its archetype in `DATA/SOLAR/solararch.ini` gives the mesh, the type and the docking spheres; the object adds the place, the name, the faction (`reputation`), the base it leads to (`base`, `dock_with`), its pilot and loadout, and for gates and rings the links to other objects (`goto`, `prev_ring`, `next_ring`). Li01's 140 objects are:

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

Planet Manhattan carries the base; the docking ring 4.2 km from its centre is where ships land on it (`dock_with`). The client builds each object in [[SpawnWorldSolarFromObjectSection]] through [[CSolar::ReadObj]], the same reader Common uses. In multiplayer [[CStarSystem::SyncSolarsToPlayer]] then sends the arriving player the damage of each static solar and creates the dynamic ones, the solars a mission spawned.

## Zones

A zone is a volume with keys. Its shape is `SPHERE`, `ELLIPSOID`, `BOX`, `CYLINDER` or `RING` (and `MESH` in the reader), placed by `pos` and `rotate` and sized by `size`. Li01 uses 267 cylinders (the path zones), 113 spheres, 19 ellipsoids and 15 boxes. One key changes how a zone's effect starts: `edge_fraction` is the outer part of the zone in which its effect ramps from 0 at the surface to full strength ([[Universe::IZone]] `GetImmersion`).

Every module reads only its own keys from a `[zone]`. The table sorts the keys by who reads them.

| Kind | Keys | Read by | What they do |
|---|---|---|---|
| Physical | `damage`, `drag_modifier`, `interference` | Common, Server | Damage per second, drag factor and scanner interference, each scaled by the immersion |
| Look and sound | `spacedust`, `spacedust_maxparticles`, `music`, `property_fog_color`, `edge_fraction` | Common, client | Dust inside the zone, the zone's music track, the fog colour |
| Field and exclusion | `property_flags`; the zone named by an `[Asteroids]` or `[Nebula]` section | Common, client, server | The volume of a field; flag `0x20000` (or `0x10000`) marks an exclusion zone, a hole a field file lists in its `[Exclusion Zones]` |
| Population | `encounter` with its `faction` lines, `density`, `repop_time`, `relief_time`, `max_battle_size`, `density_restriction`, `population_additive`, `tradelane_attack` | Content | Which formations spawn and how often; see the next section |
| Path | `path_label`, `usage`, `mission_eligible` | Content | The zone is one leg of a patrol or trade path |
| Trade lane | a nickname containing `Tradelane` on a `BOX` more than ten times longer than wide | Content | The population zone along a lane; its ships arrive out of the lane |
| Mission | `mission_type`, `vignette_type`, a nickname containing `vignette` | Content | A place a random mission may use |
| Name and map | `ids_name`, `ids_info`, `visit` | Common, client | Name, infocard and nav map visibility |

The stock files also carry `toughness`, `pop_type`, `faction_weight`, `attack_ids`, `lane_id`, `tradelane_down`, `sort` and `comment`. No code of the game reads them; they are left over from the editor that wrote the files.

### Physical zones

The server finds the smallest zone with a physical effect that holds the ship ([[CSimple::UpdateZones]]) and applies its damage once at least a second has passed and the damage adds up to more than 1 % of the ship's hit points ([[CSrvShip::TickZoneDamage]]). Li01 has seven damage zones:

| Zone | Shape | Damage per second |
|---|---|---|
| `Zone_Li01_sun_death` | sphere, 10,000 m | 10,000 |
| `Zone_Li01_Manhattan_death`, `_Pittsburgh_death`, `_Maine_death` | spheres 50 to 100 m larger than the planets | 2,000,000 |
| `Zone_li01_badlands_radiation`, `1`, `2` | spheres of 1,200 to 2,000 m in the Badlands | 40 to 50, with interference 0.4 to 0.5 |

The death zones also set `density = 0`: while such a zone is the smallest zone at the player, no traffic spawns around him (see below).

### Fields, nebulae and the holes in them

An `[Asteroids]` or `[Nebula]` section names a field file and the zone it fills. The field file lists exclusion zones, and the client leaves the asteroids and the fog out of them. Li01's Badlands asteroid field `li01_badlands_asteroids.ini` excludes 14 zones: the low-density part of the field, a jump hole, the gate to Iw03, a trade lane zone, two stations and four `ZONE_Li01_vignetteNN_exclusion` zones cut for random missions. Seven 850 m spheres `Zone_Li01_Exclusion_Tradelane_NNN` keep the Pittsburgh debris field off the lane rings that cross it. The rendering of the Badlands nebula, its fog, puffs and lightning, is part of the [frame anatomy guide](#/guide/scene-rendering-frame-anatomy).

### Population keys

A zone with population keys spawns encounters. This is the eastern Badlands zone:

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

[[ZonePopulation::ParseValue]] reads each `encounter = name, level, chance` line: the name is an `[EncounterParameters]` entry of the system (here `missions\encounters\area_scout.ini`), the level picks the ships' difficulty, the chance is the encounter's weight when one is drawn. The `faction` lines after it say which factions fly it and with which weight. An encounter whose name has no `[EncounterParameters]` in the system is logged and left out together with its faction lines.

| Key | Meaning |
|---|---|
| `density` | The most NPC ships within 3,750 m (single player) or 9,200 m (multiplayer) of the spawn point before the zone stops spawning |
| `repop_time` | Seconds to refill the zone from empty; with `density` it gives the spawn chance per pass |
| `max_battle_size` | While the player is in combat, a formation spawns only while fewer hostiles than this are in contact |
| `relief_time` | Seconds after combat before the zone spawns again |
| `density_restriction = count, class` | At most `count` ships of that class within 3,750 m; Li01's path zones allow one patroller of each kind and four lawfuls and four unlawfuls |
| `population_additive` | `true` (default): the zone also spawns for a player near it; the death zones set `false` |
| `tradelane_attack` | Percent chance weight with which the zone's hostile formations attack a lane (see "Trade lanes") |

## How ships come to be in space

Content.dll's population controller, [[CSpacePop]], works per player. It has two entry points: a heartbeat every 3 s for the traffic around each player in flight, and an arrival pass when a player launches, jumps in or enters a trade lane, which fills the surroundings at once.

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

### Which zones count

[[CollectSpacePopZones]] builds three lists from the player's position:

- The zones at the ship: every path zone the ship is in, and of the other populated zones only the smallest (a trade lane zone counts as smallest). Any of them with `density = 0` blocks the population for this pass.
- The near zones: `population_additive` zones within 2,000 m (`[SpacePop] near_zone_distance`), at most 20.
- The zones ahead (single player only): `population_additive` zones of a 70 by 55 degree view cone 4,000 m deep. They spawn for a point 5,000 m ahead of the ship with a third of their density.

### The spawn roll

[[CSpacePop::PopulateZones]] gives each zone in turn a roll until one formation has spawned, so a player gets at most one drawn formation per heartbeat. The limit is the largest density of the zones at the ship. [[ZonePopulation::RollSpawnChance]] counts the NPC ships near the spawn point and turns the free places into a chance:

:::excerpt ZonePopulation::RollSpawnChance
from: unsigned int limit = \*maxDensity;
to: \(double\)chance;
caption: The spawn chance: free places of the density limit over the zone's repop_time, against rand()
:::

With no ship near, the chance per 3 s pass is `density / repop_time`:

| Li01 zone | density | repop_time | Chance per pass | Mean wait for the first formation |
|---|---|---|---|---|
| `Zone_Li01_Tradelane_3` (a lane) | 6 | 15 | 0.40 | 7.5 s |
| `Zone_Li01_pop_badlands_east` | 6 | 17 | 0.35 | 8.5 s |
| `Zone_Li01_Badlands_Nebula` | 5 | 20 | 0.25 | 12 s |
| `Zone_Li01_path_navy6_1` (a patrol path) | 3 | 90 | 0.033 | 90 s |

After a successful roll [[ZonePopulation::Populate]] draws encounters by their chance until one spawns. [[EncounterParameters::Spawn]] then skips, in single player, formations of factions hostile to the player while a mission has set the hostile clamp to 0, keeps to `max_battle_size` and `relief_time`, and refuses a formation that would break a `density_restriction` ([[EncounterParameters::CheckDensityRestrictions]]).

### The arrival pass

When the player launches, arrives through a gate or hole, or enters a trade lane, [[CSpacePop::PopulateArrival]] fills the zones at once: the density budget is shared among the zones by their `repop_time`, and each zone spawns formations ([[ZonePopulation::PopulateUpTo]]) until its share is reached. For a trade lane the pass runs 1,200 m past the lane's far end ring, where the player will come out (`[SpacePop] lane_end_populate_distance`). In single player the leader of an arrival formation starts with 76 s of lifetime, so it is still there when the player looks around.

### Where a formation appears

An encounter file names the arrival methods of each formation (`arrival = all, -tradelane, -object_jump_gate` in `area_defend.ini`). [[PlaceSpawnFormation]] tries the allowed methods in random order until one finds a place:

| Method | `arrival` value | Where the formation appears |
|---|---|---|
| Trade lane | `tradelane` | Out of a lane, 3,750 m past an entry ring at least 5,000 m from the spawn point |
| Dock launch | `object_station`, `object_docking_ring`, `object_jump_gate`, `object_capital` (`object_all`) | Launched from such an object within 2,700 m of the spawn point (4,000 m for ships that use moorings) |
| Cruise | `cruise` | Heartbeat: on a sphere of 2,500 to 2,550 m around where the player will be in 5 s, within 250 m of his height. Arrival: 100 to 1,875 m from the player |
| Buzz | `buzz` | 2,500 m from the player, flying past him |

[[PlaceCruising]] shows the cruise case. The player's own 2,500 m sphere, a 2,500 m sphere around every other player's ship and every population exclusion sphere are spheres the spawn point must be outside of; a candidate point must also keep about 300 m from every ship:

:::excerpt PlaceCruising
from: radius = \(float\)\(\(double\)rand\(\) \* RAND_SCALE \* 50\.0 \+ s_SpawnRadius\);
to: spheres\.push_back\(around\);
caption: A heartbeat cruise formation is placed on a sphere just outside the 2,500 m sphere around the player
:::

The 2,500 m are also the distance within which a multiplayer client sees NPC ships (`[Visibility] npc_view_distance`), so heartbeat ships come into view at the edge of the bubble.

:::media media/system-anatomy/spawn_bubble.mp4
caption: 40 s from above while the player flies south beside the Manhattan lane, with a heartbeat of 1 s (`[SpacePop] heartbeat_interval`) instead of 3 s: new formations (white rings) appear at the 2,500 m sphere, white dots mark where each NPC ship was created
recipe: tools/harnesses/fl_probe/scenarios/scene_spawn_bubble.ini
:::

In the run of the clip the heartbeat cruise formations were created 2,500 to 2,600 m from the point the player reached 5 s later (the wingmen a few tens of metres from their leader), and two formations 7 and 9 km away were trade lane arrivals, whose leaders went straight into the lane (an `InstantTradelane` directive).

### Patrol paths

A patrol path is a chain of cylinder zones that share a `path_label`. Li01 has 55 paths, 51 with `usage = patrol` and 4 with `usage = trade`, built from 267 cylinders 750 m in radius. `navy6` is ten cylinders, 183 km in all, closed into a loop through the east of the system:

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

[[CSystemInfo::BuildPatrolPaths]] sorts the zones by label, and the [[PatrolPath]] constructor takes them in index order and joins the two ends of each cylinder (its centre plus and minus half its length along the cylinder axis) into one polyline; a path whose last point meets its first is a loop. Rings, gates, stations and holes within 5,000 m of a path point become the dock targets of the ships on it (`[PatrolPath] dock_object_distance`).

The leader of a formation with `behavior = patrol_path` spawns on a random leg of its zone's path, at least 2,500 m from the player (200 m for an arrival), found by a walk of 15 steps of 200 m along the leg, and then flies the path from point to point.

:::media media/system-anatomy/patrol_navy6_annotated.png
caption: The ten cylinder zones of navy6 from above, numbered by their `path_label` index; the arrows point to the end each leg is left by, and from zone 10 the path returns to zone 1
alt: Ten yellow bands forming a closed loop east of the sun, numbered 1 to 10 with arrows along each
recipe: tools/harnesses/fl_probe/scenarios/scene_system_overview.ini
:::

### Trade lane traffic and lane attacks

The lane zones' encounters (`tradelane_trade_transport`, `tradelane_trade_freighter`, `tradelane_armored_prisoner` in Li01) have `arrival = tradelane` and `behavior = trade`: transports come out of a lane and fly on to targets near the lane's far end and from there to its other end or to another lane within 20 km. When a player enters a lane, [[CSystemInfo::SpawnTradeLaneAttack]] may send a hostile formation against the lane ahead of him. The lane rolls at most once every 180 s, with the largest `tradelane_attack` share among the hostile patrol zones near its rings as the chance (Li01's path zones carry 5 to 60 %). The ring is drawn among those at least two rings ahead of the player with no player within 5,000 m, and the attackers appear 1,400 m from it along the lane (`[TradeLaneAttack] attacker_distance`). A mission turns lane attacks off with `Act_RpopTLAttacksEnabled`.

### Mission spawns

Story missions create their ships and solars from their scripts (`Act_SpawnShip`, `Act_SpawnFormation`, `Act_SpawnSolar`) and steer the population with `Act_RandomPop` (population on or off), `Act_RandomPopSphere` and the clamps of `Act_HostileClamp` and `Act_RpopAttClamp`. A random mission spawns its ships when a player comes within 2,500 m of the pre-battle or the main battle (`[RandomMission] ship_spawn_range`) and its solars within 7,500 m (`solar_spawn_range`). The [random mission tree](#/tree/random-mission-machines) lists the state machines that do it.

### The spheres that keep ships out

A population exclusion sphere is a point, a radius and, in the decomp, a system. Story scripts add them with `Act_RandomPopSphere ... off` and remove them with `... on`; a random mission adds a 10,000 m sphere around its target or main battle once a player comes within 10 km ([[CRmProximityTrigger]]). A heartbeat or arrival pass stops when the player is inside one, and every spawn point must lie outside all of them:

:::excerpt SpacePopSpheresOfSystem
caption: The spheres that apply in a system: with population_sphere_per_system those recorded for it and those of no system
:::

Other spheres that keep spawns out: the 2,500 m around the player and around every other player's ship, the 300 m clearance around every ship, and the zones with `density = 0`. `[NpcSpawn] exclusion_spheres = false` lets spawns into all spheres.

:::media media/system-anatomy/exclusion_gap_annotated.png
caption: A population exclusion sphere of 1,200 m added 2,500 m east of a stationary player, then 180 s of a test zone of density 40 with a heartbeat of 1 s: the points where NPC ships were created (white) lie on the 2,500 m sphere around the player, and none lies inside the exclusion sphere
alt: A cyan circle around the player ringed with white dots except where an orange circle overlaps it on the right, NPC ships scattered inside
recipe: tools/harnesses/fl_probe/scenarios/scene_exclusion_gap.ini
:::

## What the server keeps alive away from players

Ambient ships live only near players. Each NPC ship has a lifetime: 48 s for an encounter ship (twice the formation's `longevity`, 24 by default), 76 s for the leader of a single-player arrival. Every second [[CSystemInfo::UpdateNpcShipLives]] refills it while a player is within 2,500 m (`[NpcLife] persist_distance_sp`, `_mp`), while the ship is within 4,000 m of the end ring of a lane a player travels or within 2,500 m of that lane, and while the ship itself is in a lane. Otherwise it runs down, faster with the distance:

:::excerpt CSystemInfo::GetNpcShipLifeRate
from: radius = 2500\.0f;
to: return 15\.0f;
caption: The lifetime runs down at 1 per second at the persist distance, 1 more per 100 m beyond it, at most 15
:::

| Distance from the nearest player | Rate | A full 48 s lifetime lasts |
|---|---|---|
| up to 2,500 m | refilled | for ever |
| 3,000 m | 6 | 8 s |
| 3,900 m and more | 15 | 3.2 s |

In single player a ship within 4,000 m in the player's 70 degree view cone keeps its lifetime too, and a ship the player has targeted does not expire. A formation expires as a whole, and a ship whose lifetime is up is removed. When the single player docks, every NPC ship of the system goes ([[CSystemInfo::DestroyObjectsIfUnoccupied]]); mission objects flagged for removal vanish once no player is within 10 km ([[CSystemInfo::DestroyFlaggedObjectsAwayFromPlayers]]).

The server also limits the work it does for the objects that remain. [[CStarSystem::UpdateNearShips]] runs the AI, guns, fuses and timers only of objects within 10,000 m of a player's ship and of the solars with queued dock requests (`[Server] object_update_radius`); a multiplayer server steps the physics of a system only while it has players ([[CStarSystem::Update]]). A loaded system stays loaded on a multiplayer server; a single-player server shuts the system down when the player docks.

:::media media/system-anatomy/ships_track_annotated.png
caption: A flight of about 100 s from beside Planet Manhattan's docking ring, 10 km west past Newark Station and 15 km back east-south-east across the trade lane, seen from above one second after its end. The white dots mark where each of the 26 NPC ships created during the flight appeared: along the way, near where the player was heading. At the end seven ships of the last formations, labelled by faction and ship type, are near the player; the others have expired behind him
alt: A dotted track from a start point west, then diagonally south-east past Newark Station and across the lane rings, white dots around it, labelled ship boxes of two factions inside the cyan circle around the end point
recipe: tools/harnesses/fl_probe/scenarios/scene_system_overview.ini
:::

:::media media/system-anatomy/ships_player_annotated.png
caption: 6 km around the player at the same moment: the 2,500 m spawn sphere (cyan) and the 1,875 m limit of an arrival pass (orange); the two formations near the player were created during the second leg of the flight
alt: Two circles around the player's ship, labelled boxes of two formations near the circles and white dots just outside the outer circle
recipe: tools/harnesses/fl_probe/scenarios/scene_system_overview.ini
:::

:::media media/system-anatomy/ships_system_annotated.png
caption: The whole system at the same moment, for context: the area of the flight picture (dashed) beside Planet Manhattan. All seven NPC ships of the system are near the player
alt: The map of New York with the lane rings and named solars and a dashed circle around Planet Manhattan and Newark Station
recipe: tools/harnesses/fl_probe/scenarios/scene_system_overview.ini
:::

```mermaid
stateDiagram-v2
  [*] --> Spawned: formation placed in the bubble
  Spawned --> Near: within 2,500 m of a player
  Near --> Near: lifetime refilled every second
  Near --> Away: beyond 2,500 m of every player
  Away --> Near: a player comes close
  Away --> Gone: lifetime below 0
  Spawned --> Away
  Gone --> [*]
```

## Trade lanes, jump gates and docking rings

These are solars with behaviour. Each has a pilot (`pilot_solar_easiest`), a loadout and a faction, and its archetype gives it `hit_pts = 1e+36`, which weapons cannot wear down.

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

Entering a lane is a dock request at the first ring; Content grants it ([[HandleTradelaneRequest]]) and a [[CLaneAction]] carries the ship from ring to ring at 2,500 m/s (`[TradeLane] travel_speed`), so one 7.5 km leg takes 3 s at full speed. The [trade lane trail](#/trail/riding-a-trade-lane) follows that path through the code.

:::media media/system-anatomy/lane_rings_annotated.png
caption: The lane from Planet Manhattan: ring 148 from 1.8 km north-east of it and the lane beyond it to ring 149, 7,500 m away, 60 s after the player stopped 3 km east of ring 149; the boxes are NPC ships coloured by faction
alt: A trade lane ring with its four arms at the right, a line labelled 7499 m from it to a second ring far to the left, the player's ship and NPC ship boxes beyond it
recipe: tools/harnesses/fl_probe/scenarios/scene_lane_environment.ini
:::

### Jump gates and jump holes

A gate's `goto = Li02, Li02_to_Li01, gate_tunnel_bretonia` names the target system, the object a ship comes out of and the tunnel effect. Content keeps the gates and holes of each system as its jump list, and Common turns each `goto` into a connection record of the system. The `jumpgate` archetype docks through one sphere of 225 m radius at `HpDockMountA`, the `jumphole` through one of 150 m. An arriving ship appears on a 500 m ring 350 m behind the target gate or hole (`[JumpGate] arrival_ring_radius`, `arrival_distance_behind`) and glides in.

### Docking rings

A `dock_ring` has two docking spheres of 40 m (`HpDockMountA`, `HpDockMountB`) and leads with `dock_with` to the base of its planet. The [docking trail](#/trail/docking-at-a-base) follows a dock request.

## The environment the client builds

[[StarSysLoadINI]] reads the sections that only the client needs, in file order:

:::excerpt src/Freelancer/Client/Space/Environment/StarSys.cpp
from: else if \(reader\.IsHeader\("Background"\)\)
to: SpaceDustSetSystemDust\(&dust\);
caption: The star sphere's three meshes and the system dust from the system file
:::

- **The star sphere.** `[Background]` names three meshes: `basic_stars`, `complex_stars` and `nebulae` (Li01: `starsphere_stars_basic.cmp`, `starsphere_li01_stars.cmp`, `starsphere_li01.cmp`). [[StarSphereBackground::Render]] draws the loaded ones in the order basic stars, complex stars, nebulae; the detail setting chooses which are loaded: above 0.75 the nebulae and the complex stars, above 0.5 the nebulae and the basic stars, below that the nebulae alone, at 0.001 or less none.
- **The sun.** The `[Object]` `Sun_Li01` has the solar archetype `sun_2000` (radius 2,000 m) and `star = med_white_sun`, an entry of `DATA/SOLAR/stararch.ini` that names the glow, centre, lens flare, lens glow and spines and a radius of 3,000 m. [[CStarSphere]] draws them. The `[Sun]` keys of `decomp_extended.ini` fade them out in a lane, behind a nebula or behind an asteroid field.
- **The lights.** Li01 has four `[LightSource]` sections: `System_LIGHT`, a white directional light of 120,000 m range near the sun, and three point lights at Manhattan, Pittsburgh and Pittsburgh's moon (ranges 8,000, 5,000 and 3,000 m). `System_LIGHT` has `atten_curve = DYNAMIC_DIRECTION`: a directional light with a curve takes its direction from its own position to each object it lights ([[CEngineLight::ComputeDirection]]), so every object is lit from the sun's side. [[StarSysApplyObjectLighting]] gives each object the ambient colour of `[Ambient]` and up to eight of the lights in reach, largest range first; the [lighting guide](#/guide/object-lights-and-beam-lights) explains the count, and [deviations.md](../deviations.md#client-an-object-is-lit-by-up-to-8-lights) records it as a difference from the original's four.
- **Nebulae and asteroid fields.** Each `[Nebula]` and `[Asteroids]` section loads its field file into its zone; a nebula whose zone the system does not have is logged and left out.
- **Dust and music.** `[Dust]` names the dust of open space; a zone with `spacedust` brings its own dust, faded in with the immersion. `[Music]` names the space, danger and battle tracks; a zone with `music` plays its own track.

:::media media/system-anatomy/environment_annotated.png
caption: One frame west of Planet Manhattan looking towards the sun, with callouts on what li01.ini gives the client: the sun's star entry, the planet lit from the sun's side, its point light, the docking ring, lane ring 147 and the star sphere
alt: Planet Manhattan at the edge of the frame, the docking ring and a lane ring in front of it, the sun's glare to the left, labels with leader lines
recipe: tools/harnesses/fl_probe/scenarios/scene_lane_environment.ini
:::

## Random missions and the two fixes

The random missions of the job boards use the zones whose nickname contains `vignette`: Li01 has 56 `zone_li01_destroy_vignette_NN` spheres of 10 km (17 with `mission_type = unlawful`, 6 with `unlawful, lawful`, the rest lawful) and 13 `ZONE_Li01_vignetteNN_exclusion` spheres of 600 m, the holes cut into the fields for them. Two `[Fixes]` keys of `decomp_extended.ini`, both on by default and read by the server, change where the missions go and where traffic stays away:

- `mission_zones_skip_exclusions`: the original makes every zone with `vignette` in its nickname a lawful mission zone, the exclusion holes included ([[SystemZone::Parse]]). On, a zone with an exclusion flag or `exclusion` in its nickname is no mission zone. In a measured run at Planet New London 44 objective zone picks with the key on landed in no exclusion zone; with it off picks landed in `ZONE_Br01_vignette18_exclusion`.
- `population_sphere_per_system`: the original records a mission's 10 km population sphere without its system, so it keeps traffic out at the same coordinates in every system. On, the sphere applies in its own system; the spheres of story missions still apply everywhere.

The [random mission spawn guide](#/guide/random-mission-spawn-fixes) shows both with system overviews; [retail_bugs_fixed.md](../retail_bugs_fixed.md) lists them as GA-054 and GA-055.

## What you can change

In the data:

| File | What to change |
|---|---|
| `DATA/UNIVERSE/SYSTEMS/<system>/<system>.ini` | Objects, zones, encounters per zone, density and repop times, paths, lanes, lights, background, music |
| `DATA/MISSIONS/ENCOUNTERS/*.ini` | The formations of an encounter: ship classes, behaviour, arrival methods, `longevity` |
| `DATA/MISSIONS/faction_prop.ini`, `npcships.ini` | The formations and ship types of each faction |
| `DATA/SOLAR/solararch.ini`, `stararch.ini` | Solar meshes, docking spheres, suns |
| `DATA/SOLAR/ASTEROIDS/*.ini`, `NEBULA/*.ini` | Field contents and their exclusion zones |

In `decomp_extended.ini` (all server-side unless noted; the reference is [decomp_extended.md](../ini/decomp_extended.md)):

| Section | Keys | Default |
|---|---|---|
| `[SpacePop]` | `heartbeat_interval`, `near_zone_distance`, `density_radius_sp`, `density_radius_mp`, `lane_end_populate_distance` | 3 s, 2,000 m, 3,750 m, 9,200 m, 1,200 m |
| `[NpcSpawn]` | `spawn_radius`, `arrival_radius_min`, `arrival_radius_max`, `other_player_exclusion_radius`, `cruise_band_height`, `patrol_path_min_distance`, `patrol_path_step`, `tradelane_arrival_offset`, `tradelane_entry_min_distance`, `exclusion_spheres` | 2,500, 100, 1,875, 2,500, 500, 2,500, 200, 3,750, 5,000 m, true |
| `[NpcLife]` | `persist_distance_sp`, `persist_distance_mp`, `lane_end_persist_distance_sp`, `lane_end_persist_distance_mp` | 2,500, 2,500, 4,000, 4,000 m |
| `[PatrolPath]` | `dock_object_distance` | 5,000 m |
| `[TradeLaneAttack]` | `attacker_distance` | 1,400 m |
| `[Server]` | `object_update_radius` | 10,000 m |
| `[Visibility]` | `npc_view_distance` | 2,500 m |
| `[TradeLane]` | `travel_speed` (client and server) | 2,500 m/s |
| `[JumpGate]` | `arrival_distance_behind`, `arrival_ring_radius` | 350 m, 500 m |
| `[Zones]` | `allow_drag_modifier_below_one` (client and server, must match) | false |
| `[Fixes]` | `population_sphere_per_system`, `mission_zones_skip_exclusions` | true, true |

A larger `spawn_radius` with the same `npc_view_distance` makes heartbeat ships appear out of sight; a larger `persist_distance` keeps more ships alive and raises the server's load.

## Where the decomp differs from the original

The population, the placement and the lifetimes compute what the original computes, and the keys above default to the original's numbers. Apart from the two fixes, the decomp differs where the system data names something that is not there. The original faults on such data; the decomp logs it in `FLSpew.txt` and carries on: an `encounter` line that names no `[EncounterParameters]` of its system leaves the encounter out, a `patrol_path` encounter in a zone without a path is not placed on a path, and a formation whose first ship line rolls no ship is not spawned. [crash_offsets.md](../crash_offsets.md) lists each case with the original's crash offset.

## How the pictures were made

The `fl_probe` harness (`tools/harnesses/README.md`) made every picture in a single-player game in New York. The marker `zones` reads the system file itself and outlines each zone as its shape projects on the screen, coloured by the kind its keys give; the marker `ships` with `color_by = faction` colours each ship by its reputation group's affiliation; `spawn_points` marks where each ship announced by `NPC_SHIP_CREATED` was created and `track` the player's flight. Random population ran with seed 7, so another run shows other ships.

- `scene_system_overview.ini`: the zone map and navy6 from the system file, then the test mission `sysanatomy/flight_msn.ini` sends the invulnerable ship on two cruise gotos (west past Newark Station, then across the trade lane); at the end of the flight the overview camera looks at the area of the flight, 6 km around the player and the whole system. The marker `ships` with `labels = faction_type` names each ship by faction and ship type; title, legend and caption sit in bands outside the game's picture (`annotate margin = true`).
- `scene_spawn_bubble.ini`: the ship flies south at full throttle beside the lane with `[SpacePop] heartbeat_interval = 1`; the camera follows it from above.
- `scene_exclusion_gap.ini`: a test zone (`sysanatomy/test_zone_li01.ini`, appended to `li01.ini`) and a heartbeat of 1 s keep formations coming around the stationary, invulnerable ship; the `pop_sphere` step adds the exclusion sphere through Content.dll's own function.
- `scene_lane_environment.ini`: the ship waits 60 s beside the lane; then two free cameras.

## Related

- Atlas: [Random missions and population](#/atlas/random-missions-and-population), [Flight, cruise, trade lanes and docking](#/atlas/flight-and-docking), [Effects and lights](#/atlas/effects-and-lights).
- Trails: [a ship spawns](#/trail/spawning-a-ship), [riding a trade lane](#/trail/riding-a-trade-lane), [docking at a base](#/trail/docking-at-a-base).
- Trees: [objects](#/tree/objects), [server objects](#/tree/server-objects), [client objects](#/tree/client-objects), [random mission machines](#/tree/random-mission-machines).
- Guides: [random mission spawn fixes](#/guide/random-mission-spawn-fixes), [object lights and beam lights](#/guide/object-lights-and-beam-lights), [frame anatomy](#/guide/scene-rendering-frame-anatomy).
