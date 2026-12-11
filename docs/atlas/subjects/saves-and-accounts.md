---
title: Saves and accounts
summary: Player accounts, logging in, characters and their save files, autosaves, the story and mission state in a save, and the player record the server keeps.
icon: save
order: 16
---
The server keeps one [[PlayerData]] per connected client: account, selected character, ship, cargo, cash, reputation and visits. Characters are ini files in the account's folder; [[PlayerData::SaveGame]] and the autosave write them with [[CSaveGameWriter]], and the character select reads them back. The client holds its account as an MD5-hashed key ([[CPlayerAccount]]); the server's [[PlayerDB]] logs accounts in and out.

## Start here
- [[PlayerData]]: the record of one connected client on the server.
- [[PlayerDB]]: the player database: login, logout, character creation and deletion.
- [[PlayerDB::Login]]: refuses an account already logged in, else loads its data.
- [[PlayerData::SaveGame]]: saves a character, under a free name when none is given.
- [[PlayerData::AutoSave]]: the autosave.
- [[CSaveGameWriter]]: writes a character as ini sections and keys.
- [[PlayerData::LoadSaveRecord]]: parses a character file.
- [[CPlayerAccount]]: the client's account key.
- [[CMissionScript::SaveMissionState]]: how a running mission writes its state into the save.

## Where it lives
- Server: the player record, saves and accounts in [[src/Game/Server/PlayerData.cpp]], [[src/Game/Server/PlayerDB.cpp]], [[src/Game/Server/CharacterFile.cpp]] and [[src/Game/Server/SaveGame.cpp]].
- Common: [[CPlayerAccount]] and the reputation data a save carries.
- Freelancer: the load and save screens of the NeuroNet ([[src/Freelancer/Client/NeuroNet/NNLoadSave.cpp]]).
- Content: the story and mission state written into a save.

## Data files
- DATA/CHARACTERS/newcharacter.ini [Pilot] [Package] [Faction]: what a new character starts with.
- DATA/MISSIONS/mbases.ini [mBase]: the base characters and offers, stored with the player's visits.
