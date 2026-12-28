// SystemManager: the state of an AI ship and the parts that work on it: thrust, guns, targets,
// formation and repair.
//
// Retail: Common.dll, class SystemManager.

#pragma once

#include "Exports.h"
#include "PubAI.h"
// IObjInspectImpl.h includes this header right after TargetManager, so TargetManager is complete
// in any order of the includes.
#include "IObjInspectImpl.h"
#include "Common/AITargetList.h"
#include "Common/DamageTimers.h"
#include "Common/IBehaviorManager.h"
#include "Common/TargetManager.h"

#include <cstddef>

class SystemManager;
class CELauncher;
class IBehaviorManager;
struct IObjDB;
struct IObjInspect;

// Any other value has no effect.
enum ThrottleMode
{
    THROTTLE_MODE_ENGINE = 0,   // -1 to 1, ends cruise
    THROTTLE_MODE_CRUISE = 2,   // 0 to 1.2, can start cruise
};

// The engines of an AI ship: throttle, cruise, thruster and nudge.
struct ThrustManager
{
    SystemManager* Owner = nullptr;

    float MaxThrottle = 0.0f;

    // The last value that the ship has got.
    Vector AxisThrottle{};

    unsigned char CruiseEngaged = 0;

    // Off while something is in the way. Cruise is then not possible.
    unsigned char CruiseUnobstructed = 0;

    unsigned char EngineActive = 0;

    unsigned char AutoLevel = 0;

    // Off for a player at first.
    unsigned char AutoAvoidance = 0;

    // Needs the ship.
    void Init(SystemManager* owner);

    bool IsCruiseUnobstructed() const { return CruiseUnobstructed != 0; }

    COMMON_API void EngageCruise(bool engage);  // retail: engage_cruise

    void SetAutoLevel(unsigned char value);
    bool CheckSteeringGate();

    // Returns on.
    bool SetAutoAvoidance(bool on);

    void SetEngineActive(bool active);

    // Sends only a changed value.
    void SetAxisThrottle(Vector const& wanted);

    // Switches the engine on, too.
    void SetStrafeDir(StrafeDir dir);

    // No effect during cruise, except in a trade lane.
    void SetThrustersActive(bool active);

    // mode is a ThrottleMode. Cruise becomes engine mode while something is in the way. False
    // without a ship.
    bool SetThrottle(float throttle, int mode);

    // Switches the engine on, too. A longer vector becomes a unit vector.
    void SetNudgeDirection(Vector const& worldDir);

    // Goes over to worldDir over time. deltaTime is in seconds.
    void BlendNudgeDirection(Vector const& worldDir, float deltaTime);
};

// Fires guns, missiles and mines. The fields with a value of the Personality have the name of the
// INI key.

int const GUN_GROUP_CAPACITY = 64;
int const LINE_OF_FIRE_CACHE_CAPACITY = 16;

struct GunGroupSlot
{
    enum : int
    {
        KIND_PLAIN = 0,
        KIND_SEEKER = 1,
        KIND_TORPEDO = 2,
        KIND_MINE_DROPPER = 3,
        KIND_CRUISE_DISRUPTOR = 4,
        KIND_UNCLASSIFIED = 5,
    };

    unsigned short HardpointID = SUBOBJ_ID_NONE;
    unsigned char AutoTurret = 0;
    unsigned char SeekerMunition = 0;
    unsigned char FireTick = 0;    // whether the gun fires in this update
    int MunitionKind = KIND_PLAIN;
    float BurstTime = 3.0f;         // in seconds
    float NoBurstTime = 1.5f;       // in seconds
    float FireInterval = 0.5f;
    float Phase = 0.0f;             // in seconds; below 0 the gun waits
};

// Whether something is between a gun and its target. A ray for each gun in each update would cost
// too much.
struct LauncherFireCacheSlot
{
    unsigned char InUse = 0;
    WorldObjectID TargetID = NO_OBJECT_ID;
    unsigned short HardpointID = SUBOBJ_ID_NONE;
    float Age = 0.0f;               // in seconds
    float RefreshTimer = 0.0f;      // in seconds
    unsigned char NeedsRefresh = 1;
    unsigned char Blocked = 0;
};

// Switches the countermeasure droppers on and off.
struct CmDropperWatcher
{
    SystemManager* Owner;
    float Timer;
    unsigned char Active;
    int Count;
    unsigned short IDs[8];          // up to 8

    // False without a ship. Has no effect for a player.
    bool Bind(SystemManager* newOwner);

    // dt is in seconds. Has no effect for a player.
    void Update(float dt);

    void SetActive(unsigned char newState);
};

// In seconds.
constexpr float AUTO_TURRET_SCAN_PERIOD = 1.0f;

struct SystemManagerGunGroupManager
{
private:
    SystemManager* m_Owner = nullptr;
    BaseWatcher m_TargetWatcher;
    Vector m_AimOffset{};                 // in the space of the target
    // In seconds. The point is chosen again when it runs out.
    float m_AimRefreshTimer = 0.0f;
    float m_CruiseHeldTime = 0.0f;        // in seconds, how long the target cruises
    float m_ScanTimer = 0.0f;
    float m_ScanPeriod = AUTO_TURRET_SCAN_PERIOD;
    GunGroupSlot m_Guns[GUN_GROUP_CAPACITY];
    int m_GunCount = 0;
    GunGroupSlot m_MineDroppers[GUN_GROUP_CAPACITY];
    int m_MineDropperCount = 0;

    float m_GunFireIntervalTime = 0.5f;
    float m_GunFireIntervalVariance = 0.2f;
    float m_AutoTurretIntervalTime = 0.5f;
    float m_GunFireBurstIntervalTime = 4.0f;
    float m_GunFireBurstIntervalVariance = 0.3f;
    float m_GunFireNoBurstIntervalTime = 2.0f;
    float m_AutoTurretBurstIntervalTime = 4.0f;
    float m_AutoTurretNoBurstIntervalTime = 2.0f;
    float m_AutoTurretBurstIntervalVariance = 0.3f;
    float m_MissileLaunchIntervalTime = 3.0f;
    float m_MissileLaunchIntervalVariance = 0.5f;
    float m_MissileLaunchConeAngle = PI_FLOAT;
    float m_MissileLaunchRange = 800.0f;
    float m_MineLaunchConeAngle = PI_FLOAT / 8.0f;
    float m_GunFireAccuracyConeAngle = 0.05f;
    // In metres, from the gun with the longest range.
    float m_GunRange = 1100.0f;
    int m_FireAllGuns = 0;                   // from "fire_style"
    float m_WideConeAngle = PI_FLOAT / 32.0f;  // in radians
    unsigned char m_Enabled = 1;
    LauncherFireCacheSlot m_LineOfFireCache[LINE_OF_FIRE_CACHE_CAPACITY];
    CmDropperWatcher m_CmDroppers{};

public:

    void Init(SystemManager* owner);

    bool BindCmDroppers(SystemManager* owner) { return m_CmDroppers.Bind(owner); }
    void UpdateCmDroppers(float dt) { m_CmDroppers.Update(dt); }
    void SetEnabled(unsigned char value) { m_Enabled = value; }

    // Null for none.
    IObjRW* CurrentTarget() const;
    bool IsTargetLootOrAsteroid() const;

    // Takes random values within the variance.
    void RandomizeSlotTiming(GunGroupSlot* slot);

    // Up to maxCount or the first SUBOBJ_ID_NONE. Returns the number.
    int PopulateSlots(unsigned short const* sourceIDs, int maxCount, GunGroupSlot* slots, bool mineDroppers);

    // False without a ship.
    bool ResolveHardpoints();

    // False without a ship.
    bool SetShieldActive(int mode);

    // False for null.
    bool Retarget(IObjRW* newTarget);

    void ClearGunTargets();

    void ScanAutoTurretTargets(float dt);

    // dt is in seconds.
    void UpdateTimers(float dt);

    bool FireAutoTurrets();

    // The answer can be up to a second old.
    bool IsLineOfFireBlocked(IObjRW const* target, unsigned short hardpointID);

    // The launcher has power and is ready, and the target is in range and not covered.
    bool CanFireLauncherAtTarget(unsigned short hardpointID, IObjRW const* target, float rangeThreshold);

    // In world space, with a random error of up to spreadAngle radians.
    void ComputeLeadFirePosition(Vector* outPos, IObjRW const* target, unsigned char useDirectAim,
                                 float spreadAngle, unsigned short subtargetID);

    void FireGuns();

    void FireMissiles();

    // Only above a speed of 20, after damage or with an enemy behind the ship.
    void DropMines();

    void DropAllMines();

    // False without a gun.
    bool ComputeGunRangeStats(float* outAverage, float* outMax);

    // A follower takes the values of its leader if LeaderMakesMeTougher is set.
    bool RefreshFromPersonality();

    bool HasReadyWeaponSlot() const;

    bool RunFireControlTick(IObjRW* target);

private:
    IObjInspect* FindAutoTurretTarget(unsigned short hardpointID, float rangeSq, bool& outAnyHostile);
    bool IsObjectBeforeTarget(CELauncher const* launcher, IObjRW const* target) const;
};

#include "RepairManager.h"

// What a ship knows about its formation leader.

// The limits of a formation, so that all followers can keep up.
struct FormationFollowerEnvelope
{
    float Speed = 0.0f;
    float Throttle = 0.0f;
    float AngularSpeed = 0.0f;
    bool CruiseAllowed = false;
};

// The trade lane of the leader.
struct FollowerDirectiveOrder
{
    WorldObjectID EntranceRingID;
    WorldObjectID NextRingID;
    unsigned char OrderPending;
    unsigned char MidLane;  // join between two rings
    float SpawnOffset;
};

int const AI_FORMATION_FOLLOWER_CAPACITY = 32;

struct FormationLeaderState
{
private:
    // In seconds.
    float m_ForceAttackCycleTimer;
    // In seconds.
    float m_BreakFormationTimer;
    SystemManager* m_Owner = nullptr;
    BaseWatcher m_FormationLeaderWatcher;
    BaseWatcher m_FollowLeaderWatcher;
    IObjRW* m_FollowerScratch[AI_FORMATION_FOLLOWER_CAPACITY] = {};
    // In radians.
    float m_FormationNarrowAngle;
    float m_FormationWideAngle;
    WorldObjectID m_OrderEntranceRingID;
    WorldObjectID m_OrderNextRingID;
    // The jump gate or hole that the leader has taken.
    WorldObjectID m_LeaderExitGateID;
    // What the leader docks with.
    WorldObjectID m_LeaderDockTargetID;
    float m_OrderSpawnOffset;
    unsigned char m_OrderPending;
    unsigned char m_LeaderExitGateIDValid;
    unsigned char m_LeaderDockTargetIDValid;
    unsigned char m_BreakingFormation;
    unsigned char m_LeaderHasForcedOrder;
    unsigned char m_OrderMidLane;
    unsigned char m_ForceAttackFormation;
    unsigned char m_BreakApartNotified;
    unsigned char m_LeaderSuppressed;      // the ship acts as if it had no leader
    unsigned char m_ReleaseRequested;

public:
    FormationLeaderState();
    ~FormationLeaderState();

    // dt is in seconds.
    void Update(float dt);

    void SetFormationLeader(IObjRW const* target);
    void SetFollowLeader(IObjRW const* target);
    void SyncFormationLeader();

    // The follow leader, or else the formation leader. Null for none.
    IObjRW* GetCurrentLeader() const;

    // Until the next SetFormationLeader or SetFollowLeader.
    void SuppressCurrentLeader();

    bool IsIDAmongOwnerFormationFollowers(WorldObjectID wantedID);

    void SetLeaderDockTargetID(WorldObjectID value, unsigned char flag);

    // False for none; out then stays as it is.
    unsigned char TryGetLeaderDockTargetID(WorldObjectID* out) const;

    void SetDirectiveOrder(unsigned char orderPending, WorldObjectID entranceRingID, WorldObjectID nextRingID,
                           unsigned char midLane, float spawnOffset);
    void GetDirectiveOrder(FollowerDirectiveOrder* out) const;

    // 0 for none.
    void SetLeaderExitGateID(WorldObjectID value);

    // False for none; out then stays as it is.
    bool TryGetLeaderExitGateID(WorldObjectID* out) const;

    // Null for none.
    IObjRW* GetFormationLeader() const;

    // Null for none.
    IObjRW* GetFollowLeader() const;

    bool MustHoldFormation() const;
    bool IsWithinFormationExitTime() const;

    void SetForceAttackFormation(unsigned char value);

    // The followers may attack in formation again after delay seconds.
    void NotifyLeaderBreakApart(float delay);
    void NotifyLeaderRegroup();

    // Asks for the end of the formation.
    int RequestRelease();

    // False without followers.
    bool ComputeFormationFollowerEnvelope(FormationFollowerEnvelope* out);

    SystemManager* GetOwner() const { return m_Owner; }
    void SetOwner(SystemManager* value) { m_Owner = value; }
    BaseWatcher const& GetFormationLeaderWatcher() const { return m_FormationLeaderWatcher; }
    BaseWatcher& GetFormationLeaderWatcher() { return m_FormationLeaderWatcher; }
    BaseWatcher const& GetFollowLeaderWatcher() const { return m_FollowLeaderWatcher; }
    BaseWatcher& GetFollowLeaderWatcher() { return m_FollowLeaderWatcher; }
    bool LeaderHasForcedOrder() const { return m_LeaderHasForcedOrder == 1; }
    bool IsLeaderSuppressed() const { return m_LeaderSuppressed != 0; }

private:
    // The angular speed in rad/s of a leader that waits for its followers.
    float GetWaitingLeaderTurnRate(float minFollowerAngularSpeed, float minAlignCos) const;
    void ClearLeaderStateBytes();
    // Drops the orders of the old leader, unless the watched one stays.
    void ForgetOldLeader(BaseWatcher const& leaderWatcher, IObjRW const* newLeader);
};

class SystemManager
{
public:
    SystemManager();
    ~SystemManager();

    // Null if the ship is gone. Do not keep the pointer.
    IObjRW* OwnerObject() const { return WatchedObject(Watcher); }

    IBehaviorManager* Owner;
    BaseWatcher Watcher;
    IObjDB* ObjectDB;
    // The values of the leader are in use, see LeaderMakesMeTougher.
    unsigned char LeaderParamsBorrowed;
    ThrustManager Thrust;

    AITargetList TargetList;
    DamageTimers DamageReactions;
    SystemManagerGunGroupManager GunGroups;
    FormationLeaderState FormationLeaders;
    TargetManager Targeting;
    SystemManager* TractorOwner;
    BaseWatcher TractorTargetWatcher;
    unsigned short TractorEquipID;

    CRepairManager Repair;

    // The ship itself.
    AITarget SelfTarget;

    pub::AI::Personality PersonalityData;

    // Also empties the list of targets.
    void SetObjectDB(IObjDB* objectDB);

    void ClearFormationLeaderWatcherIfTarget(WorldObjectID targetID);

    void NotifyPersonalityChanged();

    // Always true, also without a ship. Thrust, guns, formation and repair then have no owner.
    bool Init(IObjRW const* object, IBehaviorManager* manager);

    void Update(float dt);
};
