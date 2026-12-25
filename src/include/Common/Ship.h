// CShip and ShipGunStats.
//
// Retail: Common.dll, class CShip.

#pragma once

#include "Common/ActionDB.h"
#include "Common/EqObj.h"
#include "Common/Steering.h"
#include "Common/StrafeDir.h"

// The active guns of a ship. Launchers of missiles and torpedoes count only for the Missile values.
struct COMMON_API ShipGunStats
{
    ShipGunStats()
        : ActiveGunCount(0)
        , AvgMuzzleVelocity(0.0f)
        , MaxMunitionRange(0.0f)
        , ActiveMissileCount(0)
        , MaxActiveMissileRange(0.0f)
    {
    }

    int ActiveGunCount;
    float AvgMuzzleVelocity;      // the average
    float MaxMunitionRange;
    int ActiveMissileCount;
    float MaxActiveMissileRange;

    void Clear()  // retail: clear
    {
        ActiveGunCount = 0;
        AvgMuzzleVelocity = 0.0f;
        MaxMunitionRange = 0.0f;
        ActiveMissileCount = 0;
        MaxActiveMissileRange = 0.0f;
    }
};

struct COMMON_API CShip : public CEqObj, public PhySys::CController
{
    struct CreateParms : CEqObj::CreateParms
    {
        unsigned GroupNameID;
        unsigned Rank;
        unsigned char UsingTradelane;
    };

    CShip();
    virtual ~CShip();

    CShip& operator=(const CShip&) = delete;

    virtual void Init(const CreateParms& parms);  // retail: init

protected:
    // retail: init_physics
    virtual void InitPhysics(const Vector& velocity, const Vector& angularVelocity);
    // retail: alloc_equip
    virtual CEquip* AllocEquip(unsigned short equipID, const Archetype::CEquipmentArchetype* arch,
                                bool missionFlag);

public:
    virtual unsigned GetName() const;  // retail: get_name
    virtual int Update(float dt, unsigned flags) override;  // retail: update
    // The hull plus the equipment that is not destroyed, for a player also the cargo.
    virtual float GetMass() const override;
    // Starts to open the bay and returns the seconds until it is open.
    double OpenBay();  // retail: open_bay
    // isTarget: targetShip now has this ship as its target, otherwise no longer.
    void NotifySetTarget(CShip* targetShip, bool isTarget);  // retail: notify_set_target
    // Starts the launch from a dock.
    void Launch(const IObjRW* dockObj, const CEqObj* baseObj, int dockPortIndex);  // retail: launch

    void SetThrottle(float throttleValue);  // retail: set_throttle
    void SetNudgeVec(const Vector& nudgeValue);  // retail: set_nudge_vec
    void SetStrafeDir(StrafeDir dir);  // retail: set_strafe_dir
    void SetSubTarget(unsigned short subTargetID);  // retail: set_sub_target

    void UseTradelane(bool useTradelane);  // retail: use_tradelane
    void StopTradelane();  // retail: stop_tradelane
    // Also asks the ships that follow this one to leave.
    void RequestExitTradelane();  // retail: request_exit_tradelane
    void SetTradelaneSpeed(float speed);  // retail: set_tradelane_speed
    const Vector& GetFollowOffset() const;  // retail: get_follow_offset
    void SetFollowOffset(const Vector& offset);  // retail: set_follow_offset

    void SetFollowLeader(IObjRW* leader);  // retail: set_follow_leader
    FormationRtype RemoveFollowFollower(const IObjRW* follower);  // retail: remove_follow_follower
    FormationRtype RemoveFormationFollower(const IObjRW* follower);  // retail: remove_formation_follower

private:
    void RecalculateFormationSpeed();  // retail: recalculate_formation_speed

public:
    // The next or previous enemy by distance. After the last one comes the first.
    IObjRW* NextEnemy();  // retail: next_enemy
    IObjRW* PreviousEnemy();  // retail: previous_enemy
    // In the order of the scanner's list, without asteroids.
    IObjRW* NextTarget(bool reverse);  // retail: next_target

private:
    // The object if it is a hostile ship or solar and not dying, else null.
    IObjRW* HostileScanCandidate(const BaseWatcher& entry);

public:
    // Removes the object from the lists of followers and of ships that target this one.
    bool LeavingSystemUpdate(const unsigned& leavingObjID);  // retail: leaving_system_update
    const Archetype::CShipArchetype* Shiparch() const;  // retail: shiparch

    static const float JETTISON_CLEARANCE_TIME;
    // The engine instance of the subtarget.
    long GetRenderableSubtarget() const;  // retail: get_renderable_subtarget

    bool IsCruiseActive() const;  // retail: is_cruise_active
    bool IsUsingTradelane() const;  // retail: is_using_tradelane
    bool AnyThrustersOn() const;  // retail: any_thrusters_on
    bool GetTgtLeadFirePos(Vector& outPos) const;  // retail: get_tgt_lead_fire_pos
    unsigned short GetSubTarget() const;  // retail: get_sub_target
    IObjRW* GetTarget() const;  // retail: get_target
    void SetTarget(IObjRW* newTarget);  // retail: set_target
    int GetFormationFollowerCount() const;  // retail: get_formation_follower_count
    // Returns the number of all followers, which can be higher than maxCount.
    // retail: get_formation_followers
    int GetFormationFollowers(IObjRW** const outFollowers, unsigned int maxCount);
    IObjRW* GetFollowLeader() const;  // retail: get_follow_leader
    Vector GetNudgeVec() const;  // retail: get_nudge_vec
    StrafeDir GetStrafeDir() const;  // retail: get_strafe_dir
    bool GetFarthestActiveGunRange(float& outRange) const;  // retail: get_farthest_active_gun_range
    const ShipGunStats& GetGunStats() const;  // retail: get_gun_stats
    double GetCargoHoldRemaining() const;  // retail: get_cargo_hold_remaining
    int GetRepairKitCapacityRemaining() const;  // retail: get_repair_kit_capacity_remaining
    int GetShieldBatteryCapacityRemaining() const;  // retail: get_shield_battery_capacity_remaining
    // retail: get_ammo_capacity_remaining
    int GetAmmoCapacityRemaining(unsigned equipClassType) const;
    // retail: get_ammo_capacity_remaining
    int GetAmmoCapacityRemaining(const Archetype::CEquipmentArchetype* arch) const;
    // retail: get_space_for_cargo_type
    int GetSpaceForCargoType(const Archetype::CEquipmentArchetype* cargoArch) const;
    const wchar_t* GetPilotName() const;  // retail: get_pilot_name
    bool IsLaunching() const;  // retail: is_launching
    bool IsJumping() const;  // retail: is_jumping
    bool IsEnemy(const IObjInspect* otherInspect) const;  // retail: is_enemy
    unsigned GetGroupName() const;  // retail: get_group_name
    // The number of fighters and freighters that have this ship as their target, hostile or not.
    int GetTargetedEnemyCount() const;  // retail: get_targeted_enemy_count
    FormationRtype AddFormationFollower(IObjRW* follower);  // retail: add_formation_follower
    FormationRtype AddFollowFollower(IObjRW* follower);  // retail: add_follow_follower
    // retail: generate_follow_offset
    bool GenerateFollowOffset(const IObjInspect* inspect, Transform& outOffset) const;
    unsigned GetTradelaneEntranceRing() const;  // retail: get_tradelane_entrance_ring
    // The last ring that the ship has passed, or the entrance ring.
    unsigned GetTradelaneExitRing() const;  // retail: get_tradelane_exit_ring
    float GetTradelaneSpeed() const;  // retail: get_tradelane_speed
    // From entranceRing towards secondRing. midLane starts at full speed. spawnOffset is not used.
    // retail: go_tradelane
    int GoTradelane(const IObjInspect* entranceRing, const IObjInspect* secondRing,
                     const IObjRW* tradelaneObj, bool midLane, float spawnOffset);
    // Moves the ship to this pose at full throttle.
    void AirlockIn(const Vector& pos, const Matrix& orient);  // retail: airlock_in
    // Starts to close the bay and returns the seconds until it is closed.
    float CloseBay();  // retail: close_bay
    // retail: jump_in
    void JumpIn(const IObjRW* jumpObj, const Vector& pos, const Matrix& orient, float duration);

private:
    // For one kind of thrust.
    // retail: collect_force_components
    void CollectForceComponents(float throttle, ThrustEquipType thrustType,
                                  float& outThrust, float& outLinearDrag) const;
    // retail: collect_angular_force_components
    void CollectAngularForceComponents(unsigned axis, float throttle,
                                          float& outTorque, float& outAngularDrag) const;

public:
    // With the drag of the zone.
    double GetLinearDrag() const;  // retail: get_linear_drag
    Vector GetAngularDrag() const;  // retail: get_angular_drag
    // In seconds, and so are the functions below. Speeds are in m/s, angular speeds in rad/s.
    // retail: get_time_to_accelerate
    float GetTimeToAccelerate(float throttle, float fromSpeed, float toSpeed,
                                 ThrustEquipType thrustType) const;
    // Around the z axis.
    // retail: get_time_to_accelerate_angularly
    float GetTimeToAccelerateAngularly(float throttle, float fromAngVel,
                                           float toAngVel) const;
    // Around the x and y axes.
    // retail: get_time_to_accelerate_angularly
    float GetTimeToAccelerateAngularly(float pitchThrottle, float yawThrottle,
                                           float fromAngVel, float toAngVel) const;
    // retail: get_distance_travelled
    float GetDistanceTravelled(float throttle, float fromSpeed, float time,
                                 ThrustEquipType thrustType) const;
    // The start speed for a coasting distance of speed metres. stop adds the engine's drag.
    // retail: get_initial_speed_to_coast_distance
    float GetInitialSpeedToCoastDistance(float speed, bool stop) const;
    float GetSpeed(float throttle, ThrustEquipType thrustType) const;  // retail: get_speed
    // retail: get_projected_throttle
    float GetProjectedThrottle(float speed, ThrustEquipType thrustType) const;
    float GetProjectedAxisThrottleXY(float speed) const;  // retail: get_projected_axis_throttle_XY
    float GetProjectedAxisThrottleZ(float speed) const;  // retail: get_projected_axis_throttle_Z
    // retail: get_angular_speed_XY
    float GetAngularSpeedXY(float pitchThrottle, float yawThrottle) const;
    float GetAngularSpeedZ(float rollThrottle) const;  // retail: get_angular_speed_Z
    // Around the z axis.
    // retail: get_angular_distance_travelled
    float GetAngularDistanceTravelled(float throttle, float fromAngVel,
                                         float time) const;
    // Around the x and y axes.
    // retail: get_angular_distance_travelled
    float GetAngularDistanceTravelled(float pitchThrottle, float yawThrottle,
                                         float fromAngVel, float time) const;
    // In radians.
    float GetMaxBankAngle() const;  // retail: get_max_bank_angle
    // 0 to 1.
    float GetThrustPowerRatio() const;  // retail: get_thrust_power_ratio
    // Drops a subtarget that is no longer a part of the target.
    void VerifyTarget();
    // retail: get_tgt_lead_fire_pos
    bool GetTgtLeadFirePos(const IObjInspect* targetInspect, Vector& outPos) const;
    // False if a follower is farther than maxDistance, in metres, from its place.
    bool CheckFormationFollowerStatus(float maxDistance);  // retail: check_formation_follower_status
    virtual void FlushAnimations();  // retail: flush_animations
    virtual void DisableControllers();  // retail: disable_controllers
    virtual void EnableControllers();  // retail: enable_controllers

private:
    // Null without one.
    CEEngine* GetEngine() const;
    // retail: get_time_to_accelerate
    float GetTimeToAccelerate(float forceOverMass, float mass, float drag,
                                 float fromSpeed, float toSpeed) const;
    // retail: get_distance_travelled
    float GetDistanceTravelled(float forceOverMass, float mass, float drag,
                                 float fromSpeed, float time) const;
    // retail: get_initial_speed_to_coast_distance
    float GetInitialSpeedToCoastDistance(float speed, float mass, float drag) const;
    // Does nothing: the equipment has controllers of its own.
    virtual void do_simulation_controller(IVP_Event_Sim* eventSim,
                                          IVP_U_Vector<IVP_Core>* coreList) override;

public:
    bool IsPlayer() const { return m_IsPlayer != 0; }  // retail: is_player
    enum BayState GetBayState() const { return (enum BayState)m_BayState; }  // retail: get_bay_state
    float GetThrottle() const { return m_Throttle; }  // retail: get_throttle
    const Vector& GetAxisThrottle() const { return m_Steering.GetAxisThrottle(); }  // retail: get_axis_throttle
    void SetAxisThrottle(const Vector& axisThrottleValue) { m_Steering.SetAxisThrottle(axisThrottleValue); }  // retail: set_axis_throttle
    float GetThrustPower() const { return m_ThrustPower; }  // retail: get_thrust_power
    void SetThrustPower(float power) { m_ThrustPower = power; }  // retail: set_thrust_power
    float GetMaxThrustPower() const { return m_MaxThrustPower; }  // retail: get_max_thrust_power
    void SetAngularDragFactor(float factor) { m_AngularDragFactor = factor; }  // retail: set_angular_drag_factor
    void SetGunStatsDirty() { m_GunStatsDirty = 1; }  // retail: set_gun_stats_dirty

    // 0 if the ship has no group name of its own.
    unsigned GetGroupNameID() const { return m_GroupNameID; }

    const ObjRWWatcher& GetFormationLeader() const { return m_FormationLeader; }
    void SetFormationLeader(const IObjRW* leader);
    // A follower that left has an empty watcher in the list.
    const std::vector<ObjRWWatcher>& GetFormationFollowerSlots() const { return m_FormationFollowers; }
    const std::vector<ObjRWWatcher>& GetFollowFollowerSlots() const { return m_FollowFollowers; }

    bool HasJumpedOut() const { return m_JumpedOut != 0; }
    void SetJumpedOut(bool jumpedOut) { m_JumpedOut = jumpedOut; }
    CSolar* GetAtmosphereSolar() const { return m_AtmosphereSolar; }

    // The multiplayer group, 0 for none. Client and server set it; ships with the same id are in
    // one group.
    unsigned GroupID;
private:
    ObjRWWatcher m_FormationLeader;
public:
    Vector FormationOffset;
private:
    // The speed of the slowest follower, 1e8 without followers.
    float m_FormationSpeed;
    // A follower that left leaves an empty watcher, which the next new follower takes.
    std::vector<ObjRWWatcher> m_FormationFollowers;
    ObjRWWatcher m_FollowLeader;
    Vector m_FollowOffset;
    std::vector<ObjRWWatcher> m_FollowFollowers;
    // The ships that have this ship as their target.
    std::vector<SimpleWatcher> m_Targeters;
    // Set after the jump of an NPC in single player. The server then removes the ship at once
    // instead of running the death timer.
    unsigned char m_JumpedOut;
    // The solar whose atmosphere the ship is in, or null.
    CSolar* m_AtmosphereSolar;
    // 0 for the name of the vibe's group.
    unsigned m_GroupNameID;
    ObjRWWatcher m_Target;
    unsigned short m_SubTargetIndex;
    AnimScriptRef m_BayAnim;
    CSteering m_Steering;
    CNudgeEngine m_NudgeEngine;
    CStrafeEngine m_StrafeEngine;
    float m_Throttle;                   // -1 to 1
    float m_ThrustPower;
    float m_MaxThrustPower;             // the thrust capacity of all power plants
    int m_BayDoorCounter;               // the number of OpenBay calls without a CloseBay
    int m_BayState;                     // a BayState
    ActionDB m_Actions;
    float m_TradelaneSpeed;
    unsigned char m_UsingTradelane;
    unsigned char m_IsPlayer;
    float m_AngularDragFactor;
    mutable unsigned char m_GunStatsDirty;
    mutable ShipGunStats m_GunStats;
};
