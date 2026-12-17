---
title: Mission trigger execution
summary: MISSION_START activates the initial triggers. Matching server events run their actions.
icon: mission
subjects: [missions-and-story, random-missions-and-population]
---
Content.dll runs story and generic scripted missions as lists of triggers. Each trigger watches specific messages, checks one `Cnd_` condition and runs a list of `Act_` actions. See the class hierarchies for [conditions](#/tree/mission-conditions), [actions](#/tree/mission-actions) and [missions](#/tree/mission-objects).

## Mission INI parsing

[[CMissionScript::LoadMissionINI]] opens the mission INI. [[CMissionScript::LoadMission]] delegates ships, solars, formations and objectives to the base class, then reads the `[Trigger]`, `[NPC]` and `[Dialog]` sections.

:::excerpt CMissionScript::LoadMission
from: CMissionObject::LoadMission\(reader\);
to: continue;
:::

## Trigger creation

[[CMissionScript::LoadTriggerSection]] converts the nickname to an ID, calls [[Trigger::Load]] and stores the result in the trigger map. It skips triggers without a condition and records those with `InitState = ACTIVE` for startup.

:::excerpt CMissionScript::LoadTriggerSection
from: triggerID = CreateID\(nickname\);
to: m_InitiallyActive.insert
:::

## Condition and action class lookup

[[Trigger::Load]] looks up keys in two tables. Each `Act_` key appends an action. A `Cnd_` key replaces the current condition and registers its message types. If a trigger contains two conditions, only the last one is tested.

:::excerpt Trigger::Load
from: for \(int index = 0; index < \(int\)\(sizeof\(CND_FACTORY\)
to: break;
:::

## Condition message types

Each entry of the condition table pairs a key with its class and the controller messages it reacts to. Distance and zone conditions listen to `HEARTBEAT` and test the positions on every beat.

:::excerpt CND_FACTORY
from: Cnd_BaseEnter
to: Cnd_DistVec"
:::

## Initial trigger activation

On `MISSION_START`, [[CMissionScript::ActivateTrigger]] checks each trigger marked `ACTIVE`. If its condition already holds, the actions run immediately. The active list keeps triggers waiting for an event and repeatable triggers that just fired.

:::excerpt CMissionScript::ActivateTrigger
from: Trigger& trigger = found->second;
to: m_ActiveTriggers.push_back\(found\);
:::

## Server event dispatch

The server sends events to Content.dll through `Server_ControllerDispatch`. For missions, [[CMissionObject::HandleMessage]] calls [[CMissionScript::HandleMissionMessage]], which handles some messages directly and forwards others to the triggers.

:::excerpt CMissionScript::HandleMissionMessage
from: case Message::CARGO_SCANNED:
to: DispatchTriggerEvent\(messageID, messageParms\);
:::

## Base docking event

When a player enters a base, [[Server::IServerImpl::BaseEnter]] sends `BASE_ENTER`. [[CMissionScript::OnBaseEnter]] starts any mission scenes at that base and forwards the event to the triggers.

:::excerpt CMissionScript::OnBaseEnter
from: if \(m_NeedsObjectiveRenumber != 0\)
to: DispatchTriggerEvent\(Message::BASE_ENTER, baseEnter\);
:::

## Active trigger evaluation

[[CMissionScript::DispatchTriggerEvent]] checks each active trigger that listens for this message. When the condition matches, [[Trigger::Fire]] runs the actions in order and rearms repeatable triggers. The dispatcher removes completed triggers from the list.

:::excerpt CMissionScript::DispatchTriggerEvent
from: while \(active != m_ActiveTriggers.end\(\)\)
to: active = m_ActiveTriggers.erase\(active\);
:::

## Message matching

Most conditions compare an ID in the message with the ID from the script. `Cnd_BaseEnter` matches a specific base, or any base if the argument was not an ID.

:::excerpt CCndBaseEnter::Matches
:::

## Mission ship spawning

`Act_SpawnShip` looks up a mission ship group by name, restores its hit points and applies the specified objective list, position and name. [[CMissionObject::SpawnMissionShipGroup]] then creates the ships.

:::excerpt CActSpawnShip::Execute
:::

## Next trigger activation

For `Act_ActTrig`, [[CActActTrig::Execute]] queues the next trigger. [[CMissionScript::DispatchTriggerEvent]] processes the queue after checking all active triggers, so the active list does not change during the iteration.

:::excerpt CActActTrig::Execute
:::

## Mission completion

`Act_ChangeState` requests a new mission state. After processing the message, [[CMissionScript::ApplyDesiredMissionState]] displays success or failure, removes mission objects and reports a success to the story controller.

:::excerpt CMissionScript::ApplyDesiredMissionState
:::
