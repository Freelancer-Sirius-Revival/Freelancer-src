// The locked gates of the players and of NPC traffic, with their part of the saved game. Player
// 0 stands for every player.
//
// Retail: Content.dll.

#pragma once

#include <cstdio>
#include <vector>

#include "Common/IDTypes.h"

class INIReader;

void RegisterContentGateLock(GameClientID playerID, unsigned int gateID);
// The gates locked for this player or for every player.
void CollectContentGateLocks(GameClientID playerID, std::vector<unsigned int>& outGates);
// Locked for this player or for every player.
bool IsContentGateLocked(GameClientID playerID, unsigned int gateID);
void RegisterContentNpcGateLock(unsigned int gateID);
bool IsContentNpcGateLocked(unsigned int gateID);
void RemoveContentNpcGateLock(unsigned int gateID);
// Player 0 removes all locks of the gate; gate 0 removes the player from every lock. In single
// player the lock for every player goes too.
void UnregisterContentGateLock(GameClientID playerID, unsigned int gateID);
// For an NPC ship only traffic of SpacePop, or a ship unknown in the gate's system, is locked
// out.
bool IsGateLockedForShip(unsigned int shipID, unsigned int gateID);
// [locked_gates] of a saved game.
void LoadContentGateLocks(INIReader* reader);
void SaveContentGateLocks(FILE* file);
