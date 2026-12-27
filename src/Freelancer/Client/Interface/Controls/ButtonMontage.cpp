// Loading and drawing of the button icons.
//
// Retail: freelancer.exe, ButtonMontage.

#include "ButtonMontage.h"

#include "Common/Graphics/ScreenQuadState.h"

#include "DALib/DALib.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/DecompExtended.h"
#include "DACOM/DACOM.h"
#include "Render/IRenderPipeline.h"
#include "Shading/Shading.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Interface/Win3D.h"

#include <cstring>

namespace
{
    // Side of a montage texture in pixels; "size" is the side of a tile.
    constexpr int MONTAGE_TEXTURE_PIXELS = 0x100;
    // For sections without a positive "size".
    constexpr int DEFAULT_TILES_PER_ROW = 4;
    // Values of "texture". Sections with other values choose their texture by "size".
    constexpr int MONTAGE_TEXTURE_TARGETING_ELEMENT = 2;
    constexpr int MONTAGE_TEXTURE_TALK_ELEMENT = 3;
    constexpr float TALK_ELEMENT_TILE_STEP = 0.5f;
    // A tile that starts beyond this begins the next row, or the first row again.
    constexpr float MONTAGE_ROW_END = 0.99f;

    // Of the list with the queued icons.
    unsigned long const BUTTONS_MATERIAL_KEY = DACOM_CRC::GetCRC32("buttons");

    // Stays true after ClearButtonMontage.
    bool s_ButtonMontageLoaded = false;
    std::vector<ButtonMontageTile> s_ButtonMontageTiles;
    ShapeDB s_ButtonShapeDB;
    TexShape* s_ButtonShapeMontage32 = nullptr;
    TexShape* s_ButtonShapeMontage64 = nullptr;
    TexShape* s_ButtonShapeTargetingElement = nullptr;
    TexShape* s_ButtonShapeTalkElement = nullptr;

    // Taken off each side of a tile when it is drawn.
    float s_IconTextureInset = 0.00390625f;

    const DecompExtended::Key MONTAGE_KEYS[] = {
        DecompExtended::Float("Interface", "icon_texture_inset", &s_IconTextureInset,
                            0.00390625f, DecompExtended::SIDE_CLIENT, "texture coordinates",
                            "Amount cut from each side of a button icon's texture tile before "
                            "it is drawn; at half the tile's size or more the icon turns "
                            "mirrored.")
            .AtLeast(0.0),
    };

    DecompExtended::Registration s_MontageKeysRegistration(MONTAGE_KEYS);
} // namespace

// A failed load is not repeated.
// Retail: 0x00559db0
void LoadButtonMontage()
{
    if (s_ButtonMontageLoaded)
        return;
    s_ButtonMontageLoaded = true;

    s_ButtonShapeDB.Load("Interface\\ButtonTextures.ini", DALib::g_DataFileSystem);

    s_ButtonShapeMontage32 = s_ButtonShapeDB.Find("Montage32");
    s_ButtonShapeMontage64 = s_ButtonShapeDB.Find("Montage64");
    s_ButtonShapeTargetingElement =
        s_ButtonShapeDB.Find("HUD_targetingelement");
    s_ButtonShapeTalkElement = s_ButtonShapeDB.Find("HUD_talkelement");

    char path[0x100];
    GetFileSysPath(path, "interface\\ButtonMontage.ini", DALib::g_DataFileSystem);
    INIReader reader;
    if (!reader.Open(path, false) || !reader.ReadHeader())
        return;
    reader.WarnUnknownNames();

    do
    {
        float step = 0.0f;
        float u = 0.0f;
        float v = 0.0f;
        int textureIndex = 0;
        int size = 0;
        if (!reader.IsHeader("Montage") || !reader.ReadValue())
            continue;

        do
        {
            if (reader.IsValue("size"))
            {
                size = reader.GetValueInt(0);
                int tilesPerRow = DEFAULT_TILES_PER_ROW;
                if (size > 0)
                    tilesPerRow = MONTAGE_TEXTURE_PIXELS / size;
                step = 1.0f / tilesPerRow;
                u = 0.0f;
                v = 0.0f;
            }
            else if (reader.IsValue("texture"))
            {
                textureIndex = reader.GetValueInt(0);
            }
            else if (reader.IsValue("num_pages"))
            {
                reader.GetValueInt(0);
            }
            else
            {
                // The key is the name of a tile.
                reader.AcceptName();

                TexShape* shape = nullptr;
                if (textureIndex == MONTAGE_TEXTURE_TARGETING_ELEMENT)
                {
                    shape = s_ButtonShapeTargetingElement;
                }
                else if (textureIndex == MONTAGE_TEXTURE_TALK_ELEMENT)
                {
                    shape = s_ButtonShapeTalkElement;
                    step = TALK_ELEMENT_TILE_STEP;
                }
                else if (size == 32)
                {
                    shape = s_ButtonShapeMontage32;
                }
                else if (size == 64)
                {
                    shape = s_ButtonShapeMontage64;
                }

                float scale = 0.0f;
                if (!reader.IsValueEmpty(1))
                    scale = reader.GetValueFloat(1);

                ButtonMontageTile tile;
                tile.Name = reader.GetNamePtr();
                tile.u = u;
                tile.v = v;
                tile.Step = step;
                tile.Shape = shape;
                tile.Scale = scale;
                s_ButtonMontageTiles.push_back(tile);

                u += step;
                if (u > MONTAGE_ROW_END)
                {
                    u = 0.0f;
                    v += step;
                    if (v > MONTAGE_ROW_END)
                        v = 0.0f;
                }
            }
        } while (reader.ReadValue());
    } while (reader.ReadHeader());
}

// Retail: 0x0055a360
ButtonMontageTile* FindButtonMontageTile(std::string name)
{
    if (!s_ButtonMontageLoaded)
        LoadButtonMontage();

    int const count = (int)s_ButtonMontageTiles.size();
    for (int index = 0; index < count; ++index)
    {
        if (_stricmp(s_ButtonMontageTiles[index].Name.c_str(), name.c_str()) == 0)
            return &s_ButtonMontageTiles[index];
    }
    return nullptr;
}

// Retail: 0x00559d20
void ClearButtonMontage()
{
    s_ButtonMontageTiles.clear();
    s_ButtonShapeDB.Clear();
}

// Retail: 0x00559900
bool NNMontageDrawTileAt(ButtonMontageTile const* tile, Vector const* position,
                         ColorRGBA8 const& colour, float size, MontageMirror mode, float angle)
{
    if (tile == nullptr)
        return false;
    if (tile->Shape == nullptr)
        return false;

    TextureFrame frame;
    DALib::g_TextureLib->GetTextureFrame(tile->Shape->Texture, 0, &frame);

    float const lowU = tile->u + s_IconTextureInset;
    float const lowV = tile->v + s_IconTextureInset;
    float const highU = tile->u + tile->Step - s_IconTextureInset;
    float const highV = tile->v + tile->Step - s_IconTextureInset;
    switch (mode)
    {
    case MONTAGE_MIRROR_NONE:
        frame.U0 = lowU;
        frame.V0 = lowV;
        frame.U1 = highU;
        frame.V1 = highV;
        break;
    case MONTAGE_MIRROR_HORIZONTAL:
        frame.U0 = highU;
        frame.V0 = lowV;
        frame.U1 = lowU;
        frame.V1 = highV;
        break;
    case MONTAGE_MIRROR_VERTICAL:
        frame.U0 = lowU;
        frame.V0 = highV;
        frame.U1 = highU;
        frame.V1 = lowV;
        break;
    case MONTAGE_MIRROR_BOTH:
        frame.U0 = highU;
        frame.V0 = highV;
        frame.U1 = lowU;
        frame.V1 = lowV;
        break;
    default:
        break;
    }

    ScreenQuadSetMaterialKey(BUTTONS_MATERIAL_KEY);
    ScreenQuadBeginBatchFrame(&frame, SCREEN_QUAD_BLEND_SRCALPHA_INVSRCALPHA, true);
    unsigned long const argb = ((unsigned long)colour.a << 24) |
                               ((unsigned long)colour.r << 16) |
                               ((unsigned long)colour.g << 8) |
                               (unsigned long)colour.b;
    ScreenQuadEnqueueIcon(AsCamera(Win3DGetCamera()), position, argb, size, angle);
    return true;
}

// Retail: 0x00559c10
void ButtonMontageEnsure()
{
    if (!s_ButtonMontageLoaded)
        LoadButtonMontage();
}

// Without depth test and depth writes.
// Retail: 0x00559c20
void NNMontageFlushButtons()
{
    IRenderPipeline* const depthFuncPipeline = DALib::g_Pipeline;
    int savedDepthFunc = 0;
    depthFuncPipeline->GetRenderState(D3DRS_ZFUNC, &savedDepthFunc);
    depthFuncPipeline->SetRenderState(D3DRS_ZFUNC, D3DCMP_ALWAYS);
    IRenderPipeline* const depthWritePipeline = DALib::g_Pipeline;
    int savedDepthWrite = 0;
    depthWritePipeline->GetRenderState(D3DRS_ZWRITEENABLE, &savedDepthWrite);
    depthWritePipeline->SetRenderState(D3DRS_ZWRITEENABLE, 0);
    ScreenQuadFlush(DALib::g_Pipeline, BUTTONS_MATERIAL_KEY);
    depthWritePipeline->SetRenderState(D3DRS_ZWRITEENABLE, savedDepthWrite);
    depthFuncPipeline->SetRenderState(D3DRS_ZFUNC, savedDepthFunc);
}
