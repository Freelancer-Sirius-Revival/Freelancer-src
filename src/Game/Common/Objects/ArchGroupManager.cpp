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
#include "Decomp/TextBuffer.h"

#include <cmath>
#include <list>
#include <set>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <utility>

namespace
{
    // Only for ships: two solars of the original data have groups without a part. A ship without a
    // model is logged as such.
    void ReportMissingPart(const CEqObj& owner, const Archetype::CollisionGroup& group)
    {
        const Archetype::CRootArchetype* const arch = owner.GetArchetype();
        if (arch->GetClassType() != Archetype::A_CLASS_SHIP || !arch->IsLoaded())
            return;

        // By archetype and group. Client and server create their ships in the same process.
        static std::set<std::pair<GameArchetypeID, unsigned short>> s_ReportedGroups;
        if (!s_ReportedGroups.insert(std::make_pair(arch->GetID(), group.ID)).second)
            return;
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: [CollisionGroup] of ship %s names obj %s, which is no part of %s; "
                "the group has no effect\n",
                __FILE__, __LINE__, arch->Nickname.GetLogString(), group.ObjName.Value,
                arch->DAArchetype.Value);
    }
} // namespace

ArchGroup::ArchGroup(const Archetype::CollisionGroup& groupArch, CEqObj* const ownerObj)
{
    m_Owner = ownerObj;
    m_Arch = &groupArch;
    m_HitPts = (float)groupArch.HitPts;
    m_PreviousHitPts = m_HitPts;
    m_State = STATE_ALIVE;
    m_Fate = DamageEntry::SubObjFate::NONE;
    m_DestroyedObj = nullptr;
    m_BoundsValid = false;
    m_BoundRadius = 0.0f;
    m_BoundCenter = {0.0f, 0.0f, 0.0f};

    m_RootIndex = FindChild(ownerObj->GetIndex(), groupArch.ObjName.Value);
    if (m_RootIndex == INVALID_INSTANCE_INDEX)
        ReportMissingPart(*ownerObj, groupArch);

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
    for (const Archetype::DamageObjInfo& damageObj : m_Arch->DmgObjs.Items)
    {
        Archetype::CRootArchetype* const simple = Archetype::GetSimple((GameArchetypeID)damageObj.Arch.ID);
        if (simple != nullptr)
            simple->Load();
    }
    for (const Archetype::DamageObjInfo& damageObj : m_Arch->GroupDmgObjs.Items)
    {
        Archetype::CRootArchetype* const simple = Archetype::GetSimple((GameArchetypeID)damageObj.Arch.ID);
        if (simple != nullptr)
            simple->Load();
    }
}

// Retail: 0x062a0e70
void ArchGroup::FreeDamageObjs()
{
    for (const Archetype::DamageObjInfo& damageObj : m_Arch->DmgObjs.Items)
    {
        Archetype::CRootArchetype* const simple = Archetype::GetSimple((GameArchetypeID)damageObj.Arch.ID);
        if (simple != nullptr)
            simple->Release();
    }
    for (const Archetype::DamageObjInfo& damageObj : m_Arch->GroupDmgObjs.Items)
    {
        Archetype::CRootArchetype* const simple = Archetype::GetSimple((GameArchetypeID)damageObj.Arch.ID);
        if (simple != nullptr)
            simple->Release();
    }
}

// Retail: 0x062a0c10
void ArchGroup::AttachDamageObjs(CObject* target, const Archetype::DamageObjInfoList& list) const
{
    for (const Archetype::DamageObjInfo& info : list.Items)
    {
        const CacheString& hpName = info.Hardpoint;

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
                  (unsigned int)m_Owner->GetArchetype()->GetID(), info.Arch.ID, hpName.Value);
            continue;
        }

        m_Owner->AttachingDamagedObj(hpName);
        simple->Load();
        if (simple->Companion != nullptr)
            simple->Companion->Load(0);

        CObject* obj = CObject::Alloc(CObject::CLASS_OBJECT);
        simple->CreateInstance(obj);
        obj->Open(simple);

        const NameKey childKey = MakeNameKey("DpConnect");
        const NameKey parentKey = MakeNameKey(info.Hardpoint.Value);
        if (DALib::g_Hardpoint->ConnectHardpoints(handle, &parentKey,
                                                obj->GetIndex(), &childKey) == 0)
        {
            DALib::g_Engine->UpdateInstance(obj->GetIndex(), 0, 0.0f);

            PhySys::CreateParms phy;
            phy.Mass = simple->Mass;
            phy.SystemID = m_Owner->PhysicsSystemID;
            CopyToBuffer(phy.Name, PhySys::GetCollisionGroup(target));
            PhySys::BuildIVPReal(obj, phy);
            PhySys::Attach(target, obj);
        }
        else
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Collision group %s of archetype 0x%08x: damage object %s has no "
                  "hardpoint DpConnect; it is left out\n",
                  __FILE__, __LINE__, m_Arch->ObjName.Value,
                  (unsigned int)m_Owner->GetArchetype()->GetID(), simple->Nickname.GetLogString());
            obj->Release();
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
            parentPush *= m_Arch->ParentImpulse;
            childPush *= m_Arch->ChildImpulse;

            // The id of the owner in base 24 is the collision group of the debris.
            PhySys::DetachParms parms;
            parms.LinearDamping = 0.0f;
            parms.AngularDamping = {0.0f, 0.0f, 0.0f};
            parms.Mass = m_Arch->Mass;
            if (m_Arch->RotationInertiaSet)
            {
                parms.Inertia.x = m_Arch->RotationInertiaX;
                parms.Inertia.y = m_Arch->RotationInertiaY;
                parms.Inertia.z = m_Arch->RotationInertiaZ;
                parms.InertiaSet = 1;
            }
            PhySys::SetCollisionGroupName(parms.Name, m_Owner->GetID());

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
const CacheString& ArchGroup::Name() const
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
    if (!HasInstance())
        return false;
    out = PhySys::GetVelocity(static_cast<const CObject*>(DALib::g_Engine->GetInstanceUserData(m_RootIndex)));
    return true;
}

bool ArchGroup::HasInstance() const
{
    return m_State != STATE_DESTROYED && m_RootIndex != INVALID_INSTANCE_INDEX;
}

void ArchGroup::UpdateBounds() const
{
    if (m_BoundsValid)
        return;
    m_BoundsValid = true;
    GetBoundingSphere(m_BoundRadius, m_BoundCenter);
}

// Retail: 0x062a07a0
void ArchGroup::GetBoundingSphere(float& outRadius, Vector& outCenter) const
{
    const long rootInst = (m_State == STATE_DESTROYED) ? INVALID_INSTANCE_INDEX : m_RootIndex;
    m_Owner->ComputePartBoundingSphere(rootInst, *DALib::g_Engine->GetInstanceTransform(rootInst), m_Arch->ID,
                                       outRadius, outCenter);
}

// Retail: 0x062a0360
bool ArchGroup::GetCenterOfMass(Vector& out) const
{
    out = {0.0f, 0.0f, 0.0f};
    if (!HasInstance())
        return false;

    UpdateBounds();

    out = TransformPoint(*DALib::g_Engine->GetInstanceTransform(m_RootIndex), m_BoundCenter);
    return true;
}

// Retail: 0x062a0400
bool ArchGroup::GetRadius(float& out) const
{
    out = 0.0f;
    if (!HasInstance())
        return false;

    UpdateBounds();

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
    m_PreviousHitPts = m_HitPts;
    m_HitPts = newHitPts;
    if (newHitPts > 0.0f && newHitPts < m_PreviousHitPts)
        m_Owner->Notify(INotify::ARCH_GROUP_DAMAGED, this);
}

float ArchGroup::GetPreviousHitPoints() const
{
    return m_PreviousHitPts;
}

// Retail: 0x062a06c0
unsigned ArchGroup::GetCollisionGroupType() const
{
    return m_Arch->Type.ID;
}

// Retail: 0x062a02f0
CObject* ArchGroup::RetrieveDestroyedObj()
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
const IDString& ArchGroup::DebrisTypeName() const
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
const Archetype::DamageObjInfoList& ArchGroup::ParentDamageObjs() const
{
    return m_Arch->DmgObjs;
}

// Retail: 0x062a0750
const Archetype::DamageObjInfoList& ArchGroup::GroupDamageObjs() const
{
    return m_Arch->GroupDmgObjs;
}

// Retail: 0x062a0760
const std::vector<Archetype::GroupFuse>& ArchGroup::FuseIgnitions() const
{
    return m_Arch->Fuses;
}

// Retail: 0x062a0700
const IDString& ArchGroup::ExplosionTypeName() const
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
    const unsigned short groupID = group->GetID();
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
    const int oldCount = Size();
    for (const auto& [groupID, group] : m_Groups)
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
    while (const ArchGroup* group = Traverse(traverser))
    {
        if (!group->IsDead())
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
        DestroyDeadGroup(*group);
    }
    return true;
}

// Retail: 0x062a1960
bool ArchGroupManager::DestroyGroups(const DamageList& list)
{
    for (const DamageEntry& entry : list.Entries)
    {
        if (!SubObjectID::IsArchGroupID(entry.SubObjID))
            continue;
        if (entry.Fate == DamageEntry::SubObjFate::NONE)
            continue;
        std::map<unsigned short, ArchGroup*>::iterator found = m_Groups.find(entry.SubObjID);
        if (found == m_Groups.end())
            continue;
        ArchGroup* const group = found->second;
        if (group == nullptr || group->IsDead())
            continue;
        group->Kill(entry.Fate);
    }

    return DestroyDeadGroups();
}

// Retail: 0x062a1c10
void ArchGroupManager::DestroyDeadGroup(ArchGroup& group)
{
    DestroyLowerGroups(group);
    group.Destroy();
}

// Retail: 0x062a1ac0
void ArchGroupManager::DestroyLowerGroups(const ArchGroup& deadGroup)
{
    std::map<unsigned short, ArchGroup*>::iterator it = m_Groups.begin();
    while (it != m_Groups.end())
    {
        ArchGroup* const entry = it->second;
        if (deadGroup.GetID() != entry->GetID() && deadGroup.IsInstInGroup(entry->GetRootIndex()))
        {
            if (entry->IsDead())
            {
                DestroyDeadGroup(*entry);
            }
            else
            {
                const char* const entryName = entry->Name().Value;
                const char* const deadName = deadGroup.Name().Value;
                g_Fdump(FDUMP_WARNING,
                      "%s(%d) : *** WARNING: DestroyLowerGroups(%s): Deleting UnDead lower group[%s].",
                      __FILE__, __LINE__, deadName, entryName);
                const unsigned entryID = entry->GetID();
                const long entryRoot = entry->GetRootIndex();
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

const ArchGroup* ArchGroupManager::FindByID(unsigned short groupID) const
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
ArchGroup* ArchGroupManager::FindByName(const CacheString& name)
{
    ArchGroup* result = nullptr;
    for (std::map<unsigned short, ArchGroup*>::iterator it = m_Groups.begin();
         it != m_Groups.end() && result == nullptr; ++it)
    {
        ArchGroup* const group = it->second;
        if (group->Name().Value == name.Value && !group->IsDead())
            result = group;
    }
    return result;
}

const ArchGroup* ArchGroupManager::FindByName(const CacheString& name) const
{
    return const_cast<ArchGroupManager*>(this)->FindByName(name);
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
const ArchGroup* ArchGroupManager::Traverse(ArchGrpTraverser& traverser) const
{
    return const_cast<ArchGroupManager*>(this)->Traverse(traverser);
}

const int ArchGroupManager::MAX_GROUP_DEPTH = 0x7FFF;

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
        const ArchGroup* const group = it->second;
        const int depth = group->InstDepthInGroup(instIndex);
        if (depth != -1 && depth < bestDepth)
        {
            bestDepth = depth;
            result = group->GetID();
        }
    }
    return result;
}
