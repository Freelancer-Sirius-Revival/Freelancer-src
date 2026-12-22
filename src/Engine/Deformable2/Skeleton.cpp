// The skeleton of a part and its bones in the engine.
//
// Retail: Deformable2.dll, Src\Deformable2\Deformable.cpp.

#include "Deformable2Internal.h"
#include "DeformMath.h"
#include "Decomp/BitCast.h"
#include "X86Math/X86Math.h"

#include <cstring>
#include <new>

FLODHolder* g_BoneLinkHolder = nullptr;

// Retail: 0x065f1030
void CBoneRuntime::ComposeWorldMatrix(const Transform* inverseRoot)
{
    Transform localCopy = MultiplyTransforms(LocalTransform, Source->BoneToRoot);
    WorldMatrix = MultiplyTransforms(*inverseRoot, localCopy);
}

Skeleton::Skeleton()
    : Scale(1.0f),
      BoneCount(0),
      EngineHandle(INVALID_ARCHETYPE_INDEX),
      RefCount(1)
{
    for (int index = 0; index < MAX_BONE_COUNT; ++index)
        Bones[index].Archetype = INVALID_ARCHETYPE_INDEX;
}

// Retail: 0x065f10c0
void Skeleton::DestroyHandles()
{
    int index = 0;
    while (index < BoneCount)
    {
        g_Engine->ReleaseHandle(
            Bones[index].Archetype);
        index += 1;
    }
    g_Engine->ReleaseHandle(EngineHandle);
}

// While the engine reads the skeleton, it searches files in fs.
// Retail: 0x065f1100
bool Skeleton::Load(const char* name, IFileSystem* fs)
{
    WIN32_FIND_DATAA findData;
    const unsigned long finder = (unsigned long)fs->FindFirst("*.3db", &findData);
    if (finder != NO_FILE_HANDLE)
    {
        do
        {
            // Further bones of a modded model are left out.
            if (BoneCount >= MAX_BONE_COUNT)
                break;
            FileSystemDesc childDesc;
            childDesc.Init(findData.cFileName, FILE_SYSTEM_NAME);
            childDesc.FindHandle = finder;
            IFileSystem* child = nullptr;
            if (fs->CreateInstance(&childDesc,
                                   (void**)(&child)) >= 0)
            {
                const int skeletonNode = child->OpenNode("DFMSkeleton");
                BoneSlot* bone = &Bones[BoneCount];
                Transform buffer;
                TransformSetIdentity(buffer);
                const bool read = ReadUtfNode(child, "Bone to root", &buffer, sizeof(buffer));
                if (read)
                    BitCopy(bone->BoneToRoot, buffer);
                if (skeletonNode != 0)
                    fs->OpenNode(PARENT_NODE);
                if (read)
                {
                    NameKey boneName;
                    boneName.Name = findData.cFileName;
                    boneName.CRC = DACOM_CRC::GetCRC32(findData.cFileName);
                    bone->Archetype = (int)((ptrdiff_t)(
                        g_Engine->CreateArchetypeHandle(&boneName, child)));
                    BoneCount += 1;
                }
            }
            if (child != nullptr)
                child->Release();
        } while (fs->FindNext(finder, &findData) != 0);
        fs->FindClose(finder);
    }

    IDAComponent* saved = nullptr;
    g_Engine->GetSearchPath(&saved);
    g_Engine->SetFilesystem(fs);
    NameKey skelName;
    skelName.Name = name;
    skelName.CRC = DACOM_CRC::GetCRC32(name);
    EngineHandle = g_Engine->CreateArchetypeHandle(&skelName, fs);
    g_Engine->SetFilesystem(saved);
    saved->Release();
    return EngineHandle != INVALID_ARCHETYPE_INDEX;
}

// Retail: 0x065f1410
void Skeleton::AddRef()
{
    RefCount += 1;
}

// Retail: 0x065f1420
int Skeleton::Release()
{
    RefCount -= 1;
    const int remaining = RefCount;
    if (remaining <= 0)
    {
        DestroyHandles();
        delete this;
    }
    return remaining;
}

// Retail: 0x065f1470
void FLODHolder::DestroyBody()
{
    if (m_BoneSlots != nullptr)
    {
        delete[] m_BoneSlots;
        m_BoneSlots = nullptr;
    }
    if (m_Skeleton != nullptr)
    {
        m_Skeleton->Release();
        m_Skeleton = nullptr;
    }
}

// Bones without a parent, and the root with all bones below it.
void FLODHolder::DestroyBoneInstances()
{
    if (m_BoneSlots == nullptr)
        return;
    for (int bone = 1; bone < m_Skeleton->BoneCount; ++bone)
    {
        CBoneRuntime& slot = m_BoneSlots[bone];
        if (slot.Instance != INVALID_INSTANCE_INDEX &&
            g_Engine->GetInstanceParent(slot.Instance) == INVALID_INSTANCE_INDEX)
        {
            g_Engine->DestroyInstance(slot.Instance);
            slot.Instance = INVALID_INSTANCE_INDEX;
        }
    }
    if (m_BoneSlots[0].Instance != INVALID_INSTANCE_INDEX)
    {
        g_Engine->DestroyInstance(m_BoneSlots[0].Instance);
        m_BoneSlots[0].Instance = INVALID_INSTANCE_INDEX;
    }
}

// Retail: 0x065f14a0
CBoneRuntime* FLODHolder::BindOneBoneRuntime(int index, InstanceIndex boneInst)
{
    CBoneRuntime* slot = &m_BoneSlots[index];
    unsigned char flags = slot->Flags;
    flags = (unsigned char)(((index == 0) ^ flags) & BONE_FLAG_TRACK_SETTERS ^ flags);
    slot->Flags = flags;
    slot->Source = &m_Skeleton->Bones[index];
    g_Engine->SetInstanceTransform(boneInst, slot);
    return slot;
}

// Starts at m_BindCursor, because several bones can have the same archetype.
// Retail: 0x065f14f0
bool FLODHolder::LinkBoneByArchetype(InstanceIndex boneInst, int archetype)
{
    Skeleton* skel = m_Skeleton;
    int cursor = m_BindCursor;
    if (cursor >= skel->BoneCount)
        return false;

    while (skel->Bones[cursor].Archetype != archetype)
    {
        cursor += 1;
        if (cursor >= skel->BoneCount)
            return false;
    }

    m_BindCursor = cursor;
    CBoneRuntime* slot = BindOneBoneRuntime(cursor, boneInst);
    ++m_BindCursor;
    return slot != nullptr;
}

CBoneRuntime::CBoneRuntime()
{
    Instance = INVALID_INSTANCE_INDEX;
    Source = nullptr;
    Flags = 0;
    TransformSetIdentity(WorldMatrix);
    LocalTransform = Transform();
}

// Types local to this file.
namespace
{
    class BoneLinkScope
    {
    public:
        explicit BoneLinkScope(FLODHolder* holder) { g_BoneLinkHolder = holder; }
        ~BoneLinkScope() { g_BoneLinkHolder = nullptr; }
        BoneLinkScope(const BoneLinkScope&) = delete;
        BoneLinkScope& operator=(const BoneLinkScope&) = delete;
    };
} // namespace

// The engine creates the bones of the skeleton with the root. Bones that it left out are created
// here. True also when the root cannot be created.
// Retail: 0x065f1550
bool FLODHolder::AttachSkeleton(Skeleton* skel)
{
    if (m_Skeleton != skel)
    {
        if (m_Skeleton != nullptr)
        {
            m_Skeleton->Release();
            m_Skeleton = nullptr;
        }
        m_Skeleton = skel;
        if (skel != nullptr)
            skel->AddRef();
    }

    skel = m_Skeleton;
    // Drawing and the release of the part need a root bone.
    if (skel->BoneCount == 0)
        return false;
    m_BoneSlots = new CBoneRuntime[(size_t)skel->BoneCount];
    InstanceIndex rootInst;
    {
        // Calls CDeformable::CreateInstance for each bone.
        BoneLinkScope link(this);
        rootInst = g_Engine->CreateInstance(skel->EngineHandle, nullptr);
    }
    if (rootInst == INVALID_INSTANCE_INDEX)
        return true;

    int boneIndex = 0;
    while (boneIndex < m_Skeleton->BoneCount)
    {
        if (m_BoneSlots[boneIndex].Instance == INVALID_INSTANCE_INDEX)
        {
            ArchetypeIndex archHandle = m_Skeleton->Bones[boneIndex].Archetype;
            InstanceIndex boneInst = g_Engine->CreateInstance(archHandle, nullptr);
            CBoneRuntime* slot = BindOneBoneRuntime(boneIndex, boneInst);
            slot->Flags = (unsigned char)(slot->Flags | (unsigned int)BONE_FLAG_TRACK_SETTERS);
        }
        boneIndex += 1;
    }
    return true;
}

// Retail: 0x065f1690
void DACOM_API CBoneRuntime::InitializeInstance(long inst)
{
    Instance = inst;
}

// --- CBoneRuntime : IEngineInstance ---
// The instance number is the bone itself and is not used.

// Retail: 0x065f16a0
void DACOM_API CBoneRuntime::CreateInstance(long /*Inst*/)
{
}

// Retail: 0x065f16a0
void DACOM_API CBoneRuntime::DestroyInstance(long /*Inst*/)
{
}

// Retail: 0x065f16b0
void DACOM_API CBoneRuntime::SetPosition(long /*Inst*/, Vector const& pos)
{
    LocalTransform.translation = pos;
    MarkPoseChanged();
}

// Retail: 0x065f16e0
Vector const& DACOM_API CBoneRuntime::GetPosition(long /*Inst*/) const
{
    return LocalTransform.translation;
}

// Retail: 0x065f16f0
void DACOM_API CBoneRuntime::SetOrientation(long /*Inst*/, Matrix const& orient)
{
    LocalTransform.rotation = orient;
    MarkPoseChanged();
}

// Retail: 0x065f1720
Matrix const& DACOM_API CBoneRuntime::GetOrientation(long /*Inst*/) const
{
    return LocalTransform.rotation;
}

// Retail: 0x065f1720
Transform const& DACOM_API CBoneRuntime::GetTransform(long /*Inst*/) const
{
    return LocalTransform;
}

// Retail: 0x065f1730
void DACOM_API CBoneRuntime::SetTransform(long /*Inst*/, Transform const& xform)
{
    LocalTransform = xform;
    MarkPoseChanged();
}

// A bone has no size.
// Retail: 0x065f1760
void DACOM_API CBoneRuntime::GetCenteredRadius(long /*Inst*/, float* outRadius,
                                                 Vector* outCenter) const
{
    *outRadius = 0.0f;
    *outCenter = {0.0f, 0.0f, 0.0f};
}

// Retail: 0x065f1780
void DACOM_API CBoneRuntime::SetCenteredRadius(long /*Inst*/, float /*Radius*/,
                                                 Vector const& /*Center*/)
{
}

// Retail: 0x065f1790
void DACOM_API CBoneRuntime::SetInstanceFlags(long /*Inst*/, unsigned long /*InstFlags*/)
{
}

// Retail: 0x065f17a0
unsigned long DACOM_API CBoneRuntime::GetInstanceFlags(long /*Inst*/) const
{
    return 0;
}

// True for the first change since the last skinning, but not for bones with
// BONE_FLAG_TRACK_SETTERS.
// Retail: 0x065f17b0
bool DACOM_API CBoneRuntime::JointChanged(long /*Inst*/)
{
    unsigned char flags = this->Flags;
    if ((flags & BONE_FLAG_POSE_CHANGED) != 0)
        return false;
    flags = (unsigned char)(flags | BONE_FLAG_POSE_CHANGED);
    this->Flags = flags;
    return ((~flags) & BONE_FLAG_TRACK_SETTERS) != 0;
}

// Retail: 0x065f17d0
void FLODHolder::AddRef()
{
    m_RefCount += 1;
}

// Retail: 0x065f17e0
int FLODHolder::Release()
{
    m_RefCount -= 1;
    const int remaining = m_RefCount;
    if (remaining <= 0)
    {
        DestroyBody();
        delete this;
    }
    return remaining;
}
