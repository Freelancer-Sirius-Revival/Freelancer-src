// Feelings between factions, and the shares of hostile factions in a list.
//
// Retail: Content.dll.

#pragma once

#include "Common/IDTypes.h"
#include "Common/WeightedVector.h"

enum FeelingMask : unsigned int
{
    FEELING_FRIENDLY = 1,   // 0.2 or more
    FEELING_NEUTRAL = 2,    // above -0.2
    FEELING_HOSTILE = 4     // -0.2 or less
};

// How fromGroup feels towards toGroup.
FeelingMask __cdecl GetFactionFeelingMask(ReputationGroupID fromGroup, ReputationGroupID toGroup);

// How the reputation vibeHandle feels towards group.
FeelingMask __cdecl GetVibeFeelingMask(ReputationGroupID group, int vibeHandle);

// Shares of the total weight. *outHostileFrom belongs to the factions that group is hostile to,
// *outHostileTo to those that are hostile to group. Both are 0 for an empty list.
void __cdecl GetHostileFactionShares(WeightedVector<ReputationGroupID> const* factions,
                                     ReputationGroupID group, float* outHostileFrom,
                                     float* outHostileTo);
