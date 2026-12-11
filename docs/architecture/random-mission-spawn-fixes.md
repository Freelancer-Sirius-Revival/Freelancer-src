---
title: Random missions, population spheres and vignette zones
summary: Two defects of the original's random missions and their fixes - an exclusion sphere that stops random NPC traffic at its coordinates in every system, and the exclusion zones of vignettes offered as lawful mission zones - with the system maps that show them.
audience:
  - contributors
  - modders
symbols:
  - SpacePopAddExclusionSphere
  - SpacePopSpheresOfSystem
  - CSpacePop::PopulateZones
  - CRmVignetteMachine::HandlePreBattle
  - SystemZone::Parse
  - CRandomMissionLoader::PickObjectiveZone
depends_on: []
pipeline_test: false
---

## Purpose

Random population fills space around the players with NPC traffic: Content.dll's [[CSpacePop]] spawns ships from the population of the zones around each player's ship. A random mission (a vignette, the job board's combat missions) needs the space around its fight free of that traffic, so it records a population exclusion sphere there while a player is near. Random mission offers pick an objective zone for their fight from the zones of a system that are marked as mission zones.

The original game has a defect in each: an exclusion sphere records no system, so it suppresses traffic at the same coordinates in every system; and every zone whose nickname contains `vignette` counts as a lawful mission zone, the holes that vignettes cut into asteroid fields included. The decomp fixes both behind two `[Fixes]` keys of `decomp_extended.ini`, `population_sphere_per_system` and `mission_zones_skip_exclusions`, both on by default ([retail_bugs_fixed.md](../retail_bugs_fixed.md), GA-054 and GA-055). The Atlas subject [Random missions and population](#/atlas/random-missions-and-population) lists the code around them.

## Exclusion spheres

### How a sphere comes and goes

When a player comes within 10 km of a vignette's target ships, [[CRmVignetteMachine::HandlePreBattle]] adds a sphere of 10 km around them; [[CRmVignetteMachine::HandleApproachMain]] does the same around the main battle. [[CRmVignetteMachine::Shutdown]] removes both when the mission ends. Story missions keep traffic out with `Act_RandomPopSphere` ([[CActRandomPopSphere::Execute]]), whose spheres apply in every system.

:::excerpt CRmVignetteMachine::HandlePreBattle
from: A player within 10000: the population is kept out
to: m_AreaReached = 1;
caption: A vignette's sphere around its target ships, recorded with the mission's system
:::

The spheres live in one list, `g_SpacePopExclusionSpheres`. Each record holds a centre, a radius and, in the decomp, the system it was added for (`SystemID`; 0 for a story mission's sphere). [[SpacePopSpheresOfSystem]] gives the spheres that apply in a system: with the fix those of that system and those of no system, without it every sphere.

:::excerpt SpacePopSpheresOfSystem
caption: The spheres that apply in a system
:::

### Where the spheres stop traffic

[[CSpacePop::HandleMessage]] populates on the controller's heartbeat ([[CSpacePop::PopulatePlayers]], every player not in a trade lane) and when a player enters a system or launches ([[CSpacePop::PopulateAround]]) or enters a trade lane (around the lane's far end, [[CSpacePop::PopulateAtLaneEnd]]). Every path tests the player's position against the spheres of the player's system first and spawns nothing inside one ([[SpacePopPositionIsExcluded]], [[CSpacePop::PopulateZones]], [[CSpacePop::PopulateArrival]]); the spheres also go into each spawn request, where the placement of a new ship avoids them.

:::excerpt CSpacePop::PopulateZones
from: The position must be outside every exclusion sphere of the system
to: return;
caption: No population at a player inside a sphere of the player's system
:::

```mermaid
flowchart LR
  Vignette["CRmVignetteMachine::HandlePreBattle"] --> Add["SpacePopAddExclusionSphere"]
  Story["CActRandomPopSphere::Execute"] --> Add
  Add --> List["g_SpacePopExclusionSpheres"]
  List --> OfSystem["SpacePopSpheresOfSystem"]
  OfSystem --> Zones["CSpacePop::PopulateZones"]
  OfSystem --> Around["SpacePopPositionIsExcluded"]
  Zones --> Spawn["spawn requests"]
  %% anchor Vignette -> CRmVignetteMachine::HandlePreBattle
  %% anchor Story -> CActRandomPopSphere::Execute
  %% anchor Add -> SpacePopAddExclusionSphere
  %% anchor OfSystem -> SpacePopSpheresOfSystem
  %% anchor Zones -> CSpacePop::PopulateZones
  %% anchor Around -> SpacePopPositionIsExcluded
```

### What the defect does

Without the system, a sphere of a mission running in New York (Li01) also suppresses traffic around a player at the same coordinates in California (Li02), or in any other system. In single player the effect is short: a player who leaves the mission's system fails the mission, and its spheres go. In multiplayer every player of every system near those coordinates gets no random traffic while the mission runs.

The pictures show it with a sphere the harness adds itself: one sphere of 10 km at the player's position in New York, recorded for California, then 90 s of random population. Ships that came after the sphere are drawn in magenta. Before the fix nothing spawns around the player; with the fix the sphere does not apply in New York and traffic comes.

:::media media/random-mission-spawn-fixes/spawn_li02_pair.png
caption: New York from above, 8 km around the player, 90 s after a sphere recorded for California was added at the player's position: left without the fix (no new ship), right with it
alt: Two views from above of the space around the player near Planet Manhattan, with a dashed orange circle of 10 km; the right one has new ships in magenta
recipe: tools/harnesses/fl_probe/scenarios/scene_spawn_pair.ini
:::

## Vignette exclusion zones as mission zones

### How a zone becomes a mission zone

When Content.dll loads a system, [[SystemZone::Parse]] reads each zone. A `mission_type` line sets the zone's lawful and unlawful flags; a nickname that contains `vignette` sets the lawful flag. [[CRandomMissionLoader::PickObjectiveZone]] collects the mission zones near the offering base ([[CollectMissionZones]]), keeps the lawful ones for a lawful offer faction, and picks one at random as the objective zone of the offer.

The asteroid fields of the stock data cut a hole of 600 m for each vignette site out of their asteroids: a zone named `ZONE_<system>_vignette<n>_exclusion`, listed under the field's `[Exclusion Zones]`. Their nicknames contain `vignette`, so the original offers them as lawful mission zones: 72 such zones in the stock data. Each lies on the vignette's own `destroy_vignette` zone; for most of them that zone is lawful anyway and the hole is a second entry for the same site, for some the vignette's zone is meant for unlawful missions only.

With the fix an exclusion zone is left out: its property flags hold the exclusion bit (`property_flags = 131072`) or its nickname contains `exclusion`, in any case.

:::excerpt SystemZone::Parse
from: else if \(strstr\(reader->GetValueString\(\), "vignette"\) != nullptr\)
to: Lawful = true;
caption: A vignette's exclusion zone is no lawful mission zone with the fix
:::

:::excerpt src/Game/Content/Universe/SystemZoneEnumerator.cpp
from: A zone that cuts an exclusion out of an asteroid field or a nebula
to: return ContainsNoCase\(nickname, "exclusion"\);
caption: The test for an exclusion zone
:::

### The offers of New London

Planet New London (Br01) builds its job board's offers when the player docks. The map shows every zone picked for an offer, with the number of picks; a vignette's exclusion zone is drawn in red and named. Before the fix one pick of the run lands in `ZONE_Br01_vignette18_exclusion`; with the fix none does.

:::media media/random-mission-spawn-fixes/rm_zones_map_pair.png
caption: New London from above with the objective zones picked for New London's offers (seed 3): left without the fix, one pick in ZONE_Br01_vignette18_exclusion (red); right with it
alt: Two maps of New London from above with cyan circles at the picked zones; the left one has one red circle
recipe: tools/harnesses/fl_probe/scenarios/scene_rm_zones.ini
:::

:::media media/random-mission-spawn-fixes/before/rm_zones_hole_annotated.png
caption: ZONE_Br01_vignette18_exclusion from 3 km away: the 600 m hole in the debris field, picked for an offer before the fix
alt: A debris field with a red circle around a clear area at its centre
recipe: tools/harnesses/fl_probe/scenarios/scene_rm_zones.ini
:::

## Data files and modding hooks

- System INI `[zone]`: `mission_type = lawful, unlawful` makes a zone a mission zone for those factions; `vignette_type` gives the kind of vignette placed there; a nickname with `vignette` makes the zone a lawful mission zone unless it is an exclusion zone (with the fix).
- Asteroid field and nebula files: `[Exclusion Zones]` `exclusion = <zone>` cuts the zone out of the field; such a zone carries `property_flags = 131072` in the stock data.
- Mission scripts: `Act_RandomPopSphere = <on|off>, <x>, <y>, <z>, <radius>` adds or removes a sphere that applies in every system.

## Differences from the original

| Key (`[Fixes]` of `decomp_extended.ini`) | Default | With the key false |
|---|---|---|
| `population_sphere_per_system` | true | A random mission's sphere applies at its coordinates in every system, as in the original. |
| `mission_zones_skip_exclusions` | true | Every zone with `vignette` in its nickname is a lawful mission zone, the vignettes' exclusion zones included, as in the original; read when the universe is loaded. |

Both keys belong to the server side. Neither changes packets or saves.

## How the pictures were made

The `fl_probe` harness (`tools/harnesses/README.md`) ran each scenario twice, once with the key false (`--setting '[Fixes] <key> = false'`) and once with the scenario's own value, and a pair step put the two pictures side by side.

- `scene_spawn_pair.ini`: the `pop_sphere` step calls Content.dll's [[SpacePopAddExclusionSphere]] with the system California at the player's position in New York; the marker `ships` with `fresh = true` remembers the ships of that moment, so later ones are drawn in another colour; the overview camera looks straight down.
- `scene_rm_zones.ini`: the probe records the zone of every offer pick (its hook on Content.dll's import of `pub::Zone::GetSystem` inside `PickObjectiveZone`) and draws them with the marker `rm_offers`; the player launches so that the camera can look at the system from above. The missions tier checks the same with numbers: `rm_vignette_zones.ini` and `rm_job_board.ini`, and `pop_sphere_system.ini` for the spheres.
