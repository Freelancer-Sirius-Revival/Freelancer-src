// The adapters, their display modes and what the device can do: the caps, the card database and the
// values of the INI that replace them.
//
// Retail: rp8.dll, Src\RenderPipeline\DX8\rp_dx8.cpp.

#include "RP9Internal.h"
#include "Decomp/TextBuffer.h"
#include "Mgsdb.h"
#include "Render/Slots.h"

#include <cstring>
#include <ddraw.h>
#include <vector>

// Constants local to this file.
namespace
{
    // The database flag Disable1600x1200 rejects display modes of this width or more.
    constexpr unsigned long MGSDB_BAD_MODE_WIDTH = 1600;
    // The largest texture width and height with the database flag LimitTextureSize.
    constexpr unsigned long MGSDB_LIMITED_TEXTURE_SIZE = 0x100;
    // The largest texture width and height of a device whose caps report none.
    constexpr unsigned long DEFAULT_MAX_TEXTURE_SIZE = 0x100;

    // Video memory is rounded up to a multiple of 8 MB (up to 16 MB), 32 MB (up to 64 MB) or 64 MB.
    constexpr unsigned long MEGABYTE = 0x100000;
    constexpr unsigned long VIDMEM_SMALL_GRAIN = 8 * MEGABYTE;
    constexpr unsigned long VIDMEM_SMALL_LIMIT = 16 * MEGABYTE;
    constexpr unsigned long VIDMEM_MEDIUM_GRAIN = 32 * MEGABYTE;
    constexpr unsigned long VIDMEM_MEDIUM_LIMIT = 64 * MEGABYTE;
    constexpr unsigned long VIDMEM_LARGE_GRAIN = 64 * MEGABYTE;
    constexpr unsigned long VIDMEM_LARGEST = 4032 * MEGABYTE; // the next step needs more than 32 bits

    // Caps bits that the Direct3D 9 headers do not define.
    const DWORD D3D8_CAPS2_CAN_RENDER_WINDOWED = 0x00080000;   // D3DCAPS2_CANRENDERWINDOWED
    const DWORD D3D8_RASTER_CAPS_ANTIALIAS_EDGES = 0x00001000; // D3DPRASTERCAPS_ANTIALIASEDGES
    const DWORD D3D8_RASTER_CAPS_Z_BIAS = 0x00004000;          // D3DPRASTERCAPS_ZBIAS
    // All bits that Direct3D 8 defines.
    const DWORD D3D8_RASTER_CAPS_MASK = 0x00F7F199;
    const DWORD D3D8_CAPS2_MASK = 0x321A0002;
} // namespace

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

// Helpers local to this file.
namespace
{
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

    // The value of the first record with this name CRC, or null.
    // Retail: 0x06d01000
    const char* MgsdbFindFlag(MgsdbDatabase const* db, unsigned long crc)
    {
        for (const MgsdbRecord& record : db->GetRecords().Records)
        {
            if (DACOM_CRC::GetCRC32(record.Name.c_str()) == crc)
                return record.Value.c_str();
        }
        return nullptr;
    }

    bool MgsdbHasFlag(MgsdbDatabase const* db, const char* name)
    {
        return MgsdbFindFlag(db, DACOM_CRC::GetCRC32(name)) != nullptr;
    }
} // namespace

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
    m_Adapters.resize(count);
    m_AdapterModes.resize(count);
    for (UINT index = 0; index < count; ++index)
    {
        Rp9Adapter& adapter = m_Adapters[index];
        ReadAdapterIdentifier8(index, &adapter.Identifier);
        m_D3D->GetAdapterDisplayMode(index, &adapter.DisplayMode);
        std::vector<Rp9AdapterMode>& modes = m_AdapterModes[index];
        modes.assign(AdapterModeCount(index), Rp9AdapterMode{{PfIndex(0), PfIndex(0)}});
        adapter.Modes = modes.data();
        adapter.ModeCount = (unsigned long)modes.size();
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

void CDirectX9::ApplyMgsdbFlags(MgsdbDatabase const* db)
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

    if (!m_MgsdbPath.empty())
    {
        MgsdbDatabase db;
        Rp9Identifier8 ident;
        ReadAdapterIdentifier8(m_AdapterIndex, &ident);
        if (db.Load(m_MgsdbPath.c_str(), &ident, caps, 0, m_Ability[Render::DEVICE_ABILITY_VIDEO_MEMORY], 0))
            ApplyMgsdbFlags(&db);
    }

    ApplyAbilityOverrides();
}
