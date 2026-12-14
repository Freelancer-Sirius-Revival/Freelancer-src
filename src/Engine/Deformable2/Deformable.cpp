// The Deformable component: DllMain and factory registration, the IDeformable / IEngineComponent
// entry points, and the skeleton, bone runtime and LOD holder that bind a skeleton to EngBase
// bone instances.
//
// Retail: Deformable2.dll, Src\Deformable2\Deformable.cpp.

#include "Deformable2Internal.h"
#include "EyeMaterial.h"
#include "Render/ICamera.h"
#include "Decomp/MsvcrtCompat.h"
#include "Decomp/BitCast.h"

#include <cstddef>
#include <cstdarg>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <new>
#include <vector>

// Helpers local to this file.
namespace
{
    void ReleaseRenderCaches();


    void LogDeformError(int line, const char* message)
    {
        if (g_Fdump != nullptr)
        {
            // The source file name the Initialize error messages report.
            g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s",
                  "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Deformable2\\Deformable.cpp",
                  line, message);
        }
    }

    void ReleaseInterface(IDAComponent*& pointer)
    {
        if (pointer == nullptr)
            return;
        pointer->Release();
        pointer = nullptr;
    }

    template <typename T>
    void ReleaseInterface(T*& pointer)
    {
        IDAComponent* component = pointer;
        ReleaseInterface(component);
        pointer = nullptr;
    }

} // namespace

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

// EngBase's IEngine, acquired by QI.
IEngine* g_Engine = nullptr;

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

// Variables local to this file.
namespace
{
    // Set by RegisterBoneLinkCallback while AttachSkeleton creates the skeleton instance.
    bool (__cdecl* s_BoneLinkFn)(InstanceIndex, int, FLODHolder*) = nullptr;
} // namespace

// Read bone transforms in file order. Temporarily use the part's file system as the engine
// search path when creating the skeleton archetype.
// Retail: 0x065f1100
bool Skeleton::Load(const char* name, IFileSystem* fs)
{
    WIN32_FIND_DATAA findData;
    const int finder = FsFindFirst(fs, "*.3db", &findData);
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
                // As in the original, the ".." goes to the parent file system, not to the child.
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
        } while (FsFindNext(fs, finder, &findData) != 0);
        FsFindClose(fs, finder);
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
    // The original leaves the local transform as allocated; here it starts at zero.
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

    FLODHolder* s_BoneLinkHolder = nullptr;

    void RegisterBoneLinkCallback(bool (__cdecl* fn)(InstanceIndex, int, FLODHolder*), FLODHolder* holder)
    {
        s_BoneLinkFn = fn;
        s_BoneLinkHolder = holder;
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

// Does nothing. The original shares this empty body with DestroyInstance and with
// CDeformable::DestroyArchetype, DestroyInstance and Notify.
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

// Does nothing. The original shares this empty body with CDeformable::DuplicateArchetype and
// UpdateInstance.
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

// Variables local to this file.
namespace
{
    // Module interface cache, written by the CDeformable constructor, ApplyCreateInstanceInit
    // and Initialize.
    IDAComponent* s_System = nullptr;
} // namespace
IMaterialLibrary* g_MaterialLibrary = nullptr;
IRenderPipeline* g_Pipeline = nullptr;
// EngBase's IAnimation2, acquired by QI (IID_IAnimation2).
IAnimation2* g_Animation = nullptr;
// EngBase's IChannel, a facet of the IAnimation2 object.
IChannel* g_Channel = nullptr;
IRenderer2* g_Renderer = nullptr;

// Helpers local to this file.
namespace
{
    // Stores 0 without Release.
    void ZeroModuleInterfaceCaches()
    {
        s_System = nullptr;
        g_MaterialLibrary = nullptr;
        g_Pipeline = nullptr;
        g_Engine = nullptr;
        g_Animation = nullptr;
        g_Channel = nullptr;
        g_Renderer = nullptr;
    }
} // namespace


// Retail: 0x065f1810
CDeformable::CDeformable()
{
    ZeroModuleInterfaceCaches();
}

// Retail: 0x065f2510
unsigned long DACOM_API CDeformableObject::AddRef()
{
    return m_Controlling->AddRef();
}

// Retail: 0x065f2520
unsigned long DACOM_API CDeformableObject::Release()
{
    return m_Controlling->Release();
}

// Retail: 0x065f1e50
Genresult DACOM_API CDeformable::Create(void** outInstance, DeformPartTable* parts, void* forwardSink, void* defaultScript,
                                        void* /*Arg5*/)
{
    // An empty parts table is rejected before an instance is built.
    if (parts->Count <= 0)
        return GR_INVALID_PARMS;

    // The instance is the channel sink EngBase calls back during playback;
    // CDeformInstance::ConstructBody does the rest of the construction.
    CDeformInstance* instance = new CDeformInstance;
    instance->ConstructBody();
    if (instance->ConnectParts(parts, forwardSink, defaultScript))
    {
        *outInstance = instance;
        return GR_OK;
    }
    instance->Teardown();
    delete instance;
    *outInstance = nullptr;
    return GR_GENERIC;
}

// Forwards to Create.
// Retail: 0x065f1860
Genresult DACOM_API CDeformable::CreateAlias(void** outInstance, DeformPartTable* parts, void* forwardSink,
                                                   void* defaultScript, void* arg5)
{
    return Create(outInstance, parts, forwardSink, defaultScript, arg5);
}

Genresult DACOM_API CDeformable::CreateUnused(void* /*A*/, void* /*B*/, void* /*C*/, void* /*D*/,
                                              void* /*E*/, void* /*F*/, void* /*G*/)
{
    return GR_GENERIC;
}

// The unused methods answer GR_GENERIC. The original shares one body among the unused methods
// with the same argument count.
// Retail: 0x065f1880
Genresult DACOM_API CDeformable::Unused21(void* /*A*/, void* /*B*/)
{
    return GR_GENERIC;
}

// Retail: 0x065f1880
Genresult DACOM_API CDeformable::Unused22(void* /*A*/, void* /*B*/)
{
    return GR_GENERIC;
}

// Retail: 0x065f1880
Genresult DACOM_API CDeformable::Unused23(void* /*A*/, void* /*B*/)
{
    return GR_GENERIC;
}

// Retail: 0x065f1880
Genresult DACOM_API CDeformable::Unused28(void* /*A*/, void* /*B*/)
{
    return GR_GENERIC;
}

// Retail: 0x065f1880
Genresult DACOM_API CDeformable::Unused30(void* /*A*/, void* /*B*/)
{
    return GR_GENERIC;
}

// Retail: 0x065f1880
Genresult DACOM_API CDeformable::Unused31(void* /*A*/, void* /*B*/)
{
    return GR_GENERIC;
}

// Retail: 0x065f1880
Genresult DACOM_API CDeformable::Unused32(void* /*A*/, void* /*B*/)
{
    return GR_GENERIC;
}

// Retail: 0x065f1890
Genresult DACOM_API CDeformable::Unused13(void* /*A*/)
{
    return GR_GENERIC;
}

// Retail: 0x065f1890
Genresult DACOM_API CDeformable::Unused14(void* /*A*/)
{
    return GR_GENERIC;
}

// Retail: 0x065f18a0
Genresult DACOM_API CDeformable::Unused17(void* /*A*/, void* /*B*/, void* /*C*/, void* /*D*/)
{
    return GR_GENERIC;
}

// Retail: 0x065f18a0
Genresult DACOM_API CDeformable::Unused25(void* /*A*/, void* /*B*/, void* /*C*/, void* /*D*/)
{
    return GR_GENERIC;
}

// Retail: 0x065f18a0
Genresult DACOM_API CDeformable::Unused34(void* /*A*/, void* /*B*/, void* /*C*/, void* /*D*/)
{
    return GR_GENERIC;
}

Genresult DACOM_API CDeformable::Unused29(void* /*A*/, void* /*B*/, void* /*C*/, void* /*D*/,
                                          void* /*E*/, void* /*F*/, void* /*G*/, void* /*H*/,
                                          void* /*I*/)
{
    return GR_GENERIC;
}

// Retail: 0x065f18c0
Genresult DACOM_API CDeformable::Unused33(void* /*A*/, void* /*B*/, void* /*C*/)
{
    return GR_GENERIC;
}

// Helpers local to this file.
namespace
{
    // Anim/Engine/Channel/Renderer are non-owning after QI+Release.
    void ReleaseComponentCaches()
    {
        ReleaseRenderCaches();
        ReleaseInterface(s_System);
    }
} // namespace

// Called by the factory's failure path and the inner Release, always right before delete.
// Retail: 0x065f18d0
CDeformable::~CDeformable()
{
    ReleaseComponentCaches();
}

// Helpers local to this file.
namespace
{
    const char* const RATE_CHARSET = "0123456789truefalsynoxTRUEFALSYNOX+-";

    // DeformRate accepts decimal, hexadecimal and boolean values.
    unsigned long ParseDeformRateValue(char* text)
    {
        const size_t span = strspn(text, RATE_CHARSET);
        if (span != 0)
            text[span] = '\0';

        if (_stricmp(text, "true") == 0) // DACOM's stricmp is _stricmp (DacomStricmp)
            return 1;
        if (_stricmp(text, "yes") == 0)
            return 1;
        if (_stricmp(text, "false") == 0)
            return 0;
        if (_stricmp(text, "no") == 0)
            return 0;

        if (strchr(text, 'x') != nullptr || strchr(text, 'X') != nullptr)
            return strtoul(text, nullptr, 16);

        strspn(text, "0123456789+-");
        return (unsigned long)(MsvcrtAtoi(text));
    }

    // Reused parser buffer; a failed read leaves its contents unchanged.
    char s_DeformRateValue[0x400];
} // namespace
float g_DeformRate = 0.0f;

// Helpers local to this file.
namespace
{
    // Widen the unsigned rate before dividing, then round the result to float.
    void ApplyParsedRate(unsigned long rate)
    {
        if (rate == 0)
            g_DeformRate = 0.0f;
        else
            g_DeformRate = (float)(1.0 / (double)rate);
    }
} // namespace

// Retain the system container, read the skin update interval and cache a borrowed engine.
// Retail: 0x065f1900
Genresult CDeformableObject::ApplyCreateInstanceInit(EngineComponentDesc* desc)
{
    s_System = desc->SystemContainer;
    if (s_System == nullptr)
        return GR_GENERIC;

    s_System->AddRef();
    ICOManager* dacom = DACOM_Acquire();
    IProfileParser* first = nullptr;
    if (dacom->QueryInterface(IID_IProfileParser, (void**)(&first)) >= 0)
    {
        IProfileParser* parser = nullptr;
        if (first != nullptr)
        {
            parser = first;
            parser->AddRef();
        }
        unsigned long rate = 0;
        bool parse = true;
        if (parser == nullptr &&
            dacom->QueryInterface(IID_IProfileParser, (void**)(&parser)) != 0)
        {
            // The original takes the failed query's out pointer as the rate here; here the rate
            // stays 0 (no rate).
            parse = false;
        }
        if (parse)
        {
            void* const section = parser->OpenSection(DEFORMABLE_SECTION, IProfileParser::OPEN_SECTION_FLAGS);
            if (section != nullptr)
            {
                if (parser->GetString(section, DEFORM_RATE_KEY, s_DeformRateValue, 0x400) != 0)
                    rate = ParseDeformRateValue(s_DeformRateValue);
                parser->CloseSection(section);
            }
        }
        if (parser != nullptr)
        {
            parser->Release();
            parser = nullptr;
        }
        ApplyParsedRate(rate);
    }

    if (QueryInterface(IID_IEngine, (void**)(&g_Engine)) < 0)
    {
        LogDeformError(0xB5, "Deform: Initialize: Unable to acquire IID_IEngine, unable to continue.");
        ReleaseInterface(s_System);
        if (first != nullptr)
            first->Release();
        return GR_GENERIC;
    }
    g_Engine->Release();
    if (first != nullptr)
        first->Release();
    return GR_OK;
}

// Helpers local to this file.
namespace
{
    // One query of Initialize, straight into the module cache (no pre-clear, no test of source
    // or of the out pointer). A failure logs an error at line and releases the render caches.
    bool QueryRequired(IDAComponent* source, const char* iid, void** out, int line,
                       const char* error)
    {
        if (source->QueryInterface(iid, out) >= 0)
            return true;
        LogDeformError(line, error);
        ReleaseRenderCaches();
        return false;
    }
} // namespace

IRPVertexBuffer* g_VertexBuffer = nullptr;
IRPIndexBuffer* g_IndexBuffer = nullptr;

// --- IEngineComponent ---

// Retain the render resources and borrow the animation, channel and renderer interfaces.
// Retail: 0x065f1bf0
int DACOM_API CDeformable::Initialize()
{
    ReleaseRenderCaches();

    if (!QueryRequired(s_System, IID_IRenderPipeline8B, (void**)(&g_Pipeline), 0xCC,
                       "Deform: Initialize: Unable to acquire IID_IRenderPipeline, unable to continue."))
        return GR_GENERIC;
    if (!QueryRequired(s_System, IID_IMaterialLibrary, (void**)(&g_MaterialLibrary),
                       0xD2,
                       "Deform: Initialize: Unable to acquire IID_IMaterialLibrary, unable to continue."))
        return GR_GENERIC;
    if (!QueryRequired(s_System, IID_IRPVertexBuffer, (void**)(&g_VertexBuffer),
                       0xD8,
                       "Deform: Initialize: Unable to acquire IID_IVertexBufferManager, unable to continue."))
        return GR_GENERIC;
    if (!QueryRequired(s_System, IID_IRPIndexBuffer, (void**)(&g_IndexBuffer), 0xDE,
                       "Deform: Initialize: Unable to acquire IID_IIndexBufferManager, unable to continue."))
        return GR_GENERIC;

    if (!QueryRequired(g_Engine, IID_IAnimation2, (void**)(&g_Animation), 0xE6,
                       "Deform: Initialize: Unable to acquire IID_IAnimation2, unable to continue"))
        return GR_GENERIC;
    g_Animation->Release();
    if (!QueryRequired(g_Engine, IID_IChannel, (void**)(&g_Channel), 0xED,
                       "Deform: Initialize: Unable to acquire IID_IChannel, unable to continue"))
        return GR_GENERIC;
    g_Channel->Release();
    if (!QueryRequired(g_Engine, IID_IRenderer, (void**)(&g_Renderer), 0xF4,
                       "Deform: Initialize: Unable to acquire IID_IRenderer, unable to continue"))
        return GR_GENERIC;
    g_Renderer->Release();

    BindEyeMaterials(g_MaterialLibrary);
    return GR_OK;
}

// Calls the registered bone link callback with its holder as the third argument.
// Retail: 0x065f1dc0
int DACOM_API CDeformable::CreateInstance(InstanceIndex instance, ArchetypeIndex archetype)
{
    if (s_BoneLinkFn == nullptr)
        return GR_OK;
    return s_BoneLinkFn(instance, archetype, s_BoneLinkHolder);
}

// Helpers local to this file.
namespace
{
    // Only these four, in retail order.
    // Retail: 0x065f1df0
    void ReleaseRenderCaches()
    {
        ReleaseInterface(g_Pipeline);
        ReleaseInterface(g_MaterialLibrary);
        ReleaseInterface(g_IndexBuffer);
        ReleaseInterface(g_VertexBuffer);
    }
} // namespace

// Retail: 0x065f1ed0
Genresult DACOM_API CDeformable::Destroy(void* inInstance)
{
    CDeformInstance* instance = static_cast<CDeformInstance*>(inInstance);
    // As in the original, Teardown runs a second time, where the original's destructor runs it
    // (a no-op on the emptied instance).
    if (instance == nullptr)
        return GR_GENERIC;
    instance->Teardown();
    instance->Teardown();
    delete instance;
    return GR_OK;
}

// Play on the first part's root, falling back to the instance's default script context.
Genresult DACOM_API CDeformable::Play(void* instance, int* out, void* name, void* extra,
                                               void* argC, void* argD, void* argE, void* argF,
                                               void* argG, void* argH, void* script)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    if (deformInstance == nullptr)
        return GR_GENERIC;
    const int handle =
        deformInstance->PlayAnim(name, extra, argC, argD, argE, argF, argG, argH, script);
    *out = handle;
    if (handle == -1)
        return GR_GENERIC;
    return GR_OK;
}

// Adjust the playback overlay to hold the selected joint in place.
Genresult DACOM_API CDeformable::PlayAlt(void* instance, int* out, void* name, void* extra,
                                                void* argC, void* argD, void* argE, void* argF,
                                                void* argG, void* argH, InstanceIndex joint)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    if (deformInstance == nullptr)
        return GR_GENERIC;
    const int handle =
        deformInstance->PlayAnimChain(name, extra, argC, argD, argE, argF, argG, argH, joint);
    *out = handle;
    if (handle == -1)
        return GR_GENERIC;
    return GR_OK;
}

// Clear both playback and aim entries while keeping the character's parts.
Genresult DACOM_API CDeformable::DestroyAll(void* instance)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    if (deformInstance == nullptr)
        return GR_GENERIC;
    deformInstance->DestroyAllList();
    return GR_OK;
}

Genresult DACOM_API CDeformable::DestroyHandle(void* instance, int handle)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    if (deformInstance == nullptr)
        return GR_GENERIC;
    deformInstance->DestroyListByHandle(handle);
    return GR_OK;
}

// Return the list node as the handle for StopAim.
// Retail: 0x065f1fe0
Genresult DACOM_API CDeformable::StartAim(void* instance, void** out, const DeformAimDesc* aimDesc,
                                                 float blendDuration)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    // Only the instance is tested.
    if (deformInstance == nullptr)
        return GR_GENERIC;

    IkListNode* node = deformInstance->AllocAimEvent(aimDesc, blendDuration);
    *out = node;
    if (node == INVALID_AIM_NODE)
        return GR_GENERIC;
    return GR_OK;
}

// Mark the aim stopped. The list retains the event until its channel leaves the mixer.
// Retail: 0x065f2010
Genresult DACOM_API CDeformable::StopAim(void* instance, void* node)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    IkListNode* aimNode = static_cast<IkListNode*>(node);
    // Both null tests are as in the original.
    if (deformInstance == nullptr || aimNode == nullptr)
        return GR_GENERIC;
    deformInstance->StopAimNode(aimNode);
    return GR_OK;
}

// Select each part's mesh and advance the shared skin timer. A mesh change brings the
// next skin update forward for every part.
// Retail: 0x065f2040
Genresult DACOM_API CDeformable::SetLOD(void* instance, float dt, int* lodIDs)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    if (deformInstance == nullptr)
        return GR_GENERIC;
    unsigned char changed = 0;
    int index = 0;
    while (index < deformInstance->PartCount)
    {
        changed = (unsigned char)(
            changed | deformInstance->PartArray[index].SelectLOD(lodIDs[index]));
        index += 1;
    }
    if (changed != 0)
        deformInstance->TimeUntilSkin = -1.0f;
    const double remaining = (double)deformInstance->TimeUntilSkin - (double)dt;
    deformInstance->TimeUntilSkin = (float)remaining;
    if (!(remaining < 0.0) && remaining != 0.0)
        return GR_OK;
    deformInstance->TimeUntilSkin = g_DeformRate;
    int part = 0;
    while (part < deformInstance->PartCount)
    {
        deformInstance->PartArray[part].MarkSkinDirty();
        part += 1;
    }
    return GR_OK;
}

// Retail: 0x065f2070
Genresult DACOM_API CDeformable::Draw(void* instance, void* camera, void* unusedB,
                                              void* renderArg, int* outLOD, unsigned int flags)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    // A null instance still stores 0 to *outLOD (no test).
    if (deformInstance == nullptr)
    {
        *outLOD = 0;
        return GR_GENERIC;
    }
    deformInstance->DrawParts(unusedB, static_cast<ICamera*>(camera), outLOD, renderArg, flags);
    return GR_OK;
}

// Retail: 0x065f20b0
Genresult DACOM_API CDeformable::GetFirstBone(void* instance, int* out)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    // out is never tested.
    if (deformInstance == nullptr)
    {
        *out = -1;
        return GR_GENERIC;
    }
    if (deformInstance->PartArray == nullptr)
    {
        *out = -1;
        return GR_OK;
    }
    *out = (int)(
        (ptrdiff_t)(deformInstance->PartArray[0].LOD->GetBoneSlots()[0].Instance));
    return GR_OK;
}

// Use the supplied X and Z for every animation. The last animation's height sets the root Y.
// Retail: 0x065f20f0
Genresult DACOM_API CDeformable::SetPosePos(void* instance, const Vector* pos)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    if (deformInstance == nullptr)
        return GR_GENERIC;
    deformInstance->SweepExpiredList();
    Vector vec = *pos;
    unsigned char foundAnimation = 0;
    IkListNode* node = deformInstance->ListHead;
    while (node != nullptr)
    {
        if (node->Kind == IK_NODE_ANIMATION)
        {
            const unsigned long handle =
                (unsigned long)((ptrdiff_t)node->Event);
            float rootHeight;
            Vector sampledPos;
            Vector mappedPos;
            sampledPos = {0.0f, 0.0f, 0.0f};
            mappedPos = {0.0f, 0.0f, 0.0f};
            double sum = 0.0;
            if (g_Animation->GetPlaybackRootHeight(handle, &rootHeight) != 0)
            {
                g_Animation->TouchMapped(handle, &mappedPos, &sampledPos);
                sum = (double)rootHeight + (double)sampledPos.y;
            }
            else
                sum = (double)deformInstance->RootHeightOffset + 0.0;
            const float y = (float)(sum + (double)deformInstance->BaseHeight);
            vec.y = y;
            Vector overlayPos;
            overlayPos.x = pos->x;
            overlayPos.y = y;
            overlayPos.z = pos->z;
            g_Animation->SetOverlayPos(handle, &overlayPos);
            foundAnimation = 1;
        }
        node = node->Next;
    }
    if (foundAnimation == 0)
        vec.y = deformInstance->RootHeightOffset + deformInstance->BaseHeight;
    g_Engine->SetInstancePosition(FirstBoneInstance(deformInstance),
                                  &vec);
    return GR_OK;
}

// Update the animation overlays before setting the root orientation.
// Retail: 0x065f2110
Genresult DACOM_API CDeformable::SetPoseOri(void* instance, const Matrix* ori)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    if (deformInstance == nullptr)
        return GR_GENERIC;
    IkListNode* node = deformInstance->ListHead;
    while (node != nullptr)
    {
        if (node->Kind == IK_NODE_ANIMATION)
            g_Animation->SetOverlayExtra(
                (unsigned long)((ptrdiff_t)node->Event),
                ori);
        node = node->Next;
    }
    g_Engine->SetInstanceOrientation(FirstBoneInstance(deformInstance), ori);
    return GR_OK;
}

// Retail: 0x065f2130
Genresult DACOM_API CDeformable::GetOffset(void* instance, float* out)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    // out is not tested.
    if (deformInstance == nullptr)
        return GR_GENERIC;
    *out = deformInstance->BaseHeight;
    return GR_OK;
}

// Adjust each animation overlay by the difference between the requested and current root Y.
// Retail: 0x065f2150
Genresult DACOM_API CDeformable::SetHeight(void* instance, float height)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    if (deformInstance == nullptr)
        return GR_GENERIC;
    deformInstance->BaseHeight = height;
    deformInstance->SweepExpiredList();
    IkListNode* node = deformInstance->ListHead;
    while (node != nullptr)
    {
        if (node->Kind == IK_NODE_ANIMATION)
        {
            const unsigned long handle =
                (unsigned long)((ptrdiff_t)node->Event);
            float rootHeight = 0.0f;
            float base = 0.0f;
            float sampledY = 0.0f;
            float currentY = 0.0f;
            if (g_Animation->GetPlaybackRootHeight(handle, &rootHeight) != 0)
            {
                Vector mappedPos;
                Vector sampledPos;
                mappedPos = {0.0f, 0.0f, 0.0f};
                sampledPos = {0.0f, 0.0f, 0.0f};
                g_Animation->TouchMapped(handle, &mappedPos, &sampledPos);
                base = rootHeight;
                sampledY = sampledPos.y;
                currentY = mappedPos.y;
            }
            else
            {
                base = deformInstance->RootHeightOffset;
                sampledY = 0.0f;
                currentY = deformInstance->PartArray[0].LOD->GetBoneSlots()[0].LocalTransform.translation.y;
            }
            const double delta = (((double)base + (double)sampledY) +
                                  (double)deformInstance->BaseHeight) -
                                 (double)currentY;
            if (std::fabs(delta) > FLT_EPSILON)
            {
                Vector vec = {0.0f, (float)delta, 0.0f};
                g_Animation->AddOverlayPos(handle, &vec);
            }
        }
        node = node->Next;
    }
    return GR_OK;
}

// Prune expired animation and aim entries before reporting the count.
// Retail: 0x065f2170
Genresult DACOM_API CDeformable::GetListCount(void* instance, int* out)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    // out is never tested.
    if (deformInstance == nullptr)
    {
        *out = 0;
        return GR_GENERIC;
    }
    deformInstance->SweepExpiredList();
    *out = deformInstance->ListCount;
    return GR_OK;
}

// Copy both animation handles and aim event pointers in list order without pruning.
// Retail: 0x065f21a0
Genresult DACOM_API CDeformable::CopyList(void* instance, int* out)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    // Both null tests are as in the original.
    if (deformInstance == nullptr || out == nullptr)
        return GR_GENERIC;
    IkListNode* node = deformInstance->ListHead;
    int* cursor = out;
    while (node != nullptr)
    {
        *cursor = (int)((ptrdiff_t)node->Event);
        cursor += 1;
        node = node->Next;
    }
    return GR_OK;
}

Genresult DACOM_API CDeformable::WalkHardpoints(void* instance, void* userFn, void* userData)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    if (deformInstance == nullptr)
        return GR_GENERIC;
    deformInstance->WalkHardpoints(reinterpret_cast<HardpointUserFn>(userFn), userData);
    return GR_OK;
}

// Report the lowest LOD index and sum geometry, binding and skinning counts across parts.
// Retail: 0x065f21f0
Genresult DACOM_API CDeformable::GetMeshStats(void* instance, unsigned int* out)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    // Both null tests are as in the original.
    if (deformInstance == nullptr || out == nullptr)
        return GR_GENERIC;
    if (deformInstance->PartCount <= 0)
        return GR_GENERIC;
    out[0] = (unsigned int)deformInstance->PartCount;
    out[1] = 0xFFFFFFFF;
    out[2] = 0;
    out[3] = 0;
    out[4] = 0;
    out[5] = 0;
    out[6] = 0;
    out[7] = 0;
    out[8] = 0;
    int index = 0;
    while (index < deformInstance->PartCount)
    {
        DeformPart* part = &deformInstance->PartArray[index];
        const unsigned int lod = (unsigned int)part->LODIndex;
        if (lod < out[1])
            out[1] = lod;
        out[6] += (unsigned int)part->LOD->GetBindCursor();
        CDeformMesh* mesh = part->Current;
        if (mesh != nullptr)
        {
            out[2] += (unsigned int)(mesh->GetVertexCapacity());
            out[3] += (unsigned int)(mesh->GetIndexCount());
            // Every mesh is read as a CMeshArchetype; as in the original, for a CVmeshWrapper
            // these reads go past its end.
            const CMeshArchetype* archetype = static_cast<const CMeshArchetype*>(mesh);
            out[4] += (unsigned int)archetype->m_VertexCount;
            out[5] += archetype->m_SkinnedVertexCount;
            out[7] += archetype->m_SkinnedBoneCount;
            out[8] += (unsigned int)archetype->m_EyeUVTransformCount;
        }
        index += 1;
    }
    return GR_OK;
}

// Keep the first part's center and extend its radius to enclose every part.
Genresult DACOM_API CDeformable::GetBoundSphere(void* instance, float* outRadius,
                                                      Vector* outCenter)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    if (deformInstance == nullptr || deformInstance->PartCount <= 0)
        return GR_GENERIC;

    float bestRadius = 0.0f;
    Vector firstCenter = {0.0f, 0.0f, 0.0f};
    deformInstance->PartArray[0].BoundSphere(&bestRadius, &firstCenter);

    int index = 0;
    while (index < deformInstance->PartCount)
    {
        float radius = 0.0f;
        Vector center = {0.0f, 0.0f, 0.0f};
        deformInstance->PartArray[index].BoundSphere(&radius, &center);
        const double dx = (double)center.x - (double)firstCenter.x;
        const double dy = (double)center.y - (double)firstCenter.y;
        const double dz = (double)center.z - (double)firstCenter.z;
        const double reach = std::sqrt(dz * dz + dy * dy + dx * dx) + (double)radius;
        radius = (float)reach;
        if (reach > (double)bestRadius)
            bestRadius = radius;
        index += 1;
    }
    if (!(bestRadius > 0.0f))
        return GR_GENERIC;
    *outCenter = firstCenter;
    *outRadius = bestRadius;
    return GR_OK;
}

// The factory of the Deformable component; its IDAComponent methods are CDacomComponentFactory's.
struct CDeformableComponentFactory : CDacomComponentFactory
{
    using CDacomComponentFactory::CDacomComponentFactory;
    Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** out) override;
};

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID /*Reserved*/)
{
    if (reason != DLL_PROCESS_ATTACH)
        return TRUE;

    DisableThreadLibraryCalls(instance);
    ICOManager* dacom = DACOM_Acquire();

    CDeformableComponentFactory* factory = new CDeformableComponentFactory(DEFORMABLE_COMPONENT_NAME);
    dacom->RegisterComponent(factory, DEFORMABLE_COMPONENT_NAME,
                             (void*)0x80000000);
    factory->Release();
    dacom->Release();
    return TRUE;
}

// Retail: 0x065f1db0
int DACOM_API CDeformable::CreateArchetype(ArchetypeIndex /*Arg1*/, IFileSystem* /*Arg2*/)
{
    return GR_OK;
}

// The empty IEngineComponent methods. The original shares their bodies with other empty methods
// of the module (CBoneRuntime::SetInstanceFlags, CreateInstance and DestroyInstance, and
// Unused33). It leaves the result of DestroyArchetype, DestroyInstance and Notify undefined;
// here they return 0.

// Retail: 0x065f1790
int DACOM_API CDeformable::DuplicateArchetype(ArchetypeIndex /*Arg1*/, ArchetypeIndex /*Arg2*/)
{
    return 0;
}

// Retail: 0x065f16a0
int DACOM_API CDeformable::DestroyArchetype(ArchetypeIndex /*Arg1*/)
{
    return 0;
}

// Retail: 0x065f18c0
int DACOM_API CDeformable::QueryArchetype(ArchetypeIndex /*Arg1*/, const char* /*Iid*/, void** /*Out*/)
{
    return GR_GENERIC;
}

// Retail: 0x065f16a0
int DACOM_API CDeformable::DestroyInstance(InstanceIndex /*Arg1*/)
{
    return 0;
}

// Retail: 0x065f1790
int DACOM_API CDeformable::UpdateInstance(InstanceIndex /*Arg1*/, void* /*Arg2*/)
{
    return 0;
}

// Retail: 0x065f18c0
int DACOM_API CDeformable::QueryInstance(InstanceIndex /*Arg1*/, const char* /*Iid*/, void** /*Out*/)
{
    return GR_GENERIC;
}

// Retail: 0x065f16a0
int DACOM_API CDeformable::Notify(void* /*Arg1*/)
{
    return 0;
}

// --- factory ---

// Retail: 0x065f22f0
Genresult DACOM_API CDeformableComponentFactory::CreateInstance(ComponentDesc* desc, void** out)
{
    // As in the original, a failed allocation is tested. No test of desc, out or either name.
    if (desc->Size != sizeof(EngineComponentDesc) || std::strcmp(desc->InterfaceName, Name) != 0)
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    EngineComponentDesc* extended = static_cast<EngineComponentDesc*>(desc);

    CDeformableObject* object =
        new (std::nothrow) CDeformableObject();
    if (object == nullptr)
    {
        *out = nullptr;
        return GR_OUT_OF_MEMORY;
    }

    // The CDeformable constructor has zeroed the module caches.
    object->m_Inner.Init(object);
    IDAComponent* const innerUnknown = &object->m_Inner;

    if (extended->Outer == nullptr)
        object->m_Controlling = innerUnknown;
    else
    {
        // innerOut is not tested here (only the failure path tests it).
        object->m_Controlling = extended->Outer;
        *extended->InnerOut = innerUnknown;
    }

    const Genresult initResult = object->ApplyCreateInstanceInit(extended);
    if (initResult != GR_OK)
    {
        if (extended->InnerOut != nullptr)
            *extended->InnerOut = nullptr;
        delete object;
        *out = nullptr;
        return initResult;
    }

    *out = object;
    return GR_OK;
}

// --- CDeformableInner, the inner IDAComponent ---

// Constants local to this file.
namespace
{
    // Interface offsets from the owner; none is indirect.
    const InterfaceEntry INNER_IID_TABLE[] = {
        {IID_DEFORMABLE_SHORT, 0},
        {IID_ENGINE_COMPONENT_SHORT, 4},
        {IID_IDeformable, 0},
        {IID_IEngineComponent, 4},
        {IID_IAggregateComponent, 4},
        {nullptr, 0},
    };
} // namespace

// Walks the interface table.
// Retail: 0x065f2400
Genresult DACOM_API CDeformableInner::QueryInterface(const char* iid, void** out)
{
    return QueryInterfaceTable(m_Owner, INNER_IID_TABLE, iid, out);
}

// Retail: 0x065fe060
unsigned long DACOM_API CDeformableInner::AddRef()
{
    m_RefCount += 1;
    return m_RefCount;
}

// The owner is destroyed through ~CDeformable and delete.
// Retail: 0x065f24c0
unsigned long DACOM_API CDeformableInner::Release()
{
    if (m_RefCount > 0)
        m_RefCount -= 1;
    if (m_RefCount != 0)
        return m_RefCount;
    m_RefCount = 1;
    CDeformableObject* object = m_Owner;
    delete object;
    return 0;
}

// --- IDeformable: QueryInterface, AddRef and Release delegate to the controlling unknown ---

// No tests.
// Retail: 0x065f2500
Genresult DACOM_API CDeformableObject::QueryInterface(const char* iid, void** out)
{
    IDAComponent* controlling = this->m_Controlling;
    return controlling->QueryInterface(iid, out);
}
