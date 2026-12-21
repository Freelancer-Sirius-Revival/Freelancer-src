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
    // Four zero bytes, the Description of every EyeMaterial parameter.
    const char PARAM_NO_DESCRIPTION[4] = {0, 0, 0, 0};
    const char* const TEXTURE_NAME_NONE = "(None)";
    // The defaults and ranges CEyeMaterial::GetParameterTable hands MaterialParamValue::Set by
    // address.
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

    unsigned long PointerToDword(const void* pointer)
    {
        return (unsigned long)((uintptr_t)pointer);
    }

    // The number of dwords a value of this type holds in place: one for the scalar types, three
    // and four for the vectors, none for strings, components and unknown types.
    unsigned long PlainValueDwords(int type)
    {
        switch (type)
        {
        case MATERIAL_PARAM_INTEGER:
        case MATERIAL_PARAM_FLOAT:
        case MATERIAL_PARAM_WRAP_MODE:
        case MATERIAL_PARAM_ADDRESS_MODE:
        case MATERIAL_PARAM_UNKNOWN_10:
            return 1;
        case MATERIAL_PARAM_VECTOR3:
            return 3;
        case MATERIAL_PARAM_VECTOR4:
            return 4;
        default:
            return 0;
        }
    }

    // Copies a value held in place. False for strings, components and unknown types, which each
    // caller copies its own way.
    bool CopyPlainValue(int type, unsigned long* dest, const unsigned long* source)
    {
        const unsigned long count = PlainValueDwords(type);
        for (unsigned long index = 0; index < count; ++index)
            dest[index] = source[index];
        return count != 0;
    }

    // The node's dword, or 0 when the node is missing or shorter.
    unsigned long ReadMaterialDword(IFileSystem* fs, const char* key)
    {
        unsigned long data;
        if (!ReadUtfNode(fs, key, &data, sizeof(data)))
            return 0;
        return data;
    }

    // The whole node as a new[] block through outText. False when the node is missing, the block
    // cannot be allocated or the read is short; a short read still hands the block over.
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
                *outText = block;
                unsigned long got;
                ok = fs->Read((unsigned long)handle, block, size, &got, 0) != 0 && got == size;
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

// =============================================================================================
// MaterialParamValue
// =============================================================================================

MaterialParamValue::MaterialParamValue()
    : Type(MATERIAL_PARAM_NONE)
{
    Value[0] = 0;
}

MaterialParamValue::MaterialParamValue(int type)
    : Type(MATERIAL_PARAM_NONE)
{
    Value[0] = 0;
    if (type != MATERIAL_PARAM_NONE)
        Clear();
    Type = type;
}

MaterialParamValue::~MaterialParamValue()
{
    Clear();
}

// Release the owned payload and clear only the first word. The type stays intact.
// Retail: 0x065fe5c0
void MaterialParamValue::Clear()
{
    if (Type == MATERIAL_PARAM_STRING || Type == MATERIAL_PARAM_TEXTURE_NAME)
    {
        if (Value[0] != 0)
        {
            HeapFree(GetProcessHeap(), 0, DwordToPointer(Value[0]));
            Value[0] = 0;
        }
        Value[0] = 0;
        return;
    }
    if (Type == MATERIAL_PARAM_COMPONENT)
    {
        IDAComponent* const com = static_cast<IDAComponent*>((DwordToPointer(Value[0])));
        Value[0] = 0;
        if (com != nullptr)
        {
            com->Release();
            Value[0] = 0;
        }
        return;
    }
    Value[0] = 0;
}

// Retail: 0x065fe620
void MaterialParamValue::DupString(const char* src)
{
    if (Value[0] != 0)
    {
        HeapFree(GetProcessHeap(), 0, DwordToPointer(Value[0]));
        Value[0] = 0;
    }
    if (src == nullptr)
        return;
    const size_t length = std::strlen(src) + 1;
    char* const copy = (char*)(HeapAlloc(GetProcessHeap(), 0, length));
    Value[0] = PointerToDword(copy);
    std::memcpy(copy, src, length);
}

// Retain the replacement before releasing the old component, even if they are the same.
// Retail: 0x065fe930
void MaterialParamValue::SwapCom(IDAComponent* newCom)
{
    IDAComponent* const old = static_cast<IDAComponent*>((DwordToPointer(Value[0])));
    Value[0] = PointerToDword(newCom);
    if (newCom != nullptr)
        newCom->AddRef();
    if (old != nullptr)
        old->Release();
}

// Retail: 0x065fef00
MaterialParamValue& MaterialParamValue::operator=(const MaterialParamValue& src)
{
    // The old value is cleared by the OLD type when the types differ, then copied by the new
    // one.
    if (src.Type != Type)
        Clear();
    Type = src.Type;
    if (CopyPlainValue(src.Type, Value, src.Value))
        return *this;
    if (src.Type == MATERIAL_PARAM_STRING || src.Type == MATERIAL_PARAM_TEXTURE_NAME)
        DupString((const char*)(DwordToPointer(src.Value[0])));
    else if (src.Type == MATERIAL_PARAM_COMPONENT)
        SwapCom(static_cast<IDAComponent*>((DwordToPointer(src.Value[0]))));
    return *this;
}

// Integer and mode arguments carry the value directly. Float and vector arguments point to it.
// Retail: 0x065ffab0
void MaterialParamValue::Set(int type, unsigned long value)
{
    if (type != Type)
        Clear();
    Type = type;
    switch (type)
    {
    case MATERIAL_PARAM_INTEGER:
    case MATERIAL_PARAM_WRAP_MODE:
    case MATERIAL_PARAM_ADDRESS_MODE:
    case MATERIAL_PARAM_UNKNOWN_10:
        Value[0] = value;
        break;
    case MATERIAL_PARAM_FLOAT:
    case MATERIAL_PARAM_VECTOR3:
    case MATERIAL_PARAM_VECTOR4:
        CopyPlainValue(type, Value, (const unsigned long*)(DwordToPointer(value)));
        break;
    case MATERIAL_PARAM_STRING:
    case MATERIAL_PARAM_TEXTURE_NAME:
        DupString((const char*)(DwordToPointer(value)));
        break;
    case MATERIAL_PARAM_COMPONENT:
        SwapCom(static_cast<IDAComponent*>((DwordToPointer(value))));
        break;
    default:
        break;
    }
}

// =============================================================================================
// MaterialParamDesc / MaterialTextureRow
// =============================================================================================

// Retail: 0x065ffc20
MaterialParamDesc::MaterialParamDesc()
    : Flags(0)
    , Key(nullptr)
    , Name(nullptr)
    , Description(nullptr)
{
}

MaterialParamDesc::~MaterialParamDesc()
{
    Flags = 0;
    Key = nullptr;
    Name = nullptr;
    Description = nullptr;
}

void MaterialParamDesc::Init(int type, unsigned long flags, const char* key,
                              const char* name, const char* description,
                              unsigned long defaultValue, unsigned long minValue,
                              unsigned long maxValue)
{
    Flags = flags;
    Key = key;
    Name = name;
    Description = description;
    Value.Set(type, defaultValue);
    Min.Set(type, minValue);
    Max.Set(type, maxValue);
}

MaterialTextureRow::MaterialTextureRow()
    : Name(nullptr)
    , Handle(NO_PLAYBACK_GROUP)
    , Frame(0)
    , WrapMode(TEXTURE_WRAP_FIRST_COORD_SET)
    , AddressU(0)
    , AddressV(0)
    , SingleFrame(0)
{
}

MaterialTextureRow::~MaterialTextureRow()
{
    delete[] Name;
    Name = nullptr;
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
    , m_OneBitAlpha(0)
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
    m_TextureRows = nullptr;
    m_TextureLib = nullptr;
    m_Pipeline = nullptr;
    m_VertexBufferMgr = nullptr;
    delete[] m_Name;
    m_Name = nullptr;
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
    MaterialParamDesc* table = nullptr;
    const unsigned long count = GetParameterTable((void**)(&table));
    m_TextureRowCount = 0;
    unsigned long index = 0;
    while (index < count)
    {
        if (table[index].Value.Type == MATERIAL_PARAM_TEXTURE_NAME)
            m_TextureRowCount += 1;
        index += 1;
    }
    if (m_TextureRowCount != 0)
        m_TextureRows = new (std::nothrow) MaterialTextureRow[m_TextureRowCount];
    index = 0;
    while (index < count)
    {
        StoreParameterValue(index, &table[index], &table[index].Value);
        index += 1;
    }
    return GR_OK;
}

// Apply readable properties in table order. Failed reads leave the previous values in place.
// Retail: 0x065fe320
Genresult DACOM_API CEyeMaterialImpl::LoadFromFileSystem(IFileSystem* fileSystem)
{
    IFileSystem* const fs = fileSystem;
    MaterialParamDesc* table = nullptr;
    const unsigned long count = GetParameterTable((void**)(&table));
    unsigned long index = 0;
    while (index < count)
    {
        MaterialParamDesc* const entry = &table[index];
        if ((entry->Flags & MATERIAL_PARAM_FLAG_NOT_SAVED) == 0)
        {
            MaterialParamValue cell(entry->Value.Type);
            // A value whose node is missing or short is not stored.
            bool store = true;
            switch (cell.Type)
            {
            case MATERIAL_PARAM_INTEGER:
            case MATERIAL_PARAM_FLOAT:
            case MATERIAL_PARAM_VECTOR3:
            case MATERIAL_PARAM_VECTOR4:
                store = ReadUtfNode(fs, entry->Key, cell.Value,
                                         PlainValueDwords(cell.Type) * sizeof(unsigned long));
                break;
            case MATERIAL_PARAM_STRING:
            case MATERIAL_PARAM_TEXTURE_NAME:
            {
                char* text;
                store = ReadMaterialText(fs, entry->Key, &text);
                if (store)
                {
                    cell.DupString(text);
                    delete[] text;
                }
                break;
            }
            case MATERIAL_PARAM_WRAP_MODE:
            {
                unsigned long raw;
                store = ReadUtfNode(fs, entry->Key, &raw, sizeof(raw));
                if (store)
                    cell.Value[0] = (raw >> WRAP_SHIFT) & WRAP_MASK;
                break;
            }
            case MATERIAL_PARAM_ADDRESS_MODE:
            {
                unsigned long raw;
                store = ReadUtfNode(fs, entry->Key, &raw, sizeof(raw));
                if (store)
                    cell.Value[0] = MaterialAddressModeBits(raw,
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
    // Fills cell, already of the parameter's type, from the parameter's storage at address.
    void ReadCurrentValue(MaterialParamValue* cell, const unsigned long* address)
    {
        if (CopyPlainValue(cell->Type, cell->Value, address))
            return;
        if (cell->Type == MATERIAL_PARAM_STRING || cell->Type == MATERIAL_PARAM_TEXTURE_NAME)
            cell->DupString((const char*)(DwordToPointer(address[0])));
        else if (cell->Type == MATERIAL_PARAM_COMPONENT)
            cell->SwapCom(static_cast<IDAComponent*>((DwordToPointer(address[0]))));
    }

    // Writes cell to the node of entry. A wrap or address mode replaces only its bits of the
    // stored Dt_flags word, which is read first (0 when missing). True when the write succeeds
    // or the type writes nothing.
    bool WriteValue(IFileSystem* fs, const MaterialParamDesc* entry, const MaterialParamValue& cell)
    {
        switch (cell.Type)
        {
        case MATERIAL_PARAM_INTEGER:
        case MATERIAL_PARAM_FLOAT:
        case MATERIAL_PARAM_VECTOR3:
        case MATERIAL_PARAM_VECTOR4:
            return WriteMaterialNode(fs, entry->Key, cell.Value,
                                     PlainValueDwords(cell.Type) * sizeof(unsigned long));
        case MATERIAL_PARAM_STRING:
        case MATERIAL_PARAM_TEXTURE_NAME:
        {
            const char* const text = (const char*)(DwordToPointer(cell.Value[0]));
            return WriteMaterialNode(fs, entry->Key, text, (unsigned long)(std::strlen(text) + 1));
        }
        case MATERIAL_PARAM_WRAP_MODE:
        {
            unsigned long raw = ReadMaterialDword(fs, entry->Key);
            raw ^= ((cell.Value[0] << WRAP_SHIFT) ^ raw) & (WRAP_MASK << WRAP_SHIFT);
            return WriteMaterialNode(fs, entry->Key, &raw, sizeof(raw));
        }
        case MATERIAL_PARAM_ADDRESS_MODE:
        {
            // Pair 0 (U) writes bits 0..1 and then bits 2..3 as well; pair 1 writes bits 2..3.
            unsigned long raw = ReadMaterialDword(fs, entry->Key);
            const int which = MaterialAddressModeWhich(entry->Flags);
            const unsigned long mode = cell.Value[0];
            if (which == ADDRESS_U)
                raw ^= (raw ^ mode) & ADDRESS_MASK;
            if (which == ADDRESS_U || which == ADDRESS_V)
                raw ^= ((mode << ADDRESS_V_SHIFT) ^ raw) & (ADDRESS_MASK << ADDRESS_V_SHIFT);
            return WriteMaterialNode(fs, entry->Key, &raw, sizeof(raw));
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
    MaterialParamDesc* table = nullptr;
    const unsigned long count = GetParameterTable((void**)(&table));
    Genresult result = GR_OK;
    unsigned long index = 0;
    while (index < count)
    {
        const MaterialParamDesc* const entry = &table[index];
        if ((entry->Flags & MATERIAL_PARAM_FLAG_NOT_SAVED) == 0)
        {
            MaterialParamValue cell(entry->Value.Type);
            const unsigned long* const address =
                static_cast<const unsigned long*>(GetParameterAddress(index).Address());
            if (address == nullptr)
                result = GR_GENERIC;
            else
            {
                ReadCurrentValue(&cell, address);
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
            row->Frame = 0;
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
    MaterialParamDesc* table = nullptr;
    if (GetParameterTable((void**)(&table)) <= index)
        return GR_GENERIC;
    const MaterialParamDesc* const entry = &table[index];
    MaterialParamDesc* const out = static_cast<MaterialParamDesc*>(outDesc);
    out->Flags = entry->Flags;
    out->Key = entry->Key;
    out->Name = entry->Name;
    out->Description = entry->Description;
    out->Value = entry->Value;
    out->Min = entry->Min;
    out->Max = entry->Max;
    return GR_OK;
}

// Retail: 0x065ff060
Genresult DACOM_API CEyeMaterialImpl::GetParameterValue(unsigned long index, void* outDesc)
{
    // outDesc is one value cell: retyped to the parameter's type (old value cleared by its old
    // type), then filled from GetParameterAddress.
    MaterialParamDesc* table = nullptr;
    if (GetParameterTable((void**)(&table)) <= index)
        return GR_GENERIC;
    MaterialParamValue* const out = static_cast<MaterialParamValue*>(outDesc);
    const int type = table[index].Value.Type;
    if (out->Type != type)
        out->Clear();
    out->Type = type;
    const unsigned long* const address = static_cast<const unsigned long*>(GetParameterAddress(index).Address());
    if (address == nullptr)
        return GR_GENERIC;
    ReadCurrentValue(out, address);
    return GR_OK;
}

// Report validation failures only. The return value of StoreParameterValue is ignored.
// Retail: 0x065ff1f0
Genresult DACOM_API CEyeMaterialImpl::SetParameterValue(unsigned long index, void* value)
{
    MaterialParamDesc* table = nullptr;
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
    m_OneBitAlpha = 0;
    if (m_Translucent != 0)
        return 1;
    // PixelFormatFromD3D(D3DFMT_UNKNOWN) is the result when the frame is 0.
    Genresult result = PixelFormatFromD3D(D3DFMT_UNKNOWN);
    if (m_TextureRows[0].Frame == 0)
        return result;
    int format;
    result = m_Pipeline->GetTextureFormat(DwordToPointer(m_TextureRows[0].Frame), &format);
    if (result < 0)
        return result;
    m_OneBitAlpha = PixelFormatGetDesc(format)->Alpha.Bits == 1 ? 1 : 0;
    if ((format < TEXTURE_FORMAT_DXT1 || format > TEXTURE_FORMAT_DXT5) &&
        (unsigned char)(PixelFormatGetDesc(format)->HasAlpha) == 0)
    {
        m_Translucent = 0;
        return 0;
    }
    if (m_OneBitAlpha != 0)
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
        row->Frame = 0;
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
    const MaterialParamDesc* const desc = static_cast<const MaterialParamDesc*>(entry);
    const MaterialParamValue* const cell = static_cast<const MaterialParamValue*>(value);
    if (cell->Type != desc->Value.Type)
        return false;
    int components = 0;
    if (desc->Value.Type == MATERIAL_PARAM_FLOAT)
        components = 1;
    else if (desc->Value.Type == MATERIAL_PARAM_VECTOR3)
        components = 3;
    else if (desc->Value.Type == MATERIAL_PARAM_VECTOR4)
        components = 4;
    else
        return true;
    const float* const minimum = (const float*)(&desc->Min.Value[0]);
    const float* const maximum = (const float*)(&desc->Max.Value[0]);
    const float* const candidate = (const float*)(&cell->Value[0]);
    int component = 0;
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
    const MaterialParamValue* const cell = static_cast<const MaterialParamValue*>(value);
    unsigned long* const address = static_cast<unsigned long*>(GetParameterAddress(index).Address());
    if (address != nullptr && !CopyPlainValue(cell->Type, address, cell->Value))
    {
        switch (cell->Type)
        {
        case MATERIAL_PARAM_STRING:
        case MATERIAL_PARAM_TEXTURE_NAME:
        {
            char** const text = (char**)(address);
            if (*text != nullptr)
            {
                delete[] *text;
                *text = nullptr;
            }
            const char* const source = (const char*)(DwordToPointer(cell->Value[0]));
            if (source != nullptr)
            {
                const size_t length = std::strlen(source) + 1;
                *text = new char[length];
                std::memcpy(*text, source, length);
            }
            break;
        }
        case MATERIAL_PARAM_COMPONENT:
        {
            IDAComponent** const slot = reinterpret_cast<IDAComponent**>(address);
            IDAComponent* const old = *slot;
            IDAComponent* const newCom = static_cast<IDAComponent*>((DwordToPointer(cell->Value[0])));
            *slot = newCom;
            if (newCom != nullptr)
                newCom->AddRef();
            if (old != nullptr)
                old->Release();
            break;
        }
        default:
            break;
        }
    }

    const char* const key = (static_cast<const MaterialParamDesc*>(entry))->Key;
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
    stagePipeline->SetTextureStageTexture(0, DwordToPointer(row->Frame));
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

// Build the shared defaults on first use. Wrap and both address modes share one file key.
// Retail: 0x065ff750
unsigned long __thiscall CEyeMaterial::GetParameterTable(void** outBase)
{
    static MaterialParamDesc s_Table[EYE_MATERIAL_PARAM_COUNT];
    if (s_Table[EYE_MATERIAL_AMBIENT].Value.Type == MATERIAL_PARAM_NONE)
    {
        const unsigned long ones = PointerToDword(PARAM_ONES);
        const unsigned long zeros = PointerToDword(PARAM_ZEROS);
        s_Table[EYE_MATERIAL_AMBIENT].Init(
            MATERIAL_PARAM_VECTOR3, 0, "Ac", "Ambient Color",
            PARAM_NO_DESCRIPTION, ones, zeros, ones);
        s_Table[EYE_MATERIAL_DIFFUSE].Init(
            MATERIAL_PARAM_VECTOR3, 0, "Dc", "Diffuse Color",
            PARAM_NO_DESCRIPTION, ones, zeros, ones);
        s_Table[EYE_MATERIAL_EMISSIVE].Init(
            MATERIAL_PARAM_VECTOR3, 0, "Ec", "Emissive Color",
            PARAM_NO_DESCRIPTION, zeros, zeros, ones);
        s_Table[EYE_MATERIAL_SPECULAR].Init(
            MATERIAL_PARAM_VECTOR3, 0, "Sc", "Specular Color",
            PARAM_NO_DESCRIPTION, zeros, zeros, ones);
        s_Table[EYE_MATERIAL_SPECULAR_POWER].Init(
            MATERIAL_PARAM_FLOAT, 0, "Sp", "Specular Power",
            PARAM_NO_DESCRIPTION, zeros, zeros, ones);
        s_Table[EYE_MATERIAL_OPACITY].Init(
            MATERIAL_PARAM_FLOAT, 0, "Oc", "Opacity ",
            PARAM_NO_DESCRIPTION, ones, zeros, ones);
        s_Table[EYE_MATERIAL_TEXTURE_NAME].Init(
            MATERIAL_PARAM_TEXTURE_NAME, 0, "Dt_name", "Texture Name",
            PARAM_NO_DESCRIPTION, PointerToDword(TEXTURE_NAME_NONE), 0, 0);
        s_Table[EYE_MATERIAL_TEXTURE_WRAP].Init(
            MATERIAL_PARAM_WRAP_MODE, 0, "Dt_flags", "Texture Wrap Mode",
            PARAM_NO_DESCRIPTION, TEXTURE_WRAP_FIRST_COORD_SET, 0, 0);
        s_Table[EYE_MATERIAL_TEXTURE_ADDRESS_U].Init(
            MATERIAL_PARAM_ADDRESS_MODE, MATERIAL_PARAM_FLAG_ADDRESS_U, "Dt_flags", "Texture U Address Mode",
            PARAM_NO_DESCRIPTION, 2, 0, 0);
        s_Table[EYE_MATERIAL_TEXTURE_ADDRESS_V].Init(
            MATERIAL_PARAM_ADDRESS_MODE, MATERIAL_PARAM_FLAG_ADDRESS_V, "Dt_flags", "Texture V Address Mode",
            PARAM_NO_DESCRIPTION, 2, 0, 0);
    }
    if (outBase != nullptr)
        *outBase = s_Table;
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
