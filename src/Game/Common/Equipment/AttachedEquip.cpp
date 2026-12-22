// CAttachedEquip: equipment with a mesh of its own on a hardpoint.
//
// Retail: Common.dll, Common\CAttachedEquip.cpp.

#include "Common/Equip.h"
#include "X86Math/X86Math.h"

#include "Common/AnimDB.h"

#include "Common/Object.h"
#include "Common/Hierarchy.h"
#include "Common/Csys.h"
#include "Common/Fuse.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/PhyArch.h"
#include "Common/PhySys.h"
#include "Common/Spatial.h"
#include "Common/Timing.h"
#include "Common/Universe.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "ivp_physics/ivp_real_object.h"
#include "ivp_physics/ivp_controller.h"

#include <algorithm>
#include <cstdarg>
#include <cstdint>
#include <math.h>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "EquipInternal.h"

using namespace CmnCequip;

// Constants local to this file.
namespace
{
    const int FATE_STAY = (int)DamageEntry::SubObjFate::DESTROYED;
    const int FATE_DEBRIS = (int)DamageEntry::SubObjFate::SEPARATED;
} // namespace

CAttachedEquip::CAttachedEquip(unsigned typeBits, CEqObj* ownerObj, unsigned short equipID,
                               Archetype::CEquipmentArchetype const* archObj, bool missionFlag)
    : CExternalEquip(typeBits, ownerObj, equipID, archObj, missionFlag)
{
    m_Attachment = nullptr;
    m_Debris = nullptr;
    m_HitPts = 0.0f;
    m_Fate = FATE_STAY;
    m_BoundsValid = 0;
    m_BoundRadius = 0.0f;
    m_BoundCenter = {0.0f, 0.0f, 0.0f};
    m_Arch->Load();
    m_HitPts = CEquip::GetMaxHitPoints();
}

// Retail: 0x06293160
CAttachedEquip::~CAttachedEquip()
{
    if (m_Debris != nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
              "Deleting equipment with un-retrieved debris object!");
        m_Debris->Release();
        m_Debris = nullptr;
    }
    delete m_Attachment;
    m_Arch->Release();
}

// Retail: 0x06293200
int CAttachedEquip::GetToughness() const
{
    return static_cast<Archetype::CAttachedEquipmentArchetype const*>(m_Arch)->Toughness;
}

// Retail: 0x06293210
bool CAttachedEquip::Update(float dt, unsigned flags)
{
    if (IsDestroyed() && m_Debris != nullptr)
        return true;
    return CExternalEquip::Update(dt, flags);
}

// Retail: 0x06293240
float CAttachedEquip::GetHitPoints() const
{
    return m_HitPts;
}

// Retail: 0x06293250
void CAttachedEquip::SetHitPoints(float hit)
{
    m_HitPts = hit;
}

// Retail: 0x063275d0
void CAttachedEquip::SetFate(DamageEntry::SubObjFate fateValue)
{
    m_Fate = (int)fateValue;
}

// Retail: 0x06293270
bool CAttachedEquip::IsConnected() const
{
    if (!CExternalEquip::IsConnected() || m_Attachment == nullptr)
        return false;
    return m_Attachment->GetRootIndex() != INVALID_INSTANCE_INDEX;
}

// The equipment is part of the owner's body if the owner's part lists the hardpoint. Otherwise it
// gets its own body.
// Retail: 0x062932a0
bool CAttachedEquip::Connect(char const* hpName)
{
    if (!CExternalEquip::Connect(hpName))
        return false;

    unsigned long const hpCRC = DACOM_CRC::GetCRC32(hpName);
    CObject* const parent = static_cast<CObject*>(
        DALib::g_Engine->GetInstanceUserData(GetConnectionIndex()));
    PhyArch::Part const* const part = parent->PhyPart;
    if (part != nullptr &&
        std::find(part->HardpointIDs.begin(), part->HardpointIDs.end(), hpCRC) !=
            part->HardpointIDs.end())
    {
        m_Attachment = new CNonPhysAttachment();
    }
    else
    {
        m_Attachment = new CPhysAttachment();
    }
    return m_Attachment->Connect(this);
}

// Retail: 0x06293380
void CAttachedEquip::Disconnect()
{
    if (IsConnected())
    {
        if (m_Fate == FATE_DEBRIS)
        {
            Vector parentPush;
            Vector childPush;
            Vector point;
            ComputeExplosiveImpulses(GetRootIndex(), parentPush, childPush, point);
            Archetype::CAttachedEquipmentArchetype const* attachedArch =
                static_cast<Archetype::CAttachedEquipmentArchetype const*>(m_Arch);
            parentPush.x = parentPush.x * attachedArch->ParentImpulse;
            parentPush.y = parentPush.y * attachedArch->ParentImpulse;
            parentPush.z = parentPush.z * attachedArch->ParentImpulse;
            childPush.x = childPush.x * attachedArch->ChildImpulse;
            childPush.y = childPush.y * attachedArch->ChildImpulse;
            childPush.z = childPush.z * attachedArch->ChildImpulse;
            m_Debris = m_Attachment->Disconnect(this, true);
            if (m_Debris != nullptr)
            {
                if (m_Debris->BodyPtr != nullptr)
                    PhySys::AddImpulseAtPoint(m_Debris, childPush, point);
                m_Owner->Notify(INotify::EQUIP_SEPARATED, this);
            }
            if (m_Owner->BodyPtr != nullptr)
                PhySys::AddImpulseAtPoint(m_Owner, parentPush, point);
        }
        else if (m_Fate != FATE_STAY)
        {
            m_Owner->Notify(INotify::EQUIP_DETACHED_IN_PLACE, this);
            m_Attachment->Disconnect(this, false);
            if (m_Fate != (int)DamageEntry::SubObjFate::DISAPPEAR &&
                m_Fate != (int)DamageEntry::SubObjFate::LOOT &&
                m_Fate != (int)DamageEntry::SubObjFate::FUSE_LOOT)
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
                      "Disconnecting equipment with FATE_UNKNOWN, using FATE_DISAPPEAR");
        }
        delete m_Attachment;
        m_Attachment = nullptr;
    }
    CExternalEquip::Disconnect();
}

// Retail: 0x062936f0
long CAttachedEquip::GetRootIndex() const
{
    if (!IsConnected())
        return INVALID_INSTANCE_INDEX;
    return m_Attachment->GetRootIndex();
}

// Retail: 0x062934e0
bool CAttachedEquip::GetVelocity(Vector& out) const
{
    out = {0.0f, 0.0f, 0.0f};
    if (!IsConnected())
        return false;
    CObject* owner = m_Attachment->GetPhysicsOwner();
    if (owner == nullptr)
        return false;
    out = owner->GetVelocity();
    return true;
}

// Retail: 0x06293740
void CAttachedEquip::ComputeBoundingSphere(float& outRadius, Vector& outCenter) const
{
    long root = GetRootIndex();
    DALib::g_Engine->GetInstanceExtent(root, INSTANCE_EXTENT_SUBTREE, &outRadius,
                                     &outCenter);
}

// Retail: 0x06293570
bool CAttachedEquip::GetCenterOfMass(Vector& out) const
{
    Vector world = {0.0f, 0.0f, 0.0f};
    out = world;
    if (!IsConnected())
        return false;
    if (!m_BoundsValid)
    {
        m_BoundsValid = 1;
        ComputeBoundingSphere(m_BoundRadius, m_BoundCenter);
    }
    long root = m_Attachment->GetRootIndex();
    Transform const* xform = DALib::g_Engine->GetInstanceTransform(root);
    world = TransformPoint(*xform, m_BoundCenter);
    out = world;
    return true;
}

// Retail: 0x06293650
bool CAttachedEquip::GetRadius(float& outRadius) const
{
    if (!IsConnected())
        return false;
    if (!m_BoundsValid)
    {
        m_BoundsValid = 1;
        ComputeBoundingSphere(m_BoundRadius, m_BoundCenter);
    }
    outRadius = m_BoundRadius;
    return true;
}

// Retail: 0x06293710
CObject* CAttachedEquip::GetPhysicsOwner() const
{
    if (!IsConnected())
        return nullptr;
    return m_Attachment->GetPhysicsOwner();
}

// Retail: 0x062936a0
bool CAttachedEquip::IsInstOnEquip(long instIndex) const
{
    if (instIndex == INVALID_INSTANCE_INDEX)
        return false;
    if (instIndex == GetRootIndex())
        return true;
    return IsDescendant(GetRootIndex(), instIndex);
}

// Retail: 0x06293730
CObject* CAttachedEquip::RetrieveDebrisObject()
{
    CObject* out = m_Debris;
    m_Debris = nullptr;
    return out;
}

CAttachedEquip* __cdecl CAttachedEquip::Cast(CEquip* equip)
{
    if (equip == nullptr || (equip->GetType() & ATTACHED_EQUIP_MASK) == 0)
        return nullptr;
    return static_cast<CAttachedEquip*>(equip);
}

CAttachedEquip const* __cdecl CAttachedEquip::Cast(CEquip const* equip)
{
    return Cast(const_cast<CEquip*>(equip));
}

// Retail: 0x0629fb90
Archetype::CAttachedEquipmentArchetype const* CAttachedEquip::AttachedEquipArch() const
{
    return static_cast<Archetype::CAttachedEquipmentArchetype const*>(m_Arch);
}
