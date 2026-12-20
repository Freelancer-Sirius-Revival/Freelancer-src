// The AI requests instant entry and waits for the ship's exit event.
// CLaneAction drives the ship in between.
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class InstantTradeLaneBehavior.

#include "InstantTradeLaneBehavior.h"
#include "Common/Object.h"
#include "Common/SystemManager.h"

// Constants local to this file.
namespace
{
    // The extra argument of OnResult when the lane request was refused.
    constexpr int REQUEST_REFUSED = -1;
} // namespace

// Retail: 0x062cee50
CInstantTradeLaneBehavior::CInstantTradeLaneBehavior(int typeID)
    : CBehavior(typeID)
    , m_LaneState(ITL_STATE_START)
    , m_EntranceRing(nullptr)
    , m_SecondRing(nullptr)
    , m_LaneStart()
    , m_LaneDirection()
    , m_InTradeLane(0)
    , m_LaneRequestActive(0)
    , m_SpawnOffset(0)
{
}

CInstantTradeLaneBehavior::~CInstantTradeLaneBehavior()
{
}

// The fields are cleared only when BindContext succeeds.
// Retail: 0x062cee70
bool CInstantTradeLaneBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    bool const installed = BindContext(owner, manager, sys);

    if (!installed)
        return installed;

    m_LaneRequestActive = 0;
    m_InTradeLane = 0;
    m_EntranceRing = nullptr;
    m_SecondRing = nullptr;
    m_SpawnOffset = 0;

    return installed;
}

// Prepare for lane entry with cruise and avoidance off.
// Retail: 0x062cef10
void CInstantTradeLaneBehavior::PrepareEntry()
{
    if (m_OwnerContext == nullptr)
        return;
    SetAvoidanceAllowed(0, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);
    m_LaneState = ITL_STATE_START;
    CBehavior::OnEngage();
    m_SysMgr->Thrust.EngageCruise(false);
}

// Request an exit only if the ship has already entered the lane.
// Retail: 0x062cef40
void CInstantTradeLaneBehavior::RequestExitTradeLane()
{
    if (m_OwnerContext == nullptr)
        return;

    bool const wasInLane = (m_InTradeLane != 0);
    m_LaneRequestActive = 0;
    m_StateFlags |= BEHAVIOR_FLAG_DISENGAGE_REQUESTED;

    if (wasInLane)
    {
        m_InTradeLane = 0;

        CObject const* const obj = m_OwnerContext->Cobject();

        CShip* const ship = ObjectCast<CShip>(const_cast<CObject*>(obj), CObject::CLASS_SHIP);

        // A directive can belong to a non-ship object.
        if (ship != nullptr)
            ship->RequestExitTradelane();
    }

    CBehavior::OnDisengage();
    m_EntranceRing = nullptr;
    SetAvoidanceAllowed(0, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);
}

// Retail: 0x062ceeb0
int CInstantTradeLaneBehavior::UpdateMode()
{
    BehaviorReadiness mode = BEHAVIOR_READINESS_NOT_READY;

    if (m_OwnerContext != nullptr)
    {
        if (m_InTradeLane != 0)
            mode = BEHAVIOR_READINESS_WEIGHTED;

        if (m_EntranceRing != nullptr)
        {
            unsigned entranceType = 0;
            m_EntranceRing->GetType(entranceType);
            if ((entranceType & OBJ_TRADELANE_RING) != 0)
                mode = BEHAVIOR_READINESS_WEIGHTED;
        }
    }

    if (m_Disabled != 0)
        mode = BEHAVIOR_READINESS_DISABLED;

    m_Readiness = mode;
    return mode;
}

// A failed entry reports failure on the next update. A missing neighbour
// aborts the directive immediately, before the entry request.
// Retail: 0x062cefb0
int CInstantTradeLaneBehavior::Update()
{
    if (m_StateFlags & BEHAVIOR_FLAG_DISENGAGE_REQUESTED)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
        return m_UpdateResult;
    }

    if (m_OwnerContext == nullptr)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
        return m_UpdateResult;
    }

    switch (m_LaneState)
    {
    case ITL_STATE_START:
    {
        if (m_SecondRing == nullptr)
        {
            IObjInspect const* secondRing = nullptr;
            int const laneResult = m_OwnerContext->GetLaneStart(
                m_EntranceRing, secondRing, m_LaneStart, m_LaneDirection);

            if (laneResult != 0)
            {
                m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
                return BEHAVIOR_UPDATE_ABORTED;
            }
            m_SecondRing = secondRing;
        }

        m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
        m_LaneState = ITL_STATE_ENTER;
        m_LaneRequestActive = 1;
        return BEHAVIOR_UPDATE_RUNNING;
    }

    case ITL_STATE_ENTER:
    {
        int const enterResult = m_OwnerContext->GoTradelane(m_EntranceRing, m_SecondRing, true, m_SpawnOffset);

        if (enterResult != 0)
        {
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            m_LaneState = ITL_STATE_FAILED;
            return BEHAVIOR_UPDATE_RUNNING;
        }

        // Followers can join as soon as the leader enters.
        m_BehaviorMgr->QueueNotification(m_OwnerContext, FORMATION_NOTIFY_UPDATE_FORMATION, 0.0f);

        m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
        m_InTradeLane = 1;
        m_LaneState = ITL_STATE_IN_LANE;
        return BEHAVIOR_UPDATE_BUSY;
    }

    case ITL_STATE_LEFT_LANE:
    case ITL_STATE_FAILED:
    {
        // Save the result before OnDisengage can change the state.
        pub::AI::DirectiveResult const directiveResult = (m_LaneState == ITL_STATE_FAILED)
                                                             ? pub::AI::DIRECTIVE_RESULT_FAILED
                                                             : pub::AI::DIRECTIVE_RESULT_COMPLETED;

        m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DISENGAGE_REQUESTED);
        OnDisengage();
        m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_INSTANT_TRADE_LANE, directiveResult);
        m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
        return BEHAVIOR_UPDATE_FINISHED;
    }

    case ITL_STATE_IN_LANE:
    default:
        // HandleTargetEvent advances the state when this ship leaves.
        m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
        return BEHAVIOR_UPDATE_RUNNING;
    }
}

// Both lookups go through m_SysMgr's timer table.
// Retail: 0x062cf0f0
bool CInstantTradeLaneBehavior::AttachDirective(pub::AI::CDirectiveInstantTradelaneOp const* op)
{
    m_StateFlags &= ~BEHAVIOR_FLAG_DISENGAGE_REQUESTED;

    SystemManagerTimerTable const* const timers = &m_SysMgr->Timers;

    m_EntranceRing = timers->FindVerifiedObject(&op->TradeLaneID);
    m_SecondRing = timers->FindVerifiedObject(&op->NextRingID);
    m_SpawnOffset = op->SpawnOffset;

    if (m_EntranceRing != nullptr)
        m_StateFlags |= BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED;
    else
        m_StateFlags &= ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED;

    return m_EntranceRing != nullptr;
}

// Acts only on an EVENT_TRADELANE event whose EnteringLane is zero (the ship left a lane).
// Retail: 0x062cf1d0
void CInstantTradeLaneBehavior::HandleTargetEvent(BehaviorManagerEvent const* event)
{
    if (event->EventType != BehaviorManagerEvent::EVENT_TRADELANE)
        return;

    BehaviorTradelaneEvent const* const lane = static_cast<BehaviorTradelaneEvent const*>(event->Data);
    if (lane->EnteringLane != 0 || m_OwnerContext->GetID() != lane->ShipID)
        return;

    m_LaneState = ITL_STATE_LEFT_LANE;

    if (m_EntranceRing == nullptr)
        return;

    unsigned entranceID = m_EntranceRing->GetID();
    (void)m_OwnerContext->RequestCancel(REQUEST_EVENT_TRADELANE, &entranceID, 0);
}

// A refusal cancels the pending request even if the ship has already joined.
// Retail: 0x062cf150
bool CInstantTradeLaneBehavior::OnResult(int /*requestType*/, int /*response*/, int extra)
{
    if (extra != REQUEST_REFUSED)
    {
        m_LaneRequestActive = 1;
        m_LaneState = ITL_STATE_ENTER;
        return false;
    }

    m_LaneState = ITL_STATE_FAILED;

    if (m_LaneRequestActive != 0)
    {
        // A later directive may have replaced the entrance with an invalid ring.
        if (m_EntranceRing != nullptr)
        {
            unsigned entranceID = m_EntranceRing->GetID();
            (void)m_OwnerContext->RequestCancel(REQUEST_EVENT_TRADELANE, &entranceID, 0);
        }

        m_LaneRequestActive = 0;
    }

    if (m_InTradeLane != 0)
    {
        m_InTradeLane = 0;
        m_LaneState = ITL_STATE_FAILED;
    }

    return false;
}
