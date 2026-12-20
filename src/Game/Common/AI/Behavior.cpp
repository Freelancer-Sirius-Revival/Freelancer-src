// CBehavior, the base class of the AI behaviors, and the Behavior_* helpers that ask the owner's
// thrust model about speed, throttle, turning and coasting.
//
// The class is declared in Behavior.h.
//
// Retail: Common.dll, class Behavior.

#include "Behavior.h"
#include "Common/AISteer.h"
#include "Common/SystemManager.h"
#include "Common/CmnMisc.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "X86Math/X86Math.h"
#include "Common/PathfindManager.h"

#include <cmath>
#include <cstdint>
#include <cstring>

// Constants local to this file.
namespace
{
    // A speed below this counts as zero before it is passed on.
    constexpr double MIN_NONZERO_SPEED = 0.001;
    // A time step below this counts as zero.
    constexpr double MIN_DELTA_TIME = 0.001;
    // Behavior_GetCoastDistance answers 0 below this speed.
    constexpr float MIN_COAST_SPEED = 0.001f;
    // A time long enough for the ship to come to rest: the distance is the whole coast.
    constexpr float COAST_TIME = 1000.0f;
    // Behavior_GetAccelerationDistance accelerates to this far below the full-throttle speed.
    constexpr double ACCELERATION_SPEED_MARGIN = 1.0;
} // namespace

// IObjInspect::GetProjectedThrottle, or 0.0f for a null object. See Behavior.h.
// Retail: 0x062e5b70
float Behavior_GetProjectedThrottle(IObjInspect const* obj, float value, ThrustEquipType type)
{
    if (obj == nullptr)
        return 0.0f;

    return obj->GetProjectedThrottle(value, type);
}

// Retail: 0x062d21c0
void CBehavior::ReleaseDirectiveTarget()
{
    m_StateFlags = (unsigned char)((m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) | BEHAVIOR_FLAG_DISENGAGE_REQUESTED);
}

// Same shape as Behavior_GetProjectedThrottle, for GetSpeed.
// Retail: 0x062e5af0
float Behavior_GetSpeed(IObjInspect const* obj, float value, ThrustEquipType type)
{
    if (obj == nullptr)
        return 0.0f;

    return obj->GetSpeed(value, type);
}

// Retail: 0x062e5950
float Behavior_GetAngularDistanceTravelled(IObjInspect const* obj, float from, float to, float dt,
                                           float maxSpeed)
{
    if (obj == nullptr)
        return 0.0f;
    // Written as `< || ==` so NaN goes on to the call.
    if (maxSpeed < 0.0f || maxSpeed == 0.0f)
        return 0.0f;
    if ((double)dt < MIN_DELTA_TIME)
        dt = 0.0f;
    return obj->GetAngularDistanceTravelled(from, to, dt, maxSpeed);
}

// iface must not be null.
// Retail: 0x062e6010
float Behavior_GetObjectExtent(IObjInspect const* iface)
{
    float radius = 1.0f;
    Vector center{ 0.0f, 0.0f, 0.0f };
    iface->GetPhysicalRadius(radius, center);

    float atmosphereRange = 0.0f;
    iface->GetAtmosphereRange(atmosphereRange);

    return (atmosphereRange > radius) ? atmosphereRange : radius;
}

// See Behavior.h.
// Retail: 0x062e5850
float Behavior_GetTimeToAccelerate(IObjInspect const* obj, float throttle, float fromSpeed, float toSpeed,
                                   ThrustEquipType type)
{
    if (obj == nullptr)
        return 0.0f;

    // Only a strict less-than clamps (NaN is kept).
    if (fromSpeed < 0.0f)
        fromSpeed = 0.0f;
    if (toSpeed < 0.0f)
        toSpeed = 0.0f;

    // No call when both are exactly 0.0f.
    if (fromSpeed == 0.0f && throttle == 0.0f)
        return 0.0f;

    // Compared in double.
    if ((double)fromSpeed < MIN_NONZERO_SPEED)
        fromSpeed = 0.0f;

    return obj->GetTimeToAccelerate(throttle, fromSpeed, toSpeed, type);
}

// See Behavior.h.
// Retail: 0x062e58f0
float Behavior_GetDistanceTravelled(IObjInspect const* obj, float throttle, float fromSpeed, float time,
                                    ThrustEquipType type)
{
    if (obj == nullptr)
        return 0.0f;

    // No call when time is strictly negative (NaN continues).
    if (time < 0.0f)
        return 0.0f;

    // Compared in double.
    if ((double)fromSpeed < MIN_NONZERO_SPEED)
        fromSpeed = 0.0f;

    return obj->GetDistanceTravelled(throttle, fromSpeed, time, type);
}

// Behavior_GetSpeed, Behavior_GetTimeToAccelerate and Behavior_GetDistanceTravelled combined
// for known arguments.
// Retail: 0x062e59b0
float Behavior_GetAccelerationDistance(IObjInspect const* obj, float fromSpeed, int thrustType)
{
    if (obj == nullptr)
        return 0.0f;

    ThrustEquipType const type = (ThrustEquipType)thrustType;

    double targetSpeedExact = (double)obj->GetSpeed(1.0f, type) - ACCELERATION_SPEED_MARGIN;
    if (targetSpeedExact < 0.0)
        targetSpeedExact = 0.0;
    if (targetSpeedExact < fromSpeed)
        return 0.0f;

    if ((double)fromSpeed < MIN_NONZERO_SPEED)
        fromSpeed = 0.0f;

    // Behavior_GetTimeToAccelerate's clamps on its arguments.
    float initialSpeed = fromSpeed;
    float targetSpeed = (float)targetSpeedExact;
    if (initialSpeed < 0.0f)
        initialSpeed = 0.0f;
    if (targetSpeedExact < 0.0)
        targetSpeed = 0.0f;
    if ((double)initialSpeed < MIN_NONZERO_SPEED)
        initialSpeed = 0.0f;

    float const accelerationTime = obj->GetTimeToAccelerate(1.0f, initialSpeed, targetSpeed, type);
    return obj->GetDistanceTravelled(1.0f, fromSpeed, accelerationTime, type);
}

// See Behavior.h.
// Retail: 0x062e5ab0
float Behavior_GetCoastDistance(IObjInspect const* obj, float speed)
{
    if (obj == nullptr)
        return 0.0f;
    if (speed < MIN_COAST_SPEED)
        return 0.0f;

    // Throttle 0, engine thrust.
    return Behavior_GetDistanceTravelled(obj, 0.0f, speed, COAST_TIME, THRUST_EQUIP_ENGINE);
}

// See Behavior.h.
// Retail: 0x062e5bc0
float Behavior_GetInitialSpeedToCoastDistance(IObjInspect const* obj, float value)
{
    if (obj == nullptr)
        return 0.0f;
    if (value == 0.0f)
        return 0.0f;

    return obj->GetInitialSpeedToCoastDistance(value, true);
}

// See Behavior.h.
// Retail: 0x062e5b20
float Behavior_GetAngularSpeedXY(IObjInspect const* obj, float speed, float maxSpeed)
{
    if (obj == nullptr)
        return 0.0f;
    return obj->GetAngularSpeedXY(speed, maxSpeed);
}

// IObjInspect::GetAngularSpeedZ, or 0.0f for a null object.
// Retail: 0x062e5b50
float Behavior_GetAngularSpeedZ(IObjInspect const* obj, float speed)
{
    if (obj == nullptr)
        return 0.0f;
    return obj->GetAngularSpeedZ(speed);
}

// IObjInspect::GetProjectedAxisThrottleXY, or 0.0f for a null object.
// Retail: 0x062e5ba0
float Behavior_GetProjectedAxisThrottleXY(IObjInspect const* obj, float value)
{
    if (obj == nullptr)
        return 0.0f;
    return obj->GetProjectedAxisThrottleXY(value);
}

// The node's transform. GetTransform and the orientation getter share one body,
// so the pointer this hands back is equally the object's orientation Matrix
// (IObjInspectImpl.h).
// Retail: 0x062e61f0
Transform const* Behavior_GetTransform(IObjInspect const* node)
{
    return &node->GetTransform();
}

// ============================================================================
// CBehavior -- the base class's own members.
// ============================================================================

// Retail: 0x062d2020
CBehavior::CBehavior(int typeID)
    : m_BehaviorMgr(nullptr)
    , m_StateFlags(0)
{
    m_TypeID = typeID;
    m_OwnerID = 0;
    m_OwnerContext = nullptr;
    m_SysMgr = nullptr;
    m_ObjectDB = nullptr;
    m_DeltaTime = 0.0f;
    m_Disabled = 0;
    m_StateFlags = (unsigned char)(m_StateFlags & ~(BEHAVIOR_FLAG_DISENGAGE_REQUESTED | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED));
    m_Readiness = BEHAVIOR_READINESS_NOT_READY;
    m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
}

// Retail: 0x0629afd0
void CBehavior::SetObjectDB(IObjDB* objectDB)
{
    m_ObjectDB = objectDB;
}

// Shared by all 21 behaviors; no subclass overrides it.
// Retail: 0x062c2f50
void CBehavior::CancelNotify()
{
    m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
}

// Retail: 0x062d20d0
void CBehavior::OnEngage()
{
    m_Readiness = BEHAVIOR_READINESS_WEIGHTED;
    m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
    m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DISENGAGE_REQUESTED);
    m_DeltaTime = 0.0f;
}

// m_BehaviorMgr must not be null.
// Retail: 0x062d20f0
void CBehavior::OnDisengage()
{
    PathfindManager* const pathfind = m_BehaviorMgr->GetPathfind();
    if (pathfind != nullptr)
        pathfind->SetAvoidExcludeID(0);
    m_Disabled = 0;
}

// Retail: 0x062d2090
bool CBehavior::BindContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    if (owner == nullptr || sys == nullptr)
        return false;
    m_OwnerContext = owner;
    unsigned int const id = m_OwnerContext->GetID();
    m_SysMgr = sys;
    m_OwnerID = id;
    m_BehaviorMgr = manager;
    return true;
}

// Retail: 0x06263a70
int CBehavior::GetStatus()
{
    return m_UpdateResult;
}

// Forwards to PathfindManager::SetAvoidanceAllowed.
// Retail: 0x062d21d0
void CBehavior::SetAvoidanceAllowed(int value, int mask)
{
    m_BehaviorMgr->GetPathfind()->SetAvoidanceAllowed(value, (unsigned int)mask);
}

// ----------------------------------------------------------------------------
// Asks the object m_SysMgr->Watcher watches whether cruise is active; does nothing while
// cruising outside a trade lane. Otherwise switches the ThrustManager's thrusters on or off
// and, when on, sets throttle 1.0f with THROTTLE_MODE_CRUISE in a trade lane and
// THROTTLE_MODE_ENGINE otherwise.
//
// m_SysMgr must not be null. A null watched object is called through.
//
// The thrusters are the afterburner.
// Retail: 0x062d2110
void CBehavior::SetAfterburner(bool on)
{
    CWatchable* const head = const_cast<CWatchable*>(m_SysMgr->Watcher.Target());
    bool cruise = false;
    bool tradeLane = false;
    (void)ObjRwFromWatchable(head)->IsCruiseActive(cruise, tradeLane);

    if (cruise && !tradeLane)
        return;

    ThrustManager* const thrust = &m_SysMgr->Thrust;

    if (!on)
    {
        thrust->SetThrustersActive(false);
        return;
    }

    thrust->SetThrustersActive(true);

    thrust->SetThrottle(1.0f, tradeLane ? THROTTLE_MODE_CRUISE : THROTTLE_MODE_ENGINE);
}

// ----------------------------------------------------------------------------
// Forwards to the ThrustManager of m_SysMgr.
// Retail: 0x062d21b0
void CBehavior::SlideStrafeBurst(StrafeDir dir)
{
    m_SysMgr->Thrust.SetStrafeDir(dir);
}
