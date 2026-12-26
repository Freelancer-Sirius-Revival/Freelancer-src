// The object for a COMPOUND entity.
//
// Retail: freelancer.exe, Client\Gf\ScriptCompound.cpp.

#include "ThornCompound.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Script.h"
#include "GameFlow/RoomControl.h"
#include "X86Math/X86Math.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

void CThornCompound::LocalFromInstance(Vector& outPos, Matrix& outOrient) const
{
    const InstanceIndex instance = m_Instance;
    const Vector localPos = GetFrame().TransToFrame(
        *DALib::g_Engine->GetInstancePosition(instance));
    const Matrix localOrient = GetFrame().TransToFrame(
        *DALib::g_Engine->GetInstanceOrientation(instance));
    const Matrix offsetTransposed = Transpose(m_Offset.Orient);

    const Matrix product = MultiplyMatrices(localOrient, offsetTransposed);
    const Vector rotated = RotateVector(product, m_Offset.Pos);

    outPos = localPos - rotated;
    outOrient = product;
}

Vector CThornCompound::InstancePosFromLocal() const
{
    const Vector rotated = RotateVector(m_Local.Orient, m_Offset.Pos);
    Vector world = rotated + m_Local.Pos;
    return world;
}

Matrix CThornCompound::InstanceOrientFromLocal() const
{
    return MultiplyMatrices(m_Local.Orient, m_Offset.Orient);
}

// SetUseScene must be called afterwards.
// Retail: 0x004510f0
CThornCompound::CThornCompound(const Csys& scriptFrame, const Csys& offset, GFScript* owner,
                               const ThornEntitySnap* desc)
    : CThornComponent(scriptFrame, owner, desc),
      m_Object(nullptr),
      m_Instance(INVALID_INSTANCE_INDEX),
      m_AnimScript(COMPOUND_NO_ANIM_SCRIPT),
      m_Offset(offset)
{
    m_Local.Pos = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(m_Local.Orient);
}

CThornCompound::MotionSlot* CThornCompound::FindFreeMotion()
{
    for (MotionSlot& motion : m_Motions)
    {
        if (!motion.Playing)
            return &motion;
    }
    return nullptr;
}

CThornCompound::MotionSlot* CThornCompound::FindMotion(int eventID)
{
    for (MotionSlot& motion : m_Motions)
    {
        if (motion.Playing && motion.EventID == eventID)
            return &motion;
    }
    return nullptr;
}

void CThornCompound::StopMotionSlot(MotionSlot& motion)
{
    DALib::g_Anim->StopPlayback(motion.Playback);
    DALib::g_Anim->DestroyPlayback(motion.Playback);
    motion = MotionSlot();
}

// A motion that does not start keeps its slot until StopMotion.
// Retail: 0x004513b0
Genresult DACOM_API CThornCompound::StartMotion(const ThornMotionEventDesc* desc)
{
    if (m_AnimScript == COMPOUND_NO_ANIM_SCRIPT)
        return GR_OK;

    // More than 16 motions at a time are ignored. The original writes in front of the arrays.
    MotionSlot* const motion = FindFreeMotion();
    if (motion == nullptr)
        return GR_OK;

    motion->EventID = desc->UniqueID;
    motion->Playing = true;
    const unsigned long playbackID = DALib::g_Anim->CreatePlayback(
        m_AnimScript, m_Instance, desc->Animation, nullptr, nullptr);
    motion->Playback = playbackID;
    if (playbackID == COMPOUND_NO_PLAYBACK)
        return GR_OK;

    DALib::g_Anim->StartPlayback(playbackID, (unsigned long)desc->EventFlags,
                                 desc->StartTime, desc->TimeScale,
                                 desc->TransTime, desc->Weight,
                                 desc->TransScale, nullptr);
    return GR_OK;
}

// Retail: 0x00451450
Genresult DACOM_API CThornCompound::StopMotion(const ThornMotionEventDesc* desc)
{
    if (m_AnimScript == COMPOUND_NO_ANIM_SCRIPT)
        return GR_OK;

    // The original stops a playback with an id that it reads in front of the arrays.
    MotionSlot* const motion = FindMotion(desc->UniqueID);
    if (motion != nullptr)
        StopMotionSlot(*motion);
    return GR_OK;
}

// A connected prop is not drawn on its own, also when the connection fails.
// Retail: 0x00451e50
Genresult DACOM_API CThornCompound::ConnectHardpoints(const ThornConnectEventDesc* desc)
{
    ConnectEntityHardpoints(desc->PrimaryIndex, desc->Hardpoint,
                            desc->SecondaryIndex, desc->ParentHardpoint);
    GetOwner()->SetEntityPropDetached(desc->PrimaryIndex, true);
    return GR_OK;
}

// Retail: 0x00451e90
Genresult DACOM_API CThornCompound::DisconnectHardpoints(const ThornConnectEventDesc* desc)
{
    DisconnectEntityHardpoints(desc->PrimaryIndex, desc->Hardpoint,
                               desc->SecondaryIndex, desc->ParentHardpoint);
    GetOwner()->SetEntityPropDetached(desc->PrimaryIndex, false);
    return GR_OK;
}

// The result is in world space.
// Retail: 0x00451b90
Genresult DACOM_API CThornCompound::GetHardpointXform(int targetType, const char* name,
                                                      Transform* out)
{
    if (targetType == THORN_TARGET_HARDPOINT)
    {
        const int index = m_Hardpoints.FindName(name);
        if (index == NO_HARDPOINT)
            return GR_GENERIC;
        const long hpInstance = m_Hardpoints.GetInstance(index);
        const HardpointInfo info = m_Hardpoints.GetInfo(index);
        const Vector instPos = *DALib::g_Engine->GetInstancePosition(hpInstance);
        const Matrix instOrient = *DALib::g_Engine->GetInstanceOrientation(hpInstance);

        const Vector rotated = RotateVector(instOrient, info.Position);
        Vector world = rotated + instPos;
        const Matrix product = MultiplyMatrices(instOrient, info.Orient);
        out->translation = world;
        out->rotation = product;
        return GR_OK;
    }

    const bool isRootPart = targetType == THORN_TARGET_PART &&
                            (name[0] == '\0' || _stricmp(name, "root") == 0);
    if (targetType != THORN_TARGET_ROOT && !isRootPart)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
              "Thorn requested a sub_part for which the implementation is not written");
        return GR_OK;
    }

    if (m_Instance == INVALID_INSTANCE_INDEX)
        return GR_GENERIC;
    out->translation = *DALib::g_Engine->GetInstancePosition(m_Instance);
    out->rotation = *DALib::g_Engine->GetInstanceOrientation(m_Instance);
    return GR_OK;
}

// Retail: 0x00451660
Genresult DACOM_API CThornCompound::SetTransform(const Transform* transform)
{
    m_Local.Pos = transform->translation;
    m_Local.Orient = transform->rotation;
    const Vector world = InstancePosFromLocal();
    const Matrix worldOrient = InstanceOrientFromLocal();

    const InstanceIndex inst = m_Instance;
    Vector enginePos = GetFrame().TransFromFrame(world);
    DALib::g_Engine->SetInstancePosition(inst, &enginePos);
    Matrix engineOrient = GetFrame().TransFromFrame(worldOrient);
    DALib::g_Engine->SetInstanceOrientation(inst, &engineOrient);
    DALib::g_Engine->UpdateInstance(inst, 0, 0.0f);
    return GR_OK;
}

// Retail: 0x00451a00
Genresult DACOM_API CThornCompound::GetTransform(Transform* outTransform)
{
    LocalFromInstance(outTransform->translation, outTransform->rotation);
    return GR_OK;
}

// Retail: 0x004514f0
Genresult DACOM_API CThornCompound::SetPosition(const Vector* position)
{
    m_Local.Pos = *position;
    const Vector world = InstancePosFromLocal();
    const InstanceIndex inst = m_Instance;
    Vector enginePos = GetFrame().TransFromFrame(world);
    DALib::g_Engine->SetInstancePosition(inst, &enginePos);
    DALib::g_Engine->UpdateInstance(inst, 0, 0.0f);
    return GR_OK;
}

// Retail: 0x004515b0
Genresult DACOM_API CThornCompound::SetOrientation(const Matrix* orient)
{
    m_Local.Orient = *orient;
    Matrix engineOrient = GetFrame().TransFromFrame(InstanceOrientFromLocal());
    const InstanceIndex inst = m_Instance;
    DALib::g_Engine->SetInstanceOrientation(inst, &engineOrient);
    DALib::g_Engine->UpdateInstance(inst, 0, 0.0f);
    return GR_OK;
}

// Retail: 0x004517b0
Genresult DACOM_API CThornCompound::GetPosition(Vector* outPosition)
{
    Vector pos;
    Matrix orient;
    LocalFromInstance(pos, orient);
    *outPosition = pos;
    return GR_OK;
}

// Retail: 0x00451930
Genresult DACOM_API CThornCompound::GetOrientation(Matrix* outOrient)
{
    const InstanceIndex inst = m_Instance;
    const Matrix localOrient = GetFrame().TransToFrame(
        *DALib::g_Engine->GetInstanceOrientation(inst));
    const Matrix offsetTransposed = Transpose(m_Offset.Orient);
    *outOrient = MultiplyMatrices(localOrient, offsetTransposed);
    return GR_OK;
}

// Retail: 0x00451290
void CThornCompound::Stop()
{
    m_Hardpoints.Clear();
    for (MotionSlot& motion : m_Motions)
    {
        if (motion.Playing)
            StopMotionSlot(motion);
    }
    if (m_Object == nullptr)
        return;

    m_Object->LightGroup = 3;
    m_Object->Layer = 0;
    m_Object->RenderMode = ROOM_RENDER_MESH;
    m_Object->RunningLights = false;
}

// Retail: 0x00451360
InstanceIndex CThornCompound::GetEngineInstance() const
{
    return m_Instance;
}

// Retail: 0x00451ed0
void CThornCompound::SetScene(CThornScene* scene)
{
    if (m_Object != nullptr && m_UseScene)
        m_Object->AmbientSource = scene;
}

// Retail: 0x00451ef0
void CThornCompound::SetFlags(bool litAmbient, bool litDynamic, bool fog,
                              bool runningLights)
{
    if (m_Object == nullptr)
        return;
    m_Object->LitAmbient = litAmbient;
    m_Object->LitDynamic = litDynamic;
    m_Object->Fog = fog;
    m_Object->RunningLights = runningLights;
}

// Retail: 0x00451330
void CThornCompound::SetInstance(long instance)
{
    m_Instance = instance;
    m_Hardpoints.Clear();
    m_Hardpoints.AnalyzeInstance(instance);
}
