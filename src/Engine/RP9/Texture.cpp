// CDirectX9's texture slots: creation, locking, level data and blits, the render target,
// the texture-stage states, transforms and bindings, the screen shot, and texture and
// cube-map loading from files.
//
// Retail: rp8.dll, Src\RenderPipeline\DX8\rp_dx8.cpp and dx8_texture.h.

#include "RP9Internal.h"
#include "ReadFile/ReadFile.h"
#include "Render/Slots.h"
#include "Image.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

// IRPTexture::GetImageInfo hands the caller's D3DX 8.1 D3DXIMAGE_INFO (d3dx8tex.h: Width, Height,
// Depth, MipLevels, Format, ResourceType, ImageFileFormat) to Rp9GetImageInfoFromMemory, whose
// record has the same tag and the same seven dwords; D3DXIFF_DDS is 4 in both (Shading's
// CTextureLibrary::LoadDDSTexture tests it).
static_assert(sizeof(_D3DXIMAGE_INFO) == 0x1C, "D3DX9 D3DXIMAGE_INFO is the D3DX8 7-dword record");

static_assert(offsetof(_D3DXIMAGE_INFO, Format) == 0x10, "D3DXIMAGE_INFO Format");

static_assert(offsetof(_D3DXIMAGE_INFO, ResourceType) == 0x14, "D3DXIMAGE_INFO ResourceType");

static_assert(offsetof(_D3DXIMAGE_INFO, ImageFileFormat) == 0x18, "D3DXIMAGE_INFO ImageFileFormat");

static_assert(D3DXIFF_DDS == 4 && D3DXIFF_DIB == 6, "D3DXIMAGE_FILEFORMAT ids 0..6 match D3DX8");

// Constants local to this file.
namespace
{
    // The faces of a cube texture (D3DCUBEMAP_FACES).
    constexpr int CUBE_FACE_COUNT = 6;
    // A palette SetTextureLevelData takes: 256 entries of red, green and blue bytes. The
    // converted entries are opaque (peFlags is the entry's alpha).
    constexpr int PALETTE_ENTRY_COUNT = 0x100;
    constexpr int PALETTE_ENTRY_BYTES = 3;
    constexpr unsigned char PALETTE_OPAQUE_ALPHA = 0xFF;
    // OpenTextureFileMap's result when the file mapping cannot be created.
    constexpr HRESULT FILE_MAPPING_FAILED = (HRESULT)-6;
} // namespace

// Types and helpers local to this file.
namespace
{
    enum TextureKind : unsigned long { TEXTURE_KIND_2D, TEXTURE_KIND_CUBE };
    struct Rp9TextureHandle
    {
        union
        {
            IDirect3DTexture9* Texture;         // Kind == TEXTURE_KIND_2D
            IDirect3DCubeTexture9* CubeTexture; // Kind == TEXTURE_KIND_CUBE
        };
        TextureKind Kind;
    };

    // level selects a mip for both texture kinds. An empty slot leaves the descriptor untouched.
    bool TextureGetDesc(Rp9TextureHandle* handle, UINT level, D3DSURFACE_DESC* desc)
    {
        IDirect3DTexture9* texture = handle->Kind != TEXTURE_KIND_2D ? nullptr : handle->Texture;
        if (texture != nullptr)
        {
            const HRESULT hr = texture->GetLevelDesc(level, desc);
            if (hr < 0)
            {
                FdumpHr("get_desc: %s", hr, __LINE__, __FILE__);
                return false;
            }
            return true;
        }
        IDirect3DCubeTexture9* cube = handle->Kind == TEXTURE_KIND_CUBE ? handle->CubeTexture : nullptr;
        if (cube == nullptr)
            return true;

        const HRESULT hr = cube->GetLevelDesc(level, desc);
        if (hr < 0)
        {
            FdumpHr("get_desc: %s", hr, __LINE__, __FILE__);
            return false;
        }
        return true;
    }

    // For a cube texture, level selects the face at mip zero.
    HRESULT TextureGetSubSurface(Rp9TextureHandle* handle, UINT level, IDirect3DSurface9** out)
    {
        HRESULT hr = E_FAIL;
        IDirect3DTexture9* texture = handle->Kind != TEXTURE_KIND_2D ? nullptr : handle->Texture;
        if (texture != nullptr)
            hr = texture->GetSurfaceLevel(level, out);
        else
        {
            IDirect3DCubeTexture9* cube = handle->Kind == TEXTURE_KIND_CUBE ? handle->CubeTexture : nullptr;
            if (cube != nullptr)
                hr = cube->GetCubeMapSurface((D3DCUBEMAP_FACES)(level), 0, out);
        }
        if (hr < 0)
            FdumpHr("get_subsurface: %s", hr, __LINE__, __FILE__);
        return hr;
    }
} // namespace

// Try the requested format before its ordered fallbacks. The caller's format stays unchanged.
// Retail: 0x06d0d628
Genresult DACOM_API CDirectX9::CreateTexture(int width, int height, unsigned int* format,
                                             unsigned int levels, unsigned int flags,
                                             void** outHandle)
{
    // The device is tested first; nothing is written to outHandle.
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING", "create_texture() called outside of device lifetime", __FILE__);
        return GR_GENERIC;
    }
    // flags & 1 -> GR_INVALID_PARMS (nothing written).
    if ((flags & 1) != 0)
        return GR_INVALID_PARMS;
    unsigned int winningFormat = PfIndex(0);
    // TEXTURE_SQUARE_ONLY through QueryDeviceAbility; the result is not checked. Square-only and
    // W != H -> both become the larger (signed compare).
    unsigned long squareOnly = 0;
    QueryDeviceAbility(Render::DEVICE_ABILITY_TEXTURE_SQUARE_ONLY, &squareOnly);
    if (width != height && squareOnly != 0)
    {
        if (width > height)
            height = width;
        else
            width = height;
    }
    // Try candidates in catalog order; keep the selected format and mip-chain policy.
    bool found = CheckTextureFormat(*format, 0, D3DRTYPE_TEXTURE);
    if (found)
    {
        winningFormat = *format;
    }
    else if (FormatClassKeyFromPfID(*format) != 0)
    {
        FormatClassNode* node = FindFormatClass(FormatClassKeyFromPfID(*format));
        if (node != nullptr)
        {
            for (unsigned int index = 0; index < node->Count; ++index)
            {
                if (CheckTextureFormat(node->Values[index], 0, D3DRTYPE_TEXTURE))
                {
                    found = true;
                    winningFormat = node->Values[index];
                    break;
                }
            }
        }
    }
    // Nothing usable -> NOTICE (the text ends in '\n').
    if (!found)
    {
        Rp9Fdump(FDUMP_NOTICE, __LINE__, "NOTICE",
                 "DX8RP: create_texture: cannot find suitable texture format.\n", __FILE__);
        return GR_GENERIC;
    }
    // *outHandle is written either way; the handle is a new Rp9TextureHandle {texture, 0}.
    IDirect3DTexture9* texture = nullptr;
    const HRESULT hr = m_Device->CreateTexture((UINT)width, (UINT)height,
                                              levels, 0,
                                              (D3DFORMAT)(PfToD3d(winningFormat)),
                                              D3DPOOL_MANAGED, &texture, nullptr);
    if (hr < 0)
        FdumpHr("create_texture: %s", hr, __LINE__, __FILE__);
    Rp9TextureHandle* handle = nullptr;
    if (texture != nullptr)
    {
        handle = new Rp9TextureHandle;
        handle->Texture = texture;
        handle->Kind = TEXTURE_KIND_2D;
    }
    *outHandle = handle;
    return (Genresult)(hr);
}

// Retail: 0x06d0d997
Genresult DACOM_API CDirectX9::DestroyTexture(void* handle)
{
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING", "destroy_texture() called outside of device lifetime", __FILE__);
        return GR_GENERIC;
    }
    Rp9TextureHandle* wrapper = static_cast<Rp9TextureHandle*>(handle);
    // An invalid handle/texture is reported and teardown carries on; the stage-unbind loop runs
    // only for a live texture.
    if (wrapper == nullptr || wrapper->Texture == nullptr)
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING", "destroy_texture: invalid texture\n", __FILE__);
    if (wrapper != nullptr && wrapper->Texture != nullptr)
        UnbindTextureHandle(wrapper);
    if (wrapper == nullptr)
        return GR_OK;

    // Release the texture, then free the handle.
    if (wrapper->Texture != nullptr)
    {
        wrapper->Texture->Release();
        wrapper->Texture = nullptr;
    }
    delete wrapper;
    return GR_OK;
}

Genresult DACOM_API CDirectX9::IsTexture(void* handle)
{
    const Genresult ready = NeedDeviceLifetime(
        "is_texture() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    Rp9TextureHandle* wrapper = static_cast<Rp9TextureHandle*>(handle);
    if (wrapper == nullptr || wrapper->Texture == nullptr)
        return GR_GENERIC;
    return GR_OK;
}

// For cubes, level selects a mip for the dimensions but a face at mip zero for the lock.
Genresult DACOM_API CDirectX9::LockTexture(void* textureHandle, int level, unsigned long* outInfo)
{
    void* handle = textureHandle;
    unsigned long* out = outInfo;
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING", "lock_texture() called outside of device lifetime", __FILE__);
        return GR_GENERIC;
    }
    if (handle == nullptr)
        return GR_INVALID_PARMS;
    Rp9TextureHandle* wrapper = static_cast<Rp9TextureHandle*>(handle);
    D3DSURFACE_DESC desc;
    if (!TextureGetDesc(wrapper, (UINT)level, &desc))
        return GR_GENERIC;
    IDirect3DSurface9* surface = nullptr;
    HRESULT hr = TextureGetSubSurface(wrapper, (UINT)level, &surface);
    if (hr < 0)
    {
        if (surface != nullptr)
        {
            surface->Release();
            surface = nullptr;
        }
        return GR_GENERIC;
    }
    // USE_SYSLOCK ? 0 : D3DLOCK_NOSYSLOCK.
    const unsigned long lockFlags = (m_SwapFlags & SWAP_FLAG_USE_SYSLOCK) != 0 ? 0ul : D3DLOCK_NOSYSLOCK;
    D3DLOCKED_RECT locked;
    hr = surface->LockRect(&locked, nullptr, lockFlags);
    if (hr < 0)
        FdumpHr("lock_texture: %s", hr, __LINE__, __FILE__);
    // out is written whatever the lock returned.
    out[4] = PfIndex((unsigned int)desc.Format);
    out[0] = desc.Width;
    out[1] = desc.Height;
    out[2] = (unsigned long)locked.Pitch;
    out[3] = (unsigned long)locked.pBits;
    surface->Release();
    surface = nullptr;
    return (Genresult)(hr);
}

// Retail: 0x06d0e1af
Genresult DACOM_API CDirectX9::UnlockTexture(void* handle, int level)
{
    if (m_Device == nullptr)
    {
        // Reuses LockTexture's message verbatim.
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING", "lock_texture() called outside of device lifetime", __FILE__);
        return GR_GENERIC;
    }
    if (handle == nullptr)
        return GR_INVALID_PARMS;
    Rp9TextureHandle* wrapper = static_cast<Rp9TextureHandle*>(handle);
    IDirect3DSurface9* surface = nullptr;
    HRESULT hr = TextureGetSubSurface(wrapper, (UINT)level, &surface);
    if (hr < 0)
    {
        if (surface != nullptr)
        {
            surface->Release();
            surface = nullptr;
        }
        return GR_GENERIC;
    }
    hr = surface->UnlockRect();
    surface->Release();
    surface = nullptr;
    return (Genresult)(hr);
}

// Retail: 0x06d0e3d9
Genresult DACOM_API CDirectX9::GetTextureFormat(void* handle, int* outFormat)
{
    // A null handle returns GR_INVALID_PARMS without a dump.
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING",
                 "get_texture_format() called outside of device lifetime", __FILE__);
        return GR_GENERIC;
    }
    Rp9TextureHandle* wrapper = static_cast<Rp9TextureHandle*>(handle);
    if (wrapper == nullptr)
        return GR_INVALID_PARMS;
    if (wrapper->Texture == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING", "get_texture_format: invalid texture\n", __FILE__);
        return GR_GENERIC;
    }
    // A handle tagged neither 0 nor 1 reports success with the descriptor untouched, which
    // starts zeroed.
    D3DSURFACE_DESC desc;
    memset(&desc, 0, sizeof(desc));
    if (!TextureGetDesc(wrapper, 0, &desc))
        return GR_GENERIC;
    *outFormat = (int)(PfIndex((unsigned int)desc.Format));
    return GR_OK;
}

// Cube textures report six faces in outLevels, regardless of mip count.
Genresult DACOM_API CDirectX9::GetTextureDim(void* handle, unsigned int* outW, unsigned int* outH,
                                             int* outLevels)
{
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING", "get_texture_dim() called outside of device lifetime", __FILE__);
        return GR_GENERIC;
    }
    Rp9TextureHandle* wrapper = static_cast<Rp9TextureHandle*>(handle);
    if (wrapper == nullptr || wrapper->Texture == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING", "set_texture_dim: invalid texture\n", __FILE__);
        return GR_GENERIC;
    }
    // The descriptor starts zeroed, for when TextureGetDesc fails or the tag is neither 0 nor 1.
    D3DSURFACE_DESC desc;
    memset(&desc, 0, sizeof(desc));
    TextureGetDesc(wrapper, 0, &desc);
    *outW = desc.Width;
    *outH = desc.Height;
    if (wrapper->Kind == TEXTURE_KIND_2D)
        *outLevels = (int)(wrapper->Texture->GetLevelCount());
    else if (wrapper->Kind == TEXTURE_KIND_CUBE)
        *outLevels = CUBE_FACE_COUNT;
    return GR_OK;
}

Genresult DACOM_API CDirectX9::GetTextureInterface(void* /*handle*/, void* /*param2*/,
                                                   void* /*param3*/)
{
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING",
                 "get_texture_interface() called outside of device lifetime", __FILE__);
        return GR_GENERIC;
    }
    return GR_NOT_IMPLEMENTED;
}

// Unbind the texture even when the LOD setting skips this level. pitch counts source bytes per row.
// Retail: 0x06d0ea78
Genresult DACOM_API CDirectX9::SetTextureLevelData(void* handle, int level, int srcW, int srcH,
                                                   unsigned int pitch, unsigned int* srcFormat,
                                                   const void* pixels, void* /*param8*/,
                                                   void* palette)
{
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING",
                 "set_texture_level_data() called outside of device lifetime", __FILE__);
        return GR_GENERIC;
    }
    // The eighth argument is never read. The texts have a leading space and the 'passsed'
    // spelling.
    Rp9TextureHandle* wrapper = static_cast<Rp9TextureHandle*>(handle);
    if (wrapper == nullptr || wrapper->Texture == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING",
                 " set_texture_level_data: invalid texture handle passsed", __FILE__);
        return GR_INVALID_PARMS;
    }
    if (*srcFormat == 0)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING",
                 " set_texture_level_data: invalid src format passed", __FILE__);
        return GR_INVALID_PARMS;
    }
    UnbindTextureHandle(wrapper);
    // A non-zero level with PIPELINE_STATE_TEXTURE_LOD off -> GR_OK.
    if (level != 0 && PipelineStateValue(Render::PIPELINE_STATE_TEXTURE_LOD) == 0)
        return GR_OK;
    // The descriptor of level 0 (its format result is never used).
    D3DSURFACE_DESC level0Desc;
    if (!TextureGetDesc(wrapper, 0, &level0Desc))
        return GR_GENERIC;
    IDirect3DSurface9* surface = nullptr;
    HRESULT hr = TextureGetSubSurface(wrapper, (UINT)level, &surface);
    if (hr < 0)
    {
        if (surface != nullptr)
        {
            surface->Release();
            surface = nullptr;
        }
        return GR_GENERIC;
    }
    // A GetDesc failure here is reported as 'get_texture_dim'.
    RECT srcRect;
    SetRect(&srcRect, 0, 0, srcW, srcH);
    DWORD filter = D3DX_FILTER_NONE;
    D3DSURFACE_DESC desc;
    hr = surface->GetDesc(&desc);
    if (hr < 0)
    {
        FdumpHr("get_texture_dim: %s", hr, __LINE__, __FILE__);
        surface->Release();
        surface = nullptr;
        return (Genresult)(hr);
    }
    // A size mismatch switches the filter to D3DX_FILTER_TRIANGLE.
    if (desc.Width != (UINT)srcW || desc.Height != (UINT)srcH)
        filter = D3DX_FILTER_TRIANGLE;
    // An RGB palette becomes PALETTE_ENTRY_COUNT opaque PALETTEENTRY.
    PALETTEENTRY paletteEntries[PALETTE_ENTRY_COUNT];
    const PALETTEENTRY* srcPalette = nullptr;
    if (palette != nullptr)
    {
        srcPalette = paletteEntries;
        const unsigned char* paletteBytes = static_cast<const unsigned char*>(palette);
        for (int index = 0; index < PALETTE_ENTRY_COUNT; ++index)
        {
            const unsigned char* entry = paletteBytes + index * PALETTE_ENTRY_BYTES;
            paletteEntries[index].peRed = entry[0];
            paletteEntries[index].peGreen = entry[1];
            paletteEntries[index].peBlue = entry[2];
            paletteEntries[index].peFlags = PALETTE_OPAQUE_ALPHA;
        }
    }
    // Stands in for D3DXLoadSurfaceFromMemory.
    hr = Rp9LoadSurfaceFromMemory(surface, nullptr, nullptr, pixels,
                                  (D3DFORMAT)(PfToD3d(*srcFormat)), pitch,
                                  srcPalette, &srcRect, filter, 0);
    if (hr < 0)
        FdumpHr("set_texture_level_data: %s", hr, __LINE__, __FILE__);
    surface->Release();
    surface = nullptr;
    return (Genresult)(hr);
}

// Blit through temporary surfaces; preserve release order on every failure.
// Rp9LoadSurfaceFromSurface (Image.cpp) replaces the D3DX 8.1 blit.
Genresult DACOM_API CDirectX9::BlitTexture(void* dstHandle, int dstLevel, void* srcHandle, int srcLevel)
{
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING", "blit_texture() called outside of device lifetime", __FILE__);
        return GR_GENERIC;
    }
    // A null handle (or texture) reports SetTextureLevelData's text.
    Rp9TextureHandle* dstWrapper = static_cast<Rp9TextureHandle*>(dstHandle);
    if (dstWrapper == nullptr || dstWrapper->Texture == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING",
                 " set_texture_level_data: invalid texture handle passsed", __FILE__);
        return GR_INVALID_PARMS;
    }
    Rp9TextureHandle* srcWrapper = static_cast<Rp9TextureHandle*>(srcHandle);
    if (srcWrapper == nullptr || srcWrapper->Texture == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING",
                 " set_texture_level_data: invalid texture handle passsed", __FILE__);
        return GR_INVALID_PARMS;
    }
    IDirect3DSurface9* dstSurf = nullptr;
    HRESULT hr = TextureGetSubSurface(dstWrapper, (UINT)dstLevel, &dstSurf);
    if (hr < 0)
    {
        if (dstSurf != nullptr)
        {
            dstSurf->Release();
            dstSurf = nullptr;
        }
        return GR_GENERIC;
    }
    // A source failure releases both.
    IDirect3DSurface9* srcSurf = nullptr;
    hr = TextureGetSubSurface(srcWrapper, (UINT)srcLevel, &srcSurf);
    if (hr < 0)
    {
        if (srcSurf != nullptr)
        {
            srcSurf->Release();
            srcSurf = nullptr;
        }
        dstSurf->Release();
        dstSurf = nullptr;
        return GR_GENERIC;
    }
    // Stands in for D3DXLoadSurfaceFromSurface; no text on failure.
    hr = Rp9LoadSurfaceFromSurface(dstSurf, nullptr, nullptr, srcSurf, nullptr, nullptr,
                                   D3DX_FILTER_POINT, 0);
    srcSurf->Release();
    srcSurf = nullptr;
    dstSurf->Release();
    dstSurf = nullptr;
    return (Genresult)(hr);
}

// Unsupported: no device call.
Genresult DACOM_API CDirectX9::SetRenderTarget(void* /*handle*/, void* /*param2*/, void* /*param3*/)
{
    if ((m_DeviceReady & DEVICE_READY_BUFFERS) == 0)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING",
                 "set_render_target() called outside of create_buffers/destroy_buffers", __FILE__);
        return GR_GENERIC;
    }
    return GR_NOT_IMPLEMENTED;
}

Genresult DACOM_API CDirectX9::GetRenderTarget(void* /*handle*/)
{
    if ((m_DeviceReady & DEVICE_READY_BUFFERS) == 0)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING",
                 "get_render_target() called outside of create_buffers/destroy_buffers", __FILE__);
        return GR_GENERIC;
    }
    return GR_NOT_IMPLEMENTED;
}

// type is a D3D8 D3DTSS_* number; the D3D8 states D3D9 moved to sampler states go through
// SetSamplerState (Rp9SetStageState).
Genresult DACOM_API CDirectX9::SetTextureStageState(int stage, int type, int value)
{
    const Genresult ready = NeedBuffers(
        "set_texture_stage_state() called outside of create_buffers/destroy_buffers", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    Rp9TextureStageState& cache = m_DeviceStates.TextureStates[stage][type];
    if (cache.Valid != 0 && cache.Value == (unsigned long)value)
        return GR_OK;
    const HRESULT hr = Rp9SetStageState(m_Device, (DWORD)stage, (unsigned long)type,
                                        (DWORD)value);
    cache.Valid = hr >= 0 ? 1 : 0;
    if (cache.Valid != 0)
        cache.Value = (unsigned long)value;
    return GR_OK;
}

// Retail: 0x06d0fcd5
Genresult DACOM_API CDirectX9::GetTextureStageState(int stage, int type, int* out)
{
    const Genresult ready = NeedBuffers(
        "get_texture_stage_state() called outside of create_buffers/destroy_buffers", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    *out = (int)m_DeviceStates.ReadTextureStageState(m_Device, (unsigned long)stage,
                                                  (unsigned long)type);
    return GR_OK;
}

// Retail: 0x06d0fdd2
Genresult DACOM_API CDirectX9::SetTextureStageTransform(int stage, const float* m16)
{
    const Genresult ready = NeedBuffers(
        "set_texture_stage_transform() called outside of create_buffers/destroy_buffers", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    // The transform is committed at once.
    Rp9TransformCache& cache = m_DeviceStates.TextureTransforms[(unsigned int)stage];
    cache.StoreTransposed(m16);
    cache.Commit(m_Device, (D3DTRANSFORMSTATETYPE)((unsigned long)stage + D3DTS_TEXTURE0));
    return GR_OK;
}

// Retail: 0x06d0ff7d
Genresult DACOM_API CDirectX9::GetTextureStageTransform(int stage, float* out16)
{
    const Genresult ready = NeedBuffers(
        "get_texture_stage_transform() called outside of create_buffers/destroy_buffers", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    m_DeviceStates.TextureTransforms[(unsigned int)stage].LoadTransposed(out16);
    return GR_OK;
}

// Retail: 0x06d100d3
Genresult DACOM_API CDirectX9::SetTextureStageTexture(int stage, void* handle)
{
    const Genresult ready = NeedBuffers(
        "set_texture_stage_texture() called outside of create_buffers/destroy_buffers", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    // Nothing happens while PIPELINE_STATE_TEXTURE is off. A handle without a texture is
    // reported and bound as null.
    if (PipelineStateValue(Render::PIPELINE_STATE_TEXTURE) == 0)
        return GR_OK;
    Rp9TextureBinding& cache = m_DeviceStates.TextureBindings[(unsigned int)stage];
    if (cache.Valid != 0 && cache.Handle == handle)
        return GR_OK;
    IDirect3DTexture9* texture = nullptr;
    if (handle != nullptr)
    {
        Rp9TextureHandle* wrapper = static_cast<Rp9TextureHandle*>(handle);
        if (wrapper->Texture == nullptr)
            Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING", "set_texture_stage_texture: invalid texture\n", __FILE__);
        texture = wrapper->Texture;
    }
    const HRESULT hr = m_Device->SetTexture((unsigned long)stage, texture);
    if (hr >= 0)
    {
        cache.Handle = handle;
        cache.Valid = 1;
    }
    return GR_OK;
}

// Return the cached handle without taking a reference. Disabled texturing hides the binding.
// Retail: 0x06d10247
Genresult DACOM_API CDirectX9::GetTextureStageTexture(int stage, void** out)
{
    const Genresult ready = NeedBuffers(
        "get_texture_stage_texture() called outside of create_buffers/destroy_buffers", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    void* result = nullptr;
    if (PipelineStateValue(Render::PIPELINE_STATE_TEXTURE) != 0)
    {
        Rp9TextureBinding& cache = m_DeviceStates.TextureBindings[(unsigned int)stage];
        if (cache.Valid == 0)
        {
            cache.Valid = 1;
            cache.Handle = nullptr;
        }
        result = cache.Handle;
    }
    *out = result;
    return GR_OK;
}

// Capture the adapter's front buffer and crop to the client area in windowed mode.
// Retail: 0x06d13d70
Genresult DACOM_API CDirectX9::PrintScreen(void* parentFileSystem, const char* fileName)
{
    const Genresult ready = NeedBuffers(
        "print_screen() called outside of create_buffers/destroy_buffers", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    // Both argument failures return GR_INVALID_PARMS.
    if (parentFileSystem != nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING", "IFilesystem parent not yet supported", __FILE__);
        return GR_INVALID_PARMS;
    }
    if (fileName == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING", "filename not specified", __FILE__);
        return GR_INVALID_PARMS;
    }
    // The extension table's ids are D3DXIMAGE_FILEFORMAT.
    char text[0x2000];
    const char* extension = strrchr(fileName, '.');
    if (extension == nullptr || *extension == '\0')
    {
        _snprintf(text, sizeof(text), "couldnt find appropriate extension for %s", fileName);
        text[sizeof(text) - 1] = '\0';
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING", text, __FILE__);
        return GR_GENERIC;
    }
    struct PrintScreenFormat
    {
        const char* Extension;
        unsigned long Format;
    };
    const PrintScreenFormat formats[] = {
        {".BMP", D3DXIFF_BMP}, {".JPG", D3DXIFF_JPG}, {".TGA", D3DXIFF_TGA},
        {".PNG", D3DXIFF_PNG}, {".DDS", D3DXIFF_DDS}, {".PPM", D3DXIFF_PPM},
        {".DIB", D3DXIFF_DIB},
    };
    const int FORMAT_COUNT = _countof(formats);
    int formatIndex = 0;
    for (formatIndex = 0; formatIndex < FORMAT_COUNT; ++formatIndex)
    {
        if (_stricmp(extension, formats[formatIndex].Extension) == 0)
            break;
    }
    if (formatIndex >= FORMAT_COUNT)
    {
        _snprintf(text, sizeof(text), "couldnt find appropriate extension for %s", fileName);
        text[sizeof(text) - 1] = '\0';
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING", text, __FILE__);
        return GR_GENERIC;
    }
    D3DDISPLAYMODE mode;
    HRESULT hr = m_D3D->GetAdapterDisplayMode(m_AdapterIndex, &mode);
    if (hr < 0)
    {
        FdumpHr("print_screen_get_display_mode: %s", hr, __LINE__, __FILE__);
        return (Genresult)(hr);
    }
    // D3D9: CreateImageSurface -> CreateOffscreenPlainSurface(D3DPOOL_SYSTEMMEM);
    // GetFrontBuffer(surf) -> GetFrontBufferData(swap chain 0, surf). Both want an A8R8G8B8
    // system-memory surface of the display-mode size, as in D3D8.
    IDirect3DSurface9* surface = nullptr;
    hr = m_Device->CreateOffscreenPlainSurface(mode.Width, mode.Height, D3DFMT_A8R8G8B8,
                                              D3DPOOL_SYSTEMMEM, &surface, nullptr);
    if (hr < 0)
    {
        FdumpHr("print_screen_create_copy: %s", hr, __LINE__, __FILE__);
        if (surface != nullptr)
        {
            surface->Release();
            surface = nullptr;
        }
        return (Genresult)(hr);
    }
    hr = m_Device->GetFrontBufferData(0, surface);
    if (hr < 0)
    {
        FdumpHr("print_screen_get_front_buffer: %s", hr, __LINE__, __FILE__);
        if (surface != nullptr)
        {
            surface->Release();
            surface = nullptr;
        }
        return (Genresult)(hr);
    }
    // Windowed (m_Mode.Fullscreen == 0): the source rect is the window's client area in screen
    // coordinates: SetRect from the mode size with m_Hwnd, or from m_WindowX/Y/W/H with
    // m_WindowOverride when that is set; then GetClientRect overwrites it and
    // MapWindowPoints(window, 0, rect, 2) maps it. The front buffer copy holds the adapter's
    // monitor only, so the rect is moved by that monitor's top left corner (0, 0 on the main
    // monitor). Fullscreen passes no rect.
    RECT clientRect;
    RECT* sourceRect = nullptr;
    if (m_Mode.Fullscreen == 0)
    {
        sourceRect = &clientRect;
        HWND window = nullptr;
        if (m_WindowOverride == nullptr)
        {
            window = m_Hwnd;
            SetRect(&clientRect, 0, 0, m_Mode.Width, m_Mode.Height);
        }
        else
        {
            window = m_WindowOverride;
            SetRect(&clientRect, m_WindowX, m_WindowY, m_WindowX + m_WindowW, m_WindowY + m_WindowH);
        }
        GetClientRect(window, sourceRect);
        MapWindowPoints(window, nullptr, reinterpret_cast<POINT*>(sourceRect), 2);
        MONITORINFO monitor;
        monitor.cbSize = sizeof(monitor);
        if (GetMonitorInfoA(m_D3D->GetAdapterMonitor(m_AdapterIndex), &monitor))
            OffsetRect(sourceRect, -monitor.rcMonitor.left, -monitor.rcMonitor.top);
    }
    hr = Rp9SaveSurfaceToFileA(fileName,
                               (D3DXIMAGE_FILEFORMAT)(formats[formatIndex].Format),
                               surface, nullptr, sourceRect);
    if (hr < 0)
    {
        FdumpHr("print_screen_save_surface: %s", hr, __LINE__, __FILE__);
        if (surface != nullptr)
        {
            surface->Release();
            surface = nullptr;
        }
        return (Genresult)(hr);
    }
    if (surface != nullptr)
    {
        surface->Release();
        surface = nullptr;
    }
    return GR_OK;
}

// Types and helpers local to this file.
namespace
{
    // The file mapping LoadTexture and LoadCubemap open around the image decode (the same
    // sequence in both).
    struct Rp9TextureFileMap
    {
        IFileSystem* FileSystem;
        int Handle;
        int Mapping;
        unsigned long Size;
        int View;
    };

    // GR_NOT_FOUND when the open fails, FILE_MAPPING_FAILED when the mapping fails, S_OK for a
    // non-zero view (a zero view keeps GR_GENERIC).
    HRESULT OpenTextureFileMap(Rp9TextureFileMap* map, const char* name)
    {
        map->Handle = (int)NO_FILE_HANDLE;
        map->Size = 0;
        map->View = 0;
        FileSystemDesc desc;
        desc.Init(name, "FileSystem");
        HRESULT hr = (HRESULT)GR_GENERIC;
        map->Handle = map->FileSystem->OpenByDesc(&desc);
        if (map->Handle == (int)NO_FILE_HANDLE)
            return (HRESULT)GR_NOT_FOUND;
        map->Size = map->FileSystem->GetSize((unsigned long)map->Handle, 0);
        map->Mapping = map->FileSystem->CreateMapping((unsigned long)map->Handle, 0, PAGE_READONLY, 0, 0, 0);
        if (map->Mapping == (int)NO_FILE_HANDLE)
            return FILE_MAPPING_FAILED;
        map->View = map->FileSystem->MapFileView((unsigned long)map->Mapping, FILE_MAP_READ, 0, 0, 0);
        if (map->View != 0)
            hr = S_OK;
        return hr;
    }

    void CloseTextureFileMap(Rp9TextureFileMap* map)
    {
        if (map->Handle == (int)NO_FILE_HANDLE)
            return;
        if (map->Mapping != (int)NO_FILE_HANDLE)
        {
            if (map->View != 0)
            {
                map->FileSystem->UnmapFileView((unsigned long)map->View);
                map->View = 0;
            }
            map->FileSystem->CloseFile((unsigned long)map->Mapping);
        }
        map->FileSystem->CloseFile((unsigned long)map->Handle);
        map->Handle = (int)NO_FILE_HANDLE;
    }

    // Only for FILE_MAPPING_FAILED; "<null>" stands in for a null name.
    void FdumpTextureMapping(const char* format, IFileSystem* fileSystem, const char* name, int line)
    {
        char text[0x2000];
        _snprintf(text, sizeof(text), format,
                  (unsigned int)((uintptr_t)fileSystem),
                  name != nullptr ? name : "<null>");
        text[sizeof(text) - 1] = '\0';
        Rp9Fdump(FDUMP_WARNING, line, "WARNING", text, __FILE__);
    }
} // namespace

// Rp9CreateTextureFromFileInMemory (Image.cpp) replaces the D3DX 8.1 loader.
// RP9-GAP: Image.cpp, not D3DX 8.1, decides the created format and mip chain for a file.
// Retail: 0x06d148d4
Genresult DACOM_API CDirectX9::LoadTexture(IFileSystem* fileSystem, const char* fileName,
                                           void** outHandle)
{
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING", "load_texture() called outside of device lifetime", __FILE__);
        return GR_GENERIC;
    }
    // A reference on fileSystem is held for the whole call.
    Rp9TextureFileMap map;
    map.FileSystem = fileSystem;
    if (fileSystem != nullptr)
        fileSystem->AddRef();
    HRESULT hr = OpenTextureFileMap(&map, fileName);
    if (hr < 0)
    {
        // Only the mapping failure is reported.
        if (hr == FILE_MAPPING_FAILED)
            FdumpTextureMapping("load_texture: couldnt create file mapping %x %s", fileSystem,
                                fileName, __LINE__);
    }
    else
    {
        // Rp9CreateTextureFromFileInMemory (Image.cpp) takes the arguments of
        // D3DXCreateTextureFromFileInMemory.
        IDirect3DTexture9* texture = nullptr;
        hr = Rp9CreateTextureFromFileInMemory(m_Device,
                                              (const void*)(
                                                  (uintptr_t)map.View),
                                              map.Size, &texture);
        if (hr < 0)
            FdumpHr("load_texture: %s", hr, __LINE__, __FILE__);
        if (hr >= 0)
        {
            // *outHandle is written either way.
            Rp9TextureHandle* handle = nullptr;
            if (texture != nullptr)
            {
                handle = new Rp9TextureHandle;
                handle->Texture = texture;
                handle->Kind = TEXTURE_KIND_2D;
            }
            *outHandle = handle;
        }
    }
    CloseTextureFileMap(&map);
    if (fileSystem != nullptr)
        fileSystem->Release();
    return (Genresult)(hr);
}

// Rp9LoadSurfaceFromFileInMemory (Image.cpp) replaces the D3DX 8.1 loader, with the same
// arguments.
// Retail: 0x06d1455e
Genresult DACOM_API CDirectX9::LoadSurfaceData(void* handle, int level, unsigned int srcSize,
                                               const void* srcData)
{
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING",
                 "load_surface_from_file() called outside of device lifetime", __FILE__);
        return GR_GENERIC;
    }
    Rp9TextureHandle* wrapper = static_cast<Rp9TextureHandle*>(handle);
    if (wrapper == nullptr || wrapper->Texture == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING", "load_tga_surface_data: invalid texture\n", __FILE__);
        return GR_INVALID_PARMS;
    }
    IDirect3DSurface9* surface = nullptr;
    const HRESULT subHr = TextureGetSubSurface(wrapper, (UINT)level, &surface);
    if (subHr < 0)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING",
                 "load_tga_surface_data: invalid sub surface specified\n", __FILE__);
        if (surface != nullptr)
        {
            surface->Release();
            surface = nullptr;
        }
        return GR_INVALID_PARMS;
    }
    // Stands in for D3DXLoadSurfaceFromFileInMemory.
    const HRESULT hr = Rp9LoadSurfaceFromFileInMemory(surface, nullptr, nullptr, srcData, srcSize,
                                                      nullptr, D3DX_FILTER_NONE, 0, nullptr);
    if (hr < 0)
        FdumpHr("load_surface_data: %s", hr, __LINE__, __FILE__);
    if (surface != nullptr)
    {
        surface->Release();
        surface = nullptr;
    }
    return (Genresult)(hr);
}

// The image info record has the D3DX8 layout (asserted at the top of the file).
// Retail: 0x06d152e4
Genresult DACOM_API CDirectX9::GetImageInfo(_D3DXIMAGE_INFO* info, unsigned int srcSize,
                                            const void* srcData)
{
    // Rp9GetImageInfoFromMemory stands in for D3DXGetImageInfoFromFileInMemory. Without a
    // device it reports LoadTexture's text.
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING", "load_texture() called outside of device lifetime", __FILE__);
        return GR_GENERIC;
    }
    return (Genresult)(Rp9GetImageInfoFromMemory(srcData, srcSize, info));
}

// Rp9CreateCubeTextureFromFileInMemory (Image.cpp) replaces the D3DX 8.1 loader.
// Retail: 0x06d14dd7
Genresult DACOM_API CDirectX9::LoadCubemap(IFileSystem* fileSystem, const char* fileName,
                                           void** outHandle)
{
    // LoadTexture's body with the cube-map ability gate, its own texts/lines, the cube loader
    // and handle tag 1.
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING", "load_cubemap() called outside of device lifetime", __FILE__);
        return GR_GENERIC;
    }
    // TEXTURE_CUBEMAPS off -> GR_NOT_IMPLEMENTED before fileSystem is touched.
    HRESULT hr = (HRESULT)GR_NOT_IMPLEMENTED;
    if (m_Ability[Render::DEVICE_ABILITY_TEXTURE_CUBEMAPS] == 0)
        return (Genresult)(hr);
    Rp9TextureFileMap map;
    map.FileSystem = fileSystem;
    if (fileSystem != nullptr)
        fileSystem->AddRef();
    hr = OpenTextureFileMap(&map, fileName);
    if (hr < 0)
    {
        // The text for the cube path is spelled "maopping".
        if (hr == FILE_MAPPING_FAILED)
            FdumpTextureMapping("load_texture: couldnt create file maopping %x %s", fileSystem,
                                fileName, __LINE__);
    }
    else
    {
        // Stands in for D3DXCreateCubeTextureFromFileInMemory.
        IDirect3DCubeTexture9* cubeTexture = nullptr;
        hr = Rp9CreateCubeTextureFromFileInMemory(m_Device,
                                                  (const void*)(
                                                      (uintptr_t)map.View),
                                                  map.Size, &cubeTexture);
        if (hr < 0)
            FdumpHr("load_texture: %s", hr, __LINE__, __FILE__);
        if (hr >= 0)
        {
            // Handle tag 1 marks a cube texture.
            Rp9TextureHandle* handle = nullptr;
            if (cubeTexture != nullptr)
            {
                handle = new Rp9TextureHandle;
                handle->CubeTexture = cubeTexture;
                handle->Kind = TEXTURE_KIND_CUBE;
            }
            *outHandle = handle;
        }
    }
    CloseTextureFileMap(&map);
    if (fileSystem != nullptr)
        fileSystem->Release();
    return (Genresult)(hr);
}
