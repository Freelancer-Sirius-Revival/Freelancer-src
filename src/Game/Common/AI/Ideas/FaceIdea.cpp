// Turns the ship to an object, a point, a direction or an orientation.
//
// Declared in FaceIdea.h.
//
// Retail: Common.dll, class FaceIdea.

#include "FaceIdea.h"
#include "Common/AISteer.h"
#include "AI/AISteerInternal.h"
#include "AI/Behavior.h"
#include "Common/Equip.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/PathfindManager.h"
#include "Common/SystemManager.h"
#include "X86Math/X86Math.h"
#include "Math/X87Trig.h"

#include <cmath>
#include <cstring>

namespace
{
    // In m/s. The ship aims ahead of a faster target.
    constexpr double LEAD_MIN_TARGET_SPEED = 1.0;

    // In radians.
    constexpr float LEAD_REFERENCE_ANGLE = 0.35f;
} // namespace

namespace
{
    // An NPC always banks in a turn, a player only with a level camera.
    bool BanksInTurns(SystemManager* sys, const IBehaviorManager* manager)
    {
        return !sys->SelfTarget.Iface->IsPlayer() ||
               (manager->GetCameraLevelStatus() && sys->Thrust.CheckSteeringGate());
    }
} // namespace

// Retail: 0x062d6750
CFaceIdea::CFaceIdea()
    : CBaseIdea()
    , m_Watcher()
    , m_Position{}
    , m_Direction{}
    , m_Basis{}
    , m_Axis{}
    , m_FacingTolerance(PI_FLOAT / 32.0f)
    , m_TurnThrottle(1.0f)
    , m_AngularDistanceTravelled(0.61f)
    , m_TargetKind(FACE_TARGET_NONE)
    , m_RemainingAngle(PI_FLOAT)
    , m_HasExtraTurn(false)
    , m_ExtraTurn{}
{
}

// Retail: 0x062d6820
bool CFaceIdea::SetContext(IObjRW* object, SystemManager* sys, IBehaviorManager* manager)
{
    if (!CBaseIdea::SetContext(object, sys, manager))
        return false;

    const IObjInspect* const obj = m_Object;

    const float rate = Behavior_GetAngularSpeedXY(obj, 1.0f, 0.0f);

    m_AngularDistanceTravelled = Behavior_GetAngularDistanceTravelled(obj, 0.0f, 0.0f, rate, COAST_TIME);

    m_HasExtraTurn = false;
    return true;
}

// Retail: 0x062d74e0
void CFaceIdea::Commit()
{
    Vector zeroVector{ 0.0f, 0.0f, 0.0f };
    m_SysMgr->Thrust.SetAxisThrottle(zeroVector);
}

// Retail: 0x062d7510
void CFaceIdea::SetWatchObject(const IObjRW* object)
{
    if (object == nullptr)
    {
        m_TargetKind = FACE_TARGET_NONE;
        m_Watcher.Set(nullptr);
        return;
    }

    m_TargetKind = FACE_TARGET_OBJECT;
    m_Watcher.Set(object);
}

// Retail: 0x062d7560
void CFaceIdea::SetPosition(const Vector& point)
{
    m_TargetKind = FACE_TARGET_POINT;
    m_Position = point;
}

// Retail: 0x062d7590
void CFaceIdea::SetDirection(const Vector& dir)
{
    m_TargetKind = FACE_TARGET_DIRECTION;
    m_Direction = dir;
}

// Retail: 0x062d75c0
void CFaceIdea::SetBasis(const Matrix& basis)
{
    m_TargetKind = FACE_TARGET_BASIS;
    m_Basis = basis;
}

// Retail: 0x062d75e0
void CFaceIdea::SetAxis(const Vector& axis)
{
    m_TargetKind = FACE_TARGET_AXIS;
    m_Axis = axis;
}

// Retail: 0x062d7610
void CFaceIdea::SetTurnThrottleForSpeed(float angularSpeed)
{
    m_TurnThrottle = Behavior_GetProjectedAxisThrottleXY(m_Object, angularSpeed);
}

// Retail: 0x062d7640
void CFaceIdea::AddTurnInput(const Vector& turn)
{
    if (turn.x == 0.0f && turn.y == 0.0f && turn.z == 0.0f)
    {
        m_HasExtraTurn = false;
        return;
    }

    m_HasExtraTurn = true;
    m_ExtraTurn = turn;
}

// Retail: 0x062d93c0
void CFaceIdea::SetFacingTolerance(float value)
{
    m_FacingTolerance = value;
}

// Retail: 0x062d9490
void CFaceIdea::SetTurnThrottle(float value)
{
    m_TurnThrottle = value;
}

void CFaceIdea::BuildAimFrame(Matrix& outFrame, const Vector& dir, bool gate)
{
    const Matrix* const reference = IfaceOrientation(m_SysMgr);
    if (gate)
    {
        const Vector up = m_BehaviorMgr->GetShipUpDirection();
        SteeringFrameFromRelativeDir(outFrame, *reference, dir, up);
    }
    else
    {
        BuildOrientationBasis(outFrame, *reference, dir, nullptr);
    }
}

void CFaceIdea::ApplyTurnThrottleLimit(Vector& steerVector, const Matrix& throttleFrame)
{
    SystemManager* const sys = m_SysMgr;

    const IObjInspect* const boundObject = m_Object;
    const IObjRW* const leadTarget = WatchedObject(m_Watcher);

    Vector limitedSteer{ 0.0f, 0.0f, 0.0f };
    if (leadTarget != nullptr && GetIfaceSpeed(leadTarget) > LEAD_MIN_TARGET_SPEED)
    {
        // The angle between the target now and in one second.
        Vector targetPos{};
        GetIfacePositionOrZero(&targetPos, leadTarget);
        const Vector directDelta = targetPos - CachedIfacePosition(sys);

        Vector updatedPos{};
        GetIfacePositionOrZero(&updatedPos, leadTarget);
        const Vector targetVelocity = leadTarget->GetVelocity();
        // The rounding of x and y before the subtraction reaches the physics.
        const Vector center = CachedIfacePosition(sys);
        const float leadX = updatedPos.x + targetVelocity.x;
        const float leadY = updatedPos.y + targetVelocity.y;
        Vector leadDelta;
        leadDelta.x = leadX - center.x;
        leadDelta.y = leadY - center.y;
        leadDelta.z = (float)(((double)updatedPos.z + targetVelocity.z) - center.z);

        Vector directDir{};
        Vector leadDir{};
        VecNormalize3(&directDelta, &directDir);
        VecNormalize3(&leadDelta, &leadDir);
        const float leadAngle = X87AcosF(ClampedDot3(directDir, leadDir));

        LimitAxisThrottleForTurn(limitedSteer, boundObject, steerVector, &throttleFrame,
                                 leadAngle, LEAD_REFERENCE_ANGLE, true);
    }
    else
    {
        LimitAxisThrottleForTurn(limitedSteer, boundObject, steerVector, &throttleFrame,
                                 0.0f, m_AngularDistanceTravelled, true);
    }
    steerVector = limitedSteer;

    // The rounding of y and z before the last product reaches the physics.
    const double steerSq = LengthSquaredZyx(steerVector);
    const double magnitudeCap = m_TurnThrottle;
    if (steerSq > magnitudeCap * magnitudeCap)
    {
        const double inv = 1.0 / std::sqrt(steerSq);
        const float unitY = (float)(steerVector.y * inv);
        const float unitZ = (float)(steerVector.z * inv);
        steerVector.x = (float)(magnitudeCap * (steerVector.x * inv));
        steerVector.y = (float)((double)unitY * magnitudeCap);
        steerVector.z = (float)((double)unitZ * magnitudeCap);
    }
}

// A point from the PathfindManager comes before the target, but not for FACE_TARGET_AXIS.
// Retail: 0x062d68b0
IdeaResult CFaceIdea::Update(float /*deltaTime*/)
{
    if (m_Object == nullptr)
        return IDEA_RESULT_NO_TARGET;

    SystemManager* const sys = m_SysMgr;
    IBehaviorManager* const manager = m_BehaviorMgr;
    const PathfindManager* const pathfind = manager->GetPathfind();

    Matrix workingFrame;
    Vector steerVector{ 0.0f, 0.0f, 0.0f };

    switch (m_TargetKind)
    {
    case FACE_TARGET_NONE:
        return IDEA_RESULT_NO_TARGET;

    case FACE_TARGET_OBJECT:
    {
        if (WatchedObject(m_Watcher) == nullptr)
            return IDEA_RESULT_FAILED;

        const bool gate = sys->Thrust.CheckSteeringGate();

        Vector targetPos{};
        GetIfacePositionOrZero(&targetPos, WatchedObject(m_Watcher));
        const Vector relDir = targetPos - CachedIfacePosition(sys);
        BuildAimFrame(workingFrame, relDir, gate);
        break;
    }

    case FACE_TARGET_POINT:
    {
        const bool gate = sys->Thrust.CheckSteeringGate();
        const Vector relDir = m_Position - CachedIfacePosition(sys);
        BuildAimFrame(workingFrame, relDir, gate);
        break;
    }

    case FACE_TARGET_DIRECTION:
    {
        const bool gate = sys->Thrust.CheckSteeringGate();
        BuildAimFrame(workingFrame, m_Direction, gate);
        break;
    }

    case FACE_TARGET_BASIS:
        workingFrame = m_Basis;
        break;

    default:
        break;

    case FACE_TARGET_AXIS:
    {
        // Turns by m_Axis alone, without a target.
        workingFrame = *IfaceOrientation(sys);

        if (BanksInTurns(sys, manager))
        {
            steerVector = m_Axis;
            const Vector up = manager->GetShipUpDirection();
            ComputeBankedSteeringFrame(&sys->SelfTarget, up, workingFrame,
                                       steerVector, BANK_VECTOR_LOCAL);
        }
        else
        {
            steerVector = RotateVector(*IfaceOrientation(sys), m_Axis);
        }

        sys->Thrust.SetAxisThrottle(steerVector);
        return IDEA_RESULT_RUNNING;
    }
    }

    Matrix& throttleFrame = workingFrame;
    if ((pathfind->GetAvoid().Kind & AVOID_RECORD_POINT) != 0)
    {
        const bool gate = sys->Thrust.CheckSteeringGate();
        const Vector recomputeDir = pathfind->GetAvoid().TargetPoint - CachedIfacePosition(sys);
        BuildAimFrame(throttleFrame, recomputeDir, gate);
    }

    if (sys->SelfTarget.Iface->IsPlayer())
        manager->RelevelShipUpDirection();

    steerVector = TurnHelper::GetAngularThrottle(*IfaceOrientation(sys), throttleFrame, &m_RemainingAngle);

    if (BanksInTurns(sys, manager))
    {
        const Vector up = manager->GetShipUpDirection();
        ComputeBankedSteeringFrame(&sys->SelfTarget, up, throttleFrame,
                                   steerVector, BANK_VECTOR_WORLD);
    }

    ApplyTurnThrottleLimit(steerVector, throttleFrame);

    if (m_HasExtraTurn)
        steerVector = steerVector + RotateVector(*IfaceOrientation(sys), m_ExtraTurn);

    m_HasExtraTurn = false;
    sys->Thrust.SetAxisThrottle(steerVector);

    return (m_RemainingAngle < m_FacingTolerance) ? IDEA_RESULT_DONE : IDEA_RESULT_RUNNING;
}
