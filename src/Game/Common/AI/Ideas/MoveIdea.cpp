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
    double VelocityMagnitude(const Vector& v)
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
{
}

// Retail: 0x062d4f20
bool CMoveIdea::SetContext(IObjRW* object, SystemManager* sys, IBehaviorManager* manager)
{
    if (!CBaseIdea::SetContext(object, sys, manager))
        return false;

    const IObjInspect* const inspect = object;
    m_MaxAngularSpeedXY = inspect->GetAngularSpeedXY(0.0f, 1.0f);

    m_MaxSpeed = inspect->GetSpeed(1.0f, THRUST_EQUIP_ENGINE);

    return true;
}

// Retail: 0x062d4fa0
int CMoveIdea::Update(float /*deltaTime*/)
{
    if (m_Object == nullptr)
    {
        return IDEA_RESULT_NO_TARGET;
    }

    float distanceSq = BitCast<float>((unsigned int)UNLIMITED_DISTANCE_SQUARED_BITS);

    AITarget* const nav = &m_SysMgr->SelfTarget;

    // In the space of the world.
    const Transform& xform = m_SysMgr->SelfTarget.Iface->GetTransform();
    const Vector rotated = RotateVector(xform.rotation, m_Offset);

    const Vector& navCentre = nav->Position();
    Vector lead = rotated + navCentre;

    const IObjRW* const watched = WatchedObject(m_Watcher);

    if (m_TargetKind == MOVE_TARGET_OBJECT)
    {
        const double clearance = GetInterceptClearanceOfIface(nav, watched);
        distanceSq = (float)(clearance * clearance);
    }
    else if (m_TargetKind == MOVE_TARGET_POINT)
    {
        const double dx = (double)lead.x - m_Position.x;
        const double dy = (double)lead.y - m_Position.y;
        const double dz = (double)lead.z - m_Position.z;
        distanceSq = (float)((dz * dz + dy * dy) + dx * dx);
    }

    const float range = m_ArrivalRange;
    if (distanceSq < (double)range * range)
    {
        Commit();
        return IDEA_RESULT_DONE;
    }

    const PathfindManager* const pathfind = m_BehaviorMgr->GetPathfind();

    const bool useAvoidPoint = (pathfind->GetAvoid().Kind & AVOID_RECORD_POINT) != 0;

    Vector goal{ 0.0f, 0.0f, 0.0f };
    if (useAvoidPoint)
    {
        goal = pathfind->GetAvoid().TargetPoint;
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
        const double DIRECTION_DISTANCE = 10000.0;
        const float farZ = (float)((double)m_Direction.z * DIRECTION_DISTANCE);
        goal.x = (float)((double)m_Direction.x * DIRECTION_DISTANCE + lead.x);
        goal.y = (float)((double)m_Direction.y * DIRECTION_DISTANCE + lead.y);
        goal.z = (float)((double)farZ + lead.z);
    }

    // In metres, three times 300.
    if (m_Mode == MOVE_MODE_CRUISE && m_StopStyle != MOVE_STOP_FLY_THROUGH)
    {
        const double CRUISE_EXIT_DISTANCE = 3.0 * 300.0;
        if (CRUISE_EXIT_DISTANCE * CRUISE_EXIT_DISTANCE > (double)distanceSq)
        {
            m_Mode = MOVE_MODE_ENGINE;
        }
    }

    float brakingDistance = 0.0f;
    if (m_StopStyle == MOVE_STOP_THROTTLE_CUT)
    {
        const Vector velocity = m_SysMgr->SelfTarget.Iface->GetVelocity();
        const float magnitude = (float)VelocityMagnitude(velocity);
        brakingDistance = Behavior_GetCoastDistance(m_Object, magnitude);
    }

    const double scaledBrakingDistance = (double)brakingDistance * BRAKING_DISTANCE_SCALE;

    // The ship does not cruise around an obstacle.
    int effectiveMode = m_Mode;
    if (useAvoidPoint)
    {
        if (pathfind->GetAvoid().Source == AVOID_SOURCE_AVOIDANCE ||
            pathfind->GetAvoid().PointScale < 1.0f)
        {
            effectiveMode = MOVE_MODE_ENGINE;
        }
    }

    const double brakingRange = scaledBrakingDistance + m_ArrivalRange;
    const bool withinBrakingRange = (double)distanceSq < brakingRange * brakingRange;

    if (effectiveMode == MOVE_MODE_CRUISE)
        return UpdateCruiseMode(goal, withinBrakingRange);
    if (effectiveMode == MOVE_MODE_TRADELANE)
        return UpdateTradelaneMode(goal, lead, withinBrakingRange);
    if (effectiveMode == MOVE_MODE_ENGINE)
        return UpdateEngineMode(goal, pathfind, withinBrakingRange);
    return IDEA_RESULT_RUNNING;
}

int CMoveIdea::UpdateCruiseMode(const Vector& goal, bool withinBrakingRange)
{
    if (withinBrakingRange)
    {
        const Vector velocity = m_SysMgr->SelfTarget.Iface->GetVelocity();
        if (VelocityMagnitude(velocity) > MOVING_SPEED)
        {
            m_SysMgr->Thrust.EngageCruise(false);

            if (m_StopStyle == MOVE_STOP_THROTTLE_CUT)
                m_SysMgr->Thrust.SetThrottle(0.0f, THROTTLE_MODE_CRUISE);
            return IDEA_RESULT_RUNNING;
        }
    }

    const double bearing = BearingAngleToPoint(m_Object, goal);
    if (bearing < m_MaxThrustBearing)
        m_SysMgr->Thrust.SetThrottle(m_Throttle, THROTTLE_MODE_CRUISE);
    else
        m_SysMgr->Thrust.EngageCruise(false);
    return IDEA_RESULT_RUNNING;
}

int CMoveIdea::UpdateTradelaneMode(const Vector& goal, const Vector& lead, bool withinBrakingRange)
{
    if (withinBrakingRange)
    {
        const Vector velocity = m_SysMgr->SelfTarget.Iface->GetVelocity();
        if (VelocityMagnitude(velocity) > MOVING_SPEED)
        {
            const Vector zeroVector{ 0.0f, 0.0f, 0.0f };
            m_SysMgr->Thrust.SetNudgeDirection(zeroVector);
            return IDEA_RESULT_RUNNING;
        }
    }

    const Vector diff{ goal.x - lead.x, goal.y - lead.y, goal.z - lead.z };
    Vector dir;
    VecNormalize3(&diff, &dir);
    const Vector scaledDir{ dir.x * m_Throttle,
                            dir.y * m_Throttle,
                            dir.z * m_Throttle };
    m_SysMgr->Thrust.SetNudgeDirection(scaledDir);
    return IDEA_RESULT_RUNNING;
}

int CMoveIdea::UpdateEngineMode(const Vector& goal, const PathfindManager* pathfind, bool withinBrakingRange)
{
    if (withinBrakingRange)
    {
        const Vector velocity = m_SysMgr->SelfTarget.Iface->GetVelocity();
        // 0.1 as a float is a little more than MOVING_SPEED.
        if (VelocityMagnitude(velocity) > (double)(float)MOVING_SPEED)
        {
            if (m_StopStyle == MOVE_STOP_THROTTLE_CUT)
            {
                m_SysMgr->Thrust.SetThrottle(0.0f, THROTTLE_MODE_ENGINE);
                m_SysMgr->Thrust.SetEngineActive(true);
            }
            return IDEA_RESULT_RUNNING;
        }
    }

    const double bearing = BearingAngleToPoint(m_Object, goal);
    if (bearing >= m_MaxThrustBearing)
    {
        m_SysMgr->Thrust.SetThrottle(0.0f, THROTTLE_MODE_ENGINE);
        m_SysMgr->Thrust.SetEngineActive(!m_KillEngineOffBearing);
        return IDEA_RESULT_RUNNING;
    }

    // Slower near an obstacle, or for a point inside the turn circle.
    float engineThrottle = m_Throttle;
    if (pathfind->GetAvoid().Kind != AVOID_RECORD_NONE)
    {
        const float avoidScale = pathfind->GetAvoid().PointScale;
        if (avoidScale < engineThrottle)
            engineThrottle = avoidScale;
    }
    else
    {
        const double cost = EstimateTurnCircleApproachCost(
            m_Object, goal,
            m_MaxAngularSpeedXY, m_MaxSpeed);
        if (cost < (double)engineThrottle)
            engineThrottle = (float)cost;
    }

    if (!m_SysMgr->Thrust.SetThrottle(engineThrottle, THROTTLE_MODE_ENGINE))
        return IDEA_RESULT_FAILED;
    return IDEA_RESULT_RUNNING;
}

// Retail: 0x062d56b0
void CMoveIdea::Commit()
{
    const Vector zeroVector{ 0.0f, 0.0f, 0.0f };
    m_SysMgr->Thrust.SetNudgeDirection(zeroVector);

    if (m_Mode != MOVE_MODE_TRADELANE && m_StopStyle == MOVE_STOP_THROTTLE_CUT)
    {
        m_SysMgr->Thrust.SetThrottle(0.0f, THROTTLE_MODE_ENGINE);
        m_SysMgr->Thrust.SetThrottle(0.0f, THROTTLE_MODE_CRUISE);
    }

    m_BehaviorMgr->GetPathfind()->SetAvoidExcludeID(0);
    m_BehaviorMgr->GetPathfind()->CachedTargetPosition = Vector{ 0.0f, 0.0f, 0.0f };
}

// Retail: 0x062d5840
void CMoveIdea::SetPosition(const Vector& pos)
{
    m_TargetKind = MOVE_TARGET_POINT;
    m_Position = pos;

    m_BehaviorMgr->GetPathfind()->CachedTargetPosition = m_Position;
}

// Retail: 0x062d5890
void CMoveIdea::SetDirection(const Vector& dir)
{
    m_TargetKind = MOVE_TARGET_DIRECTION;
    m_Direction = dir;
    NormalizeX87(m_Direction);
}

// Forward is negative z.
// Retail: 0x062d58f0
void CMoveIdea::SetDirectionFrom(const Matrix* src)
{

    m_TargetKind = MOVE_TARGET_DIRECTION;

    const float srcX = src->e[0][2];
    const float srcY = src->e[1][2];
    const float srcZ = src->e[2][2];
    m_Direction.x = -srcX;
    m_Direction.y = -srcY;
    m_Direction.z = -srcZ;

    NormalizeX87(m_Direction);
}

// The obstacle avoidance ignores the object. Null takes this back.
// Retail: 0x062d5760
void CMoveIdea::SetWatchObject(const IObjRW* object)
{
    PathfindManager* const pathfind = m_BehaviorMgr->GetPathfind();

    if (object == nullptr)
    {
        m_TargetKind = MOVE_TARGET_NONE;
        m_Watcher.Set(nullptr);
        pathfind->SetAvoidExcludeID(0);
        pathfind->CachedTargetPosition = Vector{ 0.0f, 0.0f, 0.0f };
        return;
    }

    m_TargetKind = MOVE_TARGET_OBJECT;
    m_Watcher.Set(object);

    pathfind->SetAvoidExcludeID((int)object->GetID());
    pathfind->CachedTargetPosition = object->GetPosition();
}

// Retail: 0x062d5980
void CMoveIdea::SetMode(int newMode)
{
    const int old = m_Mode;
    if (old != newMode)
    {
        ThrustManager* const thrust = &m_SysMgr->Thrust;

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
            const Vector zeroVector{ 0.0f, 0.0f, 0.0f };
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
        const int valueBits = BitCast<int>(value);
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

void CMoveIdea::EnterCruiseMode()
{
    if (m_Mode == MOVE_MODE_TRADELANE)
    {
        Vector zeroDir{ 0.0f, 0.0f, 0.0f };
        m_SysMgr->Thrust.SetNudgeDirection(zeroDir);
    }
    m_Mode = MOVE_MODE_CRUISE;
}
