---
title: Missions and the story script
summary: Story chapters, mission triggers, conditions, actions, objectives and saves.
icon: mission
order: 7
guides: [mission-scripting, thorn-scenes, npc-ai, dormant-features, base-interiors-and-characters]
---
Content.dll runs the campaign through a series of mission controllers. For each chapter, [[CMissionScript]] reads ships, solars, objective lists, dialogue and triggers from a mission INI file. Each trigger checks its condition against incoming server messages. When the condition matches, the trigger runs its actions. An action can end the mission so the story controller can start the next chapter.

## Entry points
- [[CMissionScript]]: tracks triggers, timers and mission state and handles messages.
- [[Trigger::Load]]: creates the condition and the list of actions of one `[Trigger]` section.
- [[CMissionScript::DispatchTriggerEvent]]: the loop that tests the active triggers against a message.
- [[CMissionObject]]: base class for mission controllers, tracking players, ships, solars and loot.
- [[CMissionObject::SpawnMissionShipGroup]]: creates NPC ships from a mission group.
- [[CStory]]: the story controller that starts and saves the chapters.
- [[CActSpawnShip]]: spawns a mission ship.
- [[CCndBaseEnter]]: checks whether a player entered a base.

## Modules
- Content: the mission and story code in `src/Game/Content/Missions`.
- Server: the controller messages ([[Server::IServerImpl::BaseEnter]] is one source) and the `pub::` exports the actions call.
- Freelancer: the mission briefing, objectives in the NeuroNet and the story star.

## Data files
- DATA/MISSIONS/M01A/m01a.ini [Trigger] [MsnShip] [ObjList] [NPC] [Dialog] [NNObjective]: the script of the first story mission.
- DATA/MISSIONS/specific_npc.ini [NPC]: named characters of the story.
- DATA/MISSIONS/news.ini [NewsItem]: the news of the bases, with the story chapters in which each item is shown.
