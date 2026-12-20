// Parsers and offer tests of the GF_NPC "bribe" / "know" / "rumor" records of
// missions\mbases.ini.
//
// The record types are in BaseDB.h; their loader (LoadBaseNpc) is in BaseDB.cpp. The unit
// opens with its own static IDs, which are StaticIDs.h.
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

#include <cstdint>
#include <cstring>

// Read only by BaseNpcKnow::IsOffered and BaseNpcRumor::GetWeight.
float g_BaseNpcRepThresholds[BASE_NPC_REP_LEVEL_COUNT] = { 0.0f, 0.2f, 0.4f, 0.6f };

float g_BarBribeTargetReputation = 0.6f;

// Keys local to this file.
namespace
{
    const DecompExtended::Key BAR_NPC_KEYS[] = {
        DecompExtended::Float("Bar", "rumor_reputation_level_0", &g_BaseNpcRepThresholds[0], 0.0f,
                            DecompExtended::SIDE_SERVER, "reputation",
                            "Reputation with a bar character's faction that its rumors and know "
                            "lines of level 0 (mbases.ini) need.")
            .Range(-1.0, 1.0),
        DecompExtended::Float("Bar", "rumor_reputation_level_1", &g_BaseNpcRepThresholds[1], 0.2f,
                            DecompExtended::SIDE_SERVER, "reputation",
                            "Reputation that rumors and know lines of level 1 need.")
            .Range(-1.0, 1.0),
        DecompExtended::Float("Bar", "rumor_reputation_level_2", &g_BaseNpcRepThresholds[2], 0.4f,
                            DecompExtended::SIDE_SERVER, "reputation",
                            "Reputation that rumors and know lines of level 2 need.")
            .Range(-1.0, 1.0),
        DecompExtended::Float("Bar", "rumor_reputation_level_3", &g_BaseNpcRepThresholds[3], 0.6f,
                            DecompExtended::SIDE_SERVER, "reputation",
                            "Reputation that rumors and know lines of level 3 need.")
            .Range(-1.0, 1.0),
        DecompExtended::Float("Bar", "bribe_target_reputation", &g_BarBribeTargetReputation, 0.6f,
                            DecompExtended::SIDE_SERVER, "reputation",
                            "A bribe raises faction reputation to this value. The "
                            "offer appears only below the target and costs the "
                            "base bribe price times ten times the reputation gain.")
            .Range(-1.0, 1.0),
    };

    DecompExtended::Registration s_BarNpcKeysRegistration(BAR_NPC_KEYS);
} // namespace

// Weight of a rumor whose stage window lies inside the story (starts after the first stage
// and ends before STORY_CHAPTER_COMPLETE).
constexpr int STORY_WINDOW_RUMOR_WEIGHT = 64;
// Weight per level of any other rumor: (level + 1) times this.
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

// The GetReputation result is ignored, and an unordered feeling is not offered.
// Retail: 0x06ed4160
bool BaseNpcBribe::IsOffered(CContentPlayerStateBase const* player) const
{
    float feeling = 0.0f;
    int reputation = player->GetReputation();
    pub::Reputation::GetReputation(reputation, Group, feeling);
    return feeling < g_BarBribeTargetReputation;
}

// An unordered feeling is not offered.
// Retail: 0x06ed3f90
bool BaseNpcKnow::IsOffered(CContentPlayerState const* player, float feeling) const
{
    if (!(feeling >= g_BaseNpcRepThresholds[RepLevel]))
        return false;
    return player->FindRumor((unsigned int)InfoIDs) == 0;
}

// Retail: 0x06ed3fd0
bool BaseNpcKnow::Parse(INIReader* reader)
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
    // The stage starts as the bits of the reader pointer: a name missing from the table
    // leaves the reader pointer bits, and a missing second name repeats the first result.
    int stage = (int)reinterpret_cast<intptr_t>(reader);
    stage = FindContentStageValue(reader->GetValueString(0), stage);
    FromStage = stage;
    stage = FindContentStageValue(reader->GetValueString(1), stage);
    ToStage = stage;
    RepLevel = reader->GetValueInt(2);

    // The ids after the eighth have no slot and are ignored; missions\mbases.ini never
    // gives more than one id.
    constexpr unsigned int FIRST_ID_VALUE = 3;
    unsigned int index = FIRST_ID_VALUE;
    while (index < FIRST_ID_VALUE + sizeof(IDs) / sizeof(IDs[0]) && !reader->IsValueEmpty(index))
    {
        IDs[index - FIRST_ID_VALUE] = reader->GetValueInt(index);
        ++index;
    }
    return true;
}

// Stage bounds are signed; the rumor test is unsigned.
// Retail: 0x06ed4100
int BaseNpcRumor::GetWeight(CContentPlayerState const* player, float feeling) const
{
    int stage = (int)player->GetMissionNumber();
    if (stage < FromStage || stage > ToStage)
        return 0;
    if (!(feeling >= g_BaseNpcRepThresholds[RepLevel]))
        return 0;
    if (player->FindRumor((unsigned int)IDs[0]) >= 1)
        return 0;
    if (FromStage > 0 && ToStage < STORY_CHAPTER_COMPLETE)
        return STORY_WINDOW_RUMOR_WEIGHT;
    return (RepLevel + 1) * RUMOR_WEIGHT_PER_LEVEL;
}
