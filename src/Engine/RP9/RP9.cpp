// The render pipeline on Direct3D 9. The original used Direct3D 8, and its interface keeps the
// Direct3D 8 numbers and records. This file has the device, the default states, the lights and gamma;
// the display modes are in DeviceCaps.cpp. "RP9-GAP:" marks what Direct3D 9 cannot reproduce;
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
#include "Decomp/TextBuffer.h"
#include "DACOM/DacomComponentFactory.h"
#include "DACOM/ProfileValue.h"
#define ENGINE_SETTINGS_EXPORTS
#include "Decomp/EngineSettings.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <map>
#include <new>
#include <vector>
#include <wrl/client.h>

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

    constexpr unsigned int SCRATCH_IB_INDEX_COUNT = 0x4000;

    // Entries per channel.
    constexpr unsigned int GAMMA_RAMP_SIZE = sizeof(D3DGAMMARAMP::red) / sizeof(WORD);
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

    // Direct3D 9 uses the value 4 for D3DSWAPEFFECT_OVERLAY.
    const DWORD D3D8_SWAP_EFFECT_COPY_VSYNC = 4;

    // Set by Rp9SetTextureStageDefault; they replace the values of STAGE_STATE_PROPERTIES. The key
    // is the Direct3D 8 state number.
    std::map<unsigned long, unsigned long> s_StageDefaultOverrides;
    // The pipeline whose device last received the stage defaults.
    CDirectX9* s_StageDefaultsOwner = nullptr;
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

void Rp9Fdump(int flags, int line, const char* kind, const char* message,
              const char* file)
{
    g_Fdump(flags, FDUMP_FMT, file, line, kind, message);
}

// Helpers local to this file.
namespace
{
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
    FormatToBuffer(text, format, HrToText(hr));
    Rp9Fdump(FDUMP_WARNING, line, "WARNING", text, file);
}

void FdumpIBCreate(HRESULT hr, unsigned int bytes)
{
    char text[0x2000];
    FormatToBuffer(text, "couldnt create ib (err:%x) %d bytes ",
                   (unsigned int)hr, (int)bytes);
    Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING", text, __FILE__);
}

// Retail: 0x06d01143
CDirectX9::CDirectX9()
    : m_CreateFlags(0), m_SwapFlags(0), m_D3D(nullptr), m_Device(nullptr),
      m_LockBufferSurf(nullptr), m_VidMem(0), m_VBPoolBytes(0), m_DeviceReady(0),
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

// desc->Value names the INI section that Startup reads; the default is "RenderPipeline".
// Retail: 0x06d01a06
Genresult CDirectX9::InitializeFromDescriptor(const AggregatedComponentDesc* desc)
{
    if (desc->Value != nullptr && desc->Value[0] != '\0')
        m_SectionName = desc->Value;
    else
        m_SectionName = RP9_DEFAULT_SECTION;
    Rp9Fdump(FDUMP_NOTICE, __LINE__, "NOTICE", m_SectionName.c_str(), __FILE__);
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
    LoadFormatClasses();
    ApplyDeviceViewport();
    // The light data is sent again to the new device.
    m_LightManager.Reset();
    m_StreamCache.Reset();
    m_DeviceBaseVertex = 0;
}

// Needed before the texture is released or updated.
void CDirectX9::UnbindTextureHandle(RpTextureHandle const* handle)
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
        sectionName = m_SectionName.c_str();

    m_MgsdbPath = ReadProfileString(sectionName, "MGSDB", "");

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
    m_Adapters.clear();
    m_AdapterModes.clear();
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

// The mode of the desktop or, for a fullscreen device, the wanted one. *outIndex is its index, -1
// for the desktop. A negative ModeIndex means: search for a mode with the wanted size and colour
// depth.
HRESULT CDirectX9::FindDisplayMode(const RenderMode& desc, D3DDISPLAYMODE* outDisplay, int* outIndex)
{
    *outIndex = -1;
    HRESULT hr = m_D3D->GetAdapterDisplayMode(m_AdapterIndex, outDisplay);
    if (hr < 0 || desc.Fullscreen == 0)
        return hr;

    unsigned int index = (unsigned int)desc.ModeIndex;
    if (desc.ModeIndex < 0)
    {
        RenderMode wanted = desc;
        if (wanted.ColorBpp == -1)
            wanted.ColorBpp = (int)(PixelFormatBitsPerPixel(PfIndex((unsigned int)outDisplay->Format)));
        hr = (HRESULT)(SelectMode(&wanted, &index));
        if (hr < 0)
            return hr;
    }
    *outIndex = (int)index;
    return EnumAdapterMode(m_AdapterIndex, index, outDisplay);
}

HRESULT CDirectX9::OpenOrResetDevice(HWND hwnd, D3DPRESENT_PARAMETERS* present)
{
    if (m_Device == nullptr)
        return OpenDevice(hwnd, present);
    const HRESULT hr = m_Device->Reset(present);
    if (hr < 0)
        FdumpHr("create_device: %s", hr, __LINE__, __FILE__);
    return hr;
}

// Interval and SwapFlip are the requested values, because the client passes this mode back for the
// next mode change and SwapBuffers uses it to recover the device.
void CDirectX9::StoreDeviceMode(const RenderMode& desc, const D3DPRESENT_PARAMETERS& present, int modeIndex)
{
    m_BbPfIndex = PfIndex((unsigned int)present.BackBufferFormat);
    m_Mode.ModeIndex = modeIndex;
    m_Mode.Width = (int)present.BackBufferWidth;
    m_Mode.Height = (int)present.BackBufferHeight;
    m_Mode.ColorBpp = (int)(PixelFormatBitsPerPixel(m_BbPfIndex));
    m_Mode.DepthBpp = DepthFormatZBits(present.AutoDepthStencilFormat);
    m_Mode.StencilBpp = DepthFormatStencilBits(present.AutoDepthStencilFormat);
    m_Mode.Interval = desc.Interval;
    m_Mode.BufferCount = (int)(present.BackBufferCount + 1);
    m_Mode.SwapFlip = desc.SwapFlip;
    m_Mode.Fullscreen = present.Windowed == 0 ? 1 : 0;
}

// Creates or resets the device. Fails while the device is lost.
// Retail: 0x06d08811
Genresult DACOM_API CDirectX9::CreateBuffers(HWND hwnd, const RenderMode* mode, RenderMode* outMode)
{
    const Genresult ready =
        NeedStartup("create_buffers() called outside of startup/shutdown", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    if (m_Device != nullptr &&
        m_Device->TestCooperativeLevel() == D3DERR_DEVICELOST)
        return GR_GENERIC;
    DestroyGPUResources();

    D3DDISPLAYMODE display;
    int modeIndex = -1;
    HRESULT hr = FindDisplayMode(*mode, &display, &modeIndex);
    if (hr < 0)
    {
        FdumpHr("create_buffers_select_mode: %s", hr, __LINE__, __FILE__);
        return (Genresult)(hr);
    }
    const D3DFORMAT backBuffer = PickBackBufferFormat(display.Format, mode->ColorBpp);
    if (backBuffer == D3DFMT_UNKNOWN)
        return GR_GENERIC;
    // -1 means as many depth bits as colour bits.
    int wantedZ = mode->DepthBpp;
    if (wantedZ == -1)
        wantedZ = (int)(PixelFormatBitsPerPixel(PfIndex((unsigned int)backBuffer)));
    int wantedS = mode->StencilBpp;
    const D3DFORMAT depth = PickDepthFormat(display.Format, backBuffer, &wantedZ, &wantedS);
    if (depth == D3DFMT_UNKNOWN)
        return GR_GENERIC;

    D3DPRESENT_PARAMETERS present;
    memset(&present, 0, sizeof(present));
    present.BackBufferWidth = (UINT)mode->Width;
    present.BackBufferHeight = (UINT)mode->Height;
    present.BackBufferFormat = backBuffer;
    SetSwapParameters(mode, &present);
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
    hr = OpenOrResetDevice(hwnd, &present);
    if (hr < 0)
        return (Genresult)(hr);

    hr = CreateScratchIndexBuffer();
    if (hr < 0)
        return (Genresult)(hr);

    m_DeviceReady |= DEVICE_READY_BUFFERS;
    m_DisplayPfIndex = PfIndex((unsigned int)display.Format);
    m_Hwnd = hwnd;
    StoreDeviceMode(*mode, present, modeIndex);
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
    for (Rp9VB* const vb : m_VertexBuffers)
        vb->ReleaseGPU();
    for (Rp9IB* const ib : m_IndexBuffers)
        ReleaseIBGPU(ib);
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

// Retail: 0x06d098f3
Genresult DACOM_API CDirectX9::GetModeBlob(unsigned long* outAdapter, RenderMode* outMode)
{
    const Genresult ready =
        NeedStartup("get_mode() called outside of startup/shutdown", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    *outAdapter = m_AdapterIndex;
    *outMode = m_Mode;
    return (Genresult)(m_AdapterIndex);
}

// Copies the back buffer into m_LockBufferSurf, which gets the given size. With a window override
// that is only its top left part.
HRESULT CDirectX9::CopyBackBuffer(int width, int height, D3DFORMAT format)
{
    Microsoft::WRL::ComPtr<IDirect3DSurface9> back;
    HRESULT hr = m_Device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back);
    if (hr < 0)
    {
        FdumpHr("lock_buffer_get_back_buffer: %s", hr, __LINE__, __FILE__);
        return hr;
    }
    hr = m_Device->CreateOffscreenPlainSurface((UINT)width, (UINT)height, format, D3DPOOL_SYSTEMMEM,
                                               &m_LockBufferSurf, nullptr);
    if (hr < 0)
    {
        FdumpHr("lock_buffer_create_copy: %s", hr, __LINE__, __FILE__);
        return hr;
    }

    // GetRenderTargetData can copy only the whole back buffer.
    const RECT part = {0, 0, width, height};
    if (m_WindowOverride == nullptr)
        hr = m_Device->GetRenderTargetData(back.Get(), m_LockBufferSurf);
    else
        hr = Rp9LoadSurfaceFromSurface(m_LockBufferSurf, nullptr, nullptr, back.Get(), nullptr,
                                       &part, D3DX_FILTER_NONE, 0);
    if (hr < 0)
        FdumpHr("lock_buffer_copy: %s", hr, __LINE__, __FILE__);
    return hr;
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

    int width = m_Mode.Width;
    int height = m_Mode.Height;
    if (m_WindowOverride != nullptr)
    {
        width = (int)std::min<unsigned int>((unsigned int)m_WindowW, (unsigned int)width);
        height = (int)std::min<unsigned int>((unsigned int)m_WindowH, (unsigned int)height);
    }
    const unsigned int format = PfToD3d(m_BbPfIndex);
    HRESULT hr = CopyBackBuffer(width, height, (D3DFORMAT)format);
    D3DLOCKED_RECT locked = {};
    if (hr >= 0)
    {
        const bool sysLock = (m_SwapFlags & SWAP_FLAG_USE_SYSLOCK) != 0;
        hr = m_LockBufferSurf->LockRect(&locked, nullptr,
                                        D3DLOCK_READONLY | (sysLock ? 0ul : D3DLOCK_NOSYSLOCK));
        if (hr < 0)
            FdumpHr("lock_buffer_lock_rect: %s", hr, __LINE__, __FILE__);
    }
    if (hr < 0)
    {
        if (m_LockBufferSurf != nullptr)
            m_LockBufferSurf->Release();
        m_LockBufferSurf = nullptr;
        return (Genresult)(hr);
    }

    out->Pitch = locked.Pitch;
    out->Bits = locked.pBits;
    out->Format = (int)PfIndex(format);
    out->Width = (unsigned int)width;
    out->Height = (unsigned int)height;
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
Genresult DACOM_API CDirectX9::GetLight(void const* handle, D3DLIGHT8* outLight)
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
Genresult DACOM_API CDirectX9::GetLightEnable(void const* handle, int* outEnable)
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
    const Genresult ready =
        NeedBuffers("verify_state() called outside of create_buffers/destroy_buffers", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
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
Genresult DACOM_API CDirectX9::GetGammaEnable() const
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
    const Genresult ready =
        NeedBuffers("set_gamma_function() called outside of create_buffers/destroy_buffers", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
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
    const Genresult ready = NeedStartup("set_gamma_ramp() called outside of startup/shutdown", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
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
    const Genresult ready = NeedStartup("get_gamma_ramp() called outside of startup/shutdown", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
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
