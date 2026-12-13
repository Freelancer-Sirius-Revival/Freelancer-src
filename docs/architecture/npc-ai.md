---
title: NPC flight orders and pilot personalities
summary: Change an escort's route, turn at a waypoint, formation position or reactions to nearby ships.
audience:
  - modders
  - contributors
symbols:
  - CActGiveObjList::Execute
  - CObjListGotoVec::Parse
  - CGotoBehavior
  - CMoveIdea::Update
  - IBehaviorManager::ScoreCandidateBehaviors
  - pub::StateGraph::LoadFromFile
---

At Freeport 7, three escorts fly to the same point in space. One `[ObjList]` in the first story mission sets that destination for all three. Follow the orders from `Act_GiveObjList` to the ship's steering, then use a two-waypoint test flight to see why a ship can overshoot a turn. For changes to how an escort responds to other ships, start with its pilot and formation role.

## Freeport 7 escort orders

In `DATA/MISSIONS/M01A/m01a.ini`, the [mission trigger](#/guide/mission-scripting) named `fp7_convoy1_spawn_escorts` gives each ship the same list.

```ini
Act_GiveObjList = fp7base_escort1, ol_fp7_goto_convoy1
Act_GiveObjList = fp7base_escort2, ol_fp7_goto_convoy1
Act_GiveObjList = fp7base_escort3, ol_fp7_goto_convoy1

[ObjList]
nickname = ol_fp7_goto_convoy1
Avoidance = false
GotoVec = goto_cruise, 3520, 1200, -21923, 1, true, -1
```

To move one escort, copy the list under a new nickname and change only that ship's assignment. [[CActGiveObjList::Execute]] looks up the live ship and list. If either is missing, it skips the order. [[CContentShipBase::SetDirectives]] cancels the previous list, so put consecutive waypoints in one list.

`Avoidance = false` disables obstacle avoidance and advances immediately to `GotoVec`. Only the word `true` restores avoidance. The parser treats `1` as false. [[CObjListGotoVec::Parse]] reads these fields in order.

| Value | Meaning | Editing effect |
| --- | --- | --- |
| `goto_cruise` | Cruise policy | Forces cruise. Use `goto_no_cruise` for engine flight or `goto` for automatic selection. |
| `3520, 1200, -21923` | System coordinates | Set the destination in X, Y, Z order. The parser reads integers. |
| `1` | Arrival range in metres | Increase this to let the ship advance to the next order farther from the point. |
| `true` | Fly through | Keep moving through the point. With `false`, the ship cuts throttle on approach. |
| `-1` | Speed limit | Allows full throttle. A positive integer sets a speed target that the AI converts to engine throttle. |

For automatic cruise, [[CGotoBehavior::ChooseCruise]] checks whether the initial clearance exceeds 1,750 metres and whether the path is clear. The decomp exposes that distance as `[Goto] cruise_min_distance` in `decomp_extended.ini`. The two explicit cruise options override the automatic choice.

## Waypoint arrival and turning distance

This test mission near Manhattan gives King two destinations 150 metres apart. The first leg runs along X and the second along negative Z. Both use a speed limit of 50. Only the first order allows fly-through.

```ini
[ObjList]
nickname = turn
Avoidance = false
GotoVec = goto_no_cruise, -32700, 150, -26700, 20, true, 50
GotoVec = goto_no_cruise, -32700, 150, -26850, 20, false, 50
```

:::media media/npc-ai/turn.png
caption: King has received the second order. His recorded path in cyan extends past the first point as he turns towards the orange marker. The ship label shows the active behaviour reported by the server.
alt: King's path runs from the left past GotoVec 1, then bends back towards GotoVec 2. The active behaviour is Goto.
symbols: [CGotoBehavior, CMoveIdea::Update]
recipe: tools/harnesses/fl_probe/scenarios/scene_npc_ai.ini
:::

[[CGotoBehavior::SteerTowardPoint]] gives the same target to the heading and movement controllers. The ship can enter the 20-metre arrival range while its velocity still points along X. For an earlier turn, increase the first range. For a tighter turn, lower the approach speed. Keep the range positive because the distance test is strictly less than the range.

:::excerpt CMoveIdea::Update
from: float const range = m_ArrivalRange
to: return IDEA_RESULT_DONE
caption: Arrival test for a point destination
:::

## Pilot selection and inherited settings

Follow `fp7base_escort1` through the files under `DATA/MISSIONS`. The mission's `npc_ship_file` selects its own `M01A/npcships.ini`. For ambient ships, start in the shared `npcships.ini`.

| File | Entry | Reference |
| --- | --- | --- |
| `M01A/m01a.ini` | `[MsnShip] fp7base_escort1` | `NPC = FP7_patrol` |
| `M01A/m01a.ini` | `[NPC] FP7_patrol` | `npc_ship_arch = MSN01a_Liberty_Cruiser_Escort` |
| `M01A/npcships.ini` | `[NPCShipArch] MSN01a_Liberty_Cruiser_Escort` | Hull `li_elite`, pilot `MSN01a_Liberty_Cruiser_Escort`, state graph `FIGHTER` |
| `pilots_story.ini` | `[Pilot] MSN01a_Liberty_Cruiser_Escort` | Inherits `pilot_military_med` and sets `job_id = basic_job_formation_no_flee` |
| `pilots_population.ini` | `[Pilot] pilot_military_med` | Selects `evade_dodge_fighter_horiz_med` for evasive manoeuvres |

To give this pilot vertical dodges, select the stock `[EvadeDodgeBlock]` named `evade_dodge_fighter_vert_med`. Its `evade_dodge_direction_weight` entries give up and down equal weight. It also changes dodge distance from 200 to 150 and duration from three seconds to four. To change only the direction, copy the horizontal block under a unique nickname and replace its left and right entries with up and down. [[CEvadeBehavior]] reads these settings when it starts evading.

Edit the existing story pilot and put the new reference **after** `inherit`. [[src/Game/Content/NPCs/PilotPersonalities.cpp]] reads the population file first and copies the parent's references when it reaches `inherit`. Putting the override earlier lets the parent overwrite it.

```ini
[Pilot]
nickname = MSN01a_Liberty_Cruiser_Escort
inherit = pilot_military_med
job_id = basic_job_formation_no_flee
evade_dodge_id = evade_dodge_fighter_vert_med
```

## Formation slots and behaviour weights

Giving several ships the same destination sends each to that point. To keep them spaced around a leader, use `MakeNewFormation` with a `[Formation]` from `DATA/MISSIONS/formations.ini`. Each `pos` adds a slot in file order. A `pl_pos` reserves a slot for the player.

[[ResetFormationState]] selects the leader or escort table for each ship. A ship flying alone uses the leader table even if its nickname contains `escort`.

```mermaid
flowchart TD
  Order["Content · GotoVec"] --> Server["Server · SubmitDirective"]
  Server --> Manager["Common · Behaviour manager"]
  Role["Formation role"] --> Graph["FIGHTER · LEADER or ESCORT"]
  Graph -->|Re-evaluation| Manager
  Manager --> Goto["Goto behaviour"]
  Goto --> Steering["Heading and movement"]
  %% anchor Order -> CObjListGotoVec::Execute
  %% anchor Server -> pub::AI::SubmitDirective
  %% anchor Manager -> IBehaviorManager
  %% anchor Role -> ResetFormationState
  %% anchor Graph -> pub::StateGraph::LoadFromFile
  %% anchor Goto -> CGotoBehavior
  %% anchor Steering -> CGotoBehavior::SteerTowardPoint
```

`DATA/AI/state_graph.db` is whitespace-separated text. [[pub::StateGraph::LoadFromFile]] reads 21 rows per table, each with 21 weights. Rows identify the current behaviour and columns identify candidates, in the order listed in [[src/include/Common/IBehaviorManager.h]]. For example, `Goto` is row 3 and `Evade` is column 6, counting from one. That cell is `0.50` for a `FIGHTER` leader and `0.00` for an escort.

A weight of `0.50` gives no fixed probability of evading. During re-evaluation, [[IBehaviorManager::ScoreCandidateBehaviors]] substitutes `0.001` for the behaviour named by an active directive, skips zero weights and checks each remaining behaviour's readiness. Editing the graph affects every ship using that table. For a single scripted turn, edit the waypoint instead.
