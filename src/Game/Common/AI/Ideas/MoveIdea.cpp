// CMoveIdea: flies the ship to a position, along a direction or toward a watched object, setting
// the throttle for the approach and for the stop at the end.
//
// This file has the constructor, the setters and Update.
//
// Retail: Common.dll, class MoveIdea.

#include "MoveIdea.h"
#include "Decomp/BitCast.h"
#include "Common/AISteer.h"
#include "AI/Behavior.h"
#include "Common/Equip.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/PathfindManager.h"
#include "Common/SystemManager.h"
#include "X86Math/X86Math.h"

#include <cmath>
#include <cstring>
#include "AI/AISteerInternal.h"

// Constants local to this file.
namespace
{
    // The float bits of the squared distance of a direction target or of no target, beyond
    // every arrival and braking range.
    constexpr unsigned int UNLIMITED_DISTANCE_SQUARED_BITS = 0x7effffffu;

    // Braking starts when the target is within this part of the braking distance plus the
    // arrival range.
    constexpr float BRAKING_DISTANCE_SCALE = 0.8f;

    // A ship faster than this still brakes inside the braking range.
    constexpr double MOVING_SPEED = 0.1;
} // namespace

// Helpers local to this file.
namespace
{
    // The length of a velocity, summed x, z, y in double.
    double VelocityMagnitude(Vector const& v)
    {
        return std::sqrt(((double)v.x * v.x + (double)v.z * v.z)
                         + (double)v.y * v.y);
    }
} // namespace

// ----------------------------------------------------------------------------
// CMoveIdea
// ----------------------------------------------------------------------------

// Retail: 0x062d4e60
CMoveIdea::CMoveIdea()
    : CBaseIdea()
    , m_Watcher()
    , m_Position{}
    , m_Direction{}
    , m_Mode(MOVE_MODE_ENGINE)
    , m_MaxThrustBearing(PI_FLOAT)
    , m_ArrivalRange(200.0f)
    , m_Throttle(1.0f)
    , m_StopStyle(MOVE_STOP_THROTTLE_CUT)
    , m_TargetKind(MOVE_TARGET_NONE)
    , m_Offset{}
    , m_KillEngineOffBearing(true)
    , m_MaxSpeed(0.0f)
    , m_MaxAngularSpeedXY(0.0f)
    , m_EmbeddedStop()
{
}

// Cache the turn rate and full engine speed for the turn-circle estimate.
// Retail: 0x062d4f20
bool CMoveIdea::SetContext(IObjRW* object, SystemManager* handle, IBehaviorManager* context)
{
    if (object == nullptr || handle == nullptr)
    {
        return false;
    }

    m_Handle = handle;
    m_Object = object;
    m_Context = context;

    // The ship's turn rate and its top engine speed.
    IObjInspect const* const inspect = object;
    m_MaxAngularSpeedXY = inspect->GetAngularSpeedXY(0.0f, 1.0f);

    m_MaxSpeed = inspect->GetSpeed(1.0f, THRUST_EQUIP_ENGINE);

    // m_EmbeddedStop is bound with the members just stored, not the arguments.
    m_EmbeddedStop.SetContext(m_Object, m_Handle, m_Context);

    return true;
}

// Arrival and braking use the distance to the original target. Avoidance can redirect
// thrust and force engine mode for this tick without changing that distance.
// Retail: 0x062d4fa0
int CMoveIdea::Update(float deltaTime)
{
    if (m_Object == nullptr)
    {
        return IDEA_RESULT_NO_TARGET;
    }

    float distanceSq = BitCast<float>((unsigned int)UNLIMITED_DISTANCE_SQUARED_BITS);

    // Neither m_Handle nor the ship's interface is tested.
    AITarget* const nav = &m_Handle->SelfTarget;
    nav->RefreshPos();

    // Turn m_Offset from the ship's frame into world space with the 3D math engine (not
    // tested for null) and add the cached position.
    Transform const& xform = m_Handle->SelfTarget.Iface->GetTransform();
    Vector rotated;
    Acquire3DMathEngine()->TransformMatrix(rotated, xform.rotation, m_Offset);

    Vector const& navCentre = nav->CachedPos;
    Vector lead;
    lead.x = rotated.x + navCentre.x;
    lead.y = rotated.y + navCentre.y;
    lead.z = rotated.z + navCentre.z;

    // Only object and point targets give a distance; the others keep the large starting
    // value.
    IObjRW const* const watched = WatchedObject(m_Watcher);

    if (m_TargetKind == MOVE_TARGET_OBJECT)
    {
        // The clearance squared in double, rounded to float once.
        double const clearance = GetInterceptClearanceOfIface(nav, watched);
        distanceSq = (float)(clearance * clearance);
    }
    else if (m_TargetKind == MOVE_TARGET_POINT)
    {
        // (dz*dz + dy*dy) + dx*dx in double; rounded once.
        double const dx = (double)lead.x - m_Position.x;
        double const dy = (double)lead.y - m_Position.y;
        double const dz = (double)lead.z - m_Position.z;
        distanceSq = (float)((dz * dz + dy * dy) + dx * dx);
    }

    // Arrive only on strictly less (NaN continues); the range is squared in double.
    float const range = m_ArrivalRange;
    if (distanceSq < (double)range * range)
    {
        Commit();
        return IDEA_RESULT_DONE;
    }

    // The PathfindManager is read once.
    PathfindManager const* const pathfind = m_Context->GetPathfind();

    bool const useAvoidPoint = (pathfind->GetAvoidRecordKind() & AVOID_RECORD_POINT) != 0;

    Vector goal{ 0.0f, 0.0f, 0.0f };
    if (useAvoidPoint)
    {
        goal = pathfind->GetAvoidTargetPoint();
    }
    else if (m_TargetKind == MOVE_TARGET_OBJECT)
    {
        GetIfacePositionOrZero(&goal, watched);
    }
    else if (m_TargetKind == MOVE_TARGET_POINT)
    {
        goal = m_Position;
    }
    else if (m_TargetKind == MOVE_TARGET_DIRECTION)
    {
        // A point 10000 units down the direction. z's product rounds to float first; x's and
        // y's stay in double until the add.
        double const DIRECTION_DISTANCE = 10000.0;
        float const farZ = (float)((double)m_Direction.z * DIRECTION_DISTANCE);
        goal.x = (float)((double)m_Direction.x * DIRECTION_DISTANCE + lead.x);
        goal.y = (float)((double)m_Direction.y * DIRECTION_DISTANCE + lead.y);
        goal.z = (float)((double)farZ + lead.z);
    }

    // Cruise ends within 3 * 300 units of the target (squared in double), unless the idea flies
    // through.
    if (m_Mode == MOVE_MODE_CRUISE && m_StopStyle != MOVE_STOP_FLY_THROUGH)
    {
        double const CRUISE_EXIT_DISTANCE = 3.0 * 300.0;
        if (CRUISE_EXIT_DISTANCE * CRUISE_EXIT_DISTANCE > (double)distanceSq)
        {
            m_Mode = MOVE_MODE_ENGINE;
        }
    }

    // m_StopStyle picks the braking distance; MOVE_STOP_FLY_THROUGH leaves 0.
    float brakingDistance = 0.0f;
    if (m_StopStyle == MOVE_STOP_THROTTLE_CUT || m_StopStyle == MOVE_STOP_IDEA)
    {
        Vector const velocity = m_Handle->SelfTarget.Iface->GetVelocity();
        float const magnitude = (float)VelocityMagnitude(velocity);

        if (m_StopStyle == MOVE_STOP_THROTTLE_CUT)
        {
            brakingDistance = Behavior_GetCoastDistance(m_Object, magnitude);
        }
        else
        {
            ThrustEquipType const type = (m_Mode == MOVE_MODE_TRADELANE) ? THRUST_EQUIP_TRADELANE : THRUST_EQUIP_ENGINE;
            brakingDistance = Behavior_GetDistanceTravelled(m_Object, -1.0f, magnitude, 0.0f, type);
        }
    }

    double const scaledBrakingDistance = (double)brakingDistance * BRAKING_DISTANCE_SCALE;

    // The mode for this tick, read after the cruise end above. An avoidance point from the
    // avoidance system, or one scaled below 1, forces engine mode.
    int effectiveMode = m_Mode;
    if (useAvoidPoint)
    {
        if (pathfind->GetAvoidRecordSource() == AVOID_SOURCE_AVOIDANCE ||
            pathfind->GetAvoidPointScale() < 1.0f)
        {
            effectiveMode = MOVE_MODE_ENGINE;
        }
    }

    // Keep the braking range and its square in double. NaN skips braking.
    double const brakingRange = scaledBrakingDistance + m_ArrivalRange;
    bool const withinBrakingRange = (double)distanceSq < brakingRange * brakingRange;

    // Each mode arm asks for the velocity itself.
    if (effectiveMode == MOVE_MODE_CRUISE)
        return UpdateCruiseMode(goal, withinBrakingRange, deltaTime);
    if (effectiveMode == MOVE_MODE_TRADELANE)
        return UpdateTradelaneMode(goal, lead, withinBrakingRange);
    if (effectiveMode == MOVE_MODE_ENGINE)
        return UpdateEngineMode(goal, pathfind, withinBrakingRange, deltaTime);
    return IDEA_RESULT_RUNNING;
}

int CMoveIdea::UpdateCruiseMode(Vector const& goal, bool withinBrakingRange, float deltaTime)
{
    if (withinBrakingRange)
    {
        Vector const velocity = m_Handle->SelfTarget.Iface->GetVelocity();
        // Compared in double; NaN skips.
        if (VelocityMagnitude(velocity) > MOVING_SPEED)
        {
            m_Handle->Thrust.EngageCruise(false);

            if (m_StopStyle == MOVE_STOP_THROTTLE_CUT)
                m_Handle->Thrust.SetThrottle(0.0f, THROTTLE_MODE_CRUISE);
            else if (m_StopStyle == MOVE_STOP_IDEA)
                m_EmbeddedStop.Update(deltaTime);
            return IDEA_RESULT_RUNNING;
        }
    }

    // NaN counts as outside the bearing.
    double const bearing = BearingAngleToPoint(m_Object, goal);
    if (bearing < m_MaxThrustBearing)
        m_Handle->Thrust.SetThrottle(m_Throttle, THROTTLE_MODE_CRUISE);
    else
        m_Handle->Thrust.EngageCruise(false);
    return IDEA_RESULT_RUNNING;
}

int CMoveIdea::UpdateTradelaneMode(Vector const& goal, Vector const& lead, bool withinBrakingRange)
{
    if (withinBrakingRange)
    {
        Vector const velocity = m_Handle->SelfTarget.Iface->GetVelocity();
        if (VelocityMagnitude(velocity) > MOVING_SPEED)
        {
            Vector const zeroVector{ 0.0f, 0.0f, 0.0f };
            m_Handle->Thrust.SetNudgeDirection(zeroVector);
            return IDEA_RESULT_RUNNING;
        }
    }

    // Nudge along (goal - lead), normalised and scaled; each step rounds.
    Vector const diff{ goal.x - lead.x, goal.y - lead.y, goal.z - lead.z };
    Vector dir;
    VecNormalize3(&diff, &dir);
    Vector const scaledDir{ dir.x * m_Throttle,
                            dir.y * m_Throttle,
                            dir.z * m_Throttle };
    m_Handle->Thrust.SetNudgeDirection(scaledDir);
    return IDEA_RESULT_RUNNING;
}

int CMoveIdea::UpdateEngineMode(Vector const& goal, PathfindManager const* pathfind, bool withinBrakingRange, float deltaTime)
{
    if (withinBrakingRange)
    {
        Vector const velocity = m_Handle->SelfTarget.Iface->GetVelocity();
        // This arm compares against the speed rounded to float, not the double the other two
        // arms use.
        if (VelocityMagnitude(velocity) > (double)(float)MOVING_SPEED)
        {
            if (m_StopStyle == MOVE_STOP_THROTTLE_CUT)
            {
                m_Handle->Thrust.SetThrottle(0.0f, THROTTLE_MODE_ENGINE);
                m_Handle->Thrust.SetEngineActive(true);
            }
            else if (m_StopStyle == MOVE_STOP_IDEA)
            {
                m_EmbeddedStop.Update(deltaTime);
            }
            return IDEA_RESULT_RUNNING;
        }
    }

    // Only strictly less goes on to the speed path; NaN counts as off the bearing.
    double const bearing = BearingAngleToPoint(m_Object, goal);
    if (!(bearing < m_MaxThrustBearing))
    {
        m_Handle->Thrust.SetThrottle(0.0f, THROTTLE_MODE_ENGINE);
        m_Handle->Thrust.SetEngineActive(!m_KillEngineOffBearing);
        return IDEA_RESULT_RUNNING;
    }

    // The smaller of m_Throttle and one candidate: with any avoidance record its point scale
    // (the whole kind is tested here, not the point bit), else the turn-circle estimate.
    float engineThrottle = m_Throttle;
    if (pathfind->GetAvoidRecordKind() != AVOID_RECORD_NONE)
    {
        float const avoidScale = pathfind->GetAvoidPointScale();
        if (avoidScale < engineThrottle)
            engineThrottle = avoidScale;
    }
    else
    {
        // The double result is compared before it is stored.
        double const cost = EstimateTurnCircleApproachCost(
            m_Object, goal,
            m_MaxAngularSpeedXY, m_MaxSpeed);
        if (cost < (double)engineThrottle)
            engineThrottle = (float)cost;
    }

    // Only the engine path reports a refused throttle command.
    if (!m_Handle->Thrust.SetThrottle(engineThrottle, THROTTLE_MODE_ENGINE))
        return IDEA_RESULT_FAILED;
    return IDEA_RESULT_RUNNING;
}

// Release the avoidance exclusion on arrival. Fly-through and trade-lane moves keep
// both throttles, but every move clears the nudge.
// Retail: 0x062d56b0
void CMoveIdea::Commit()
{
    Vector const zeroVector{ 0.0f, 0.0f, 0.0f };
    m_Handle->Thrust.SetNudgeDirection(zeroVector);

    // Signed range test on m_StopStyle.
    if (m_Mode != MOVE_MODE_TRADELANE && m_StopStyle >= MOVE_STOP_THROTTLE_CUT && m_StopStyle <= MOVE_STOP_IDEA)
    {
        m_Handle->Thrust.SetThrottle(0.0f, THROTTLE_MODE_ENGINE);
        m_Handle->Thrust.SetThrottle(0.0f, THROTTLE_MODE_CRUISE);
    }

    // Always: clear the PathfindManager's excluded id and cached target position, reading it
    // from m_Context each time.
    m_Context->GetPathfind()->SetAvoidExcludeID(0);
    m_Context->GetPathfind()->SetCachedTargetPosition(0.0f, 0.0f, 0.0f);
}

// Retail: 0x062d5840
void CMoveIdea::SetPosition(Vector const& pos)
{
    m_TargetKind = MOVE_TARGET_POINT;
    m_Position = pos;

    // The cached target position, read back from m_Position.
    PathfindManager* const pathfind = m_Context->GetPathfind();
    pathfind->SetCachedTargetPosition(m_Position.x, m_Position.y, m_Position.z);
}

// Retail: 0x062d5890
void CMoveIdea::SetDirection(Vector const& dir)
{
    m_TargetKind = MOVE_TARGET_DIRECTION;
    m_Direction = dir;
    NormalizeX87(m_Direction);
}

// The direction is minus column 2 of the basis.
// Retail: 0x062d58f0
void CMoveIdea::SetDirectionFrom(Matrix const* src)
{

    m_TargetKind = MOVE_TARGET_DIRECTION;

    // All three loads come before any store, which matters only if src aliased m_Direction.
    float const srcX = src->e[0][2];
    float const srcY = src->e[1][2];
    float const srcZ = src->e[2][2];
    m_Direction.x = -srcX;
    m_Direction.y = -srcY;
    m_Direction.z = -srcZ;

    NormalizeX87(m_Direction);
}

// Exclude the watched object from avoidance while approaching it. A null object clears
// both the exclusion and the cached destination.
// Retail: 0x062d5760
void CMoveIdea::SetWatchObject(IObjRW const* object)
{
    // The PathfindManager pointer is taken before the null test.
    PathfindManager* const pathfind = m_Context->GetPathfind();

    if (object == nullptr)
    {
        m_TargetKind = MOVE_TARGET_NONE;
        m_Watcher.Set(nullptr);
        m_Context->GetPathfind()->SetAvoidExcludeID(0);
        pathfind->SetCachedTargetPosition(0.0f, 0.0f, 0.0f);
        return;
    }

    m_TargetKind = MOVE_TARGET_OBJECT;
    m_Watcher.Set(object);

    // Both read the watched object back from m_Watcher. The id goes
    // through a fresh GetPathfind(), the position through the pointer taken above.
    IObjRW* const outer = WatchedObject(m_Watcher);
    m_Context->GetPathfind()->SetAvoidExcludeID((int)outer->GetID());
    IObjRW* const outerAgain = WatchedObject(m_Watcher);
    Vector const& pos = outerAgain->GetPosition();
    pathfind->SetCachedTargetPosition(pos.x, pos.y, pos.z);
}

// Clear the old mode's control on a switch, except that entering cruise from engine
// mode leaves the engine throttle alone.
// Retail: 0x062d5980
void CMoveIdea::SetMode(int newMode)
{
    int const old = m_Mode;
    if (old != newMode)
    {
        ThrustManager* const thrust = &m_Handle->Thrust;

        if (old == MOVE_MODE_CRUISE)
        {
            thrust->SetThrottle(0.0f, THROTTLE_MODE_CRUISE);
            m_Mode = newMode;
            return;
        }

        if (old == MOVE_MODE_ENGINE && newMode != MOVE_MODE_CRUISE)
        {
            thrust->SetThrottle(0.0f, THROTTLE_MODE_ENGINE);
            m_Mode = newMode;
            return;
        }

        // Only trade-lane mode reaches the zero nudge; every path stores the new mode.
        if (old == MOVE_MODE_TRADELANE)
        {
            Vector const zeroVector{ 0.0f, 0.0f, 0.0f };
            thrust->SetNudgeDirection(zeroVector);
        }
    }

    m_Mode = newMode;
}

// Retail: 0x063275f0
void CMoveIdea::SetMaxThrustBearing(float value)
{
    m_MaxThrustBearing = value;
}

// Retail: 0x062a66b0
void CMoveIdea::SetArrivalRange(float value)
{
    m_ArrivalRange = value;
}

// Retail: 0x062a33e0
void CMoveIdea::SetThrottle(float value)
{
    m_Throttle = value;
}

// Project the requested speed onto the current mode's throttle. For an unknown mode,
// the speed bits are passed as the thrust equipment type.
// Retail: 0x062d5a20
void CMoveIdea::SetThrottleScale(float value)
{
    ThrustEquipType type;
    switch (m_Mode)
    {
    case MOVE_MODE_ENGINE:     type = THRUST_EQUIP_ENGINE;    break;
    case MOVE_MODE_TRADELANE:  type = THRUST_EQUIP_TRADELANE; break;
    case MOVE_MODE_CRUISE:     type = THRUST_EQUIP_CRUISE;    break;
    default:
    {
        int const valueBits = BitCast<int>(value);
        type = (ThrustEquipType)valueBits;
        break;
    }
    }

    m_Throttle = Behavior_GetProjectedThrottle(m_Object, value, type);
}

// Takes an int because Commit compares the field as a signed number.
// Retail: 0x062d88b0
void CMoveIdea::SetStopStyle(int value)
{
    m_StopStyle = value;
}

// Retail: 0x062d5a70
void CMoveIdea::SetKillEngineOffBearing(unsigned char value)
{
    m_KillEngineOffBearing = value;
}

// As SetPosition, with the cached target position assigned directly from m_Position.
void CMoveIdea::MoveToPoint(Vector const& pos)
{
    m_TargetKind = MOVE_TARGET_POINT;
    m_Position = pos;
    m_Context->GetPathfind()->CachedTargetPosition = m_Position;
}

// SetMode(MOVE_MODE_CRUISE) written out: only trade-lane mode gets the zero nudge.
void CMoveIdea::EnterCruiseMode()
{
    if (m_Mode == MOVE_MODE_TRADELANE)
    {
        Vector zeroDir{ 0.0f, 0.0f, 0.0f };
        m_Handle->Thrust.SetNudgeDirection(zeroDir);
    }
    m_Mode = MOVE_MODE_CRUISE;
}
