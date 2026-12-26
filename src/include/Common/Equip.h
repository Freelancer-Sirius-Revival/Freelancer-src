// The equipment classes: CEquip, its bases for internal, external and attached equipment, the cargo
// and EquipManager.
//
// See docs/re/common_physys.md.
//
// Retail: Common.dll, class CEquip and its subclasses.

#pragma once

#include "Exports.h"

#include "Archetype.h"
#include "EquipDesc.h"
#include "EquipmentArchetype.h"
#include "Hardpoint.h"
#include "DamageList.h"

#include <cstddef>
#include <list>
#include <memory>
#include <vector>

struct CEqObj;
class CEquip;
class CECargo;
class CECargoPod;
struct CObject;
struct CSimple;
struct CShip;
class CAttachedEquip;
struct IObjRW;
struct IObjInspect;
struct EquipStatus;  // IObjInspect.h

struct IObject
{
    enum ThrustEquipType
    {
        THRUST_EQUIP_NORMAL = 0,
        THRUST_EQUIP_ENGINE = 1,
        THRUST_EQUIP_THRUSTER = 2,
        THRUST_EQUIP_TRADELANE = 3,
        THRUST_EQUIP_CRUISE = 4,
        THRUST_EQUIP_COUNT
    };
};

typedef IObject::ThrustEquipType ThrustEquipType;
const ThrustEquipType THRUST_EQUIP_NORMAL = IObject::THRUST_EQUIP_NORMAL;
const ThrustEquipType THRUST_EQUIP_ENGINE = IObject::THRUST_EQUIP_ENGINE;
const ThrustEquipType THRUST_EQUIP_THRUSTER = IObject::THRUST_EQUIP_THRUSTER;
const ThrustEquipType THRUST_EQUIP_TRADELANE = IObject::THRUST_EQUIP_TRADELANE;
const ThrustEquipType THRUST_EQUIP_CRUISE = IObject::THRUST_EQUIP_CRUISE;

// The bay doors of a ship. Without a door animation the bay opens and closes at once.
enum BayState
{
    BAY_CLOSED = 0,
    BAY_CLOSING = 1,
    BAY_OPEN = 2,
    BAY_OPENING = 3
};

enum EquipType
{
    EQUIP_TYPE_NONE = 0,   // also for damage that is not for equipment
    EQUIP_TYPE_LIGHT = 1,
    EQUIP_TYPE_ATTACHED_FX = 2,
    EQUIP_TYPE_MINE_DROPPER = 0x20,
    EQUIP_TYPE_CM_DROPPER = 0x40,
    EQUIP_TYPE_GUN = 0x80,
    EQUIP_TYPE_SHIELD = 0x100,
    EQUIP_TYPE_SHIELD_GEN = 0x200,
    EQUIP_TYPE_THRUSTER = 0x400,
    EQUIP_TYPE_CARGO_POD = 0x800,
    EQUIP_TYPE_CLOAK = 0x1000,
    EQUIP_TYPE_CARGO = 0x10000,
    EQUIP_TYPE_ENGINE = 0x20000,
    EQUIP_TYPE_POWER = 0x40000,
    EQUIP_TYPE_SCANNER = 0x80000,
    EQUIP_TYPE_TRACTOR = 0x100000,
    EQUIP_TYPE_REPAIR_DROID = 0x200000,
    EQUIP_TYPE_INTERNAL_FX = 0x400000,
    EQUIP_TYPE_TRADE_LANE = 0x800000,
    EQUIP_TYPE_ARMOR = 0x1000000
};

// IAnimation2::CreatePlayback returns this for a name that the script does not have.
constexpr int NO_ANIM_SCRIPT = -1;

// Owns a playback of DALib::g_Anim. Release and the destructor stop it and destroy the script.
// AnimDB::Rem must be called before, if the script was added there; Stop does both.
struct AnimScriptRef
{
    int Index;                          // NO_ANIM_SCRIPT for none

    AnimScriptRef()
        : Index(NO_ANIM_SCRIPT)
    {
    }
    AnimScriptRef& operator=(const AnimScriptRef&) = delete;
    ~AnimScriptRef();

    // Gets the animation from the script of the object's archetype. False if the script has none of
    // this name.
    bool Open(const CObject& object, const char* animName);
    // Plays from the present position. PLAY_FLAG_LOOP, PLAY_FLAG_REVERSE or 0. AnimDB advances it.
    void Play(unsigned flags) const;
    void Stop();
    void Release();
};

// A listener for the events of equipment and objects. The client and the server implement it.
struct INotify
{
    // The comments name the type behind param. It is null where they name none.
    enum Event
    {
        // unsigned char*, 1 for opening, 0 for closing. A door that turns back while it moves sends
        // no second event.
        DOCK_ANIM_STARTED            = 0x0,

        // int*, a GateStateCode.
        SOLAR_GATE_STATE_CHANGED     = 0x1,
        // unsigned char*, 1 for opening, 0 for closing.
        BAY_STATE_CHANGED           = 0x2,
        // The id. The lifetime of equipment has ended; the client plays "weapon_expired".
        EQUIP_EXPIRED              = 0x3,
        // The same for cargo; the client plays "cargo_expired".
        CARGO_EXPIRED              = 0x4,
        // CAttachedEquip*. The equipment became debris.
        EQUIP_SEPARATED            = 0x5,
        // CAttachedEquip*. The equipment was removed without debris.
        EQUIP_DETACHED_IN_PLACE      = 0x6,
        // ArchGroup*. The group became debris.
        ARCH_GROUP_SEPARATED        = 0x7,
        // ArchGroup*. The group was removed without debris.
        ARCH_GROUP_DETACHED_IN_PLACE  = 0x8,
        // ArchGroup*.
        ARCH_GROUP_DAMAGED          = 0x9,
        // The equipment id.
        EQUIP_DESTROYING           = 0xa,
        EQUIP_ACTIVATING           = 0xb,
        EQUIP_DEACTIVATING         = 0xc,
        // The id of the collision group, once for each exhaust nozzle on it.
        ARCH_GROUP_DESTROYED        = 0xd,
        // CruiseState*.
        ENGINE_CRUISE_STATE_CHANGED  = 0xe,
        // A thruster lacks the power for its thrust.
        NOT_ENOUGH_POWER            = 0xf,
        // The strongest generator of a shield has another archetype.
        SHIELD_GENERATOR_SET_CHANGED = 0x10,
        // bool*.
        SHIELD_ONLINE_STATE_CHANGED  = 0x11,
        // The health of a shield fell to its offline threshold.
        SHIELD_WENT_OFFLINE         = 0x12,
        // A shield comes back.
        SHIELD_CAN_REACTIVATE       = 0x13,
        // TractorFailureCode*.
        TRACTOR_TARGET_REJECTED     = 0x14,
        // TractorArm*. The target is lost or no longer valid.
        TRACTOR_ARM_FAILED          = 0x15,
        // TractorArm*.
        TRACTOR_ARM_REACHED_TARGET   = 0x17,
        // TractorArm*. The loot can be taken in.
        TRACTOR_ARM_ACQUIRE_TIME_UP   = 0x18,
        // A missile in the AI range has the owner as its target. The client and the server drop a
        // counter-measure then.
        INCOMING_MISSILE_DETECTED   = 0x19,
    };

    enum GateStateCode
    {
        GATE_STATE_OPENING = 0,
        GATE_STATE_OPEN = 1,
        GATE_STATE_CLOSING = 2,
        GATE_STATE_CLOSED = 3,
    };

    virtual void Notify(Event code, void* param) = 0;
};

class COMMON_API CEquip
{
public:
    CEquip(unsigned typeBits, CEqObj* ownerObj, unsigned short equipID,
           const Archetype::CEquipmentArchetype* arch, bool missionFlag);
    virtual ~CEquip();

    static void* operator new(size_t size) noexcept;
    static void operator delete(void* block);

    CEquip(const CEquip&) = delete;
    CEquip& operator=(const CEquip&) = delete;

    virtual bool IsActive() const;
    virtual bool IsDestroyed() const;
    virtual bool IsFunctioning() const;
    virtual bool IsDisabled() const;
    virtual bool IsTemporary() const;
    virtual bool CanDelete() const;
    // A collision group of the owner was destroyed.
    virtual void NotifyArchGroupDestroyed(unsigned short subObjID);
    virtual bool IsLootable() const;
    virtual bool Update(float dt, unsigned flags);
    virtual bool GetEquipDesc(EquipDesc& desc) const;
    virtual void GetStatus(EquipStatus& outStatus) const;
    virtual bool Activate(bool on);
    virtual void Destroy();
    virtual float GetMaxHitPoints() const;
    virtual float GetHitPoints() const;
    virtual void SetHitPoints(float hit);
    // 0 to 1.
    virtual double GetRelativeHealth() const;
    // False without a hardpoint.
    virtual bool GetConnectionPosition(Vector* outPos, Matrix* outMatrix) const;
    virtual bool EnableController();
    virtual bool DisableController();
    virtual bool IsControllerEnabled() const;

    unsigned GetType() const;
    unsigned short GetID() const;
    const Archetype::CEquipmentArchetype* EquipArch() const;
    Archetype::CEquipmentArchetype* GetArch() const { return m_Arch; }
    CEqObj* GetOwner() const;
    // For log lines. The next call for any equipment overwrites the text.
    const char* IdentifyEquipment() const;
    void ConnectServerEquip(INotify* notifyParam);
    void ConnectClientEquip(INotify* notifyParam);
    void NotifyDisconnecting(const INotify* notifyParam);
    void Notify(INotify::Event code, void* param);

protected:
    CEqObj* m_Owner;
    unsigned short m_ID;
    Archetype::CEquipmentArchetype* m_Arch;
    bool m_Active;
    bool m_Destroyed;
    bool m_Mission;

private:
    unsigned m_Type;
    INotify* m_ServerNotify;
    INotify* m_ClientNotify;
};

// equip as a T if its type is one of typeMask, else null.
template <class T>
T* EquipCast(CEquip* equip, unsigned typeMask)
{
    if (equip == nullptr || (equip->GetType() & typeMask) == 0)
        return nullptr;
    return static_cast<T*>(equip);
}

template <class T>
const T* EquipCast(const CEquip* equip, unsigned typeMask)
{
    return EquipCast<T>(const_cast<CEquip*>(equip), typeMask);
}

class COMMON_API CInternalEquip : public CEquip
{
public:
    CInternalEquip(unsigned typeBits, CEqObj* ownerObj, unsigned short equipID,
                   const Archetype::CEquipmentArchetype* arch, bool missionFlag);
    virtual ~CInternalEquip();

    virtual bool GetEquipDesc(EquipDesc& desc) const override;

    static CInternalEquip* __cdecl Cast(CEquip* equip);  // retail: cast
    static const CInternalEquip* __cdecl Cast(const CEquip* equip);  // retail: cast
};

// Equipment on a hardpoint of its owner.
class COMMON_API CExternalEquip : public CEquip
{
public:
    CExternalEquip(unsigned typeBits, CEqObj* ownerObj, unsigned short equipID,
                   const Archetype::CEquipmentArchetype* arch, bool missionFlag);
    virtual ~CExternalEquip();

    virtual bool GetEquipDesc(EquipDesc& desc) const override;
    // Also true while it is not connected.
    virtual bool IsDestroyed() const override;
    virtual void Destroy() override;
    virtual bool GetConnectionPosition(Vector* outPos, Matrix* outMatrix) const override;
    virtual bool IsConnected() const;
    // Finds the hardpoint on the owner. False if it does not exist.
    virtual bool Connect(const char* hpName);
    virtual CacheString GetParentHPName() const;
    virtual long GetParentConnector(bool search) const;
    // The hardpoint in the space of the part that carries it.
    virtual bool GetHardPointInfo(HardpointInfo& info) const;
    // Always returns false. out is zero while it is not connected.
    virtual bool GetVelocity(Vector& out) const;
    // The position of the part that carries the hardpoint. Always returns false. out is zero while
    // it is not connected.
    virtual bool GetCenterOfMass(Vector& out) const;
    static CExternalEquip* __cdecl Cast(CEquip* equip);  // retail: cast
    static const CExternalEquip* __cdecl Cast(const CEquip* equip);  // retail: cast

protected:
    virtual void Disconnect();
    // Disconnects the equipment if it was on the destroyed group.
    void DisconnectFromGroup(unsigned short groupID);

public:
    int GetConnectionIndex() const { return m_ConnectionIndex; }

private:
    CacheString m_HardpointName;
    int m_ConnectionIndex;
};

// Connects the engine instance of attached equipment to its owner.
class COMMON_API CAttachmentObj
{
public:
    virtual ~CAttachmentObj();
    virtual long GetRootIndex() const = 0;
    virtual CObject* GetPhysicsOwner() const = 0;
    virtual void EnableCollisions(bool enable) = 0;
    virtual bool Connect(const CAttachedEquip* equip) = 0;
    virtual CObject* Disconnect(const CAttachedEquip* equip, bool makeDebris) = 0;
};

class COMMON_API CNonPhysAttachment : public CAttachmentObj
{
public:
    CNonPhysAttachment();
    virtual ~CNonPhysAttachment();

    virtual long GetRootIndex() const;
    virtual CObject* GetPhysicsOwner() const;
    virtual void EnableCollisions(bool enable);
    virtual bool Connect(const CAttachedEquip* equip);
    virtual CObject* Disconnect(const CAttachedEquip* equip, bool makeDebris);

private:
    long m_EngineInstanceID;
    unsigned m_HPCRC;
    bool m_Collisions;
    // The ShieldPart flag of the entry in the owner's PartMap while collisions are off.
    bool m_CachedShieldFlag;
};

class COMMON_API CPhysAttachment : public CAttachmentObj
{
public:
    CPhysAttachment();
    virtual ~CPhysAttachment();

    virtual long GetRootIndex() const;
    virtual CObject* GetPhysicsOwner() const;
    virtual void EnableCollisions(bool enable);
    virtual bool Connect(const CAttachedEquip* equip);
    virtual CObject* Disconnect(const CAttachedEquip* equip, bool makeDebris);

private:
    CObject* m_EquipObject;
};

// Equipment with a mesh of its own on a hardpoint. If the hardpoint belongs to the physics part of
// the owner, the equipment is part of the owner's body (CNonPhysAttachment), otherwise it gets its
// own body (CPhysAttachment).
class COMMON_API CAttachedEquip : public CExternalEquip
{
public:
    CAttachedEquip(unsigned typeBits, CEqObj* ownerObj, unsigned short equipID,
                   const Archetype::CEquipmentArchetype* arch, bool missionFlag);
    virtual ~CAttachedEquip();

    virtual bool Update(float dt, unsigned flags) override;
    virtual float GetHitPoints() const override;
    virtual void SetHitPoints(float hit) override;
    virtual bool IsConnected() const override;
    virtual bool Connect(const char* hpName) override;
    virtual bool GetVelocity(Vector& out) const override;
    // The centre of the bounding sphere in world space. False while it is not connected.
    virtual bool GetCenterOfMass(Vector& out) const override;
    virtual int GetToughness() const;
    virtual bool GetRadius(float& outRadius) const;
    // True if instIndex belongs to the equipment.
    virtual bool IsInstOnEquip(long instIndex) const;
    virtual long GetRootIndex() const;
    virtual void SetFate(DamageEntry::SubObjFate fateValue);
    CObject* GetPhysicsOwner() const;
    // The caller takes over the reference.
    CObject* RetrieveDebrisObject();
    const Archetype::CAttachedEquipmentArchetype* AttachedEquipArch() const;
    static CAttachedEquip* __cdecl Cast(CEquip* equip);  // retail: cast
    static const CAttachedEquip* __cdecl Cast(const CEquip* equip);  // retail: cast

protected:
    virtual void Disconnect() override;
    // In the space of the root instance.
    virtual void ComputeBoundingSphere(float& outRadius, Vector& outCenter) const;

public:
    CAttachmentObj* GetAttachment() const { return m_Attachment.get(); }
    CObject* GetDebris() const { return m_Debris; }

private:
    std::unique_ptr<CAttachmentObj> m_Attachment;
    CObject* m_Debris;
    float m_HitPts;

protected:
    DamageEntry::SubObjFate m_Fate;     // DESTROYED at the start

private:
    // Filled by the first GetCenterOfMass or GetRadius.
    mutable bool m_BoundsValid;
    mutable float m_BoundRadius;
    mutable Vector m_BoundCenter;
};

class COMMON_API CECargo : public CInternalEquip
{
public:
    CECargo(CEqObj* ownerObj, unsigned short equipID, const Archetype::CEquipmentArchetype* arch,
            bool missionFlag);
    virtual ~CECargo();

    virtual bool IsDestroyed() const override;
    virtual void Destroy() override;
    virtual float GetHitPoints() const override;
    virtual void SetHitPoints(float hit) override;
    virtual bool GetEquipDesc(EquipDesc& desc) const override;
    // 1 for cargo with 0 hit points in the archetype. Other equipment has 0.
    virtual double GetRelativeHealth() const override;
    virtual unsigned GetType() const;
    virtual void Init(float healthFrac, unsigned stackCount, const CacheString& hardpoint);

    const CECargoPod* GetContainer() const;

    void AddToStack(unsigned amount, float healthFrac);
    // Also sets the hit points to the maximum.
    void RemoveFromStack(unsigned amount);
    float GetDecayDamagePerSecond() const;
    unsigned GetCount() const;
    void SetCount(unsigned count);
    static CECargo* Cast(CEquip* equip) { return EquipCast<CECargo>(equip, EQUIP_TYPE_CARGO); }
    static const CECargo* Cast(const CEquip* equip) { return EquipCast<CECargo>(equip, EQUIP_TYPE_CARGO); }

    CECargoPod* GetCargoPod() const { return m_CargoPod; }
    void SetCargoPod(CECargoPod* pod) { m_CargoPod = pod; }

private:
    CECargoPod* m_CargoPod;
    float m_HitPts;
    unsigned m_Count;
};

constexpr unsigned ALL_EQUIP_TYPES = 0xFFFFFFFF;

class COMMON_API EquipTraverser  // retail: CEquipTraverser
{
public:
    EquipTraverser();
    explicit EquipTraverser(int typeMask);
    EquipTraverser(int typeMask, bool includeDestroyed);
    void Restart();

    // Traverse visits the external list first, ReverseTraverse the internal one.
    enum
    {
        STATE_START = 0,
        STATE_EXTERNAL = 1,
        STATE_SECOND_LIST = 2,
        STATE_INTERNAL = 3,
    };
    unsigned TypeMask;
    bool IncludeDestroyed;
    int State;
    CEquip* Current;                  // the last result
};

class COMMON_API EquipManager  // retail: CEquipManager
{
public:
    EquipManager();
    ~EquipManager();

    bool Init(CEqObj* ownerObj);
    bool AddNewEquipment(CEquip* equip);
    void Clear();
    // Deletes all equipment for which CanDelete is true and returns its number.
    int CleanUp();
    int Size() const;
    bool HasDecayingCargo() const;
    const CEquip* FindFirst(unsigned typeMask) const;
    CEquip* FindFirst(unsigned typeMask);
    CEquip* Traverse(EquipTraverser& walk);
    const CEquip* Traverse(EquipTraverser& walk) const;
    // The same items in the reverse order.
    CEquip* ReverseTraverse(EquipTraverser& walk);
    const CEquip* ReverseTraverse(EquipTraverser& walk) const;
    CEquip* FindByID(unsigned short equipID);
    const CEquip* FindByID(unsigned short equipID) const;
    CExternalEquip* FindByHardpoint(const CacheString& hardpoint);
    const CExternalEquip* FindByHardpoint(const CacheString& hardpoint) const;
    // The id of the attached equipment that instance belongs to, or SUBOBJ_ID_NONE.
    unsigned short InstToSubObjID(long instance) const;
    // True if other and the equipment have the same ids and archetypes and nearly the same health.
    // Other hardpoints are allowed.
    bool VerifyListSync(const EquipDescList& other) const;

private:
    int CleanUp(std::list<CEquip*>& list);
    static void __cdecl Clear(std::list<CEquip*>& list);

public:
    unsigned GetExternalCount() const { return (unsigned)m_External.size(); }
    unsigned GetInternalCount() const { return (unsigned)m_Internal.size(); }
    int GetDecayingCargoCount() const { return m_DecayingCargoCount; }

private:
    CEqObj* m_Owner;
    // The lists own their equipment.
    std::list<CEquip*> m_External;
    std::list<CEquip*> m_Internal;
    int m_DecayingCargoCount;
};
