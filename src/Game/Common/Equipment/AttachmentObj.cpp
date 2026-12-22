// The attachments, which connect attached equipment to its owner.
//
// Retail: Common.dll.

#include "Common/Equip.h"
#include "X86Math/X86Math.h"

#include "Common/Object.h"
#include "Common/EqObj.h"
#include "Common/Csys.h"
#include "Common/INIReader.h"
#include "Common/PhySys.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"

#include <stdlib.h>
#include "EquipInternal.h"

using namespace CmnCequip;

// Constants local to this file.
namespace
{
    constexpr double FULL_TURN_DEGREES = 360.0;
} // namespace

// Helpers local to this file.
namespace
{
    void AppendPartMapEntry(CObject* owner, unsigned partID, long instanceID, bool shieldPart)
    {
        PartMapEntry entry;
        entry.PartID = partID;
        entry.EngineInstanceID = instanceID;
        entry.ShieldPart = shieldPart ? 1 : 0;
        owner->PartMap.push_back(entry);
    }

    // outFlag receives the ShieldPart flag of the entry.
    bool RemovePartMapEntryByInstance(CObject* owner, long instanceID, unsigned char& outFlag)
    {
        for (std::vector<PartMapEntry>::iterator it = owner->PartMap.begin(); it != owner->PartMap.end(); ++it)
        {
            if (it->EngineInstanceID == instanceID)
            {
                outFlag = it->ShieldPart;
                owner->PartMap.erase(it);
                return true;
            }
        }
        return false;
    }

    // In radians, although the upper limit is 360: only a negative range changes here.
    double WrapLimitRange(double range)
    {
        while (range < 0.0)
            range += (double)TWO_PI_FLOAT;
        while (range >= FULL_TURN_DEGREES)
            range -= (double)TWO_PI_FLOAT;
        return range;
    }

    void CreateRevoluteAttachmentJoint(long parentInst, long childInst,
                                       HardpointInfo parentData, HardpointInfo childData)
    {
        EngineJointBlock joint;
        joint.Type = JOINT_TYPE_REV;
        joint.Min2 = 0;
        joint.Max2 = 0;
        joint.ParentPos = parentData.Position;
        joint.ChildPos = childData.Position;
        joint.Orient = MultiplyMatrices(parentData.Orient, childData.Orient);
        joint.Axis = RotateVector(joint.Orient, childData.Axis);

        // A range of 2 pi or more is a full turn.
        double parentRange = (double)parentData.Maximum - parentData.Minimum;
        if (parentRange >= TWO_PI_FLOAT)
        {
            parentData.Minimum = -PI_FLOAT;
            parentData.Maximum = PI_FLOAT;
        }
        else
        {
            parentRange = WrapLimitRange(parentRange);
        }
        double childRange = (double)childData.Maximum - childData.Minimum;
        if (childRange >= TWO_PI_FLOAT)
        {
            childData.Minimum = -PI_FLOAT;
            childData.Maximum = PI_FLOAT;
        }
        else
        {
            childRange = WrapLimitRange(childRange);
        }

        // The narrower range counts.
        if (parentRange < childRange)
        {
            joint.Minimum = parentData.Minimum;
            joint.Maximum = parentData.Maximum;
        }
        else
        {
            joint.Minimum = childData.Minimum;
            joint.Maximum = childData.Maximum;
        }
        DALib::g_Engine->CreateJoint(parentInst, childInst, &joint);
    }

    // Connects two hardpoints and returns the joint, or null if one does not exist. Two revolute
    // hardpoints get a revolute joint.
    // Retail: 0x062940c0
    EngineJointBlock* ConnectAttachedHardpoints(long parentInst, char const* parentHP, long childInst,
                                                 char const* childHP)
    {
        EngineJointBlock* result = nullptr;
        ArchetypeIndex const parentHandle = DALib::g_Engine->GetInstanceArchetype(parentInst);
        if (parentHandle == INVALID_ARCHETYPE_INDEX)
        {
            DALib::g_Engine->ReleaseHandle(parentHandle);
            return nullptr;
        }

        NameKey parentKey;
        parentKey.Name = parentHP;
        parentKey.CRC = DACOM_CRC::GetCRC32(parentHP);
        HardpointInfo parentData;
        if (!DALib::g_Hardpoint->GetHardpoint(parentHandle, &parentKey, &parentData))
        {
            DALib::g_Engine->ReleaseHandle(parentHandle);
            return nullptr;
        }

        ArchetypeIndex const childHandle = DALib::g_Engine->GetInstanceArchetype(childInst);
        if (childHandle != INVALID_ARCHETYPE_INDEX)
        {
            NameKey childKey;
            childKey.Name = childHP;
            childKey.CRC = DACOM_CRC::GetCRC32(childHP);
            HardpointInfo childData;
            if (DALib::g_Hardpoint->GetHardpoint(childHandle, &childKey, &childData))
            {
                if (childData.Type == JOINT_TYPE_REV && parentData.Type == JOINT_TYPE_REV)
                {
                    CreateRevoluteAttachmentJoint(parentInst, childInst, parentData, childData);
                }
                else
                {
                    NameKey childConnectKey;
                    childConnectKey.Name = childHP;
                    childConnectKey.CRC = DACOM_CRC::GetCRC32(childHP);
                    NameKey parentConnectKey;
                    parentConnectKey.Name = parentHP;
                    parentConnectKey.CRC = DACOM_CRC::GetCRC32(parentHP);
                    DALib::g_Hardpoint->ConnectHardpoints(parentInst, &parentConnectKey,
                                                        childInst, &childConnectKey);
                }
                result = DALib::g_Engine->GetInstanceRelative(childInst);
            }
        }
        DALib::g_Engine->ReleaseHandle(childHandle);
        DALib::g_Engine->ReleaseHandle(parentHandle);
        return result;
    }
} // namespace

// Retail: 0x06292bf0
CAttachmentObj::~CAttachmentObj()
{
}

// Retail: 0x062937a0
CNonPhysAttachment::CNonPhysAttachment()
{
    m_EngineInstanceID = INVALID_INSTANCE_INDEX;
    m_HPCRC = 0;
    m_Collisions = 0;
    m_CachedShieldFlag = 0;
}

// Retail: 0x06292bf0
CNonPhysAttachment::~CNonPhysAttachment()
{
    // The instance stays: it is a child of the owner's instance and goes with it.
}

long CNonPhysAttachment::GetRootIndex() const
{
    return m_EngineInstanceID;
}

// Retail: 0x062937c0
CObject* CNonPhysAttachment::GetPhysicsOwner() const
{
    if (m_EngineInstanceID == INVALID_INSTANCE_INDEX)
        return nullptr;
    return static_cast<CObject*>(DALib::g_Engine->GetInstanceUserData(m_EngineInstanceID));
}

// Without its PartMap entry the equipment has no collisions.
// Retail: 0x062937e0
void CNonPhysAttachment::EnableCollisions(bool enable)
{
    if ((unsigned char)enable == m_Collisions)
        return;
    if (m_EngineInstanceID == INVALID_INSTANCE_INDEX)
        return;

    CObject* owner = GetPhysicsOwner();
    if (enable)
    {
        AppendPartMapEntry(owner, m_HPCRC, m_EngineInstanceID, m_CachedShieldFlag != 0);
    }
    else
    {
        unsigned char removedFlag = 0;
        if (RemovePartMapEntryByInstance(owner, m_EngineInstanceID, removedFlag))
            m_CachedShieldFlag = removedFlag;
    }
    m_Collisions = enable ? 1 : 0;
}

// Retail: 0x062938c0
bool CNonPhysAttachment::Connect(CAttachedEquip* equip)
{
    Archetype::CAttachedEquipmentArchetype* arch = static_cast<Archetype::CAttachedEquipmentArchetype*>(equip->GetArch());
    m_EngineInstanceID = arch->CreateInstance(nullptr);
    DALib::g_Engine->UpdateInstance(m_EngineInstanceID, 0, 0.0f);
    if (m_EngineInstanceID == INVALID_INSTANCE_INDEX)
        return false;

    char const* childHP = arch->HPChild.Value;
    if (ConnectAttachedHardpoints(equip->GetParentConnector(false),
                                  equip->GetParentHPName().Value,
                                  m_EngineInstanceID, childHP) == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: CAttachedEquip: Failed to connect %s on %s to %s (Ignorable)",
              __FILE__, __LINE__, arch->HPChild.Value, arch->DAArchetype.Value,
              equip->GetParentHPName().Value);
        // Without a joint the instance is no part of the owner.
        DALib::g_Engine->DestroyInstance(m_EngineInstanceID);
        m_EngineInstanceID = INVALID_INSTANCE_INDEX;
        return false;
    }

    m_HPCRC = DACOM_CRC::GetCRC32(equip->GetParentHPName().Value);
    void* parentUser = DALib::g_Engine->GetInstanceUserData(equip->GetParentConnector(false));
    DALib::g_Engine->SetInstanceUserData(m_EngineInstanceID, parentUser);

    AppendPartMapEntry(static_cast<CObject*>(parentUser), m_HPCRC, m_EngineInstanceID, false);

    InstanceIndex child = DALib::g_Engine->GetRelatedInstance(
        m_EngineInstanceID, RELATED_DESCENDANTS, INVALID_INSTANCE_INDEX);
    while (child != INVALID_INSTANCE_INDEX)
    {
        DALib::g_Engine->SetInstanceUserData(child, parentUser);
        child = DALib::g_Engine->GetRelatedInstance(m_EngineInstanceID, RELATED_DESCENDANTS, child);
    }
    m_Collisions = 1;
    return true;
}

// Debris gets a body of its own with the velocity of the owner.
// Retail: 0x06293a60
CObject* CNonPhysAttachment::Disconnect(CAttachedEquip* equip, bool makeDebris)
{
    CObject* debris = nullptr;
    if (makeDebris)
    {
        InstanceIndex inst = m_EngineInstanceID;
        CObject* parentObj = static_cast<CObject*>(DALib::g_Engine->GetInstanceUserData(inst));
        if (parentObj != nullptr)
        {
            for (std::vector<PartMapEntry>::iterator it = parentObj->PartMap.begin();
                 it != parentObj->PartMap.end(); ++it)
            {
                if (it->PartID == m_HPCRC)
                {
                    parentObj->PartMap.erase(it);
                    break;
                }
            }
        }

        InstanceIndex parentInst = DALib::g_Engine->GetInstanceParent(inst);
        DALib::g_Engine->DestroyJoint(parentInst, inst);
        debris = CObject::Alloc(CObject::CLASS_EQUIPMENT_OBJ);
        debris->Open(equip->GetArch());
        IEngineInstance* const debrisInstance = debris;
        DALib::g_Engine->SetInstanceTransform(inst, debrisInstance);

        // The id of the owner is the collision group of the body.
        PhySys::CreateParms parms;
        parms.Mass = equip->EquipArch()->Mass;
        parms.LinearDamping = 0.0f;
        parms.AngularDamping = {0.0f, 0.0f, 0.0f};
        parms.SystemID = parentObj->PhysicsSystemID;
        _itoa((int)equip->GetOwner()->GetID(), parms.Name, PhySys::COLLISION_GROUP_NAME_RADIX);
        if (equip->EquipArch()->RotationInertiaSet)
        {
            parms.InertiaSet = 1;
            parms.Inertia.x = equip->EquipArch()->RotationInertiaX;
            parms.Inertia.y = equip->EquipArch()->RotationInertiaY;
            parms.Inertia.z = equip->EquipArch()->RotationInertiaZ;
        }
        PhySys::BuildIVPReal(debris, parms);

        if (debris->BodyPtr != nullptr)
        {
            Vector parentVel = PhySys::GetVelocity(parentObj);
            PhySys::AddToVelocity(debris, parentVel);
        }
        else
        {
            Archetype::CEquipmentArchetype* arch = equip->GetArch();
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: CAttachedEquip: Failed to create physics for [%s]: %s (Ignorable)",
                  __FILE__, __LINE__, arch->Nickname.GetLogString(), arch->DAArchetype.Value);
            debris->Release();
            debris = nullptr;
        }
    }
    else
    {
        DetachInstanceInPlace(GetRootIndex());
    }

    m_EngineInstanceID = INVALID_INSTANCE_INDEX;
    m_HPCRC = 0;
    m_Collisions = 0;
    return debris;
}

CPhysAttachment::CPhysAttachment()
{
    m_EquipObject = nullptr;
}

// Retail: 0x06293d00
CPhysAttachment::~CPhysAttachment()
{
    if (m_EquipObject != nullptr)
    {
        m_EquipObject->Release();
        m_EquipObject = nullptr;
    }
}

// Retail: 0x06293d50
long CPhysAttachment::GetRootIndex() const
{
    if (m_EquipObject == nullptr)
        return INVALID_INSTANCE_INDEX;
    return m_EquipObject->GetIndex();
}

CObject* CPhysAttachment::GetPhysicsOwner() const
{
    return m_EquipObject;
}

// Retail: 0x06293d60
void CPhysAttachment::EnableCollisions(bool enable)
{
    if (m_EquipObject == nullptr)
        return;
    if (PhySys::GetCollisionState(m_EquipObject) != enable)
        PhySys::SetCollisionState(m_EquipObject, enable);
}

// Retail: 0x06293d90
bool CPhysAttachment::Connect(CAttachedEquip* equip)
{
    CEqObj* parentObj = equip->GetOwner();
    Archetype::CAttachedEquipmentArchetype* arch = static_cast<Archetype::CAttachedEquipmentArchetype*>(equip->GetArch());

    m_EquipObject = CObject::Alloc(CObject::CLASS_EQUIPMENT_OBJ);
    m_EquipObject->Open(arch);
    arch->CreateInstance(m_EquipObject);
    DALib::g_Engine->UpdateInstance(m_EquipObject->GetIndex(), 0, 0.0f);

    char const* childHP = arch->HPChild.Value;
    long const inst = m_EquipObject->GetIndex();
    char const* parentHP = equip->GetParentHPName().Value;
    long const parentInst = equip->GetParentConnector(false);
    if (ConnectAttachedHardpoints(parentInst, parentHP, inst, childHP) == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: CAttachedEquip: Failed to connect %s on %s to %s (Ignorable)",
              __FILE__, __LINE__, arch->HPChild.Value, arch->DAArchetype.Value,
              equip->GetParentHPName().Value);
        m_EquipObject->Release();
        m_EquipObject = nullptr;
        return false;
    }

    // Collisions stay off until the body is attached.
    PhySys::CreateParms parms;
    parms.SystemID = parentObj->PhysicsSystemID;
    parms.EnableCollisions = 0;
    _itoa((int)parentObj->GetID(), parms.Name, PhySys::COLLISION_GROUP_NAME_RADIX);
    PhySys::BuildIVPReal(m_EquipObject, parms);

    if (m_EquipObject->BodyPtr != nullptr)
    {
        PhySys::Attach(parentObj, m_EquipObject);
        m_EquipObject->EnableCollisionsR(true);
        m_EquipObject->AddRef();
        return true;
    }

    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: CAttachedEquip: Failed to create physics for [%s]: %s (Ignorable)",
          __FILE__, __LINE__, arch->Nickname.GetLogString(), arch->DAArchetype.Value);
    m_EquipObject->Release();
    m_EquipObject = nullptr;
    return false;
}

// Debris has a reference of its own.
// Retail: 0x06293fd0
CObject* CPhysAttachment::Disconnect(CAttachedEquip* equip, bool makeDebris)
{
    CObject* debris = nullptr;
    if (makeDebris)
    {
        Archetype::CEquipmentArchetype* arch = equip->GetArch();
        PhySys::DetachParms parms;
        parms.Mass = arch->Mass;
        if (arch->RotationInertiaSet)
        {
            parms.InertiaSet = 1;
            parms.Inertia.x = arch->RotationInertiaX;
            parms.Inertia.y = arch->RotationInertiaY;
            parms.Inertia.z = arch->RotationInertiaZ;
        }
        debris = DetachInstance(GetRootIndex(), parms);
    }
    else
    {
        DetachInstanceInPlace(GetRootIndex());
    }

    m_EquipObject->Release();
    m_EquipObject = nullptr;
    return debris;
}
