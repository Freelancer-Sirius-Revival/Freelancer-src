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
    MsnNpc* FindNagSpeakerNpc(CMissionScript* mission, FixedString<0x30> const& speaker)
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

CMissionNag::CMissionNag()
    : SpeakerID(NO_OBJECT_ID)
    , PlayerID(NO_CLIENT_ID)
    , SystemID(NO_SYSTEM_ID)
    , SpeakerCostume(nullptr)
    , VoiceID(NO_VOICE_ID)
    , LineID(NO_LINE_ID)
    , SpeakerNameID(0)
    , Done(false)
{
}

// Retail: 0x06ecc2e0
CMissionNag::~CMissionNag()
{
}

// SystemID is 0 while the player is between two systems.
void CMissionNag::FillSpeaker(CMissionScript const* mission, MsnNpc const* npc)
{
    PlayerID = mission->PlayerID;
    SystemID = mission->PlayerState->GetSystemID();
    SpeakerCostume = npc != nullptr ? &npc->Appearance : nullptr;
    VoiceID = npc != nullptr ? npc->Voice : NO_VOICE_ID;
    SpeakerNameID = npc != nullptr ? (unsigned int)npc->IndividualName : IDS_BLANK;
}

// A docking player is not nagged. Without a speaker the line is an NN message; a speaker in
// another system talks through an anonymous comm.
// Retail: 0x06ecf190
void CMissionNag::Say(char const* name)
{
    CContentPlayerState const* const player = FindContentPlayerState(PlayerID);
    if (player == nullptr)
        return;
    WorldObjectID const shipID = player->GetShipID();
    if (IsSetID(shipID) && pub::AI::GetBehaviorID(shipID) == BEHAVIOR_DOCK)
        return;
    if (!IsSetID(SpeakerID))
    {
        char text[0x40];
        sprintf(text, "%s_0%d-", name, 1);
        LineID = (VoiceLineID)pub::GetNicknameID(text);
        pub::Player::SendNNMessage(PlayerID, LineID);
        return;
    }
    FixedString<0x40> line;
    line.Clear();
    if (PickVoiceLine(name, "-", VoiceID, &line) != 0)
        return;
    LineID = (VoiceLineID)pub::GetNicknameID(line.Data);
    CContentPlayerState const* const state = FindContentPlayerState(PlayerID);
    CSystemInfo* const system = FindSystemInfo(SystemID);
    if (system == nullptr || state == nullptr)
        return;
    if (!IsSetID(state->GetShipID()))
        return;
    StarSystemID speakerSystem = NO_SYSTEM_ID;
    pub::SpaceObj::GetSystem(SpeakerID, speakerSystem);
    if (IsSetID(speakerSystem) && speakerSystem == state->GetSystemID())
    {
        system->SendComm(SpeakerID, state->GetShipID(), LineID, NO_VOICE_ID, 0, nullptr, 0.5f);
        return;
    }
    system->SendComm(NO_OBJECT_ID, state->GetShipID(), LineID, VoiceID, SpeakerNameID, SpeakerCostume, 0.5f);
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
    CSystemInfo* const system = FindSystemInfo(SystemID);
    CContentPlayerState const* const state = FindContentPlayerState(PlayerID);
    if (!IsSetID(SpeakerID) || system == nullptr || state == nullptr)
        return true;
    if (state->GetShipID() != launch->ShipID)
        return true;
    if (!IsSetID(state->GetShipID()))
        return true;
    CContentShipBase const* const speaker = system->FindSpaceObj(SpeakerID);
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
    , TargetID(NO_OBJECT_ID)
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
    CContentPlayerState const* const state = FindContentPlayerState(PlayerID);
    CContentNpcShip const* const npc =
        IsSetID(SpeakerID) ? Mission->FindNpcByID(SpeakerID) : nullptr;
    CContentPlayerShip const* const ship = state != nullptr ? state->GetShipObject() : nullptr;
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
    unsigned int const id = NextContentTimerID();
    TimerID = id;
    pub::Controller::TimerExpired timer;
    timer.TimerID = id;
    timer.UserData = 0;
    pub::SetTimer(Mission->ControllerID, timer, NAG_TIMER_SECONDS);
}

// Without a system or a ship of the player every message is ignored.
// Retail: 0x06ecf5d0
bool CMissionNagDist::HandleMessage(pub::Controller::Message messageID, void const* messageParms)
{
    using pub::Controller::Message;
    CSystemInfo* const system = FindSystemInfo(SystemID);
    if (system == nullptr)
        return true;
    CContentPlayerState const* const player = FindContentPlayerState(PlayerID);
    if (player == nullptr)
        return true;
    if (!IsSetID(player->GetShipID()))
        return true;

    switch (messageID)
    {
    case Message::HEARTBEAT:
        OnHeartbeat(player);
        return true;
    case Message::COMM_COMPLETE:
        return OnCommComplete(
            *static_cast<pub::Controller::CommCompleteMessage const*>(messageParms));
    case Message::TIMER_EXPIRED:
        OnTimerExpired(*static_cast<pub::Controller::TimerExpired const*>(messageParms), system,
                       player);
        return true;
    case Message::DOCK_COMPLETE:
        OnDockComplete(*static_cast<pub::Controller::DockCompleteMessage const*>(messageParms),
                       player->GetShipID());
        return true;
    case Message::TRADELANE_ENTER:
        OnTradelaneEnter(*static_cast<pub::Controller::TradelaneMessage const*>(messageParms),
                         player->GetShipID());
        return true;
    case Message::DOCK_EVENT:
        OnDockEvent(*static_cast<pub::Controller::DockEventMessage const*>(messageParms),
                    player->GetShipID());
        return true;
    default:
        return true;
    }
}

void CMissionNagDist::OnHeartbeat(CContentPlayerState const* player)
{
    if (IsSetID(TargetID))
    {
        Matrix orientation;
        pub::SpaceObj::GetLocation(TargetID, Position, orientation);
    }
    if (Armed)
        return;
    Vector here;
    player->GetPosition(&here);
    double const deltaX = (double)Position.x - (double)here.x;
    double const deltaY = (double)Position.y - (double)here.y;
    double const deltaZ = (double)Position.z - (double)here.z;
    double const distSq = deltaZ * deltaZ + deltaY * deltaY + deltaX * deltaX;
    double const range = (double)Distance;
    if (distSq <= range * range)
        return;
    player->GetPosition(&LastPosition);
    Armed = true;
    StartTimer();
}

// A nag counts when its comm has ended.
bool CMissionNagDist::OnCommComplete(pub::Controller::CommCompleteMessage const& done)
{
    if (SpeakerID != done.SpeakerID && IsSetID(done.SpeakerID))
        return true;
    if (LineID != done.LastTextID)
        return true;
    if (done.Result != CommResult::SUCCESS)
        return true;
    return CountDown();
}

// Nag when the player came less than Threshold closer since the last check. A player within
// Distance stops the timer.
void CMissionNagDist::OnTimerExpired(pub::Controller::TimerExpired const& timer,
                                     CSystemInfo* system, CContentPlayerState const* player)
{
    if (!Armed)
        return;
    if (timer.TimerID != TimerID)
        return;
    float const lastX = (float)((double)LastPosition.x - Position.x);
    float const lastY = (float)((double)LastPosition.y - Position.y);
    float const lastZ = (float)((double)LastPosition.z - Position.z);
    Vector here;
    player->GetPosition(&here);
    double const deltaX = (double)here.x - (double)Position.x;
    double const deltaY = (double)here.y - (double)Position.y;
    double const deltaZ = (double)here.z - (double)Position.z;
    double const hereDist = sqrt(deltaZ * deltaZ + deltaY * deltaY + deltaX * deltaX);
    double const lastDist = sqrt((double)lastZ * lastZ +
                                 (double)lastY * lastY +
                                 (double)lastX * lastX);
    if (lastDist - hereDist >= (double)Threshold ||
        hereDist <= (double)Distance)
    {
        TimerID = 0;
        Armed = false;
        NagsLeft = NAGS_BEFORE_FAIL;
        return;
    }
    player->GetPosition(&LastPosition);
    SayTargetLine(system);
    if (!Armed)
        return;
    player->GetPosition(&LastPosition);
    StartTimer();
}

void CMissionNagDist::SayTargetLine(CSystemInfo* system)
{
    if (!IsSetID(TargetID))
    {
        Say("nag_pos");
        return;
    }
    unsigned int type = 0;
    if (pub::SpaceObj::GetType(TargetID, type) != 0)
        return;
    if ((type & OBJ_SHIP_MASK) != 0)
    {
        CContentShipBase const* const target = system->FindSpaceObj(TargetID);
        if (target == nullptr)
            return;
        if (target->IsInCombat() && NagInCombat)
            Say("nag_dst_ship");
        else if (!target->IsInCombat() && NagOutOfCombat)
            Say("nag_pos");
        else
            Armed = false;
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

// The player jumped through the target gate.
void CMissionNagDist::OnDockComplete(pub::Controller::DockCompleteMessage const& docked,
                                     WorldObjectID playerShipID)
{
    unsigned int type = 0;
    if (pub::SpaceObj::GetType(TargetID, type) != 0)
        return;
    if ((type & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) == 0)
        return;
    if (TargetID == docked.DockID && playerShipID == docked.ShipID)
        Done = true;
}

// The player entered the trade lane at the target.
void CMissionNagDist::OnTradelaneEnter(pub::Controller::TradelaneMessage const& lane,
                                       WorldObjectID playerShipID)
{
    if (TargetID == lane.EntranceRingID && playerShipID == lane.ShipID)
        Done = true;
}

// The player docks at the target.
void CMissionNagDist::OnDockEvent(pub::Controller::DockEventMessage const& dock,
                                  WorldObjectID playerShipID)
{
    if (dock.ShipID != playerShipID)
        return;
    unsigned int type = 0;
    if (pub::SpaceObj::GetType(TargetID, type) != 0)
        return;
    UniverseBaseID dockTarget = NO_BASE_ID;
    pub::SpaceObj::GetDockingTarget(TargetID, dockTarget);
    if ((type & OBJ_STATION) != 0 && IsSetID(dock.BaseID) && dockTarget == dock.BaseID)
    {
        Done = true;
        return;
    }
    if ((type & OBJ_DOCKING_RING) != 0 && TargetID == dock.TargetID)
        Done = true;
}

// The systems are updated even when the nags are clamped.
// Retail: 0x06ecef10
void CMissionScript::DispatchNagMessage(pub::Controller::Message messageID,
                                        void const* messageParms)
{
    std::map<unsigned int, std::unique_ptr<CMissionNag>>& nags = Nags;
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
    std::map<unsigned int, std::unique_ptr<CMissionNag>>::iterator it = nags.begin();
    while (it != nags.end())
    {
        CMissionNag* const nag = it->second.get();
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
    if (m_Mission->GetPlayerState() == nullptr)
        return;
    std::unique_ptr<CMissionNagGreet> nag = std::make_unique<CMissionNagGreet>();
    MsnNpc const* npc = nullptr;
    if (_stricmp(m_Speaker.Data, "none") != 0)
        npc = FindNagSpeakerNpc(m_Mission, m_Speaker);
    nag->SpeakerID = m_Mission->GetLabelObjectID(m_Speaker);
    nag->FillSpeaker(m_Mission, npc);
    m_Mission->Nags.try_emplace(m_NagID, std::move(nag));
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
    if (m_Mission->GetPlayerState() == nullptr)
        return;
    MsnNpc const* npc = nullptr;
    if (_stricmp(m_Speaker.Data, "none") != 0)
        npc = FindNagSpeakerNpc(m_Mission, m_Speaker);
    std::unique_ptr<CMissionNagDist> nag = std::make_unique<CMissionNagDist>();
    nag->SpeakerID = _stricmp(m_Speaker.Data, "none") != 0 ? m_Mission->GetLabelObjectID(m_Speaker) : NO_OBJECT_ID;
    nag->FillSpeaker(m_Mission, npc);
    nag->Mission = m_Mission;
    WorldObjectID targetObjectID = NO_OBJECT_ID;
    if (m_Target.Length != 0 && _stricmp(m_Target.Data, "position") != 0)
    {
        targetObjectID = m_Mission->GetLabelObjectID(m_Target);
    }
    else
    {
        nag->SpeakerID = NO_OBJECT_ID;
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
    m_Mission->Nags[m_NagID] = std::move(nag);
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
    if (m_Mission->GetPlayerState() == nullptr)
        return;
    MsnNpc const* npc = nullptr;
    if (_stricmp(m_Speaker.Data, "none") != 0)
        npc = FindNagSpeakerNpc(m_Mission, m_Speaker);
    std::unique_ptr<CMissionNagDist> nag = std::make_unique<CMissionNagDist>();
    nag->SpeakerID = _stricmp(m_Speaker.Data, "none") != 0 ? m_Mission->GetLabelObjectID(m_Speaker) : NO_OBJECT_ID;
    nag->FillSpeaker(m_Mission, npc);
    nag->Mission = m_Mission;
    nag->NagInCombat = m_NagInCombat;
    nag->NagOutOfCombat = m_NagOutOfCombat;
    nag->PositionMode = true;
    if (m_Target.Length != 0)
    {
        nag->TargetID = m_Mission->GetLabelObjectID(m_Target);
        Matrix orientation;
        nag->FetchTargetPosition(orientation);
    }
    else
    {
        nag->Position = m_Position;
        nag->TargetID = NO_OBJECT_ID;
    }
    nag->Distance = m_Distance;
    nag->FailMadLibID = m_FailMadLibID;
    m_Mission->Nags[m_NagID] = std::move(nag);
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
    m_Mission->Nags.erase(m_NagID);
}
