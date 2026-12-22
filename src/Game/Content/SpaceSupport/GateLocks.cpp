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

#include <cstdio>
#include <vector>

// Types and helpers local to this file.
namespace
{
    struct GateLock
    {
        unsigned int GateID;
        std::vector<unsigned int> PlayerIDs;
    };

    std::vector<GateLock> s_ContentGateLocks;

    unsigned int const EVERY_PLAYER = 0;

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
void RegisterContentGateLock(unsigned int playerID, unsigned int gateID)
{
    for (int gateIndex = 0; gateIndex < (int)s_ContentGateLocks.size(); ++gateIndex)
    {
        GateLock& gate = s_ContentGateLocks[gateIndex];
        if (gate.GateID != gateID)
            continue;

        if (!Contains(gate.PlayerIDs, playerID))
            gate.PlayerIDs.push_back(playerID);
        return;
    }

    std::vector<unsigned int> players;
    players.push_back(playerID);
    GateLock gate = { gateID, players };
    s_ContentGateLocks.push_back(gate);
}

// Adds each gate only once.
// Retail: 0x06f6d2b0
void CollectContentGateLocks(unsigned int playerID, std::vector<unsigned int>& outGates)
{
    for (int gateIndex = 0; gateIndex < (int)s_ContentGateLocks.size(); ++gateIndex)
    {
        GateLock const& gate = s_ContentGateLocks[gateIndex];
        if (Contains(gate.PlayerIDs, playerID) || Contains(gate.PlayerIDs, EVERY_PLAYER))
        {
            if (!Contains(outGates, gate.GateID))
                outGates.push_back(gate.GateID);
        }
    }
}

// Retail: 0x06f6ce90
bool IsContentGateLocked(unsigned int const* playerID, unsigned int const* gateID)
{
    for (int gateIndex = 0; gateIndex < (int)s_ContentGateLocks.size(); ++gateIndex)
    {
        GateLock const& gate = s_ContentGateLocks[gateIndex];
        if (gate.GateID != *gateID)
            continue;
        if (Contains(gate.PlayerIDs, EVERY_PLAYER))
            return true;
        return Contains(gate.PlayerIDs, *playerID);
    }
    return false;
}

// The gates that are locked for NPC traffic.
// Variables local to this file.
namespace
{
    std::vector<unsigned int> s_ContentNpcGateLocks;
} // namespace

// Retail: 0x06f6d1c0
void RegisterContentNpcGateLock(unsigned int const* gateID)
{
    if (!Contains(s_ContentNpcGateLocks, *gateID))
        s_ContentNpcGateLocks.insert(s_ContentNpcGateLocks.end(), 1, *gateID);
}

// Retail: 0x06f6d280
bool IsContentNpcGateLocked(unsigned int const* gateID)
{
    return Contains(s_ContentNpcGateLocks, *gateID);
}

// Retail: 0x06f6d220
void RemoveContentNpcGateLock(unsigned int const* gateID)
{
    for (std::vector<unsigned int>::iterator it = s_ContentNpcGateLocks.begin();
         it != s_ContentNpcGateLocks.end(); ++it)
    {
        if (*it == *gateID)
        {
            s_ContentNpcGateLocks.erase(it);
            return;
        }
    }
}

// Helpers local to this file.
namespace
{
    void EraseFirstID(std::vector<unsigned int>* ids, unsigned int value)
    {
        for (std::vector<unsigned int>::iterator it = ids->begin(); it != ids->end(); ++it)
        {
            if (*it == value)
            {
                ids->erase(it);
                return;
            }
        }
    }

    // In single player the lock for every player goes too. True when the lock has no players
    // left.
    bool DropPlayerFromLock(GateLock* lock, unsigned int playerID)
    {
        EraseFirstID(&lock->PlayerIDs, playerID);
        if (pub::SinglePlayer() && Contains(lock->PlayerIDs, EVERY_PLAYER))
            EraseFirstID(&lock->PlayerIDs, EVERY_PLAYER);
        return lock->PlayerIDs.empty();
    }
} // namespace

// Retail: 0x06f6d5d0
void UnregisterContentGateLock(unsigned int const* playerID, unsigned int const* gateID)
{
    constexpr unsigned int EVERY_GATE = 0;

    if (*playerID == EVERY_PLAYER)
    {
        for (std::vector<GateLock>::iterator it = s_ContentGateLocks.begin();
             it != s_ContentGateLocks.end(); ++it)
        {
            if (it->GateID == *gateID)
            {
                it->PlayerIDs.clear();
                s_ContentGateLocks.erase(it);
                return;
            }
        }
        return;
    }

    if (*gateID == EVERY_GATE)
    {
        std::vector<GateLock>::iterator it = s_ContentGateLocks.begin();
        while (it != s_ContentGateLocks.end())
        {
            if (DropPlayerFromLock(&*it, *playerID))
                it = s_ContentGateLocks.erase(it);
            else
                ++it;
        }
        return;
    }

    for (std::vector<GateLock>::iterator it = s_ContentGateLocks.begin();
         it != s_ContentGateLocks.end(); ++it)
    {
        if (it->GateID != *gateID)
            continue;
        if (DropPlayerFromLock(&*it, *playerID))
            s_ContentGateLocks.erase(it);
        return;
    }
}

// Retail: 0x06f6cf20
bool IsGateLockedForShip(unsigned int shipID, unsigned int gateID)
{
    if (shipID == 0)
        return false;

    CContentPlayerState* player = FindContentPlayerStateByShip(&shipID);
    if (player != nullptr)
    {
        unsigned int const playerID = s_PlayerGateLocks ? player->GetPlayerID() : EVERY_PLAYER;
        return IsContentGateLocked(&playerID, &gateID);
    }

    unsigned int systemID = 0;
    pub::SpaceObj::GetSystem(gateID, systemID);
    if (!IsSetID(systemID))
        return false;
    CSystemInfo* system = FindSystemInfo(&systemID);
    if (system == nullptr)
        return false;
    CContentSpaceObj* object = system->FindShip(shipID);
    if (object != nullptr && !static_cast<CContentNpcShip*>(object)->IsSpacePopShip())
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
                unsigned int gateID = (unsigned int)reader->GetValueInt(0);
                RegisterContentGateLock(EVERY_PLAYER, gateID);
            }
            else if (reader->IsValue("npc_locked_gate"))
            {
                unsigned int gateID = (unsigned int)reader->GetValueInt(0);
                RegisterContentNpcGateLock(&gateID);
            }
        }
    }
}

// Locks of a single player are not saved.
// Retail: 0x06f67bc0
void SaveContentGateLocks(FILE* file)
{
    std::vector<unsigned int> gates;
    CollectContentGateLocks(EVERY_PLAYER, gates);
    if (!s_ContentNpcGateLocks.empty() || !gates.empty())
        fprintf(file, "[%s]\n", "locked_gates");
    for (unsigned int gate : s_ContentNpcGateLocks)
    {
        fprintf(file, "%s = %u\n", "npc_locked_gate", gate);
    }
    for (unsigned int gate : gates)
        fprintf(file, "%s = %u\n", "locked_gate", gate);
}
