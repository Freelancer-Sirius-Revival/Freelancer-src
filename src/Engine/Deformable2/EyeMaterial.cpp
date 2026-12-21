// The EyeMaterial implementation: parameter table and values, texture and colour state, setup,
// bind and submit of the material, and its factory registration.
//
// Retail: Deformable2.dll, EyeMaterial.

#include "EyeMaterial.h"
#include "DeformMath.h"
#include "Render/PixelFormat.h"

#include <cstdint>
#include <cstring>
#include <cmath>
#include <new>

// Helpers local to this file.
namespace
{
    const char* const TEXTURE_NAME_NONE = "(None)";
    const float PARAM_ZEROS[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    const float PARAM_ONES[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    // FLT_EPSILON, the slack of ValueWithinDeclaredRange's range test.
    const float PARAM_RANGE_SLACK = 1.1920928955078125e-07f;
    // The dead zone of the eye UV offset (a double).
    const double EYE_UV_DEAD_ZONE = 1.0e-4;

    constexpr int NO_PLAYBACK_GROUP = -1;
    constexpr size_t MATERIAL_NAME_CAPACITY = 64;
    constexpr unsigned int EYE_BASE_RENDER_FLAGS = 0x8u;
    constexpr unsigned long TEXTURE_WRAP_FIRST_COORD_SET = 4;
    constexpr unsigned long ADDRESS_MODE_CLAMP = D3DTADDRESS_CLAMP - D3DTADDRESS_WRAP;

    // Dt_flags stores U and V in two bits each, then four bits for the wrap mode.
    enum AddressAxis
    {
        ADDRESS_U = 0,
        ADDRESS_V = 1,
    };
    constexpr unsigned long ADDRESS_MASK = 0x3;
    constexpr unsigned int ADDRESS_V_SHIFT = 2;
    constexpr unsigned int WRAP_SHIFT = 4;
    constexpr unsigned long WRAP_MASK = 0xF;

    // Each texture coordinate format uses two bits in the high word of the FVF.
    constexpr unsigned long FVF_FIRST_TEX_FORMAT_SHIFT = 16;
    constexpr unsigned long FVF_TEX_FORMAT_BITS = 2;
    constexpr unsigned long FVF_TEX_FORMAT_MASK = 0x3;
    constexpr unsigned long X86_SHIFT_MASK = 31;

    void* DwordToPointer(unsigned long value)
    {
        return (void*)((uintptr_t)value);
    }

    struct ScopedPropertyValue
    {
        ShadingPropertyValue Value = {};

        ~ScopedPropertyValue() { Value.ReleaseOwnedPayload(); }
    };

    // The node's dword, or 0 when the node is missing or shorter.
    unsigned long ReadMaterialDword(IFileSystem* fs, const char* key)
    {
        unsigned long data;
        if (!ReadUtfNode(fs, key, &data, sizeof(data)))
            return 0;
        return data;
    }

    // Hand the caller a complete, null-terminated text node. A failed read leaves outText alone.
    bool ReadMaterialText(IFileSystem* fs, const char* key, char** outText)
    {
        FileSystemDesc desc;
        desc.Init(key, FILE_SYSTEM_NAME);
        bool ok = false;
        const int handle = fs->OpenByDesc(&desc);
        if (handle != (int)NO_FILE_HANDLE)
        {
            const unsigned long size = fs->GetSize((unsigned long)handle, 0);
            char* const block = new (std::nothrow) char[size];
            if (block != nullptr)
            {
                unsigned long got = 0;
                ok = fs->Read((unsigned long)handle, block, size, &got, nullptr) != 0 &&
                     got == size && std::memchr(block, '\0', size) != nullptr;
                if (ok)
                    *outText = block;
                else
                    delete[] block;
            }
            fs->CloseFile((unsigned long)handle);
        }
        return ok;
    }

    // Creates or replaces node key with size bytes from source. True when all of them are
    // written.
    // Retail: 0x066006d0
    bool WriteMaterialNode(IFileSystem* fs, const char* key, const void* source,
                           unsigned long size)
    {
        FileSystemDesc desc;
        desc.Init(key, FILE_SYSTEM_NAME);
        desc.Implementation = "UTF";
        desc.Access = GENERIC_READ | GENERIC_WRITE;
        desc.Creation = CREATE_ALWAYS;
        bool ok = false;
        const int handle = fs->OpenByDesc(&desc);
        if (handle != (int)NO_FILE_HANDLE)
        {
            unsigned long done;
            ok = fs->Write((unsigned long)handle, source, size, &done, nullptr) != 0 &&
                 done == size;
            fs->CloseFile((unsigned long)handle);
        }
        return ok;
    }

    // The low two bits of Dt_flags select U addressing and the next two select V.
    // Retail: 0x065fe590
    unsigned long MaterialAddressModeBits(unsigned long flags, int which)
    {
        if (which == ADDRESS_U)
            return flags & ADDRESS_MASK;
        if (which == ADDRESS_V)
            return (flags >> ADDRESS_V_SHIFT) & ADDRESS_MASK;
        return 0;
    }

    // The pair index a MATERIAL_PARAM_ADDRESS_MODE parameter works on: 0 = U, 1 = V.
    int MaterialAddressModeWhich(unsigned long flags)
    {
        if ((flags & MATERIAL_PARAM_FLAG_ADDRESS_U) != 0)
            return ADDRESS_U;
        if ((flags & MATERIAL_PARAM_FLAG_ADDRESS_V) != 0)
            return ADDRESS_V;
        return ADDRESS_U;
    }
} // namespace

MaterialTextureRow::MaterialTextureRow()
    : Name(nullptr)
    , Handle(NO_PLAYBACK_GROUP)
    , Frame{}
    , WrapMode(TEXTURE_WRAP_FIRST_COORD_SET)
    , AddressU(0)
    , AddressV(0)
    , SingleFrame(0)
{
}

MaterialTextureRow::~MaterialTextureRow()
{
    delete[] Name;
}

// =============================================================================================
// CEyeMaterialImpl
// =============================================================================================

CEyeMaterialImpl::CEyeMaterialImpl()
    : m_Pipeline(nullptr)
    , m_TextureLib(nullptr)
    , m_VertexBufferMgr(nullptr)
    , m_Draw(nullptr)
    , m_Name(nullptr)
    , m_TextureRows(nullptr)
    , m_TextureRowCount(0)
    , m_Translucent(0)
{
    const D3DCOLORVALUE white = {1.0f, 1.0f, 1.0f, 1.0f};
    m_Material = {};
    m_Material.Diffuse = white;
    m_Material.Ambient = white;
}

// Retail: 0x06600a30
CEyeMaterialImpl::~CEyeMaterialImpl()
{
    unsigned long index = 0;
    while (index < m_TextureRowCount)
    {
        MaterialTextureRow* const row = &m_TextureRows[index];
        if (row->Handle != NO_PLAYBACK_GROUP)
        {
            m_TextureLib->DecRefByID(row->Handle);
            row->Handle = NO_PLAYBACK_GROUP;
        }
        index += 1;
    }
    delete[] m_TextureRows; // rows destroyed last to first, then the counted block
    delete[] m_Name;
}

// Borrow the outer component's render interfaces and apply the parameter defaults.
// Retail: 0x065fe1b0
Genresult DACOM_API CEyeMaterialImpl::Initialize(IDAComponent* outer)
{
    if (outer == nullptr)
        return GR_GENERIC;
    if (outer->QueryInterface(IID_ITextureLibraryA, (void**)(&m_TextureLib)) < 0)
        return GR_GENERIC;
    m_TextureLib->Release();
    if (outer->QueryInterface(IID_IRenderPipeline8B, (void**)(&m_Pipeline)) < 0)
        return GR_GENERIC;
    m_Pipeline->Release();
    if (outer->QueryInterface(IID_IRPDraw, (void**)(&m_Draw)) < 0)
        return GR_GENERIC;
    m_Draw->Release();
    if (outer->QueryInterface(IID_IVertexBufferManager,
                              (void**)(&m_VertexBufferMgr)) < 0)
        return GR_GENERIC;
    m_VertexBufferMgr->Release();

    // One texture row per MATERIAL_PARAM_TEXTURE_NAME parameter, then every parameter's default
    // stored through StoreParameterValue.
    ShadingPropertyRecord* table = nullptr;
    const unsigned long count = GetParameterTable((void**)(&table));
    m_TextureRowCount = 0;
    unsigned long index = 0;
    while (index < count)
    {
        if (table[index].Current.Type == MATERIAL_PARAM_TEXTURE_NAME)
            m_TextureRowCount += 1;
        index += 1;
    }
    if (m_TextureRowCount != 0)
        m_TextureRows = new (std::nothrow) MaterialTextureRow[m_TextureRowCount];
    index = 0;
    while (index < count)
    {
        StoreParameterValue(index, &table[index], &table[index].Current);
        index += 1;
    }
    return GR_OK;
}

// Apply readable properties in table order. Failed reads leave the previous values in place.
// Retail: 0x065fe320
Genresult DACOM_API CEyeMaterialImpl::LoadFromFileSystem(IFileSystem* fileSystem)
{
    IFileSystem* const fs = fileSystem;
    ShadingPropertyRecord* table = nullptr;
    const unsigned long count = GetParameterTable((void**)(&table));
    unsigned long index = 0;
    while (index < count)
    {
        ShadingPropertyRecord* const entry = &table[index];
        if ((entry->Flags & MATERIAL_PARAM_FLAG_NOT_SAVED) == 0)
        {
            ScopedPropertyValue property;
            ShadingPropertyValue& cell = property.Value;
            cell.Type = entry->Current.Type;
            // A value whose node is missing or short is not stored.
            bool store = true;
            switch (cell.Type)
            {
            case MATERIAL_PARAM_INTEGER:
                store = ReadUtfNode(fs, entry->Name, &cell.Integer, sizeof(cell.Integer));
                break;
            case MATERIAL_PARAM_FLOAT:
            case MATERIAL_PARAM_VECTOR3:
            case MATERIAL_PARAM_VECTOR4:
                store = ReadUtfNode(fs, entry->Name, cell.Floats,
                                    MaterialParamFloatCount(cell.Type) * sizeof(float));
                break;
            case MATERIAL_PARAM_STRING:
            case MATERIAL_PARAM_TEXTURE_NAME:
            {
                char* text;
                store = ReadMaterialText(fs, entry->Name, &text);
                if (store)
                {
                    cell.AssignText(cell.Type, text);
                    delete[] text;
                }
                break;
            }
            case MATERIAL_PARAM_WRAP_MODE:
            {
                unsigned long raw;
                store = ReadUtfNode(fs, entry->Name, &raw, sizeof(raw));
                if (store)
                    cell.Integer = (raw >> WRAP_SHIFT) & WRAP_MASK;
                break;
            }
            case MATERIAL_PARAM_ADDRESS_MODE:
            {
                unsigned long raw;
                store = ReadUtfNode(fs, entry->Name, &raw, sizeof(raw));
                if (store)
                    cell.Integer = MaterialAddressModeBits(raw,
                                                            MaterialAddressModeWhich(entry->Flags));
                break;
            }
            default:
                break;
            }
            if (store)
                StoreParameterValue(index, entry, &cell);
        }
        index += 1;
    }
    return GR_OK;
}

// Helpers local to this file.
namespace
{
    // Writes cell to the node of entry. A wrap or address mode replaces only its bits of the
    // stored Dt_flags word, which is read first (0 when missing). True when the write succeeds
    // or the type writes nothing.
    bool WriteValue(IFileSystem* fs, const ShadingPropertyRecord* entry,
                    const ShadingPropertyValue& cell)
    {
        switch (cell.Type)
        {
        case MATERIAL_PARAM_INTEGER:
            return WriteMaterialNode(fs, entry->Name, &cell.Integer, sizeof(cell.Integer));
        case MATERIAL_PARAM_FLOAT:
        case MATERIAL_PARAM_VECTOR3:
        case MATERIAL_PARAM_VECTOR4:
            return WriteMaterialNode(fs, entry->Name, cell.Floats,
                                     MaterialParamFloatCount(cell.Type) * sizeof(float));
        case MATERIAL_PARAM_STRING:
        case MATERIAL_PARAM_TEXTURE_NAME:
        {
            const char* text = cell.Text;
            if (text == nullptr)
                text = cell.Type == MATERIAL_PARAM_TEXTURE_NAME ? TEXTURE_NAME_NONE : "";
            return WriteMaterialNode(fs, entry->Name, text, (unsigned long)(std::strlen(text) + 1));
        }
        case MATERIAL_PARAM_WRAP_MODE:
        {
            unsigned long raw = ReadMaterialDword(fs, entry->Name);
            raw ^= ((cell.Integer << WRAP_SHIFT) ^ raw) & (WRAP_MASK << WRAP_SHIFT);
            return WriteMaterialNode(fs, entry->Name, &raw, sizeof(raw));
        }
        case MATERIAL_PARAM_ADDRESS_MODE:
        {
            // Pair 0 (U) writes bits 0..1 and then bits 2..3 as well; pair 1 writes bits 2..3.
            unsigned long raw = ReadMaterialDword(fs, entry->Name);
            const int which = MaterialAddressModeWhich(entry->Flags);
            const unsigned long mode = cell.Integer;
            if (which == ADDRESS_U)
                raw ^= (raw ^ mode) & ADDRESS_MASK;
            raw ^= ((mode << ADDRESS_V_SHIFT) ^ raw) & (ADDRESS_MASK << ADDRESS_V_SHIFT);
            return WriteMaterialNode(fs, entry->Name, &raw, sizeof(raw));
        }
        default:
            return true;
        }
    }
} // namespace

// Write each property independently, preserving unrelated bits of the shared Dt_flags word.
// Continue after a failed write and report failure at the end.
// Retail: 0x065fe680
Genresult DACOM_API CEyeMaterialImpl::SaveProperties(IFileSystem* fileSystem)
{
    IFileSystem* const fs = fileSystem;
    ShadingPropertyRecord* table = nullptr;
    const unsigned long count = GetParameterTable((void**)(&table));
    Genresult result = GR_OK;
    unsigned long index = 0;
    while (index < count)
    {
        const ShadingPropertyRecord* const entry = &table[index];
        if ((entry->Flags & MATERIAL_PARAM_FLAG_NOT_SAVED) == 0)
        {
            ScopedPropertyValue property;
            ShadingPropertyValue& cell = property.Value;
            cell.Type = entry->Current.Type;
            const MaterialParamTarget target = GetParameterAddress(index);
            if (target.IsEmpty())
                result = GR_GENERIC;
            else
            {
                cell.ReadFrom(target);
                if (!WriteValue(fs, entry, cell))
                    result = GR_GENERIC;
            }
        }
        index += 1;
    }
    return result;
}

// Check the pipeline with the material bound, without a face group's UV transform.
// Retail: 0x065fe960
Genresult DACOM_API CEyeMaterialImpl::ApplyVerify(void* /*Context*/, float /*Extra*/)
{
    Setup();
    Bind(nullptr);
    const Genresult result = m_Pipeline->VerifyState();
    Teardown(nullptr);
    return result;
}

// Refresh animated textures only. Setup caches single-frame textures.
// Retail: 0x065fe9a0
Genresult DACOM_API CEyeMaterialImpl::ResolveTextures(float /*Delta*/)
{
    unsigned long index = 0;
    while (index < m_TextureRowCount)
    {
        MaterialTextureRow* const row = &m_TextureRows[index];
        if (row->Handle == NO_PLAYBACK_GROUP)
            row->Frame.Handle = 0;
        else if (row->SingleFrame == 0)
            m_TextureLib->GetFrame(row->Handle, TEXTURE_FRAME_CURRENT, &row->Frame);
        index += 1;
    }
    return GR_OK;
}

// Helpers local to this file.
namespace
{
    // A non-null diffuse stream in the context's SourceVertices turns D3DRS_COLORVERTEX on around
    // the draw.
    bool ContextHasDiffuseStream(const MaterialSubmitContext* context)
    {
        if (context == nullptr)
            return false;
        const RpVertexSrcDesc* const source = context->SourceVertices;
        return source != nullptr && source->Diffuse.Base != nullptr;
    }
} // namespace

// Retail: 0x06600af0
Genresult DACOM_API CEyeMaterialImpl::Bind(MaterialSubmitContext* context)
{
    m_Pipeline->SetMaterial(&m_Material);
    if (ContextHasDiffuseStream(context))
        m_Pipeline->SetRenderState(D3DRS_COLORVERTEX, TRUE);
    return GR_OK;
}

// Retail: 0x06600b40
Genresult DACOM_API CEyeMaterialImpl::Teardown(MaterialSubmitContext* context)
{
    if (ContextHasDiffuseStream(context))
        m_Pipeline->SetRenderState(D3DRS_COLORVERTEX, FALSE);
    return GR_OK;
}

// Try the bound buffers first when requested, then the supplied vertex buffer, then a
// copy of the source vertices in temporary vertex memory.
// Retail: 0x065fea00
Genresult DACOM_API CEyeMaterialImpl::Submit(MaterialSubmitContext* context, unsigned long primType,
                                          unsigned long start, unsigned long count,
                                          unsigned long ibStart, unsigned long indexSpan,
                                          unsigned long flags)
{
    MaterialSubmitContext* const ctx = context;
    Genresult result;
    if ((flags & MATERIAL_SUBMIT_USE_BUFFERS) != 0)
    {
        // Draws with the index buffer scratch bias.
        result = m_Draw->DrawIndexedPrimitive(primType, start, count, ctx->IndexScratch->Bias + ibStart,
                                            indexSpan);
        if (result >= 0)
            return result;
    }
    result = GR_GENERIC;
    if (ctx->VertexListing != nullptr)
    {
        result = m_Pipeline->DrawIndexedPrimitiveVB(primType, ctx->VertexListing->VertexBuffer,
                                                  ctx->VertexListing->BaseVertex + start, count,
                                                  ctx->Indices + ibStart, indexSpan, 0);
    }
    if (result >= 0)
        return result;

    // Copy the vertices through the VB manager and draw from its buffer.
    const RpVertexSrcDesc* const source = ctx->SourceVertices;
    if (source == nullptr || count == 0 || indexSpan == 0)
        return result;
    VertexMemoryLock lock;
    result = m_VertexBufferMgr->LockVertexMemory(source->SrcFvf, count, &lock);
    if (result < 0)
        return result;

    // The vertex stride from the locked FVF.
    const unsigned long fvf = lock.Listing.Fvf;
    unsigned long positionBytes = 0;
    if ((fvf & D3DFVF_XYZB4) == D3DFVF_XYZB4)
        positionBytes = 7 * sizeof(float);
    else if ((fvf & D3DFVF_XYZRHW) == D3DFVF_XYZRHW)
        positionBytes = 4 * sizeof(float);
    else if ((fvf & D3DFVF_XYZ) == D3DFVF_XYZ)
        positionBytes = 3 * sizeof(float);
    const unsigned long normalBytes = (fvf & D3DFVF_NORMAL) != 0 ? 3 * sizeof(float) : 0u;
    unsigned long colorBytes = (fvf & D3DFVF_DIFFUSE) != 0 ? sizeof(D3DCOLOR) : 0u;
    if ((fvf & D3DFVF_SPECULAR) != 0)
        colorBytes += sizeof(D3DCOLOR);
    unsigned long texBytes = 0;
    unsigned long texCount = (fvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
    unsigned long shift = FVF_FIRST_TEX_FORMAT_SHIFT;
    while (texCount > 0)
    {
        // The shift count is masked to five bits, as on x86.
        switch ((fvf >> (shift & X86_SHIFT_MASK)) & FVF_TEX_FORMAT_MASK)
        {
        case D3DFVF_TEXTUREFORMAT2:
            texBytes += 2 * sizeof(float);
            break;
        case D3DFVF_TEXTUREFORMAT3:
            texBytes += 3 * sizeof(float);
            break;
        case D3DFVF_TEXTUREFORMAT4:
            texBytes += 4 * sizeof(float);
            break;
        case D3DFVF_TEXTUREFORMAT1:
            texBytes += sizeof(float);
            break;
        }
        shift += FVF_TEX_FORMAT_BITS;
        texCount -= 1;
    }
    const unsigned long stride = texBytes + colorBytes + normalBytes + positionBytes;

    m_VertexBufferMgr->CopyVertexData((unsigned char*)lock.Vertices - stride * start, fvf, source, start, count);
    m_VertexBufferMgr->UnlockVertexMemory(&lock);
    return m_Pipeline->DrawIndexedPrimitiveVB(primType, lock.Listing.VertexBuffer, lock.Listing.BaseVertex, count,
                                            ctx->Indices + ibStart, indexSpan, 0);
}

// Keep a lower-case copy of at most 63 characters.
// Retail: 0x065fec10
Genresult DACOM_API CEyeMaterialImpl::SetName(const char* name)
{
    delete[] m_Name;
    m_Name = nullptr;
    if (name == nullptr)
        return GR_OK;
    size_t size = std::strlen(name) + 1;
    if (size > MATERIAL_NAME_CAPACITY)
        size = MATERIAL_NAME_CAPACITY;
    m_Name = new char[size];
    std::strncpy(m_Name, name, size);
    m_Name[size - 1] = '\0';
    _strlwr(m_Name);
    return GR_OK;
}

// Retail: 0x065fec80
Genresult DACOM_API CEyeMaterialImpl::GetName(char* out, unsigned long size)
{
    if (m_Name == nullptr)
        return GR_GENERIC;
    std::strncpy(out, m_Name, size);
    out[size - 1] = '\0';
    return GR_OK;
}

// Retail: 0x065fecc0
Genresult DACOM_API CEyeMaterialImpl::CopyClassName(char* out, unsigned long size)
{
    // ClassName is called twice.
    if (ClassName() == nullptr)
        return GR_GENERIC;
    std::strncpy(out, ClassName(), size);
    out[size - 1] = '\0';
    return GR_OK;
}

// Retail: 0x065fed00
Genresult DACOM_API CEyeMaterialImpl::GetPassCount(int* out)
{
    *out = 1;
    return GR_OK;
}

// Retail: 0x065fed10
Genresult DACOM_API CEyeMaterialImpl::GetParameterCount(unsigned long* outCount)
{
    *outCount = GetParameterTable(nullptr);
    return GR_OK;
}

// Retail: 0x065fed30
Genresult DACOM_API CEyeMaterialImpl::GetParameterDescriptor(unsigned long index, void* outDesc)
{
    ShadingPropertyRecord* table = nullptr;
    if (GetParameterTable((void**)(&table)) <= index)
        return GR_GENERIC;
    const ShadingPropertyRecord* const entry = &table[index];
    ShadingPropertyRecord* const out = static_cast<ShadingPropertyRecord*>(outDesc);
    if (out == entry)
        return GR_OK;

    out->Flags = entry->Flags;
    out->Name = entry->Name;
    out->Description = entry->Description;
    out->Metadata = entry->Metadata;
    out->Current.CopyFrom(&entry->Current);
    out->Minimum.CopyFrom(&entry->Minimum);
    out->Maximum.CopyFrom(&entry->Maximum);
    return GR_OK;
}

// Retail: 0x065ff060
Genresult DACOM_API CEyeMaterialImpl::GetParameterValue(unsigned long index, void* outDesc)
{
    // outDesc is one value cell: retyped to the parameter's type (old value cleared by its old
    // type), then filled from GetParameterAddress.
    ShadingPropertyRecord* table = nullptr;
    if (GetParameterTable((void**)(&table)) <= index)
        return GR_GENERIC;
    ShadingPropertyValue* const out = static_cast<ShadingPropertyValue*>(outDesc);
    out->SetType(table[index].Current.Type);
    const MaterialParamTarget target = GetParameterAddress(index);
    if (target.IsEmpty())
        return GR_GENERIC;
    out->ReadFrom(target);
    return GR_OK;
}

// Report validation failures only. The return value of StoreParameterValue is ignored.
// Retail: 0x065ff1f0
Genresult DACOM_API CEyeMaterialImpl::SetParameterValue(unsigned long index, void* value)
{
    ShadingPropertyRecord* table = nullptr;
    if (GetParameterTable((void**)(&table)) <= index)
        return GR_GENERIC;
    if (!ValueWithinDeclaredRange(index, &table[index], value))
        return GR_GENERIC;
    StoreParameterValue(index, &table[index], value);
    return GR_OK;
}

// Retail: 0x06600ba0
Genresult __thiscall CEyeMaterialImpl::InitializeFromDescriptor(void* /*desc*/)
{
    return GR_OK;
}

// Retail: 0x06600ba0
Genresult __thiscall CEyeMaterialImpl::ApplyInitialRenderStates(void* /*param1*/)
{
    return GR_OK;
}

// Diffuse opacity takes precedence. At full opacity a one-bit alpha texture stays opaque.
Genresult CEyeMaterialImpl::UpdateTranslucency()
{
    m_Translucent = m_Material.Diffuse.a < 1.0f ? 1 : 0;
    if (m_Translucent != 0)
        return 1;
    // PixelFormatFromD3D(D3DFMT_UNKNOWN) is the result when the frame is 0.
    Genresult result = PixelFormatFromD3D(D3DFMT_UNKNOWN);
    if (m_TextureRows[0].Frame.Handle == 0)
        return result;
    int format;
    result = m_Pipeline->GetTextureFormat(DwordToPointer(m_TextureRows[0].Frame.Handle), &format);
    if (result < 0)
        return result;
    const bool oneBitAlpha = PixelFormatGetDesc(format)->Alpha.Bits == 1;
    if ((format < TEXTURE_FORMAT_DXT1 || format > TEXTURE_FORMAT_DXT5) &&
        (unsigned char)(PixelFormatGetDesc(format)->HasAlpha) == 0)
    {
        m_Translucent = 0;
        return 0;
    }
    if (oneBitAlpha)
    {
        m_Translucent = 0;
        return 0;
    }
    m_Translucent = 1;
    return 1;
}

// Create each replacement playback group before releasing its predecessor, then check alpha.
// Retail: 0x065ff250
Genresult __thiscall CEyeMaterialImpl::Setup()
{
    char message[0x2000];
    unsigned long index = 0;
    while (index < m_TextureRowCount)
    {
        MaterialTextureRow* const row = &m_TextureRows[index];
        ITextureLibrary2* const library = m_TextureLib;
        const int oldHandle = row->Handle;
        row->Frame.Handle = 0;
        bool verified = true;
        row->Handle = NO_PLAYBACK_GROUP;
        row->SingleFrame = 1;
        if (row->Name != nullptr)
        {
            NameKey query;
            query.Name = row->Name;
            query.CRC = DACOM_CRC::GetCRC32(row->Name);
            void* texture;
            if (library->FindTextureByCRC(&query, &texture) < 0)
            {
                verified = std::strcmp(row->Name, TEXTURE_NAME_NONE) == 0;
            }
            else
            {
                int frameCount;
                library->GetFrameCount(texture, &frameCount);
                row->SingleFrame = frameCount == 1 ? 1 : 0;
                if (library->CreatePlaybackGroup(texture, &row->Handle) >= 0 &&
                    row->SingleFrame != 0)
                    library->GetFrame(row->Handle, 0, &row->Frame);
                library->ReleaseTextureRecord(texture);
            }
        }
        if (oldHandle != NO_PLAYBACK_GROUP)
            library->DecRefByID(oldHandle);
        if (!verified)
        {
            g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s", __FILE__, __LINE__,
                  FormatFdumpText(message, "texture verify failed: %s: %s", m_Name, row->Name));
        }
        index += 1;
    }
    return UpdateTranslucency();
}

// Only float and vector components have range checks. NaNs pass both comparisons.
// Retail: 0x065ff470
bool __thiscall CEyeMaterialImpl::ValueWithinDeclaredRange(unsigned long /*Index*/, void* entry,
                                                        void* value)
{
    const ShadingPropertyRecord* const desc = static_cast<const ShadingPropertyRecord*>(entry);
    const ShadingPropertyValue* const cell = static_cast<const ShadingPropertyValue*>(value);
    if (cell->Type != desc->Current.Type)
        return false;
    const unsigned long components = MaterialParamFloatCount(cell->Type);
    const float* const minimum = desc->Minimum.Floats;
    const float* const maximum = desc->Maximum.Floats;
    const float* const candidate = cell->Floats;
    unsigned long component = 0;
    while (component < components)
    {
        const double test = (double)(candidate[component]);
        if ((double)(maximum[component]) + (double)PARAM_RANGE_SLACK <= test)
            return false;
        if ((double)(minimum[component]) - (double)PARAM_RANGE_SLACK >= test)
            return false;
        component += 1;
    }
    return true;
}

// A diffuse colour change also replaces ambient. An opacity change updates blending.
// Retail: 0x065ff550
Genresult __thiscall CEyeMaterialImpl::StoreParameterValue(unsigned long index, void* entry,
                                                        void* value)
{
    const ShadingPropertyValue* const cell = static_cast<const ShadingPropertyValue*>(value);
    const MaterialParamTarget target = GetParameterAddress(index);
    switch (cell->Type)
    {
    case MATERIAL_PARAM_INTEGER:
    case MATERIAL_PARAM_WRAP_MODE:
    case MATERIAL_PARAM_ADDRESS_MODE:
    case MATERIAL_PARAM_UNKNOWN_10:
        if (unsigned long* integer = target.Integer())
            *integer = cell->Integer;
        break;
    case MATERIAL_PARAM_FLOAT:
    case MATERIAL_PARAM_VECTOR3:
    case MATERIAL_PARAM_VECTOR4:
        target.StoreFloats(cell->Floats, MaterialParamFloatCount(cell->Type));
        break;
    case MATERIAL_PARAM_STRING:
    case MATERIAL_PARAM_TEXTURE_NAME:
        if (char** text = target.Text())
        {
            delete[] *text;
            *text = nullptr;
            if (cell->Text != nullptr)
            {
                const size_t length = std::strlen(cell->Text) + 1;
                *text = new char[length];
                std::memcpy(*text, cell->Text, length);
            }
        }
        break;
    case MATERIAL_PARAM_COMPONENT:
        if (IDAComponent** slot = target.Component())
        {
            IDAComponent* const old = *slot;
            IDAComponent* const component = cell->Component;
            *slot = component;
            if (component != nullptr)
                component->AddRef();
            if (old != nullptr)
                old->Release();
        }
        break;
    default:
        break;
    }

    const char* const key = (static_cast<const ShadingPropertyRecord*>(entry))->Name;
    if (key[0] == 'D' && key[1] == 'c' && key[2] == '\0')
    {
        m_Material.Ambient = m_Material.Diffuse;
        return GR_OK;
    }
    if (key[0] == 'O' && key[1] == 'c' && key[2] == '\0')
        return UpdateTranslucency();
    return GR_OK;
}

// Retail: 0x06600b80
unsigned long __thiscall CEyeMaterialImpl::GetParameterTable(void** outBase)
{
    // No table.
    if (outBase != nullptr)
        *outBase = nullptr;
    return 0;
}

// Retail: 0x06600ba0
MaterialParamTarget __thiscall CEyeMaterialImpl::GetParameterAddress(unsigned long /*Index*/)
{
    return {};
}

// =============================================================================================
// CEyeMaterialInner
// =============================================================================================

// Constants local to this file.
namespace
{
    // No entry is indirect.
    const InterfaceEntry EYE_MATERIAL_INTERFACES[] = {
        {IID_IMaterial, 0},
        {nullptr, 0}};
} // namespace

// Retail: 0x06600910
Genresult DACOM_API CEyeMaterialInner::QueryInterface(const char* iid, void** out)
{
    return QueryInterfaceTable(m_Owner, EYE_MATERIAL_INTERFACES, iid, out);
}

// Retail: 0x065fe060
unsigned long DACOM_API CEyeMaterialInner::AddRef()
{
    m_RefCount += 1;
    return m_RefCount;
}

// Reaching 0 re-arms the count to 1 and deletes the owner.
// Retail: 0x066009d0
unsigned long DACOM_API CEyeMaterialInner::Release()
{
    if (m_RefCount > 0)
        m_RefCount -= 1;
    if (m_RefCount != 0)
        return m_RefCount;
    m_RefCount = 1;
    delete m_Owner;
    return 0;
}

// =============================================================================================
// CEyeMaterial
// =============================================================================================

// Bind's fixed stage and render states: {state, value} pairs ended by state 0.
// Types and helpers local to this file.
namespace
{
    struct StateValue
    {
        int State;
        int Value;
    };

    // Stage 0 texture-stage states.
    const StateValue EYE_STAGE0_STATES[] = {
        {D3DTSS_COLOROP, D3DTOP_MODULATE},
        {D3DTSS_COLORARG1, D3DTA_TEXTURE},
        {D3DTSS_COLORARG2, D3DTA_DIFFUSE},
        {D3DTSS_ALPHAOP, D3DTOP_MODULATE},
        {D3DTSS_ALPHAARG1, D3DTA_TEXTURE},
        {D3DTSS_ALPHAARG2, D3DTA_DIFFUSE},
        {0, 0}
    };
    // Stage 1.
    const StateValue EYE_STAGE1_STATES[] = {
        {D3DTSS_COLOROP, D3DTOP_DISABLE},
        {D3DTSS_COLORARG1, D3DTA_TEXTURE},
        {D3DTSS_COLORARG2, D3DTA_CURRENT},
        {D3DTSS_ALPHAOP, D3DTOP_DISABLE},
        {D3DTSS_ALPHAARG1, D3DTA_TEXTURE},
        {D3DTSS_ALPHAARG2, D3DTA_CURRENT},
        {0, 0}
    };
    // Render states when translucent.
    const StateValue EYE_BLEND_STATES[] = {
        {D3DRS_LIGHTING, TRUE},
        {D3DRS_SPECULARENABLE, FALSE},
        {D3DRS_ALPHABLENDENABLE, TRUE},
        {D3DRS_SRCBLEND, D3DBLEND_SRCALPHA},
        {D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA},
        {0, 0}
    };
    // Render states when opaque.
    const StateValue EYE_OPAQUE_STATES[] = {
        {D3DRS_LIGHTING, TRUE},
        {D3DRS_SPECULARENABLE, FALSE},
        {D3DRS_ALPHABLENDENABLE, FALSE},
        {0, 0}
    };

    // Test both offsets against the dead zone before clamping. Only U rounds to float first.
    bool EyeUVClampPair(const UVDeformRecord* record, const Vector* in, float* outU,
                        float* outV)
    {
        float u = (float)((double)record->BoneXToU * in->x * record->PlaneDistance);
        double v = (double)in->y * record->BoneYToV * record->PlaneDistance;
        if (!(std::fabs((double)u) > EYE_UV_DEAD_ZONE) && !(std::fabs(v) > EYE_UV_DEAD_ZONE))
            return false;
        if (u < record->MinDu)
            u = record->MinDu;
        else if (u > record->MaxDu)
            u = record->MaxDu;
        if (v < record->MinDv)
            v = record->MinDv;
        else if (v > record->MaxDv)
            v = record->MaxDv;
        *outU = u;
        *outV = (float)v;
        return true;
    }
} // namespace

CEyeMaterial::CEyeMaterial()
    : m_Controlling(nullptr)
{
    m_Inner.Init(this);
}

// Retail: 0x06600a00
Genresult DACOM_API CEyeMaterial::QueryInterface(const char* iid, void** out)
{
    return m_Controlling->QueryInterface(iid, out);
}

// Retail: 0x06600a10
unsigned long DACOM_API CEyeMaterial::AddRef()
{
    return m_Controlling->AddRef();
}

// Retail: 0x06600a20
unsigned long DACOM_API CEyeMaterial::Release()
{
    return m_Controlling->Release();
}

// Translate the first texture using the eye bone's Z axis in parent space. Count only
// transforms that exceed the dead zone.
// Retail: 0x065fff20
Genresult DACOM_API CEyeMaterial::Bind(MaterialSubmitContext* context)
{
    MaterialSubmitContext* const ctx = context;
    m_Pipeline->SetMaterial(&m_Material);
    if (ContextHasDiffuseStream(ctx))
        m_Pipeline->SetRenderState(D3DRS_COLORVERTEX, TRUE);

    // The first texture row on stage 0: its wrap mode less 4 (0 below 4), the address modes
    // plus 1.
    IRenderPipeline* const stagePipeline = m_Pipeline;
    const MaterialTextureRow* const row = m_TextureRows;
    stagePipeline->SetTextureStageTexture(0, DwordToPointer(row->Frame.Handle));
    stagePipeline->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX,
        (int)(row->WrapMode >= TEXTURE_WRAP_FIRST_COORD_SET ? row->WrapMode - TEXTURE_WRAP_FIRST_COORD_SET : 0));
    stagePipeline->SetTextureStageState(0, D3DTSS_ADDRESSU, (int)(row->AddressU + 1));
    stagePipeline->SetTextureStageState(0, D3DTSS_ADDRESSV, (int)(row->AddressV + 1));

    IRenderPipeline* listPipeline = m_Pipeline;
    for (const StateValue* state = EYE_STAGE0_STATES; state->State != 0; ++state)
        listPipeline->SetTextureStageState(0, state->State, state->Value);
    listPipeline = m_Pipeline;
    for (const StateValue* state = EYE_STAGE1_STATES; state->State != 0; ++state)
        listPipeline->SetTextureStageState(1, state->State, state->Value);
    listPipeline = m_Pipeline;
    const StateValue* const renderStates = m_Translucent != 0 ? EYE_BLEND_STATES : EYE_OPAQUE_STATES;
    for (const StateValue* state = renderStates; state->State != 0; ++state)
        listPipeline->SetRenderState((D3DRENDERSTATETYPE)state->State, state->Value);

    if (ctx == nullptr)
        return GR_OK;
    UVDeformBinding* const binding = static_cast<UVDeformBinding*>(ctx->MaterialContext);
    if (binding == nullptr || binding->Record == nullptr)
        return GR_OK;
    const CBoneRuntime* const bone = binding->Bone;
    const Transform* const boneLocal =
        &bone->LocalTransform;
    Vector axis = {boneLocal->rotation.e[0][2], boneLocal->rotation.e[1][2], boneLocal->rotation.e[2][2]};
    const InstanceIndex parent = g_Engine->GetInstanceParent(bone->Instance);
    if (parent != INVALID_INSTANCE_INDEX)
    {
        const Matrix* const orientation = g_Engine->GetInstanceOrientation(parent);
        Vector inParent;
        MathTransformVec3(&inParent, orientation, &axis);
        axis = inParent;
    }
    float u;
    float v;
    if (!EyeUVClampPair(binding->Record, &axis, &u, &v))
        return GR_OK;
    const float transform[16] = {
        1.0f, 0.0f, u,    0.0f,
        0.0f, 1.0f, v,    0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f};
    m_Pipeline->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2);
    m_Pipeline->SetTextureStageTransform(0, transform);
    binding->EyeUVTransformCount += 1;
    return GR_OK;
}

// Disable the eye transform after each group, even when Bind skipped the offset.
// Retail: 0x06600270
Genresult DACOM_API CEyeMaterial::Teardown(MaterialSubmitContext* context)
{
    if (context == nullptr)
        return GR_OK;
    m_Pipeline->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    if (ContextHasDiffuseStream(context))
        m_Pipeline->SetRenderState(D3DRS_COLORVERTEX, FALSE);
    return GR_OK;
}

// Retail: 0x065ffef0
Genresult DACOM_API CEyeMaterial::GetRenderFlags(unsigned long* out)
{
    *out = m_Translucent != 0 ? (EYE_BASE_RENDER_FLAGS | MATERIAL_RENDER_TRANSLUCENT) : EYE_BASE_RENDER_FLAGS;
    return GR_OK;
}

// Retail: 0x065fff10
const char* __thiscall CEyeMaterial::ClassName()
{
    return EYE_MATERIAL_NAME;
}

namespace
{
    struct EyeParameterTable
    {
        ShadingPropertyRecord Entries[EYE_MATERIAL_PARAM_COUNT] = {};

        EyeParameterTable()
        {
            SetFloats(EYE_MATERIAL_AMBIENT, "Ac", "Ambient Color", MATERIAL_PARAM_VECTOR3, PARAM_ONES);
            SetFloats(EYE_MATERIAL_DIFFUSE, "Dc", "Diffuse Color", MATERIAL_PARAM_VECTOR3, PARAM_ONES);
            SetFloats(EYE_MATERIAL_EMISSIVE, "Ec", "Emissive Color", MATERIAL_PARAM_VECTOR3, PARAM_ZEROS);
            SetFloats(EYE_MATERIAL_SPECULAR, "Sc", "Specular Color", MATERIAL_PARAM_VECTOR3, PARAM_ZEROS);
            SetFloats(EYE_MATERIAL_SPECULAR_POWER, "Sp", "Specular Power", MATERIAL_PARAM_FLOAT, PARAM_ZEROS);
            SetFloats(EYE_MATERIAL_OPACITY, "Oc", "Opacity ", MATERIAL_PARAM_FLOAT, PARAM_ONES);

            auto& texture = SetRow(EYE_MATERIAL_TEXTURE_NAME, "Dt_name", "Texture Name");
            texture.Current.AssignText(MATERIAL_PARAM_TEXTURE_NAME, TEXTURE_NAME_NONE);
            texture.Minimum.SetType(MATERIAL_PARAM_TEXTURE_NAME);
            texture.Maximum.SetType(MATERIAL_PARAM_TEXTURE_NAME);

            SetMode(EYE_MATERIAL_TEXTURE_WRAP, "Texture Wrap Mode", MATERIAL_PARAM_WRAP_MODE,
                    TEXTURE_WRAP_FIRST_COORD_SET, 0);
            SetMode(EYE_MATERIAL_TEXTURE_ADDRESS_U, "Texture U Address Mode", MATERIAL_PARAM_ADDRESS_MODE,
                    ADDRESS_MODE_CLAMP, MATERIAL_PARAM_FLAG_ADDRESS_U);
            SetMode(EYE_MATERIAL_TEXTURE_ADDRESS_V, "Texture V Address Mode", MATERIAL_PARAM_ADDRESS_MODE,
                    ADDRESS_MODE_CLAMP, MATERIAL_PARAM_FLAG_ADDRESS_V);
        }

        ~EyeParameterTable()
        {
            for (unsigned int i = EYE_MATERIAL_PARAM_COUNT; i != 0; --i)
            {
                auto& row = Entries[i - 1];
                row.Maximum.ReleaseOwnedPayload();
                row.Minimum.ReleaseOwnedPayload();
                row.Current.ReleaseOwnedPayload();
            }
        }

        ShadingPropertyRecord& SetRow(EyeMaterialParam index, const char* key, const char* label)
        {
            auto& row = Entries[index];
            row.Name = key;
            row.Description = label;
            row.Metadata = "";
            return row;
        }

        void SetFloats(EyeMaterialParam index, const char* key, const char* label,
                       MaterialParamType type, const float* current)
        {
            auto& row = SetRow(index, key, label);
            row.Current.AssignFloats(type, current);
            row.Minimum.AssignFloats(type, PARAM_ZEROS);
            row.Maximum.AssignFloats(type, PARAM_ONES);
        }

        // Wrap and both address modes share one file key.
        void SetMode(EyeMaterialParam index, const char* label, MaterialParamType type,
                     unsigned long current, unsigned long flags)
        {
            auto& row = SetRow(index, "Dt_flags", label);
            row.Flags = flags;
            row.Current.AssignInteger(type, current);
            row.Minimum.AssignInteger(type, 0);
            row.Maximum.AssignInteger(type, 0);
        }
    };
} // namespace

// Retail: 0x065ff750
unsigned long __thiscall CEyeMaterial::GetParameterTable(void** outBase)
{
    static EyeParameterTable s_Table;
    if (outBase != nullptr)
        *outBase = s_Table.Entries;
    return EYE_MATERIAL_PARAM_COUNT;
}

// Retail: 0x065ffe60
MaterialParamTarget __thiscall CEyeMaterial::GetParameterAddress(unsigned long index)
{
    // The texture parameters point into the first texture row.
    switch (index)
    {
    case EYE_MATERIAL_AMBIENT:
        return &m_Material.Ambient;
    case EYE_MATERIAL_DIFFUSE:
        return &m_Material.Diffuse;
    case EYE_MATERIAL_EMISSIVE:
        return &m_Material.Emissive;
    case EYE_MATERIAL_SPECULAR:
        return &m_Material.Specular;
    case EYE_MATERIAL_SPECULAR_POWER:
        return &m_Material.Power;
    case EYE_MATERIAL_OPACITY:
        return &m_Material.Diffuse.a;
    case EYE_MATERIAL_TEXTURE_NAME:
        return &m_TextureRows[0].Name;
    case EYE_MATERIAL_TEXTURE_WRAP:
        return &m_TextureRows[0].WrapMode;
    case EYE_MATERIAL_TEXTURE_ADDRESS_U:
        return &m_TextureRows[0].AddressU;
    case EYE_MATERIAL_TEXTURE_ADDRESS_V:
        return &m_TextureRows[0].AddressV;
    default:
        return {};
    }
}

Genresult DACOM_API CEyeMaterial::InnerQueryInterface(const char* iid, void** out)
{
    return m_Inner.QueryInterface(iid, out);
}

unsigned long DACOM_API CEyeMaterial::InnerAddRef()
{
    return m_Inner.AddRef();
}

unsigned long DACOM_API CEyeMaterial::InnerRelease()
{
    return m_Inner.Release();
}

// =============================================================================================
// Factory
// =============================================================================================

// Types and helpers local to this file.
namespace
{
    struct CEyeMaterialFactory : CDacomComponentFactory
    {
        using CDacomComponentFactory::CDacomComponentFactory;
        Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** out) override;
    };
} // namespace

// Retail: 0x065fe070
Genresult DACOM_API CEyeMaterialFactory::CreateInstance(ComponentDesc* desc, void** out)
{
    if (desc->Size != sizeof(AggregatedComponentDesc) || std::strcmp(desc->InterfaceName, Name) != 0)
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    AggregatedComponentDesc* const aggregate = static_cast<AggregatedComponentDesc*>(desc);
    CEyeMaterial* const object = new (std::nothrow) CEyeMaterial();
    if (object == nullptr)
    {
        *out = nullptr;
        return GR_OUT_OF_MEMORY;
    }
    IDAComponent* const outer = aggregate->Outer;
    object->AttachController(outer, aggregate->InnerOut);

    const Genresult result = object->InitializeFromDescriptor(desc);
    if (result == GR_OK)
    {
        *out = static_cast<IMaterial*>(object);
        return GR_OK;
    }
    if (aggregate->InnerOut != nullptr)
        *aggregate->InnerOut = nullptr;
    delete object;
    *out = nullptr;
    return result;
}

// The RegisterEyeMaterialFactory result is dropped; no test.
// Retail: 0x065fdfb0
void BindEyeMaterials(IMaterialLibrary* materialLib)
{
    RegisterEyeMaterialFactory();
    materialLib->AddMapRule(MAP_RULE_NAME, EYE_MATERIAL_PATTERN,
                                                       EYE_MATERIAL_NAME);
}

// Report allocation failure only. The component manager's result is ignored.
// Retail: 0x065fdfd0
bool RegisterEyeMaterialFactory()
{
    CEyeMaterialFactory* const factory = new (std::nothrow) CEyeMaterialFactory(EYE_MATERIAL_NAME);
    if (factory == nullptr)
        return false;
    ICOManager* const dacom = DACOM_Acquire();
    dacom->RegisterComponent(factory, EYE_MATERIAL_NAME,
                             reinterpret_cast<void*>(DEFORM_REGISTER_PRIORITY));
    factory->Release();
    return true;
}
