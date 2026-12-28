// The locked gates of the players and of NPC traffic, with their part of the saved game. Player
// 0 stands for every player.
//
// Retail: Content.dll.

#pragma once

#include <cstdio>
#include <vector>

#include "Common/IDTypes.h"

class INIReader;

// A lock for every player.
constexpr GameClientID EVERY_PLAYER = NO_CLIENT_ID;

void RegisterContentGateLock(GameClientID playerID, WorldObjectID gateID);
// The gates locked for this player or for every player.
void CollectContentGateLocks(GameClientID playerID, std::vector<WorldObjectID>& outGates);
// Locked for this player or for every player.
bool IsContentGateLocked(GameClientID playerID, WorldObjectID gateID);
void RegisterContentNpcGateLock(WorldObjectID gateID);
bool IsContentNpcGateLocked(WorldObjectID gateID);
void RemoveContentNpcGateLock(WorldObjectID gateID);
// Player 0 removes all locks of the gate; gate 0 removes the player from every lock. In single
// player the lock for every player goes too.
void UnregisterContentGateLock(GameClientID playerID, WorldObjectID gateID);
// For an NPC ship only traffic of SpacePop, or a ship unknown in the gate's system, is locked
// out.
bool IsGateLockedForShip(WorldObjectID shipID, WorldObjectID gateID);
// [locked_gates] of a saved game.
void LoadContentGateLocks(INIReader* reader);
void SaveContentGateLocks(FILE* file);
