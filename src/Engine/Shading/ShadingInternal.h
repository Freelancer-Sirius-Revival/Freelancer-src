// Internal declarations shared by the Shading module: the D3D8-numbered render and texture
// stage state constants, the aggregation descriptors, the texture entry and frame records, the
// [MaterialMap] and [BatchedMaterials] rule records, and forward declarations of the five
// service classes.
//
// Retail: Shading.dll.

#pragma once

#include "DACOM/DACOM.h"
#include "Render/IRenderPipeline.h"
#include "Render/PixelFormat.h"
#include "X86Math/X86Math.h"
#include "LuaProfile/LuaProfile.h"
#include "Shading/Shading.h"
#include "ReadFile/ReadFile.h"

#include <cstddef>
#include <cstdio>
#include <cstring>
#include <new>
#include "MaterialRegex.h"
#include <utility>
#include <string>
#include <vector>

static const void* REGISTER_PRIORITY = (const void*)0x80000000;

// A texture playback id (ITextureLibrary2::CreatePlaybackGroup) that names no playback: the
// output of a failed CreatePlaybackGroup and the id of a texture block without a texture.
static const int NO_TEXTURE_PLAYBACK = -1;

// The material batcher's bins (IMaterialBatcher2::SelectBin): a batched material goes to the
// translucent bin when its render flags have MATERIAL_RENDER_TRANSLUCENT, else to the opaque bin.
static const unsigned long BATCH_BIN_OPAQUE = 0;
static const unsigned long BATCH_BIN_TRANSLUCENT = 1;
static const unsigned long BATCH_BIN_COUNT = 2;

// Bin order keys (IMaterialBatcher2::SetBinOrder): a negative key draws every submit at once,
// other keys queue the submits and flush the bins in ascending key order.
static const long BATCH_ORDER_IMMEDIATE = -1;
static const long BATCH_ORDER_QUEUED = 1;

// The longest material or material type name, terminator included; longer names are cut.
static const unsigned long MATERIAL_NAME_SIZE = 0x40;

// A 4x4 row-major texture transform (SetTextureStageTransform, IImaInstance::FillUVMatrix) and
// the elements Shading writes.
static const unsigned long UV_MATRIX_ELEMENTS = 16;
static const unsigned long UV_MATRIX_U_SCALE = 0;  // row 0, column 0
static const unsigned long UV_MATRIX_U_OFFSET = 2; // row 0, column 2
static const unsigned long UV_MATRIX_V_SCALE = 5;  // row 1, column 1
static const unsigned long UV_MATRIX_V_OFFSET = 6; // row 1, column 2
static const unsigned long UV_MATRIX_Z_SCALE = 10; // row 2, column 2
static const unsigned long UV_MATRIX_W_SCALE = 15; // row 3, column 3

// Indexed by a D3DRS_CULLMODE value: NONE stays, CW and CCW swap.
static const unsigned long CULL_FLIP[4] = {0, D3DCULL_NONE, D3DCULL_CCW, D3DCULL_CW};

// ShadingPropertyValue and ShadingPropertyRecord live in Shading/Shading.h because
// freelancer.exe's SwappedMaterial reads them.

inline void PipeSetRs(IRenderPipeline* pipeline, D3DRENDERSTATETYPE state, unsigned long value)
{
    if (pipeline != nullptr)
        pipeline->SetRenderState(state, (int)value);
}

inline Genresult PipeGetTextureFormat(IRenderPipeline* pipeline, unsigned long handle,
                                      int* outFormat)
{
    if (pipeline == nullptr || outFormat == nullptr)
        return GR_GENERIC;
    return pipeline->GetTextureFormat((void*)handle, outFormat);
}

// The alpha width and the has-alpha byte of a format id's descriptor (Render/PixelFormat.h). Unlike
// PixelFormatGetDesc these also send a negative id to descriptor 0.
inline unsigned long PixelFormatAlphaBits(int formatIndex)
{
    if (formatIndex < 0 || formatIndex > TEXTURE_FORMAT_DXT5)
        return PixelFormatGetDesc(0)->Alpha.Bits;
    return PixelFormatGetDesc(formatIndex)->Alpha.Bits;
}

inline unsigned char PixelFormatHasAlpha(int formatIndex)
{
    if (formatIndex < 0 || formatIndex > TEXTURE_FORMAT_DXT5)
        return (unsigned char)PixelFormatGetDesc(0)->HasAlpha;
    return (unsigned char)PixelFormatGetDesc(formatIndex)->HasAlpha;
}

inline void PipeSetTss(IRenderPipeline* pipeline, unsigned long stage, unsigned long type,
                       unsigned long value)
{
    if (pipeline != nullptr)
        pipeline->SetTextureStageState((int)stage, (int)type,
                                       (int)value);
}

inline void PipeSetTexture(IRenderPipeline* pipeline, unsigned long stage, unsigned long handle)
{
    if (pipeline != nullptr)
        pipeline->SetTextureStageTexture((int)stage,
                                         (void*)handle);
}


// Walks a render-state or texture-stage-state table: the first word is the first state, then
// pairs of value and next state follow; a next state of zero ends the table.
inline void ApplyStateTable(IRenderPipeline* pipeline, const unsigned long* table,
                            bool textureStage,
                            unsigned long stage)
{
    if (pipeline == nullptr || table == nullptr)
        return;
    unsigned long state = table[0];
    unsigned long index = 0;
    if (state == 0)
        return;
    while (true)
    {
        const unsigned long value = table[index + 1];
        if (textureStage)
            PipeSetTss(pipeline, stage, state, value);
        else
            PipeSetRs(pipeline, (D3DRENDERSTATETYPE)state, value);
        const unsigned long next = table[index + 2];
        if (next == 0)
            break;
        state = next;
        index += 2;
    }
}

inline bool ReadNamedBytes(IFileSystem* fileSystem, const char* name, void* buffer, unsigned long size)
{
    if (fileSystem == nullptr || name == nullptr || buffer == nullptr)
        return false;
    FileSystemDesc desc;
    desc.Init(name, "FileSystem");
    const int handle = fileSystem->OpenByDesc(&desc);
    if (handle == NO_FILE_HANDLE)
        return false;
    unsigned long bytesRead = 0;
    const int readOk =
        fileSystem->Read((unsigned long)handle, buffer, size, &bytesRead, 0);
    fileSystem->CloseFile((unsigned long)handle);
    // A zero Read result counts as failure even when the requested byte count is reported.
    return readOk != 0 && bytesRead == size;
}

// Replace the UTF entry and require the complete byte count for success.
inline bool WriteNamedBytes(IFileSystem* fileSystem, const char* name, const void* buffer,
                            unsigned long size)
{
    if (fileSystem == nullptr || name == nullptr || buffer == nullptr)
        return false;
    FileSystemDesc desc;
    desc.Init(name, "FileSystem");
    desc.Implementation = "UTF";
    desc.Access = GENERIC_READ | GENERIC_WRITE;
    desc.Creation = CREATE_ALWAYS;
    const int handle = fileSystem->OpenByDesc(&desc);
    if (handle == NO_FILE_HANDLE)
        return false;
    unsigned long bytesWritten = 0;
    const int writeOk = fileSystem->Write((unsigned long)handle, buffer, size, &bytesWritten, nullptr);
    fileSystem->CloseFile((unsigned long)handle);
    return writeOk != 0 && bytesWritten == size;
}

struct TexBlock
{
    const char* Name;
    int TextureID;
    TextureFrame Frame;         // ITextureLibrary2::GetFrame; the draws read only Handle
    unsigned long Flags;
    unsigned long AddressU;
    unsigned long AddressV;
    unsigned char SkipResolve;

    // Run for every element by the vector delete of a material's block array.
    ~TexBlock()
    {
        delete[] Name;
        Name = nullptr;
    }
};

static_assert(sizeof(TexBlock) == 0x2C, "TexBlock stride 0x2C");

// Serialized frame first word selects a canonical child, never a GPU handle.
struct StoredTextureFrame
{
    unsigned long ChildIndex;
    float UV[4];
};
static_assert(sizeof(StoredTextureFrame) == 0x14, "Texture frame file payload");

// Canonical name record: own GPU handle, frame descriptors and child pointers.
// Playback state is independently owned by TexturePlayback in TextureLibrary.h.
struct TextureEntry
{
    int RefCount;
    unsigned long GPUHandle;
    unsigned long CRC;
    bool HasName; // tells a null name from an empty one
    std::string FullName;
    char Name[128]; // truncated copy of FullName; identity uses FullName
    std::vector<StoredTextureFrame> Frames;
    std::vector<TextureEntry*> Children;
    float TileRate;

    TextureEntry() : RefCount(0), GPUHandle(0), CRC(0), HasName(false), TileRate(0.0f)
    {
        Name[0] = '\0';
    }

    // Release the owned name, then child storage, then frames.
    ~TextureEntry()
    {
        std::string().swap(FullName);
        std::vector<TextureEntry*>().swap(Children);
        std::vector<StoredTextureFrame>().swap(Frames);
    }

    const char* GetName() const
    {
        return HasName ? FullName.c_str() : nullptr;
    }

    void SetName(const char* newName)
    {
        HasName = newName != nullptr;
        if (newName == nullptr)
        {
            FullName.clear();
            Name[0] = '\0';
            return;
        }
        FullName.assign(newName);
        std::strncpy(Name, newName, sizeof(Name) - 1);
        Name[sizeof(Name) - 1] = '\0';
    }
};

struct MaterialMapRule
{
    int Key = MAP_RULE_TYPE;
    bool NamePattern = false;
    std::unique_ptr<MaterialRegex> Expression;
    std::string Pattern;
    std::string Type;

    MaterialMapRule() = default;
    // Release the program, the pattern, then the replacement type.
    ~MaterialMapRule()
    {
        Expression.reset();
        std::string().swap(Pattern);
        std::string().swap(Type);
    }
    // Move owning fields, retain the source key.
    MaterialMapRule(MaterialMapRule&& other) noexcept
        : Key(other.Key), NamePattern(other.NamePattern),
          Expression(std::move(other.Expression)), Pattern(std::move(other.Pattern)),
          Type(std::move(other.Type))
    {
        other.Pattern.clear();
        other.Type.clear();
    }

    MaterialMapRule& operator=(MaterialMapRule&& other) noexcept
    {
        Key = other.Key;
        NamePattern = other.NamePattern;
        Expression = std::move(other.Expression);
        Pattern = std::move(other.Pattern);
        Type = std::move(other.Type);
        other.Pattern.clear();
        other.Type.clear();
        return *this;
    }
};

struct MaterialGroup
{
    unsigned long ID;
    // Owned heap storage, so SetGroupName does not truncate long names.
    std::string Name;
    bool HasName = false;
    std::vector<unsigned long> Members;
};

struct CRCSlot : MaterialLibraryRecord
{
    unsigned long CRC;
};

struct BatchRule
{
    unsigned long Kind = 0;
    std::string Pattern;
    // Expression is destroyed before Pattern.
    std::unique_ptr<MaterialRegex> Expression;

    BatchRule() = default;
    BatchRule(BatchRule&& other) noexcept = default;
    BatchRule& operator=(BatchRule&& other) noexcept
    {
        // vector erase moves over the removed element: discard its program first.
        Expression = std::move(other.Expression);
        Pattern = std::move(other.Pattern);
        Kind = other.Kind;
        return *this;
    }
};

class CMaterial;
class CMaterialLibrary;
class CMaterialBatcher;
class CTextureLibrary;
class CMaterialAnimation;

void RegisterShadingComponents();

