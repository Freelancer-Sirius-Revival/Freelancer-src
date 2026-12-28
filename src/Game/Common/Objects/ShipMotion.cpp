// CShip: forces, speeds, and estimates of how long a ship accelerates and how far it flies.
//
// Retail: Common.dll, Common\CShip.cpp.

#include "Common/Object.h"
#include "Common/IObjInspectImpl.h"
#include "Common/PhySys.h"
#include "Common/DecompExtended.h"
#include "ObjectInternal.h"

#include <cmath>

// Settings of this file.
namespace
{
    bool s_CruiseCompensatesZoneDrag = true;

    const DecompExtended::Key SHIP_MOTION_KEYS[] = {
        DecompExtended::Bool("Cruise", "compensates_zone_drag", &s_CruiseCompensatesZoneDrag, true,
                           DecompExtended::SIDE_MUST_MATCH,
                           "On: the cruise force grows with a zone's drag_modifier, so cruise "
                           "speed is the same in every zone. Off: cruise is slower in zones of "
                           "higher drag."),
    };

    DecompExtended::Registration s_ShipMotionKeysRegistration(SHIP_MOTION_KEYS);
} // namespace

// Constants local to this file.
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

// The immersion scales the drag of the zone.
// Retail: 0x062b4540
void CShip::CollectForceComponents(float throttleVal, ThrustEquipType thrustType,
                                     float& outThrust, float& outLinearDrag) const
{
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    outThrust = 0.0f;
    outLinearDrag = 0.0f;

    CEEngine const* const engine = GetEngine();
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
        while (CEThruster const* const thruster = CEThruster::Cast(GetEquipManager().Traverse(trav)))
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
    Archetype::CShipArchetype const* const shipArch = Shiparch();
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
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    float totalDrag = shipArch->LinearDrag;

    CEEngine const* const engine = GetEngine();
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
    Archetype::CShipArchetype const* const shipArch = Shiparch();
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

    float const force = forceOverMass * mass;

    if (drag == 0.0f)
        return (float)(((double)toSpeed - fromSpeed) * ((double)mass / force));

    double const terminal = (double)force / drag;
    float const terminalF = (float)terminal;
    if (terminal > 0.0)
    {
        double const cap = (double)terminalF * TERMINAL_SPEED_CAP;
        if (toSpeed > cap)
            toSpeed = (float)cap;
    }
    else if (terminalF <= 0.0f)
    {
        if (toSpeed < MIN_TARGET_SPEED)
            toSpeed = (float)MIN_TARGET_SPEED;
    }

    double const gap = (double)fromSpeed - terminalF;
    if (gap == 0.0)
        return 0.0f;
    float const gapF = (float)gap;

    double const ratio = ((double)toSpeed - terminalF) / gapF;
    // Also true for NaN, from a ship without a physics body.
    if (!(ratio > 0.0))
        return 0.0f;
    return (float)(-(std::log(ratio) * mass / drag));
}

// At most MAX_ESTIMATE_SECONDS.
// Retail: 0x062b4440
float CShip::GetDistanceTravelled(float forceOverMass, float mass, float drag,
                                    float fromSpeed, float time) const
{
    if (time < 0.0f)
        return 0.0f;
    if (drag < MIN_ESTIMATE_DRAG)
        return 0.0f;
    if (fromSpeed < 0.0f)
        fromSpeed = 0.0f;
    if (time > MAX_ESTIMATE_SECONDS)
        time = MAX_ESTIMATE_SECONDS;

    double const terminal = (double)mass / drag * forceOverMass;
    double const decay = std::exp(-1.0 / mass * drag * time);
    return (float)(terminal * time + ((1.0 - decay) * ((fromSpeed - terminal) * mass)) / drag);
}

// Retail: 0x062b44f0
float CShip::GetInitialSpeedToCoastDistance(float speed, float mass, float drag) const
{
    if (speed <= 0.0f)
        return 0.0f;
    if (drag < MIN_ESTIMATE_DRAG)
        return 0.0f;
    if (mass < 0.0f)
        return 0.0f;
    return (float)((double)speed / mass * drag);
}

// Helpers local to this file.
namespace
{
    // 0 without a body.
    Vector ShipMomentOfInertia(CShip const* ship)
    {
        if (ship->BodyPtr != nullptr)
            return PhySys::GetMomentOfInertia(ship);
        Vector zero = {0.0f, 0.0f, 0.0f};
        return zero;
    }
} // namespace

// Retail: 0x062b37f0
float CShip::GetTimeToAccelerate(float throttle, float fromSpeed, float toSpeed,
                                    ThrustEquipType thrustType) const
{
    if (fromSpeed < 0.0f)
        fromSpeed = 0.0f;
    if (toSpeed < 0.0f)
        toSpeed = 0.0f;
    if (throttle > 1.0f)
        throttle = 1.0f;
    else if (throttle < -1.0f)
        throttle = -1.0f;

    if (fromSpeed == 0.0f && throttle == 0.0f)
        return 0.0f;

    float const mass = GetMass();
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
    Vector const inertia = ShipMomentOfInertia(this);
    Archetype::CShipArchetype const* const shipArch = Shiparch();

    float const pitchAccel = m_Steering.GetAxisSteeringTorque(PITCH_AXIS, pitchThrottle) / inertia.x;
    float const yawAccel = m_Steering.GetAxisSteeringTorque(YAW_AXIS, yawThrottle) / inertia.y;
    float const drag = m_AngularDragFactor * shipArch->AngularDragY;

    float const combinedInertia = (float)(
        std::sqrt((double)inertia.y * inertia.y + (double)inertia.x * inertia.x));
    float const combinedAccel = (float)(
        std::sqrt((double)yawAccel * yawAccel + (double)pitchAccel * pitchAccel));
    return GetTimeToAccelerate(combinedAccel, combinedInertia, drag, fromAngVel, toAngVel);
}

// Retail: 0x062b3db0
float CShip::GetTimeToAccelerateAngularly(float throttle, float fromAngVel, float toAngVel) const
{
    Vector const inertia = ShipMomentOfInertia(this);
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    float const rollAccel = m_Steering.GetAxisSteeringTorque(ROLL_AXIS, throttle) / inertia.z;
    float const drag = m_AngularDragFactor * shipArch->AngularDragZ;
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
    if (throttle > 1.0f)
        throttle = 1.0f;
    else if (throttle < -1.0f)
        throttle = -1.0f;

    float const mass = GetMass();
    if (mass <= MIN_ESTIMATE_MASS)
        return 0.0f;

    float force = 0.0f;
    float drag = 0.0f;
    CollectForceComponents(throttle, thrustType, force, drag);

    // Rounds differently from the private overload.
    float const accel = force / mass;
    if (drag < MIN_ESTIMATE_DRAG)
        return 0.0f;
    double const t = (time > MAX_ESTIMATE_SECONDS) ? (double)MAX_ESTIMATE_SECONDS : (double)time;

    double const terminal = (double)mass / drag * accel;
    double const decay = std::exp(-1.0 / mass * t * drag);
    return (float)(((1.0 - decay) * ((fromSpeed - terminal) * mass)) / drag + terminal * t);
}

// Retail: 0x062b3aa0
float CShip::GetInitialSpeedToCoastDistance(float speed, bool stop) const
{
    // Rounds differently from the private overload.
    if (speed <= 0.0f)
        return 0.0f;

    float const mass = GetMass();
    if (mass <= MIN_ESTIMATE_MASS)
        return 0.0f;

    float force = 0.0f;
    float drag = 0.0f;
    CollectForceComponents(0.0f, stop ? THRUST_EQUIP_ENGINE : THRUST_EQUIP_NORMAL, force, drag);

    if (drag < MIN_ESTIMATE_DRAG)
        return 0.0f;
    return (float)((double)drag / mass * speed);
}

// Retail: 0x062b3c30
float CShip::GetSpeed(float throttleVal, ThrustEquipType thrustType) const
{
    if (throttleVal > 1.0f)
        throttleVal = 1.0f;
    else if (throttleVal < -1.0f)
        throttleVal = -1.0f;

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
    double const result = std::fabs((double)speed) * drag / force;
    if (result <= 1.0)
        return (float)result;
    return 1.0f;
}

// Retail: 0x062b40e0
float CShip::GetProjectedAxisThrottleXY(float speed) const
{
    Vector const inertia = ShipMomentOfInertia(this);
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    float const pitchAccel = m_Steering.GetAxisSteeringTorque(PITCH_AXIS, 1.0f) / inertia.x;
    double const yawAccel = (double)(m_Steering.GetAxisSteeringTorque(YAW_AXIS, 1.0f)) / inertia.y;
    float const drag = m_AngularDragFactor * shipArch->AngularDragY;
    double const combined = std::sqrt(yawAccel * yawAccel + (double)pitchAccel * pitchAccel);
    // Also true for NaN, from a ship without a physics body.
    if (!(std::fabs(combined) > (double)MIN_PROJECTION_DIVISOR))
        return 0.0f;
    return (float)((double)drag * speed / (combined * inertia.y));
}

// Retail: 0x062b41b0
float CShip::GetProjectedAxisThrottleZ(float speed) const
{
    Vector const inertia = ShipMomentOfInertia(this);
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    double const rollAccel = (double)(m_Steering.GetAxisSteeringTorque(ROLL_AXIS, 1.0f)) / inertia.z;
    float const drag = m_AngularDragFactor * shipArch->AngularDragZ;
    // Also true for NaN, from a ship without a physics body.
    if (!(std::fabs(rollAccel) > (double)MIN_PROJECTION_DIVISOR))
        return 0.0f;
    return (float)((double)drag * speed / ((double)inertia.z * rollAccel));
}

// Retail: 0x062b4250
float CShip::GetAngularSpeedXY(float pitchThrottle, float yawThrottle) const
{
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    float const pitchSpeed = (float)((double)(m_Steering.GetAxisSteeringTorque(PITCH_AXIS, pitchThrottle)) /
                                                ((double)m_AngularDragFactor * shipArch->AngularDragX));
    double const yawSpeed = (double)(m_Steering.GetAxisSteeringTorque(YAW_AXIS, yawThrottle)) /
                            ((double)m_AngularDragFactor * shipArch->AngularDragY);
    return (float)(std::sqrt(yawSpeed * yawSpeed + (double)pitchSpeed * pitchSpeed));
}

// Retail: 0x062b42c0
float CShip::GetAngularSpeedZ(float rollThrottle) const
{
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    return (float)((double)(m_Steering.GetAxisSteeringTorque(ROLL_AXIS, rollThrottle)) /
                              ((double)m_AngularDragFactor * shipArch->AngularDragZ));
}

// The yaw drag counts for both axes.
// Retail: 0x062b3e40
float CShip::GetAngularDistanceTravelled(float pitchThrottle, float yawThrottle,
                                            float fromAngVel, float time) const
{
    Vector const inertia = ShipMomentOfInertia(this);
    Archetype::CShipArchetype const* const shipArch = Shiparch();

    float const pitchAccel = m_Steering.GetAxisSteeringTorque(PITCH_AXIS, pitchThrottle) / inertia.x;
    double const yawAccel = (double)(m_Steering.GetAxisSteeringTorque(YAW_AXIS, yawThrottle)) / inertia.y;
    float const drag = m_AngularDragFactor * shipArch->AngularDragY;
    float const combinedAccel = (float)(
        std::sqrt(yawAccel * yawAccel + (double)pitchAccel * pitchAccel));
    float const combinedInertia = (float)(
        std::sqrt((double)inertia.y * inertia.y + (double)inertia.x * inertia.x));

    if (time < 0.0f)
        return 0.0f;
    if (drag < MIN_ESTIMATE_DRAG)
        return 0.0f;
    double const startSpeed = (fromAngVel < 0.0f) ? 0.0 : (double)fromAngVel;
    double const t = (time > MAX_ESTIMATE_SECONDS) ? (double)MAX_ESTIMATE_SECONDS : (double)time;

    double const terminal = (double)combinedAccel / drag * combinedInertia;
    double const decay = std::exp(-1.0 / combinedInertia * t * drag);
    return (float)(terminal * t + ((1.0 - decay) * ((startSpeed - terminal) * combinedInertia)) / drag);
}

// Retail: 0x062b3fb0
float CShip::GetAngularDistanceTravelled(float throttle, float fromAngVel, float time) const
{
    Vector const inertia = ShipMomentOfInertia(this);
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    float const rollAccel = m_Steering.GetAxisSteeringTorque(ROLL_AXIS, throttle) / inertia.z;
    float const drag = m_AngularDragFactor * shipArch->AngularDragZ;

    if (time < 0.0f)
        return 0.0f;
    if (drag < MIN_ESTIMATE_DRAG)
        return 0.0f;
    double const startSpeed = (fromAngVel < 0.0f) ? 0.0 : (double)fromAngVel;
    double const t = (time > MAX_ESTIMATE_SECONDS) ? (double)MAX_ESTIMATE_SECONDS : (double)time;

    double const terminal = (double)rollAccel / drag * inertia.z;
    double const decay = std::exp(-1.0 / inertia.z * drag * t);
    return (float)(terminal * t + ((1.0 - decay) * ((startSpeed - terminal) * inertia.z)) / drag);
}
