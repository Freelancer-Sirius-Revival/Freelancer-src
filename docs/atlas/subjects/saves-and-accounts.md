---
title: Saves and accounts
summary: Accounts, login, character records, autosaves and mission state.
icon: save
order: 16
guides: [saves-and-character-files, server-connection-lifecycle]
---
After login, [[PlayerDB]] loads the account's character list. Selecting a character restores the ship, cargo, credits, reputation and visits into [[PlayerData]]. The server writes these values as INI sections in the account folder. An autosave writes `AutoSave.fl` in single player and the selected character's file in multiplayer.

## Entry points
- [[PlayerData]]: holds the live state of one connected player.
- [[PlayerDB]]: manages login, logout, character creation and deletion.
- [[PlayerDB::Login]]: rejects duplicate logins and loads the account on success.
- [[PlayerData::SaveGame]]: saves a character and chooses an unused file name if necessary.
- [[PlayerData::AutoSave]]: checks base restrictions and pending skips in single player, or updates a valid character in multiplayer.
- [[CSaveGameWriter]]: writes character data as INI sections and keys.
- [[PlayerData::ReadCharacterFile]]: parses a character file.
- [[CPlayerAccount]]: stores the account name and signature as MD5 hashes on the client.
- [[CMissionScript::SaveMissionState]]: records mission progress in the save.

## Modules
- Server: the player record, saves and accounts in [[src/Game/Server/PlayerData.cpp]], [[src/Game/Server/PlayerDB.cpp]], [[src/Game/Server/CharacterFile.cpp]] and [[src/Game/Server/SaveGame.cpp]].
- Common: [[CPlayerAccount]] and the reputation data stored in a save.
- Freelancer: the load and save screens of the NeuroNet ([[src/Freelancer/Client/NeuroNet/NNLoadSave.cpp]]).
- Content: the story and mission state written into a save.

## Data files
- DATA/CHARACTERS/newcharacter.ini [Pilot] [Package] [Faction]: what a new character starts with.
- DATA/UNIVERSE/universe.ini [Base]: `autosave_forbidden` prevents single-player autosaves at a base.
