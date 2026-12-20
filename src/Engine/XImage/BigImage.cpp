// The BigImage component (IBigImage2): cuts a large raster into texture tiles within the device
// limits and submits each tile to the caller's draw callback. The drawing itself is done by the
// caller.
//
// Retail: ximage.dll, Src\ximage\bigimage.cpp.

#include "DACOM/DACOM.h"
#include "DACOM/DacomComponentFactory.h"
#include "XImage/XImage.h"
#include "Render/FactoryNames.h"
#include "Render/Slots.h"
#include "Render/IRenderPipeline.h"
#include "Render/PixelFormat.h"
#include "Shading/Shading.h"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <new>

// Types and helpers local to this file.
namespace
{
    void* const REGISTER_PRIORITY = (void*)0x40000000;
    const unsigned long BIG_IMAGE_DESC_SIZE = sizeof(BigImageDesc);
    const unsigned int FORMAT_SCRATCH_SIZE = 0x2000; // FormatFdumpText's cap
    const char WARNING_FORMAT[] = "%s(%d) : WARNING:General:%s";
    const char NOTICE_FORMAT[] = "%s(%d) : NOTICE:General:%s";
    const char SET_LEVEL_FAILED[] = " failed to set texture level data ";
    const char ALLOCATE_FAILED[] = "Failed to allocate %d by %d, %d bpp texture.";
    // The bit depth the allocation-failure warning prints, whatever the tile format.
    const int ALLOCATE_FAILED_REPORTED_BPP = 16;
    // White, the tint of a new image.
    const unsigned long PACKED_RGB_WHITE = 0x00FFFFFF;
    // The bits above the red byte. After the two shifts of SetColor they are the 0xFF high
    // byte of the packed colour.
    const unsigned long PACKED_RGB_HIGH_BITS = 0xFFFFFF00;
    // Four UV pairs per tile, in the order of BigImageDrawTileFn's uvQuad.
    const int UV_CORNERS_PER_TILE = 4;
    const int UV_FLOATS_PER_TILE = UV_CORNERS_PER_TILE * 2;
    // Moves the destination by half a pixel so that texel centres meet pixel centres.
    const double HALF_PIXEL_OFFSET = 0.5;

    // Turns the bit count into bytes: (bits + 7) >> 3.
    // The bit count is the Bpp of the format's descriptor.
    unsigned long FormatBytes(const unsigned long* format)
    {
        return (PixelFormatGetDesc((int)*format)->Bpp + 7) >> 3;
    }

    // *this = *param (one dword). Used to pass a PixelFormat by value.
    // Retail: 0x06f81a70
    void CopyDword(unsigned long* dest, const unsigned long* src)
    {
        *dest = *src;
    }

    // The allocation-failure warning of CreateTiles: the message carries the whole image size
    // and a fixed 16 bpp, not the tile that failed.
    void DumpAllocateFail(int line, unsigned long width, unsigned long height)
    {
        char message[FORMAT_SCRATCH_SIZE];
        g_Fdump(FDUMP_WARNING, WARNING_FORMAT, __FILE__, line,
              FormatFdumpText(message, ALLOCATE_FAILED, width, height,
                              ALLOCATE_FAILED_REPORTED_BPP));
    }

    void DumpSetLevelWarning(int line)
    {
        g_Fdump(FDUMP_WARNING, WARNING_FORMAT, __FILE__, line, SET_LEVEL_FAILED);
    }

    void DumpSetLevelNotice(int line)
    {
        g_Fdump(FDUMP_NOTICE, NOTICE_FORMAT, __FILE__, line, SET_LEVEL_FAILED);
    }

    // Rounds up to a power of two; a power of two stays, 0 gives 0. The shifts are signed.
    // Retail: 0x06f81a10
    long RoundUpPot(unsigned long value)
    {
        long work = (long)value;
        long out = 1;
        if ((work & (work - 1)) == 0)
        {
            if (work == 0)
                return out >> 1;
            while (work != 0)
            {
                work = work >> 1;
                out = out << 1;
            }
            return out >> 1;
        }
        if (work == 0)
            return out;
        while (work != 0)
        {
            work = work >> 1;
            out = out << 1;
        }
        return out;
    }

    // 0 for an empty rect; otherwise swap inverted edges and return 1.
    // Retail: 0x06f822d0
    int NormalizeRect(RECT* rect)
    {
        const long width = rect->right - rect->left;
        if (width == 0)
            return 0;
        const long height = rect->bottom - rect->top;
        if (height == 0)
            return 0;
        if (width < 0)
        {
            const long left = rect->left;
            rect->left = rect->right;
            rect->right = left;
        }
        if (height <= 0)
        {
            const long top = rect->top;
            rect->top = rect->bottom;
            rect->bottom = top;
        }
        return 1;
    }

    // Smart-pointer reset (Release + null) of an interface slot.
    // Retail: 0x06f82740
    template <typename InterfaceType>
    void ReleaseInterface(InterfaceType** slot)
    {
        if (*slot != nullptr)
        {
            (*slot)->Release();
            *slot = nullptr;
        }
    }

    Genresult CreateTexture(IRenderPipeline* pipeline, long width, long height, unsigned long* format,
                            void** outHandle)
    {
        // outHandle receives a pointer to the render pipeline's 8-byte texture wrapper, not an
        // IDirect3DTexture8. Every call passes one level and no flags.
        return pipeline->CreateTexture((int)width, (int)height,
                                       reinterpret_cast<unsigned int*>(format), 1, 0, outHandle);
    }

    Genresult DestroyTexture(IRenderPipeline* pipeline, void* handle)
    {
        return pipeline->DestroyTexture(handle);
    }

    Genresult SetTextureLevelData(IRenderPipeline* pipeline, void* handle, unsigned long srcW,
                                  unsigned long srcH, unsigned long pitch, unsigned long* format,
                                  const void* pixels)
    {
        // Every call uploads level 0 and passes null for the last two arguments.
        return pipeline->SetTextureLevelData(
            handle, 0, (int)srcW, (int)srcH,
            (unsigned int)pitch, reinterpret_cast<unsigned int*>(format), pixels,
            nullptr, nullptr);
    }

    long FtolLow(double value)
    {
        // Truncates toward zero as the CRT's _ftol does and keeps the low 32 bits.
        return (long)((long long)value);
    }

    // One big image: its tile textures with their UV rectangles, the tint and alpha, and the
    // caller's draw callback.
    class CBigImage : public IBigImage2
    {
    public:
        CBigImage()
            : m_Pipeline(nullptr)
            , m_TextureLibrary(nullptr)
            , m_Handles(nullptr)
            , m_Uvs(nullptr)
            , m_TileCount(0)
            , m_TilesX(0)
            , m_TilesY(0)
            , m_Width(0)
            , m_Height(0)
            , m_PackedRGB(PACKED_RGB_WHITE)
            , m_Alpha(0xFF)
            , m_FormatID((unsigned long)(PixelFormatFromD3D(D3DFMT_UNKNOWN)))
            , m_DrawTile(nullptr)
            , m_AbilitySquareOnly(0)
            , m_AbilityMaxWidth(0)
            , m_AbilityMaxHeight(0)
            , m_RefCount(1)
        {
        }

        ~CBigImage()
        {
            if (m_Handles != nullptr)
            {
                long index = 0;
                while (index < (long)m_TileCount)
                {
                    if (m_Handles[index] != nullptr)
                        DestroyTexture(m_Pipeline, m_Handles[index]);
                    ++index;
                }
            }
            delete[] m_Handles;
            delete[] m_Uvs;
            ReleaseInterface(&m_TextureLibrary);
            ReleaseInterface(&m_Pipeline);
        }

        // Answers IBigImage2 and IBigImage with this object.
        // Retail: 0x06f82760
        Genresult DACOM_API QueryInterface(const char* iid, void** out) override
        {
            static const InterfaceEntry table[] = {
                {IID_IBigImage2, 0},
                {IID_IBigImage, 0},
                {nullptr, 0},
            };

            return QueryInterfaceTable(this, table, iid, out);
        }

        // Retail: 0x06f82810
        unsigned long DACOM_API AddRef() override
        {
            ++m_RefCount;
            return m_RefCount;
        }

        // Guarded decrement; at zero, store 1, destroy, free.
        // Retail: 0x06f82820
        unsigned long DACOM_API Release() override
        {
            if (m_RefCount != 0)
                --m_RefCount;
            if (m_RefCount != 0)
                return m_RefCount;
            m_RefCount = 1;
            delete this;
            return 0;
        }

        // Does nothing; returns GR_OK. Its purpose is not known.
        // Retail: 0x06f82640
        Genresult DACOM_API NoOp(void* param1, void* param2) override
        {
            (void)param1;
            (void)param2;
            return GR_OK;
        }

        // A null or empty source selects the whole image. Visit tiles by column and return
        // the column count, or zero if the resulting source has no area.
        // Retail: 0x06f82060
        Genresult DACOM_API Draw(const RECT* src, const RECT* dest) override
        {
            RECT rect;
            if (src != nullptr)
            {
                rect = *src;
                if (NormalizeRect(&rect) == 0)
                {
                    rect.right = (long)m_Width;
                    rect.bottom = (long)m_Height;
                    rect.top = 0;
                    rect.left = 0;
                }
            }
            else
            {
                rect.right = (long)m_Width;
                rect.bottom = (long)m_Height;
                rect.top = 0;
                rect.left = 0;
            }

            RebuildUV(&rect);

            const long srcW = rect.right - rect.left;
            if (srcW == 0)
                return 0;
            const long srcH = rect.bottom - rect.top;
            if (srcH == 0)
                return 0;

            // Divide the integer extents in floating point, then round each scale to float.
            float destX = (float)dest->left;
            const float scaleX = (float)((double)(dest->right - dest->left) / (double)srcW);
            const float scaleY = (float)((double)(dest->bottom - dest->top) / (double)srcH);

            const long tilesX = (long)m_TilesX;
            if (tilesX <= 0)
                return (Genresult)(tilesX);

            long col = 0;
            while (col < (long)m_TilesX)
            {
                float destY = (float)dest->top;
                // Column U span is read from the row-0 tile of this column.
                const float* colUV = m_Uvs + col * UV_FLOATS_PER_TILE;
                const float uSpan = colUV[2] - colUV[0];
                unsigned long pixW = m_AbilityMaxWidth;
                if (col == (long)m_TilesX - 1)
                {
                    const unsigned long rem = m_Width % m_AbilityMaxWidth;
                    if (rem != 0)
                        pixW = rem;
                }
                const float colW = (float)((double)pixW * (double)scaleX * (double)uSpan);

                long row = 0;
                while (row < (long)m_TilesY)
                {
                    const unsigned long index = m_TilesX * (unsigned long)row + (unsigned long)col;
                    float* uv = m_Uvs + index * UV_FLOATS_PER_TILE;
                    // V span stays on the FPU stack.
                    const double vSpan = (double)(uv[5]) - (double)(uv[1]);
                    unsigned long pixH = m_AbilityMaxHeight;
                    if (row == (long)m_TilesY - 1)
                    {
                        const unsigned long rem = m_Height % m_AbilityMaxHeight;
                        if (rem != 0)
                            pixH = rem;
                    }
                    const float rowH = (float)((double)pixH * (double)scaleY * vSpan);

                    // Skips only when uSpan == 0; a NaN span still draws.
                    if (!(uSpan == 0.0f))
                    {
                        if (m_DrawTile != nullptr)
                        {
                            // The callback's Y endpoints reverse the destination RECT.
                            float destXy[4];
                            destXy[0] = (float)((double)destX - HALF_PIXEL_OFFSET);
                            destXy[1] = (float)((double)rowH + (double)destY - HALF_PIXEL_OFFSET);
                            destXy[2] = (float)((double)colW + (double)destX - HALF_PIXEL_OFFSET);
                            destXy[3] = (float)((double)destY - HALF_PIXEL_OFFSET);
                            const unsigned long color =
                                ((unsigned long)m_Alpha << 24) | m_PackedRGB;
                            m_DrawTile(m_Handles[index], color, destXy, uv);
                        }
                        destY = (float)((double)rowH + (double)destY);
                    }
                    ++row;
                }
                destX = (float)((double)colW + (double)destX);
                ++col;
            }
            return (Genresult)(m_TilesX);
        }

        // Returns m_Height.
        // Retail: 0x06f82650
        Genresult DACOM_API GetSize(unsigned long* width, unsigned long* height) override
        {
            *width = m_Width;
            *height = m_Height;
            return (Genresult)(m_Height);
        }

        // Returns the converted value.
        // Retail: 0x06f82670
        Genresult DACOM_API SetAlpha(float alpha) override
        {
            const long value = FtolLow((double)alpha * 255.0);
            m_Alpha = (unsigned char)(value & 0xFF);
            return (Genresult)(value);
        }

        // Converts in G, R, B order and packs 0xFFRRGGBB. Returns the interface pointer.
        // Retail: 0x06f82690
        Genresult DACOM_API SetColor(const float* rgb) override
        {
            unsigned long packed = (unsigned long)(FtolLow((double)(rgb[1]) * 255.0)) & 0xFF;
            unsigned long red = (unsigned long)(FtolLow((double)(rgb[0]) * 255.0));
            red = red | PACKED_RGB_HIGH_BITS;
            red = red << 8;
            packed = packed | red;
            packed = packed << 8;
            const unsigned long blue = (unsigned long)(FtolLow((double)(rgb[2]) * 255.0)) & 0xFF;
            packed = packed | blue;
            m_PackedRGB = packed;
            return (Genresult)((intptr_t)(static_cast<IBigImage2*>(this)));
        }

        // Retail: 0x06f826f0
        unsigned long DACOM_API GetTileCount() override
        {
            return m_TileCount;
        }

        // Signed range check against m_TileCount, then the handle and
        // SetRect(0, 0, m_Width, m_Height).
        // Retail: 0x06f82700
        Genresult DACOM_API GetTile(int index, void** outHandle, RECT* outRect) override
        {
            if (index < 0 || index >= (long)m_TileCount)
                return GR_GENERIC;
            *outHandle = m_Handles[index];
            SetRect(outRect, 0, 0, (int)m_Width, (int)m_Height);
            return GR_OK;
        }

        // Re-uploads pixels into the existing tiles, in the same order as CreateTiles.
        // Retail: 0x06f81a80
        Genresult DACOM_API SetFromBuffer(const void* pixels, unsigned long* format,
                                          unsigned long width, unsigned long height,
                                          unsigned long pitch) override
        {
            if (width != m_Width || height != m_Height || pixels == nullptr || format == nullptr)
                return GR_INVALID_PARMS;

            const unsigned long tileW = m_AbilityMaxWidth;
            const unsigned long tileH = m_AbilityMaxHeight;
            const long fullX = (long)(width / tileW);
            const long fullY = (long)(height / tileH);
            const unsigned long bytesPerPixel = FormatBytes(format);
            if (m_TileCount == 0)
                return GR_OK;

            const unsigned char* base = static_cast<const unsigned char*>(pixels);
            long index = 0;
            long row = 0;
            long col = 0;
            while (row < fullY)
            {
                col = 0;
                while (col < fullX)
                {
                    const unsigned char* tilePixels = base + tileW * bytesPerPixel * col + tileH * row * pitch;
                    if (SetTextureLevelData(m_Pipeline, m_Handles[index], tileW, tileH, pitch, format,
                                            tilePixels) != GR_OK)
                    {
                        DumpSetLevelNotice(__LINE__);
                        return GR_GENERIC;
                    }
                    ++index;
                    ++col;
                }
                const unsigned long remX = width % tileW;
                if (remX != 0)
                {
                    const unsigned char* tilePixels = base + tileW * bytesPerPixel * col + tileH * row * pitch;
                    if (SetTextureLevelData(m_Pipeline, m_Handles[index], remX, tileH, pitch, format,
                                            tilePixels) != GR_OK)
                    {
                        DumpSetLevelNotice(__LINE__);
                        return GR_GENERIC;
                    }
                    ++index;
                }
                ++row;
            }

            const unsigned long remY = height % tileH;
            if (remY == 0)
                return GR_OK;
            col = 0;
            while (col < fullX)
            {
                const unsigned char* tilePixels = base + tileW * bytesPerPixel * col + tileH * row * pitch;
                if (SetTextureLevelData(m_Pipeline, m_Handles[index], tileW, remY, pitch, format,
                                        tilePixels) != GR_OK)
                {
                    DumpSetLevelNotice(__LINE__);
                    return GR_GENERIC;
                }
                ++index;
                ++col;
            }
            const unsigned long remX = width % tileW;
            if (remX == 0)
                return GR_OK;
            const unsigned char* tilePixels = base + tileW * bytesPerPixel * col + tileH * row * pitch;
            if (SetTextureLevelData(m_Pipeline, m_Handles[index], remX, remY, pitch, format,
                                    tilePixels) != GR_OK)
            {
                DumpSetLevelNotice(__LINE__);
                return GR_GENERIC;
            }
            return GR_OK;
        }

        // Returns GR_NOT_IMPLEMENTED. Its purpose is not known.
        Genresult DACOM_API ReturnMinusSeven(void* param1) override
        {
            (void)param1;
            return GR_NOT_IMPLEMENTED;
        }

        // The creation work after the constructor. Returns GR_GENERIC unless the tiles were
        // created.
        Genresult Initialize(BigImageDesc* desc)
        {
            if (desc->Size <= BIG_IMAGE_DESC_SIZE)
                m_DrawTile = desc->DrawTile;

            Genresult result = GR_GENERIC;
            IRenderPipeline* pipeline = desc->Pipeline;
            if (pipeline == nullptr)
                return result;
            if (m_Pipeline != pipeline)
            {
                ReleaseInterface(&m_Pipeline);
                m_Pipeline = pipeline;
                pipeline->AddRef();
            }

            m_Pipeline->QueryDeviceAbility(Render::DEVICE_ABILITY_TEXTURE_SQUARE_ONLY, &m_AbilitySquareOnly);
            m_Pipeline->QueryDeviceAbility(Render::DEVICE_ABILITY_TEXTURE_MAX_WIDTH, &m_AbilityMaxWidth);
            m_Pipeline->QueryDeviceAbility(Render::DEVICE_ABILITY_TEXTURE_MAX_HEIGHT, &m_AbilityMaxHeight);

            ReleaseInterface(&m_TextureLibrary);
            if (m_Pipeline->QueryInterface(IID_ITextureLibraryA,
                                          reinterpret_cast<void**>(&m_TextureLibrary)) < 0)
                return result;

            int uploaded = 0;
            if (desc->ImageSource != nullptr)
                uploaded = LoadFromImageSource(desc->ImageSource, desc->SrcFormat);
            else
                uploaded = CreateTiles(desc->SrcFormat, desc->DstFormat, desc->Pixels, desc->Width,
                                        desc->Height, desc->Pitch);
            if (uploaded != 0)
                result = GR_OK;
            return result;
        }

    private:
        // Try the requested format first. If conversion fails, retry in the source's own format.
        int LoadFromImageSource(IBigImageSource* imageSource, unsigned long* srcFormat)
        {
            unsigned long sourceFormat = (unsigned long)(PixelFormatFromD3D(D3DFMT_UNKNOWN));
            if (imageSource->GetFormat(&sourceFormat) != GR_OK)
                return 0;

            unsigned long width = 0;
            unsigned long height = 0;
            if (imageSource->GetSize(&width, &height) != GR_OK)
                return 0;

            const unsigned long requestedBytesPerPixel = FormatBytes(srcFormat);
            const unsigned long nativeBytesPerPixel = FormatBytes(&sourceFormat);

            // Preserve wrapped byte sizing and the existing C-runtime allocation pair.
            void* buffer = std::malloc(requestedBytesPerPixel * width * height);
            unsigned long copiedFormat = 0;
            CopyDword(&copiedFormat, srcFormat);
            int result = 0;
            if (imageSource->CopyPixels(copiedFormat, buffer, requestedBytesPerPixel * width, 0) == GR_OK)
            {
                result = CreateTiles(srcFormat, srcFormat, buffer, width, height, requestedBytesPerPixel * width);
            }
            else
            {
                std::free(buffer);
                buffer = std::malloc(nativeBytesPerPixel * width * height);
                CopyDword(&copiedFormat, &sourceFormat);
                if (imageSource->CopyPixels(copiedFormat, buffer, nativeBytesPerPixel * width, 0) != GR_OK)
                {
                    std::free(buffer);
                    return 0;
                }
                result = CreateTiles(srcFormat, &sourceFormat, buffer, width, height, nativeBytesPerPixel * width);
            }
            if (buffer != nullptr)
                std::free(buffer);
            return result;
        }

        // Choose a texture from srcFormat and read pixels in dstFormat. Allocate tiles in row
        // order, padding partial edges to powers of two or to squares as the device requires.
        // Retail: 0x06f81180
        int CreateTiles(unsigned long* srcFormat, unsigned long* dstFormat, const void* pixels,
                        unsigned long width, unsigned long height, unsigned long pitch)
        {
            if (m_TextureLibrary->PickGPUFormat(srcFormat, &m_FormatID) < 0)
                return 0;

            const unsigned long tileW = m_AbilityMaxWidth;
            const unsigned long tileH = m_AbilityMaxHeight;
            const long fullX = (long)(width / tileW);
            const unsigned long countX = (unsigned long)fullX + ((width % tileW != 0) ? 1u : 0u);
            m_Width = width;
            const long fullY = (long)(height / tileH);
            const unsigned long countY = (unsigned long)fullY + ((height % tileH != 0) ? 1u : 0u);
            m_TileCount = countY * countX;
            m_Height = height;
            const unsigned long bytesPerPixel = FormatBytes(dstFormat);
            if (m_TileCount == 0)
                return 1;

            // Only the handles are zeroed.
            m_Uvs = new float[m_TileCount * UV_FLOATS_PER_TILE];
            m_Handles = new void*[m_TileCount]();

            const unsigned char* base = static_cast<const unsigned char*>(pixels);
            long index = 0;
            long row = 0;
            long col = 0;
            while (row < fullY)
            {
                col = 0;
                while (col < fullX)
                {
                    const unsigned char* tilePixels = base + tileW * bytesPerPixel * col + tileH * row * pitch;
                    if (CreateTexture(m_Pipeline, (long)tileW, (long)tileH,
                                      &m_FormatID, &m_Handles[index]) != GR_OK)
                    {
                        DumpAllocateFail(__LINE__, width, height);
                        return 0;
                    }
                    if (SetTextureLevelData(m_Pipeline, m_Handles[index], tileW, tileH, pitch, dstFormat,
                                            tilePixels) != GR_OK)
                    {
                        DumpSetLevelWarning(__LINE__);
                        DestroyTexture(m_Pipeline, m_Handles[index]);
                        m_Handles[index] = nullptr;
                        return 0;
                    }
                    ++index;
                    ++col;
                }

                const unsigned long remX = width % tileW;
                if (remX != 0)
                {
                    const unsigned char* tilePixels = base + tileW * bytesPerPixel * col + tileH * row * pitch;
                    if (m_AbilitySquareOnly != 0)
                    {
                        if (CreateTexture(m_Pipeline, (long)tileW, (long)tileH,
                                          &m_FormatID, &m_Handles[index]) != GR_OK)
                        {
                            DumpAllocateFail(__LINE__, width, height);
                            return 0;
                        }
                    }
                    else if (CreateTexture(m_Pipeline, RoundUpPot(remX), (long)tileH,
                                           &m_FormatID, &m_Handles[index]) != GR_OK)
                    {
                        DumpAllocateFail(__LINE__, width, height);
                        return 0;
                    }
                    if (SetTextureLevelData(m_Pipeline, m_Handles[index], remX, tileH, pitch, dstFormat,
                                            tilePixels) != GR_OK)
                    {
                        DumpSetLevelWarning(__LINE__);
                        DestroyTexture(m_Pipeline, m_Handles[index]);
                        m_Handles[index] = nullptr;
                        return 0;
                    }
                    ++index;
                }
                ++row;
            }

            const unsigned long remY = height % tileH;
            if (remY != 0)
            {
                const long potY = RoundUpPot(remY);
                col = 0;
                while (col < fullX)
                {
                    const unsigned char* tilePixels = base + tileW * bytesPerPixel * col + tileH * row * pitch;
                    if (m_AbilitySquareOnly != 0)
                    {
                        if (CreateTexture(m_Pipeline, (long)tileW, (long)tileH,
                                          &m_FormatID, &m_Handles[index]) != GR_OK)
                        {
                            DumpAllocateFail(__LINE__, width, height);
                            return 0;
                        }
                    }
                    else if (CreateTexture(m_Pipeline, (long)tileW, potY, &m_FormatID,
                                           &m_Handles[index]) != GR_OK)
                    {
                        DumpAllocateFail(__LINE__, width, height);
                        return 0;
                    }
                    if (SetTextureLevelData(m_Pipeline, m_Handles[index], tileW, remY, pitch, dstFormat,
                                            tilePixels) != GR_OK)
                    {
                        DumpSetLevelWarning(__LINE__);
                        DestroyTexture(m_Pipeline, m_Handles[index]);
                        m_Handles[index] = nullptr;
                        return 0;
                    }
                    ++index;
                    ++col;
                }

                const unsigned long remX = width % tileW;
                if (remX != 0)
                {
                    const unsigned char* tilePixels = base + tileW * bytesPerPixel * col + tileH * row * pitch;
                    if (m_AbilitySquareOnly != 0)
                    {
                        // The square side is the larger of RoundUpPot(remX) and potY, by
                        // signed compare.
                        long side = RoundUpPot(remX);
                        if (side <= potY)
                            side = potY;
                        else
                            side = RoundUpPot(remX);
                        if (CreateTexture(m_Pipeline, side, side, &m_FormatID, &m_Handles[index]) != GR_OK)
                        {
                            DumpAllocateFail(__LINE__, width, height);
                            return 0;
                        }
                    }
                    else if (CreateTexture(m_Pipeline, RoundUpPot(remX), potY, &m_FormatID,
                                           &m_Handles[index]) != GR_OK)
                    {
                        DumpAllocateFail(__LINE__, width, height);
                        return 0;
                    }
                    if (SetTextureLevelData(m_Pipeline, m_Handles[index], remX, remY, pitch, dstFormat,
                                            tilePixels) != GR_OK)
                    {
                        DumpSetLevelWarning(__LINE__);
                        DestroyTexture(m_Pipeline, m_Handles[index]);
                        m_Handles[index] = nullptr;
                        return 0;
                    }
                }
            }

            m_TilesX = (unsigned long)col + ((width % tileW != 0) ? 1u : 0u);
            m_TilesY = (unsigned long)row + ((height % tileH != 0) ? 1u : 0u);
            return 1;
        }

        // Clip each tile to the source rectangle. Excluded rows keep their U coordinates
        // because Draw reads each column's width from its first row.
        void RebuildUV(const RECT* src)
        {
            unsigned long col = 0;
            while (col < m_TilesX)
            {
                unsigned long spanW = m_AbilityMaxWidth;
                const unsigned long leftTile = (unsigned long)src->left / spanW;
                const unsigned long leftRem = (unsigned long)src->left % spanW;
                const unsigned long rightTile = (unsigned long)src->right / spanW;
                const unsigned long rightRem = (unsigned long)src->right % spanW;
                if (leftTile > col || rightTile < col)
                {
                    unsigned long rowClear = 0;
                    while (rowClear < m_TilesY)
                    {
                        int corner = 0;
                        while (corner < UV_CORNERS_PER_TILE)
                        {
                            float* uv = m_Uvs + (m_TilesX * rowClear + col) * UV_FLOATS_PER_TILE + corner * 2;
                            uv[0] = 0.0f;
                            uv[1] = 0.0f;
                            ++corner;
                        }
                        ++rowClear;
                    }
                    ++col;
                    continue;
                }

                if (col >= m_TilesX - 1)
                {
                    const unsigned long rem = m_Width % spanW;
                    if (rem != 0)
                        spanW = rem;
                }
                // Unsigned remainder / signed span, kept on the FPU stack.
                const double u0 = (leftTile == col)
                                      ? (double)leftRem / (double)((long)spanW)
                                      : 0.0;
                const double u1 = (rightTile == col)
                                      ? (double)rightRem / (double)((long)spanW)
                                      : 1.0;

                unsigned long row = 0;
                while (row < m_TilesY)
                {
                    float* uv = m_Uvs + (m_TilesX * row + col) * UV_FLOATS_PER_TILE;
                    unsigned long spanH = m_AbilityMaxHeight;
                    const unsigned long topTile = (unsigned long)src->top / spanH;
                    const unsigned long topRem = (unsigned long)src->top % spanH;
                    const unsigned long botTile = (unsigned long)src->bottom / spanH;
                    const unsigned long botRem = (unsigned long)src->bottom % spanH;
                    if (topTile > row || botTile < row)
                    {
                        uv[0] = (float)u0;
                        uv[2] = (float)u1;
                        uv[4] = (float)u0;
                        uv[6] = (float)u1;
                        uv[1] = 0.0f;
                        uv[3] = 0.0f;
                        uv[5] = 0.0f;
                        uv[7] = 0.0f;
                    }
                    else
                    {
                        if (row >= m_TilesY - 1)
                        {
                            const unsigned long rem = m_Height % spanH;
                            if (rem != 0)
                                spanH = rem;
                        }
                        const double v0 = (topTile == row)
                                              ? (double)topRem / (double)((long)spanH)
                                              : 0.0;
                        const double v1 = (botTile == row)
                                              ? (double)botRem / (double)((long)spanH)
                                              : 1.0;
                        uv[0] = (float)u0;
                        uv[1] = (float)v0;
                        uv[2] = (float)u1;
                        uv[3] = (float)v0;
                        uv[4] = (float)u0;
                        uv[5] = (float)v1;
                        uv[6] = (float)u1;
                        uv[7] = (float)v1;
                    }
                    ++row;
                }
                ++col;
            }
        }

        IRenderPipeline* m_Pipeline;
        ITextureLibrary2* m_TextureLibrary;
        void** m_Handles;
        float* m_Uvs;                      // UV_FLOATS_PER_TILE floats per tile
        unsigned long m_TileCount;
        unsigned long m_TilesX;
        unsigned long m_TilesY;
        unsigned long m_Width;
        unsigned long m_Height;
        unsigned long m_PackedRGB;
        unsigned char m_Alpha;
        unsigned long m_FormatID;
        BigImageDrawTileFn m_DrawTile;
        unsigned long m_AbilitySquareOnly;
        unsigned long m_AbilityMaxWidth;
        unsigned long m_AbilityMaxHeight;
        unsigned long m_RefCount;
    };

    // Factory of the BigImage component; QueryInterface, AddRef and Release are
    // CDacomComponentFactory's.
    class CBigImageFactory : public CDacomComponentFactory
    {
    public:
        CBigImageFactory() : CDacomComponentFactory(Render::Factory::BIG_IMAGE) {}

        // Upload all tiles before handing the image to the caller.
        // Retail: 0x06f823f0
        Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** out) override
        {
            if (desc->Size != BIG_IMAGE_DESC_SIZE || std::strcmp(desc->InterfaceName, Name) != 0)
            {
                *out = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }
            BigImageDesc* big = static_cast<BigImageDesc*>(desc);

            CBigImage* image = new (std::nothrow) CBigImage();
            if (image == nullptr)
            {
                *out = nullptr;
                return GR_OUT_OF_MEMORY;
            }

            const Genresult result = image->Initialize(big);
            if (result != GR_OK)
            {
                delete image;
                *out = nullptr;
                return result;
            }
            *out = static_cast<IBigImage2*>(image);
            return result;
        }
    };

    // Registers the factory under "BigImage" and drops the creation reference. A failed
    // allocation passes a null factory on.
    // Retail: 0x06f82320
    void RegisterBigImage()
    {
        ICOManager* manager = DACOM_Acquire();
        CBigImageFactory* factory = new (std::nothrow) CBigImageFactory();
        manager->RegisterComponent(factory, Render::Factory::BIG_IMAGE, REGISTER_PRIORITY);
        factory->Release();
    }
} // namespace

// Always returns 1; attach registers the factory.
// Retail: 0x06f828d0
BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID Reserved)
{
    (void)instance;
    (void)Reserved;
    if (reason == DLL_PROCESS_ATTACH)
        RegisterBigImage();
    return TRUE;
}
