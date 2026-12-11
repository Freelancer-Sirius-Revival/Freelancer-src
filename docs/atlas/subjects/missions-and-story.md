---
title: Missions and the story script
summary: The story's chapters, the scripted missions of Content.dll with their triggers, conditions and actions, objectives and mission saves.
icon: mission
order: 7
guides: [dormant-features]
---
The story is a chain of mission controllers in Content.dll. Each story mission is a [[CMissionScript]] that reads its mission ini: ships, solars, objective lists, dialogs and triggers. A trigger waits for controller messages from the server, tests its condition and runs its actions; one action ends the mission and the story starts the next chapter.

## Start here
- [[CMissionScript]]: a script mission: its triggers, timers, mission state and the messages it handles.
- [[Trigger::Load]]: how one `[Trigger]` section becomes a condition and a list of actions.
- [[CMissionScript::DispatchTriggerEvent]]: the loop that tests the active triggers against a message.
- [[CMissionObject]]: the base of mission controllers: players, ships, solars and loot of the mission.
- [[CMissionObject::SpawnMissionShipGroup]]: how a mission's ship group becomes NPC ships.
- [[CStory]]: the story controller that starts and saves the chapters.
- [[CActSpawnShip]]: one of the actions, spawning a mission ship.
- [[CCndBaseEnter]]: one of the conditions, matching a base being entered.

## Where it lives
- Content: the mission and story code in `src/Game/Content/Missions`.
- Server: the controller messages ([[Server::IServerImpl::BaseEnter]] is one source) and the `pub::` exports the actions call.
- Freelancer: the mission briefing, objectives in the NeuroNet and the story star.

## Data files
- DATA/MISSIONS/M01A/m01a.ini [Trigger] [MsnShip] [ObjList] [NPC] [Dialog] [NNObjective]: the script of the first story mission.
- DATA/MISSIONS/specific_npc.ini [NPC]: named characters of the story.
- DATA/MISSIONS/news.ini [NewsItem]: news items that the story unlocks.
