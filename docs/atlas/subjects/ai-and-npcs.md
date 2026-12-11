---
title: AI and NPC behaviour
summary: The behavior manager every ship has, the behaviors it switches between, targeting, fire control, steering and the pilot personalities that tune them.
icon: ai
order: 6
---
Every ship has an [[IBehaviorManager]]: it holds the current directive, picks one of about twenty behaviors and ticks it. Behaviors such as goto, dock, buzz or evade derive from [[CBehavior]]; the manager's [[SystemManager]] holds the targeting, gun groups, thrust and formation state they share. The same code flies NPCs on the server and the player's maneuvers on the client; pilot personalities and state graphs set the numbers.

## Start here
- [[IBehaviorManager]]: the per-ship owner of behaviors, the directive and the notification queue.
- [[CBehavior]]: the base of the behaviors, with the helpers that ask the thrust model.
- [[CGotoBehavior]]: flying to a point or an object, the behavior most others use.
- [[CDockBehavior]]: docking and trade-lane entry.
- [[SystemManager]]: the shared state behind the manager: targets, gun groups, thrust, formation.
- [[CTargetManager]]: picks the attack target from the candidates.
- [[PathfindManager]]: the path and obstacle state of a ship.
- [[pub::StateGraph::LoadFromFile]]: loads the state graphs that weigh the behaviors against each other.

## Where it lives
- Common: the whole AI in `src/Game/Common/AI`, the behaviors in `src/Game/Common/AI/Behaviors`.
- Server: the `pub::AI` exports that scripts and Content use to give ships directives and personalities.
- Content: the NPC ships, their pilots and the guides that drive patrols in `src/Game/Content/Guides`.
- freelancer: the player's behavior manager behind the maneuver bar.

## Data files
- DATA/MISSIONS/pilots_population.ini [Pilot] [GunBlock] [JobBlock] [EvadeDodgeBlock]: pilot personalities of the population.
- DATA/MISSIONS/pilots_story.ini [Pilot]: pilot personalities of the story ships.
- DATA/MISSIONS/npcships.ini [NPCShipArch]: NPC ship types: ship, loadout, level and pilot.
- DATA/MISSIONS/formations.ini [Formation]: formation positions.
- DATA/AI/state_graph.db: the behavior weights, a binary file.
