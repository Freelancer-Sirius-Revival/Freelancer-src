// The triggers and the machine group of the random mission runtime machine. Declared in
// RandomMissionRuntime.h.
//
// Retail: Content.dll.

#include "Core/StaticIDs.h"

#include "RandomMissionRuntime.h"

#include "RandomMissionEvents.h"
#include "NPCs/ContentShipBase.h"
#include "Core/ContentInternal.h"
#include "Core/ContentMessageRouter.h"
#include "Core/ContentPlayerState.h"
#include "NPCs/ContentSpaceObj.h"
#include "Universe/SystemInfo.h"
#include "Common/CmnMisc.h"

#include <algorithm>

unsigned int const RM_MSG_TRIGGER_FIRED = CStateMachineMessage::GenerateUniqueMessageType();

// Helpers local to this file.
namespace
{
    double RmTriggerDistanceSq(CContentPlayerState const* player, Vector const& center)
    {
        Vector position;
        player->GetShipObject()->GetPosition(&position);
        double const dx = (double)position.x - (double)center.x;
        double const dy = (double)position.y - (double)center.y;
        double const dz = (double)position.z - (double)center.z;
        return dz * dz + dx * dx + dy * dy;
    }
} // namespace

CRmTriggerFiredMessage::CRmTriggerFiredMessage(unsigned int cookie, bool final,
                                               unsigned int activator)
    : CStateMachineMessage(RM_MSG_TRIGGER_FIRED)
    , Cookie(cookie)
    , Final(final)
    , Activator(activator)
{
}

// Retail: 0x06f71840
CStateMachineMessage* CRmTriggerFiredMessage::Clone() const
{
    return new CRmTriggerFiredMessage(*this);
}

// Retail: 0x06f70ff0
CRmTrigger::CRmTrigger(unsigned int cookie, unsigned int ownerID, bool oneShot,
                       float rearmDelay)
    : CStateMachineMessageHandler(g_MessageRouter)
    , m_OwnerID(ownerID)
    , m_OneShot(oneShot)
    , m_RearmDelay(rearmDelay)
    , m_Cookie(cookie)
{
}

// Retail: 0x06f71090
bool CRmTrigger::OnStateEvent(CSMEventData const* event, int const& state)
{
    if (state < 0)
        return false;
    if (state == RM_TRIGGER_IDLE)
        OnIdle(event, state);
    else if (state == RM_TRIGGER_ARMED)
        OnArmed(event, state);
    else if (state == RM_TRIGGER_FIRED)
        OnFired(event, state);
    else if (state == RM_TRIGGER_REARM_WAIT)
        OnRearmWait(event, state);
    else if (state == RM_TRIGGER_DONE)
        OnDone(event, state);
    return false;
}

// Retail: 0x06f71080
void CRmTrigger::SetActivator(unsigned int activator)
{
    m_Activator = activator;
}

// Retail: 0x06f71100
bool CRmTrigger::OnIdle(CSMEventData const* event, int const& state)
{
    if (state == RM_TRIGGER_IDLE && RmIsEnterEvent(event))
    {
        SetState(RM_TRIGGER_ARMED);
        return true;
    }
    return false;
}

// Retail: 0x06f71140
bool CRmTrigger::OnFired(CSMEventData const* event, int const& state)
{
    if (state != RM_TRIGGER_FIRED || !RmIsEnterEvent(event))
        return false;
    Fire();
    if (m_OneShot)
    {
        SetState(RM_TRIGGER_DONE);
        return true;
    }
    if (m_RearmDelay > 0.0f)
        SetState(RM_TRIGGER_REARM_WAIT);
    else
        SetState(RM_TRIGGER_ARMED);
    return true;
}

// Retail: 0x06f711c0
bool CRmTrigger::OnRearmWait(CSMEventData const* event, int const& state)
{
    if (state != RM_TRIGGER_REARM_WAIT ||
        !IsRmControllerEvent(event, pub::Controller::Message::HEARTBEAT))
        return false;
    double const now = GetContentGameTime();
    double const delay = (double)m_RearmDelay;
    if (GetContentTimeDistance(now, m_LastFireTime) > delay)
        SetState(RM_TRIGGER_ARMED);
    return true;
}

// Retail: 0x06f9a6f0
bool CRmTrigger::OnDone(CSMEventData const* /*event*/, int const& /*state*/)
{
    return false;
}

// Retail: 0x06f71240
void CRmTrigger::Fire()
{
    m_LastFireTime = GetContentGameTime();
    bool final = false;
    if (m_LastFireTime != -1.0 && m_OneShot)
        final = true;
    // Seconds.
    constexpr float FIRED_MESSAGE_DELAY = 0.01f;
    CRmTriggerFiredMessage message(m_Cookie, final, m_Activator);
    SendDelayedMessage(&message, FIRED_MESSAGE_DELAY, m_OwnerID);
}

// Retail: 0x06f712e0
CRmProximityTrigger::CRmProximityTrigger(unsigned int cookie, unsigned int ownerID,
                                         StarSystemID systemID, Vector const& center,
                                         float radius,
                                         std::vector<CContentPlayerState*> const* players)
    : CRmTrigger(cookie, ownerID, true, RM_ONE_SHOT_REARM_DELAY)
    , m_Center(center)
    , m_RadiusSq(radius * radius)
    , m_SystemID(systemID)
    , m_Players(players)
{
}

// The first ship in range is the activator.
// Retail: 0x06f713f0
bool CRmProximityTrigger::OnArmed(CSMEventData const* event, int const& state)
{
    if (state != RM_TRIGGER_ARMED ||
        !IsRmControllerEvent(event, pub::Controller::Message::HEARTBEAT))
        return false;
    for (CContentPlayerState const* player : *m_Players)
    {
        if (player->GetShipObject() == nullptr || player->GetSystemRecord()->GetSystemID() != m_SystemID)
            continue;
        if (RmTriggerDistanceSq(player, m_Center) <= (double)m_RadiusSq)
        {
            SetActivator((unsigned int)player->GetShipID());
            SetState(RM_TRIGGER_FIRED);
            return true;
        }
    }
    return true;
}

// Retail: 0x06f714d0
CRmTimerTrigger::CRmTimerTrigger(unsigned int cookie, unsigned int ownerID, float delay)
    : CRmTrigger(cookie, ownerID, true, RM_ONE_SHOT_REARM_DELAY)
    , m_Delay(delay)
{
}

// Retail: 0x06f71560
bool CRmTimerTrigger::OnArmed(CSMEventData const* event, int const& state)
{
    if (state != RM_TRIGGER_ARMED)
        return false;
    if (RmIsEnterEvent(event))
    {
        CStateMachineMessage timeout(SMM_TIMEOUT);
        SendDelayedMessageToMe(&timeout, m_Delay, SMMS_SELF, 0);
        return true;
    }
    if (IsRmMessage(this, event, SMM_TIMEOUT))
    {
        SetState(RM_TRIGGER_FIRED);
        return true;
    }
    return false;
}

// Retail: 0x06f71660
CRmProximityLeaveTrigger::CRmProximityLeaveTrigger(
    unsigned int cookie, unsigned int ownerID, StarSystemID systemID,
    Vector const& center, float radius, std::vector<CContentPlayerState*> const* players)
    : CRmTrigger(cookie, ownerID, true, RM_ONE_SHOT_REARM_DELAY)
    , m_Center(center)
    , m_RadiusSq(radius * radius)
    , m_SystemID(systemID)
    , m_Players(players)
{
}

// The last ship within 100 km is the activator.
// Retail: 0x06f71740
bool CRmProximityLeaveTrigger::OnArmed(CSMEventData const* event, int const& state)
{
    if (state != RM_TRIGGER_ARMED ||
        !IsRmControllerEvent(event, pub::Controller::Message::HEARTBEAT))
        return false;
    constexpr double ACTIVATOR_RANGE_SQ = 1.0e10;
    CContentPlayerState const* last = nullptr;
    for (CContentPlayerState const* player : *m_Players)
    {
        if (player->GetShipObject() == nullptr || player->GetSystemRecord()->GetSystemID() != m_SystemID)
            continue;
        double const distanceSq = RmTriggerDistanceSq(player, m_Center);
        if (distanceSq <= (double)m_RadiusSq)
            return true;
        if (distanceSq < ACTIVATOR_RANGE_SQ)
            last = player;
    }
    if (last != nullptr)
        SetActivator((unsigned int)last->GetShipID());
    SetState(RM_TRIGGER_FIRED);
    return true;
}

// Retail: 0x06f718b0
CRmMachineGroup::CRmMachineGroup(IMessageRouter* router)
    : CStateMachineGroup(router)
{
}

// Retail: 0x06f71920
CRmMachineGroup::~CRmMachineGroup()
{
    while (!m_Machines.empty())
    {
        RemoveStateMachine(m_Machines.front());
        m_Machines.erase(m_Machines.begin());
    }
    while (!m_MachinesOfState.empty())
    {
        RemoveStateMachine(m_MachinesOfState.front());
        m_MachinesOfState.erase(m_MachinesOfState.begin());
    }
}

// Removed at the next state change.
// Retail: 0x06f71bd0
void CRmMachineGroup::AddMachineForState(CStateMachineMessageHandler* machine)
{
    AddStateMachine(machine);
    unsigned int const id = static_cast<CMessageHandler*>(machine)->GetID();
    m_MachinesOfState.push_back(id);
}

// Stays until it is removed.
// Retail: 0x06f71da0
void CRmMachineGroup::AddMachine(CStateMachineMessageHandler* machine)
{
    AddStateMachine(machine);
    unsigned int const id = static_cast<CMessageHandler*>(machine)->GetID();
    m_Machines.push_back(id);
}

// Retail: 0x06f71af0
void CRmMachineGroup::RemoveMachine(unsigned int id)
{
    RemoveStateMachine(id);
    std::vector<unsigned int>::iterator const newEnd =
        std::remove(m_MachinesOfState.begin(), m_MachinesOfState.end(), id);
    if (newEnd != m_MachinesOfState.end())
    {
        m_MachinesOfState.erase(newEnd, m_MachinesOfState.end());
        return;
    }
    m_Machines.erase(std::remove(m_Machines.begin(), m_Machines.end(), id), m_Machines.end());
}

// The enter event can ask for another change.
// Retail: 0x06f71a30
void CRmMachineGroup::HandleStateChange()
{
    while (m_PendingChange)
    {
        CSMEventData exit(SMET_EXIT);
        OnStateEvent(&exit, m_CurrentState);
        while (!m_MachinesOfState.empty())
        {
            RemoveStateMachine(m_MachinesOfState.front());
            m_MachinesOfState.erase(m_MachinesOfState.begin());
        }
        m_CurrentState = m_PendingState;
        m_PendingChange = 0;
        CSMEventData enter(SMET_ENTER);
        OnStateEvent(&enter, m_CurrentState);
    }
}
