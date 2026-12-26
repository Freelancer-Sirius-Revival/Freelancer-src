// Decomp-only: the reputation of the player with the factions. See PlayerReputation.h.

#include "PlayerReputation.h"

#include "FrameTimer.h"
#include "Player.h"
#include "Network/LoginMgr.h"
#include "Space/PlayerSpawn.h"

#include "Common/CmnMisc.h"
#include "Server/IServer.h"

#include <map>

namespace
{
    // Milliseconds between two requests of RefreshPlayerReputations, with and without a table.
    constexpr unsigned long REFRESH_INTERVAL_MS = 10000;
    constexpr unsigned long RETRY_INTERVAL_MS = 1000;

    std::map<ReputationGroupID, float> s_Feelings;  // by faction, empty in single player
    bool s_FeelingsKnown = false;                       // false in single player
    unsigned s_Revision = 0;
    unsigned long s_LastRequestMs = 0;

    void SetFeelings(const std::map<ReputationGroupID, float>& feelings, bool known)
    {
        if (known == s_FeelingsKnown && feelings == s_Feelings)
            return;
        s_Feelings = feelings;
        s_FeelingsKnown = known;
        ++s_Revision;
    }
} // namespace

void RequestPlayerReputations()
{
    if (SinglePlayer())
        return;
    s_LastRequestMs = GetClientFrameTimestampMs();
    unsigned char data[4] = {0, 0, 0, 0};
    g_Server->RequestPlayerStats(GetPlayerConnectionID(), data, (int)sizeof(data));
}

void RefreshPlayerReputations()
{
    const unsigned long interval = s_FeelingsKnown ? REFRESH_INTERVAL_MS : RETRY_INTERVAL_MS;
    if (GetClientFrameTimestampMs() - s_LastRequestMs >= interval)
        RequestPlayerReputations();
}

void StorePlayerReputations(const Reputation::Relation* table, int count)
{
    if (SinglePlayer())
        return;
    std::map<ReputationGroupID, float> feelings;
    for (int entry = 0; entry < count; ++entry)
        feelings[table[entry].GroupID] = table[entry].Feeling;
    SetFeelings(feelings, true);
}

void ForgetPlayerReputations()
{
    SetFeelings({}, false);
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

bool ArePlayerReputationsKnown()
{
    return SinglePlayer() || s_FeelingsKnown;
}

unsigned GetPlayerReputationRevision()
{
    return s_Revision;
}
