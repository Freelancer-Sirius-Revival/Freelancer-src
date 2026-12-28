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
#include "Decomp/TextBuffer.h"

#include <cstdio>
#include <cstring>
#include <new>
#include <string.h>

using pub::Controller::Message;
using pub::Controller::ReadMessage;
using pub::Controller::SendTo;

namespace
{
    struct CampaignStep
    {
        StoryChapter Completed;      // the mission that has succeeded
        StoryChapter FreeTime;       // the stage after it
        StoryChapter NextMission;
        char const* NextController;
        bool WaitsForWorth;          // false starts the next mission at once
    };

    // The mission of a save without a mission controller.
    constexpr char const* NO_MISSION_NAME = "No_Mission";

    // Mission 01A leads to 01B without a stage between them, and nothing follows mission 13:
    // CStory::OnMissionEvent.
    CampaignStep const CAMPAIGN[] = {
        {STORY_CHAPTER_MISSION01B_ACCEPTED, STORY_CHAPTER_FREETIME_01_02, STORY_CHAPTER_MISSION02,
         "Mission_02", true},
        {STORY_CHAPTER_MISSION02_ACCEPTED, STORY_CHAPTER_FREETIME_02_03, STORY_CHAPTER_MISSION03,
         "Mission_03", true},
        {STORY_CHAPTER_MISSION03_ACCEPTED, STORY_CHAPTER_FREETIME_03_04, STORY_CHAPTER_MISSION04,
         "Mission_04", true},
        {STORY_CHAPTER_MISSION04_ACCEPTED, STORY_CHAPTER_FREETIME_04_05, STORY_CHAPTER_MISSION05,
         "Mission_05", true},
        {STORY_CHAPTER_MISSION05_ACCEPTED, STORY_CHAPTER_FREETIME_05_06, STORY_CHAPTER_MISSION06,
         "Mission_06", true},
        {STORY_CHAPTER_MISSION06_ACCEPTED, STORY_CHAPTER_FREETIME_06_07, STORY_CHAPTER_MISSION07,
         "Mission_07", false},
        {STORY_CHAPTER_MISSION07_ACCEPTED, STORY_CHAPTER_FREETIME_07_08, STORY_CHAPTER_MISSION08,
         "Mission_08", true},
        {STORY_CHAPTER_MISSION08_ACCEPTED, STORY_CHAPTER_FREETIME_08_09, STORY_CHAPTER_MISSION09,
         "Mission_09", true},
        {STORY_CHAPTER_MISSION09_ACCEPTED, STORY_CHAPTER_FREETIME_09_10, STORY_CHAPTER_MISSION10,
         "Mission_10", false},
        {STORY_CHAPTER_MISSION10_ACCEPTED, STORY_CHAPTER_FREETIME_10_11, STORY_CHAPTER_MISSION11,
         "Mission_11", false},
        {STORY_CHAPTER_MISSION11_ACCEPTED, STORY_CHAPTER_FREETIME_11_12, STORY_CHAPTER_MISSION12,
         "Mission_12", false},
        {STORY_CHAPTER_MISSION12_ACCEPTED, STORY_CHAPTER_FREETIME_12_13, STORY_CHAPTER_MISSION13,
         "Mission_13", false},
    };

    // Null for a stage outside the campaign.
    CampaignStep const* FindCampaignStep(StoryChapter CampaignStep::*stage, int chapter)
    {
        for (CampaignStep const& step : CAMPAIGN)
        {
            if (step.*stage == chapter)
                return &step;
        }
        return nullptr;
    }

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
                              "Net worth that the player must gain after each of the 13 missions "
                              "before the story continues. Only the values for missions 1 to 5, 7 "
                              "and 8 are used. 0: story continues at once, also when a save "
                              "between two missions is loaded.")
            .Range(0.0, 100000000.0),
        DecompExtended::Bool("Story", "ship_purchase_sets_reputation",
                           &s_ShipPurchaseSetsReputation, true, DecompExtended::SIDE_SERVER,
                           "First ship purchase between mission 4 and mission 7 (story chapters "
                           "15 to 22) sets the reputation with ship_purchase_reputation_group to "
                           "ship_purchase_reputation. false: purchases do not change it. Start "
                           "of mission 7 (chapter 23) always sets it."),
        DecompExtended::Text("Story", "ship_purchase_reputation_group",
                           s_ShipPurchaseReputationGroup, "gd_bh_grp", DecompExtended::SIDE_SERVER,
                           "Faction for ship_purchase_sets_reputation and for the change at the "
                           "start of mission 7. Unknown nicknames have no effect."),
        DecompExtended::Float("Story", "ship_purchase_reputation", &s_ShipPurchaseReputation,
                            -0.2f, DecompExtended::SIDE_SERVER, "feeling",
                            "Reputation that the player then has with "
                            "ship_purchase_reputation_group.")
            .Range(-1.0, 1.0),
    };

    DecompExtended::Registration s_StoryKeysRegistration(STORY_KEYS);

    // CStory save and load share this process-wide flag.
    bool s_StoryDebugFlag = false;

    // The last campaign controller created by CStory.
    ContentControllerID s_StoryMissionController = NO_CONTROLLER_ID;


    class CStory : public IDLL, public IStoryMissionEvents
    {
    public:
        CStory(ContentControllerID controllerID, pub::Controller::CStoryCreateParms const* parms);
        ~CStory() override;

        void HandleMessage(pub::Controller::Message messageID, void const* messageParms) override;
        void OnMissionEvent(StoryMissionEventKind eventKind, StoryChapter chapter,
                            ContentControllerID controllerToDestroy) override;

    private:
        bool TrySkipFreeTime();
        void AdvanceMission();
        void OnSave(FILE* file);
        void OnLoad(INIReader* reader);
        void LoadMission(INIReader* reader);
        void LoadMissionNumber(INIReader* reader);
        void StartMission(StoryChapter chapter, char const* newMissionName);
        void FinishMission(ContentControllerID controllerToDestroy, StoryChapter nextChapter);
        void SetMissionChapter(StoryChapter chapter);
        double GetPlayerWorth() const;
        void SetNextRankWorth(StoryChapter chapter);
        void StartMissionController();
        void SetShipBoughtReputation();

        ContentControllerID m_ControllerID;
        GameClientID m_PlayerID;
        int m_Chapter;
        float m_RequiredWorth;  // absolute target saved as delta_worth
        bool m_ShipBought;
        char m_MissionName[0x20];
    };

    // Retail: 0x06ea5e10
    CStory::CStory(ContentControllerID controllerID, pub::Controller::CStoryCreateParms const* parms)
        : m_ControllerID(controllerID)
    {
        for (int index = 0; index < STORY_WORTH_CHAPTER_COUNT; ++index)
            s_WorthGainByChapter[STORY_WORTH_CHAPTERS[index]] = (float)s_NextMissionWorth[index];

        m_PlayerID = parms->PlayerID;
        m_Chapter = STORY_CHAPTER_BASE_RANK;
        CContentPlayerState* playerState = FindContentPlayerState(m_PlayerID);
        if (playerState != nullptr)
            playerState->SetMissionNumber(STORY_CHAPTER_BASE_RANK, false);

        m_RequiredWorth = NO_WORTH_TARGET;
        m_ShipBought = false;
        CopyToBuffer(m_MissionName, NO_MISSION_NAME);
        pub::Player::SetMoneyNeededToNextRank(m_PlayerID, 0);
        pub::Controller::SetHeartbeatInterval(m_ControllerID, 5.0f);
    }

    // Retail: 0x06ea5f80
    CStory::~CStory() = default;

    // Retail: 0x06ea6d00
    void CStory::SetMissionChapter(StoryChapter chapter)
    {
        m_Chapter = chapter;
        CContentPlayerState* playerState = FindContentPlayerState(m_PlayerID);
        if (playerState != nullptr)
            playerState->SetMissionNumber(chapter, true);
    }

    // Starts the next mission when the player has nothing to earn first.
    bool CStory::TrySkipFreeTime()
    {
        CampaignStep const* const step = FindCampaignStep(&CampaignStep::FreeTime, m_Chapter);
        if (step == nullptr || !step->WaitsForWorth)
            return false;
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

    void CStory::SetNextRankWorth(StoryChapter chapter)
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
        ReputationGroupID groupID = NO_AFFILIATION;
        pub::Player::GetRep(m_PlayerID, vibeHandle);
        pub::Reputation::GetReputationGroup(groupID, s_ShipPurchaseReputationGroup);
        pub::Reputation::SetReputation(vibeHandle, groupID, s_ShipPurchaseReputation);
    }

    // Retail: 0x06ea6ba0
    void CStory::StartMission(StoryChapter chapter, char const* newMissionName)
    {
        CopyToBuffer(m_MissionName, newMissionName);
        m_RequiredWorth = NO_WORTH_TARGET;
        pub::Player::SetMoneyNeededToNextRank(m_PlayerID, 0);
        SetMissionChapter(chapter);
        StartMissionController();
    }

    void CStory::StartMissionController()
    {
        CStoryMissionCreateParms createParms;
        createParms.PlayerID = m_PlayerID;
        createParms.StoryEvents = this;
        s_StoryMissionController = pub::Controller::Create(
            "Content.dll", m_MissionName, &createParms, pub::Controller::ABOVE_NORMAL);
        pub::Controller::_SendMessage(s_StoryMissionController, Message::MISSION_START, nullptr);
    }

    // The old controller is destroyed before the rank and the worth target change.
    // Retail: 0x06ea6c70
    void CStory::FinishMission(ContentControllerID controllerToDestroy, StoryChapter nextChapter)
    {
        CopyToBuffer(m_MissionName, NO_MISSION_NAME);
        pub::Controller::Destroy(controllerToDestroy);
        SetMissionChapter(nextChapter);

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
        CContentPlayerState const* playerState = FindContentPlayerState(m_PlayerID);
        if (playerState == nullptr)
            return;

        if (m_RequiredWorth != 0.0f && GetPlayerWorth() < (double)m_RequiredWorth)
            return;

        if (IsSetID(playerState->GetLiveMission()))
            return;

        CampaignStep const* const step = FindCampaignStep(&CampaignStep::FreeTime, m_Chapter);
        if (step != nullptr)
            StartMission(step->NextMission, step->NextController);
    }

    // Retail: 0x06ea6280
    void CStory::OnMissionEvent(StoryMissionEventKind eventKind, StoryChapter chapter,
                                ContentControllerID controllerToDestroy)
    {
        if (eventKind == STORY_MISSION_EVENT_JOINED)
        {
            SetMissionChapter(chapter);
            if (chapter == STORY_CHAPTER_MISSION07_ACCEPTED)
                SetShipBoughtReputation();
            return;
        }
        if (eventKind != STORY_MISSION_EVENT_SUCCEEDED)
            return;

        if (chapter == STORY_CHAPTER_MISSION01A_ACCEPTED)
        {
            // Advance through the loaded stage for rank, then accept 01b immediately.
            pub::Controller::Destroy(controllerToDestroy);
            SetMissionChapter(STORY_CHAPTER_MISSION01B);
            SetMissionChapter(STORY_CHAPTER_MISSION01B_ACCEPTED);
            CopyToBuffer(m_MissionName, "Mission_01b");
            StartMissionController();
            return;
        }
        if (chapter == STORY_CHAPTER_MISSION13_ACCEPTED)
        {
            FinishMission(controllerToDestroy, STORY_CHAPTER_COMPLETE);
            return;
        }

        CampaignStep const* const step = FindCampaignStep(&CampaignStep::Completed, chapter);
        if (step == nullptr)
            return;
        FinishMission(controllerToDestroy, step->FreeTime);
        if (!step->WaitsForWorth)
            StartMission(step->NextMission, step->NextController);
    }

    // Write Mission before MissionNum so OnLoad creates the controller before sending PLAYER_LOAD.
    // Retail: 0x06ea6830
    void CStory::OnSave(FILE* file)
    {
        fprintf(file, "[%s]\n", "StoryInfo");
        fprintf(file, "%s = %s\n", "ship_bought", m_ShipBought ? "true" : "false");
        if (m_Chapter != STORY_CHAPTER_BASE_RANK || _stricmp(m_MissionName, NO_MISSION_NAME) != 0)
        {
            fprintf(file, "%s = %s\n", "Mission", m_MissionName);
            fprintf(file, "%s = %d\n", "MissionNum", m_Chapter);
            fprintf(file, "%s = %f\n", "delta_worth", (double)m_RequiredWorth);
        }
        fprintf(file, "%s = %d\n", "debug", s_StoryDebugFlag ? 1 : 0);
    }

    // Creates the controller of the saved mission.
    void CStory::LoadMission(INIReader* reader)
    {
        CopyToBuffer(m_MissionName, reader->GetValueString(0));
        if (_stricmp(m_MissionName, NO_MISSION_NAME) == 0)
            return;

        CStoryOnLoadCreateParms createParms;
        if (_stricmp(m_MissionName, "GenericMission") == 0)
            CopyToBuffer(createParms.GenericMissionPath, reader->GetValueString(1));
        createParms.PlayerID = m_PlayerID;
        createParms.StoryEvents = this;
        s_StoryMissionController = pub::Controller::Create(
            "Content.dll", m_MissionName, &createParms, pub::Controller::NORMAL);
    }

    // A saved mission restores its triggers before MISSION_START.
    void CStory::LoadMissionNumber(INIReader* reader)
    {
        m_Chapter = reader->GetValueInt(0);
        CContentPlayerState* const playerState = FindContentPlayerState(m_PlayerID);
        if (playerState != nullptr)
            playerState->SetMissionNumber((unsigned int)m_Chapter, false);
        if (!IsSetID(s_StoryMissionController))
            return;

        pub::Controller::PlayerLoadMessage loadMessage;
        loadMessage.PlayerID = m_PlayerID;
        loadMessage.Reader = reader;
        SendTo<Message::PLAYER_LOAD>(s_StoryMissionController, loadMessage);
        pub::Controller::_SendMessage(s_StoryMissionController, Message::MISSION_START, nullptr);
    }

    // A free-flight save only restores the chapter and the target for the next mission.
    // Retail: 0x06ea6900
    void CStory::OnLoad(INIReader* reader)
    {
        INIReader::State savedState;
        reader->GetState(savedState);
        reader->Reset();

        m_Chapter = STORY_CHAPTER_BASE_RANK;
        CContentPlayerState* playerState = FindContentPlayerState(m_PlayerID);
        if (playerState != nullptr)
            playerState->SetMissionNumber(STORY_CHAPTER_BASE_RANK, false);

        while (reader->ReadHeader())
        {
            if (!reader->IsHeader("StoryInfo"))
                continue;
            while (reader->ReadValue())
            {
                if (reader->IsValue("Mission"))
                {
                    LoadMission(reader);
                }
                else if (reader->IsValue("MissionNum"))
                {
                    LoadMissionNumber(reader);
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
                    s_StoryDebugFlag = reader->GetValueBool(0);
                }
            }
        }
        reader->SetState(savedState);

        // Older saves can still hold an absolute target for a zero-gain chapter.
        if (m_RequiredWorth != NO_WORTH_TARGET && _stricmp(m_MissionName, NO_MISSION_NAME) == 0)
            TrySkipFreeTime();
    }

    // Retail: 0x06ea6120
    void CStory::HandleMessage(pub::Controller::Message messageID, void const* messageParms)
    {
        switch (messageID)
        {
        case Message::PLAYER_WORTH_CHANGED:
            if (m_RequiredWorth != NO_WORTH_TARGET && m_Chapter != STORY_CHAPTER_COMPLETE &&
                ReadMessage<Message::PLAYER_WORTH_CHANGED>(messageParms) == m_PlayerID)
                AdvanceMission();
            break;
        case Message::PLAYER_SAVE:
        {
            pub::Controller::PlayerSaveMessage const& save = ReadMessage<Message::PLAYER_SAVE>(messageParms);
            if (save.PlayerID == m_PlayerID)
                OnSave(save.File);
            break;
        }
        case Message::PLAYER_LOAD:
        {
            pub::Controller::PlayerLoadMessage const& load = ReadMessage<Message::PLAYER_LOAD>(messageParms);
            if (load.PlayerID == m_PlayerID)
                OnLoad(load.Reader);
            break;
        }
        case Message::PLAYER_SHIP_ARCH_SET:
            if (FindContentPlayerState(m_PlayerID) != nullptr &&
                m_Chapter >= STORY_CHAPTER_FREETIME_04_05 && m_Chapter < STORY_CHAPTER_MISSION07_ACCEPTED &&
                m_PlayerID == ReadMessage<Message::PLAYER_SHIP_ARCH_SET>(messageParms) && !m_ShipBought)
            {
                if (s_ShipPurchaseSetsReputation)
                    SetShipBoughtReputation();
                else
                    m_ShipBought = true;
            }
            break;
        case Message::PLAYER_MISSION_CHANGED:
        {
            pub::Controller::PlayerMissionChangedMessage const& changed =
                ReadMessage<Message::PLAYER_MISSION_CHANGED>(messageParms);
            if (m_RequiredWorth != NO_WORTH_TARGET && m_Chapter != STORY_CHAPTER_COMPLETE &&
                changed.PlayerID == m_PlayerID && !IsSetID(changed.MissionControllerID))
                AdvanceMission();
            break;
        }
        default:
            break;
        }
    }
} // namespace

IDLL* CreateStory(char const* /*Name*/, ContentControllerID controllerID, void const* parms)
{
    return new (std::nothrow) CStory(
        controllerID, static_cast<pub::Controller::CStoryCreateParms const*>(parms));
}
