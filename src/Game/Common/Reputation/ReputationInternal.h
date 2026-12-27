// Shared by the files of this folder, not exported.

#pragma once

#include "Common/Reputation.h"
#include "DACOM/CallDacomStricmp.h"

#include <map>
#include <vector>

namespace CmnReputation
{
    // The range of feelings and attitudes.
    constexpr float MIN_FEELING = -1.0f;
    constexpr float MAX_FEELING = 1.0f;

    // A faction. The key of the map is the 16-bit MakeID of the nickname.
    struct Group
    {
        FixedString<16> Nickname;
        int IDsName;
        int IDsInfo;
        int IDsShortName;
        std::map<ReputationGroupID, float> Feelings;
    };

    // Filled by EnsureStoryFactionIDs.
    extern std::vector<ReputationGroupID> g_StoryFactionIDs;

    Group const* FindGroupConst(ReputationGroupID groupID);
    void EnsureStoryFactionIDs();
}
