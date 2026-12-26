// How far a tethered object is from the ship. A goto or docking ship slows down for it.
//
// Retail: Common.dll.

#pragma once

#include "Common/Watchable.h"

#include <cstddef>

class SystemManager;
struct IObjRW;
class IBehaviorManager;
class Vector;

// The distances are in metres. They are multiplied by CruiseSpeedRatio while the object cruises.
struct ProximityWatcher
{
    BaseWatcher TargetWatcher;
    float NearDistance;
    float FarDistance;
    float CruiseSpeedRatio;
    unsigned ZoneFlags;     // ProxWatcherZone bits
    unsigned PrevZoneFlags;  // from the last tick

    // The default constructor leaves the numbers without a value. CGotoBehavior reads the zones
    // before they are computed, so it uses AllZero.
    struct AllZero
    {
    };
    ProximityWatcher() = default;
    explicit ProximityWatcher(AllZero)
        : TargetWatcher(), NearDistance(0.0f), FarDistance(0.0f), CruiseSpeedRatio(0.0f),
          ZoneFlags(0), PrevZoneFlags(0)
    {
    }

    // A cruiseRatio of 0 stands for the cruise speed of the ship divided by the engine speed of
    // target. The ratio is at least 1.
    void Init(const SystemManager* sysMgr, const IObjRW* target, float nearValue, float farValue, float cruiseRatio);

    // refPoint is the destination of the ship.
    void RecomputeZoneFlags(SystemManager* sysMgr, const Vector& refPoint);

    // In m/s, at most the speed of the owner. The further away the object is, the slower the ship.
    // 0 without an object.
    double ComputeSpeedCap(const IObjRW* ownerContext, SystemManager* sysMgr, int selector, float throttle);

    // Reports a TetherStatusType when the object comes into a zone or leaves the far zone.
    void NotifyZoneChange(const SystemManager* sysMgr, IBehaviorManager* behaviorMgr, const Vector& refPoint);

private:
};

enum ProxWatcherZone
{
    PROX_ZONE_OVERLAP = 0x1,   // the object is closer to the destination than the ship
    PROX_ZONE_NEAR = 0x2,      // within NearDistance
    PROX_ZONE_FAR = 0x4,       // within FarDistance
};
