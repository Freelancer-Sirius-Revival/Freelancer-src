// The objects near an AI ship: what its scanner sees, the missiles that follow it and the objects in
// its way.
//
// SystemManager.h includes this header, so it must not include IObjInspectImpl.h.
//
// Retail: Common.dll.

#pragma once

#include "IObjInspect.h"
#include "Watchable.h"

#include <cfloat>
#include <list>
#include <vector>

class SystemManager;
struct BehaviorMissileLaunchedEvent;
struct IObjDB;
struct ScanList;

// A possible target. The values are read at the first use and stay for one update.
struct AITarget
{
    // From -1 to 1. Up to -0.6 or -0.2 counts as hostile, depending on the caller. 0 if it is not
    // known.
    float CachedAttitude = 0.0f;
    float CachedReverseAttitude = 0.0f;

    unsigned CachedFlags = 0;

    unsigned char AttitudeValid = 0;
    unsigned char FlagsValid = 0;

    // AttitudeRefIface is the ship whose attitude counts, Iface this object.
    IObjInspect* AttitudeRefIface = nullptr;
    IObjInspect* Iface = nullptr;

    // Also forgets the stored values.
    void Init(IObjInspect const* newAttitudeRef, IObjInspect const* newIface);

    unsigned GetFlags();

    // The centre and the radius, read from the object once per update.
    Vector const& Position();
    float Radius();

    // The first is the attitude of the ship towards this object.
    void GetCachedAttitudes(float* outAttitude, float* outReverseAttitude);

private:
    void ReadPosition();

    Vector m_Position{};
    float m_Radius = 0.0f;
    bool m_PositionValid = false;
};

// The objects in the range of the scanner of an AI ship, and the missiles that were fired at it.
class AITargetList
{
public:
    // False without a ship or a scanner.
    bool Init(SystemManager* owner);

    void SetObjectDB(IObjDB* value) { m_ObjectDB = value; }

    // The next Build makes the list new.
    void Reset();

    // On: Build returns the list that exists. Off: it makes the list new at each call.
    void SetKeepCache(bool value) { m_KeepCache = value; }

    // The objects in the range of the scanner. Returns the old list if it is still good or if there
    // is no working scanner.
    std::vector<AITarget>& Build();

    // False without a working scanner.
    bool GetOwnScanList(ScanList const*& outList, unsigned filterMask) const;

    // Null for none.
    IObjRW* FindVerifiedObject(WorldObjectID id) const;

    // The docking ring of a planet. Null for none.
    IObjRW* FindObjectDockingAtBase(IObjInspect const* baseIface) const;

    // The distance of the nearest ship that is hostile to the owner, is behind it and has it as its
    // target, but not a player. FLT_MAX for none.
    float GetClosestTrailingShipDistance();

    // The nearest hostile ship within 100,000 metres, or null. maxClearance limits the distance
    // between the two ships, a negative value means no limit.
    IObjInspect* FindClosestHostileTarget(float maxClearance);

    // The nearest object that the ship hits if it flies on. Null for none.
    // typeMask has OBJ_ types.
    IObjInspect* FindClosestObstacleToAvoid(WorldObjectID excludeID, unsigned typeMask);

    // maxAngle is in radians, maxRange in metres.
    bool HasHostileInMineCone(float maxAngle, float maxRange);

    void OnMissileLaunched(BehaviorMissileLaunchedEvent const& launch);

    // m_MinMissileImpactTime is the shortest time of all updates, until no missile follows the ship
    // any more.
    void UpdateIncomingMissile();

    // The missile that the ship reacts to. Null for none.
    IObjRW* GetIncomingMissile() const;
    float GetMinMissileImpactTime() const { return m_MinMissileImpactTime; }

    bool HasMissileReactionTarget() const;
    bool IsMissileWithinEvadeBreakTime() const;
    bool IsMissileWithinEvadeSlideTime() const;
    bool IsMissileWithinEvadeAfterburnTime() const;

private:
    // Null before SystemManager::SetObjectDB.
    IObjDB* m_ObjectDB = nullptr;

    SystemManager* m_Owner = nullptr;

    // Without a working scanner the list stays empty.
    unsigned short m_ScannerEquipID = 0;

    std::vector<AITarget> m_Targets;

    bool m_Built = false;
    bool m_KeepCache = false;

    // The missiles that were fired at the ship, oldest first.
    std::list<BaseWatcher> m_LaunchedMissiles;
    BaseWatcher m_IncomingMissileWatcher;
    float m_MinMissileImpactTime = FLT_MAX;  // in seconds, FLT_MAX without a missile
};
