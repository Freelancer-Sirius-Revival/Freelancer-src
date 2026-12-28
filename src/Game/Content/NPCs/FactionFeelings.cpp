// Feelings between factions.
//
// Retail: Content.dll.

#include "FactionFeelings.h"

#include "Common/DecompExtended.h"
#include "Server/Pub.h"

// Helpers local to this file.
namespace
{
    // From this feeling on a faction is friendly. Below it, and above s_NeutralFeelingFloor, it
    // is neutral.
    float s_FriendlyFeeling = 0.2f;
    float s_NeutralFeelingFloor = -0.2f;

    const DecompExtended::Key FEELING_KEYS[] = {
        DecompExtended::Float("Reputation", "friendly_threshold", &s_FriendlyFeeling, 0.2f,
                            DecompExtended::SIDE_SERVER, "reputation",
                            "Reputation at or above which one faction counts as friendly to "
                            "another: job board offers, encounter factions, random encounter "
                            "and trade lane attack hostility.")
            .Range(-1.0, 1.0),
        DecompExtended::Float("Reputation", "hostile_threshold", &s_NeutralFeelingFloor, -0.2f,
                            DecompExtended::SIDE_SERVER, "reputation",
                            "Reputation at or below which one faction counts as hostile to "
                            "another for the same choices (between it and friendly_threshold: "
                            "neutral); keep it below friendly_threshold.")
            .Range(-1.0, 1.0),
    };

    DecompExtended::Registration s_FeelingKeysRegistration(FEELING_KEYS);

    FeelingMask GetFeelingMask(float feeling)
    {
        if (feeling >= s_FriendlyFeeling)
            return FEELING_FRIENDLY;
        if (feeling > s_NeutralFeelingFloor)
            return FEELING_NEUTRAL;
        return FEELING_HOSTILE;
    }
} // namespace

// Retail: 0x06f350f0
FeelingMask __cdecl GetFactionFeelingMask(ReputationGroupID fromGroup, ReputationGroupID toGroup)
{
    float feeling = 0.0f;
    pub::Reputation::GetReputation(fromGroup, toGroup, feeling);
    return GetFeelingMask(feeling);
}

// Retail: 0x06f35140
FeelingMask __cdecl GetVibeFeelingMask(ReputationGroupID group, int vibeHandle)
{
    float feeling = 0.0f;
    pub::Reputation::GetReputation(vibeHandle, group, feeling);
    return GetFeelingMask(feeling);
}

// Retail: 0x06f35190
void __cdecl GetHostileFactionShares(WeightedVector<ReputationGroupID> const* factions,
                                     ReputationGroupID group, float* outHostileFrom,
                                     float* outHostileTo)
{
    if (factions->Items.empty())
    {
        *outHostileFrom = 0.0f;
        *outHostileTo = 0.0f;
        return;
    }
    float hostileFrom = 0.0f;
    float hostileTo = 0.0f;
    float total = 0.0f;
    for (auto const& [factionID, weight] : factions->Items)
    {
        float feeling = 0.0f;
        pub::Reputation::GetReputation(group, factionID, feeling);
        if ((GetFeelingMask(feeling) & FEELING_HOSTILE) != 0)
            hostileFrom = hostileFrom + weight;
        float back = 0.0f;
        pub::Reputation::GetReputation(factionID, group, back);
        if ((GetFeelingMask(back) & FEELING_HOSTILE) != 0)
            hostileTo = hostileTo + weight;
        total = total + weight;
    }
    double const scale = 1.0 / (double)total;
    *outHostileFrom = (float)((double)hostileFrom * scale);
    *outHostileTo = (float)(scale * (double)hostileTo);
}
