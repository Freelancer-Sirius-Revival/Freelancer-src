---
title: Data files and archetypes
summary: freelancer.ini's data list, the ini reader for text and binary files, the archetype databases, name ids, loadouts and the universe.
icon: data
order: 15
guides: [startup-and-module-wiring]
---
Almost all game content is read from ini files below `DATA`, in text or binary (BINI) form. [[DataConfig::Startup]] walks the `[Data]` list of `freelancer.ini` and hands each file to its loader; the loaders read sections with [[INIReader]] and fill archetype databases keyed by name ids from [[CreateID]]. Client and server read the same files; the client adds a companion per archetype for models and sounds.

## Start here
- [[DataConfig::Startup]]: reads `[Data]` and calls the loaders in order.
- [[INIReader]]: reads text or binary ini files through one interface.
- [[CreateID]]: turns a nickname into the id everything is keyed by.
- [[Archetype::CRootArchetype]]: the base of all archetypes and the keys they share.
- [[Archetype::LoadEquipment]]: the loader of the equipment files, one archetype class per section name.
- [[Archetype::ArchDB::Insert]]: files an archetype under its nickname.
- [[Loadout::Load]]: reads the loadouts.
- [[Universe::Startup]]: reads the universe: systems, bases and their files.
- [[GetFileSysPath]]: resolves a data path against the data folder.

## Where it lives
- Common: the loaders in `src/Game/Common/Archetypes`, the reader in `src/Game/Common/INI`, ids in [[src/Game/Common/Core/FLIDMaker.cpp]], the universe in `src/Game/Common/Universe`.
- Freelancer: the client companions ([[src/Freelancer/Client/Common/CliArch.cpp]]) and the `[Data]` keys only the client reads.
- dacom: the DACOM ini parser of the engine DLLs.
- Server: the `pub::` lookups of ids and nicknames for scripts.

## Data files
- EXE/freelancer.ini [Data]: the list of data files and the loaders they go to.
- DATA/SHIPS/shiparch.ini [Ship]: ship archetypes.
- DATA/SOLAR/solararch.ini [Solar]: solar archetypes.
- DATA/SOLAR/asteroidarch.ini [Asteroid] [DynamicAsteroid]: asteroid archetypes.
- DATA/UNIVERSE/universe.ini [system] [Base]: systems and bases.
- DATA/constants.ini [Constants]: tuning constants.
