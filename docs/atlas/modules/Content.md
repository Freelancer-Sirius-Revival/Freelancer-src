---
module: Content
subjects: [missions-and-story, random-missions-and-population, ai-and-npcs, sound-and-voice]
---
Content.dll runs scripted and random missions, encounters, NPC ships and pilots, docking queues, base characters and radio chatter. It receives game events from Server.dll and calls the server through the `pub::` exports of Server.dll.

## Entry points
- [[CSystemInfo]]: zones, paths, lanes and objects in one star system.
- [[CMissionScript]]: a scripted mission with its triggers.
- [[CContentNpcShip]]: an NPC ship and its pilot.
- [[EncounterParameters::Spawn]]: spawning an encounter in a zone.
- [[HandleDockRequest]]: selects a terminal for a docking request and queues the ship when the terminal is busy.
- [[CGcsConversationManager]]: NPC radio conversations.
