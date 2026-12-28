// How far a tethered object is from the ship. Declared in ProximityWatcher.h.
//
// Retail: Common.dll.

#include "ProximityWatcher.h"
#include "Common/SystemManager.h"
#include "Common/IObjInspectImpl.h"
#include "AI/Behavior.h"
#include "AI/AISteerInternal.h"

#include <cmath>

// Constants local to this file.
namespace
{
    // In m/s.
    constexpr double MIN_FAR_ZONE_SPEED = 10.0;
} // namespace

// Retail: 0x062c29f0
void ProximityWatcher::Init(SystemManager const* sysMgr, IObjRW const* target, float nearValue, float farValue,
                            float cruiseRatio)
{
    NearDistance = nearValue;
    FarDistance = farValue;
    TargetWatcher.Set(target);
    ZoneFlags = 0;
    PrevZoneFlags = 0;
    IObjRW const* const watched = WatchedObject(TargetWatcher);
    if (watched == nullptr)
        return;
    if (cruiseRatio > 0.0)
    {
        CruiseSpeedRatio = cruiseRatio;
    }
    else
    {
        IObjRW const* const self = sysMgr->OwnerObject();
        float const ownSpeed = Behavior_GetSpeed(
            self, 1.0f, IObject::THRUST_EQUIP_CRUISE);
        double const watchedSpeed = Behavior_GetSpeed(
            watched, 1.0f, IObject::THRUST_EQUIP_ENGINE);
        CruiseSpeedRatio = (float)(ownSpeed / watchedSpeed);
    }
    if (CruiseSpeedRatio < 1.0f)
        CruiseSpeedRatio = 1.0f;
}

// Retail: 0x062c2af0
void ProximityWatcher::RecomputeZoneFlags(SystemManager* sysMgr, Vector const& refPoint)
{
    IObjRW const* const obj = WatchedObject(TargetWatcher);
    if (obj == nullptr)
        return;

    PrevZoneFlags = ZoneFlags;

    Vector const& pos = obj->GetPosition();
    float const dx = pos.x - refPoint.x;
    float const dy = pos.y - refPoint.y;
    float const dz = pos.z - refPoint.z;

    AITarget* const steerElem = &sysMgr->SelfTarget;
    double const radialClearance = GetSignedRadialClearanceToPoint(steerElem, refPoint);

    ZoneFlags = 0;
    double const distance = std::sqrt(((double)dz * dz + (double)dx * dx) +
                                      (double)dy * dy);
    if (radialClearance > distance)
        ZoneFlags = PROX_ZONE_OVERLAP;

    IObjRW const* const clearanceObj = WatchedObject(TargetWatcher);
    float const interceptClearance = (float)GetInterceptClearanceOfIface(steerElem, clearanceObj);

    IObjRW const* const cruiseObj = WatchedObject(TargetWatcher);
    bool cruiseActive = false;
    cruiseObj->IsCruiseActive(cruiseActive);

    float const cruiseScale = CruiseSpeedRatio;
    double const nearLimit = cruiseActive
        ? (double)NearDistance * cruiseScale
        : (double)NearDistance;
    double const farLimit = cruiseActive
        ? (double)FarDistance * cruiseScale
        : (double)FarDistance;

    // In metres. Around each limit its zone stays as in the last tick, so that it does not change
    // to and fro.
    double const hysteresisBand = 50.0;
    double const clearance = interceptClearance;

    if (clearance <= nearLimit - hysteresisBand)
        ZoneFlags |= PROX_ZONE_NEAR;
    else if (clearance <= nearLimit + hysteresisBand)
        ZoneFlags |= PrevZoneFlags & PROX_ZONE_NEAR;

    if (clearance <= farLimit - hysteresisBand)
    {
        ZoneFlags |= PROX_ZONE_FAR;
        return;
    }
    if (clearance <= farLimit + hysteresisBand)
        ZoneFlags |= PrevZoneFlags & PROX_ZONE_FAR;
}

// Between the two limits the speed goes down with the square of the distance that is left.
// Retail: 0x062c2c70
double ProximityWatcher::ComputeSpeedCap(IObjRW const* ownerContext, SystemManager* sysMgr, int selector,
                                         float throttle)
{
    IObjRW const* const obj = WatchedObject(TargetWatcher);
    if (obj == nullptr)
        return 0.0f;

    ThrustEquipType const thrustType = (ThrustEquipType)selector;

    float const queryValue = (thrustType == THRUST_EQUIP_ENGINE) ? throttle : 1.0f;
    float const ownerSpeed =
        Behavior_GetSpeed(ownerContext, queryValue, thrustType);

    unsigned const flags = ZoneFlags;
    double zoneSpeed;
    if ((flags & (PROX_ZONE_OVERLAP | PROX_ZONE_NEAR)) != 0)
    {
        zoneSpeed = Behavior_GetSpeed(
            WatchedObject(TargetWatcher), 1.0f, thrustType);
    }
    else if ((flags & PROX_ZONE_FAR) == 0)
    {
        zoneSpeed = 0.0f;
    }
    else
    {
        // These limits do not change while the object cruises.
        float const nearThreshold = NearDistance;
        float const farThreshold = FarDistance;
        AITarget* const steerElem = &sysMgr->SelfTarget;
        double const clearance = GetInterceptClearanceOfIface(steerElem, obj);
        float const blend = (float)(
            1.0 - ((clearance - nearThreshold) / ((double)farThreshold - nearThreshold)));

        float const fullSpeed = Behavior_GetSpeed(
            WatchedObject(TargetWatcher), 1.0f, thrustType);
        zoneSpeed = ((double)fullSpeed * blend) * blend;

        if (zoneSpeed < MIN_FAR_ZONE_SPEED)
            zoneSpeed = 0.0;
    }

    return zoneSpeed <= (double)ownerSpeed ? zoneSpeed : (double)ownerSpeed;
}

// A change from outside to the near zone in one tick reports TETHER_ENTER_FAR.
// Retail: 0x062c2d90
void ProximityWatcher::NotifyZoneChange(SystemManager const* sysMgr, IBehaviorManager* behaviorMgr,
                                        Vector const& refPoint)
{
    IObjRW const* const obj = WatchedObject(TargetWatcher);
    if (obj == nullptr)
        return;

    unsigned const saved = PrevZoneFlags;
    unsigned const current = ZoneFlags;

    int code;
    if ((saved & PROX_ZONE_FAR) != 0 && (saved & PROX_ZONE_NEAR) == 0 && (current & PROX_ZONE_NEAR) != 0)
        code = pub::AI::CContentCallback::TETHER_ENTER_NEAR;
    else if ((saved & PROX_ZONE_FAR) == 0 && (current & PROX_ZONE_FAR) != 0)
        code = pub::AI::CContentCallback::TETHER_ENTER_FAR;
    else if ((saved & PROX_ZONE_FAR) != 0 && (current & PROX_ZONE_FAR) == 0)
        code = pub::AI::CContentCallback::TETHER_EXIT_FAR;
    else
        return;

    WorldObjectID const ownerID = sysMgr->SelfTarget.Iface->GetID();

    WorldObjectID const watchedID = obj->GetID();

    (void)behaviorMgr->NotifyTetherEvent(
        ownerID, watchedID, (pub::AI::CContentCallback::TetherStatusType)code, refPoint);
}
