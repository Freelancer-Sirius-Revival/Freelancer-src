// pub::Reputation, and the ids of the reputations (vibes).
//
// Retail: Server.dll, namespace pub::Reputation.

#include "Server/Pub.h"
#include "Server/PlayerDB.h"
#include "Common/PathfindManager.h"
#include "Common/FLIDMaker.h"
#include "Common/Universe.h"
#include "Common/Archetype.h"
#include "Common/Reputation.h"
#include "Common/IObjInspectImpl.h"
#include "Common/IObjDB.h"
#include "Common/Csys.h"
#include "Common/Object.h"
#include "Server/PlayerData.h"
#include "Server/Exports.h"
#include "GF/BaseDB.h"
#include "Server/SpaceObjInfo.h"
#include "Common/PhySys.h"
#include "Space/SrvGameObject.h"
#include "Server/StarSystem.h"
#include "Common/CmnMisc.h"
#include "Common/NewCharDB.h"
#include "X86Math/X86Math.h"
#include "RPC/IClient.h"
#include "RPC/IClientArgs.h"
#include "SaveGame.h"
#include "Common/AsteroidSystem.h"
#include "ServerInternal.h"
#include <windows.h>
#include <cstdint>
#include <new>
#include <cmath>
#include <cstring>
#include <map>
#include <stdexcept>
#include <vector>
#include <list>
#include <cwchar>

namespace GlobalReputation = ::Reputation;

// Constants and variables local to this file.
namespace
{
    constexpr unsigned int INVALID_GROUP_NAME_ID = 0xffffffff;
    constexpr unsigned int VIBE_ID_COUNT = 4096;
    constexpr unsigned int VIBE_IDS_PER_WORD = 32;

    unsigned int s_VibeBitmap[VIBE_ID_COUNT / VIBE_IDS_PER_WORD] = {};
    unsigned int s_VibeBitmapHint = 0;
} // namespace

// The search starts after the last id given out, so that a freed id is not used again soon.
// Retail: 0x06d45b60
unsigned int Server_VibeID_Alloc()
{
    unsigned int const count = s_VibeBitmapHint == 0 ? VIBE_ID_COUNT : VIBE_ID_COUNT - 1;
    for (unsigned int step = 1; step <= count; ++step)
    {
        unsigned int const index = (s_VibeBitmapHint + step) % VIBE_ID_COUNT;
        unsigned int const mask = 1u << (index % VIBE_IDS_PER_WORD);
        bool const taken = (s_VibeBitmap[index / VIBE_IDS_PER_WORD] & mask) != 0;
        if (!taken)
        {
            s_VibeBitmap[index / VIBE_IDS_PER_WORD] |= mask;
            s_VibeBitmapHint = index;
            return index;
        }
    }
    return (unsigned int)NO_VIBE_ID;
}

// Helpers local to this file.
namespace
{
    // Retail: 0x06d45c20
    void Server_VibeID_Free(unsigned int index)
    {
        if (index >= VIBE_ID_COUNT)
            throw std::out_of_range("invalid bitset<N> position");
        s_VibeBitmap[index / VIBE_IDS_PER_WORD] &= ~(1u << (index % VIBE_IDS_PER_WORD));
    }
} // namespace

namespace pub
{

// Single player sends the whole reputation to the player. Multiplayer sends only the attitude, to
// sessionID.
// Retail: 0x06d5f130
static void Server_NotifyRepChange(int const* vibeHandle, unsigned int sessionID)
{
    if (SinglePlayer())
    {
        ServerSetReputationInfo info;
        info.Attitude = 0.0f;
        info.Affiliation = 0;
        info.Rank = 0;
        info.RelationCount = 0;
        info.VibeHandle = *vibeHandle;
        std::vector<GlobalReputation::Relation> relations(GlobalReputation::GroupCount());
        info.Relations = relations.data();
        wchar_t const* vibeName = nullptr;
        GlobalReputation::Vibe::Get(info.VibeHandle, info.Affiliation, info.Rank,
                                    info.RelationCount, info.Relations, info.NameA,
                                    info.NameB, vibeName);
        if (vibeName != nullptr)
        {
            wcscpy(info.DisplayName, vibeName);                         // Names of characters have at most
                                                                        // 23 characters.
        }
        else
        {
            info.DisplayName[0] = L'\0';
        }
        for (PlayerData* active = g_Players.TraverseActive(nullptr); active != nullptr;
             active = g_Players.TraverseActive(active))
        {
            g_ClientInterface->SendServerSetReputation(active->ClientID, info);
        }
        return;
    }

    if (sessionID == 0 || (sessionID - 1) >= PlayerDB_GetMaxPlayers()) return;
    if (g_Players[sessionID].ClientID == 0) return;

    ServerSetReputationInfo info;
    info.Affiliation = 0;
    info.Rank = 0;
    info.Relations = nullptr;
    info.RelationCount = 0;
    info.DisplayName[0] = L'\0';
    info.VibeHandle = *vibeHandle;
    int const playerVibe = g_Players[sessionID].RepVibe;
    info.Attitude = 0.0f;
    GlobalReputation::Vibe::AttitudeTowards(info.VibeHandle, playerVibe,
                                            info.Attitude);
    g_ClientInterface->SendServerSetReputation(sessionID, info);
}

namespace Reputation
{

// Returns the result of Vibe::Alloc.
// Retail: 0x06d5f0f0
SERVER_API int __cdecl Alloc(int& vibeHandle, const FmtStr& nameFmtstr, const FmtStr& nicknameFmtstr)
{
    vibeHandle = (int)Server_VibeID_Alloc();
    VibeResult const result = GlobalReputation::Vibe::Alloc(vibeHandle);
    if (result != VIBE_RESULT_OK)
        return result;
    GlobalReputation::Vibe::SetName(vibeHandle, nameFmtstr, nicknameFmtstr, nullptr);
    int vibeTmp = vibeHandle;
    Server_NotifyRepChange(&vibeTmp, 0);
    return result;
}

// vibeHandle must be in the range of the ids.
// Retail: 0x06d5f3e0
SERVER_API int __cdecl Free(const int& vibeHandle)
{
    VibeResult const result = GlobalReputation::Vibe::Free(vibeHandle);
    Server_VibeID_Free((unsigned int)vibeHandle);
    return result;
}

// NO_AFFILIATION for an unknown vibe.
// Retail: 0x06d5f400
SERVER_API int __cdecl GetAffiliation(const int& vibeHandle, unsigned int& outAffiliation)
{
    VibeResult const result = GlobalReputation::Vibe::GetAffiliation(vibeHandle, outAffiliation, true);
    if (result == VIBE_RESULT_OK) return 0;
    outAffiliation = NO_AFFILIATION;
    return PUB_RESULT_NOT_FOUND;
}

// Only the client of a single player is told.
// Retail: 0x06d5f430
SERVER_API int __cdecl SetAffiliation(const int& vibeHandle, const unsigned int& affiliation)
{
    VibeResult const result = GlobalReputation::Vibe::SetAffiliation(vibeHandle, affiliation, false);
    if (result == VIBE_RESULT_OK)
    {
        Server_NotifyRepChange(&vibeHandle, 0);
        return 0;
    }
    return PUB_RESULT_NOT_FOUND;
}

// Of a vibe towards a group.
// Retail: 0x06d5f470
SERVER_API int __cdecl SetReputation(const int& vibeHandle, const unsigned int& groupID, float value)
{
    VibeResult const result = GlobalReputation::Vibe::SetGroupFeelingsTowards(vibeHandle, groupID, value);
    if (result != VIBE_RESULT_OK)
        return PUB_RESULT_NOT_FOUND;
    int vibeTmp = vibeHandle;
    Server_NotifyRepChange(&vibeTmp, 0);
    return 0;
}

// Of a vibe towards a group.
// Retail: 0x06d5f4b0
SERVER_API int __cdecl GetReputation(const int& vibeHandle, const unsigned int& groupID, float& outValue)
{
    outValue = 0.0f;
    VibeResult const result = GlobalReputation::Vibe::GetGroupFeelingsTowards(vibeHandle, groupID, outValue);
    if (result == VIBE_RESULT_OK) return 0;
    return PUB_RESULT_NOT_FOUND;
}

// -3 and an attitude of 0 when one of the vibes is unknown.
// Retail: 0x06d5f4e0
SERVER_API int __cdecl GetAttitude(const int& vibe1, const int& vibe2, float& outAttitude)
{
    outAttitude = 0.0f;
    VibeResult const result = GlobalReputation::Vibe::AttitudeTowards(vibe1, vibe2, outAttitude);
    if (result == VIBE_RESULT_OK) return 0;
    return -3;
}

// -3 when one of the vibes is unknown. In multiplayer the player of vibe2 is told.
// Retail: 0x06d5f520
SERVER_API int __cdecl SetAttitude(const int& vibe1, const int& vibe2, float attitude)
{
    VibeResult const result = GlobalReputation::Vibe::AdjustAttitude(vibe1, vibe2, attitude);
    if (result == VIBE_RESULT_OK)
    {
        if (SinglePlayer())
            return 0;
        unsigned int clientID = GlobalReputation::Vibe::GetClientID(vibe2);
        if (clientID != 0)
        {
            int vibeTmp = vibe1;
            Server_NotifyRepChange(&vibeTmp, clientID);
        }
        return 0;
    }
    return -3;
}

// 0 for an unknown vibe.
// Retail: 0x06d5f590
SERVER_API int __cdecl GetRank(const int& vibeHandle, float& outRank)
{
    unsigned rankVal;
    VibeResult const result = GlobalReputation::Vibe::GetRank(vibeHandle, rankVal);
    if (result == VIBE_RESULT_OK)
    {
        outRank = (float)rankVal;
        return 0;
    }
    outRank = 0.0f;
    return PUB_RESULT_NOT_FOUND;
}

// In multiplayer all players get the new rank of a player.
// Retail: 0x06d5f5e0
SERVER_API int __cdecl SetRank(const int& vibeHandle, float rank)
{
    unsigned int clientID = 0;
    // Bug of Freelancer 1.1: looks up the old rank by the client id instead of the vibe.
    unsigned int oldRank;
    if (!SinglePlayer())
    {
        clientID = GlobalReputation::Vibe::GetClientID(vibeHandle);
        if (IsSetID(clientID))
        {
            int rankLookupID = (int)clientID;
            GlobalReputation::Vibe::GetRank(rankLookupID, oldRank);
        }
    }
    unsigned newRank = (unsigned)(int)rank;
    VibeResult const result = GlobalReputation::Vibe::SetRank(vibeHandle, newRank);
    if (result != VIBE_RESULT_OK) return PUB_RESULT_NOT_FOUND;
    if (!IsSetID(clientID) || newRank == oldRank)
        return 0;
    for (PlayerData* active = g_Players.TraverseActive(nullptr); active != nullptr;
         active = g_Players.TraverseActive(active))
    {
        g_ClientInterface->SendServerMiscObjUpdateRank(active->ClientID, clientID,
                                                        (int)newRank);
    }
    return 0;
}

// The name has at most 15 characters.
// Retail: 0x06d5f6a0
SERVER_API int __cdecl GetReputationGroup(unsigned int& outID, const char* name)
{
    FixedString<16> groupName = {};
    if (name != nullptr)
    {
        while (groupName.Length < sizeof(groupName.Data) - 1 && name[groupName.Length] != '\0')
        {
            groupName.Data[groupName.Length] = name[groupName.Length];
            ++groupName.Length;
        }
    }
    unsigned int id = GlobalReputation::GetID(groupName);
    if (id != NO_AFFILIATION)
    {
        outID = id;
        return 0;
    }
    outID = NO_AFFILIATION;
    return PUB_RESULT_NOT_FOUND;
}

// Retail: 0x06d5f730
SERVER_API int __cdecl GetName(const int& vibeHandle, FmtStr& outNameFmta, FmtStr& outNameFmtb)
{
    wchar_t const* wideName = nullptr;
    VibeResult const result = GlobalReputation::Vibe::GetName(vibeHandle, outNameFmta, outNameFmtb, wideName);
    if (result == VIBE_RESULT_OK) return 0;
    return PUB_RESULT_NOT_FOUND;
}

// Between two groups.
// Retail: 0x06d5f760
SERVER_API int __cdecl GetReputation(const unsigned int& groupA, const unsigned int& groupB, float& outValue)
{
    if (groupA == NO_AFFILIATION || groupB == NO_AFFILIATION) return PUB_RESULT_INVALID_ARGUMENT;
    int result = GlobalReputation::GetFeelingsTowards(groupA, groupB, outValue);
    if (result == 0) return 0;
    return PUB_RESULT_NOT_FOUND;
}

// Between two groups.
// Retail: 0x06d5f7a0
SERVER_API int __cdecl SetReputation(const unsigned int& groupA, const unsigned int& groupB, float value)
{
    if (groupA == NO_AFFILIATION || groupB == NO_AFFILIATION) return PUB_RESULT_INVALID_ARGUMENT;
    float current = 0.0f;
    int result = GlobalReputation::GetFeelingsTowards(groupA, groupB, current);
    if (result != 0)
        return PUB_RESULT_NOT_FOUND;
    float delta = value - current;
    GlobalReputation::AffectRelation(groupA, groupB, delta);
    int tmp = (int)groupA;
    Server_NotifyRepChange(&tmp, 0);
    return 0;
}

// outNameID is INVALID_GROUP_NAME_ID on a failure.
// Retail: 0x06d5f810
SERVER_API int __cdecl GetGroupName(const unsigned int& groupID, unsigned int& outNameID)
{
    unsigned int nameID = GlobalReputation::GetName(groupID);
    outNameID = nameID;
    if (nameID != INVALID_GROUP_NAME_ID) return 0;
    return PUB_RESULT_NOT_FOUND;
}

// outNameID is INVALID_GROUP_NAME_ID on a failure.
// Retail: 0x06d5f840
SERVER_API int __cdecl GetShortGroupName(const unsigned int& groupID, unsigned int& outNameID)
{
    unsigned int nameID = GlobalReputation::GetShortName(groupID);
    outNameID = nameID;
    if (nameID != INVALID_GROUP_NAME_ID) return 0;
    return PUB_RESULT_NOT_FOUND;
}

// Always returns 0; an unknown vibe or group gives a feeling of 0.
// Retail: 0x06d5f870
SERVER_API int __cdecl GetGroupFeelingsTowards(const int& vibeHandle, const unsigned int& groupID, float& outFeeling)
{
    GlobalReputation::Vibe::GetGroupFeelingsTowards(vibeHandle, groupID, outFeeling);
    return 0;
}

// Of a solar by its nickname. NO_VIBE_ID on a failure.
// Retail: 0x06d5f8a0
SERVER_API int __cdecl GetReputation(int& outRep, const char* name)
{
    IDString key;
    key.ID = CreateID(name);
    int rep = ::SolarReps::FindSolarRep(key);
    outRep = rep;
    if (rep != NO_VIBE_ID) return 0;
    return PUB_RESULT_NOT_FOUND;
}

// Of a solar. NO_VIBE_ID on a failure.
// Retail: 0x06d5f8e0
SERVER_API int __cdecl GetReputation(int& outRep, const IDString& id)
{
    int rep = ::SolarReps::FindSolarRep(id);
    outRep = rep;
    if (rep != NO_VIBE_ID) return 0;
    return PUB_RESULT_NOT_FOUND;
}

// Always returns 0.
// Retail: 0x06d5f910
SERVER_API int __cdecl EnumerateGroups(CEnumerator& enumerator)
{
    struct CRepGroupAdapter : GlobalReputation::CRepGroupCB
    {
    private:
        CEnumerator* m_Sink;

    public:
        void SetSink(CEnumerator* value) { m_Sink = value; }
        virtual char Execute(unsigned const* groupID) { return m_Sink->Execute(*groupID); }
    };
    CRepGroupAdapter adapter;
    adapter.SetSink(&enumerator);
    GlobalReputation::Enumerate(&adapter);
    return 0;
}

} // namespace Reputation

} // namespace pub
