// The 2D icons of the HUD and the NeuroNet: interface\ButtonMontage.ini names square tiles on the
// textures of ButtonTextures.ini.
//
// Retail: freelancer.exe, ButtonMontage.

#pragma once

#include "Common/ColorRGBA8.h"
#include "Common/Graphics/ShapeDB.h"

#include <string>
#include <vector>

class Vector;

struct ButtonMontageTile
{
    std::string Name;   // the ini key
    float u;            // upper left corner on the texture
    float v;
    float Step;         // size in texture coordinates
    TexShape* Shape;   // can be null
    float Scale;        // optional second value of the key, the size of the icon; 0 = that of the mesh
};

extern unsigned long g_ButtonsMaterialKey;
extern ShapeDB g_ButtonShapeDB;
extern std::vector<ButtonMontageTile> g_ButtonMontageTiles;
extern bool g_ButtonMontageLoaded;

// Loads both files on the first call. The keys of a [Montage] section are "size", "texture",
// "num_pages" (not used) and one per tile.
void LoadButtonMontage();

// Loads the tiles on first use. The name is compared without case. Null when not found.
ButtonMontageTile* FindButtonMontageTile(std::string name);

// At the end of the client. The tiles are not loaded again afterwards.
void ClearButtonMontage();

// How the icon is mirrored.
enum MontageMirror
{
    MONTAGE_MIRROR_NONE = 0,
    MONTAGE_MIRROR_HORIZONTAL = 1,
    MONTAGE_MIRROR_VERTICAL = 2,
    MONTAGE_MIRROR_BOTH = 3,
};

// Queues one icon, turned by angle; NNMontageFlushButtons draws it. Returns false without a tile or
// its texture.
bool NNMontageDrawTileAt(const ButtonMontageTile* tile, const Vector* position,
                         const ColorRGBA8& colour, float size, MontageMirror mode, float angle);

void ButtonMontageEnsure();

// Draws the queued icons.
void NNMontageFlushButtons();
