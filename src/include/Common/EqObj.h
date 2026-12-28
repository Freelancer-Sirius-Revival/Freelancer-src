// CEqObj, an object with equipment: a ship or a solar.
//
// Retail: Common.dll, class CEqObj.

#pragma once

#include "Common/Equip.h"
#include "Common/Reputation.h"
#include "Common/Simple.h"

#include "ArchGroupManager.h"

enum ObjActivateResult
{
    OBJ_ACTIVATE_FAILED = 0,
    OBJ_ACTIVATE_CHANGED = 1,
    OBJ_ACTIVATE_NO_CHANGE = 2,
};

// The bits that stop parts of a ship's control. With SCRIPTED_LAUNCH the behavior goes on, because
// it flies the launch.
enum ControlExclusion
{
    CONTROL_EXCLUSION_NONE = 0,
    CONTROL_EXCLUSION_BEHAVIOR = 1,
    CONTROL_EXCLUSION_FLIGHT = 3,
    CONTROL_EXCLUSION_CINEMATIC = 4,
    CONTROL_EXCLUSION_SCRIPTED_LAUNCH = 6,
    CONTROL_EXCLUSION_ALL = 7,
};

struct COMMON_API CEqObj : public CSimple
{
    struct CreateParms : CSimple::CreateParms
    {
        UniverseBaseID DockingBaseID = NO_BASE_ID;  // a solar's "base"
        unsigned VibeID = (unsigned)NO_VIBE_ID;
        Costume SpaceCostume{};
        VoiceProfileID VoiceID = NO_VOICE_ID;
        EquipDescVector Equipment;
        std::list<CollisionGroupDesc> ArchGroupDescs;
        // Only for a solar.
        IDString NicknameSrc{};
        // The next fields are for solars. The comments name their INI keys.
        unsigned char VisitValue = 0;                // visit
        unsigned ParentNicknameID = 0;               // parent
        unsigned char Destructible = 0;              // destructible
        unsigned char Dynamic = 0;
        StarSystemID DestSystem = NO_SYSTEM_ID;      // goto, the system
        WorldObjectID DestGateID = NO_OBJECT_ID;     // goto, the object
        WorldObjectID PrevRing = NO_OBJECT_ID;       // prev_ring
        WorldObjectID NextRing = NO_OBJECT_ID;       // next_ring
        unsigned TradelaneSpaceNameID = 0;           // tradelane_space_name
        float AtmosphereRange = 0.0f;                // atmosphere_range
        UniverseBaseID DockWithBaseID = NO_BASE_ID;  // dock_with

        // Sets only the docking base, voice, vibe and costume without its accessory ids.
        void SetEqObjDefaults()
        {
            DockingBaseID = NO_BASE_ID;
            VibeID = (unsigned)NO_VIBE_ID;
            SpaceCostume.PartIDs[COSTUME_HEAD] = 0;
            SpaceCostume.PartIDs[COSTUME_BODY] = 0;
            SpaceCostume.PartIDs[COSTUME_LEFT_HAND] = 0;
            SpaceCostume.PartIDs[COSTUME_RIGHT_HAND] = 0;
            SpaceCostume.AccessoryCount = 0;
            VoiceID = NO_VOICE_ID;
        }
    };

protected:
    explicit CEqObj(Class objectClass = CLASS_EQ_OBJ);

    virtual ~CEqObj();

    CEqObj& operator=(CEqObj const&) = delete;

    virtual void Init(CreateParms const& parms);  // retail: init

public:
    // An item that fails does not stop the others.
    // retail: load_equip_and_cargo
    virtual void LoadEquipAndCargo(EquipDescVector const& items, bool clear);
    virtual void ClearEquipAndCargo();  // retail: clear_equip_and_cargo
    virtual bool AddItem(EquipDesc const& desc);  // retail: add_item
    // Appends the equipment that is saved and sent.
    virtual void GetEquipDescList(EquipDescVector& outList) const;  // retail: get_equip_desc_list

protected:
    // retail: alloc_equip
    virtual CEquip* AllocEquip(unsigned short equipID, Archetype::CEquipmentArchetype const* arch,
                                bool missionFlag);

public:
    virtual unsigned GetName() const;  // retail: get_name
    // False while the object is fully cloaked.
    virtual bool IsTargetable() const override;  // retail: is_targetable
    virtual void DisableControllers() override;  // retail: disable_controllers
    virtual void EnableControllers() override;  // retail: enable_controllers
    virtual void FlushAnimations();  // retail: flush_animations
    virtual void Connect(IObjDB* objDB);  // retail: connect
    virtual void Disconnect(IObjDB const* objDB);  // retail: disconnect
    virtual void Connect(INotify* notifyParam);  // retail: connect
    virtual void Disconnect(INotify* notifyParam);  // retail: disconnect
    virtual void Notify(INotify::Event eventParam, void* context);  // retail: notify
    // Deletes the behavior manager if watcher is its object.
    virtual void Disconnect(IObjRW const* watcher);  // retail: disconnect
    virtual void UnmakePhysical() override;  // retail: unmake_physical
    // retail: remake_physical
    virtual void RemakePhysical(PhySys::CreateParms const& parms, float radius) override;
    virtual int Update(float dt, unsigned flags) override;  // retail: update
    // Opens or closes a dock.
    virtual ObjActivateResult Activate(bool on, unsigned dockIndex);  // retail: activate
    // Appends one value for each dock. Returns true if one is open.
    virtual bool GetActivateState(std::vector<bool>& outStates);  // retail: get_activate_state
    // The velocity of the part, or of the object if it returns false.
    // retail: get_sub_obj_velocity
    virtual bool GetSubObjVelocity(unsigned short subObjID, Vector& out) const;
    // False leaves out as it is.
    // retail: get_sub_obj_center_of_mass
    virtual bool GetSubObjCenterOfMass(unsigned short subObjID, Vector& out) const;
    // retail: get_sub_obj_max_hit_pts
    virtual bool GetSubObjMaxHitPts(unsigned short subObjID, float& out) const;
    // 0 to 1.
    // retail: get_sub_obj_relative_health
    virtual bool GetSubObjRelativeHealth(unsigned short subObjID, float& out) const;
    virtual long SubObjIDToInst(unsigned short subObjID) const;  // retail: sub_obj_id_to_inst
    // Creates the behavior manager if there is none and sets its state graph.
    // retail: create_behavior_interface
    IBehaviorManager* CreateBehaviorInterface(IObjRW* owner, int graphID);
    // Makes the cargo the same as list: counts, hit points, and new items.
    bool SyncCargo(EquipDescList const& list);  // retail: sync_cargo

    Archetype::CEqObjArchetype* Eqobjarch() const;  // retail: eqobjarch
    bool IsDamagedObjAttached(CacheString const& name) const;  // retail: is_damaged_obj_attached
    void AttachingDamagedObj(CacheString const& name);  // retail: attaching_damaged_obj

protected:
    bool AddEquippedItem(EquipDesc const& desc);  // retail: add_equipped_item
    bool AddCargoItem(EquipDesc const& desc);  // retail: add_cargo_item

public:
    // A group without health is removed after all are read.
    void LoadArchGroups(std::list<CollisionGroupDesc> const& descs);  // retail: load_arch_groups
    void ClearArchGroups();  // retail: clear_arch_groups
    // Appends all groups, also the destroyed ones.
    // retail: get_collision_group_description
    void GetCollisionGroupDescription(std::list<CollisionGroupDesc>& outDescs) const;
    float AttitudeTowards(CEqObj const* other) const;  // retail: attitude_towards
    // retail: attitude_towards_symmetrical
    void AttitudeTowardsSymmetrical(float& outAtt, CEqObj const* other,
                                      float& outReverse) const;
    // The point at which a ship leaves the dock. False for an index that does not exist; the result
    // is then the position of this object.
    // retail: launch_pos
    bool LaunchPos(Vector& outPos, Matrix& outOrient, int hardpointIndex) const;
    // In the space of the object.
    // retail: get_explosion_dmg_bounding_sphere
    bool GetExplosionDmgBoundingSphere(float& outRadius, Vector& outCenter) const;
    IBehaviorManager* GetBehaviorInterface() const;  // retail: get_behavior_interface

    void SetControlExclusion(ControlExclusion flags);  // retail: set_control_exclusion
    bool IsControlExcluded(ControlExclusion flags) const;  // retail: is_control_excluded
    float GetCloakPercentage() const;  // retail: get_cloak_percentage
    int IsCloaked() const;  // retail: is_cloaked
    UniverseBaseID GetBase() const;  // retail: get_base
    bool IsBase() const;  // retail: is_base
    UniverseBaseID const& GetDockTarget() const;  // retail: get_dock_target
    bool IsDock() const;  // retail: is_dock
    float GetPower() const;  // retail: get_power
    void SetPower(float newPower);  // retail: set_power
    float GetMaxPower() const;  // retail: get_max_power
    // 0 to 1.
    float GetPowerRatio() const;  // retail: get_power_ratio
    int GetVibe() const;  // retail: get_vibe
    // Destroys the equipment and groups that have a fate in list.
    virtual void DestroySubObjs(DamageList const& list, bool allowSeparation);  // retail: destroy_sub_objs
    // The number of parts that can be destroyed.
    virtual int EnumerateSubObjs() const;  // retail: enumerate_sub_objs
    // 0 without a base.
    unsigned GetBaseName() const;  // retail: get_base_name
    // The hull with all groups and equipment that are left, without the shield.
    virtual float GetTotalHitPts() const;  // retail: get_total_hit_pts
    virtual float GetTotalMaxHitPts() const;  // retail: get_total_max_hit_pts
    virtual float GetTotalRelativeHealth() const;  // retail: get_total_relative_health
    // False if the part does not exist.
    // retail: get_sub_obj_hit_pts
    virtual bool GetSubObjHitPts(unsigned short subObjID, float& outHitPts) const;
    // retail: set_sub_obj_hit_pts
    virtual bool SetSubObjHitPts(unsigned short subObjID, float hitPts);
    // 1, the hull, for an instance that belongs to no part.
    virtual unsigned short InstToSubobjID(long instance) const;  // retail: inst_to_subobj_id

protected:
    virtual void LinkShields();  // retail: link_shields

    // An entry for each docking sphere, also if its animation fails.
    void InitDockingPoints(UniverseBaseID baseID);  // retail: init_docking_points
    // The sphere around the root group, in the space of the object.
    // retail: compute_explosion_dmg_bounding_sphere
    void ComputeExplosionDmgBoundingSphere(float& outRadius, Vector& outCenter) const;

public:
    // The sphere around rootInstance and the parts below it that belong to subObjID, in the space of
    // rootXform.
    void ComputePartBoundingSphere(long rootInstance, Transform const& rootXform, unsigned short subObjID,
                                   float& outRadius, Vector& outCenter) const;

private:
    // The equipment or collision group with this id, null for any other id.
    CEquip* EquipOf(unsigned short subObjID);
    CEquip const* EquipOf(unsigned short subObjID) const;
    ArchGroup* GroupOf(unsigned short subObjID);
    ArchGroup const* GroupOf(unsigned short subObjID) const;
    void UpdateDockingAnimations(float dt);  // retail: update_docking_animations
    void DestroyEquipment(DamageList const& damage, bool allowSeparation);  // retail: destroy_equipment

public:
    EquipManager const& GetEquipManager() const { return m_EquipManager; }
    EquipManager& GetEquipManager() { return m_EquipManager; }
    Costume const& GetSpaceCostume() const { return m_SpaceCostume; }
    void SetCloakPercent(float value) { m_CloakPercent = value; }
    ArchGroupManager const& GetArchGroups() const { return m_ArchGroups; }
    ArchGroupManager& GetArchGroups() { return m_ArchGroups; }
    unsigned char GetWeaponsOffline() const { return m_WeaponsOffline; }
    INotify* GetNotify() const { return m_Notify; }

protected:
    EquipManager m_EquipManager;
    int m_VibeID;                   // NO_VIBE_ID for none
    // Also the default costume of SendComm.
    Costume m_SpaceCostume;
public:
    VoiceProfileID VoiceID;       // also the default voice of SendComm
protected:
    // 0 to 1; 1 is fully cloaked.
    float m_CloakPercent;
    ArchGroupManager m_ArchGroups;
    unsigned char m_WeaponsOffline; // the launchers do not work
    UniverseBaseID m_DockingBaseID;

public:
    // One dock: whether it is open or opens, and its animation.
    struct COMMON_API DockAnimInfo
    {
        DockAnimInfo();

        bool OpenRequested;
        int AnimChannel;                                   // NO_ANIM_SCRIPT for none
        float PreviousPlaybackTime;  // for the direction of the animation
    };

protected:
    UniverseBaseID m_DockingPointBaseID;
    struct INotify* m_Notify;
    mutable bool m_ExplosionDmgCached;
    mutable float m_ExplosionDmgRadius;
    mutable Vector m_ExplosionDmgCenter;
    std::vector<DockAnimInfo> m_DockingPoints;
    ControlExclusion m_ControlExclusion;
    IBehaviorManager* m_BehaviorMgr;
    float m_Power;
    float m_MaxPower;               // the capacity of all power plants
public:
    int BehaviorIndex;            // for an object without a behavior manager, -1 for none
};
