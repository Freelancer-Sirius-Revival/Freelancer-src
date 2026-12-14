---
title: Saves and accounts
summary: Accounts, login, character records, autosaves and mission state.
icon: save
order: 16
---
The server keeps a [[PlayerData]] record for each client, including account, character, ship, cargo, credits, reputation and visits. [[PlayerData::SaveGame]] and autosave use [[CSaveGameWriter]] to write character INI files in the account folder. Character selection reads them back. The client stores an MD5 hash of the account key in [[CPlayerAccount]]. On the server, [[PlayerDB]] handles login and logout.

## Entry points
- [[PlayerData]]: the record of one connected client on the server.
- [[PlayerDB]]: manages login, logout, character creation and deletion.
- [[PlayerDB::Login]]: rejects duplicate logins and loads the account on success.
- [[PlayerData::SaveGame]]: saves a character and chooses an unused filename if necessary.
- [[PlayerData::AutoSave]]: saves the current character automatically.
- [[CSaveGameWriter]]: writes character data as INI sections and keys.
- [[PlayerData::LoadSaveRecord]]: parses a character file.
- [[CPlayerAccount]]: the client's account key.
- [[CMissionScript::SaveMissionState]]: how a running mission writes its state into the save.

## Modules
- Server: the player record, saves and accounts in [[src/Game/Server/PlayerData.cpp]], [[src/Game/Server/PlayerDB.cpp]], [[src/Game/Server/CharacterFile.cpp]] and [[src/Game/Server/SaveGame.cpp]].
- Common: [[CPlayerAccount]] and the reputation data a save carries.
- Freelancer: the load and save screens of the NeuroNet ([[src/Freelancer/Client/NeuroNet/NNLoadSave.cpp]]).
- Content: the story and mission state written into a save.

## Data files
- DATA/CHARACTERS/newcharacter.ini [Pilot] [Package] [Faction]: what a new character starts with.
- DATA/MISSIONS/mbases.ini [mBase]: the base characters and offers, stored with the player's visits.
