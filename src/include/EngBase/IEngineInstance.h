// The callbacks of the engine for one instance, and the index types of instances and archetypes.
//
// Retail: EngBase.dll, IEngineInstance.

#pragma once


#include "DACOM/DACOM.h"
#include "Math/Math3D.h"

// The values are addresses of the engine's records; -1 is invalid.
typedef long InstanceIndex;
typedef long ArchetypeIndex;
static const InstanceIndex INVALID_INSTANCE_INDEX = -1;
static const ArchetypeIndex INVALID_ARCHETYPE_INDEX = -1;

struct IEngineInstance
{
    virtual void DACOM_API InitializeInstance(InstanceIndex inst) = 0;
    virtual void DACOM_API CreateInstance(InstanceIndex inst) = 0;
    virtual void DACOM_API DestroyInstance(InstanceIndex inst) = 0;
    virtual void DACOM_API SetPosition(InstanceIndex inst, const Vector& pos) = 0;
    virtual const Vector& DACOM_API GetPosition(InstanceIndex inst) const = 0;
    virtual void DACOM_API SetOrientation(InstanceIndex inst, const Matrix& orient) = 0;
    virtual const Matrix& DACOM_API GetOrientation(InstanceIndex inst) const = 0;
    virtual void DACOM_API SetTransform(InstanceIndex inst, const Transform& xform) = 0;
    virtual const Transform& DACOM_API GetTransform(InstanceIndex inst) const = 0;
    virtual void DACOM_API GetCenteredRadius(InstanceIndex inst, float* outRadius,
                                               Vector* outCenter) const = 0;
    virtual void DACOM_API SetCenteredRadius(InstanceIndex inst, float radius,
                                               const Vector& center) = 0;
    virtual void DACOM_API SetInstanceFlags(InstanceIndex inst, unsigned long flags) = 0;
    virtual unsigned long DACOM_API GetInstanceFlags(InstanceIndex inst) const = 0;
    // True when the children must be updated too.
    virtual bool DACOM_API JointChanged(InstanceIndex inst) = 0;
};
