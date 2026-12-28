---
title: Random missions, population exclusion spheres and objective zones
summary: How a job board mission picks its objective zone and blocks population spawns around its battle positions, and the two original bugs in that code that the decomp fixes (GA-054 and GA-055).
cover: media/random-mission-spawn-fixes/cover.svg
schematic: media/random-mission-spawn-fixes/schematic.svg
tags: [Missions, Star systems, AI]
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

## Scope

This guide documents two parts of the random mission code in `Content.dll` and one bug of the original game in each part.

| Part | Code | Original bug | Fix |
|---|---|---|---|
| Population exclusion spheres | [[CRmVignetteMachine::HandlePreBattle]], [[SpacePopAddExclusionSphere]], [[CSpacePop::PopulateZones]] | A sphere record has no system ID. It blocks population spawns at its coordinates in every system. | [GA-054](../retail_bugs_fixed.md#ga-054) |
| Objective zone selection | [[SystemZone::Parse]], [[CRandomMissionLoader::PickObjectiveZone]] | 72 exclusion zones of asteroid fields are parsed as mission zones for lawful factions. | [GA-055](../retail_bugs_fixed.md#ga-055) |

Both fixes are server-side only. They are always active and change no packet or save file.

The [random missions and population](#/atlas/random-missions-and-population) page lists the remaining code of both subsystems.

### Terms

- **Random mission**: a mission offered on the job board of a base. The code calls its encounter a vignette ([[CRmVignetteMachine]], `RandomMissions\VignetteParams.ini`).
- **Population**: the NPC ships that [[CSpacePop]] spawns around each player from the `encounter` entries of the surrounding zones, independent of missions.
- **Population exclusion sphere**: a centre and a radius in `s_SpacePopExclusionSpheres`. [[CSpacePop]] spawns no population ship for a player inside a sphere and places none inside one.
- **Mission zone**: a `[zone]` of a system INI for which [[SystemZone::Parse]] sets `Lawful`, `Unlawful` or both. Only mission zones are candidates for the objective of a random mission.
- **Exclusion zone**: a `[zone]` that an asteroid field or nebula file lists under `[Exclusion Zones]`. An asteroid field has no asteroids inside the zone and a nebula is thinned out inside it. Not related to population exclusion spheres.

## Mission sequence from offer to battle

GA-055 is in step 2 and GA-054 in steps 6 to 8 of this sequence.

1. The player docks. [[BuildMissionVendorOffers]] builds the job board offers of the base. [[CContentBase::LoadFactions]] reads the difficulty range and the optional weight of each offering faction from `[BaseFaction] mission_type` in `mbases.ini`. [[GenerateVendorMissions]] selects among the factions that are friendly or neutral.
2. [[CRandomMissionLoader::CreateMission]] calls [[CRandomMissionLoader::PickObjectiveZone]] for the objective zone and `PickEnemyGroup` for the enemy faction.
3. [[CRandomMissionGenerator::BuildOffer]] selects an encounter from `RandomMissions\VignetteParams.ini`. `BuildOfferFromPath` rejects encounter nodes whose allowed zone types do not include the `vignette_type` of the objective zone.
4. The player accepts. [[CBaseSupport::OnMissionResponse]] creates the mission controller. [[CDestroyMission::CreateRuntimeMachines]] creates a [[CRmVignetteMachine]] from the offer.
5. [[CRmVignetteMachine::HandleStart]] sets the nav marker at the target position and enters `RM_STATE_PRE_BATTLE` if the offer has target ships. Otherwise it sets the marker at the main battle position and enters `RM_STATE_APPROACH_MAIN`.
6. [[CRmVignetteMachine::HandlePreBattle]] creates two proximity triggers at the target position. The 10,000 m trigger calls [[SpacePopAddExclusionSphere]]. The `ship_spawn_range` trigger enters `RM_STATE_TARGET_BATTLE`, and [[CRmVignetteMachine::HandleTargetBattle]] spawns the first target group.
7. [[CRmVignetteMachine::OnTargetBattleOver]] enters `RM_STATE_SUCCEEDED` when no mission ship is alive and the main battle has no ship group left to spawn. Otherwise it moves the nav marker to the main battle position and enters `RM_STATE_APPROACH_MAIN`.
8. [[CRmVignetteMachine::HandleApproachMain]] creates two proximity triggers at the main battle position: 10,000 m for a second population exclusion sphere and `solar_spawn_range` for the mission solars. When the solars have spawned, it creates the `ship_spawn_range` trigger for the ships.
9. After the last goal the mission enters `RM_STATE_SUCCEEDED`. [[CRmVignetteMachine::HandleSucceeded]] waits 5 seconds and reports the success. [[CRmVignetteMachine::Shutdown]] removes both spheres when the mission ends, also after a failure.

| Distance of a mission player to the battle position | Effect | Setting in `decomp_extended.ini` |
|---|---|---|
| 10,000 m | Adds the population exclusion sphere, radius 10,000 m. | none |
| 7,500 m | Spawns the mission solars (main battle only). | `[RandomMission] solar_spawn_range` |
| 2,500 m | Spawns the mission ships. | `[RandomMission] ship_spawn_range` |

Between 10,000 m and `ship_spawn_range` the server spawns neither population ships nor mission ships for the player.

> **Original bug, fixed in the decomp:** [GA-278](../retail_bugs_fixed.md#ga-278)
>
> In the 5 seconds of step 9 the mission can still fail, for example when the player docks in single player or when the time to return to the battle ends.

```mermaid
flowchart TB
  Base["Player docks<br/>Build job board offers"] --> Zone["Pick objective zone and enemy faction"]
  Zone --> Offer["Select encounter from VignetteParams.ini"]
  Offer -->|Player accepts| Controller["Create mission controller"]
  Controller --> Start["Set nav marker"]
  Start -->|Offer has target ships| Far["Player within 10,000 m<br/>Add population exclusion sphere"]
  Far --> Near["Player within ship_spawn_range<br/>Spawn first target group"]
  Near -->|Target battle ends| Check{"Ship alive or main group unspawned?"}
  Check -->|No| Done["RM_STATE_SUCCEEDED"]
  Check -->|Yes| Main["RM_STATE_APPROACH_MAIN<br/>Second sphere, solars, ships"]
  Start -->|No target ships| Main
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

:::media media/scene-rendering-frame-anatomy/li01-bar/final.png
caption: Job board on Planet Manhattan after step 3. The selected offer is from the Liberty Security Force, difficulty 1, against Liberty Rogues, 2,150 credits, objective in the Pittsburgh Debris Field.
alt: Job board with the first row selected. The description names the Pittsburgh Debris Field and the Liberty Rogues.
recipe: tools/harnesses/fl_probe/scenarios/scene_anatomy_bar.ini
:::

## GA-054: population exclusion spheres have no system ID

### Original behaviour

A random mission adds its spheres in steps 6 and 8 and removes them in step 9. Story missions use `Act_RandomPopSphere` ([[CActRandomPopSphere::Execute]]).

> **Original bug, fixed in the decomp:** [GA-054](../retail_bugs_fixed.md#ga-054)
>
> The sphere record stores centre and radius but no system ID, so a sphere blocks population spawns at its coordinates in every system.
>
> From the moment a mission player comes within 10,000 m of a battle position until the mission ends, players in other systems get no population spawns within 10,000 m of the same coordinates. In single player the bug only applies in the seconds between leaving the mission's system and the failure of the mission.

### Sphere tests in CSpacePop

[[CSpacePop::HandleMessage]] starts population spawning on four controller messages. Each path tests the spheres before it spawns.

| Message | Function | Sphere test |
|---|---|---|
| `HEARTBEAT` | [[CSpacePop::PopulatePlayers]] calls [[CSpacePop::PopulateZones]] for each player outside a trade lane. | [[CSpacePop::PopulateZones]] returns when the player position is inside a sphere. |
| `SYSTEM_ENTER`, `SPACE_ENTER` | [[CSpacePop::PopulateAround]] at the arrival or launch position. | [[IsOutsideSpheres]] returns false for a position inside a sphere, and `PopulateAround` returns. |
| `TRADELANE_ENTER` | [[CSpacePop::PopulateAtLaneEnd]] calls `PopulateAround` at the far end of the lane. | Same test, at the lane end position. |

[[CSpacePop::PopulateArrival]] repeats the test, and each `SpawnRequest` receives the sphere list so that new ships are placed outside every sphere.

:::excerpt CSpacePop::PopulateZones
from: std::vector<SpacePopExclusionSphere> const spheres
to: return;
caption: PopulateZones returns before any spawn request when the player position is inside a sphere.
:::

### GA-054 fix

The decomp adds a `SystemID` field to `SpacePopExclusionSphere`.

- [[CRmVignetteMachine::HandlePreBattle]] and [[CRmVignetteMachine::HandleApproachMain]] pass the system ID of the mission.
- [[CActRandomPopSphere::Execute]] passes 0. A record with system ID 0 applies in every system, as in the original.
- [[SpacePopSpheresOfSystem]] returns the records whose `SystemID` is 0 or equal to the requested system. All sphere tests in the table above use this list.
- [[SpacePopAddExclusionSphere]] and `SpacePopRemoveExclusionSphere` compare the system ID in addition to centre and radius when they search for an existing record.

:::excerpt CRmVignetteMachine::HandlePreBattle
from: No other ships appear around the battle
to: m_AreaReached = true;
caption: The 10,000 m trigger of the target position adds a sphere with the system ID of the mission.
:::

:::excerpt SpacePopSpheresOfSystem
caption: The sphere list for one system: records with that system ID and records with system ID 0.
:::

```mermaid
flowchart TB
  Vignette["Random mission<br/>SystemID = mission system"] --> Add["Add record to s_SpacePopExclusionSpheres"]
  Story["Act_RandomPopSphere<br/>SystemID = 0"] --> Add
  Add --> OfSystem["Select records for the player's system"]
  OfSystem --> Around{"Player position inside a sphere?"}
  Around -->|Yes| Skip["No population spawn for this player"]
  Around -->|No| Zones["Pass the list to each SpawnRequest<br/>Place new ships outside the spheres"]
  %% anchor Vignette -> CRmVignetteMachine::HandlePreBattle
  %% anchor Story -> CActRandomPopSphere::Execute
  %% anchor Add -> SpacePopAddExclusionSphere
  %% anchor OfSystem -> SpacePopSpheresOfSystem
  %% anchor Zones -> CSpacePop::PopulateZones
  %% anchor Around -> IsOutsideSpheres
  %% anchor Skip -> CSpacePop::PopulateArrival
```

### GA-054 test capture

The pictures show 90 seconds of population around a ship in New York (Li01) near Planet Manhattan. A 10,000 m sphere with the system ID of California (Li02) is at the ship's coordinates.

:::media media/random-mission-spawn-fixes/spawn_li02_pair.png
caption: Left, original test: the Li02 sphere applies in Li01 and no population ship spawns. Right, with the fix: the sphere does not apply in Li01. New ships are magenta.
alt: Two overhead views near Planet Manhattan with a dashed orange circle. Only the right view contains magenta ship markers.
recipe: tools/harnesses/fl_probe/scenarios/scene_spawn_pair.ini
:::

## GA-055: exclusion zones parsed as mission zones

### Mission zone flags in SystemZone::Parse

[[SystemZone::Parse]] sets three values that the random mission code reads.

| Key in `[zone]` | Effect |
|---|---|
| `nickname` containing `vignette` (case-sensitive) | Sets `Lawful = true`. |
| `mission_type = lawful`, `unlawful` or both | Clears `Lawful`, then sets `Lawful` and `Unlawful` from the listed values. A line with neither value sets `Lawful`. |
| `vignette_type = field` or `exclusion` | Sets `VignetteType`. Any other value, or no line, gives `open`. |

[[CRandomMissionLoader::PickObjectiveZone]] collects the zones in range of the offering base, along trade lanes and through jumps. It removes zones that are already the objective of another offer and zones whose flags do not match the `Legality` of the offering faction (`Lawful` for a lawful faction, `Unlawful` for an unlawful one), then picks one of the rest at random.

### Zone pairs in stock asteroid fields

A mission position inside an asteroid field has two zones in the stock system INI: the mission zone and a 600 m exclusion zone that keeps the battle position free of asteroids. Example from `UNIVERSE\SYSTEMS\BR01\br01.ini`:

```ini
[zone]
nickname = zone_br01_destroy_vignette_18
pos = -40779, 0, -38119
shape = SPHERE
size = 10000
mission_type = unlawful, lawful
vignette_type = exclusion

[zone]
nickname = ZONE_Br01_vignette18_exclusion
pos = -40795, 0, -38102
shape = SPHERE
size = 600
property_flags = 131072
```

`SOLAR\ASTEROIDS\Br01_Southampton_debris_field.ini` references the second zone:

```ini
[Exclusion Zones]
exclusion = ZONE_Br01_vignette18_exclusion
```

The second zone has `vignette` in its nickname and neither a `mission_type` nor a `vignette_type` line, so the original parses it as a lawful mission zone of type `open`. The stock data has 72 such zones. A further 39 are spelled `Vignette` and do not match the case-sensitive test.

### Effect in the original game

> **Original bug, fixed in the decomp:** [GA-055](../retail_bugs_fixed.md#ga-055)
>
> For lawful factions, [[CRandomMissionLoader::PickObjectiveZone]] receives 72 additional candidates.
>
> | Zone pairs | `mission_type` of the mission zone | Effect of the additional candidate |
> |---|---|---|
> | 56 | includes `lawful` (20) or missing, so that the nickname rule sets `Lawful` (36) | The position has two candidates. A lawful faction picks it twice as often as a position with one zone. |
> | 16 | `unlawful` only | A lawful faction can pick a position that the data assigns to unlawful factions only. |
>
> In both cases the additional candidate has type `open` where the mission zone has `exclusion`. Step 3 filters encounters by this type, so an offer for the additional candidate can use an open-space encounter inside an asteroid field.

### GA-055 fix

[[SystemZone::SetNickname]] skips the nickname rule for an exclusion zone. `IsExclusionZone` returns true when the zone's property flags contain an exclusion bit (`property_flags` 65536 or 131072) or when its nickname contains `exclusion` in any letter case. A `mission_type` line on such a zone still sets the flags.

:::excerpt SystemZone::SetNickname
from: else if \(strstr\(nickname, "vignette"\) != nullptr\)
to: Lawful = true;
caption: The nickname rule sets Lawful only when IsExclusionZone returns false.
:::

:::excerpt src/Game/Content/Universe/SystemZoneEnumerator.cpp
from: A zone that is cut out of an asteroid field or a nebula
to: return ContainsNoCase\(nickname, "exclusion"\);
caption: IsExclusionZone tests the property flags first, then the nickname.
:::

### GA-055 test capture at Planet New London

The maps show the objective zones of the job board offers on Planet New London (Br01). With the original rule, one offer has `ZONE_Br01_vignette18_exclusion` as its objective zone.

:::media media/random-mission-spawn-fixes/rm_zones_map_pair.png
caption: Objective zones of the offers. Circle size is the number of offers per zone. Left, original rule: the red circle is ZONE_Br01_vignette18_exclusion. Right, with the fix: the zone is not a candidate.
alt: Two overhead maps of New London with cyan circles at the picked zones. The left map has one additional red circle.
recipe: tools/harnesses/fl_probe/scenarios/scene_rm_zones.ini
:::

:::media media/random-mission-spawn-fixes/before/rm_zones_hole_annotated.png
caption: ZONE_Br01_vignette18_exclusion from 3,000 m. The red circle marks the 600 m zone without asteroids inside the Southampton debris field.
alt: A debris field with a red circle around an area without debris at its centre.
recipe: tools/harnesses/fl_probe/scenarios/scene_rm_zones.ini
:::

## Data keys and settings

| File | Entry | Effect |
|---|---|---|
| System INI, `[zone]` | `mission_type = lawful, unlawful` | Makes the zone a mission zone for the listed kinds of faction. |
| System INI, `[zone]` | `vignette_type = field`, `exclusion` or `open` | Selects which encounters of `VignetteParams.ini` are allowed at the zone. |
| System INI, `[zone]` | `property_flags` with bit 65536 or 131072 | Marks the zone as an exclusion zone. The nickname rule does not apply to it ([GA-055](../retail_bugs_fixed.md#ga-055)). |
| Asteroid field or nebula file, `[Exclusion Zones]` | `exclusion = <zone nickname>` | Makes the zone an exclusion zone of that field or nebula. |
| Mission script | `Act_RandomPopSphere = <x>, <y>, <z>, <radius>, off` | Adds a population exclusion sphere with system ID 0. The same line with `on` removes it. |
| `decomp_extended.ini` | `[RandomMission] ship_spawn_range` (2500) | Distance at which the mission ships spawn. |
| `decomp_extended.ini` | `[RandomMission] solar_spawn_range` (7500) | Distance at which the solars of the main battle spawn. |
| `decomp_extended.ini` | `[NpcSpawn] exclusion_spheres` (true) | `false` disables every population exclusion sphere test. |
