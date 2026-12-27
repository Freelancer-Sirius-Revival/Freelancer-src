// IObjInspect, the read access to an object for the AI and the HUD, and its types.
//
// Retail: Common.dll, class IObjInspect.

#pragma once

#include "Exports.h"
#include "Object.h"
#include "Common/PubTypes.h"
#include "Common/StrafeDir.h"
#include "Common/UtilityEquip.h"
#include "Equip.h"

#include <cstddef>
#include <vector>

struct IStateGraph;

// What a directive asks of the behavior manager.
enum DirectiveInfoKind
{
    DIRECTIVE_INFO_CANCEL = 0,    // ends the current directive
    DIRECTIVE_INFO_BEHAVIOR = 1,
    DIRECTIVE_INFO_MANEUVER = 2,  // a maneuver of the player
};

// An order to the behavior manager.
struct IDirectiveInfo
{
    DirectiveInfoKind Kind;
    pub::AI::DirectivePriority Priority;
    // The behavior that the directive starts.
    unsigned BehaviorID;

    unsigned GetBehaviorID() const { return BehaviorID; }

    // Priority 0 is ALWAYS_EXECUTE of the mission scripts.
    bool IsAlwaysExecute() const { return Kind != DIRECTIVE_INFO_CANCEL && Priority == pub::AI::DIR_PRI_NONE; }
};

// The state of a piece of equipment.
struct EquipStatus
{
    unsigned char Flags;        // EQUIP_STATUS_FLAG_ bits
    unsigned EquipFlags;        // LAUNCHER_STATUS_ bits

    void InitBits();
};

unsigned char const EQUIP_STATUS_FLAG_ACTIVE = 0x01;
unsigned char const EQUIP_STATUS_FLAG_DESTROYED = 0x02;
unsigned char const EQUIP_STATUS_FLAG_DISABLED = 0x04;

// The bits of EquipStatus::EquipFlags for a launcher.
unsigned const LAUNCHER_STATUS_REFIRE_ELAPSED = 0x02;
unsigned const LAUNCHER_STATUS_INSUFFICIENT_AMMO = 0x04;
unsigned const LAUNCHER_STATUS_POWER_NEEDS_MET = 0x08;

// The value that GetEquipmentVal returns. Float unless noted.
enum EquipmentValType
{
    EQUIP_VAL_POWER_DRAW = 0,          // the charge rate for a power plant
    EQUIP_VAL_HULL_DAMAGE_PER_FIRE = 1,  // all barrels
    EQUIP_VAL_REFIRE_DELAY = 2,
    EQUIP_VAL_AMMO_COUNT = 3,
    EQUIP_VAL_CAPACITY = 4,
    EQUIP_VAL_RANGE = 5,
    EQUIP_VAL_MUNITION_KIND = 6,       // IntValue, an EquipMunitionKind
    EQUIP_VAL_CARGO_SCAN_RANGE = 7,
    EQUIP_VAL_MUZZLE_VELOCITY = 8,
    EQUIP_VAL_AUTO_TURRET = 9,         // Flag
    EQUIP_VAL_SEEKER = 0xA,           // Flag
    EQUIP_VAL_TARGET_ID = 0xB          // IntValue, 0 without a target
};

enum EquipMunitionKind
{
    MUNITION_KIND_PLAIN = 0,
    MUNITION_KIND_SEEKER = 1,
    MUNITION_KIND_TORPEDO = 2,
    MUNITION_KIND_CRUISE_DISRUPTOR = 3,
};

// The type decides which member is set.
struct EquipmentVal
{
    union
    {
        float Value;
        int IntValue;
        unsigned char Flag;  // the other bytes stay as they are
    };
    unsigned short EquipID;
};

enum CancelRequestType
{
    CANCEL_NONE = 0,
    CANCEL_CURRENT = 1,
    CANCEL_ALL = 2
};

// Whether the player can use a maneuver. The HUD accepts all but EVAL_UNAVAILABLE. The AI uses
// BehaviorReadiness.
enum EvaluateResult
{
    EVAL_OK = 0,
    EVAL_AVAILABLE = 1,
    EVAL_UNAVAILABLE = 2
};

struct IObjRW;

// The read access to an object. The functions that return int return an ObjResult, 0 for success.
struct IObjInspect
{
    // Return true to go on.
    struct CCargoEnumerator  // retail: CargoEnumerator
    {
        virtual bool Enumerate(unsigned short const& id, Archetype::CEquipmentArchetype const* arch, int count) = 0;
    };
    struct CSubtargetEnumerator  // retail: SubtargetEnumerator
    {
        virtual bool EnumerateEquip(unsigned short id, unsigned type) = 0;
        virtual bool EnumerateSubpart(unsigned short id, unsigned collisionGroup) = 0;
    };
    virtual Vector const& GetPosition() const = 0;
    virtual Vector GetVelocity() const = 0;
    virtual Vector GetAngularVelocity() const = 0;
    virtual Transform const& GetTransform() const = 0;
    virtual Matrix const& GetOrientation() const = 0;
    virtual Vector GetCenterOfMass() const = 0;
    virtual int GetSubObjCenterOfMass(unsigned short subID, Vector& outCenter) const = 0;
    virtual long GetIndex() const = 0;
    virtual WorldObjectID const GetID() const = 0;
    virtual int GetGoodID(TradeGoodID& outID) const = 0;
    virtual int GetArchetypeExtents(Vector& minimum, Vector& maximum) const = 0;
    virtual int GetPhysicalRadius(float& radius, Vector& center) const = 0;
    virtual float GetMass() const = 0;
    virtual bool IsTargetable() const = 0;
    virtual bool IsDying() const = 0;
    virtual int GetStatus(float& hitPts, float& maxHitPts) const = 0;
    virtual int GetStatus(float& health) const = 0;
    // The sum of all shields. active belongs to the last one.
    virtual int GetShieldStatus(float& curHealth, float& maxHealth, bool& active) const = 0;
    virtual int GetShieldStatus(float& health, bool& active) const = 0;
    virtual int GetThrottle(float& outThrottle) const = 0;
    virtual int GetAxisThrottle(Vector& outThrottle) const = 0;
    virtual int GetNudgeVec(Vector& outVec) const = 0;
    virtual int GetStrafeDir(StrafeDir& outDir) const = 0;
    // Cruise is also active while the engine charges.
    virtual int IsCruiseActive(bool& outCruise, bool& outCharging) const = 0;
    virtual int IsCruiseActive(bool& outActive) const = 0;
    virtual int AreThrustersActive(bool& outActive) const = 0;
    virtual int GetAttitudeTowards(float& outAtt, IObjInspect const* other) const = 0;
    virtual int GetAttitudeTowardsSymmetrical(float& outAtt, IObjInspect const* other,
                                                  float& outReverse) const = 0;

    virtual int GetReputation(float& outRep, ReputationGroupID const& groupID) const = 0;
    virtual int GetTarget(IObjRW*& outTarget) const = 0;
    virtual int GetSubtarget(unsigned short& outSub) const = 0;
    virtual int GetSubtargetCenterOfMass(Vector& outCenter) const = 0;
    virtual int GetRank(Uint& outRank) const = 0;
    virtual int GetAffiliation(ReputationGroupID& outAffil) const = 0;
    virtual int GetType(Uint& outType) const = 0;
    virtual int GetBase(UniverseBaseID& outBase) const = 0;
    virtual int GetDockTarget(UniverseBaseID& outDock) const = 0;
    virtual int GetPower(float& outPower) const = 0;
    virtual int GetZoneProps(unsigned long& outProps) const = 0;
    virtual float GetScannerInterference() const = 0;
    virtual int GetHoldLeft(float& outHold) const = 0;
    virtual int EnumerateCargo(CCargoEnumerator* cargoEnumerator) const = 0;
    virtual int GetData(void const*& outData) const = 0;
    virtual int GetFormationOffset(Vector& outOffset) const = 0;
    virtual int GetFormationLeader(IObjRW*& outLeader) const = 0;
    virtual int GetFollowOffset(Vector& outOffset) const = 0;
    virtual int GetFollowLeader(IObjRW*& outLeader) const = 0;
    virtual bool IsPlayer() const = 0;
    virtual int GetHardpoint(char const* name, Vector* pos, Matrix* orient) const = 0;
    virtual bool HasDockHardpoints() const = 0;
    virtual int GetDockHardpoints(int index, TerminalType* type, Transform* xformA,
                                     Transform* xformB, Transform* xformC,
                                     float* distance) const = 0;

    virtual float GetTimeToAccelerate(float from, float to, float dt,
                                         ThrustEquipType type) const = 0;

    virtual float GetDistanceTravelled(float speed, float dt, float accel,
                                         ThrustEquipType type) const = 0;

    virtual float GetProjectedThrottle(float speed, ThrustEquipType type) const = 0;
    virtual float GetSpeed(float throttle, ThrustEquipType type) const = 0;
    virtual float GetInitialSpeedToCoastDistance(float speed, bool stop) const = 0;
    virtual float GetTimeToAccelerateAngularly(float from, float to, float dt) const = 0;
    virtual float GetTimeToAccelerateAngularly(float from, float to, float dt,
                                                    float maxSpeed) const = 0;

    virtual float GetAngularDistanceTravelled(float throttle, float fromAngVel, float time) const = 0;
    virtual float GetAngularDistanceTravelled(float pitchThrottle, float yawThrottle,
                                                  float fromAngVel, float time) const = 0;

    virtual float GetAngularSpeedXY(float pitchThrottle, float yawThrottle) const = 0;
    virtual float GetAngularSpeedZ(float rollThrottle) const = 0;
    virtual float GetProjectedAxisThrottleXY(float speed) const = 0;
    virtual float GetProjectedAxisThrottleZ(float speed) const = 0;
    virtual float GetMaxBankAngle() const = 0;
    // The scanner owns the list. Without keepCache it scans again.
    virtual int GetScanlist(ScanList const*& outList, Uint typeMask, bool keepCache) const = 0;
    virtual int GetTgtLeadFirePos(unsigned short const& equipID, Vector& outPos) const = 0;
    virtual int IsPointingAt(bool& outIsPointing, unsigned short const& equipID,
                               float angle) const = 0;

    virtual int CanPointAt(bool& outCanPoint, unsigned short const& equipID,
                              Vector const& point, float angle) const = 0;

    virtual int FindEquipment(unsigned short* const buf, Uint maxCount, Uint typeMask) const = 0;
    virtual int GetEquipmentStatus(EquipStatus& outStatus, unsigned short const& id) const = 0;
    virtual int GetEquipmentVal(EquipmentVal& outVal, unsigned short const& id,
                                   EquipmentValType type, float param) const = 0;

    virtual int ScanCargo(IObjRW* scanner, EquipDescVector& outCargo) const = 0;
    virtual int EnumerateSubtargets(CSubtargetEnumerator* subtargetEnumerator) const = 0;
    // True towards next_ring, for an approach from the +Z side of the ring's physical centre.
    virtual int GetLaneDirection(Transform const& xform, bool* outDir) const = 0;
    // True on the +Z side of the ring's model origin.
    virtual int GetRingSide(Transform const& xform, bool* outSide) const = 0;
    virtual int TraverseRings(WorldObjectID& outRing, bool forward) const = 0;
    virtual int IsUsingTradelane(bool* outUsing) const = 0;
    // Without outLane the direction comes from the nearer side. If the next ring is missing, the
    // other direction is used.
    virtual int GetLaneStart(IObjInspect const* ring, IObjInspect const*& outLane,
                               Vector& outStart, Vector& outDirection) const = 0;

    virtual bool GenerateFollowOffset(IObjInspect const* leader, Transform& outXform) const = 0;
    virtual int GetAtmosphereRange(float& outRange) const = 0;
    virtual int GetToughness() const = 0;
    virtual int GetBehaviorID() const = 0;
    // Returns the number of all followers, which can be higher than maxCount.
    virtual int GetFormationFollowers(IObjRW** const outFollowers, Uint maxCount) const = 0;
    virtual CObject const* Cobject() const = 0;
};

// Exported by Common.dll (IObjInspectImpl.cpp).
#ifndef COMMON_EXPORTS
extern template class COMMON_API std::vector<IObjInspect*>;
#endif
