// Flies the ship to an object, to a point or in a direction.
//
// Declared in MoveIdea.h.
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
    // The bits of a distance beyond every range.
    constexpr unsigned int UNLIMITED_DISTANCE_SQUARED_BITS = 0x7effffffu;

    constexpr float BRAKING_DISTANCE_SCALE = 0.8f;

    // In m/s.
    constexpr double MOVING_SPEED = 0.1;
} // namespace

// Helpers local to this file.
namespace
{
    double VelocityMagnitude(Vector const& v)
    {
        return std::sqrt(((double)v.x * v.x + (double)v.z * v.z)
                         + (double)v.y * v.y);
    }
} // namespace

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

    IObjInspect const* const inspect = object;
    m_MaxAngularSpeedXY = inspect->GetAngularSpeedXY(0.0f, 1.0f);

    m_MaxSpeed = inspect->GetSpeed(1.0f, THRUST_EQUIP_ENGINE);

    m_EmbeddedStop.SetContext(m_Object, m_Handle, m_Context);

    return true;
}

// Retail: 0x062d4fa0
int CMoveIdea::Update(float deltaTime)
{
    if (m_Object == nullptr)
    {
        return IDEA_RESULT_NO_TARGET;
    }

    float distanceSq = BitCast<float>((unsigned int)UNLIMITED_DISTANCE_SQUARED_BITS);

    AITarget* const nav = &m_Handle->SelfTarget;
    nav->RefreshPos();

    // In the space of the world.
    Transform const& xform = m_Handle->SelfTarget.Iface->GetTransform();
    Vector const rotated = RotateVector(xform.rotation, m_Offset);

    Vector const& navCentre = nav->CachedPos;
    Vector lead;
    lead.x = rotated.x + navCentre.x;
    lead.y = rotated.y + navCentre.y;
    lead.z = rotated.z + navCentre.z;

    IObjRW const* const watched = WatchedObject(m_Watcher);

    if (m_TargetKind == MOVE_TARGET_OBJECT)
    {
        double const clearance = GetInterceptClearanceOfIface(nav, watched);
        distanceSq = (float)(clearance * clearance);
    }
    else if (m_TargetKind == MOVE_TARGET_POINT)
    {
        double const dx = (double)lead.x - m_Position.x;
        double const dy = (double)lead.y - m_Position.y;
        double const dz = (double)lead.z - m_Position.z;
        distanceSq = (float)((dz * dz + dy * dy) + dx * dx);
    }

    float const range = m_ArrivalRange;
    if (distanceSq < (double)range * range)
    {
        Commit();
        return IDEA_RESULT_DONE;
    }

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
        // The rounding of z before the sum reaches the physics.
        double const DIRECTION_DISTANCE = 10000.0;
        float const farZ = (float)((double)m_Direction.z * DIRECTION_DISTANCE);
        goal.x = (float)((double)m_Direction.x * DIRECTION_DISTANCE + lead.x);
        goal.y = (float)((double)m_Direction.y * DIRECTION_DISTANCE + lead.y);
        goal.z = (float)((double)farZ + lead.z);
    }

    // In metres, three times 300.
    if (m_Mode == MOVE_MODE_CRUISE && m_StopStyle != MOVE_STOP_FLY_THROUGH)
    {
        double const CRUISE_EXIT_DISTANCE = 3.0 * 300.0;
        if (CRUISE_EXIT_DISTANCE * CRUISE_EXIT_DISTANCE > (double)distanceSq)
        {
            m_Mode = MOVE_MODE_ENGINE;
        }
    }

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

    // The ship does not cruise around an obstacle.
    int effectiveMode = m_Mode;
    if (useAvoidPoint)
    {
        if (pathfind->GetAvoidRecordSource() == AVOID_SOURCE_AVOIDANCE ||
            pathfind->GetAvoidPointScale() < 1.0f)
        {
            effectiveMode = MOVE_MODE_ENGINE;
        }
    }

    double const brakingRange = scaledBrakingDistance + m_ArrivalRange;
    bool const withinBrakingRange = (double)distanceSq < brakingRange * brakingRange;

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
        // 0.1 as a float is a little more than MOVING_SPEED.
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

    double const bearing = BearingAngleToPoint(m_Object, goal);
    if (!(bearing < m_MaxThrustBearing))
    {
        m_Handle->Thrust.SetThrottle(0.0f, THROTTLE_MODE_ENGINE);
        m_Handle->Thrust.SetEngineActive(!m_KillEngineOffBearing);
        return IDEA_RESULT_RUNNING;
    }

    // Slower near an obstacle, or for a point inside the turn circle.
    float engineThrottle = m_Throttle;
    if (pathfind->GetAvoidRecordKind() != AVOID_RECORD_NONE)
    {
        float const avoidScale = pathfind->GetAvoidPointScale();
        if (avoidScale < engineThrottle)
            engineThrottle = avoidScale;
    }
    else
    {
        double const cost = EstimateTurnCircleApproachCost(
            m_Object, goal,
            m_MaxAngularSpeedXY, m_MaxSpeed);
        if (cost < (double)engineThrottle)
            engineThrottle = (float)cost;
    }

    if (!m_Handle->Thrust.SetThrottle(engineThrottle, THROTTLE_MODE_ENGINE))
        return IDEA_RESULT_FAILED;
    return IDEA_RESULT_RUNNING;
}

// Retail: 0x062d56b0
void CMoveIdea::Commit()
{
    Vector const zeroVector{ 0.0f, 0.0f, 0.0f };
    m_Handle->Thrust.SetNudgeDirection(zeroVector);

    if (m_Mode != MOVE_MODE_TRADELANE && m_StopStyle >= MOVE_STOP_THROTTLE_CUT && m_StopStyle <= MOVE_STOP_IDEA)
    {
        m_Handle->Thrust.SetThrottle(0.0f, THROTTLE_MODE_ENGINE);
        m_Handle->Thrust.SetThrottle(0.0f, THROTTLE_MODE_CRUISE);
    }

    m_Context->GetPathfind()->SetAvoidExcludeID(0);
    m_Context->GetPathfind()->SetCachedTargetPosition(0.0f, 0.0f, 0.0f);
}

// Retail: 0x062d5840
void CMoveIdea::SetPosition(Vector const& pos)
{
    m_TargetKind = MOVE_TARGET_POINT;
    m_Position = pos;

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

// Forward is negative z.
// Retail: 0x062d58f0
void CMoveIdea::SetDirectionFrom(Matrix const* src)
{

    m_TargetKind = MOVE_TARGET_DIRECTION;

    float const srcX = src->e[0][2];
    float const srcY = src->e[1][2];
    float const srcZ = src->e[2][2];
    m_Direction.x = -srcX;
    m_Direction.y = -srcY;
    m_Direction.z = -srcZ;

    NormalizeX87(m_Direction);
}

// The obstacle avoidance ignores the object. Null takes this back.
// Retail: 0x062d5760
void CMoveIdea::SetWatchObject(IObjRW const* object)
{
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

    IObjRW* const outer = WatchedObject(m_Watcher);
    m_Context->GetPathfind()->SetAvoidExcludeID((int)outer->GetID());
    IObjRW* const outerAgain = WatchedObject(m_Watcher);
    Vector const& pos = outerAgain->GetPosition();
    pathfind->SetCachedTargetPosition(pos.x, pos.y, pos.z);
}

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

void CMoveIdea::MoveToPoint(Vector const& pos)
{
    m_TargetKind = MOVE_TARGET_POINT;
    m_Position = pos;
    m_Context->GetPathfind()->CachedTargetPosition = m_Position;
}

void CMoveIdea::EnterCruiseMode()
{
    if (m_Mode == MOVE_MODE_TRADELANE)
    {
        Vector zeroDir{ 0.0f, 0.0f, 0.0f };
        m_Handle->Thrust.SetNudgeDirection(zeroDir);
    }
    m_Mode = MOVE_MODE_CRUISE;
}
