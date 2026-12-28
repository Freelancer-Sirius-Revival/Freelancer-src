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

inline Genresult PipeGetTextureFormat(IRenderPipeline* pipeline, RpTextureHandle const* handle,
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
        return PixelFormatGetDesc(0)->AlphaPresent != 0;
    return PixelFormatGetDesc(formatIndex)->AlphaPresent != 0;
}

// Values of TexBlock::Flags from this on select a coordinate set.
constexpr unsigned long WRAP_MODE_COORD_SET_0 = 4;

// One texture of a material: the name from the material file and its playback in the texture library.
struct TexBlock
{
    char* Name = nullptr;
    int PlaybackID = NO_PLAYBACK;
    TextureFrame Frame = {};
    unsigned long Flags = WRAP_MODE_COORD_SET_0;
    unsigned long AddressU = 0;
    unsigned long AddressV = 0;
    bool SkipResolve = false; // the texture has only one frame

    TexBlock() = default;
    TexBlock(const TexBlock&) = delete;
    TexBlock& operator=(const TexBlock&) = delete;

    ~TexBlock()
    {
        delete[] Name;
    }

    // Looks the name up again. False when the library has no such texture.
    bool Resolve(ITextureLibrary2* library);
    // Takes over the current frame of an animated texture.
    void Update(ITextureLibrary2* library);
    // Gives the playback back. The frame stays until the next Update.
    void Release(ITextureLibrary2* library);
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
    bool Named;
    std::string FullName;
    char Name[128]; // a cut copy of FullName
    std::vector<StoredTextureFrame> Frames;
    std::vector<TextureEntry*> Children;
    float FrameRate; // frames per second

    TextureEntry() : RefCount(0), GPUHandle(nullptr), CRC(0), Named(false), FrameRate(0.0f)
    {
        Name[0] = '\0';
    }

    const char* GetName() const
    {
        return Named ? FullName.c_str() : nullptr;
    }

    void SetName(const char* newName)
    {
        Named = newName != nullptr;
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
    unsigned long ID = 0;
    std::string Name;
    bool Named = false;
    std::vector<unsigned long> Members;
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

// Fields of a line of dacom.ini.

inline char* SkipBlanks(char* text)
{
    while (*text == ' ' || *text == '\t')
        ++text;
    return text;
}

// Ends the field from begin before the separators in front of end.
inline void CutFieldEnd(const char* begin, char* end, const char* separators)
{
    while (end > begin && std::strchr(separators, end[-1]) != nullptr)
        --end;
    *end = '\0';
}

// Calls visit(char* line) for each line of a section of dacom.ini. visit can change the line.
template <class Visitor>
void ForEachProfileLine(const char* sectionName, Visitor visit)
{
    IProfileParser* parser = nullptr;
    if (DACOM_Acquire()->QueryInterface(IID_IProfileParser, (void**)&parser) < 0)
        return;
    if (void* const section = parser->OpenSection(sectionName, IProfileParser::OPEN_SECTION_FLAGS))
    {
        char line[0x400];
        for (int lineIndex = 0; parser->ReadLine(section, lineIndex, line, sizeof(line)) != 0; ++lineIndex)
            visit(line);
        parser->CloseSection(section);
    }
    parser->Release();
}
