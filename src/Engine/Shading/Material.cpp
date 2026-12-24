// CMaterial, the base of the material classes: textures, parameters, files and drawing. Each kind of
// material has its own file.
//
// Retail: Shading.dll, Src\Shading\Materials.

#include "Material.h"
#include "ReadFile/UtfNode.h"
#include "Render/FvfSize.h"
#include "Render/RenderPipeline.h"

#include <cfloat>
#include <cstring>
#include <new>
#include <string>

// Constants local to this file.
namespace
{
    // TexBlock::Flags: this wrap mode uses the first set of texture coordinates, the next one the
    // second set. Smaller values also use the first set.
    constexpr unsigned long WRAP_MODE_COORD_SET_0 = 4;
    // The value "Dt_flags" of a material file has three fields.
    constexpr unsigned long DT_FLAGS_ADDRESS_U_SHIFT = 0;
    constexpr unsigned long DT_FLAGS_ADDRESS_V_SHIFT = 2;
    constexpr unsigned long DT_FLAGS_WRAP_SHIFT = 4;
    constexpr unsigned long DT_FLAGS_ADDRESS_FIELD = 0x3;
    constexpr unsigned long DT_FLAGS_WRAP_FIELD = 0xF;
    constexpr unsigned long DT_FLAGS_ADDRESS_U_MASK = DT_FLAGS_ADDRESS_FIELD << DT_FLAGS_ADDRESS_U_SHIFT;
    constexpr unsigned long DT_FLAGS_ADDRESS_V_MASK = DT_FLAGS_ADDRESS_FIELD << DT_FLAGS_ADDRESS_V_SHIFT;
    constexpr unsigned long DT_FLAGS_WRAP_MASK = DT_FLAGS_WRAP_FIELD << DT_FLAGS_WRAP_SHIFT;

    const char NO_TEXTURE_NAME[] = "(None)";
} // namespace

// Retail: 0x06eb7120
void BindDetailTexture(IRenderPipeline* pipeline, const TexBlock& block,
                       unsigned long stage)
{
    pipeline->SetTextureStageTexture((int)stage, block.Frame.Handle);
    pipeline->SetTextureStageState((int)stage, D3DTSS_TEXCOORDINDEX,
                                  block.Flags >= WRAP_MODE_COORD_SET_0
                                      ? block.Flags - WRAP_MODE_COORD_SET_0 : 0);
    pipeline->SetTextureStageState((int)stage, D3DTSS_ADDRESSU, block.AddressU + D3DTADDRESS_WRAP);
    pipeline->SetTextureStageState((int)stage, D3DTSS_ADDRESSV, block.AddressV + D3DTADDRESS_WRAP);
}

void BindMaterialAndContext(IRenderPipeline* pipeline, const D3DMATERIAL8* material,
                            MaterialSubmitContext* context)
{
    pipeline->SetMaterial(material);
    if (context != nullptr)
    {
        const RpVertexSrcDesc* source = (context)->SourceVertices;
        if (source != nullptr && source->Diffuse.Base != nullptr)
            pipeline->SetRenderState(D3DRS_COLORVERTEX, TRUE);
    }
}

CMaterial::CMaterial()
    : m_Pipeline(nullptr),
      m_TexLib(nullptr),
      m_VBMgr(nullptr),
      m_RPDraw(nullptr),
      m_InstanceName(nullptr),
      m_TexBlocks(nullptr),
      m_TexCount(0),
      m_Material{{1.0f, 1.0f, 1.0f, 1.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, {}, {}, 0.0f},
      m_AlphaBlend(false),
      m_AlphaTest(false)
{
}

// Retail: 0x06ebc150
CMaterial::~CMaterial() noexcept(false)
{
    for (unsigned long index = 0; index < m_TexCount; ++index)
    {
        if (m_TexBlocks[index].TextureID != NO_TEXTURE_PLAYBACK)
            m_TexLib->DecRefByID(m_TexBlocks[index].TextureID);
    }
    delete[] m_TexBlocks;
    delete[] m_InstanceName;
}

// Retail: 0x06ebe3a0
IDAComponent* CMaterial::FindInterface(const char* iid)
{
    return std::strcmp(iid, IID_IMaterial) == 0 ? this : nullptr;
}

// Retail: 0x06eb1200
Genresult DACOM_API CMaterial::Initialize(IDAComponent* component)
{
    if (component == nullptr)
        return GR_GENERIC;
    if (component->QueryInterface(IID_ITextureLibraryA, (void**)&m_TexLib) < 0)
        return GR_GENERIC;
    m_TexLib->Release();
    if (component->QueryInterface(IID_IRenderPipeline8B, (void**)(&m_Pipeline)) < 0)
        return GR_GENERIC;
    m_Pipeline->Release();
    if (component->QueryInterface(IID_IRPDraw, (void**)&m_RPDraw) < 0)
        return GR_GENERIC;
    m_RPDraw->Release();
    if (component->QueryInterface(IID_IVertexBufferManager, (void**)&m_VBMgr) < 0)
        return GR_GENERIC;
    m_VBMgr->Release();

    return InitializeOwnedSchema();
}

// Makes a texture block for each texture name and stores the default values.
Genresult CMaterial::InitializeOwnedSchema()
{
    const ShadingPropertyRecord* records;
    const unsigned long count = GetParameterTable(&records);
    m_TexCount = 0;
    for (unsigned long index = 0; index < count; ++index)
    {
        if (records[index].Current.Type == MATERIAL_PARAM_TEXTURE_NAME)
            ++m_TexCount;
    }
    if (m_TexCount != 0)
    {
        m_TexBlocks = new (std::nothrow) TexBlock[m_TexCount];
        if (m_TexBlocks != nullptr)
        {
            for (unsigned long index = 0; index < m_TexCount; ++index)
            {
                m_TexBlocks[index].Name = nullptr;
                m_TexBlocks[index].TextureID = NO_TEXTURE_PLAYBACK;
                m_TexBlocks[index].Frame.Handle = nullptr;
                m_TexBlocks[index].Flags = WRAP_MODE_COORD_SET_0;
                m_TexBlocks[index].AddressU = 0;
                m_TexBlocks[index].AddressV = 0;
                m_TexBlocks[index].SkipResolve = false;
            }
        }
    }
    for (unsigned long index = 0; index < count; ++index)
        StoreParameterValue(index, &records[index], &records[index].Current);
    return GR_OK;
}

// Retail: 0x06eb1a00
Genresult __thiscall CMaterial::InitializeFromDescriptor(void* /*desc*/)
{
    return GR_OK;
}

Genresult __thiscall CMaterial::ApplyInitialRenderStates(void* /*unused*/)
{
    return GR_OK;
}

// Looks up the textures again and chooses between alpha blending and alpha test. A texture with one
// bit of alpha uses the alpha test.
// Retail: 0x06eb2090
Genresult __thiscall CMaterial::Setup()
{
    void* record;
    for (unsigned long index = 0; index < m_TexCount; ++index)
    {
        TexBlock* block = &m_TexBlocks[index];
        ITextureLibrary2* library = m_TexLib;
        const int previousID = block->TextureID;
        block->Frame.Handle = nullptr;
        block->TextureID = NO_TEXTURE_PLAYBACK;
        block->SkipResolve = true;
        bool suppressNotice = true;
        if (block->Name != nullptr)
        {
            NameKey const query = MakeNameKey(block->Name);
            if (library->FindTextureByCRC(&query, &record) >= 0)
            {
                int frameCount;
                library->GetFrameCount(record, &frameCount);
                block->SkipResolve = frameCount == 1;
                if (library->CreatePlaybackGroup(record, &block->TextureID) >= 0 &&
                    block->SkipResolve)
                {
                    library->GetFrame(block->TextureID, 0, &block->Frame);
                }
                library->ReleaseTextureRecord(record);
            }
            else
            {
                suppressNotice = std::strncmp(block->Name, NO_TEXTURE_NAME, sizeof(NO_TEXTURE_NAME)) == 0;
            }
        }
        if (previousID != NO_TEXTURE_PLAYBACK)
            library->DecRefByID(previousID);
        if (!suppressNotice)
            g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:texture verify failed: %s: %s",
                  __FILE__, __LINE__, m_InstanceName, m_TexBlocks[index].Name);
    }
    ApplyOcFlag();
    return GR_OK;
}

// Chooses between alpha blending and alpha test from the opacity and the texture format.
void CMaterial::ApplyOcFlag()
{
    m_AlphaBlend = m_Material.Diffuse.a < 1.0f;
    m_AlphaTest = false;
    if (m_AlphaBlend)
        return;
    RpTextureHandle* const handle = m_TexBlocks[0].Frame.Handle;
    if (handle == nullptr)
        return;
    int formatIndex = 0;
    const Genresult result = m_Pipeline->GetTextureFormat(handle, &formatIndex);
    if (result < 0)
        return;
    m_AlphaTest = PixelFormatAlphaBits(formatIndex) == 1;
    const bool dxtRange =
        (formatIndex >= TEXTURE_FORMAT_DXT1 && formatIndex <= TEXTURE_FORMAT_DXT5);
    const bool hasAlpha = dxtRange || PixelFormatHasAlpha(formatIndex);
    m_AlphaBlend = hasAlpha && !m_AlphaTest;
}

// Retail: 0x06eb3aa0
Genresult DACOM_API CMaterial::ApplyVerify(void* /*context*/, float /*extra*/)
{
    Setup();
    Bind(nullptr);
    const Genresult result = m_Pipeline->VerifyState();
    Teardown(nullptr);
    return result;
}

// Retail: 0x06eb3ae0
Genresult DACOM_API CMaterial::ResolveTextures(float /*delta*/)
{
    for (unsigned long index = 0; index < m_TexCount; ++index)
    {
        TexBlock* entry = &m_TexBlocks[index];
        if (entry->TextureID == NO_TEXTURE_PLAYBACK)
        {
            entry->Frame.Handle = nullptr;
            continue;
        }
        if (entry->SkipResolve)
            continue;
        m_TexLib->GetFrame(entry->TextureID, TEXTURE_FRAME_CURRENT, &entry->Frame);
    }
    return GR_OK;
}

// Retail: 0x06ec9560
Genresult DACOM_API CMaterial::Bind(MaterialSubmitContext* /*context*/)
{
    return GR_OK;
}

// Retail: 0x06eb1a10
Genresult DACOM_API CMaterial::Teardown(MaterialSubmitContext* context)
{
    if (context != nullptr)
    {
        const RpVertexSrcDesc* source = (context)->SourceVertices;
        if (source != nullptr && source->Diffuse.Base != nullptr)
            m_Pipeline->SetRenderState(D3DRS_COLORVERTEX, FALSE);
    }
    return GR_OK;
}

// Retail: 0x06eb59a0
Genresult CMaterial::SubmitIndexedListing(MaterialSubmitContext* context,
                                         unsigned long primType, unsigned long start,
                                         unsigned long count, unsigned long ibStart,
                                         unsigned long indexSpan)
{
    if (context->VertexListing == nullptr)
        return GR_GENERIC;
    return m_Pipeline->DrawIndexedPrimitiveVB(primType, context->VertexListing->VertexBuffer,
        context->VertexListing->BaseVertex + start, count,
        context->Indices + ibStart,
        indexSpan, 0);
}

// Retail: 0x06eb59f0
Genresult CMaterial::SubmitCopiedVertices(MaterialSubmitContext* context,
                                         unsigned long primType, unsigned long start,
                                         unsigned long count, unsigned long ibStart,
                                         unsigned long indexSpan)
{
    const RpVertexSrcDesc* source = context->SourceVertices;
    IVertexBufferManager* manager = m_VBMgr;
    VertexMemoryLock lock;
    const Genresult result = manager->LockVertexMemory(source->SrcFvf, count, &lock);
    if (result < 0)
        return result;
    const unsigned long stride = FvfStride(lock.Listing.Fvf);
    void* destination = (void*)((uintptr_t)lock.Vertices - stride * start);
    manager->CopyVertexData(destination, lock.Listing.Fvf,
                           context->SourceVertices, start,
                           count);
    manager->UnlockVertexMemory(&lock);
    return m_Pipeline->DrawIndexedPrimitiveVB(primType, lock.Listing.VertexBuffer, lock.Listing.BaseVertex, count,
        context->Indices + ibStart,
        indexSpan, 0);
}

// Uses the vertex buffer of the context when there is one and copies the vertices otherwise.
Genresult CMaterial::SubmitKernel(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                  unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                  unsigned long flags)
{
    MaterialSubmitContext* submitContext = context;
    Genresult result = GR_GENERIC;
    if ((flags & MATERIAL_SUBMIT_USE_BUFFERS) != 0)
    {
        result = m_RPDraw->DrawIndexedPrimitive(primType, start, count,
            submitContext->IndexScratch->Bias + ibStart, indexSpan);
        if (result >= 0)
            return result;
    }
    result = SubmitIndexedListing(submitContext, primType, start, count, ibStart, indexSpan);
    if (result < 0 && submitContext->SourceVertices != nullptr && count > 0 && indexSpan > 0)
        result = SubmitCopiedVertices(submitContext, primType, start, count, ibStart, indexSpan);
    return result;
}

// Retail: 0x06eb3b90
Genresult DACOM_API CMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                      unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                      unsigned long flags)
{
    return SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
}

// Helpers local to this file.
namespace
{
    void NegateTwoPassNormals(const RpVertexSrcDesc* source, unsigned long start,
                              unsigned long count, void* vertices, unsigned long destStride,
                              unsigned long destPosSize)
    {
        uintptr_t destination = (uintptr_t)vertices + destPosSize;
        if ((source->Flags & RP_VERTEX_SRC_INDEXED) != 0)
        {
            const unsigned long* indices = source->Normal.IndexArray + start;
            for (unsigned long index = 0; index < count; ++index)
            {
                const float* normal = (const float*)(
                    (uintptr_t)source->Normal.Base + indices[index] * source->Normal.Stride);
                float* out = (float*)destination;
                out[0] = -normal[0];
                out[1] = -normal[1];
                out[2] = -normal[2];
                destination += destStride;
            }
            return;
        }
        const unsigned long sourceStride = FvfStride(source->SrcFvf);
        uintptr_t normalAddress = (uintptr_t)source->Normal.Base + sourceStride * start;
        for (unsigned long index = 0; index < count; ++index)
        {
            const float* normal = (const float*)normalAddress;
            float* out = (float*)destination;
            out[0] = -normal[0];
            out[1] = -normal[1];
            out[2] = -normal[2];
            normalAddress += sourceStride;
            destination += destStride;
        }
    }
} // namespace

Genresult CMaterial::SubmitBackFacePass(Genresult firstPass, MaterialSubmitContext* submitContext,
                                       unsigned long primType, unsigned long start, unsigned long count,
                                       unsigned long ibStart, unsigned long indexSpan)
{
    const RpVertexSrcDesc* source = submitContext->SourceVertices;
    if (firstPass < 0 || source == nullptr)
        return firstPass;
    VertexMemoryLock lock;
    const Genresult locked = m_VBMgr->LockVertexMemory(
        source->SrcFvf, count, &lock);
    if (locked < 0)
        return locked;
    const bool hasNormals = (source->SrcFvf & D3DFVF_NORMAL) != 0;
    const unsigned long destPosSize = FvfPositionSize(lock.Listing.Fvf);
    const unsigned long destStride = FvfStride(lock.Listing.Fvf);
    void* destination = (void*)((uintptr_t)lock.Vertices - destStride * start);
    m_VBMgr->CopyVertexData(
        destination, lock.Listing.Fvf,
        submitContext->SourceVertices, start,
        count);
    if (hasNormals)
        NegateTwoPassNormals(source, start, count, lock.Vertices, destStride, destPosSize);
    m_VBMgr->UnlockVertexMemory(&lock);
    int cullMode;
    m_Pipeline->GetRenderState(D3DRS_CULLMODE, &cullMode);
    const SavedRenderState flippedCullMode(m_Pipeline, D3DRS_CULLMODE, CULL_FLIP[cullMode]);
    return m_Pipeline->DrawIndexedPrimitiveVB(primType, lock.Listing.VertexBuffer,
        lock.Listing.BaseVertex, count,
        submitContext->Indices + ibStart, indexSpan, 0);
}

// Retail: 0x06eb1b40
Genresult DACOM_API CMaterial::GetPassCount(int* out)
{
    *out = 1;
    return GR_OK;
}

// Retail: 0x06eb80b0
Genresult DACOM_API CMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0x08 | (m_AlphaBlend ? MATERIAL_RENDER_TRANSLUCENT : 0);
    return GR_OK;
}

// A longer name is cut to MATERIAL_NAME_SIZE - 1 characters.
// Retail: 0x06eb1a50
Genresult DACOM_API CMaterial::SetName(const char* name)
{
    delete[] m_InstanceName;
    m_InstanceName = nullptr;
    if (name == nullptr)
        return GR_OK;
    size_t length = std::strlen(name) + 1;
    if (length > MATERIAL_NAME_SIZE)
        length = MATERIAL_NAME_SIZE;
    char* copy = new char[length];
    m_InstanceName = copy;
    std::strncpy(copy, name, length);
    copy[length - 1] = '\0';
    _strlwr(copy);
    return GR_OK;
}

// Retail: 0x06eb1ac0
Genresult DACOM_API CMaterial::GetName(char* out, unsigned long size)
{
    if (m_InstanceName == nullptr)
        return GR_GENERIC;
    std::strncpy(out, m_InstanceName, size);
    out[size - 1] = '\0';
    return GR_OK;
}

Genresult DACOM_API CMaterial::CopyClassName(char* out, unsigned long size)
{
    if (ClassName() == nullptr)
        return GR_GENERIC;
    std::strncpy(out, ClassName(), size);
    out[size - 1] = '\0';
    return GR_OK;
}

// Helpers local to this file.
namespace
{
    void LoadPropertyValue(const MaterialParamTarget& target, ShadingPropertyValue* value)
    {
        switch (value->Type)
        {
        case MATERIAL_PARAM_FLOAT:
        case MATERIAL_PARAM_VECTOR3:
        case MATERIAL_PARAM_VECTOR4:
            target.LoadFloats(value->Floats, MaterialParamFloatCount(value->Type));
            break;
        case MATERIAL_PARAM_STRING:
        case MATERIAL_PARAM_TEXTURE_NAME:
            if (char** text = target.Text())
                value->AssignText(value->Type, *text);
            break;
        case MATERIAL_PARAM_COMPONENT:
            if (IDAComponent** component = target.Component())
                value->AssignComponent(*component);
            break;
        default:
            if (unsigned long* integer = target.Integer())
                value->Integer = *integer;
            break;
        }
    }

    bool IsShadingPropertyValueWithinRange(float value, float minimum, float maximum)
    {
        const double wideValue = value;
        const double epsilon = FLT_EPSILON;
        const double upper = (double)maximum + epsilon;
        if (upper <= wideValue)
            return false;
        const double lower = (double)minimum - epsilon;
        return !(lower >= wideValue);
    }
} // namespace

// Retail: 0x06eb1b50
Genresult DACOM_API CMaterial::GetParameterCount(unsigned long* outCount)
{
    *outCount = GetParameterTable(nullptr);
    return GR_OK;
}

// Returns the default values and the limits, not the present value.
// Retail: 0x06eb1b70
Genresult DACOM_API CMaterial::GetParameterDescriptor(unsigned long index,
                                                      ShadingPropertyRecord* outDesc)
{
    const ShadingPropertyRecord* base;
    const unsigned long count = GetParameterTable(&base);
    if (index >= count)
        return GR_GENERIC;

    const ShadingPropertyRecord* source = &base[index];
    outDesc->Flags = source->Flags;
    outDesc->Name = source->Name;
    outDesc->Description = source->Description;
    outDesc->Metadata = source->Metadata;
    outDesc->Current.CopyFrom(&source->Current);
    outDesc->Minimum.CopyFrom(&source->Minimum);
    outDesc->Maximum.CopyFrom(&source->Maximum);
    return GR_OK;
}

// The caller owns the text or the reference to the component.
Genresult DACOM_API CMaterial::GetParameterValue(unsigned long index, ShadingPropertyValue* outValue)
{
    const ShadingPropertyRecord* base;
    const unsigned long count = GetParameterTable(&base);
    if (index >= count)
        return GR_GENERIC;

    const ShadingPropertyRecord* entryRecord = &base[index];
    const unsigned long type = entryRecord->Current.Type;
    if (outValue->Type != type)
        outValue->ReleaseOwnedPayload();
    outValue->Type = type;

    const MaterialParamTarget target = GetParameterAddress(index);
    if (target.IsEmpty())
        return GR_GENERIC;
    LoadPropertyValue(target, outValue);
    return GR_OK;
}

Genresult DACOM_API CMaterial::SetParameterValue(unsigned long index,
                                                 const ShadingPropertyValue* value)
{
    const ShadingPropertyRecord* base;
    const unsigned long count = GetParameterTable(&base);
    if (index >= count)
        return GR_GENERIC;

    const ShadingPropertyRecord* entryRecord = &base[index];
    if (!ValueWithinDeclaredRange(index, entryRecord, value))
        return GR_GENERIC;

    StoreParameterValue(index, entryRecord, value);
    return GR_OK;
}

bool __thiscall CMaterial::ValueWithinDeclaredRange(unsigned long index,
                                                    const ShadingPropertyRecord* entry,
                                                    const ShadingPropertyValue* value)
{
    // Only float values have a range.
    if (value->Type != entry->Current.Type)
        return false;

    const unsigned long componentCount = MaterialParamFloatCount(value->Type);
    for (unsigned long componentIndex = 0; componentIndex < componentCount; ++componentIndex)
    {
        if (!IsShadingPropertyValueWithinRange(value->Floats[componentIndex],
                                               entry->Minimum.Floats[componentIndex],
                                               entry->Maximum.Floats[componentIndex]))
        {
            return false;
        }
    }
    return true;
}

// "Dc" also sets the ambient colour and "Oc" the kind of transparency.
// Retail: 0x06eb23c0
Genresult __thiscall CMaterial::StoreParameterValue(unsigned long index,
                                                    const ShadingPropertyRecord* entry,
                                                    const ShadingPropertyValue* value)
{
    const MaterialParamTarget target = GetParameterAddress(index);
    switch (value->Type)
    {
    case MATERIAL_PARAM_FLOAT:
    case MATERIAL_PARAM_VECTOR3:
    case MATERIAL_PARAM_VECTOR4:
        target.StoreFloats(value->Floats, MaterialParamFloatCount(value->Type));
        break;
    case MATERIAL_PARAM_INTEGER:
    case MATERIAL_PARAM_WRAP_MODE:
    case MATERIAL_PARAM_ADDRESS_MODE:
    case MATERIAL_PARAM_UNKNOWN_10:
        if (unsigned long* integer = target.Integer())
            *integer = value->Integer;
        break;
    case MATERIAL_PARAM_STRING:
    case MATERIAL_PARAM_TEXTURE_NAME:
        if (char** textTarget = target.Text())
        {
            delete[] *textTarget;
            *textTarget = nullptr;
            if (value->Text != nullptr)
            {
                const size_t size = std::strlen(value->Text) + 1;
                char* copy = new char[size];
                *textTarget = copy;
                std::strcpy(copy, value->Text);
            }
        }
        break;
    case MATERIAL_PARAM_COMPONENT:
        if (IDAComponent** componentTarget = target.Component())
        {
            IDAComponent* previous = *componentTarget;
            IDAComponent* component = value->Component;
            *componentTarget = component;
            if (component != nullptr)
                component->AddRef();
            if (previous != nullptr)
                previous->Release();
        }
        break;
    default:
        break;
    }
    if (std::strcmp(entry->Name, "Dc") == 0)
    {
        m_Material.Ambient = m_Material.Diffuse;
    }
    else if (std::strcmp(entry->Name, "Oc") == 0)
        ApplyOcFlag();
    return GR_OK;
}

// A parameter that the file does not have keeps its default value.
// Retail: 0x06eb1370
Genresult CMaterial::LoadDeclaredSchema(IFileSystem* fileSystem)
{
    const ShadingPropertyRecord* records;
    const unsigned long count = GetParameterTable(&records);
    for (unsigned long index = 0; index < count; ++index)
    {
        const ShadingPropertyRecord& record = records[index];
        if ((record.Flags & MATERIAL_PARAM_FLAG_NOT_SAVED) != 0)
            continue;
        ShadingPropertyValue value = {};
        value.Type = record.Current.Type;
        bool read = true;
        switch (value.Type)
        {
        case MATERIAL_PARAM_INTEGER:
            read = ReadUtfValue(fileSystem, record.Name, &value.Integer);
            break;
        case MATERIAL_PARAM_FLOAT:
        case MATERIAL_PARAM_VECTOR3:
        case MATERIAL_PARAM_VECTOR4:
            read = ReadUtfNode(fileSystem, record.Name, value.Floats,
                               MaterialParamFloatCount(value.Type) * sizeof(float));
            break;
        case MATERIAL_PARAM_STRING:
        case MATERIAL_PARAM_TEXTURE_NAME:
        {
            std::string text;
            read = ReadUtfString(fileSystem, record.Name, &text);
            if (read)
                value.AssignText(value.Type, text.c_str());
            break;
        }
        case MATERIAL_PARAM_WRAP_MODE:
        case MATERIAL_PARAM_ADDRESS_MODE:
        {
            unsigned long packed;
            read = ReadUtfValue(fileSystem, record.Name, &packed);
            if (!read)
                break;

            if (value.Type == MATERIAL_PARAM_WRAP_MODE)
                value.Integer = (packed >> DT_FLAGS_WRAP_SHIFT) & DT_FLAGS_WRAP_FIELD;
            else
            {
                const bool v = (record.Flags & MATERIAL_PARAM_FLAG_ADDRESS_U) == 0 &&
                                (record.Flags & MATERIAL_PARAM_FLAG_ADDRESS_V) != 0;
                value.Integer = (packed >> (v ? DT_FLAGS_ADDRESS_V_SHIFT : DT_FLAGS_ADDRESS_U_SHIFT)) &
                                DT_FLAGS_ADDRESS_FIELD;
            }
            break;
        }
        default:
            break;
        }
        if (read)
            StoreParameterValue(index, &record, &value);
        value.ReleaseOwnedPayload();
    }
    return GR_OK;
}

Genresult DACOM_API CMaterial::LoadFromFileSystem(IFileSystem* fileSystem)
{
    return LoadDeclaredSchema(fileSystem);
}

// Helpers local to this file.
namespace
{
    // Retail: 0x06eb3900
    Genresult WriteMaterialPropertyBytes(IFileSystem* fileSystem, const char* name,
                                         const void* buffer, unsigned long size)
    {
        FileSystemDesc desc;
        desc.Init(name, "FileSystem");
        desc.Implementation = "UTF";
        desc.Access = GENERIC_READ | GENERIC_WRITE;
        desc.Creation = CREATE_ALWAYS;
        const int handle = fileSystem->OpenByDesc(&desc);
        if (handle == NO_FILE_HANDLE)
            return E_FAIL;
        unsigned long bytesWritten;
        const int writeResult = fileSystem->Write(
            (unsigned long)handle, buffer, size, &bytesWritten, nullptr);
        const bool success = writeResult != 0 && bytesWritten == size;
        fileSystem->CloseFile(handle);
        return success ? GR_OK : E_FAIL;
    }
} // namespace

// Goes on after an error and returns it at the end.
// Retail: 0x06eb1720
Genresult DACOM_API CMaterial::SaveProperties(IFileSystem* fileSystem)
{
    const ShadingPropertyRecord* records;
    const unsigned long count = GetParameterTable(&records);
    IFileSystem* files = fileSystem;
    Genresult result = GR_OK;
    for (unsigned long index = 0; index < count; ++index)
    {
        const ShadingPropertyRecord& record = records[index];
        if ((record.Flags & MATERIAL_PARAM_FLAG_NOT_SAVED) != 0)
            continue;
        ShadingPropertyValue value = {};
        value.Type = record.Current.Type;
        const MaterialParamTarget target = GetParameterAddress(index);
        if (target.IsEmpty())
        {
            value.ReleaseOwnedPayload();
            result = GR_GENERIC;
            continue;
        }
        LoadPropertyValue(target, &value);
        Genresult writeResult = GR_OK;
        switch (value.Type)
        {
        case MATERIAL_PARAM_INTEGER:
            writeResult = WriteMaterialPropertyBytes(files, record.Name, &value.Integer, sizeof(value.Integer));
            break;
        case MATERIAL_PARAM_FLOAT:
        case MATERIAL_PARAM_VECTOR3:
        case MATERIAL_PARAM_VECTOR4:
            writeResult = WriteMaterialPropertyBytes(files, record.Name, value.Floats,
                                                     MaterialParamFloatCount(value.Type) * sizeof(float));
            break;
        case MATERIAL_PARAM_STRING:
        case MATERIAL_PARAM_TEXTURE_NAME:
            writeResult = WriteMaterialPropertyBytes(files, record.Name, value.Text,
                (unsigned long)(std::strlen(value.Text) + 1));
            break;
        case MATERIAL_PARAM_WRAP_MODE:
        case MATERIAL_PARAM_ADDRESS_MODE:
        {
            unsigned long packed = 0;
            ReadUtfValue(files, record.Name, &packed);
            if (value.Type == MATERIAL_PARAM_WRAP_MODE)
                packed = (packed & ~DT_FLAGS_WRAP_MASK) | ((value.Integer << DT_FLAGS_WRAP_SHIFT) & DT_FLAGS_WRAP_MASK);
            else
            {
                const bool v = (record.Flags & MATERIAL_PARAM_FLAG_ADDRESS_U) == 0 &&
                                (record.Flags & MATERIAL_PARAM_FLAG_ADDRESS_V) != 0;
                if (!v)
                    packed = (packed & ~DT_FLAGS_ADDRESS_U_MASK) | (value.Integer & DT_FLAGS_ADDRESS_U_MASK);
                packed = (packed & ~DT_FLAGS_ADDRESS_V_MASK) |
                         ((value.Integer << DT_FLAGS_ADDRESS_V_SHIFT) & DT_FLAGS_ADDRESS_V_MASK);
            }
            writeResult = WriteMaterialPropertyBytes(files, record.Name, &packed, sizeof(packed));
            break;
        }
        default:
            // Other types are not saved.
            break;
        }
        if (writeResult < 0)
            result = GR_GENERIC;
        value.ReleaseOwnedPayload();
    }
    return result;
}
