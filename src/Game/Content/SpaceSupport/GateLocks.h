// The locked gates of the players and of NPC traffic, with their part of the saved game. Player
// 0 stands for every player.
//
// Retail: Content.dll.

#pragma once

#include <cstdio>
#include <vector>

class INIReader;

void RegisterContentGateLock(unsigned int playerID, unsigned int gateID);
// The gates locked for this player or for every player.
void CollectContentGateLocks(unsigned int playerID, std::vector<unsigned int>& outGates);
// Locked for this player or for every player.
bool IsContentGateLocked(unsigned int const* playerID, unsigned int const* gateID);
void RegisterContentNpcGateLock(unsigned int const* gateID);
bool IsContentNpcGateLocked(unsigned int const* gateID);
void RemoveContentNpcGateLock(unsigned int const* gateID);
// Player 0 removes all locks of the gate; gate 0 removes the player from every lock. In single
// player the lock for every player goes too.
void UnregisterContentGateLock(unsigned int const* playerID, unsigned int const* gateID);
// For an NPC ship only traffic of SpacePop, or a ship unknown in the gate's system, is locked
// out.
bool IsGateLockedForShip(unsigned int shipID, unsigned int gateID);
// [locked_gates] of a saved game.
void LoadContentGateLocks(INIReader* reader);
void SaveContentGateLocks(FILE* file);
