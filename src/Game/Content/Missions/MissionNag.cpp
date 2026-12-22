// The nag objects of a mission, their dispatcher DispatchNagMessage and the actions Act_Nag*,
// declared in MissionNag.h.
//
// Retail: Content.dll.

#include "MissionNag.h"

#include "Core/ContentInternal.h"
#include "Comms/Gcs.h"
#include "Core/ContentPlayerState.h"
#include "NPCs/ContentNpcShip.h"
#include "MissionScript.h"
#include "Universe/SystemInfo.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Server/Controller.h"
#include "Server/IServerTypes.h"
#include "Resources/StringIDs.h"

#include <cmath>
#include <cstdio>
#include <string.h>

// Constants local to this file.
namespace
{
    // Used without a distance value and for the value -1.
    constexpr float DEFAULT_NAG_DISTANCE = 4000.0f;

    // The nag lines a distance nag plays before the last one fails the mission.
    constexpr int NAGS_BEFORE_FAIL = 4;
} // namespace

// Helpers local to this file.
namespace
{
    // Null when the speaker has no [NPC] section.
    MsnNpc* FindNagSpeakerNpc(CMissionScript* mission, FixedString<0x30> const* speaker)
    {
        CMissionShip* const slot = mission->FindMissionShip(speaker);
        if (slot == nullptr)
            return nullptr;
        std::map<unsigned int, MsnNpc>::iterator it = mission->MissionNpcs.find(slot->NpcID.ID);
        if (it == mission->MissionNpcs.end())
            return nullptr;
        return &it->second;
    }

    void ParseNagCombatMode(INIReader& reader, unsigned int slot, bool* nagInCombat,
                            bool* nagOutOfCombat)
    {
        if (_stricmp(reader.GetValueString(slot), "NAG_IN_COMBAT") == 0)
        {
            *nagInCombat = true;
            *nagOutOfCombat = false;
            return;
        }
        if (_stricmp(reader.GetValueString(slot), "NAG_OUT_OF_COMBAT") == 0)
        {
            *nagInCombat = false;
            *nagOutOfCombat = true;
            return;
        }
        if (_stricmp(reader.GetValueString(slot), "NAG_ALWAYS") == 0)
        {
            *nagInCombat = true;
            *nagOutOfCombat = true;
        }
    }

    float NagDistanceOrDefault(float value)
    {
        if (value == -1.0f)
            return DEFAULT_NAG_DISTANCE;
        return value;
    }
} // namespace

// Takes ownership of the new nag.
// Retail: 0x06ecf050
void CMissionScript::ReplaceNag(unsigned int id, CMissionNag* nag)
{
    std::map<unsigned int, CMissionNag*>::iterator it = Nags.find(id);
    if (it != Nags.end())
    {
        delete it->second;
        Nags.erase(it);
    }
    if (!Nags.insert(std::map<unsigned int, CMissionNag*>::value_type(id, nag)).second)
        delete nag;
}

CMissionNag::CMissionNag()
    : SpeakerID(0)
    , PlayerID(0)
    , SystemID(0)
    , SpeakerCostume(nullptr)
    , VoiceID(0)
    , LineID(0)
    , SpeakerNameID(0)
    , Done(false)
{
}

// Retail: 0x06ecc2e0
CMissionNag::~CMissionNag()
{
}

// SystemID is 0 while the player is between two systems.
void CMissionNag::FillSpeaker(CMissionScript* mission, MsnNpc* npc)
{
    PlayerID = mission->PlayerID;
    SystemID = mission->PlayerState->GetSystemID();
    SpeakerCostume = npc != nullptr ? &npc->Appearance : nullptr;
    VoiceID = npc != nullptr ? npc->Voice : 0;
    SpeakerNameID = npc != nullptr ? (unsigned int)npc->IndividualName : IDS_BLANK;
}

// A docking player is not nagged. Without a speaker the line is an NN message; a speaker in
// another system talks through an anonymous comm.
// Retail: 0x06ecf190
void CMissionNag::Say(char const* name)
{
    CContentPlayerState* const player = FindContentPlayerState(PlayerID);
    if (player == nullptr)
        return;
    unsigned int const shipID = player->GetShipID();
    if (IsSetID(shipID) && pub::AI::GetBehaviorID(shipID) == BEHAVIOR_DOCK)
        return;
    if (!IsSetID(SpeakerID))
    {
        char text[0x40];
        sprintf(text, "%s_0%d-", name, 1);
        LineID = pub::GetNicknameID(text);
        pub::Player::SendNNMessage(PlayerID, LineID);
        return;
    }
    FixedString<0x40> line;
    line.Clear();
    if (PickVoiceLine(name, "-", VoiceID, &line) != 0)
        return;
    LineID = pub::GetNicknameID(line.Data);
    CContentPlayerState* const state = FindContentPlayerState(PlayerID);
    CSystemInfo* const system = FindSystemInfo(&SystemID);
    if (system == nullptr || state == nullptr)
        return;
    if (!IsSetID(state->GetShipID()))
        return;
    unsigned int speakerSystem = 0;
    pub::SpaceObj::GetSystem(SpeakerID, speakerSystem);
    if (IsSetID(speakerSystem) && speakerSystem == state->GetSystemID())
    {
        system->SendComm(SpeakerID, state->GetShipID(), LineID, 0, 0, nullptr, 0.5f);
        return;
    }
    system->SendComm(0, state->GetShipID(), LineID, VoiceID, SpeakerNameID, SpeakerCostume, 0.5f);
}

CMissionNagGreet::CMissionNagGreet()
{
    MessageIDs.push_back(pub::Controller::Message::LAUNCH_COMPLETE);
}

// Retail: 0x06ecf310
bool CMissionNagGreet::HandleMessage(pub::Controller::Message /*messageID*/, void const* messageParms)
{
    pub::Controller::LaunchCompleteMessage const* launch =
        static_cast<pub::Controller::LaunchCompleteMessage const*>(messageParms);
    CSystemInfo* const system = FindSystemInfo(&SystemID);
    CContentPlayerState* const state = FindContentPlayerState(PlayerID);
    if (!IsSetID(SpeakerID) || system == nullptr || state == nullptr)
        return true;
    if (state->GetShipID() != launch->ShipID)
        return true;
    if (!IsSetID(state->GetShipID()))
        return true;
    CContentShipBase* const speaker = static_cast<CContentShipBase*>(system->FindSpaceObj(SpeakerID));
    if (speaker == nullptr)
        return true;
    if (speaker->IsInCombat())
    {
        Say("nag_greet_combat");
        return true;
    }
    Say("nag_greet_normal");
    return true;
}

// Retail: 0x06ecf3a0
CMissionNagDist::CMissionNagDist()
    : Mission(nullptr)
    , TargetID(0)
    , Distance(2000.0f)
    , FailMadLibID(DEFAULT_STATE_MESSAGE_ID)
    , Position{0.0f, 0.0f, 0.0f}
    , LastPosition{0.0f, 0.0f, 0.0f}
    , Threshold(0.0f)
    , PositionMode(false)
    , NagInCombat(false)
    , NagOutOfCombat(true)
    , LeavingArea(false)
    , TimerID(0)
    , Armed(false)
    , NagsLeft(NAGS_BEFORE_FAIL)
{
    MessageIDs.push_back(pub::Controller::Message::HEARTBEAT);
    MessageIDs.push_back(pub::Controller::Message::COMM_COMPLETE);
    MessageIDs.push_back(pub::Controller::Message::TIMER_EXPIRED);
    MessageIDs.push_back(pub::Controller::Message::TRADELANE_ENTER);
    MessageIDs.push_back(pub::Controller::Message::DOCK_COMPLETE);
    MessageIDs.push_back(pub::Controller::Message::DOCK_EVENT);
}

// Retail: 0x06ecf5b0
bool CMissionNagDist::CountDown()
{
    --NagsLeft;
    if (NagsLeft != 0)
        return true;
    Mission->SetDesiredMissionState(MISSION_STATE_FAIL, FailMadLibID);
    return false;
}

// A speaker in the player's formation says nothing. Without a speaker every line counts as a
// nag.
// Retail: 0x06ecf510
void CMissionNagDist::Say(char const* name)
{
    CContentPlayerState* const state = FindContentPlayerState(PlayerID);
    CContentNpcShip* const npc =
        IsSetID(SpeakerID) ? Mission->FindNpcByID(&SpeakerID) : nullptr;
    CContentPlayerShip* const ship = state != nullptr ? state->GetShipObject() : nullptr;
    bool const sameGroup = npc != nullptr && ship != nullptr &&
                            npc->GetFormationID() == ship->GetFormationID() && npc->GetFormationID() != NO_FORMATION_ID;
    if (!sameGroup)
    {
        if (PositionMode)
            CMissionNag::Say(LeavingArea ? "nag_leaving_mission_area" : "nag_pos");
        else
            CMissionNag::Say(name);
    }
    if (!IsSetID(SpeakerID))
        CountDown();
}

void CMissionNagDist::StartTimer()
{
    constexpr float NAG_PROGRESS_DISTANCE = 900.0f;
    constexpr float NAG_TIMER_SECONDS = 20.0f;
    Threshold = NAG_PROGRESS_DISTANCE;
    unsigned int const id = g_ContentNextUniqueID;
    g_ContentNextUniqueID = id + 1;
    TimerID = id;
    pub::Controller::TimerExpired timer;
    timer.TimerID = id;
    timer.UserData = 0;
    pub::SetTimer(Mission->ControllerID, timer, NAG_TIMER_SECONDS);
}

// Retail: 0x06ecf5d0
bool CMissionNagDist::HandleMessage(pub::Controller::Message messageID, void const* messageParms)
{
    using pub::Controller::Message;
    CSystemInfo* const system = FindSystemInfo(&SystemID);
    if (system == nullptr)
        return true;
    CContentPlayerState* const state = FindContentPlayerState(PlayerID);
    if (state == nullptr)
        return true;
    if (!IsSetID(state->GetShipID()))
        return true;

    if (messageID == Message::HEARTBEAT)
    {
        if (IsSetID(TargetID))
        {
            Matrix orientation;
            pub::SpaceObj::GetLocation(TargetID, Position, orientation);
        }
        if (Armed)
            return true;
        Vector here;
        state->GetPosition(&here);
        double const deltaX = (double)Position.x - (double)here.x;
        double const deltaY = (double)Position.y - (double)here.y;
        double const deltaZ = (double)Position.z - (double)here.z;
        double const distSq = deltaZ * deltaZ + deltaY * deltaY + deltaX * deltaX;
        double const range = (double)Distance;
        if (!(range * range < distSq))
            return true;
        state->GetPosition(&LastPosition);
        Armed = true;
        StartTimer();
        return true;
    }
    if (messageID == Message::COMM_COMPLETE)
    {
        // A nag counts when its comm has ended.
        pub::Controller::CommCompleteMessage const* done =
            static_cast<pub::Controller::CommCompleteMessage const*>(messageParms);
        if (SpeakerID != done->SpeakerID && IsSetID(done->SpeakerID))
            return true;
        if (LineID != done->LastTextID)
            return true;
        if (done->Result != CommResult::SUCCESS)
            return true;
        return CountDown();
    }
    if (messageID == Message::TIMER_EXPIRED)
    {
        // Nag when the player came less than Threshold closer since the last check. A player
        // within Distance stops the timer.
        if (!Armed)
            return true;
        if (static_cast<pub::Controller::TimerExpired const*>(messageParms)->TimerID != TimerID)
            return true;
        float const lastX = (float)((double)LastPosition.x - Position.x);
        float const lastY = (float)((double)LastPosition.y - Position.y);
        float const lastZ = (float)((double)LastPosition.z - Position.z);
        Vector here;
        state->GetPosition(&here);
        double const deltaX = (double)here.x - (double)Position.x;
        double const deltaY = (double)here.y - (double)Position.y;
        double const deltaZ = (double)here.z - (double)Position.z;
        double const hereDist = sqrt(deltaZ * deltaZ + deltaY * deltaY + deltaX * deltaX);
        double const lastDist = sqrt((double)lastZ * lastZ +
                                     (double)lastY * lastY +
                                     (double)lastX * lastX);
        if (!(lastDist - hereDist < (double)Threshold) ||
            !(hereDist > (double)Distance))
        {
            TimerID = 0;
            Armed = false;
            NagsLeft = NAGS_BEFORE_FAIL;
            return true;
        }
        state->GetPosition(&LastPosition);
        unsigned int type = 0;
        if (!IsSetID(TargetID))
        {
            Say("nag_pos");
        }
        else if (pub::SpaceObj::GetType(TargetID, type) == 0)
        {
            if ((type & OBJ_SHIP_MASK) != 0)
            {
                CContentShipBase* const target =
                    static_cast<CContentShipBase*>(system->FindSpaceObj(TargetID));
                if (target != nullptr)
                {
                    if (target->IsInCombat() && NagInCombat)
                        Say("nag_dst_ship");
                    else if (!target->IsInCombat() && NagOutOfCombat)
                        Say("nag_pos");
                    else
                        Armed = false;
                }
            }
            else if ((type & OBJ_STATION) != 0 || (type & OBJ_DOCKING_RING) != 0)
            {
                Say("nag_dst_base");
            }
            else if ((type & OBJ_JUMP_HOLE) != 0)
            {
                Say("nag_dst_hole");
            }
            else if ((type & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) != 0)
            {
                Say("nag_dst_gate");
            }
            else if ((type & OBJ_TRADELANE_RING) != 0)
            {
                Say("nag_dst_tl");
            }
        }
        if (!Armed)
            return true;
        state->GetPosition(&LastPosition);
        StartTimer();
        return true;
    }
    if (messageID == Message::DOCK_COMPLETE)
    {
        // The player jumped through the target gate.
        pub::Controller::DockCompleteMessage const* const docked =
            static_cast<pub::Controller::DockCompleteMessage const*>(messageParms);
        unsigned int type = 0;
        if (pub::SpaceObj::GetType(TargetID, type) != 0)
            return true;
        if ((type & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) == 0)
            return true;
        if (TargetID != docked->DockID)
            return true;
        if (state->GetShipID() != docked->ShipID)
            return true;
        Done = true;
        return true;
    }
    if (messageID == Message::TRADELANE_ENTER)
    {
        // The player entered the trade lane at the target.
        pub::Controller::TradelaneMessage const* lane =
            static_cast<pub::Controller::TradelaneMessage const*>(messageParms);
        if (TargetID != lane->EntranceRingID)
            return true;
        if (state->GetShipID() != lane->ShipID)
            return true;
        Done = true;
        return true;
    }
    if (messageID != Message::DOCK_EVENT)
        return true;

    // The player docks at the target.
    pub::Controller::DockEventMessage const* const dock =
        static_cast<pub::Controller::DockEventMessage const*>(messageParms);
    unsigned int const docker = dock->ShipID;
    if (docker != state->GetShipID())
        return true;
    if (!IsSetID(docker))
        return true;
    unsigned int type = 0;
    if (pub::SpaceObj::GetType(TargetID, type) != 0)
        return true;
    unsigned int dockTarget = 0;
    pub::SpaceObj::GetDockingTarget(TargetID, dockTarget);
    if ((type & OBJ_STATION) != 0 && IsSetID(dock->BaseID) && dockTarget == dock->BaseID)
    {
        Done = true;
        return true;
    }
    if ((type & OBJ_DOCKING_RING) != 0 && TargetID == dock->TargetID)
        Done = true;
    return true;
}

// The systems are updated even when the nags are clamped.
// Retail: 0x06ecef10
void CMissionScript::DispatchNagMessage(pub::Controller::Message messageID,
                                        void const* messageParms)
{
    std::map<unsigned int, CMissionNag*>& nags = this->Nags;
    if (messageID == pub::Controller::Message::SYSTEM_ENTER)
    {
        pub::Controller::SystemEnterMessage const* const systemEnter =
            static_cast<pub::Controller::SystemEnterMessage const*>(messageParms);
        for (auto const& [nagID, nag] : nags)
        {
            if (nag->PlayerID == systemEnter->PlayerID)
                nag->SystemID = systemEnter->SystemID;
        }
    }
    if (m_NagClamp)
        return;
    std::map<unsigned int, CMissionNag*>::iterator it = nags.begin();
    while (it != nags.end())
    {
        CMissionNag* const nag = it->second;
        bool listens = false;
        for (pub::Controller::Message listedID : nag->MessageIDs)
        {
            if (listedID == messageID)
            {
                listens = true;
                break;
            }
        }
        if (!listens)
        {
            ++it;
            continue;
        }
        nag->HandleMessage(messageID, messageParms);
        if (it->second->Done)
        {
            delete it->second;
            it = nags.erase(it);
            continue;
        }
        ++it;
    }
}

// Retail: 0x06ecbf90
CActNagGreet::CActNagGreet(CMissionScript* mission)
    : CAct(mission)
    , m_NagID(0)
{
    m_Speaker.Clear();
}

// Retail: 0x06ecc000
void CActNagGreet::Parse(INIReader& reader)
{
    m_NagID = CreateID(reader.GetValueString(0));
    m_Speaker = reader.GetValueString(1);
}

// An existing nag with this id is kept.
// Retail: 0x06ecc080
void CActNagGreet::Execute()
{
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return;
    CMissionNagGreet* const nag = new CMissionNagGreet();
    MsnNpc* npc = nullptr;
    if (_stricmp(m_Speaker.Data, "none") != 0)
        npc = FindNagSpeakerNpc(m_Mission, &m_Speaker);
    nag->SpeakerID = m_Mission->GetLabelObjectID(&m_Speaker);
    nag->FillSpeaker(m_Mission, npc);
    if (!m_Mission->Nags.insert(std::map<unsigned int, CMissionNag*>::value_type(m_NagID, nag)).second)
        delete nag;
}

// Retail: 0x06ecb4a0
CActNagDistLeaving::CActNagDistLeaving(CMissionScript* mission)
    : CAct(mission)
    , m_NagID(0)
    , m_Position{0.0f, 0.0f, 0.0f}
    , m_HasPosition(false)
    , m_Distance(DEFAULT_NAG_DISTANCE)
    , m_FailMadLibID(DEFAULT_STATE_MESSAGE_ID)
    , m_NagInCombat(false)
    , m_NagOutOfCombat(true)
{
    m_Speaker.Clear();
    m_Target.Clear();
}

// Retail: 0x06ecb550
void CActNagDistLeaving::Parse(INIReader& reader)
{
    m_NagID = CreateID(reader.GetValueString(0));
    m_Speaker = reader.GetValueString(1);
    m_Target = reader.GetValueString(2);
    if (_stricmp(m_Target.Data, "position") == 0)
    {
        m_Position = reader.GetVector(3);
        m_HasPosition = true;
        if (!reader.IsValueEmpty(6))
            m_FailMadLibID = (unsigned int)reader.GetValueInt(6);
        if (!reader.IsValueEmpty(7))
            m_Distance = NagDistanceOrDefault(reader.GetValueFloat(7));
        if (!reader.IsValueEmpty(8))
            ParseNagCombatMode(reader, 8, &m_NagInCombat, &m_NagOutOfCombat);
        return;
    }
    if (!reader.IsValueEmpty(3))
        m_FailMadLibID = (unsigned int)reader.GetValueInt(3);
    if (!reader.IsValueEmpty(4))
        m_Distance = NagDistanceOrDefault(reader.GetValueFloat(4));
    if (!reader.IsValueEmpty(5))
        ParseNagCombatMode(reader, 5, &m_NagInCombat, &m_NagOutOfCombat);
}

// Without a target object the nag has no speaker, so its lines are NN messages.
// Retail: 0x06ecb800
void CActNagDistLeaving::Execute()
{
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return;
    MsnNpc* npc = nullptr;
    if (_stricmp(m_Speaker.Data, "none") != 0)
        npc = FindNagSpeakerNpc(m_Mission, &m_Speaker);
    CMissionNagDist* const nag = new CMissionNagDist();
    nag->SpeakerID = _stricmp(m_Speaker.Data, "none") != 0 ? m_Mission->GetLabelObjectID(&m_Speaker) : 0;
    nag->FillSpeaker(m_Mission, npc);
    nag->Mission = m_Mission;
    unsigned int targetObjectID = 0;
    if (m_Target.Length != 0 && _stricmp(m_Target.Data, "position") != 0)
    {
        targetObjectID = m_Mission->GetLabelObjectID(&m_Target);
    }
    else
    {
        nag->SpeakerID = 0;
        nag->LeavingArea = true;
    }
    nag->TargetID = targetObjectID;
    nag->Distance = m_Distance;
    nag->FailMadLibID = m_FailMadLibID;
    nag->NagInCombat = m_NagInCombat;
    nag->NagOutOfCombat = m_NagOutOfCombat;
    nag->PositionMode = m_HasPosition;
    if (m_HasPosition)
        nag->Position = m_Position;
    m_Mission->ReplaceNag(m_NagID, nag);
}

// Retail: 0x06ecb9e0
CActNagDistTowards::CActNagDistTowards(CMissionScript* mission)
    : CAct(mission)
    , m_NagID(0)
    , m_Distance(DEFAULT_NAG_DISTANCE)
    , m_FailMadLibID(DEFAULT_STATE_MESSAGE_ID)
    , m_Position{0.0f, 0.0f, 0.0f}
    , m_NagInCombat(false)
    , m_NagOutOfCombat(true)
{
    m_Speaker.Clear();
    m_Target.Clear();
}

// The distance of the POS form has no -1 default.
// Retail: 0x06ecba90
void CActNagDistTowards::Parse(INIReader& reader)
{
    bool objectForm = false;
    if (_stricmp(reader.GetValueString(0), "OBJ") == 0)
        objectForm = true;
    else if (_stricmp(reader.GetValueString(0), "POS") == 0)
        objectForm = false;
    m_NagID = CreateID(reader.GetValueString(1));
    m_Speaker = reader.GetValueString(2);
    if (objectForm)
    {
        m_Target = reader.GetValueString(3);
        if (!reader.IsValueEmpty(4))
            m_FailMadLibID = (unsigned int)reader.GetValueInt(4);
        if (!reader.IsValueEmpty(5))
            m_Distance = NagDistanceOrDefault(reader.GetValueFloat(5));
        if (!reader.IsValueEmpty(6))
            ParseNagCombatMode(reader, 6, &m_NagInCombat, &m_NagOutOfCombat);
        return;
    }
    m_Position = reader.GetVector(3);
    if (!reader.IsValueEmpty(6))
        m_FailMadLibID = (unsigned int)reader.GetValueInt(6);
    if (!reader.IsValueEmpty(7))
        m_Distance = reader.GetValueFloat(7);
    if (!reader.IsValueEmpty(8))
        ParseNagCombatMode(reader, 8, &m_NagInCombat, &m_NagOutOfCombat);
}

// A target object also uses the position lines; heartbeats refresh its position.
// Retail: 0x06ecbda0
void CActNagDistTowards::Execute()
{
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return;
    MsnNpc* npc = nullptr;
    if (_stricmp(m_Speaker.Data, "none") != 0)
        npc = FindNagSpeakerNpc(m_Mission, &m_Speaker);
    CMissionNagDist* const nag = new CMissionNagDist();
    nag->SpeakerID = _stricmp(m_Speaker.Data, "none") != 0 ? m_Mission->GetLabelObjectID(&m_Speaker) : 0;
    nag->FillSpeaker(m_Mission, npc);
    nag->Mission = m_Mission;
    nag->NagInCombat = m_NagInCombat;
    nag->NagOutOfCombat = m_NagOutOfCombat;
    nag->PositionMode = true;
    if (m_Target.Length != 0)
    {
        nag->TargetID = m_Mission->GetLabelObjectID(&m_Target);
        Matrix orientation;
        nag->FetchTargetPosition(orientation);
    }
    else
    {
        nag->Position = m_Position;
        nag->TargetID = 0;
    }
    nag->Distance = m_Distance;
    nag->FailMadLibID = m_FailMadLibID;
    m_Mission->ReplaceNag(m_NagID, nag);
}

// Retail: 0x06ecc310
CActNagOff::CActNagOff(CMissionScript* mission)
    : CAct(mission)
    , m_NagID(0)
{
}

// Retail: 0x06ec7900
void CActNagOff::Parse(INIReader& reader)
{
    m_NagID = CreateID(reader.GetValueString(0));
}

// Retail: 0x06ecc370
void CActNagOff::Execute()
{
    std::map<unsigned int, CMissionNag*>::iterator it = m_Mission->Nags.find(m_NagID);
    if (it == m_Mission->Nags.end())
        return;
    delete it->second;
    m_Mission->Nags.erase(it);
}
