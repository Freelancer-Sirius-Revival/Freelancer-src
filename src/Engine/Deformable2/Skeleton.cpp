// The skeleton of a character part, the bone runtime that binds each skeleton bone to an
// EngBase bone instance, and the LOD holder that shares both between the meshes of a part.
//
// Retail: Deformable2.dll, Src\Deformable2\Deformable.cpp.

#include "Deformable2Internal.h"
#include "DeformMath.h"
#include "Decomp/BitCast.h"

#include <cstring>
#include <new>

// Set by AttachSkeleton while it creates the skeleton instance; CDeformable::CreateInstance
// calls it for every bone instance the engine creates.
bool (__cdecl* g_BoneLinkFn)(InstanceIndex, int, FLODHolder*) = nullptr;
FLODHolder* g_BoneLinkHolder = nullptr;

// Sets WorldMatrix from the local transform, the bone-to-root transform and the inverse root.
// Retail: 0x065f1030
void CBoneRuntime::ComposeWorldMatrix(const Transform* inverseRoot)
{
    Transform local;
    AcquireMathEngine()->MulTransform(
        local,
        LocalTransform,
        Source->BoneToRoot);
    Transform localCopy = local;
    Transform world;
    AcquireMathEngine()->MulTransform(world,
                                      *inverseRoot,
                                      localCopy);
    WorldMatrix = world;
}

// Releases the engine handle of each loaded bone, then the skeleton's own handle,
// unconditionally: a skeleton whose Load failed still passes its invalid handle here.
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

// Read bone transforms in file order. Temporarily use the part's file system as the engine
// search path when creating the skeleton archetype.
// Retail: 0x065f1100
bool Skeleton::Load(const char* name, IFileSystem* fs)
{
    WIN32_FIND_DATAA findData;
    const int finder = fs->FindFirst("*.3db", &findData);
    if (finder != -1)
    {
        do
        {
            // A model with more .3db parts than MAX_BONE_COUNT (modded data) keeps the first
            // MAX_BONE_COUNT of them as bones.
            if (BoneCount >= MAX_BONE_COUNT)
                break;
            FileSystemDesc childDesc;
            childDesc.Init(findData.cFileName, FILE_SYSTEM_NAME);
            childDesc.FindHandle = (unsigned long)finder;
            IFileSystem* child = nullptr;
            if (fs->CreateInstance(&childDesc,
                                   (void**)(&child)) >= 0)
            {
                const int skeletonNode = child->OpenNode("DFMSkeleton");
                BoneSlot* bone = &Bones[BoneCount];
                // The buffer is set to identity before the read.
                Transform buffer;
                TransformSetIdentity(buffer);
                FileSystemDesc boneDesc;
                boneDesc.Init("Bone to root", FILE_SYSTEM_NAME);
                bool read = false;
                const int handle = child->OpenByDesc(&boneDesc);
                if (handle != -1)
                {
                    unsigned long got = 0;
                    if (child->Read((unsigned long)handle, &buffer, sizeof(buffer), &got, 0) != 0 &&
                        got == sizeof(buffer))
                    {
                        BitCopy(bone->BoneToRoot, buffer);   // file data, copied bit for bit
                        read = true;
                    }
                    child->CloseFile((unsigned long)handle);
                }
                const Genresult result = read ? 0 : (Genresult)0x80004005;
                // The ".." goes to the parent file system, not to the child.
                if (skeletonNode != 0)
                    fs->OpenNode(PARENT_NODE);
                if (result >= 0)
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
        } while (fs->FindNext((unsigned long)finder, &findData) != 0);
        fs->FindClose((unsigned long)finder);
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

// Helpers local to this file.
namespace
{
    // Forwards to FLODHolder::LinkBoneByArchetype on the given holder.
    // Retail: 0x065f1450
    bool __cdecl LinkBoneCallback(InstanceIndex boneInst, int archetype, FLODHolder* holder)
    {
        return holder->LinkBoneByArchetype(boneInst, archetype);
    }
} // namespace

// Retail: 0x065f1470
void FLODHolder::DestroyBody()
{
    if (m_BoneSlots != nullptr)
    {
        delete[] (unsigned char*)m_BoneSlots;
        m_BoneSlots = nullptr;
    }
    if (m_Skeleton != nullptr)
    {
        m_Skeleton->Release();
        m_Skeleton = nullptr;
    }
}

// Binds a bone slot to its engine bone instance; bit 0 of Flags is set for the root slot only.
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

// Binds the next slot from m_BindCursor on whose bone archetype is archetype.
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

// The per-slot body of the AttachSkeleton construct loop.
CBoneRuntime::CBoneRuntime()
{
    Instance = INVALID_INSTANCE_INDEX;
    Source = nullptr;
    Flags = 0;
    std::memset(FlagPadding, 0, sizeof(FlagPadding));
    TransformSetIdentity(WorldMatrix);
    // The local transform starts at zero.
    LocalTransform = Transform();
}

// Helpers local to this file.
namespace
{
    // The AttachSkeleton construct loop body for one slot. No test of the slot.
    void InitBoneRuntimeSlot(CBoneRuntime* slot)
    {
        new (slot) CBoneRuntime();
    }

    void RegisterBoneLinkCallback(bool (__cdecl* fn)(InstanceIndex, int, FLODHolder*), FLODHolder* holder)
    {
        g_BoneLinkFn = fn;
        g_BoneLinkHolder = holder;
    }
} // namespace

// Bind bones through the engine callback during root creation, then create any missing
// instances separately. Even a failed root creation returns success.
// Retail: 0x065f1550
unsigned char FLODHolder::AttachSkeleton(Skeleton* skel)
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
    const int count = skel->BoneCount;
    CBoneRuntime* slots =
        reinterpret_cast<CBoneRuntime*>(new unsigned char[(size_t)count * sizeof(CBoneRuntime)]);
    int index = 0;
    while (index < count)
    {
        InitBoneRuntimeSlot(&slots[index]);
        index += 1;
    }
    m_BoneSlots = slots;
    RegisterBoneLinkCallback(&LinkBoneCallback, this);
    InstanceIndex rootInst = g_Engine->CreateInstance(skel->EngineHandle, nullptr);
    RegisterBoneLinkCallback(nullptr, nullptr);
    if (rootInst == INVALID_INSTANCE_INDEX)
        return 1;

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
    return 1;
}

// Stores the engine instance.
// Retail: 0x065f1690
void DACOM_API CBoneRuntime::InitializeInstance(long inst)
{
    Instance = inst;
}

// --- CBoneRuntime : IEngineInstance ---
// Every callback takes the engine instance as its first argument; only InitializeInstance
// uses it. None of them tests `this` or a pointer argument.

// Does nothing.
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
    Vector* const dest = &LocalTransform.translation;
    *dest = pos;
    if ((Flags & BONE_FLAG_TRACK_SETTERS) != 0)
        Flags = (unsigned char)(Flags | BONE_FLAG_POSE_CHANGED);
}

// Retail: 0x065f16e0
Vector const& DACOM_API CBoneRuntime::GetPosition(long /*Inst*/) const
{
    return LocalTransform.translation;
}

// The copy is unconditional; bit 0 of Flags, read before it, only decides whether
// BONE_FLAG_POSE_CHANGED is set after it.
// Retail: 0x065f16f0
void DACOM_API CBoneRuntime::SetOrientation(long /*Inst*/, Matrix const& orient)
{
    const unsigned char flags = this->Flags;
    LocalTransform.rotation = orient;
    if ((flags & BONE_FLAG_TRACK_SETTERS) != 0)
        this->Flags = (unsigned char)(flags | BONE_FLAG_POSE_CHANGED);
}

// Retail: 0x065f1720
Matrix const& DACOM_API CBoneRuntime::GetOrientation(long /*Inst*/) const
{
    return LocalTransform.rotation;
}

// The same body as GetOrientation.
// Retail: 0x065f1720
Transform const& DACOM_API CBoneRuntime::GetTransform(long /*Inst*/) const
{
    return LocalTransform;
}

// As SetOrientation, with rotation and position.
// Retail: 0x065f1730
void DACOM_API CBoneRuntime::SetTransform(long /*Inst*/, Transform const& xform)
{
    const unsigned char flags = this->Flags;
    LocalTransform = xform;
    if ((flags & BONE_FLAG_TRACK_SETTERS) != 0)
        this->Flags = (unsigned char)(flags | BONE_FLAG_POSE_CHANGED);
}

// Clears the radius and the center. The instance is not read.
// Retail: 0x065f1760
void DACOM_API CBoneRuntime::GetCenteredRadius(long /*Inst*/, float* outRadius,
                                                 Vector* outCenter) const
{
    *(unsigned long*)outRadius = 0;
    ((unsigned long*)outCenter)[0] = 0;
    ((unsigned long*)outCenter)[1] = 0;
    ((unsigned long*)outCenter)[2] = 0;
}

// Retail: 0x065f1780
void DACOM_API CBoneRuntime::SetCenteredRadius(long /*Inst*/, float /*Radius*/,
                                                 Vector const& /*Center*/)
{
}

// Does nothing.
// Retail: 0x065f1790
void DACOM_API CBoneRuntime::SetInstanceFlags(long /*Inst*/, unsigned long /*InstFlags*/)
{
}

// Retail: 0x065f17a0
unsigned long DACOM_API CBoneRuntime::GetInstanceFlags(long /*Inst*/) const
{
    return 0;
}

// Report only the first change since skinning, excluding bones tracked by their setters.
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
