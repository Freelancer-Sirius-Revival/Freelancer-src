// The texture shapes and the parser of their ini files.
//
// Retail: freelancer.exe, Client\cmn\ShapeDB.cpp.

#include "ShapeDB.h"

#include "FLFXMesh.h"

#include "Alchemy/Alchemy.h"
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


namespace
{
    char const EMPTY[] = "";

    float const ZERO = 0.0f;
    float const ONE = 1.0f;
    float const UV_INSET = 0.01f;

    int const NO_TEXTURE_GROUP = -1;


    std::vector<char const*> s_EffectShapeFiles;

    // Null and a warning when the texture is missing. Returns no reference of its own.
    void* FindLibraryTexture(ITextureLibrary2* library, char const* name)
    {
        void* texture = nullptr;
        NameKey query;
        query.Name = name;
        query.CRC = DACOM_CRC::GetCRC32(name);
        if (library->FindTextureByCRC(&query, &texture) != GR_OK)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: '%s'\n\nmissing texture (%s)",
                  __FILE__, __LINE__, EMPTY, name);
        }
        else
        {
            library->ReleaseTextureRecord(texture);
        }
        return texture;
    }
} // namespace

ShapeDB g_MouseShapeDB;
ShapeDB g_HUDShapeDB;
ShapeDB g_EffectShapeDB;
ShapeDB g_StarSphereShapeDB;
ShapeDB g_UIShapeDB;

TextureRef::TextureRef() : Texture(nullptr), AlphaCache(ALPHA_UNPROBED)
{
}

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
RpTextureHandle* TextureRef::GetGPUHandle(int frame) const
{
    if (Texture == nullptr)
        return nullptr;

    TextureFrame frameInfo;
    DALib::g_TextureLib->GetTextureFrame(Texture, frame, &frameInfo);
    return frameInfo.Handle;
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


// Retail: 0x004256c0
void TexShape::SetRect(float x, float y, float w, float h)
{
    TextureFrame frame = {};
    DALib::g_TextureLib->GetTextureFrame(Texture, 0, &frame);

    unsigned int texW = 0;
    unsigned int texH = 0;
    int levels = 0;
    DALib::g_Pipeline
        ->GetTextureDim(frame.Handle, &texW, &texH, &levels);

    float const textureWidth = (float)texW;
    float const textureHeight = (float)texH;

    // A rectangle in 0..1 is a share of the texture size.
    if (x <= ONE && y <= ONE)
    {
        x = textureWidth * x;
        y = textureHeight * y;
    }

    // A size of 0 is the whole texture.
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

    // Inset by 0.01 pixels on each edge, so that a neighbouring shape in the same texture does not
    // show.
    float const right = x + w;
    float const bottom = y + h;
    u0 = (x + UV_INSET) / textureWidth;
    v0 = (y + UV_INSET) / textureHeight;
    u1 = (right - UV_INSET) / textureWidth;
    v1 = (bottom - UV_INSET) / textureHeight;
    PixelW = (int)w;
    PixelH = (int)h;
}

void TexShape::SetFullRect()
{
    if (Texture != nullptr)
        SetRect(0.f, 0.f, 0.f, 0.f);
}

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
    for (auto& [name, shape] : m_Shapes)
    {
        if (shape.Texture != nullptr)
        {
            DALib::g_TextureLib->ReleaseTextureRecord(shape.Texture);
            shape.Texture = nullptr;
        }
    }
    m_Shapes.clear();
    m_LastFound = nullptr;
}


// The state that one section of a shapes ini file leaves for the next ones.
struct ShapeDB::LoadState
{
    ITextureLibrary2* Library;
    std::vector<int>* LoadedGroups; // texture groups loaded by this call
    FixedString<MAX_PATH> CurrentFile;   // of the last `file` value
    void* CurrentTexture;           // of the last `name` or `texture_name`, or null
    // False after a texture name until a shape uses the texture. A second name in between is an
    // error.
    bool ExpectTexture;

    // Does nothing when fileName is the current file.
    void LoadTextureFile(char const* fileName);
};

void ShapeDB::LoadState::LoadTextureFile(char const* fileName)
{
    FixedString<MAX_PATH> value;
    value.Length = 0;
    value.Data[0] = '\0';
    value = fileName;
    if (value.Length == 0 || _stricmp(CurrentFile.Data, value.Data) == 0)
        return;

    CurrentFile.Length =
        CopyBoundedString(CurrentFile.Data, MAX_PATH, value.Data);

    IFileSystem* archive = nullptr;
    FileSystemDesc desc;
    desc.Init(CurrentFile.Data, "FileSystem");
    if (DALib::g_DataFileSystem->CreateInstance(&desc,
                                    reinterpret_cast<void**>(&archive)) == GR_OK)
    {
        int group = NO_TEXTURE_GROUP;
        Library->LoadTextureGroup(archive, &group);
        LoadedGroups->push_back(group);
    }
    else
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s\nfile not found (%s)",
              __FILE__, __LINE__, EMPTY, CurrentFile.Data);
    }
    if (archive != nullptr)
        archive->Release();
}

// The textures are loaded at full size. The groups are released at the end; the shapes keep the
// textures they use.
// Retail: 0x00425b30
int ShapeDB::Load(char const* path, IFileSystem* baseDir)
{
    static std::vector<int> loadedGroups;

    INIReader reader;
    ITextureLibrary2* const library = DALib::g_TextureLib;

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

    for (int const group : loadedGroups)
        library->GarbageCollect(group);
    loadedGroups.clear();
    library->SetGenericSlot(TEXTURE_SLOT_LOD_SIZE_LIMIT, savedSizeLimit);
    return (int)Count();
}

// A dim value ends the current shape. The texture stays for the next section.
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

            state.LoadTextureFile(reader.GetValueString(0));
        }
        else if (reader.IsValue("name") || reader.IsValue("texture_name"))
        {
            if (!state.ExpectTexture)
            {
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

            state.CurrentTexture = FindLibraryTexture(state.Library, name.Data);
        }
        else if (reader.IsValue("shape_name"))
        {
            state.ExpectTexture = true;
            if (state.CurrentTexture == nullptr)
            {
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
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s\nshape name (%s) already found",
                      __FILE__, __LINE__, EMPTY, shapeName.Data);
            }
            else
            {
                shape->SetTexture(state.CurrentTexture);
                shape->SetFullRect();
                currentShape = shape;
            }
        }
        else if (reader.IsValue("tex_shape"))
        {
            currentShape = nullptr;
            state.CurrentTexture = nullptr;
            if (!state.ExpectTexture)
            {
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: %s\nshape definition never followed texture",
                      __FILE__, __LINE__, EMPTY);
            }

            char const* const value = reader.GetValueString(0);
            void* const texture = FindLibraryTexture(state.Library, value);
            if (texture == nullptr)
                continue;

            FixedString<24> key;
            key = value;
            TexShape* const shape = FindOrCreate(key);
            if (shape->Texture == nullptr)
            {
                shape->SetTexture(texture);
                shape->SetFullRect();
            }
            else
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s\nshape name (%s) already found",
                      __FILE__, __LINE__, EMPTY, value);
            }
        }
        else if (reader.IsValue("dim"))
        {
            if (state.CurrentTexture == nullptr)
            {
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: %s\n'dim' field must be preceeded by "
                      "'texture_name' field",
                      __FILE__, __LINE__, EMPTY);
            }
            else if (currentShape == nullptr)
            {
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: %s\n'dim' field must be preceeded by "
                      "'shape_name' field",
                      __FILE__, __LINE__, EMPTY);
            }
            else
            {
                currentShape->SetRect(reader.GetValueFloat(0), reader.GetValueFloat(1),
                                      reader.GetValueFloat(2), reader.GetValueFloat(3));
                currentShape = nullptr;
            }
        }
        else
        {
            char message[0x200];
            sprintf(message, "unknown [Shape] parameter %s", reader.GetNamePtr());
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__, message);
        }
    }
}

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
        else if (reader.IsValue("upper_left") || reader.IsValue("lower_right"))
        {
            // Known values without effect.
        }
        else if (reader.IsValue("dim"))
        {
            x = reader.GetValueFloat(0);
            y = reader.GetValueFloat(1);
            w = reader.GetValueFloat(2);
            h = reader.GetValueFloat(3);
        }
        else
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s\nunknown shape parameter",
                  __FILE__, __LINE__, EMPTY);
        }
    }

    if (shapeName.Data[0] == '\0')
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s\nno shape name was specified",
              __FILE__, __LINE__, EMPTY);
    }
    else if (state.CurrentTexture == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__, "bad texture id");
    }
    else
    {
        FixedString<24> key;
        key = shapeName.Data;
        TexShape* const shape = FindOrCreate(key);
        if (shape->Texture != nullptr)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s\nshape name (%s) already found",
                  __FILE__, __LINE__, EMPTY, shapeName.Data);
        }
        else
        {
            // Without any size value the shape is the whole texture.
            shape->Texture = state.CurrentTexture;
            state.Library->CreatePlaybackGroup(state.CurrentTexture, nullptr);
            shape->SetFullRect();
            shape->SetRect(x, y, w, h);
        }
    }
}

// Retail: 0x004f7230
void AddEffectShapesFile(char const* path)
{
    s_EffectShapeFiles.push_back(StringAlloc(path, true));
}


// Retail: 0x004f73b0
void ClearEffectShapesFiles()
{
    s_EffectShapeFiles.clear();
}


// Retail: 0x004f70d0
int WarmUpEffectShapes()
{
    int result = 0;
    for (char const* const file : s_EffectShapeFiles)
    {
        result = g_EffectShapeDB.Load(file, nullptr);
    }

    if (DALib::g_FxRuntime != nullptr && g_FLFXMeshFactory == nullptr &&
        FLFXMeshFactoryCreate(&g_FLFXMeshFactory))
    {
        DALib::g_FxRuntime->BindMeshFactory(g_FLFXMeshFactory);
    }
    return result;
}
