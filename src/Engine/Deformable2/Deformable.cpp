// The component "Deformable".
//
// Retail: Deformable2.dll, Src\Deformable2\Deformable.cpp.

#include "Deformable2Internal.h"
#include "EyeMaterial.h"
#include "Render/ICamera.h"
#include "DACOM/ProfileValue.h"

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
            g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s",
                  __FILE__,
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

IEngine* g_Engine = nullptr;
IMaterialLibrary* g_MaterialLibrary = nullptr;
IRenderPipeline* g_Pipeline = nullptr;
IRPVertexBuffer* g_VertexBuffer = nullptr;
IRPIndexBuffer* g_IndexBuffer = nullptr;
IAnimation2* g_Animation = nullptr;
IChannel* g_Channel = nullptr;
IRenderer2* g_Renderer = nullptr;

// Variables local to this file.
namespace
{
    // The system container, held from InitializeFromDescriptor to the component's destruction.
    IDAComponent* s_System = nullptr;
} // namespace

// Helpers local to this file.
namespace
{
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

// Retail: 0x065f1e50
Genresult DACOM_API CDeformable::Create(void** outInstance, DeformPartTable* parts, void* forwardSink, void* sinkContext,
                                        void* /*param5*/)
{
    if (parts->Count <= 0)
        return GR_INVALID_PARMS;

    CDeformInstance* instance = new CDeformInstance;
    if (instance->ConnectParts(parts, forwardSink, sinkContext))
    {
        *outInstance = instance;
        return GR_OK;
    }
    instance->Teardown();
    delete instance;
    *outInstance = nullptr;
    return GR_GENERIC;
}

// Retail: 0x065f1860
Genresult DACOM_API CDeformable::CreateAlias(void** outInstance, DeformPartTable* parts, void* forwardSink,
                                                   void* sinkContext, void* param5)
{
    return Create(outInstance, parts, forwardSink, sinkContext, param5);
}

// Helpers local to this file.
namespace
{
    void ReleaseComponentCaches()
    {
        ReleaseRenderCaches();
        ReleaseInterface(s_System);
    }
} // namespace

// Retail: 0x065f18d0
CDeformable::~CDeformable()
{
    ReleaseComponentCaches();
}

float g_DeformRate = 0.0f;

// Helpers local to this file.
namespace
{
    float DeformInterval(unsigned long rate)
    {
        return rate == 0 ? 0.0f : (float)(1.0 / (double)rate);
    }
} // namespace

// Retail: 0x065f1900
Genresult CDeformable::InitializeFromDescriptor(EngineComponentDesc* desc)
{
    s_System = desc->SystemContainer;
    if (s_System == nullptr)
        return GR_GENERIC;

    s_System->AddRef();
    g_DeformRate = DeformInterval(ReadProfileUnsigned(DEFORMABLE_SECTION, DEFORM_RATE_KEY, 0));

    if (QueryInterface(IID_IEngine, (void**)(&g_Engine)) < 0)
    {
        LogDeformError(__LINE__, "Deform: Initialize: Unable to acquire IID_IEngine, unable to continue.");
        ReleaseInterface(s_System);
        return GR_GENERIC;
    }
    g_Engine->Release();
    return GR_OK;
}

// Helpers local to this file.
namespace
{
    // False, with an error in the log, when the interface is missing.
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

// --- IEngineComponent ---

// Retail: 0x065f1bf0
int DACOM_API CDeformable::Initialize()
{
    ReleaseRenderCaches();

    if (!QueryRequired(s_System, IID_IRenderPipeline8B, (void**)(&g_Pipeline), __LINE__,
                       "Deform: Initialize: Unable to acquire IID_IRenderPipeline, unable to continue."))
        return GR_GENERIC;
    if (!QueryRequired(s_System, IID_IMaterialLibrary, (void**)(&g_MaterialLibrary),
                       __LINE__,
                       "Deform: Initialize: Unable to acquire IID_IMaterialLibrary, unable to continue."))
        return GR_GENERIC;
    if (!QueryRequired(s_System, IID_IRPVertexBuffer, (void**)(&g_VertexBuffer),
                       __LINE__,
                       "Deform: Initialize: Unable to acquire IID_IVertexBufferManager, unable to continue."))
        return GR_GENERIC;
    if (!QueryRequired(s_System, IID_IRPIndexBuffer, (void**)(&g_IndexBuffer), __LINE__,
                       "Deform: Initialize: Unable to acquire IID_IIndexBufferManager, unable to continue."))
        return GR_GENERIC;

    if (!QueryRequired(g_Engine, IID_IAnimation2, (void**)(&g_Animation), __LINE__,
                       "Deform: Initialize: Unable to acquire IID_IAnimation2, unable to continue"))
        return GR_GENERIC;
    g_Animation->Release();
    if (!QueryRequired(g_Engine, IID_IChannel, (void**)(&g_Channel), __LINE__,
                       "Deform: Initialize: Unable to acquire IID_IChannel, unable to continue"))
        return GR_GENERIC;
    g_Channel->Release();
    if (!QueryRequired(g_Engine, IID_IRenderer, (void**)(&g_Renderer), __LINE__,
                       "Deform: Initialize: Unable to acquire IID_IRenderer, unable to continue"))
        return GR_GENERIC;
    g_Renderer->Release();

    BindEyeMaterials(g_MaterialLibrary);
    return GR_OK;
}

// Only bones of a skeleton that is being created are used.
// Retail: 0x065f1dc0
int DACOM_API CDeformable::CreateInstance(InstanceIndex instance, ArchetypeIndex archetype)
{
    if (g_BoneLinkHolder == nullptr)
        return GR_OK;
    return g_BoneLinkHolder->LinkBoneByArchetype(instance, archetype);
}

// Helpers local to this file.
namespace
{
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
Genresult DACOM_API CDeformable::Destroy(void* instanceHandle)
{
    CDeformInstance* instance = static_cast<CDeformInstance*>(instanceHandle);
    if (instance == nullptr)
        return GR_GENERIC;
    instance->Teardown();
    delete instance;
    return GR_OK;
}

Genresult DACOM_API CDeformable::Play(void* instance, int* out, void* animScript,
                                      const char* animName, void* startTime, void* blendDuration,
                                      void* speed, void* weight, void* eventFlags, void* heading,
                                      void* sinkContext)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    if (deformInstance == nullptr)
        return GR_GENERIC;
    const int handle = deformInstance->PlayAnim(
        animScript, animName, FloatFromOpaqueDword(startTime), FloatFromOpaqueDword(blendDuration),
        FloatFromOpaqueDword(speed), FloatFromOpaqueDword(weight), (unsigned long)(ptrdiff_t)eventFlags,
        FloatFromOpaqueDword(heading), sinkContext);
    *out = handle;
    if (handle == -1)
        return GR_GENERIC;
    return GR_OK;
}

Genresult DACOM_API CDeformable::PlayAlt(void* instance, int* out, void* animScript,
                                         const char* animName,
                                         void* startTime, void* blendDuration, void* speed,
                                         void* weight, void* eventFlags, void* heading,
                                         InstanceIndex joint)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    if (deformInstance == nullptr)
        return GR_GENERIC;
    const int handle =
        deformInstance->PlayAnimChain(animScript, animName, startTime, blendDuration, speed, weight,
                                      eventFlags, heading, joint);
    *out = handle;
    if (handle == -1)
        return GR_GENERIC;
    return GR_OK;
}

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

// Retail: 0x065f1fe0
Genresult DACOM_API CDeformable::StartAim(void* instance, void** out, const DeformAimDesc* aimDesc,
                                                 float blendDuration)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    if (deformInstance == nullptr)
        return GR_GENERIC;

    IkListNode* node = deformInstance->AllocAimEvent(aimDesc, blendDuration);
    *out = node;
    if (node == INVALID_AIM_NODE)
        return GR_GENERIC;
    return GR_OK;
}

// Retail: 0x065f2010
Genresult DACOM_API CDeformable::StopAim(void* instance, void* node)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    IkListNode* aimNode = static_cast<IkListNode*>(node);
    if (deformInstance == nullptr || aimNode == nullptr)
        return GR_GENERIC;
    deformInstance->StopAimNode(aimNode);
    return GR_OK;
}

// Retail: 0x065f2040
Genresult DACOM_API CDeformable::SetLOD(void* instance, float dt, int* lodIDs)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    if (deformInstance == nullptr)
        return GR_GENERIC;
    deformInstance->SelectLODs(dt, lodIDs);
    return GR_OK;
}

// Retail: 0x065f2070
Genresult DACOM_API CDeformable::Draw(void* instance, void* camera, void* lodIDs,
                                              void* renderArg, int* outLOD, unsigned int flags)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    if (deformInstance == nullptr)
    {
        *outLOD = 0;
        return GR_GENERIC;
    }
    deformInstance->DrawParts(lodIDs, static_cast<ICamera*>(camera), outLOD, renderArg, flags);
    return GR_OK;
}

// Retail: 0x065f20b0
Genresult DACOM_API CDeformable::GetFirstBone(void* instance, int* out)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    if (deformInstance == nullptr)
    {
        *out = -1;
        return GR_GENERIC;
    }
    *out = (int)deformInstance->RootBoneInstance();
    return GR_OK;
}

// Retail: 0x065f20f0
Genresult DACOM_API CDeformable::SetPosePos(void* instance, const Vector* pos)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    if (deformInstance == nullptr)
        return GR_GENERIC;
    deformInstance->SetPosePosition(*pos);
    return GR_OK;
}

// Retail: 0x065f2110
Genresult DACOM_API CDeformable::SetPoseOri(void* instance, const Matrix* ori)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    if (deformInstance == nullptr)
        return GR_GENERIC;
    deformInstance->SetPoseOrientation(*ori);
    return GR_OK;
}

// Retail: 0x065f2130
Genresult DACOM_API CDeformable::GetOffset(void* instance, float* out)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    if (deformInstance == nullptr)
        return GR_GENERIC;
    *out = deformInstance->GetHeight();
    return GR_OK;
}

// Retail: 0x065f2150
Genresult DACOM_API CDeformable::SetHeight(void* instance, float height)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    if (deformInstance == nullptr)
        return GR_GENERIC;
    deformInstance->SetHeight(height);
    return GR_OK;
}

// Retail: 0x065f2170
Genresult DACOM_API CDeformable::GetListCount(void* instance, int* out)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    if (deformInstance == nullptr)
    {
        *out = 0;
        return GR_GENERIC;
    }
    *out = deformInstance->CountList();
    return GR_OK;
}

// Retail: 0x065f21a0
Genresult DACOM_API CDeformable::CopyList(void* instance, int* out)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    if (deformInstance == nullptr || out == nullptr)
        return GR_GENERIC;
    deformInstance->CopyList(out);
    return GR_OK;
}

Genresult DACOM_API CDeformable::WalkHardpoints(void* instance, HardpointUserFn userFn, void* userData)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    if (deformInstance == nullptr)
        return GR_GENERIC;
    deformInstance->WalkHardpoints(userFn, userData);
    return GR_OK;
}

// Retail: 0x065f21f0
Genresult DACOM_API CDeformable::GetMeshStats(void* instance, unsigned int* out)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    if (deformInstance == nullptr || out == nullptr)
        return GR_GENERIC;
    if (!deformInstance->GetMeshStats(out))
        return GR_GENERIC;
    return GR_OK;
}

Genresult DACOM_API CDeformable::GetBoundSphere(void* instance, float* outRadius,
                                                      Vector* outCenter)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    if (deformInstance == nullptr)
        return GR_GENERIC;
    if (!deformInstance->GetBoundSphere(outRadius, outCenter))
        return GR_GENERIC;
    return GR_OK;
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID /*Reserved*/)
{
    if (reason != DLL_PROCESS_ATTACH)
        return TRUE;

    DisableThreadLibraryCalls(instance);
    RegisterComponentFactory<CComponentFactoryOf<CDeformable, IDeformable, EngineComponentDesc>>(
        DEFORMABLE_COMPONENT_NAME, DACOM_REGISTER_PRIORITY_HIGHER);
    return TRUE;
}

// Retail: 0x065f1db0
int DACOM_API CDeformable::CreateArchetype(ArchetypeIndex /*archetype*/,
                                           IFileSystem* /*fileSystem*/)
{
    return GR_OK;
}

// Retail: 0x065f1790
int DACOM_API CDeformable::DuplicateArchetype(ArchetypeIndex /*newArchetype*/,
                                              ArchetypeIndex /*oldArchetype*/)
{
    return 0;
}

// Retail: 0x065f16a0
int DACOM_API CDeformable::DestroyArchetype(ArchetypeIndex /*archetype*/)
{
    return 0;
}

// Retail: 0x065f18c0
int DACOM_API CDeformable::QueryArchetype(ArchetypeIndex /*archetype*/, const char* /*Iid*/,
                                          void** /*Out*/)
{
    return GR_GENERIC;
}

// Retail: 0x065f16a0
int DACOM_API CDeformable::DestroyInstance(InstanceIndex /*instance*/)
{
    return 0;
}

// Retail: 0x065f1790
int DACOM_API CDeformable::UpdateInstance(InstanceIndex /*instance*/, float /*deltaSeconds*/)
{
    return 0;
}

// Retail: 0x065f18c0
int DACOM_API CDeformable::QueryInstance(InstanceIndex /*instance*/, const char* /*Iid*/,
                                         void** /*Out*/)
{
    return GR_GENERIC;
}

// Retail: 0x065f16a0
int DACOM_API CDeformable::Notify(float /*deltaSeconds*/)
{
    return 0;
}

// IEngineComponent also supplies the aggregate's Initialize method.
// Retail: 0x065f2400
IDAComponent* CDeformable::FindInterface(const char* iid)
{
    if (std::strcmp(iid, IID_IDeformable) == 0 || std::strcmp(iid, IID_DEFORMABLE_SHORT) == 0)
        return static_cast<IDeformable*>(this);
    if (std::strcmp(iid, IID_IEngineComponent) == 0 || std::strcmp(iid, IID_ENGINE_COMPONENT_SHORT) == 0 ||
        std::strcmp(iid, IID_IAggregateComponent) == 0)
        return static_cast<IEngineComponent*>(this);
    return nullptr;
}
