// CDestroyMission, the "DestroyMission" controller: it runs a runtime machine per offer of the
// random mission, one after the other. Declared in RandomMissionObject.h.
//
// Retail: Content.dll.

#include "RandomMission.h"
#include "RandomMissionObject.h"
#include "RandomMissionEvents.h"
#include "Core/ContentMessageRouter.h"
#include "Common/CmnMisc.h"
#include "Resources/StringIDs.h"

#include "Bases/BaseDB.h"
#include "Core/StaticIDs.h"
#include "Core/DefaultID.h"
#include "Core/ContentInternal.h"
#include "Core/IDLists.h"
#include "Core/ContentPlayerState.h"
#include "NPCs/FactionProps.h"
#include "Encounters/RandomEncounters.h"
#include "RandomMissionDB.h"
#include "RandomMissionGen.h"
#include "RandomMissionMachine.h"
#include "Universe/SystemConnections.h"
#include "Universe/SystemInfo.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Common/WeightedVector.h"
#include "X86Math/X86Math.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <vector>

using pub::Controller::Message;
using pub::Controller::ReadMessage;

// This file's message type. Nothing reads it; creating it only advances the generator.
unsigned int const DESTROY_MISSION_MESSAGE_TYPE = CStateMachineMessage::GenerateUniqueMessageType();

// Helpers local to this file.
namespace
{
    // Passed to CRandomMissionObject::OnStateEvent for the messages of every state.
    int const DM_ANY_STATE = -1;

    // Null for an unknown id.
    CRmRuntimeMachine* DmLookupMachine(unsigned int id)
    {
        CMessageHandler* const handler = g_MessageRouter->LookupHandlerByID(id);
        if (handler == nullptr)
            return nullptr;
        return static_cast<CRmRuntimeMachine*>(handler);
    }

    void DmEraseFirst(std::vector<unsigned int>* ids, unsigned int id)
    {
        std::vector<unsigned int>::iterator it = std::find(ids->begin(), ids->end(), id);
        if (it != ids->end())
            ids->erase(it);
    }
} // namespace

// The mission data must have an offer.
// Retail: 0x06eef3d0
CDestroyMission::CDestroyMission(ContentControllerID controllerID, CRandomMissionData* data)
    : CRandomMissionObject(controllerID, data)
{
    m_DestSystem = FindSystemInfo(m_Data->DestSys);
    MissionType = m_Data->Offers.front()->Type;
    CSMEventData const enter(SMET_ENTER);
    CStateMachineGroup::Process(&enter);
}

// Retail: 0x06eef550
CDestroyMission::~CDestroyMission()
{
    for (int index = 0; index < (int)m_RunningMachines.size(); ++index)
        CStateMachineGroup::RemoveStateMachine(m_RunningMachines[index]);
    RemoveDyingMachines();
}

// The system of the first running machine, else the destination system.
// Retail: 0x06eef6e0
StarSystemID CDestroyMission::GetTargetSystemID()
{
    if (!m_RunningMachines.empty())
    {
        CRmRuntimeMachine* const machine = DmLookupMachine(m_RunningMachines[0]);
        if (machine != nullptr)
            return machine->GetSystemID();
    }
    return m_DestSystem->GetSystemID();
}

// Retail: 0x06eef730
ConnectionType CDestroyMission::GetJumpPreference() const
{
    return m_Data->JumpPref;
}

// Retail: 0x06ea1480
bool CDestroyMission::FailOnPlayerDeath()
{
    return false;
}

// The machines shut down before the mission ends.
// Retail: 0x06ef0480
void CDestroyMission::EndMission()
{
    for (int index = 0; index < (int)m_RunningMachines.size(); ++index)
    {
        CRmRuntimeMachine* const machine = DmLookupMachine(m_RunningMachines[index]);
        if (machine != nullptr)
            machine->Shutdown();
    }
    CMissionObject::EndMission();
}

// Retail: 0x06ef0460
void CDestroyMission::OnMissionSucceed()
{
    Reward = (unsigned int)m_Data->Reward;
    CRandomMissionObject::OnMissionSucceed();
}

// The reason is shown to the first player's group.
// Retail: 0x06ef02a0
void CDestroyMission::FailMission(RmFailReason reason)
{
    FmtStr text;
    text.BeginMadLib(GetReasonIDs(reason));
    if (!m_PlayerStates.empty())
    {
        GameClientID const target = m_PlayerStates[0]->GetPlayerID();
        pub::Player::DisplayMissionMessage(target, text, MISSION_MSG_RANDOM_FAILURE, true);
    }
    CRandomMissionObject::FailMission(reason);
}

// Only the leaving player sees the reason.
// Retail: 0x06ef0390
void CDestroyMission::RemoveMissionPlayer(GameClientID playerID, RmFailReason reason)
{
    if (!IsWon())
    {
        FmtStr text;
        text.BeginMadLib(GetReasonIDs(reason));
        pub::Player::DisplayMissionMessage(playerID, text, MISSION_MSG_RANDOM_FAILURE, false);
    }
    CRandomMissionObject::RemoveMissionPlayer(playerID, reason);
}

bool CDestroyMission::IsWon() const
{
    if (m_RunningMachines.empty() || !m_StartingMachines.empty() || !m_PendingMachines.empty())
        return false;
    CRmRuntimeMachine const* const machine = DmLookupMachine(m_RunningMachines[0]);
    return machine != nullptr && machine->IsWon();
}

// Retail: 0x06ef01d0
unsigned int CDestroyMission::GetReasonIDs(RmFailReason reason) const
{
    switch (reason)
    {
    case RM_FAIL_UNKNOWN_0: return IDS_MISSION_FAILED;
    case RM_FAIL_LEFT_GROUP: return IDS_MISSION_FAILED_ABORTED;
    case RM_FAIL_PLAYER_LOST_SP: return IDS_MISSION_FAILED_DIED;
    case RM_FAIL_PLAYER_LOST_MP: return IDS_MISSION_FAILED_NO_GROUP_LIVES;
    case RM_FAIL_TRACTOR_LOOT_DESTROYED: return IDS_MISSION_FAILED_CARGO_DESTROYED;
    case RM_FAIL_RETURN_LOOT_DESTROYED: return IDS_MISSION_FAILED_POD_DESTROYED;
    case RM_FAIL_DESTROY_LOOT_LOST: return IDS_MISSION_FAILED_CARGO_ABANDONED;
    case RM_FAIL_TRACTOR_LOOT_LOST: return IDS_MISSION_FAILED_CARGO_ABANDONED_2;
    case RM_FAIL_RETURN_LOOT_LOST: return IDS_MISSION_FAILED_POD_ABANDONED;
    case RM_FAIL_LOOT_HOLDER_DIED: return IDS_MISSION_FAILED_LOST_IN_TRANSIT;
    case RM_FAIL_LOOT_DOCKED_ELSEWHERE: return IDS_MISSION_FAILED_POD_AT_WRONG_BASE;
    case RM_FAIL_LEFT_COMBAT_SP: return IDS_MISSION_FAILED_RAN_FROM_BATTLE;
    case RM_FAIL_LEFT_COMBAT_MP: return IDS_MISSION_FAILED_GROUP_LEFT_BATTLE;
    case RM_FAIL_DOCKED: return IDS_MISSION_FAILED_RAN_FROM_BATTLE;
    case RM_FAIL_LOGGED_OUT: return IDS_MISSION_FAILED_2;
    default: return IDS_BLANK;
    }
}

// Retail: 0x06ef0100
void CDestroyMission::CreateRuntimeMachines()
{
    for (RefHandle<CRmOffer> const& offer : m_Data->Offers)
    {
        offer->Mission = this;
        // Every offer has a machine type for which CreateRmRuntimeMachine builds a machine.
        CRmRuntimeMachine* const machine = CreateRmRuntimeMachine(offer);
        unsigned int const id = static_cast<CMessageHandler*>(machine)->GetID();
        AddStateMachine(machine);
        AppendUnique(&m_PendingMachines, id);
    }
}

// Shows the title, creates the machines and runs them one after the other. The mission fails
// with the first machine that fails and succeeds after the last one.
// Retail: 0x06eef740
bool CDestroyMission::OnStateEvent(CSMEventData const* event, int const& state)
{
    if (state < 0)
        return HandleAnyState(event);

    switch (state)
    {
    case DM_STATE_BRIEF:
        return HandleBrief(event);
    case DM_STATE_LAUNCH:
        if (!RmIsEnterEvent(event))
            return false;
        CreateRuntimeMachines();
        if (!m_PendingMachines.empty())
            StartNextMachine();
        return true;
    case DM_STATE_RUNNING:
        return HandleRunning(event);
    case DM_STATE_SUCCEEDED:
        if (!RmIsEnterEvent(event))
            return false;
        OnMissionSucceed();
        return true;
    case DM_STATE_FAILED:
        if (!RmIsEnterEvent(event))
            return false;
        FailMission(m_FailReason);
        return true;
    default:
        return false;
    }
}

bool CDestroyMission::HandleAnyState(CSMEventData const* event)
{
    if (event->GetEventType() == SMET_CONTROLLER)
    {
        HandleControllerEvent(static_cast<CSMControllerEvent const*>(event));
        return true;
    }
    CStateMachineMessage const* started = RmMessageOf(this, event, RM_MSG_MACHINE_STARTED);
    if (started != nullptr)
    {
        if (m_RunningMachines.empty())
            SetState(DM_STATE_RUNNING);
        unsigned int const sender = started->Sender;
        DmEraseFirst(&m_StartingMachines, sender);
        AppendUnique(&m_RunningMachines, sender);
        return true;
    }
    if (IsRmMessage(this, event, RM_MSG_REFRESH_OBJECTIVES))
    {
        RefreshAllObjectives();
        return true;
    }
    return false;
}

// The base class gets every message, except OBJECT_DESTROYED while a machine runs and
// ABORT_MISSION when the mission is won.
void CDestroyMission::HandleControllerEvent(CSMControllerEvent const* controller)
{
    switch ((Message)controller->MessageID)
    {
    case Message::HEARTBEAT:
        RefreshAllObjectives();
        break;
    case Message::OBJECT_DESTROYED:
        if (!m_RunningMachines.empty())
            return;
        break;
    case Message::ABORT_MISSION:
        if (IsWon())
            return;
        break;
    case Message::GROUP_MEMBER_LEFT:
    {
        CRmPlayerLeftMessage left(ReadMessage<Message::GROUP_MEMBER_LEFT>(controller->DataPtr));
        for (int index = 0; index < (int)m_RunningMachines.size(); ++index)
            SendImmediateMessage(&left, m_RunningMachines[index]);
        break;
    }
    case Message::PLAYER_SAVE:
        OnPlayerSave(ReadMessage<Message::PLAYER_SAVE>(controller->DataPtr));
        break;
    default:
        break;
    }
    CRandomMissionObject::OnStateEvent(controller, DM_ANY_STATE);
}

void CDestroyMission::OnPlayerSave(pub::Controller::PlayerSaveMessage const& save)
{
    if (!pub::SinglePlayer() || save.PlayerID != PlayerState->GetPlayerID())
        return;
    CRmRuntimeMachine const* const first =
        m_RunningMachines.empty() ? nullptr : DmLookupMachine(m_RunningMachines[0]);
    if (first != nullptr && !first->CanSave())
        return;
    fprintf(save.File, "[RandomMission]\n");
    fprintf(save.File, "type = %s\n", "DestroyMission");
    m_Data->Save(save.File);
}

bool CDestroyMission::HandleBrief(CSMEventData const* event)
{
    // How long the title shows before the machines are created.
    constexpr float BRIEF_SECONDS = 1.1f;

    if (RmIsEnterEvent(event))
    {
        MissionTitle.Destroy();
        MissionTitle = FmtStr();
        MissionOffer.Destroy();
        MissionOffer = FmtStr();
        MissionTitle.BeginMadLib(IDS_MISSION_TYPE_KILL_SHIPS + m_Data->Offers.front()->Type);
        MissionOffer = m_Data->Description;
        CStateMachineMessage timeout(SMM_TIMEOUT);
        SendDelayedMessageToMe(&timeout, BRIEF_SECONDS, SMMS_SELF, 0);
        return true;
    }
    if (IsRmMessage(this, event, SMM_TIMEOUT))
    {
        SetState(DM_STATE_LAUNCH);
        return true;
    }
    return false;
}

bool CDestroyMission::HandleRunning(CSMEventData const* event)
{
    CStateMachineMessage const* failed = RmMessageOf(this, event, RM_MSG_MACHINE_FAILED);
    if (failed != nullptr)
    {
        DmEraseFirst(&m_RunningMachines, failed->Sender);
        RemoveStateMachine(failed->Sender);
        m_FailReason = static_cast<CRmMachineFailedMessage const*>(failed)->Reason;
        SetState(DM_STATE_FAILED);
        return true;
    }
    CStateMachineMessage const* succeeded = RmMessageOf(this, event, RM_MSG_MACHINE_SUCCEEDED);
    if (succeeded == nullptr)
        return false;
    DmEraseFirst(&m_RunningMachines, succeeded->Sender);
    RemoveStateMachine(succeeded->Sender);
    if (!m_RunningMachines.empty() || !m_StartingMachines.empty())
        return true;
    if (m_PendingMachines.empty())
        SetState(DM_STATE_SUCCEEDED);
    else
        StartNextMachine();
    return true;
}

void CDestroyMission::StartNextMachine()
{
    // Seconds.
    constexpr float MACHINE_START_DELAY = 0.01f;
    unsigned int const id = m_PendingMachines[0];
    AppendUnique(&m_StartingMachines, id);
    DmEraseFirst(&m_PendingMachines, id);
    CStateMachineMessage start(RM_MSG_START_MACHINE);
    SendDelayedMessage(&start, MACHINE_START_DELAY, id);
}

IDLL* CreateDestroyMission(char const* /*Name*/, ContentControllerID controllerID, void const* parms)
{
    pub::Controller::CCreateParms* base =
        const_cast<pub::Controller::CCreateParms*>(static_cast<pub::Controller::CCreateParms const*>(parms));
    return new (std::nothrow) CDestroyMission(controllerID, static_cast<CRandomMissionData*>(base));
}
