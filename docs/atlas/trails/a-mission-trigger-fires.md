---
title: A mission trigger fires
summary: A mission ini's [Trigger] sections become conditions and actions, MISSION_START arms the first ones, server events reach the script through the controller, and a matching condition runs its actions, which spawn ships, arm other triggers or end the mission.
icon: mission
subjects: [missions-and-story, random-missions-and-population]
---
Story missions and the generic scripted missions of Content.dll are lists of triggers. A trigger holds one `Cnd_` condition, the messages it listens for and a list of `Act_` actions; every condition and action class is in the [condition tree](#/tree/mission-conditions) and the [action tree](#/tree/mission-actions), the missions in the [mission object tree](#/tree/mission-objects). The steps follow a trigger from the mission ini to the actions it runs.

## The mission ini is read

A script mission reads its ini with [[CMissionScript::LoadMissionINI]]. [[CMissionScript::LoadMission]] lets the base class read ships, solars, formations and objectives, then reads the `[Trigger]`, `[NPC]` and `[Dialog]` sections.

:::excerpt CMissionScript::LoadMission
from: CMissionObject::LoadMission\(reader\);
to: continue;
:::

## A trigger section becomes a trigger

[[CMissionScript::LoadTriggerSection]] turns the nickname into an id, reads the rest with [[Trigger::Load]] and files the trigger in the trigger map. A trigger without a condition is left out; one whose `InitState` is `ACTIVE` is remembered for the start.

:::excerpt CMissionScript::LoadTriggerSection
from: triggerID = CreateID\(nickname\);
to: m_InitiallyActive.insert
:::

## Keys name condition and action classes

[[Trigger::Load]] looks each key up in two tables. A `Cnd_` key creates the condition, lets it parse its arguments and adds the messages the condition listens for; an `Act_` key adds an action.

:::excerpt Trigger::Load
from: for \(int index = 0; index < \(int\)\(sizeof\(g_CndFactory\)
to: break;
:::

## The condition table names the messages

Each entry of the condition table pairs a key with its class and the controller messages it reacts to. Distance and zone conditions listen to `HEARTBEAT` and test the positions on every beat.

:::excerpt g_CndFactory
from: Cnd_BaseEnter
to: Cnd_DistVec"
:::

## MISSION_START arms the first triggers

On `MISSION_START` the script activates the triggers marked `ACTIVE`. [[CMissionScript::ActivateTrigger]] probes the condition once at once; a condition already true runs its actions, and any other trigger joins the active list.

:::excerpt CMissionScript::ActivateTrigger
from: Trigger& trigger = found->second;
to: m_ActiveTriggers.push_back\(found\);
:::

## Server events reach the script

The server sends its events to Content's controllers through `Server_ControllerDispatch`. The mission is a controller: [[CMissionObject::HandleMessage]] calls [[CMissionScript::HandleMissionMessage]], which handles some messages itself and passes the others to the triggers.

:::excerpt CMissionScript::HandleMissionMessage
from: case Message::CARGO_SCANNED:
to: DispatchTriggerEvent\(&eventID, messageParms\);
:::

## Docking at a base is one such event

`BASE_ENTER`, which [[Server::IServerImpl::BaseEnter]] dispatches when a player enters a base, goes through [[CMissionScript::OnBaseEnter]]: it starts the base scenes of the mission and then dispatches the event to the triggers.

:::excerpt CMissionScript::OnBaseEnter
from: if \(m_NeedsObjectiveRenumber != 0\)
to: DispatchTriggerEvent\(&eventID, baseEnter\);
:::

## The active triggers test their conditions

[[CMissionScript::DispatchTriggerEvent]] walks the active triggers. A trigger that listens for the message asks its condition; when the condition matches, the trigger completes and runs every action in order. A repeatable trigger re-arms; a completed one leaves the list.

:::excerpt CMissionScript::DispatchTriggerEvent
from: bool listens = false;
to: activeIt = m_ActiveTriggers.erase\(activeIt\);
:::

## A condition compares the message

Most conditions compare an id of the message with the one they parsed. `Cnd_BaseEnter` matches the entered base, or any base when its argument was not an id.

:::excerpt CCndBaseEnter::Matches
:::

## Actions spawn the mission's ships

`Act_SpawnShip` finds the mission ship group by name, restores the hit points, applies the objective list, position and name the action gives and spawns the group through [[CMissionObject::SpawnMissionShipGroup]].

:::excerpt CActSpawnShip::Execute
:::

## Actions arm the next triggers

`Act_ActTrig` does not activate its trigger at once: [[CActActTrig::Execute]] adds it to the pending activations, which [[CMissionScript::DispatchTriggerEvent]] drains after the walk, so a chain of triggers never changes the list it is walking.

:::excerpt CActActTrig::Execute
:::

## An action ends the mission

`Act_ChangeState` sets the desired state of the mission. After the message, [[CMissionScript::ApplyDesiredMissionState]] runs the failure or the success: the mission message on the player's screen, the removal of the mission's objects and, for a story mission, the next chapter of the story.

:::excerpt CMissionScript::ApplyDesiredMissionState
:::
