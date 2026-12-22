// Declarations that the sources of the shading library share.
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

static const int NO_TEXTURE_PLAYBACK = -1;

// The bins of the material batcher.
static const unsigned long BATCH_BIN_OPAQUE = 0;
static const unsigned long BATCH_BIN_TRANSLUCENT = 1;
static const unsigned long BATCH_BIN_COUNT = 2;

// Keys for IMaterialBatcher2::SetBinOrder. A negative key draws each submit at once.
static const long BATCH_ORDER_IMMEDIATE = -1;
static const long BATCH_ORDER_QUEUED = 1;

// With the terminating null. Longer names are cut.
static const unsigned long MATERIAL_NAME_SIZE = 0x40;

// The elements of a texture matrix that are used. A row is four elements.
static const unsigned long UV_MATRIX_ELEMENTS = 16;
static const unsigned long UV_MATRIX_U_SCALE = 0;
static const unsigned long UV_MATRIX_U_OFFSET = 2;
static const unsigned long UV_MATRIX_V_SCALE = 5;
static const unsigned long UV_MATRIX_V_OFFSET = 6;
static const unsigned long UV_MATRIX_Z_SCALE = 10;
static const unsigned long UV_MATRIX_W_SCALE = 15;

// The index is a D3DRS_CULLMODE value.
static const unsigned long CULL_FLIP[4] = {0, D3DCULL_NONE, D3DCULL_CCW, D3DCULL_CW};

inline Genresult PipeGetTextureFormat(IRenderPipeline* pipeline, RpTextureHandle* handle,
                                      int* outFormat)
{
    if (pipeline == nullptr || outFormat == nullptr)
        return GR_GENERIC;
    return pipeline->GetTextureFormat(handle, outFormat);
}

// A negative index gives the first format.
inline unsigned long PixelFormatAlphaBits(int formatIndex)
{
    if (formatIndex < 0 || formatIndex > TEXTURE_FORMAT_DXT5)
        return PixelFormatGetDesc(0)->Alpha.Bits;
    return PixelFormatGetDesc(formatIndex)->Alpha.Bits;
}

inline bool PixelFormatHasAlpha(int formatIndex)
{
    if (formatIndex < 0 || formatIndex > TEXTURE_FORMAT_DXT5)
        return PixelFormatGetDesc(0)->HasAlpha != 0;
    return PixelFormatGetDesc(formatIndex)->HasAlpha != 0;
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
    return readOk != 0 && bytesRead == size;
}

// Replaces the file. False when it is not written completely.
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
    char* Name;
    int TextureID;
    TextureFrame Frame;
    unsigned long Flags;
    unsigned long AddressU;
    unsigned long AddressV;
    bool SkipResolve;

    ~TexBlock()
    {
        delete[] Name;
    }
};

// A frame as it is stored in the file "Frame rects".
struct StoredTextureFrame
{
    unsigned long ChildIndex;
    float UV[4];
};
static_assert(sizeof(StoredTextureFrame) == 0x14, "Texture frame file payload");

// A texture. An animated texture has frames and children and no handle of its own.
struct TextureEntry
{
    int RefCount;
    RpTextureHandle* GPUHandle;
    unsigned long CRC;
    bool HasName;
    std::string FullName;
    char Name[128]; // a cut copy of FullName
    std::vector<StoredTextureFrame> Frames;
    std::vector<TextureEntry*> Children;
    float TileRate;

    TextureEntry() : RefCount(0), GPUHandle(nullptr), CRC(0), HasName(false), TileRate(0.0f)
    {
        Name[0] = '\0';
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
};

struct MaterialGroup
{
    unsigned long ID;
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
    BatchRuleKind Kind = BATCH_RULE_TYPE;
    std::string Pattern;
    std::unique_ptr<MaterialRegex> Expression;
};

class CMaterial;
class CMaterialLibrary;
class CMaterialBatcher;
class CTextureLibrary;
class CMaterialAnimation;

void RegisterShadingComponents();

