---
module: Content
subjects: [missions-and-story, random-missions-and-population, ai-and-npcs, sound-and-voice]
---
Server.dll sends game events to Content.dll, which manages scripted and random missions, encounters, NPC ships and pilots, docking queues, base characters and radio chatter. Content.dll calls the server through its `pub::` exports.

## Entry points
- [[CSystemInfo]]: zones, paths, lanes and objects in one star system.
- [[CMissionScript]]: a scripted mission with its triggers.
- [[CContentNpcShip]]: an NPC ship and its pilot.
- [[EncounterParameters::Spawn]]: spawning an encounter in a zone.
- [[HandleDockRequest]]: processes docking requests.
- [[CGcsConversationManager]]: NPC radio conversations.
