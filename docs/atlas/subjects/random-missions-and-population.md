---
title: Random missions and population
summary: The traffic and fights that fill each system: zone encounters, space population, the NPC ships Content creates, and the random missions of the mission boards.
icon: fleet
order: 8
guides: [system-anatomy]
---
Content.dll keeps a [[CSystemInfo]] for every system with its zones, paths, lanes and space objects. Zones with encounters spawn formations of NPC ships through [[EncounterParameters::Spawn]]; space population keeps traffic near the players. The mission boards of the bases offer random missions that [[CRandomMissionGenerator]] builds from a tree of vignette nodes and that run as destroy missions.

## Start here
- [[CSystemInfo]]: the runtime information of one system: zones, patrol paths, lanes, solars, players and space objects.
- [[EncounterParameters::Spawn]]: spawns one encounter's formation in a zone, in space or out of a dock.
- [[CSystemInfo::CreateNpcShip]]: Content's creation of one NPC ship.
- [[CContentNpcShip]]: Content's record of an NPC ship: pilot, cargo, reputation and creation kind.
- [[ZonePopulation::ParseValue]]: reads the encounter keys of a zone.
- [[CRandomMissionGenerator]]: the generator of random mission offers: vignette tree, difficulty and money.
- [[CRmVignetteNode]]: one node of the vignette tree in `vignetteparams.ini`.
- [[CDestroyMission]]: the controller a random mission runs as.

## Where it lives
- Content: encounters in `src/Game/Content/Encounters`, population and dock launches in `src/Game/Content/SpaceSupport`, random missions in `src/Game/Content/RandomMissions`, NPCs in `src/Game/Content/NPCs`.
- Server: `pub::SpaceObj::Create` and the star system that creates the ships.
- Common: the zones of the universe ([[src/Game/Common/Universe/Zone.cpp]]).

## Data files
- DATA/UNIVERSE/SYSTEMS/LI01/li01.ini [zone] [EncounterParameters]: the zones of a system and the encounters they may spawn.
- DATA/MISSIONS/ENCOUNTERS/area_assault.ini [EncounterFormation] [Creation]: one encounter: formations, factions and how they appear.
- DATA/MISSIONS/npcships.ini [NPCShipArch]: the NPC ship types encounters choose from.
- DATA/MISSIONS/faction_prop.ini [FactionProps]: per-faction properties: formations, NPC ship types, scans and voices.
- DATA/RANDOMMISSIONS/vignetteparams.ini [DecisionNode] [DataNode] [DocumentationNode]: the vignette tree of random missions.
- DATA/RANDOMMISSIONS/diff2money.ini [Diff2Money]: the reward for each difficulty.
