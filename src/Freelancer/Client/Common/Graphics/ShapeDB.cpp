// Implementation of the texture-shape library: the texture reference, the shape record, the
// ShapeDB parser for [Texture] and [Shape] sections, and the effect-shapes warm-up.
//
// The library, its ini format and the databases it serves are described in ShapeDB.h.
//
// Retail: freelancer.exe, Client\cmn\ShapeDB.cpp.

#include "ShapeDB.h"

#include "FLFXMesh.h"

#include "Alchemy/Alchemy.h"         // IFxRuntime::BindMeshFactory
#include "Common/INIReader.h"
#include "DACOM/DACOM.h"
#include "Core/Globals.h"
#include "ReadFile/ReadFile.h"
#include "DALib/DALib.h"
#include "Render/IRenderPipeline.h"
#include "Shading/Shading.h"

#include <windows.h>

#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>


// Helpers local to this file.
namespace
{
    // The empty string passed both to INIReader::LogLink and as the "%s" context argument of
    // the loader's messages.
    char const EMPTY[] = "";

    // TexShape::SetRect constants.
    float const ZERO = 0.0f;
    float const ONE = 1.0f;
    float const HALF = 0.5f;
    float const UV_INSET = 0.01f;

    // A SetRect corner component that is taken from the rect.
    float const CORNER_FROM_RECT = -1.0f;

    // A [Shape] lower_right names its last pixel; the corner stored is one pixel further.
    float const LOWER_RIGHT_PIXEL_SPAN = 1.0f;

    // A [Texture] dim value: x, y, w, h, then the optional corners.
    unsigned const DIM_RECT_VALUE_COUNT = 4;
    unsigned const DIM_VALUE_COUNT = 8;

    // A texture group before LoadTextureGroup sets it.
    int const NO_TEXTURE_GROUP = -1;


    // The `[Data] effect_shapes =` queue of StringAlloc'd paths.
    std::vector<char const*> s_EffectShapeFiles;
} // namespace

ShapeDB g_MouseShapeDB;
ShapeDB g_HUDShapeDB;
ShapeDB g_EffectShapeDB;
ShapeDB g_StarSphereShapeDB;
ShapeDB g_UIShapeDB;

// ---------------------------------------------------------------- texture reference

// AlphaCache = ALPHA_UNPROBED, Texture = null.
TextureRef::TextureRef() : Texture(nullptr), AlphaCache(ALPHA_UNPROBED)
{
}

// The copy keeps its own reference to the shared texture record.
// Retail: 0x00426f80
TextureRef::TextureRef(TextureRef const& other)
{
    Texture = nullptr;
    Texture = other.Texture;
    if (Texture != nullptr)
        DALib::g_TextureLib->CreatePlaybackGroup(Texture, nullptr);
    AlphaCache = other.AlphaCache;
}

// Retail: 0x00426de0
TextureRef::~TextureRef()
{
    if (Texture != nullptr)
    {
        DALib::g_TextureLib->ReleaseTextureRecord(Texture);
        Texture = nullptr;
    }
}


// Retail: 0x004255c0
bool TextureRef::Load(char const* name)
{
    if (Texture != nullptr)
    {
        DALib::g_TextureLib->ReleaseTextureRecord(Texture);
        Texture = nullptr;
    }

    NameKey query;
    query.Name = name;
    query.CRC = DACOM_CRC::GetCRC32(name);
    if (DALib::g_TextureLib->FindTextureByCRC(&query, &Texture) != GR_OK)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: texture (%s) is not defined", __FILE__, __LINE__,
              name);
    }
    return Texture != nullptr;
}


// Retail: 0x00425640
void* TextureRef::GetGPUHandle(int frame) const
{
    if (Texture == nullptr)
        return nullptr;

    TextureFrame frameInfo;
    DALib::g_TextureLib->GetTextureFrame(Texture, frame, &frameInfo);
    return reinterpret_cast<void*>(frameInfo.Handle);
}


// Retail: 0x00425680
void TextureRef::SetTexture(void* value)
{
    if (this->Texture != nullptr)
    {
        DALib::g_TextureLib->ReleaseTextureRecord(this->Texture);
        this->Texture = nullptr;
    }
    this->Texture = value;
    if (value != nullptr)
        DALib::g_TextureLib->CreatePlaybackGroup(value, nullptr);
}


// Derive the inset UV rectangle and the scale and offset about its centre.
// Retail: 0x004256c0
void TexShape::SetRect(float x, float y, float w, float h, float upperLeftU, float upperLeftV,
                        float lowerRightU, float lowerRightV)
{
    // The out block starts at zero, so a failed call reads 0.
    TextureFrame frame = {};
    DALib::g_TextureLib->GetTextureFrame(Texture, 0, &frame);

    // The result is not checked.
    unsigned int texW = 0;
    unsigned int texH = 0;
    int levels = 0;
    DALib::g_Pipeline
        ->GetTextureDim(reinterpret_cast<void*>(frame.Handle), &texW, &texH, &levels);

    // The sizes are read unsigned.
    float const textureWidth = (float)texW;
    float const textureHeight = (float)texH;

    // A rect given in 0..1 is normalised, so scale it up to pixels (only when both are <= 1).
    if (x <= ONE && y <= ONE)
    {
        x = textureWidth * x;
        y = textureHeight * y;
    }

    // A zero extent means "the whole texture"; a fractional one is normalised.
    if (w == ZERO || h == ZERO)
    {
        w = textureWidth;
        h = textureHeight;
    }
    else if (w <= ONE && h <= ONE)
    {
        w = textureWidth * w;
        h = textureHeight * h;
    }

    // The UV rect, inset by 0.01 of a pixel on every edge so neighbouring shapes in an atlas
    // never bleed into each other.
    float const right = x + w;
    float const bottom = y + h;
    u0 = (x + UV_INSET) / textureWidth;
    v0 = (y + UV_INSET) / textureHeight;
    u1 = (right - UV_INSET) / textureWidth;
    v1 = (bottom - UV_INSET) / textureHeight;
    PixelW = (int)w;
    PixelH = (int)h;

    // A negative corner means "take it from the rect".
    if (upperLeftU < ZERO)
        upperLeftU = x;
    if (upperLeftV < ZERO)
        upperLeftV = y;
    if (lowerRightU < ZERO)
        lowerRightU = right;
    if (lowerRightV < ZERO)
        lowerRightV = bottom;

    // An odd pixel width puts the centre on a half-pixel. The correction applies to U only --
    // V gets no matching term.
    float const spanU = lowerRightU - upperLeftU;
    float const spanV = lowerRightV - upperLeftV;
    int oddSpan = (int)spanU & (int)0x80000001;
    if (oddSpan < 0)
        oddSpan = ((oddSpan - 1) | (int)0xfffffffe) + 1;
    float const halfPixelU = (oddSpan == 1) ? HALF : ZERO;

    // The divisors fall back to 1 so a degenerate rect cannot divide by zero.
    float const divW = (w == ZERO) ? ONE : w;
    float const divH = (h == ZERO) ? ONE : h;
    float const halfW = divW * HALF;
    float const halfH = divH * HALF;
    float const invHalfW = ONE / halfW;
    float const invHalfH = ONE / halfH;

    float const centerX = x + halfW;
    float const centerY = y + halfH;
    float const midU = upperLeftU + spanU * HALF + halfPixelU;
    float const midV = upperLeftV + spanV * HALF;

    ScaleU = invHalfW * spanU * HALF;
    ScaleV = invHalfH * spanV * HALF;
    OffsetU = (midU - centerX) * invHalfW;
    OffsetV = (midV - centerY) * invHalfH;
}

// ------------------------------------------------------------------------ ShapeDB

bool ShapeKeyLess::operator()(FixedString<24> const& a, FixedString<24> const& b) const
{
    return _stricmp(a.Data, b.Data) < 0;
}

ShapeDB::ShapeDB() : m_LastFound(nullptr)
{
}

unsigned ShapeDB::Count() const
{
    return (unsigned)m_Shapes.size();
}


// Retail: 0x00426e20
TexShape* ShapeDB::FindOrCreate(FixedString<24> const& key)
{
    // The new value is TexShape(): AlphaCache ALPHA_UNPROBED, the rest zero.
    ShapeMap::value_type entry(key, TexShape());
    std::pair<ShapeMap::iterator, bool> const result = m_Shapes.insert(entry);
    return &result.first->second;
}

TexShape* ShapeDB::Find(char const* name)
{
    FixedString<24> key;
    key = name;

    ShapeMap::value_type* hit = nullptr;
    if (m_LastFound != nullptr && _stricmp(m_LastFound->first.Data, key.Data) == 0)
    {
        hit = m_LastFound;
    }
    else
    {
        ShapeMap::iterator const it = m_Shapes.find(key);
        hit = (it == m_Shapes.end()) ? nullptr : &*it;
        m_LastFound = hit;
    }

    if (hit == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: ShapeDB: unable to find shape '%s'",
              __FILE__, __LINE__, name);
        return nullptr;
    }
    return &hit->second;
}


// Retail: 0x00425a20
void ShapeDB::Clear()
{
    for (ShapeMap::iterator it = m_Shapes.begin(); it != m_Shapes.end(); ++it)
    {
        if (it->second.Texture != nullptr)
        {
            DALib::g_TextureLib->ReleaseTextureRecord(it->second.Texture);
            it->second.Texture = nullptr;
        }
    }
    m_Shapes.clear();
    m_LastFound = nullptr;
}


// The locals of ShapeDB::Load that live across its header loop: what one section of a shapes INI
// leaves for the sections after it.
struct ShapeDB::LoadState
{
    ITextureLibrary2* Library;      // DALib::g_TextureLib, read once by Load
    std::vector<int>* LoadedGroups; // Load's static list of the texture groups this call loaded
    FixedString<MAX_PATH> CurrentFile;   // the archive of the last `file` value
    void* CurrentTexture;           // the texture of the last `name` / `texture_name` (or null)
    // Set by `file`, `shape_name` and [Shape]; cleared by `name`/`texture_name`, which
    // complain when it is already clear.
    bool ExpectTexture;
};

// Load at full resolution and release the temporary groups once shapes hold references.
// Retail: 0x00425b30
int ShapeDB::Load(char const* path, IFileSystem* baseDir)
{
    // A function-local static vector of the texture groups this call loaded.
    static std::vector<int> loadedGroups;

    INIReader reader;
    ITextureLibrary2* const library = DALib::g_TextureLib;

    // TEXTURE_SLOT_LOD_SIZE_LIMIT is saved, cleared for the load and restored at the end.
    unsigned long savedSizeLimit = 0;
    library->GetGenericSlot(TEXTURE_SLOT_LOD_SIZE_LIMIT, &savedSizeLimit);
    library->SetGenericSlot(TEXTURE_SLOT_LOD_SIZE_LIMIT, 0);

    char fullPath[MAX_PATH];
    if (baseDir != nullptr)
    {
        char baseDirPath[MAX_PATH];
        baseDir->GetFileSysPath(baseDirPath, MAX_PATH);
        _makepath(fullPath, nullptr, baseDirPath, path, nullptr);
    }
    else
    {
        strcpy(fullPath, path);
    }

    if (!reader.Open(fullPath, false))
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: unable to load ShapeDB file '%s'", __FILE__, __LINE__, path);
    }
    else
    {
        LoadState state;
        state.Library = library;
        state.LoadedGroups = &loadedGroups;
        state.CurrentFile.Length = 0;
        state.CurrentFile.Data[0] = '\0';
        state.CurrentTexture = nullptr;
        state.ExpectTexture = true;

        while (reader.ReadHeader())
        {
            if (reader.IsHeader("Texture"))
                ReadTextureSection(reader, state);
            else if (reader.IsHeader("Shape"))
                ReadShapeSection(reader, state);
        }
    }

    // The result is the map size.
    for (std::vector<int>::iterator it = loadedGroups.begin(); it != loadedGroups.end(); ++it)
        library->GarbageCollect(*it);
    loadedGroups.clear();
    library->SetGenericSlot(TEXTURE_SLOT_LOD_SIZE_LIMIT, savedSizeLimit);
    return (int)Count();
}

// A dim value consumes the current shape. The texture can carry over to another section.
void ShapeDB::ReadTextureSection(INIReader& reader, LoadState& state)
{
    TexShape* currentShape = nullptr;
    while (reader.ReadValue())
    {
        if (reader.IsValue("file"))
        {
            state.CurrentTexture = nullptr;
            state.ExpectTexture = true;
            currentShape = nullptr;

            FixedString<MAX_PATH> value;
            value.Length = 0;
            value.Data[0] = '\0';
            value = reader.GetValueString(0);
            if (value.Length == 0 || _stricmp(state.CurrentFile.Data, value.Data) == 0)
                continue;

            state.CurrentFile.Length =
                CopyBoundedString(state.CurrentFile.Data, MAX_PATH, value.Data);

            // A "FileSystem" for the archive, created under DALib::g_DataFileSystem.
            IFileSystem* archive = nullptr;
            FileSystemDesc desc;
            desc.Init(state.CurrentFile.Data, "FileSystem");
            if (DALib::g_DataFileSystem->CreateInstance(&desc,
                                            reinterpret_cast<void**>(&archive)) == GR_OK)
            {
                // The group is queued whatever the result.
                int group = NO_TEXTURE_GROUP;
                state.Library->LoadTextureGroup(archive, &group);
                state.LoadedGroups->push_back(group);
            }
            else
            {
                reader.LogLink(EMPTY);
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s\nfile not found (%s)",
                      __FILE__, __LINE__, EMPTY, state.CurrentFile.Data);
            }
            if (archive != nullptr)
            {
                archive->Release();
                archive = nullptr;
            }
        }
        else if (reader.IsValue("name") || reader.IsValue("texture_name"))
        {
            if (!state.ExpectTexture)
            {
                reader.LogLink(EMPTY);
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: %s\nshape definition never followed texture",
                      __FILE__, __LINE__, EMPTY);
            }
            currentShape = nullptr;
            state.ExpectTexture = false;

            FixedString<260> name;
            name.Length = 0;
            name.Data[0] = '\0';
            char const* const value = reader.GetValueString(0);
            if (value != nullptr)
                name.Length = CopyBoundedString(name.Data, sizeof(name.Data), value);

            void* texture = nullptr;
            NameKey query;
            query.Name = name.Data;
            query.CRC = DACOM_CRC::GetCRC32(name.Data);
            if (state.Library->FindTextureByCRC(&query, &texture) != GR_OK)
            {
                reader.LogLink(EMPTY);
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: '%s'\n\nmissing texture (%s)",
                      __FILE__, __LINE__, EMPTY, name.Data);
            }
            else
            {
                // The lookup's reference is dropped at once; shapes take their own.
                state.Library->ReleaseTextureRecord(texture);
            }
            state.CurrentTexture = texture;
        }
        else if (reader.IsValue("shape_name"))
        {
            state.ExpectTexture = true;
            if (state.CurrentTexture == nullptr)
            {
                reader.LogLink(EMPTY);
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: %s\n'shape_name' field must be preceeded by "
                      "valid 'texture_name' field",
                      __FILE__, __LINE__, EMPTY);
            }

            FixedString<260> shapeName;
            shapeName.Length = 0;
            shapeName.Data[0] = '\0';
            char const* const value = reader.GetValueString(0);
            if (value != nullptr)
                shapeName.Length = CopyBoundedString(shapeName.Data, sizeof(shapeName.Data), value);

            FixedString<24> key;
            key = shapeName.Data;
            TexShape* const shape = FindOrCreate(key);
            if (shape->Texture != nullptr)
            {
                currentShape = nullptr;
                reader.LogLink(EMPTY);
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s\nshape name (%s) already found",
                      __FILE__, __LINE__, EMPTY, shapeName.Data);
            }
            else
            {
                shape->SetTexture(state.CurrentTexture);
                if (shape->Texture != nullptr)
                    shape->SetRect(0.f, 0.f, 0.f, 0.f, CORNER_FROM_RECT, CORNER_FROM_RECT,
                                   CORNER_FROM_RECT, CORNER_FROM_RECT);
                currentShape = shape;
            }
        }
        else if (reader.IsValue("tex_shape"))
        {
            currentShape = nullptr;
            state.CurrentTexture = nullptr;
            if (!state.ExpectTexture)
            {
                reader.LogLink(EMPTY);
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: %s\nshape definition never followed texture",
                      __FILE__, __LINE__, EMPTY);
            }

            char const* const value = reader.GetValueString(0);
            void* texture = nullptr;
            NameKey query;
            query.Name = value;
            query.CRC = DACOM_CRC::GetCRC32(value);
            if (state.Library->FindTextureByCRC(&query, &texture) != GR_OK)
            {
                reader.LogLink(EMPTY);
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: '%s'\n\nmissing texture (%s)",
                      __FILE__, __LINE__, EMPTY, value);
            }
            else
            {
                state.Library->ReleaseTextureRecord(texture);
            }
            if (texture == nullptr)
                continue;

            FixedString<24> key;
            key = value;
            TexShape* const shape = FindOrCreate(key);
            if (shape->Texture == nullptr)
            {
                shape->SetTexture(texture);
                if (shape->Texture != nullptr)
                    shape->SetRect(0.f, 0.f, 0.f, 0.f, CORNER_FROM_RECT, CORNER_FROM_RECT,
                                   CORNER_FROM_RECT, CORNER_FROM_RECT);
            }
            else
            {
                reader.LogLink(EMPTY);
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s\nshape name (%s) already found",
                      __FILE__, __LINE__, EMPTY, value);
            }
        }
        else if (reader.IsValue("dim"))
        {
            if (state.CurrentTexture == nullptr)
            {
                reader.LogLink(EMPTY);
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: %s\n'dim' field must be preceeded by "
                      "'texture_name' field",
                      __FILE__, __LINE__, EMPTY);
            }
            else if (currentShape == nullptr)
            {
                reader.LogLink(EMPTY);
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: %s\n'dim' field must be preceeded by "
                      "'shape_name' field",
                      __FILE__, __LINE__, EMPTY);
            }
            else
            {
                // The last four read 0.0 when empty.
                float values[DIM_VALUE_COUNT];
                for (unsigned index = 0; index < DIM_RECT_VALUE_COUNT; ++index)
                    values[index] = reader.GetValueFloat(index);
                for (unsigned index = DIM_RECT_VALUE_COUNT; index < DIM_VALUE_COUNT; ++index)
                {
                    values[index] =
                        reader.IsValueEmpty(index) ? 0.f : reader.GetValueFloat(index);
                }
                currentShape->SetRect(values[0], values[1], values[2], values[3],
                                      values[4], values[5], values[6], values[7]);
                currentShape = nullptr;
            }
        }
        else
        {
            // The message says [Shape] even inside [Texture].
            char message[0x200];
            sprintf(message, "unknown [Shape] parameter %s", reader.GetNamePtr());
            reader.LogLink(message);
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__, message);
        }
    }
}

// Part of ShapeDB::Load: one [Shape] section, its values gathered, then the shape made from
// the current texture.
void ShapeDB::ReadShapeSection(INIReader& reader, LoadState& state)
{
    state.ExpectTexture = true;
    FixedString<260> shapeName;
    shapeName.Length = 0;
    shapeName.Data[0] = '\0';
    float x = 0.f;
    float y = 0.f;
    float w = 0.f;
    float h = 0.f;
    float upperLeftU = CORNER_FROM_RECT;
    float upperLeftV = CORNER_FROM_RECT;
    float lowerRightU = CORNER_FROM_RECT;
    float lowerRightV = CORNER_FROM_RECT;

    while (reader.ReadValue())
    {
        if (reader.IsValue("name") || reader.IsValue("shape_name"))
        {
            char const* const value = reader.GetValueString(0);
            if (value == nullptr)
            {
                shapeName.Length = 0;
                shapeName.Data[0] = '\0';
            }
            else
            {
                shapeName.Length = CopyBoundedString(shapeName.Data, sizeof(shapeName.Data), value);
            }
        }
        else if (reader.IsValue("x"))
        {
            x = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("y"))
        {
            y = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("w"))
        {
            w = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("h"))
        {
            h = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("upper_left"))
        {
            upperLeftU = reader.GetValueFloat(0);
            upperLeftV = reader.GetValueFloat(1);
        }
        else if (reader.IsValue("lower_right"))
        {
            // The last pixel given, the edge after it stored.
            lowerRightU = reader.GetValueFloat(0) + LOWER_RIGHT_PIXEL_SPAN;
            lowerRightV = reader.GetValueFloat(1) + LOWER_RIGHT_PIXEL_SPAN;
        }
        else if (reader.IsValue("dim"))
        {
            x = reader.GetValueFloat(0);
            y = reader.GetValueFloat(1);
            w = reader.GetValueFloat(2);
            h = reader.GetValueFloat(3);
            upperLeftU = reader.GetValueFloat(4);
            upperLeftV = reader.GetValueFloat(5);
            lowerRightU = reader.GetValueFloat(6);
            lowerRightV = reader.GetValueFloat(7);
        }
        else
        {
            reader.LogLink(EMPTY);
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s\nunknown shape parameter",
                  __FILE__, __LINE__, EMPTY);
        }
    }

    if (shapeName.Data[0] == '\0')
    {
        reader.LogLink(EMPTY);
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s\nno shape name was specified",
              __FILE__, __LINE__, EMPTY);
    }
    else if (state.CurrentTexture == nullptr)
    {
        reader.LogLink(EMPTY);
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__, "bad texture id");
    }
    else
    {
        FixedString<24> key;
        key = shapeName.Data;
        TexShape* const shape = FindOrCreate(key);
        if (shape->Texture != nullptr)
        {
            reader.LogLink(EMPTY);
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s\nshape name (%s) already found",
                  __FILE__, __LINE__, EMPTY, shapeName.Data);
        }
        else
        {
            // A full-texture rect first, then the section's own rect.
            shape->Texture = state.CurrentTexture;
            state.Library->CreatePlaybackGroup(state.CurrentTexture, nullptr);
            if (shape->Texture != nullptr)
                shape->SetRect(0.f, 0.f, 0.f, 0.f, CORNER_FROM_RECT, CORNER_FROM_RECT,
                               CORNER_FROM_RECT, CORNER_FROM_RECT);
            shape->SetRect(x, y, w, h, upperLeftU, upperLeftV, lowerRightU,
                           lowerRightV);
        }
    }
}

// ---------------------------------------------------------------- in-place storage

static_assert(sizeof(ShapeDB) <= SHAPE_DB_STORAGE_BYTES,
              "FShapeDB must fit the 0x18 bytes retail's owners reserve for it");

ShapeDB* ShapeDBConstructAt(void* storage)
{
    return new (storage) ShapeDB();
}

void ShapeDBDestructAt(void* storage)
{
    static_cast<ShapeDB*>(storage)->~ShapeDB();
}

ShapeDB* ShapeDBAt(void* storage)
{
    return static_cast<ShapeDB*>(storage);
}


// Retail: 0x004f7230
void AddEffectShapesFile(char const* path)
{
    s_EffectShapeFiles.push_back(StringAlloc(path, true));
}


// Retail: 0x004f73b0
void ClearEffectShapesFiles()
{
    // The queued StringAlloc'd paths are not freed, and the capacity stays.
    s_EffectShapeFiles.clear();
}


// Load the queued shapes before binding the mesh factory. The queue stays intact.
// Retail: 0x004f70d0
int WarmUpEffectShapes()
{
    int result = 0;
    for (std::vector<char const*>::iterator it = s_EffectShapeFiles.begin();
         it != s_EffectShapeFiles.end(); ++it)
    {
        result = g_EffectShapeDB.Load(*it, nullptr);
    }

    // The factory pointer is bound even when its allocation failed (null).
    if (DALib::g_FxRuntime != nullptr && g_FLFXMeshFactory == nullptr &&
        FLFXMeshFactoryCreate(&g_FLFXMeshFactory))
    {
        DALib::g_FxRuntime->BindMeshFactory(g_FLFXMeshFactory);
    }
    return result;
}
