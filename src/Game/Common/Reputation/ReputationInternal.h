// Shared by the files of this folder, not exported.

#pragma once

#include "Common/Reputation.h"
#include "DACOM/CallDacomStricmp.h"

#include <map>

namespace CmnReputation
{
    // The range of feelings and attitudes.
    constexpr float MIN_FEELING = -1.0f;
    constexpr float MAX_FEELING = 1.0f;

    // A faction. The key of the map is the 16-bit MakeID of the nickname.
    struct Group
    {
        FixedString<16> Nickname{};
        int IDsName = 0;
        int IDsInfo = 0;
        int IDsShortName = 0;
        unsigned char Visit = 0;
        std::map<ReputationGroupID, float> Feelings;
    };

    const Group* FindGroupConst(ReputationGroupID groupID);
}
