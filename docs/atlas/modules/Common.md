---
module: Common
subjects: [ships, equipment-and-weapons, physics-and-collision, data-files-and-archetypes, ai-and-npcs]
---
The shared game runtime that client and server both load. It holds the objects of space ([[CObject]] and its tree), the archetypes read from the data files, equipment, the AI behaviors, the physics on Ipion, the universe with its systems, bases and zones, reputation, and the ini reader. Code here runs the same on both sides, so a ship flies the same on the server and on the client.

## Entry points
- [[DataConfig::Startup]]: reads the data list of `freelancer.ini` and every loader behind it.
- [[CObject]]: the base of every object in space.
- [[CShip]]: the ship object.
- [[Archetype::CRootArchetype]]: the base of the archetypes.
- [[IBehaviorManager]]: the AI of a ship.
- [[CPhysicalSystem]]: the physics world of a system.
- [[INIReader]]: the reader of text and binary ini files.
