// "BatchedMaterial": the material wrapper that forwards to a queued inner material and records its
// batch bin. CBatchedFace is the IBatchedMaterial face, CBatchedController the controlling
// unknown and CBatchedMaterial the material itself.
//
// The classes are declared in Material.h; the other material classes are in Material.cpp.
//
// Retail: Shading.dll, Src\Shading\Materials\BatchedMaterial.cpp.

#include "Material.h"
#include "MaterialAnimation.h"
#include "MaterialLibrary.h"
#include "EngBase/EngBase.h"
#include "Render/Slots.h"

#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <string>

namespace
{
    const unsigned long UNASSIGNED_BATCH_BIN = 0xFFFFFFFF;
} // namespace

CBatchedFace::CBatchedFace(CBatchedMaterial* owner) : m_Owner(owner) {}

Genresult DACOM_API CBatchedFace::QueryInterface(const char* iid, void** out)
{
    CBatchedMaterial* owner = m_Owner;
    if (owner == nullptr)
        return GR_INTERFACE_UNSUPPORTED;
    return owner->QueryInterface(iid, out);
}

unsigned long DACOM_API CBatchedFace::AddRef()
{
    CBatchedMaterial* owner = m_Owner;
    return owner->AddRef();
}

unsigned long DACOM_API CBatchedFace::Release()
{
    CBatchedMaterial* owner = m_Owner;
    return owner->Release();
}

// Keep the inner controller and borrow its material. A failed creation still returns GR_OK.
// Retail: 0x06eb4380
Genresult DACOM_API CBatchedFace::CreateInnerMaterial(void* name)
{
    // m_InnerController holds a reference; m_Inner is borrowed from it.
    CBatchedMaterial* owner = m_Owner;
    if (owner->m_InnerController != nullptr)
    {
        owner->m_InnerController->Release();
        owner->m_InnerController = nullptr;
    }
    AggregatedComponentDesc desc = {};
    desc.Size = sizeof(desc);
    desc.InterfaceName = (const char*)name;
    desc.Outer = this;
    desc.InnerOut = &owner->m_InnerController;
    desc.Value = nullptr;
    void* created = nullptr;
    const Genresult result = DACOM_Acquire()->CreateInstance(&desc, &created);
    if (result >= 0)
    {
        if (owner->m_InnerController->QueryInterface(IID_IMaterial,
                                                   (void**)(&owner->m_Inner)) >= 0)
        {
            // Public QI added a reference to this wrapper; retain only inner controller.
            owner->m_Inner->Release();
        }
        else if (created != nullptr)
        {
            (static_cast<IDAComponent*>(created))->Release();
        }
    }
    else
    {
        char message[8192];
        std::sprintf(message, "Batched material references invalid super type (%s)\n",
                     (const char*)name);
        g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s",
              "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Shading\\Materials\\BatchedMaterial.cpp", 0x159,
              message);
    }
    return GR_OK;
}

Genresult DACOM_API CBatchedFace::SetBatchBin(void* value)
{
    CBatchedMaterial* owner = m_Owner;
    owner->m_BatchBin = (unsigned long)value;
    return GR_OK;
}

Genresult DACOM_API CBatchedFace::GetBatchBin(void** out)
{
    CBatchedMaterial* owner = m_Owner;
    *out = (void*)(owner->m_BatchBin);
    return GR_OK;
}

Genresult DACOM_API CBatchedFace::Bind(MaterialSubmitContext* context)
{
    IMaterial* inner = m_Owner != nullptr ? m_Owner->InnerMaterial() : nullptr;
    if (inner == nullptr)
        return GR_GENERIC;
    return inner->Bind(context);
}

Genresult DACOM_API CBatchedFace::Teardown(MaterialSubmitContext* context)
{
    IMaterial* inner = m_Owner != nullptr ? m_Owner->InnerMaterial() : nullptr;
    if (inner == nullptr)
        return GR_GENERIC;
    return inner->Teardown(context);
}

// Draw immediately through the inner material to bypass the queue.
Genresult DACOM_API CBatchedFace::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                        unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                        unsigned long flags)
{
    IMaterial* inner = m_Owner->InnerMaterial();
    if (inner == nullptr)
        return GR_GENERIC;
    return inner->Submit(context, primType, start, count, ibStart, indexSpan, flags);
}

CBatchedMaterial::CBatchedMaterial()
    : m_Batched(this), m_BatchBin(UNASSIGNED_BATCH_BIN), m_InnerController(nullptr), m_Inner(nullptr), m_Batcher(nullptr),
      m_RefCount(1), m_Outer(nullptr), m_Controller(this)
{
}

// Retail: 0x06eb3e50
CBatchedMaterial::~CBatchedMaterial() noexcept(false)
{
    // Release the inner controller, then clear the borrowed face.
    if (m_InnerController != nullptr)
    {
        m_InnerController->Release();
        m_InnerController = nullptr;
    }
    m_Inner = nullptr;
}

IMaterial* CBatchedMaterial::InnerMaterial() const
{
    return m_Inner;
}

// Retail: 0x06eb4640
Genresult DACOM_API CBatchedController::QueryInterface(const char* iid, void** out)
{
    CBatchedMaterial* owner = m_Owner;
    IDAComponent* face;
    if (std::strcmp(iid, IID_IMaterial) == 0)
        face = static_cast<IMaterial*>(owner);
    else if (std::strcmp(iid, IID_IBatchedMaterial) == 0)
        face = static_cast<IBatchedMaterial*>(&owner->m_Batched);
    else
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    face->AddRef();
    *out = face;
    return GR_OK;
}

unsigned long DACOM_API CBatchedController::AddRef()
{
    return ++m_Owner->m_RefCount;
}

unsigned long DACOM_API CBatchedController::Release()
{
    CBatchedMaterial* owner = m_Owner;
    if (owner->m_RefCount != 0)
        --owner->m_RefCount;
    const unsigned long remaining = owner->m_RefCount;
    if (remaining != 0)
        return remaining;

    owner->m_RefCount = 1;
    void* storage = owner;
    owner->~CBatchedMaterial();
    // The destructor has already run; release only its storage.
    ::operator delete(storage);
    return remaining;
}

// The factory calls it after ConfigureAggregation has published the controller.
// Retail: 0x06eb3e80
Genresult CBatchedMaterial::InitializeFromDescriptor(AggregatedComponentDesc* desc)
{
    m_InnerController = nullptr;
    m_Inner = nullptr;
    m_BatchBin = UNASSIGNED_BATCH_BIN;
    return GR_OK;
}

void CBatchedMaterial::ConfigureAggregation(AggregatedComponentDesc* desc)
{
    m_Outer = desc->Outer;
    if (m_Outer != nullptr)
        *desc->InnerOut = static_cast<IDAComponent*>(&m_Controller);
}

Genresult DACOM_API CBatchedMaterial::QueryInterface(const char* iid, void** out)
{
    return m_Outer != nullptr ? m_Outer->QueryInterface(iid, out) : m_Controller.QueryInterface(iid, out);
}

unsigned long DACOM_API CBatchedMaterial::AddRef()
{
    return m_Outer != nullptr ? m_Outer->AddRef() : m_Controller.AddRef();
}

unsigned long DACOM_API CBatchedMaterial::Release()
{
    return m_Outer != nullptr ? m_Outer->Release() : m_Controller.Release();
}

Genresult DACOM_API CBatchedMaterial::InnerQueryInterface(const char* iid, void** out)
{
    return m_Controller.QueryInterface(iid, out);
}
unsigned long DACOM_API CBatchedMaterial::InnerAddRef()
{
    return m_Controller.AddRef();
}
unsigned long DACOM_API CBatchedMaterial::InnerRelease()
{
    return m_Controller.Release();
}

// Retail: 0x06eb3ea0
Genresult DACOM_API CBatchedMaterial::Initialize(IDAComponent* component)
{
    // m_Batcher keeps whatever QueryInterface wrote, also when the query fails.
    if (component->QueryInterface(IID_IMaterialBatcher, (void**)&m_Batcher) < 0)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s",
              "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Shading\\Materials\\BatchedMaterial.cpp", 0x77,
              "BatchedMaterial: initialize: unable to acquire IID_IMaterialBatcher");
        return GR_GENERIC;
    }
    m_Batcher->Release();
    if (m_Inner == nullptr)
        return GR_GENERIC;
    return m_Inner->Initialize(component);
}

Genresult DACOM_API CBatchedMaterial::LoadFromFileSystem(IFileSystem* fileSystem)
{
    if (m_Inner == nullptr)
        return GR_GENERIC;
    if (!ReadNamedBytes(fileSystem, "Bin", &m_BatchBin, sizeof(m_BatchBin)))
        m_BatchBin = UNASSIGNED_BATCH_BIN;
    return m_Inner->LoadFromFileSystem(fileSystem);
}

// A failed bin write clears the cached bin before the inner material saves its properties.
Genresult DACOM_API CBatchedMaterial::SaveProperties(IFileSystem* fileSystem)
{
    if (m_Inner == nullptr)
        return GR_GENERIC;
    if (!WriteNamedBytes(fileSystem, "Bin", &m_BatchBin, sizeof(m_BatchBin)))
        m_BatchBin = UNASSIGNED_BATCH_BIN;
    return m_Inner->SaveProperties(fileSystem);
}

// Use the inner material's translucency bit to choose a bin when none was supplied.
// Retail: 0x06eb40f0
Genresult DACOM_API CBatchedMaterial::ApplyVerify(void* context, float extra)
{
    if (m_Inner == nullptr)
        return GR_GENERIC;
    const Genresult result = m_Inner->ApplyVerify(context, extra);
    // Keep an explicit Bin from the material file. Otherwise choose a bin after verification.
    if (m_BatchBin == UNASSIGNED_BATCH_BIN && result >= 0)
    {
        unsigned long flags = 0;
        m_Inner->GetRenderFlags(&flags);
        m_BatchBin = (flags & MATERIAL_RENDER_TRANSLUCENT) != 0 ? 1 : 0;
    }
    return result;
}

Genresult DACOM_API CBatchedMaterial::ResolveTextures(float delta)
{
    if (m_Inner == nullptr)
        return GR_GENERIC;
    return m_Inner->ResolveTextures(delta);
}

Genresult DACOM_API CBatchedMaterial::Bind(MaterialSubmitContext* context)
{
    if (m_Inner == nullptr)
        return GR_GENERIC;
    return m_Inner->Bind(context);
}

Genresult DACOM_API CBatchedMaterial::Teardown(MaterialSubmitContext* context)
{
    if (m_Inner == nullptr)
        return GR_GENERIC;
    return m_Inner->Teardown(context);
}

// Queue the inner material. The optional depth key is the negated view-space Z of its origin.
// Retail: 0x06eb4180
Genresult DACOM_API CBatchedMaterial::Submit(MaterialSubmitContext* context, unsigned long primType,
                                             unsigned long start, unsigned long count, unsigned long ibStart,
                                             unsigned long indexSpan, unsigned long flags)
{
    // Only the inner material is tested; m_Batcher is assumed set by Initialize.
    if (m_Inner == nullptr)
        return GR_GENERIC;

    m_Batcher->SelectBin(m_BatchBin);

    float sortDepth = 0.0f;
    if ((flags & MATERIAL_SUBMIT_COMPUTE_DEPTH) != 0)
    {
        // Retail captures both pointers before the lazy math-engine creation.
        const Transform* view = context->View;
        const Vector* translation = &context->World->translation;
        static CI3DMathEngine* s_BatchedMathEngine = nullptr;
        flags |= MATERIAL_SUBMIT_SORT_DEPTH;
        Vector transformed;
        MathEngineCached(s_BatchedMathEngine)->TransformXform(transformed, *view, *translation);
        sortDepth = -transformed.z;
    }
    // Retail re-reads m_Batcher and m_Inner after the math call.
    return m_Batcher->Submit(m_Inner, context, primType, start, count, ibStart, indexSpan,
                             sortDepth, flags);
}

Genresult DACOM_API CBatchedMaterial::SetName(const char* name)
{
    if (m_Inner == nullptr)
        return GR_GENERIC;
    return m_Inner->SetName(name);
}

Genresult DACOM_API CBatchedMaterial::GetName(char* out, unsigned long size)
{
    if (m_Inner == nullptr)
        return GR_GENERIC;
    return m_Inner->GetName(out, size);
}

Genresult DACOM_API CBatchedMaterial::CopyClassName(char* out, unsigned long size)
{
    if (m_Inner == nullptr)
        return GR_GENERIC;
    return m_Inner->CopyClassName(out, size);
}

Genresult DACOM_API CBatchedMaterial::GetPassCount(int* out)
{
    if (m_Inner == nullptr)
        return GR_GENERIC;
    return m_Inner->GetPassCount(out);
}

Genresult DACOM_API CBatchedMaterial::GetRenderFlags(unsigned long* out)
{
    if (m_Inner == nullptr)
        return GR_GENERIC;
    unsigned long value = 0;
    if (m_Inner->GetRenderFlags(&value) < GR_OK)
        return GR_GENERIC;
    *out = value | MATERIAL_RENDER_BATCHED;
    return GR_OK;
}

Genresult DACOM_API CBatchedMaterial::GetParameterCount(unsigned long* outCount)
{
    if (m_Inner == nullptr)
        return GR_GENERIC;
    return m_Inner->GetParameterCount(outCount);
}

Genresult DACOM_API CBatchedMaterial::GetParameterDescriptor(unsigned long index, void* outDesc)
{
    if (m_Inner == nullptr)
        return GR_GENERIC;
    return m_Inner->GetParameterDescriptor(index, outDesc);
}

Genresult DACOM_API CBatchedMaterial::GetParameterValue(unsigned long index, void* inOutDesc)
{
    if (m_Inner == nullptr)
        return GR_GENERIC;
    return m_Inner->GetParameterValue(index, inOutDesc);
}

Genresult DACOM_API CBatchedMaterial::SetParameterValue(unsigned long index, void* value)
{
    if (m_Inner == nullptr)
        return GR_GENERIC;
    return m_Inner->SetParameterValue(index, value);
}

const char* __thiscall CBatchedMaterial::ClassName()
{
    if (m_Inner != nullptr)
        return m_Inner->ClassName();
    return "BatchedMaterial";
}

Genresult __thiscall CBatchedMaterial::InitializeFromDescriptor(void* arg)
{
    return GR_OK;
}

Genresult __thiscall CBatchedMaterial::ApplyInitialRenderStates(void* arg)
{
    return GR_OK;
}

Genresult __thiscall CBatchedMaterial::Setup()
{
    if (m_Inner == nullptr)
        return GR_GENERIC;
    return m_Inner->Setup();
}

bool __thiscall CBatchedMaterial::ValueWithinDeclaredRange(unsigned long index, void* entry, void* value)
{
    if (m_Inner == nullptr)
        return false;
    return m_Inner->ValueWithinDeclaredRange(index, entry, value);
}

Genresult __thiscall CBatchedMaterial::StoreParameterValue(unsigned long index, void* entry, void* value)
{
    if (m_Inner == nullptr)
        return GR_GENERIC;
    return m_Inner->StoreParameterValue(index, entry, value);
}

unsigned long __thiscall CBatchedMaterial::GetParameterTable(void** outBase)
{
    if (outBase != nullptr)
        *outBase = nullptr;
    return 0;
}

void* __thiscall CBatchedMaterial::GetParameterAddress(unsigned long index)
{
    return nullptr;
}
