// CShip: forces, speeds, and estimates of how long a ship accelerates and how far it flies.
//
// Retail: Common.dll, Common\CShip.cpp.

#include "Common/Object.h"
#include "Common/IObjInspectImpl.h"
#include "Common/PhySys.h"
#include "Common/DecompExtended.h"
#include "ObjectInternal.h"

#include <algorithm>
#include <cmath>

// Settings of this file.
namespace
{
    bool s_CruiseCompensatesZoneDrag = true;

    const DecompExtended::Key SHIP_MOTION_KEYS[] = {
        DecompExtended::Bool("Cruise", "compensates_zone_drag", &s_CruiseCompensatesZoneDrag, true,
                           DecompExtended::SIDE_MUST_MATCH,
                           "Cruise speed is the same in every zone, because the cruise force "
                           "grows with drag_modifier of the zone. false: cruise is slower in "
                           "zones with more drag."),
    };

    DecompExtended::Registration s_ShipMotionKeysRegistration(SHIP_MOTION_KEYS);
} // namespace

namespace
{
    // For CSteering::GetAxisSteeringTorque.
    constexpr unsigned PITCH_AXIS = 0;
    constexpr unsigned YAW_AXIS = 1;
    constexpr unsigned ROLL_AXIS = 2;

    // Limits of the motion estimates. A target speed is at most TERMINAL_SPEED_CAP of the terminal
    // speed, and MIN_TARGET_SPEED if that is not positive.
    constexpr float TERMINAL_SPEED_CAP = 0.99f;
    constexpr double MIN_TARGET_SPEED = 0.01;
    constexpr float MAX_ESTIMATE_SECONDS = 1000.0f;
    constexpr float MIN_ESTIMATE_DRAG = 0.01f;
    constexpr double MIN_ESTIMATE_MASS = 0.01;
    constexpr float MIN_TERMINAL_SPEED_DRAG = 0.001f;
    constexpr float MIN_PROJECTION_DIVISOR = 0.01f;
} // namespace

// Retail: 0x062b4540
void CShip::CollectForceComponents(float throttleVal, ThrustEquipType thrustType,
                                     float& outThrust, float& outLinearDrag) const
{
    const Archetype::CShipArchetype* const shipArch = Shiparch();
    outThrust = 0.0f;
    outLinearDrag = 0.0f;

    const CEEngine* const engine = GetEngine();
    if (thrustType == THRUST_EQUIP_ENGINE || thrustType == THRUST_EQUIP_THRUSTER)
    {
        if (engine != nullptr)
        {
            outThrust = engine->GetThrust(throttleVal);
            outLinearDrag = engine->GetLinearDrag();
        }
    }
    else if (thrustType == THRUST_EQUIP_CRUISE)
    {
        if (engine != nullptr)
        {
            outThrust = engine->GetCruiseThrust(throttleVal);
            outLinearDrag = (float)engine->GetCruiseDrag();
        }
    }
    else if (thrustType == THRUST_EQUIP_TRADELANE)
    {
        outThrust = throttleVal * shipArch->NudgeForce;
        if (engine != nullptr)
            outLinearDrag = engine->GetLinearDrag();
    }

    if (thrustType == THRUST_EQUIP_THRUSTER)
    {
        EquipTraverser trav(EQUIP_TYPE_THRUSTER);
        while (const CEThruster* const thruster = CEThruster::Cast(GetEquipManager().Traverse(trav)))
            outThrust += thruster->GetThrust();
    }

    outLinearDrag = (float)((double)shipArch->LinearDrag + outLinearDrag);
    // The physics uses the full drag of the zone too, whatever the immersion is.
    if (GetCurrentZone() != nullptr)
        outLinearDrag = (float)((double)(GetCurrentZone()->GetDragModifier()) * outLinearDrag);
}

// Retail: 0x062b4700
void CShip::CollectAngularForceComponents(unsigned axis, float throttleVal,
                                             float& outTorque, float& outAngularDrag) const
{
    outTorque = m_Steering.GetAxisSteeringTorque(axis, throttleVal);
    const Archetype::CShipArchetype* const shipArch = Shiparch();
    if (axis == PITCH_AXIS)
        outAngularDrag = m_AngularDragFactor * shipArch->AngularDragX;
    else if (axis == YAW_AXIS)
        outAngularDrag = m_AngularDragFactor * shipArch->AngularDragY;
    else if (axis == ROLL_AXIS)
        outAngularDrag = m_AngularDragFactor * shipArch->AngularDragZ;
}

// With the full drag of the zone, whatever the immersion is.
// Retail: 0x062b3730
double CShip::GetLinearDrag() const
{
    const Archetype::CShipArchetype* const shipArch = Shiparch();
    float totalDrag = shipArch->LinearDrag;

    const CEEngine* const engine = GetEngine();
    if (engine != nullptr && engine->IsActive())
    {
        if (engine->IsCruiseEngaged())
            totalDrag = (float)((double)(engine->GetCruiseDrag()) + totalDrag);
        else
            totalDrag = (float)((double)(engine->GetLinearDrag()) + totalDrag);
    }

    if (s_CruiseCompensatesZoneDrag && GetCurrentZone() != nullptr)
        return (double)GetCurrentZone()->GetDragModifier() * totalDrag;

    return totalDrag;
}

// Retail: 0x062b37b0
Vector CShip::GetAngularDrag() const
{
    Vector outDrag;
    const Archetype::CShipArchetype* const shipArch = Shiparch();
    outDrag.x = m_AngularDragFactor * shipArch->AngularDragX;
    outDrag.y = m_AngularDragFactor * shipArch->AngularDragY;
    outDrag.z = m_AngularDragFactor * shipArch->AngularDragZ;
    return outDrag;
}

// Under constant force and linear drag.
// Retail: 0x062b42f0
float CShip::GetTimeToAccelerate(float forceOverMass, float mass, float drag,
                                    float fromSpeed, float toSpeed) const
{
    if ((double)fromSpeed * toSpeed < 0.0)
        return 0.0f;
    if (fromSpeed < 0.0f)
        return 0.0f;
    if (toSpeed < 0.0f)
        return 0.0f;

    const float force = forceOverMass * mass;

    if (drag == 0.0f)
        return (float)(((double)toSpeed - fromSpeed) * ((double)mass / force));

    const double terminal = (double)force / drag;
    const float terminalF = (float)terminal;
    if (terminal > 0.0)
    {
        const double cap = (double)terminalF * TERMINAL_SPEED_CAP;
        if (toSpeed > cap)
            toSpeed = (float)cap;
    }
    else if (terminalF <= 0.0f)
    {
        if (toSpeed < MIN_TARGET_SPEED)
            toSpeed = (float)MIN_TARGET_SPEED;
    }

    const double gap = (double)fromSpeed - terminalF;
    if (gap == 0.0)
        return 0.0f;
    const float gapF = (float)gap;

    const double ratio = ((double)toSpeed - terminalF) / gapF;
    // Also true for NaN, from a ship without a physics body.
    if (!(ratio > 0.0))
        return 0.0f;
    return (float)(-(std::log(ratio) * mass / drag));
}

// Retail: 0x062b37f0
float CShip::GetTimeToAccelerate(float throttle, float fromSpeed, float toSpeed,
                                    ThrustEquipType thrustType) const
{
    if (fromSpeed < 0.0f)
        fromSpeed = 0.0f;
    if (toSpeed < 0.0f)
        toSpeed = 0.0f;
    throttle = std::clamp(throttle, -1.0f, 1.0f);

    if (fromSpeed == 0.0f && throttle == 0.0f)
        return 0.0f;

    const float mass = GetMass();
    if (mass <= MIN_ESTIMATE_MASS)
        return 0.0f;

    float force = 0.0f;
    float drag = 0.0f;
    CollectForceComponents(throttle, thrustType, force, drag);
    return GetTimeToAccelerate(force / mass, mass, drag, fromSpeed, toSpeed);
}

// The yaw drag counts for both axes.
// Retail: 0x062b3ce0
float CShip::GetTimeToAccelerateAngularly(float pitchThrottle, float yawThrottle,
                                              float fromAngVel, float toAngVel) const
{
    const Vector inertia = GetMomentOfInertia();
    const Archetype::CShipArchetype* const shipArch = Shiparch();

    const float pitchAccel = m_Steering.GetAxisSteeringTorque(PITCH_AXIS, pitchThrottle) / inertia.x;
    const float yawAccel = m_Steering.GetAxisSteeringTorque(YAW_AXIS, yawThrottle) / inertia.y;
    const float drag = m_AngularDragFactor * shipArch->AngularDragY;

    const float combinedInertia = (float)(
        std::sqrt((double)inertia.y * inertia.y + (double)inertia.x * inertia.x));
    const float combinedAccel = (float)(
        std::sqrt((double)yawAccel * yawAccel + (double)pitchAccel * pitchAccel));
    return GetTimeToAccelerate(combinedAccel, combinedInertia, drag, fromAngVel, toAngVel);
}

// Retail: 0x062b3db0
float CShip::GetTimeToAccelerateAngularly(float throttle, float fromAngVel, float toAngVel) const
{
    const Vector inertia = GetMomentOfInertia();
    const Archetype::CShipArchetype* const shipArch = Shiparch();
    const float rollAccel = m_Steering.GetAxisSteeringTorque(ROLL_AXIS, throttle) / inertia.z;
    const float drag = m_AngularDragFactor * shipArch->AngularDragZ;
    return GetTimeToAccelerate(rollAccel, inertia.z, drag, fromAngVel, toAngVel);
}

// At most MAX_ESTIMATE_SECONDS.
// Retail: 0x062b3900
float CShip::GetDistanceTravelled(float throttle, float fromSpeed, float time,
                                    ThrustEquipType thrustType) const
{
    if (time < 0.0f)
        return 0.0f;
    if (fromSpeed < 0.0f)
        fromSpeed = 0.0f;
    throttle = std::clamp(throttle, -1.0f, 1.0f);

    const float mass = GetMass();
    if (mass <= MIN_ESTIMATE_MASS)
        return 0.0f;

    float force = 0.0f;
    float drag = 0.0f;
    CollectForceComponents(throttle, thrustType, force, drag);

    const float accel = force / mass;
    if (drag < MIN_ESTIMATE_DRAG)
        return 0.0f;
    const double t = (time > MAX_ESTIMATE_SECONDS) ? (double)MAX_ESTIMATE_SECONDS : (double)time;

    const double terminal = (double)mass / drag * accel;
    const double decay = std::exp(-1.0 / mass * t * drag);
    return (float)(((1.0 - decay) * ((fromSpeed - terminal) * mass)) / drag + terminal * t);
}

// Retail: 0x062b3aa0
float CShip::GetInitialSpeedToCoastDistance(float distance, bool stop) const
{
    if (distance <= 0.0f)
        return 0.0f;

    const float mass = GetMass();
    if (mass <= MIN_ESTIMATE_MASS)
        return 0.0f;

    float force = 0.0f;
    float drag = 0.0f;
    CollectForceComponents(0.0f, stop ? THRUST_EQUIP_ENGINE : THRUST_EQUIP_NORMAL, force, drag);

    if (drag < MIN_ESTIMATE_DRAG)
        return 0.0f;
    return (float)((double)drag / mass * distance);
}

// Retail: 0x062b3c30
float CShip::GetSpeed(float throttleVal, ThrustEquipType thrustType) const
{
    throttleVal = std::clamp(throttleVal, -1.0f, 1.0f);

    if (GetMass() <= MIN_ESTIMATE_MASS)
        return 0.0f;

    float force = 0.0f;
    float drag = 0.0f;
    CollectForceComponents(throttleVal, thrustType, force, drag);
    if (drag <= MIN_TERMINAL_SPEED_DRAG)
        return 0.0f;
    return force / drag;
}

// Can be below -1 but not above 1.
// Retail: 0x062b3b70
float CShip::GetProjectedThrottle(float speed, ThrustEquipType thrustType) const
{
    float direction = 1.0f;
    if (speed <= 0.0f)
        direction = -1.0f;
    float force = 0.0f;
    float drag = 0.0f;
    CollectForceComponents(direction, thrustType, force, drag);

    if (drag < 0.0f)
        return 0.0f;
    if (std::fabs((double)force) <= (double)MIN_PROJECTION_DIVISOR)
        return 0.0f;
    const double result = std::fabs((double)speed) * drag / force;
    if (result <= 1.0)
        return (float)result;
    return 1.0f;
}

// Retail: 0x062b40e0
float CShip::GetProjectedAxisThrottleXY(float speed) const
{
    const Vector inertia = GetMomentOfInertia();
    const Archetype::CShipArchetype* const shipArch = Shiparch();
    const float pitchAccel = m_Steering.GetAxisSteeringTorque(PITCH_AXIS, 1.0f) / inertia.x;
    const double yawAccel = (double)(m_Steering.GetAxisSteeringTorque(YAW_AXIS, 1.0f)) / inertia.y;
    const float drag = m_AngularDragFactor * shipArch->AngularDragY;
    const double combined = std::sqrt(yawAccel * yawAccel + (double)pitchAccel * pitchAccel);
    // Also true for NaN, from a ship without a physics body.
    if (!(std::fabs(combined) > (double)MIN_PROJECTION_DIVISOR))
        return 0.0f;
    return (float)((double)drag * speed / (combined * inertia.y));
}

// Retail: 0x062b41b0
float CShip::GetProjectedAxisThrottleZ(float speed) const
{
    const Vector inertia = GetMomentOfInertia();
    const Archetype::CShipArchetype* const shipArch = Shiparch();
    const double rollAccel = (double)(m_Steering.GetAxisSteeringTorque(ROLL_AXIS, 1.0f)) / inertia.z;
    const float drag = m_AngularDragFactor * shipArch->AngularDragZ;
    // Also true for NaN, from a ship without a physics body.
    if (!(std::fabs(rollAccel) > (double)MIN_PROJECTION_DIVISOR))
        return 0.0f;
    return (float)((double)drag * speed / ((double)inertia.z * rollAccel));
}

// Retail: 0x062b4250
float CShip::GetAngularSpeedXY(float pitchThrottle, float yawThrottle) const
{
    const Archetype::CShipArchetype* const shipArch = Shiparch();
    const float pitchSpeed = (float)((double)(m_Steering.GetAxisSteeringTorque(PITCH_AXIS, pitchThrottle)) /
                                                ((double)m_AngularDragFactor * shipArch->AngularDragX));
    const double yawSpeed = (double)(m_Steering.GetAxisSteeringTorque(YAW_AXIS, yawThrottle)) /
                            ((double)m_AngularDragFactor * shipArch->AngularDragY);
    return (float)(std::sqrt(yawSpeed * yawSpeed + (double)pitchSpeed * pitchSpeed));
}

// Retail: 0x062b42c0
float CShip::GetAngularSpeedZ(float rollThrottle) const
{
    const Archetype::CShipArchetype* const shipArch = Shiparch();
    return (float)((double)(m_Steering.GetAxisSteeringTorque(ROLL_AXIS, rollThrottle)) /
                              ((double)m_AngularDragFactor * shipArch->AngularDragZ));
}

// The yaw drag counts for both axes.
// Retail: 0x062b3e40
float CShip::GetAngularDistanceTravelled(float pitchThrottle, float yawThrottle,
                                            float fromAngVel, float time) const
{
    const Vector inertia = GetMomentOfInertia();
    const Archetype::CShipArchetype* const shipArch = Shiparch();

    const float pitchAccel = m_Steering.GetAxisSteeringTorque(PITCH_AXIS, pitchThrottle) / inertia.x;
    const double yawAccel = (double)(m_Steering.GetAxisSteeringTorque(YAW_AXIS, yawThrottle)) / inertia.y;
    const float drag = m_AngularDragFactor * shipArch->AngularDragY;
    const float combinedAccel = (float)(
        std::sqrt(yawAccel * yawAccel + (double)pitchAccel * pitchAccel));
    const float combinedInertia = (float)(
        std::sqrt((double)inertia.y * inertia.y + (double)inertia.x * inertia.x));

    if (time < 0.0f)
        return 0.0f;
    if (drag < MIN_ESTIMATE_DRAG)
        return 0.0f;
    const double startSpeed = (fromAngVel < 0.0f) ? 0.0 : (double)fromAngVel;
    const double t = (time > MAX_ESTIMATE_SECONDS) ? (double)MAX_ESTIMATE_SECONDS : (double)time;

    const double terminal = (double)combinedAccel / drag * combinedInertia;
    const double decay = std::exp(-1.0 / combinedInertia * t * drag);
    return (float)(terminal * t + ((1.0 - decay) * ((startSpeed - terminal) * combinedInertia)) / drag);
}

// Retail: 0x062b3fb0
float CShip::GetAngularDistanceTravelled(float throttle, float fromAngVel, float time) const
{
    const Vector inertia = GetMomentOfInertia();
    const Archetype::CShipArchetype* const shipArch = Shiparch();
    const float rollAccel = m_Steering.GetAxisSteeringTorque(ROLL_AXIS, throttle) / inertia.z;
    const float drag = m_AngularDragFactor * shipArch->AngularDragZ;

    if (time < 0.0f)
        return 0.0f;
    if (drag < MIN_ESTIMATE_DRAG)
        return 0.0f;
    const double startSpeed = (fromAngVel < 0.0f) ? 0.0 : (double)fromAngVel;
    const double t = (time > MAX_ESTIMATE_SECONDS) ? (double)MAX_ESTIMATE_SECONDS : (double)time;

    const double terminal = (double)rollAccel / drag * inertia.z;
    const double decay = std::exp(-1.0 / inertia.z * drag * t);
    return (float)(terminal * t + ((1.0 - decay) * ((startSpeed - terminal) * inertia.z)) / drag);
}
