---
title: Adding NPC patrols
summary: How a mod adds a new patrol with INI files. The example is a flight of three Liberty Navy fighters on a new patrol path near Norfolk Shipyard, with its loadout, NPC ship, encounter and zones, and the conditions under which it appears, scans and attacks.
cover: media/adding-npc-patrols/cover.svg
schematic: media/adding-npc-patrols/schematic.svg
tags: [Modding, NPCs, Universe]
audience:
  - modders
symbols:
  - EncounterParameters::Spawn
  - ZonePopulation::RollSpawnChance
  - PatrolPath
  - CFactionProps::LoadFactionProps
  - CSpacePop::PopulatePlayers
depends_on: [adding-a-gun, npc-population]
pipeline_test: false
---

## Scope

This guide adds a patrol of an existing faction to a system. The example is a leader and two wingmen of the Liberty Navy that fly along a new path in New York (`Li01`), north of Norfolk Shipyard.

| File | Content | Step |
|---|---|---|
| `DATA\SHIPS\mod_patrol_loadouts.ini` (new) | Equipment of the ships | [1](#/guide/adding-npc-patrols?section=step-1-the-loadout) |
| `DATA\MISSIONS\npcships.ini` | One section at the end | [2](#/guide/adding-npc-patrols?section=step-2-the-npc-ship) |
| `DATA\MISSIONS\faction_prop.ini` | One line in the section of the faction | [3](#/guide/adding-npc-patrols?section=step-3-the-faction) |
| `DATA\MISSIONS\ENCOUNTERS\mod_patrol.ini` (new) | Number of ships, formation and behaviour | [4](#/guide/adding-npc-patrols?section=step-4-the-encounter) |
| `DATA\UNIVERSE\SYSTEMS\LI01\Li01.ini` | Sections at the end | [5](#/guide/adding-npc-patrols?section=step-5-the-encounter-in-the-system), [6](#/guide/adding-npc-patrols?section=step-6-the-patrol-path) |
| `EXE\freelancer.ini` | Name of the new loadout file | [7](#/guide/adding-npc-patrols?section=step-7-freelancer-ini) |

Three of the files are original ones in the binary format. [Turning a BINI file into text](../ini/parsers.md#turning-a-bini-file-into-text) describes how to change them. Keep a copy of each.

The sections refer to each other by nickname:

```mermaid
flowchart LR
  Z["[Zone]<br/>encounter, faction"] --> P["[EncounterParameters]<br/>filename"]
  P --> E["[EncounterFormation]<br/>ship_by_npc_arch"]
  E --> N["[NPCShipArch]<br/>loadout"]
  Z --> F["[FactionProps]<br/>npc_ship"]
  F --> N
  N --> L["[Loadout]"]
```

The blocks below show the files of a test in the repository. The test waits on the path until the patrol appears, and measures its route and its formation.

## Step 1: The loadout

`DATA\SHIPS\mod_patrol_loadouts.ini`:

:::excerpt tools/harnesses/fl_probe/scenarios/modding/patrol/loadout.ini
from: ^\[Loadout\]
:::

`archetype` is the ship, here the Defender. Each `equip` line is an item and its hardpoint. Engine, power plant, scanner and tractor beam have no hardpoint. `cargo` is an item in the hold with its number.

- Without an engine or a power plant the ships do not fly.
- NPC ships use the power plant `infinite_power` and shields with the prefix `npc_`.
- The scanner decides whether the patrol can [scan cargo](#/guide/adding-npc-patrols?section=cargo-scans).

The [loadout reference](../ini/goods-loadouts-constants.md#loadout-files-loadout) documents the keys. To use an original loadout, leave this step and step 7 out and write its nickname into step 2.

## Step 2: The NPC ship

Add this section at the end of `DATA\MISSIONS\npcships.ini`:

:::excerpt tools/harnesses/fl_probe/scenarios/modding/patrol/npcship.ini
from: ^\[NPCShipArch\]
:::

- `ship_archetype` must be the same ship as `archetype` of the loadout.
- `pilot` is the skill of the pilot, a `[Pilot]` section of `pilots_population.ini` ([pilots](../ini/ai-and-encounters.md#110-pilot)).
- `state_graph` selects the behaviour: `FIGHTER` for fighters ([behaviour selection](#/guide/npc-ai?section=behaviour-selection-in-ibehaviormanager)).
- `npc_class` are the words by which encounters find ships. The original NPC ships also have a word for their difficulty, such as `d4`. Without this word no original encounter uses the new ship.

The [NPC ship reference](../ini/ai-and-encounters.md#61-missionsnpcshipsini-missionsnpcships_testini-and-per-mission-files---npcshiparch) documents the keys.

## Step 3: The faction

In `DATA\MISSIONS\faction_prop.ini`, find the section `[FactionProps]` with `affiliation = li_n_grp` and add this line at its end:

:::excerpt tools/harnesses/fl_probe/scenarios/modding/patrol/faction.ini
from: ^npc_ship
:::

A faction flies only the NPC ships of its `npc_ship` lines. Without the line the patrol never appears. The game ignores a second section for the same faction, so the line must be in the original one.

The `formation` lines of the same section name the formation of the faction for each class, here `fighters` ([faction reference](../ini/ai-and-encounters.md#51-missionsfaction_propini---factionprops)).

## Step 4: The encounter

`DATA\MISSIONS\ENCOUNTERS\mod_patrol.ini`:

:::excerpt tools/harnesses/fl_probe/scenarios/modding/patrol/encounter.ini
from: ^\[EncounterFormation\]
:::

- Each `ship_by_npc_arch` line adds ships: the lowest number, the highest number and the NPC ship from step 2. The first ship is the leader. `pilot_job` and `make_class` belong to the line above them.
- `pilot_job` names a `[JobBlock]` of `pilots_population.ini`, which contains the targets that the ship prefers and when it flees.
- `make_class` gives the leader an extra class for the limit in step 6.
- `formation_by_class` selects the places of the ships. For `fighters` the Navy uses `fighter_li_n`, with the wingmen 45 m to the left and right and 14 m behind the leader ([formations](../ini/ai-and-encounters.md#2-formations-missionsformationsini)). Without this line all ships appear at the same point and collide.
- `behavior = patrol_path` and `arrival = cruise` belong together: the ships appear in flight on the path and follow it.

The [encounter reference](../ini/ai-and-encounters.md#31-encounterformation) documents the other keys. The original encounters use `ship_by_class` instead of `ship_by_npc_arch`, which selects any ship of the faction with this class and the difficulty of the zone.

## Step 5: The encounter in the system

Add this section at the end of `DATA\UNIVERSE\SYSTEMS\LI01\Li01.ini`:

:::excerpt tools/harnesses/fl_probe/scenarios/modding/patrol/system.ini
from: ^\[EncounterParameters\]
to: ^filename
:::

It gives the file from step 4 a nickname in this system. Other systems need their own section.

## Step 6: The patrol path

A patrol path is a chain of `[Zone]` sections, one cylinder for each straight leg. Add them after the section from step 5. The first leg:

:::excerpt tools/harnesses/fl_probe/scenarios/modding/patrol/system.ini
from: ^\[Zone\]
to: ^faction
:::

### Position of a leg

The example connects three points: A, B and C.

:::media media/adding-npc-patrols/route.jpg
caption: The two legs from above. The orange mark is the patrol, the green mark is the player.
alt: Two yellow bands north of Norfolk Shipyard form an arrowhead. Labels name the points A at 48000, 0, 0, B at 54000, 0, -8000 and C at 48000, 0, -16000.
recipe: tools/harnesses/fl_probe/scenarios/scene_modding_patrol.ini
:::

For a leg between two points with the same height, calculate:

| Key | Calculation | Leg A to B |
|---|---|---|
| `pos` | Middle between the two points | `51000, 0, -4000` |
| `size` | Radius, distance between the two points | `750, 10000` |
| `rotate` | `-90`, atan2(x2 - x1, z2 - z1) in degrees, `0` | atan2(6000, -8000) = 143.13, or -36.87 |

A result that differs by 180 degrees is the same leg. The second leg, from B to C, has `pos = 51000, 0, -12000` and `rotate = -90, 36.87, 0`.

`path_label` has the name of the path and the number of the leg. The numbers must start at 1 and have no gap. At the end of the path the ships fly back. When the last leg ends at the start of the first, the path is a loop ([patrol paths](#/guide/system-anatomy?section=patrol-paths)).

Keep the path away from asteroid and mine fields, planets and stations. NPC ships on a path through a mine field are destroyed.

### Number of patrols

- `density` is the highest number of NPC ships near the player, and `repop_time` the delay. Every 3 seconds a new formation appears with the chance (`density` - ships near the player) / `repop_time`. For the example this is 6 / 6, so the patrol appears at once. The original patrol paths have `density = 3` and `repop_time = 90`, so the mean wait is 90 seconds.
- `density_restriction` allows one ship of the class `mod_patrol_leader` within 3,750 m, thus one patrol. Without this line a second patrol follows immediately.
- `max_battle_size` and `relief_time` limit new ships during and after a fight.
- `encounter` has the nickname from step 5, a level and a weight. Without a weight the encounter never appears. `faction` has the faction and its weight among the factions of this encounter.

The original zones have more keys, such as `sort`, `toughness`, `pop_type` and `mission_eligible`. The game does not use them. The [zone reference](../ini/systems-and-bases.md#34-zone-sections-systemzoneenumeratorcpp-and-zonepopulationcpp) and [Population keys](#/guide/system-anatomy?section=population-keys) document the others.

## Step 7: freelancer.ini

Add the loadout file at the end of `[Data]` in `EXE\freelancer.ini`:

```ini
[Data]
loadouts = ships\mod_patrol_loadouts.ini
```

The other files need no line, because the game already reads them or finds them by the path in step 5.

## Players and distance

NPC ships appear only near a player, and they disappear when no player is near them.

| Condition | Single player | Multiplayer |
|---|---|---|
| The path is used | The player is in a zone of the path, within 2,000 m of it, or flies towards it and is within 4,000 m | The player is in a zone of the path or within 2,000 m of it |
| The patrol appears | On the path, at least 2,500 m from the player | On the path, at least 2,500 m from every player |
| After a launch or a jump | At least 200 m from the player | The same |
| The patrol stays | Within 2,500 m of the player, or 4,000 m in front of the player | Within 6,500 m of any player |
| The patrol disappears | 9 s after it is 3,000 m away, 4 s after it is 3,900 m away | The same with 7,000 m and 7,900 m |

The game makes these attempts every 3 seconds for each player. Two players far apart can therefore see two patrols, and two players at the same place see one, because the limits count the ships around them. [NPC population](#/guide/npc-population) documents the calculation.

## Attacks and cargo scans

### Attacks

The patrol attacks when the reputation between its faction and the target is -0.6 or lower. No key of the patrol changes this.

- For the player, the `house` line of the faction in the save counts. A player who shoots at the patrol lowers this value.
- For NPC ships, the `rep` lines of `initialworld.ini` count. The Navy patrol attacks Liberty Rogues that it meets.

A second test has a reputation of -0.65 with the Navy. The patrol destroys the ship of the player, which does not move, in 14 seconds.

To make a patrol that attacks most players, use a faction whose reputation is low at the start of a game, such as the Liberty Rogues (`fc_lr_grp`) with -0.65.

### Cargo scans

A patrol scans the cargo of the player when all of these conditions are true:

- The section of the faction in `faction_prop.ini` has `scan_for_cargo` lines. The Navy looks for Cardamine and alien artifacts.
- The scanner in the loadout has a `cargo_scan_range` above 500 m.
- A random number from 0 to 1 is below `scan_chance` of the faction, 0.3 for the Navy.
- The patrol is not hostile, and the player is within 2,500 m.

If the hold contains one of the goods, the patrol demands it. The player has 20 seconds to jettison it. After that the patrol attacks. The keys are in the [faction reference](../ini/ai-and-encounters.md#51-missionsfaction_propini---factionprops), and the distances and the time in [`[CargoScan]`](../ini/decomp_extended.md#cargoscan).

## Check in the game

Launch from Norfolk Shipyard in New York and fly 5 km north (up on the nav map) to point A. The patrol appears within 3 seconds when the ship is closer than 2,000 m to the path. The ships fly to point B and keep their places around the leader.

:::media media/adding-npc-patrols/formation.jpg
caption: The patrol on its path. The wingmen fly 45 m beside the leader and 14 m behind it.
alt: Three Defenders with burning engines and long trails fly in a wedge, the leader in front.
recipe: tools/harnesses/fl_probe/scenarios/scene_modding_patrol.ini
:::

Open the nav map and select the patrol path map. It shows the new path after the player has been in it. The buttons at the upper right select neutral, hostile or friendly factions.

:::media media/adding-npc-patrols/nav-map.jpg
caption: Patrol path map of New York with the friendly factions. The two green lines that form an arrowhead are the new path, the line beside them is an original one.
alt: Nav map of New York with the title Patrol Path Map. Three short green lines are near the crossing of two trade lanes at F4.
recipe: tools/harnesses/fl_probe/scenarios/scene_modding_patrol.ini
:::

Original patrols and scouts also appear in this area. The test replaces two of their encounters, so that no enemy attacks the patrol.

Then search the log `%LOCALAPPDATA%\Freelancer\FLSpew.txt` for `ERROR` and `WARNING`. The new files add no such line when they are correct.

## Mistakes

### Mistakes in the log

The lines are without the time and the source file at their start.

| Mistake | Effect | Line in the log |
|---|---|---|
| Wrong name in `npc_ship`, or no section in `npcships.ini` | No patrol | `[FactionProps] li_n_grp names npc_ship mod_patrol_ship, which does not exist; the line is left out` |
| No `npc_ship` line in the faction | No patrol | `[Zone] 0x8a931a8b (mod_Li01_path_norfolk_1): encounter 0x9354a48b (mod_patrol) names ship_by_npc_arch 0xb079768b (mod_patrol_ship), but no faction of the zone has this npc_ship; the encounter is left out` |
| Wrong `ship_archetype` | No patrol | `Ship archetype 0x80f74a49 does not exist; the ship is not created` |
| Wrong `loadout`, or no `loadouts` line in `freelancer.ini` | The ships have no equipment and do not fly | `Loadout 0xa0d42ec0 of a ship of archetype 0xb746b147 does not exist; the ship is created without it` |
| Wrong item in the loadout | The item is missing | `Object(0xb746b147 (li_elite)) missing equipment archetype(0xa27cd6c4 (li_gun1_mark03))` |
| Wrong hardpoint in the loadout | The item is missing | `Object (0xb746b147 (li_elite)) missing hardpoint (HpWeapn01) for item (0xbfe271c9 (li_gun01_mark03))` |
| Wrong `pilot` | The pilots have default values | `[NPCShipArch] 0xb079768b (mod_patrol_ship) names pilot 0x88213d42 (pilot_military_mid), which does not exist; the pilot has the default values` |
| Wrong `state_graph` | The ships do not keep the formation | `IBehaviorManager: state graph not found in database!` |
| Wrong `filename` | No patrol | `[EncounterParameters] mod_patrol names file missions\encounters\mod_patrl.ini, which cannot be opened; the encounter is left out` |
| Wrong name in `encounter`, or no `[EncounterParameters]` | No patrol | `..\DATA\universe\Systems\Li01\Li01.ini line 11346: [Zone] 0x8a931a8b (mod_Li01_path_norfolk_1) names encounter mod_patrl, which has no [EncounterParameters] in the system; the encounter is left out` |
| Wrong name in `faction` below `encounter` | No patrol | `..\DATA\universe\Systems\Li01\Li01.ini line 11347: [Zone] 0x8a931a8b (mod_Li01_path_norfolk_1) names faction li_navy_grp, which does not exist; the faction has no ships` |
| No weight in `encounter` | No patrol | `..\DATA\universe\Systems\Li01\Li01.ini line 11346: [Zone] 0x8a931a8b (mod_Li01_path_norfolk_1) has no weight for encounter mod_patrol; only its formations with a star spawn` |
| No `path_label` | No patrol | `System Li01: zone 0x8a931a8b has a patrol_path encounter but no path_label; its formations are not placed on a path` |
| Gap in the numbers of `path_label` | The later legs are not used, and the ships turn back earlier | `path_label 0x85358788 (mod_norfolk) has 2 numbers, but number 2 is missing; the path leaves out 1 of its zones` |
| Wrong name in `formation_by_class` | The ships appear at the same point and collide | `[Zone] 0x8a931a8b (mod_Li01_path_norfolk_1): encounter 0x9354a48b (mod_patrol) names formation_by_class 0xa31230cd (fightrs), but a faction of the zone has no formation of this class; its ships have no formation` |
| Wrong name in `formation` | No patrol | `Encounter 0x9354a48b names formation 0xa8cc7208, which does not exist; the encounter formation is not spawned` |
| Wrong `shape` | The game does not find the player in the leg, so the patrol appears later or not at all | `..\DATA\universe\Systems\Li01\Li01.ini line 11338: [Zone] has invalid ZoneShape 'CYLINDR'; no point is inside it` |

### Mistakes without a line in the log

| Mistake | Effect |
|---|---|
| No `faction` line after `encounter` | No patrol |
| No `density` | No patrol |
| No engine or power plant in the loadout | The ships do not fly |
| No `formation_by_class` | The ships appear at the same point and collide |
| No `density_restriction`, or no `make_class` | A second patrol follows immediately |
| No `rotate`, or the two values of `size` in the wrong order | No patrol, or a path in another direction |
| No `behavior` | The ships appear but do not follow the path |
| Path through a mine field | The ships are destroyed |

[Missing encounter data](#/guide/npc-population?section=missing-encounter-data) documents what the game does in some of these cases.

## Multiplayer

The server creates the ships and moves them, so it needs all files of this guide. It sends the ship and each item of the loadout to the clients.

- The clients need the new `Li01.ini` only for the path on the nav map.
- When a loadout contains new ships or equipment, all clients need the files with these sections, as for [a new gun](#/guide/adding-a-gun?section=multiplayer).

The table in [Players and distance](#/guide/adding-npc-patrols?section=players-and-distance) has the distances for a server. More players in a system mean more ships. To limit them, use a lower `density` or a longer `repop_time`.
