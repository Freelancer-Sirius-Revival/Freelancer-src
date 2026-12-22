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

std::vector<unsigned int> g_RmObjectiveZones;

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
CDestroyMission::CDestroyMission(unsigned int const* controllerID, CRandomMissionData* data)
    : CRandomMissionObject(controllerID, data)
    , m_MissionData(data)
{
    m_DestSystem = FindSystemInfo(&m_MissionData->DestSys);
    MissionType = m_MissionData->Offers.front()->Type;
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
int CDestroyMission::GetTargetSystemID()
{
    if (!m_RunningMachines.empty())
    {
        CRmRuntimeMachine* const machine = DmLookupMachine(m_RunningMachines[0]);
        if (machine != nullptr)
            return (int)machine->GetSystemID();
    }
    return (int)m_DestSystem->GetSystemID();
}

// Retail: 0x06eef730
int CDestroyMission::GetJumpPreference()
{
    return m_MissionData->JumpPref;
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
    Reward = (unsigned int)m_MissionData->Reward;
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
        unsigned int const target = m_PlayerStates[0]->GetPlayerID();
        pub::Player::DisplayMissionMessage(target, text, MISSION_MSG_RANDOM_FAILURE, true);
    }
    CRandomMissionObject::FailMission(reason);
}

// Only the leaving player sees the reason.
// Retail: 0x06ef0390
void CDestroyMission::RemoveMissionPlayer(unsigned int playerID, RmFailReason reason)
{
    FmtStr text;
    text.BeginMadLib(GetReasonIDs(reason));
    pub::Player::DisplayMissionMessage(playerID, text, MISSION_MSG_RANDOM_FAILURE, false);
    CRandomMissionObject::RemoveMissionPlayer(playerID, reason);
}

// Retail: 0x06ef01d0
unsigned int CDestroyMission::GetReasonIDs(RmFailReason reason)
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
    for (CRmOffer* offer : m_MissionData->Offers)
    {
        CRmRuntimeMachine* machine = nullptr;
        offer->Mission = this;
        CreateRmRuntimeMachine(offer, &machine);
        // Every offer has a machine type for which CreateRmRuntimeMachine builds a machine.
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
    // How long the title shows before the machines are created.
    constexpr float BRIEF_SECONDS = 1.1f;
    constexpr float MACHINE_START_DELAY = 0.01f;

    if (state < 0)
    {
        using pub::Controller::Message;
        if (event->GetEventType() == SMET_CONTROLLER)
        {
            // ControllerID holds the id of the controller message.
            CSMControllerEvent const* controller = static_cast<CSMControllerEvent const*>(event);
            switch ((Message)controller->ControllerID)
            {
            case Message::HEARTBEAT:
                RefreshAllObjectives();
                CRandomMissionObject::OnStateEvent(event, DM_ANY_STATE);
                return true;
            case Message::OBJECT_DESTROYED:
                if (m_RunningMachines.empty())
                    CRandomMissionObject::OnStateEvent(event, DM_ANY_STATE);
                return true;
            case Message::DOCK_REQUEST:
            case Message::SHIP_LEFT_SYSTEM:
                CRandomMissionObject::OnStateEvent(event, DM_ANY_STATE);
                return true;
            case Message::DOCK_EVENT:
                CRandomMissionObject::OnStateEvent(event, DM_ANY_STATE);
                return true;
            case Message::GROUP_MEMBER_LEFT:
            {
                CRmPlayerLeftMessage left(*static_cast<unsigned int const*>(controller->DataPtr));
                for (int index = 0; index < (int)m_RunningMachines.size(); ++index)
                    SendImmediateMessage(&left, m_RunningMachines[index]);
                CRandomMissionObject::OnStateEvent(event, DM_ANY_STATE);
                return true;
            }
            case Message::PLAYER_SAVE:
            {
                pub::Controller::PlayerSaveMessage const* save =
                    static_cast<pub::Controller::PlayerSaveMessage const*>(controller->DataPtr);
                if (pub::SinglePlayer() && save->PlayerID == PlayerState->GetPlayerID())
                {
                    CRmRuntimeMachine* const first =
                        m_RunningMachines.empty() ? nullptr : DmLookupMachine(m_RunningMachines[0]);
                    if (first == nullptr || first->CanSave())
                    {
                        FILE* file = save->File;
                        fprintf(file, "[RandomMission]\n");
                        fprintf(file, "type = %s\n", "DestroyMission");
                        m_MissionData->Save(file);
                    }
                }
                CRandomMissionObject::OnStateEvent(event, DM_ANY_STATE);
                return true;
            }
            default:
                CRandomMissionObject::OnStateEvent(event, DM_ANY_STATE);
                return true;
            }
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

    if (state == DM_STATE_BRIEF)
    {
        if (RmIsEnterEvent(event))
        {
            MissionTitle.Destroy();
            MissionTitle = FmtStr();
            MissionOffer.Destroy();
            MissionOffer = FmtStr();
            MissionTitle.BeginMadLib(IDS_MISSION_TYPE_KILL_SHIPS + m_MissionData->Offers.front()->Type);
            MissionOffer = m_MissionData->Description;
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

    if (state == DM_STATE_LAUNCH)
    {
        if (!RmIsEnterEvent(event))
            return false;
        CreateRuntimeMachines();
        if (m_PendingMachines.empty())
            return true;

        unsigned int const id = m_PendingMachines[0];
        AppendUnique(&m_StartingMachines, id);
        DmEraseFirst(&m_PendingMachines, id);
        CStateMachineMessage start(RM_MSG_START_MACHINE);
        SendDelayedMessage(&start, MACHINE_START_DELAY, id);
        return true;
    }

    if (state == DM_STATE_SUCCEEDED)
    {
        if (!RmIsEnterEvent(event))
            return false;
        OnMissionSucceed();
        return true;
    }

    if (state == DM_STATE_FAILED)
    {
        if (!RmIsEnterEvent(event))
            return false;
        FailMission(m_FailReason);
        return true;
    }

    if (state != DM_STATE_RUNNING)
        return false;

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
    {
        SetState(DM_STATE_SUCCEEDED);
        return true;
    }
    unsigned int const id = m_PendingMachines[0];
    AppendUnique(&m_StartingMachines, id);
    DmEraseFirst(&m_PendingMachines, id);
    CStateMachineMessage start(RM_MSG_START_MACHINE);
    SendDelayedMessage(&start, MACHINE_START_DELAY, id);
    return true;
}

IDLL* CreateDestroyMission(char const* /*Name*/, unsigned int controllerID, void const* parms)
{
    pub::Controller::CCreateParms* base =
        const_cast<pub::Controller::CCreateParms*>(static_cast<pub::Controller::CCreateParms const*>(parms));
    return new (std::nothrow) CDestroyMission(&controllerID, static_cast<CRandomMissionData*>(base));
}
