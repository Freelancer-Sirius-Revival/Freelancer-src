// A ship flies along a spline.
//
// Declared in SplineMoveIdea.h.
//
// Retail: Common.dll, class SplineMoveIdea.

#include "SplineMoveIdea.h"
#include "Common/AISteer.h"
#include "AI/AISteerInternal.h"
#include "AI/Behavior.h"
#include "Common/Equip.h"
#include "Common/Csys.h"
#include "AI/Behaviors/GotoBehavior.h"
#include "Common/IObjInspectImpl.h"
#include "Common/PathfindManager.h"
#include "Common/SystemManager.h"
#include "X86Math/X86Math.h"

#include <cmath>
#include <cstring>

using namespace CmnAiSteer;

// Constants local to this file.
namespace
{
    // In m/s. A slower ship looks along its forward direction.
    constexpr double STOPPED_SPEED = 1.0;

    // In metres.
    constexpr float WIDE_LOOKAHEAD_MARGIN = 200.0f;
    constexpr float LOOKAHEAD_MARGIN = 50.0f;

    constexpr float MIN_LOOKAHEAD_DELTA = 0.9999f;

    constexpr float MIN_COAST_SCALE = 0.1f;

    // In metres.
    constexpr float END_PROBE_MARGIN = 1.0f;
} // namespace

// Retail: 0x062d9bf0
CSplineMoveIdea::CSplineMoveIdea()
    : CBaseIdea()
    , m_Move()
    , m_Face()
    , m_Spline(nullptr)
    , m_WideMode(false)
    , m_BankBlendCap(1.0f)
    , m_StopStyle(MOVE_STOP_THROTTLE_CUT)
    , m_MaxSpeed(0.0f)
    , m_CoastDistance(0.0f)
    , m_SplineLength(0.0f)
    , m_StepNumerator(10.0f)
    , m_ExtrapolateBase(50.0f)
    , m_PersistedT(0.0f)
{
}

// Retail: 0x062d9c80
bool CSplineMoveIdea::SetContext(IObjRW* object, SystemManager* handle, IBehaviorManager* context)
{
    if (object == nullptr || handle == nullptr)
    {
        return false;
    }

    m_Object = object;
    m_Handle = handle;
    m_Context = context;

    m_Move.SetContext(object, handle, context);
    m_Face.SetContext(object, handle, context);

    m_Spline = nullptr;

    m_Context->GetPathfind()->SetAvoidExcludeID(0);

    m_PersistedT = 0.0f;
    return true;
}

// Retail: 0x062da310
void CSplineMoveIdea::Commit()
{
    m_Context->GetPathfind()->SetAvoidExcludeID(0);

    m_Move.Commit();
    m_Face.Commit();

    Vector const zeroVector{ 0.0f, 0.0f, 0.0f };
    m_Handle->Thrust.SetNudgeDirection(zeroVector);

    m_PersistedT = 0.0f;
}

// Retail: 0x062da4d0
void CSplineMoveIdea::SetBankBlendCap(float value)
{
    m_BankBlendCap = value;
}

// Retail: 0x062da4e0
void CSplineMoveIdea::SetThrottleScale(float value)
{
    m_BankBlendCap = Behavior_GetProjectedThrottle(m_Object, value, THRUST_EQUIP_ENGINE);
}

// Retail: 0x062da400
void CSplineMoveIdea::SetStopStyle(int value)
{
    m_StopStyle = value;
}

// Retail: 0x062da410
void CSplineMoveIdea::SetWideMode(unsigned char value)
{
    m_WideMode = value;
    m_Move.SetMode(value != 0 ? MOVE_MODE_CRUISE : MOVE_MODE_ENGINE);
}

// Retail: 0x062da380
void CSplineMoveIdea::SetSpline(ICRSplineSegment* newSpline)
{
    m_Move.SetArrivalRange(m_ExtrapolateBase);

    m_Spline = newSpline;
    m_Move.SetStopStyle(MOVE_STOP_FLY_THROUGH);
    m_Move.SetKillEngineOffBearing(0);

    m_MaxSpeed = Behavior_GetSpeed(m_Object, 1.0f, THRUST_EQUIP_ENGINE);

    m_CoastDistance = Behavior_GetCoastDistance(m_Object, m_MaxSpeed);

    m_SplineLength = m_Spline->GetSplineLength();
}

// The ship flies to P2 and points further along the spline.
// Retail: 0x062d9d00
int CSplineMoveIdea::Update(float deltaTime)
{
    if (m_Spline == nullptr)
        return IDEA_RESULT_NO_TARGET;
    if (m_Object == nullptr)
        return IDEA_RESULT_NO_TARGET;

    FormationFollowerEnvelope envelope;
    envelope.Speed = 0.0f;
    envelope.Throttle = 0.0f;
    envelope.AngularSpeed = 0.0f;
    if (m_Handle->FormationLeaders.ComputeFormationFollowerEnvelope(&envelope))
        m_Move.SetThrottle(envelope.Throttle);

    AITarget* const self = &m_Handle->SelfTarget;

    self->RefreshPos();
    Vector const shipPos = self->CachedPos;

    float const shipT = m_Spline->GetTFromPoint(shipPos, m_PersistedT, m_StepNumerator / m_SplineLength);
    m_PersistedT = shipT;

    Vector const velocity = m_Object->GetVelocity();
    double const speed = std::sqrt(((double)velocity.y * velocity.y + (double)velocity.z * velocity.z) +
                                   (double)velocity.x * velocity.x);
    Vector travelDir;
    if (!(speed < STOPPED_SPEED))
    {
        VecNormalize3(&velocity, &travelDir);
    }
    else
    {
        Vector const column2 = MatrixColumn2(self->Iface->GetTransform().rotation);
        travelDir.x = -column2.x;
        travelDir.y = -column2.y;
        travelDir.z = -column2.z;
    }

    // The rounding of the offset before the sum reaches the physics.
    Vector const coastOffset{ travelDir.x * m_CoastDistance, travelDir.y * m_CoastDistance,
                              travelDir.z * m_CoastDistance };
    Vector const lookaheadPoint{ shipPos.x + coastOffset.x, shipPos.y + coastOffset.y,
                                 shipPos.z + coastOffset.z };
    float const lookaheadT = m_Spline->GetTFromPoint(lookaheadPoint, shipT,
                                                     m_StepNumerator / m_SplineLength);

    bool const wide = m_WideMode;
    double throttle = 1.0f;

    self->RefreshPos();
    float const lookaheadRadiusBonus = wide ? WIDE_LOOKAHEAD_MARGIN : LOOKAHEAD_MARGIN;
    float const farT = (float)(((double)self->CachedRadius + lookaheadRadiusBonus) /
                               m_SplineLength + lookaheadT);
    Vector const farPoint = m_Spline->CalculateSplineVector(farT);

    if (!wide)
    {
        Vector const delta = Sub(farPoint, lookaheadPoint);
        double const deltaLen = std::sqrt(((double)delta.y * delta.y + (double)delta.z * delta.z) +
                                          (double)delta.x * delta.x);
        double coastScale = 1.0f;
        if (!(deltaLen < MIN_LOOKAHEAD_DELTA))
        {
            // Slower before a curve.
            Vector normDelta;
            VecNormalize3(&delta, &normDelta);
            double const dot = ClampedDot3(normDelta, travelDir);
            coastScale = (dot < MIN_COAST_SCALE) ? (double)MIN_COAST_SCALE : dot;
        }

        IObjInspect const* const inspect = m_Object;
        float const coastSpeed = Behavior_GetInitialSpeedToCoastDistance(
            inspect, (float)(coastScale * m_CoastDistance));
        throttle = Behavior_GetProjectedThrottle(inspect, coastSpeed, THRUST_EQUIP_ENGINE);
    }
    else
    {
        m_Move.EnterCruiseMode();
    }

    if (!(throttle < envelope.Throttle))
        throttle = envelope.Throttle;
    if (throttle > m_BankBlendCap)
        throttle = m_BankBlendCap;

    m_Move.SetThrottle((float)throttle);
    m_Move.SetMaxThrustBearing(PI_FLOAT);

    m_Move.MoveToPoint(m_Spline->P2);

    m_Move.GetContext()->GetPathfind()->SetNudgeObstacleTypeMask(
        OBJ_FIGHTER | OBJ_FREIGHTER | OBJ_MISSION_SATELLITE | OBJ_SATELLITE | OBJ_LOOT | OBJ_ASTEROID);

    int const moveResult = m_Move.Update(deltaTime);

    // After the end the ship points from P2 to P3.
    if (!((double)lookaheadT < 1.0))
    {
        Vector const chord{ m_Spline->P3.x - m_Spline->P2.x, m_Spline->P3.y - m_Spline->P2.y, m_Spline->P3.z - m_Spline->P2.z };
        m_Face.AimAlongDirection(chord);
    }
    else
    {
        m_Face.AimAtPoint(farPoint);
    }
    (void)m_Face.Update(deltaTime);

    if (moveResult != IDEA_RESULT_DONE && !((double)shipT > 1.0))
        return IDEA_RESULT_RUNNING;

    // A point just before P2. The rounding of x and y before the sum reaches the physics.
    Vector const chord{ m_Spline->P3.x - m_Spline->P2.x, m_Spline->P3.y - m_Spline->P2.y, m_Spline->P3.z - m_Spline->P2.z };
    Vector chordDir;
    VecNormalize3(&chord, &chordDir);
    double const extrapolateFactor = -(double)m_ExtrapolateBase - END_PROBE_MARGIN;
    float const scaledX = (float)(chordDir.x * extrapolateFactor);
    float const scaledY = (float)(chordDir.y * extrapolateFactor);
    Vector const probePos{
        scaledX + m_Spline->P2.x,
        scaledY + m_Spline->P2.y,
        (float)(extrapolateFactor * chordDir.z + m_Spline->P2.z)
    };
    if (!IsPointOutsideHeadingCone(probePos, m_Object, 0.0f))
        return IDEA_RESULT_RUNNING;

    m_Move.SetStopStyle(m_StopStyle);
    Commit();
    return IDEA_RESULT_DONE;
}
