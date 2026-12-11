---
module: Content
subjects: [missions-and-story, random-missions-and-population, ai-and-npcs, sound-and-voice]
---
The game logic that Server.dll loads as a controller: the story missions and their scripts, random missions, space population and encounters, the NPC ships and pilots, dock queues, base characters and the radio chatter. Content reacts to the server's controller messages and acts through the `pub::` exports of Server.dll.

## Entry points
- [[CSystemInfo]]: Content's view of one system: zones, paths, lanes and space objects.
- [[CMissionScript]]: a scripted mission with its triggers.
- [[CContentNpcShip]]: an NPC ship and its pilot.
- [[EncounterParameters::Spawn]]: spawning an encounter in a zone.
- [[HandleDockRequest]]: the dock queues.
- [[CGcsConversationManager]]: the radio conversations of NPCs.
