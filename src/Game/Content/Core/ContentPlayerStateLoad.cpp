// Per-player content state, load half: [mPlayer] loading, the toughness scale and rank
// recalculation, and the mission number.
//
// The rest of the player state (construction, save, access checks) is in ContentPlayerState.cpp.
// The class is declared in ContentPlayerState.h.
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

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <new>
#include <vector>

// Types and helpers local to this file.
namespace
{
    // One ptough_graph_pt element: experience (worth) and rank.
    struct PlayerToughPt
    {
        int Experience;
        int Toughness;
    };

    // The [PlayerToughnessScale] points, filled by LoadPlayerToughnessScale and read by
    // RecalculateRank.
    std::vector<PlayerToughPt> s_PlayerToughnessScale;

    // The highest rank a ptough_graph_pt line gives.
    int s_RankMaxLevel = 40;
    // RecalculateRank sets the player's rank and the money to the next rank from the worth.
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
    // The points s_PlayerToughnessScale has room for before the first [PlayerToughnessScale].
    constexpr std::size_t TOUGHNESS_SCALE_INITIAL_CAPACITY = 0x29;
    // Multiplayer appends worth thresholds until one reaches this worth.
    constexpr int MULTIPLAYER_MAX_RANK_WORTH = 999999999;
    // The money needed to the next rank when no higher rank has a worth threshold.
    constexpr int NO_NEXT_RANK_MONEY_NEEDED = 0x7fffffff;
} // namespace

// Called by CContentPlayerState::Load for unhandled [mPlayer] keys.
// Retail: 0x06f49780
void ContentPlayerStats::LoadValue(INIReader* reader)
{
    if (reader->IsValue("ship_type_killed"))
    {
        int count = reader->GetValueInt(1);
        unsigned int shipType = (unsigned int)reader->GetValueInt(0);
        ShipTypesKilled.emplace(shipType, count);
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
        AppendUnique(&SystemsVisited, (unsigned int)reader->GetValueInt(0));
        return;
    }
    if (reader->IsValue("base_visited"))
    {
        AppendUnique(&BasesVisited, (unsigned int)reader->GetValueInt(0));
        return;
    }
    if (reader->IsValue("holes_visited"))
    {
        AppendUnique(&HolesVisited, (unsigned int)reader->GetValueInt(0));
    }
}

// Keep worth thresholds in nondecreasing unsigned order. Multiplayer extends
// the table by one eighth of the previous threshold at each step.
// Retail: 0x06f49c50
void LoadPlayerToughnessScale(INIReader* reader)
{
    int maxExperience = 0;
    if (reader->ReadHeader())
    {
        for (;;)
        {
            if (reader->IsHeader("PlayerToughnessScale"))
            {
                if (s_PlayerToughnessScale.capacity() < TOUGHNESS_SCALE_INITIAL_CAPACITY)
                    s_PlayerToughnessScale.reserve(TOUGHNESS_SCALE_INITIAL_CAPACITY);

                while (reader->ReadValue())
                {
                    if (!reader->IsValue("ptough_graph_pt"))
                        continue;

                    int experience = reader->GetValueInt(0);
                    int toughness = reader->GetValueInt(1);
                    if ((unsigned int)experience <
                        (unsigned int)maxExperience)
                        experience = maxExperience;
                    maxExperience = experience;

                    if (toughness > s_RankMaxLevel)
                        toughness = s_RankMaxLevel;
                    else if (toughness < 1)
                        toughness = 1;

                    PlayerToughPt point;
                    point.Experience = experience;
                    point.Toughness = toughness;
                    s_PlayerToughnessScale.push_back(point);
                }
                break;
            }

            if (!reader->ReadHeader())
                break;
        }
    }

    // The extrapolation fill is skipped when SinglePlayer() is true.
    if (SinglePlayer())
        return;

    while (maxExperience < MULTIPLAYER_MAX_RANK_WORTH)
    {
        maxExperience = maxExperience + (maxExperience / 8);

        PlayerToughPt point;
        point.Experience = maxExperience;
        point.Toughness = (int)s_PlayerToughnessScale.size();
        s_PlayerToughnessScale.push_back(point);
    }
}

// Reputation rank follows the worth table. After the story, update the money
// needed for the next player rank and allow promotions only.
// Retail: 0x06f49440
void CContentPlayerState::RecalculateRank()
{
    int cash = 0;
    float assetValue = 0.0f;
    pub::Player::InspectCash(m_PlayerID, cash);
    pub::Player::GetAssetValue(m_PlayerID, assetValue);
    unsigned int worth = (unsigned int)(
        (int)((double)cash + (double)assetValue));

    float nextThreshold = 0.0f;
    unsigned int tableRank = 0;

    PlayerToughPt const* begin =
        s_PlayerToughnessScale.empty() ? nullptr : &s_PlayerToughnessScale[0];
    PlayerToughPt const* end = begin + s_PlayerToughnessScale.size();
    PlayerToughPt const* lastAtOrBelow = begin;
    PlayerToughPt const* cursor = begin;

    if (begin != end)
    {
        while (cursor != end)
        {
            if ((unsigned int)cursor->Experience > worth)
            {
                nextThreshold =
                    (float)(unsigned int)cursor->Experience;
                break;
            }
            lastAtOrBelow = cursor;
            ++cursor;
        }

        if (!s_RankFromWorth && lastAtOrBelow != cursor)
            return;
        if (lastAtOrBelow != cursor)
            tableRank = (unsigned int)lastAtOrBelow->Toughness;
        else
            tableRank = 0;
    }

    int reputationID = m_Reputation;
    pub::Reputation::SetRank(reputationID, (float)tableRank);

    if (m_MissionNumber != STORY_CHAPTER_COMPLETE)
        return;

    int playerRank = 0;
    pub::Player::GetRank(m_PlayerID, playerRank);
    unsigned int currentRank = (unsigned int)playerRank;

    int moneyNeeded = NO_NEXT_RANK_MONEY_NEEDED;
    if (tableRank < currentRank)
    {
        unsigned int wantedRank = currentRank + 1;
        PlayerToughPt const* found = nullptr;
        for (PlayerToughPt const* entry = begin; entry != end; ++entry)
        {
            if ((unsigned int)entry->Toughness == wantedRank)
            {
                found = entry;
                break;
            }
        }
        if (found != nullptr)
        {
            nextThreshold =
                (float)(unsigned int)found->Experience;
            if (nextThreshold != 0.0f)
            {
                // The difference stays on the x87 stack (double, not float).
                double remainder = (double)nextThreshold - (double)worth;
                if (remainder < 1.0)
                    remainder = 1.0;
                moneyNeeded = (int)remainder;
            }
        }
    }
    else if (nextThreshold != 0.0f)
    {
        double remainder = (double)nextThreshold - (double)worth;
        if (remainder < 1.0)
            remainder = 1.0;
        moneyNeeded = (int)remainder;
    }

    pub::Player::SetMoneyNeededToNextRank(m_PlayerID, moneyNeeded);
    if (tableRank > currentRank)
        pub::Player::SetRank(m_PlayerID, (int)tableRank);
}

// Restore player records and restart saved random missions. Return the reader
// to its original position for the other loaders.
// Retail: 0x06f483d0
void CContentPlayerState::Load(INIReader* reader)
{
    // Both collections are empty after construction; the loader still erases them before
    // scanning.
    m_Vnpcs.clear();
    m_Rumors.clear();

    INIReader::State savedState;
    reader->GetState(savedState);
    while (reader->ReadHeader())
    {
        if (reader->IsHeader("mPlayer"))
        {
            while (reader->ReadValue())
            {
                if (reader->IsValue("locked_gate"))
                {
                    RegisterContentGateLock(m_PlayerID,
                                            (unsigned int)reader->GetValueInt(0));
                }
                else if (reader->IsValue("vnpc"))
                {
                    VnpcRecord record;
                    record.NpcID = (unsigned int)reader->GetValueInt(1);
                    record.MissionState = (unsigned int)reader->GetValueInt(3);
                    record.TalkCount = (unsigned int)reader->GetValueInt(2);
                    record.BaseID = (unsigned int)reader->GetValueInt(0);
                    m_Vnpcs.push_back(record);
                }
                else if (reader->IsValue("can_dock"))
                {
                    m_CanDock = reader->GetValueBool(0) ? 1 : 0;
                }
                else if (reader->IsValue("dock_exception"))
                {
                    m_DockExceptions.push_back(
                        (unsigned int)reader->GetValueInt(0));
                }
                else if (reader->IsValue("can_tl"))
                {
                    m_CanTradelane = reader->GetValueBool(0) ? 1 : 0;
                }
                else if (reader->IsValue("tlr_exception"))
                {
                    TlrException record = {};
                    record.FirstRingID = (unsigned int)reader->GetValueInt(0);
                    record.SecondRingID = (unsigned int)reader->GetValueInt(1);
                    m_TradelaneExceptions.push_back(record);
                }
                else if (reader->IsValue("rumor"))
                {
                    RumorRecord record;
                    record.Count = (unsigned int)reader->GetValueInt(1);
                    record.RumorID = (unsigned int)reader->GetValueInt(0);
                    m_Rumors.push_back(record);
                }
                else
                {
                    Stats.LoadValue(reader);
                }
            }
        }
        else if (reader->IsHeader("RandomMission"))
        {
            // The type string is copied, then ignored by CreateRandomMissionLoader.
            while (reader->ReadValue())
            {
                if (!reader->IsValue("type"))
                    continue;

                char missionType[0x3c];
                std::strncpy(missionType, reader->GetValueString(0), sizeof(missionType));

                // CreateRandomMissionLoader always produces a loader.
                CRandomMissionLoader* loader = nullptr;
                CreateRandomMissionLoader(missionType, &loader);

                CRandomMissionData* mission = nullptr;
                if (loader->Load(reader, &mission, m_PlayerID))
                {
                    unsigned int controllerID = pub::Controller::Create(
                        "content.dll", missionType, mission, pub::Controller::ABOVE_NORMAL);
                    m_LiveMissionID = controllerID;

                    pub::Controller::PlayerMissionChangedMessage attachMessage;
                    attachMessage.MissionControllerID = controllerID;
                    attachMessage.PlayerID = m_PlayerID;
                    unsigned int broadcastFlid = 0;
                    pub::Controller::_SendMessage(broadcastFlid,
                                                  pub::Controller::Message::PLAYER_MISSION_CHANGED,
                                                  &attachMessage);
                    pub::Player::SetMsnID(m_PlayerID, controllerID, m_PlayerID, false,
                                         0);
                }

                loader->Release();
            }
        }
    }

    RecalculateRank();
    reader->SetState(savedState);
}

// Only the low byte of advanceRank requests a rank increase at a chapter boundary.
// Retail: 0x06f47a30
void CContentPlayerState::SetMissionNumber(unsigned int missionNumber, unsigned int advanceRank)
{
    if ((advanceRank & 0xff) != 0)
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
