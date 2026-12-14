---
title: Data files and archetypes
summary: INI parsing, archetype databases, nickname IDs, loadouts and universe data.
icon: data
order: 15
guides: [startup-and-module-wiring]
---
Freelancer stores most game data in text or binary (BINI) files under `DATA`. [[DataConfig::Startup]] calls the loaders listed in the `[Data]` section of `freelancer.ini`. Each loader reads sections through [[INIReader]] and indexes archetypes by the nickname IDs that [[CreateID]] generates. Both sides load the same files. The client adds a companion object for each archetype's models and sounds.

## Entry points
- [[DataConfig::Startup]]: reads `[Data]` and calls the loaders in order.
- [[INIReader]]: reads text or binary INI files through one interface.
- [[CreateID]]: converts a nickname to a numeric ID.
- [[Archetype::CRootArchetype]]: the base of all archetypes and the keys they share.
- [[Archetype::LoadEquipment]]: selects an equipment archetype class by section name.
- [[Archetype::ArchDB::Insert]]: indexes an archetype by nickname.
- [[Loadout::Load]]: reads the loadouts.
- [[Universe::Startup]]: loads systems, bases and their data files.
- [[GetFileSysPath]]: resolves a data path against the data folder.

## Modules
- Common: the loaders in `src/Game/Common/Archetypes`, the reader in `src/Game/Common/INI`, IDs in [[src/Game/Common/Core/FLIDMaker.cpp]], the universe in `src/Game/Common/Universe`.
- Freelancer: the client companions ([[src/Freelancer/Client/Common/CliArch.cpp]]) and the `[Data]` keys only the client reads.
- dacom: INI parser for the engine DLLs.
- Server: `pub::` functions for looking up IDs and nicknames in scripts.

## Data files
- EXE/freelancer.ini [Data]: data files and their loaders.
- DATA/SHIPS/shiparch.ini [Ship]: ship archetypes.
- DATA/SOLAR/solararch.ini [Solar]: solar archetypes.
- DATA/SOLAR/asteroidarch.ini [Asteroid] [DynamicAsteroid]: asteroid archetypes.
- DATA/UNIVERSE/universe.ini [system] [Base]: systems and bases.
- DATA/constants.ini [Constants]: tuning constants.
