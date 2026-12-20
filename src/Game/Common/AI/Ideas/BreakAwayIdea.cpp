// CBreakAwayIdea: the break-away manoeuvre; the ship breaks off its line by outrunning, sliding
// sideways or reversing, in a direction drawn from weighted choices.
//
// The class is declared in BreakAwayIdea.h. m_BreakStyle selects the manoeuvre and the
// DirectionPicker picks the direction; CEvadeBehavior and CBuzzBehavior embed it.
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
    // m_IntervalElapsed after the constructor and Commit: beyond any interval, so that the
    // next tick draws a direction.
    constexpr float DRAW_AT_ONCE_ELAPSED = 100000.0f;

    // The reference angle of the turn limit in BREAK_STYLE_SIDEWAYS.
    constexpr float SIDEWAYS_REFERENCE_ANGLE = 1.0f;

    // EvaluateBreakAwayClearance's heading cones: the watched object is almost exactly dead
    // astern (a half-angle of about 179.2 degrees), and astern (about 135 degrees; not quite
    // -sqrt(2)/2).
    constexpr float NEARLY_ASTERN_COSINE = -0.9999f;
    constexpr float ASTERN_COSINE = -0.707f;
} // namespace

// Helpers local to this file.
namespace
{
    // The four direction arms of CBreakAwayIdea::Update rotate each row of m_BreakFrame in
    // one component pair by +/-2*pi/3. Both outputs use the old values of both operands,
    // hence the locals. Cosine, sine and the products stay in double, as x87 keeps them;
    // only the two stores per row round to float.

    // DODGE_DIR_LEFT / DODGE_DIR_RIGHT: x' = x*cos - sin*z, z' = cos*z + x*sin.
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

    // DODGE_DIR_UP / DODGE_DIR_DOWN: y' = y*cos + sin*z, z' = cos*z - y*sin.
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

// ----------------------------------------------------------------------------
// CBreakAwayIdea
// ----------------------------------------------------------------------------

// Retail: 0x062d8970
CBreakAwayIdea::CBreakAwayIdea()
    : CBaseIdea()
    , m_Picker()
    , m_BreakStyle(BREAK_STYLE_OUTRUN)
    , m_BreakAwayRange(350.0f)
    , Field_0x3c(1)
    , m_Throttle(1.0f)
    , Field_0x44(0)
    , m_AttemptReverseElapsed(0.0f)
    , m_AttemptReverseTime(4.0f)
    , m_ReverseHoldElapsed(0.0f)
    , m_ReverseDistance(100.0f)
    , m_ReverseHoldTime(6.0f)
    , m_Reversing(0)
    // Update's first direction draw fills it before any read.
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
    m_Picker.AlongWatchedHeading = 1;   // CDodgeIdea's picker starts with it clear
}

// Zone avoidance takes the whole tick. Otherwise draw the sideways frame on schedule
// even when the current break style ignores it.
// Retail: 0x062d8a50
int CBreakAwayIdea::Update(float deltaTime)
{
    if (m_Object == nullptr)
    {
        return IDEA_RESULT_NO_TARGET;
    }

    // m_Handle and the ship's interface are read again at every use and never tested.
    IBehaviorManager* const manager = m_Context;

    // Zone probe: a zero return means "avoid, go this way instead" and takes over the whole
    // tick.
    Vector probeDir;
    if (manager->GetPathfind()->GetUserZoneApproachDirection(&probeDir) == 0)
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
        // Otherwise the axis throttle is zero, not the unbanked throttle.

        m_Handle->Thrust.SetAxisThrottle(command);
        m_Handle->Thrust.SetThrottle(1.0f, THROTTLE_MODE_ENGINE);
        return IDEA_RESULT_RUNNING;
    }

    // Direction draw: the unrounded sum is compared, a new direction is drawn on >= (NaN
    // skips). m_IntervalElapsed starts at DRAW_AT_ONCE_ELAPSED, so the first tick always
    // draws; Commit re-arms that.
    double const rerollClock = (double)deltaTime + m_IntervalElapsed;
    m_IntervalElapsed = (float)rerollClock;
    if (rerollClock >= m_IntervalTime)
    {
        // m_BreakFrame = a basis facing away from the ship's heading, with world up as the
        // hint. The ship's transform is read twice.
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

    // Three styles; any other returns IDEA_RESULT_RUNNING.
    if (m_BreakStyle == BREAK_STYLE_REVERSE)
    {
        // NaN counts as not less.
        if (!(m_AttemptReverseElapsed < m_AttemptReverseTime))
        {
            m_AttemptReverseElapsed = 0.0f;
            m_ReverseHoldElapsed = 0.0f;
            m_Reversing = 0;
            return IDEA_RESULT_RUNNING;
        }

        int const reverseStatus = EvaluateBreakAwayClearance();

        if (reverseStatus == REVERSE_IN_PROGRESS)
        {
            // Unrounded sum compared; not greater (or NaN) keeps waiting.
            double const waited = (double)deltaTime + m_ReverseHoldElapsed;
            m_ReverseHoldElapsed = (float)waited;
            if (!(waited > m_ReverseHoldTime))
            {
                return IDEA_RESULT_RUNNING;
            }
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
        {
            return IDEA_RESULT_RUNNING;
        }

        m_Reversing = 0;
        m_AttemptReverseElapsed += deltaTime;
        return IDEA_RESULT_RUNNING;
    }

    if (m_BreakStyle == BREAK_STYLE_SIDEWAYS)
    {
        m_Handle->Thrust.SetThrottle(m_Throttle, THROTTLE_MODE_ENGINE);

        // The default aim is the reversed heading of m_Object, not of the ship's interface.
        Vector aim{ 0.0f, 0.0f, 0.0f };
        {
            Vector const col2 = MatrixColumn2(ObjInspectOf(m_Object)->GetTransform().rotation);
            aim.x = -col2.x;
            aim.y = -col2.y;
            aim.z = -col2.z;
        }

        // m_Picker.AlongWatchedHeading picks the sign: set (as the constructor leaves it)
        // negates the watched heading, clear (after SetWatchObject) keeps it.
        IObjRW* const watched = WatchedObject(m_Picker.Watcher);
        if (watched != nullptr)
        {
            Vector const col2 = MatrixColumn2(ObjInspectOf(watched)->GetTransform().rotation);
            if (m_Picker.AlongWatchedHeading != 0)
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

        // Dot product summed x, z, y in double; compared against 0, NaN counts as not
        // greater.
        Vector ownerBack;
        {
            Vector const col2 = MatrixColumn2(m_Handle->SelfTarget.Iface->GetTransform().rotation);
            Vec3Assign(&ownerBack, -col2.x, -col2.y, -col2.z);
        }
        double const facing = ((double)ownerBack.x * aim.x + (double)ownerBack.z * aim.z)
                              + (double)ownerBack.y * aim.y;

        if (facing > 0.0)
        {
            // No angle out here, unlike the avoid path.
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

        // No steering: drive forward at m_RollThrottle along the ship's frame.
        Vector drive = TransformVectorByMatrix(
            m_Handle->SelfTarget.Iface->GetTransform().rotation,
            Vector{ 0.0f, 0.0f, m_RollThrottle });
        m_Handle->Thrust.SetAxisThrottle(drive);

        // Unrounded sum compared; less or NaN skips.
        double const elapsed = (double)deltaTime + m_AfterburnerElapsed;
        m_AfterburnerElapsed = (float)elapsed;
        if (elapsed >= m_AfterburnerDelay)
        {
            m_Handle->Thrust.SetThrustersActive(true);
        }

        // Unlike the BREAK_STYLE_OUTRUN arm, this one does not test the watched object for
        // null before the range test.
        IObjRW* const rangeTarget = WatchedObject(m_Picker.Watcher);
        if (IsWithinInterceptRangeOfIface(&m_Handle->SelfTarget, rangeTarget, m_BreakAwayRange))
        {
            return IDEA_RESULT_RUNNING;
        }
        return IDEA_RESULT_DONE;
    }

    if (m_BreakStyle != BREAK_STYLE_OUTRUN)
    {
        return IDEA_RESULT_RUNNING;
    }

    // BREAK_STYLE_OUTRUN: the same forward drive as the end of the sideways arm, plus the
    // null test of the watched object that arm lacks.
    Vector drive = TransformVectorByMatrix(
        m_Handle->SelfTarget.Iface->GetTransform().rotation,
        Vector{ 0.0f, 0.0f, m_RollThrottle });

    // The transform is read a second time and the result dropped.
    (void)m_Handle->SelfTarget.Iface->GetTransform();

    m_Handle->Thrust.SetAxisThrottle(drive);
    m_Handle->Thrust.SetThrottle(m_Throttle, THROTTLE_MODE_ENGINE);

    // Unrounded sum compared; less or NaN skips.
    double const elapsed = (double)deltaTime + m_AfterburnerElapsed;
    m_AfterburnerElapsed = (float)elapsed;
    if (elapsed >= m_AfterburnerDelay)
    {
        m_Handle->Thrust.SetThrustersActive(true);
    }

    IObjRW* const rangeTarget = WatchedObject(m_Picker.Watcher);
    if (rangeTarget == nullptr)
    {
        return IDEA_RESULT_RUNNING;
    }
    if (IsWithinInterceptRangeOfIface(&m_Handle->SelfTarget, rangeTarget, m_BreakAwayRange))
    {
        return IDEA_RESULT_RUNNING;
    }
    return IDEA_RESULT_DONE;
}

// Once reverse thrust starts, skip the initial range and heading checks until clear.
// Retail: 0x062d9220
int CBreakAwayIdea::EvaluateBreakAwayClearance()
{
    IObjRW* const watched = WatchedObject(m_Picker.Watcher);
    if (watched == nullptr)
    {
        return REVERSE_NOT_READY;
    }

    // Only tested while m_Reversing is clear.
    bool nearlyAstern = false;
    if (m_Reversing == 0)
    {
        nearlyAstern = IsPointOutsideHeadingCone(ObjInspectOf(watched)->GetPosition(),
                                                  ObjInspectOf(m_Object),
                                                  NEARLY_ASTERN_COSINE);

        Vector const nudge{ nearlyAstern ? 1.0f : 0.0f, 0.0f, 0.0f };
        m_Handle->Thrust.SetNudgeDirection(nudge);
    }

    // Always runs, m_Reversing or not.
    Vector zeroVector{ 0.0f, 0.0f, 0.0f };
    m_Handle->Thrust.SetAxisThrottle(zeroVector);

    // The double result stays unrounded until the compare below.
    double const clearance = GetInterceptClearanceOfIface(&m_Handle->SelfTarget, watched);

    if (m_Reversing == 0)
    {
        // NaN counts as not less.
        if (!(clearance < m_ReverseDistance))
        {
            m_Reversing = 0;
            return REVERSE_NOT_READY;
        }

        bool const astern = IsPointOutsideHeadingCone(ObjInspectOf(watched)->GetPosition(),
                                                       ObjInspectOf(m_Object),
                                                       ASTERN_COSINE);
        if (!astern || nearlyAstern)
        {
            m_Reversing = 0;
            return REVERSE_NOT_READY;
        }
    }
    // Once m_Reversing is set, the clearance is computed and not used.

    m_Reversing = 1;
    m_Handle->Thrust.SetThrottle(-1.0f, THROTTLE_MODE_ENGINE);

    // The watched object is read again rather than reused.
    IObjRW* const target = WatchedObject(m_Picker.Watcher);
    if (target == nullptr)
    {
        return REVERSE_IN_PROGRESS;
    }

    // A cosine threshold of 0: the ship is past the target's beam.
    if (!IsAlignedAndOutsideHeadingCone(&m_Handle->SelfTarget, target, 0.0f))
    {
        return REVERSE_IN_PROGRESS;
    }

    m_Reversing = 0;
    return REVERSE_CLEAR;
}

// BaseWatcher::Set skips the store when the object is already watched.
// Retail: 0x062d9450
void CBreakAwayIdea::SetWatchObject(IObjRW const* object)
{
    m_Picker.Watcher.Set(object);
    m_Picker.AlongWatchedHeading = 0;
}

// Restart the direction and afterburner timers. Leave the player's thrusters alone.
// Retail: 0x062d93e0
void CBreakAwayIdea::Commit()
{
    m_IntervalElapsed = DRAW_AT_ONCE_ELAPSED;
    m_AfterburnerElapsed = 0.0f;

    Vector zeroVector{ 0.0f, 0.0f, 0.0f };
    m_Handle->Thrust.SetAxisThrottle(zeroVector);

    // Not on the player's own ship. Neither m_Handle nor the ship's interface is tested.
    if (!m_Handle->SelfTarget.Iface->IsPlayer())
    {
        m_Handle->Thrust.SetThrustersActive(false);
    }
}
