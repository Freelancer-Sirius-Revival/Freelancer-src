# Story mission triggers and campaign progression

One trigger engine runs the campaign missions (`Mission_01a` through `Mission_13`, scripts `DATA\MISSIONS\M01A\m01a.ini` through `M13\m13.ini`) and `GenericMission`. This page documents the mission controller, the parsing of `[Trigger]` sections and the chapter numbers that advance the campaign.

See [Content.dll](content.md) for the engine's translation units (TU21 and TU38). The [condition](../ini/missions-conditions.md) and [action](../ini/missions-actions.md) references list the arguments for each opcode.

The [mission loader](../../src/Game/Content/Missions/MissionScript.cpp) registers [conditions](../../src/Game/Content/Missions/MissionCnd.cpp) and [actions](../../src/Game/Content/Missions/MissionAct.cpp). [MissionNag.cpp](../../src/Game/Content/Missions/MissionNag.cpp) handles reminders.

## Mission controller

`CMissionScript` inherits the `IDLL` controller interface through `CMissionObject`. Its 31 slots include the following handlers.

- Slot 0 receives a controller message. If the completion flags are set, it calls `pub::Controller::Destroy`.
- Slot 1 is the destructor.
- Slots 2–6 look up and create mission objects by label or id.
- Slot 18 binds the player.
- Slot 21 is the mission message dispatcher (heartbeat, save `4`, load `5`, `0x1000` for the activation of the initial triggers, player events).
- Slot 25 parses the INI. Slot 26 parses the `State` token.
- Slots 23 and 24 are the success and failure messages (`pub::Player::DisplayMissionMessage`).
- Slot 28 broadcasts `0x100F` (`NpcSystemEnterMessage`) to the triggers.
- Slot 30 tracks the mission state and calls back into `Story`.

`Mission_01a` and `Mission_01b` override the message handler in slot 21. Campaign missions load a chapter-specific INI relative to `pub::GetDataPath`. `GenericMission` receives its path in `CreateParms`.

Random missions share the base controller and object maps. `CDestroyMission` uses a group of state machines to run an accepted offer. Scripted `[Trigger]` sections apply only to story and generic missions.

## INI parsing

The loader reads each mission INI twice.

1. [CMissionObject::LoadMission](../../src/Game/Content/Missions/MissionObjectLoad.cpp) reads the mission title, offer, reward and `npc_ship_file` from `[Mission]`. It also loads ships, solars, loot, formations, encounters, orders, objectives and dialogue.
2. `CMissionScript::LoadMission` reads `[Trigger]` and `[NPC]` sections. It revisits `[Dialog]` to collect speaker costumes for lines addressed to `Player`.

Loading a save (message 5) also reads `[MissionState]` (`rtc`, `ambi_scene`), `[TriggerSave]`, `[NNObjective]` and `[BStoryMissionDone]`.

### `[Trigger]` section

```
[Trigger]
nickname = general_triggers
InitState = ACTIVE
system   = Li01
Cnd_True = no_params
Act_ActTrig = king_dies
Act_NagDistLeaving = std, escort, escort, 21970, 4000, NAG_IN_COMBAT

[Trigger]
nickname = king_dies
system   = Li01
Cnd_Destroyed = escort, 1, EXPLODE
Act_ChangeState = FAIL, 21960
```

At mission start (`0x1000`), `general_triggers` fires immediately because `Cnd_True` already holds. `Act_ActTrig` queues `king_dies` for activation. The second trigger waits for one object labelled `escort` to explode and then requests mission failure.

- **Loading.** `CreateID` indexes triggers by nickname. Key names ignore case. Unknown keys and `system` have no effect. A trigger needs one `Cnd_*` condition. If several appear, the loader keeps the last. Actions run in file order.
- **Activation.** `InitState` defaults to `INACTIVE`. Only `ACTIVE` triggers start with the mission. `Act_ActTrig` takes a nickname and queues activation until the current event pass finishes. For a delay, use `Cnd_Timer` in the target trigger. `Act_DeactTrig` disables a trigger.
- **Dispatch.** A condition subscribes to specific message IDs. If `Matches` succeeds, the trigger enters `COMPLETE` before running the actions, so a nested event cannot fire it twice. A `repeatable` trigger rearms after the last action. `Cnd_WatchTrigger` observes another trigger's state.
- The `State` value of `Act_ChangeState` is the token `FAIL`, `SUCCEED` or `NO_STATE` (the numbers 0, 1 and 2; anything else is `-1`). It sets the desired state of the mission (`MissionState`, written to saves as `MissionStateNum`). Slot 30 shows the success or failure message according to the value, and reports the completion code to `Story`.
- There are 44 `Cnd_*` and 85 `Act_*` opcodes. Each is a separate class (`Missions/MissionCnd.*`, `Missions/MissionAct.*`, `Missions/MissionNag.*`) with string parsing (`Parse`) and execution.

## Chapter numbers

`MissionNum` is a `Story` field (0...42). The mission constructor writes two numbers: the current number, and the "completion code" that `Story` receives on success.

| Mission | Number | Code | Mission | Number | Code |
|---|---:|---:|---|---:|---:|
| `Mission_01a` | 1 | 2 | `Mission_07` | 22 | 23 |
| `Mission_01b` | 4 | 4 | `Mission_08` | 25 | 26 |
| `Mission_02` | 7 | 8 | `Mission_09` | 28 | 29 |
| `Mission_03` | 10 | 11 | `Mission_10` | 31 | 32 |
| `Mission_04` | 13 | 14 | `Mission_11` | 34 | 35 |
| `Mission_05` | 16 | 17 | `Mission_12` | 37 | 38 |
| `Mission_06` | 19 | 20 | `Mission_13` | 40 | 41 |

`Story` uses the completion code to advance the campaign.

- Code 2 (`01a`): chapters 3 and 4, and an immediate launch of `Mission_01b`.
- Code 4 (`01b`): chapter 5, which waits for the required net worth.
- Codes 8, 11, 14, 17 and 26: the next number (9, 12, 15, 18 and 27), waiting for the required net worth.
- Codes 20, 29, 32, 35 and 38: the next chapter and an immediate launch of `Mission_07`, `10`, `11`, `12` and `13`.
- Code 23: chapter 24 (wait).
- Code 41: chapter 42 (the campaign is over).

After missions 1 to 5, 7 and 8, `Story` adds the corresponding `[Story] next_mission_worth` value to the player's net worth. The save records that total as [`delta_worth`](../ini/missions-saves.md). For example, finishing mission 5 with 40,000 credits in cash and assets and the default gain of 16,000 sets a target of 56,000.

`Story` checks the target when the player's worth changes or a mission ends. With a configured gain of zero, the next mission can start on completion or reload without a trade or loot pickup. An active mission still has to end first.
