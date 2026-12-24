// The collision groups of a ship or solar: ArchGroup, ArchGroupManager and ArchGrpTraverser.
//
// Retail: Common.dll, classes CArchGroup and CArchGroupManager.

#pragma once

#include "Exports.h"
#include "Archetype.h"
#include "Csys.h"
#include "CmnMisc.h"
#include "Common/DamageList.h"

#include <cstddef>
#include <map>
#include <vector>

struct CObject;
struct CEqObj;

class COMMON_API ArchGroup  // retail: CArchGroup
{
    friend class ArchGroupManager;

public:
    ArchGroup(const Archetype::CollisionGroup& arch, CEqObj* const ownerObj);
    ~ArchGroup();
    ArchGroup& operator=(const ArchGroup&) = delete;

    void SetRelativeHealth(float frac);
    // 0 to 1.
    double GetRelativeHealth() const;
    // Only sets the fate. DestroyDeadGroups removes the group later.
    void Kill(DamageEntry::SubObjFate fateValue);
    DamageEntry::SubObjFate GetFate() const;
    // Killed or destroyed.
    bool IsDead() const;
    bool IsDestroyed() const;
    void GetCollisionGroupDesc(CollisionGroupDesc& out) const;
    const CacheString& Name() const;
    unsigned short GetID() const;
    // -1 for a destroyed group.
    long GetRootIndex() const;
    bool IsInstInGroup(long instIndex) const;
    // False without an instance.
    bool GetVelocity(Vector& out) const;
    // The centre of the bounding sphere in world space. False without an instance.
    bool GetCenterOfMass(Vector& out) const;
    // Of the bounding sphere. False without an instance.
    bool GetRadius(float& out) const;
    // -1 if the instance does not belong to the group.
    int InstDepthInGroup(long instIndex) const;
    float GetHitPoints() const;
    void SetHitPoints(float newHitPts);
    // Before the latest SetHitPoints, for the listeners of ARCH_GROUP_DAMAGED. Not in the original.
    float GetPreviousHitPoints() const;
    double GetMaxHitPoints() const;
    // The id of the group's type in collision_groups.ini, 0 without one.
    unsigned GetCollisionGroupType() const;
    // The caller takes over the reference.
    CObject* RetrieveDestroyedObj();
    bool Separable() const;
    bool DestroysParent() const;
    bool IsRootHealthProxy() const;
    const IDString& ExplosionTypeName() const;
    const IDString& DebrisTypeName() const;
    float ExplosionParentImpulse() const;
    float ExplosionGroupImpulse() const;
    unsigned LinkedEquipmentType() const;
    float LinkedEquipmentDamage() const;
    float ExplosionResistance() const;
    const Archetype::DamageObjInfoList& ParentDamageObjs() const;
    const Archetype::DamageObjInfoList& GroupDamageObjs() const;
    const std::vector<Archetype::GroupFuse>& FuseIgnitions() const;

protected:
    void Destroy();
    // Loads the archetypes of the damage objects.
    void LoadDamageObjs();
    // Releases them.
    void FreeDamageObjs();
    // Attaches the damage objects to the hardpoints of target that have none yet.
    void AttachDamageObjs(CObject* target, const Archetype::DamageObjInfoList& list) const;
    // The sphere around the instances of the group, in the space of the root instance.
    void GetBoundingSphere(float& outRadius, Vector& outCenter) const;

public:
    enum State
    {
        STATE_ALIVE = 1,
        STATE_KILLED = 2,
        STATE_DESTROYED = 3,
    };

    State GetState() const { return m_State; }

private:
    // False for a destroyed group and for one without a part in the model.
    bool HasInstance() const;
    void UpdateBounds() const;

    CEqObj* m_Owner;
    const Archetype::CollisionGroup* m_Arch;
    int m_RootIndex;                              // -1 for none
    float m_HitPts;
    float m_PreviousHitPts;
    State m_State;
    DamageEntry::SubObjFate m_Fate;
    CObject* m_DestroyedObj;
    // Filled by UpdateBounds.
    mutable bool m_BoundsValid;
    mutable float m_BoundRadius;
    mutable Vector m_BoundCenter;
};

// The state of a walk over the groups.
class COMMON_API ArchGrpTraverser  // retail: CArchGrpTraverser
{
public:
    void Restart();

private:
    friend class ArchGroupManager;
    bool m_AtStart = true;
    unsigned short m_CurrentKey = 0;
};

// The groups by id. The manager owns them.
class COMMON_API ArchGroupManager  // retail: CArchGroupManager
{
public:
    ArchGroupManager();
    ~ArchGroupManager();

    bool Init(CEqObj* ownerObj);
    // Takes over the group. False for an id that exists; the caller then keeps the group.
    bool AddNewArchGroup(ArchGroup* group);
    int Clear();
    int NumLiving() const;
    bool DestroyDeadGroups();
    // Deletes the group. DestroyDeadGroups and DestroyGroups keep a destroyed group in the map.
    bool DeleteArchGroup(unsigned short groupID);
    // Destroys the groups that have a fate in list, and those that were killed before.
    bool DestroyGroups(const DamageList& list);
    ArchGroup* FindByID(unsigned short groupID);
    const ArchGroup* FindByID(unsigned short groupID) const;
    int Size() const;
    // With checkDestroyed only a destroyed group counts.
    bool IsOnMap(unsigned short groupID, bool checkDestroyed) const;
    // Only groups that are not killed. Compares the pointers of the names.
    ArchGroup* FindByName(const CacheString& name);
    const ArchGroup* FindByName(const CacheString& name) const;
    // In the order of the ids. After null the walk starts again.
    ArchGroup* Traverse(ArchGrpTraverser& traverser);
    const ArchGroup* Traverse(ArchGrpTraverser& traverser) const;
    // The innermost group that contains the instance, or SUBOBJ_ID_NONE.
    unsigned short InstToSubObjID(long instIndex) const;

protected:
    void DestroyDeadGroup(ArchGroup& group);
    // Destroys the groups below deadGroup. A living one is an error: it is logged and deleted.
    void DestroyLowerGroups(const ArchGroup& deadGroup);

    static const int MAX_GROUP_DEPTH;

private:
    CEqObj* m_Owner;
    std::map<unsigned short, ArchGroup*> m_Groups;   // owned
};
