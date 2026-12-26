// Decomp-only: the reputation of the player with the factions. See PlayerReputation.h.

#include "PlayerReputation.h"

#include "Player.h"
#include "Network/LoginMgr.h"
#include "Space/PlayerSpawn.h"

#include "Common/CmnMisc.h"
#include "Server/IServer.h"

#include <map>

namespace
{
    std::map<ReputationGroupID, float> s_Feelings;  // by faction, empty in single player
    unsigned s_Revision = 0;

    void SetFeelings(const std::map<ReputationGroupID, float>& feelings)
    {
        if (feelings == s_Feelings)
            return;
        s_Feelings = feelings;
        ++s_Revision;
    }
} // namespace

void RequestPlayerReputations()
{
    if (SinglePlayer())
        return;
    unsigned char data[4] = {0, 0, 0, 0};
    g_Server->RequestPlayerStats(GetPlayerConnectionID(), data, (int)sizeof(data));
}

void StorePlayerReputations(const Reputation::Relation* table, int count)
{
    if (SinglePlayer())
        return;
    std::map<ReputationGroupID, float> feelings;
    for (int entry = 0; entry < count; ++entry)
        feelings[table[entry].GroupID] = table[entry].Feeling;
    SetFeelings(feelings);
}

void ForgetPlayerReputations()
{
    SetFeelings({});
}

bool GetPlayerGroupFeeling(ReputationGroupID groupID, float* outFeeling)
{
    const auto known = s_Feelings.find(groupID);
    if (known != s_Feelings.end())
    {
        *outFeeling = known->second;
        return true;
    }
    return Reputation::Vibe::GetGroupFeelingsTowards(GetPlayerRepVibe(), groupID, *outFeeling) ==
           VIBE_RESULT_OK;
}

unsigned GetPlayerReputationRevision()
{
    return s_Revision;
}
