// How far a tethered object is from the ship. Declared in ProximityWatcher.h.
//
// Retail: Common.dll.

#include "ProximityWatcher.h"
#include "Common/SystemManager.h"
#include "Common/IObjInspectImpl.h"
#include "AI/Behavior.h"
#include "AI/AISteerInternal.h"

#include <cmath>

namespace
{
    // In m/s.
    constexpr double MIN_FAR_ZONE_SPEED = 10.0;
} // namespace

// Retail: 0x062c29f0
void ProximityWatcher::Init(const SystemManager* sysMgr, const IObjRW* target, float nearValue, float farValue,
                            float cruiseRatio)
{
    NearDistance = nearValue;
    FarDistance = farValue;
    TargetWatcher.Set(target);
    ZoneFlags = 0;
    PrevZoneFlags = 0;
    const IObjRW* const watched = WatchedObject(TargetWatcher);
    if (watched == nullptr)
        return;
    if (cruiseRatio > 0.0)
    {
        CruiseSpeedRatio = cruiseRatio;
    }
    else
    {
        const IObjRW* const self = sysMgr->OwnerObject();
        const float ownSpeed = Behavior_GetSpeed(
            self, 1.0f, IObject::THRUST_EQUIP_CRUISE);
        const double watchedSpeed = Behavior_GetSpeed(
            watched, 1.0f, IObject::THRUST_EQUIP_ENGINE);
        CruiseSpeedRatio = (float)(ownSpeed / watchedSpeed);
    }
    if (CruiseSpeedRatio < 1.0f)
        CruiseSpeedRatio = 1.0f;
}

// Retail: 0x062c2af0
void ProximityWatcher::RecomputeZoneFlags(SystemManager* sysMgr, const Vector& refPoint)
{
    const IObjRW* const obj = WatchedObject(TargetWatcher);
    if (obj == nullptr)
        return;

    PrevZoneFlags = ZoneFlags;

    const Vector& pos = obj->GetPosition();
    const float dx = pos.x - refPoint.x;
    const float dy = pos.y - refPoint.y;
    const float dz = pos.z - refPoint.z;

    AITarget* const steerElem = &sysMgr->SelfTarget;
    const double radialClearance = GetSignedRadialClearanceToPoint(steerElem, refPoint);

    ZoneFlags = 0;
    const double distance = std::sqrt(((double)dz * dz + (double)dx * dx) +
                                      (double)dy * dy);
    if (radialClearance > distance)
        ZoneFlags = PROX_ZONE_OVERLAP;

    const IObjRW* const clearanceObj = WatchedObject(TargetWatcher);
    const float interceptClearance = (float)GetInterceptClearanceOfIface(steerElem, clearanceObj);

    const IObjRW* const cruiseObj = WatchedObject(TargetWatcher);
    bool cruiseActive = false;
    cruiseObj->IsCruiseActive(cruiseActive);

    const float cruiseScale = CruiseSpeedRatio;
    const double nearLimit = cruiseActive
        ? (double)NearDistance * cruiseScale
        : (double)NearDistance;
    const double farLimit = cruiseActive
        ? (double)FarDistance * cruiseScale
        : (double)FarDistance;

    // In metres. Around each limit its zone stays as in the last tick, so that it does not change
    // to and fro.
    const double hysteresisBand = 50.0;
    const double clearance = interceptClearance;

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
double ProximityWatcher::ComputeSpeedCap(const IObjRW* ownerContext, SystemManager* sysMgr, int selector,
                                         float throttle)
{
    const IObjRW* const obj = WatchedObject(TargetWatcher);
    if (obj == nullptr)
        return 0.0f;

    const ThrustEquipType thrustType = (ThrustEquipType)selector;

    const float queryValue = (thrustType == THRUST_EQUIP_ENGINE) ? throttle : 1.0f;
    const float ownerSpeed =
        Behavior_GetSpeed(ownerContext, queryValue, thrustType);

    const unsigned flags = ZoneFlags;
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
        const float nearThreshold = NearDistance;
        const float farThreshold = FarDistance;
        AITarget* const steerElem = &sysMgr->SelfTarget;
        const double clearance = GetInterceptClearanceOfIface(steerElem, obj);
        const float blend = (float)(
            1.0 - ((clearance - nearThreshold) / ((double)farThreshold - nearThreshold)));

        const float fullSpeed = Behavior_GetSpeed(
            WatchedObject(TargetWatcher), 1.0f, thrustType);
        zoneSpeed = ((double)fullSpeed * blend) * blend;

        if (zoneSpeed < MIN_FAR_ZONE_SPEED)
            zoneSpeed = 0.0;
    }

    return zoneSpeed <= (double)ownerSpeed ? zoneSpeed : (double)ownerSpeed;
}

// A change from outside to the near zone in one tick reports TETHER_ENTER_FAR.
// Retail: 0x062c2d90
void ProximityWatcher::NotifyZoneChange(const SystemManager* sysMgr, IBehaviorManager* behaviorMgr,
                                        const Vector& refPoint)
{
    const IObjRW* const obj = WatchedObject(TargetWatcher);
    if (obj == nullptr)
        return;

    const unsigned saved = PrevZoneFlags;
    const unsigned current = ZoneFlags;

    int code;
    if ((saved & PROX_ZONE_FAR) != 0 && (saved & PROX_ZONE_NEAR) == 0 && (current & PROX_ZONE_NEAR) != 0)
        code = pub::AI::CContentCallback::TETHER_ENTER_NEAR;
    else if ((saved & PROX_ZONE_FAR) == 0 && (current & PROX_ZONE_FAR) != 0)
        code = pub::AI::CContentCallback::TETHER_ENTER_FAR;
    else if ((saved & PROX_ZONE_FAR) != 0 && (current & PROX_ZONE_FAR) == 0)
        code = pub::AI::CContentCallback::TETHER_EXIT_FAR;
    else
        return;

    const WorldObjectID ownerID = sysMgr->SelfTarget.Iface->GetID();

    const WorldObjectID watchedID = obj->GetID();

    (void)behaviorMgr->NotifyTetherEvent(
        ownerID, watchedID, (pub::AI::CContentCallback::TetherStatusType)code, refPoint);
}
