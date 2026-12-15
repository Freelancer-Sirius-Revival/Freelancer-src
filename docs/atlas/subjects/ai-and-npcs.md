---
title: AI and NPC behaviour
summary: AI behaviour selection, targeting, steering, fire control and pilot personalities.
icon: ai
order: 6
guides: [npc-ai, mission-scripting]
---
A ship can keep following a route or break away to attack. [[IBehaviorManager]] checks the order's priority and uses the ship's state graph to choose among eligible behaviours. Pilot settings control how the ship flies each manoeuvre. NPCs on the server and player manoeuvres on the client use the same behaviour classes.

## Entry points
- [[IBehaviorManager]]: tracks the current directive and behaviour for one ship.
- [[CBehavior]]: shares thrust calculations across flight behaviours.
- [[CGotoBehavior]]: flies to a point or object. Other behaviours can delegate navigation to it.
- [[CDockBehavior]]: docking and trade-lane entry.
- [[SystemManager]]: shared targeting, gun groups, thrust and formation state.
- [[CTargetManager]]: picks the attack target from the candidates.
- [[PathfindManager]]: tracks the route and obstacles for one ship.
- [[pub::StateGraph::LoadFromFile]]: reads transition weights from `state_graph.db`.

## Modules
- Common: order handling in `src/Game/Common/AI` and flight manoeuvres in `src/Game/Common/AI/Behaviors`.
- Server: the `pub::AI` exports that scripts and Content use to give ships directives and personalities.
- Content: the NPC ships, their pilots and the guides that drive patrols in `src/Game/Content/Guides`.
- Freelancer: issues player orders from the manoeuvre bar.

## Data files
- DATA/MISSIONS/pilots_population.ini [Pilot] [GunBlock] [JobBlock] [EvadeDodgeBlock]: pilots for ambient traffic.
- DATA/MISSIONS/pilots_story.ini [Pilot]: pilots for story missions.
- DATA/MISSIONS/npcships.ini [NPCShipArch]: ship, loadout, level, pilot and state graph for each NPC type.
- DATA/MISSIONS/formations.ini [Formation]: formation positions.
- DATA/AI/state_graph.db: transition weights by ship type and formation role. Solo ships use `LEADER`.
