---
title: Random mission offers and spawns
summary: How job-board random missions select zones, build offers and spawn encounters, and how the decomp fixes cross-system traffic suppression and asteroid-clearing spawns.
cover: media/random-mission-spawn-fixes/cover.svg
audience:
  - contributors
  - modders
symbols:
  - BuildMissionVendorOffers
  - CRandomMissionLoader::CreateMission
  - CRandomMissionGenerator::BuildOffer
  - CBaseSupport::OnMissionResponse
  - CDestroyMission::CreateRuntimeMachines
  - CRmVignetteMachine::HandleStart
  - SpacePopAddExclusionSphere
  - SpacePopSpheresOfSystem
  - CSpacePop::PopulateZones
  - CRmVignetteMachine::HandlePreBattle
  - SystemZone::Parse
  - CRandomMissionLoader::PickObjectiveZone
depends_on: []
pipeline_test: false
---

## Job offers and encounter triggers

When you dock, `Content.dll` chooses a destination, an enemy faction and a reward for each job on the mission board. Accepting a job starts a **vignette**, the encounter that sets waypoints and brings in mission ships as you approach. The offer below sends a solo pilot to the Pittsburgh Debris Field.

:::media media/scene-rendering-frame-anatomy/li01-bar/final.png
caption: Manhattan job board. The selected Liberty Security Force contract pays 2,150 credits for a difficulty 1 job against Liberty Rogues. The offer already names the enemy and the area before the player accepts.
alt: The first row selects a Liberty Security Force offer. The description identifies the Pittsburgh Debris Field, the target faction and the absence of friendly backup.
recipe: tools/harnesses/fl_probe/scenarios/scene_anatomy_bar.ini
:::

### Encounter distances

For a mission with an initial target group, the server reserves the area before any mission ships appear.

```mermaid
flowchart TB
  Base["Dock at a base<br/>Choose an employer and difficulty"] --> Zone["Choose an objective zone and enemy faction"]
  Zone --> Offer["Build the encounter and list the job"]
  Offer -->|Player accepts| Controller["Create the mission controller"]
  Controller --> Start["Set the first waypoint"]
  Start -->|Initial target group| Far["Within 10 km<br/>Exclude ambient traffic"]
  Far --> Near["Within 2.5 km by default<br/>Spawn the first target group"]
  Near -->|Encounter ends| Check{"Survivors or more groups?"}
  Check -->|No| Done["Report success"]
  Check -->|Yes| Main["Guide the player to the main battle"]
  Start -->|No initial target group| Main
  %% anchor Base -> BuildMissionVendorOffers
  %% anchor Zone -> CRandomMissionLoader::CreateMission
  %% anchor Offer -> CRandomMissionGenerator::BuildOffer
  %% anchor Controller -> CBaseSupport::OnMissionResponse
  %% anchor Start -> CRmVignetteMachine::HandleStart
  %% anchor Far -> CRmVignetteMachine::HandlePreBattle
  %% anchor Near -> CRmVignetteMachine::HandleTargetBattle
  %% anchor Check -> CRmVignetteMachine::OnTargetBattleOver
  %% anchor Done -> CRmVignetteMachine::HandleSucceeded
  %% anchor Main -> CRmVignetteMachine::HandleApproachMain
```

[[CContentBase::LoadFactions]] reads the difficulty range and optional weight from `[BaseFaction] mission_type` in `mbases.ini`. [[GenerateVendorMissions]] selects among friendly and neutral employers. [[CRandomMissionGenerator::BuildOffer]] uses the encounter choices in `RandomMissions\VignetteParams.ini`.

After the briefing, [[CDestroyMission::CreateRuntimeMachines]] builds the encounter from the chosen offer. With the default settings, a solo player approaching the first target group enters the traffic exclusion sphere at 10 km. **At 6 km the area can still look empty.** The ships appear at 2.5 km. The server setting `[RandomMission] ship_spawn_range` in `decomp_extended.ini` changes the spawn distance independently.

## Traffic suppression and mission placement bugs

In the original game, a mission can suppress NPC traffic at the same coordinates in another star system. A second bug lets the mission generator choose a hole in an asteroid field as a mission site because its name contains `vignette`. The maps compare the locations affected by each bug before and after the fixes.

Both fixes are always on in the decomp without a setting: [[CSpacePop]] confines random-mission exclusion spheres to their own system, and [[SystemZone::Parse]] filters out exclusion zones when selecting objectives. See [GA-054 and GA-055](../retail_bugs_fixed.md) and [Random missions and population](#/atlas/random-missions-and-population).

## Exclusion spheres

### Sphere creation and removal

[[CRmVignetteMachine::HandlePreBattle]] reserves a 10 km sphere around the first encounter site. [[CRmVignetteMachine::HandleApproachMain]] does the same around the main battle. [[CRmVignetteMachine::Shutdown]] removes both when the mission ends. Story missions use `Act_RandomPopSphere` ([[CActRandomPopSphere::Execute]]), whose spheres apply in every system.

:::excerpt CRmVignetteMachine::HandlePreBattle
from: A player within 10000: the population is kept out
to: m_AreaReached = 1;
caption: A vignette's sphere around its target ships, recorded with the mission's system
:::

Each entry in `g_SpacePopExclusionSpheres` stores a centre and radius. The decomp also records a `SystemID`, so [[SpacePopSpheresOfSystem]] returns spheres for the requested system plus story mission spheres (`SystemID = 0`).

:::excerpt SpacePopSpheresOfSystem
caption: Population exclusion spheres by system
:::

### Traffic exclusion rules

[[CSpacePop::HandleMessage]] checks for traffic on each heartbeat for players outside trade lanes ([[CSpacePop::PopulatePlayers]]), on launch or system entry ([[CSpacePop::PopulateAround]]) and at the far end of a lane when a player enters it ([[CSpacePop::PopulateAtLaneEnd]]). The checks affect both the player who prompts a spawn and the position chosen for each ship.

:::excerpt CSpacePop::PopulateZones
from: The position must be outside every exclusion sphere of the system
to: return;
caption: A player inside an exclusion sphere cannot trigger a new zone encounter.
:::

```mermaid
flowchart TB
  Vignette["Random mission<br/>Mission system ID"] --> Add["Register exclusion sphere"]
  Story["Story mission<br/>System ID 0"] --> Add
  Add --> OfSystem["Select spheres for the player's system"]
  OfSystem --> Around{"Player inside a sphere?"}
  Around -->|Yes| Skip["Skip traffic around this player"]
  Around -->|No| Zones["Pass spheres to the spawn request<br/>Keep new ships outside them"]
  %% anchor Vignette -> CRmVignetteMachine::HandlePreBattle
  %% anchor Story -> CActRandomPopSphere::Execute
  %% anchor Add -> SpacePopAddExclusionSphere
  %% anchor OfSystem -> SpacePopSpheresOfSystem
  %% anchor Zones -> CSpacePop::PopulateZones
  %% anchor Around -> SpacePopPositionIsExcluded
  %% anchor Skip -> CSpacePop::PopulateArrival
```

### Cross-system traffic suppression

In the original multiplayer game, a mission in California (Li02) can suppress traffic for a player at the same coordinates in New York (Li01). The probe adds a 10 km sphere for California at the New York player's coordinates and tracks new ships for 90 seconds.

:::media media/random-mission-spawn-fixes/spawn_li02_pair.png
caption: No ships spawn in New York without the fix (left). Magenta marks new ships with the fix enabled (right).
alt: Two overhead views near Planet Manhattan show a dashed orange circle. Only the view on the right contains new ships in magenta.
recipe: tools/harnesses/fl_probe/scenarios/scene_spawn_pair.ini
:::

## Asteroid clearings in the mission list

### Mission zone selection

In a system INI, [[SystemZone::Parse]] treats a nickname containing `vignette` as lawful. A subsequent `mission_type` line can override that choice with `lawful`, `unlawful` or both. [[CRandomMissionLoader::PickObjectiveZone]] searches near the offering base, along trade lanes and through jumps. It filters the candidates by the employer's legality and picks a zone at random.

Stock asteroid fields use `[Exclusion Zones]` entries named `ZONE_<system>_vignette<n>_exclusion` to clear 600 m around encounter sites. The nickname rule gives lawful employers **72 extra candidates**. Most duplicate a lawful site, increasing its chance of selection. Others let a lawful employer send the player to a site reserved for unlawful missions.

The fix skips the nickname rule if the zone has the exclusion bit (`property_flags = 131072`) or its name contains `exclusion` in any letter case.

:::excerpt SystemZone::Parse
from: else if \(strstr\(reader->GetValueString\(\), "vignette"\) != nullptr\)
to: Lawful = true;
caption: Only non-exclusion zones gain the lawful flag from the vignette nickname.
:::

:::excerpt src/Game/Content/Universe/SystemZoneEnumerator.cpp
from: A zone that cuts an exclusion out of an asteroid field or a nebula
to: return ContainsNoCase\(nickname, "exclusion"\);
caption: Exclusion zone detection
:::

### New London mission offers

The probe docks at Planet New London (Br01) with random seed 3. Each circle shows how often the job board picked that zone. Before the fix, one offer uses `ZONE_Br01_vignette18_exclusion`, a clearing in the debris field.

:::media media/random-mission-spawn-fixes/rm_zones_map_pair.png
caption: The clearing selected in the original game (red, left) drops out of the candidate list with the fix (right).
alt: Two overhead maps of New London show cyan circles at the selected zones. The left map also has one red circle.
recipe: tools/harnesses/fl_probe/scenarios/scene_rm_zones.ini
:::

:::media media/random-mission-spawn-fixes/before/rm_zones_hole_annotated.png
caption: The 600 m clearing at ZONE_Br01_vignette18_exclusion seen from 3 km away.
alt: A debris field with a red circle around a clear area at its centre
recipe: tools/harnesses/fl_probe/scenarios/scene_rm_zones.ini
:::

## Mission spawn configuration

| File | Entry | Effect |
|---|---|---|
| System INI, `[zone]` | `mission_type = lawful, unlawful` | Allows both kinds of employer to use the site. |
| System INI, `[zone]` | `vignette_type` | Classifies the site as `field`, `exclusion` or open space. |
| Asteroid field or nebula, `[Exclusion Zones]` | `exclusion = <zone>` | Cuts a clearing in the field. |
| Mission script | `Act_RandomPopSphere = on, <x>, <y>, <z>, <radius>` | Adds a traffic exclusion sphere across all systems. Use `off` to remove it. |

## Differences from the original

| Defect | Original | Decomp (always on) |
|---|---|---|
| Cross-system exclusion spheres (GA-054) | A random mission's sphere applies at its coordinates in every system. | Each random mission's sphere records its system and applies only there; story mission spheres (`SystemID = 0`) still apply everywhere. |
| Asteroid clearings as mission zones (GA-055) | Loading the universe marks even exclusion zones with `vignette` in the nickname as lawful. | Zones with an exclusion property flag or `exclusion` in their nickname are not made lawful mission zones by nickname. |

Both fixes run on the server side. Neither changes packets or saves.

## Probe scenarios

The [probe harness](../../tools/harnesses/README.md) verifies the fixed behaviour (the comparison pairs above were captured against the original behaviour):

- `scene_spawn_pair.ini` uses `pop_sphere` to call [[SpacePopAddExclusionSphere]]. The `ships` marker with `fresh = true` distinguishes new arrivals from ships already present.
- `scene_rm_zones.ini` records calls to `pub::Zone::GetSystem` inside `PickObjectiveZone` and displays the selected zones with `rm_offers`.
- `rm_vignette_zones.ini`, `rm_job_board.ini` and `pop_sphere_system.ini` check zone selection, job availability and traffic counts.
