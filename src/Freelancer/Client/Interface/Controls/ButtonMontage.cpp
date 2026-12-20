// Loading the ButtonMontage tiles and drawing one tile through the screen-quad batcher. See
// ButtonMontage.h.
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

std::vector<ButtonMontageTile> g_ButtonMontageTiles;
ShapeDB g_ButtonShapeDB;
unsigned long g_ButtonsMaterialKey = DACOM_CRC::GetCRC32("buttons");
bool g_ButtonMontageLoaded = false;

// Constants local to this file.
namespace
{
    // The side of a montage texture in pixels; a [Montage] "size" gives the tile side.
    constexpr int MONTAGE_TEXTURE_PIXELS = 0x100;
    // The tiles per row of a section without a positive "size".
    constexpr int DEFAULT_TILES_PER_ROW = 4;
    // The "texture" values of the two HUD element shapes; other sections pick their shape by size.
    constexpr int MONTAGE_TEXTURE_TARGETING_ELEMENT = 2;
    constexpr int MONTAGE_TEXTURE_TALK_ELEMENT = 3;
    // The talk element's tiles are half the texture wide.
    constexpr float TALK_ELEMENT_TILE_STEP = 0.5f;
    // A tile origin past this u (or v) starts the next row (or the first page row).
    constexpr float MONTAGE_ROW_END = 0.99f;
} // namespace

// Variables local to this file.
namespace
{
    TexShape* s_ButtonShapeMontage32 = nullptr;
    TexShape* s_ButtonShapeMontage64 = nullptr;
    TexShape* s_ButtonShapeTargetingElement = nullptr;
    TexShape* s_ButtonShapeTalkElement = nullptr;

    // How far each side of a tile's texture rectangle moves inwards ([Interface]
    // icon_texture_inset).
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

// Assign tiles in file order. Even a failed load sets the flag that prevents another attempt.
// Retail: 0x00559db0
void LoadButtonMontage()
{
    if (g_ButtonMontageLoaded)
        return;
    g_ButtonMontageLoaded = true;

    g_ButtonShapeDB.Load("Interface\\ButtonTextures.ini", DALib::g_DataFileSystem);

    s_ButtonShapeMontage32 = g_ButtonShapeDB.Find("Montage32");
    s_ButtonShapeMontage64 = g_ButtonShapeDB.Find("Montage64");
    s_ButtonShapeTargetingElement =
        g_ButtonShapeDB.Find("HUD_targetingelement");
    s_ButtonShapeTalkElement = g_ButtonShapeDB.Find("HUD_talkelement");

    char path[0x100];
    GetFileSysPath(path, "interface\\ButtonMontage.ini", DALib::g_DataFileSystem);
    INIReader reader;
    if (!reader.Open(path, false) || !reader.ReadHeader())
        return;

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
                step = (float)(1.0 / (double)tilesPerRow);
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
                g_ButtonMontageTiles.push_back(tile);

                // The rounded sum is stored, the unrounded one tested against MONTAGE_ROW_END;
                // only an ordered > moves to the next row.
                double const nextU = (double)step + (double)u;
                u = (float)nextU;
                if (nextU > (double)MONTAGE_ROW_END)
                {
                    u = 0.0f;
                    double const nextV = (double)step + (double)v;
                    v = (float)nextV;
                    if (nextV > (double)MONTAGE_ROW_END)
                        v = 0.0f;
                }
            }
        } while (reader.ReadValue());
    } while (reader.ReadHeader());
}

// Retail: 0x0055a360
ButtonMontageTile* FindButtonMontageTile(std::string name)
{
    if (!g_ButtonMontageLoaded)
        LoadButtonMontage();

    int const count = (int)g_ButtonMontageTiles.size();
    for (int index = 0; index < count; ++index)
    {
        // Case-insensitive compare; a null string buffer reads as "".
        if (_stricmp(g_ButtonMontageTiles[index].Name.c_str(), name.c_str()) == 0)
            return &g_ButtonMontageTiles[index];
    }
    return nullptr;
}

// Retail: 0x00559d20
void ClearButtonMontage()
{
    g_ButtonMontageTiles.clear();
    g_ButtonShapeDB.Clear();
}

// Queue one icon in the buttons batch. An unknown mirror mode keeps the original frame UVs.
// Retail: 0x00559900
bool NNMontageDrawTileAt(ButtonMontageTile const* tile, Vector const* position,
                         ColorRGBA8 const& colour, float size, MontageMirror mode, float angle)
{
    if (tile == nullptr)
        return false;
    if (tile->Shape == nullptr)
        return false;

    // Frame 0 of the shape's texture record (handle, u0, v0, u1, v1).
    TextureFrame frame;
    DALib::g_TextureLib->GetTextureFrame(tile->Shape->Texture, 0, &frame);

    double const inset = (double)s_IconTextureInset;
    float const lowU = (float)((double)tile->u + inset);
    float const lowV = (float)((double)tile->v + inset);
    float const highU = (float)(
        (double)tile->Step + (double)tile->u - inset);
    float const highV = (float)(
        (double)tile->Step + (double)tile->v - inset);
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
        break;   // the frame's own rect stays
    }

    // The colour goes in as a D3DCOLOR A:R:G:B.
    ScreenQuadSetMaterialKey(g_ButtonsMaterialKey);
    ScreenQuadBeginBatchFrame(&frame, SCREEN_QUAD_BLEND_SRCALPHA_INVSRCALPHA, true);
    unsigned long const argb = ((unsigned long)colour.a << 24) |
                               ((unsigned long)colour.r << 16) |
                               ((unsigned long)colour.g << 8) |
                               (unsigned long)colour.b;
    ScreenQuadEnqueueIcon(AsCamera(Win3DGetCamera()), position, argb, size, angle, 0);
    return true;
}

// Retail: 0x00559c10
void ButtonMontageEnsure()
{
    if (!g_ButtonMontageLoaded)
        LoadButtonMontage();
}

// Draw the queued icons without depth testing or depth writes.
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
    ScreenQuadFlush(DALib::g_Pipeline, g_ButtonsMaterialKey);
    depthWritePipeline->SetRenderState(D3DRS_ZWRITEENABLE, savedDepthWrite);
    depthFuncPipeline->SetRenderState(D3DRS_ZFUNC, savedDepthFunc);
}
