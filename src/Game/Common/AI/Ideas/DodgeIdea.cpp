// CDodgeIdea: a dodging manoeuvre that jinks the ship in a weighted random direction at random
// intervals and distances.
//
// The class is declared in DodgeIdea.h. Its DirectionPicker chooses the direction;
// CEvadeBehavior and CBuzzBehavior embed it.
//
// Retail: Common.dll, class DodgeIdea.

#include "DodgeIdea.h"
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
#include <cstdlib>
#include <cstring>

using namespace CmnAiSteer;

// Constants local to this file.
namespace
{
    // The spread of a dodge away from the user zone's approach direction.
    constexpr float AVOIDANCE_SPREAD_ANGLE = PI_FLOAT / 16.0f;

    // The player's DODGE_STYLE_WAGGLE_RANDOM frame is built around the preferred forward
    // unless the forward is within this cosine of the world up.
    constexpr float PERPENDICULAR_FRAME_DOT_LIMIT = 0.999f;

    // A new slide direction closer than this cosine to the last one is reversed.
    constexpr float SLIDE_REPEAT_COSINE = 0.7f;

    // The band around the desired clearance in which the ship matches the watched object's
    // speed, and the least speed it follows at.
    constexpr double DODGE_CLEARANCE_TOLERANCE = 5.0;
    constexpr float MIN_CHASE_SPEED = 50.0f;

    // The reference angle of the turn limit in the waggle and slide styles.
    constexpr float DODGE_REFERENCE_ANGLE = PI_FLOAT / 8.0f;

    // A slide direction within this cosine of the ship's forward axis slides to the right
    // instead.
    constexpr float SLIDE_PARALLEL_COSINE = 0.9999f;
} // namespace

// ----------------------------------------------------------------------------
// CDodgeIdea
// ----------------------------------------------------------------------------

// Retail: 0x062d77d0
CDodgeIdea::CDodgeIdea()
    : CBaseIdea()
    , m_Picker()
    , m_IntervalTime(5.0f)
    , m_IntervalTimeVariancePercent(0.0f)
    , m_ConeAngle(PI_FLOAT / 3.0f)
    , m_ConeAngleVariancePercent(0.0f)
    , m_WaggleAxisConeAngle(0.0f)
    , m_RollAngle(0.0f)
    , m_DodgeDistance(150.0f)
    , m_DodgeDistanceScale(0.0f)
    , m_DodgeDistanceVariance(0.2f)
    , m_PreferredForward{}
    , m_HasPreferredForward(0)
    , m_WorkingFrame(0.0f, 0.0f, 0.0f,
                   0.0f, 0.0f, 0.0f,
                   0.0f, 0.0f, 0.0f)
    , m_IntervalTimeLeft(0.0f)
    , m_TurnThrottle(1.0f)
    , m_Throttle(0.0f)
    , Field_0x98(0)
    , m_Opaque99{}
    , m_DodgeStyle(DODGE_STYLE_WAGGLE_RANDOM)
    , m_SlideDirection{}
    , m_SlideThrottle(1.0f)
    , m_CorkscrewThrottle{ 0.1f, 0.0f, 1.0f }
    , m_RollFlipDirection(0)
    , Field_0xd9(0)
    , m_DamageAfterburner(0)
    , m_ChaseSpeedScale(1.0f)
{
    // The picker starts as CBreakAwayIdea's does, but with AlongWatchedHeading clear.
    m_Picker.AlongWatchedHeading = 0;
}

// Retail: 0x062d88c0
void CDodgeIdea::SetPreferredForward(Vector const& value)
{
    m_PreferredForward = value;
    m_HasPreferredForward = 1;
}

// Clear the steering controls and force a fresh draw on the next tick.
// Retail: 0x062d8830
void CDodgeIdea::Commit()
{
    m_IntervalTimeLeft = 0.0f;

    // The zero vector is cleared again before the second call.
    Vector zeroVector{ 0.0f, 0.0f, 0.0f };
    m_Handle->Thrust.SetNudgeDirection(zeroVector);

    zeroVector = {0.0f, 0.0f, 0.0f};
    m_Handle->Thrust.SetAxisThrottle(zeroVector);

    m_Handle->Thrust.SetThrustersActive(false);

    m_DodgeDistanceScale = 0.0f;
}

// Helpers local to this file.
namespace
{
    // The in-place row rotations DODGE_STYLE_WAGGLE composes. Cosine and sine come in as
    // double, as x87 keeps them, except that the negated-angle arms pass a cosine rounded to
    // float. The old x or y is kept in double, z is read from the matrix again, and each result
    // rounds to float:
    //   X' = X*C - S*Z,  Z' = C*Z + X*S
    void RotateFrameXZ(Matrix& m, double c, double s)
    {
        for (int row = 0; row < 3; ++row)
        {
            double const x = m.e[row][0];
            m.e[row][0] = (float)(x * c - s * m.e[row][2]);
            m.e[row][2] = (float)(c * m.e[row][2] + x * s);
        }
    }

    //   Y' = S*Z + Y*C,  Z' = C*Z - Y*S
    void RotateFrameYZ(Matrix& m, double c, double s)
    {
        for (int row = 0; row < 3; ++row)
        {
            double const y = m.e[row][1];
            m.e[row][1] = (float)(s * m.e[row][2] + y * c);
            m.e[row][2] = (float)(c * m.e[row][2] - y * s);
        }
    }
} // namespace

// Draw the next manoeuvre only when the interval expires. Apply steering, throttle
// and damage reactions every tick, including ticks between draws.
// Retail: 0x062d7950
int CDodgeIdea::Update(float deltaTime)
{
    if (m_Object == nullptr)
        return IDEA_RESULT_NO_TARGET;

    SystemManager* const sys = m_Handle;
    IBehaviorManager* const manager = m_Context;
    AITarget* const navRecord = &sys->SelfTarget;

    // A new dodge is drawn only when the unrounded difference is <= 0 (NaN skips).
    double const timerLeft = (double)m_IntervalTimeLeft - (double)deltaTime;
    PathfindManager* const pathfind = manager->GetPathfind();
    m_IntervalTimeLeft = (float)timerLeft;
    float turnAngle = 0.0f;
    if (timerLeft <= 0.0)
    {
        // A draw in [0, 1); the interval rounds once.
        double const intervalDraw = (double)rand() * (1.0 / 32768.0);
        m_IntervalTimeLeft = (float)((double)m_IntervalTime -
                                     ((double)m_IntervalTimeVariancePercent * m_IntervalTime) * intervalDraw);

        m_DodgeDistanceScale = (float)(((double)rand() * m_DodgeDistanceVariance) * (1.0 / 32768.0) + 1.0);

        Vector probeDirection{};
        if (pathfind->GetUserZoneApproachDirection(&probeDirection) == 0)
        {
            // Avoidance: spread a basis down the probe direction by AVOIDANCE_SPREAD_ANGLE,
            // then skip the first switch.
            Matrix basis;
            BuildOrientationBasis(basis, *IfaceOrientation(sys), probeDirection, nullptr);
            BuildRandomSpreadFrame(m_WorkingFrame, basis, AVOIDANCE_SPREAD_ANGLE, 0.0f);
        }
        else
        {
            sys->SelfTarget.RefreshPos();

            switch (m_DodgeStyle)
            {
            case DODGE_STYLE_WAGGLE:
            {
                // Two draws, each rounded once.
                float const coneAngle = (float)(
                    (1.0 - ((double)rand() * m_ConeAngleVariancePercent) * (1.0 / 32768.0)) * m_ConeAngle);
                double const axisDraw = (double)rand() * (1.0 / 32768.0);
                double const axisSpread = axisDraw * m_WaggleAxisConeAngle;
                float const axisAngle = (float)((axisSpread + axisSpread) - m_WaggleAxisConeAngle);

                Vector const upHint{ 0.0f, 1.0f, 0.0f };
                if (m_HasPreferredForward != 0)
                {
                    BuildOrientationBasis(m_WorkingFrame, *IfaceOrientation(sys), m_PreferredForward, &upHint);
                }
                else
                {
                    Matrix const& current = *IfaceOrientation(sys);
                    Vector const forward{ -current.e[0][2], -current.e[1][2], -current.e[2][2] };
                    BuildOrientationBasis(m_WorkingFrame, *IfaceOrientation(sys), forward, &upHint);
                }

                switch (GenericWeightedPick(m_Picker))
                {
                case DODGE_DIR_LEFT:   // XZ by coneAngle, then YZ by axisAngle
                    RotateFrameXZ(m_WorkingFrame, X87Cos((double)coneAngle),
                                  X87Sin((double)coneAngle));
                    RotateFrameYZ(m_WorkingFrame, X87Cos((double)axisAngle),
                                  X87Sin((double)axisAngle));
                    break;
                case DODGE_DIR_RIGHT:   // XZ by -coneAngle, cosine rounded to float
                {
                    double const neg = -(double)coneAngle;
                    float const cosNeg = X87CosF(neg);
                    RotateFrameXZ(m_WorkingFrame, cosNeg, X87Sin(neg));
                    RotateFrameYZ(m_WorkingFrame, X87Cos((double)axisAngle),
                                  X87Sin((double)axisAngle));
                    break;
                }
                case DODGE_DIR_UP:   // YZ by coneAngle, then XZ by axisAngle
                    RotateFrameYZ(m_WorkingFrame, X87Cos((double)coneAngle),
                                  X87Sin((double)coneAngle));
                    RotateFrameXZ(m_WorkingFrame, X87Cos((double)axisAngle),
                                  X87Sin((double)axisAngle));
                    break;
                case DODGE_DIR_DOWN:   // YZ by -coneAngle, cosine rounded to float
                {
                    double const neg = -(double)coneAngle;
                    float const cosNeg = X87CosF(neg);
                    RotateFrameYZ(m_WorkingFrame, cosNeg, X87Sin(neg));
                    RotateFrameXZ(m_WorkingFrame, X87Cos((double)axisAngle),
                                  X87Sin((double)axisAngle));
                    break;
                }
                default:
                    break;
                }
                break;
            }

            case DODGE_STYLE_WAGGLE_RANDOM:
            {
                float const coneAngle = (float)(
                    (1.0 - ((double)rand() * m_ConeAngleVariancePercent) * (1.0 / 32768.0)) * m_ConeAngle);

                Matrix basis;
                if (m_HasPreferredForward != 0)
                {
                    BuildOrientationBasis(basis, *IfaceOrientation(sys), m_PreferredForward, nullptr);
                }
                else
                {
                    // A watched object replaces minus column 2 with its negated heading
                    // (GetNegatedIfaceDirection), copied with AlongWatchedHeading set, negated
                    // with it clear.
                    Matrix const& current = *IfaceOrientation(sys);
                    Vector forward{ -current.e[0][2], -current.e[1][2], -current.e[2][2] };
                    IObjRW* const watched = WatchedObject(m_Picker.Watcher);
                    if (watched != nullptr)
                    {
                        Vector direction;
                        GetNegatedIfaceDirection(&direction, watched);
                        if (m_Picker.AlongWatchedHeading != 0)
                            forward = direction;
                        else
                            forward = Vector{ -direction.x, -direction.y, -direction.z };
                    }
                    BuildOrientationBasis(basis, *IfaceOrientation(sys), forward, nullptr);
                }

                if (!sys->SelfTarget.Iface->IsPlayer())
                {
                    BuildRandomSpreadFrame(m_WorkingFrame, basis, coneAngle, m_RollAngle);
                    break;
                }
                // Player ship: spread the perpendicular frame with bank 0 when both tests
                // pass, else the ship's orientation read again with m_RollAngle.
                Matrix perpendicular;
                if (sys->Thrust.CheckSteeringGate() &&
                    BuildPerpendicularFrame(m_PreferredForward, &perpendicular,
                                            PERPENDICULAR_FRAME_DOT_LIMIT, nullptr))
                {
                    BuildRandomSpreadFrame(m_WorkingFrame, perpendicular, coneAngle, 0.0f);
                    break;
                }
                BuildRandomSpreadFrame(m_WorkingFrame, *IfaceOrientation(sys), coneAngle, m_RollAngle);
                break;
            }

            case DODGE_STYLE_SLIDE:
            {
                // Dot summed z, y, x in double against SLIDE_REPEAT_COSINE; less, equal or NaN
                // keeps the draw, more takes its opposite.
                Vector const draw = RandomVector(1.0f);
                double const dot = ((double)draw.z * m_SlideDirection.z +
                                    (double)draw.y * m_SlideDirection.y) +
                                   (double)draw.x * m_SlideDirection.x;
                if (dot > (double)SLIDE_REPEAT_COSINE)
                    m_SlideDirection = Vector{ -draw.x, -draw.y, -draw.z };
                else
                    m_SlideDirection = draw;
                break;
            }

            case DODGE_STYLE_CORKSCREW:
                if (m_RollFlipDirection != 0)
                    m_CorkscrewThrottle.z = -m_CorkscrewThrottle.z;
                break;

            default:
                break;
            }
        }
    }

    if (pathfind->GetAvoidRecordKind() == AVOID_RECORD_POINT)
    {
        sys->SelfTarget.RefreshPos();
        Vector const recomputeDir = Sub(pathfind->GetAvoidTargetPoint(), CachedIfacePosition(sys));
        BuildOrientationBasis(m_WorkingFrame, *IfaceOrientation(sys), recomputeDir, nullptr);
    }

    // With a watched object and a non-player ship, the clearance blend may replace
    // the throttle.
    float throttleCommand = m_Throttle;
    IObjRW* const target = WatchedObject(m_Picker.Watcher);
    if (target != nullptr && !sys->SelfTarget.Iface->IsPlayer())
    {
        float const clearance = (float)GetInterceptClearanceOfIface(navRecord, target);
        if (m_Picker.AlongWatchedHeading != 0)
        {
            IObjInspect const* const selfIface = ObjInspectOf(m_Object);
            float targetSpeed = Behavior_GetSpeed(ObjInspectOf(target), 1.0f, THRUST_EQUIP_ENGINE);

            // Match the target within DODGE_CLEARANCE_TOLERANCE of the desired clearance.
            // Farther away, scale its speed. Closer in, use the ship's own speed.
            double const desiredClearance = (double)m_DodgeDistanceScale * m_DodgeDistance;
            if (desiredClearance + DODGE_CLEARANCE_TOLERANCE < (double)clearance)
                targetSpeed = (float)((double)targetSpeed * m_ChaseSpeedScale);
            else if (desiredClearance - DODGE_CLEARANCE_TOLERANCE > (double)clearance)
                targetSpeed = Behavior_GetSpeed(selfIface, 1.0f, THRUST_EQUIP_ENGINE);

            if ((double)targetSpeed < MIN_CHASE_SPEED)
                targetSpeed = MIN_CHASE_SPEED;

            throttleCommand = Behavior_GetProjectedThrottle(selfIface, targetSpeed, THRUST_EQUIP_ENGINE);
        }
    }

    // Switch the thrusters off once when the afterburner damage timer expires.
    if (sys->Timers.IsAfterburnerDamageTimerActive())
    {
        m_DamageAfterburner = 1;
        sys->Thrust.SetThrustersActive(true);
        throttleCommand = 1.0f;
    }
    else
    {
        if (m_DamageAfterburner != 0)
            sys->Thrust.SetThrustersActive(false);
        m_DamageAfterburner = 0;
    }

    sys->Thrust.SetThrottle(throttleCommand, THROTTLE_MODE_ENGINE);

    switch (m_DodgeStyle)
    {
    case DODGE_STYLE_WAGGLE:
    case DODGE_STYLE_WAGGLE_RANDOM:
    {
        Vector axisThrottle = TurnHelper::GetAngularThrottle(*IfaceOrientation(sys), m_WorkingFrame,
                                                               &turnAngle);
        axisThrottle.x = axisThrottle.x * m_TurnThrottle;
        axisThrottle.y = axisThrottle.y * m_TurnThrottle;
        axisThrottle.z = axisThrottle.z * m_TurnThrottle;

        Vector const up = manager->GetShipUpDirection();
        ComputeBankedSteeringFrame(navRecord, up, m_WorkingFrame, axisThrottle, BANK_VECTOR_WORLD);

        IObjRW* const turnObject = sys->OwnerObject();
        Vector limited;
        LimitAxisThrottleForTurn(limited, ObjInspectOf(turnObject), axisThrottle, &m_WorkingFrame,
                                 0.0f, DODGE_REFERENCE_ANGLE, true);
        axisThrottle = limited;

        if (sys->Timers.IsRollDamageTimerActive())
            axisThrottle = TransformVectorByMatrix(*IfaceOrientation(sys), Vector{ 0.0f, 0.0f, 1.0f });

        sys->Thrust.SetAxisThrottle(axisThrottle);
        return IDEA_RESULT_RUNNING;
    }

    case DODGE_STYLE_SLIDE:
    {
        if (pathfind->GetAvoidRecordKind() != AVOID_RECORD_NONE)
            return IDEA_RESULT_RUNNING;

        // Dot summed z, y, x in double; compared against SLIDE_PARALLEL_COSINE, NaN takes the
        // else arm.
        Matrix const& current = *IfaceOrientation(sys);
        double const dot = ((double)current.e[2][2] * m_SlideDirection.z +
                            (double)current.e[1][2] * m_SlideDirection.y) +
                           (double)current.e[0][2] * m_SlideDirection.x;
        if (std::fabs(dot) < (double)SLIDE_PARALLEL_COSINE)
        {
            // Cross product formed in double, each component rounded once.
            Matrix const& second = *IfaceOrientation(sys);
            double const cx = second.e[0][2];
            double const cy = second.e[1][2];
            double const cz = second.e[2][2];
            Vector const cross{ (float)(cz * m_SlideDirection.y - cy * m_SlideDirection.z),
                                (float)(cx * m_SlideDirection.z - cz * m_SlideDirection.x),
                                (float)(cy * m_SlideDirection.x - cx * m_SlideDirection.y) };
            Vector normalized;
            VecNormalize3(&cross, &normalized);
            Vector const nudge{ m_SlideThrottle * normalized.x, m_SlideThrottle * normalized.y,
                                m_SlideThrottle * normalized.z };
            sys->Thrust.BlendNudgeDirection(nudge, deltaTime);
        }
        else
        {
            Matrix const& second = *IfaceOrientation(sys);
            Vector const right{ second.e[0][0], second.e[1][0], second.e[2][0] };
            sys->Thrust.SetNudgeDirection(right);
        }

        Vector const upHint{ 0.0f, 1.0f, 0.0f };
        Matrix const& current2 = *IfaceOrientation(sys);
        Vector const negForward{ -current2.e[0][2], -current2.e[1][2], -current2.e[2][2] };
        Matrix frame;
        SteeringFrameFromRelativeDir(frame, *IfaceOrientation(sys), negForward, upHint);

        // No m_TurnThrottle scaling on this path.
        Vector axisThrottle = TurnHelper::GetAngularThrottle(*IfaceOrientation(sys), frame,
                                                               &turnAngle);

        Vector const up = manager->GetShipUpDirection();
        ComputeBankedSteeringFrame(navRecord, up, frame, axisThrottle, BANK_VECTOR_WORLD);

        IObjRW* const turnObject = sys->OwnerObject();
        Vector limited;
        LimitAxisThrottleForTurn(limited, ObjInspectOf(turnObject), axisThrottle, &frame,
                                 0.0f, DODGE_REFERENCE_ANGLE, true);
        axisThrottle = limited;

        if (sys->Timers.IsRollDamageTimerActive())
            axisThrottle = TransformVectorByMatrix(*IfaceOrientation(sys), Vector{ 0.0f, 0.0f, 1.0f });

        sys->Thrust.SetAxisThrottle(axisThrottle);
        return IDEA_RESULT_RUNNING;
    }

    case DODGE_STYLE_CORKSCREW:
    {
        Vector transformed = TransformVectorByMatrix(*IfaceOrientation(sys), m_CorkscrewThrottle);
        sys->Thrust.SetAxisThrottle(transformed);
        return IDEA_RESULT_RUNNING;
    }

    default:
        return IDEA_RESULT_RUNNING;
    }
}
