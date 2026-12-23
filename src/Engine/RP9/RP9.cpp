// The render pipeline on Direct3D 9. The original used Direct3D 8, and its interface keeps the
// Direct3D 8 numbers and records. This file has the device, the display modes, the transforms, the
// draw calls and gamma. "RP9-GAP:" marks what Direct3D 9 cannot reproduce;
// docs/architecture/d3d8-to-d3d9-pipeline-rp9.md lists it.
//
// Retail: rp8.dll, Src\RenderPipeline\DX8\rp_dx8.cpp, dx8_index_buffer.h, dx8_shader_inl.h and
// Src\RenderPipeline\RPUL\Pixel.cpp.

#include "RP9Internal.h"
#include "Mgsdb.h"
#include "Render/PixelFormat.h"
#include "Render/Slots.h"
#include "X86Math/X86Math.h"
#include "Decomp/BitCast.h"
#include "DACOM/DacomComponentFactory.h"
#include "DACOM/ProfileValue.h"
#define ENGINE_SETTINGS_EXPORTS
#include "Decomp/EngineSettings.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ddraw.h>
#include <map>
#include <new>
#include <vector>

#pragma comment(lib, "dacom.lib")
#pragma comment(lib, "ddraw.lib")
#pragma comment(lib, "d3d9.lib")
#pragma comment(lib, "version.lib")

#include "Image.h"

// Constants local to this file.
namespace
{
    const char FDUMP_FMT[] = "%s(%d) : %s:General:%s";

    // The bits of the float 1.0f.
    constexpr unsigned long FLOAT_ONE_BITS = 0x3F800000;

    // No adapter selected; the value before Startup.
    constexpr unsigned long NO_ADAPTER = 0xFFFFFFFF;

    // The pixel format ids with a descriptor (Render/PixelFormat.h), and all ids with a D3DFORMAT.
    constexpr unsigned int LAST_DESCRIBED_PIXEL_FORMAT = TEXTURE_FORMAT_DXT5;
    constexpr unsigned int PIXEL_FORMAT_ID_COUNT =
        sizeof(g_PixelFormatD3D) / sizeof(g_PixelFormatD3D[0]);

    // The database flag Disable1600x1200 rejects display modes of this width or more.
    constexpr unsigned long MGSDB_BAD_MODE_WIDTH = 1600;
    // The largest texture width and height with the database flag LimitTextureSize.
    constexpr unsigned long MGSDB_LIMITED_TEXTURE_SIZE = 0x100;
    // The largest texture width and height of a device whose caps report none.
    constexpr unsigned long DEFAULT_MAX_TEXTURE_SIZE = 0x100;

    constexpr unsigned int SCRATCH_IB_INDEX_COUNT = 0x4000;

    // A longer line of [TextureFormatClasses] is cut.
    constexpr unsigned int FORMAT_CLASS_LINE_SIZE = 0x400;

    // Entries per channel.
    constexpr unsigned int GAMMA_RAMP_SIZE = sizeof(D3DGAMMARAMP::red) / sizeof(WORD);

    // Video memory is rounded up to a multiple of 8 MB (up to 16 MB), 32 MB (up to 64 MB) or 64 MB.
    constexpr unsigned long MEGABYTE = 0x100000;
    constexpr unsigned long VIDMEM_SMALL_GRAIN = 8 * MEGABYTE;
    constexpr unsigned long VIDMEM_SMALL_LIMIT = 16 * MEGABYTE;
    constexpr unsigned long VIDMEM_MEDIUM_GRAIN = 32 * MEGABYTE;
    constexpr unsigned long VIDMEM_MEDIUM_LIMIT = 64 * MEGABYTE;
    constexpr unsigned long VIDMEM_LARGE_GRAIN = 64 * MEGABYTE;
    constexpr unsigned long VIDMEM_LARGEST = 4032 * MEGABYTE; // the next step needs more than 32 bits
} // namespace

// Types and helpers local to this file.
namespace
{
    // Texture stage states that are sampler states in Direct3D 9. Their values are the same.
    const unsigned long D3D8_TSS_ADDRESS_U = 13;      // D3DTSS_ADDRESSU
    const unsigned long D3D8_TSS_ADDRESS_V = 14;      // D3DTSS_ADDRESSV
    const unsigned long D3D8_TSS_BORDER_COLOR = 15;   // D3DTSS_BORDERCOLOR
    const unsigned long D3D8_TSS_MAG_FILTER = 16;     // D3DTSS_MAGFILTER
    const unsigned long D3D8_TSS_MIN_FILTER = 17;     // D3DTSS_MINFILTER
    const unsigned long D3D8_TSS_MIP_FILTER = 18;     // D3DTSS_MIPFILTER
    const unsigned long D3D8_TSS_MIP_MAP_LOD_BIAS = 19; // D3DTSS_MIPMAPLODBIAS
    const unsigned long D3D8_TSS_MAX_MIP_LEVEL = 20;   // D3DTSS_MAXMIPLEVEL
    const unsigned long D3D8_TSS_MAX_ANISOTROPY = 21; // D3DTSS_MAXANISOTROPY
    const unsigned long D3D8_TSS_ADDRESS_W = 25;      // D3DTSS_ADDRESSW

    struct Rp9PropertyInit
    {
        int ID;
        const char* Name;
        unsigned long DefaultValue;
        bool Enabled;
    };

    const Rp9PropertyInit PIPELINE_PROPERTIES[] = {
        {Render::PIPELINE_STATE_TEXTURE, "TEXTURE", 0x1, 1},
        {Render::PIPELINE_STATE_LIGHTING, "LIGHTING", 0x1, 1},
        {Render::PIPELINE_STATE_VIEWSPACE_LIGHTS, "VIEWSPACE_LIGHTS", 0x1, 1},
        {Render::PIPELINE_STATE_STATE_CACHE, "STATE_CACHE", 0x1, 1},
        {Render::PIPELINE_STATE_CLEAR_COLOR, "CLEAR_COLOR", 0x0, 1},
        {Render::PIPELINE_STATE_CLEAR_Z_DEPTH, "CLEAR_ZDEPTH", FLOAT_ONE_BITS, 1},
        {Render::PIPELINE_STATE_CLEAR_STENCIL, "CLEAR_STENCIL", 0xFFFFFFFF, 1},
        {Render::PIPELINE_STATE_TEXTURE_LOD, "TEXTURE_LOD", 0x1, 1},
        {Render::PIPELINE_STATE_TEXTURE_ALLOW8_BIT, "TEXTURE_ALLOW_8BIT", 0x0, 1},
        {Render::PIPELINE_STATE_TEXTURE_ALLOW32_BIT, "TEXTURE_ALLOW_32BIT", 0x1, 1},
        {Render::PIPELINE_STATE_TEXTURE_ALLOW_DXT, "TEXTURE_ALLOW_DXT", 0x1, 1},
        {Render::PIPELINE_STATE_BROKEN_MULTITEXTURE, "BROKEN_MULTITEXTURE", 0x1, 1},
        {Render::PIPELINE_STATE_BROKEN_MOD2X, "BROKEN_MOD2X", 0x0, 1},
        {Render::PIPELINE_STATE_BROKEN_FLIP, "BROKEN_FLIP", 0x0, 1},
    };

    // Not enabled until Startup finds the key in the INI.
    const Rp9PropertyInit ABILITY_PROPERTIES[] = {
        {Render::DEVICE_ABILITY_GEOMETRY, "DEVICE_GEOMETRY", 0x0, 0},
        {Render::DEVICE_ABILITY_TEXTURE_SQUARE_ONLY, "TEXTURE_SQUARE_ONLY", 0x0, 0},
        {Render::DEVICE_ABILITY_TEXTURE_MAX_WIDTH, "TEXTURE_MAX_WIDTH", 0x0, 0},
        {Render::DEVICE_ABILITY_TEXTURE_MAX_HEIGHT, "TEXTURE_MAX_HEIGHT", 0x0, 0},
        {Render::DEVICE_ABILITY_TEXTURE_CUBEMAPS, "TEXTURE_CUBEMAPS", 0x0, 0},
        {Render::DEVICE_ABILITY_DEPTH_BIAS, "DEPTH_BIAS", 0x0, 0},
        {Render::DEVICE_ABILITY_FOG_VERTEX, "FOG_VERTEX", 0x0, 0},
        {Render::DEVICE_ABILITY_FOG_PIXEL, "FOG_PIXEL", 0x0, 0},
        {Render::DEVICE_ABILITY_FOG_RANGE, "FOG_RANGE", 0x0, 0},
        {Render::DEVICE_ABILITY_FOG_W, "FOG_W", 0x0, 0},
        {Render::DEVICE_ABILITY_RASTER_ANTIALIAS_EDGES, "RASTER_ANTIALIASEDGES", 0x0, 0},
        {Render::DEVICE_ABILITY_SUPPORT_LEVEL, "DEVICE_SUPPORT_LEVEL", 0x0, 0},
        {Render::DEVICE_ABILITY_TEXTURE_TRILINEAR, "TEXTURE_TRILINEAR", 0x0, 0},
        {Render::DEVICE_ABILITY_BAD_MODE, "DEVICE_BAD_MODE", 0x0, 0},
        {Render::DEVICE_ABILITY_BAD4444, "DEVICE_BAD_4444", 0x0, 0},
    };

    // The ids are those of Direct3D 8.
    const Rp9PropertyInit RENDER_STATE_PROPERTIES[] = {
        {D3DRS_ZENABLE, "ZENABLE", D3DZB_TRUE, 1},
        {D3DRS_FILLMODE, "FILLMODE", D3DFILL_SOLID, 1},
        {D3DRS_SHADEMODE, "SHADEMODE", D3DSHADE_GOURAUD, 1},
        {D3D8_RS_LINE_PATTERN, "LINEPATTERN", 0x0, 1},
        {D3DRS_ZWRITEENABLE, "ZWRITEENABLE", 0x1, 1},
        {D3DRS_ALPHATESTENABLE, "ALPHATESTENABLE", 0x0, 1},
        {D3DRS_LASTPIXEL, "LASTPIXEL", 0x1, 1},
        {D3DRS_SRCBLEND, "SRCBLEND", D3DBLEND_ONE, 1},
        {D3DRS_DESTBLEND, "DESTBLEND", D3DBLEND_ZERO, 1},
        {D3DRS_CULLMODE, "CULLMODE", D3DCULL_NONE, 1},
        {D3DRS_ZFUNC, "ZFUNC", D3DCMP_LESS, 1},
        {D3DRS_ALPHAREF, "ALPHAREF", 0x0, 1},
        {D3DRS_ALPHAFUNC, "ALPHAFUNC", D3DCMP_ALWAYS, 1},
        {D3DRS_DITHERENABLE, "DITHERENABLE", 0x0, 1},
        {D3DRS_ALPHABLENDENABLE, "ALPHABLENDENABLE", 0x0, 1},
        {D3DRS_FOGENABLE, "FOGENABLE", 0x0, 1},
        {D3DRS_SPECULARENABLE, "SPECULARENABLE", 0x0, 1},
        {D3D8_RS_Z_VISIBLE, "ZVISIBLE", 0x1, 1},
        {D3DRS_FOGCOLOR, "FOGCOLOR", 0x0, 1},
        {D3DRS_FOGTABLEMODE, "FOGTABLEMODE", D3DFOG_EXP, 1},
        {D3DRS_FOGSTART, "FOGSTART", 0x0, 1},
        {D3DRS_FOGEND, "FOGEND", 0x0, 1},
        {D3DRS_FOGDENSITY, "FOGDENSITY", 0x0, 1},
        {D3D8_RS_EDGE_ANTIALIAS, "EDGEANTIALIAS", 0x0, 1},
        {D3D8_RS_Z_BIAS, "ZBIAS", 0x0, 1},
        {D3DRS_RANGEFOGENABLE, "RANGEFOGENABLE", 0x0, 1},
        {D3DRS_STENCILENABLE, "STENCILENABLE", 0x0, 1},
        {D3DRS_STENCILFAIL, "STENCILFAIL", D3DSTENCILOP_KEEP, 1},
        {D3DRS_STENCILZFAIL, "STENCILZFAIL", D3DSTENCILOP_KEEP, 1},
        {D3DRS_STENCILPASS, "STENCILPASS", D3DSTENCILOP_KEEP, 1},
        {D3DRS_STENCILFUNC, "STENCILFUNC", D3DCMP_ALWAYS, 1},
        {D3DRS_STENCILREF, "STENCILREF", 0xFFFFFFFF, 1},
        {D3DRS_STENCILMASK, "STENCILMASK", 0xFFFFFFFF, 1},
        {D3DRS_STENCILWRITEMASK, "STENCILWRITEMASK", 0xFFFFFFFF, 1},
        {D3DRS_TEXTUREFACTOR, "TEXTUREFACTOR", 0x0, 1},
        {D3DRS_WRAP0, "WRAP0", 0x0, 1},
        {D3DRS_WRAP1, "WRAP1", 0x0, 1},
        {D3DRS_WRAP2, "WRAP2", 0x0, 1},
        {D3DRS_WRAP3, "WRAP3", 0x0, 1},
        {D3DRS_WRAP4, "WRAP4", 0x0, 1},
        {D3DRS_WRAP5, "WRAP5", 0x0, 1},
        {D3DRS_WRAP6, "WRAP6", 0x0, 1},
        {D3DRS_WRAP7, "WRAP7", 0x0, 1},
        {D3DRS_CLIPPING, "CLIPPING", 0x1, 1},
        {D3DRS_LIGHTING, "LIGHTING", 0x0, 1},
        {D3DRS_AMBIENT, "AMBIENT", 0x0, 1},
        {D3DRS_FOGVERTEXMODE, "FOGVERTEXMODE", D3DFOG_NONE, 1},
        {D3DRS_COLORVERTEX, "COLORVERTEX", 0x0, 1},
        {D3DRS_LOCALVIEWER, "LOCALVIEWER", 0x0, 1},
        {D3DRS_NORMALIZENORMALS, "NORMALIZENORMALS", 0x0, 1},
        {D3DRS_DIFFUSEMATERIALSOURCE, "DIFFUSEMATERIALSOURCE", D3DMCS_COLOR1, 1},
        {D3DRS_SPECULARMATERIALSOURCE, "SPECULARMATERIALSOURCE", D3DMCS_COLOR2, 1},
        {D3DRS_AMBIENTMATERIALSOURCE, "AMBIENTMATERIALSOURCE", D3DMCS_COLOR2, 1},
        {D3DRS_EMISSIVEMATERIALSOURCE, "EMISSIVEMATERIALSOURCE", D3DMCS_MATERIAL, 1},
        {D3DRS_VERTEXBLEND, "VERTEXBLEND", D3DVBF_DISABLE, 1},
        {D3DRS_CLIPPLANEENABLE, "CLIPPLANEENABLE", 0x0, 1},
        {D3D8_RS_SOFTWARE_VERTEX_PROCESSING, "SOFTWAREVERTEXPROCESSING", 0x0, 1},
        {D3DRS_POINTSIZE, "POINTSIZE", FLOAT_ONE_BITS, 1},
        {D3DRS_POINTSIZE_MIN, "POINTSIZE_MIN", FLOAT_ONE_BITS, 1},
        {D3DRS_POINTSPRITEENABLE, "POINTSPRITEENABLE", 0x0, 1},
        {D3DRS_POINTSCALEENABLE, "POINTSCALEENABLE", 0x0, 1},
        {D3DRS_POINTSCALE_A, "POINTSCALE_A", FLOAT_ONE_BITS, 1},
        {D3DRS_POINTSCALE_B, "POINTSCALE_B", 0x0, 1},
        {D3DRS_POINTSCALE_C, "POINTSCALE_C", 0x0, 1},
        {D3DRS_MULTISAMPLEANTIALIAS, "MULTISAMPLEANTIALIAS", 0x1, 1},
        {D3DRS_MULTISAMPLEMASK, "MULTISAMPLEMASK", 0xFFFFFFFF, 1},
        {D3DRS_PATCHEDGESTYLE, "PATCHEDGESTYLE", 0x0, 1},
        {D3D8_RS_PATCH_SEGMENTS, "PATCHSEGMENTS", 0x0, 1},
        {D3DRS_DEBUGMONITORTOKEN, "DEBUGMONITORTOKEN", 0x0, 1},
        {D3DRS_POINTSIZE_MAX, "POINTSIZE_MAX", FLOAT_ONE_BITS, 1},
        {D3DRS_INDEXEDVERTEXBLENDENABLE, "INDEXEDVERTEXBLENDENABLE", 0x0, 1},
        {D3DRS_COLORWRITEENABLE, "COLORWRITEENABLE",
         D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN | D3DCOLORWRITEENABLE_BLUE |
             D3DCOLORWRITEENABLE_ALPHA, 1},
        {D3DRS_TWEENFACTOR, "TWEENFACTOR", 0x0, 1},
        {D3DRS_BLENDOP, "BLENDOP", D3DBLENDOP_ADD, 1},
        {D3DRS_POSITIONDEGREE, "POSITIONORDER", D3DDEGREE_LINEAR, 1},
        {D3DRS_NORMALDEGREE, "NORMALORDER", D3DDEGREE_LINEAR, 1},
    };

    const Rp9PropertyInit STAGE_OPS_FIRST_STAGE[] = {
        {D3DTSS_COLOROP, "COLOROP", D3DTOP_MODULATE, 1},
        {D3DTSS_ALPHAOP, "ALPHAOP", D3DTOP_SELECTARG1, 1},
    };
    const Rp9PropertyInit STAGE_OPS_OTHER_STAGE[] = {
        {D3DTSS_COLOROP, "COLOROP", D3DTOP_DISABLE, 1},
        {D3DTSS_ALPHAOP, "ALPHAOP", D3DTOP_DISABLE, 1},
    };
    const Rp9PropertyInit STAGE_STATE_PROPERTIES[] = {
        {D3DTSS_COLORARG1, "COLORARG1", D3DTA_TEXTURE, 1},
        {D3DTSS_COLORARG2, "COLORARG2", D3DTA_CURRENT, 1},
        {D3DTSS_ALPHAARG1, "ALPHAARG1", D3DTA_TEXTURE, 1},
        {D3DTSS_ALPHAARG2, "ALPHAARG2", D3DTA_CURRENT, 1},
        {D3DTSS_BUMPENVMAT00, "BUMPENVMAT00", 0x0, 1},
        {D3DTSS_BUMPENVMAT01, "BUMPENVMAT01", 0x0, 1},
        {D3DTSS_BUMPENVMAT10, "BUMPENVMAT10", 0x0, 1},
        {D3DTSS_BUMPENVMAT11, "BUMPENVMAT11", 0x0, 1},
        {D3DTSS_TEXCOORDINDEX, "TEXCOORDINDEX", 0x0, 1},
        {D3D8_TSS_ADDRESS_U, "ADDRESSU", D3DTADDRESS_WRAP, 1},
        {D3D8_TSS_ADDRESS_V, "ADDRESSV", D3DTADDRESS_WRAP, 1},
        {D3D8_TSS_BORDER_COLOR, "BORDERCOLOR", 0x0, 1},
        {D3D8_TSS_MAG_FILTER, "MAGFILTER", D3DTEXF_LINEAR, 1},
        {D3D8_TSS_MIN_FILTER, "MINFILTER", D3DTEXF_LINEAR, 1},
        {D3D8_TSS_MIP_FILTER, "MIPFILTER", D3DTEXF_POINT, 1},
        {D3D8_TSS_MIP_MAP_LOD_BIAS, "MIPMAPLODBIAS", 0x0, 1},
        {D3D8_TSS_MAX_MIP_LEVEL, "MAXMIPLEVEL", 0x0, 1},
        {D3D8_TSS_MAX_ANISOTROPY, "MAXANISOTROPY", 0x1, 1},
        {D3DTSS_BUMPENVLSCALE, "BUMPENVLSCALE", 0x0, 1},
        {D3DTSS_BUMPENVLOFFSET, "BUMPENVLOFFSET", 0x0, 1},
        {D3DTSS_TEXTURETRANSFORMFLAGS, "TEXTURETRANSFORMFLAGS", D3DTTFF_DISABLE, 1},
        {D3D8_TSS_ADDRESS_W, "ADDRESSW", D3DTADDRESS_WRAP, 1},
        {D3DTSS_COLORARG0, "COLORARG0", D3DTA_CURRENT, 1},
        {D3DTSS_ALPHAARG0, "ALPHAARG0", D3DTA_CURRENT, 1},
        {D3DTSS_RESULTARG, "RESULTARG", D3DTA_CURRENT, 1},
    };

    void FillPropertyMap(Rp9PropertyMap* map, const Rp9PropertyInit* rows, unsigned int count,
                         bool clear)
    {
        if (clear)
            map->clear();
        for (unsigned int index = 0; index < count; ++index)
        {
            Rp9Property property;
            property.Name = rows[index].Name;
            property.ID = rows[index].ID;
            property.DefaultValue = rows[index].DefaultValue;
            property.Value = 0;
            property.Enabled = rows[index].Enabled;
            (*map)[rows[index].ID] = property;
        }
    }

    // Retail: 0x06d19c30
    void FillStageStateMap(Rp9PropertyMap* map, bool firstStage)
    {
        map->clear();
        if (firstStage)
            FillPropertyMap(map, STAGE_OPS_FIRST_STAGE,
                            sizeof(STAGE_OPS_FIRST_STAGE) / sizeof(STAGE_OPS_FIRST_STAGE[0]),
                            false);
        else
            FillPropertyMap(map, STAGE_OPS_OTHER_STAGE,
                            sizeof(STAGE_OPS_OTHER_STAGE) / sizeof(STAGE_OPS_OTHER_STAGE[0]),
                            false);
        FillPropertyMap(map, STAGE_STATE_PROPERTIES,
                        sizeof(STAGE_STATE_PROPERTIES) / sizeof(STAGE_STATE_PROPERTIES[0]), false);
    }

    struct DepthFormatRow
    {
        D3DFORMAT Format;
        int ZBits;
        int StencilBits;
    };

    const DepthFormatRow Z_TABLE[] = {
        {D3DFMT_D16, 0x10, 0}, {D3DFMT_D32, 0x20, 0},
        {D3DFMT_D15S1, 0x0F, 1}, {D3DFMT_D24S8, 0x18, 8},
        {D3DFMT_D24X8, 0x18, 0}, {D3DFMT_D24X4S4, 0x18, 4},
    };

    // 0 when the format is not in the table.
    // Retail: 0x06d15b0d
    int DepthFormatZBits(D3DFORMAT format)
    {
        for (unsigned int index = 0; index < sizeof(Z_TABLE) / sizeof(Z_TABLE[0]); ++index)
        {
            if (Z_TABLE[index].Format == format)
                return Z_TABLE[index].ZBits;
        }
        return 0;
    }
    // 0 when the format is not in the table.
    // Retail: 0x06d15b45
    int DepthFormatStencilBits(D3DFORMAT format)
    {
        for (unsigned int index = 0; index < sizeof(Z_TABLE) / sizeof(Z_TABLE[0]); ++index)
        {
            if (Z_TABLE[index].Format == format)
                return Z_TABLE[index].StencilBits;
        }
        return 0;
    }

    // 0 for an id without a descriptor.
    unsigned int PixelFormatBitsPerPixel(unsigned int pfID)
    {
        return (unsigned int)PixelFormatGetDesc(pfID <= LAST_DESCRIBED_PIXEL_FORMAT ? (int)pfID : 0)->Bpp;
    }

    // Caps bits that the Direct3D 9 headers do not define.
    const DWORD D3D8_CAPS2_CAN_RENDER_WINDOWED = 0x00080000;   // D3DCAPS2_CANRENDERWINDOWED
    const DWORD D3D8_RASTER_CAPS_ANTIALIAS_EDGES = 0x00001000; // D3DPRASTERCAPS_ANTIALIASEDGES
    const DWORD D3D8_RASTER_CAPS_Z_BIAS = 0x00004000;          // D3DPRASTERCAPS_ZBIAS
    // All bits that Direct3D 8 defines.
    const DWORD D3D8_RASTER_CAPS_MASK = 0x00F7F199;
    const DWORD D3D8_CAPS2_MASK = 0x321A0002;

    // Direct3D 9 uses the value 4 for D3DSWAPEFFECT_OVERLAY.
    const DWORD D3D8_SWAP_EFFECT_COPY_VSYNC = 4;

    // Set by Rp9SetTextureStageDefault; they replace the values of STAGE_STATE_PROPERTIES. The key
    // is the Direct3D 8 state number.
    std::map<unsigned long, unsigned long> s_StageDefaultOverrides;
    // The pipeline whose device last received the stage defaults.
    CDirectX9* s_StageDefaultsOwner = nullptr;
    bool s_LogStreamSourceErrors = true;
    // Set by Rp9SetAdapterIndex.
    unsigned long s_AdapterIndex = 0;
    HMONITOR s_AdapterMonitor = nullptr;
    unsigned long s_MaxActiveLights = 0;
    // Samples per pixel; below 2 there is no multisampling.
    unsigned long s_MultiSampleCount = 0;
    // False presents at once, also when the display mode asks for an interval.
    bool s_VSync = true;

    bool s_DeviceFilterCapsKnown = false;
    unsigned long s_DeviceTextureFilterCaps = 0;
    unsigned long s_DeviceMaxAnisotropy = 1;

    // An anisotropic filter that the device lacks becomes linear, a linear mip filter becomes
    // point, and too high an anisotropy becomes the device's maximum.
    unsigned long SupportedStageDefault(unsigned long d3d8Type, unsigned long value)
    {
        if (!s_DeviceFilterCapsKnown)
            return value;
        switch (d3d8Type)
        {
        case D3D8_TSS_MAG_FILTER:
            if (value == D3DTEXF_ANISOTROPIC &&
                (s_DeviceTextureFilterCaps & D3DPTFILTERCAPS_MAGFANISOTROPIC) == 0)
                return D3DTEXF_LINEAR;
            return value;
        case D3D8_TSS_MIN_FILTER:
            if (value == D3DTEXF_ANISOTROPIC &&
                (s_DeviceTextureFilterCaps & D3DPTFILTERCAPS_MINFANISOTROPIC) == 0)
                return D3DTEXF_LINEAR;
            return value;
        case D3D8_TSS_MIP_FILTER:
            if (value == D3DTEXF_LINEAR &&
                (s_DeviceTextureFilterCaps & D3DPTFILTERCAPS_MIPFLINEAR) == 0)
                return D3DTEXF_POINT;
            return value;
        case D3D8_TSS_MAX_ANISOTROPY:
            if (value > s_DeviceMaxAnisotropy)
                return s_DeviceMaxAnisotropy;
            return value;
        default:
            return value;
        }
    }

    unsigned long StageStateDefault(const Rp9Property& state)
    {
        const std::map<unsigned long, unsigned long>::const_iterator found =
            s_StageDefaultOverrides.find((unsigned long)state.ID);
        if (found == s_StageDefaultOverrides.end())
            return state.DefaultValue;
        return SupportedStageDefault(found->first, found->second);
    }
} // namespace

// Applies to the current device and to later ones.
void __cdecl Rp9SetTextureStageDefault(unsigned long d3d8Type, unsigned long value)
{
    s_StageDefaultOverrides[d3d8Type] = value;
    if (s_StageDefaultsOwner == nullptr)
        return;
    const unsigned long supported = SupportedStageDefault(d3d8Type, value);
    const unsigned long stages = s_StageDefaultsOwner->StageCount();
    for (unsigned long stage = 0; stage <= stages; ++stage)
        s_StageDefaultsOwner->SetTextureStageState((int)stage, (int)d3d8Type, (int)supported);
}

void __cdecl Rp9SetLogStreamSourceErrors(bool log)
{
    s_LogStreamSourceErrors = log;
}

void __cdecl Rp9SetAdapterIndex(unsigned long index)
{
    s_AdapterIndex = index;
}

void __cdecl Rp9SetMultiSampleCount(unsigned long count)
{
    s_MultiSampleCount = count;
}

void __cdecl Rp9SetVSync(bool enabled)
{
    s_VSync = enabled;
}

HMONITOR __cdecl Rp9GetAdapterMonitor()
{
    return s_AdapterMonitor;
}

unsigned long __cdecl Rp9GetMaxActiveLights()
{
    return s_MaxActiveLights;
}

bool Rp9SamplerStateFromTss(unsigned long d3D8Type, D3DSAMPLERSTATETYPE* out)
{
    switch (d3D8Type)
    {
    case D3D8_TSS_ADDRESS_U: *out = D3DSAMP_ADDRESSU; return true;
    case D3D8_TSS_ADDRESS_V: *out = D3DSAMP_ADDRESSV; return true;
    case D3D8_TSS_BORDER_COLOR: *out = D3DSAMP_BORDERCOLOR; return true;
    case D3D8_TSS_MAG_FILTER: *out = D3DSAMP_MAGFILTER; return true;
    case D3D8_TSS_MIN_FILTER: *out = D3DSAMP_MINFILTER; return true;
    case D3D8_TSS_MIP_FILTER: *out = D3DSAMP_MIPFILTER; return true;
    case D3D8_TSS_MIP_MAP_LOD_BIAS: *out = D3DSAMP_MIPMAPLODBIAS; return true;
    case D3D8_TSS_MAX_MIP_LEVEL: *out = D3DSAMP_MAXMIPLEVEL; return true;
    case D3D8_TSS_MAX_ANISOTROPY: *out = D3DSAMP_MAXANISOTROPY; return true;
    case D3D8_TSS_ADDRESS_W: *out = D3DSAMP_ADDRESSW; return true;
    default: return false;
    }
}

HRESULT Rp9SetStageState(IDirect3DDevice9* device, DWORD stage, unsigned long d3D8Type,
                         DWORD value)
{
    D3DSAMPLERSTATETYPE sampler;
    if (Rp9SamplerStateFromTss(d3D8Type, &sampler))
        return device->SetSamplerState(stage, sampler, value);
    return device->SetTextureStageState(stage, (D3DTEXTURESTAGESTATETYPE)(d3D8Type), value);
}

// Helpers local to this file.
namespace
{
    // The Direct3D 8 caps record is the start of the Direct3D 9 one. Bits that moved are
    // translated: depth bias, line antialiasing and "can render windowed", which Direct3D 9 always
    // can. RP9-GAP: the other words can contain bits that only Direct3D 9 defines. Nothing reads
    // them.
    void Rp9Caps8FromCaps9(const D3DCAPS9& caps9, Rp9Caps8* out)
    {
        memcpy(out, &caps9, sizeof(*out));
        DWORD raster = caps9.RasterCaps & D3D8_RASTER_CAPS_MASK &
                       ~(D3D8_RASTER_CAPS_Z_BIAS | D3D8_RASTER_CAPS_ANTIALIAS_EDGES);
        if ((caps9.RasterCaps & D3DPRASTERCAPS_DEPTHBIAS) != 0)
            raster |= D3D8_RASTER_CAPS_Z_BIAS;
        if ((caps9.LineCaps & D3DLINECAPS_ANTIALIAS) != 0)
            raster |= D3D8_RASTER_CAPS_ANTIALIAS_EDGES;
        out->RasterCaps = raster;
        out->Caps2 = (caps9.Caps2 & D3D8_CAPS2_MASK) | D3D8_CAPS2_CAN_RENDER_WINDOWED;
    }

    void Rp9Identifier8FromIdentifier9(const D3DADAPTER_IDENTIFIER9& ident9, Rp9Identifier8* out)
    {
        memcpy(out->Driver, ident9.Driver, sizeof(out->Driver));
        memcpy(out->Description, ident9.Description, sizeof(out->Description));
        out->DriverVersion = ident9.DriverVersion;
        out->VendorId = ident9.VendorId;
        out->DeviceId = ident9.DeviceId;
        out->SubSysId = ident9.SubSysId;
        out->Revision = ident9.Revision;
        out->DeviceIdentifier = ident9.DeviceIdentifier;
        out->WHQLLevel = ident9.WHQLLevel;
    }

    // RP9-GAP: Direct3D 9 lists the display modes per format, so the mode indices differ from
    // those of Direct3D 8. The 16-bit modes come first.
    const D3DFORMAT RP9_MODE_FORMATS[2] = {D3DFMT_R5G6B5, D3DFMT_X8R8G8B8};
} // namespace

void Rp9Fdump(int flags, int line, const char* kind, const char* message,
              const char* file)
{
    g_Fdump(flags, FDUMP_FMT, file, line, kind, message);
}

// Helpers local to this file.
namespace
{
    // The value of the first record with this name CRC, or null.
    // Retail: 0x06d01000
    const char* MgsdbFindFlag(MgsdbDatabase* db, unsigned long crc)
    {
        const MgsdbRecordSet* set = db->GetRecords();
        for (size_t index = 0; index < set->Records.size(); ++index)
        {
            if (DACOM_CRC::GetCRC32(set->Records[index].Name.c_str()) == crc)
                return set->Records[index].Value.c_str();
        }
        return nullptr;
    }

    bool MgsdbHasFlag(MgsdbDatabase* db, const char* name)
    {
        return MgsdbFindFlag(db, DACOM_CRC::GetCRC32(name)) != nullptr;
    }

    // Uses a static buffer.
    // RP9-GAP: the text of unknown codes differs from Direct3D 8.
    char s_HrText[0x80];
    // Retail: 0x06d2b964
    const char* HrToText(HRESULT hr)
    {
        s_HrText[0] = '\0';
        const char* name = Rp9HrToString(hr);
        if (name != nullptr)
        {
            strncpy(s_HrText, name, sizeof(s_HrText) - 1);
            s_HrText[sizeof(s_HrText) - 1] = '\0';
        }
        return s_HrText;
    }
} // namespace

void FdumpHr(const char* format, HRESULT hr, int line, const char* file)
{
    char text[0x2000];
    _snprintf(text, sizeof(text), format, HrToText(hr));
    text[sizeof(text) - 1] = '\0';
    Rp9Fdump(FDUMP_WARNING, line, "WARNING", text, file);
}

void FdumpIBCreate(HRESULT hr, unsigned int bytes)
{
    char text[0x2000];
    _snprintf(text, sizeof(text), "couldnt create ib (err:%x) %d bytes ",
              (unsigned int)hr, (int)bytes);
    text[sizeof(text) - 1] = '\0';
    Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING", text, __FILE__);
}

// Retail: 0x06d01143
CDirectX9::CDirectX9()
    : m_CreateFlags(0), m_SwapFlags(0), m_D3D(nullptr), m_Device(nullptr),
      m_LockBufferSurf(nullptr), m_VidMem(0), m_VBPoolBytes(0), m_DeviceReady(0),
      m_FormatCatalogBegin(nullptr), m_FormatCatalogEnd(nullptr), m_FormatCatalogCap(nullptr),
      m_AdapterIndex(NO_ADAPTER), m_DeviceType(D3DDEVTYPE_HAL), m_DisplayPfIndex(0), m_BbPfIndex(0), m_Hwnd(nullptr),
      m_WindowX(0), m_WindowY(0), m_WindowW(0), m_WindowH(0), m_WindowOverride(nullptr),
      m_DepthRangeValid(0), m_ViewportRectValid(0), m_DeviceBaseVertex(0)
{
    // The stream cache starts as {0, 0, 0, NO_BASE_VERTEX, 0}.
    m_StreamCache.BaseVertex = NO_BASE_VERTEX;
    m_ScratchIB.Flags = D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY;
    m_DisplayPfIndex = PfIndex(0);
    m_BbPfIndex = PfIndex(0);
    m_LightManager.Initialize();
    m_RenderStates.Initialize();
}

CDirectX9::~CDirectX9()
{
    if (s_StageDefaultsOwner == this)
        s_StageDefaultsOwner = nullptr;
    ShutdownPipeline();
    ReleasePoolVbs();
    ClearFormatCatalog();
    delete[] m_FormatCatalogBegin;
    m_FormatCatalogBegin = nullptr;
    m_FormatCatalogEnd = nullptr;
    m_FormatCatalogCap = nullptr;
}

IDAComponent* CDirectX9::FindInterface(const char* iid)
{
    if (Iids::Equal(iid, IID_IRenderPipeline8B))
        return static_cast<IRenderPipeline*>(this);
    if (Iids::Equal(iid, IID_IVertexBufferManager))
        return static_cast<IVertexBufferManager*>(this);
    if (Iids::Equal(iid, IID_IRPDraw))
        return static_cast<IRPDraw*>(this);
    if (Iids::Equal(iid, IID_IRPIndexBuffer))
        return static_cast<IRPIndexBuffer*>(this);
    if (Iids::Equal(iid, IID_IRPVertexBuffer))
        return static_cast<IRPVertexBuffer*>(this);
    if (Iids::Equal(iid, IID_IGammaControl))
        return static_cast<IGammaControl*>(this);
    if (Iids::Equal(iid, IID_IRPTexture))
        return static_cast<IRPTexture*>(this);
    if (Iids::Equal(iid, IID_IAggregateComponent))
        return static_cast<IAggregateComponent*>(this);
    return nullptr;
}

// A non-empty desc->Value is strcpy'd into m_SectionName (unbounded), else "RenderPipeline".
// Retail: 0x06d01a06
Genresult CDirectX9::InitializeFromDescriptor(const AggregatedComponentDesc* desc)
{
    if (desc->Value != nullptr && desc->Value[0] != '\0')
        strcpy(m_SectionName, desc->Value);
    else
        strcpy(m_SectionName, RP9_DEFAULT_SECTION);
    Rp9Fdump(FDUMP_NOTICE, __LINE__, "NOTICE", m_SectionName, __FILE__);
    return GR_OK;
}

Genresult CDirectX9::NeedStartup(const char* message, const char* file, int line)
{
    if (m_AdapterIndex != NO_ADAPTER)
        return GR_OK;
    Rp9Fdump(FDUMP_WARNING, line, "WARNING", message, file);
    return GR_GENERIC;
}

Genresult CDirectX9::NeedBuffers(const char* message, const char* file, int line)
{
    if ((m_DeviceReady & DEVICE_READY_BUFFERS) != 0)
        return GR_OK;
    Rp9Fdump(FDUMP_WARNING, line, "WARNING", message, file);
    return GR_GENERIC;
}

Genresult CDirectX9::NeedDeviceLifetime(const char* message, const char* file, int line)
{
    if (m_Device != nullptr)
        return GR_OK;
    Rp9Fdump(FDUMP_WARNING, line, "WARNING", message, file);
    return GR_GENERIC;
}

// 0 means no WHQL check, as D3DENUM_NO_WHQL_LEVEL did in Direct3D 8.
void CDirectX9::ReadAdapterIdentifier8(UINT adapter, Rp9Identifier8* out)
{
    D3DADAPTER_IDENTIFIER9 ident9;
    memset(&ident9, 0, sizeof(ident9));
    m_D3D->GetAdapterIdentifier(adapter, 0, &ident9);
    Rp9Identifier8FromIdentifier9(ident9, out);
}

// Counts the modes of all RP9_MODE_FORMATS.
UINT CDirectX9::AdapterModeCount(UINT adapter)
{
    UINT count = 0;
    for (unsigned int format = 0; format < sizeof(RP9_MODE_FORMATS) / sizeof(RP9_MODE_FORMATS[0]);
         ++format)
        count += m_D3D->GetAdapterModeCount(adapter, RP9_MODE_FORMATS[format]);
    return count;
}

// The index runs over the modes of all RP9_MODE_FORMATS.
HRESULT CDirectX9::EnumAdapterMode(UINT adapter, UINT index, D3DDISPLAYMODE* out)
{
    UINT remaining = index;
    for (unsigned int format = 0; format < sizeof(RP9_MODE_FORMATS) / sizeof(RP9_MODE_FORMATS[0]);
         ++format)
    {
        const UINT count = m_D3D->GetAdapterModeCount(adapter, RP9_MODE_FORMATS[format]);
        if (remaining < count)
            return m_D3D->EnumAdapterModes(adapter, RP9_MODE_FORMATS[format], remaining, out);
        remaining -= count;
    }
    return D3DERR_INVALIDCALL;
}

void CDirectX9::EnumAdapters()
{
    const UINT count = m_D3D->GetAdapterCount();
    std::vector<Rp9Adapter>& adapters = m_Adapters;
    if (adapters.capacity() < count)
        adapters.reserve(count);
    for (UINT index = 0; index < count; ++index)
    {
        adapters.resize(index + 1);
        Rp9Adapter& adapter = adapters[index];
        ReadAdapterIdentifier8(index, &adapter.Identifier);
        m_D3D->GetAdapterDisplayMode(index, &adapter.DisplayMode);
        adapter.ModeCount = AdapterModeCount(index);
        adapter.Modes = new Rp9AdapterMode[adapter.ModeCount];
        for (unsigned long mode = 0; mode < adapter.ModeCount; ++mode)
        {
            adapter.Modes[mode].PfIndices[0] = PfIndex(0);
            adapter.Modes[mode].PfIndices[1] = PfIndex(0);
        }
        D3DCAPS9 caps9;
        memset(&caps9, 0, sizeof(caps9));
        m_D3D->GetDeviceCaps(index, (D3DDEVTYPE)(m_DeviceType), &caps9);
        Rp9Caps8FromCaps9(caps9, &adapter.Caps);
        adapter.CanRenderWindowed = adapter.Caps.Caps2 & D3D8_CAPS2_CAN_RENDER_WINDOWED;
    }
}

// In bytes, asked from DirectDraw 7.
// Retail: 0x06d2b6e0
unsigned long CDirectX9::QueryVidMem()
{
    static const GUID IID_DIRECT_DRAW7 = {
        0x15e65ec0, 0x3b9c, 0x11d2, {0xb9, 0x2f, 0x00, 0x60, 0x97, 0x97, 0xea, 0x5b}};
    static const GUID IID_DIRECT3D7 = {
        0xf5049e77, 0x4861, 0x11d2, {0xa4, 0x07, 0x00, 0xa0, 0xc9, 0x06, 0x29, 0xa8}};
    IDirectDraw7* draw = nullptr;
    IUnknown* direct3D7 = nullptr;
    HRESULT hr = DirectDrawCreateEx(nullptr, (void**)&draw, IID_DIRECT_DRAW7, nullptr);
    if (SUCCEEDED(hr))
        hr = draw->QueryInterface(IID_DIRECT3D7, (void**)&direct3D7);
    unsigned long best = 0;
    if (SUCCEEDED(hr))
    {
        const unsigned long masks[3] = {
            DDSCAPS_LOCALVIDMEM | DDSCAPS_VIDEOMEMORY | DDSCAPS_3DDEVICE | DDSCAPS_TEXTURE,
            DDSCAPS_LOCALVIDMEM | DDSCAPS_VIDEOMEMORY | DDSCAPS_TEXTURE,
            DDSCAPS_LOCALVIDMEM | DDSCAPS_VIDEOMEMORY | DDSCAPS_OFFSCREENPLAIN};
        for (int index = 0; index < 3; ++index)
        {
            DDSCAPS2 caps = {};
            caps.dwCaps = masks[index];
            unsigned long total = 0;
            unsigned long freeValue = 0;
            if (SUCCEEDED(draw->GetAvailableVidMem(&caps, &total, &freeValue)) && total != 0)
            {
                if (best == 0 || total < best)
                    best = total;
            }
        }
    }
    if (best != 0)
    {
        if (best < VIDMEM_SMALL_LIMIT + 1)
            best = (best + VIDMEM_SMALL_GRAIN - 1) & ~(VIDMEM_SMALL_GRAIN - 1);
        else if (best < VIDMEM_MEDIUM_LIMIT + 1)
            best = (best + VIDMEM_MEDIUM_GRAIN - 1) & ~(VIDMEM_MEDIUM_GRAIN - 1);
        else if (best <= VIDMEM_LARGEST)
            best = (best + VIDMEM_LARGE_GRAIN - 1) & ~(VIDMEM_LARGE_GRAIN - 1);
        else
            best = VIDMEM_LARGEST;
    }
    if (direct3D7 != nullptr)
        direct3D7->Release();
    if (draw != nullptr)
        draw->Release();
    return best;
}

// Helpers local to this file.
namespace
{
    void ForceRenderStateOff(Rp9PropertyMap& states, int id, const char* name, unsigned long defaultValue)
    {
        Rp9Property& state = states[id];
        state.Name = name;
        state.ID = id;
        state.DefaultValue = defaultValue;
        state.Value = 0;
        state.Enabled = true;
    }
} // namespace

void CDirectX9::ForcePipelineState(int id, unsigned long value)
{
    Rp9PipelineStateSlot& slot = m_PipelineStates[id];
    if (slot.FromProfile != 0)
    {
        slot.Overridden = 1;
        slot.Value = value;
    }
    slot.FromProfile = 0;
}

void CDirectX9::ApplyMgsdbFlags(MgsdbDatabase* db)
{
    const char* deviceName = db->GetDeviceName();
    const char* vendorName = db->GetVendorName();
    char text[0x2008];
    Rp9Fdump(FDUMP_NOTICE, __LINE__, "NOTICE",
             FormatFdumpText(text, "found d3d device %s %s", vendorName != nullptr ? vendorName : "???",
                        deviceName != nullptr ? deviceName : "???"), __FILE__);

    if (MgsdbHasFlag(db, "NoAlphaTest"))
    {
        Rp9Fdump(FDUMP_NOTICE, __LINE__, "NOTICE", "MGS: ALPHA TEST DISALED", __FILE__);
        ForceRenderStateOff(m_RenderStateMap, D3DRS_ALPHATESTENABLE, "ALPHATESTENABLE", 0);
        ForceRenderStateOff(m_RenderStateMap, D3DRS_ALPHAREF, "ALPHAREF", 0);
        ForceRenderStateOff(m_RenderStateMap, D3DRS_ALPHAFUNC, "ALPHAFUNC", D3DCMP_ALWAYS);
        m_RenderStates.DisableEntry(D3DRS_ALPHATESTENABLE);
        m_RenderStates.DisableEntry(D3DRS_ALPHAREF);
        m_RenderStates.DisableEntry(D3DRS_ALPHAFUNC);
    }
    if (MgsdbHasFlag(db, "NoTriLinear"))
    {
        Rp9Fdump(FDUMP_NOTICE, __LINE__, "NOTICE", "MGS: TRILINEAR FILTERING DISABLED", __FILE__);
        m_Ability[Render::DEVICE_ABILITY_TEXTURE_TRILINEAR] = 0;
    }
    if (MgsdbHasFlag(db, "DefaultBltNotFlip"))
    {
        Rp9Fdump(FDUMP_NOTICE, __LINE__, "NOTICE", "MGS: SCREEN FLIP DISABLED", __FILE__);
        ForcePipelineState(Render::PIPELINE_STATE_BROKEN_FLIP, 1);
    }
    if (MgsdbHasFlag(db, "NoParallelism"))
    {
        Rp9Fdump(FDUMP_NOTICE, __LINE__, "NOTICE", "MGS: PARALLELISM DISABLED", __FILE__);
        m_Ability[Render::DEVICE_ABILITY_NO_PARALLELISM] = 1;
    }
    if (MgsdbHasFlag(db, "Disable1600x1200"))
    {
        Rp9Fdump(FDUMP_NOTICE, __LINE__, "NOTICE", "MGS: 1600x1200 (and above) DISABLED", __FILE__);
        m_Ability[Render::DEVICE_ABILITY_BAD_MODE] = MGSDB_BAD_MODE_WIDTH;
    }
    if (MgsdbHasFlag(db, "Bad4444"))
    {
        Rp9Fdump(FDUMP_NOTICE, __LINE__, "NOTICE", "MGS: 4x4x4x4 TEXTURES DISABLED", __FILE__);
        m_Ability[Render::DEVICE_ABILITY_BAD4444] = 1;
    }
    if (MgsdbHasFlag(db, "LimitTextureSize"))
    {
        Rp9Fdump(FDUMP_NOTICE, __LINE__, "NOTICE", "MGS: LARGE TEXTURES DISABLED", __FILE__);
        if (m_Ability[Render::DEVICE_ABILITY_TEXTURE_MAX_WIDTH] > MGSDB_LIMITED_TEXTURE_SIZE)
            m_Ability[Render::DEVICE_ABILITY_TEXTURE_MAX_WIDTH] = MGSDB_LIMITED_TEXTURE_SIZE;
        if (m_Ability[Render::DEVICE_ABILITY_TEXTURE_MAX_HEIGHT] > MGSDB_LIMITED_TEXTURE_SIZE)
            m_Ability[Render::DEVICE_ABILITY_TEXTURE_MAX_HEIGHT] = MGSDB_LIMITED_TEXTURE_SIZE;
    }
    if (MgsdbHasFlag(db, "ForceSquareTextures"))
    {
        Rp9Fdump(FDUMP_NOTICE, __LINE__, "NOTICE", "MGS: NON-SQUARE TEXTURES DISABLED", __FILE__);
        m_Ability[Render::DEVICE_ABILITY_TEXTURE_SQUARE_ONLY] = 1;
    }
    if (MgsdbHasFlag(db, "Bad8888"))
    {
        Rp9Fdump(FDUMP_NOTICE, __LINE__, "NOTICE", "MGS: 32 BIT TEXTURES DISABLED", __FILE__);
        ForcePipelineState(Render::PIPELINE_STATE_TEXTURE_ALLOW32_BIT, 0);
    }
    if (MgsdbHasFlag(db, "FL_BAD_DXTN"))
    {
        Rp9Fdump(FDUMP_NOTICE, __LINE__, "NOTICE", "MGS: DTXN USAGE DISABLED", __FILE__);
        ForcePipelineState(Render::PIPELINE_STATE_TEXTURE_ALLOW_DXT, 0);
    }
    if (MgsdbHasFlag(db, "FL_BAD_MOD2X"))
    {
        Rp9Fdump(FDUMP_NOTICE, __LINE__, "NOTICE", "MGS: MOD2X USAGE DISABLED", __FILE__);
        ForcePipelineState(Render::PIPELINE_STATE_BROKEN_MOD2X, 1);
    }
    if (MgsdbHasFlag(db, "FL_BAD_ENVMAP"))
    {
        Rp9Fdump(FDUMP_NOTICE, __LINE__, "NOTICE", "MGS: ENVMAP USAGE DISABLED", __FILE__);
        m_Ability[Render::DEVICE_ABILITY_TEXTURE_CUBEMAPS] = 0;
    }
    if (MgsdbHasFlag(db, "FL_BAD_WFOG"))
    {
        Rp9Fdump(FDUMP_NOTICE, __LINE__, "NOTICE", "MGS: WFOG USAGE DISABLED", __FILE__);
        m_Ability[Render::DEVICE_ABILITY_FOG_W] = 0;
    }
    if (MgsdbHasFlag(db, "UnknownHardware"))
    {
        Rp9Fdump(FDUMP_NOTICE, __LINE__, "NOTICE", "MGS: Unknown hardware", __FILE__);
        m_Ability[Render::DEVICE_ABILITY_SUPPORT_LEVEL] = 1;
    }
    if (MgsdbHasFlag(db, "UnsupportedDriver"))
    {
        Rp9Fdump(FDUMP_NOTICE, __LINE__, "NOTICE", "MGS: Unsupported Driver", __FILE__);
        m_Ability[Render::DEVICE_ABILITY_SUPPORT_LEVEL] = 2;
    }
    if (MgsdbHasFlag(db, "UnsupportedHardware"))
    {
        Rp9Fdump(FDUMP_NOTICE, __LINE__, "NOTICE", "MGS: Unsupported hardware", __FILE__);
        m_Ability[Render::DEVICE_ABILITY_SUPPORT_LEVEL] = 3;
    }
}

// Abilities that the INI gives replace those of the device.
void CDirectX9::ApplyAbilityOverrides()
{
    Rp9PropertyMap& map = m_AbilityMap;
    for (Rp9PropertyMap::iterator it = map.begin(); it != map.end(); ++it)
    {
        if (it->second.Enabled)
            m_Ability[it->second.ID] = it->second.Value;
    }
}

// Order: device caps, hardware database, INI.
// Retail: 0x06d020ab
void CDirectX9::ApplyDeviceCaps(const Rp9Caps8* caps)
{
    memset(m_Ability, 0, sizeof(m_Ability));
    m_Ability[Render::DEVICE_ABILITY_VIDEO_MEMORY] = m_VidMem;
    // The two gamma abilities are tested in RasterCaps, not in Caps2 (see Render/Slots.h).
    m_Ability[Render::DEVICE_ABILITY_FULLSCREEN_GAMMA] = (caps->RasterCaps & D3DPRASTERCAPS_ANISOTROPY) != 0;
    m_Ability[Render::DEVICE_ABILITY_CALIBRATE_GAMMA] = (caps->RasterCaps & D3DPRASTERCAPS_WFOG) != 0;
    m_Ability[Render::DEVICE_ABILITY_GEOMETRY] = ((caps->DevCaps & D3DDEVCAPS_HWTRANSFORMANDLIGHT) != 0 &&
                   (caps->DevCaps & D3DDEVCAPS_DRAWPRIMITIVES2EX) != 0) ? 1 : 0;
    m_Ability[Render::DEVICE_ABILITY_FOG_VERTEX] = (caps->RasterCaps & D3DPRASTERCAPS_FOGVERTEX) != 0;
    m_Ability[Render::DEVICE_ABILITY_FOG_PIXEL] = (caps->RasterCaps & D3DPRASTERCAPS_FOGTABLE) != 0;
    m_Ability[Render::DEVICE_ABILITY_FOG_RANGE] = (caps->RasterCaps & D3DPRASTERCAPS_FOGRANGE) != 0;
    const bool wFog = (caps->RasterCaps & D3DPRASTERCAPS_WFOG) != 0;
    const bool zFog = (caps->RasterCaps & D3DPRASTERCAPS_ZFOG) != 0;
    const bool tnl = m_Ability[Render::DEVICE_ABILITY_GEOMETRY] != 0;
    bool useWFog = wFog;
    if (wFog && zFog && !tnl)
        useWFog = false;
    m_Ability[Render::DEVICE_ABILITY_FOG_W] = useWFog ? 1 : 0;
    m_Ability[Render::DEVICE_ABILITY_DEPTH_BIAS] = (caps->RasterCaps & D3D8_RASTER_CAPS_Z_BIAS) != 0;
    m_Ability[Render::DEVICE_ABILITY_RASTER_ANTIALIAS_EDGES] = (caps->RasterCaps & D3D8_RASTER_CAPS_ANTIALIAS_EDGES) != 0;
    m_Ability[Render::DEVICE_ABILITY_TEXTURE_CUBEMAPS] = ((caps->TextureCaps & D3DPTEXTURECAPS_CUBEMAP) != 0 &&
                   (caps->VertexProcessingCaps & D3DVTXPCAPS_TEXGEN) != 0 &&
                   m_Ability[Render::DEVICE_ABILITY_GEOMETRY] != 0)
                      ? 1
                      : 0;
    m_Ability[Render::DEVICE_ABILITY_TEXTURE_SQUARE_ONLY] = (caps->TextureCaps & D3DPTEXTURECAPS_SQUAREONLY) != 0;
    m_Ability[Render::DEVICE_ABILITY_TEXTURE_TRILINEAR] = (caps->TextureFilterCaps & D3DPTFILTERCAPS_MIPFLINEAR) != 0;
    m_Ability[Render::DEVICE_ABILITY_TEXTURE_MAX_WIDTH] =
        caps->MaxTextureWidth != 0 ? caps->MaxTextureWidth : DEFAULT_MAX_TEXTURE_SIZE;
    m_Ability[Render::DEVICE_ABILITY_TEXTURE_MAX_HEIGHT] =
        caps->MaxTextureHeight != 0 ? caps->MaxTextureHeight : DEFAULT_MAX_TEXTURE_SIZE;

    unsigned long stages = caps->MaxTextureBlendStages;
    if (stages >= Rp9DeviceStateCaches::STAGE_COUNT)
        stages = Rp9DeviceStateCaches::STAGE_COUNT - 1;
    Rp9PipelineStateSlot& stageSlot = m_PipelineStates[Render::PIPELINE_STATE_BROKEN_MULTITEXTURE];
    if (stageSlot.FromProfile != 0)
    {
        stageSlot.Overridden = 1;
        stageSlot.Value = stages;
    }

    if (m_MgsdbPath[0] != '\0')
    {
        MgsdbDatabase* db = MgsdbDatabase::Create();
        if (db != nullptr)
        {
            Rp9Identifier8 ident;
            ReadAdapterIdentifier8(m_AdapterIndex, &ident);
            if (db->Load(m_MgsdbPath, &ident, caps, 0, m_Ability[Render::DEVICE_ABILITY_VIDEO_MEMORY], 0))
                ApplyMgsdbFlags(db);
            db->Destroy();
        }
    }

    ApplyAbilityOverrides();
}

// Takes the format with the most stencil bits, then the most depth bits, that has no more than the
// wanted ones. wantedZ and wantedS receive its bits.
// Retail: 0x06d159ff
D3DFORMAT CDirectX9::PickDepthFormat(D3DFORMAT adapterFormat, D3DFORMAT backBufferFormat,
                                     int* wantedZ, int* wantedS)
{
    const DepthFormatRow* best = nullptr;
    int bestSDelta = 0;
    int bestZDelta = 0;
    for (unsigned int index = 0; index < sizeof(Z_TABLE) / sizeof(Z_TABLE[0]); ++index)
    {
        const DepthFormatRow* row = &Z_TABLE[index];
        const int zDelta = *wantedZ - row->ZBits;
        const int sDelta = *wantedS - row->StencilBits;
        if (sDelta < 0 || zDelta < 0)
            continue;
        if (best != nullptr && sDelta > bestSDelta)
            continue;
        if (FAILED(m_D3D->CheckDeviceFormat(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, adapterFormat,
                                            D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_SURFACE,
                                            row->Format)))
            continue;
        if (FAILED(m_D3D->CheckDepthStencilMatch(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, adapterFormat,
                                                 backBufferFormat, row->Format)))
            continue;
        if (best != nullptr && sDelta >= bestSDelta && zDelta >= bestZDelta)
            continue;
        best = row;
        bestSDelta = sDelta;
        bestZDelta = zDelta;
    }
    if (best == nullptr)
        return D3DFMT_UNKNOWN;
    *wantedZ = best->ZBits;
    *wantedS = best->StencilBits;
    return best->Format;
}

bool CDirectX9::CheckTextureFormat(unsigned int format, unsigned long usage, D3DRESOURCETYPE rType)
{
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING",
                 "check_texture_format() called outside of device lifetime", __FILE__);
        return true;
    }
    if (format == TEXTURE_FORMAT_UNKNOWN)
        return false;
    if (m_PipelineStates[Render::PIPELINE_STATE_TEXTURE_ALLOW8_BIT].Value == 0 && format == TEXTURE_FORMAT_P8)
        return false;
    // Formats below 16 bits are allowed only as P8 or as a compressed format.
    if (format != TEXTURE_FORMAT_P8 && PixelFormatBitsPerPixel(format) < 16 &&
        FormatClassKeyFromPfID(format) == 0)
        return false;
    if (m_PipelineStates[Render::PIPELINE_STATE_TEXTURE_ALLOW32_BIT].Value == 0 &&
        PixelFormatBitsPerPixel(format) > 31)
        return false;
    if (m_PipelineStates[Render::PIPELINE_STATE_TEXTURE_ALLOW_DXT].Value == 0 &&
        (int)format >= TEXTURE_FORMAT_DXT1 && (int)format <= TEXTURE_FORMAT_DXT5)
        return false;
    const unsigned int adapterFormat = PfToD3d(m_DisplayPfIndex);
    const unsigned int checkFormat = PfToD3d(format);
    const HRESULT hr = m_D3D->CheckDeviceFormat(m_AdapterIndex, (D3DDEVTYPE)(m_DeviceType),
                                               (D3DFORMAT)(adapterFormat), usage, rType,
                                               (D3DFORMAT)(checkFormat));
    return hr == D3D_OK;
}

// Retail: 0x06d04693
FormatClassNode* CDirectX9::FindFormatClass(unsigned int key)
{
    for (FormatClassNode* node = m_FormatCatalogBegin; node != m_FormatCatalogEnd; ++node)
    {
        if (node->Key == key)
            return node;
    }
    return nullptr;
}

FormatClassNode* CDirectX9::FindOrInsertFormatClass(unsigned int key)
{
    FormatClassNode* existing = FindFormatClass(key);
    if (existing != nullptr)
        return existing;
    const unsigned int count = (m_FormatCatalogBegin == nullptr)
        ? 0
        : (unsigned int)(m_FormatCatalogEnd - m_FormatCatalogBegin);
    const unsigned int spare = (unsigned int)(m_FormatCatalogCap - m_FormatCatalogEnd);
    if (spare < 1)
    {
        const unsigned int newCapacity = count + (count > 1 ? count : 1);
        FormatClassNode* newArray = new FormatClassNode[newCapacity];
        for (unsigned int index = 0; index < count; ++index)
            newArray[index] = m_FormatCatalogBegin[index];
        delete[] m_FormatCatalogBegin;
        m_FormatCatalogBegin = newArray;
        m_FormatCatalogEnd = newArray + count;
        m_FormatCatalogCap = newArray + newCapacity;
    }
    m_FormatCatalogEnd->Key = key;
    m_FormatCatalogEnd->Count = 0;
    m_FormatCatalogEnd->Values = nullptr;
    ++m_FormatCatalogEnd;
    return m_FormatCatalogBegin + count;
}

// Retail: 0x06d16530
void CDirectX9::ClearFormatClassCandidates(FormatClassNode* node)
{
    if (node == nullptr)
        return;
    delete[] node->Values;
    node->Values = nullptr;
    node->Count = 0;
}

void CDirectX9::ClearFormatCatalog()
{
    for (FormatClassNode* node = m_FormatCatalogBegin; node != m_FormatCatalogEnd; ++node)
        ClearFormatClassCandidates(node);
    m_FormatCatalogEnd = m_FormatCatalogBegin;
}

void CDirectX9::AppendFormatCandidate(FormatClassNode* node, unsigned int value)
{
    if (node == nullptr || value == 0)
        return;
    unsigned int* newValues = new (std::nothrow) unsigned int[node->Count + 1];
    if (newValues == nullptr)
        return;
    for (unsigned int index = 0; index < node->Count; ++index)
        newValues[index] = node->Values[index];
    newValues[node->Count] = value;
    delete[] node->Values;
    node->Values = newValues;
    node->Count += 1;
}

unsigned int CDirectX9::ResolvePixelFormatByComponents(unsigned int bpp, unsigned int rBits,
                                                       unsigned int gBits, unsigned int bBits,
                                                       unsigned int alphaBits)
{
    for (int id = TEXTURE_FORMAT_P8; id <= TEXTURE_FORMAT_X8R8G8B8; ++id)
    {
        const PixelFormatDesc* const d = PixelFormatGetDesc(id);
        if (d->Bpp == bpp && d->Red.Bits == rBits && d->Red.Bits == bBits && d->Green.Bits == gBits &&
            d->Alpha.Bits == alphaBits)
            return (unsigned int)d->ID;
    }
    return 0;
}

// 0 for an uncompressed format.
unsigned int CDirectX9::FormatClassKeyFromPfID(unsigned int pfID)
{
    const int signedValue = (int)pfID;
    if (signedValue <= TEXTURE_FORMAT_DXT1 - 1)
        return 0;
    if (signedValue < (int)PIXEL_FORMAT_ID_COUNT)
        return (unsigned int)PixelFormatGetD3DFormats()[pfID];
    return pfID;
}

void CDirectX9::AddDefaultFormatClasses()
{
    const unsigned int KEY_DAOP = MAKEFOURCC('D', 'A', 'O', 'P');
    const unsigned int KEY_DAOT = MAKEFOURCC('D', 'A', 'O', 'T');
    const unsigned int KEY_DAA1 = MAKEFOURCC('D', 'A', 'A', '1');
    const unsigned int KEY_DAA4 = MAKEFOURCC('D', 'A', 'A', '4');
    const unsigned int KEY_DAA8 = MAKEFOURCC('D', 'A', 'A', '8');
    const unsigned int KEY_DXT1 = D3DFMT_DXT1;
    const unsigned int KEY_DXT2 = D3DFMT_DXT2;
    const unsigned int KEY_DXT3 = D3DFMT_DXT3;
    const unsigned int KEY_DXT4 = D3DFMT_DXT4;
    const unsigned int KEY_DXT5 = D3DFMT_DXT5;

    FormatClassNode* node = FindOrInsertFormatClass(KEY_DAOP);
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(8, 0, 0, 0, 0));
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x10, 5, 6, 5, 0));
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x10, 5, 5, 5, 0));
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x10, 5, 5, 5, 1));
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x18, 8, 8, 8, 0));
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x20, 8, 8, 8, 8));

    node = FindOrInsertFormatClass(KEY_DAOT);
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x10, 5, 6, 5, 0));
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x10, 5, 5, 5, 0));
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x10, 5, 5, 5, 1));
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x18, 8, 8, 8, 0));
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x20, 8, 8, 8, 8));

    node = FindOrInsertFormatClass(KEY_DAA1);
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x10, 5, 5, 5, 1));
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x10, 4, 4, 4, 4));
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x20, 8, 8, 8, 8));

    node = FindOrInsertFormatClass(KEY_DAA4);
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x10, 4, 4, 4, 4));
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x20, 8, 8, 8, 8));
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x10, 5, 5, 5, 1));

    node = FindOrInsertFormatClass(KEY_DAA8);
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x20, 8, 8, 8, 8));
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x10, 4, 4, 4, 4));
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x10, 5, 5, 5, 1));

    node = FindOrInsertFormatClass(KEY_DXT1);
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x10, 5, 5, 5, 1));
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x10, 4, 4, 4, 4));

    node = FindOrInsertFormatClass(KEY_DXT2);
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x20, 8, 8, 8, 8));
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x10, 4, 4, 4, 4));

    node = FindOrInsertFormatClass(KEY_DXT3);
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x20, 8, 8, 8, 8));
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x10, 4, 4, 4, 4));

    node = FindOrInsertFormatClass(KEY_DXT4);
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x20, 8, 8, 8, 8));
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x10, 4, 4, 4, 4));

    node = FindOrInsertFormatClass(KEY_DXT5);
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x20, 8, 8, 8, 8));
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x10, 4, 4, 4, 4));
}

// Line format: KEY = bpp:r:g:b:a, bpp:r:g:b:a, ... The formats replace those of the class. A line
// that starts with "cle" removes all classes. The text after a semicolon is ignored.
void CDirectX9::ApplyFormatClassLine(char* line)
{
    char* semicolon = strchr(line, ';');
    if (semicolon != nullptr)
        *semicolon = '\0';
    char* cursor = line;
    while (*cursor != '\0' && (*cursor == ' ' || *cursor == '\t'))
        ++cursor;
    char* tokenStart = cursor;
    if (_strnicmp(cursor, "clear", 3) == 0)
    {
        ClearFormatCatalog();
        return;
    }
    unsigned int key = 0;
    memcpy(&key, tokenStart, sizeof(key));
    FormatClassNode* overrideNode = FindOrInsertFormatClass(key);
    if (overrideNode == nullptr)
        return;
    if (overrideNode->Count != 0)
        ClearFormatClassCandidates(overrideNode);
    while (*cursor != '\0' && *cursor != '=')
        ++cursor;
    // Also steps past the terminator when there is no '='; the caller's buffer has room for it.
    ++cursor;
    while (*cursor != '\0')
    {
        while (*cursor != '\0' && (*cursor == ' ' || *cursor == '\t'))
            ++cursor;
        char* valueStart = cursor;
        while (*cursor != '\0' && *cursor != ',')
            ++cursor;
        if (*cursor != '\0')
        {
            *cursor = '\0';
            ++cursor;
        }
        if (valueStart == cursor)
            continue;

        int bpp = 0, r = 0, g = 0, b = 0, a = 0;
        sscanf(valueStart, "%d:%d:%d:%d:%d", &bpp, &r, &g, &b, &a);
        AppendFormatCandidate(
            overrideNode,
            ResolvePixelFormatByComponents(
                (unsigned int)bpp, (unsigned int)r,
                (unsigned int)g, (unsigned int)b,
                (unsigned int)a));
    }
}

void CDirectX9::PopulateFormatCatalog()
{
    ClearFormatCatalog();

    AddDefaultFormatClasses();

    IProfileParser* parser = nullptr;
    if (DACOM_Acquire()->QueryInterface(IID_IProfileParser, (void**)(&parser)) >= 0)
    {
        void* section = parser->OpenSection("TextureFormatClasses", IProfileParser::OPEN_SECTION_FLAGS);
        if (section != nullptr)
        {
            // One more byte, because ApplyFormatClassLine reads one past the end of a line without
            // '='.
            char line[FORMAT_CLASS_LINE_SIZE + 1];
            line[FORMAT_CLASS_LINE_SIZE] = '\0';
            int lineIndex = 0;
            while (parser->ReadLine(section, lineIndex, line, FORMAT_CLASS_LINE_SIZE) != 0)
            {
                ++lineIndex;
                ApplyFormatClassLine(line);
            }
            parser->CloseSection(section);
        }
    }
    if (parser != nullptr)
    {
        parser->Release();
        parser = nullptr;
    }
}

void CDirectX9::FlushDrawState(IDirect3DDevice9* device)
{
    m_RenderStates.Flush(device);
    Rp9StreamCache& cache = m_StreamCache;
    bool streamDone = false;
    if ((cache.Flags.Dirty & STREAM_DIRTY_INDICES) != 0)
    {
        cache.Flags.Dirty = (unsigned char)(cache.Flags.Dirty & ~STREAM_DIRTY_INDICES);
        Rp9IB* ib = cache.IndexBuffer;
        IDirect3DIndexBuffer9* ibGPU = nullptr;
        if (ib != nullptr)
            ibGPU = ib->GPU;
        // Direct3D 9 takes the base vertex with the draw call instead.
        const HRESULT indicesHr = device->SetIndices(ibGPU);
        if (indicesHr >= 0)
            m_DeviceBaseVertex = (INT)cache.BaseVertex;
        if (indicesHr < 0)
        {
            FdumpHr("flush_indices: %s", indicesHr, __LINE__, __FILE__);
            streamDone = true;
        }
    }
    if (!streamDone && (cache.Flags.Dirty & STREAM_DIRTY_VERTEX_SOURCE) != 0)
    {
        cache.Flags.Dirty = (unsigned char)(cache.Flags.Dirty & ~STREAM_DIRTY_VERTEX_SOURCE);
        Rp9VB* vb = cache.VertexBuffer;
        IDirect3DVertexBuffer9* vbGPU = nullptr;
        unsigned long shader = 0;
        if (vb == nullptr)
        {
            shader = cache.Fvf;
        }
        else
        {
            vbGPU = vb->GPU;
            if (cache.Fvf != 0)
                shader = cache.Fvf;
            else
                shader = vb->Fvf;
        }
        bool shaderOk = true;
        if (shader != 0)
        {
            const HRESULT shaderHr = device->SetFVF(shader);
            if (shaderHr < 0)
            {
                FdumpHr("flush_vertex_shader: %s", shaderHr, __LINE__, __FILE__);
                shaderOk = false;
            }
        }
        if (shaderOk)
        {
            const HRESULT streamHr =
                device->SetStreamSource(0, vbGPU, 0, FvfStride(shader));
            if (streamHr < 0 && s_LogStreamSourceErrors)
                FdumpHr("flush_stream_source: %s", streamHr, __LINE__, __FILE__);
        }
    }
    m_Transforms.Projection.Commit(device, D3DTS_PROJECTION);
    m_Transforms.View.Commit(device, D3DTS_VIEW);
    m_Transforms.World.Commit(device, D3DTS_WORLD);
    m_LightManager.Flush(device);
}

void ReleaseIBGPU(Rp9IB* wrapper)
{
    if (wrapper->GPU == nullptr)
        return;
    if (wrapper->LockedBits != nullptr)
    {
        wrapper->LockedBits = nullptr;
        wrapper->GPU->Unlock();
    }
    wrapper->GPU->Release();
    wrapper->GPU = nullptr;
}

// Retail: 0x06d010cf
unsigned int CDirectX9::PrimCountFromVerts(unsigned long prim, unsigned int count)
{
    // Signed, so that a negative count gives no primitives.
    switch (prim)
    {
    case D3DPT_POINTLIST:
        return count;
    case D3DPT_LINELIST:
        return (unsigned int)((int)count / 2);
    case D3DPT_LINESTRIP:
        return count - 1;
    case D3DPT_TRIANGLELIST:
        return (unsigned int)((int)count / 3);
    case D3DPT_TRIANGLESTRIP:
        return count - 2;
    case D3DPT_TRIANGLEFAN:
        return count - 2;
    default:
        return 0;
    }
}

// The id 0xE gives the first three words of m_Ability.
// RP9-GAP: other ids have no slot. In RP8 they reached unrelated memory.
bool CDirectX9::PipelineStateWords(int id, unsigned long** outValue,
                                   unsigned long** outFromProfile, unsigned long** outOverridden)
{
    if (id >= 0 && id < (int)RP9_PIPELINE_STATE_COUNT)
    {
        *outValue = &m_PipelineStates[id].Value;
        *outFromProfile = &m_PipelineStates[id].FromProfile;
        *outOverridden = &m_PipelineStates[id].Overridden;
        return true;
    }
    if (id != (int)RP9_PIPELINE_STATE_COUNT)
        return false;

    *outValue = &m_Ability[0];
    *outFromProfile = &m_Ability[1];
    *outOverridden = &m_Ability[2];
    return true;
}

int CDirectX9::PipelineStateValue(int id)
{
    return (int)(m_PipelineStates[id].Value);
}

// The index of the first stage that must be disabled.
unsigned long CDirectX9::StageCount()
{
    return m_PipelineStates[Render::PIPELINE_STATE_BROKEN_MULTITEXTURE].Value;
}

// Helpers local to this file.
namespace
{
    // Retail: 0x06d15d10
    void Rp9NormalizeInPlace(Vector& vec)
    {
        const double length = std::sqrt((double)vec.x * vec.x +
                                        (double)vec.y * vec.y +
                                        (double)vec.z * vec.z);
        const float inverse = (float)(1.0 / length);
        vec.x = (float)((double)vec.x * inverse);
        vec.y = (float)((double)vec.y * inverse);
        vec.z = (float)((double)vec.z * inverse);
    }
} // namespace

void CDirectX9::MulZFlip12(Transform* out, const Transform* in)
{
    Transform zFlip;
    zFlip.rotation.e[0][0] = 1.0f;
    zFlip.rotation.e[0][1] = 0.0f;
    zFlip.rotation.e[0][2] = 0.0f;
    zFlip.rotation.e[1][0] = 0.0f;
    zFlip.rotation.e[1][1] = 1.0f;
    zFlip.rotation.e[1][2] = 0.0f;
    zFlip.rotation.e[2][0] = 0.0f;
    zFlip.rotation.e[2][1] = 0.0f;
    zFlip.rotation.e[2][2] = -1.0f;
    zFlip.translation = {0.0f, 0.0f, 0.0f};
    *out = MultiplyTransforms(zFlip, *in);
}

void CDirectX9::ApplyIdentityTransforms()
{
    const Transform identity12 = {Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f),
                                  {0.0f, 0.0f, 0.0f}};
    const bool viewspaceLightsOff =
        m_PipelineStates[Render::PIPELINE_STATE_VIEWSPACE_LIGHTS].Value == 0;
    struct IdentityStep
    {
        Rp9TransformCache* Cache;
        bool Flip;
        D3DTRANSFORMSTATETYPE Type;
    };
    const IdentityStep steps[3] = {
        {&m_Transforms.View, viewspaceLightsOff, D3DTS_VIEW},
        {&m_Transforms.World, !viewspaceLightsOff, D3DTS_WORLD},
        {&m_Transforms.Projection, false, D3DTS_PROJECTION},
    };
    for (int index = 0; index < 3; ++index)
    {
        Rp9TransformCache& block = *steps[index].Cache;
        if (steps[index].Flip)
        {
            Transform flipped;
            MulZFlip12(&flipped, &identity12);
            block.StoreAffine(&flipped);
        }
        else
            block.StoreAffine(&identity12);
        block.ClearCommitted();
        block.Commit(m_Device, steps[index].Type);
        block.MarkApplied();
    }
}

void CDirectX9::ApplyDeviceViewport()
{
    m_DepthRangeValid = 0;
    m_ViewportRectValid = 0;
    m_ViewportCache.X = 0;
    m_ViewportCache.Y = 0;
    m_ViewportCache.Width = (DWORD)m_Mode.Width;
    m_ViewportCache.Height = (DWORD)m_Mode.Height;
    HRESULT hr = m_Device->SetViewport(&m_ViewportCache);
    if (hr >= 0)
        m_ViewportRectValid = 0;
    if (hr < 0)
        FdumpHr("set_viewport: %s", hr, __LINE__, __FILE__);

    m_ViewportCache.MinZ = 0.f;
    m_ViewportCache.MaxZ = 1.f;
    hr = m_Device->SetViewport(&m_ViewportCache);
    if (hr >= 0)
        m_DepthRangeValid = 0;
}

void CDirectX9::ApplyDefaultRenderStates()
{
    m_RenderStates.ResetGeneration();
    Rp9PropertyMap& states = m_RenderStateMap;
    for (Rp9PropertyMap::iterator it = states.begin(); it != states.end(); ++it)
    {
        if (it->second.Enabled)
            m_RenderStates.Apply(m_Device, (unsigned int)it->second.ID,
                         it->second.Value);
    }
}

void CDirectX9::ApplyDefaultTextureStages()
{
    D3DCAPS9 caps9;
    memset(&caps9, 0, sizeof(caps9));
    s_DeviceFilterCapsKnown = m_Device->GetDeviceCaps(&caps9) >= 0;
    s_DeviceTextureFilterCaps = caps9.TextureFilterCaps;
    s_DeviceMaxAnisotropy = caps9.MaxAnisotropy >= 1 ? caps9.MaxAnisotropy : 1;

    const Transform identity12 = {Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f),
                                  {0.0f, 0.0f, 0.0f}};
    const unsigned long stages = StageCount();
    for (unsigned long stage = 0; stage <= stages; ++stage)
    {
        Rp9TextureBinding& cache = m_DeviceStates.TextureBindings[stage];
        cache.Valid = false;
        cache.Handle = nullptr;
        const HRESULT textureHr = m_Device->SetTexture(stage, nullptr);
        if (textureHr >= 0)
        {
            cache.Handle = nullptr;
            cache.Valid = true;
        }

        Rp9TransformCache& textureTransform = m_DeviceStates.TextureTransforms[stage];
        textureTransform.StoreAffine(&identity12);
        textureTransform.Commit(m_Device,
                           (D3DTRANSFORMSTATETYPE)(D3DTS_TEXTURE0 + stage));
        textureTransform.MarkApplied();

        Rp9PropertyMap& states = m_StageStateMaps[stage];
        for (Rp9PropertyMap::iterator it = states.begin(); it != states.end(); ++it)
        {
            const Rp9Property& state = it->second;
            if (!state.Enabled)
                continue;
            Rp9TextureStageState& tss = m_DeviceStates.TextureStates[stage][state.ID];
            tss.Valid = false;
            const unsigned long value = StageStateDefault(state);
            const HRESULT hr = Rp9SetStageState(m_Device, stage, (unsigned long)state.ID, value);
            tss.Valid = hr >= 0;
            if (tss.Valid)
                tss.Value = value;
        }
    }
    s_StageDefaultsOwner = this;
}

void CDirectX9::ApplyPostDeviceHelpers()
{
    ApplyDefaultRenderStates();
    ApplyDefaultTextureStages();
    ApplyIdentityTransforms();
    PopulateFormatCatalog();
    ApplyDeviceViewport();
    // The light data is sent again to the new device.
    m_LightManager.Reset();
    m_StreamCache.Reset();
    m_DeviceBaseVertex = 0;
}

// Needed before the texture is released or updated.
void CDirectX9::UnbindTextureHandle(RpTextureHandle* handle)
{
    for (unsigned int stage = 0; stage < Rp9DeviceStateCaches::STAGE_COUNT; ++stage)
    {
        Rp9TextureBinding& cache = m_DeviceStates.TextureBindings[stage];
        if (!cache.Valid)
        {
            cache.Valid = true;
            cache.Handle = nullptr;
        }
        if (cache.Handle != handle)
            continue;

        if (cache.Valid && cache.Handle == nullptr)
            continue;
        const HRESULT hr = m_Device->SetTexture(stage, nullptr);
        if (hr >= 0)
        {
            cache.Handle = nullptr;
            cache.Valid = true;
        }
    }
}

unsigned int CDirectX9::PfIndex(unsigned int format)
{
    return (unsigned int)PixelFormatFromD3D(format);
}

// Retail: 0x06d5cbb0
unsigned int CDirectX9::PfToD3d(unsigned int format)
{
    if (format < PIXEL_FORMAT_ID_COUNT)
        return (unsigned int)PixelFormatGetD3DFormats()[format];
    {
        char text[0x2000];
        _snprintf(text, sizeof(text), "pf_to_d3d: unknown pfenum passed (%x)", format);
        text[sizeof(text) - 1] = '\0';
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING", text, __FILE__);
    }
    return (unsigned int)PixelFormatGetD3DFormats()[0];
}

// Retail: 0x06d01c68
Genresult DACOM_API CDirectX9::Initialize()
{
    FillPropertyMap(&m_PropertyMap, PIPELINE_PROPERTIES,
                    sizeof(PIPELINE_PROPERTIES) / sizeof(PIPELINE_PROPERTIES[0]), true);
    FillPropertyMap(&m_AbilityMap, ABILITY_PROPERTIES,
                    sizeof(ABILITY_PROPERTIES) / sizeof(ABILITY_PROPERTIES[0]), true);
    FillPropertyMap(&m_RenderStateMap, RENDER_STATE_PROPERTIES,
                    sizeof(RENDER_STATE_PROPERTIES) / sizeof(RENDER_STATE_PROPERTIES[0]), true);
    // The second call also covers stage 0, so every stage starts disabled.
    FillStageStateMap(&m_StageStateMaps[0], true);
    for (unsigned int stage = 0; stage < Rp9DeviceStateCaches::STAGE_COUNT; ++stage)
        FillStageStateMap(&m_StageStateMaps[stage], false);
    return GR_OK;
}

// Reads the INI section. CreateBuffers creates the device.
// Retail: 0x06d05da0
Genresult DACOM_API CDirectX9::Startup(const char* sectionName)
{
    m_D3D = Direct3DCreate9(D3D_SDK_VERSION);
    if (m_D3D == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING", "DX8RP: startup: couldnt create directx8 device", __FILE__);
        return GR_GENERIC;
    }
    if (sectionName == nullptr)
        sectionName = m_SectionName;

    strncpy_s(m_MgsdbPath, ReadProfileString(sectionName, "MGSDB", "").c_str(), _TRUNCATE);

    EnumAdapters();

    // [Graphics] adapter of decomp_extended.ini; an adapter that does not exist becomes 0.
    m_AdapterIndex = s_AdapterIndex < m_Adapters.size() ? s_AdapterIndex : 0;
    s_AdapterMonitor = m_D3D->GetAdapterMonitor(m_AdapterIndex);
    m_DeviceType = D3DDEVTYPE_HAL;
    m_CreateFlags = 0;
    // Without FPU_PRESERVE, CreateDevice sets the thread's x87 precision to 24 bits.
    if (ReadProfileUnsigned(sectionName, "FPU_PRESERVE", 0) != 0)
        m_CreateFlags |= D3DCREATE_FPU_PRESERVE;
    if (ReadProfileUnsigned(sectionName, "MULTITHREADED", 0) != 0)
        m_CreateFlags |= D3DCREATE_MULTITHREADED;
    if (ReadProfileUnsigned(sectionName, "PUREDEVICE", 0) != 0)
        m_CreateFlags |= D3DCREATE_PUREDEVICE;
    // HARDWARE_VERTEXPROCESSING is the default, so the key is not read.
    if (ReadProfileUnsigned(sectionName, "SOFTWARE_VERTEXPROCESSING", 0) != 0)
        m_CreateFlags |= D3DCREATE_SOFTWARE_VERTEXPROCESSING;
    else if (ReadProfileUnsigned(sectionName, "MIXED_VERTEXPROCESSING", 0) != 0)
        m_CreateFlags |= D3DCREATE_MIXED_VERTEXPROCESSING;
    else
        m_CreateFlags |= D3DCREATE_HARDWARE_VERTEXPROCESSING;

    // The key in the stock dacom.ini is misspelled ("LOCAKABLE_BACKBUFFER") and has no effect.
    m_SwapFlags = 0;
    if (ReadProfileUnsigned(sectionName, "LOCKABLE_BACKBUFFER", 0) != 0)
        m_SwapFlags |= SWAP_FLAG_LOCKABLE_BACKBUFFER;
    if (ReadProfileUnsigned(sectionName, "USE_SYSLOCK", 0) != 0)
        m_SwapFlags |= SWAP_FLAG_USE_SYSLOCK;
    if (ReadProfileUnsigned(sectionName, "HANDLE_SWAPLOSS", 1) != 0)
        m_SwapFlags |= SWAP_FLAG_HANDLE_SWAP_LOSS;

    Rp9PropertyMap& properties = m_PropertyMap;
    for (Rp9PropertyMap::iterator it = properties.begin(); it != properties.end(); ++it)
    {
        Rp9Property& property = it->second;
        if (!property.Enabled)
            continue;
        property.Value = ReadProfileUnsigned(sectionName, property.Name, property.DefaultValue);
        Rp9PipelineStateSlot& slot = m_PipelineStates[property.ID];
        slot.FromProfile = 1;
        slot.Overridden = 1;
        slot.Value = property.Value;
    }

    Rp9PropertyMap& abilities = m_AbilityMap;
    for (Rp9PropertyMap::iterator it = abilities.begin(); it != abilities.end(); ++it)
    {
        Rp9Property& ability = it->second;
        if (ProfileHasKey(sectionName, ability.Name))
        {
            ability.Enabled = true;
            ability.Value = ReadProfileUnsigned(sectionName, ability.Name, ability.DefaultValue);
        }
    }

    Rp9PropertyMap& renderStates = m_RenderStateMap;
    for (Rp9PropertyMap::iterator it = renderStates.begin(); it != renderStates.end(); ++it)
    {
        Rp9Property& state = it->second;
        if (state.Enabled)
            state.Value = ReadProfileUnsigned(sectionName, state.Name, state.DefaultValue);
    }

    m_VidMem = QueryVidMem();
    // When the call fails, the caps are zero.
    D3DCAPS9 caps9;
    memset(&caps9, 0, sizeof(caps9));
    m_D3D->GetDeviceCaps(m_AdapterIndex, (D3DDEVTYPE)(m_DeviceType), &caps9);
    s_MaxActiveLights = caps9.MaxActiveLights;
    Rp9Caps8 caps;
    Rp9Caps8FromCaps9(caps9, &caps);
    ApplyDeviceCaps(&caps);
    return GR_OK;
}

// Retail: 0x06d07aa8
Genresult DACOM_API CDirectX9::ShutdownPipeline()
{
    DestroyGPUResources();
    std::vector<Rp9Adapter>& adapters = m_Adapters;
    for (std::vector<Rp9Adapter>::iterator it = adapters.begin(); it != adapters.end(); ++it)
    {
        delete[] it->Modes;
        it->Modes = nullptr;
    }
    adapters.resize(0);
    m_WindowGamma.ReleaseDeviceObjects();
    if (m_Device != nullptr)
    {
        m_Device->Release();
        m_Device = nullptr;
    }
    if (m_D3D != nullptr)
    {
        m_D3D->Release();
        m_D3D = nullptr;
    }
    return GR_OK;
}

// Has an effect only on a state that has a default.
// Retail: 0x06d081c2
Genresult DACOM_API CDirectX9::SetPipelineState(int id, int value)
{
    unsigned long* slotValue = nullptr;
    unsigned long* slotHasDefault = nullptr;
    unsigned long* slotOverridden = nullptr;
    if (!PipelineStateWords(id, &slotValue, &slotHasDefault, &slotOverridden))
        return GR_OK;
    const bool changed = !(*slotOverridden != 0 && (int)(*slotValue) == value);
    if (changed && *slotHasDefault != 0)
    {
        *slotOverridden = 1;
        *slotValue = (unsigned long)value;
    }
    return GR_OK;
}

// Retail: 0x06d0823e
Genresult DACOM_API CDirectX9::GetPipelineState(int id, int* out)
{
    // An unknown id leaves *out unchanged and is no error.
    const Genresult ready =
        NeedStartup("get_pipeline_state() called outside of startup/shutdown", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    if (id < 0 || id > (int)RP9_PIPELINE_STATE_COUNT)
        return GR_OK;

    unsigned long* slotValue = nullptr;
    unsigned long* slotHasDefault = nullptr;
    unsigned long* slotOverridden = nullptr;
    PipelineStateWords(id, &slotValue, &slotHasDefault, &slotOverridden);
    *out = (int)(*slotValue);
    return GR_OK;
}

// The mode array in the result belongs to the pipeline and is freed by ShutdownPipeline.
// Retail: 0x06d082d1
Genresult DACOM_API CDirectX9::GetDeviceInfo(Rp9Adapter* adapterOut)
{
    const Genresult ready =
        NeedStartup("get_device_info() called outside of startup/shutdown", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    const std::vector<Rp9Adapter>& adapters = m_Adapters;
    const unsigned long count = (unsigned long)(adapters.size());
    if (m_AdapterIndex >= count)
        return GR_GENERIC;
    *adapterOut = adapters[m_AdapterIndex];
    return GR_OK;
}

// Retail: 0x06d083d2
Genresult DACOM_API CDirectX9::QueryDeviceAbility(unsigned int index, unsigned long* out)
{
    const Genresult ready =
        NeedStartup("query_device_ability() called outside of startup/shutdown", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    if (index > RP9_ABILITY_COUNT || out == nullptr)
        return GR_INVALID_PARMS;
    if (index < RP9_ABILITY_COUNT)
        *out = m_Ability[index];
    else
        *out = m_RenderStates.GetEntries()[0].Cached;
    return GR_OK;
}

// Retail: 0x06d08461
Genresult DACOM_API CDirectX9::GetDisplayModeCount(unsigned int* out)
{
    const Genresult ready =
        NeedStartup("get_display_mode() called outside of startup/shutdown", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    *out = AdapterModeCount(m_AdapterIndex);
    return GR_OK;
}

// The record is written also when the mode is rejected.
Genresult DACOM_API CDirectX9::GetDisplayModeEnum(unsigned int index, PipelineDisplayMode* out)
{
    const Genresult ready =
        NeedStartup("get_display_mode() called outside of startup/shutdown", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    D3DDISPLAYMODE display;
    const HRESULT hr = EnumAdapterMode(m_AdapterIndex, index, &display);
    if (hr < 0)
    {
        FdumpHr("get_display_mode: %s", hr, __LINE__, __FILE__);
        return (Genresult)(hr);
    }
    out->Index = index;
    out->Width = (int)display.Width;
    out->Height = (int)display.Height;
    out->RefreshRate = (int)display.RefreshRate;
    out->Format = (int)PfIndex((unsigned int)display.Format);
    if (m_Ability[Render::DEVICE_ABILITY_BAD_MODE] != 0 &&
        display.Width >= m_Ability[Render::DEVICE_ABILITY_BAD_MODE])
        return GR_NOT_FOUND;
    return GR_OK;
}

// Takes the first match; the refresh rate is not compared.
Genresult DACOM_API CDirectX9::SelectMode(const RenderMode* mode, unsigned int* outIndex)
{
    const Genresult ready = NeedStartup("select_mode() called outside of startup/shutdown", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    const RenderMode* desc = mode;
    const UINT count = AdapterModeCount(m_AdapterIndex);
    int found = -1;
    UINT index = 0;
    for (; index < count; ++index)
    {
        D3DDISPLAYMODE display;
        memset(&display, 0, sizeof(display));
        EnumAdapterMode(m_AdapterIndex, index, &display);
        const unsigned int pfID = PfIndex((unsigned int)display.Format);
        if ((int)display.Width != desc->Width || (int)display.Height != desc->Height)
            continue;
        if ((int)(PixelFormatBitsPerPixel(pfID)) != desc->ColorBpp)
            continue;
        if (m_Ability[Render::DEVICE_ABILITY_BAD_MODE] != 0 && display.Width >= m_Ability[Render::DEVICE_ABILITY_BAD_MODE])
            continue;
        found = (int)index;
        break;
    }
    if (found < 0)
        return GR_GENERIC;
    *outIndex = (unsigned int)found;
    return GR_OK;
}

// The display's format for -1 or its own bit count, otherwise the first render target format with
// these bits. D3DFMT_UNKNOWN when there is none.
D3DFORMAT CDirectX9::PickBackBufferFormat(D3DFORMAT displayFormat, int bits)
{
    if (bits == -1 || bits == (int)(PixelFormatBitsPerPixel(PfIndex((unsigned int)displayFormat))))
        return displayFormat;
    for (int pf = 0; pf < TEXTURE_FORMAT_X8R8G8B8 + 1; ++pf)
    {
        if ((int)(PixelFormatBitsPerPixel((unsigned int)pf)) != bits)
            continue;
        const D3DFORMAT candidate = (D3DFORMAT)(PfToD3d((unsigned int)pf));
        if (m_D3D->CheckDeviceFormat(m_AdapterIndex, (D3DDEVTYPE)(m_DeviceType), displayFormat,
                                     D3DUSAGE_RENDERTARGET, D3DRTYPE_SURFACE, candidate) >= 0)
            return candidate;
    }
    return D3DFMT_UNKNOWN;
}

void CDirectX9::SetSwapParameters(const RenderMode* desc, D3DPRESENT_PARAMETERS* present)
{
    // The values are first those of Direct3D 8 and are translated at the end.
    const int interval = s_VSync ? desc->Interval : 0;
    const unsigned long bltNotFlip = m_PipelineStates[Render::PIPELINE_STATE_BROKEN_FLIP].Value;
    BOOL windowed = TRUE;
    UINT backBufferCount = 1;
    UINT presentInterval = 0;
    DWORD swapEffect = D3DSWAPEFFECT_FORCE_DWORD;
    if (desc->Fullscreen == 0)
    {
        if (desc->SwapFlip && bltNotFlip == 0 && interval != 0)
            swapEffect = D3D8_SWAP_EFFECT_COPY_VSYNC;
        else
            swapEffect = D3DSWAPEFFECT_COPY;
    }
    else
    {
        windowed = FALSE;
        if (desc->SwapFlip && bltNotFlip == 0)
        {
            backBufferCount = (UINT)(desc->BufferCount - 1);
            swapEffect = D3DSWAPEFFECT_FLIP;
        }
        else if (interval == 0)
            swapEffect = D3DSWAPEFFECT_COPY;
        else
            swapEffect = D3D8_SWAP_EFFECT_COPY_VSYNC;
        switch ((unsigned int)interval)
        {
        case 0:
            presentInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
            break;
        case 1:
            presentInterval = D3DPRESENT_INTERVAL_ONE;
            break;
        case 2:
            presentInterval = D3DPRESENT_INTERVAL_TWO;
            break;
        case 3:
            presentInterval = D3DPRESENT_INTERVAL_THREE;
            break;
        case 4:
            presentInterval = D3DPRESENT_INTERVAL_FOUR;
            break;
        default:
            break;
        }
    }
    // Direct3D 9 has no COPY_VSYNC; it becomes COPY with an interval. A COPY in a window presents
    // at once, as in Direct3D 8; the default interval would wait for the vertical blank.
    D3DSWAPEFFECT swapEffect9 = (D3DSWAPEFFECT)(swapEffect);
    UINT presentInterval9 = presentInterval;
    if (windowed != FALSE)
    {
        if (swapEffect == D3D8_SWAP_EFFECT_COPY_VSYNC)
        {
            swapEffect9 = D3DSWAPEFFECT_COPY;
            presentInterval9 = D3DPRESENT_INTERVAL_ONE;
        }
        else
            presentInterval9 = D3DPRESENT_INTERVAL_IMMEDIATE;
    }
    else if (swapEffect == D3D8_SWAP_EFFECT_COPY_VSYNC)
        swapEffect9 = D3DSWAPEFFECT_COPY;
    present->Windowed = windowed;
    present->BackBufferCount = backBufferCount;
    present->SwapEffect = swapEffect9;
    present->PresentationInterval = presentInterval9;
}

// The highest count that the adapter offers, at most s_MultiSampleCount.
D3DMULTISAMPLE_TYPE CDirectX9::PickMultiSampleType(D3DFORMAT backBuffer, D3DFORMAT depth, BOOL windowed)
{
    if (s_MultiSampleCount < D3DMULTISAMPLE_2_SAMPLES ||
        (m_SwapFlags & SWAP_FLAG_LOCKABLE_BACKBUFFER) != 0)
        return D3DMULTISAMPLE_NONE;
    for (unsigned long count = s_MultiSampleCount; count >= D3DMULTISAMPLE_2_SAMPLES; --count)
    {
        const D3DMULTISAMPLE_TYPE candidate = (D3DMULTISAMPLE_TYPE)count;
        if (m_D3D->CheckDeviceMultiSampleType(m_AdapterIndex, (D3DDEVTYPE)(m_DeviceType),
                                              backBuffer, windowed, candidate, nullptr) < 0 ||
            m_D3D->CheckDeviceMultiSampleType(m_AdapterIndex, (D3DDEVTYPE)(m_DeviceType),
                                              depth, windowed, candidate, nullptr) < 0)
            continue;
        if (count != s_MultiSampleCount)
            g_Fdump(FDUMP_WARNING,
                    "RP9: %lu samples per pixel are not available for this display mode; "
                    "%lu are used\n",
                    s_MultiSampleCount, count);
        return candidate;
    }
    g_Fdump(FDUMP_WARNING,
            "RP9: %lu samples per pixel are not available for this display mode; the "
            "picture is drawn without multisampling\n",
            s_MultiSampleCount);
    return D3DMULTISAMPLE_NONE;
}

HRESULT CDirectX9::OpenDevice(HWND hwnd, D3DPRESENT_PARAMETERS* present)
{
    HRESULT hr = D3D_OK;
    // When the device cannot be created, try again with software vertex processing.
    HWND focus = GetAncestor(hwnd, GA_ROOT);
    for (;;)
    {
        hr = m_D3D->CreateDevice(m_AdapterIndex, (D3DDEVTYPE)(m_DeviceType), focus,
                                m_CreateFlags, present, &m_Device);
        if (hr >= 0 ||
            (m_CreateFlags & (D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_MIXED_VERTEXPROCESSING)) == 0)
            break;
        m_CreateFlags = (m_CreateFlags & ~(D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_MIXED_VERTEXPROCESSING)) |
                       D3DCREATE_SOFTWARE_VERTEXPROCESSING;
    }
    if (hr < 0)
    {
        FdumpHr("create_device: %s", hr, __LINE__, __FILE__);
        return hr;
    }
    D3DCAPS9 caps9;
    memset(&caps9, 0, sizeof(caps9));
    hr = m_Device->GetDeviceCaps(&caps9);
    if (hr < 0)
    {
        FdumpHr("create_device_caps: %s", hr, __LINE__, __FILE__);
        return hr;
    }
    Rp9Caps8 caps;
    Rp9Caps8FromCaps9(caps9, &caps);
    ApplyDeviceCaps(&caps);
    return hr;
}

HRESULT CDirectX9::CreateScratchIndexBuffer()
{
    Rp9IB* scratchWrapper = &m_ScratchIB;
    ReleaseIBGPU(scratchWrapper);
    scratchWrapper->Capacity = SCRATCH_IB_INDEX_COUNT;
    scratchWrapper->Cursor = 0;
    const HRESULT hr = m_Device->CreateIndexBuffer(SCRATCH_IB_INDEX_COUNT * sizeof(unsigned short),
                                    scratchWrapper->Flags, D3DFMT_INDEX16, D3DPOOL_DEFAULT,
                                    &scratchWrapper->GPU, nullptr);
    if (hr < 0)
    {
        FdumpIBCreate(hr, SCRATCH_IB_INDEX_COUNT * sizeof(unsigned short));
        FdumpHr("create_buffers_index_create: %s", hr, __LINE__, __FILE__);
    }
    return hr;
}

// Creates or resets the device. Fails while the device is lost.
// Retail: 0x06d08811
Genresult DACOM_API CDirectX9::CreateBuffers(HWND hwnd, const RenderMode* mode, RenderMode* outMode)
{
    const Genresult ready =
        NeedStartup("create_buffers() called outside of startup/shutdown", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    const RenderMode* desc = mode;
    if (m_Device != nullptr &&
        m_Device->TestCooperativeLevel() == D3DERR_DEVICELOST)
        return GR_GENERIC;
    DestroyGPUResources();
    D3DFORMAT backBuffer = D3DFMT_UNKNOWN;
    int modeIndex = -1;
    D3DDISPLAYMODE display;
    HRESULT hr = m_D3D->GetAdapterDisplayMode(m_AdapterIndex, &display);
    if (hr < 0)
    {
        FdumpHr("create_buffers_select_mode: %s", hr, __LINE__, __FILE__);
        return (Genresult)(hr);
    }
    // A negative ModeIndex means: search for a mode with the wanted size and colour depth.
    if (desc->Fullscreen != 0)
    {
        modeIndex = desc->ModeIndex;
        if (modeIndex < 0)
        {
            RenderMode wanted = *desc;
            if (desc->ColorBpp == -1)
                wanted.ColorBpp = (int)(PixelFormatBitsPerPixel(PfIndex(
                    (unsigned int)display.Format)));
            unsigned int selected = 0;
            hr = (HRESULT)(SelectMode(&wanted, &selected));
            if (hr < 0)
            {
                FdumpHr("create_buffers_select_mode: %s", hr, __LINE__, __FILE__);
                return (Genresult)(hr);
            }
            modeIndex = (int)selected;
            hr = EnumAdapterMode(m_AdapterIndex, (UINT)modeIndex, &display);
            if (hr < 0)
            {
                FdumpHr("create_buffers_select_mode: %s", hr, __LINE__, __FILE__);
                return (Genresult)(hr);
            }
            backBuffer = display.Format;
        }
        else
        {
            hr = EnumAdapterMode(m_AdapterIndex, (UINT)modeIndex, &display);
            if (hr < 0)
            {
                FdumpHr("create_buffers_select_mode: %s", hr, __LINE__, __FILE__);
                return (Genresult)(hr);
            }
        }
    }
    const unsigned int displayPf = PfIndex((unsigned int)display.Format);
    if (backBuffer == D3DFMT_UNKNOWN)
        backBuffer = PickBackBufferFormat(display.Format, desc->ColorBpp);
    if (backBuffer == D3DFMT_UNKNOWN)
        return GR_GENERIC;
    // -1 means as many depth bits as colour bits.
    int wantedZ = desc->DepthBpp;
    if (wantedZ == -1)
        wantedZ = (int)(PixelFormatBitsPerPixel(PfIndex((unsigned int)backBuffer)));
    int wantedS = desc->StencilBpp;
    const D3DFORMAT depth = PickDepthFormat(display.Format, backBuffer, &wantedZ, &wantedS);
    if (depth == D3DFMT_UNKNOWN)
        return GR_GENERIC;

    D3DPRESENT_PARAMETERS present;
    memset(&present, 0, sizeof(present));
    present.BackBufferWidth = (UINT)desc->Width;
    present.BackBufferHeight = (UINT)desc->Height;
    present.BackBufferFormat = backBuffer;
    SetSwapParameters(desc, &present);
    present.MultiSampleType = PickMultiSampleType(backBuffer, depth, present.Windowed);
    present.MultiSampleQuality = 0;
    if (present.MultiSampleType != D3DMULTISAMPLE_NONE)
        present.SwapEffect = D3DSWAPEFFECT_DISCARD;
    present.hDeviceWindow = hwnd;
    present.EnableAutoDepthStencil = TRUE;
    present.AutoDepthStencilFormat = depth;
    present.Flags =
        (m_SwapFlags & SWAP_FLAG_LOCKABLE_BACKBUFFER) != 0 ? D3DPRESENTFLAG_LOCKABLE_BACKBUFFER : 0;
    present.FullScreen_RefreshRateInHz = 0;
    if (m_Device == nullptr)
    {
        hr = OpenDevice(hwnd, &present);
        if (hr < 0)
            return (Genresult)(hr);
    }
    else
    {
        hr = m_Device->Reset(&present);
        if (hr < 0)
        {
            FdumpHr("create_device: %s", hr, __LINE__, __FILE__);
            return (Genresult)(hr);
        }
    }

    hr = CreateScratchIndexBuffer();
    if (hr < 0)
        return (Genresult)(hr);

    m_DeviceReady |= DEVICE_READY_BUFFERS;
    m_DisplayPfIndex = displayPf;
    m_BbPfIndex = PfIndex((unsigned int)present.BackBufferFormat);
    m_Hwnd = hwnd;
    m_Mode.ModeIndex = modeIndex;
    m_Mode.Width = (int)present.BackBufferWidth;
    m_Mode.Height = (int)present.BackBufferHeight;
    m_Mode.ColorBpp = (int)(PixelFormatBitsPerPixel(m_BbPfIndex));
    m_Mode.DepthBpp = DepthFormatZBits(present.AutoDepthStencilFormat);
    m_Mode.StencilBpp = DepthFormatStencilBits(present.AutoDepthStencilFormat);
    m_Mode.Interval = desc->Interval;
    m_Mode.BufferCount = (int)(present.BackBufferCount + 1);
    // The requested value, because the client passes this mode back for the next mode change and
    // SwapBuffers uses it to recover the device.
    m_Mode.SwapFlip = desc->SwapFlip;
    m_Mode.Fullscreen = present.Windowed == 0 ? 1 : 0;
    // Must be set before the default render states, which include the depth bias.
    m_RenderStates.SetDepthBiasZBits(m_Mode.DepthBpp);
    if (outMode != nullptr)
        *outMode = m_Mode;
    ApplyPostDeviceHelpers();
    return (Genresult)(hr);
}

// Releases what a device reset needs released. The device stays.
// Retail: 0x06d09982
Genresult DACOM_API CDirectX9::DestroyGPUResources()
{
    m_StreamCache.Reset();
    Rp9VB* vb = m_VBList.First;
    while (vb != nullptr)
    {
        vb->ReleaseGPU();
        vb = vb->Next;
    }
    Rp9IB* ib = m_IBList.First;
    while (ib != nullptr)
    {
        ReleaseIBGPU(ib);
        ib = ib->Next;
    }
    VBMgrReleaseAll();
    ReleaseIBGPU(&m_ScratchIB);
    m_WindowGamma.ReleaseResetObjects();
    m_WindowOverride = nullptr;
    m_DeviceReady &= ~(unsigned long)DEVICE_READY_BUFFERS;
    return GR_OK;
}

Genresult DACOM_API CDirectX9::ClearBuffers(unsigned long flags, const void* rects)
{
    const Genresult ready = NeedBuffers(
        "clear_buffers() called outside of create_buffers/destroy_buffers", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    unsigned long d3DFlags = 0;
    int zBits = (int)FLOAT_ONE_BITS;
    if ((flags & D3DCLEAR_TARGET) != 0)
        d3DFlags |= D3DCLEAR_TARGET;
    if ((flags & D3DCLEAR_ZBUFFER) != 0)
    {
        d3DFlags |= D3DCLEAR_ZBUFFER;
        zBits = PipelineStateValue(Render::PIPELINE_STATE_CLEAR_Z_DEPTH);
    }
    if ((flags & D3DCLEAR_STENCIL) != 0)
        d3DFlags |= D3DCLEAR_STENCIL;
    float z;
    BitCopy(z, zBits);
    const unsigned long color = (unsigned long)(PipelineStateValue(Render::PIPELINE_STATE_CLEAR_COLOR));
    const unsigned long stencil = (unsigned long)(PipelineStateValue(Render::PIPELINE_STATE_CLEAR_STENCIL));
    const DWORD count = (rects != nullptr) ? 1 : 0;
    const HRESULT hr = m_Device->Clear(count, static_cast<const D3DRECT*>(rects), d3DFlags,
                                      color, z, stencil);
    if (FAILED(hr))
        FdumpHr("clear: %s", hr, __LINE__, __FILE__);
    return (Genresult)(hr);
}

// Retail: 0x06d09d28
Genresult DACOM_API CDirectX9::SwapBuffers()
{
    const Genresult ready = NeedBuffers(
        "swap_buffers() called outside of create_buffers/destroy_buffers", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    RECT srcRect;
    RECT destRect;
    const RECT* src = nullptr;
    const RECT* dest = nullptr;
    HWND presentHwnd = m_Hwnd;
    if (m_WindowOverride != nullptr)
    {
        unsigned int srcW = (unsigned int)m_Mode.Width;
        unsigned int srcH = (unsigned int)m_Mode.Height;
        if ((unsigned int)m_WindowW < srcW)
            srcW = (unsigned int)m_WindowW;
        if ((unsigned int)m_WindowH < srcH)
            srcH = (unsigned int)m_WindowH;
        SetRect(&srcRect, 0, 0, (int)srcW, (int)srcH);
        SetRect(&destRect, m_WindowX, m_WindowY, m_WindowX + m_WindowW, m_WindowY + m_WindowH);
        src = &srcRect;
        dest = &destRect;
        presentHwnd = m_WindowOverride;
    }
    // A window has no device gamma ramp, so the picture is changed here.
    if (m_Mode.Fullscreen == 0)
        m_WindowGamma.Apply(m_Device);
    HRESULT hr = m_Device->Present(src, dest, presentHwnd, nullptr);
    if (hr == D3DERR_DEVICELOST && (m_SwapFlags & SWAP_FLAG_HANDLE_SWAP_LOSS) != 0)
    {
        hr = m_Device->TestCooperativeLevel();
        if (hr == D3DERR_DEVICELOST)
    hr =(HRESULT)(CreateBuffers(m_Hwnd, &m_Mode, nullptr));
    }
    return (Genresult)(hr);
}

Genresult DACOM_API CDirectX9::BeginScene()
{
    const Genresult ready = NeedBuffers(
        "begin_scene() called outside of create_buffers/destroy_buffers", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    const HRESULT hr = m_Device->BeginScene();
    if (hr < 0)
        FdumpHr("begin_scene: %s", hr, __LINE__, __FILE__);
    return (Genresult)(hr);
}

Genresult DACOM_API CDirectX9::EndScene()
{
    const Genresult ready = NeedBuffers(
        "end_scene() called outside of create_buffers/destroy_buffers", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    const HRESULT hr = m_Device->EndScene();
    if (hr < 0)
        FdumpHr("end_scene: %s", hr, __LINE__, __FILE__);
    return (Genresult)(hr);
}

// count is the number of indices.
// Retail: 0x06d111e1
Genresult DACOM_API CDirectX9::DrawIndexedPrimitive(unsigned long prim, unsigned int minIndex,
                                                    unsigned int numVertices,
                                                    unsigned int startIndex, unsigned int count)
{
    IDirect3DDevice9* device = m_Device;
    if ((m_DeviceReady & DEVICE_READY_BUFFERS) == 0)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING",
                 "draw_indexed_primitive() called outside of create_buffers/destroy_buffers", __FILE__);
        return GR_GENERIC;
    }
    HRESULT hr = E_FAIL;
    const unsigned int primCount = PrimCountFromVerts(prim, count);
    if ((int)primCount <= 0)
        return (Genresult)(hr);
    FlushDrawState(device);
    hr = device->DrawIndexedPrimitive((D3DPRIMITIVETYPE)(prim), m_DeviceBaseVertex, minIndex,
                                      numVertices, startIndex, primCount);
    if (hr < 0)
        FdumpHr("draw_indexed_primitive: %s", hr, __LINE__, __FILE__);
    return (Genresult)(hr);
}

// Retail: 0x06d098f3
Genresult DACOM_API CDirectX9::GetModeBlob(unsigned long* outAdapter, RenderMode* outMode)
{
    const Genresult ready =
        NeedStartup("create_buffers() called outside of startup/shutdown", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    *outAdapter = m_AdapterIndex;
    *outMode = m_Mode;
    return (Genresult)(m_AdapterIndex);
}

// Copies the back buffer into a read-only surface, which stays locked until UnlockBuffer.
// Retail: 0x06d09f96
Genresult DACOM_API CDirectX9::LockBuffer(RpLockedSurface* out)
{
    const Genresult ready = NeedBuffers(
        "lock_buffer() called outside of create_buffers/destroy_buffers", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    if ((m_SwapFlags & SWAP_FLAG_LOCKABLE_BACKBUFFER) == 0)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING",
                 "lock_buffer: lock called but [RenderPipeline] wasnt configured with "
                 "LOCAKABLE_BACKBUFFER", __FILE__);
        return GR_GENERIC;
    }
    if (m_LockBufferSurf != nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING", "lock_buffer: buffer already locked", __FILE__);
        return GR_GENERIC;
    }

    IDirect3DSurface9* back = nullptr;
    HRESULT hr = m_Device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back);
    if (hr < 0)
    {
        FdumpHr("lock_buffer_get_back_buffer: %s", hr, __LINE__, __FILE__);
        if (back != nullptr)
        {
            back->Release();
            back = nullptr;
        }
        return (Genresult)(hr);
    }

    // With a window override only the top left part of the back buffer is copied.
    RECT area = {};
    const RECT* srcRects = nullptr;
    unsigned int rectCount = 0;
    int width = m_Mode.Width;
    int height = m_Mode.Height;
    if (m_WindowOverride != nullptr)
    {
        if ((unsigned int)m_WindowW < (unsigned int)width)
            width = m_WindowW;
        if ((unsigned int)m_WindowH < (unsigned int)height)
            height = m_WindowH;
        SetRect(&area, 0, 0, width, height);
        srcRects = &area;
        rectCount = 1;
    }
    else
        SetRect(&area, 0, 0, width, height);
    width = area.right - area.left;
    height = area.bottom - area.top;

    const unsigned int d3DFormat = PfToD3d(m_BbPfIndex);
    if (m_LockBufferSurf != nullptr)
    {
        m_LockBufferSurf->Release();
        m_LockBufferSurf = nullptr;
    }
    hr = m_Device->CreateOffscreenPlainSurface((UINT)width, (UINT)height,
                                              (D3DFORMAT)(d3DFormat), D3DPOOL_SYSTEMMEM,
                                              &m_LockBufferSurf, nullptr);
    if (hr < 0)
    {
        FdumpHr("lock_buffer_create_copy: %s", hr, __LINE__, __FILE__);
        if (back != nullptr)
        {
            back->Release();
            back = nullptr;
        }
        return (Genresult)(hr);
    }

    // GetRenderTargetData can copy only the whole back buffer.
    if (rectCount == 0)
        hr = m_Device->GetRenderTargetData(back, m_LockBufferSurf);
    else
        hr = Rp9LoadSurfaceFromSurface(m_LockBufferSurf, nullptr, nullptr, back, nullptr,
                                       srcRects, D3DX_FILTER_NONE, 0);
    if (hr < 0)
        FdumpHr("lock_buffer_copy: %s", hr, __LINE__, __FILE__);

    if (hr >= 0)
    {
        unsigned long lockFlags = (m_SwapFlags & SWAP_FLAG_USE_SYSLOCK) != 0 ? 0ul : D3DLOCK_NOSYSLOCK;
        lockFlags |= D3DLOCK_READONLY;
        D3DLOCKED_RECT locked;
        hr = m_LockBufferSurf->LockRect(&locked, nullptr, lockFlags);
        if (hr < 0)
            FdumpHr("lock_buffer_lock_rect: %s", hr, __LINE__, __FILE__);
        else
        {
            out->Pitch = locked.Pitch;
            out->Bits = locked.pBits;
            out->Format = (int)PfIndex(d3DFormat);
            out->Width = (unsigned int)width;
            out->Height = (unsigned int)height;
        }
    }

    if (hr < 0 && m_LockBufferSurf != nullptr)
    {
        m_LockBufferSurf->Release();
        m_LockBufferSurf = nullptr;
    }
    if (back != nullptr)
    {
        back->Release();
        back = nullptr;
    }
    return (Genresult)(hr);
}

// Retail: 0x06d0a6c1
Genresult DACOM_API CDirectX9::UnlockBuffer()
{
    const Genresult ready = NeedBuffers(
        "unlock_buffer() called outside of create_buffers/destroy_buffers", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    if (m_LockBufferSurf == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING", "unlock_buffer: buffer not locked", __FILE__);
        return GR_GENERIC;
    }
    m_LockBufferSurf->UnlockRect();
    m_LockBufferSurf->Release();
    m_LockBufferSurf = nullptr;
    return GR_OK;
}

Genresult DACOM_API CDirectX9::SetViewportRect(int x, int y, int w, int h)
{
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING", "set_viewport() called outside of device lifetime", __FILE__);
        return GR_GENERIC;
    }

    HRESULT hr = D3D_OK;
    if (m_ViewportRectValid == 0 || m_ViewportCache.X != (DWORD)x ||
        m_ViewportCache.Y != (DWORD)y || m_ViewportCache.Width != (DWORD)w ||
        m_ViewportCache.Height != (DWORD)h)
    {
        m_ViewportCache.X = (DWORD)x;
        m_ViewportCache.Y = (DWORD)y;
        m_ViewportCache.Width = (DWORD)w;
        m_ViewportCache.Height = (DWORD)h;
        hr = m_Device->SetViewport(&m_ViewportCache);
        if (!FAILED(hr))
            m_ViewportRectValid = 1;
    }
    if (FAILED(hr))
        FdumpHr("set_viewport: %s", hr, __LINE__, __FILE__);
    return (Genresult)(hr);
}

// Reads the viewport from the device; all values are zero when that fails.
Genresult DACOM_API CDirectX9::GetViewportRect(int* outX, int* outY, int* outW, int* outH)
{
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING", "get_viewport() called outside of device lifetime", __FILE__);
        return GR_GENERIC;
    }

    if (m_ViewportRectValid == 0)
    {
        const HRESULT hr = m_Device->GetViewport(&m_ViewportCache);
        if (FAILED(hr))
            memset(&m_ViewportCache, 0, sizeof(m_ViewportCache));
        else
        {
            m_DepthRangeValid = 1;
            m_ViewportRectValid = 1;
        }
    }
    *outX = (int)m_ViewportCache.X;
    *outY = (int)m_ViewportCache.Y;
    *outW = (int)m_ViewportCache.Width;
    *outH = (int)m_ViewportCache.Height;
    return GR_OK;
}

Genresult DACOM_API CDirectX9::SetDepthRange(float minZ, float maxZ)
{
    const Genresult ready = NeedDeviceLifetime(
        "set_depth_range() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    if (m_DepthRangeValid != 0 && minZ == m_ViewportCache.MinZ && maxZ == m_ViewportCache.MaxZ)
        return GR_OK;

    m_ViewportCache.MinZ = minZ;
    m_ViewportCache.MaxZ = maxZ;
    const HRESULT hr = m_Device->SetViewport(&m_ViewportCache);
    if (SUCCEEDED(hr))
        m_DepthRangeValid = 1;
    return GR_OK;
}

// Retail: 0x06d0aca6
Genresult DACOM_API CDirectX9::GetDepthRange(float* outMinZ, float* outMaxZ)
{
    const Genresult ready = NeedDeviceLifetime(
        "get_depth_range() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    if (m_DepthRangeValid == 0)
    {
        const HRESULT hr = m_Device->GetViewport(&m_ViewportCache);
        if (hr >= 0)
            m_DepthRangeValid = 1;
        else
            memset(&m_ViewportCache, 0, sizeof(m_ViewportCache));
    }
    *outMinZ = m_ViewportCache.MinZ;
    *outMaxZ = m_ViewportCache.MaxZ;
    return GR_OK;
}

Genresult DACOM_API CDirectX9::SetWindow(HWND hwnd, int x, int y, int w, int h)
{
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING", "set_window() called outside of device lifetime", __FILE__);
        return GR_GENERIC;
    }
    m_WindowX = x;
    m_WindowY = y;
    m_WindowW = w;
    m_WindowH = h;
    m_WindowOverride = hwnd;
    return GR_OK;
}

Genresult DACOM_API CDirectX9::GetWindow(HWND* outHwnd, int* outLeft, int* outRight, int* outW,
                                        int* outH)
{
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING", "get_window() called outside of device lifetime", __FILE__);
        return GR_GENERIC;
    }
    RECT rect;
    if (m_WindowOverride == nullptr)
    {
        *outHwnd = m_Hwnd;
        SetRect(&rect, 0, 0, m_Mode.Width, m_Mode.Height);
    }
    else
    {
        *outHwnd = m_WindowOverride;
        SetRect(&rect, m_WindowX, m_WindowY, m_WindowX + m_WindowW, m_WindowY + m_WindowH);
    }
    *outLeft = rect.left;
    *outRight = rect.right;
    *outW = rect.right - rect.left;
    *outH = rect.bottom - rect.top;
    return GR_OK;
}

// The matrix setters only store the matrix. FlushDrawState sends it.
// Retail: 0x06d0b09d
Genresult DACOM_API CDirectX9::SetWorld(const Transform* m12)
{
    const Genresult ready =
        NeedDeviceLifetime("set_world() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    m_Transforms.World.StoreAffine(m12);
    return GR_OK;
}

// Retail: 0x06d0b3dd
Genresult DACOM_API CDirectX9::GetWorld(Transform* out12)
{
    const Genresult ready =
        NeedDeviceLifetime("get_world() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    m_Transforms.World.LoadAffine(out12);
    return GR_OK;
}

// Retail: 0x06d0b607
Genresult DACOM_API CDirectX9::SetView(const Transform* m12)
{
    const Genresult ready =
        NeedDeviceLifetime("set_view() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    Transform flipped;
    MulZFlip12(&flipped, m12);
    m_Transforms.View.StoreAffine(&flipped);
    return GR_OK;
}

// Retail: 0x06d0b939
Genresult DACOM_API CDirectX9::GetView(Transform* out12)
{
    // A second flip undoes the one of SetView.
    const Genresult ready =
        NeedDeviceLifetime("get_modelview() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    Transform stored;
    m_Transforms.View.LoadAffine(&stored);
    MulZFlip12(out12, &stored);
    return GR_OK;
}

// With view-space lights the world matrix gets the Z flip, otherwise the view matrix.
// Retail: 0x06d0bb58
Genresult DACOM_API CDirectX9::SetModelview(const Transform* m12)
{
    const Genresult ready =
        NeedDeviceLifetime("set_modelview() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;

    const bool viewspaceLightsOff = PipelineStateValue(Render::PIPELINE_STATE_VIEWSPACE_LIGHTS) == 0;
    if (!viewspaceLightsOff)
    {
        Transform flipped;
        MulZFlip12(&flipped, m12);
        m_Transforms.World.StoreAffine(&flipped);
    }
    else
    {
        m_Transforms.World.StoreAffine(m12);
    }

    if (m_Transforms.View.GetApplyMarker())
        return GR_OK;

    const Transform identity12 = {Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f),
                                  {0.0f, 0.0f, 0.0f}};
    if (viewspaceLightsOff)
    {
        Transform flipped;
        MulZFlip12(&flipped, &identity12);
        m_Transforms.View.StoreAffine(&flipped);
    }
    else
    {
        m_Transforms.View.StoreAffine(&identity12);
    }
    m_Transforms.View.MarkApplied();
    return GR_OK;
}

Genresult DACOM_API CDirectX9::GetModelview(Transform* out12)
{
    // Both stored flips are undone before the product.
    const Genresult ready =
        NeedDeviceLifetime("get_modelview() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    const bool viewspaceLightsOff = PipelineStateValue(Render::PIPELINE_STATE_VIEWSPACE_LIGHTS) == 0;

    Transform world;
    Transform* world12 = &world;
    m_Transforms.World.LoadAffine(world12);
    if (!viewspaceLightsOff)
        MulZFlip12(world12, world12);

    Transform view;
    Transform* view12 = &view;
    m_Transforms.View.LoadAffine(view12);
    if (viewspaceLightsOff)
        MulZFlip12(view12, view12);

    *out12 = MultiplyTransforms(view, world);
    return GR_OK;
}

// Retail: 0x06d0c29e
Genresult DACOM_API CDirectX9::SetProjection(const float* m16)
{
    const Genresult ready =
        NeedDeviceLifetime("set_projection() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    m_Transforms.Projection.StoreTransposed(m16);
    return GR_OK;
}

// Retail: 0x06d0c438
Genresult DACOM_API CDirectX9::GetProjection(float* out16)
{
    const Genresult ready =
        NeedDeviceLifetime("get_projection() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    m_Transforms.Projection.LoadTransposed(out16);
    return GR_OK;
}

// With view-space lights the camera goes into the world matrix, otherwise into the view matrix.
// When the eye is at the target, or up is parallel to the view direction, the matrix has no valid
// numbers.
// Retail: 0x06d0c57c
Genresult DACOM_API CDirectX9::SetLookat(float eyeX, float eyeY, float eyeZ, float atX, float atY,
                                         float atZ, float upX, float upY, float upZ)
{
    const Genresult ready =
        NeedDeviceLifetime("set_lookat() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;

    Vector eye = {eyeX, eyeY, eyeZ};

    Vector fwd = {atX - eyeX, atY - eyeY, atZ - eyeZ};
    Rp9NormalizeInPlace(fwd);

    Vector axisZ;
    axisZ.x = -fwd.x;
    axisZ.y = -fwd.y;
    axisZ.z = -fwd.z;

    Vector axisX;
    axisX.x = (float)((double)upY * axisZ.z -
                                 (double)upZ * axisZ.y);
    axisX.y = (float)((double)upZ * axisZ.x -
                                 (double)upX * axisZ.z);
    axisX.z = (float)((double)upX * axisZ.y -
                                 (double)upY * axisZ.x);
    Rp9NormalizeInPlace(axisX);

    Vector axisY;
    axisY.x = (float)((double)axisZ.y * axisX.z -
                                 (double)axisZ.z * axisX.y);
    axisY.y = (float)((double)axisZ.z * axisX.x -
                                 (double)axisZ.x * axisX.z);
    axisY.z = (float)((double)axisZ.x * axisX.y -
                                 (double)axisZ.y * axisX.x);
    Rp9NormalizeInPlace(axisY);

    Transform xform;
    xform.rotation.e[0][0] = axisX.x;
    xform.rotation.e[0][1] = axisX.y;
    xform.rotation.e[0][2] = axisX.z;
    xform.rotation.e[1][0] = axisY.x;
    xform.rotation.e[1][1] = axisY.y;
    xform.rotation.e[1][2] = axisY.z;
    xform.rotation.e[2][0] = axisZ.x;
    xform.rotation.e[2][1] = axisZ.y;
    xform.rotation.e[2][2] = axisZ.z;
    Vector const rotated = RotateVector(xform.rotation, eye);
    xform.translation.x = -rotated.x;
    xform.translation.y = -rotated.y;
    xform.translation.z = -rotated.z;
    const Transform* xform12 = &xform;

    Transform flipped;
    if (PipelineStateValue(Render::PIPELINE_STATE_VIEWSPACE_LIGHTS) != 0)
    {
        MulZFlip12(&flipped, xform12);
        m_Transforms.World.StoreAffine(&flipped);
        if (!m_Transforms.View.GetApplyMarker())
        {
            const Transform identity12 = {Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f),
                                          {0.0f, 0.0f, 0.0f}};
            m_Transforms.View.StoreAffine(&identity12);
            m_Transforms.View.MarkApplied();
        }
    }
    else
    {
        MulZFlip12(&flipped, xform12);
        m_Transforms.View.StoreAffine(&flipped);
    }
    return GR_OK;
}

Genresult DACOM_API CDirectX9::SetOrtho(float left, float right, float bottom, float top,
                                        float nearPlane, float farPlane)
{
    const Genresult ready = NeedDeviceLifetime(
        "set_ortho() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    D3DMATRIX matrix = {};
    const double width = (double)right - (double)left;
    const double height = (double)top - (double)bottom;
    const double depth = (double)farPlane - (double)nearPlane;
    matrix._11 = (float)(2.0 / width);
    matrix._22 = (float)(2.0 / height);
    matrix._33 = (float)(2.0 / depth);
    matrix._41 = (float)(-((double)right + (double)left) / width);
    matrix._42 = (float)(-((double)bottom + (double)top) / height);
    matrix._43 = (float)(-(double)nearPlane / depth);
    matrix._44 = 1.0f;
    m_Transforms.Projection.SetMatrix(matrix);
    m_Transforms.Projection.ClearCommitted();
    return GR_OK;
}

// The full vertical angle in degrees. far can be less than near.
Genresult DACOM_API CDirectX9::SetPerspective(float fovDeg, float aspect, float nearPlane,
                                              float farPlane)
{
    const Genresult ready = NeedDeviceLifetime(
        "set_perspective() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    if (nearPlane < 0.0f || nearPlane == 0.0f)
        return GR_GENERIC;
    if (farPlane < 0.0f || farPlane == 0.0f)
        return GR_GENERIC;
    if (farPlane == nearPlane)
        return GR_GENERIC;
    const float cot = (float)(1.0 / tan(DEGREES_TO_RADIANS_DOUBLE * (double)fovDeg));
    const float invDepth =
        (float)(1.0 / ((double)farPlane - (double)nearPlane));
    D3DMATRIX matrix = {};
    matrix._11 = (float)((double)cot / (double)aspect);
    matrix._22 = cot;
    matrix._33 = (float)((double)farPlane * (double)invDepth);
    matrix._34 = 1.0f;
    matrix._43 = (float)(-(double)farPlane * (double)nearPlane *
                                    (double)invDepth);
    m_Transforms.Projection.SetMatrix(matrix);
    m_Transforms.Projection.ClearCommitted();
    return GR_OK;
}

// Sent to the device at once.
// Retail: 0x06d0ce57
Genresult DACOM_API CDirectX9::SetLight(void* handle, const D3DLIGHT8* light)
{
    const Genresult ready = NeedDeviceLifetime(
        "set_light() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    const int index = m_LightManager.FindOrCreate(
                                        (unsigned long)(uintptr_t)handle,
                                        nullptr);
    const HRESULT hr =
        m_Device->SetLight((DWORD)index, light);
    if (hr < 0)
        FdumpHr("set_light: %s", hr, __LINE__, __FILE__);
    return (Genresult)hr;
}

// Retail: 0x06d0cf9c
Genresult DACOM_API CDirectX9::DestroyLight(void* handle)
{
    // The flush sends the disable before the record is gone.
    const Genresult ready = NeedDeviceLifetime(
        "destroy_light() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    const unsigned long key = (unsigned long)(uintptr_t)handle;
    m_LightManager.SetEnable(key, 0);
    m_LightManager.Flush(m_Device);
    m_LightManager.Remove(key);
    return GR_OK;
}

// Retail: 0x06d0d044
Genresult DACOM_API CDirectX9::GetLight(void* handle, D3DLIGHT8* outLight)
{
    const Genresult ready = NeedDeviceLifetime(
        "get_light() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    return (Genresult)(
        m_Device->GetLight((DWORD)((uintptr_t)handle),
                          outLight));
}

// Retail: 0x06d0d0d7
Genresult DACOM_API CDirectX9::SetLightEnable(void* handle, int enable)
{
    const Genresult ready = NeedDeviceLifetime(
        "set_light_enable() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    m_LightManager.SetEnable((unsigned long)(uintptr_t)handle,
                   enable);
    return GR_OK;
}

// Retail: 0x06d0d157
Genresult DACOM_API CDirectX9::GetLightEnable(void* handle, int* outEnable)
{
    const Genresult ready = NeedDeviceLifetime(
        "get_light_enable() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    *outEnable = m_LightManager.GetEnable(
                                (unsigned long)(uintptr_t)handle) ? 1 : 0;
    return GR_OK;
}

Genresult DACOM_API CDirectX9::SetMaterial(const D3DMATERIAL8* material)
{
    const Genresult ready = NeedBuffers(
        "set_material() called outside of create_buffers/destroy_buffers", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    const HRESULT hr = m_Device->SetMaterial(material);
    if (hr < 0)
        FdumpHr("set_material: %s", hr, __LINE__, __FILE__);
    return (Genresult)hr;
}

Genresult DACOM_API CDirectX9::GetMaterial(D3DMATERIAL8* material)
{
    const Genresult ready = NeedBuffers(
        "get_material() called outside of create_buffers/destroy_buffers", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    const HRESULT hr = m_Device->GetMaterial(material);
    if (hr < 0)
        FdumpHr("get_material: %s", hr, __LINE__, __FILE__);
    return (Genresult)hr;
}

Genresult DACOM_API CDirectX9::ResetRenderStatesToDefaults()
{
    const Genresult ready = NeedBuffers(
        "reset_render_states_to_defaults() called outside of create_buffers/destroy_buffers",
        __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    ApplyDefaultRenderStates();
    ApplyDefaultTextureStages();
    return GR_OK;
}

// The state has its Direct3D 8 number. It is sent with the next draw call.
Genresult DACOM_API CDirectX9::SetRenderState(D3DRENDERSTATETYPE state, int value)
{
    const Genresult ready = NeedBuffers(
        "set_render_state() called outside of create_buffers/destroy_buffers", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    const bool dirtyThisGeneration = m_RenderStates.MarkDirty(state, (unsigned long)value);
    if (dirtyThisGeneration && (unsigned int)state == D3D8_RS_SOFTWARE_VERTEX_PROCESSING)
        m_StreamCache.Reset();
    return GR_OK;
}

// The requested value, also when it is not sent yet.
Genresult DACOM_API CDirectX9::GetRenderState(D3DRENDERSTATETYPE state, int* out)
{
    const Genresult ready = NeedBuffers(
        "get_render_state() called outside of create_buffers/destroy_buffers", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    *out = (int)m_RenderStates.GetPending(state);
    return GR_OK;
}

// Checks that the device can draw with the current states.
Genresult DACOM_API CDirectX9::VerifyState()
{
    if ((m_DeviceReady & DEVICE_READY_BUFFERS) == 0)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING",
                 "verify_state() called outside of create_buffers/destroy_buffers", __FILE__);
        return GR_GENERIC;
    }
    const unsigned long stageCount = m_PipelineStates[Render::PIPELINE_STATE_BROKEN_MULTITEXTURE].Value;
    const unsigned int fvf = (stageCount == 1) ? (D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX1)
                                                 : (D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX2);
    m_StreamCache.SelectVertexStream(nullptr, fvf);
    FlushDrawState(m_Device);

    DWORD numPasses = 0;
    HRESULT hr = m_Device->ValidateDevice(&numPasses);
    Genresult result = (Genresult)hr;
    if (hr >= 0)
    {
        if (numPasses == 0)
            result = (Genresult)E_FAIL;
        if (m_DeviceStates.ReadTextureStageState(m_Device, stageCount, D3DTSS_COLOROP) != D3DTOP_DISABLE)
            return GR_GENERIC;
        if (m_DeviceStates.ReadTextureStageState(m_Device, stageCount, D3DTSS_ALPHAOP) != D3DTOP_DISABLE)
            return GR_GENERIC;
        const unsigned long mod2XFlag = m_PipelineStates[Render::PIPELINE_STATE_BROKEN_MOD2X].Value;
        if (mod2XFlag != 0)
        {
            for (unsigned long s = 0; s <= stageCount; ++s)
            {
                const unsigned long colorOp = m_DeviceStates.ReadTextureStageState(m_Device, s, D3DTSS_COLOROP);
                if (colorOp == D3DTOP_DISABLE)
                    break;
                if (colorOp == D3DTOP_MODULATE2X)
                    return GR_GENERIC;
            }
        }
    }
    m_StreamCache.Reset();
    return result;
}

// Retail: 0x06d1067f
Genresult DACOM_API CDirectX9::DrawPrimitive(unsigned long prim, unsigned int fvf, const void* verts,
                                            unsigned int count, void* /*unused*/)
{
    const Genresult ready = NeedBuffers(
        "draw_primitive() called outside of create_buffers/destroy_buffers", __FILE__, __LINE__);
    if (ready != GR_OK)
        return GR_GENERIC;
    HRESULT result = E_FAIL;
    if ((int)count <= 0)
        return (Genresult)result;

    m_StreamCache.SelectVertexStream(nullptr, fvf);
    FlushDrawState(m_Device);
    const unsigned int primCount = PrimCountFromVerts(prim, count);
    const unsigned int stride = FvfStride(fvf);
    result = m_Device->DrawPrimitiveUP((D3DPRIMITIVETYPE)(prim), primCount, verts, stride);
    m_StreamCache.Reset();
    if (FAILED(result))
        FdumpHr("draw_primitive: %s", result, __LINE__, __FILE__);
    return (Genresult)result;
}

// Retail: 0x06d1097d
Genresult DACOM_API CDirectX9::DrawIndexedPrimitiveUp(unsigned long prim, unsigned int fvf,
                                                     const void* verts, unsigned int vertCount,
                                                     const void* indices, unsigned int indexCount,
                                                     unsigned long unused)
{
    (void)unused;
    const Genresult ready = NeedBuffers(
        "draw_indexed_primitive() called outside of create_buffers/destroy_buffers", __FILE__, __LINE__);
    if (ready != GR_OK)
        return GR_GENERIC;
    HRESULT result = E_FAIL;
    const unsigned int primCount = PrimCountFromVerts(prim, indexCount);
    if ((int)primCount <= 0)
        return (Genresult)result;

    m_StreamCache.SelectVertexStream(nullptr, fvf);
    FlushDrawState(m_Device);
    const unsigned int stride = FvfStride(fvf);
    result = m_Device->DrawIndexedPrimitiveUP((D3DPRIMITIVETYPE)(prim), 0, vertCount,
                                             primCount, indices, D3DFMT_INDEX16, verts, stride);
    m_StreamCache.Reset();
    if (FAILED(result))
        FdumpHr("draw_indexed_primitive: %s", result, __LINE__, __FILE__);
    return (Genresult)result;
}

// Retail: 0x06d10c89
Genresult DACOM_API CDirectX9::DrawPrimitiveVB(unsigned long prim, void* vb, unsigned int startVertex,
                                              unsigned int count, void* /*unused*/)
{
    const Genresult ready = NeedBuffers(
        "draw_primitive_vb() called outside of create_buffers/destroy_buffers", __FILE__, __LINE__);
    if (ready != GR_OK)
        return GR_GENERIC;
    HRESULT result = E_FAIL;
    const unsigned int primCount = PrimCountFromVerts(prim, count);
    if ((int)primCount <= 0)
        return (Genresult)result;

    m_StreamCache.SelectVertexStream(static_cast<Rp9VB*>(vb), 0);
    FlushDrawState(m_Device);
    result = m_Device->DrawPrimitive((D3DPRIMITIVETYPE)(prim), startVertex, primCount);
    if (FAILED(result))
        FdumpHr("draw_primitive_vb: %s", result, __LINE__, __FILE__);
    return (Genresult)result;
}

// baseVertex is relative to the start of the vertex buffer.
Genresult DACOM_API CDirectX9::DrawIndexedPrimitiveVB(unsigned long prim, void* vb,
                                                     unsigned int baseVertex, unsigned int numVerts,
                                                     const void* indices, unsigned int indexCount,
                                                     unsigned long unused)
{
    (void)unused;
    const Genresult ready = NeedBuffers(
        "draw_indexed_primitive_vb() called outside of create_buffers/destroy_buffers", __FILE__, __LINE__);
    if (ready != GR_OK)
        return GR_GENERIC;
    HRESULT result = E_FAIL;
    const unsigned int primCount = PrimCountFromVerts(prim, indexCount);
    if ((int)primCount <= 0)
        return (Genresult)result;

    Rp9IB* scratch = &m_ScratchIB;
    void* lockedBits = nullptr;
    unsigned int lockOffset = 0;
    const HRESULT lockHr = scratch->LockRange(0, indexCount, &lockedBits, &lockOffset,
                                       (m_SwapFlags & SWAP_FLAG_USE_SYSLOCK) != 0);
    if (lockHr >= 0)
    {
        memcpy(lockedBits, indices, indexCount * sizeof(unsigned short));
        scratch->LockedBits = nullptr;
        scratch->GPU->Unlock();
    }
    result = lockHr;
    if (result < 0)
    {
        FdumpHr("copy_indices: %s", result, __LINE__, __FILE__);
        return (Genresult)result;
    }

    m_StreamCache.SelectVertexStream(static_cast<Rp9VB*>(vb), 0);
    m_StreamCache.SelectIndices(&m_ScratchIB, baseVertex);
    FlushDrawState(m_Device);
    result = m_Device->DrawIndexedPrimitive((D3DPRIMITIVETYPE)(prim), m_DeviceBaseVertex, 0,
                                           numVerts, lockOffset, primCount);
    if (result < 0)
        FdumpHr("draw_indexed_primitive_vb: %s", result, __LINE__, __FILE__);
    return (Genresult)result;
}

// Retail: 0x06d0ccb2
Genresult DACOM_API CDirectX9::AddLight(void* handle)
{
    // The handle is the caller's D3DLIGHT8. The record keeps the pointer, so the light must live
    // until RemoveLight.
    const Genresult ready = NeedDeviceLifetime(
        "add_light() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    m_LightManager.FindOrCreate((unsigned long)(uintptr_t)handle,
                      static_cast<const D3DLIGHT8*>(handle));
    return GR_OK;
}

// Retail: 0x06d0cd32
Genresult DACOM_API CDirectX9::RemoveLight(void* handle)
{
    const Genresult ready = NeedDeviceLifetime(
        "remove_light() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    SetLightEnable(handle, 0);
    m_LightManager.Flush(m_Device);
    m_LightManager.Remove((unsigned long)(uintptr_t)handle);
    return GR_OK;
}

// Retail: 0x06d0cddb
Genresult DACOM_API CDirectX9::UpdateLight(void* handle)
{
    const Genresult ready = NeedDeviceLifetime(
        "update_light() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    m_LightManager.Update((unsigned long)(uintptr_t)handle);
    return GR_OK;
}

// Retail: 0x06d0af55
Genresult DACOM_API CDirectX9::SetWorldN(int worldIndex, const Transform* m12)
{
    const Genresult ready = NeedDeviceLifetime(
        "set_world_n() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    static D3DMATRIX scratch;
    scratch._11 = m12->rotation.e[0][0];
    scratch._21 = m12->rotation.e[0][1];
    scratch._31 = m12->rotation.e[0][2];
    scratch._12 = m12->rotation.e[1][0];
    scratch._22 = m12->rotation.e[1][1];
    scratch._32 = m12->rotation.e[1][2];
    scratch._13 = m12->rotation.e[2][0];
    scratch._23 = m12->rotation.e[2][1];
    scratch._33 = m12->rotation.e[2][2];
    scratch._41 = m12->translation.x;
    scratch._42 = m12->translation.y;
    scratch._43 = m12->translation.z;
    scratch._14 = 0.0f;
    scratch._24 = 0.0f;
    scratch._34 = 0.0f;
    scratch._44 = 1.0f;
    const HRESULT hr = m_Device->SetTransform(
        (D3DTRANSFORMSTATETYPE)((unsigned long)worldIndex + D3DTS_WORLDMATRIX(0)), &scratch);
    return (Genresult)hr;
}

// Retail: 0x06d1135d
Genresult DACOM_API CDirectX9::VBMgrReleaseAll()
{
    m_StreamCache.Reset();
    std::map<unsigned long, Rp9VB>& pool = m_VBPool;
    for (std::map<unsigned long, Rp9VB>::iterator it = pool.begin(); it != pool.end(); ++it)
        it->second.ReleaseGPU();
    m_VBPoolBytes = 0;
    return GR_OK;
}

Genresult DACOM_API CDirectX9::LockVertexMemory(unsigned int fvf, unsigned int count, VertexMemoryLock* out)
{
    Rp9VB* wrapper = FindOrInsertPoolVB(fvf);
    GrowPoolVB(wrapper, fvf, count);
    m_StreamCache.SelectVertexStream(wrapper, 0);
    unsigned int offset = 0;
    const Genresult result = LockVB(wrapper, &offset, &out->Vertices, count);
    if ((int)result >= 0)
    {
        out->Listing.BaseVertex = offset;
        out->Listing.VertexBuffer = wrapper;
        out->Listing.Fvf = wrapper->Fvf;
    }
    else
        FdumpHr("lock_vertex_memory: %s", result, __LINE__, __FILE__);
    return result;
}

// Retail: 0x06d11877
Genresult DACOM_API CDirectX9::UnlockVertexMemory(VertexMemoryLock* out)
{
    Rp9VB* wrapper = static_cast<Rp9VB*>(out->Listing.VertexBuffer);
    if (wrapper == nullptr)
        return GR_INVALID_PARMS;
    wrapper->Locked = nullptr;
    return (Genresult)(wrapper->GPU->Unlock());
}

// Retail: 0x06d1535d
Genresult DACOM_API CDirectX9::SetGammaEnable(unsigned char enable)
{
    if (m_Ability[Render::DEVICE_ABILITY_FULLSCREEN_GAMMA] == 0 ||
        m_Ability[Render::DEVICE_ABILITY_CALIBRATE_GAMMA] == 0)
        return GR_INTERFACE_UNSUPPORTED;
    m_DeviceReady = (m_DeviceReady & ~(unsigned long)DEVICE_READY_GAMMA_ENABLE) |
                    ((enable & 1) != 0 ? (unsigned long)DEVICE_READY_GAMMA_ENABLE : 0ul);
    return GR_OK;
}

// Retail: 0x06d153a4
Genresult DACOM_API CDirectX9::GetGammaEnable()
{
    if (m_Ability[Render::DEVICE_ABILITY_FULLSCREEN_GAMMA] == 0 ||
        m_Ability[Render::DEVICE_ABILITY_CALIBRATE_GAMMA] == 0)
        return GR_INTERFACE_UNSUPPORTED;
    if ((m_DeviceReady & DEVICE_READY_GAMMA_ENABLE) == 0)
        return GR_GENERIC;
    return GR_OK;
}

Genresult DACOM_API CDirectX9::SetGammaFunction(unsigned int channelMask, float gamma,
                                                float brightness, float contrast, float bias)
{
    if ((m_DeviceReady & DEVICE_READY_BUFFERS) == 0)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING",
                 "set_gamma_function() called outside of create_buffers/destroy_buffers", __FILE__);
        return GR_GENERIC;
    }
    if (m_Ability[Render::DEVICE_ABILITY_FULLSCREEN_GAMMA] == 0)
        return GR_INTERFACE_UNSUPPORTED;
    D3DGAMMARAMP ramp;
    const float invGamma = (float)(1.0 / (double)gamma);
    const float scale = 65535.0f;
    for (unsigned int index = 0; index < GAMMA_RAMP_SIZE; ++index)
    {
        const float x = (float)((double)index / (double)(GAMMA_RAMP_SIZE - 1));
        float value = (float)(
            (double)brightness +
            pow((double)contrast * (double)x + (double)bias,
                (double)invGamma));
        if (value < 0.0f)
            value = 0.0f;
        if (value > 1.0f)
            value = 1.0f;
        const long word = (long)((double)value * (double)scale);
        if ((channelMask & RP_GAMMA_RED) != 0)
            ramp.red[index] = (WORD)word;
        if ((channelMask & RP_GAMMA_GREEN) != 0)
            ramp.green[index] = (WORD)word;
        if ((channelMask & RP_GAMMA_BLUE) != 0)
            ramp.blue[index] = (WORD)word;
    }
    m_WindowGamma.SetRamp(ramp, channelMask);
    const DWORD flags =
        (m_DeviceReady & DEVICE_READY_GAMMA_ENABLE) != 0 ? D3DSGR_CALIBRATE : D3DSGR_NO_CALIBRATION;
    m_Device->SetGammaRamp(0, flags, &ramp);
    return GR_OK;
}

// Retail: 0x06d1560c
Genresult DACOM_API CDirectX9::SetGammaRamp(unsigned int channelMask, const unsigned short* rampData)
{
    if (m_AdapterIndex == NO_ADAPTER)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING",
                 "set_gamma_ramp() called outside of startup/shutdown", __FILE__);
        return GR_GENERIC;
    }
    if (m_Ability[Render::DEVICE_ABILITY_FULLSCREEN_GAMMA] == 0)
        return GR_INTERFACE_UNSUPPORTED;
    D3DGAMMARAMP ramp;
    if (channelMask != (RP_GAMMA_RED | RP_GAMMA_GREEN | RP_GAMMA_BLUE))
        m_Device->GetGammaRamp(0, &ramp);
    if ((channelMask & RP_GAMMA_RED) != 0)
        memcpy(ramp.red, rampData, sizeof(ramp.red));
    if ((channelMask & RP_GAMMA_GREEN) != 0)
        memcpy(ramp.green, rampData, sizeof(ramp.green));
    if ((channelMask & RP_GAMMA_BLUE) != 0)
        memcpy(ramp.blue, rampData, sizeof(ramp.blue));
    m_WindowGamma.SetRamp(ramp, channelMask);
    const DWORD flags =
        (m_DeviceReady & DEVICE_READY_GAMMA_ENABLE) != 0 ? D3DSGR_CALIBRATE : D3DSGR_NO_CALIBRATION;
    m_Device->SetGammaRamp(0, flags, &ramp);
    return GR_OK;
}

// Retail: 0x06d15757
Genresult DACOM_API CDirectX9::GetGammaRamp(unsigned int channel, unsigned short* outRamp)
{
    if (m_AdapterIndex == NO_ADAPTER)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING",
                 "get_gamma_ramp() called outside of startup/shutdown", __FILE__);
        return GR_GENERIC;
    }
    if (m_Ability[Render::DEVICE_ABILITY_FULLSCREEN_GAMMA] == 0)
        return GR_INTERFACE_UNSUPPORTED;
    D3DGAMMARAMP ramp;
    m_Device->GetGammaRamp(0, &ramp);
    if (channel == RP_GAMMA_RED)
        memcpy(outRamp, ramp.red, sizeof(ramp.red));
    else if (channel == RP_GAMMA_GREEN)
        memcpy(outRamp, ramp.green, sizeof(ramp.green));
    else if (channel == RP_GAMMA_BLUE)
        memcpy(outRamp, ramp.blue, sizeof(ramp.blue));
    else
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING", "get_gamma_ramp: bad gamma ramp requested\n", __FILE__);
        return GR_GENERIC;
    }
    return GR_OK;
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID /*Reserved*/)
{
    if (reason != DLL_PROCESS_ATTACH)
        return TRUE;
    DisableThreadLibraryCalls(module);
    RegisterComponentFactory<CComponentFactoryOf<CDirectX9, IRenderPipeline>>(RP9_COMPONENT_NAME,
                                                                              DACOM_REGISTER_PRIORITY_LOWER);
    return TRUE;
}
