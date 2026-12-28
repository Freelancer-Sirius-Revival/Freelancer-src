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
    float NearDistance = 0.0f;
    float FarDistance = 0.0f;
    float CruiseSpeedRatio = 0.0f;
    unsigned ZoneFlags = 0;  // ProxWatcherZone bits
    unsigned PrevZoneFlags = 0;  // from the last tick

    // A cruiseRatio of 0 stands for the cruise speed of the ship divided by the engine speed of
    // target. The ratio is at least 1.
    void Init(SystemManager const* sysMgr, IObjRW const* target, float nearValue, float farValue, float cruiseRatio);

    // refPoint is the destination of the ship.
    void RecomputeZoneFlags(SystemManager* sysMgr, Vector const& refPoint);

    // In m/s, at most the speed of the owner. The further away the object is, the slower the ship.
    // 0 without an object.
    double ComputeSpeedCap(IObjRW const* ownerContext, SystemManager* sysMgr, int selector, float throttle);

    // Reports a TetherStatusType when the object comes into a zone or leaves the far zone.
    void NotifyZoneChange(SystemManager const* sysMgr, IBehaviorManager* behaviorMgr, Vector const& refPoint);

private:
};

enum ProxWatcherZone
{
    PROX_ZONE_OVERLAP = 0x1,   // the object is closer to the destination than the ship
    PROX_ZONE_NEAR = 0x2,      // within NearDistance
    PROX_ZONE_FAR = 0x4,       // within FarDistance
};
