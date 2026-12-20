// CThornDeformable: the object a DEFORMABLE entity is bound to (a character whose animations
// and IK aims a script drives). The class is declared in ThornDeformable.h.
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

// Helpers local to this file.
namespace
{
    // CharacterInfoDB::AcquireScript's answer for an animation it does not have.
    void* const DEFORM_NO_SCRIPT = reinterpret_cast<void*>((intptr_t)(-1));

    // The handle of a free motion slot (IDeformable::Play writes the real one).
    constexpr int NO_MOTION_HANDLE = -1;

    // The event id of a free motion slot.
    constexpr int NO_MOTION_EVENT = -1;

    // A motion or aim slot search found none.
    constexpr int NO_SLOT = -1;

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
    : Handle(NO_MOTION_HANDLE), ScriptID(0), EventID(NO_MOTION_EVENT), Active(0)
{
}

// Retail: 0x00451f70
CThornDeformable::AimSlot::AimSlot() : Handle(nullptr), Key(nullptr), Active(0), Started(0)
{
    Target.Pos = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(Target.Orient);
}

// Retail: 0x00451fd0
CThornDeformable::CThornDeformable(Csys const& scriptFrame, GFScript* owner,
                                   ThornEntitySnap const* desc)
    : CThornComponent(scriptFrame, owner, desc),
      m_Character(nullptr),
      m_ActorName(nullptr),
      m_FloorHeight(0.0f)
{
}

// Retail: 0x004520c0
CThornDeformable::~CThornDeformable()
{
}

// With a locked bone the answer of IAnimation2::RegisterHandle is returned, otherwise
// IDeformable::Play's.
// Retail: 0x00452240
Genresult DACOM_API CThornDeformable::StartMotion(void* descArg)
{
    ThornMotionEventDesc const* desc = static_cast<ThornMotionEventDesc const*>(descArg);
    char const* const lockedBone = desc->LockedBone;
    unsigned const scriptID = CreateID(desc->Animation);
    int const eventID = desc->UniqueID;

    int slot = NO_SLOT;
    int index = 0;
    for (; index < MOTION_SLOTS; ++index)
    {
        if (m_Motions[index].Active != 0)
            continue;

        slot = index;
        m_Motions[slot].EventID = eventID;
        m_Motions[slot].ScriptID = scriptID;
        m_Motions[slot].Active = 1;
        break;
    }

    // With all 32 slots busy no motion starts, with StartIk's answer for a full table. The
    // original goes on with the index at -1 and writes the handle in front of m_Motions.
    if (slot == NO_SLOT)
        return GR_GENERIC;

    void* const animScript = GetCharacterInfoDB()->AcquireScript(scriptID);
    if (animScript == DEFORM_NO_SCRIPT)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Animation (%s) does not exist, skipping\n",
              __FILE__, __LINE__, desc->Animation);
        return GR_OK;
    }

    Genresult const playResult = DALib::g_Deform->Play(
        m_Character->GetLOD().Instance, &m_Motions[slot].Handle, animScript,
        const_cast<char*>(desc->Animation), AsOpaqueDword(desc->StartTime),
        AsOpaqueDword(desc->TransTime), AsOpaqueDword(desc->TimeScale),
        AsOpaqueDword(desc->Weight), AsOpaqueDword(desc->EventFlags),
        AsOpaqueDword(desc->Heading), nullptr);
    m_Character->AddMotionHandle(m_Motions[slot].Handle);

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

// The character forgets the slot's handle (RemoveMotionHandle) either way. Always 0.
// Retail: 0x004523a0
Genresult DACOM_API CThornDeformable::StopMotion(void* descArg)
{
    ThornMotionEventDesc const* desc = static_cast<ThornMotionEventDesc const*>(descArg);
    int slot = NO_SLOT;
    int index = 0;
    for (; index < MOTION_SLOTS; ++index)
    {
        if (m_Motions[index].Active != 0 && m_Motions[index].EventID == desc->UniqueID)
        {
            slot = index;
            break;
        }
    }

    if (desc->LockedBone != nullptr)
    {
        long const part = m_Character->FindPart(desc->LockedBone);
        if (part != INVALID_INSTANCE_INDEX)
            DALib::g_Anim->UnregisterHandle((unsigned long)part);
    }

    // When no slot matches it returns, as for a slot that is not active. The original uses the
    // slot in front of m_Motions then.
    if (slot == NO_SLOT)
        return GR_OK;
    MotionSlot& motion = m_Motions[slot];
    m_Character->RemoveMotionHandle(motion.Handle);
    if (motion.Active == 0)
        return GR_OK;

    DALib::g_Deform->DestroyHandle(m_Character->GetLOD().Instance, motion.Handle);
    GetCharacterInfoDB()->ReleaseScript(motion.ScriptID);
    motion.Handle = NO_MOTION_HANDLE;
    motion.ScriptID = 0;
    motion.EventID = NO_MOTION_EVENT;
    motion.Active = 0;
    return GR_OK;
}

// The character gets the world y of the script-frame point (0, Height, 0).
// Retail: 0x00452d00
Genresult DACOM_API CThornDeformable::SetFloorHeight(float height)
{
    m_FloorHeight = height;
    Vector point = {0.0f, height, 0.0f};
    Vector const world = GetFrame().TransFromFrame(point);
    m_Character->SetFloorHeight(world.y);
    return GR_OK;
}

// The step is computed and passed as a double.
// Retail: 0x00452210
Genresult DACOM_API CThornDeformable::AdvanceTime(int deltaMs)
{
    m_Character->Update((double)deltaMs * 0.001);
    return GR_OK;
}

// The entity order is CThornCompound's swapped.
// Retail: 0x00452d70
Genresult DACOM_API CThornDeformable::ConnectHardpoints(void* descArg)
{
    ThornConnectEventDesc const* desc = static_cast<ThornConnectEventDesc const*>(descArg);
    ConnectEntityHardpoints(desc->SecondaryIndex, desc->ParentHardpoint,
                            desc->PrimaryIndex, desc->Hardpoint);
    GetOwner()->SetEntityPropDetached(desc->PrimaryIndex, 1);
    return GR_OK;
}

// Retail: 0x00452db0
Genresult DACOM_API CThornDeformable::DisconnectHardpoints(void* descArg)
{
    ThornConnectEventDesc const* desc = static_cast<ThornConnectEventDesc const*>(descArg);
    DisconnectEntityHardpoints(desc->SecondaryIndex, desc->ParentHardpoint,
                               desc->PrimaryIndex, desc->Hardpoint);
    GetOwner()->SetEntityPropDetached(desc->PrimaryIndex, 0);
    return GR_OK;
}

// Convert the result to script coordinates. Unknown types start from the world origin and identity.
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
        CHardpointSummary& hardpoints = m_Character->GetHardpoints();
        int const index = hardpoints.FindName(name);
        if (index == -1)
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

// Position first.
// Retail: 0x00452b50
Genresult DACOM_API CThornDeformable::SetTransform(const Transform* transform12)
{
    Transform const* in = transform12;
    Vector worldPos = GetFrame().TransFromFrame(in->translation);
    DALib::g_Deform->SetPosePos(m_Character->GetLOD().Instance, &worldPos);
    Matrix worldOrient = GetFrame().TransFromFrame(in->rotation);
    DALib::g_Deform->SetPoseOri(m_Character->GetLOD().Instance, &worldOrient);
    return GR_OK;
}

// Retail: 0x00452c70
Genresult DACOM_API CThornDeformable::GetTransform(Transform* outTransform12)
{
    const InstanceIndex instance = m_Character->GetEngineInstance();
    Transform* out = outTransform12;
    out->translation = GetFrame().TransToFrame(InstancePosition(instance));
    out->rotation = GetFrame().TransToFrame(InstanceOrientation(instance));
    return GR_OK;
}

// The root ancestor (GFEngineInstanceAncestor) is computed before either part is tested.
// Active stays set even when the start fails.
// Retail: 0x00452460
Genresult DACOM_API CThornDeformable::StartIk(void* descArg, Vector* position, Matrix* orientation)
{
    ThornStartIkDesc const* desc = static_cast<ThornStartIkDesc const*>(descArg);
    long const endPart = m_Character->FindPart(desc->EndEffector);
    const InstanceIndex root = GFEngineInstanceAncestor(endPart, desc->CountToRoot);
    if (endPart == INVALID_INSTANCE_INDEX || root == INVALID_INSTANCE_INDEX)
        return GR_GENERIC;

    Vector const targetPos = GetFrame().TransFromFrame(*position);
    Matrix const targetOrient = GetFrame().TransFromFrame(*orientation);

    int slot = NO_SLOT;
    int index = 0;
    for (; index < AIM_SLOTS; ++index)
    {
        if (m_Aims[index].Active == 0)
        {
            slot = index;
            break;
        }
    }
    if (slot == NO_SLOT)
        return GR_GENERIC;

    AimSlot& aim = m_Aims[slot];
    aim.Key = desc->Key;
    aim.Target.Pos = targetPos;
    aim.Active = 1;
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
    if (desc->PointAt != 0)
    {
        aimDesc.Flags = eventFlags | IK_AIM_ORIENTATION_TARGET;
        if (desc->CountToRoot == 1)
            aimDesc.Flags = eventFlags | IK_AIM_ORIENTATION_TARGET | IK_AIM_NO_CLAMP;
    }
    if (desc->MoveTo != 0)
        aimDesc.Flags |= IK_AIM_POSITION_TARGET;
    // PointAt can add IK_AIM_NO_CLAMP above. Only the original event bit also keeps
    // the outgoing animation in the mixer.
    if ((eventFlags & IK_AIM_NO_CLAMP) != 0)
        aimDesc.Flags |= IK_AIM_KEEP_OUTGOING;

    Genresult const result = DALib::g_Deform->StartAim(
        m_Character->GetLOD().Instance, &aim.Handle, &aimDesc, desc->TransitionDuration);
    m_Character->AddAimHandle(aim.Handle);
    if (result == GR_OK)
    {
        aim.Started = 1;
        return GR_OK;
    }
    g_Fdump(FDUMP_TRACE1, "%s(%d) : TRACE_1:General:%s", __FILE__, __LINE__,
          "Invalid Deform::start_aim() command");
    aim.Started = 0;
    return GR_GENERIC;
}

// Release the matching slot even if StartAim failed. Only a started aim needs StopAim.
// Retail: 0x00452a30
Genresult DACOM_API CThornDeformable::StopIk(void* descArg)
{
    ThornStartIkDesc const* desc = static_cast<ThornStartIkDesc const*>(descArg);
    int slot = NO_SLOT;
    int index = 0;
    for (; index < AIM_SLOTS; ++index)
    {
        if (m_Aims[index].Active != 0 && m_Aims[index].Key == desc->Key)
        {
            slot = index;
            break;
        }
    }

    // When no aim matches it returns GR_GENERIC, the answer for an aim that is not active.
    if (slot == NO_SLOT)
        return GR_GENERIC;
    AimSlot& aim = m_Aims[slot];
    m_Character->RemoveAimHandle(aim.Handle);
    Genresult result = GR_GENERIC;
    if (aim.Active != 0)
    {
        if (aim.Started != 0)
            result = DALib::g_Deform->StopAim(m_Character->GetLOD().Instance, aim.Handle);
        aim.Active = 0;
    }
    return result;
}

// Update the world-space target in place. StartAim received pointers into this slot.
// Retail: 0x00452680
Genresult DACOM_API CThornDeformable::UpdateIk(void* descArg, Vector* position, Matrix* orientation)
{
    ThornStartIkDesc const* desc = static_cast<ThornStartIkDesc const*>(descArg);
    int slot = NO_SLOT;
    int index = 0;
    for (; index < AIM_SLOTS; ++index)
    {
        if (m_Aims[index].Active != 0 && m_Aims[index].Key == desc->Key)
        {
            slot = index;
            break;
        }
    }

    // When no aim matches it returns GR_GENERIC, the answer for an aim that was not started.
    if (slot == NO_SLOT)
        return GR_GENERIC;
    AimSlot& aim = m_Aims[slot];
    if (aim.Started == 0)
        return GR_GENERIC;
    aim.Target.Pos = GetFrame().TransFromFrame(*position);
    aim.Target.Orient = GetFrame().TransFromFrame(*orientation);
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

// Started is left as it is.
// Retail: 0x00452130
void CThornDeformable::Stop()
{
    MallocStrfree(&m_ActorName);
    int index = 0;
    for (; index < MOTION_SLOTS; ++index)
    {
        MotionSlot& motion = m_Motions[index];
        if (motion.Active == 0)
            continue;
        DALib::g_Deform->DestroyHandle(m_Character->GetLOD().Instance, motion.Handle);
        GetCharacterInfoDB()->ReleaseScript(motion.ScriptID);
        motion.Handle = NO_MOTION_HANDLE;
        motion.ScriptID = 0;
        motion.EventID = NO_MOTION_EVENT;
        motion.Active = 0;
    }
    for (index = 0; index < AIM_SLOTS; ++index)
    {
        AimSlot& aim = m_Aims[index];
        if (aim.Active == 0)
            continue;
        if (aim.Started != 0)
            DALib::g_Deform->StopAim(m_Character->GetLOD().Instance, aim.Handle);
        aim.Active = 0;
    }
    if (m_Character != nullptr)
    {
        m_Character->LightGroup = 0;
        m_Character->Layer = 0;
        m_Character->RenderMode = ROOM_RENDER_MESH;
    }
    m_Character->ResetScriptState(GetOwner()->GetOwnScript());
}

// Hands out the character's voice id and the character itself.
// Retail: 0x00452df0
bool CThornDeformable::FindActor(char const* actorName, void** outVoiceID,
                                 CCharacterObject** outActor)
{
    if (actorName == nullptr)
        return false;
    if (_stricmp(m_ActorName, actorName) != 0)
        return false;
    *outVoiceID = reinterpret_cast<void*>((uintptr_t)m_Character->GetProps().VoiceID);
    *outActor = m_Character;
    return true;
}

// The character's own GetEngineInstance.
// Retail: 0x00452200
InstanceIndex CThornDeformable::GetEngineInstance()
{
    return m_Character->GetEngineInstance();
}

// No gate, unlike the Compound's.
// Retail: 0x00452ec0
void CThornDeformable::SetScene(CThornScene* scene)
{
    m_Character->AmbientSource = scene;
}

// Retail: 0x00452ed0
void CThornDeformable::SetFlags(unsigned char litAmbient, unsigned char litDynamic, unsigned char fog,
                                unsigned char runningLights)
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
