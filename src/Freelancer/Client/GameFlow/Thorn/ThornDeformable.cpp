// The object for a DEFORMABLE entity.
//
// Retail: freelancer.exe, Client\Gf\ScriptDeformable.cpp.

#include "ThornDeformable.h"

#include "DALib/DALib.h"
#include "Deformable2/IDeformable.h"
#include "GameFlow/CharacterInfoDB.h"
#include "Common/FLIDMaker.h"
#include "Common/CmnMisc.h"
#include "GameFlow/CharacterObject.h"
#include "Script.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace
{
    // The answer of AcquireScript for an unknown animation.
    void* const DEFORM_NO_SCRIPT = reinterpret_cast<void*>((intptr_t)(-1));

    constexpr int NO_MOTION_HANDLE = -1;

    constexpr int NO_MOTION_EVENT = -1;

    Vector InstancePosition(InstanceIndex instance)
    {
        return *DALib::g_Engine->GetInstancePosition(instance);
    }

    Matrix InstanceOrientation(InstanceIndex instance)
    {
        return *DALib::g_Engine->GetInstanceOrientation(instance);
    }
} // namespace

// Retail: 0x00451f50
CThornDeformable::MotionSlot::MotionSlot()
    : Handle(NO_MOTION_HANDLE), ScriptID(0), EventID(NO_MOTION_EVENT), Active(false)
{
}

// Retail: 0x00451f70
CThornDeformable::AimSlot::AimSlot() : Handle(nullptr), Key(nullptr), Active(false), Started(false)
{
    Target.Pos = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(Target.Orient);
}

// Retail: 0x00451fd0
CThornDeformable::CThornDeformable(Csys const& scriptFrame, GFScript* owner,
                                   ThornEntitySnap const* desc)
    : CThornComponent(scriptFrame, owner, desc),
      m_Character(nullptr),
      m_FloorHeight(0.0f)
{
}

CThornDeformable::MotionSlot* CThornDeformable::FindFreeMotion()
{
    for (MotionSlot& motion : m_Motions)
    {
        if (!motion.Active)
            return &motion;
    }
    return nullptr;
}

CThornDeformable::MotionSlot* CThornDeformable::FindMotion(int eventID)
{
    for (MotionSlot& motion : m_Motions)
    {
        if (motion.Active && motion.EventID == eventID)
            return &motion;
    }
    return nullptr;
}

CThornDeformable::AimSlot* CThornDeformable::FindFreeAim()
{
    for (AimSlot& aim : m_Aims)
    {
        if (!aim.Active)
            return &aim;
    }
    return nullptr;
}

CThornDeformable::AimSlot* CThornDeformable::FindAim(void const* key)
{
    for (AimSlot& aim : m_Aims)
    {
        if (aim.Active && aim.Key == key)
            return &aim;
    }
    return nullptr;
}

// Retail: 0x00452240
Genresult DACOM_API CThornDeformable::StartMotion(ThornMotionEventDesc const* desc)
{
    char const* const lockedBone = desc->LockedBone;
    unsigned const scriptID = CreateID(desc->Animation);

    // More than 32 motions at a time are ignored. The original writes in front of the array.
    MotionSlot* const motion = FindFreeMotion();
    if (motion == nullptr)
        return GR_GENERIC;
    motion->EventID = desc->UniqueID;
    motion->ScriptID = scriptID;
    motion->Active = true;

    void* const animScript = GetCharacterInfoDB()->AcquireScript(scriptID);
    if (animScript == DEFORM_NO_SCRIPT)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Animation (%s) does not exist, skipping\n",
              __FILE__, __LINE__, desc->Animation);
        return GR_OK;
    }

    Genresult const playResult = DALib::g_Deform->Play(
        m_Character->GetLOD().Instance, &motion->Handle, animScript,
        desc->Animation, desc->StartTime, desc->TransTime, desc->TimeScale, desc->Weight,
        desc->EventFlags, desc->Heading, nullptr);
    m_Character->AddMotionHandle(motion->Handle);

    if (lockedBone == nullptr)
        return playResult;
    long const part = m_Character->FindPart(lockedBone);
    if (part == INVALID_INSTANCE_INDEX)
        return playResult;
    unsigned long const blockResult =
        DALib::g_Anim->RegisterHandle((unsigned long)part);
    if (blockResult == 0)
        return (Genresult)blockResult;

    g_Fdump(FDUMP_WARNING,
          "%s(%d) : *** WARNING: Failed to block bone %s for animation %s, bone may already "
          "be locked\n",
          __FILE__, __LINE__, lockedBone, desc->Animation);
    return (Genresult)blockResult;
}

// Retail: 0x004523a0
Genresult DACOM_API CThornDeformable::StopMotion(ThornMotionEventDesc const* desc)
{
    if (desc->LockedBone != nullptr)
    {
        long const part = m_Character->FindPart(desc->LockedBone);
        if (part != INVALID_INSTANCE_INDEX)
            DALib::g_Anim->UnregisterHandle((unsigned long)part);
    }

    // The original uses the memory in front of the array.
    MotionSlot* const motion = FindMotion(desc->UniqueID);
    if (motion == nullptr)
        return GR_OK;
    m_Character->RemoveMotionHandle(motion->Handle);
    ReleaseMotion(*motion);
    return GR_OK;
}

void CThornDeformable::ReleaseMotion(MotionSlot& motion)
{
    DALib::g_Deform->DestroyHandle(m_Character->GetLOD().Instance, motion.Handle);
    GetCharacterInfoDB()->ReleaseScript(motion.ScriptID);
    motion = MotionSlot();
}

// The character takes the height in world space.
// Retail: 0x00452d00
Genresult DACOM_API CThornDeformable::SetFloorHeight(float height)
{
    m_FloorHeight = height;
    Vector point = {0.0f, height, 0.0f};
    Vector const world = GetFrame().TransFromFrame(point);
    m_Character->SetFloorHeight(world.y);
    return GR_OK;
}

// Retail: 0x00452210
Genresult DACOM_API CThornDeformable::AdvanceTime(int deltaMs)
{
    m_Character->Update(deltaMs * 0.001);
    return GR_OK;
}

// The primary entity is B, and not A as in CThornCompound.
// Retail: 0x00452d70
Genresult DACOM_API CThornDeformable::ConnectHardpoints(ThornConnectEventDesc const* desc)
{
    ConnectEntityHardpoints(desc->SecondaryIndex, desc->ParentHardpoint,
                            desc->PrimaryIndex, desc->Hardpoint);
    GetOwner()->SetEntityPropDetached(desc->PrimaryIndex, true);
    return GR_OK;
}

// Retail: 0x00452db0
Genresult DACOM_API CThornDeformable::DisconnectHardpoints(ThornConnectEventDesc const* desc)
{
    DisconnectEntityHardpoints(desc->SecondaryIndex, desc->ParentHardpoint,
                               desc->PrimaryIndex, desc->Hardpoint);
    GetOwner()->SetEntityPropDetached(desc->PrimaryIndex, false);
    return GR_OK;
}

// The result is relative to the script frame.
// Retail: 0x00452730
Genresult DACOM_API CThornDeformable::GetHardpointXform(int targetType, char const* name,
                                                        Transform* out)
{
    Vector pos = {0.0f, 0.0f, 0.0f};
    Matrix orient;
    MatrixSetIdentity(orient);

    if (targetType == THORN_TARGET_ROOT)
    {
        const InstanceIndex instance = m_Character->GetEngineInstance();
        if (instance == INVALID_INSTANCE_INDEX)
            return GR_GENERIC;
        pos = InstancePosition(instance);
        orient = InstanceOrientation(instance);
    }
    else if (targetType == THORN_TARGET_PART)
    {
        long const part = m_Character->FindPart(name);
        if (part == INVALID_INSTANCE_INDEX)
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: Invalid part name %s in get_sub_part_transform()\n",
                  __FILE__, __LINE__, name);
            return GR_GENERIC;
        }
        pos = InstancePosition(part);
        orient = InstanceOrientation(part);
    }
    else if (targetType == THORN_TARGET_HARDPOINT)
    {
        CHardpointSummary const& hardpoints = m_Character->GetHardpoints();
        int const index = hardpoints.FindName(name);
        if (index == NO_HARDPOINT)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Invalid hardpoint name %s in get_sub_part_transform()\n",
                  __FILE__, __LINE__, name);
            return GR_GENERIC;
        }
        long const hpInstance = hardpoints.GetInstance(index);
        Vector const hpPos = hardpoints.GetInfo(index).Position;
        Matrix const hpOrient = hardpoints.GetInfo(index).Orient;
        Csys instanceFrame;
        instanceFrame.Pos = InstancePosition(hpInstance);
        instanceFrame.Orient = InstanceOrientation(hpInstance);
        pos = instanceFrame.TransFromFrame(hpPos);
        orient = instanceFrame.TransFromFrame(hpOrient);
    }

    out->translation = GetFrame().TransToFrame(pos);
    out->rotation = GetFrame().TransToFrame(orient);
    return GR_OK;
}

// Retail: 0x00452d50
Genresult DACOM_API CThornDeformable::GetFloorHeight(float* outHeight)
{
    *outHeight = m_FloorHeight;
    return GR_OK;
}

// Retail: 0x00452b50
Genresult DACOM_API CThornDeformable::SetTransform(const Transform* transform12)
{
    Vector worldPos = GetFrame().TransFromFrame(transform12->translation);
    DALib::g_Deform->SetPosePos(m_Character->GetLOD().Instance, &worldPos);
    Matrix worldOrient = GetFrame().TransFromFrame(transform12->rotation);
    DALib::g_Deform->SetPoseOri(m_Character->GetLOD().Instance, &worldOrient);
    return GR_OK;
}

// Retail: 0x00452c70
Genresult DACOM_API CThornDeformable::GetTransform(Transform* outTransform12)
{
    const InstanceIndex instance = m_Character->GetEngineInstance();
    outTransform12->translation = GetFrame().TransToFrame(InstancePosition(instance));
    outTransform12->rotation = GetFrame().TransToFrame(InstanceOrientation(instance));
    return GR_OK;
}

// The slot stays in use until StopIk even when the start fails.
// Retail: 0x00452460
Genresult DACOM_API CThornDeformable::StartIk(ThornStartIkDesc const* desc, Vector const* position,
                                              Matrix const* orientation)
{
    long const endPart = m_Character->FindPart(desc->EndEffector);
    const InstanceIndex root = GFEngineInstanceAncestor(endPart, desc->CountToRoot);
    if (endPart == INVALID_INSTANCE_INDEX || root == INVALID_INSTANCE_INDEX)
        return GR_GENERIC;

    Vector const targetPos = GetFrame().TransFromFrame(*position);
    Matrix const targetOrient = GetFrame().TransFromFrame(*orientation);

    AimSlot* const freeAim = FindFreeAim();
    if (freeAim == nullptr)
        return GR_GENERIC;

    AimSlot& aim = *freeAim;
    aim.Key = desc->Key;
    aim.Target.Pos = targetPos;
    aim.Active = true;
    aim.Target.Orient = targetOrient;

    unsigned long const eventFlags = (unsigned long)desc->EventFlags;
    DeformAimDesc aimDesc;
    aimDesc.Name = "";
    aimDesc.RootPart = root;
    aimDesc.EndPart = endPart;
    aimDesc.Flags = eventFlags;
    aimDesc.TargetPos = &aim.Target.Pos;
    aimDesc.TargetOrient = &aim.Target.Orient;
    aimDesc.Damping = desc->Damping;
    aimDesc.LockCount = 0;
    if (desc->PointAt)
    {
        aimDesc.Flags = eventFlags | IK_AIM_ORIENTATION_TARGET;
        if (desc->CountToRoot == 1)
            aimDesc.Flags = eventFlags | IK_AIM_ORIENTATION_TARGET | IK_AIM_NO_CLAMP;
    }
    if (desc->MoveTo)
        aimDesc.Flags |= IK_AIM_POSITION_TARGET;
    // Only the flag of the event, not the one added above, also keeps the outgoing animation in the
    // mixer.
    if ((eventFlags & IK_AIM_NO_CLAMP) != 0)
        aimDesc.Flags |= IK_AIM_KEEP_OUTGOING;

    Genresult const result = DALib::g_Deform->StartAim(
        m_Character->GetLOD().Instance, &aim.Handle, &aimDesc, desc->TransitionDuration);
    m_Character->AddAimHandle(aim.Handle);
    if (result == GR_OK)
    {
        aim.Started = true;
        return GR_OK;
    }
    g_Fdump(FDUMP_TRACE1, "%s(%d) : TRACE_1:General:%s", __FILE__, __LINE__,
          "Invalid Deform::start_aim() command");
    aim.Started = false;
    return GR_GENERIC;
}

// Retail: 0x00452a30
Genresult DACOM_API CThornDeformable::StopIk(ThornStartIkDesc const* desc)
{
    AimSlot* const aim = FindAim(desc->Key);
    if (aim == nullptr)
        return GR_GENERIC;
    m_Character->RemoveAimHandle(aim->Handle);
    Genresult result = GR_GENERIC;
    if (aim->Started)
        result = DALib::g_Deform->StopAim(m_Character->GetLOD().Instance, aim->Handle);
    aim->Active = false;
    return result;
}

// The engine reads the target from the slot.
// Retail: 0x00452680
Genresult DACOM_API CThornDeformable::UpdateIk(ThornStartIkDesc const* desc, Vector* position,
                                               Matrix* orientation)
{
    AimSlot* const aim = FindAim(desc->Key);
    if (aim == nullptr || !aim->Started)
        return GR_GENERIC;
    aim->Target.Pos = GetFrame().TransFromFrame(*position);
    aim->Target.Orient = GetFrame().TransFromFrame(*orientation);
    return GR_OK;
}

// Retail: 0x00452ab0
Genresult DACOM_API CThornDeformable::SetPosition(const Vector* position)
{
    Vector worldPos = GetFrame().TransFromFrame(*position);
    DALib::g_Deform->SetPosePos(m_Character->GetLOD().Instance, &worldPos);
    return GR_OK;
}

// Retail: 0x00452b00
Genresult DACOM_API CThornDeformable::SetOrientation(const Matrix* orient9)
{
    Matrix worldOrient = GetFrame().TransFromFrame(*orient9);
    DALib::g_Deform->SetPoseOri(m_Character->GetLOD().Instance, &worldOrient);
    return GR_OK;
}

// Retail: 0x00452bd0
Genresult DACOM_API CThornDeformable::GetPosition(Vector* outPosition)
{
    const InstanceIndex instance = m_Character->GetEngineInstance();
    *outPosition = GetFrame().TransToFrame(InstancePosition(instance));
    return GR_OK;
}

// Retail: 0x00452c20
Genresult DACOM_API CThornDeformable::GetOrientation(Matrix* outOrient9)
{
    const InstanceIndex instance = m_Character->GetEngineInstance();
    *outOrient9 = GetFrame().TransToFrame(InstanceOrientation(instance));
    return GR_OK;
}

// Retail: 0x00452130
void CThornDeformable::Stop()
{
    m_ActorName.clear();
    for (MotionSlot& motion : m_Motions)
    {
        if (motion.Active)
            ReleaseMotion(motion);
    }
    for (AimSlot& aim : m_Aims)
    {
        if (!aim.Active)
            continue;
        if (aim.Started)
            DALib::g_Deform->StopAim(m_Character->GetLOD().Instance, aim.Handle);
        aim.Active = false;
    }
    m_Character->LightGroup = 0;
    m_Character->Layer = 0;
    m_Character->RenderMode = ROOM_RENDER_MESH;
    m_Character->ResetScriptState(GetOwner()->GetOwnScript());
}

// Retail: 0x00452df0
bool CThornDeformable::FindActor(char const* actorName, VoiceProfileID* outVoiceID,
                                 CCharacterObject** outActor) const
{
    if (actorName[0] == '\0' || _stricmp(m_ActorName.c_str(), actorName) != 0)
        return false;
    *outVoiceID = m_Character->GetProps().VoiceID;
    *outActor = m_Character;
    return true;
}

// Retail: 0x00452200
InstanceIndex CThornDeformable::GetEngineInstance() const
{
    return m_Character->GetEngineInstance();
}

// Retail: 0x00452ec0
void CThornDeformable::SetScene(CThornScene* scene)
{
    m_Character->AmbientSource = scene;
}

// Retail: 0x00452ed0
void CThornDeformable::SetFlags(bool litAmbient, bool litDynamic, bool fog,
                                bool runningLights)
{
    m_Character->LitAmbient = litAmbient;
    m_Character->LitDynamic = litDynamic;
    m_Character->Fog = fog;
    m_Character->RunningLights = runningLights;
}

// Retail: 0x00452e40
Csys CThornDeformable::GetCharacterCsys() const
{
    const InstanceIndex instance = m_Character->GetEngineInstance();
    Csys out;
    out.Pos = InstancePosition(instance);
    out.Orient = InstanceOrientation(instance);
    return out;
}

// Retail: 0x00452eb0
void* CThornDeformable::GetDeformInstance() const
{
    return m_Character->GetLOD().Instance;
}
