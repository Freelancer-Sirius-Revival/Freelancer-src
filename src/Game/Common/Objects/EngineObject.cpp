// EngineObject: the link between a CObject and its instance in the engine.
//
// Retail: Common.dll.

#include "Common/Object.h"
#include "ObjectInternal.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "DACOM/DACOM.h"

#include <string.h>

using CmnCobject::CopyMatrix9;

// Helpers local to this file.
namespace
{
    void UpdateEngineInstance(long instance)
    {
        DALib::g_Engine->UpdateInstance(instance, 0, 0.0f);
    }
} // namespace

// Retail: 0x063098a0
CEngineObject::CEngineObject()
{
    m_EngineInstanceID = INVALID_INSTANCE_INDEX;
    TransformSetIdentity(m_Transform);
    m_Radius = 0.0f;
    m_RadiusCenter = {0.0f, 0.0f, 0.0f};
    m_InstanceFlags = 0;
}

CEngineObject::~CEngineObject()
{
}

// Retail: 0x06309910
void DACOM_API CEngineObject::InitializeInstance(long inst)
{
    m_EngineInstanceID = (int)inst;
}

// Retail: 0x0628f050
void DACOM_API CEngineObject::CreateInstance(long inst)
{
    (void)inst;
}

// Retail: 0x06309920
void DACOM_API CEngineObject::DestroyInstance(long inst)
{
    (void)inst;
    m_EngineInstanceID = INVALID_INSTANCE_INDEX;
}

void DACOM_API CEngineObject::SetPosition(long inst, const Vector& pos)
{
    (void)inst;
    SetPosition(pos);
}

const Vector& DACOM_API CEngineObject::GetPosition(long inst) const
{
    (void)inst;
    return m_Transform.translation;
}

void DACOM_API CEngineObject::SetOrientation(long inst, const Matrix& orient)
{
    (void)inst;
    SetOrientation(orient);
}

const Matrix& DACOM_API CEngineObject::GetOrientation(long inst) const
{
    (void)inst;
    return m_Transform.rotation;
}

void DACOM_API CEngineObject::SetTransform(long inst, const Transform& xform)
{
    (void)inst;
    SetTransform(xform);
}

const Transform& DACOM_API CEngineObject::GetTransform(long inst) const
{
    (void)inst;
    return GetTransform();
}

// Retail: 0x06309a30
void DACOM_API CEngineObject::GetCenteredRadius(long inst, float* outRadius,
                                                 Vector* outCenter) const
{
    (void)inst;
    *outRadius = m_Radius;
    *outCenter = m_RadiusCenter;
}

void DACOM_API CEngineObject::SetCenteredRadius(long inst, float newRadius,
                                                 const Vector& center)
{
    (void)inst;
    m_Radius = newRadius;
    m_RadiusCenter = center;
}

// Retail: 0x06309aa0
void DACOM_API CEngineObject::SetInstanceFlags(long inst, unsigned long flags)
{
    (void)inst;
    m_InstanceFlags = flags;
}

// Retail: 0x06309a90
unsigned long DACOM_API CEngineObject::GetInstanceFlags(long inst) const
{
    (void)inst;
    return m_InstanceFlags;
}

bool DACOM_API CEngineObject::JointChanged(long inst)
{
    (void)inst;
    return false;
}

// The base has no velocity.
// Retail: 0x063099b0
const Vector& DACOM_API CEngineObject::GetVelocity(long inst) const
{
    (void)inst;
    static const Vector zero = {0.0f, 0.0f, 0.0f};
    return zero;
}

// Retail: 0x062a8910
void DACOM_API CEngineObject::SetVelocity(long inst, const Vector& vel)
{
    (void)inst;
    (void)vel;
}

// Retail: 0x063099f0
const Vector& DACOM_API CEngineObject::GetAngularVelocity(long inst) const
{
    (void)inst;
    static const Vector zero = {0.0f, 0.0f, 0.0f};
    return zero;
}

// Retail: 0x062a8910
void DACOM_API CEngineObject::SetAngularVelocity(long inst, const Vector& angVel)
{
    (void)inst;
    (void)angVel;
}

// Retail: 0x0627cb10
void CEngineObject::SetPosition(const Vector& pos)
{
    m_Transform.translation = pos;
}

// Retail: 0x0627cb30
void CEngineObject::SetOrientation(const Matrix& orient)
{
    CopyMatrix9(m_Transform.rotation, orient);
}

// Retail: 0x0627cb50
void CEngineObject::SetTransform(const Transform& xform)
{
    CopyMatrix9(m_Transform.rotation, xform.rotation);
    m_Transform.translation = xform.translation;
}

const Transform& CEngineObject::GetTransform() const
{
    return m_Transform;
}

// Retail: 0x06263b80
const Matrix& CEngineObject::GetOrientation() const
{
    return m_Transform.rotation;
}

// Retail: 0x06356500
const Vector& CEngineObject::GetPosition() const
{
    return m_Transform.translation;
}

// Retail: 0x062d1ad0
long CEngineObject::GetIndex() const
{
    return m_EngineInstanceID;
}

// Retail: 0x0627cb70
const float CEngineObject::GetRadius() const
{
    return m_Radius;
}

// Retail: 0x0627caf0
void CEngineObject::UpdateTree() const
{
    UpdateEngineInstance(m_EngineInstanceID);
}

// Retail: 0x0627cb80
void CEngineObject::SetCenteredRadius(float newRadius, const Vector& center)
{
    SetCenteredRadius(m_EngineInstanceID, newRadius, center);
}
