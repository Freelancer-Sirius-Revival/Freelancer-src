---
module: Common
subjects: [ships, equipment-and-weapons, physics-and-collision, data-files-and-archetypes, ai-and-npcs]
---
Common.dll contains the simulation code that the client and the server both run. It defines space objects ([[CObject]] and its subclasses), equipment, AI behaviours and Ipion physics. Its INI reader loads archetypes, systems, bases, zones and reputation data.

## Entry points
- [[DataConfig::Startup]]: reads the data file list in `freelancer.ini` and calls the corresponding loaders.
- [[CObject]]: base class for all objects in space.
- [[CShip]]: ship simulation.
- [[Archetype::CRootArchetype]]: base class for all archetypes.
- [[IBehaviorManager]]: selects and runs the AI behaviour of one ship.
- [[CPhysicalSystem]]: physics simulation for one star system.
- [[INIReader]]: parses text and binary INI files.
