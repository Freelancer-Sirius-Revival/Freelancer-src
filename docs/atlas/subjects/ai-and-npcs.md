---
title: AI and NPC behaviour
summary: AI behaviour selection, targeting, steering, fire control and pilot personalities.
icon: ai
order: 6
guides: [npc-ai, mission-scripting]
---
[[IBehaviorManager]] chooses the behaviour of a ship, such as following a route or breaking away to attack, from the order's priority and the ship's state graph. Pilot settings control how the ship flies each manoeuvre. NPCs on the server and player manoeuvres on the client use the same behaviour classes.

## Entry points
- [[IBehaviorManager]]: tracks the current directive and behaviour for one ship.
- [[CBehavior]]: shares thrust calculations across flight behaviours.
- [[CGotoBehavior]]: flies to a point or object. Other behaviours can delegate navigation to it.
- [[CDockBehavior]]: docking and trade lane entry.
- [[SystemManager]]: shared targeting, gun groups, thrust and formation state.
- [[TargetManager]]: picks the attack target from the candidates.
- [[PathfindManager]]: steers one ship around obstacles and keeps it in its assigned zone.
- [[pub::StateGraph::LoadFromFile]]: reads transition weights from `state_graph.db`.

## Modules
- Common: order handling in `src/Game/Common/AI` and flight manoeuvres in `src/Game/Common/AI/Behaviors`.
- Server: the `pub::AI` exports that scripts and Content use to give ships directives and personalities.
- Content: the NPC ships, their pilots and the guides in `src/Game/Content/Guides`, which issue `[ObjList]` directives for the long-running behaviour of an NPC ship.
- Freelancer: issues player orders from the manoeuvre bar.

## Data files
- DATA/MISSIONS/pilots_population.ini [Pilot] [GunBlock] [JobBlock] [EvadeDodgeBlock]: pilots for ambient traffic.
- DATA/MISSIONS/pilots_story.ini [Pilot]: pilots for story missions.
- DATA/MISSIONS/npcships.ini [NPCShipArch]: ship, loadout, level, pilot and state graph for each NPC type.
- DATA/MISSIONS/formations.ini [Formation]: formation positions.
- DATA/AI/state_graph.db: transition weights by ship type and formation role. Solo ships use `LEADER`.
