// A ship breaks away from another one: straight on, to the side or backwards.
//
// Declared in BreakAwayIdea.h.
//
// Retail: Common.dll, class BreakAwayIdea.

#include "BreakAwayIdea.h"
#include "Common/AISteer.h"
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
#include "AI/AISteerInternal.h"

// Constants local to this file.
namespace
{
    // In seconds. Longer than any interval, so that the next tick chooses a direction.
    constexpr float DRAW_AT_ONCE_ELAPSED = 100000.0f;

    // In radians.
    constexpr float SIDEWAYS_REFERENCE_ANGLE = 1.0f;

    // About 179.2 and 135 degrees from the forward direction.
    constexpr float NEARLY_ASTERN_COSINE = -0.9999f;
    constexpr float ASTERN_COSINE = -0.707f;
} // namespace

// Helpers local to this file.
namespace
{
    void RotateFrameRowsXZ(Matrix& m, double angle)
    {
        double const cos = X87Cos(angle);
        double const sin = X87Sin(angle);
        for (int row = 0; row < 3; ++row)
        {
            double const x = m.e[row][0];
            double const z = m.e[row][2];
            m.e[row][0] = (float)(x * cos - sin * z);
            m.e[row][2] = (float)(cos * z + x * sin);
        }
    }

    void RotateFrameRowsYZ(Matrix& m, double angle)
    {
        double const cos = X87Cos(angle);
        double const sin = X87Sin(angle);
        for (int row = 0; row < 3; ++row)
        {
            double const y = m.e[row][1];
            double const z = m.e[row][2];
            m.e[row][1] = (float)(y * cos + sin * z);
            m.e[row][2] = (float)(cos * z - y * sin);
        }
    }
} // namespace

// Retail: 0x062d8970
CBreakAwayIdea::CBreakAwayIdea()
    : CBaseIdea()
    , m_Picker()
    , m_BreakStyle(BREAK_STYLE_OUTRUN)
    , m_BreakAwayRange(350.0f)
    , m_Throttle(1.0f)
    , m_AttemptReverseElapsed(0.0f)
    , m_AttemptReverseTime(4.0f)
    , m_ReverseHoldElapsed(0.0f)
    , m_ReverseDistance(100.0f)
    , m_ReverseHoldTime(6.0f)
    , m_Reversing(false)
    , m_BreakFrame(0.0f, 0.0f, 0.0f,
              0.0f, 0.0f, 0.0f,
              0.0f, 0.0f, 0.0f)
    , m_IntervalElapsed(DRAW_AT_ONCE_ELAPSED)
    , m_IntervalTime(100000.0f)
    , m_AfterburnerDelay(0.0f)
    , m_AfterburnerElapsed(0.0f)
    , m_TurnThrottle(1.0f)
    , m_RollThrottle(1.0f)
{
    m_Picker.AlongWatchedHeading = true;
}

void CBreakAwayIdea::ApplyZoneAvoidance(IBehaviorManager* manager, Vector const& probeDir)
{
    Matrix frame;
    BuildOrientationBasis(frame, m_Handle->SelfTarget.Iface->GetTransform().rotation,
                          probeDir, nullptr);

    float const SPREAD_ANGLE = PI_FLOAT / 16.0f;
    Matrix spread;
    BuildRandomSpreadFrame(spread, frame, SPREAD_ANGLE, 0.0f);

    float turnAngle = 0.0f;
    Vector axisThrottle = TurnHelper::GetAngularThrottle(
        m_Handle->SelfTarget.Iface->GetTransform().rotation, spread, &turnAngle);

    Vector command{ 0.0f, 0.0f, 0.0f };
    if (turnAngle > SPREAD_ANGLE)
    {
        Vector const up = manager->GetShipUpDirection();
        ComputeBankedSteeringFrame(&m_Handle->SelfTarget, up, spread, axisThrottle, BANK_VECTOR_WORLD);
        command = axisThrottle;
    }

    m_Handle->Thrust.SetAxisThrottle(command);
    m_Handle->Thrust.SetThrottle(1.0f, THROTTLE_MODE_ENGINE);
}

void CBreakAwayIdea::DrawBreakFrame()
{
    Vector const worldUp{ 0.0f, 1.0f, 0.0f };
    Vector backward;
    Vector const col2 = MatrixColumn2(m_Handle->SelfTarget.Iface->GetTransform().rotation);
    Vec3Assign(&backward, -col2.x, -col2.y, -col2.z);
    Matrix basis;
    BuildOrientationBasis(basis, m_Handle->SelfTarget.Iface->GetTransform().rotation,
                          backward, &worldUp);
    m_BreakFrame = basis;

    double const BREAK_ANGLE = TWO_PI_DOUBLE / 3.0;
    switch (GenericWeightedPick(m_Picker))
    {
    case DODGE_DIR_LEFT:
        RotateFrameRowsXZ(m_BreakFrame, BREAK_ANGLE);
        break;
    case DODGE_DIR_RIGHT:
        RotateFrameRowsXZ(m_BreakFrame, -BREAK_ANGLE);
        break;
    case DODGE_DIR_UP:
        RotateFrameRowsYZ(m_BreakFrame, BREAK_ANGLE);
        break;
    case DODGE_DIR_DOWN:
        RotateFrameRowsYZ(m_BreakFrame, -BREAK_ANGLE);
        break;
    default:
        break;
    }

    m_IntervalElapsed = 0.0f;
}

int CBreakAwayIdea::UpdateReverseBreak(float deltaTime)
{
    if (!(m_AttemptReverseElapsed < m_AttemptReverseTime))
    {
        m_AttemptReverseElapsed = 0.0f;
        m_ReverseHoldElapsed = 0.0f;
        m_Reversing = false;
        return IDEA_RESULT_RUNNING;
    }

    int const reverseStatus = EvaluateBreakAwayClearance();

    if (reverseStatus == REVERSE_IN_PROGRESS)
    {
        double const waited = (double)deltaTime + m_ReverseHoldElapsed;
        m_ReverseHoldElapsed = (float)waited;
        if (!(waited > m_ReverseHoldTime))
            return IDEA_RESULT_RUNNING;
        m_ReverseHoldElapsed = 0.0f;
        return IDEA_RESULT_DONE;
    }
    if (reverseStatus == REVERSE_CLEAR)
    {
        m_AttemptReverseElapsed = 0.0f;
        m_ReverseHoldElapsed = 0.0f;
        return IDEA_RESULT_DONE;
    }
    if (reverseStatus != REVERSE_NOT_READY)
        return IDEA_RESULT_RUNNING;

    m_Reversing = false;
    m_AttemptReverseElapsed += deltaTime;
    return IDEA_RESULT_RUNNING;
}

int CBreakAwayIdea::UpdateSidewaysBreak(IBehaviorManager* manager, float deltaTime)
{
    m_Handle->Thrust.SetThrottle(m_Throttle, THROTTLE_MODE_ENGINE);

    Vector aim{ 0.0f, 0.0f, 0.0f };
    {
        Vector const col2 = MatrixColumn2(ObjInspectOf(m_Object)->GetTransform().rotation);
        aim.x = -col2.x;
        aim.y = -col2.y;
        aim.z = -col2.z;
    }

    IObjRW* const watched = WatchedObject(m_Picker.Watcher);
    if (watched != nullptr)
    {
        Vector const col2 = MatrixColumn2(ObjInspectOf(watched)->GetTransform().rotation);
        if (m_Picker.AlongWatchedHeading)
        {
            aim.x = -col2.x;
            aim.y = -col2.y;
            aim.z = -col2.z;
        }
        else
        {
            aim = col2;
        }
    }

    Vector ownerBack;
    {
        Vector const col2 = MatrixColumn2(m_Handle->SelfTarget.Iface->GetTransform().rotation);
        Vec3Assign(&ownerBack, -col2.x, -col2.y, -col2.z);
    }
    double const facing = ((double)ownerBack.x * aim.x + (double)ownerBack.z * aim.z)
                          + (double)ownerBack.y * aim.y;

    if (facing > 0.0)
    {
        Vector command = TurnHelper::GetAngularThrottle(
            m_Handle->SelfTarget.Iface->GetTransform().rotation, m_BreakFrame, nullptr);

        command.x *= m_TurnThrottle;
        command.y *= m_TurnThrottle;
        command.z *= m_TurnThrottle;

        Vector limited{ 0.0f, 0.0f, 0.0f };
        LimitAxisThrottleForTurn(limited, ObjInspectOf(m_Object), command, &m_BreakFrame,
                                 0.0f, SIDEWAYS_REFERENCE_ANGLE, true);
        command = limited;

        Vector const up = manager->GetShipUpDirection();
        ComputeBankedSteeringFrame(&m_Handle->SelfTarget, up, m_BreakFrame, command,
                                   BANK_VECTOR_LOCAL);

        m_Handle->Thrust.SetAxisThrottle(command);
        return IDEA_RESULT_RUNNING;
    }

    Vector drive = RotateVector(m_Handle->SelfTarget.Iface->GetTransform().rotation, Vector{ 0.0f, 0.0f, m_RollThrottle });
    m_Handle->Thrust.SetAxisThrottle(drive);

    double const elapsed = (double)deltaTime + m_AfterburnerElapsed;
    m_AfterburnerElapsed = (float)elapsed;
    if (elapsed >= m_AfterburnerDelay)
        m_Handle->Thrust.SetThrustersActive(true);

    IObjRW* const rangeTarget = WatchedObject(m_Picker.Watcher);
    if (IsWithinInterceptRangeOfIface(&m_Handle->SelfTarget, rangeTarget, m_BreakAwayRange))
        return IDEA_RESULT_RUNNING;
    return IDEA_RESULT_DONE;
}

int CBreakAwayIdea::UpdateOutrunBreak(float deltaTime)
{
    Vector drive = RotateVector(m_Handle->SelfTarget.Iface->GetTransform().rotation, Vector{ 0.0f, 0.0f, m_RollThrottle });

    m_Handle->Thrust.SetAxisThrottle(drive);
    m_Handle->Thrust.SetThrottle(m_Throttle, THROTTLE_MODE_ENGINE);

    double const elapsed = (double)deltaTime + m_AfterburnerElapsed;
    m_AfterburnerElapsed = (float)elapsed;
    if (elapsed >= m_AfterburnerDelay)
        m_Handle->Thrust.SetThrustersActive(true);

    IObjRW* const rangeTarget = WatchedObject(m_Picker.Watcher);
    if (rangeTarget == nullptr)
        return IDEA_RESULT_RUNNING;
    if (IsWithinInterceptRangeOfIface(&m_Handle->SelfTarget, rangeTarget, m_BreakAwayRange))
        return IDEA_RESULT_RUNNING;
    return IDEA_RESULT_DONE;
}

// A zone to avoid comes before the maneuver.
// Retail: 0x062d8a50
int CBreakAwayIdea::Update(float deltaTime)
{
    if (m_Object == nullptr)
        return IDEA_RESULT_NO_TARGET;

    IBehaviorManager* const manager = m_Context;

    Vector probeDir;
    if (manager->GetPathfind()->GetUserZoneApproachDirection(&probeDir) == 0)
    {
        ApplyZoneAvoidance(manager, probeDir);
        return IDEA_RESULT_RUNNING;
    }

    double const rerollClock = (double)deltaTime + m_IntervalElapsed;
    m_IntervalElapsed = (float)rerollClock;
    if (rerollClock >= m_IntervalTime)
        DrawBreakFrame();

    if (m_BreakStyle == BREAK_STYLE_REVERSE)
        return UpdateReverseBreak(deltaTime);
    if (m_BreakStyle == BREAK_STYLE_SIDEWAYS)
        return UpdateSidewaysBreak(manager, deltaTime);
    if (m_BreakStyle == BREAK_STYLE_OUTRUN)
        return UpdateOutrunBreak(deltaTime);
    return IDEA_RESULT_RUNNING;
}

// Retail: 0x062d9220
int CBreakAwayIdea::EvaluateBreakAwayClearance()
{
    IObjRW* const watched = WatchedObject(m_Picker.Watcher);
    if (watched == nullptr)
    {
        return REVERSE_NOT_READY;
    }

    bool nearlyAstern = false;
    if (!m_Reversing)
    {
        nearlyAstern = IsPointOutsideHeadingCone(ObjInspectOf(watched)->GetPosition(),
                                                  ObjInspectOf(m_Object),
                                                  NEARLY_ASTERN_COSINE);

        Vector const nudge{ nearlyAstern ? 1.0f : 0.0f, 0.0f, 0.0f };
        m_Handle->Thrust.SetNudgeDirection(nudge);
    }

    Vector zeroVector{ 0.0f, 0.0f, 0.0f };
    m_Handle->Thrust.SetAxisThrottle(zeroVector);

    double const clearance = GetInterceptClearanceOfIface(&m_Handle->SelfTarget, watched);

    if (!m_Reversing)
    {
        if (!(clearance < m_ReverseDistance))
            return REVERSE_NOT_READY;

        bool const astern = IsPointOutsideHeadingCone(ObjInspectOf(watched)->GetPosition(),
                                                       ObjInspectOf(m_Object),
                                                       ASTERN_COSINE);
        if (!astern || nearlyAstern)
            return REVERSE_NOT_READY;
    }

    m_Reversing = true;
    m_Handle->Thrust.SetThrottle(-1.0f, THROTTLE_MODE_ENGINE);

    IObjRW* const target = WatchedObject(m_Picker.Watcher);
    if (target == nullptr)
    {
        return REVERSE_IN_PROGRESS;
    }

    // The ship is behind the other one now.
    if (!IsAlignedAndOutsideHeadingCone(&m_Handle->SelfTarget, target, 0.0f))
    {
        return REVERSE_IN_PROGRESS;
    }

    m_Reversing = false;
    return REVERSE_CLEAR;
}

// Retail: 0x062d9450
void CBreakAwayIdea::SetWatchObject(IObjRW const* object)
{
    m_Picker.Watcher.Set(object);
    m_Picker.AlongWatchedHeading = false;
}

// Retail: 0x062d93e0
void CBreakAwayIdea::Commit()
{
    m_IntervalElapsed = DRAW_AT_ONCE_ELAPSED;
    m_AfterburnerElapsed = 0.0f;

    Vector zeroVector{ 0.0f, 0.0f, 0.0f };
    m_Handle->Thrust.SetAxisThrottle(zeroVector);

    // A player keeps his afterburner.
    if (!m_Handle->SelfTarget.Iface->IsPlayer())
    {
        m_Handle->Thrust.SetThrustersActive(false);
    }
}
