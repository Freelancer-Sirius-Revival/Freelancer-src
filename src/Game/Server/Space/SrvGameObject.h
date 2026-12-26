// The server objects: CSrvGameObject, CSrvEqObj, CSrvShip, CSrvSolar, CSrvLoot and the
// projectiles. Each one holds a CObject of Common.dll and implements IObjRW for it.
//
// Retail: Server.dll, classes GameObject, EqObj, Ship, Solar and Loot.

#pragma once

#include <cstddef>
#include <cstdlib>
#include <list>
#include <vector>

#include "Common/IBehaviorManager.h"
#include "Common/IObjInspectImpl.h"
#include "Common/Object.h"
#include "Common/Archetype.h"
#include "Common/DamageList.h"
#include "Server/Exports.h"
#include "Server/SpaceObjInfo.h"
#include "Server/GameObjectEvents.h"

class CStarSystem;
class CSrvGameObject;
enum MarkObjMode : int;
struct PlayerData;
class CServerEquip;
class CEShield;
struct CLoot;
struct CSolar;
struct CMine;
struct CGuided;
struct CBeam;
struct CCounterMeasure;
#include "../ServerFuse.h"

constexpr unsigned int ALL_OBJECT_TYPES = 0xffffffff;

// The damage falls by a third at each third of the radius.
constexpr float EXPLOSION_INNER_RADIUS_SQUARED_SCALE = 1.0f / 9.0f;
constexpr float EXPLOSION_MIDDLE_RADIUS_SQUARED_SCALE = 4.0f / 9.0f;
constexpr float EXPLOSION_DAMAGE_PER_BAND = 1.0f / 3.0f;
constexpr int EXPLOSION_FULL_DAMAGE_BAND = 3;

// The damage band for a target with this center and radius: 3 within a third of the explosion's
// radius, 2 within two thirds, 1 within the radius, 0 outside. The squared radius of the target is
// taken off the squared distance.
int GetExplosionBand(const ExplosionDamageEvent& blast, const Vector& center, float radius);
// The same for a squared distance.
int GetExplosionBandAt(const ExplosionDamageEvent& blast, double distance);

// Tells the AI of the object. Nothing happens for null, for an object that can have no AI and for
// one that has none yet.
void SendBehaviorEvent(CObject* object, BehaviorManagerEvent::Type type, const void* data);

// rand() to [0, 1)
constexpr float RAND_SCALE_FLOAT = 1.0f / (RAND_MAX + 1.0f);
constexpr double RAND_SCALE_DOUBLE = 1.0 / (RAND_MAX + 1.0);

// Spin and speed of loot
constexpr double LOOT_SPIN_RANGE = (double)0.8f;
constexpr double LOOT_SPIN_OFFSET = (double)0.4f;
constexpr double LOOT_JITTER_MIN = 0.75;
constexpr double LOOT_JITTER_RANGE = 0.5;

// Equipment types for EquipTraverser
enum ServerEquipMask
{
    EQUIP_MASK_ATTACHED_NO_SHIELD = EQUIP_TYPE_MINE_DROPPER | EQUIP_TYPE_CM_DROPPER | EQUIP_TYPE_GUN |
                                 EQUIP_TYPE_SHIELD_GEN | EQUIP_TYPE_THRUSTER | EQUIP_TYPE_CARGO_POD |
                                 EQUIP_TYPE_CLOAK,
    EQUIP_MASK_ATTACHED = EQUIP_MASK_ATTACHED_NO_SHIELD | EQUIP_TYPE_SHIELD,
    EQUIP_MASK_EXTERNAL = EQUIP_MASK_ATTACHED | EQUIP_TYPE_LIGHT | EQUIP_TYPE_ATTACHED_FX,
};
static_assert(EQUIP_MASK_ATTACHED_NO_SHIELD == 0x1ee0 && EQUIP_MASK_ATTACHED == 0x1fe0 &&
                  EQUIP_MASK_EXTERNAL == 0x1fe3, "the retail traverser masks");

class CSrvGameObject : public IObjInspectImpl  // retail: GameObject
{
public:
    CSrvGameObject();
    virtual ~CSrvGameObject();

    virtual unsigned int GetTypeBits() const;

    // DESTROY_FUSE is a real kill, with explosion and loot. objID is the killer. false when a
    // death fuse delays the destruction.
    virtual bool Destroy(DestroyType kind, unsigned int objID);

    // Marks the object as destroyed and disconnects it from the system.
    virtual void DestroyNotify();

    virtual bool IsDestroyed() const;

    // Creates the CObject and its engine instance.
    virtual bool Create(Archetype::CRootArchetype* arch) = 0;

    // Takes an existing CObject with this id. Most classes only return false.
    virtual bool Find(const unsigned int& id) = 0;

    // dt is in seconds. false when the object is destroyed.
    virtual bool Update(float dt);

    // parms is the physics state from LeaveSystem, or null.
    virtual void EnterSystem(CStarSystem* sys, const PhySys::CreateParms* parms);

    // outParms (can be null) receives the physics state for EnterSystem.
    virtual void LeaveSystem(PhySys::CreateParms* outParms);

    // Another object has left the system.
    virtual void OnObjectLeftSystem(unsigned int objID);

    // The three hit functions only add to the damage list; ApplyDamageList applies it.
    virtual void DamageSubObj(const SubObjDamage& hit, DamageList& damage);

    virtual void MunitionHit(const MunitionImpact& hit, DamageList& damage);

    virtual void ExplosionHit(const ExplosionDamageEvent& blast, DamageList& damage);

    // Applies the list, tells the clients, and destroys the object when the list says so.
    virtual void ApplyDamageList(DamageList& damage);

    virtual bool IsInDamageCallback() const;

    // false applies the damage that was queued inside the callback.
    virtual void SetInDamageCallback(bool in);

    // Replaces the command of the same type.
    virtual void SetInvincible(const Invincibility& cmd);

    virtual bool IsInvincibleToPlayers() const;
    virtual bool IsInvincible() const;
    virtual float GetMaxHPLoss() const;

    // Damages hit.Other, not this object.
    virtual void OnCollision(const CollisionEvent& hit);

    // Lists the parts whose relative health is below statusCeiling. 2.0 lists everything.
    virtual void GetDamageList(DamageList& out, float statusCeiling) const;

    // 0 destroys the object. Inside a damage callback the change waits for its end.
    virtual void SetRelativeHealth(float relative);

    // true when the hull is destroyed. A negative amount repairs.
    virtual bool DamageHull(float amount, DamageList& damage);

    // The hit points after a negative damage: raised by its size up to maximum, never lowered.
    static float RepairedHitPts(float current, double damage, float maximum);

    virtual void ApplyRootDamage(const DamageEntry& entry);

    // Causes from DAMAGE_CAUSE_WORLD_END up are never blocked.
    virtual bool IsDamageBlocked(const DamageList& damage) const;

    // null when the object is no CSimple.
    CObject* Cobj() const;
    CSimple* Csimple() const;
    // null for an object without equipment.
    CEqObj* Ceqobj() const;

    // The ids of the players who have marked the object. The clients get it in CREATELOOT,
    // CREATESHIP and CREATESOLAR.
protected:
    std::list<unsigned int> m_MarkedByPlayers;

public:
    void MarkForPlayer(unsigned int playerID, MarkObjMode markType);

    bool IsMarkedBy(unsigned int playerID) const;

    CStarSystem* GetOwnerSystem() const { return m_OwnerSystem; }

protected:
    // 0 before the first damage
    double m_LastDamageTime;

    // one for each type
    std::list<Invincibility> m_Invincibilities;

    // The result of all m_Invincibilities. m_MaxHPLoss is the part of the hit points that can be
    // lost.
    bool m_Invincible;
    bool m_InvincibleToPlayers;
    float m_MaxHPLoss;

    bool m_Destroyed;

    bool m_InDamageCallback;

    // waits for the end of the damage callback
    DamageList m_PendingDamage;

    CStarSystem* m_OwnerSystem;

public:
    // Refused here. CSrvEqObj and CSrvShip override most of these.
    int SetThrottle(float throttle) override;
    int SetAxisThrottle(const Vector& axisThrottle) override;
    int SetNudgeVec(const Vector& nudgeVec) override;
    int SetStrafeDir(StrafeDir dir) override;
    FormationRtype SetFormationLeader(const IObjRW* leader) override;
    FormationRtype SetFormationOffset(const Vector& offset) override;
    FormationRtype AddFormationFollower(IObjRW* follower) override;
    FormationRtype RemoveFormationFollower(const IObjRW* follower) override;
    int GetFormationFollowerCount() const override;
    FormationRtype SetFollowLeader(IObjRW* leader) override;
    FormationRtype SetFollowOffset(const Vector& offset) override;
    FormationRtype AddFollowFollower(IObjRW* follower) override;
    FormationRtype RemoveFollowFollower(const IObjRW* follower) override;
    int FireWeapons(const unsigned short* equipIDs, unsigned count, const Vector* targetPos,
                int sourceClient) override;
    int JettisonCargo(unsigned short equipID, int count, int sourceClient) override;
    int TractorAll(const unsigned short* equipID, const std::vector<IObjRW*>& targets,
                int sourceClient) override;
    int TractorSingle(const unsigned short* equipID, const IObjRW* target, int sourceClient) override;
    int SetGunTarget(const unsigned short* equipID, IObjRW* target, unsigned short subTarget,
                int sourceClient) override;
    int SetTarget(IObjRW* target, unsigned short subTarget, int sourceClient) override;
    int ToggleItem(const unsigned short* equipID, bool activate, int sourceClient) override;
    int ToggleCruise(bool engage, bool instant, int sourceClient) override;
    int ToggleThrusters(bool activate, int sourceClient) override;
    int UseItem(unsigned short equipID, unsigned count, int sourceClient) override;
    int RequestEvent(RequestEventType requestType, const unsigned* targetID, const unsigned* secondID,
                bool noTimeout, CRequestCB* callback) override;
    int RequestCancel(RequestEventType requestType, const unsigned* targetID, int unusedValue) override;
    int GoTradelane(const IObjInspect* entranceRing, const IObjInspect* secondRing,
                     bool midLane, float spawnOffset) override;
    int StopTradelane() override;
    int PlayShipVoice(int notice) override;
    int LaunchComplete(unsigned baseObjID) override;
    int JumpInComplete(unsigned systemID) override;

protected:
    bool CreateOfClass(CObject::Class objectClass, Archetype::CRootArchetype* arch);
    bool FindOfClass(CObject::Class objectClass, const unsigned int& id);

    // Explodes at the place of the object. Nothing happens without an explosion (null), or when it
    // has no radius or no effect. skipCollisionGroup can be null.
    void SetOffExplosion(const Archetype::Explosion* explosion, DamageCause cause, unsigned int inflictorID,
                         const char* skipCollisionGroup = nullptr);
    // The same with the explosion of the archetype.
    void SetOffArchExplosion(DamageCause cause, unsigned int inflictorID, const char* skipCollisionGroup = nullptr);

    void FlushPendingDamage(DamageList& pending);
};

class CSrvEqObj : public CSrvGameObject  // retail: EqObj
{
public:
    CSrvEqObj();
    virtual ~CSrvEqObj();

    virtual void GetDamageList(DamageList& out, float statusCeiling) const;

    // Also runs docking, equipment, fuses, the repair of offline weapons and the decay of cargo.
    bool Update(float dt) override;

    bool IsDying() const override;

    // sourceClient is the client that asks, or NO_SOURCE_CLIENT.
    int FireWeapons(const unsigned short* equipIDs, unsigned count, const Vector* targetPos,
                int sourceClient) override;
    int TractorAll(const unsigned short* equipID, const std::vector<IObjRW*>& targets,
                int sourceClient) override;
    int TractorSingle(const unsigned short* equipID, const IObjRW* target, int sourceClient) override;
    int SetGunTarget(const unsigned short* equipID, IObjRW* target, unsigned short subTarget,
                int sourceClient) override;
    int ToggleItem(const unsigned short* equipID, bool activate, int sourceClient) override;
    // equipID is a stack of repair kits or shield batteries.
    int UseItem(unsigned short equipID, unsigned count, int sourceClient) override;
    // Returns the number of kits used.
    int UseRepairKits(const Archetype::CRepairKitArchetype* kit, int count);
    // Charges the weakest shield. Returns the number of batteries used.
    int UseShieldBatteries(const Archetype::CShieldBatteryArchetype* battery, int count);
    bool Destroy(DestroyType kind, unsigned int objID) override;
    void DestroyNotify() override;
    void DamageSubObj(const SubObjDamage& hit, DamageList& damage) override;
    void MunitionHit(const MunitionImpact& hit, DamageList& damage) override;
    void ExplosionHit(const ExplosionDamageEvent& blast, DamageList& damage) override;
    void ApplyDamageList(DamageList& damage) override;
    bool DamageHull(float amount, DamageList& damage) override;

    // Creates the server equipment and lights the fuses for the present damage.
    virtual void CheckFuses();
    // Without canKill, a hit that would destroy the hull does nothing.
    virtual void InflictHullDamage(float damage, bool canKill, DamageList& out);
    // false when there is no such group.
    virtual bool InflictGroupDamage(const char* groupName, float damage, bool canKill,
                                      DamageList& out);
    virtual bool DestroyGroupByName(const char* groupName, DamageEntry::SubObjFate fate,
                                       DamageList& out);
    // false when nothing is mounted there.
    virtual bool InflictEquipDamage(const char* hardpoint, float damage, bool canKill,
                                      DamageList& out);
    virtual bool DestroyEquipByHardpoint(const char* hardpoint, DamageEntry::SubObjFate fate,
                                            DamageList& out);
    // hardpoint (can be null) is the place where the loot appears.
    virtual bool DumpCargo(const char* hardpoint, DamageList& out);
    virtual bool DrainShields(DamageList& out);
    // One CServerEquip for each item that needs one.
    virtual void RebuildServerEquip();
    virtual void ClearServerEquip();
    // false for an unknown fuse. lifetime can be FUSE_KEEP_LIFETIME.
    virtual bool LightFuse(unsigned int sourceID, const IDString& fuseID,
                            unsigned short subObjID, float atT, float lifetime);
    // false when the fuse does not burn on this object.
    virtual bool UnlightFuse(const IDString& fuseID, unsigned short subObjID, float atT);
    virtual bool IsDeathFuseBurning() const;
    // True while a fuse burns that has death_fuse = true or destroys the object. Nothing repairs
    // the object in this time.
    bool IsRepairBlocked() const;
    virtual void Explode();
    virtual void CollectDroppableEquip(std::vector<EquipDesc>& out);
    // Stops after about LOOT_DROP_LIMIT objects.
    virtual void DropLoot(const std::vector<EquipDesc>& descs);
    // The steps of ExplosionHit. When ExplosionHitShield returns true, the others are left out.
    virtual void ExplosionHitHull(const ExplosionDamageEvent& blast, DamageList& out);
    virtual void ExplosionHitSubobjs(const ExplosionDamageEvent& blast, DamageList& out);
    virtual bool ExplosionHitShield(const ExplosionDamageEvent& blast, DamageList& out);
    virtual void ExplosionHitPower(const ExplosionDamageEvent& blast, DamageList& out);
    virtual void MunitionHitShield(const CEShield* shield, const Archetype::CMunitionArchetype* munition,
                                     DamageList& out);
    // true when the equipment is destroyed. Negative damage repairs. Not for shields.
    virtual bool DamageEquip(CEquip* equip, float damage, DamageList& out);
    // true when the shield goes offline or comes back. Negative damage empties it.
    virtual bool DamageShield(const CEShield* shield, float damage, DamageList& out);
    // true when the group or the hull is destroyed. Negative damage repairs.
    virtual bool DamageGroup(const ArchGroup* group, float damage, DamageList& out);
    // true when no power is left.
    virtual bool DamagePower(float damage, DamageList& out);
    virtual void DestroyGroup(const ArchGroup* group, DamageEntry::SubObjFate fate, DamageList& out,
                               bool withChildren);
    // fate decides whether the equipment becomes loot.
    virtual void DestroyEquip(CEquip* equip, DamageEntry::SubObjFate fate, DamageList& out);
    virtual void DestroyCargo(CEquip* equip, DamageEntry::SubObjFate fate, DamageList& out);
    virtual void DamageLinkedEquipment(const ArchGroup* group, DamageList& out);
    // Destroys the equipment and the child groups on the group.
    virtual void DestroyGroupContents(const ArchGroup* group, DamageList& out);
    virtual void ApplyRootEntry(const DamageList& damage, const DamageEntry& entry);
    virtual void ApplyEquipEntry(const DamageList& damage, const DamageEntry& entry);
    virtual void ApplyPowerEntry(const DamageList& damage, const DamageEntry& entry);
    // Clears the fate when a burning death fuse keeps the group attached.
    virtual void ApplyGroupEntry(const DamageList& damage, DamageEntry& entry);
    // Returns the number of records added.
    virtual int BuildLoot(const EquipDesc& desc, std::vector<FLootRecord>& out);
    virtual bool BuildEquipLoot(const CAttachedEquip* equip, FLootRecord& out);
    // elapsed is in seconds.
    virtual void DecayCargo(float elapsed);

    void CreateServerEquip(unsigned short equipID);
    void ProcessDockQueue();
    bool IsShipQueued(unsigned int shipID) const;
    // Whether the ship has a landing port (for a player's ship with [Docking] players_use_moors
    // also a mooring point) and has reached its docking sphere.
    bool IsShipReadyToLand(unsigned int shipID) const;
    // Whether the hardpoint HpMount of the ship is inside.
    bool InDockingSphere(const CSrvGameObject* shipObj, int port) const;
    ObjActivateResult Activate(bool on, unsigned int dockIndex);
    void QueueDockRequest(int port, unsigned int shipID);
    // A negative port means any port.
    bool DequeueDockRequest(int port, unsigned int shipID);
    // armorReduces: the armour of the ship counts.
    bool DamageHullScaled(float amount, bool armorReduces, DamageList& damage);

private:
    // false for a destroyed object and outside of a system.
    bool CanAct() const;
    // The fuse on this object, or null.
    CServerFuse* FindFuse(const IDString& fuseID);
    void SendFuse(unsigned int sourceID, const IDString& fuseID, unsigned short subObjID, float atT,
                  float lifetime, bool lit);
    float AskDeathFuseLifetime();
    double ScaleByDifficulty(float damage) const;
    void ReportDamage(const DamageList& damage, const DamageEntry& entry, EquipType equipType,
                      Archetype::CollisionGroup::GroupType groupType, float hitPts, double maxHitPts);

    bool CanBeLooted(const DamageList& damage) const;
    void QueueLootVisit(const DamageList& damage);
    bool GetDroppedDesc(const CEquip* equip, DamageEntry::SubObjFate fate, const DamageList& damage,
                        EquipDesc& outDesc);
    bool DropCargoPod(const CEquip* pod, const CECargo* cargo, DamageEntry::SubObjFate fate, const DamageList& damage);
    bool DropEquip(const CEquip* equip, DamageEntry::SubObjFate fate, const DamageList& damage);

    struct DockRequest
    {
        int Port;
        unsigned int ShipID;
    };
    std::list<DockRequest> m_DockQueue;
    // seconds since the last DecayCargo
    float m_CargoDecayTimer;
    std::list<CServerEquip*> m_ServerEquips;
    std::list<CServerFuse> m_Fuses;
    // The controllers are told only once.
    bool m_DeathFuseLit;

public:
    unsigned int OwnerPlayer() const;

    // null when this is not the present ship of a player.
    PlayerData* PlayerOfShip() const;

    // null for an object that is no solar.
    CSolar* AsSolar() const;

    // readHitPts returns the present hit points; after is the new value.
    template <typename FReadHitPtsType>
    void SweepFuses(const std::vector<Archetype::GroupFuse>& list, FReadHitPtsType readHitPts,
                     float after, unsigned short subObjID, unsigned int inflictorID);
};

// A projectile that leaves a barrel.
struct ServerLaunchRecord
{
    unsigned int OwnerPlayer;
    unsigned int OwnerID;
    unsigned short EquipID;
    const Archetype::CEquipmentArchetype* Arch;
    Vector Position;
    Matrix Orientation;
    Vector Velocity;
    unsigned int TargetID;                   // guided munitions only, 0 without a target
    unsigned short TargetSubID;              // guided munitions only
};

// The server side of one item. It listens to the events of its CEquip.
class CServerEquip : public INotify  // retail: ServerEquip
{
public:
    CServerEquip(CEquip* equip, CSrvEqObj* owner);
    virtual ~CServerEquip();

    void Notify(Event code, void* param) override;
    virtual bool Update(float dt);

    CEquip* GetEquip() const { return m_Equip; }
    CSrvEqObj* GetOwner() const { return m_Owner; }

protected:
    CEquip* m_Equip;

private:
    CSrvEqObj* m_Owner;
};

class CSrvThruster : public CServerEquip  // retail: SrvThruster
{
public:
    CSrvThruster(CEquip* equip, CSrvEqObj* owner);
    void Notify(Event code, void* param) override;
};

class CSrvTractor : public CServerEquip  // retail: SrvTractor
{
public:
    CSrvTractor(CEquip* equip, CSrvEqObj* owner);
    void Notify(Event code, void* param) override;
};

class CSrvRepairDroid : public CServerEquip  // retail: SrvRepairDroid
{
public:
    CSrvRepairDroid(CEquip* equip, CSrvEqObj* owner);
    bool Update(float dt) override;

    // The equipment or group with the lowest relative health, SUBOBJ_ID_NONE when all is intact.
    unsigned short PickTarget() const;

private:
    float m_RepairTimer;            // seconds
    unsigned short m_TargetID;       // or SUBOBJ_ID_NONE
};

class CSrvLauncher : public CServerEquip  // retail: SrvLauncher
{
public:
    CSrvLauncher(CEquip* equip, CSrvEqObj* owner);

    // false when the launcher cannot fire.
    bool Fire(const Vector& target);
    // Fires straight ahead.
    virtual bool FireForward(int sourceClient);
    // For a shot that a client has reported.
    virtual bool FireUnchecked(const Vector& target);

    // for the repair of offline weapons
    double LastDamageTime;

protected:
    // Creates the projectiles. The ammunition is taken already.
    virtual void Launch(const Vector& target) = 0;

    // Takes the ammunition, in multiplayer also the power. false when the shot is not possible.
    bool UseAmmo();

    // A point far away in the average direction of the barrels.
    Vector GetForwardAim() const;

    // One record for each barrel. The fields for the target are only set for a locked target.
    std::vector<ServerLaunchRecord> MakeLaunchRecords(const Archetype::CEquipmentArchetype* projectile,
                                                      const Vector& target) const;
};

class CSrvMineDropper : public CSrvLauncher  // retail: SrvMineDropper
{
public:
    CSrvMineDropper(CEquip* equip, CSrvEqObj* owner);

protected:
    void Launch(const Vector& target) override;
};

class CSrvCounterMeasureDropper : public CSrvLauncher  // retail: SrvCounterMeasureDropper
{
public:
    CSrvCounterMeasureDropper(CEquip* equip, CSrvEqObj* owner);
    void Notify(Event code, void* param) override;

protected:
    void Launch(const Vector& target) override;
};

class CSrvGun : public CSrvLauncher  // retail: SrvGun
{
public:
    CSrvGun(CEquip* equip, CSrvEqObj* owner);
    bool FireForward(int sourceClient) override;
    bool FireUnchecked(const Vector& target) override;

protected:
    // Bullets only in multiplayer.
    void Launch(const Vector& target) override;

private:
    // The munition seeks a target.
    bool IsGuided() const;
    void LaunchBullets(const Vector& target);
    void LaunchGuided(const Vector& target);
};

struct ServerBulletRecord
{
    unsigned int OwnerID;
    const Archetype::CMunitionArchetype* Arch;
    unsigned short EquipID;
    Vector Position;
    Matrix Orientation;
    Vector Velocity;
};

class CSrvShip : public CSrvEqObj  // retail: Ship
{
public:
    CSrvShip();
    virtual ~CSrvShip();

    bool Create(Archetype::CRootArchetype* arch) override;
    bool Find(const unsigned int& id) override;
    // null when the object is no ship.
    CShip* Cship() const;

    bool Update(float dt) override;

    // The data pointer from SetEquipState.
    int GetData(const void*& outData) const override;

    void EnterSystem(CStarSystem* sys, const PhySys::CreateParms* parms) override;
    // A cruise disruptor takes an AI ship out of cruise.
    void ApplyDamageList(DamageList& damage) override;
    // The followers hear of the fuse g_DeathCommFuse.
    bool LightFuse(unsigned int sourceID, const IDString& fuseID,
                    unsigned short subObjID, float atT, float lifetime) override;
    // Also the cargo that waits for the bay.
    void CollectDroppableEquip(std::vector<EquipDesc>& out) override;

    int SetThrottle(float throttle) override;
    int SetAxisThrottle(const Vector& axisThrottle) override;
    int SetNudgeVec(const Vector& nudgeVec) override;
    int SetStrafeDir(StrafeDir dir) override;
    FormationRtype SetFormationLeader(const IObjRW* leader) override;
    FormationRtype SetFormationOffset(const Vector& offset) override;
    FormationRtype AddFormationFollower(IObjRW* follower) override;
    FormationRtype RemoveFormationFollower(const IObjRW* follower) override;
    int GetFormationFollowerCount() const override;
    FormationRtype SetFollowLeader(IObjRW* leader) override;
    FormationRtype SetFollowOffset(const Vector& offset) override;
    FormationRtype AddFollowFollower(IObjRW* follower) override;
    FormationRtype RemoveFollowFollower(const IObjRW* follower) override;
    int JettisonCargo(unsigned short equipID, int count, int sourceClient) override;
    int SetTarget(IObjRW* target, unsigned short subTarget, int sourceClient) override;
    int ToggleCruise(bool engage, bool instant, int sourceClient) override;
    int ToggleThrusters(bool activate, int sourceClient) override;
    int RequestEvent(RequestEventType requestType, const unsigned* targetID, const unsigned* secondID,
                bool noTimeout, CRequestCB* callback) override;
    int RequestCancel(RequestEventType requestType, const unsigned* targetID, int unusedValue) override;
    int GoTradelane(const IObjInspect* entranceRing, const IObjInspect* secondRing,
                     bool midLane, float spawnOffset) override;
    int StopTradelane() override;
    int LaunchComplete(unsigned baseObjID) override;
    int JumpInComplete(unsigned systemID) override;
    // The answer to RequestEvent. A busy dock keeps the request open.
    void RequestReturned(RequestEventType requestType, int response, int extra);

    // Only for ships without a player: his ids come from PlayerData::EquipIDGenerator.
    unsigned short AllocateEquipID();

    struct EquipState
    {
        SubObjectID::EquipIDMaker EquipIDs;
        const void* Data;
    };

    void SetEquipState(const EquipState& state);

    // Protects the ship until LaunchComplete.
    void ApplyLaunchInvincibility();

    void TickZoneDamage(float dt);

    // ratio is the part of its hit points that each part of the ship loses.
    bool ApplyDamageRatio(float ratio, DamageList& damage);

    void TickJettison(float dt);

    // From the bay, or below the ship when the model has no bay hardpoints.
    void ComputeJettisonLaunch(Vector* outPos, Matrix* outOrient, Vector* outVel);

    void SetDockExitTimer(float value) { m_DockExitTimer = value; }
    bool GetDockInUse() const { return m_DockInUse; }

    unsigned int DockedObjID;            // The dock object that the ship leaves through, 0 in normal
                                         // flight. Update then only waits until the ship is gone.
private:
    float m_DockExitTimer;                  // seconds that an AI ship waits in multiplayer
    // A request is open.
    bool m_DockInUse;
    IObjAffect::CRequestCB* m_PendingRequest;
    // the cargo that waits for the bay
    EquipDescList m_Jettison;
    float m_JettisonTimer;                  // seconds until the next item
    int m_PendingBayCloses;
    // for GetData, not owned
    const void* m_EquipStateData;
    // The protection of ApplyLaunchInvincibility is active.
    bool m_LaunchInvincible;
    float m_AccumulatedDamage;
    float m_AccumulatedDamageTime;

    // for ships without a player
    SubObjectID::EquipIDMaker m_EquipIDs;
};

class CSrvSolar : public CSrvEqObj  // retail: Solar
{
public:
    CSrvSolar();
    virtual ~CSrvSolar();

    bool Create(Archetype::CRootArchetype* arch) override;
    bool Find(const unsigned int& id) override;

    // Adds a reference to obj.
    bool AttachExisting(CObject* obj);

    bool Update(float dt) override;
    bool Destroy(DestroyType kind, unsigned int objID) override;
    void DamageSubObj(const SubObjDamage& hit, DamageList& damage) override;
    void MunitionHit(const MunitionImpact& hit, DamageList& damage) override;
    void ExplosionHitHull(const ExplosionDamageEvent& blast, DamageList& out) override;

    // Where a ship appears that comes through this gate. arriving is not used.
    virtual void ChooseSystemArrivalLocation(CSrvGameObject* arriving, Vector& outPos, Matrix& outOrient);

    CSolar* Csolar() const;

private:
    void ReportHitWithoutDamage(const DamageList& damage);
};

class CSrvLoot : public CSrvGameObject  // retail: Loot
{
public:
    CSrvLoot();
    virtual ~CSrvLoot();

    bool Create(Archetype::CRootArchetype* arch) override;
    bool Find(const unsigned int& id) override;

    unsigned int GetTypeBits() const override;

    bool Destroy(DestroyType kind, unsigned int objID) override;
    bool Update(float dt) override;
    void ApplyDamageList(DamageList& damage) override;

    // false when the last unit is gone.
    bool UpdateDecay(float dt);
    void ExplodeOnDestroy();
    // Drops the contents of a cargo pod as at most five loot objects.
    void SplitStack();

    CLoot* Cloot() const;

    float GetDecayAccum() const { return m_DecayAccum; }

private:
    float m_CheckTimer;   // seconds since the last search for players
    float m_UnseenLife;   // seconds until the loot vanishes, starts again near a player
    float m_DecayAccum;   // hit points
};

class CSrvProjectile : public CSrvGameObject  // retail: Projectile
{
};

// A mine. It notices ships and solars with a volume around it; a seeking mine flies to them.
// retail: Mine
class CSrvMine : public CSrvProjectile, public PhySys::CController, public PhySys::CObjectCB
{
public:
    CSrvMine();
    virtual ~CSrvMine();

    unsigned int GetTypeBits() const override;
    bool Destroy(DestroyType kind, unsigned int objID) override;
    bool Create(Archetype::CRootArchetype* arch) override;
    bool Find(const unsigned int& id) override;
    bool Update(float dt) override;
    void DamageSubObj(const SubObjDamage& hit, DamageList& damage) override;
    void MunitionHit(const MunitionImpact& hit, DamageList& damage) override;

    void Added(CObject* obj) override;
    void Deleted(CObject* obj) override;

    // Creates the volume that notices objects.
    void Arm();

    // null when the object is no mine.
    CMine* Cmine() const;

protected:
    // Physics step: accelerates toward the target.
    void do_simulation_controller(IVP_Event_Sim* eventSim,
                                  IVP_U_Vector<IVP_Core>* coreList) override;

private:
    void* m_Phantom;
    unsigned int m_IntruderCount;
    bool m_Seeking;                  // a target is in range
    Vector m_Target;
    bool m_Triggered;                // an object has touched the mine
    unsigned int m_TriggerObjID;
};

class CSrvMunition : public CSrvProjectile  // retail: Munition
{
};

// A guided missile. It notices objects with a volume around it and steers in the physics step.
// retail: Guided
class CSrvGuided : public CSrvMunition, public PhySys::CController, public PhySys::CObjectCB
{
public:
    CSrvGuided();
    virtual ~CSrvGuided();

    unsigned int GetTypeBits() const override;
    bool Destroy(DestroyType kind, unsigned int objID) override;
    bool Create(Archetype::CRootArchetype* arch) override;
    bool Find(const unsigned int& id) override;
    bool Update(float dt) override;
    void DamageSubObj(const SubObjDamage& hit, DamageList& damage) override;
    void MunitionHit(const MunitionImpact& hit, DamageList& damage) override;
    void OnCollision(const CollisionEvent& hit) override;

    // Creates the volume that notices objects.
    virtual void Arm();

    int SetTarget(IObjRW* target, unsigned short subTarget, int sourceClient) override;

    void Added(CObject* obj) override;
    void Deleted(CObject* obj) override;

    // null when the object is no guided missile.
    CGuided* Cguided() const;

protected:
    void do_simulation_controller(IVP_Event_Sim* eventSim,
                                  IVP_U_Vector<IVP_Core>* coreList) override;

    void Seek(const Vector& targetPos, const Vector& targetVel);

private:
    void* m_Phantom;
    bool m_Triggered;                // something has entered the volume
    unsigned int m_TriggerObjID;      // 0 for an object without an id
    unsigned int m_LastSeekStep;      // the physics step of the last Seek
};

class CSrvBullet : public CSrvMunition  // retail: Bullet
{
public:
    unsigned int GetTypeBits() const override;
    bool Create(Archetype::CRootArchetype* arch) override;
    bool Find(const unsigned int& id) override;
    bool Update(float dt) override;
    void DamageSubObj(const SubObjDamage& hit, DamageList& damage) override;
    void MunitionHit(const MunitionImpact& hit, DamageList& damage) override;
    void ExplosionHit(const ExplosionDamageEvent& blast, DamageList& damage) override;
    void OnCollision(const CollisionEvent& hit) override;

    // null when the object is no bullet.
    CBeam* Cbeam() const;
};

class CSrvCounterMeasure : public CSrvProjectile  // retail: CounterMeasure
{
public:
    CSrvCounterMeasure();

    unsigned int GetTypeBits() const override;
    bool Destroy(DestroyType kind, unsigned int objID) override;
    bool Create(Archetype::CRootArchetype* arch) override;
    bool Find(const unsigned int& id) override;
    bool Update(float dt) override;
    void DamageSubObj(const SubObjDamage& hit, DamageList& damage) override;
    void MunitionHit(const MunitionImpact& hit, DamageList& damage) override;

    // Missiles of other owners in range can change their target to this object.
    void DivertMissiles();

    // null when the object is no countermeasure.
    CCounterMeasure* Ccountermeasure() const;
};

// The asteroids and mines of a field near a player. Hits do not damage them.
// CStarSystem::m_MedAsteroids holds them.
namespace SrvAsteroid
{

class CSrvMedAsteroid : public CSrvGameObject  // retail: MedAsteroid
{
public:
    CSrvMedAsteroid();
    virtual ~CSrvMedAsteroid();

    bool Create(Archetype::CRootArchetype* arch) override;
    bool Find(const unsigned int& id) override;
    void DamageSubObj(const SubObjDamage& hit, DamageList& damage) override;
    void MunitionHit(const MunitionImpact& hit, DamageList& damage) override;
    void ExplosionHit(const ExplosionDamageEvent& blast, DamageList& damage) override;
    void ApplyDamageList(DamageList& damage) override;
};

class CSrvMedMine : public CSrvGameObject, public PhySys::CObjectCB  // retail: MedMine
{
public:
    CSrvMedMine();
    virtual ~CSrvMedMine();

    bool Create(Archetype::CRootArchetype* arch) override;
    bool Find(const unsigned int& id) override;
    bool Update(float dt) override;
    void DamageSubObj(const SubObjDamage& hit, DamageList& damage) override;
    void MunitionHit(const MunitionImpact& hit, DamageList& damage) override;
    void ExplosionHit(const ExplosionDamageEvent& blast, DamageList& damage) override;

    void Added(CObject* obj) override;
    void Deleted(CObject* obj) override;

    void Arm(float detectRadius, unsigned int systemID);

private:
    void* m_Phantom;
    unsigned int m_IntruderCount;
    Vector m_Direction;                             // from the mine to the last ship that has entered
    const Archetype::Explosion* m_Explosion;
    float m_RechargeTimer;
    float m_RechargeTime;                           // seconds
    float m_ExplosionOffset;                        // distance of the explosion from the mine
};

} // namespace SrvAsteroid

// The ships that have left through a dock object. Server_UpdateSpace reports them to the
// controllers. ~CSrvShip takes itself out.
extern std::list<CSrvShip*> g_DockExitedShips;
void ShipQueueDockExited(CSrvShip* exitedShip);
void ShipForgetDockExited(const CSrvShip* exitedShip);

// Objects between two systems: a system change without a target system puts them here.
struct InTransitObject
{
    PhySys::CreateParms Parms;   // from LeaveSystem
    CSrvGameObject* Obj;
};
extern std::list<InTransitObject> g_InTransitObjects;

// false when obj is not in the list.
bool Server_TakeInTransit(const CSrvGameObject* obj, PhySys::CreateParms& outParms);

// Also deletes the object and tells the controllers. false when obj is not in the list.
bool Server_DestroyInTransit(CSrvGameObject* obj);

void Server_PushInTransit(CSrvGameObject* obj, const PhySys::CreateParms& parms);

// Tells the controllers which objects have entered or left a phantom.
void Server_PumpPhantomEvents();

// Also finds destroyed objects and objects between two systems (outSys is null then).
bool Server_FindObject(const unsigned int& id, CSrvGameObject*& outObj, CStarSystem*& outSys);

// false for a destroyed object, too; outSys can be set then.
bool Server_FindLiveObject(unsigned int id, CSrvGameObject*& outObj, CStarSystem*& outSys);

// null when it does not exist.
CSrvGameObject* Server_LookupGameObject(unsigned int objID);

// null for a destroyed object, too.
CSrvGameObject* Server_LookupLiveObject(unsigned int flid);

// Where a player who leaves a base appears. outObjID is 0 and outKind (the index in LaunchPos) is
// -1 when it is not at an object. Clears the ExitedBaseID of the player.
class Quaternion;
void Server_GetLaunchPosition(unsigned int playerID, unsigned int* outObjID, int* outKind,
                              Vector* outPos, Quaternion* outOrient);

// pub::ReportFreeTerminal writes the free terminal here during FREE_TERMINAL_REQUEST.
extern int g_ReportedFreeTerminal;
