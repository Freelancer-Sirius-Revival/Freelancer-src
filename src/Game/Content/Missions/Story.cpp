// The "Story" controller: the per-player campaign controller that creates the story mission
// controller of the current chapter, advances the campaign and saves and loads its progress.
//
// Retail: Content.dll.

#include "Core/ContentInternal.h"
#include "Core/StaticIDs.h"
#include "Core/ContentPlayerState.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Common/DecompExtended.h"

#include <cstdio>
#include <cstring>
#include <new>
#include <string.h>

// Types and helpers local to this file.
namespace
{
    // next_mission_worth has one entry per mission. Saves use the intervening
    // story stage as MissionNum. The last entry marks the end of the campaign.
    constexpr int STORY_WORTH_CHAPTER_COUNT = 13;
    StoryChapter const STORY_WORTH_CHAPTERS[STORY_WORTH_CHAPTER_COUNT] = {
        STORY_CHAPTER_FREETIME_01_02, STORY_CHAPTER_FREETIME_02_03, STORY_CHAPTER_FREETIME_03_04,
        STORY_CHAPTER_FREETIME_04_05, STORY_CHAPTER_FREETIME_05_06, STORY_CHAPTER_FREETIME_06_07,
        STORY_CHAPTER_FREETIME_07_08, STORY_CHAPTER_FREETIME_08_09, STORY_CHAPTER_FREETIME_09_10,
        STORY_CHAPTER_FREETIME_10_11, STORY_CHAPTER_FREETIME_11_12, STORY_CHAPTER_FREETIME_12_13,
        STORY_CHAPTER_COMPLETE,
    };
    float s_WorthGainByChapter[STORY_CHAPTER_COMPLETE + 1] = {};
    constexpr float NO_WORTH_TARGET = -1.0f;

    int s_NextMissionWorth[STORY_WORTH_CHAPTER_COUNT] = {3500,  5200,  7000,  10000, 16000,
                                                         0,     36000, 30000, 0,     0,
                                                         0,     0,     0};

    // Buying a ship in chapters 15 to 22 sets the player's reputation with
    // s_ShipPurchaseReputationGroup to s_ShipPurchaseReputation.
    bool s_ShipPurchaseSetsReputation = true;
    char s_ShipPurchaseReputationGroup[0x40] = "gd_bh_grp";
    float s_ShipPurchaseReputation = -0.2f;

    const DecompExtended::Key STORY_KEYS[] = {
        DecompExtended::IntList("Story", "next_mission_worth", s_NextMissionWorth, nullptr,
                              "3500, 5200, 7000, 10000, 16000, 0, 36000, 30000, 0, 0, 0, 0, 0",
                              DecompExtended::SIDE_SERVER, "credits",
                              "Net worth to gain after each of the 13 missions. Only missions "
                              "1 to 5, 7 and 8 use these values. Set a gain to 0 to skip the "
                              "wait on completion or when loading a save between missions.")
            .Range(0.0, 100000000.0),
        DecompExtended::Bool("Story", "ship_purchase_sets_reputation",
                           &s_ShipPurchaseSetsReputation, true, DecompExtended::SIDE_SERVER,
                           "Buying a ship in story chapters 15 to 22 sets the player's "
                           "reputation with ship_purchase_reputation_group to "
                           "ship_purchase_reputation (once); joining chapter 23 sets it "
                           "regardless."),
        DecompExtended::Text("Story", "ship_purchase_reputation_group",
                           s_ShipPurchaseReputationGroup, "gd_bh_grp", DecompExtended::SIDE_SERVER,
                           "Faction affected by ship_purchase_sets_reputation and the "
                           "chapter 23 reputation change. Unknown nicknames have no effect."),
        DecompExtended::Float("Story", "ship_purchase_reputation", &s_ShipPurchaseReputation,
                            -0.2f, DecompExtended::SIDE_SERVER, "feeling",
                            "Reputation the player gets with ship_purchase_reputation_group.")
            .Range(-1.0, 1.0),
    };

    DecompExtended::Registration s_StoryKeysRegistration(STORY_KEYS);

    // CStory save and load share this process-wide flag.
    unsigned char s_StoryDebugFlag = 0;

    // The last campaign controller created by CStory.
    unsigned int s_StoryMissionController = 0;


    class CStory : public IDLL, public IStoryMissionEvents
    {
    public:
        CStory(unsigned int const* inControllerID,
               pub::Controller::CStoryCreateParms const* parms);
        ~CStory() override;

        void HandleMessage(pub::Controller::Message messageID, void const* messageParms) override;
        void OnMissionEvent(unsigned int eventKind, unsigned int chapter,
                            unsigned int controllerToDestroy) override;

    private:
        bool TrySkipFreeTime();
        void AdvanceMission();
        void OnSave(FILE* file);
        void OnLoad(INIReader* reader);
        void StartMission(unsigned int chapter, char const* newMissionName);
        void FinishMission(unsigned int controllerToDestroy, unsigned int nextChapter);
        void SetMissionChapter(unsigned int chapter, unsigned int advanceRank);
        double GetPlayerWorth() const;
        void SetNextRankWorth(unsigned int chapter);
        void StartMissionController();
        void SetShipBoughtReputation();

        unsigned int m_ControllerID;
        unsigned int m_PlayerID;
        int m_Chapter;
        float m_RequiredWorth;  // absolute target saved as delta_worth
        bool m_ShipBought;
        char m_MissionName[0x20];
    };

    // Retail: 0x06ea5e10
    CStory::CStory(unsigned int const* inControllerID,
                   pub::Controller::CStoryCreateParms const* parms)
        : m_ControllerID(*inControllerID)
    {
        for (int index = 0; index < STORY_WORTH_CHAPTER_COUNT; ++index)
            s_WorthGainByChapter[STORY_WORTH_CHAPTERS[index]] = (float)s_NextMissionWorth[index];

        m_PlayerID = parms->PlayerID;
        m_Chapter = STORY_CHAPTER_BASE_RANK;
        CContentPlayerState* playerState = FindContentPlayerState(m_PlayerID);
        if (playerState != nullptr)
            playerState->SetMissionNumber(STORY_CHAPTER_BASE_RANK, 0);

        m_RequiredWorth = NO_WORTH_TARGET;
        m_ShipBought = false;
        strncpy(m_MissionName, "No_Mission", sizeof(m_MissionName));
        pub::Player::SetMoneyNeededToNextRank(m_PlayerID, 0);
        pub::Controller::SetHeartbeatInterval(m_ControllerID, 5.0f);
    }

    // Retail: 0x06ea5f80
    CStory::~CStory() = default;

    // Retail: 0x06ea6d00
    void CStory::SetMissionChapter(unsigned int chapter, unsigned int advanceRank)
    {
        m_Chapter = (int)chapter;
        CContentPlayerState* playerState = FindContentPlayerState(m_PlayerID);
        if (playerState != nullptr)
            playerState->SetMissionNumber(chapter, advanceRank);
    }

    // Only these chapters normally wait for the player to earn money. The other
    // transitions start their own mission directly in OnMissionEvent.
    bool CStory::TrySkipFreeTime()
    {
        switch (m_Chapter)
        {
        case STORY_CHAPTER_FREETIME_01_02:
        case STORY_CHAPTER_FREETIME_02_03:
        case STORY_CHAPTER_FREETIME_03_04:
        case STORY_CHAPTER_FREETIME_04_05:
        case STORY_CHAPTER_FREETIME_05_06:
        case STORY_CHAPTER_FREETIME_07_08:
        case STORY_CHAPTER_FREETIME_08_09:
            break;
        default:
            return false;
        }
        if (s_WorthGainByChapter[m_Chapter] != 0.0f)
            return false;

        // The outgoing mission has already sent PLAYER_MISSION_CHANGED. Check now
        // and leave a zero target pending if another mission is still active.
        m_RequiredWorth = 0.0f;
        AdvanceMission();
        return true;
    }

    double CStory::GetPlayerWorth() const
    {
        int cash = 0;
        float assetValue = 0.0f;
        pub::Player::InspectCash(m_PlayerID, cash);
        pub::Player::GetAssetValue(m_PlayerID, assetValue);
        return (double)cash + assetValue;
    }

    void CStory::SetNextRankWorth(unsigned int chapter)
    {
        if (TrySkipFreeTime())
            return;

        // The HUD truncates the full sum. Saves store the target rounded to float.
        double const target = GetPlayerWorth() + s_WorthGainByChapter[chapter];
        m_RequiredWorth = (float)target;
        pub::Player::SetMoneyNeededToNextRank(m_PlayerID, (int)target);
    }

    // Joining Mission 7 applies the same reputation change as the earlier ship purchase.
    void CStory::SetShipBoughtReputation()
    {
        m_ShipBought = true;
        int vibeHandle = -1;
        unsigned int groupID = NO_AFFILIATION;
        pub::Player::GetRep(m_PlayerID, vibeHandle);
        pub::Reputation::GetReputationGroup(groupID, s_ShipPurchaseReputationGroup);
        pub::Reputation::SetReputation(vibeHandle, groupID, s_ShipPurchaseReputation);
    }

    // Clear the worth requirement and advance the chapter before starting the new controller.
    // Retail: 0x06ea6ba0
    void CStory::StartMission(unsigned int chapter, char const* newMissionName)
    {
        strncpy(m_MissionName, newMissionName, sizeof(m_MissionName));
        m_RequiredWorth = NO_WORTH_TARGET;
        pub::Player::SetMoneyNeededToNextRank(m_PlayerID, 0);
        SetMissionChapter(chapter, 1);
        StartMissionController();
    }

    void CStory::StartMissionController()
    {
        CStoryMissionCreateParms createParms;
        createParms.PlayerID = m_PlayerID;
        createParms.StoryEvents = this;
        s_StoryMissionController = pub::Controller::Create(
            "Content.dll", m_MissionName, &createParms, pub::Controller::ABOVE_NORMAL);
        pub::Controller::_SendMessage(s_StoryMissionController, pub::Controller::Message::MISSION_START, nullptr);
    }

    // Destroy the outgoing controller before updating rank or setting the next worth target.
    // Retail: 0x06ea6c70
    void CStory::FinishMission(unsigned int controllerToDestroy, unsigned int nextChapter)
    {
        strcpy(m_MissionName, "No_Mission");
        pub::Controller::Destroy(controllerToDestroy);
        SetMissionChapter(nextChapter, 1);

        CContentPlayerState* playerState = FindContentPlayerState(m_PlayerID);
        if (playerState == nullptr)
            return;
        if (nextChapter == STORY_CHAPTER_COMPLETE)
        {
            playerState->RecalculateRank();
            return;
        }
        SetNextRankWorth(nextChapter);
    }

    // Start the next chapter only once the player meets the worth target and has no live mission.
    // Retail: 0x06ea5f90
    void CStory::AdvanceMission()
    {
        CContentPlayerState* playerState = FindContentPlayerState(m_PlayerID);
        if (playerState == nullptr)
            return;

        if (m_RequiredWorth != 0.0f && GetPlayerWorth() < (double)m_RequiredWorth)
            return;

        if ((playerState->GetLiveMission() & ID_VALUE_MASK) != 0)
            return;

        switch (m_Chapter)
        {
        case STORY_CHAPTER_FREETIME_01_02:
            StartMission(STORY_CHAPTER_MISSION02, "Mission_02");
            break;
        case STORY_CHAPTER_FREETIME_02_03:
            StartMission(STORY_CHAPTER_MISSION03, "Mission_03");
            break;
        case STORY_CHAPTER_FREETIME_03_04:
            StartMission(STORY_CHAPTER_MISSION04, "Mission_04");
            break;
        case STORY_CHAPTER_FREETIME_04_05:
            StartMission(STORY_CHAPTER_MISSION05, "Mission_05");
            break;
        case STORY_CHAPTER_FREETIME_05_06:
            StartMission(STORY_CHAPTER_MISSION06, "Mission_06");
            break;
        case STORY_CHAPTER_FREETIME_06_07:
            StartMission(STORY_CHAPTER_MISSION07, "Mission_07");
            break;
        case STORY_CHAPTER_FREETIME_07_08:
            StartMission(STORY_CHAPTER_MISSION08, "Mission_08");
            break;
        case STORY_CHAPTER_FREETIME_08_09:
            StartMission(STORY_CHAPTER_MISSION09, "Mission_09");
            break;
        case STORY_CHAPTER_FREETIME_09_10:
            StartMission(STORY_CHAPTER_MISSION10, "Mission_10");
            break;
        case STORY_CHAPTER_FREETIME_10_11:
            StartMission(STORY_CHAPTER_MISSION11, "Mission_11");
            break;
        case STORY_CHAPTER_FREETIME_11_12:
            StartMission(STORY_CHAPTER_MISSION12, "Mission_12");
            break;
        case STORY_CHAPTER_FREETIME_12_13:
            StartMission(STORY_CHAPTER_MISSION13, "Mission_13");
            break;
        default:
            break;
        }
    }

    // Some chapters start the next mission immediately, without waiting for a worth change.
    // Retail: 0x06ea6280
    void CStory::OnMissionEvent(unsigned int eventKind, unsigned int chapter,
                                unsigned int controllerToDestroy)
    {
        if (eventKind == STORY_MISSION_EVENT_JOINED)
        {
            SetMissionChapter(chapter, 1);
            if (chapter == STORY_CHAPTER_MISSION07_ACCEPTED)
                SetShipBoughtReputation();
            return;
        }
        if (eventKind != STORY_MISSION_EVENT_SUCCEEDED)
            return;

        switch (chapter)
        {
        case STORY_CHAPTER_MISSION01A_ACCEPTED:
            // Advance through the loaded stage for rank, then accept 01b immediately.
            pub::Controller::Destroy(controllerToDestroy);
            SetMissionChapter(STORY_CHAPTER_MISSION01B, 1);
            SetMissionChapter(STORY_CHAPTER_MISSION01B_ACCEPTED, 1);
            strcpy(m_MissionName, "Mission_01b");
            StartMissionController();
            break;
        case STORY_CHAPTER_MISSION01B_ACCEPTED:
            FinishMission(controllerToDestroy, STORY_CHAPTER_FREETIME_01_02);
            break;
        case STORY_CHAPTER_MISSION02_ACCEPTED:
            FinishMission(controllerToDestroy, STORY_CHAPTER_FREETIME_02_03);
            break;
        case STORY_CHAPTER_MISSION03_ACCEPTED:
            FinishMission(controllerToDestroy, STORY_CHAPTER_FREETIME_03_04);
            break;
        case STORY_CHAPTER_MISSION04_ACCEPTED:
            FinishMission(controllerToDestroy, STORY_CHAPTER_FREETIME_04_05);
            break;
        case STORY_CHAPTER_MISSION05_ACCEPTED:
            FinishMission(controllerToDestroy, STORY_CHAPTER_FREETIME_05_06);
            break;
        case STORY_CHAPTER_MISSION06_ACCEPTED:
            FinishMission(controllerToDestroy, STORY_CHAPTER_FREETIME_06_07);
            StartMission(STORY_CHAPTER_MISSION07, "Mission_07");
            break;
        case STORY_CHAPTER_MISSION07_ACCEPTED:
            FinishMission(controllerToDestroy, STORY_CHAPTER_FREETIME_07_08);
            break;
        case STORY_CHAPTER_MISSION08_ACCEPTED:
            FinishMission(controllerToDestroy, STORY_CHAPTER_FREETIME_08_09);
            break;
        case STORY_CHAPTER_MISSION09_ACCEPTED:
            FinishMission(controllerToDestroy, STORY_CHAPTER_FREETIME_09_10);
            StartMission(STORY_CHAPTER_MISSION10, "Mission_10");
            break;
        case STORY_CHAPTER_MISSION10_ACCEPTED:
            FinishMission(controllerToDestroy, STORY_CHAPTER_FREETIME_10_11);
            StartMission(STORY_CHAPTER_MISSION11, "Mission_11");
            break;
        case STORY_CHAPTER_MISSION11_ACCEPTED:
            FinishMission(controllerToDestroy, STORY_CHAPTER_FREETIME_11_12);
            StartMission(STORY_CHAPTER_MISSION12, "Mission_12");
            break;
        case STORY_CHAPTER_MISSION12_ACCEPTED:
            FinishMission(controllerToDestroy, STORY_CHAPTER_FREETIME_12_13);
            StartMission(STORY_CHAPTER_MISSION13, "Mission_13");
            break;
        case STORY_CHAPTER_MISSION13_ACCEPTED:
            FinishMission(controllerToDestroy, STORY_CHAPTER_COMPLETE);
            break;
        default:
            break;
        }
    }

    // Write Mission before MissionNum so OnLoad creates the controller before sending PLAYER_LOAD.
    // Retail: 0x06ea6830
    void CStory::OnSave(FILE* file)
    {
        fprintf(file, "[%s]\n", "StoryInfo");
        fprintf(file, "%s = %s\n", "ship_bought", m_ShipBought ? "true" : "false");
        if (m_Chapter != STORY_CHAPTER_BASE_RANK || _stricmp(m_MissionName, "No_Mission") != 0)
        {
            fprintf(file, "%s = %s\n", "Mission", m_MissionName);
            fprintf(file, "%s = %d\n", "MissionNum", m_Chapter);
            fprintf(file, "%s = %f\n", "delta_worth", (double)m_RequiredWorth);
        }
        fprintf(file, "%s = %d\n", "debug", s_StoryDebugFlag != 0 ? 1 : 0);
    }

    // A saved mission restores its triggers before MISSION_START. A free-flight
    // save only restores the chapter and the target for the next mission.
    // Retail: 0x06ea6900
    void CStory::OnLoad(INIReader* reader)
    {
        INIReader::State savedState;
        reader->GetState(savedState);
        reader->Reset();

        m_Chapter = STORY_CHAPTER_BASE_RANK;
        CContentPlayerState* playerState = FindContentPlayerState(m_PlayerID);
        if (playerState != nullptr)
            playerState->SetMissionNumber(STORY_CHAPTER_BASE_RANK, 0);

        while (reader->ReadHeader())
        {
            if (!reader->IsHeader("StoryInfo") || !reader->ReadValue())
                continue;
            do
            {
                if (reader->IsValue("Mission"))
                {
                    strncpy(m_MissionName, reader->GetValueString(0), sizeof(m_MissionName) - 1);
                    m_MissionName[sizeof(m_MissionName) - 1] = '\0';
                    if (_stricmp(m_MissionName, "No_Mission") != 0)
                    {
                        CStoryOnLoadCreateParms createParms;
                        if (_stricmp(m_MissionName, "GenericMission") == 0)
                        {
                            strncpy(createParms.GenericMissionPath, reader->GetValueString(1),
                                    sizeof(createParms.GenericMissionPath) - 1);
                            createParms.GenericMissionPath[sizeof(createParms.GenericMissionPath) - 1] = '\0';
                        }
                        createParms.PlayerID = m_PlayerID;
                        createParms.StoryEvents = this;
                        s_StoryMissionController = pub::Controller::Create(
                            "Content.dll", m_MissionName, &createParms, pub::Controller::NORMAL);
                    }
                }
                else if (reader->IsValue("MissionNum"))
                {
                    m_Chapter = reader->GetValueInt(0);
                    CContentPlayerState* missionPlayerState = FindContentPlayerState(m_PlayerID);
                    if (missionPlayerState != nullptr)
                    {
                        missionPlayerState->SetMissionNumber((unsigned int)m_Chapter, 0);
                    }
                    if ((s_StoryMissionController & ID_VALUE_MASK) != 0)
                    {
                        pub::Controller::PlayerLoadMessage loadMessage;
                        loadMessage.PlayerID = m_PlayerID;
                        loadMessage.Reader = reader;
                        pub::Controller::_SendMessage(s_StoryMissionController, pub::Controller::Message::PLAYER_LOAD, &loadMessage);
                        pub::Controller::_SendMessage(s_StoryMissionController, pub::Controller::Message::MISSION_START, nullptr);
                    }
                }
                else if (reader->IsValue("delta_worth"))
                {
                    m_RequiredWorth = reader->GetValueFloat(0);
                    pub::Player::SetMoneyNeededToNextRank(m_PlayerID, (int)m_RequiredWorth);
                }
                else if (reader->IsValue("ship_bought"))
                {
                    m_ShipBought = reader->GetValueBool(0);
                }
                else if (reader->IsValue("debug"))
                {
                    s_StoryDebugFlag = reader->GetValueBool(0) ? 1 : 0;
                }
            } while (reader->ReadValue());
        }
        reader->SetState(savedState);

        // Older saves can still hold an absolute target for a zero-gain chapter.
        if (m_RequiredWorth != NO_WORTH_TARGET && _stricmp(m_MissionName, "No_Mission") == 0)
            TrySkipFreeTime();
    }

    // Recheck the worth target when the player's worth changes or the live mission ends.
    // Retail: 0x06ea6120
    void CStory::HandleMessage(pub::Controller::Message messageID, void const* messageParms)
    {
        switch (messageID)
        {
        case pub::Controller::Message::PLAYER_WORTH_CHANGED:
            if (m_RequiredWorth != NO_WORTH_TARGET && m_Chapter != STORY_CHAPTER_COMPLETE &&
                *static_cast<unsigned int const*>(messageParms) == m_PlayerID)
                AdvanceMission();
            break;
        case pub::Controller::Message::PLAYER_SAVE:
        {
            pub::Controller::PlayerSaveMessage const* const save =
                static_cast<pub::Controller::PlayerSaveMessage const*>(messageParms);
            if (save->PlayerID == m_PlayerID)
                OnSave(save->File);
            break;
        }
        case pub::Controller::Message::PLAYER_LOAD:
        {
            pub::Controller::PlayerLoadMessage const* const load =
                static_cast<pub::Controller::PlayerLoadMessage const*>(messageParms);
            if (load->PlayerID == m_PlayerID)
                OnLoad(load->Reader);
            break;
        }
        case pub::Controller::Message::PLAYER_SHIP_ARCH_SET:
            if (FindContentPlayerState(m_PlayerID) != nullptr &&
                m_Chapter >= STORY_CHAPTER_FREETIME_04_05 && m_Chapter < STORY_CHAPTER_MISSION07_ACCEPTED &&
                m_PlayerID == *static_cast<unsigned int const*>(messageParms) && !m_ShipBought)
            {
                if (s_ShipPurchaseSetsReputation)
                    SetShipBoughtReputation();
                else
                    m_ShipBought = true;
            }
            break;
        case pub::Controller::Message::PLAYER_MISSION_CHANGED:
        {
            pub::Controller::PlayerMissionChangedMessage const* const changed =
                static_cast<pub::Controller::PlayerMissionChangedMessage const*>(messageParms);
            if (m_RequiredWorth != NO_WORTH_TARGET && m_Chapter != STORY_CHAPTER_COMPLETE &&
                changed->PlayerID == m_PlayerID && (changed->MissionControllerID & ID_VALUE_MASK) == 0)
                AdvanceMission();
            break;
        }
        default:
            break;
        }
    }
} // namespace

IDLL* CreateStory(char const* /*Name*/, unsigned int controllerID, void const* parms)
{
    return new (std::nothrow) CStory(
        &controllerID, static_cast<pub::Controller::CStoryCreateParms const*>(parms));
}
