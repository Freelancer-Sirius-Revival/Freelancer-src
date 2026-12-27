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
#include "HandlePool.h"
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
#include <vector>
#include <list>
#include <cwchar>

namespace GlobalReputation = ::Reputation;

// Constants and variables local to this file.
namespace
{
    constexpr unsigned int INVALID_GROUP_NAME_ID = 0xffffffff;

    HandlePool s_VibeIDs;
} // namespace

// NO_VIBE_ID when all ids are in use.
// Retail: 0x06d45b60
unsigned int Server_VibeID_Alloc()
{
    return s_VibeIDs.Allocate();
}

namespace pub
{

// Single player sends the whole reputation to the player. Multiplayer sends only the attitude, to
// sessionID.
// Retail: 0x06d5f130
static void Server_NotifyRepChange(int const* vibeHandle, GameClientID sessionID)
{
    if (SinglePlayer())
    {
        ServerSetReputationInfo info;
        info.Attitude = 0.0f;
        info.Affiliation = (ReputationGroupID)0;
        info.Rank = 0;
        info.RelationCount = 0;
        info.VibeHandle = *vibeHandle;
        std::vector<GlobalReputation::Relation> relations(VIBE_RELATION_CAPACITY);
        info.Relations = relations.data();
        wchar_t const* vibeName = nullptr;
        GlobalReputation::Vibe::Get(info.VibeHandle, info.Affiliation, info.Rank,
                                    info.RelationCount, info.Relations, info.NameA,
                                    info.NameB, vibeName);
        if (vibeName != nullptr)
        {
            wcscpy(info.DisplayName, vibeName);  // a reputation keeps at most 23 characters of a name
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

    if (sessionID == NO_CLIENT_ID || (unsigned int)sessionID - 1 >= PlayerDB_GetMaxPlayers()) return;
    if (g_Players[sessionID].ClientID == NO_CLIENT_ID) return;

    ServerSetReputationInfo info;
    info.Affiliation = (ReputationGroupID)0;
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
    Server_NotifyRepChange(&vibeTmp, NO_CLIENT_ID);
    return result;
}

// vibeHandle must be in the range of the ids.
// Retail: 0x06d5f3e0
SERVER_API int __cdecl Free(const int& vibeHandle)
{
    VibeResult const result = GlobalReputation::Vibe::Free(vibeHandle);
    s_VibeIDs.Free((unsigned int)vibeHandle);
    return result;
}

// NO_AFFILIATION for an unknown vibe.
// Retail: 0x06d5f400
SERVER_API int __cdecl GetAffiliation(const int& vibeHandle, ReputationGroupID& outAffiliation)
{
    VibeResult const result = GlobalReputation::Vibe::GetAffiliation(vibeHandle, outAffiliation, true);
    if (result == VIBE_RESULT_OK) return 0;
    outAffiliation = NO_AFFILIATION;
    return PUB_RESULT_NOT_FOUND;
}

// Only the client of a single player is told.
// Retail: 0x06d5f430
SERVER_API int __cdecl SetAffiliation(const int& vibeHandle, ReputationGroupID const& affiliation)
{
    VibeResult const result = GlobalReputation::Vibe::SetAffiliation(vibeHandle, affiliation, false);
    if (result == VIBE_RESULT_OK)
    {
        Server_NotifyRepChange(&vibeHandle, NO_CLIENT_ID);
        return 0;
    }
    return PUB_RESULT_NOT_FOUND;
}

// Of a vibe towards a group.
// Retail: 0x06d5f470
SERVER_API int __cdecl SetReputation(const int& vibeHandle, ReputationGroupID const& groupID, float value)
{
    VibeResult const result = GlobalReputation::Vibe::SetGroupFeelingsTowards(vibeHandle, groupID, value);
    if (result != VIBE_RESULT_OK)
        return PUB_RESULT_NOT_FOUND;
    int vibeTmp = vibeHandle;
    Server_NotifyRepChange(&vibeTmp, NO_CLIENT_ID);
    return 0;
}

// Of a vibe towards a group.
// Retail: 0x06d5f4b0
SERVER_API int __cdecl GetReputation(const int& vibeHandle, ReputationGroupID const& groupID, float& outValue)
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
        GameClientID clientID = GlobalReputation::Vibe::GetClientID(vibe2);
        if (clientID != NO_CLIENT_ID)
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

// In multiplayer the other players get the rank of a player when it changes. The player always gets
// it, because his client drops a rank that comes before the answer to the character selection.
// Retail: 0x06d5f5e0
SERVER_API int __cdecl SetRank(const int& vibeHandle, float rank)
{
    GameClientID clientID = NO_CLIENT_ID;
    unsigned int oldRank = 0;
    if (!SinglePlayer())
    {
        clientID = GlobalReputation::Vibe::GetClientID(vibeHandle);
        if (IsSetID(clientID))
            GlobalReputation::Vibe::GetRank(vibeHandle, oldRank);
    }
    unsigned newRank = (unsigned)(int)rank;
    VibeResult const result = GlobalReputation::Vibe::SetRank(vibeHandle, newRank);
    if (result != VIBE_RESULT_OK) return PUB_RESULT_NOT_FOUND;
    if (!IsSetID(clientID))
        return 0;
    for (PlayerData* active = g_Players.TraverseActive(nullptr); active != nullptr;
         active = g_Players.TraverseActive(active))
    {
        if (newRank != oldRank || active->ClientID == clientID)
            g_ClientInterface->SendServerMiscObjUpdateRank(active->ClientID, clientID,
                                                            (int)newRank);
    }
    return 0;
}

// The name has at most 15 characters.
// Retail: 0x06d5f6a0
SERVER_API int __cdecl GetReputationGroup(ReputationGroupID& outID, const char* name)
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
    ReputationGroupID id = GlobalReputation::GetID(groupName);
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
SERVER_API int __cdecl GetReputation(ReputationGroupID const& groupA, ReputationGroupID const& groupB, float& outValue)
{
    if (groupA == NO_AFFILIATION || groupB == NO_AFFILIATION) return PUB_RESULT_INVALID_ARGUMENT;
    int result = GlobalReputation::GetFeelingsTowards(groupA, groupB, outValue);
    if (result == 0) return 0;
    return PUB_RESULT_NOT_FOUND;
}

// Between two groups.
// Retail: 0x06d5f7a0
SERVER_API int __cdecl SetReputation(ReputationGroupID const& groupA, ReputationGroupID const& groupB, float value)
{
    if (groupA == NO_AFFILIATION || groupB == NO_AFFILIATION) return PUB_RESULT_INVALID_ARGUMENT;
    float current = 0.0f;
    int result = GlobalReputation::GetFeelingsTowards(groupA, groupB, current);
    if (result != 0)
        return PUB_RESULT_NOT_FOUND;
    float delta = value - current;
    GlobalReputation::AffectRelation(groupA, groupB, delta);
    int tmp = (int)groupA;
    Server_NotifyRepChange(&tmp, NO_CLIENT_ID);
    return 0;
}

// outNameID is INVALID_GROUP_NAME_ID on a failure.
// Retail: 0x06d5f810
SERVER_API int __cdecl GetGroupName(ReputationGroupID const& groupID, unsigned int& outNameID)
{
    unsigned int nameID = GlobalReputation::GetName(groupID);
    outNameID = nameID;
    if (nameID != INVALID_GROUP_NAME_ID) return 0;
    return PUB_RESULT_NOT_FOUND;
}

// outNameID is INVALID_GROUP_NAME_ID on a failure.
// Retail: 0x06d5f840
SERVER_API int __cdecl GetShortGroupName(ReputationGroupID const& groupID, unsigned int& outNameID)
{
    unsigned int nameID = GlobalReputation::GetShortName(groupID);
    outNameID = nameID;
    if (nameID != INVALID_GROUP_NAME_ID) return 0;
    return PUB_RESULT_NOT_FOUND;
}

// Always returns 0; an unknown vibe or group gives a feeling of 0.
// Retail: 0x06d5f870
SERVER_API int __cdecl GetGroupFeelingsTowards(const int& vibeHandle, ReputationGroupID const& groupID, float& outFeeling)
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
        virtual char Execute(ReputationGroupID const* groupID) { return m_Sink->Execute(*groupID); }
    };
    CRepGroupAdapter adapter;
    adapter.SetSink(&enumerator);
    GlobalReputation::Enumerate(&adapter);
    return 0;
}

} // namespace Reputation

} // namespace pub
