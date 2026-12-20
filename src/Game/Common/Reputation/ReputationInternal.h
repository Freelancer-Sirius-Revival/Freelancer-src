// Declarations shared by CostumeDescriptions.cpp, Reputation.cpp, SolarReps.cpp and Vibe.cpp.
// Internal to Common.dll, none of it exported.
//
// Everything is defined in Reputation.cpp.

#pragma once

#include "Common/Reputation.h"
#include "DACOM/CallDacomStricmp.h"

#include <map>
#include <vector>

namespace CmnReputation
{
    // The range of a feeling and of an attitude; a group feels MAX_FEELING towards itself.
    constexpr float MIN_FEELING = -1.0f;
    constexpr float MAX_FEELING = 1.0f;

    // The vibe id (object nickname id) of no vibe: Vibe::Alloc and Vibe::Set refuse it,
    // SolarReps answers it for an object without a vibe.
    constexpr int NO_VIBE_ID = -1;

    // A record of the group registry (a std::map keyed by the 16-bit MakeID value): the
    // nickname, the ids_name, ids_info and ids_short_name strings and the feelings towards other
    // groups.
    struct Group
    {
        FixedString<16> Nickname;
        int IDsName;
        int IDsInfo;
        int IDsShortName;
        std::map<unsigned, float> Feelings;
    };

    // The story-faction ids, filled lazily by EnsureStoryFactionIDs.
    extern std::vector<unsigned> g_StoryFactionIDs;

    Group const* FindGroupConst(unsigned groupID);
    void EnsureStoryFactionIDs();
}
