// IObjAffect, the write access to an object, IObjRW, both accesses, and IObjInspectImpl, the read
// access to a CObject.
//
// Retail: Common.dll.

#pragma once

#include "Exports.h"

#include "Object.h"
#include "Equip.h"
// SystemManager.h includes this header, so it can see only what stands above its #include line
// below.

#include <cstddef>

class SystemManager;
class PathfindManager;

#include "IObjInspect.h"
#include "Ship.h"

// The object of a watcher's target. Null for null.
inline IObjRW* ObjRwFromWatchable(void* watchableSubObject);

inline IObjRW* ObjRwFromWatchable(CWatchable const* watchable);

// The object that watcher watches, or null.
inline IObjRW* WatchedObject(BaseWatcher const& watcher)
{
    return ObjRwFromWatchable(watcher.Target());
}

// See the start of this file.
#include "SystemManager.h"

// object is an IObjRW.
inline IObjInspect const* ObjInspectOf(void const* object)
{
    return static_cast<IObjInspect const*>(object);
}

// The results of IObjInspect and IObjAffect. -1 and -4 have several meanings and stay numbers.
enum ObjResult
{
    // The equipment, the hardpoint or another thing does not exist.
    OBJ_RESULT_NOT_FOUND = -2,
    // The object or the equipment is of another class.
    OBJ_RESULT_NOT_SUPPORTED = -3,
    // The object refuses a request in its present state. The getters return -5 for missing data.
    OBJ_RESULT_REFUSED = -5,
};

enum RequestEventType : int
{
    REQUEST_EVENT_DOCK = 0,
    REQUEST_EVENT_FORMATION = 1,
    REQUEST_EVENT_TRADELANE = 2,
};

// The client ignores the two GOTO notices and CRUISE_BLOCKED.
enum ShipVoiceNotice
{
    SHIP_VOICE_DOCK_TOO_FAR = 0,
    SHIP_VOICE_TRADE_LANE_DISRUPTED = 1,
    SHIP_VOICE_GOTO_TARGET_MOVING = 2,
    SHIP_VOICE_GOTO_TARGET_LOST = 3,
    SHIP_VOICE_CRUISE_BLOCKED = 4,
    SHIP_VOICE_FORMATION_LOST = 5,
};

// A request that no client has sent, for example from the AI.
constexpr GameClientID NO_SOURCE_CLIENT = (GameClientID)-1;

// The write access to an object. The functions that return int return an ObjResult, 0 for success.
struct IObjAffect
{
    // Receives the answer to a RequestEvent. The callback must exist until then. After false it is
    // dropped.
    struct CRequestCB  // retail: RequestCB
    {
        virtual bool OnResult(RequestEventType requestType, int response, int extra) = 0;
    };

    // The server and the client have their own implementations.
    //
    // sourceClient is the player who sent the request, NO_CLIENT_ID for the server itself or
    // NO_SOURCE_CLIENT for the AI. The server does not send the result to that player again. In
    // single player his client has already changed the object, which both sides share, so the server
    // only sends the notice. For the client NO_SOURCE_CLIENT and its own id are local requests.

    virtual int SetThrottle(float throttle) = 0;

    virtual int SetAxisThrottle(Vector const& axisThrottle) = 0;

    virtual int SetNudgeVec(Vector const& nudgeVec) = 0;

    virtual int SetStrafeDir(StrafeDir dir) = 0;
    // Also switches the engine on.

    virtual FormationRtype SetFormationLeader(IObjRW const* leader) = 0;
    // The server also reports the leader and the offset to the player.

    virtual FormationRtype SetFormationOffset(Vector const& offset) = 0;

    virtual FormationRtype AddFormationFollower(IObjRW* follower) = 0;
    virtual FormationRtype RemoveFormationFollower(IObjRW const* follower) = 0;
    virtual int GetFormationFollowerCount() const = 0;
    virtual FormationRtype SetFollowLeader(IObjRW* leader) = 0;
    virtual FormationRtype SetFollowOffset(Vector const& offset) = 0;
    virtual FormationRtype AddFollowFollower(IObjRW* follower) = 0;
    virtual FormationRtype RemoveFollowFollower(IObjRW const* follower) = 0;

    virtual int FireWeapons(unsigned short const* equipIDs, unsigned count, Vector const* targetPos,
                        GameClientID sourceClient) = 0;
    // Without targetPos the launchers fire along their barrels.

    virtual int JettisonCargo(unsigned short equipID, int count, GameClientID sourceClient) = 0;

    virtual int TractorAll(unsigned short const* equipID, std::vector<IObjRW*> const& targets,
                        GameClientID sourceClient) = 0;
    // OBJ_RESULT_NOT_FOUND if equipID is no tractor beam, -4 if no target is accepted.

    virtual int TractorSingle(unsigned short const* equipID, IObjRW const* target, GameClientID sourceClient) = 0;

    virtual int SetGunTarget(unsigned short const* equipID, IObjRW* target, unsigned short subTarget,
                        GameClientID sourceClient) = 0;

    virtual int SetTarget(IObjRW* target, unsigned short subTarget, GameClientID sourceClient) = 0;

    virtual int ToggleItem(unsigned short const* equipID, bool activate, GameClientID sourceClient) = 0;

    virtual int ToggleCruise(bool engage, bool instant, GameClientID sourceClient) = 0;

    virtual int ToggleThrusters(bool activate, GameClientID sourceClient) = 0;

    virtual int UseItem(unsigned short equipID, unsigned count, GameClientID sourceClient) = 0;
    // Removes count units of cargo, or all if there are fewer.

    virtual int RequestEvent(RequestEventType requestType, WorldObjectID const* targetID, WorldObjectID const* secondID,
                        bool noTimeout, CRequestCB* callback) = 0;
    // Only one request can be open at a time.

    // unusedValue is 0 for a dock or a trade lane and -1 for a formation; nothing reads it.
    virtual int RequestCancel(RequestEventType requestType, WorldObjectID const* targetID, int unusedValue) = 0;

    // The direction goes from entranceRing to secondRing. midLane starts at full speed.
    virtual int GoTradelane(IObjInspect const* entranceRing, IObjInspect const* secondRing,
                             bool midLane, float spawnOffset) = 0;

    virtual int StopTradelane() = 0;

    virtual int PlayShipVoice(int notice) = 0;
    // notice is a ShipVoiceNotice. The server does not support it.

    virtual int LaunchComplete(WorldObjectID baseObjID) = 0;
    // Ends the launch.

    virtual int JumpInComplete(StarSystemID systemID) = 0;
    // Ends the jump and the invincibility.
};

// The access to an object that the AI and the game rules use. Watchers can watch it.
struct IObjRW : IObjInspect, IObjAffect, CWatchable
{
};

// objRw is an IObjRW. Null for null.
inline IObjAffect* ObjAffectOf(void* objRw)
{
    return static_cast<IObjRW*>(objRw);
}

inline IObjRW* ObjRwFromWatchable(void* watchableSubObject)
{
    return static_cast<IObjRW*>(static_cast<CWatchable*>(watchableSubObject));
}

inline IObjRW* ObjRwFromWatchable(CWatchable const* watchable)
{
    return static_cast<IObjRW*>(const_cast<CWatchable*>(watchable));
}

inline bool IsLiveWatchable(CWatchable const* target)
{
    return target != nullptr;
}

inline bool IsWatcherLive(BaseWatcher const& watcher)
{
    return IsLiveWatchable(watcher.Target());
}

inline void CShip::SetFormationLeader(IObjRW const* leader)
{
    m_FormationLeader.Set(leader);
}

// The read access to a CObject, which the CBase part holds.
struct COMMON_API IObjInspectImpl : public IObjRW, public CBase
{
    IObjInspectImpl();
    virtual ~IObjInspectImpl();

    int GetToughness() const override;  // retail: get_toughness
    Vector const& GetPosition() const override;  // retail: get_position
    Vector GetVelocity() const override;  // retail: get_velocity
    Vector GetAngularVelocity() const override;  // retail: get_angular_velocity
    Transform const& GetTransform() const override;  // retail: get_transform
    Matrix const& GetOrientation() const override;  // retail: get_orientation
    long GetIndex() const override;  // retail: get_index
    WorldObjectID const GetID() const override;  // retail: get_id
    int GetGoodID(TradeGoodID& outID) const override;  // retail: get_good_id
    // retail: get_archetype_extents
    int GetArchetypeExtents(Vector& minimum, Vector& maximum) const override;
    float GetMass() const override;  // retail: get_mass
    // retail: get_physical_radius
    int GetPhysicalRadius(float& radius, Vector& center) const override;
    int GetStatus(float& health) const override;  // retail: get_status
    int GetStatus(float& hitPts, float& maxHitPts) const override;  // retail: get_status
    int GetShieldStatus(float& health, bool& active) const override;  // retail: get_shield_status
    // retail: get_shield_status
    int GetShieldStatus(float& curHealth, float& maxHealth, bool& active) const override;
    int GetData(void const*& outData) const override;  // retail: get_data
    // retail: get_time_to_accelerate
    float GetTimeToAccelerate(float from, float to, float dt,
                                 ThrustEquipType type) const override;
    // retail: get_distance_travelled
    float GetDistanceTravelled(float speed, float dt, float accel,
                                 ThrustEquipType type) const override;
    // retail: get_initial_speed_to_coast_distance
    float GetInitialSpeedToCoastDistance(float speed, bool stop) const override;
    float GetSpeed(float throttle, ThrustEquipType type) const override;  // retail: get_speed
    // retail: get_projected_throttle
    float GetProjectedThrottle(float speed, ThrustEquipType type) const override;
    // retail: get_time_to_accelerate_angularly
    float GetTimeToAccelerateAngularly(float from, float to, float dt) const override;
    // retail: get_time_to_accelerate_angularly
    float GetTimeToAccelerateAngularly(float from, float to, float dt,
                                            float maxSpeed) const override;
    // retail: get_angular_distance_travelled
    float GetAngularDistanceTravelled(float throttle, float fromAngVel, float time) const override;
    // retail: get_angular_distance_travelled
    float GetAngularDistanceTravelled(float pitchThrottle, float yawThrottle,
                                          float fromAngVel, float time) const override;
    // retail: get_angular_speed_XY
    float GetAngularSpeedXY(float pitchThrottle, float yawThrottle) const override;
    // retail: get_projected_axis_throttle_XY
    float GetProjectedAxisThrottleXY(float speed) const override;
    // retail: get_projected_axis_throttle_Z
    float GetProjectedAxisThrottleZ(float speed) const override;
    float GetAngularSpeedZ(float rollThrottle) const override;  // retail: get_angular_speed_Z
    float GetMaxBankAngle() const override;  // retail: get_max_bank_angle
    int GetThrottle(float& outThrottle) const override;  // retail: get_throttle
    int GetAxisThrottle(Vector& outThrottle) const override;  // retail: get_axis_throttle
    int GetNudgeVec(Vector& outVec) const override;  // retail: get_nudge_vec
    int GetStrafeDir(StrafeDir& outDir) const override;  // retail: get_strafe_dir
    int AreThrustersActive(bool& outActive) const override;  // retail: are_thrusters_active
    int IsCruiseActive(bool& outActive) const override;  // retail: is_cruise_active
    // retail: is_cruise_active
    int IsCruiseActive(bool& outCruise, bool& outCharging) const override;
    int GetTarget(IObjRW*& outTarget) const override;  // retail: get_target
    int GetRank(Uint& outRank) const override;  // retail: get_rank
    int GetAffiliation(ReputationGroupID& outAffil) const override;  // retail: get_affiliation
    int GetType(Uint& outType) const override;  // retail: get_type
    int GetBase(UniverseBaseID& outBase) const override;  // retail: get_base
    int GetDockTarget(UniverseBaseID& outDock) const override;  // retail: get_dock_target
    int GetZoneProps(unsigned long& outProps) const override;  // retail: get_zone_props
    float GetScannerInterference() const override;  // retail: get_scanner_interference
    int GetPower(float& outPower) const override;  // retail: get_power
    int GetReputation(float& outRep, ReputationGroupID const& groupID) const override;  // retail: get_reputation
    // retail: get_attitude_towards
    int GetAttitudeTowards(float& outAtt, IObjInspect const* other) const override;
    // retail: get_attitude_towards_symmetrical
    int GetAttitudeTowardsSymmetrical(float& outAtt, IObjInspect const* other,
                                          float& outReverse) const override;
    bool IsPlayer() const override;  // retail: is_player
    // retail: get_hardpoint
    int GetHardpoint(char const* name, Vector* pos, Matrix* orient) const override;
private:
    // retail: find_equipment
    int FindEquipment(CEquip const*& outEquip, unsigned short const& equipID) const;

public:
    // retail: find_equipment
    int FindEquipment(unsigned short* const buf, Uint maxCount, Uint typeMask) const override;
    // retail: get_equipment_status
    int GetEquipmentStatus(EquipStatus& outStatus, unsigned short const& id) const override;
    // retail: get_equipment_val
    int GetEquipmentVal(EquipmentVal& outVal, unsigned short const& id,
                           EquipmentValType type, float param) const override;
    // retail: can_point_at
    int CanPointAt(bool& outCanPoint, unsigned short const& equipID,
                      Vector const& point, float angle) const override;
    // retail: is_pointing_at
    int IsPointingAt(bool& outIsPointing, unsigned short const& equipID,
                       float angle) const override;
    // retail: get_tgt_lead_fire_pos
    int GetTgtLeadFirePos(unsigned short const& equipID, Vector& outPos) const override;
    int GetSubtarget(unsigned short& outSub) const override;  // retail: get_subtarget
    // retail: get_subtarget_center_of_mass
    int GetSubtargetCenterOfMass(Vector& outCenter) const override;
    Vector GetCenterOfMass() const override;  // retail: get_center_of_mass
    // retail: get_sub_obj_center_of_mass
    int GetSubObjCenterOfMass(unsigned short subID, Vector& outCenter) const override;
    bool IsTargetable() const override;  // retail: is_targetable
    // retail: get_scanlist
    int GetScanlist(ScanList const*& outList, Uint typeMask, bool keepCache) const override;
    int GetHoldLeft(float& outHold) const override;  // retail: get_hold_left
    CObject const* Cobject() const override;  // retail: cobject
    bool HasDockHardpoints() const override;  // retail: has_dock_hardpoints
    // retail: get_dock_hardpoints
    int GetDockHardpoints(int index, TerminalType* type, Transform* xformA,
                             Transform* xformB, Transform* xformC,
                             float* distance) const override;
    // retail: enumerate_subtargets
    int EnumerateSubtargets(CSubtargetEnumerator* subtargetEnumerator) const override;
    // retail: enumerate_cargo
    int EnumerateCargo(CCargoEnumerator* cargoEnumerator) const override;
    int ScanCargo(IObjRW* scanner, EquipDescVector& outCargo) const override;  // retail: scan_cargo
    int GetFormationOffset(Vector& outOffset) const override;  // retail: get_formation_offset
    int GetFormationLeader(IObjRW*& outLeader) const override;  // retail: get_formation_leader
    int GetFollowOffset(Vector& outOffset) const override;  // retail: get_follow_offset
    int GetFollowLeader(IObjRW*& outLeader) const override;  // retail: get_follow_leader
    // retail: generate_follow_offset
    bool GenerateFollowOffset(IObjInspect const* leader, Transform& outXform) const override;
    int GetBehaviorID() const override;  // retail: get_behavior_id
    // retail: get_formation_followers
    int GetFormationFollowers(IObjRW** const outFollowers, Uint maxCount) const override;
    int GetAtmosphereRange(float& outRange) const override;  // retail: get_atmosphere_range
    int IsUsingTradelane(bool* outUsing) const override;  // retail: is_using_tradelane
    // retail: get_lane_start
    int GetLaneStart(IObjInspect const* ring, IObjInspect const*& outLane,
                       Vector& outStart, Vector& outDirection) const override;
    // retail: get_lane_direction
    int GetLaneDirection(Transform const& xform, bool* outDir) const override;
    int GetRingSide(Transform const& xform, bool* outSide) const override;  // retail: get_ring_side
    int TraverseRings(WorldObjectID& outRing, bool forward) const override;  // retail: traverse_rings
    bool IsDying() const override;  // retail: is_dying

};
