// The base class of the AI behaviors, and functions that ask a ship how fast it flies, turns and
// stops.
//
// Declared in Behavior.h.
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
#include "AISteerInternal.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

// Constants local to this file.
namespace
{
    // In m/s. A lower speed counts as 0.
    constexpr double MIN_NONZERO_SPEED = 0.001;
    // In seconds. A shorter time counts as 0.
    constexpr double MIN_DELTA_TIME = 0.001;
    // In m/s.
    constexpr float MIN_COAST_SPEED = 0.001f;
    // In m/s below the top speed.
    constexpr double ACCELERATION_SPEED_MARGIN = 1.0;
} // namespace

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
    m_DirectiveAccepted = false;
    m_DisengageRequested = true;
}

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
    if (maxSpeed < 0.0f || maxSpeed == 0.0f)
        return 0.0f;
    if ((double)dt < MIN_DELTA_TIME)
        dt = 0.0f;
    return obj->GetAngularDistanceTravelled(from, to, dt, maxSpeed);
}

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

// Retail: 0x062e5850
float Behavior_GetTimeToAccelerate(IObjInspect const* obj, float throttle, float fromSpeed, float toSpeed,
                                   ThrustEquipType type)
{
    if (obj == nullptr)
        return 0.0f;

    if (fromSpeed < 0.0f)
        fromSpeed = 0.0f;
    if (toSpeed < 0.0f)
        toSpeed = 0.0f;

    if (fromSpeed == 0.0f && throttle == 0.0f)
        return 0.0f;

    if ((double)fromSpeed < MIN_NONZERO_SPEED)
        fromSpeed = 0.0f;

    return obj->GetTimeToAccelerate(throttle, fromSpeed, toSpeed, type);
}

// Retail: 0x062e58f0
float Behavior_GetDistanceTravelled(IObjInspect const* obj, float throttle, float fromSpeed, float time,
                                    ThrustEquipType type)
{
    if (obj == nullptr)
        return 0.0f;

    if (time < 0.0f)
        return 0.0f;

    if ((double)fromSpeed < MIN_NONZERO_SPEED)
        fromSpeed = 0.0f;

    return obj->GetDistanceTravelled(throttle, fromSpeed, time, type);
}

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

// Retail: 0x062e5ab0
float Behavior_GetCoastDistance(IObjInspect const* obj, float speed)
{
    if (obj == nullptr)
        return 0.0f;
    if (speed < MIN_COAST_SPEED)
        return 0.0f;

    return Behavior_GetDistanceTravelled(obj, 0.0f, speed, COAST_TIME, THRUST_EQUIP_ENGINE);
}

// Retail: 0x062e5bc0
float Behavior_GetInitialSpeedToCoastDistance(IObjInspect const* obj, float value)
{
    if (obj == nullptr)
        return 0.0f;
    if (value == 0.0f)
        return 0.0f;

    return obj->GetInitialSpeedToCoastDistance(value, true);
}

// Retail: 0x062e5b20
float Behavior_GetAngularSpeedXY(IObjInspect const* obj, float speed, float maxSpeed)
{
    if (obj == nullptr)
        return 0.0f;
    return obj->GetAngularSpeedXY(speed, maxSpeed);
}

// Retail: 0x062e5b50
float Behavior_GetAngularSpeedZ(IObjInspect const* obj, float speed)
{
    if (obj == nullptr)
        return 0.0f;
    return obj->GetAngularSpeedZ(speed);
}

// Retail: 0x062e5ba0
float Behavior_GetProjectedAxisThrottleXY(IObjInspect const* obj, float value)
{
    if (obj == nullptr)
        return 0.0f;
    return obj->GetProjectedAxisThrottleXY(value);
}

// Retail: 0x062e61f0
Transform const* Behavior_GetTransform(IObjInspect const* node)
{
    return &node->GetTransform();
}

// Retail: 0x062d2020
CBehavior::CBehavior()
    : m_BehaviorMgr(nullptr)
{
    m_OwnerContext = nullptr;
    m_SysMgr = nullptr;
    m_ObjectDB = nullptr;
    m_DeltaTime = 0.0f;
    m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
}

// Retail: 0x0629afd0
void CBehavior::SetObjectDB(IObjDB* objectDB)
{
    m_ObjectDB = objectDB;
}

// Retail: 0x062c2f50
void CBehavior::CancelNotify()
{
    m_DirectiveAccepted = false;
}

// Retail: 0x062d20d0
void CBehavior::OnEngage()
{
    m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
    m_DisengageRequested = false;
    m_DeltaTime = 0.0f;
}

// Retail: 0x062d20f0
void CBehavior::OnDisengage()
{
    PathfindManager* const pathfind = m_BehaviorMgr->GetPathfind();
    if (pathfind != nullptr)
        pathfind->SetAvoidExcludeID(NO_OBJECT_ID);
}

// Retail: 0x062d2090
bool CBehavior::BindContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    if (owner == nullptr || sys == nullptr)
        return false;
    m_OwnerContext = owner;
    m_SysMgr = sys;
    m_BehaviorMgr = manager;
    return true;
}

// Retail: 0x06263a70
BehaviorUpdateResult CBehavior::GetStatus() const
{
    return m_UpdateResult;
}

// Retail: 0x062d21d0
void CBehavior::SetAvoidanceAllowed(bool allowed)
{
    m_BehaviorMgr->GetPathfind()->SetAvoidanceAllowed(allowed);
}

Vector CBehavior::SteeringInputToAxes(Vector const& input) const
{
    Vector axes{ -input.y, -input.x, input.z };
    double const sensitivity = m_BehaviorMgr->GetTurnSensitivityFactor();
    if (sensitivity > 0.0)
    {
        double const inverse = 1.0 / sensitivity;
        axes.x = (float)(inverse * axes.x);
        axes.y = (float)(inverse * axes.y);
    }
    axes.x = std::clamp(axes.x, -1.0f, 1.0f);
    axes.y = std::clamp(axes.y, -1.0f, 1.0f);
    return axes;
}

void CBehavior::LeaveTradeLane()
{
    CShip* const ship = ObjectCast<CShip>(const_cast<CObject*>(m_OwnerContext->Cobject()), CObject::CLASS_SHIP);
    if (ship != nullptr)
        ship->RequestExitTradelane();
}

// Does nothing in cruise, except in a trade lane.
// Retail: 0x062d2110
void CBehavior::SetAfterburner(bool on)
{
    CWatchable const* const head = const_cast<CWatchable*>(m_SysMgr->Watcher.Target());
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

// Retail: 0x062d21b0
void CBehavior::SlideStrafeBurst(StrafeDir dir)
{
    m_SysMgr->Thrust.SetStrafeDir(dir);
}
