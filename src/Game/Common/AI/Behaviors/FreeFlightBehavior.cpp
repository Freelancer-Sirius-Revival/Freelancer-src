// The FreeFlight behavior: a GotoBehavior with no real destination, flown along a steering axis
// and throttle that are set from outside.
//
// The class is declared in FreeFlightBehavior.h; only the constructor and a few slots
// differ from GotoBehavior. Obstacle avoidance follows ThrustManager's auto-avoidance flag.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class FreeFlightBehavior.

#include "FreeFlightBehavior.h"
#include "Common/SystemManager.h"

// Constants local to this file.
namespace
{
    // Each coordinate of the destination OnEngage sets, far enough that the goto never
    // arrives.
    constexpr float UNREACHABLE_COORDINATE = 1000000.0f;
} // namespace

// Retail: 0x062c6d10
CFreeFlightBehavior::CFreeFlightBehavior(int typeID)
    : CGotoBehavior(typeID)
{
}

// Only the ~CGotoBehavior chain.
// Retail: 0x062c6df0
CFreeFlightBehavior::~CFreeFlightBehavior()
{
}

// Use a distant destination to keep Goto running under the player's steering input.
// Retail: 0x062c6ee0
void CFreeFlightBehavior::OnEngage()
{
    CBehavior::OnEngage();
    m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    m_CruiseRangePending = 1;
    m_Move.SetMaxThrustBearing(PI_FLOAT);
    m_ArrivalRange = 0.0f;
    m_Move.SetArrivalRange(0.0f);
    m_Move.SetStopStyle(MOVE_STOP_FLY_THROUGH);
    // Avoidance follows ThrustManager::AutoAvoidance.
    SystemManager* const sys = m_SysMgr;
    SetAvoidanceAllowed(sys->Thrust.AutoAvoidance, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);
    m_GotoKind = GOTO_KIND_POINT;
    m_SteerAxisSet = 1;
    m_SteerAxis = {0.0f, 0.0f, 0.0f};
    m_OwnerContext->GetThrottle(m_UserThrottle);
    m_OwnerContext->IsCruiseActive(reinterpret_cast<bool&>(m_UserCruise));
    // Unordered keeps the throttle.
    if (m_UserThrottle < 0.0f)
    {
        m_UserThrottle = 1.0f;
        m_BrakeReverse = 1;
    }
    else
    {
        m_BrakeReverse = 0;
    }
    m_Destination = {UNREACHABLE_COORDINATE, UNREACHABLE_COORDINATE, UNREACHABLE_COORDINATE};
}

// Calls CBehavior::OnDisengage, bypassing CGotoBehavior::OnDisengage.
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

// The argument is unread; the op is not copied.
// Retail: 0x062c6fd0
bool CFreeFlightBehavior::OnApplyDirective(pub::AI::CBaseOp const* directiveOp)
{
    (void)directiveOp;
    m_StateFlags = (unsigned char)((m_StateFlags & ~BEHAVIOR_FLAG_DISENGAGE_REQUESTED) | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    m_SteerAxis = {0.0f, 0.0f, 0.0f};
    m_UserThrottle = 0.0f;
    m_UserCruise = 0;
    return true;
}

// Retail: 0x062c7000
void CFreeFlightBehavior::EngageEngine(bool on)
{
    m_UserEngineOn = on ? 1 : 0;
    m_UserCruise = 0;
}
