// CMaterialImpl, the base of the game materials of flmaterials.dll, with its inner unknown:
// parameter tables, initialization from the descriptor, loading and saving, and the shared
// bind, submit and teardown helpers. The material classes are in FLMaterialClasses.cpp and
// Wire2Material.cpp; the classes are declared in FLMaterialsInternal.h.
//
// Retail: flmaterials.dll, libs\include\IMaterialImpl.h.

#include "FLMaterialsInternal.h"
#include "ReadFile/ReadFile.h"
#include "Render/FvfSize.h"
#include "Render/PixelFormat.h"

#include <cstdlib>
#include <cstring>
#include <new>

// Types and helpers local to this file.
namespace
{
    // 2^-23, the tolerance of the range tests; the bounds are widened by it in double.
    const double FLM_VERIFY_EPSILON = 0x1p-23;

    // ShadingPropertyRecord::Flags bit: LoadFromFileSystem reports the entry when it fails to load.
    constexpr unsigned long PARAM_FLAG_REPORT_LOAD_FAILURE = 0x4;

    // The bytes of one value in a property file: a vector of three or four floats, or one word.
    constexpr unsigned long VECTOR3_BYTES = 3 * sizeof(float);
    constexpr unsigned long VECTOR4_BYTES = 4 * sizeof(float);
    constexpr unsigned long WORD_BYTES = sizeof(unsigned long);

    // The "Dt_flags" word: the U and V address modes are two-bit fields in bits 0..3, the wrap
    // mode is bits 4..7.
    constexpr unsigned long ADDRESS_MODE_FIELD_BITS = 2;
    constexpr unsigned long ADDRESS_MODE_FIELD_MASK = 0x3;
    constexpr unsigned long WRAP_MODE_FIELD_SHIFT = 4;
    constexpr unsigned long WRAP_MODE_FIELD_MASK = 0xf;

    // The FVF's two-bit texture coordinate size codes, one per set, from bit 16 up.
    constexpr unsigned long TEXCOORD_SIZE_FIRST_BIT = 16;
    constexpr unsigned long TEXCOORD_SIZE_BITS = 2;
    constexpr unsigned long TEXCOORD_SIZE_MASK = 0x3;

    // SetName keeps at most this many bytes, terminator included.
    constexpr size_t INSTANCE_NAME_CAPACITY = 64;

    // Typed strings use the process heap because their values cross material boundaries.
    void FlmAssignString(unsigned long* slot, const char* newStr)
    {
        if (slot[1] != 0)
        {
            HeapFree(GetProcessHeap(), 0, (void*)(slot[1]));
            slot[1] = 0;
        }
        if (newStr == nullptr)
            return;

        const size_t len = std::strlen(newStr) + 1;
        void* copy = HeapAlloc(GetProcessHeap(), 0, len);
        slot[1] = (unsigned long)copy;
        std::memcpy(copy, newStr, len);
    }

    // Owned-interface-pointer swap -- AddRef the new pointer before
    // Release-ing the old one.
    // Retail: 0x066f1b80
    void FlmAssignInterface(unsigned long* slot, IDAComponent* newIface)
    {
        IDAComponent* old = reinterpret_cast<IDAComponent*>((slot[1]));
        slot[1] = (unsigned long)newIface;
        if (newIface != nullptr)
            newIface->AddRef();
        if (old != nullptr)
            old->Release();
    }

    // Release the old payload when its type changes, then copy by the new type.
    ShadingPropertyValue* FlmAssignTypedValue(ShadingPropertyValue* dest, const ShadingPropertyValue* src)
    {
        // Ownership helpers also accept raw tagged DWORD storage.
        const unsigned long newType = src->Type;
        if (dest->Type != newType)
            FlmReleaseTypedValue((unsigned long*)dest);
        dest->Type = newType;
        switch (newType)
        {
        case MATERIAL_PARAM_VECTOR3:
            dest->Payload2 = src->Payload2;
            dest->Payload1 = src->Payload1;
            dest->Payload0 = src->Payload0;
            break;
        case MATERIAL_PARAM_VECTOR4:
            dest->Payload3 = src->Payload3;
            dest->Payload2 = src->Payload2;
            dest->Payload1 = src->Payload1;
            dest->Payload0 = src->Payload0;
            break;
        case MATERIAL_PARAM_INTEGER:
        case MATERIAL_PARAM_FLOAT:
        case MATERIAL_PARAM_WRAP_MODE:
        case MATERIAL_PARAM_ADDRESS_MODE:
        case MATERIAL_PARAM_UNKNOWN_10:
            dest->Payload0 = src->Payload0;
            break;
        case MATERIAL_PARAM_STRING:
        case MATERIAL_PARAM_TEXTURE_NAME:
            FlmAssignString((unsigned long*)dest, (const char*)src->Payload0);
            break;
        case MATERIAL_PARAM_COMPONENT:
            FlmAssignInterface((unsigned long*)dest, reinterpret_cast<IDAComponent*>(src->Payload0));
            break;
        default:
            break;
        }
        return dest;
    }

    unsigned long FsOpen(IFileSystem* fileSystem, const char* path)
    {
        FileSystemDesc desc;
        desc.Init(path, "FileSystem");
        return (unsigned long)(fileSystem->OpenByDesc(&desc));
    }

    bool FsRead(IFileSystem* fileSystem, unsigned long handle, void* buffer, unsigned long size)
    {
        unsigned long bytesRead = 0;
        const int result = fileSystem
                               ->Read(handle, buffer, size, &bytesRead, 0);
        return result != 0 && bytesRead == size;
    }

    // Only a successful four-byte read writes *outValue.
    // The property decoder is a separate function.
    // Retail: 0x066f30a0
    Genresult FlmReadPackedWord(IFileSystem* fileSystem, const char* path,
                                unsigned long* outValue)
    {
        FileSystemDesc desc;
        desc.Init(path, "FileSystem");
        const unsigned long handle = fileSystem->OpenByDesc(&desc);
        if (handle == NO_FILE_HANDLE)
            return GR_GENERIC;
        unsigned long rawValue;
        unsigned long bytesRead = 0;
        const int readResult = fileSystem->Read(handle, &rawValue, sizeof(rawValue), &bytesRead, 0);
        const bool read = readResult != 0 && bytesRead == sizeof(rawValue);
        if (read)
            *outValue = rawValue;
        fileSystem->CloseFile(handle);
        return read ? GR_OK : GR_GENERIC;
    }

    // Field indices other than 0 and 1 return zero.
    // Retail: 0x066f2470
    unsigned long FlmUnpackTwoBitField(unsigned long value, int fieldIndex)
    {
        if (fieldIndex == 0)
            return value & ADDRESS_MODE_FIELD_MASK;
        if (fieldIndex == 1)
            return (value >> ADDRESS_MODE_FIELD_BITS) & ADDRESS_MODE_FIELD_MASK;
        return 0;
    }

    // field0 deliberately falls through to field1.
    // Retail: 0x066f29b0
    void FlmPackTwoBitField(unsigned long* outWord, unsigned long value, int fieldIndex)
    {
        if (fieldIndex == 0)
        {
            const unsigned long orig = *outWord;
            *outWord = orig ^ ((orig ^ value) & ADDRESS_MODE_FIELD_MASK);
        }
        if (fieldIndex == 0 || fieldIndex == 1)
        {
            const unsigned long orig = *outWord;
            const unsigned long shifted = value << ADDRESS_MODE_FIELD_BITS;
            *outWord = orig ^ ((orig ^ shifted) & (ADDRESS_MODE_FIELD_MASK << ADDRESS_MODE_FIELD_BITS));
        }
    }

    // Opens path for writing through the UTF file system, creating it anew.
    unsigned long FsOpenForWrite(IFileSystem* fileSystem, const char* path)
    {
        FileSystemDesc desc;
        desc.Init(path, "FileSystem");
        desc.Implementation = "UTF";
        desc.Access = GENERIC_READ | GENERIC_WRITE;
        desc.Creation = CREATE_ALWAYS;
        return (unsigned long)(fileSystem->OpenByDesc(&desc));
    }

    bool FsWrite(IFileSystem* fileSystem, unsigned long handle, const void* buffer, unsigned long size)
    {
        unsigned long bytesWritten = 0;
        // Write takes the source, a byte-count output and an optional position.
        const int result = fileSystem
                               ->Write(handle, buffer, size, &bytesWritten, nullptr);
        return result != 0 && bytesWritten == size;
    }

    // UTF create/write descriptor; the third argument is
    // the caller's four-byte buffer, passed unchanged through Write.
    // Retail: 0x066f3160
    unsigned long FlmWriteSmallConfigValue(IFileSystem* fileSystem, const char* path,
                                            const unsigned long* value)
    {
        const unsigned long handle = FsOpenForWrite(fileSystem, path);
        if (handle == NO_FILE_HANDLE)
            return (unsigned long)E_FAIL;
        const bool ok = FsWrite(fileSystem, handle, value, sizeof(*value));
        fileSystem->CloseFile(handle);
        return ok ? (unsigned long)S_OK : (unsigned long)E_FAIL;
    }

    // Keep the copied property value alive through serialization and unwind cleanup.
    struct FlmScopedTypedValue
    {
        unsigned long Words[TYPED_VALUE_WORDS] = {};
        ~FlmScopedTypedValue() noexcept(false) { FlmReleaseTypedValue(Words); }
    };

    Genresult RpDrawIndexed(IRPDraw* rpDraw, unsigned long prim, unsigned long start, unsigned long count,
                            const void* indices, unsigned long indexSpan)
    {
        return rpDraw->DrawIndexedPrimitive(
            prim, (unsigned int)start, (unsigned int)count,
            (unsigned int)((unsigned long)indices),
            (unsigned int)indexSpan);
    }

    // Lock, copy through the vertex manager, unlock, then draw with the granted buffer offset.
    // No pointer is tested for null; the lock and draw results are returned as they are.
    // Retail: 0x066f60d0
    Genresult FlmFillMeshAndDraw(IRenderPipeline* pipeline, IVertexBufferManager* vbMgr, MaterialSubmitContext* context,
                                unsigned long prim, unsigned long start, unsigned long count,
                                unsigned long ibStart, unsigned long indexSpan, unsigned long /*Flags*/)
    {
        MaterialSubmitContext* submit = context;
        IVertexBufferManager* manager = vbMgr;
        const unsigned long requestedFvf =
            submit->SourceVertices->SrcFvf;
        VertexMemoryLock lockOut;
        const Genresult result = manager->LockVertexMemory(requestedFvf, count, &lockOut);
        if (result < 0)
            return result;

        const unsigned long grantedFvf = lockOut.Listing.Fvf;
        // The texture coordinate sets as FvfTexSize counts them.
        unsigned long textureBytes = 0;
        unsigned long textureCount = (grantedFvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
        unsigned long shift = TEXCOORD_SIZE_FIRST_BIT;
        while (textureCount != 0)
        {
            // x86 masks the shift count to five bits.
            const unsigned long lane = (grantedFvf >> (shift & 31)) & TEXCOORD_SIZE_MASK;
            if (lane == D3DFVF_TEXTUREFORMAT2)
                textureBytes += 2 * sizeof(float);
            else if (lane == D3DFVF_TEXTUREFORMAT3)
                textureBytes += 3 * sizeof(float);
            else if (lane == D3DFVF_TEXTUREFORMAT4)
                textureBytes += 4 * sizeof(float);
            else
                textureBytes += sizeof(float);
            shift += TEXCOORD_SIZE_BITS;
            --textureCount;
        }
        const unsigned long stride = (unsigned long)(FvfPositionSize(grantedFvf) +
            FvfNormalSize(grantedFvf) + FvfColorSize(grantedFvf)) + textureBytes;
        void* destBase = (void*)((uintptr_t)lockOut.Vertices - stride * start);
        manager->CopyVertexData(destBase, grantedFvf, submit->SourceVertices,
            start, count);
        manager->UnlockVertexMemory(&lockOut);
        void* indices = submit->Indices + ibStart;
        return pipeline->DrawIndexedPrimitiveVB(prim, lockOut.Listing.VertexBuffer, lockOut.Listing.BaseVertex,
            count, indices, indexSpan, 0);
    }

    // The shared draw of Colorize, EngineGlow and HUDIcon; FlmFillMeshAndDraw does the vertex
    // fill.
    // Retail: 0x066f3370
    Genresult SubmitRpDrawGeometry(IRPDraw* rpDraw, IRenderPipeline* pipeline, IVertexBufferManager* vbMgr, MaterialSubmitContext* context,
                                 unsigned long prim, unsigned long start, unsigned long count,
                                 unsigned long ibStart, unsigned long indexSpan, unsigned long flags)
    {
        return FlmMeshDrawPass(pipeline, rpDraw, vbMgr, context, prim, start, count, ibStart,
                              indexSpan, flags);
    }
} // namespace

void FlmReleaseTypedValue(unsigned long* slot)
{
    const unsigned long oldType = slot[0];
    if (oldType == MATERIAL_PARAM_STRING || oldType == MATERIAL_PARAM_TEXTURE_NAME)
    {
        if (slot[1] != 0)
        {
            HeapFree(GetProcessHeap(), 0, (void*)(slot[1]));
            slot[1] = 0;
        }
        return;
    }
    if (oldType == MATERIAL_PARAM_COMPONENT)
    {
        IDAComponent* old = reinterpret_cast<IDAComponent*>((slot[1]));
        slot[1] = 0;
        if (old != nullptr)
            old->Release();
        slot[1] = 0; // Cleared again after Release.
        return;
    }
    slot[1] = 0;
}

// Raw material strings use malloc and free. Tagged copies use the process heap.
void FlmAssignStringRaw(void** slot, const unsigned long* value)
{
    if (*slot != nullptr)
    {
        std::free(*slot);
        *slot = nullptr;
    }
    const char* source = (const char*)(value[1]);
    if (source == nullptr)
        return;

    const size_t len = std::strlen(source) + 1;
    void* copy = std::malloc(len);
    if (copy == nullptr)
        throw std::bad_alloc();
    *slot = copy;
    // value[1] is read again after *slot is set; this matters when value aliases slot.
    source = (const char*)(value[1]);
    char* dest = (char*)(copy);
    char character;
    do
    {
        character = *source++;
        *dest++ = character;
    } while (character != '\0');
}

void FlmAssignInterfaceRaw(void** slot, IDAComponent* newIface)
{
    IDAComponent* old = static_cast<IDAComponent*>((*slot));
    *slot = newIface;
    if (newIface != nullptr)
        newIface->AddRef();
    if (old != nullptr)
        old->Release();
}

// Integer and mode values arrive in the pointer bits. Float and vector values are indirect.
void FlmSetDescriptorSubBlockValue(unsigned long* subBlock, int newType, const void* valuePtr)
{
    const int oldType = (int)(subBlock[0]);
    if (oldType != newType)
        FlmReleaseTypedValue(subBlock);
    subBlock[0] = (unsigned long)newType;
    const int* values = (const int*)(valuePtr);
    switch (newType)
    {
    case MATERIAL_PARAM_INTEGER:
    case MATERIAL_PARAM_WRAP_MODE:
    case MATERIAL_PARAM_ADDRESS_MODE:
    case MATERIAL_PARAM_UNKNOWN_10:
        subBlock[1] = (unsigned long)valuePtr;
        break;
    case MATERIAL_PARAM_FLOAT:
        subBlock[1] = (unsigned long)(values[0]);
        break;
    case MATERIAL_PARAM_VECTOR3:
        subBlock[3] = (unsigned long)(values[2]);
        subBlock[2] = (unsigned long)(values[1]);
        subBlock[1] = (unsigned long)(values[0]);
        break;
    case MATERIAL_PARAM_VECTOR4:
        subBlock[4] = (unsigned long)(values[3]);
        subBlock[3] = (unsigned long)(values[2]);
        subBlock[2] = (unsigned long)(values[1]);
        subBlock[1] = (unsigned long)(values[0]);
        break;
    case MATERIAL_PARAM_STRING:
    case MATERIAL_PARAM_TEXTURE_NAME:
        FlmAssignString(subBlock, (const char*)(valuePtr));
        break;
    case MATERIAL_PARAM_COMPONENT:
        // COM ownership requires a mutable face from this const payload parameter.
        FlmAssignInterface(subBlock,
                          reinterpret_cast<IDAComponent*>(const_cast<void*>(valuePtr)));
        break;
    default:
        break;
    }
}

Genresult FlmMeshDrawPass(IRenderPipeline* pipeline, IRPDraw* rpDraw, IVertexBufferManager* vbMgr, MaterialSubmitContext* context,
                          unsigned long prim, unsigned long start, unsigned long count,
                          unsigned long ibStart, unsigned long indexSpan, unsigned long flags)
{
    MaterialSubmitContext* submit = context;
    if ((flags & MATERIAL_SUBMIT_USE_BUFFERS) != 0)
    {
        const uintptr_t ibBase = submit->IndexScratch->Bias;
        const Genresult result = RpDrawIndexed(rpDraw, prim, start, count,
            (const void*)(ibBase + ibStart), indexSpan);
        if (result >= 0)
            return result;
    }

    // A failed RpDraw result is discarded here.
    Genresult result = GR_GENERIC;
    if (submit->VertexListing != nullptr)
    {
        const VBListing* listing = submit->VertexListing;
        result = pipeline->DrawIndexedPrimitiveVB(prim, listing->VertexBuffer,
            listing->BaseVertex + start, count,
            submit->Indices + ibStart,
            indexSpan, 0);
    }
    if (result >= 0 || submit->SourceVertices == nullptr || count == 0 || indexSpan == 0)
        return result;
    return FlmFillMeshAndDraw(pipeline, vbMgr, context, prim, start, count, ibStart,
                             indexSpan, flags);
}

// Only the first payload word of each typed block is cleared.
// Retail: 0x066f3ca0
FlmMaterialParamDesc* FlmMaterialParamDesc::Construct()
{
    Type0 = 0;
    Value0[0] = 0;
    Type1 = 0;
    Value1[0] = 0;
    Type2 = 0;
    Value2[0] = 0;
    Path = 0;
    ShortTag = nullptr;
    Name = nullptr;
    Metadata = nullptr;
    return this;
}

// Stores the header fields, then the current, minimum and maximum values in that order.
// Retail: 0x066f3de0
void FlmMaterialParamDesc::Set(int type, unsigned long flags, const char* tag, const char* nameText,
                               const char* metadataText, const void* currentValue,
                               const void* minimumValue, const void* maximumValue)
{
    Path = flags;
    ShortTag = tag;
    Name = nameText;
    Metadata = metadataText;
    FlmSetDescriptorSubBlockValue(&Type0, type, currentValue);
    FlmSetDescriptorSubBlockValue(&Type1, type, minimumValue);
    FlmSetDescriptorSubBlockValue(&Type2, type, maximumValue);
}

// Clears the borrowed header pointers, then releases the typed values in reverse order; the
// earlier values are still released when a later release throws.
// Retail: 0x066f3cd0
void FlmMaterialParamDesc::Reset()
{
    Path = 0;
    ShortTag = nullptr;
    Name = nullptr;
    Metadata = nullptr;
    struct ReleaseSubBlock
    {
        unsigned long* Value;
        ~ReleaseSubBlock() noexcept(false) { FlmReleaseTypedValue(Value); }
    };
    ReleaseSubBlock first{&Type0};
    ReleaseSubBlock second{&Type1};
    ReleaseSubBlock third{&Type2};
}

// The loaded value is stored through StoreParameterValue only after a successful read. Types
// that are not read from the file still store their zero value.
// Retail: 0x066f1fc0
bool CMaterialImpl::LoadDeclaredParameter(IFileSystem* fileSystem, ShadingPropertyRecord* entry,
                                          unsigned long index)
{
    FlmScopedTypedValue value;
    const unsigned long type = entry->Current.Type;
    value.Words[0] = type;
    if (type == MATERIAL_PARAM_ADDRESS_MODE)
    {
        const char* path = entry->Name;
        unsigned long rawValue;
        if (FlmReadPackedWord(fileSystem, path, &rawValue) < 0)
            return false;
        const unsigned long flags = entry->Flags;
        const int fieldIndex = (flags & MATERIAL_PARAM_FLAG_ADDRESS_U) == 0 && (flags & MATERIAL_PARAM_FLAG_ADDRESS_V) != 0 ? 1 : 0;
        value.Words[1] = FlmUnpackTwoBitField(rawValue, fieldIndex);
        StoreParameterValue(index, entry, value.Words);
        return true;
    }
    if (type >= MATERIAL_PARAM_INTEGER && type <= MATERIAL_PARAM_WRAP_MODE && type != MATERIAL_PARAM_COMPONENT)
    {
        const char* path = entry->Name;
        FileSystemDesc desc;
        desc.Init(path, "FileSystem");
        IFileSystem* fs = fileSystem;
        const unsigned long handle = fs->OpenByDesc(&desc);
        if (handle == NO_FILE_HANDLE)
            return false;
        if (type == MATERIAL_PARAM_STRING || type == MATERIAL_PARAM_TEXTURE_NAME)
        {
            const unsigned long size = fs->GetSize(handle, 0);
            char* buffer = new (std::nothrow) char[size];
            if (buffer == nullptr)
            {
                fs->CloseFile(handle);
                return false;
            }
            const bool ok = FsRead(fs, handle, buffer, size);
            fs->CloseFile(handle);
            // A short or failed read of the parameter (damaged material file) frees the buffer.
            if (!ok)
            {
                delete[] buffer;
                return false;
            }
            FlmAssignString(value.Words, buffer);
            delete[] buffer;
        }
        else
        {
            const unsigned long size = type == MATERIAL_PARAM_VECTOR3 ? VECTOR3_BYTES
                                     : type == MATERIAL_PARAM_VECTOR4 ? VECTOR4_BYTES : WORD_BYTES;
            const bool ok = FsRead(fs, handle, value.Words + 1, size);
            fs->CloseFile(handle);
            if (!ok)
                return false;
            if (type == MATERIAL_PARAM_WRAP_MODE)
                value.Words[1] = (value.Words[1] >> WRAP_MODE_FIELD_SHIFT) & WRAP_MODE_FIELD_MASK;
        }
    }
    StoreParameterValue(index, entry, value.Words);
    return true;
}

// Wrap and both address modes share a word, so each update reads the previous value first.
// Retail: 0x066f24a0
bool CMaterialImpl::SaveParameterToFileSystem(IFileSystem* fileSystem, const ShadingPropertyRecord* entry,
                                              unsigned long index)
{
    FlmScopedTypedValue value;
    const unsigned long type = entry->Current.Type;
    value.Words[0] = type;
    const unsigned long* raw = (const unsigned long*)(GetParameterAddress(index));
    if (raw == nullptr)
        return false;
    switch (type)
    {
    case MATERIAL_PARAM_VECTOR4: value.Words[4] = raw[3]; [[fallthrough]];
    case MATERIAL_PARAM_VECTOR3:
        value.Words[3] = raw[2];
        value.Words[2] = raw[1];
        [[fallthrough]];
    case MATERIAL_PARAM_INTEGER: case MATERIAL_PARAM_FLOAT: case MATERIAL_PARAM_WRAP_MODE: case MATERIAL_PARAM_ADDRESS_MODE: case MATERIAL_PARAM_UNKNOWN_10:
        value.Words[1] = raw[0];
        break;
    case MATERIAL_PARAM_STRING: case MATERIAL_PARAM_TEXTURE_NAME:
        FlmAssignString(value.Words, (const char*)(raw[0]));
        break;
    case MATERIAL_PARAM_COMPONENT:
        FlmAssignInterface(value.Words, reinterpret_cast<IDAComponent*>((raw[0])));
        break;
    default:
        break;
    }
    const char* path = entry->Name;
    if (type == MATERIAL_PARAM_COMPONENT || type == MATERIAL_PARAM_NONE || type > MATERIAL_PARAM_ADDRESS_MODE)
        return true;
    if (type == MATERIAL_PARAM_WRAP_MODE)
    {
        unsigned long packed = 0;
        const unsigned long handle = FsOpen(fileSystem, path);
        if (handle != NO_FILE_HANDLE)
        {
            unsigned long readValue;
            if (FsRead(fileSystem, handle, &readValue, sizeof(readValue)))
                packed = readValue;
            fileSystem->CloseFile(handle);
        }
        packed ^= (packed ^ (value.Words[1] << WRAP_MODE_FIELD_SHIFT)) & (WRAP_MODE_FIELD_MASK << WRAP_MODE_FIELD_SHIFT);
        // The path is read from the entry again after the file system calls.
        const char* writePath = entry->Name;
        return (long)(FlmWriteSmallConfigValue(fileSystem, writePath, &packed)) >= 0;
    }
    if (type == MATERIAL_PARAM_ADDRESS_MODE)
    {
        unsigned long packed = 0;
        FlmReadPackedWord(fileSystem, path, &packed);
        const unsigned long flags = entry->Flags;
        const int fieldIndex = (flags & MATERIAL_PARAM_FLAG_ADDRESS_U) == 0 && (flags & MATERIAL_PARAM_FLAG_ADDRESS_V) != 0 ? 1 : 0;
        FlmPackTwoBitField(&packed, value.Words[1], fieldIndex);
        // The path is read from the entry again after the file system calls.
        const char* writePath = entry->Name;
        return (long)(FlmWriteSmallConfigValue(fileSystem, writePath, &packed)) >= 0;
    }
    const void* buffer = value.Words + 1;
    unsigned long size = WORD_BYTES;
    if (type == MATERIAL_PARAM_VECTOR3)
        size = VECTOR3_BYTES;
    else if (type == MATERIAL_PARAM_VECTOR4)
        size = VECTOR4_BYTES;
    else if (type == MATERIAL_PARAM_STRING || type == MATERIAL_PARAM_TEXTURE_NAME)
    {
        buffer = (const char*)(value.Words[1]);
        size = (unsigned long)(std::strlen((const char*)(buffer))) + 1;
    }
    const unsigned long handle = FsOpenForWrite(fileSystem, path);
    if (handle == NO_FILE_HANDLE)
        return false;
    const bool ok = FsWrite(fileSystem, handle, buffer, size);
    fileSystem->CloseFile(handle);
    return ok;
}

CMaterialImpl::CMaterialImpl()
    : m_Pipeline(nullptr),
      m_TextureLibrary(nullptr),
      m_VertexBufferManager(nullptr),
      m_RpDraw(nullptr),
      m_InstanceName(nullptr),
      m_TextureBlock(nullptr),
      m_TextureVerifyCount(0),
      m_AlphaBlend(0),
      m_OneBitAlpha(0)
{
    m_Material = {};
    m_Material.Diffuse.r = 1.0f;
    m_Material.Ambient.g = 1.0f;
    m_Material.Specular.b = 1.0f;
}

// The Colorize, Wire, Wire2, Shadow, EngineGlow and HUDAnim constructors clear the material,
// then set only Diffuse and Ambient RGBA to white.
void CMaterialImpl::SeedWhiteMaterial()
{
    const D3DCOLORVALUE white = {1.0f, 1.0f, 1.0f, 1.0f};
    m_Material = {};
    m_Material.Diffuse = white;
    m_Material.Ambient = white;
}

// The base part is destroyed after the class's own destructor, also when that one throws.
CMaterialImpl::~CMaterialImpl() noexcept(false)
{
    ReleaseMaterialResources();
}

void CMaterialImpl::ReleaseMaterialResources()
{
    for (unsigned long index = 0; index < m_TextureVerifyCount; ++index)
    {
        FlmTextureRecord* record = &m_TextureBlock[index];
        if (record->PlaybackGroupID != NO_PLAYBACK_GROUP)
        {
            m_TextureLibrary->DecRefByID(record->PlaybackGroupID);
            record->PlaybackGroupID = NO_PLAYBACK_GROUP;
        }
    }
    // All groups are released before the elements are torn down in reverse order.
    if (m_TextureBlock != nullptr)
    {
        for (unsigned long remaining = m_TextureVerifyCount; remaining != 0; --remaining)
        {
            FlmTextureRecord* record = &m_TextureBlock[remaining - 1];
            std::free(record->Name);
            record->Name = nullptr;
        }
    }
    delete[] m_TextureBlock;
    m_TextureBlock = nullptr;
    m_TextureVerifyCount = 0;
    m_TextureLibrary = nullptr;
    m_Pipeline = nullptr;
    m_VertexBufferManager = nullptr;
    std::free(m_InstanceName); // The owned name goes after the texture array.
    m_InstanceName = nullptr;
}

// Answers only IMaterial.
// Retail: 0x066f5830
Genresult DACOM_API CMaterialImpl::CInner::QueryInterface(const char* iid, void** out)
{
    if (std::strcmp(iid, IID_IMaterial) == 0)
    {
        IMaterial* face = m_Owner;
        face->AddRef(); // AddRef precedes publishing the output, and may call the outer.
        *out = face;
        return GR_OK;
    }
    *out = nullptr;
    return GR_INTERFACE_UNSUPPORTED;
}

unsigned long DACOM_API CMaterialImpl::CInner::AddRef()
{
    return ++m_RefCount;
}

// A count of zero is not decremented; the count is set to 1 before the owner is deleted.
// Retail: 0x066f5190
unsigned long DACOM_API CMaterialImpl::CInner::Release()
{
    if (m_RefCount != 0)
        --m_RefCount;
    const unsigned long remaining = m_RefCount;
    if (remaining == 0)
    {
        m_RefCount = 1;
        delete m_Owner;
    }
    return remaining;
}

// Each interface is queried, then released at once; the outer container holds the objects.
// Retail: 0x066f1210
Genresult DACOM_API CMaterialImpl::Initialize(IDAComponent* outer)
{
    if (outer == nullptr)
        return GR_GENERIC;

    Genresult result = outer->QueryInterface(IID_ITextureLibraryA, (void**)(&m_TextureLibrary));
    if (result < 0)
    {
        FlmFdump(FDUMP_TRACE1, __FILE__, __LINE__, "TRACE_1",
                 "IMaterialImpl: intitialize: this material requires IID_ITextureLibrary\n");
        return GR_GENERIC;
    }
    m_TextureLibrary->Release();

    result = outer->QueryInterface(IID_IRenderPipeline8B, (void**)(&m_Pipeline));
    if (result < 0)
    {
        FlmFdump(FDUMP_TRACE1, __FILE__, __LINE__, "TRACE_1",
                 "IMaterialImpl: intitialize: this material requires IID_IRenderPipeline\n");
        return GR_GENERIC;
    }
    m_Pipeline->Release();

    result = outer->QueryInterface(IID_IRPDraw, (void**)(&m_RpDraw));
    if (result < 0)
    {
        FlmFdump(FDUMP_TRACE1, __FILE__, __LINE__, "TRACE_1",
                 "IMaterialImpl: intitialize: this material requires IID_IRPDraw\n");
        return GR_GENERIC;
    }
    m_RpDraw->Release();

    result = outer->QueryInterface(IID_IVertexBufferManager,
                                   (void**)(&m_VertexBufferManager));
    if (result < 0)
    {
        FlmFdump(FDUMP_TRACE1, __FILE__, __LINE__, "TRACE_1",
                 "IMaterialImpl: intitialize: this material requires IID_IVertexBufferManager\n");
        return GR_GENERIC;
    }
    m_VertexBufferManager->Release();

    void* paramBase = nullptr;
    const unsigned long paramCount = GetParameterTable(&paramBase);
    ShadingPropertyRecord* descriptors = static_cast<ShadingPropertyRecord*>(paramBase);
    m_TextureVerifyCount = 0;
    for (unsigned long index = 0; index < paramCount; ++index)
    {
        if (descriptors[index].Current.Type == MATERIAL_PARAM_TEXTURE_NAME)
            ++m_TextureVerifyCount;
    }
    if (m_TextureVerifyCount != 0)
    {
        m_TextureBlock = new FlmTextureRecord[m_TextureVerifyCount];
        for (unsigned long index = 0; index < m_TextureVerifyCount; ++index)
        {
            FlmTextureRecord* record = &m_TextureBlock[index];
            record->Name = nullptr;
            record->PlaybackGroupID = NO_PLAYBACK_GROUP;
            record->Frame.Handle = 0;
            record->Wrap = TEXTURE_WRAP_FIRST_COORD_SET;
            record->AddressU = 0;
            record->AddressV = 0;
            record->SingleFrame = 0;
        }
    }
    for (unsigned long index = 0; index < paramCount; ++index)
    {
        ShadingPropertyRecord* entry = &descriptors[index];
        StoreParameterValue(index, entry, &entry->Current);
    }

    return GR_OK;
}

// Entries with MATERIAL_PARAM_FLAG_NOT_SAVED are not loaded. A failed entry with
// PARAM_FLAG_REPORT_LOAD_FAILURE reports a diagnostic; the loop goes on and the result is still
// GR_OK.
// Retail: 0x066f13e0
Genresult DACOM_API CMaterialImpl::LoadFromFileSystem(IFileSystem* fileSystem)
{
    void* base = nullptr;
    const unsigned long count = GetParameterTable(&base);
    for (unsigned long index = 0; index < count; ++index)
    {
        ShadingPropertyRecord* entry = static_cast<ShadingPropertyRecord*>(base) + index;
        if ((entry->Flags & MATERIAL_PARAM_FLAG_NOT_SAVED) != 0)
            continue;
        if (LoadDeclaredParameter(fileSystem, entry, index) ||
            (entry->Flags & PARAM_FLAG_REPORT_LOAD_FAILURE) == 0)
            continue;

        const char* instance = m_InstanceName != nullptr ? m_InstanceName : "(Unnamed)";
        const char* classObject = ClassName();
        const char* description = entry->Description;
        char message[0x2000];
        FormatFdumpText(message, "Unable to load parameter '%s' for '%s' (%s)\n",
                  description, instance, classObject);
        g_Fdump(FDUMP_TRACE1, "%s(%d) : TRACE_1:General:%s", __FILE__, __LINE__, message);
    }
    return GR_OK;
}

// Saves each entry without MATERIAL_PARAM_FLAG_NOT_SAVED. A failed write is reported; the loop
// goes on and returns -1 after the last entry.
// Retail: 0x066f14f0
Genresult DACOM_API CMaterialImpl::SaveProperties(IFileSystem* fileSystem)
{
    void* base = nullptr;
    const unsigned long count = GetParameterTable(&base);

    Genresult result = GR_OK;
    for (unsigned long index = 0; index < count; ++index)
    {
        const ShadingPropertyRecord* entry = static_cast<const ShadingPropertyRecord*>(base) + index;
        if ((entry->Flags & MATERIAL_PARAM_FLAG_NOT_SAVED) != 0)
            continue;
        if (SaveParameterToFileSystem(fileSystem, entry, index))
            continue;

        const char* instance = m_InstanceName != nullptr ? m_InstanceName : "(Unnamed)";
        const char* classObject = ClassName();
        const char* description = entry->Description;
        char message[0x2000];
        FormatFdumpText(message, "Unable to save parameter '%s' for '%s' (%s)\n",
                  description, instance, classObject);
        g_Fdump(FDUMP_TRACE1, "%s(%d) : TRACE_1:General:%s", __FILE__, __LINE__, message);
        result = GR_GENERIC;
    }
    return result;
}

// Only the pipeline verification result is returned, even if binding fails.
// Retail: 0x066f15d0
Genresult DACOM_API CMaterialImpl::ApplyVerify(void* /*Context*/, float /*Extra*/)
{
    Setup();
    Bind(nullptr);
    const Genresult verify = PipelineVerifyState(m_Pipeline);
    Teardown(nullptr);
    return verify;
}

// The count is read again on every iteration.
// Retail: 0x066f1610
Genresult DACOM_API CMaterialImpl::ResolveTextures(float /*Delta*/)
{
    for (unsigned long index = 0; index < m_TextureVerifyCount; ++index)
    {
        FlmTextureRecord* record = &m_TextureBlock[index];
        if (record->PlaybackGroupID == NO_PLAYBACK_GROUP)
            record->Frame.Handle = 0;
        else if (record->SingleFrame == 0)
            m_TextureLibrary->GetFrame(record->PlaybackGroupID, TEXTURE_FRAME_CURRENT, &record->Frame);
    }
    return GR_OK;
}

// Per-vertex colour is reset only when the context enabled it. m_Pipeline is never tested for
// null in this module: a failed query in Initialize fails the creation.
// Retail: 0x066f3330
Genresult DACOM_API CMaterialImpl::Teardown(MaterialSubmitContext* context)
{
    if (ContextWantsColorVertex(context))
        PipelineSetRenderState(m_Pipeline, D3DRS_COLORVERTEX, FALSE);
    return GR_OK;
}

Genresult DACOM_API CMaterialImpl::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                          unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                          unsigned long flags)
{
    // The shared draw of Colorize, EngineGlow and HUDIcon.
    return SubmitRpDrawGeometry(m_RpDraw, m_Pipeline, m_VertexBufferManager, context, primType, start, count, ibStart, indexSpan, flags);
}

// Keeps at most INSTANCE_NAME_CAPACITY bytes, lowercased.
// Retail: 0x066f1670
Genresult DACOM_API CMaterialImpl::SetName(const char* name)
{
    std::free(m_InstanceName);
    m_InstanceName = nullptr;
    if (name == nullptr)
        return GR_OK;

    size_t nameBytes = std::strlen(name) + 1;
    if (nameBytes > INSTANCE_NAME_CAPACITY)
        nameBytes = INSTANCE_NAME_CAPACITY;
    m_InstanceName = (char*)(std::malloc(nameBytes));
    if (m_InstanceName == nullptr)
        throw std::bad_alloc(); // Fails as operator new does.
    std::strncpy(m_InstanceName, name, nameBytes);
    m_InstanceName[nameBytes - 1] = '\0';
    _strlwr(m_InstanceName);
    return GR_OK;
}

// The only early return is an unset name.
// Retail: 0x066f16e0
Genresult DACOM_API CMaterialImpl::GetName(char* out, unsigned long size)
{
    if (m_InstanceName == nullptr)
        return GR_GENERIC;
    std::strncpy(out, m_InstanceName, size);
    out[size - 1] = '\0';
    return GR_OK;
}

// Calls ClassName twice.
// Retail: 0x066f1720
Genresult DACOM_API CMaterialImpl::CopyClassName(char* out, unsigned long size)
{
    if (ClassName() == nullptr)
        return GR_GENERIC;
    std::strncpy(out, ClassName(), size);
    out[size - 1] = '\0';
    return GR_OK;
}

Genresult DACOM_API CMaterialImpl::GetPassCount(int* out)
{
    if (out != nullptr)
        *out = 1;
    return GR_OK;
}

// Retail: 0x066f2d80
Genresult DACOM_API CMaterialImpl::GetRenderFlags(unsigned long* out)
{
    *out = 8; // Backdrop / Starsphere, Glass, PlanetWater and Shadow; no alpha bit
    return GR_OK;
}

// Retail: 0x066f1770
Genresult DACOM_API CMaterialImpl::GetParameterCount(unsigned long* outCount)
{
    *outCount = GetParameterTable(nullptr);
    return GR_OK;
}

Genresult DACOM_API CMaterialImpl::GetParameterDescriptor(unsigned long index, void* outDesc)
{
    // Copy the indexed declared-property descriptor including its owned typed values.
    void* base;
    const unsigned long count = GetParameterTable(&base);
    if (count <= index)
        return GR_GENERIC;

    const ShadingPropertyRecord* entry = static_cast<const ShadingPropertyRecord*>(base) + index;
    ShadingPropertyRecord* out = static_cast<ShadingPropertyRecord*>(outDesc);
    // Preserve the four ordered stores even when the output aliases the source.
    out->Flags = entry->Flags;
    out->Name = entry->Name;
    out->Description = entry->Description;
    out->Callback = entry->Callback;

    FlmAssignTypedValue(&out->Current, &entry->Current);
    FlmAssignTypedValue(&out->Minimum, &entry->Minimum);
    FlmAssignTypedValue(&out->Maximum, &entry->Maximum);
    return GR_OK;
}

Genresult DACOM_API CMaterialImpl::GetParameterValue(unsigned long index, void* outDesc)
{
    // Read the live property into the caller's typed value with ownership preserved.
    void* base;
    const unsigned long count = GetParameterTable(&base);
    if (count <= index)
        return GR_GENERIC;

    const ShadingPropertyRecord* entry = static_cast<const ShadingPropertyRecord*>(base) + index;
    const unsigned long realType = entry->Current.Type;

    ShadingPropertyValue* result = static_cast<ShadingPropertyValue*>(outDesc);
    if (result->Type != realType)
        FlmReleaseTypedValue((unsigned long*)result);
    result->Type = realType;

    void* raw = GetParameterAddress(index);
    if (raw == nullptr)
        return GR_GENERIC;
    const unsigned long* rawWords = (const unsigned long*)raw;

    // The output type is read again after GetParameterAddress returns.
    switch (result->Type)
    {
    case MATERIAL_PARAM_VECTOR3:
        result->Payload2 = rawWords[2];
        result->Payload1 = rawWords[1];
        result->Payload0 = rawWords[0];
        return GR_OK;
    case MATERIAL_PARAM_VECTOR4:
        result->Payload3 = rawWords[3];
        result->Payload2 = rawWords[2];
        result->Payload1 = rawWords[1];
        result->Payload0 = rawWords[0];
        return GR_OK;
    case MATERIAL_PARAM_INTEGER:
    case MATERIAL_PARAM_FLOAT:
    case MATERIAL_PARAM_WRAP_MODE:
    case MATERIAL_PARAM_ADDRESS_MODE:
    case MATERIAL_PARAM_UNKNOWN_10:
        result->Payload0 = rawWords[0];
        return GR_OK;
    case MATERIAL_PARAM_STRING:
    case MATERIAL_PARAM_TEXTURE_NAME:
        FlmAssignString((unsigned long*)result, (const char*)rawWords[0]);
        return GR_OK;
    case MATERIAL_PARAM_COMPONENT:
        FlmAssignInterface((unsigned long*)result, reinterpret_cast<IDAComponent*>(rawWords[0]));
        return GR_OK;
    default:
        return GR_OK;
    }
}

Genresult DACOM_API CMaterialImpl::SetParameterValue(unsigned long index, void* value)
{
    // Validate before storing the indexed property.
    void* base;
    const unsigned long count = GetParameterTable(&base);
    if (count <= index)
        return GR_GENERIC;

    ShadingPropertyRecord* entry = static_cast<ShadingPropertyRecord*>(base) + index;
    if (!ValueWithinDeclaredRange(index, entry, value))
        return GR_GENERIC;
    StoreParameterValue(index, entry, value);
    return GR_OK; // Whatever StoreParameterValue returns.
}

// Retail: 0x066fad90
Genresult __thiscall CMaterialImpl::InitializeFromDescriptor(void* /*desc*/)
{
    return GR_OK;
}

// Retail: 0x066fad90
Genresult __thiscall CMaterialImpl::ApplyInitialRenderStates(void* /*param1*/)
{
    return GR_OK;
}

// Resolves the new groups before dropping the old ids.
// Retail: 0x066f1da0
Genresult __thiscall CMaterialImpl::Setup()
{
    void* resolvedRecord; // Not cleared before FindTextureByCRC.
    for (unsigned long index = 0; index < m_TextureVerifyCount; ++index)
    {
        FlmTextureRecord* record = &m_TextureBlock[index];
        ITextureLibrary2* library = m_TextureLibrary;
        const int oldPlaybackGroupID = record->PlaybackGroupID;
        const char* name = record->Name;
        record->Frame.Handle = 0;
        record->PlaybackGroupID = NO_PLAYBACK_GROUP;
        record->SingleFrame = 1;
        bool verified = true;
        if (name != nullptr)
        {
            NameKey query = {name, DACOM_CRC::GetCRC32(name)};
            if (library->FindTextureByCRC(&query, &resolvedRecord) >= 0)
            {
                int frameCount;
                library->GetFrameCount(resolvedRecord, &frameCount);
                record->SingleFrame = frameCount == 1 ? 1 : 0;
                if (library->CreatePlaybackGroup(resolvedRecord, &record->PlaybackGroupID) >= 0 &&
                    record->SingleFrame != 0)
                    library->GetFrame(record->PlaybackGroupID, 0, &record->Frame);
                library->ReleaseTextureRecord(resolvedRecord);
            }
            else
            {
                name = record->Name;
                verified = std::strcmp(name, "(None)") == 0;
            }
        }
        if (oldPlaybackGroupID != NO_PLAYBACK_GROUP)
            library->DecRefByID(oldPlaybackGroupID);
        if (verified)
            continue;

        char message[0x2000];
        name = m_TextureBlock[index].Name;
        FormatFdumpText(message, "texture verify failed: %s: %s",
                     m_InstanceName, name);
        FlmFdump(FDUMP_NOTICE, __FILE__, __LINE__, "NOTICE", message);
    }
    // The zero-count branch also reaches this tail; it uses threshold 1.0.
    RecomputeOpacityFlags();
    return GR_OK;
}

bool __thiscall CMaterialImpl::ValueWithinDeclaredRange(unsigned long index, void* entry, void* value)
{
    // Require the declared type, then check the type-specific range.
    const ShadingPropertyRecord* record = static_cast<const ShadingPropertyRecord*>(entry);
    const ShadingPropertyValue* typed = static_cast<const ShadingPropertyValue*>(value);
    const unsigned long entryType = record->Current.Type;
    if (entryType != typed->Type)
        return false;

    unsigned long componentCount = 0;
    if (entryType == MATERIAL_PARAM_FLOAT)
        componentCount = 1;
    else if (entryType == MATERIAL_PARAM_VECTOR3)
        componentCount = 3;
    else if (entryType == MATERIAL_PARAM_VECTOR4)
        componentCount = 4;
    else
        return true; // types without a range are always accepted

    const float* lo = (const float*)(&record->Minimum.Payload0);
    const float* hi = (const float*)(&record->Maximum.Payload0);
    const float* val = (const float*)(&typed->Payload0);

    for (unsigned long component = 0; component < componentCount; ++component)
    {
        // Unordered passes both tests.
        if ((double)(val[component]) >=
            (double)(hi[component]) + FLM_VERIFY_EPSILON)
            return false;
        if ((double)(val[component]) <=
            (double)(lo[component]) - FLM_VERIFY_EPSILON)
            return false;
    }
    return true;
}

// Diffuse also sets ambient. An opacity change refreshes the blend flags.
// Retail: 0x066f2ad0
Genresult __thiscall CMaterialImpl::StoreParameterValue(unsigned long index, void* entry, void* value)
{
    void* raw = GetParameterAddress(index);
    if (raw != nullptr)
    {
        const unsigned long* srcWords = (const unsigned long*)(value);
        unsigned long* destWords = (unsigned long*)(raw);
        switch (srcWords[0])
        {
        case MATERIAL_PARAM_VECTOR3:
            destWords[2] = srcWords[3];
            destWords[1] = srcWords[2];
            destWords[0] = srcWords[1];
            break;
        case MATERIAL_PARAM_VECTOR4:
            destWords[3] = srcWords[4];
            destWords[2] = srcWords[3];
            destWords[1] = srcWords[2];
            destWords[0] = srcWords[1];
            break;
        case MATERIAL_PARAM_INTEGER:
        case MATERIAL_PARAM_FLOAT:
        case MATERIAL_PARAM_WRAP_MODE:
        case MATERIAL_PARAM_ADDRESS_MODE:
        case MATERIAL_PARAM_UNKNOWN_10:
            destWords[0] = srcWords[1];
            break;
        case MATERIAL_PARAM_STRING:
        case MATERIAL_PARAM_TEXTURE_NAME:
            FlmAssignStringRaw((void**)(raw), srcWords);
            break;
        case MATERIAL_PARAM_COMPONENT:
            FlmAssignInterfaceRaw((void**)(raw),
                                  reinterpret_cast<IDAComponent*>((srcWords[1])));
            break;
        default:
            break;
        }
    }

    const char* shortTag = static_cast<const ShadingPropertyRecord*>(entry)->Name;
    if (shortTag[0] == 'D' && shortTag[1] == 'c' && shortTag[2] == '\0')
    {
        m_Material.Ambient = m_Material.Diffuse;
        return GR_OK;
    }
    if (shortTag[0] == 'O' && shortTag[1] == 'c' && shortTag[2] == '\0')
        RecomputeOpacityFlags();
    return GR_OK;
}

// Only opaque diffuse colours consult the texture format. One-bit alpha is tracked separately.
void CMaterialImpl::RecomputeOpacityFlags()
{
    // Equal, greater or unordered alpha clears m_AlphaBlend.
    m_AlphaBlend = m_Material.Diffuse.a < (float)OPAQUE_ALPHA ? 1 : 0;
    m_OneBitAlpha = 0;
    if (m_AlphaBlend != 0)
        return;
    int actualFormat = PixelFormatFromD3D(D3DFMT_UNKNOWN);
    const unsigned long handle = m_TextureBlock->Frame.Handle;
    if (handle == 0)
        return;
    if (m_Pipeline->GetTextureFormat((void*)(handle), &actualFormat) < 0)
        return;
    const PixelFormatDesc* actualDescriptor = PixelFormatGetDesc(actualFormat);
    m_OneBitAlpha = actualDescriptor->Alpha.Bits == 1 ? 1 : 0;
    if ((actualFormat >= TEXTURE_FORMAT_DXT1 && actualFormat <= TEXTURE_FORMAT_DXT5) ||
        (PixelFormatGetDesc(actualFormat)->HasAlpha & 0xff) != 0)
        m_AlphaBlend = m_OneBitAlpha == 0 ? 1 : 0;
    else
        m_AlphaBlend = 0;
}

// The base has no properties.
// Retail: 0x066f2cd0
unsigned long __thiscall CMaterialImpl::GetParameterTable(void** outBase)
{
    if (outBase != nullptr)
        *outBase = nullptr;
    return 0;
}

// Retail: 0x066fad90
void* __thiscall CMaterialImpl::GetParameterAddress(unsigned long /*Index*/)
{
    return nullptr;
}

// Apply this texture entry's coordinates and wrapping to the selected stage.
void CMaterialImpl::ApplyTssFromTextureBlock(unsigned long stage, const FlmTextureRecord* record)
{
    unsigned long const coord = (record->Wrap >= TEXTURE_WRAP_FIRST_COORD_SET)
                                    ? (record->Wrap - TEXTURE_WRAP_FIRST_COORD_SET) : 0;
    PipelineSetTextureStageState(m_Pipeline, stage, D3DTSS_TEXCOORDINDEX, coord);
    // The address modes are stored minus D3DTADDRESS_WRAP.
    PipelineSetTextureStageState(m_Pipeline, stage, D3DTSS_ADDRESSU, record->AddressU + D3DTADDRESS_WRAP);
    PipelineSetTextureStageState(m_Pipeline, stage, D3DTSS_ADDRESSV, record->AddressV + D3DTADDRESS_WRAP);
}

// The texture handle of a texture entry.
unsigned long CMaterialImpl::TextureHandleAt(const FlmTextureRecord* record) const
{
    return record->Frame.Handle;
}

bool CMaterialImpl::ContextWantsColorVertex(MaterialSubmitContext* context) const
{
    if (context == nullptr)
        return false;
    const RpVertexSrcDesc* source = (context)->SourceVertices;
    if (source == nullptr)
        return false;
    return source->Diffuse.Base != nullptr;
}

float CMaterialImpl::GetDiffuseAlpha() const
{
    return m_Material.Diffuse.a;
}

// The draw context borrows the original material. Only the queried interface needs a release.
Genresult CMaterialImpl::TeardownReplacedMaterial(MaterialSubmitContext* context)
{
    ScopedComponentReference batched;
    if (context->ReplacedMaterial->QueryInterface(IID_IBatchedMaterial, &batched.Object) >= 0)
        return static_cast<IBatchedMaterial*>(batched.Object)->Teardown(context);
    return context->ReplacedMaterial->Teardown(context);
}

Genresult CMaterialImpl::SubmitReplacedMaterial(MaterialSubmitContext* context, unsigned long primType,
                                               unsigned long start, unsigned long count, unsigned long ibStart,
                                               unsigned long indexSpan, unsigned long flags)
{
    ScopedComponentReference batched;
    if (context->ReplacedMaterial->QueryInterface(IID_IBatchedMaterial, &batched.Object) >= 0)
        return static_cast<IBatchedMaterial*>(batched.Object)->Submit(context, primType, start, count,
                                                                     ibStart, indexSpan, flags);
    return context->ReplacedMaterial->Submit(context, primType, start, count, ibStart, indexSpan, flags);
}
