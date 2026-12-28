---
title: Mission controllers, triggers and campaign progression
summary: How CStory creates a story or GenericMission controller from [StoryInfo], how CMissionScript loads, activates, fires and saves [Trigger] sections, and which chapter CStory starts after a mission succeeds. The examples are a custom checkpoint mission and the trade lane approach in M01A.
cover: media/mission-scripting/cover.svg
schematic: media/mission-scripting/schematic.svg
tags: [Missions, Scripting, Modding]
audience:
  - modders
  - contributors
symbols:
  - CStory::OnLoad
  - CStory::OnMissionEvent
  - CGenericMission
  - CMissionScript::LoadTriggerSection
  - CMissionScript::DispatchTriggerEvent
  - CCndDistVec::Matches
  - CCndDistShip::Matches
  - CCndWatchTrigger::Matches
  - CActSetNNObj::Execute
  - CMissionScript::ActivateTrigger
  - Trigger::Fire
  - CStory::AdvanceMission
---

## Scope

This guide documents the single-player mission code in `Content.dll` and the mission INI keys it reads.

| Part | Code | Section |
|---|---|---|
| Mission controller created from the save | [[CStoryLauncher::HandleMessage]], [[CStory::OnLoad]], [[CGenericMission]] | [Story controller](#/guide/mission-scripting?section=story-controller-and-storyinfo) |
| Next chapter after a mission succeeds | [[CStory::OnMissionEvent]], [[CStory::AdvanceMission]] | [Campaign progression](#/guide/mission-scripting?section=campaign-progression-after-act-changestate-succeed) |
| Loading, activating and firing `[Trigger]` sections | [[CMissionScript::LoadTriggerSection]], [[CMissionScript::ActivateTrigger]], [[CMissionScript::DispatchTriggerEvent]], [[Trigger::Fire]] | [Trigger lifecycle](#/guide/mission-scripting?section=trigger-loading-activation-and-firing) |
| Trigger state in a save | [[CMissionScript::SaveMissionState]], [[CMissionScript::LoadMissionState]] | [Saved trigger state](#/guide/mission-scripting?section=trigger-state-in-a-save) |

The examples are `checkpoint.ini`, a four-trigger mission in `tools/harnesses/fl_probe/scenarios/mission/`, and triggers of the stock script `DATA/MISSIONS/M01A/m01a.ini`. The [mission trigger execution trail](#/trail/a-mission-trigger-fires) follows the server messages through the controller, and the [condition](#/tree/mission-conditions) and [action](#/tree/mission-actions) trees link to the parser of each `Cnd_` and `Act_` key.

Differences from the original:

- [[CStory::OnLoad]] copies at most 31 characters of the `Mission` value and 59 characters of the `GenericMission` path ([GA-012](../retail_bugs_fixed.md#ga-012)).
- The [net worth](#/guide/economy-and-dealers?section=net-worth) gain between chapters is the server-side setting `[Story] next_mission_worth` in [`decomp_extended.ini`](../ini/decomp_extended.md#story). A gain of 0 starts the next chapter without a net worth target.

## Story controller and StoryInfo

In single player, `[Initial SP DLLs]` in `freelancer.ini` loads the `StoryLauncher` controller of `Content.dll`. On `PLAYER_LOGIN`, [[CStoryLauncher::HandleMessage]] creates the player's [[CStory]] controller. On `PLAYER_LOAD`, [[CStory::OnLoad]] reads the keys of `[StoryInfo]` in file order.

| Key | Effect in `CStory::OnLoad` |
|---|---|
| `Mission = <controller>` or `Mission = GenericMission, <path>` | Creates the mission controller of that name, except for `No_Mission`. [[CGenericMission]] loads the INI at `<path>`, relative to `DATA`. |
| `MissionNum = <stage>` | Sets the campaign stage. If `Mission` has created a controller, sends it `PLAYER_LOAD`, which restores the saved trigger state, and then `MISSION_START`, which activates triggers. |
| `delta_worth = <net worth>` | Net worth at which [[CStory::AdvanceMission]] starts the next chapter. `-1` sets no target. |

`Mission` must precede `MissionNum`, because `MissionNum` sends both messages to the controller that `Mission` created. `MissionNum` is a value of [[StoryChapter]]: loading a mission and accepting it are separate stages, so Mission 2 is stage 7 when loaded and stage 8 when accepted. `MissionNum` does not select a script.

> **Original bug, fixed in the decomp:** [GA-012](../retail_bugs_fixed.md#ga-012)
>
> A save can crash the game when its `Mission` value has 32 or more characters or its `GenericMission` path 60 or more. The decomp cuts longer texts.

| `Mission` value | Class in [[src/Game/Content/Missions/StoryMissions.cpp]] | Mission INI |
|---|---|---|
| `Mission_01a` | `CMission01a` | `Missions\M01a\m01a.ini` |
| `Mission_01b` | `CMission01b` | `Missions\M01b\m01b.ini` |
| `Mission_02` to `Mission_12` | [[CChapterMission]] | `Missions\M02\m02.ini` to `Missions\M12\m12.ini` |
| `Mission_13` | `CMission13` | `Missions\M13\m13.ini` |
| `GenericMission` | [[CGenericMission]] | Second value of `Mission` |

For a new game, [[PlayerDB::CreateRestartFile]] writes `Restart.fl` from `NewPlayer.fl` and the initial world file. `NewPlayer.fl` contains this section:

```ini
[StoryInfo]
Mission = Mission_01a
MissionNum = 1
delta_worth = -1
```

[[CStory::OnSave]] writes `Mission` before `MissionNum`. It writes `GenericMission` without the path, so a save written in the game no longer names the custom script.

## Campaign progression after Act_ChangeState = SUCCEED

`Act_ChangeState = SUCCEED` sets the requested mission state ([[CActChangeState::Execute]]). After each message, [[CMissionScript::ApplyDesiredMissionState]] applies a changed state and, for `SUCCEED`, reports the accepted chapter of the mission to [[CStory::OnMissionEvent]], which destroys the mission controller and selects the next step.

| Completed mission | Next step |
|---|---|
| 01A | Starts `Mission_01b` immediately. |
| 01B, 02 to 05, 07, 08 | Sets the target to the current net worth plus the gain in `[Story] next_mission_worth`. [[CStory::AdvanceMission]] starts the next mission when the net worth reaches the target and the player has no other active mission. |
| 06, 09 to 12 | Starts the next numbered mission immediately. |
| 13 | Sets stage 42 (campaign complete) and recalculates the rank. |

[[CGenericMission]] sets no chapter, so `OnMissionEvent` receives chapter 0 when a `GenericMission` succeeds and starts nothing.

### Campaign order in Content.dll

The campaign order is code in `Content.dll`. A mission INI cannot add a chapter, because each chapter is defined in these places:

| Part of a chapter | Code |
|---|---|
| Controller name, such as `Mission_02`, and its create function | `FACTORIES` in [[src/Game/Content/Core/Content.cpp]] |
| Loaded and accepted stage, title and save description string IDs, mission INI path | `STORY_CHAPTER_ROWS` in [[src/Game/Content/Missions/StoryMissions.cpp]] for [[CChapterMission]] (missions 02 to 12). Missions 01A, 01B and 13 have their own classes. |
| Stage values | [[StoryChapter]]. The stage names in [[src/Game/Content/Core/ContentStageNames.cpp]] are the values of `rank` in news items, of the stage range of bar rumours and of `rank_diff` in `[RankDiffDB]`. |
| Next stage and next mission, and whether that mission waits for the net worth gain | `CAMPAIGN` in [[src/Game/Content/Missions/Story.cpp]]. [[CStory::OnMissionEvent]] handles missions 01A and 13. |
| Net worth gain | `STORY_WORTH_CHAPTERS` in [[src/Game/Content/Missions/Story.cpp]] assigns the 13 values of `[Story] next_mission_worth` to stages. |
| Rank increase when a stage is set | [[CContentPlayerState::SetMissionNumber]] |

The chain ends at Mission 13: after it `OnMissionEvent` sets stage 42, `STORY_CHAPTER_COMPLETE`, and starts no controller. Other code treats stage 42 as the end of the story:

- [[CStory::HandleMessage]] does not call `AdvanceMission` at stage 42.
- [[CContentPlayerState::RecalculateRank]] sets the money needed for the next rank only at stage 42.
- [[BaseNpcRumor::GetWeight]] gives weight 64 to a rumour whose stage range starts after stage 0 and ends before stage 42.
- A news item without `rank` covers stages 0 to 42 ([[NewsItem]]).

## Trigger loading, activation and firing

[[CMissionScript::LoadMission]] passes each `[Trigger]` section to [[CMissionScript::LoadTriggerSection]], which reads keys until `nickname` and passes the remaining keys to [[Trigger::Load]]. Keys before `nickname` have no effect. A second section with the same nickname is left out, and the log has a warning with the file, the line and the nickname.

| Key in `[Trigger]` | Effect in `Trigger::Load` |
|---|---|
| `Cnd_<name>` | Creates the condition and sets the messages it listens for. A trigger has one condition: a second `Cnd_` line replaces the first and logs a warning. |
| `Act_<name>` | Appends the action. Actions run in file order. |
| `InitState = ACTIVE`, `INACTIVE` or `COMPLETE` | Initial state, `INACTIVE` by default. With `ACTIVE`, `MISSION_START` activates the trigger. |
| `repeatable = true` | The trigger becomes active again after it fires. |
| `system` | Read and ignored. The trigger is not restricted to a system. |

`CND_FACTORY` and `ACT_FACTORY` in [[src/Game/Content/Missions/MissionScript.cpp]] map these names to classes. A new action needs a class with `Parse` and `Execute` in `MissionAct.cpp` and a row in `ACT_FACTORY`. A new condition needs a class with `Parse` and `Matches` in `MissionCnd.cpp` and a row in `CND_FACTORY`, which lists the messages that the condition receives. `Matches` has to read the parameters as the type of these messages.

When a section has no `Cnd_` line, `LoadTriggerSection` logs an error and leaves the trigger out of the mission, so `Act_ActTrig` with its nickname does nothing.

[[CMissionScript::ActivateTrigger]] returns if the trigger is already on the active list. Otherwise it sets the trigger `ACTIVE`, also from `INACTIVE` or `COMPLETE`, and tests the condition once without a message. `Cnd_True` and `Cnd_WatchTrigger` read no message data and can pass this test. `Cnd_DistVec` and `Cnd_DistShip` need the frame time of a `HEARTBEAT` and `Cnd_CommComplete` needs the finished line, so they fail it. `Cnd_Timer` passes it only with a duration of 0. A trigger that does not fire goes on the active list.

[[CMissionScript::DispatchTriggerEvent]] tests every active trigger that listens for the message. For a match, [[Trigger::Fire]] sets the trigger `COMPLETE`, runs its actions in file order and, with `repeatable = true`, sets it `ACTIVE` again. A trigger that stays `COMPLETE` leaves the active list.

`Act_ActTrig` queues the target trigger. `DispatchTriggerEvent` activates the queued triggers after it has tested every active trigger, so a trigger does not receive the message during which it was activated. The queue is ordered by trigger ID (the hash of the nickname), not by file order, so a script that needs a sequence chains the triggers. `Act_DeactTrig` sets an active trigger `INACTIVE`, removes it from the active list and removes it from the queue.

Two triggers that wait for different events can fire in either order. When both give an order to the same ship, the later one counts. To prevent an outdated order, the script has to deactivate its trigger with `Act_DeactTrig`.

> **Original bugs, fixed in the decomp:** [CB-295](../retail_bugs_fixed.md#cb-295), [CB-296](../retail_bugs_fixed.md#cb-296), [CB-297](../retail_bugs_fixed.md#cb-297), [CB-298](../retail_bugs_fixed.md#cb-298), [CB-299](../retail_bugs_fixed.md#cb-299), [CB-303](../retail_bugs_fixed.md#cb-303)
>
> - CB-295: In mission 3 the end of one line of Juni stops the convoy and the end of another sends it on. When the player destroys the pirates within about 20 s of their arrival, the convoy stops last and the mission never ends.
> - CB-296: In mission 2 the end of King's lines stops King. When Ashcroft's escorts die within about 10 s after the player reaches the convoy, King already has the order to follow Ashcroft, and the mission fails without him.
> - CB-297: In mission 9 the trigger of the battle at Tekagi's arch is active before the visit to the base of the Blood Dragons. Two patrols on the way are close enough to the arch to start the battle.
> - CB-298: In mission 6 the trigger that fails the mission after a second false start waits for the end of a line of Dexter. Another trigger activates it when this line has just ended, so it never fires, and the mission stands still.
> - CB-299: In mission 6 a false start deactivates only three of the five triggers of the countdown. Between 9 and 3 s before the start the countdown goes on, and the race begins.
> - CB-303: In mission 10 the player has 125 s to enter the jump hole to Sigma-13. The triggers of this limit are deactivated by `Cnd_SystemExit`, which fires on arrival, about 6 s after the player has entered the hole. When the time ends in between, the mission fails during the jump.

[[CorrectMissionTriggers]] adds [the missing actions](../ini/missions.md#corrections-of-the-story-missions) to these scripts after they are loaded. A script of a mod that lacks one of the expected lines stays as it is.

```mermaid
flowchart LR
  Init["InitState = ACTIVE<br/>activated by MISSION_START"] --> Active["ACTIVE<br/>on the active list"]
  Save["[TriggerSave] in the save"] -->|replaces InitState list| Active
  Active -->|Act_DeactTrig| Inactive["INACTIVE"]
  Active -->|Cnd_ matches| Fire["Trigger::Fire<br/>Act_ lines in file order"]
  Fire -->|repeatable = true| Active
  Fire -->|default| Done["COMPLETE"]
  Fire -->|Act_ActTrig| Queue["Queued until DispatchTriggerEvent<br/>has tested every active trigger"]
  Queue --> Active
  %% anchor Init -> CMissionScript::ActivateTrigger
  %% anchor Save -> CMissionScript::LoadMissionState
  %% anchor Fire -> Trigger::Fire
```

Only `DispatchTriggerEvent` empties the queue. In M01A, `MISSION_START` activates the two triggers with `InitState = ACTIVE`: `bse_play_2xe` waits for `Cnd_BaseEnter = Li01_01_Base` (Planet Manhattan), and `tr_initialize_init` fires at activation and queues `tr_fp7_cam`. `tr_fp7_cam` is activated at the next dispatched message and waits for `Cnd_SpaceEnter` to start the [Freeport 7 camera sequence](#/guide/thorn-scenes).

```ini
[Trigger]
nickname = tr_initialize_init
InitState = ACTIVE
Cnd_True = no_params
Act_ActTrig = tr_fp7_cam
```

## Trigger state in a save

In single player, [[CMissionScript::SaveMissionState]] writes the mission fields under `[MissionState]` and one `[TriggerSave]` section per active trigger with its ID and condition data. After `Act_Save = <trigger>`, the next save holds a single `[TriggerSave]` section for the named trigger.

At the first `trigger =` line, [[CMissionScript::LoadMissionState]] clears the active list, the list of `InitState = ACTIVE` triggers and the queue. Each saved trigger then goes on the list that `MISSION_START` activates. A changed `InitState` or nickname therefore has no effect when the save contains `[TriggerSave]` sections. Test such changes from a save without them, such as the save of the checkpoint example. [Saved games and character files](#/guide/saves-and-character-files?section=when-the-server-saves) lists when the game saves.

## Checkpoint mission with Cnd_Timer and Cnd_DistVec

`checkpoint.ini` has four triggers. `start` (`InitState = ACTIVE`, `Cnd_SpaceEnter`) disables random population and activates `spawn`. `spawn` creates King after a 3 s `Cnd_Timer` and activates `depart`.

```ini
[Trigger]
nickname = depart
Cnd_Timer = 4
Act_GiveObjList = King, outbound
Act_ActTrig = checkpoint

[Trigger]
nickname = checkpoint
Cnd_DistVec = inside, King, -32700, 150, -26700, 50
Act_GiveObjList = King, north
```

`depart` gives King the `outbound` order 4 s after he spawns and activates `checkpoint`. From then on, [[CCndDistVec::Matches]] compares King's distance from (-32700, 150, -26700) with 50 m on every server heartbeat. Both orders are `[ObjList]` sections of the mission INI.

```ini
[ObjList]
nickname = outbound
Avoidance = false
GotoVec = goto_no_cruise, -32630, 150, -26700, 20, false, 50

[ObjList]
nickname = north
Avoidance = false
GotoVec = goto_no_cruise, -32730, 150, -26810, 20, false, 50
```

King flies east along the X axis from X = -32900. The near edge of the sphere is at X = -32750, 120 m before the `outbound` destination at X = -32630, so King turns about 120 m before his waypoint. `Act_GiveObjList` replaces the order when the condition passes, and his [pilot AI](#/guide/npc-ai) then flies the turn.

:::media media/mission-scripting/checkpoint.mp4
caption: Cyan is King's track, the orange dot his current order and the yellow sphere the 50 m checkpoint. At about 6.9 s the outbound destination turns grey while King is still 120 m short of it.
alt: King flies east into the yellow sphere, then turns north. Captions name the spawn, depart and checkpoint triggers.
symbols: [CCndDistVec::Matches, CMissionScript::DispatchTriggerEvent]
recipe: tools/harnesses/fl_probe/scenarios/scene_mission_checkpoint.ini
:::

| Change | Effect |
|---|---|
| Radius in `Cnd_DistVec` from `50` to `100` | King turns 50 m earlier. `radius` of the sphere marker in `scene_mission_checkpoint.ini` must match for the recording. |
| `Cnd_Timer` in `depart` | King departs earlier or later. The checkpoint does not move. |
| `Cnd_DistShip = inside, King, <object label>, <radius>` in place of `Cnd_DistVec` | The checkpoint moves with the labelled object. |

### Loading a custom mission from a save

The sample files are in `tools/harnesses/fl_probe/scenarios/` in the repository.

1. Copy `mission/checkpoint.ini` to `DATA\MISSIONS\Custom\checkpoint.ini` in the game installation.
2. Copy `s302/s302_gotovec_save.fl` to the [single-player save folder](../ini/saves-and-initial-world.md) as `checkpoint.fl`. This plain-text save places the player near King's spawn position in New York. Replace its `[StoryInfo]` section with the block below.
3. Load the copy. King spawns after 3 s, flies east 4 s later and turns north at the checkpoint. The markers in the video are drawn by the probe and do not appear in the game.

```ini
[StoryInfo]
Mission = GenericMission, Missions\Custom\checkpoint.ini
MissionNum = 1
delta_worth = -1
```

For another [mission INI](../ini/missions.md), change the path and use a save whose starting location matches the script. Keep the edited save for repeated tests, because [[CStory::OnSave]] drops the path.

## Ship labels and patrol orders

`d_order` in M01A fires when the last Order fighter is destroyed. It spawns a patrol and activates the trade lane triggers. Selected lines:

```ini
[Trigger]
nickname = d_order
system = Li01
Cnd_Destroyed = lbl_order, -1, ALL_IGNORE_LANDING
Act_SpawnShip = csvX
Act_SpawnShip = csvY
Act_GiveObjList = csvY, ol_patrol_path
Act_ActTrig = dst_P1_TL1_early
Act_ActTrig = com_0380
```

The Order fighters share `label = lbl_order`. With count `-1`, [[CCndDestroyed::Matches]] passes when the destroyed object is the last object with that label. With a positive count, it passes at that number of destroyed objects: `d_mostorderites` uses `3`. A fighter added with `label = lbl_order` must also be destroyed before `d_order` fires.

The patrol leader `csvY` is defined by these sections:

| Entry | Content |
| --- | --- |
| `[MsnShip] csvY` | Spawn position and `NPC = repair2`. |
| `[NPC] repair2` | Affiliation and `npc_ship_arch = MSN01a_Repair_Ship`. |
| `[NPCShipArch] MSN01a_Repair_Ship` | `ge_repair` hull and `TRANSPORT` state graph, in `M01A/npcships.ini`, the file that the `npc_ship_file` key of `m01a.ini` names. |
| `[ObjList] ol_patrol_path` | `Delay = 1`, a new formation with `csvX`, then `GotoVec` and `GotoSpline` orders. |

Spawn both ships before assigning the patrol. The route is in the [NPC orders](#/guide/npc-ai) of `ol_patrol_path`. The player's destination is the `[NNObjective]`.

> **Original bug, fixed in the decomp:** [GA-231](../retail_bugs_fixed.md#ga-231)
>
> A line `Act_MarkObj` that names a station, gate or jump hole marks nothing while certain other ships of the mission are in space. This affects ten lines of the story missions. In mission 8 of the decomp, the jump hole to Chugoku is in the list of important contacts after the transport is captured.

## Ring distance and King's dialogue

`d_order` activates two independent triggers. `dst_P1_TL1_early` waits for the player within 2,000 m of `Li01_Trade_Lane_Ring_146`. `com_0380` waits for the end of King's line `DX_M01_0380_KING`, which `tm_kingmusings` sends. When the player reaches the ring, `com_0380` is `ACTIVE` while the line has not finished and `COMPLETE` after it has. `dst_P1_TL1_early` sets the objective `mlog_stop` and queues two watchers of `com_0380`. The viewer below takes the player's distance and the state of `com_0380` and shows which watcher fires. Each setting is one heartbeat with `dst_P1_TL1_early` active. The distance test is strict, so at exactly 2,000 m the trigger still waits. The "Trigger definitions" part of the viewer contains the three `[Trigger]` sections from M01A.

```mission-branch
[Trigger]
nickname = dst_P1_TL1_early
system = Li01
Cnd_DistShip = inside, Player, Li01_Trade_Lane_Ring_146, 2000
Act_SetNNObj = mlog_stop
Act_ActTrig = wt_chk0380_on
Act_ActTrig = wt_chk0380_off

[Trigger]
nickname = wt_chk0380_on
system = Li01
Cnd_WatchTrigger = com_0380, ON
Act_DeactTrig = wt_chk0380_off
Act_DeactTrig = tm_morebackstory
Act_DeactTrig = com_0380
Act_DeactTrig = com_0390
Act_ActTrig = com_waitfor0380_p1early
; outcome = Wait for line 0380 to finish, then continue to the lane without line 0390.

[Trigger]
nickname = wt_chk0380_off
system = Li01
Cnd_WatchTrigger = com_0380, OFF
Act_DeactTrig = wt_chk0380_on
; outcome = Leave the existing dialogue sequence alone. If line 0380 finished, King can still send line 0390.
```

[[CCndWatchTrigger::Matches]] passes `ON` for `ACTIVE` and `OFF` for `INACTIVE` and `COMPLETE`, so a test that a trigger has fired uses `COMPLETE`. `Cnd_WatchTrigger` reads no message data, so a watcher whose state matches fires at its activation. Each watcher deactivates the other, because `wt_chk0380_on` sets `com_0380` `INACTIVE`, which would make `wt_chk0380_off` pass.

:::excerpt CCndWatchTrigger::Matches
from: if \(m_WantedState == ID_STATE_ON
to: return state == TRIGGER_STATE_INACTIVE
caption: ON matches ACTIVE. OFF matches INACTIVE and COMPLETE.
:::

On the early path, `com_waitfor0380_p1early` waits for the end of the same line with `Cnd_CommComplete`, and King does not send line 0390. On the regular path, `com_0380` activates `tm_morebackstory`, which sends line 0390 after one second, and `com_0390` waits for its end. Both paths activate `dst_P1_TL_arriv` and `dst_kingteach1`. [[CCndCommComplete::Matches]] compares the last text ID of the finished line, so a replacement for line 0380 requires changes to `Act_SendComm` in `tm_kingmusings` and to both `Cnd_CommComplete` lines.

> **Original bug, fixed in the decomp:** [CB-290](../retail_bugs_fixed.md#cb-290)
>
> `Act_StartDialog` removes the waiting lines of its speakers from the dialog before it. In the original game, a trigger with `Cnd_CommComplete` for a removed line never fires. In the decomp, the removed line counts as finished when its turn comes.

## Objective marker and approach radius

```ini
[NNObjective]
nickname = mlog_stop
state = HIDDEN
type = rep_inst, Li01, 21835, 24835, -30552, 263, -26859, Li01_Trade_Lane_Ring_146
```

[[CActSetNNObj::Execute]] clears the navigation path, hides all objectives and shows `mlog_stop`. [[CNNObjectiveRepInst::Parse]] reads the marker position and the target label as separate values. [[CCndDistShip::Matches]] measures the distance between the two objects and fails while they are in different systems. Moving the marker position therefore leaves the 2,000 m radius of `dst_P1_TL1_early` centred on ring 146.

| Change | Effect |
|---|---|
| Fourth `Cnd_DistShip` value of `dst_P1_TL1_early` from `2000` to `3000` | The objective appears at 3,000 m. `dst_P1_TL_arriv` still waits for 2,000 m. |
| Moving the encounter to another object | Also requires the escort's check `dst_king_TL1_early`, the `outside` checks of King's reminders (`dst_kingteach1` and the following) and the target of `Act_NagDistLeaving` in `dst_P1_TL_arriv`. |

## Trigger debugging

| Symptom | Cause |
|---|---|
| A distance trigger does not fire. | No `Act_ActTrig` has activated it, or an `Act_DeactTrig` with its nickname has run. In M01A, `dst_king_TL1_early` and `com_0390` both deactivate `dst_P1_TL1_early`. `Cnd_DistShip` also fails while the two objects are in different systems. |
| A trigger never runs and the log has an error for its section. | The section has no `Cnd_` line, so the trigger is not loaded. |
| Previous objectives disappear. | [[CActSetNNObj::Execute]] hides all objectives before it shows the named one. |
| A new or renamed `InitState = ACTIVE` trigger does not run after loading. | The save has `[TriggerSave]` sections, which replace the `InitState` list ([saved trigger state](#/guide/mission-scripting?section=trigger-state-in-a-save)). |
