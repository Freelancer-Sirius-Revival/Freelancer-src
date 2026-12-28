// The textures of the render pipeline: creation, locking, blits, texture stages, the screen shot
// and loading from files.
//
// Retail: rp8.dll, Src\RenderPipeline\DX8\rp_dx8.cpp and dx8_texture.h.

#include "RP9Internal.h"
#include "ReadFile/MappedFile.h"
#include "Render/Slots.h"
#include "Image.h"
#include "Decomp/TextBuffer.h"

#include <cstdint>
#include <cstdio>
#include <cstring>

#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

// Constants local to this file.
namespace
{
    constexpr int CUBE_FACE_COUNT = 6;
    // A palette is 256 entries of red, green and blue bytes.
    constexpr int PALETTE_ENTRY_COUNT = 0x100;
    constexpr int PALETTE_ENTRY_BYTES = 3;
    constexpr unsigned char PALETTE_OPAQUE_ALPHA = 0xFF;
    constexpr HRESULT FILE_MAPPING_FAILED = (HRESULT)-6;
} // namespace

struct RpTextureHandle
{
    enum TextureKind : unsigned long { TEXTURE_KIND_2D, TEXTURE_KIND_CUBE };

    union
    {
        IDirect3DTexture9* Texture;         // Kind == TEXTURE_KIND_2D
        IDirect3DCubeTexture9* CubeTexture; // Kind == TEXTURE_KIND_CUBE
    };
    TextureKind Kind;
};

// Helpers local to this file.
namespace
{
    // Null without a texture. Takes over the reference.
    RpTextureHandle* NewTextureHandle(IDirect3DTexture9* texture)
    {
        if (texture == nullptr)
            return nullptr;
        RpTextureHandle* handle = new RpTextureHandle;
        handle->Texture = texture;
        handle->Kind = RpTextureHandle::TEXTURE_KIND_2D;
        return handle;
    }

    RpTextureHandle* NewTextureHandle(IDirect3DCubeTexture9* texture)
    {
        if (texture == nullptr)
            return nullptr;
        RpTextureHandle* handle = new RpTextureHandle;
        handle->CubeTexture = texture;
        handle->Kind = RpTextureHandle::TEXTURE_KIND_CUBE;
        return handle;
    }

    // For a cube texture too, level selects a mip level. An unknown kind leaves desc unchanged.
    bool TextureGetDesc(RpTextureHandle const* handle, UINT level, D3DSURFACE_DESC* desc)
    {
        IDirect3DTexture9* texture = handle->Kind != RpTextureHandle::TEXTURE_KIND_2D ? nullptr : handle->Texture;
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
        IDirect3DCubeTexture9* cube = handle->Kind == RpTextureHandle::TEXTURE_KIND_CUBE ? handle->CubeTexture : nullptr;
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

    // For a cube texture, level selects the face.
    HRESULT TextureGetSubSurface(RpTextureHandle const* handle, UINT level, IDirect3DSurface9** out)
    {
        HRESULT hr = E_FAIL;
        IDirect3DTexture9* texture = handle->Kind != RpTextureHandle::TEXTURE_KIND_2D ? nullptr : handle->Texture;
        if (texture != nullptr)
            hr = texture->GetSurfaceLevel(level, out);
        else
        {
            IDirect3DCubeTexture9* cube = handle->Kind == RpTextureHandle::TEXTURE_KIND_CUBE ? handle->CubeTexture : nullptr;
            if (cube != nullptr)
                hr = cube->GetCubeMapSurface((D3DCUBEMAP_FACES)(level), 0, out);
        }
        if (hr < 0)
            FdumpHr("get_subsurface: %s", hr, __LINE__, __FILE__);
        return hr;
    }
} // namespace

// *format is not changed when another format is used.
// Retail: 0x06d0d628
Genresult DACOM_API CDirectX9::CreateTexture(int width, int height, unsigned int const* format,
                                             unsigned int levels, unsigned int flags,
                                             RpTextureHandle** outHandle)
{
    const Genresult ready =
        NeedDeviceLifetime("create_texture() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    if ((flags & 1) != 0)
        return GR_INVALID_PARMS;
    unsigned int winningFormat = PfIndex(0);
    // A device that needs square textures gets the larger of both sizes.
    unsigned long squareOnly = 0;
    QueryDeviceAbility(Render::DEVICE_ABILITY_TEXTURE_SQUARE_ONLY, &squareOnly);
    if (width != height && squareOnly != 0)
    {
        if (width > height)
            height = width;
        else
            width = height;
    }
    bool found = CheckTextureFormat(*format, 0, D3DRTYPE_TEXTURE);
    if (found)
    {
        winningFormat = *format;
    }
    else if (FormatClassKeyFromPfID(*format) != 0)
    {
        for (const unsigned int candidate : m_FormatClasses[FormatClassKeyFromPfID(*format)])
        {
            if (CheckTextureFormat(candidate, 0, D3DRTYPE_TEXTURE))
            {
                found = true;
                winningFormat = candidate;
                break;
            }
        }
    }
    if (!found)
    {
        Rp9Fdump(FDUMP_NOTICE, __LINE__, "NOTICE",
                 "DX8RP: create_texture: cannot find suitable texture format.\n", __FILE__);
        return GR_GENERIC;
    }
    IDirect3DTexture9* texture = nullptr;
    const HRESULT hr = m_Device->CreateTexture((UINT)width, (UINT)height,
                                              levels, 0,
                                              (D3DFORMAT)(PfToD3d(winningFormat)),
                                              D3DPOOL_MANAGED, &texture, nullptr);
    if (hr < 0)
        FdumpHr("create_texture: %s", hr, __LINE__, __FILE__);
    *outHandle = NewTextureHandle(texture);
    return (Genresult)(hr);
}

// Retail: 0x06d0d997
Genresult DACOM_API CDirectX9::DestroyTexture(RpTextureHandle* handle)
{
    const Genresult ready =
        NeedDeviceLifetime("destroy_texture() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    if (handle == nullptr || handle->Texture == nullptr)
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING", "destroy_texture: invalid texture\n", __FILE__);
    if (handle != nullptr && handle->Texture != nullptr)
        UnbindTextureHandle(handle);
    if (handle == nullptr)
        return GR_OK;

    if (handle->Texture != nullptr)
    {
        handle->Texture->Release();
        handle->Texture = nullptr;
    }
    delete handle;
    return GR_OK;
}

Genresult DACOM_API CDirectX9::IsTexture(RpTextureHandle const* handle)
{
    const Genresult ready = NeedDeviceLifetime(
        "is_texture() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    if (handle == nullptr || handle->Texture == nullptr)
        return GR_GENERIC;
    return GR_OK;
}

// level selects a mip level, or the face of a cube texture.
Genresult DACOM_API CDirectX9::LockTexture(RpTextureHandle* handle, int level, RpLockedSurface* outInfo)
{
    RpLockedSurface* out = outInfo;
    const Genresult ready = NeedDeviceLifetime("lock_texture() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    if (handle == nullptr)
        return GR_INVALID_PARMS;
    D3DSURFACE_DESC desc;
    if (!TextureGetDesc(handle, (UINT)level, &desc))
        return GR_GENERIC;
    ComPtr<IDirect3DSurface9> surface;
    HRESULT hr = TextureGetSubSurface(handle, (UINT)level, surface.GetAddressOf());
    if (hr < 0)
        return GR_GENERIC;
    const unsigned long lockFlags = (m_SwapFlags & SWAP_FLAG_USE_SYSLOCK) != 0 ? 0ul : D3DLOCK_NOSYSLOCK;
    D3DLOCKED_RECT locked;
    hr = surface->LockRect(&locked, nullptr, lockFlags);
    if (hr < 0)
        FdumpHr("lock_texture: %s", hr, __LINE__, __FILE__);
    out->Format = (int)PfIndex((unsigned int)desc.Format);
    out->Width = desc.Width;
    out->Height = desc.Height;
    out->Pitch = locked.Pitch;
    out->Bits = locked.pBits;
    return (Genresult)(hr);
}

// Retail: 0x06d0e1af
Genresult DACOM_API CDirectX9::UnlockTexture(RpTextureHandle* handle, int level)
{
    const Genresult ready = NeedDeviceLifetime("unlock_texture() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    if (handle == nullptr)
        return GR_INVALID_PARMS;
    ComPtr<IDirect3DSurface9> surface;
    HRESULT hr = TextureGetSubSurface(handle, (UINT)level, surface.GetAddressOf());
    if (hr < 0)
        return GR_GENERIC;
    hr = surface->UnlockRect();
    return (Genresult)(hr);
}

// Retail: 0x06d0e3d9
Genresult DACOM_API CDirectX9::GetTextureFormat(RpTextureHandle const* handle, int* outFormat)
{
    const Genresult ready =
        NeedDeviceLifetime("get_texture_format() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    if (handle == nullptr)
        return GR_INVALID_PARMS;
    if (handle->Texture == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING", "get_texture_format: invalid texture\n", __FILE__);
        return GR_GENERIC;
    }
    D3DSURFACE_DESC desc;
    memset(&desc, 0, sizeof(desc));
    if (!TextureGetDesc(handle, 0, &desc))
        return GR_GENERIC;
    *outFormat = (int)(PfIndex((unsigned int)desc.Format));
    return GR_OK;
}

// For a cube texture *outLevels is the number of faces.
Genresult DACOM_API CDirectX9::GetTextureDim(RpTextureHandle const* handle, unsigned int* outW, unsigned int* outH,
                                             int* outLevels)
{
    const Genresult ready =
        NeedDeviceLifetime("get_texture_dim() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    if (handle == nullptr || handle->Texture == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING", "get_texture_dim: invalid texture\n", __FILE__);
        return GR_GENERIC;
    }
    D3DSURFACE_DESC desc;
    memset(&desc, 0, sizeof(desc));
    TextureGetDesc(handle, 0, &desc);
    *outW = desc.Width;
    *outH = desc.Height;
    if (handle->Kind == RpTextureHandle::TEXTURE_KIND_2D)
        *outLevels = (int)(handle->Texture->GetLevelCount());
    else if (handle->Kind == RpTextureHandle::TEXTURE_KIND_CUBE)
        *outLevels = CUBE_FACE_COUNT;
    return GR_OK;
}

// The size of the source can differ from that of the level. A level above 0 is ignored when the
// setting TEXTURE_LOD is off. pitch is in bytes.
// Retail: 0x06d0ea78
Genresult DACOM_API CDirectX9::SetTextureLevelData(RpTextureHandle* handle, int level, int srcW, int srcH,
                                                   unsigned int pitch, unsigned int const* srcFormat,
                                                   const void* pixels, void* /*unused*/,
                                                   void const* palette)
{
    const Genresult ready =
        NeedDeviceLifetime("set_texture_level_data() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    if (handle == nullptr || handle->Texture == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING",
                 " set_texture_level_data: invalid texture handle passed", __FILE__);
        return GR_INVALID_PARMS;
    }
    if (*srcFormat == 0)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING",
                 " set_texture_level_data: invalid src format passed", __FILE__);
        return GR_INVALID_PARMS;
    }
    UnbindTextureHandle(handle);
    if (level != 0 && PipelineStateValue(Render::PIPELINE_STATE_TEXTURE_LOD) == 0)
        return GR_OK;
    D3DSURFACE_DESC level0Desc;
    if (!TextureGetDesc(handle, 0, &level0Desc))
        return GR_GENERIC;
    ComPtr<IDirect3DSurface9> surface;
    HRESULT hr = TextureGetSubSurface(handle, (UINT)level, surface.GetAddressOf());
    if (hr < 0)
        return GR_GENERIC;
    RECT srcRect;
    SetRect(&srcRect, 0, 0, srcW, srcH);
    DWORD filter = D3DX_FILTER_NONE;
    D3DSURFACE_DESC desc;
    hr = surface->GetDesc(&desc);
    if (hr < 0)
    {
        FdumpHr("set_texture_level_data: %s", hr, __LINE__, __FILE__);
        return (Genresult)(hr);
    }
    if (desc.Width != (UINT)srcW || desc.Height != (UINT)srcH)
        filter = D3DX_FILTER_TRIANGLE;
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
    hr = Rp9LoadSurfaceFromMemory(surface.Get(), nullptr, nullptr, pixels,
                                  (D3DFORMAT)(PfToD3d(*srcFormat)), pitch,
                                  srcPalette, &srcRect, filter, 0);
    if (hr < 0)
        FdumpHr("set_texture_level_data: %s", hr, __LINE__, __FILE__);
    return (Genresult)(hr);
}

Genresult DACOM_API CDirectX9::BlitTexture(RpTextureHandle* dstHandle, int dstLevel, RpTextureHandle const* srcHandle, int srcLevel)
{
    const Genresult ready = NeedDeviceLifetime("blit_texture() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    if (dstHandle == nullptr || dstHandle->Texture == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING",
                 " blit_texture: invalid texture handle passed", __FILE__);
        return GR_INVALID_PARMS;
    }
    if (srcHandle == nullptr || srcHandle->Texture == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING",
                 " blit_texture: invalid texture handle passed", __FILE__);
        return GR_INVALID_PARMS;
    }
    ComPtr<IDirect3DSurface9> dstSurf;
    HRESULT hr = TextureGetSubSurface(dstHandle, (UINT)dstLevel, dstSurf.GetAddressOf());
    if (hr < 0)
        return GR_GENERIC;
    ComPtr<IDirect3DSurface9> srcSurf;
    hr = TextureGetSubSurface(srcHandle, (UINT)srcLevel, srcSurf.GetAddressOf());
    if (hr < 0)
        return GR_GENERIC;
    hr = Rp9LoadSurfaceFromSurface(dstSurf.Get(), nullptr, nullptr, srcSurf.Get(), nullptr, nullptr,
                                   D3DX_FILTER_POINT, 0);
    return (Genresult)(hr);
}

// type is a D3D8 number.
Genresult DACOM_API CDirectX9::SetTextureStageState(int stage, int type, int value)
{
    const Genresult ready = NeedBuffers(
        "set_texture_stage_state() called outside of create_buffers/destroy_buffers", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    Rp9TextureStageState& cache = m_DeviceStates.TextureStates[stage][type];
    if (cache.Valid && cache.Value == (unsigned long)value)
        return GR_OK;
    const HRESULT hr = Rp9SetStageState(m_Device, (DWORD)stage, (unsigned long)type,
                                        (DWORD)value);
    cache.Valid = hr >= 0;
    if (cache.Valid)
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
Genresult DACOM_API CDirectX9::SetTextureStageTexture(int stage, RpTextureHandle* handle)
{
    const Genresult ready = NeedBuffers(
        "set_texture_stage_texture() called outside of create_buffers/destroy_buffers", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    if (PipelineStateValue(Render::PIPELINE_STATE_TEXTURE) == 0)
        return GR_OK;
    Rp9TextureBinding& cache = m_DeviceStates.TextureBindings[(unsigned int)stage];
    if (cache.Valid && cache.Handle == handle)
        return GR_OK;
    IDirect3DTexture9* texture = nullptr;
    if (handle != nullptr)
    {
        if (handle->Texture == nullptr)
            Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING", "set_texture_stage_texture: invalid texture\n", __FILE__);
        texture = handle->Texture;
    }
    const HRESULT hr = m_Device->SetTexture((unsigned long)stage, texture);
    if (hr >= 0)
    {
        cache.Handle = handle;
        cache.Valid = true;
    }
    return GR_OK;
}

// The caller gets no reference. The result is null while textures are switched off.
// Retail: 0x06d10247
Genresult DACOM_API CDirectX9::GetTextureStageTexture(int stage, RpTextureHandle** out)
{
    const Genresult ready = NeedBuffers(
        "get_texture_stage_texture() called outside of create_buffers/destroy_buffers", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    RpTextureHandle* result = nullptr;
    if (PipelineStateValue(Render::PIPELINE_STATE_TEXTURE) != 0)
    {
        Rp9TextureBinding& cache = m_DeviceStates.TextureBindings[(unsigned int)stage];
        if (!cache.Valid)
        {
            cache.Valid = true;
            cache.Handle = nullptr;
        }
        result = cache.Handle;
    }
    *out = result;
    return GR_OK;
}

// Helpers local to this file.
namespace
{
    // False, with a warning, for an unknown extension.
    bool FindImageFileFormat(const char* fileName, D3DXIMAGE_FILEFORMAT* outFormat)
    {
        struct PrintScreenFormat
        {
            const char* Extension;
            D3DXIMAGE_FILEFORMAT Format;
        };
        const PrintScreenFormat formats[] = {
            {".BMP", D3DXIFF_BMP}, {".JPG", D3DXIFF_JPG}, {".TGA", D3DXIFF_TGA},
            {".PNG", D3DXIFF_PNG}, {".DDS", D3DXIFF_DDS}, {".PPM", D3DXIFF_PPM},
            {".DIB", D3DXIFF_DIB},
        };
        const char* extension = strrchr(fileName, '.');
        if (extension != nullptr)
        {
            for (const PrintScreenFormat& format : formats)
            {
                if (_stricmp(extension, format.Extension) == 0)
                {
                    *outFormat = format.Format;
                    return true;
                }
            }
        }
        char text[0x2000];
        FormatToBuffer(text, "couldnt find appropriate extension for %s", fileName);
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING", text, __FILE__);
        return false;
    }
} // namespace

void CDirectX9::GetOutputClientRect(RECT* outRect)
{
    // The rectangle is relative to the monitor of the adapter, because the copy of the front buffer
    // holds only this monitor.
    HWND const window = m_WindowOverride != nullptr ? m_WindowOverride : m_Hwnd;
    GetClientRect(window, outRect);
    MapWindowPoints(window, nullptr, reinterpret_cast<POINT*>(outRect), 2);
    MONITORINFO monitor;
    monitor.cbSize = sizeof(monitor);
    if (GetMonitorInfoA(m_D3D->GetAdapterMonitor(m_AdapterIndex), &monitor))
        OffsetRect(outRect, -monitor.rcMonitor.left, -monitor.rcMonitor.top);
}

// In a window only the client area is saved.
// Retail: 0x06d13d70
Genresult DACOM_API CDirectX9::PrintScreen(void const* parentFileSystem, const char* fileName)
{
    const Genresult ready = NeedBuffers(
        "print_screen() called outside of create_buffers/destroy_buffers", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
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
    D3DXIMAGE_FILEFORMAT format;
    if (!FindImageFileFormat(fileName, &format))
        return GR_GENERIC;
    D3DDISPLAYMODE mode;
    HRESULT hr = m_D3D->GetAdapterDisplayMode(m_AdapterIndex, &mode);
    if (hr < 0)
    {
        FdumpHr("print_screen_get_display_mode: %s", hr, __LINE__, __FILE__);
        return (Genresult)(hr);
    }
    ComPtr<IDirect3DSurface9> surface;
    hr = m_Device->CreateOffscreenPlainSurface(mode.Width, mode.Height, D3DFMT_A8R8G8B8,
                                              D3DPOOL_SYSTEMMEM, surface.GetAddressOf(), nullptr);
    if (hr < 0)
    {
        FdumpHr("print_screen_create_copy: %s", hr, __LINE__, __FILE__);
        return (Genresult)(hr);
    }
    hr = m_Device->GetFrontBufferData(0, surface.Get());
    if (hr < 0)
    {
        FdumpHr("print_screen_get_front_buffer: %s", hr, __LINE__, __FILE__);
        return (Genresult)(hr);
    }
    RECT clientRect;
    RECT* sourceRect = nullptr;
    if (m_Mode.Fullscreen == 0)
    {
        sourceRect = &clientRect;
        GetOutputClientRect(sourceRect);
    }
    hr = Rp9SaveSurfaceToFileA(fileName, format, surface.Get(), nullptr, sourceRect);
    if (hr < 0)
    {
        FdumpHr("print_screen_save_surface: %s", hr, __LINE__, __FILE__);
        return (Genresult)(hr);
    }
    return GR_OK;
}

// Helpers local to this file.
namespace
{
    // GR_NOT_FOUND or FILE_MAPPING_FAILED when the file cannot be opened or mapped.
    HRESULT OpenTextureFile(MappedFile& file, IFileSystem* fileSystem, const char* name, const char* caller)
    {
        if (file.Open(fileSystem, name))
            return S_OK;
        if (!file.IsOpen())
            return (HRESULT)GR_NOT_FOUND;
        char text[0x2000];
        FormatToBuffer(text, "%s: couldnt create file mapping %s", caller, name != nullptr ? name : "<null>");
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING", text, __FILE__);
        return FILE_MAPPING_FAILED;
    }
} // namespace

// RP9-GAP: the format and the mip levels are chosen by Image.cpp instead of D3DX.
// Retail: 0x06d148d4
Genresult DACOM_API CDirectX9::LoadTexture(IFileSystem* fileSystem, const char* fileName,
                                           RpTextureHandle** outHandle)
{
    const Genresult ready = NeedDeviceLifetime("load_texture() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    MappedFile file;
    HRESULT hr = OpenTextureFile(file, fileSystem, fileName, "load_texture");
    if (hr < 0)
        return (Genresult)(hr);
    IDirect3DTexture9* texture = nullptr;
    hr = Rp9CreateTextureFromFileInMemory(m_Device, file.GetData(), file.GetSize(), &texture);
    if (hr < 0)
        FdumpHr("load_texture: %s", hr, __LINE__, __FILE__);
    else
        *outHandle = NewTextureHandle(texture);
    return (Genresult)(hr);
}

// Retail: 0x06d1455e
Genresult DACOM_API CDirectX9::LoadSurfaceData(RpTextureHandle* handle, int level, unsigned int srcSize,
                                               const void* srcData)
{
    const Genresult ready =
        NeedDeviceLifetime("load_surface_from_file() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    if (handle == nullptr || handle->Texture == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING", "load_surface_data: invalid texture\n", __FILE__);
        return GR_INVALID_PARMS;
    }
    ComPtr<IDirect3DSurface9> surface;
    const HRESULT subHr = TextureGetSubSurface(handle, (UINT)level, surface.GetAddressOf());
    if (subHr < 0)
    {
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING",
                 "load_surface_data: invalid sub surface specified\n", __FILE__);
        return GR_INVALID_PARMS;
    }
    const HRESULT hr = Rp9LoadSurfaceFromFileInMemory(surface.Get(), nullptr, nullptr, srcData, srcSize,
                                                      nullptr, D3DX_FILTER_NONE, 0, nullptr);
    if (hr < 0)
        FdumpHr("load_surface_data: %s", hr, __LINE__, __FILE__);
    return (Genresult)(hr);
}

// Retail: 0x06d152e4
Genresult DACOM_API CDirectX9::GetImageInfo(_D3DXIMAGE_INFO* info, unsigned int srcSize,
                                            const void* srcData)
{
    const Genresult ready = NeedDeviceLifetime("get_image_info() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    return (Genresult)(Rp9GetImageInfoFromMemory(srcData, srcSize, info));
}

// Retail: 0x06d14dd7
Genresult DACOM_API CDirectX9::LoadCubemap(IFileSystem* fileSystem, const char* fileName,
                                           RpTextureHandle** outHandle)
{
    const Genresult ready = NeedDeviceLifetime("load_cubemap() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    if (m_Ability[Render::DEVICE_ABILITY_TEXTURE_CUBEMAPS] == 0)
        return GR_NOT_IMPLEMENTED;
    MappedFile file;
    HRESULT hr = OpenTextureFile(file, fileSystem, fileName, "load_cubemap");
    if (hr < 0)
        return (Genresult)(hr);
    IDirect3DCubeTexture9* texture = nullptr;
    hr = Rp9CreateCubeTextureFromFileInMemory(m_Device, file.GetData(), file.GetSize(), &texture);
    if (hr < 0)
        FdumpHr("load_cubemap: %s", hr, __LINE__, __FILE__);
    else
        *outHandle = NewTextureHandle(texture);
    return (Genresult)(hr);
}
