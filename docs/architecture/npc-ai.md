---
title: NPC behaviour selection from state graphs, order priority and pilot personalities
summary: How the AI chooses the flight behaviour of an NPC ship from the state_graph.db weights and readiness checks, how ObjList priority and formation role change the choice, and which pilot personality blocks set the Buzz manoeuvre.
cover: media/npc-ai/cover.svg
schematic: media/npc-ai/schematic.svg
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
  - CBuzzBehavior::OnEngage
  - CLootBehavior::AcquireLootTarget
  - GetPilotPersonality
  - IBehaviorManager::DrawWeightedBehavior
  - TargetManager::UpdateAttackTargetOverride
  - ResetFormationState
---

## Scope

This guide documents how the AI chooses the flight behaviour of an NPC ship and which data changes that choice.

| Part | Data | Code |
|---|---|---|
| Behaviour selection | none | [[IBehaviorManager::UpdateBehaviorTick]], [[IBehaviorManager::ScoreCandidateBehaviors]], [[IBehaviorManager::DrawWeightedBehavior]] |
| State graph tables | `DATA/AI/state_graph.db`, `state_graph` in `[NPCShipArch]` | [[pub::StateGraph::LoadFromFile]] |
| Loot | `loot_preference` in `[JobBlock]` of `pilots_population.ini`, `scan_for_cargo` in `faction_prop.ini` | [[CLootBehavior::OnEvaluateReadiness]], [[CLootBehavior::AcquireLootTarget]] |
| Order priority | `SetPriority` in a mission `[ObjList]` | [[CObjListSetPriority::Execute]], [[CContentShipBase::SetDirectives]] |
| Formation role | `MakeNewFormation` in a mission `[ObjList]`, `DATA/MISSIONS/formations.ini` | [[CObjListMakeNewFormation::Execute]], [[ResetFormationState]] |
| Buzz manoeuvre | `[BuzzHeadTowardBlock]`, `[BuzzPassByBlock]` and `[Pilot]` in `pilots_population.ini` and `pilots_story.ini` | [[CBuzzBehavior::OnEngage]], [[GetPilotPersonality]] |
| Attitudes during a fight | `[NpcReputation]` in `decomp_extended.ini` | [[HandleDamageReputation]], [[UpdateNpcReputations]] |

The behaviour code is in `Common.dll`; the order, formation, pilot and attitude code is in `Content.dll`.

Each behaviour is a class in `src/Game/Common/AI/Behaviors`; the [behaviour tree](#/tree/behaviors) lists them. A behaviour holds ideas (`src/Game/Common/AI/Ideas`), small steering parts such as [[CMoveIdea]] and [[CFaceIdea]], gives them a goal and calls their `Update` each tick. The ideas write throttle and turn input to the ship's [[SystemManager]]. Flee, Guide and the follower behaviours pass the work to another behaviour (Goto, Dock or Formation).

Differences from the original:

- `[Fixes] npc_loot_preference` (default `true`): NPCs collect the loot that the game data names. In the original they leave all loot of the stock game ([GA-245](../retail_bugs_fixed.md#ga-245)).
- `[NPC] buzz_target_types` in `decomp_extended.ini` sets the ship types of a target that `Buzz` accepts. The default, `fighter, freighter`, is the original set.
- When float rounding places the random pick past the last interval, [[IBehaviorManager::DrawWeightedBehavior]] selects the last candidate. The original reads past the candidates of the current tick into scores of an earlier tick.

## Behaviour selection in IBehaviorManager

[[IBehaviorManager::UpdateBehaviorTick]] runs every tick for each ship. It updates targeting, fire control and the NPC auto-turret scan before and independently of the behaviour code, so a ship can fire at its target in any behaviour, `Idle` included.

### Re-evaluation triggers

| Condition | Effect |
|---|---|
| The current behaviour is `Idle`. | Re-evaluation every tick. |
| The 3-second timer of [[IBehaviorManager::AdvanceBehaviorTimers]] expires. Each ship starts the timer at a random phase. | The current behaviour is polled first. `DONE` ends the order and switches the ship to its default behaviour. Otherwise the ship re-evaluates, except under an `ALWAYS_EXECUTE` order. |
| The current behaviour reports `FINISHED` or `ABORTED`. | Re-evaluation. |
| The current behaviour reports `BUSY`. | No re-evaluation from the rows above. |
| The engine-kill face damage timer runs and the behaviour is not `Face`, or a missile reaction target is set and the behaviour is not `Evade`. | Re-evaluation, also during `BUSY`, except under an `ALWAYS_EXECUTE` order. |

### Scoring and the weighted draw

**Readiness** is the value that the `OnEvaluateReadiness` of a behaviour returns for the current situation: `SELECT`, `WEIGHTED`, `NOT_READY` or `DONE`.

[[IBehaviorManager::ReevaluateBehavior]] calls [[IBehaviorManager::ScoreCandidateBehaviors]], which tests the 21 columns of the current behaviour's row in the ship's state graph table in order:

1. The weight is the table entry. While a behaviour order is active, the weight of the order's column is replaced with `0.001`.
2. A weight of 0 skips the column without a readiness check.
3. `SELECT` sets the score to 1.0, `WEIGHTED` keeps the weight, and the other readiness values skip the column.

If a score is exactly 1.0, the last such column wins without a draw. Otherwise [[IBehaviorManager::DrawWeightedBehavior]] picks a scored column with a probability proportional to its score. If no column scores, the active behaviour order fails and the ship switches to its default behaviour.

Weights are relative among the ready candidates, so a single ready candidate wins at any weight. The order weight keeps the order's behaviour a candidate where the table has 0, and it removes the draw bypass of a table weight of 1.00. A `SELECT` readiness still scores 1.0.

```mermaid
flowchart TD
  Row["Current row and formation role"] --> Loop["For each of the 21 candidate columns"]
  Order["Active order replaces its column weight with 0.001"] --> Loop
  Loop -->|Zero weight| Next["Skip column"]
  Loop -->|Nonzero weight| Ready["Poll OnEvaluateReadiness"]
  Ready -->|NOT_READY, DONE| Next
  Ready -->|WEIGHTED| Keep["Score = weight"]
  Ready -->|SELECT| Force["Score = 1.0"]
  Loop -. after all 21 columns .-> Pick["ReevaluateBehavior chooses winner"]
  Keep --> Pick
  Force --> Pick
  Pick -->|Any score of 1.0| Last["Last such column wins"]
  Pick -->|Other positive scores| Draw["Weighted draw"]
  Pick -->|No positive scores| Default["Default behaviour"]
  %% anchor Row -> ResetFormationState
  %% anchor Order -> IBehaviorManager::ScoreCandidateBehaviors
  %% anchor Loop -> IBehaviorManager::ScoreCandidateBehaviors
  %% anchor Ready -> CBuzzBehavior::OnEvaluateReadiness
  %% anchor Pick -> IBehaviorManager::ReevaluateBehavior
  %% anchor Draw -> IBehaviorManager::DrawWeightedBehavior
```

:::excerpt IBehaviorManager::ScoreCandidateBehaviors
from: float weight = m_StateGraph
to: \+\+scoreCount;
caption: Zero-weight columns are skipped; every other column is polled for readiness.
:::

:::excerpt IBehaviorManager::DrawWeightedBehavior
from: float const pick
to: int const chosen = m_BehaviorScores\[picked\]\.BehaviorIndex;
caption: Without a score of 1.0, a prefix-sum weighted draw picks the next behaviour.
:::

## state_graph.db format

`DATA/AI/state_graph.db` is a text file. Its first two lines are `state_graph_count 10` and `behavior_count 21`. Each table follows as a graph name, a role (`LEADER` or `ESCORT`) and 21 rows of 21 weights. The row is the current behaviour and the column the candidate. The stock file has 10 tables: `NOTHING` and `PLAYER` have a `LEADER` table, and `FIGHTER`, `TRANSPORT`, `GUNBOAT` and `CRUISER` have a `LEADER` and an `ESCORT` table each.

Positions in the file count from 1. The `BehaviorTypeID` values in [[src/include/Common/IBehaviorManager.h]] are the position minus 1.

| Position | Behaviour | Position | Behaviour | Position | Behaviour |
| --- | --- | --- | --- | --- | --- |
| 1 | NULL | 8 | Dock | 15 | Guide |
| 2 | Buzz | 9 | Launch | 16 | Face |
| 3 | Goto | 10 | InstantTradeLane | 17 | Loot |
| 4 | Trail | 11 | Formation | 18 | Follow |
| 5 | Flee | 12 | Large Ship (move) | 19 | DrasticEvade |
| 6 | Evade | 13 | Cruise | 20 | FreeFlight |
| 7 | Idle | 14 | Strafe | 21 | Delay |

[[pub::StateGraph::LoadFromFile]] reads the file as follows:

- A `behavior_count` other than 21 logs an error and loads no table.
- It reads `state_graph_count` tables and ignores the rest of the file.
- It reads the 441 weights of a table in sequence with `fscanf`. The format has no comments or row labels, and a missing number shifts every later entry.
- A role token that contains `ESCORT` gives an escort table; any other token gives a leader table.

`state_graph` in `[NPCShipArch]` names the graph, and the archetype loader in [[src/Game/Content/NPCs/NpcArchetypes.cpp]] looks up its `LEADER` table. For a name that does not resolve, [[src/Game/Content/NPCs/ContentNpcShip.cpp]] uses `NOTHING`, whose weights are all 0, so the ship scores only the column of its active order. [[ResetFormationState]] then selects the table of the same graph name for the ship's role: `ESCORT` for a formation follower, `LEADER` otherwise.

## Stock FIGHTER and TRANSPORT weights

Selected columns of the stock tables:

| Table and row | Buzz (2) | Goto (3) | Trail (4) | Evade (6) | Face (16) |
| --- | --- | --- | --- | --- | --- |
| TRANSPORT LEADER · Idle (7) | 0.00 | 0.05 | 0.00 | 0.00 | 0.00 |
| FIGHTER LEADER · Idle (7) | 0.05 | 0.05 | 0.50 | 0.05 | 0.05 |
| FIGHTER LEADER · Buzz (2) | 0.05 | 0.00 | 0.40 | 1.00 | 0.30 |
| FIGHTER LEADER · Goto (3) | 0.20 | 0.05 | 0.50 | 0.50 | 0.05 |
| FIGHTER ESCORT · Goto (3) | 0.00 | 0.00 | 0.00 | 0.00 | 0.00 |

- The `TRANSPORT` leader table has weight 0 from `Idle` to `Buzz`, so a `TRANSPORT` ship does not start `Buzz` from `Idle`.
- In the `FIGHTER` leader `Idle` row, `Trail` has ten times the weight of `Buzz`. [[CTrailBehavior::OnEvaluateReadiness]] reports `WEIGHTED` without a trail order only for a target that moves at 20 m/s or faster, so a stationary target rules out `Trail`. [[CBuzzBehavior::OnEvaluateReadiness]] reports `WEIGHTED` for a target whose type is in `[NPC] buzz_target_types` (fighter or freighter by default).
- After `Buzz` starts, the next re-evaluation uses row 2. There `Evade` has 1.00, so a ready `Evade` wins without a draw.

### FIGHTER and TRANSPORT capture

Both Defenders use the `[NPCShipArch]` of the Liberty Navy fighter `li_n_li_elite_d1-3` from `DATA/MISSIONS/npcships.ini`, with the same hull, loadout and `pilot = pilot_military_med`. One copy has `state_graph = FIGHTER`, the other `state_graph = TRANSPORT`. Neither ship has an order.

:::media media/npc-ai/state_graphs.mp4
caption: A trigger makes both pilots hostile to the stationary player. FIGHTER (cyan) switches from Idle to Buzz and flies past the player. TRANSPORT (orange) stays in Idle and fires. The labels show the current behaviour of each ship.
alt: Two Defenders start on the right. The lower ship crosses the view, leaving a cyan track. The upper ship remains in place.
symbols: [IBehaviorManager::UpdateBehaviorTick, CBuzzBehavior::OnEvaluateReadiness]
recipe: tools/harnesses/fl_probe/scenarios/scene_pilot_graphs.ini
:::

### Loot capture

The `FIGHTER` and `TRANSPORT` tables have the weight 0.05 for `Loot` in the rows `Goto`, `Idle`, `Cruise`, `Loot` and `Follow`. The `GUNBOAT` and `CRUISER` tables have 0, so these ships take no loot.

[[CLootBehavior::OnEvaluateReadiness]] reports `SELECT` when the ship has a tractor beam and room in its hold, is not in a fight and has found a crate that it wants. `Loot` then scores 1.0 and wins without a draw, although its weight is small. [[CLootBehavior::AcquireLootTarget]] chooses the nearest crate that passes both conditions:

- The words of `loot_preference` in the `[JobBlock]` of the pilot name the kind of its contents: `LT_COMMODITIES`, `LT_POTIONS` (repair kits and shield batteries), `LT_EQUIPMENT`, `LT_ALL` or `LT_NONE`.
- For a commodity, the `scan_for_cargo` lines of the ship's faction in `faction_prop.ini` name it. A faction without such lines accepts every commodity.

The search skips crates that fail a condition and crates of which not a single unit fits into the hold.

Fighters and freighters fly to the crate until it is within 75% of the range of the tractor beam and turn to it. Transports use the beam without leaving their course and choose only crates within that distance.

> **Original bugs, fixed in the decomp:** [GA-245](../retail_bugs_fixed.md#ga-245), [CO-001](../retail_bugs_fixed.md#co-001), [CO-102](../retail_bugs_fixed.md#co-102), [CO-076](../retail_bugs_fixed.md#co-076)
>
> NPCs of the stock game collect no loot, and their search has three more bugs:
>
> - **GA-245.** The words of `loot_preference` count only in upper case, and the stock files have them in lower case. The goods of `scan_for_cargo` are lost. `[Fixes] npc_loot_preference = false` restores this.
> - **CO-001.** The search ends at the first crate that fails a condition. `[Fixes] npc_loot_scan_skips_unwanted = false` restores this.
> - **CO-102.** An NPC can choose a crate of which not a single unit fits into its hold, and stays beside it. `[Fixes] npc_loot_scan_skips_oversized = false` restores this.
> - **CO-076.** Armoured transports fly to loot outside the range of their tractor beam.

The capture shows a stock `li_n_li_elite_d1-3`. Its pilot `pilot_military_med` wants commodities, and the Liberty Navy scans for `commodity_alien_artifacts` and `commodity_cardamine`. The ship has a `GotoVec` order with `SetPriority = NORMAL`. A ship from the `[MsnShip]` of a mission script takes no loot until the action `Act_PilotParams = <ship>, normal_flee` gives it the job values of its pilot.

:::media media/npc-ai/loot.mp4
caption: At the first re-evaluation after the crates appear, the patrol switches from Goto to Loot, turns to the Alien Artifacts and pulls them in. Then it returns to Goto. The gold stays, because the Liberty Navy does not scan for it.
alt: A fighter flies from right to left in front of a planet. It stops, turns, connects to a crate at the lower right with a white beam, and flies on to the left past a second crate.
symbols: [CLootBehavior::OnEvaluateReadiness, CLootBehavior::AcquireLootTarget]
recipe: tools/harnesses/fl_probe/scenarios/scene_npc_loot.ini
:::

## Attitudes during a fight

An attitude of -0.6 or less counts as hostile. During a fight, `Content.dll` changes the attitudes of single ships and stations. A kill also changes the reputation with the factions ([[ApplyKillReputation]]).

**Hits of a player.** [[HandleDamageReputation]] counts the hits of a player on each object that is not hostile yet. The damage and the time of the fire raise a hostility level: above 25 the victim warns the player, and from 50 it and its formation become hostile. A missile, torpedo or cruise disruptor makes the victim hostile at once. In single player, hits during a mission fight have no effect.

**Help for friends.** Once per second, [[UpdateNpcReputations]] looks at up to 32 ships and stations within 5,000 m of each player. An NPC becomes hostile to an object when all of these conditions are met:

- The NPC has an attitude of 0.6 or more to a third object, its friend, within 5,000 m. The friend belongs to a faction.
- The object is hostile to the friend, or the object is a player to whom the friend is hostile. The two are within 5,000 m of each other.
- The NPC is neither a friend of the object nor hostile to it already.

A player without a faction gets no such help. When an NPC is a friend of both the player and the player's opponent, the reputation of the player with the opponent's faction decides against which of the two it turns. In single player, mission ships take no part. The keys of [`[NpcReputation]`](../ini/decomp_extended.md#npcreputation) change the distance and the attitudes.

## Order priority

`SetPriority = ALWAYS_EXECUTE` or `SetPriority = NORMAL` in an `[ObjList]` sets the priority of the ship. [[CObjListSetPriority::Execute]] stores it and advances to the next item at once. Each order copies the ship's priority when it executes, so `SetPriority` applies to the orders after it. [[CActGiveObjList::Execute]] passes priority 0 (`ALWAYS_EXECUTE`) to [[CContentShipBase::SetDirectives]], so a list without `SetPriority` runs at `ALWAYS_EXECUTE`. The AI receives `ALWAYS_EXECUTE` (0) as `DIR_PRI_NONE`, which `IDirectiveInfo::IsAlwaysExecute` tests, and `NORMAL` (1) as `DIR_PRI_LOW`.

| Priority | Effect |
| --- | --- |
| `ALWAYS_EXECUTE` (0) | The 3-second check polls the current behaviour only for `DONE`. The ship re-evaluates only from `Idle` or when the behaviour reports `FINISHED` or `ABORTED`, and the damage and missile interrupts do not apply. [[TargetManager::UpdateAttackTargetOverride]] selects no new target while the order is not `Delay` or `Idle`. |
| `NORMAL` (1) | Regular re-evaluation. In the `FIGHTER` leader `Goto` row, `Buzz` has 0.20 and the order replaces the `Goto` weight 0.05 with 0.001. |

With `NORMAL`, if only `Buzz` and `Goto` are ready, [[IBehaviorManager::DrawWeightedBehavior]] selects `Buzz` with a probability of `0.20 / (0.20 + 0.001)`, about 99.5%. `Goto` reports `RUNNING`, so the choice happens at the next 3-second check and the ship can keep its route for up to 3 seconds after it selects the player as its target.

[[CContentShipBase::SetDirectives]] cancels the previous list, so consecutive waypoints belong in one list. [[CContentShipBase::OnDirectiveComplete]] advances the list whether the order succeeded or failed. A mission that depends on arrival checks the distance of the ship in a trigger.

> **Original bugs, fixed in the decomp:** [GA-213](../retail_bugs_fixed.md#ga-213), [CO-100](../retail_bugs_fixed.md#co-100), [GA-282](../retail_bugs_fixed.md#ga-282)
>
> Three bugs change what a ship does under a mission order:
>
> - **GA-213.** When several ships share an `[ObjList]`, its orders keep the priority of the first ship that runs them. A later ship can then leave its orders to fight.
> - **CO-100.** Value 5 of [`Follow`](../ini/missions-objlist.md) has no effect: a ship more than 400 m from its leader does not fight or evade. In the decomp the value replaces the 400 m, so the escorts of mission 2 fight up to 50 km away from the player.
> - **GA-282.** A ship with a tether object, for example with the values 7 to 9 of [`GotoVec`](../ini/missions-objlist.md), waits too late: within 50 m of a tether range it keeps the state of the tick before, even after it has passed the object.

### Priority capture

Both ships use the stock `li_n_li_elite_d1-3` with the `FIGHTER` graph. They fly parallel routes at a speed limit of 40 m/s. Two seconds after the orders, a [mission trigger](#/guide/mission-scripting) makes both pilots hostile to the player.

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

:::media media/npc-ai/priority.mp4
caption: Green rings mark the destinations. The NORMAL patrol (cyan) switches from Goto to Buzz before it reaches its ring. The ALWAYS_EXECUTE courier (orange) stays in Goto.
alt: Two flight paths run right to left. The lower ship with NORMAL priority accelerates and bends away from its waypoint. The upper ship with ALWAYS_EXECUTE priority stays on course.
symbols: [CObjListSetPriority::Execute, IBehaviorManager::SetCurrentDirective]
recipe: tools/harnesses/fl_probe/scenarios/scene_pilot_priority.ini
:::

## Formation roles

Ships that receive the same list form no formation. In `DATA/MISSIONS/M01A/m01a.ini`, the trigger `fp7_convoy1_spawn_escorts` gives the list `ol_fp7_goto_convoy1` to three ships, which fly to the destination without a formation. [[CObjListMakeNewFormation::Execute]] makes the ship that runs it the leader, cancels the lists of the named members and places them in a `[Formation]` of `DATA/MISSIONS/formations.ini`.

[[ResetFormationState]] gives each follower the `ESCORT` table of its graph and the leader the `LEADER` table. In the `FIGHTER` escort `Goto` row, only `Flee` and `Loot` have nonzero weights (0.05 each), so a fighter escort in `Goto` does not start `Buzz`, while the same ship as a leader can (0.20).

A follower takes its target from the leader. When the leader runs an `ALWAYS_EXECUTE` order, [[TargetManager::UpdateAttackTargetOverride]] clears the follower's target, so the whole formation stays on the leader's route. With `wait_for_leader_target = true` in the pilot's `[JobBlock]`, a follower selects no target until the leader has one.

> **Original bug, fixed in the decomp:** [XS-011](../retail_bugs_fixed.md#xs-011)
>
> An NPC in the formation of a player who has selected a crate or an asteroid launches missiles, torpedoes and mines at it. In the decomp it fires only its guns at it.

## Pilot personality blocks of the Buzz manoeuvre

`Buzz` is a close pass at the target. [[CBuzzBehavior::OnEngage]] reads the pilot's `[BuzzHeadTowardBlock]` and `[BuzzPassByBlock]` when the ship enters `Buzz` and draws the head-toward and pass-by styles from their weights. The evade blocks of the pilot have no effect on `Buzz`.

`pilot_military_med` in `DATA/MISSIONS/pilots_population.ini` inherits `pilot_military_easy` and replaces `gun_id` and `evade_dodge_id`. Its `buzz_head_toward_id`, `buzz_pass_by_id` and `job_id` are those of `pilot_military_easy`.

Outside the pass stage, [[CBuzzBehavior::OnUpdate]] flies along the target's heading when the ship is behind a co-aligned target within 300 m. Otherwise [[CBuzzBehavior::FlyStages]] runs three stages. The behaviour label in the captures shows `Buzz` for all stages.

```mermaid
flowchart LR
  Enter["Enter Buzz<br/>OnEngage"] --> Away["1. HeadAway<br/>Open to 375–625 m (at most 5 s)"]
  Away --> Toward["2. HeadToward<br/>Close &amp; weave to 200 m or less"]
  Toward --> Pass["3. PassBy<br/>straight_by / break_away (2 s)"]
  Pass --> Next["ReevaluateBehavior<br/>state_graph.db row 2"]
  %% anchor Enter -> CBuzzBehavior::OnEngage
  %% anchor Away -> CBuzzBehavior::HeadAway
  %% anchor Toward -> CBuzzBehavior::HeadToward
  %% anchor Pass -> CBuzzBehavior::PassBy
  %% anchor Next -> IBehaviorManager::ReevaluateBehavior
```

| Stage | Stock settings of `pilot_military_med` | Effect |
| --- | --- | --- |
| [[CBuzzBehavior::HeadAway]] | `buzz_min_distance_to_head_toward = 500`, variance `0.25`, `buzz_max_time_to_head_away = 5` | The ship turns towards the target at a distance between 375 and 625 m, drawn on entry. When it has not reached that distance after 5 s, `Buzz` reports `FINISHED`, and its next readiness check reports `NOT_READY`. |
| [[CBuzzBehavior::HeadToward]] | `buzz_head_toward_fighter_horiz`: `waggle` weight 1, dodge direction weights left and right 0.25 each | Within the head-toward distance the ship waggles towards a target that is less than 90 degrees off its nose; farther away it closes at full throttle. It starts the pass within the intercept range `buzz_distance_to_pass_by = 200` of `buzz_pass_by_fighter_style_a`. The stage reports `BUSY`. |
| [[CBuzzBehavior::PassBy]] | `buzz_pass_by_fighter_style_a`: `break_away` and `straight_by` weight 1 each, `buzz_pass_by_time = 2` | Both styles have equal odds. The pass reports `BUSY` for 2 s, then `FINISHED`, which starts a re-evaluation. |

### Pilot with a fixed pass style

This block and pilot in `pilots_story.ini` make the pass always `straight_by`. The block keeps the stock distance, duration and roll throttle and omits the break settings, which only `break_away` uses.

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

Set `pilot = patrol_straight` in the patrol's own `[NPCShipArch]`. [[src/Game/Content/NPCs/PilotPersonalities.cpp]] applies `inherit` at its line: every block reference that the parent sets overwrites the child's, so overrides follow `inherit`. The parent must be defined earlier, and `pilots_population.ini` loads before `pilots_story.ini`. A pilot or block nickname that already exists keeps its first definition.

## Separate state graph for one NPC type

A change to the `FIGHTER` tables applies to every ship with `state_graph = FIGHTER`. These edits stop only a patrol type from switching from `Goto` to `Buzz`:

1. Copy both `FIGHTER` tables to the end of the file and name both copies `PATROL`, keeping their role lines. [[ResetFormationState]] selects a table by graph name and role, so the graph needs both roles.
2. Increase `state_graph_count` from 10 to 12. `behavior_count` stays 21.
3. In the `PATROL` leader table, set row 3, column 2 from `0.20` to `0.00`. The escort copy has `0.00` there. Row 7 stays, so an idle pilot can still start `Buzz`.
4. Set `state_graph = PATROL` in the patrol's own `[NPCShipArch]`.

With `NORMAL` priority, the other nonzero columns of row 3, such as `Trail` (0.50) and `Evade` (0.50), can still interrupt the route. With `ALWAYS_EXECUTE`, the scheduled check does not choose again while `Goto` runs.
