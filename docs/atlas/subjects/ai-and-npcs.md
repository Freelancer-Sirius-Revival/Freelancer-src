---
title: AI and NPC behaviour
summary: AI behaviour selection, targeting, steering, fire control and pilot personalities.
icon: ai
order: 6
guides: [npc-ai, mission-scripting]
---
Each ship's [[IBehaviorManager]] tracks its current directive and updates one of about twenty behaviors per tick. Goto, dock, buzz and evade all derive from [[CBehavior]]. They share targeting, gun groups, thrust and formation state through [[SystemManager]]. Pilot personalities set parameters and state graphs weight the choices. The same code controls NPCs on the server and player maneuvers on the client.

## Entry points
- [[IBehaviorManager]]: manages behaviors, directives and notifications for one ship.
- [[CBehavior]]: base class for behaviors, with helpers for querying the thrust model.
- [[CGotoBehavior]]: flies to a point or object. Most behaviors use it.
- [[CDockBehavior]]: docking and trade-lane entry.
- [[SystemManager]]: shared targeting, gun groups, thrust and formation state.
- [[CTargetManager]]: picks the attack target from the candidates.
- [[PathfindManager]]: the path and obstacle state of a ship.
- [[pub::StateGraph::LoadFromFile]]: loads the state graphs that weigh the behaviors against each other.

## Modules
- Common: AI in `src/Game/Common/AI`, the behaviors in `src/Game/Common/AI/Behaviors`.
- Server: the `pub::AI` exports that scripts and Content use to give ships directives and personalities.
- Content: the NPC ships, their pilots and the guides that drive patrols in `src/Game/Content/Guides`.
- Freelancer: the player's behavior manager behind the maneuver bar.

## Data files
- DATA/MISSIONS/pilots_population.ini [Pilot] [GunBlock] [JobBlock] [EvadeDodgeBlock]: pilots for ambient traffic.
- DATA/MISSIONS/pilots_story.ini [Pilot]: pilots for story missions.
- DATA/MISSIONS/npcships.ini [NPCShipArch]: ship, loadout, level and pilot for each NPC type.
- DATA/MISSIONS/formations.ini [Formation]: formation positions.
- DATA/AI/state_graph.db: text tables of behaviour weights for leaders and escorts.
