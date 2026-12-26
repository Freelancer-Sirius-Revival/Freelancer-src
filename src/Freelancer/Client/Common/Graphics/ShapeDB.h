// Texture shapes: named rectangles of a texture, read from ini files, that the interface and the
// effects draw.
//
// Retail: freelancer.exe, Client\cmn\ShapeDB.cpp and Client\cmn\ShapeDB.h.

#pragma once

// There is one ShapeDB for each use, filled by ShapeDB::Load:
//
//   g_MouseShapeDB         mouse.ini
//   g_HUDShapeDB           [HUD] shapes =
//   g_EffectShapeDB        every [Data] effect_shapes =
//   g_StarSphereShapeDB    solar\StarArch.ini
//   g_UIShapeDB            Interface\UI\UITextures.ini
//   held by their users    [TexturePanels] of a system, Interface\ButtonTextures.ini, nebulae,
//                          asteroid fields, the navigation map
//
// The sections of the ini file:
//
//   [Texture]                       [Shape]
//   file        = fx\efx.txm        name       = <shape>
//   name        = <texture>         shape_name = <shape>
//   texture_name= <texture>         x / y / w / h = <float>
//   shape_name  = <shape>           dim        = x,y,w,h
//   tex_shape   = <texture+shape>
//   dim         = x,y,w,h
//
// The values upper_left and lower_right, and values of dim after the fourth, have no effect.

#include "Common/FixedString.h"

#include <map>
#include <stddef.h>

class INIReader;
struct IFileSystem;
struct RpTextureHandle;

// A counted reference to a texture record of ITextureLibrary2.
struct TextureRef
{
    // AlphaCache before the texture was tested for alpha.
    static const int ALPHA_UNPROBED = -1;

    void* Texture;
    int AlphaCache;   // ALPHA_UNPROBED, 0 or 1 (has alpha)

    TextureRef();
    TextureRef(const TextureRef& other);
    ~TextureRef();
    TextureRef& operator=(const TextureRef& other) = delete;

    // Releases the current texture and finds name. Logs an error and returns false when it does not
    // exist.
    bool Load(const char* name);

    // Takes a reference to texture and releases the current one.
    void SetTexture(void* texture);

    // The texture of one animation frame; null without a texture.
    RpTextureHandle* GetGPUHandle(int frame = 0) const;
};

// A rectangle of a texture.
struct TexShape : TextureRef
{
    float u0;
    float v0;
    float u1;
    float v1;
    int PixelW;
    int PixelH;

    // In pixels, or in 0..1 when both values of a pair are at most 1. A width or height of 0
    // selects the whole texture size.
    void SetRect(float x, float y, float w, float h);
    void SetFullRect();
};

// Ignores case.
struct ShapeKeyLess
{
    bool operator()(const FixedString<24>& a, const FixedString<24>& b) const;
};

class ShapeDB
{
public:
    typedef std::map<FixedString<24>, TexShape, ShapeKeyLess> ShapeMap;

    ShapeDB();
    ShapeDB(const ShapeDB& other) = delete;
    ShapeDB& operator=(const ShapeDB& other) = delete;

    // Reads a shapes ini file, relative to baseDir when it is given. Returns the number of shapes
    // in the database.
    int Load(const char* path, IFileSystem* baseDir);

    void Clear();

    // A new shape has no texture.
    TexShape* FindOrCreate(const FixedString<24>& key);

    // Returns null and logs a warning for an unknown name.
    TexShape* Find(const char* name);

    unsigned Count() const;

private:
    struct LoadState;

    void ReadTextureSection(INIReader& reader, LoadState& state);
    void ReadShapeSection(INIReader& reader, LoadState& state);

    ShapeMap m_Shapes;
    // The last shape that Find returned, or null.
    ShapeMap::value_type* m_LastFound;
};

extern ShapeDB g_MouseShapeDB;
extern ShapeDB g_HUDShapeDB;
extern ShapeDB g_EffectShapeDB;
extern ShapeDB g_StarSphereShapeDB;
extern ShapeDB g_UIShapeDB;

// Remembers a [Data] effect_shapes = file for WarmUpEffectShapes.
void AddEffectShapesFile(const char* path);
void ClearEffectShapesFiles();
// Loads the remembered files into g_EffectShapeDB and creates the mesh factory of the effect
// runtime. Returns the result of the last ShapeDB::Load.
int WarmUpEffectShapes();
