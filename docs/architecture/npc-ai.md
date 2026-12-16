---
title: NPC flight orders, state graphs and pilot personalities
summary: Compare identical NPC ships to see how state graph weights, order priority and formation roles affect pilot decisions.
cover: media/npc-ai/cover.svg
tags: [AI, Ships, Scripting]
audience:
  - modders
  - contributors
symbols:
  - CActGiveObjList::Execute
  - CObjListSetPriority::Execute
  - pub::StateGraph::LoadFromFile
  - IBehaviorManager::UpdateBehaviorTick
  - IBehaviorManager::ScoreCandidateBehaviors
  - IBehaviorManager::ReevaluateBehavior
  - CBuzzBehavior::RecomputeApproach
  - GetPilotPersonality
---

Two identical Defenders turn hostile. One flies past the player at close range while the other fires from a standstill. In this example, only the **state graph** (`state_graph.db`) differs. **Order priority** controls whether the pilot can abandon a route. **Pilot personality** settings shape the manoeuvre itself.

## FIGHTER and TRANSPORT responses to a stationary target

Both Defenders use the Liberty Navy fighter `li_n_li_elite_d1-3` from `DATA/MISSIONS/npcships.ini`. The test mission copies its `[NPCShipArch]` twice, keeping the hull, loadout and `pilot = pilot_military_med`. One copy keeps `state_graph = FIGHTER`. The other gets `state_graph = TRANSPORT`. Neither ship has flight orders.

:::media media/npc-ai/state_graphs.mp4
caption: A single trigger makes both pilots hostile to the stationary player. Cyan switches from Idle to Buzz and flies past. Orange stays in Idle even as it fires. The labels show the server's current flight behaviour.
alt: Two Defenders start on the right. The lower ship crosses the view, leaving a cyan track. The upper ship remains in place.
symbols: [IBehaviorManager::UpdateBehaviorTick, CBuzzBehavior::EvaluateReadiness]
recipe: tools/harnesses/fl_probe/scenarios/scene_pilot_graphs.ini
:::

`Buzz` is the AI's name for a close pass at a target. `Idle` means the ship holds position. [[IBehaviorManager::UpdateBehaviorTick]] updates targeting and runs the NPC turret scan separately from the choice of manoeuvre. That explains why the stationary ship can still fire.

## Reading state_graph.db

Open `DATA/AI/state_graph.db` as text. The stock file has **10 tables**. `NOTHING` and `PLAYER` have a leader table each. `FIGHTER`, `TRANSPORT`, `GUNBOAT` and `CRUISER` each have both `LEADER` and `ESCORT`. A solo ship uses `LEADER`, so both ships in the clip use that role.

Each table has 21 rows of 21 weights. Find the **current behaviour down the rows** and the **candidate across the columns**. Count from one in the file. The IDs in [[src/include/Common/IBehaviorManager.h]] start at zero.

| Position | Behaviour | Position | Behaviour | Position | Behaviour |
| --- | --- | --- | --- | --- | --- |
| 1 | NULL | 8 | Dock | 15 | Guide |
| 2 | Buzz | 9 | Launch | 16 | Face |
| 3 | Goto | 10 | InstantTradeLane | 17 | Loot |
| 4 | Trail | 11 | Formation | 18 | Follow |
| 5 | Flee | 12 | Large Ship (move) | 19 | DrasticEvade |
| 6 | Evade | 13 | Cruise | 20 | FreeFlight |
| 7 | Idle | 14 | Strafe | 21 | Delay |

For the first flight, start at row **7**. Read column **2** to see whether `Buzz` can start from `Idle`. These are selected columns from the stock tables.

| Table and row | Buzz (2) | Goto (3) | Trail (4) | Evade (6) | Face (16) |
| --- | --- | --- | --- | --- | --- |
| TRANSPORT LEADER · Idle | 0.00 | 0.05 | 0.00 | 0.00 | 0.00 |
| FIGHTER LEADER · Idle | **0.05** | 0.05 | **0.50** | 0.05 | 0.05 |
| FIGHTER LEADER · Buzz | 0.05 | 0.00 | 0.40 | 1.00 | 0.30 |
| FIGHTER LEADER · Goto | 0.20 | 0.05 | 0.50 | 0.50 | 0.05 |
| FIGHTER ESCORT · Goto | 0.00 | 0.00 | 0.00 | 0.00 | 0.00 |

`TRANSPORT` has no transition from `Idle` to `Buzz`. For `FIGHTER`, `Trail` has ten times the weight of `Buzz`, but [[CTrailBehavior::OnEvaluateReadiness]] requires the target to move at least 20 m/s for an uncommanded pursuit. The stationary player rules out `Trail`. [[CBuzzBehavior::EvaluateReadiness]] accepts a stationary fighter or freighter. Once `Buzz` starts, the next decision uses row **2**.

## Readiness checks and weighted choices

[[IBehaviorManager::ScoreCandidateBehaviors]] tests candidates in column order. Each behaviour reports whether it can run in the current situation. Weights are relative. If `Buzz` is the only behaviour ready, it wins every draw even with a weight of `0.05`.

```mermaid
flowchart TD
  Row["Current row and formation role"] --> Loop["For each of the 21 candidate columns"]
  Order["Active order replaces its column weight with 0.001"] --> Loop
  Loop -->|Zero weight| Next["Ignore column"]
  Loop -->|Nonzero weight| Ready["Poll OnEvaluateReadiness"]
  Ready -->|Unavailable| Next
  Ready -->|Weighted| Keep["Record weighted score"]
  Ready -->|Select| Force["Record score = 1.0"]
  Loop -. after all 21 columns .-> Pick["ReevaluateBehavior chooses winner"]
  Keep --> Pick
  Force --> Pick
  Pick -->|Any score of 1.0| Last["Last such column wins"]
  Pick -->|Other positive scores| Draw["Weighted draw"]
  Pick -->|No positive scores| Default["Return to default behaviour"]
  %% anchor Row -> ResetFormationState
  %% anchor Order -> IBehaviorManager::ScoreCandidateBehaviors
  %% anchor Loop -> IBehaviorManager::ScoreCandidateBehaviors
  %% anchor Ready -> CBuzzBehavior::EvaluateReadiness
  %% anchor Pick -> IBehaviorManager::ReevaluateBehavior
  %% anchor Draw -> IBehaviorManager::DrawWeightedBehavior
```

A score of **exactly 1** bypasses the random draw. If several candidates score 1, the **last** matching column wins. For example, an eligible `Evade` normally scores 1 in the `Buzz` row.

An active order **replaces** its own column weight with `0.001` before the readiness check. This can open a transition whose weight was zero or lower a weight that was already 1. The behaviour can still force selection during its readiness check.

:::excerpt IBehaviorManager::ScoreCandidateBehaviors
from: float weight = m_StateGraph
to: \+\+scoreCount;
caption: The pilot skips zero-weight transitions and checks readiness for every remaining candidate.
:::

:::excerpt IBehaviorManager::DrawWeightedBehavior
from: double const unit
to: int const chosen = m_BehaviorScores\[picked\]\.BehaviorIndex;
caption: When no candidate scores 1.0, a prefix-sum weighted draw picks the next behaviour.
:::

## Order priority on parallel routes

Now both ships use the stock `FIGHTER` graph. They start on parallel routes with a speed limit of 40 m/s. Two seconds later a [mission trigger](#/guide/mission-scripting) makes both pilots hostile to the player. Watch the behaviour labels before the tracks diverge.

:::media media/npc-ai/priority.mp4
caption: Green rings mark the destinations. The cyan patrol switches from Goto to Buzz before reaching its ring. The orange courier keeps Goto through the same contact.
alt: Two flight paths run right to left. The lower ship with NORMAL priority accelerates and bends away from its waypoint. The upper ship with ALWAYS_EXECUTE priority stays on course.
symbols: [CObjListSetPriority::Execute, IBehaviorManager::SetCurrentDirective]
recipe: tools/harnesses/fl_probe/scenarios/scene_pilot_priority.ini
:::

```ini
[Trigger]
nickname = depart
Cnd_Timer = 1
Act_GiveObjList = courier, deliver
Act_GiveObjList = patrol, investigate
Act_ActTrig = contact

[ObjList]
nickname = deliver
SetPriority = ALWAYS_EXECUTE
GotoVec = goto_no_cruise, -33170, 150, -26890, 15, false, 40

[ObjList]
nickname = investigate
SetPriority = NORMAL
GotoVec = goto_no_cruise, -33170, 150, -26740, 15, false, 40

[Trigger]
nickname = contact
Cnd_Timer = 2
Act_SetVibe = courier, Player, REP_HOSTILE_MAXIMUM
Act_SetVibe = patrol, Player, REP_HOSTILE_MAXIMUM
```

Place `SetPriority` **before** the flight order. [[CObjListSetPriority::Execute]] changes the ship's priority and immediately advances to the next item.

| List | Priority | Effect while flying |
| --- | --- | --- |
| `deliver` | `ALWAYS_EXECUTE` (0) | The pilot checks whether the order is complete but keeps flying the route when the timer expires. |
| `investigate` | `NORMAL` (1) | Allows the regular check. The `Goto` row offers `Buzz` at 0.20. The active order puts `Goto` back in the draw at 0.001. |

[[IBehaviorManager::AdvanceBehaviorTimers]] schedules a check every three seconds. `Idle` requests a choice every tick. A busy manoeuvre suppresses the scheduled choice, while completion or cancellation requests a new one. The patrol may therefore stay on course briefly after becoming hostile. If only `Buzz` and `Goto` are ready, [[IBehaviorManager::DrawWeightedBehavior]] gives `Buzz` a `0.20 / (0.20 + 0.001)` chance of selection, about 99.5%.

In formation, a leader with an `ALWAYS_EXECUTE` flight order can keep the entire group on course. Followers clear their targets while that order is active. With a normal order, `wait_for_leader_target` can still make followers wait until the leader picks a target.

[[CActGiveObjList::Execute]] starts a fresh list at priority 0. [[CContentShipBase::SetDirectives]] cancels the previous list, so put consecutive waypoints together. [[CContentShipBase::OnDirectiveComplete]] advances the queue even on failure. If a mission depends on actual arrival, check the ship's distance in a trigger.

## Pilot settings for a Buzz manoeuvre

Follow `pilot_military_med` into `DATA/MISSIONS/pilots_population.ini`. It inherits `pilot_military_easy` and replaces the gun and evade-dodge references. Its `buzz_head_toward_id`, `buzz_pass_by_id` and `job_id` still come from the parent. Changing the evade-dodge settings leaves the approach in a `Buzz` run untouched.

[[CBuzzBehavior::RecomputeApproach]] draws the approach and pass styles when the ship enters `Buzz`. [[CBuzzBehavior::Update]] can take a shortcut when the ship is close behind an aligned target. Otherwise [[CBuzzBehavior::FlyStages]] works through these stages. The video label covers the entire manoeuvre.

```mermaid
flowchart LR
  Enter["Enter Buzz<br/>RecomputeApproach"] --> Away["1. HeadAway<br/>Open to 375–625 m (≤5 s)"]
  Away --> Toward["2. HeadToward<br/>Close &amp; weave to ≤200 m"]
  Toward --> Pass["3. PassBy<br/>straight_by / break_away (2 s)"]
  Pass --> Next["ReevaluateBehavior<br/>state_graph.db row 2"]
  %% anchor Enter -> CBuzzBehavior::RecomputeApproach
  %% anchor Away -> CBuzzBehavior::HeadAway
  %% anchor Toward -> CBuzzBehavior::HeadToward
  %% anchor Pass -> CBuzzBehavior::PassBy
  %% anchor Next -> IBehaviorManager::ReevaluateBehavior
```

| Stage | Stock settings for this pilot | Effect |
| --- | --- | --- |
| [[CBuzzBehavior::HeadAway]] | `buzz_min_distance_to_head_toward = 500`, variance `0.25`, `buzz_max_time_to_head_away = 5` | The return threshold varies from about 375 to 625 m. If the ship cannot open enough distance within five seconds, this run ends. |
| [[CBuzzBehavior::HeadToward]] | `buzz_head_toward_fighter_horiz` gives `waggle` weight 1 and equal left and right weights. | The ship can weave as it closes. It starts the pass inside the configured 200 m intercept range. |
| [[CBuzzBehavior::PassBy]] | `buzz_pass_by_fighter_style_a` gives `break_away` and `straight_by` weight 1 each, with `buzz_pass_by_time = 2`. | Both styles have equal odds. The pass runs for two seconds before the manager gets another choice. |

To make a particular patrol always fly straight through the pass stage, add a new block and pilot to `pilots_story.ini`. This example keeps the stock pass distance, duration and roll. The two unused styles have zero weight.

```ini
[BuzzPassByBlock]
nickname = patrol_straight_pass
buzz_distance_to_pass_by = 200
buzz_pass_by_time = 2
buzz_pass_by_roll_throttle = 0.08
buzz_pass_by_style_weight = straight_by, 1
buzz_pass_by_style_weight = break_away, 0
buzz_pass_by_style_weight = engine_kill, 0

[Pilot]
nickname = patrol_straight
inherit = pilot_military_med
buzz_pass_by_id = patrol_straight_pass
```

Point the patrol's own `[NPCShipArch]` at `pilot = patrol_straight`. Put overrides **after** `inherit`. [[src/Game/Content/NPCs/PilotPersonalities.cpp]] copies references when it reads that line. Define the parent first and give the child a fresh nickname. The population file loads before the story file.

## Leader and escort behaviour

In `DATA/MISSIONS/M01A/m01a.ini`, the Freeport 7 trigger `fp7_convoy1_spawn_escorts` gives three ships the same `ol_fp7_goto_convoy1` list. A shared destination alone creates no formation. [[CObjListMakeNewFormation::Execute]] uses the ship receiving the order as leader and cancels the joining ships' individual lists. Choose a formation from `DATA/MISSIONS/formations.ini` for their offsets.

[[ResetFormationState]] switches the leader and followers to their respective tables. Look back at row 3. A `FIGHTER` escort in `Goto` has zero weight for `Buzz`, even though the same pilot flying alone can break away. Its only nonzero stock entries in that row are `Flee` and `Loot`. Check the role before changing the pilot.

## Custom graph for one NPC type

Changing the shared `FIGHTER` graph affects every ship using it. To stop only a custom patrol from switching directly from `Goto` to `Buzz`, copy both `FIGHTER` tables to the end of the file. Name both copies `PATROL` and keep their original role names.

1. Increase `state_graph_count` from 10 to 12 in the stock file. Leave `behavior_count 21` unchanged.
2. In `PATROL LEADER`, change row 3, column 2 from `0.20` to `0.00`. The escort copy already has zero there. Leave row 7 alone so an idle pilot can still start a pass.
3. Use `state_graph = PATROL` on the patrol's own `[NPCShipArch]`. Repeat the second flight with `NORMAL` priority. Other manoeuvres can still interrupt the route. To keep the route through the regular check, use `ALWAYS_EXECUTE` instead.

[[pub::StateGraph::LoadFromFile]] reads 441 numbers per table without row labels or comment handling. A missing number shifts the remaining entries. If the graph name fails to resolve, [[src/Game/Content/NPCs/ContentNpcShip.cpp]] falls back to `NOTHING`, whose table is all zeros.
