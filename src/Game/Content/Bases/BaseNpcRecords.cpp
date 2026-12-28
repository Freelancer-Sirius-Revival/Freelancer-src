// Parsers and offer tests of the "bribe", "know" and "rumor" lines of a [GF_NPC].
//
// Retail: Content.dll.

#include "Core/StaticIDs.h"

#include "BaseDB.h"
#include "Core/ContentPlayerState.h"
#include "Core/ContentStageNames.h"
#include "Common/INIReader.h"
#include "Content/Content.h"
#include "Server/Pub.h"
#include "Common/DecompExtended.h"

#include <cstring>

namespace
{
    // The feeling that each know or rumor level needs.
    float s_BaseNpcRepThresholds[BASE_NPC_REP_LEVEL_COUNT] = { 0.0f, 0.2f, 0.4f, 0.6f };

    float s_BarBribeTargetReputation = 0.6f;

    const DecompExtended::Key BAR_NPC_KEYS[] = {
        DecompExtended::Float("Bar", "rumor_reputation_level_0", &s_BaseNpcRepThresholds[0], 0.0f,
                            DecompExtended::SIDE_SERVER, "reputation",
                            "Reputation with the faction of a bar character from which the "
                            "character offers rumours and know lines of level 0 (mbases.ini).")
            .Range(-1.0, 1.0),
        DecompExtended::Float("Bar", "rumor_reputation_level_1", &s_BaseNpcRepThresholds[1], 0.2f,
                            DecompExtended::SIDE_SERVER, "reputation",
                            "Reputation from which a bar character offers rumours and know lines "
                            "of level 1.")
            .Range(-1.0, 1.0),
        DecompExtended::Float("Bar", "rumor_reputation_level_2", &s_BaseNpcRepThresholds[2], 0.4f,
                            DecompExtended::SIDE_SERVER, "reputation",
                            "Reputation from which a bar character offers rumours and know lines "
                            "of level 2.")
            .Range(-1.0, 1.0),
        DecompExtended::Float("Bar", "rumor_reputation_level_3", &s_BaseNpcRepThresholds[3], 0.6f,
                            DecompExtended::SIDE_SERVER, "reputation",
                            "Reputation from which a bar character offers rumours and know lines "
                            "of level 3.")
            .Range(-1.0, 1.0),
        DecompExtended::Float("Bar", "bribe_target_reputation", &s_BarBribeTargetReputation, 0.6f,
                            DecompExtended::SIDE_SERVER, "reputation",
                            "Bribe raises reputation with the faction to this value. It is "
                            "offered only below this value. Price: reputation gain times 10 times "
                            "the price in the bribe line of mbases.ini.")
            .Range(-1.0, 1.0),
    };

    DecompExtended::Registration s_BarNpcKeysRegistration(BAR_NPC_KEYS);
} // namespace

// The weight of a rumor that belongs to a part of the story: it starts after the first stage
// and ends before STORY_CHAPTER_COMPLETE.
constexpr int STORY_WINDOW_RUMOR_WEIGHT = 64;
// The weight of any other rumor is (level + 1) times this.
constexpr int RUMOR_WEIGHT_PER_LEVEL = 5;

// Retail: 0x06ed41c0
bool BaseNpcBribe::Parse(INIReader* reader)
{
    if (pub::Reputation::GetReputationGroup(Group, reader->GetValueString(0)) != 0)
        return false;
    Cost = reader->GetValueInt(1);
    if (Cost == 0)
        return false;
    TextIDs = reader->GetValueInt(2);
    return true;
}

// Retail: 0x06ed4160
bool BaseNpcBribe::IsOffered(CContentReputation const* player) const
{
    float feeling = 0.0f;
    int reputation = player->GetReputation();
    pub::Reputation::GetReputation(reputation, Group, feeling);
    return feeling < s_BarBribeTargetReputation;
}

// Retail: 0x06f50ea0
float BaseNpcBribe::GetMissingReputation(CContentReputation const* player) const
{
    float feeling = 0.0f;
    pub::Reputation::GetReputation(player->GetReputation(), Group, feeling);
    return s_BarBribeTargetReputation - feeling;
}

// Retail: 0x06ed3f90
bool BaseNpcKnow::IsOffered(CContentPlayerState const* player, float feeling) const
{
    if (feeling < s_BaseNpcRepThresholds[RepLevel])
        return false;
    return player->CountRumor((unsigned int)InfoIDs) == 0;
}

// Retail: 0x06ed3fd0
bool BaseNpcKnow::Parse(INIReader const* reader)
{
    OfferIDs = reader->GetValueInt(0);
    InfoIDs = reader->GetValueInt(1);
    Price = reader->GetValueInt(2);
    RepLevel = (unsigned int)reader->GetValueInt(3);
    return RepLevel < BASE_NPC_REP_LEVEL_COUNT;
}

// Retail: 0x06ed4010
bool BaseNpcRumor::Parse(INIReader* reader)
{
    // An unknown second stage name repeats the first stage.
    constexpr int UNKNOWN_STAGE = -1;
    FromStage = FindContentStageValue(reader->GetValueString(0), UNKNOWN_STAGE);
    ToStage = FindContentStageValue(reader->GetValueString(1), FromStage);
    RepLevel = reader->GetValueInt(2);

    // Ids after the eighth are ignored.
    constexpr unsigned int FIRST_ID_VALUE = 3;
    unsigned int index = FIRST_ID_VALUE;
    while (index < FIRST_ID_VALUE + MAX_IDS && !reader->IsValueEmpty(index))
    {
        IDs[index - FIRST_ID_VALUE] = reader->GetValueInt(index);
        ++index;
    }
    return FromStage != UNKNOWN_STAGE && (unsigned int)RepLevel < BASE_NPC_REP_LEVEL_COUNT;
}

// Retail: 0x06ed4100
int BaseNpcRumor::GetWeight(CContentPlayerState const* player, float feeling) const
{
    int stage = (int)player->GetMissionNumber();
    if (stage < FromStage || stage > ToStage)
        return 0;
    if (feeling < s_BaseNpcRepThresholds[RepLevel])
        return 0;
    if (player->CountRumor((unsigned int)IDs[0]) >= 1)
        return 0;
    if (FromStage > 0 && ToStage < STORY_CHAPTER_COMPLETE)
        return STORY_WINDOW_RUMOR_WEIGHT;
    return (RepLevel + 1) * RUMOR_WEIGHT_PER_LEVEL;
}
