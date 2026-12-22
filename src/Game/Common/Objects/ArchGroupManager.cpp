// The collision groups of an object.
//
// Retail: Common.dll, Common\CArchGroupManager.cpp.

#include "Common/Object.h"
#include "Common/EqObj.h"
#include "Common/Hierarchy.h"
#include "X86Math/X86Math.h"

#include "Common/FLIDMaker.h"
#include "Common/PhySys.h"
#include "Common/CmnMisc.h"
#include "Common/Geometry.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "DACOM/DACOM.h"

#include <cmath>
#include <list>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

ArchGroup::ArchGroup(Archetype::CollisionGroup const& groupArch, CEqObj* const ownerObj)
{
    m_Owner = ownerObj;
    m_Arch = &groupArch;
    m_HitPts = (float)groupArch.HitPts;
    m_State = STATE_ALIVE;
    m_Fate = DamageEntry::SubObjFate::NONE;
    m_DestroyedObj = nullptr;
    m_BoundsValid = false;
    m_BoundRadius = 0.0f;
    m_BoundCenter = {0.0f, 0.0f, 0.0f};

    m_RootIndex = FindChild(ownerObj->GetIndex(), groupArch.ObjName.Value);

    LoadDamageObjs();
}

// Retail: 0x062a01e0
ArchGroup::~ArchGroup()
{
    if (m_DestroyedObj != nullptr)
        m_DestroyedObj->Release();
    FreeDamageObjs();
}

// Retail: 0x062a0e00
void ArchGroup::LoadDamageObjs()
{
    for (Archetype::DamageObjInfo const& damageObj : m_Arch->DmgObjs.Items)
    {
        Archetype::CRootArchetype* const simple = Archetype::GetSimple(damageObj.Arch.ID);
        if (simple != nullptr)
            simple->Load();
    }
    for (Archetype::DamageObjInfo const& damageObj : m_Arch->GroupDmgObjs.Items)
    {
        Archetype::CRootArchetype* const simple = Archetype::GetSimple(damageObj.Arch.ID);
        if (simple != nullptr)
            simple->Load();
    }
}

// Retail: 0x062a0e70
void ArchGroup::FreeDamageObjs()
{
    for (Archetype::DamageObjInfo const& damageObj : m_Arch->DmgObjs.Items)
    {
        Archetype::CRootArchetype* const simple = Archetype::GetSimple(damageObj.Arch.ID);
        if (simple != nullptr)
            simple->Release();
    }
    for (Archetype::DamageObjInfo const& damageObj : m_Arch->GroupDmgObjs.Items)
    {
        Archetype::CRootArchetype* const simple = Archetype::GetSimple(damageObj.Arch.ID);
        if (simple != nullptr)
            simple->Release();
    }
}

// Retail: 0x062a0c10
void ArchGroup::AttachDamageObjs(CObject* target, Archetype::DamageObjInfoList const& list) const
{
    for (Archetype::DamageObjInfo const& info : list.Items)
    {
        CacheString const& hpName = info.Hardpoint;

        long handle = INVALID_INSTANCE_INDEX;
        HardpointInfo hpInfo;
        if (!FindHardpointPS(target->GetIndex(), info.Hardpoint.Value, handle, hpInfo))
            continue;
        if (m_Owner->IsDamagedObjAttached(hpName))
            continue;

        // An unknown archetype is left out.
        Archetype::CRootArchetype* simple = Archetype::GetSimpleByName(info.Arch);
        if (simple == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Collision group %s of archetype 0x%08x names damage object "
                  "0x%08x for hardpoint %s, which is no simple archetype; it is left out\n",
                  __FILE__, __LINE__, m_Arch->ObjName.Value,
                  m_Owner->GetArchetype()->GetID(), info.Arch.ID, hpName.Value);
            continue;
        }

        m_Owner->AttachingDamagedObj(hpName);
        simple->Load();
        if (simple->Companion != nullptr)
            simple->Companion->Load(0);

        CObject* obj = CObject::Alloc(CObject::CLASS_OBJECT);
        simple->CreateInstance(obj);
        obj->Open(simple);

        NameKey childKey;
        childKey.Name = "DpConnect";
        childKey.CRC = DACOM_CRC::GetCRC32("DpConnect");
        NameKey parentKey;
        parentKey.Name = info.Hardpoint.Value;
        parentKey.CRC = DACOM_CRC::GetCRC32(info.Hardpoint.Value);
        if (DALib::g_Hardpoint->ConnectHardpoints(handle, &parentKey,
                                                obj->GetIndex(), &childKey) == 0)
        {
            DALib::g_Engine->UpdateInstance(obj->GetIndex(), 0, 0.0f);

            PhySys::CreateParms phy;
            phy.Mass = simple->Mass;
            phy.SystemID = m_Owner->PhysicsSystemID;
            strcpy(phy.Name, PhySys::GetCollisionGroup(target));
            PhySys::BuildIVPReal(obj, phy);
            PhySys::Attach(target, obj);
        }
        simple->Release();
    }
}

// Retail: 0x062a0270
void ArchGroup::SetRelativeHealth(float frac)
{
    // Rounded to float once: the value reaches a packet.
    m_HitPts = (float)((double)m_Arch->HitPts * frac);
}

// Retail: 0x062a0260
double ArchGroup::GetRelativeHealth() const
{
    return (double)m_HitPts / m_Arch->HitPts;
}

// Retail: 0x062a02d0
void ArchGroup::Kill(DamageEntry::SubObjFate fateValue)
{
    m_State = STATE_KILLED;
    m_Fate = fateValue;
}

// Retail: 0x062a0160
DamageEntry::SubObjFate ArchGroup::GetFate() const
{
    return m_Fate;
}

// Only a separable group leaves the object.
// Retail: 0x062a0450
void ArchGroup::Destroy()
{
    if (m_Arch->Separable && m_RootIndex != INVALID_INSTANCE_INDEX)
    {
        AttachDamageObjs(m_Owner, ParentDamageObjs());

        if (m_Fate == DamageEntry::SubObjFate::SEPARATED)
        {
            Vector parentPush;
            Vector childPush;
            Vector point;
            ComputeExplosiveImpulses(m_RootIndex, parentPush, childPush, point);
            parentPush.x = parentPush.x * m_Arch->ParentImpulse;
            parentPush.y = parentPush.y * m_Arch->ParentImpulse;
            parentPush.z = parentPush.z * m_Arch->ParentImpulse;
            childPush.x = childPush.x * m_Arch->ChildImpulse;
            childPush.y = childPush.y * m_Arch->ChildImpulse;
            childPush.z = childPush.z * m_Arch->ChildImpulse;

            // The id of the owner in base 24 is the collision group of the debris.
            PhySys::DetachParms parms;
            parms.LinearDamping = 0.0f;
            parms.AngularDamping = {0.0f, 0.0f, 0.0f};
            parms.Mass = m_Arch->Mass;
            if (m_Arch->HasRotationInertia)
            {
                parms.Inertia.x = m_Arch->RotationInertiaX;
                parms.Inertia.y = m_Arch->RotationInertiaY;
                parms.Inertia.z = m_Arch->RotationInertiaZ;
                parms.HasInertia = 1;
            }
            _itoa((int)m_Owner->GetID(), parms.Name, PhySys::COLLISION_GROUP_NAME_RADIX);

            m_DestroyedObj = DetachInstance(m_RootIndex, parms);
            if (m_DestroyedObj != nullptr)
            {
                AttachDamageObjs(m_DestroyedObj, GroupDamageObjs());
                if (m_DestroyedObj->BodyPtr != nullptr)
                    PhySys::AddImpulseAtPoint(m_DestroyedObj, childPush, point);
                if (m_Owner->BodyPtr != nullptr)
                    PhySys::AddImpulseAtPoint(m_Owner, parentPush, point);
                m_Owner->Notify(INotify::ARCH_GROUP_SEPARATED, this);
            }
        }
        else if (m_Fate == DamageEntry::SubObjFate::DISAPPEAR ||
                 m_Fate == DamageEntry::SubObjFate::LOOT ||
                 m_Fate == DamageEntry::SubObjFate::FUSE_LOOT)
        {
            m_Owner->Notify(INotify::ARCH_GROUP_DETACHED_IN_PLACE, this);
            DetachInstanceInPlace(m_RootIndex);
        }
        m_RootIndex = INVALID_INSTANCE_INDEX;
    }
    m_State = STATE_DESTROYED;
}

// Retail: 0x062a0130
bool ArchGroup::IsDead() const
{
    return m_State == STATE_KILLED || m_State == STATE_DESTROYED;
}

// Retail: 0x062a0150
bool ArchGroup::IsDestroyed() const
{
    return m_State == STATE_DESTROYED;
}

// Retail: 0x062a0280
void ArchGroup::GetCollisionGroupDesc(CollisionGroupDesc& out) const
{
    // Rounded to float once: the value reaches a packet.
    out.ID = m_Arch->ID;
    out.Health = (float)((double)m_HitPts / m_Arch->HitPts);
}

// Retail: 0x062a06b0
CacheString const& ArchGroup::Name() const
{
    return m_Arch->ObjName;
}

// Retail: 0x062a0120
unsigned short ArchGroup::GetID() const
{
    return m_Arch->ID;
}

// Retail: 0x062a02a0
long ArchGroup::GetRootIndex() const
{
    if (m_State == STATE_DESTROYED)
        return INVALID_INSTANCE_INDEX;
    return m_RootIndex;
}

// Retail: 0x062a02b0
bool ArchGroup::IsInstInGroup(long instIndex) const
{
    if (m_State == STATE_DESTROYED)
        return false;
    return IsDescendant(m_RootIndex, instIndex);
}

// Retail: 0x062a0300
bool ArchGroup::GetVelocity(Vector& out) const
{
    out = {0.0f, 0.0f, 0.0f};
    if (m_State == STATE_DESTROYED || m_RootIndex == INVALID_INSTANCE_INDEX)
        return false;
    out = PhySys::GetVelocity(static_cast<CObject const*>(DALib::g_Engine->GetInstanceUserData(m_RootIndex)));
    return true;
}

// Retail: 0x062a07a0
void ArchGroup::GetBoundingSphere(float& outRadius, Vector& outCenter) const
{
    // The sphere starts at the middle of the box around all spheres and grows until it covers each
    // one.

    long const rootInst = (m_State == STATE_DESTROYED) ? INVALID_INSTANCE_INDEX : m_RootIndex;

    float rootExtent = 0.0f;
    Vector rootLocal = { 0.0f, 0.0f, 0.0f };
    DALib::g_Engine->GetInstanceExtent(rootInst, INSTANCE_EXTENT_SELF, &rootExtent, &rootLocal);

    Transform const rootXform =
        *DALib::g_Engine->GetInstanceTransform(rootInst);

    Vector const rootCenter = TransformPoint(rootXform, rootLocal);

    float minX = (float)((double)rootCenter.x - rootExtent);
    float maxX = (float)((double)rootCenter.x + rootExtent);
    float minY = (float)((double)rootCenter.y - rootExtent);
    float maxY = (float)((double)rootCenter.y + rootExtent);
    float minZ = (float)((double)rootCenter.z - rootExtent);
    float maxZ = (float)((double)rootCenter.z + rootExtent);

    std::vector<Geometry::Sphere> childSpheres;

    for (InstanceIndex child = DALib::g_Engine->GetRelatedInstance(
             rootInst, RELATED_DESCENDANTS, INVALID_INSTANCE_INDEX);
         child != INVALID_INSTANCE_INDEX;
         child = DALib::g_Engine->GetRelatedInstance(rootInst, RELATED_DESCENDANTS, child))
    {
        if (m_Owner->InstToSubobjID(child) != m_Arch->ID)
            continue;

        float childExtent = 0.0f;
        Vector childLocal;
        DALib::g_Engine->GetInstanceExtent(child, INSTANCE_EXTENT_SELF, &childExtent, &childLocal);

        Transform const* const childXform =
            DALib::g_Engine->GetInstanceTransform(child);
        Vector const childCenter = TransformPoint(*childXform, childLocal);

        Geometry::Sphere entry;
        entry.center = childCenter;
        entry.radius = childExtent;
        childSpheres.push_back(entry);

        // The sums are rounded to float only where they are stored.
        double const candMinX = (double)childCenter.x - childExtent;
        if (!(minX < candMinX))
            minX = (float)candMinX;
        double const candMaxX = (double)childCenter.x + childExtent;
        if (!(maxX > candMaxX))
            maxX = (float)candMaxX;
        double const candMinY = (double)childCenter.y - childExtent;
        if (!(minY < candMinY))
            minY = (float)candMinY;
        double const candMaxY = (double)childCenter.y + childExtent;
        if (!(maxY > candMaxY))
            maxY = (float)candMaxY;
        double const candMinZ = (double)childCenter.z - childExtent;
        if (!(minZ < candMinZ))
            minZ = (float)candMinZ;
        double const candMaxZ = (double)childCenter.z + childExtent;
        if (!(maxZ > candMaxZ))
            maxZ = (float)candMaxZ;
    }

    // Only the z sum is rounded before it is halved.
    outCenter.x = (float)(((double)maxX + minX) * 0.5);
    outCenter.y = (float)(((double)maxY + minY) * 0.5);
    float const sumZ = (float)((double)maxZ + minZ);
    outCenter.z = (float)((double)sumZ * 0.5);

    // spanX is not rounded.
    double const spanX = (double)maxX - minX;
    float const spanY = (float)((double)maxY - minY);
    float const spanZ = (float)((double)maxZ - minZ);
    double maxSpan = (spanX > spanY) ? spanX : (double)spanY;
    if (!(maxSpan > spanZ))
        maxSpan = spanZ;
    double const halfSpan = maxSpan * 0.5;
    outRadius = (float)halfSpan;

    {
        double const dx = (double)outCenter.x - rootCenter.x;
        double const dy = (double)outCenter.y - rootCenter.y;
        double const dz = (double)outCenter.z - rootCenter.z;
        double const reach = std::sqrt((dz * dz + dy * dy) + dx * dx) + rootExtent;
        if (reach > halfSpan)
            outRadius = (float)reach;
    }

    for (Geometry::Sphere const& sphere : childSpheres)
    {
        double const dx = (double)sphere.center.x - outCenter.x;
        double const dy = (double)sphere.center.y - outCenter.y;
        double const dz = (double)sphere.center.z - outCenter.z;
        double const reach = std::sqrt((dz * dz + dy * dy) + dx * dx) + sphere.radius;
        if (reach > outRadius)
            outRadius = (float)reach;
    }

    Vector const parentCenter = { outCenter.x, outCenter.y, outCenter.z };
    Vector const localCenter = InverseTransformPoint(rootXform, parentCenter);
    outCenter.x = localCenter.x;
    outCenter.y = localCenter.y;
    outCenter.z = localCenter.z;
}

// Retail: 0x062a0360
bool ArchGroup::GetCenterOfMass(Vector& out) const
{
    out = {0.0f, 0.0f, 0.0f};
    if (m_State == STATE_DESTROYED || m_RootIndex == INVALID_INSTANCE_INDEX)
        return false;

    if (!m_BoundsValid)
    {
        m_BoundsValid = true;
        GetBoundingSphere(m_BoundRadius, m_BoundCenter);
    }

    Transform const* const xform =
        DALib::g_Engine->GetInstanceTransform(m_RootIndex);

    Vector const world = TransformPoint(*xform, m_BoundCenter);
    out.x = world.x;
    out.y = world.y;
    out.z = world.z;
    return true;
}

// Retail: 0x062a0400
bool ArchGroup::GetRadius(float& out) const
{
    out = 0.0f;
    if (m_State == STATE_DESTROYED || m_RootIndex == INVALID_INSTANCE_INDEX)
        return false;

    if (!m_BoundsValid)
    {
        m_BoundsValid = true;
        GetBoundingSphere(m_BoundRadius, m_BoundCenter);
    }

    out = m_BoundRadius;
    return true;
}

// Retail: 0x062a0690
int ArchGroup::InstDepthInGroup(long instIndex) const
{
    if (m_State == STATE_DESTROYED)
        return -1;
    return Hierarchy::GetDepth(m_RootIndex, instIndex);
}

// Retail: 0x062a0200
double ArchGroup::GetMaxHitPoints() const
{
    return m_Arch->HitPts;
}

float ArchGroup::GetHitPoints() const
{
    return m_HitPts;
}

// A group without hit points gets no event here.
// Retail: 0x062a0210
void ArchGroup::SetHitPoints(float newHitPts)
{
    float const oldHitPts = m_HitPts;
    m_HitPts = newHitPts;
    if (newHitPts > 0.0f && newHitPts < oldHitPts)
        m_Owner->Notify(INotify::ARCH_GROUP_DAMAGED, this);
}

// Retail: 0x062a06c0
unsigned ArchGroup::GetCollisionGroupType() const
{
    return m_Arch->Type;
}

// Retail: 0x062a02f0
CObject* ArchGroup::RetreiveDestroyedObj()
{
    CObject* obj = m_DestroyedObj;
    m_DestroyedObj = nullptr;
    return obj;
}

// Retail: 0x062a06d0
bool ArchGroup::Separable() const
{
    return m_Arch->Separable;
}

// Retail: 0x062a06e0
bool ArchGroup::DestroysParent() const
{
    return m_Arch->DestroyParent;
}

// Retail: 0x062a06f0
bool ArchGroup::IsRootHealthProxy() const
{
    return m_Arch->RootHealthProxy;
}

// Retail: 0x062a0710
IDString const& ArchGroup::DebrisTypeName() const
{
    return m_Arch->DebrisType;
}

// Retail: 0x062a0720
float ArchGroup::ExplosionParentImpulse() const
{
    return m_Arch->ParentImpulse;
}

// Retail: 0x062a0730
float ArchGroup::ExplosionGroupImpulse() const
{
    return m_Arch->ChildImpulse;
}

// Retail: 0x062a0770
unsigned ArchGroup::LinkedEquipmentType() const
{
    return m_Arch->LinkedEquipType;
}

// Retail: 0x062a0780
float ArchGroup::LinkedEquipmentDamage() const
{
    return m_Arch->LinkedEquipHealth;
}

// Retail: 0x062a0790
float ArchGroup::ExplosionResistance() const
{
    return m_Arch->ExplosionResistance;
}

// Retail: 0x062a0740
Archetype::DamageObjInfoList const& ArchGroup::ParentDamageObjs() const
{
    return m_Arch->DmgObjs;
}

// Retail: 0x062a0750
Archetype::DamageObjInfoList const& ArchGroup::GroupDamageObjs() const
{
    return m_Arch->GroupDmgObjs;
}

// Retail: 0x062a0760
std::vector<Archetype::GroupFuse> const& ArchGroup::FuseIgnitions() const
{
    return m_Arch->Fuses;
}

// Retail: 0x062a0700
IDString const& ArchGroup::ExplosionTypeName() const
{
    return m_Arch->SeparationExplosion;
}

// Retail: 0x06280b60
ArchGroupManager::ArchGroupManager()
    : m_Owner(nullptr)
{
}

// Retail: 0x062a1230
ArchGroupManager::~ArchGroupManager()
{
    if (Clear() != 0)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
              __FILE__, __LINE__, "CArchGroupList: Destructing with ArchGroups still present");
    }
}

// Retail: 0x062a1440
bool ArchGroupManager::Init(CEqObj* ownerObj)
{
    if (m_Owner == nullptr)
        m_Owner = ownerObj;
    return m_Owner != nullptr;
}

// Retail: 0x062a17f0
bool ArchGroupManager::AddNewArchGroup(ArchGroup* group)
{
    unsigned short const groupID = group->GetID();
    if (m_Groups.find(groupID) != m_Groups.end())
    {
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: CArchGroupList: Insertion failed: Group SUBOBJ_ID[%d] already on list",
              __FILE__, __LINE__, (unsigned)groupID);
        return false;
    }
    m_Groups[groupID] = group;
    return true;
}

// Returns the number of deleted groups.
// Retail: 0x062a1680
int ArchGroupManager::Clear()
{
    int const oldCount = Size();
    for (auto const& [groupID, group] : m_Groups)
    {
        delete group;
    }
    m_Groups.clear();
    return oldCount;
}

// Retail: 0x062a17a0
int ArchGroupManager::NumLiving() const
{
    int livingCount = 0;
    ArchGrpTraverser traverser;
    for (ArchGroup const* group = Traverse(traverser); group != nullptr; group = Traverse(traverser))
    {
        if (group->m_State != ArchGroup::STATE_KILLED && group->m_State != ArchGroup::STATE_DESTROYED)
            ++livingCount;
    }
    return livingCount;
}

// Retail: 0x062a18b0
bool ArchGroupManager::DeleteArchGroup(unsigned short groupID)
{
    std::map<unsigned short, ArchGroup*>::iterator it = m_Groups.find(groupID);
    if (it == m_Groups.end())
    {
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: CArchGroupList: Removal failed: Group SUBOBJ_ID[%d] not on list",
              __FILE__, __LINE__, (unsigned)groupID);
        return false;
    }

    ArchGroup* const group = it->second;
    delete group;
    m_Groups.erase(it);
    return true;
}

// The groups below go first. Destroyed groups stay in the map.
// Retail: 0x062a1a50
bool ArchGroupManager::DestroyDeadGroups()
{
    for (std::map<unsigned short, ArchGroup*>::iterator it = m_Groups.begin(); it != m_Groups.end(); ++it)
    {
        ArchGroup* const group = it->second;
        if (group->m_State != ArchGroup::STATE_KILLED)
            continue;
        m_Owner->FlushAnimations();
        DestroyLowerGroups(*group);
        group->Destroy();
    }
    return true;
}

// Retail: 0x062a1960
bool ArchGroupManager::DestroyGroups(DamageList const& list)
{
    for (DamageEntry const& entry : list.Entries)
    {
        if (!SubObjectID::IsArchGroupID(entry.SubObjID))
            continue;
        if (entry.Fate == DamageEntry::SubObjFate::NONE)
            continue;
        std::map<unsigned short, ArchGroup*>::iterator found = m_Groups.find(entry.SubObjID);
        if (found == m_Groups.end())
            continue;
        ArchGroup* const group = found->second;
        if (group == nullptr || group->m_State == ArchGroup::STATE_KILLED || group->m_State == ArchGroup::STATE_DESTROYED)
            continue;
        group->Kill(entry.Fate);
    }

    for (std::map<unsigned short, ArchGroup*>::iterator it = m_Groups.begin(); it != m_Groups.end(); ++it)
    {
        ArchGroup* const group = it->second;
        if (group->m_State != ArchGroup::STATE_KILLED)
            continue;
        m_Owner->FlushAnimations();
        DestroyLowerGroups(*group);
        group->Destroy();
    }
    return true;
}

// Retail: 0x062a1c10
void ArchGroupManager::DestroyDeadGroup(ArchGroup& group)
{
    DestroyLowerGroups(group);
    group.Destroy();
}

// Retail: 0x062a1ac0
void ArchGroupManager::DestroyLowerGroups(ArchGroup const& deadGroup)
{
    std::map<unsigned short, ArchGroup*>::iterator it = m_Groups.begin();
    while (it != m_Groups.end())
    {
        ArchGroup* const entry = it->second;
        if (deadGroup.GetID() != entry->GetID() && deadGroup.IsInstInGroup(entry->GetRootIndex()))
        {
            if (entry->m_State == ArchGroup::STATE_KILLED || entry->m_State == ArchGroup::STATE_DESTROYED)
            {
                DestroyLowerGroups(*entry);
                entry->Destroy();
            }
            else
            {
                char const* const entryName = entry->Name().Value;
                char const* const deadName = deadGroup.Name().Value;
                g_Fdump(FDUMP_WARNING,
                      "%s(%d) : *** WARNING: DestroyLowerGroups(%s): Deleting UnDead lower group[%s].",
                      __FILE__, __LINE__, deadName, entryName);
                unsigned const entryID = entry->GetID();
                long const entryRoot = entry->GetRootIndex();
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Dead DUMP: Inst:%d\t ID:%d",
                      __FILE__, __LINE__, entryRoot, entryID);

                delete entry;
                it = m_Groups.erase(it);
                continue;
            }
        }
        ++it;
    }
}

// Retail: 0x062a1540
ArchGroup* ArchGroupManager::FindByID(unsigned short groupID)
{
    std::map<unsigned short, ArchGroup*>::iterator it = m_Groups.find(groupID);
    if (it == m_Groups.end())
        return nullptr;
    return it->second;
}

ArchGroup const* ArchGroupManager::FindByID(unsigned short groupID) const
{
    return const_cast<ArchGroupManager*>(this)->FindByID(groupID);
}

// Retail: 0x06263bb0
int ArchGroupManager::Size() const
{
    return (int)m_Groups.size();
}

// Retail: 0x062a1460
bool ArchGroupManager::IsOnMap(unsigned short groupID, bool checkDestroyed) const
{
    std::map<unsigned short, ArchGroup*>::const_iterator it = m_Groups.find(groupID);
    if (it == m_Groups.end())
        return false;
    if (checkDestroyed)
        return it->second->m_State == ArchGroup::STATE_DESTROYED;
    return true;
}

// Retail: 0x062a14e0
ArchGroup* ArchGroupManager::FindByName(CacheString const& name)
{
    ArchGroup* result = nullptr;
    for (std::map<unsigned short, ArchGroup*>::iterator it = m_Groups.begin();
         it != m_Groups.end() && result == nullptr; ++it)
    {
        ArchGroup* const group = it->second;
        if (group->Name().Value == name.Value && group->m_State != ArchGroup::STATE_KILLED && group->m_State != ArchGroup::STATE_DESTROYED)
            result = group;
    }
    return result;
}

ArchGroup const* ArchGroupManager::FindByName(CacheString const& name) const
{
    return const_cast<ArchGroupManager*>(this)->FindByName(name);
}

// Retail: 0x06280ec0
ArchGrpTraverser::ArchGrpTraverser()
    : m_AtStart(true)
{
}

// Retail: 0x06280ed0
void ArchGrpTraverser::Restart()
{
    m_AtStart = true;
}

// Retail: 0x062a15a0
ArchGroup* ArchGroupManager::Traverse(ArchGrpTraverser& traverser)
{
    // The key of the current group is enough to go on, so the group can be deleted during the walk.
    if (!traverser.m_AtStart)
    {
        std::map<unsigned short, ArchGroup*>::iterator next = m_Groups.upper_bound(traverser.m_CurrentKey);
        if (next != m_Groups.end())
        {
            traverser.m_CurrentKey = next->first;
            return next->second;
        }
        traverser.m_AtStart = true;
    }
    else if (!m_Groups.empty())
    {
        traverser.m_AtStart = false;
        std::map<unsigned short, ArchGroup*>::iterator first = m_Groups.begin();
        traverser.m_CurrentKey = first->first;
        return first->second;
    }
    return nullptr;
}

// Retail: 0x062a15f0
ArchGroup const* ArchGroupManager::Traverse(ArchGrpTraverser& traverser) const
{
    return const_cast<ArchGroupManager*>(this)->Traverse(traverser);
}

int const ArchGroupManager::MAX_GROUP_DEPTH = 0x7FFF;

// Of two groups with the same depth the one with the lower id counts.
// Retail: 0x062a1600
unsigned short ArchGroupManager::InstToSubObjID(long instIndex) const
{
    unsigned short result = SUBOBJ_ID_NONE;
    if (instIndex == INVALID_INSTANCE_INDEX)
        return result;

    int bestDepth = MAX_GROUP_DEPTH;
    for (std::map<unsigned short, ArchGroup*>::const_iterator it = m_Groups.begin();
         it != m_Groups.end() && bestDepth > 0; ++it)
    {
        ArchGroup const* const group = it->second;
        int const depth = group->InstDepthInGroup(instIndex);
        if (depth != -1 && depth < bestDepth)
        {
            bestDepth = depth;
            result = group->GetID();
        }
    }
    return result;
}
