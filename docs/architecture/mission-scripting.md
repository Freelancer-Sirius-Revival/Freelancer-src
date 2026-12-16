---
title: Mission triggers, objectives and dialogue
summary: Run a custom mission from a test save, follow King's orders and dialogue in M01A, and trace how the campaign starts the next chapter.
cover: media/mission-scripting/cover.svg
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
---

You can run a custom single-player mission by pointing a test save at an INI file. Adding it to the campaign also requires changes to `Content.dll`, which chooses the next chapter. Custom scripts and campaign missions use the same triggers. Each active `[Trigger]` watches one `Cnd_` condition and runs its `Act_` actions in order when the condition matches.

## Sample mission with a checkpoint

:::media media/mission-scripting/checkpoint.mp4
caption: Cyan traces King's flight. The orange dot marks his current order. At about 6.9 s the first destination turns grey, even though King is still 120 m short of it.
alt: King flies east into the yellow sphere, then turns north. Captions identify the spawn, timer and distance triggers.
symbols: [CCndDistVec::Matches, CMissionScript::DispatchTriggerEvent]
recipe: tools/harnesses/fl_probe/scenarios/scene_mission_checkpoint.ini
:::

On space entry, the first trigger starts a three-second timer. When it expires, `spawn` creates King and activates `depart`. These two triggers control the rest of the flight.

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

Four seconds later, King receives the `outbound` order. The mission starts checking his distance from the checkpoint on each server heartbeat ([[CCndDistVec::Matches]]). Both orders come from `[ObjList]` sections in the mission INI.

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

**King turns about 120 m before his waypoint.** He flies east along the X axis. The near edge of the checkpoint is at X = -32750, 50 m before its centre and 120 m before the `outbound` destination at -32630. The two samples either side of the order change put him 53 m and 48 m from the centre. Entering the sphere replaces his order immediately. His [pilot AI](#/guide/npc-ai) still has to fly the turn.

To move the turn 50 m earlier, change the radius in `Cnd_DistVec` from `50` to `100`. Update `radius` in `scene_mission_checkpoint.ini` to keep the yellow overlay aligned. Changing `Cnd_Timer` delays or advances departure without moving the checkpoint. For a moving checkpoint, use `Cnd_DistShip` with a second object label in place of the coordinates.

### Run the checkpoint mission from a save

The sample files are in `tools/harnesses/fl_probe/scenarios/` in the repository.

1. Copy `mission/checkpoint.ini` to `DATA\MISSIONS\Custom\checkpoint.ini` in your game installation.
2. Copy `s302/s302_gotovec_save.fl` to your [single-player save folder](../ini/saves-and-initial-world.md) as `checkpoint.fl`. This plain-text save places you near King in New York. Replace its `[StoryInfo]` section with the block below.
3. Load the copy. King spawns after three seconds, flies east four seconds later and turns north at the checkpoint. The coloured markers in the video come from the probe.

```ini
[StoryInfo]
Mission = GenericMission, Missions\Custom\checkpoint.ini
MissionNum = 1
delta_worth = -1
```

[[CGenericMission]] reads the path after the comma relative to `DATA`. To test your own [mission INI](../ini/missions.md), change that path and use a starting location that matches the script. Keep the edited save for repeat tests. [[CStory::OnSave]] writes `GenericMission` without the path, so a new in-game save loses the reference to your script.

## Mission start and trigger activation

In single player, `[Initial SP DLLs]` in `freelancer.ini` loads `StoryLauncher`. At login, [[CStoryLauncher::HandleMessage]] creates the player's [[CStory]] controller. For a new game, [[PlayerDB::CreateRestartFile]] copies the starting `[StoryInfo]` section from `NewPlayer.fl` into `Restart.fl`.

```ini
[StoryInfo]
Mission = Mission_01a
MissionNum = 1
delta_worth = -1
```

**Keep `Mission` before `MissionNum`.** [[CStory::OnLoad]] reads the keys in order. `Mission` creates the controller that loads the script. When the reader reaches `MissionNum`, it sends that controller `PLAYER_LOAD` to restore saved state, then `MISSION_START` to activate triggers. `delta_worth = -1` disables the wait for a net worth target.

`MissionNum` identifies a [campaign stage](../../src/include/Content/Content.h#L47). For example, Mission 2 uses stage 7 when loaded and stage 8 once accepted. Changing the number alone won't load a different script.

On a fresh start, `DATA/MISSIONS/M01A/m01a.ini` activates two triggers marked `InitState = ACTIVE`. `bse_play_2xe` waits for the player to enter Manhattan. `tr_initialize_init` immediately activates `tr_fp7_cam`, which waits for `Cnd_SpaceEnter` before starting the [Freeport 7 camera sequence](#/guide/thorn-scenes).

```ini
[Trigger]
nickname = tr_initialize_init
InitState = ACTIVE
Cnd_True = no_params
Act_ActTrig = tr_fp7_cam
```

Put `nickname` first. [[CMissionScript::LoadTriggerSection]] passes the remaining keys to [[Trigger::Load]]. A trigger needs one `Cnd_` line. Without one, the loader skips the trigger. A second condition replaces the first. To require two events in sequence, have the first trigger activate a second one.

[[CMissionScript::ActivateTrigger]] tests the condition immediately. `Cnd_True` passes even without an event. A distance check needs a server heartbeat, so it waits on the active list. [[CMissionScript::DispatchTriggerEvent]] checks waiting triggers when a matching event arrives. Whether the condition passes at activation or later, [[Trigger::Fire]] runs the actions in file order. `Act_ActTrig` queues another trigger for activation after the current pass. If two actions queue separate triggers, their IDs determine activation order. To guarantee a sequence, chain them.

```mermaid
flowchart LR
  Init["InitState = ACTIVE<br/>(or Act_ActTrig)"] --> Active["ACTIVE<br/>Polls 1 Cnd_ condition"]
  Save["Save loaded<br/>[TriggerSave]"] -->|replaces InitState| Active
  Active -->|Act_DeactTrig| Inactive["INACTIVE"]
  Active -->|Cnd_ matches| Fire["DispatchTriggerEvent<br/>Run Act_ lines in file order"]
  Fire -->|repeatable = true| Active
  Fire -->|default one-shot| Done["COMPLETE"]
  Fire -->|Act_ActTrig| Queue["Queued for next pass"]
  Queue --> Active
  %% anchor Init -> CMissionScript::ActivateTrigger
  %% anchor Save -> CMissionScript::LoadMissionState
  %% anchor Fire -> Trigger::Fire
```

## Ship labels and patrol orders

Once the last Order fighter is gone, `d_order` starts a patrol and enables the trade lane checks. These are selected lines from that trigger.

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

The Order fighters share `label = lbl_order`. The count `-1` makes [[CCndDestroyed::Matches]] wait for the last member of that group. A separate trigger, `d_mostorderites`, uses `3` to react after three losses. If you add another fighter with that label, the patrol waits for it too.

For the patrol leader, follow these names through the mission files.

| Entry | Purpose |
| --- | --- |
| `[MsnShip] csvY` | Sets the spawn position and selects `NPC = repair2`. |
| `[NPC] repair2` | Supplies the affiliation and `npc_ship_arch = MSN01a_Repair_Ship`. |
| `[NPCShipArch] MSN01a_Repair_Ship` | Selects the `ge_repair` hull and `TRANSPORT` state graph in `M01A/npcships.ini`. The mission's `npc_ship_file` key points to this file. |
| `[ObjList] ol_patrol_path` | After a one-second delay, forms up with `csvX` and follows `GotoVec` and `GotoSpline` orders. |

Spawn both ships before assigning the patrol. To change the route, edit the [NPC orders](#/guide/npc-ai) in `ol_patrol_path`. To change the player's destination, edit the `[NNObjective]` instead.

## Ring distance and King's dialogue

`d_order` enables two independent checks. `dst_P1_TL1_early` tracks distance to the ring. `com_0380` waits for the end of King's line `DX_M01_0380_KING`, sent by `tm_kingmusings`. An active trigger can be waiting **before** the line starts.

Move the slider across 2,000 m. Exactly 2,000 m still leaves the trigger waiting. Below that distance, switch `com_0380` from `ACTIVE` to `COMPLETE` to compare arrival before and after the line ends. Each setting tests one heartbeat with the distance trigger armed. Expand **Trigger definitions** for the three sections from M01A.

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

[[CCndWatchTrigger::Matches]] treats `ACTIVE` as `ON`. Both `COMPLETE` and `INACTIVE` count as `OFF`. To require proof that a trigger fired, test `COMPLETE` explicitly. Each watcher disables its counterpart so the change to `com_0380` cannot make both branches run.

:::excerpt CCndWatchTrigger::Matches
from: if \(m_WantedState == ID_STATE_ON
to: return state == TRIGGER_STATE_INACTIVE
caption: ON and OFF tests in Content.dll
:::

On the early path, `com_waitfor0380_p1early` takes over the same `Cnd_CommComplete` check. On the regular path, `com_0380` starts `tm_morebackstory`, which waits one second and sends line 0390. Both paths eventually activate `dst_P1_TL_arriv` and `dst_kingteach1`. If you replace line 0380, update `Act_SendComm` and **both** completion checks. [[CCndCommComplete::Matches]] compares the last text ID of the finished communication.

## Objective marker and approach radius

```ini
[NNObjective]
nickname = mlog_stop
state = HIDDEN
type = rep_inst, Li01, 21835, 24835, -30552, 263, -26859, Li01_Trade_Lane_Ring_146
```

`Act_SetNNObj = mlog_stop` clears the current navigation path, hides the previous objectives and shows this one. [[CNNObjectiveRepInst::Parse]] reads the marker coordinates and target label separately. [[CCndDistShip::Matches]] measures between the actual objects in the same system. Moving the marker coordinates alone leaves the trigger radius centred on ring 146.

To show the marker earlier, change only the fourth `Cnd_DistShip` argument in `dst_P1_TL1_early` from `2000` to `3000`. At 2,500 m the early check now passes, but `dst_P1_TL_arriv` still waits for the player to get closer than 2,000 m. To move the whole encounter, also review the escort's distance check, the `outside` checks in King's reminders and the target of `Act_NagDistLeaving`.

## Campaign progression and new chapters

When a trigger runs `Act_ChangeState = SUCCEED`, [[CMissionScript::ApplyDesiredMissionState]] reports the accepted chapter to [[CStory::OnMissionEvent]]. The next step depends on which chapter ended.

| Completed | Next step |
|---|---|
| 01A | Start 01B immediately. |
| 01B, 02–05, 07 or 08 | Wait for the configured [net worth gain](../ini/decomp_extended.md#story). [[CStory::AdvanceMission]] also checks that no other mission is active. |
| 06 or 09–12 | Start the next numbered mission immediately. |
| 13 | Mark the campaign complete and recalculate rank. |

### Adding Mission 14

`GenericMission` can run `m14.ini` in isolation, but it has no campaign transition. To start it after Mission 13, reuse [[CChapterMission]], the controller shared by missions 02–12.

1. Register `Mission_14` in [[src/Game/Content/Core/Content.cpp]]. In [[src/Game/Content/Missions/StoryMissions.cpp]], supply its INI path, loaded and accepted stages, title and save description IDs.
2. Extend the stage table in [[src/Game/Content/Core/ContentStageNames.cpp]] and its count in [[src/Game/Content/Core/ContentStageNames.h]]. Stage 42 already means campaign complete in existing saves. Preserve that meaning and check any code that treats it as the highest stage, including rumour availability. Review rank changes in [[CContentPlayerState::SetMissionNumber]].
3. Change the Mission 13 success case to start `Mission_14` and move campaign completion to Mission 14. Test from a save before Mission 13 ends. A completed save has already passed that transition.

## Trigger debugging and saved games

- **No distance response.** Check the activating `Act_ActTrig` and search for `Act_DeactTrig` with the same nickname. In M01A, `dst_king_TL1_early` and `com_0390` can each cancel the early check. The trigger's `system` key does not enforce a system filter.
- **Previous objectives disappear.** [[CActSetNNObj::Execute]] hides all objectives before showing the requested one. Check the nickname against its `[NNObjective]` section.
- **A new starting trigger never runs after loading.** [[CMissionScript::SaveMissionState]] writes active trigger IDs and condition data to `[TriggerSave]`. [[CMissionScript::LoadMissionState]] replaces the initial trigger list when it reads the first saved trigger. Test changes to nicknames or `InitState` from a save before mission start.

The [mission trigger execution trail](#/trail/a-mission-trigger-fires) follows server messages through the controller. The [condition](#/tree/mission-conditions) and [action](#/tree/mission-actions) trees link to individual parsers.
