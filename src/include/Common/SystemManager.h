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
#include "Common/IBehaviorManager.h"
#include "Common/TargetManager.h"

#include <cstddef>
#include <list>
#include <vector>

class SystemManager;
class IBehaviorManager;
struct IObjDB;
struct IObjInspect;

// A possible target. The values are read at the first use and stay for one update.
struct AITarget
{
    // From -1 to 1. Up to -0.6 or -0.2 counts as hostile, depending on the caller. 0 if it is not
    // known.
    float CachedAttitude;
    float CachedReverseAttitude;

    unsigned CachedFlags;

    Vector CachedPos;
    float CachedRadius;

    unsigned char AttitudeValid;
    unsigned char FlagsValid;
    unsigned char PosValid;

    // AttitudeRefIface is the ship whose attitude counts, Iface this object.
    IObjInspect* AttitudeRefIface;
    IObjInspect* Iface;

    // Also forgets the stored values.
    void Init(IObjInspect const* newAttitudeRef, IObjInspect const* newIface);

    unsigned GetFlags();

    void RefreshPos();

    // The first is the attitude of the ship towards this object.
    void GetCachedAttitudes(float* outAttitude, float* outReverseAttitude);
};

// Any other value has no effect.
enum ThrottleMode
{
    THROTTLE_MODE_ENGINE = 0,   // -1 to 1, ends cruise
    THROTTLE_MODE_CRUISE = 2,   // 0 to 1.2, can start cruise
};

// The engines of an AI ship: throttle, cruise, thruster and nudge.
struct ThrustManager
{
    SystemManager* Owner;

    float MaxThrottle;

    // The last value that the ship has got.
    Vector AxisThrottle;

    unsigned char CruiseEngaged;

    // Off while something is in the way. Cruise is then not possible.
    unsigned char CruiseUnobstructed;

    unsigned char EngineActive;

    unsigned char AutoLevel;

    // Off for a player at first.
    unsigned char AutoAvoidance;

    // Needs the ship. The constructor of SystemManager leaves these members without a value.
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

// Stays active for some time after a level has passed a limit.
struct SustainedThresholdTimer
{
    unsigned char Active;
    float TriggerThreshold;
    float Duration;             // in seconds
    float Accumulator;          // in seconds

    // Returns whether the timer is active.
    bool Update(float deltaTime, float level);
};

// What an AI ship knows about its surroundings: the objects in the range of its scanner, the damage
// it has taken and the missiles that follow it.
struct SystemManagerTimerTable
{
private:
    // Null before SystemManager::SetObjectDB.
    IObjDB* m_ObjectDB;

    SystemManager* m_Owner;

    // Without a working scanner the list stays empty.
    unsigned short m_ScannerEquipID;

    std::vector<AITarget> m_Targets;

    unsigned char m_Built;
    // Off: BuildAITargetList makes the list new at each call.
    unsigned char m_KeepCache;

    // Hull and shield. The limits of the timers are parts of it.
    float m_MaxCombinedHealth;
    // In hit points, falls over time.
    float m_DamageLevel;

public:
    enum TimerChannel : int
    {
        TIMER_EVADE_BREAK_DAMAGE = 0,
        TIMER_EVADE_DODGE_MORE_DAMAGE = 1,
        TIMER_BRAKE_REVERSE_DAMAGE = 2,
        TIMER_ENGINE_KILL_FACE_DAMAGE = 3,
        TIMER_AFTERBURNER_DAMAGE = 4,
        TIMER_ROLL_DAMAGE = 5,
        TIMER_FIRE_GUNS_DAMAGE = 6,
        TIMER_DROP_MINES_DAMAGE = 7,
        TIMER_FIRE_MISSILES_DAMAGE = 8,
        TIMER_BREAK_FORMATION_DAMAGE = 9,
        TIMER_BREAK_APART_FORMATION_DAMAGE = 10,
        TIMER_CHANNEL_COUNT = 11,
    };
private:
    SustainedThresholdTimer m_Timers[TIMER_CHANNEL_COUNT];

    float m_DecayScale;
    // The missiles that were fired at the ship, oldest first.
    std::list<BaseWatcher> m_LaunchedMissiles;
    // The missile that the ship reacts to.
    BaseWatcher m_BestCandidateWatcher;
    float m_MinMissileImpactTime;          // in seconds, FLT_MAX without a missile

public:
    IObjDB* GetObjectDB() const { return m_ObjectDB; }
    void SetObjectDB(IObjDB* value) { m_ObjectDB = value; }
    SystemManager* GetOwner() const { return m_Owner; }
    void SetKeepCache(unsigned char value) { m_KeepCache = value; }
    SustainedThresholdTimer const* GetTimers() const { return m_Timers; }
    // Null for none.
    IObjRW* GetBestCandidate() const { return WatchedObject(m_BestCandidateWatcher); }
    float GetMinMissileImpactTime() const { return m_MinMissileImpactTime; }

    bool IsEvadeBreakDamageTimerActive() const;
    bool IsEvadeDodgeMoreDamageTimerActive() const;
    bool IsBrakeReverseDamageTimerActive() const;
    bool IsEngineKillFaceDamageTimerActive() const;
    bool IsAfterburnerDamageTimerActive() const;
    bool IsRollDamageTimerActive() const;

    // Null for none.
    IObjRW* FindVerifiedObject(unsigned const* id) const;

    // The docking ring of a planet. Null for none.
    IObjRW* FindObjectDockingAtBase(IObjInspect const* baseIface) const;

    // maxAngle is in radians, maxRange in metres.
    bool HasHostileInMineCone(float maxAngle, float maxRange);

    // False without a working scanner.
    bool GetOwnScanList(ScanList const*& outList, unsigned filterMask);

    void Construct();

    // source is a BehaviorMissileLaunchedEvent.
    void AppendTimerListEntry(void* source);

    void AccumulateTimerLevel(void* eventData);

    bool HasMissileReactionTarget() const;

    // False without a ship or a scanner.
    bool Arm(SystemManager* owner);

    // Always true.
    bool RefreshTimerThresholdsFromPersonality();

    // m_MinMissileImpactTime is the shortest time of all updates, until no missile follows the ship
    // any more.
    void UpdateCandidateScan(float deltaTime);

    // deltaTime is in seconds.
    void Update(float deltaTime);

    // The nearest object that the ship hits if it flies on. Null for none.
    // typeMask has OBJ_ types.
    IObjInspect* FindClosestObstacleToAvoid(unsigned excludeID, unsigned typeMask);

    bool IsMissileWithinEvadeBreakTime() const;
    bool IsMissileWithinEvadeSlideTime() const;
    bool IsMissileWithinEvadeAfterburnTime() const;

    // The next BuildAITargetList makes it new.
    void ResetAITargetList();

    // The objects in the range of the scanner. Returns the old list if it is still good or if there
    // is no working scanner.
    std::vector<AITarget>& BuildAITargetList();

    // The distance of the nearest hostile ship that is behind the owner and has it as its target,
    // but not a player. FLT_MAX for none.
    float GetClosestTrailingShipDistance();

    // The nearest hostile ship within 100,000 metres, or null. maxClearance limits the distance
    // between the two ships, a negative value means no limit.
    IObjInspect* FindClosestHostileTarget(float maxClearance);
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

    unsigned short HardpointID;
    unsigned char AutoTurret;
    unsigned char SeekerMunition;
    unsigned char FireTick;        // whether the gun fires in this update
    int MunitionKind;
    float BurstTime;                // in seconds
    float NoBurstTime;              // in seconds
    float FireInterval;
    float Phase;                    // in seconds; below 0 the gun waits
};

// Whether something is between a gun and its target. A ray for each gun in each update would cost
// too much.
struct LauncherFireCacheSlot
{
    unsigned char InUse;
    unsigned TargetID;
    unsigned short HardpointID;
    float Age;                      // in seconds
    float RefreshTimer;             // in seconds
    unsigned char NeedsRefresh;
    unsigned char Blocked;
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
    enum : int
    {
        LAUNCHER_CAN_FIRE = 1,
        LAUNCHER_NO_AMMO = 4,
        LAUNCHER_OUT_OF_RANGE = 5,
        LAUNCHER_LINE_OF_FIRE_BLOCKED = 7,
    };

    SystemManager* m_Owner;
    BaseWatcher m_TargetWatcher;
    // Always 0.
    unsigned m_TargetType;
    Vector m_AimOffset;                   // in the space of the target
    // In seconds. The point is chosen again when it runs out.
    float m_AimRefreshTimer;
    float m_CruiseHeldTime;               // in seconds, how long the target cruises
    float m_ScanTimer;
    float m_ScanPeriod;
    GunGroupSlot m_Guns[GUN_GROUP_CAPACITY];
    int m_GunCount;
    GunGroupSlot m_MineDroppers[GUN_GROUP_CAPACITY];
    int m_MineDropperCount;

    float m_GunFireIntervalTime;
    float m_GunFireIntervalVariance;
    float m_AutoTurretIntervalTime;
    float m_GunFireBurstIntervalTime;
    float m_GunFireBurstIntervalVariance;
    float m_GunFireNoBurstIntervalTime;
    float m_AutoTurretBurstIntervalTime;
    float m_AutoTurretNoBurstIntervalTime;
    float m_AutoTurretBurstIntervalVariance;
    float m_MissileLaunchIntervalTime;
    float m_MissileLaunchIntervalVariance;
    float m_MissileLaunchConeAngle;
    float m_MissileLaunchRange;
    float m_MineLaunchConeAngle;
    float m_GunFireAccuracyConeAngle;
    // In metres, from the gun with the longest range.
    float m_GunRange;
    int m_FireAllGuns;                       // from "fire_style"
    float m_WideConeAngle;                    // in radians
    unsigned char m_Enabled;
    LauncherFireCacheSlot m_LineOfFireCache[LINE_OF_FIRE_CACHE_CAPACITY];
    CmDropperWatcher m_CmDroppers;

public:

    void Init(SystemManager* owner);

    bool BindCmDroppers(SystemManager* owner) { return m_CmDroppers.Bind(owner); }
    void UpdateCmDroppers(float dt) { m_CmDroppers.Update(dt); }
    void SetEnabled(unsigned char value) { m_Enabled = value; }

    // Null for none.
    IObjRW* CurrentTarget() const;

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
    bool IsLineOfFireBlocked(IObjRW* target, unsigned short hardpointID);

    int CanFireLauncherAtTarget(unsigned short hardpointID, IObjRW* target, float rangeThreshold);

    // In world space, with a random error of up to spreadAngle radians.
    void ComputeLeadFirePosition(Vector* outPos, IObjRW* target, unsigned char useDirectAim,
                                 float spreadAngle, unsigned short subtargetID);

    // The result of the last gun.
    int UpdateGunFireState();

    int UpdateMissileFireState();

    // Only above a speed of 20, after damage or with an enemy behind the ship.
    unsigned UpdateMineDropState();

    void DropAllMines();

    // False without a gun.
    bool ComputeGunRangeStats(float* outAverage, float* outMax);

    // A follower takes the values of its leader if LeaderMakesMeTougher is set.
    bool RefreshFromPersonality();

    bool HasReadyWeaponSlot();

    bool RunFireControlTick(IObjRW* target);

    void Construct();
};

#include "RepairManager.h"

// What a ship knows about its formation leader.

// The limits of a formation, so that all followers can keep up. Set the three floats to 0 before
// the call.
struct FormationFollowerEnvelope
{
    float Speed;
    float Throttle;
    float AngularSpeed;
    unsigned char CruiseAllowed;
};

// The trade lane of the leader.
struct FollowerDirectiveOrder
{
    unsigned int EntranceRingID;
    unsigned int NextRingID;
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
    SystemManager* m_Owner;
    BaseWatcher m_FormationLeaderWatcher;
    BaseWatcher m_FollowLeaderWatcher;
    IObjRW* m_FollowerScratch[AI_FORMATION_FOLLOWER_CAPACITY];
    // In radians.
    float m_FormationNarrowAngle;
    float m_FormationWideAngle;
    unsigned m_OrderEntranceRingID;
    unsigned m_OrderNextRingID;
    // The jump gate or hole that the leader has taken.
    unsigned m_LeaderExitGateID;
    // What the leader docks with.
    unsigned m_LeaderDockTargetID;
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

    void SetFormationLeader(IObjRW* target);
    void SetFollowLeader(IObjRW* target);
    void SyncFormationLeader();

    // The follow leader, or else the formation leader. Null for none.
    IObjRW* GetCurrentLeader() const;

    // Until the next SetFormationLeader or SetFollowLeader.
    void SuppressCurrentLeader();

    bool IsIDAmongOwnerFormationFollowers(unsigned wantedID);

    void SetLeaderDockTargetID(unsigned int value, unsigned char flag);

    // False for none; out then stays as it is.
    unsigned char TryGetLeaderDockTargetID(unsigned int* out) const;

    void SetDirectiveOrder(unsigned char orderPending, unsigned int entranceRingID, unsigned int nextRingID,
                           unsigned char midLane, float spawnOffset);
    void GetDirectiveOrder(FollowerDirectiveOrder* out) const;

    // 0 for none.
    void SetLeaderExitGateID(unsigned int value);

    // False for none; out then stays as it is.
    bool TryGetLeaderExitGateID(unsigned int* out) const;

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
    void ClearLeaderStateBytes();
    // Drops the orders of the old leader, unless the watched one stays.
    void ForgetOldLeader(BaseWatcher const& leaderWatcher, IObjRW* newLeader);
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

    SystemManagerTimerTable Timers;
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

    void ClearFormationLeaderWatcherIfTarget(int targetID);

    void NotifyPersonalityChanged();

    // Always true, also without a ship. Thrust, guns, formation and repair then have no owner.
    bool Init(IObjRW* object, IBehaviorManager* manager);

    void Update(float dt);
};
