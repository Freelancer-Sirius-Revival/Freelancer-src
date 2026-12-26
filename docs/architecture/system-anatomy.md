---
title: System INI files, zones, trade lanes and environment (New York, Li01)
summary: Which modules read a system INI file, what the zone keys do, and how trade lanes, jump gates, the client environment and space dust use the file. New York (Li01) is the example throughout.
cover: media/system-anatomy/cover.svg
schematic: media/system-anatomy/schematic.svg
tags: [Star systems, Rendering, Modding]
audience:
  - modders
  - contributors
symbols:
  - CSystemInfo::LoadFull
  - Universe::IZone
  - CZone::ReadZoneValues
  - SystemZone::Parse
  - ZonePopulation
  - PatrolPath
  - CStarSystem::Load
  - StarSysLoadINI
  - SpaceDustSetSystemDust
  - SpaceDustUpdate
depends_on: []
pipeline_test: false
---

## Scope

This guide documents the system INI file (`DATA/UNIVERSE/SYSTEMS/<system>/<system>.ini`) and the code that reads it, with New York (`LI01/li01.ini`) as example.

| Part | Code | Section |
|---|---|---|
| Sections of the file and the module that reads each | `Common.dll` [[CZone::ReadZoneValues]], `Content.dll` [[CSystemInfo::LoadFull]], `Server.dll` [[CStarSystem::Load]], client [[StarSysLoadINI]] | [System INI readers](#/guide/system-anatomy?section=system-ini-readers) |
| `[zone]` keys: damage, fields, population, paths, mission zones | [[SystemZone::Parse]], [[ZonePopulation]], [[PatrolPath]] | [Zones](#/guide/system-anatomy?section=zones) |
| Trade lanes, jump gates, docking rings | [[CSystemInfo::BuildTradeLanes]], [[CLaneAction]] | [Trade lanes](#/guide/system-anatomy?section=trade-lanes-jump-gates-and-docking-rings) |
| Star sphere, sun, lights, music | [[StarSysLoadINI]] | [Client environment](#/guide/system-anatomy?section=client-environment-rendering) |
| System and zone dust | [[SpaceDustSetSystemDust]], [[SpaceDustUpdate]] | [Space dust](#/guide/system-anatomy?section=space-dust-system-and-zone-effects) |

[NPC population spawning and lifetimes](#/guide/npc-population) documents how `Content.dll` spawns and removes NPC ships according to the population keys of the zones.

The decomp fixes [GA-055](#/guide/system-anatomy?section=mission-zones-and-ga-055) in this code (server-side only, always active): the original parses the asteroid clearings whose nicknames contain `vignette` as mission zones.

`[SpaceDust]`, `[PatrolPath]`, `[TradeLane]`, `[JumpGate]` and `[Sun]` are sections of [decomp_extended.ini](../ini/decomp_extended.md).

## System INI readers

| Section | Count in Li01 | Runtime data | Readers |
|---|---|---|---|
| `[SystemInfo]` | 1 | space colour, far clip, the local faction | client ([[StarSysLoadINI]]), Content |
| `[Archetype]` | 1 | the ships, solars, equipment and sounds loaded on system entry | client |
| `[EncounterParameters]` | 36 | the encounter files the zones may name | Content |
| `[TexturePanels]` | 1 | the shape table of the background and fields | client |
| `[Dust]` | 1 | [system and zone dust](#/guide/system-anatomy?section=space-dust-system-and-zone-effects) | client |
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

`Common.dll` reads every system when the universe loads and calls [[CZone::ReadZoneValues]] for each `[zone]`. The other three readers load one system at a time:

- The client reads the file when the player enters the system.
- A multiplayer server loads all systems at its start ([[SysDB_PreloadSystems]]). In single player, or with `[Server] preload_systems = false`, the server loads the system when its first player arrives ([[CStarSystem::AddPlayer]]), as in the original. In multiplayer, [[CStarSystem::Load]] reads the `[Object]` sections. In single player, client and server share an object database, so the server wraps the solars that the client has already created.
- The server's `SYSTEM_LOADED` event calls [[CSystemInfo::LoadFull]] in `Content.dll`, which reads the pilots, reputations and voices of stations and rings, the zone populations, the patrol paths and the trade lanes.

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

`base = Li01_01_Base` makes Planet Manhattan the base, and `dock_with` on the docking ring 4.2 km from the planet's centre docks ships at the same base. The client creates each solar in [[SpawnWorldSolarFromObjectSection]] using [[CSolar::ReadObj]], the same reader as Common. In multiplayer, [[CStarSystem::SyncSolarsToPlayer]] sends the arriving player damage updates for static solars and creates dynamic solars spawned by missions. The update lists each lost part of a solar with the fate `DISAPPEAR`, and the client removes it. The server also sends the ID of each static solar that is destroyed, because the client has created it from the system file. A destroyed static solar comes back when the server starts again, in single player when the player leaves the system.

> **Original bugs, fixed in the decomp:** [GA-246](../retail_bugs_fixed.md#ga-246), [GA-247](../retail_bugs_fixed.md#ga-247)
>
> - **GA-246.** The original server lists a lost part only with 0 hit points, so it stays visible and solid for the arriving player. The stock wrecks lose their parts through a fuse such as `fuse_suprise_li_elite`, which burns when a player comes within 10 km for the first time. Players who enter the system later see whole ships.
> - **GA-247.** The original server does not tell the arriving player about destroyed solars. A wreck or a weapons platform that another player has destroyed is there again and takes no damage.

:::media media/system-anatomy/wreck_parts.jpg
caption: A stock wreck in the Badlands of New York for a player who enters the system after its parts are gone (GA-246).
alt: The same Defender twice. On the left it is whole, on the right the wing, the tail and the glass of the cockpit are missing.
recipe: tools/harnesses/fl_probe/scenarios/scene_wreck_parts.ini
:::

## Zones

Each `[zone]` defines a volume with `pos`, `rotate`, `size` and a shape: `SPHERE`, `ELLIPSOID`, `BOX`, `CYLINDER`, `RING` or `MESH`. Li01 has 267 cylinders (all of them path zones), 113 spheres, 19 ellipsoids and 15 boxes.

`edge_fraction` sets the width of the transition from zero immersion at the boundary to full immersion inside. `GetImmersion` on [[Universe::IZone]] returns the immersion.

Each module reads a different set of `[zone]` keys.

| Kind | Keys | Read by | What they do |
|---|---|---|---|
| Physical | `damage`, `drag_modifier`, `interference` | Common, Server | Damage per second (negative: repair), drag multiplier and scanner interference |
| Look and sound | `spacedust`, `spacedust_maxparticles`, `music`, `edge_fraction` | Common, client | Dust inside the zone, the zone's music track |
| Field and exclusion | `property_flags` and the zone references in `[Asteroids]` or `[Nebula]` | Common, client, server | Field boundaries and clearings. The field file lists the zones to clear in `[Exclusion Zones]` |
| Population | `encounter` with its `faction` lines, `density`, `repop_time`, `relief_time`, `max_battle_size`, `density_restriction`, `population_additive`, `tradelane_attack` | Content | Which formations spawn and how often |
| Path | `path_label`, `usage`, `mission_eligible` | Content | The zone is one leg of a patrol or trade path |
| Trade lane | a nickname containing `Tradelane` on a `BOX` more than ten times longer than wide | Content | Traffic emerging from a lane |
| Mission | `mission_type`, `vignette_type`, a nickname containing `vignette` | Content | A place a random mission may use |
| Name and map | `ids_name`, `ids_info`, `visit`, `property_fog_color` | Common, client | Name, infocard, nav map visibility and the colour of a nebula zone on the nav map. The colour of the fog in space is `color` in `[Fog]` of the nebula file |

The game ignores the editor fields `toughness`, `pop_type`, `faction_weight`, `attack_ids`, `lane_id`, `tradelane_down`, `sort` and `comment`.

:::media media/system-anatomy/system_zones_annotated.png
caption: All 414 zones of li01.ini by kind. Grey: 267 path cylinders. Green: population zones. Orange: 11 asteroid, debris and nebula fields. Cyan: eight trade lane zones and the lane rings; the zones of the other two lanes are also exclusion zones and therefore red. Dashed yellow: 56 mission spheres. Red: 38 exclusion zones. Magenta: seven damage zones. White: eight other zones.
alt: A top-down map of the system with hundreds of overlapping outlines in grey, green, orange, cyan, yellow, red and magenta, the planets, stations and gates named, a legend with the count of each kind
recipe: tools/harnesses/fl_probe/scenarios/scene_system_overview.ini
:::

### Physical zones

[[CSimple::UpdateZones]] stores the smallest physical zone at the ship's position and the ship's immersion in it. [[CSrvShip::TickZoneDamage]] multiplies the zone's `damage` by this immersion. [Ship damping](#/guide/flight-response?section=engine-kill-and-zone-drag) uses the full `drag_modifier` regardless of immersion.

> **Original bug, fixed in the decomp:** [CO-072](../retail_bugs_fixed.md#co-072)
>
> A zone with only `drag_modifier` and no damage or interference does not slow ships. Client and server must both be the decomp for the fix.

[[CSrvShip::TickZoneDamage]] accumulates the damage and applies it once more than one second has passed and the accumulated amount exceeds 1% of the ship's total maximum hit points ([[CEqObj::GetTotalMaxHitPts]], which includes equipment and surviving damage groups). Applying damage resets the accumulated amount but not the elapsed time. A negative `damage` [repairs ships](../deviations.md#weapons-equipment-and-objects) in the same steps.

| Zone | Shape | Damage per second |
|---|---|---|
| `Zone_Li01_sun_death` | sphere, 10,000 m | 10,000 |
| `Zone_Li01_Manhattan_death`, `_Pittsburgh_death`, `_Maine_death` | spheres 50 to 100 m larger than the planets | 2,000,000 |
| `Zone_li01_badlands_radiation`, `1`, `2` | spheres of 1,200 to 2,000 m in the Badlands | 40 to 50, with interference 0.4 to 0.5 |

The death zones also set `density = 0`, so no population ship spawns for a player for whom a death zone is the smallest zone at the ship ([eligible zones](#/guide/npc-population?section=eligible-population-zones)).

### Asteroid fields, nebulae and exclusion zones

Each `[Asteroids]` or `[Nebula]` section names a field file and a zone. The field file lists zones under `[Exclusion Zones]`: an asteroid field has no asteroids inside such a zone, and a nebula can set a longer view distance inside it. [Asteroid field layers, billboard fades and nebula fog](#/guide/asteroid-fields-and-nebulae) documents the two exclusion lists of Tau-37.

The Badlands file `li01_badlands_asteroids.ini` lists 14 exclusions: the low-density region, a jump hole, the gate to Iw03, a trade lane zone, two stations and four `ZONE_Li01_vignetteNN_exclusion` clearings for random missions. Seven `Zone_Li01_Exclusion_Tradelane_NNN` spheres of radius 850 m clear the Pittsburgh debris around lane rings.

The [Badlands frame dissection](#/guide/frame-draw-order?section=fog-and-asteroids-in-the-badlands) shows fog and cloud puffs. Nebula `[Lightning]` is incomplete and never renders ([Dormant features](#/guide/dormant-features)).

### Mission zones and GA-055

[[SystemZone::Parse]] marks a zone as a candidate for the objective of a random mission when it has a `mission_type` line or a nickname containing `vignette` (case-sensitive). It skips the nickname rule for an exclusion zone, identified by an exclusion bit in `property_flags` or by `exclusion` in the nickname. [GA-055](#/guide/random-mission-spawn-fixes?section=ga-055-exclusion-zones-parsed-as-mission-zones) documents the rule, the effect and the [New London test capture](#/guide/random-mission-spawn-fixes?section=ga-055-test-capture-at-planet-new-london).

> **Original bug, fixed in the decomp:** [GA-055](../retail_bugs_fixed.md#ga-055)
>
> The nickname rule also applies to exclusion zones of asteroid fields. In Li01 the game parses 69 zones as mission zones: 56 mission spheres and 13 small asteroid clearings named `ZONE_Li01_vignetteNN_exclusion`.

### Population keys

[[ZonePopulation::ParseValue]] reads `encounter = name, level, chance`. The name selects an `[EncounterParameters]` entry of the system file, the level sets the ship difficulty and the chance sets the encounter's relative weight. The `faction` lines after it name the participating factions and their weights. When no `[EncounterParameters]` entry has the name, `ParseValue` logs an error and skips the encounter and its `faction` lines.

| Key | Meaning |
|---|---|
| `density` | The highest `density` among the zones at the ship is the population limit. [[ZonePopulation::RollSpawnChance]] spawns nothing while this many NPC ships are within 3,750 m (single player, `[SpacePop] density_radius_sp`) or 9,200 m (multiplayer, `density_radius_mp`) of the player |
| `repop_time` | Divides the spawn chance of each heartbeat pass: (limit - nearby NPC ships) / `repop_time` |
| `max_battle_size` | While the player is in combat, the zone spawns a formation only while the player has fewer hostile contacts than this |
| `relief_time` | Seconds after the player's last combat before the zone spawns again |
| `density_restriction = count, class` | Limit for NPC ships of one class within 3,750 m. Li01's path zones allow one patroller of each kind, four lawfuls and four unlawfuls |
| `population_additive` | When `true` (default), the zone is also a candidate for players outside it ([eligible zones](#/guide/npc-population?section=eligible-population-zones)). The sun, Manhattan and Pittsburgh death zones set `false` |
| `tradelane_attack` | Percentage chance that a hostile patrol attacks a trade lane |

Example: the eastern Badlands zone. `area_scout` names the entry for `missions\encounters\area_scout.ini`.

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

### Patrol paths

Li01 groups its 267 cylinders by `path_label` into 51 patrol routes and four trade routes. Each cylinder has a radius of 750 m. The ten legs of `navy6` form a 183 km loop east of the sun.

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

[[CSystemInfo::BuildPatrolPaths]] groups the cylinders by label, and the [[PatrolPath]] constructor joins their endpoints in index order. Each endpoint lies half a cylinder length from the centre along the axis. When the first and last points match, the path is a loop. Ships on the path can dock at rings, gates, stations and holes within 5,000 m of a path point (`[PatrolPath] dock_object_distance`).

For `behavior = patrol_path`, [[PlaceCruising]] picks a random segment of the zone's path inside the zone and tests 15 positions along it, 200 m apart (`[NpcSpawn] patrol_path_step`). The leader must spawn at least 2,500 m from the player (`patrol_path_min_distance`; 200 m on arrival) and then flies from point to point. Only this placement gives the leader a path, so a `patrol_path` formation in a zone without `path_label`, or placed by another arrival method, is not spawned; the server logs an error once per zone or encounter.

:::media media/system-anatomy/patrol_navy6_annotated.png
caption: The ten zones of the navy6 patrol path, numbered by path_label index, with arrows in path order.
alt: Ten yellow bands forming a closed loop east of the sun, numbered 1 to 10 with arrows along each
recipe: tools/harnesses/fl_probe/scenarios/scene_system_overview.ini
:::

## Trade lanes, jump gates and docking rings

### Trade lanes

A lane is a chain of `Trade_Lane_Ring` objects linked by `prev_ring` and `next_ring`. Content builds the chains in [[CSystemInfo::BuildTradeLanes]]. Li01 has 10 lanes of 5 to 12 rings, 30 to 82.5 km long. The rings stand about 7,500 m apart. The end rings have `tradelane_space_name`, the name of the place at that end shown on the lane's target and arrival text (196766 at ring 147 is Planet Manhattan).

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

A ship requests docking at the first ring. [[HandleTradelaneRequest]] grants entry and [[CLaneAction]] moves the ship between rings at 2,500 m/s (`[TradeLane] travel_speed`). A 7.5 km leg takes 3 s at full speed. The [trade lane trail](#/trail/riding-a-trade-lane) follows a lane entry through the code.

:::media media/system-anatomy/lane_rings_annotated.png
caption: Manhattan trade lane between rings 148 and 149. Faction colours identify nearby NPCs.
alt: A trade lane ring with its four arms at the right, a line labelled 7,499 m from it to a second ring far to the left, the player's ship and NPC ship boxes beyond it
recipe: tools/harnesses/fl_probe/scenarios/scene_lane_environment.ini
:::

### Jump gates and jump holes

A gate's `goto = Li02, Li02_to_Li01, gate_tunnel_bretonia` names the target system, the object a ship comes out of and the tunnel effect. Content keeps the gates and holes of each system as its jump list, and Common turns each `goto` into a connection record of the system. The `jumpgate` archetype docks through one sphere of 225 m radius at `HpDockMountA`, the `jumphole` through one of 150 m. An arriving ship appears on a 500 m ring 350 m in front of the target gate or hole (`[JumpGate] arrival_ring_radius`, `arrival_distance_behind`) and glides in.

> **Original bugs, fixed in the decomp:** [CB-240](../retail_bugs_fixed.md#cb-240), [CB-210](../retail_bugs_fixed.md#cb-210)
>
> Two bugs of gates and holes:
>
> - **CB-240.** The walls of the jump tunnel are uneven and flicker when the gate is far from the centre of its system. A point is up to 6 m out of place at 50 km and 24 m at 200 km.
> - **CB-210.** The ship's computer says nothing at a jump hole, because the game asks for a voice line that the stock files do not have. In the decomp it says "Anomaly detected" when the player discovers one. `[Hud] jump_hole_voice = false` turns this off.

### Docking rings

A `dock_ring` has two docking spheres of 40 m (`HpDockMountA`, `HpDockMountB`). Its `dock_with` names the base of its planet. The [docking trail](#/trail/docking-at-a-base) follows a dock request.

## Client environment rendering

[[StarSysLoadINI]] reads the sections of the system file in file order. The excerpt shows the `[Background]` and `[Dust]` readers.

:::excerpt src/Freelancer/Client/Space/Environment/StarSys.cpp
from: void LoadBackgroundSection\(INIReader& reader\)
to: SpaceDustSetSystemDust\(&dust\);
caption: Star sphere meshes and system dust settings
:::

- **Star sphere meshes.** In Li01, `[Background]` assigns `basic_stars`, `complex_stars` and `nebulae` to `starsphere_stars_basic.cmp`, `starsphere_li01_stars.cmp` and `starsphere_li01.cmp` respectively. [[StarSphereBackground::Render]] draws loaded meshes in that order. Above 0.75 detail the client loads complex stars and nebulae. Between 0.5 and 0.75 it substitutes basic stars. At 0.5 or below it loads only nebulae, and at 0.001 or below it loads nothing.
- **Sun rendering.** The `[Object]` `Sun_Li01` has the solar archetype `sun_2000` (radius 2,000 m) and `star = med_white_sun`, an entry of `DATA/SOLAR/stararch.ini` that names the glow, centre, lens flare, lens glow and spines and a radius of 3,000 m. [[CStarSphere]] draws them. The `[Sun]` keys of `decomp_extended.ini` fade them out in a lane, behind a nebula or behind an asteroid field.
- **System light sources.** `System_LIGHT` is a white directional light near the sun with a 120,000 m range. With `atten_curve = DYNAMIC_DIRECTION`, [[CEngineLight::ComputeDirection]] aims it at each object separately, so planets on opposite sides of the sun are each lit from the sun's side. The three point lights at Manhattan, Pittsburgh and Pittsburgh's moon reach 8,000, 5,000 and 3,000 m respectively.
- **Light selection.** [[StarSysApplyObjectLighting]] combines ambient colour with up to eight lights (four in the original). The [selection algorithm](#/guide/object-lights-and-beam-lights?section=light-selection-in-collectnearbylights) can leave slots empty.
- **Nebulae and asteroid fields.** Each `[Nebula]` and `[Asteroids]` section assigns a field file to a zone. The client logs and skips nebulae with missing zones.
- **Dust and music.** `[Dust]` defines dust in open space. At high detail the client samples zone `spacedust` [60 m ahead of the camera](#/guide/system-anatomy?section=space-dust-system-and-zone-effects). `[Music]` selects the space, danger and battle tracks. A zone can override the track with `music` ([Music in space](#/guide/sound-and-voice?section=music-in-space)).

> **Original bug, fixed in the decomp:** [CB-025](../retail_bugs_fixed.md#cb-025)
>
> The sun's glare fades over 2 s instead of 1 s in trade lanes and behind nebulae and asteroid fields, and the lens flare reacts about 1 s too late to an object in front of the sun. The keys `zone_occlusion_fade_in` and `zone_occlusion_fade_out` of `stararch.ini` have no effect.

:::media media/system-anatomy/environment_annotated.png
caption: View towards the sun from west of Planet Manhattan. Labels identify the sun's star entry, the planet's sunlit side and point light, the docking ring, lane ring 147 and the star sphere.
alt: Planet Manhattan at the edge of the frame, the docking ring and a lane ring in front of it, the sun's glare to the left, labels with leader lines
recipe: tools/harnesses/fl_probe/scenarios/scene_lane_environment.ini
:::

## Space dust: system and zone effects

[[SpaceDustUpdate]] places every dust effect at a point 60 m ahead of the camera, each frame.

The system INI names the system effect with `[Dust] spacedust`. [[SpaceDustSetSystemDust]] stores the name and the two amounts `[SpaceDust] system_dust` (default 80) and `system_dust_low_detail` (default 30). The intensity of the system effect is the amount interpolated by the dust detail option, from `system_dust_low_detail` at 0 to `system_dust` at 1, times 0.002: 0.16 for 80 at full detail, 1.0 for the maximum 500. The amount sets the intensity of the effect, not a number of streaks.

When the dust detail is above 0.75, [[SpaceDustUpdate]] also looks up the smallest [zone](#/guide/system-anatomy?section=zones) at the dust point that has a `spacedust` key. That zone's effect has the intensity `spacedust_maxparticles` × 0.002 × the immersion of the dust point; a zone without `spacedust_maxparticles` uses 50. When the zone changes, the previous zone effect continues at its intensity × (1 - immersion in the new zone) until that value is 1e-5 or less. Zone effects do not depend on the two system amounts, so with both at 0 zone dust stays visible above 0.75 dust detail. The dust point can be inside a zone before the ship is.

> **Original bug, fixed in the decomp:** [CB-291](../retail_bugs_fixed.md#cb-291)
>
> Eleven zones of the original have a misspelt dust key, for example `pacedust`, so their dust is missing or too thin. The decomp also reads the misspelt keys.

The contrails on the wings are [equipment effects](#/guide/alchemy-effects) and do not depend on the dust settings.

:::media media/system-anatomy/dust.mp4
caption: The same flight with both [SpaceDust] amounts at 0 (left) and 500 (right), default camera. During the turn the dust streaks change direction across the view; the two contrails stay attached to the wings.
alt: The Defender passes Manhattan with and without white dust streaks. The ship and the docking rings line up throughout the turn.
symbols: [SpaceDustSetSystemDust, SpaceDustUpdate]
recipe: tools/harnesses/fl_probe/scenarios/scene_flight_response.ini
:::

## Data files

| File | Settings |
|---|---|
| `DATA/UNIVERSE/SYSTEMS/<system>/<system>.ini` | Objects, zones, encounters per zone, density and repop times, paths, lanes, lights, background, music |
| `DATA/MISSIONS/ENCOUNTERS/*.ini` | The formations of an encounter: ship classes, behaviour, arrival methods, `longevity` |
| `DATA/MISSIONS/faction_prop.ini`, `npcships.ini` | The formations and ship types of each faction |
| `DATA/SOLAR/solararch.ini`, `stararch.ini` | Solar meshes, docking spheres, suns |
| `DATA/SOLAR/ASTEROIDS/*.ini`, `NEBULA/*.ini` | Field contents and their exclusion zones |
