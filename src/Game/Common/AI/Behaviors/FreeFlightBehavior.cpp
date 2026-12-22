// The player steers the ship.
//
// Declared in FreeFlightBehavior.h.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class FreeFlightBehavior.

#include "FreeFlightBehavior.h"
#include "Common/SystemManager.h"

// Constants local to this file.
namespace
{
    // In metres. So far away that the goto never ends.
    constexpr float UNREACHABLE_COORDINATE = 1000000.0f;
} // namespace

// Retail: 0x062c6d10
CFreeFlightBehavior::CFreeFlightBehavior()
    : CGotoBehavior()
{
}

// Retail: 0x062c6df0
CFreeFlightBehavior::~CFreeFlightBehavior()
{
}

// Retail: 0x062c6ee0
void CFreeFlightBehavior::OnEngage()
{
    CBehavior::OnEngage();
    m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    m_CruiseRangePending = true;
    m_Move.SetMaxThrustBearing(PI_FLOAT);
    m_ArrivalRange = 0.0f;
    m_Move.SetArrivalRange(0.0f);
    m_Move.SetStopStyle(MOVE_STOP_FLY_THROUGH);
    SystemManager* const sys = m_SysMgr;
    SetAvoidanceAllowed(sys->Thrust.AutoAvoidance, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);
    m_GotoKind = GOTO_KIND_POINT;
    m_SteerAxisSet = true;
    m_SteerAxis = {0.0f, 0.0f, 0.0f};
    m_OwnerContext->GetThrottle(m_UserThrottle);
    m_OwnerContext->IsCruiseActive(m_UserCruise);
    if (m_UserThrottle < 0.0f)
    {
        m_UserThrottle = 1.0f;
        m_BrakeReverse = true;
    }
    else
    {
        m_BrakeReverse = false;
    }
    m_Destination = {UNREACHABLE_COORDINATE, UNREACHABLE_COORDINATE, UNREACHABLE_COORDINATE};
}

// Skips CGotoBehavior::OnDisengage.
// Retail: 0x062c6fc0
void CFreeFlightBehavior::OnDisengage()
{
    CBehavior::OnDisengage();
}

// Retail: 0x062d1730
EvaluateResult CFreeFlightBehavior::Evaluate(unsigned int context)
{
    (void)context;
    return EVAL_AVAILABLE;
}

// Retail: 0x062c6fd0
bool CFreeFlightBehavior::OnApplyDirective(pub::AI::CBaseOp const* directiveOp)
{
    (void)directiveOp;
    m_StateFlags = (unsigned char)((m_StateFlags & ~BEHAVIOR_FLAG_DISENGAGE_REQUESTED) | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    m_SteerAxis = {0.0f, 0.0f, 0.0f};
    m_UserThrottle = 0.0f;
    m_UserCruise = false;
    return true;
}

// Retail: 0x062c7000
void CFreeFlightBehavior::EngageEngine(bool on)
{
    m_UserEngineOn = on;
    m_UserCruise = false;
}
