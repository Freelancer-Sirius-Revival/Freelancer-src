---
title: Random missions and population
summary: Zone encounters, NPC traffic and job board offers.
icon: fleet
order: 8
guides: [system-anatomy, npc-population, random-mission-spawn-fixes]
---
Content.dll tracks zones, paths, lanes and objects in a [[CSystemInfo]] for each star system. It uses [[EncounterParameters::Spawn]] to create NPC formations in encounter zones near players. At bases, [[CRandomMissionGenerator]] follows a decision tree of mission templates (vignettes) to generate job offers. When a player accepts a job, [[CDestroyMission]] starts a [[CRmVignetteMachine]] for each part of the mission, which sets the waypoints and creates the ships and solars as the player approaches.

## Entry points
- [[CSystemInfo]]: tracks zones, patrol paths, lanes, solars, players and objects in one system.
- [[CSpacePop]]: fills the zones around each player with NPC ships.
- [[EncounterParameters::Spawn]]: spawns one encounter's formation in a zone, in space or out of a dock.
- [[PlaceSpawnFormation]]: finds the place where a formation appears.
- [[CSystemInfo::CreateNpcShip]]: creates the ship that fills a formation slot.
- [[CContentNpcShip]]: tracks an NPC ship's pilot, cargo, reputation and spawn type.
- [[ZonePopulation::ParseValue]]: reads the encounter keys of a zone.
- [[CRandomMissionLoader::CreateMission]]: creates a random mission for an offer, starting with its zone and enemy.
- [[CRandomMissionGenerator]]: selects a mission vignette, difficulty and reward.
- [[CRmVignetteNode]]: one node of the vignette tree in `vignetteparams.ini`.
- [[CDestroyMission]]: starts the mission state machines for the accepted offer.
- [[CRmVignetteMachine]]: runs one part of the mission, with its ships, objectives and conversations.

## Modules
- Content: encounters in `src/Game/Content/Encounters`, population and dock launches in `src/Game/Content/SpaceSupport`, random missions in `src/Game/Content/RandomMissions`, NPCs in `src/Game/Content/NPCs`.
- Server: `pub::SpaceObj::Create` and the star system that creates the ships.
- Common: the zones of the universe ([[src/Game/Common/Universe/Zone.cpp]]).

## Data files
- DATA/UNIVERSE/SYSTEMS/LI01/li01.ini [zone] [EncounterParameters]: the zones of a system and the encounters they may spawn.
- DATA/MISSIONS/ENCOUNTERS/area_assault.ini [EncounterFormation] [Creation]: formations, factions and spawn rules for one encounter.
- DATA/MISSIONS/npcships.ini [NPCShipArch]: the NPC ship types encounters choose from.
- DATA/MISSIONS/faction_prop.ini [FactionProps]: formations, NPC ship types, scans and voices for each faction.
- DATA/RANDOMMISSIONS/vignetteparams.ini [DecisionNode] [DataNode] [DocumentationNode]: the vignette tree of random missions.
- DATA/RANDOMMISSIONS/diff2money.ini [Diff2Money]: the reward for each difficulty.
