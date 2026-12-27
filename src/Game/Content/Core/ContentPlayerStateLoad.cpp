// Loading of the [mPlayer] section, the rank from the player's worth, and the mission number. The
// rest of the player state is in ContentPlayerState.cpp.
//
// Retail: Content.dll.

#include "ContentInternal.h"
#include "ContentMessageRouter.h"
#include "ContentPlayerState.h"
#include "IDLists.h"
#include "SpaceSupport/GateLocks.h"
#include "RandomMissions/RandomMission.h"
#include "RandomMissions/RandomMissionDB.h"
#include "Universe/SystemInfo.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Server/Controller.h"
#include "Common/CmnMisc.h"
#include "Common/DecompExtended.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <map>
#include <memory>
#include <new>
#include <vector>

// Types and helpers local to this file.
namespace
{
    // One ptough_graph_pt line: the worth needed for a rank.
    struct PlayerToughPt
    {
        int Experience;
        int Toughness;
    };

    std::vector<PlayerToughPt> s_PlayerToughnessScale;

    // Higher ranks in ptough_graph_pt are cut to this value.
    int s_RankMaxLevel = 40;
    // The rank and the money for the next rank follow the player's worth.
    bool s_RankFromWorth = true;

    const DecompExtended::Key RANK_KEYS[] = {
        DecompExtended::Int("Rank", "max_level", &s_RankMaxLevel, 40, DecompExtended::SIDE_SERVER,
                          "level",
                          "Cap ranks from [PlayerToughnessScale] "
                          "ptough_graph_pt entries at this level.")
            .AtLeast(1.0),
        DecompExtended::Bool("Rank", "from_worth", &s_RankFromWorth, true,
                           DecompExtended::SIDE_SERVER,
                           "The player's rank and the money needed for the next rank follow the "
                           "player's worth; false leaves both as they are once the worth reaches "
                           "the first ptough_graph_pt point."),
    };

    DecompExtended::Registration s_RankKeysRegistration(RANK_KEYS);

    // Constants local to this file.
    // In multiplayer, thresholds are added up to this worth.
    constexpr int MULTIPLAYER_MAX_RANK_WORTH = 999999999;
    // There is no higher rank.
    constexpr int NO_NEXT_RANK_MONEY_NEEDED = 0x7fffffff;

    // At least 1.
    int GetMoneyNeeded(PlayerToughPt const& point, unsigned int worth)
    {
        float const threshold = (float)(unsigned int)point.Experience;
        if (threshold == 0.0f)
            return NO_NEXT_RANK_MONEY_NEEDED;
        double const needed = (double)threshold - (double)worth;
        return needed < 1.0 ? 1 : (int)needed;
    }
} // namespace

// The [mPlayer] keys that CContentPlayerState::Load does not know.
// Retail: 0x06f49780
void ContentPlayerStats::LoadValue(INIReader* reader)
{
    if (reader->IsValue("ship_type_killed"))
    {
        int count = reader->GetValueInt(1);
        GameArchetypeID shipArchID = (GameArchetypeID)reader->GetValueInt(0);
        ShipTypesKilled.emplace(shipArchID, count);
        return;
    }
    if (reader->IsValue("rm_completed"))
    {
        int count = reader->GetValueInt(1);
        unsigned char missionType = (unsigned char)reader->GetValueInt(0);
        RandomMissionsCompleted.emplace(missionType, count);
        return;
    }
    if (reader->IsValue("rm_aborted"))
    {
        int count = reader->GetValueInt(1);
        unsigned char missionType = (unsigned char)reader->GetValueInt(0);
        RandomMissionsAborted.emplace(missionType, count);
        return;
    }
    if (reader->IsValue("rm_failed"))
    {
        int count = reader->GetValueInt(1);
        unsigned char missionType = (unsigned char)reader->GetValueInt(0);
        RandomMissionsFailed.emplace(missionType, count);
        return;
    }
    if (reader->IsValue("total_cash_earned"))
    {
        TotalCashEarned = reader->GetValueFloat(0);
        return;
    }
    if (reader->IsValue("total_time_played"))
    {
        TotalTimePlayed = reader->GetValueFloat(0);
        return;
    }
    if (reader->IsValue("sys_visited"))
    {
        AppendUnique(&SystemsVisited, (StarSystemID)reader->GetValueInt(0));
        return;
    }
    if (reader->IsValue("base_visited"))
    {
        AppendUnique(&BasesVisited, (UniverseBaseID)reader->GetValueInt(0));
        return;
    }
    if (reader->IsValue("holes_visited"))
    {
        AppendUnique(&HolesVisited, (WorldObjectID)reader->GetValueInt(0));
    }
}

// A threshold below the one before it is raised to that one. In multiplayer more thresholds
// follow, each one eighth higher than the last, by at least 1.
// Retail: 0x06f49c50
void LoadPlayerToughnessScale(INIReader* reader)
{
    int maxExperience = 0;
    while (reader->ReadHeader())
    {
        if (!reader->IsHeader("PlayerToughnessScale"))
            continue;
        while (reader->ReadValue())
        {
            if (!reader->IsValue("ptough_graph_pt"))
                continue;

            int experience = reader->GetValueInt(0);
            int toughness = reader->GetValueInt(1);
            if ((unsigned int)experience < (unsigned int)maxExperience)
                experience = maxExperience;
            maxExperience = experience;

            if (toughness > s_RankMaxLevel)
                toughness = s_RankMaxLevel;
            else if (toughness < 1)
                toughness = 1;
            s_PlayerToughnessScale.push_back({experience, toughness});
        }
        break;
    }

    if (SinglePlayer())
        return;

    while (maxExperience < MULTIPLAYER_MAX_RANK_WORTH)
    {
        maxExperience += (std::max)(maxExperience / 8, 1);
        s_PlayerToughnessScale.push_back({maxExperience, (int)s_PlayerToughnessScale.size()});
    }
}

// After the story the rank can rise but not fall.
// Retail: 0x06f49440
void CContentPlayerState::RecalculateRank()
{
    int cash = 0;
    float assetValue = 0.0f;
    pub::Player::InspectCash(m_PlayerID, cash);
    pub::Player::GetAssetValue(m_PlayerID, assetValue);
    unsigned int worth = (unsigned int)(
        (int)((double)cash + (double)assetValue));

    typedef std::vector<PlayerToughPt>::const_iterator PointIterator;
    PointIterator const begin = s_PlayerToughnessScale.begin();
    PointIterator const end = s_PlayerToughnessScale.end();
    PointIterator next = std::find_if(begin, end, [worth](PlayerToughPt const& point)
                                      { return (unsigned int)point.Experience > worth; });
    unsigned int tableRank = 0;
    if (next != begin)
    {
        if (!s_RankFromWorth)
            return;
        tableRank = (unsigned int)std::prev(next)->Toughness;
    }

    int reputationID = m_Reputation;
    pub::Reputation::SetRank(reputationID, (float)tableRank);

    if (m_MissionNumber != STORY_CHAPTER_COMPLETE)
        return;

    int playerRank = 0;
    pub::Player::GetRank(m_PlayerID, playerRank);
    unsigned int const currentRank = (unsigned int)playerRank;
    if (tableRank < currentRank)
    {
        next = std::find_if(begin, end, [currentRank](PlayerToughPt const& point)
                            { return (unsigned int)point.Toughness == currentRank + 1; });
    }
    int const moneyNeeded = next != end ? GetMoneyNeeded(*next, worth) : NO_NEXT_RANK_MONEY_NEEDED;

    pub::Player::SetMoneyNeededToNextRank(m_PlayerID, moneyNeeded);
    if (tableRank > currentRank)
        pub::Player::SetRank(m_PlayerID, (int)tableRank);
}

// The keys of ContentPlayerStats are read there.
void CContentPlayerState::LoadValue(INIReader* reader)
{
    if (reader->IsValue("locked_gate"))
    {
        RegisterContentGateLock(m_PlayerID, (WorldObjectID)reader->GetValueInt(0));
    }
    else if (reader->IsValue("vnpc"))
    {
        VnpcRecord record;
        record.BaseID = (UniverseBaseID)reader->GetValueInt(0);
        record.NpcID = (unsigned int)reader->GetValueInt(1);
        record.TalkCount = (unsigned int)reader->GetValueInt(2);
        record.MissionState = (unsigned int)reader->GetValueInt(3);
        m_Vnpcs.push_back(record);
    }
    else if (reader->IsValue("can_dock"))
    {
        m_CanDock = reader->GetValueBool(0);
    }
    else if (reader->IsValue("dock_exception"))
    {
        m_DockExceptions.push_back((WorldObjectID)reader->GetValueInt(0));
    }
    else if (reader->IsValue("can_tl"))
    {
        m_CanTradelane = reader->GetValueBool(0);
    }
    else if (reader->IsValue("tlr_exception"))
    {
        TlrException record = {};
        record.FirstRingID = (WorldObjectID)reader->GetValueInt(0);
        record.SecondRingID = (WorldObjectID)reader->GetValueInt(1);
        m_TradelaneExceptions.push_back(record);
    }
    else if (reader->IsValue("rumor"))
    {
        RumorRecord record;
        record.RumorID = (unsigned int)reader->GetValueInt(0);
        record.Count = (unsigned int)reader->GetValueInt(1);
        m_Rumors.push_back(record);
    }
    else
    {
        Stats.LoadValue(reader);
    }
}

// The loader reads the keys after "type".
void CContentPlayerState::RestartRandomMission(INIReader* reader)
{
    char missionType[0x3c];
    std::strncpy(missionType, reader->GetValueString(0), sizeof(missionType));

    RefHandle<CRandomMissionLoader> loader;
    CreateRandomMissionLoader(missionType, loader.GetAddress());

    CRandomMissionData* mission = nullptr;
    if (loader->Load(reader, &mission, m_PlayerID))
    {
        ContentControllerID const controllerID = pub::Controller::Create(
            "content.dll", missionType, mission, pub::Controller::ABOVE_NORMAL);
        JoinMission(controllerID, m_PlayerID, false, 0);
    }
}

// Also restarts a saved random mission. The reader returns to its position.
// Retail: 0x06f483d0
void CContentPlayerState::Load(INIReader* reader)
{
    INIReader::State savedState;
    reader->GetState(savedState);
    while (reader->ReadHeader())
    {
        if (reader->IsHeader("mPlayer"))
        {
            while (reader->ReadValue())
                LoadValue(reader);
        }
        else if (reader->IsHeader("RandomMission"))
        {
            while (reader->ReadValue())
            {
                if (reader->IsValue("type"))
                    RestartRandomMission(reader);
            }
        }
    }

    RecalculateRank();
    reader->SetState(savedState);
}

// Retail: 0x06f47a30
void CContentPlayerState::SetMissionNumber(unsigned int missionNumber, bool advanceRank)
{
    if (advanceRank)
    {
        switch (missionNumber)
        {
        case STORY_CHAPTER_MISSION01B:
        case STORY_CHAPTER_FREETIME_01_02:
        case STORY_CHAPTER_MISSION02:
        case STORY_CHAPTER_FREETIME_02_03:
        case STORY_CHAPTER_MISSION03:
        case STORY_CHAPTER_FREETIME_03_04:
        case STORY_CHAPTER_MISSION04:
        case STORY_CHAPTER_FREETIME_04_05:
        case STORY_CHAPTER_MISSION05:
        case STORY_CHAPTER_FREETIME_05_06:
        case STORY_CHAPTER_MISSION06:
        case STORY_CHAPTER_MISSION07:
        case STORY_CHAPTER_FREETIME_07_08:
        case STORY_CHAPTER_MISSION08:
        case STORY_CHAPTER_FREETIME_08_09:
        case STORY_CHAPTER_MISSION09:
        case STORY_CHAPTER_MISSION10:
        case STORY_CHAPTER_COMPLETE:
        {
            int rank;
            pub::Player::GetRank(m_PlayerID, rank);
            pub::Player::SetRank(m_PlayerID, rank + 1);
            break;
        }
        default:
            break;
        }
    }

    m_MissionNumber = missionNumber;
}
