// The locked gates of the players and of NPC traffic, with their part of the saved game.
//
// Retail: Content.dll.

#include "GateLocks.h"

#include "Core/ContentInternal.h"
#include "Core/IDLists.h"
#include "Core/ContentPlayerState.h"
#include "NPCs/ContentNpcShip.h"
#include "Universe/SystemInfo.h"
#include "Common/INIReader.h"
#include "Common/DecompExtended.h"
#include "Server/Pub.h"

#include <algorithm>
#include <cstdio>
#include <vector>

// Types and helpers local to this file.
namespace
{
    struct GateLock
    {
        WorldObjectID GateID;
        std::vector<GameClientID> PlayerIDs;
    };

    std::vector<GateLock> s_ContentGateLocks;

    GameClientID const EVERY_PLAYER = NO_CLIENT_ID;

    std::vector<GateLock>::iterator FindGateLock(WorldObjectID gateID)
    {
        return std::find_if(s_ContentGateLocks.begin(), s_ContentGateLocks.end(),
                            [gateID](GateLock const& lock) { return lock.GateID == gateID; });
    }

    // Else only the locks for every player count.
    bool s_PlayerGateLocks = true;

    const DecompExtended::Key GATE_KEYS[] = {
        DecompExtended::Bool("Gates", "player_gate_locks", &s_PlayerGateLocks, true,
                           DecompExtended::SIDE_SERVER,
                           "A gate locked for one player (by a mission or the player's saved "
                           "game) refuses that player's ship; false lets the ship through (gates "
                           "locked for every player stay locked)."),
    };

    DecompExtended::Registration s_GateKeysRegistration(GATE_KEYS);
} // namespace

// Retail: 0x06f6d400
void RegisterContentGateLock(GameClientID playerID, WorldObjectID gateID)
{
    std::vector<GateLock>::iterator const lock = FindGateLock(gateID);
    if (lock != s_ContentGateLocks.end())
        AppendUnique(&lock->PlayerIDs, playerID);
    else
        s_ContentGateLocks.push_back({gateID, {playerID}});
}

// Adds each gate only once.
// Retail: 0x06f6d2b0
void CollectContentGateLocks(GameClientID playerID, std::vector<WorldObjectID>& outGates)
{
    for (GateLock const& gate : s_ContentGateLocks)
    {
        if (Contains(gate.PlayerIDs, playerID) || Contains(gate.PlayerIDs, EVERY_PLAYER))
            AppendUnique(&outGates, gate.GateID);
    }
}

// Retail: 0x06f6ce90
bool IsContentGateLocked(GameClientID playerID, WorldObjectID gateID)
{
    std::vector<GateLock>::iterator const lock = FindGateLock(gateID);
    if (lock == s_ContentGateLocks.end())
        return false;
    return Contains(lock->PlayerIDs, EVERY_PLAYER) || Contains(lock->PlayerIDs, playerID);
}

// The gates that are locked for NPC traffic.
// Variables local to this file.
namespace
{
    std::vector<WorldObjectID> s_ContentNpcGateLocks;
} // namespace

// Retail: 0x06f6d1c0
void RegisterContentNpcGateLock(WorldObjectID gateID)
{
    AppendUnique(&s_ContentNpcGateLocks, gateID);
}

// Retail: 0x06f6d280
bool IsContentNpcGateLocked(WorldObjectID gateID)
{
    return Contains(s_ContentNpcGateLocks, gateID);
}

// Retail: 0x06f6d220
void RemoveContentNpcGateLock(WorldObjectID gateID)
{
    RemoveFirst(&s_ContentNpcGateLocks, gateID);
}

// Helpers local to this file.
namespace
{
    // In single player the lock for every player goes too. True when the lock has no players
    // left.
    bool DropPlayerFromLock(GateLock* lock, GameClientID playerID)
    {
        RemoveFirst(&lock->PlayerIDs, playerID);
        if (pub::SinglePlayer())
            RemoveFirst(&lock->PlayerIDs, EVERY_PLAYER);
        return lock->PlayerIDs.empty();
    }
} // namespace

// Retail: 0x06f6d5d0
void UnregisterContentGateLock(GameClientID playerID, WorldObjectID gateID)
{
    constexpr WorldObjectID EVERY_GATE = NO_OBJECT_ID;

    if (gateID == EVERY_GATE && playerID != EVERY_PLAYER)
    {
        std::vector<GateLock>::iterator it = s_ContentGateLocks.begin();
        while (it != s_ContentGateLocks.end())
        {
            if (DropPlayerFromLock(&*it, playerID))
                it = s_ContentGateLocks.erase(it);
            else
                ++it;
        }
        return;
    }

    std::vector<GateLock>::iterator const lock = FindGateLock(gateID);
    if (lock == s_ContentGateLocks.end())
        return;
    // For EVERY_PLAYER the locks of the single players go too.
    if (playerID == EVERY_PLAYER || DropPlayerFromLock(&*lock, playerID))
        s_ContentGateLocks.erase(lock);
}

// Retail: 0x06f6cf20
bool IsGateLockedForShip(WorldObjectID shipID, WorldObjectID gateID)
{
    if (shipID == NO_OBJECT_ID)
        return false;

    CContentPlayerState const* player = FindContentPlayerStateByShip(shipID);
    if (player != nullptr)
    {
        GameClientID const playerID = s_PlayerGateLocks ? player->GetPlayerID() : EVERY_PLAYER;
        return IsContentGateLocked(playerID, gateID);
    }

    StarSystemID systemID = NO_SYSTEM_ID;
    pub::SpaceObj::GetSystem(gateID, systemID);
    if (!IsSetID(systemID))
        return false;
    CSystemInfo* system = FindSystemInfo(systemID);
    if (system == nullptr)
        return false;
    // A player's ship has a player state, so this one is an NPC ship.
    CContentShipBase* ship = system->FindShip(shipID);
    if (ship != nullptr && !static_cast<CContentNpcShip*>(ship)->IsSpacePopShip())
        return false;
    return Contains(s_ContentNpcGateLocks, gateID);
}

// The loaded locks are for every player.
// Retail: 0x06f67cd0
void LoadContentGateLocks(INIReader* reader)
{
    while (reader->ReadHeader())
    {
        if (!reader->IsHeader("locked_gates"))
            continue;
        while (reader->ReadValue())
        {
            if (reader->IsValue("locked_gate"))
            {
                WorldObjectID gateID = (WorldObjectID)reader->GetValueInt(0);
                RegisterContentGateLock(EVERY_PLAYER, gateID);
            }
            else if (reader->IsValue("npc_locked_gate"))
            {
                RegisterContentNpcGateLock((WorldObjectID)reader->GetValueInt(0));
            }
        }
    }
}

// Locks of a single player are not saved.
// Retail: 0x06f67bc0
void SaveContentGateLocks(FILE* file)
{
    std::vector<WorldObjectID> gates;
    CollectContentGateLocks(EVERY_PLAYER, gates);
    if (!s_ContentNpcGateLocks.empty() || !gates.empty())
        fprintf(file, "[%s]\n", "locked_gates");
    for (WorldObjectID gate : s_ContentNpcGateLocks)
    {
        fprintf(file, "%s = %u\n", "npc_locked_gate", (unsigned int)gate);
    }
    for (WorldObjectID gate : gates)
        fprintf(file, "%s = %u\n", "locked_gate", (unsigned int)gate);
}
