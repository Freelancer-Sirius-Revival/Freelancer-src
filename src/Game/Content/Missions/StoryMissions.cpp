// The story mission controllers Mission_01a, Mission_01b, Mission_02..13 and GenericMission,
// and the factory function CreateInstance calls for each.
//
// Each class derives from the script mission CMissionScript (MissionScript.h), sets its
// chapter numbers and loads its mission ini; a few add their own message handling or save
// block (Mission_01a, Mission_01b, Mission_13).
//
// Retail: Content.dll.

#include "Core/ContentInternal.h"
#include "SpaceSupport/SpacePop.h"
#include "Core/StaticIDs.h"
#include "Core/DefaultID.h"
#include "Bases/BaseDB.h"
#include "Core/ContentPlayerState.h"
#include "MissionScript.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Server/Controller.h"
#include "Server/SpaceObjInfo.h"

#include <cstddef>
#include <cstdio>
#include <cstring>
#include <list>
#include <map>
#include <new>
#include <string.h>

// Mission_01a..Mission_13 / GenericMission over CMissionScript (MissionScript.h), whose base
// is CMissionObject (MissionObject.h).

// Types and helpers local to this file.
namespace
{
    // Constants local to this file.
    // The mission states Mission_01a and Mission_01b start in; neither is a
    // MISSION_STATE_* value, so ApplyDesiredMissionState only records them.
    constexpr int MISSION01A_START_STATE = 3;
    constexpr int MISSION01B_START_STATE = 4;

    // Base ids looked up by the Mission_01a ctor.
    unsigned int s_Li0101BaseID = 0;
    unsigned int s_Li0102BaseID = 0;

    // GenericMission: a script mission whose ini path comes from the story save.
    class CGenericMission : public CMissionScript
    {
    public:
        // Only CStory::OnLoad creates a GenericMission, so the parms are a
        // CStoryOnLoadCreateParms; the path is not validated.
        // Retail: 0x06ea1220
        CGenericMission(unsigned int const* controllerID, CStoryMissionCreateParms const* parms)
            : CMissionScript(controllerID, parms)
        {
            CStoryOnLoadCreateParms const* const loadParms =
                static_cast<CStoryOnLoadCreateParms const*>(static_cast<void const*>(parms));
            LoadMissionINI(loadParms->GenericMissionPath);
        }
    };

    // Mission_01a: the first story mission, with its own base-enter handling and save block.
    class CMission01a : public CMissionScript
    {
    public:
        CMission01a(unsigned int const* controllerID, CStoryMissionCreateParms const* parms);
        void HandleMissionMessage(pub::Controller::Message messageID, void const* messageParms) override;

    private:
        // Once-flag: set when the player first enters Li01_01_Base; gates the
        // [Mission01aSave] block.
        unsigned char m_BaseEnterHandled;
        // The original has two blocks here whose first values the constructor sets to -1,
        // and two bytes that it zeroes; nothing reads them.
    };

    // The heartbeat is set to MISSION_HEARTBEAT_INTERVAL again here.
    // Retail: 0x06ea1880
    CMission01a::CMission01a(unsigned int const* controllerID,
                             CStoryMissionCreateParms const* parms)
        : CMissionScript(controllerID, parms)
        , m_BaseEnterHandled(0)
    {
        SetChapter(STORY_CHAPTER_MISSION01A, STORY_CHAPTER_MISSION01A_ACCEPTED, 0x5528, 0x7d00);
        HeartbeatInterval = MISSION_HEARTBEAT_INTERVAL;
        pub::Controller::SetHeartbeatInterval(ControllerID, HeartbeatInterval);
        m_MissionState = MISSION01A_START_STATE;
        LoadMissionINI("Missions\\M01a\\m01a.ini");
        pub::GetBaseID(s_Li0101BaseID, "Li01_01_Base");
        pub::GetBaseID(s_Li0102BaseID, "Li01_02_Base");
    }

    // Apply the pending state on the first entry to Li01_01_Base. Only then save the state.
    // Retail: 0x06ea1b60
    void CMission01a::HandleMissionMessage(pub::Controller::Message messageID,
                                           void const* messageParms)
    {
        using pub::Controller::Message;
        if (messageID == Message::BASE_ENTER)
        {
            CMissionScript::HandleMissionMessage(Message::BASE_ENTER, messageParms);
            pub::Controller::BaseMessage const* baseEnter =
                static_cast<pub::Controller::BaseMessage const*>(messageParms);
            if (baseEnter->PlayerID != PlayerState->GetPlayerID())
                return;
            if (baseEnter->BaseID != s_Li0101BaseID)
                return;
            if (m_BaseEnterHandled != 0)
                return;
            m_BaseEnterHandled = 1;
            ApplyDesiredMissionState();
            return;
        }
        if (messageID == Message::PLAYER_SAVE)
        {
            pub::Controller::PlayerSaveMessage const* save =
                static_cast<pub::Controller::PlayerSaveMessage const*>(messageParms);
            if (save->PlayerID != PlayerState->GetPlayerID())
                return;
            if (!pub::SinglePlayer())
                return;
            CMissionScript::HandleMissionMessage(Message::PLAYER_SAVE, messageParms);
            if (m_BaseEnterHandled == 0)
                return;
            fprintf(save->File, "\n[Mission01aSave]\n");
            fprintf(save->File, "MissionStateNum = %d\n\n", m_PreviousMissionState);
            return;
        }
        if (messageID == Message::PLAYER_LOAD)
        {
            pub::Controller::PlayerLoadMessage const* load =
                static_cast<pub::Controller::PlayerLoadMessage const*>(messageParms);
            if (load->PlayerID != PlayerState->GetPlayerID())
                return;
            CMissionScript::HandleMissionMessage(Message::PLAYER_LOAD, messageParms);
            INIReader* reader = load->Reader;
            INIReader::State savedState;
            reader->GetState(savedState);
            reader->Reset();
            while (reader->ReadHeader())
            {
                if (!reader->IsHeader("Mission01aSave"))
                    continue;
                while (reader->ReadValue())
                {
                    if (!reader->IsValue("MissionStateNum"))
                        continue;
                    int value = reader->GetValueInt(0);
                    m_PreviousMissionState = value;
                    m_MissionState = value;
                    if (value != MISSION01A_START_STATE)
                        RenumberAllObjectives();
                }
            }
            reader->SetState(savedState);
            return;
        }
        CMissionScript::HandleMissionMessage(messageID, messageParms);
    }

    // Mission_01b: joins the group on the first base enter and starts its RTC script.
    class CMission01b : public CMissionScript
    {
    public:
        CMission01b(unsigned int const* controllerID, CStoryMissionCreateParms const* parms);
        void HandleMissionMessage(pub::Controller::Message messageID, void const* messageParms) override;

    private:
        void LoadSuccessState(INIReader* reader);

        // Once-flag: set by BASE_ENTER after the group join, by PLAYER_LOAD and by
        // LoadSuccessState.
        unsigned char m_BaseEnterHandled;
    };

    // Retail: 0x06ea1f50
    CMission01b::CMission01b(unsigned int const* controllerID,
                             CStoryMissionCreateParms const* parms)
        : CMissionScript(controllerID, parms)
        , m_BaseEnterHandled(0)
    {
        // The story controller accepts 01b as soon as 01a ends.
        SetChapter(STORY_CHAPTER_MISSION01B_ACCEPTED, STORY_CHAPTER_MISSION01B_ACCEPTED, 0x55f0, 0x7d64);
        m_PreviousMissionState = MISSION01B_START_STATE;
        m_MissionState = MISSION01B_START_STATE;
        LoadMissionINI("Missions\\M01b\\m01b.ini");
    }

    // Join on the player's first base entry. Loading a save bypasses that entry and its RTC.
    // Retail: 0x06ea21c0
    void CMission01b::HandleMissionMessage(pub::Controller::Message messageID,
                                           void const* messageParms)
    {
        using pub::Controller::Message;
        if (messageID == Message::BASE_ENTER)
        {
            CMissionScript::HandleMissionMessage(Message::BASE_ENTER, messageParms);
            pub::Controller::BaseMessage const* baseEnter =
                static_cast<pub::Controller::BaseMessage const*>(messageParms);
            if (PlayerState->GetPlayerID() != baseEnter->PlayerID)
                return;
            if (m_BaseEnterHandled != 0)
                return;
            unsigned int baseID = 0;
            pub::GetBaseID(baseID, "Li01_02_base");
            IDString vnpc;
            vnpc.Clear();
            PlayerState->JoinMissionAsGroup(ControllerID, 0, &vnpc, false, 0);
            GetStoryEvents()->OnMissionEvent(STORY_MISSION_EVENT_JOINED, (unsigned int)GetJoinedChapter(),
                                        ControllerID);
            SpacePopSetAttackClamp(true);
            m_BaseEnterHandled = 1;
            MissionRTC node;
            node.Path = "missions\\m01a\\M001a_s006x_Li01_02_nrml.ini";
            StartRTCScript(&node);
            AddRTCScript(node);
            return;
        }
        if (messageID == Message::PLAYER_SAVE)
        {
            pub::Controller::PlayerSaveMessage const* save =
                static_cast<pub::Controller::PlayerSaveMessage const*>(messageParms);
            if (save->PlayerID != PlayerState->GetPlayerID())
                return;
            if (!pub::SinglePlayer())
                return;
            CMissionScript::HandleMissionMessage(Message::PLAYER_SAVE, messageParms);
            fprintf(save->File, "\n[Mission01bSave]\n");
            fprintf(save->File, "MissionStateNum = %d\n\n", m_PreviousMissionState);
            return;
        }
        if (messageID == Message::PLAYER_LOAD)
        {
            pub::Controller::PlayerLoadMessage const* load =
                static_cast<pub::Controller::PlayerLoadMessage const*>(messageParms);
            if (load->PlayerID != PlayerState->GetPlayerID())
                return;
            CMissionScript::HandleMissionMessage(Message::PLAYER_LOAD, messageParms);
            INIReader::State savedState;
            load->Reader->GetState(savedState);
            load->Reader->Reset();
            LoadSuccessState(load->Reader);
            load->Reader->SetState(savedState);
            m_BaseEnterHandled = 1;
            return;
        }
        CMissionScript::HandleMissionMessage(messageID, messageParms);
    }

    // Rejoin the group and remove the previous success scene before reading the saved state.
    // Retail: 0x06ea2410
    void CMission01b::LoadSuccessState(INIReader* reader)
    {
        m_BaseEnterHandled = 1;
        IDString vnpc;
        vnpc.Clear();
        PlayerState->JoinMissionAsGroup(ControllerID, 0, &vnpc, false, 0);
        GetStoryEvents()->OnMissionEvent(STORY_MISSION_EVENT_JOINED, (unsigned int)GetJoinedChapter(),
                                    ControllerID);
        SpacePopSetAttackClamp(true);
        FixedString<0x80> rtcPath;
        rtcPath = "missions\\m01a\\rtc_success.ini";
        RemoveRTC(&rtcPath);
        while (reader->ReadHeader())
        {
            if (!reader->IsHeader("Mission01bSave"))
                continue;
            while (reader->ReadValue())
            {
                if (reader->IsValue("MissionStateNum"))
                    m_MissionState = reader->GetValueInt(0);
            }
        }
    }

    // One of the chapters Mission_02 .. Mission_12: the four SetChapter values and the mission ini.
    struct StoryChapterRow
    {
        int StartChapter;
        int JoinedChapter;
        unsigned int TitleStringID;
        unsigned int JoinSaveStringID;
        char const* INIPath;
    };

    // Mission_02 .. Mission_12 in this order. The chapters differ only in the four stores and
    // the ini.
    StoryChapterRow const STORY_CHAPTER_ROWS[11] = {
        {STORY_CHAPTER_MISSION02, STORY_CHAPTER_MISSION02_ACCEPTED, 0x56b8, 0x7dc8, "Missions\\M02\\m02.ini"},
        {STORY_CHAPTER_MISSION03, STORY_CHAPTER_MISSION03_ACCEPTED, 0x5780, 0x7e2c, "Missions\\M03\\m03.ini"},
        {STORY_CHAPTER_MISSION04, STORY_CHAPTER_MISSION04_ACCEPTED, 0x5848, 0x7e90, "Missions\\M04\\m04.ini"},
        {STORY_CHAPTER_MISSION05, STORY_CHAPTER_MISSION05_ACCEPTED, 0x5910, 0x7ef4, "Missions\\M05\\m05.ini"},
        {STORY_CHAPTER_MISSION06, STORY_CHAPTER_MISSION06_ACCEPTED, 0x59d8, 0x7f58, "Missions\\M06\\m06.ini"},
        {STORY_CHAPTER_MISSION07, STORY_CHAPTER_MISSION07_ACCEPTED, 0x5aa0, 0x7fbc, "Missions\\M07\\m07.ini"},
        {STORY_CHAPTER_MISSION08, STORY_CHAPTER_MISSION08_ACCEPTED, 0x5b68, 0x8020, "Missions\\M08\\m08.ini"},
        {STORY_CHAPTER_MISSION09, STORY_CHAPTER_MISSION09_ACCEPTED, 0x5c30, 0x8084, "Missions\\M09\\m09.ini"},
        {STORY_CHAPTER_MISSION10, STORY_CHAPTER_MISSION10_ACCEPTED, 0x5cf8, 0x80e8, "Missions\\M10\\m10.ini"},
        {STORY_CHAPTER_MISSION11, STORY_CHAPTER_MISSION11_ACCEPTED, 0x5dc0, 0x814c, "Missions\\M11\\m11.ini"},
        {STORY_CHAPTER_MISSION12, STORY_CHAPTER_MISSION12_ACCEPTED, 0x5e88, 0x81b0, "Missions\\M12\\m12.ini"},
    };

    // Mission_02 .. Mission_12.
    class CChapterMission : public CMissionScript
    {
    public:
        CChapterMission(unsigned int const* id, CStoryMissionCreateParms const* parms,
                        StoryChapterRow const& row)
            : CMissionScript(id, parms)
        {
            SetChapter(row.StartChapter, row.JoinedChapter, row.TitleStringID, row.JoinSaveStringID);
            LoadMissionINI(row.INIPath);
        }
    };

    // Mission_13: adds an objective-history message on success.
    class CMission13 : public CMissionScript
    {
    public:
        // Retail: 0x06ea58e0
        CMission13(unsigned int const* id, CStoryMissionCreateParms const* parms)
            : CMissionScript(id, parms)
        {
            SetChapter(STORY_CHAPTER_MISSION13, STORY_CHAPTER_MISSION13_ACCEPTED, 0x5f50, 0x8214);
            LoadMissionINI("Missions\\M13\\m13.ini");
        }

        // Calls the CMissionScript body directly.
        // Retail: 0x06ea5b50
        void OnMissionSucceed() override
        {
            unsigned int const targetPlayerID = PlayerID;
            CMissionScript::OnMissionSucceed();
            FmtStr missionMsg;
            missionMsg.BeginMadLib(0x5faa);
            missionMsg.EndMadLib();
            pub::Player::DisplayMissionMessage(targetPlayerID, missionMsg,
                                               MISSION_MSG_OBJECTIVE_HISTORY, true);
        }
    };

    template <class MissionType>
    IDLL* NewMission(unsigned int controllerID, void const* parms)
    {
        return new (std::nothrow)
            MissionType(&controllerID, static_cast<CStoryMissionCreateParms const*>(parms));
    }

    IDLL* NewChapterMission(unsigned int controllerID, void const* parms, StoryChapterRow const& row)
    {
        return new (std::nothrow) CChapterMission(
            &controllerID, static_cast<CStoryMissionCreateParms const*>(parms), row);
    }
} // namespace

IDLL* CreateGenericMission(char const*, unsigned int controllerID, void const* parms)
{
    return NewMission<CGenericMission>(controllerID, parms);
}

IDLL* CreateMission01a(char const*, unsigned int controllerID, void const* parms)
{
    return NewMission<CMission01a>(controllerID, parms);
}

IDLL* CreateMission01b(char const*, unsigned int controllerID, void const* parms)
{
    return NewMission<CMission01b>(controllerID, parms);
}

IDLL* CreateMission02(char const*, unsigned int controllerID, void const* parms)
{
    return NewChapterMission(controllerID, parms, STORY_CHAPTER_ROWS[0]);
}

IDLL* CreateMission03(char const*, unsigned int controllerID, void const* parms)
{
    return NewChapterMission(controllerID, parms, STORY_CHAPTER_ROWS[1]);
}

IDLL* CreateMission04(char const*, unsigned int controllerID, void const* parms)
{
    return NewChapterMission(controllerID, parms, STORY_CHAPTER_ROWS[2]);
}

IDLL* CreateMission05(char const*, unsigned int controllerID, void const* parms)
{
    return NewChapterMission(controllerID, parms, STORY_CHAPTER_ROWS[3]);
}

IDLL* CreateMission06(char const*, unsigned int controllerID, void const* parms)
{
    return NewChapterMission(controllerID, parms, STORY_CHAPTER_ROWS[4]);
}

IDLL* CreateMission07(char const*, unsigned int controllerID, void const* parms)
{
    return NewChapterMission(controllerID, parms, STORY_CHAPTER_ROWS[5]);
}

IDLL* CreateMission08(char const*, unsigned int controllerID, void const* parms)
{
    return NewChapterMission(controllerID, parms, STORY_CHAPTER_ROWS[6]);
}

IDLL* CreateMission09(char const*, unsigned int controllerID, void const* parms)
{
    return NewChapterMission(controllerID, parms, STORY_CHAPTER_ROWS[7]);
}

IDLL* CreateMission10(char const*, unsigned int controllerID, void const* parms)
{
    return NewChapterMission(controllerID, parms, STORY_CHAPTER_ROWS[8]);
}

IDLL* CreateMission11(char const*, unsigned int controllerID, void const* parms)
{
    return NewChapterMission(controllerID, parms, STORY_CHAPTER_ROWS[9]);
}

IDLL* CreateMission12(char const*, unsigned int controllerID, void const* parms)
{
    return NewChapterMission(controllerID, parms, STORY_CHAPTER_ROWS[10]);
}

IDLL* CreateMission13(char const*, unsigned int controllerID, void const* parms)
{
    return NewMission<CMission13>(controllerID, parms);
}
