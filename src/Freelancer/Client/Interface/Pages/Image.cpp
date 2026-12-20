// The full-screen picture: loading a BMP or TGA into a BigImage, drawing it tiled over the
// screen, and the widescreen alignment.
//
// The classes are declared in Image.h.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp.

#include "Image.h"

#include "Core/DataConfigProgress.h"
#include "Core/Globals.h"
#include "Core/RenderMgr.h"
#include "Core/Widescreen.h"
#include "Render/PixelFormat.h"
#include "Common/Graphics/ScreenQuadState.h"
#include "Common/Graphics/OpenGL.h"

#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "ReadFile/ReadFile.h"
#include "XImage/XImage.h"
#include "Render/IRenderPipeline.h"

#include <windows.h>

#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <new>
#include <string>

// Types and helpers local to this file.
namespace
{
    // Byte offsets of the TGA file header's fields.
    enum TGAHeaderOffset
    {
        TGA_ID_LENGTH = 0,
        TGA_COLOUR_MAP_TYPE = 1,
        TGA_IMAGE_TYPE = 2,
        TGA_COLOUR_MAP_FIRST = 3,        // signed 16-bit
        TGA_COLOUR_MAP_LENGTH = 5,       // signed 16-bit
        TGA_COLOUR_MAP_ENTRY_BITS = 7,
        TGA_WIDTH = 0xc,                 // signed 16-bit
        TGA_HEIGHT = 0xe,                // signed 16-bit
        TGA_PIXEL_DEPTH = 0x10,
        TGA_HEADER_SIZE = 0x12,
    };

    // The TGA header's image type (TGA_IMAGE_TYPE, low three bits).
    constexpr unsigned char TGA_IMAGE_TYPE_MASK = 7;
    constexpr unsigned char TGA_COLOUR_MAPPED = 1;
    constexpr unsigned char TGA_GREYSCALE = 3;
    // TGA_COLOUR_MAP_TYPE of an image that has a colour map.
    constexpr unsigned char TGA_HAS_COLOUR_MAP = 1;
    // The palette of a greyscale image: one entry per grey level.
    constexpr int TGA_GREYSCALE_ENTRIES = 0x100;
    // The bytes of one colour map entry before the pixels.
    constexpr int TGA_PALETTE_ENTRY_BYTES = 3;

    // ImageMappedFile::Open's results.
    enum MappedFileResult
    {
        MAPPED_FILE_OK = 0,
        MAPPED_FILE_VIEW_FAILED = -1,
        MAPPED_FILE_MAPPING_FAILED = -6,
        MAPPED_FILE_OPEN_FAILED = -8,
    };

    char const BIG_IMAGE_FAILED[] = "Failed to create a BigImage from an image source!\n";

    // Sets one render state and puts the saved value back when destroyed. CUIImage::Draw builds
    // seven; they are destroyed in reverse order.
    struct ImageRenderStateSave
    {
        ImageRenderStateSave(int newState, int value)
        {
            Pipeline = DALib::g_Pipeline;
            State = newState;
            Pipeline->GetRenderState((D3DRENDERSTATETYPE)State, &Saved);
            Pipeline->SetRenderState((D3DRENDERSTATETYPE)State, value);
        }
        // Retail: 0x00405840
        ~ImageRenderStateSave()
        {
            Pipeline->SetRenderState((D3DRENDERSTATETYPE)State, Saved);
        }

        IRenderPipeline* Pipeline;
        int State;
        int Saved;

    private:
        ImageRenderStateSave(ImageRenderStateSave const&) = delete;
        ImageRenderStateSave& operator=(ImageRenderStateSave const&) = delete;
    };

    // {D3DTEXTURESTAGESTATETYPE, value} pairs for stage 0 and stage 1, zero-terminated.
    struct TextureStageSetting
    {
        int Type;
        int Value;
    };
    TextureStageSetting const IMAGE_STAGE0[] = {
        {D3DTSS_COLOROP, D3DTOP_MODULATE},
        {D3DTSS_COLORARG1, D3DTA_TEXTURE},
        {D3DTSS_COLORARG2, D3DTA_DIFFUSE},
        {D3DTSS_ALPHAOP, D3DTOP_MODULATE},
        {D3DTSS_ALPHAARG1, D3DTA_TEXTURE},
        {D3DTSS_ALPHAARG2, D3DTA_DIFFUSE},
        {0, 0}};
    TextureStageSetting const IMAGE_STAGE1[] = {
        {D3DTSS_COLOROP, D3DTOP_DISABLE},
        {D3DTSS_COLORARG1, D3DTA_TEXTURE},
        {D3DTSS_COLORARG2, D3DTA_CURRENT},
        {D3DTSS_ALPHAOP, D3DTOP_DISABLE},
        {D3DTSS_ALPHAARG1, D3DTA_TEXTURE},
        {D3DTSS_ALPHAARG2, D3DTA_CURRENT},
        {0, 0}};

    // A file mapped into memory through an IFileSystem; CUIImage::LoadTGA keeps one on the
    // stack. The constructor keeps a reference to the file system.
    struct ImageMappedFile
    {
        // Retail: 0x00575570
        explicit ImageMappedFile(IFileSystem* newFs)
        {
            Fs = newFs;
            if (Fs != nullptr)
                Fs->AddRef();
            // Mapping is left unwritten: Open stores it before anything reads it, and Close
            // reads it only behind a valid Handle.
            Handle = NO_FILE_HANDLE;
            Size = 0;
            View = nullptr;
        }

        // Retail: 0x00565830
        ~ImageMappedFile()
        {
            // Close's body, then the release of Fs, which is already null by then.
            Close();
            if (Fs != nullptr)
            {
                Fs->Release();
                Fs = nullptr;
            }
        }

        // A MappedFileResult.
        // Retail: 0x005658d0
        int Open(char const* path, unsigned long findHandle)
        {
            FileSystemDesc desc;
            desc.Init(path, "FileSystem");
            desc.FindHandle = findHandle;
            Handle = (unsigned long)Fs->OpenByDesc(&desc);
            if (Handle == NO_FILE_HANDLE)
                return MAPPED_FILE_OPEN_FAILED;
            Size = Fs->GetSize(Handle, nullptr);
            Mapping = (unsigned long)Fs->CreateMapping(Handle, 0, PAGE_READONLY, 0, 0, 0);
            if (Mapping == NO_FILE_HANDLE)
                return MAPPED_FILE_MAPPING_FAILED;
            View = Fs->MapFileView(Mapping, FILE_MAP_READ, 0, 0, 0);
            if (View != nullptr)
                return MAPPED_FILE_OK;
            return MAPPED_FILE_VIEW_FAILED;
        }

        // Release the file system reference even if opening or mapping the file failed.
        // Retail: 0x005659b0
        void Close()
        {
            if (Handle != NO_FILE_HANDLE)
            {
                if (Mapping != NO_FILE_HANDLE)
                {
                    if (View != nullptr)
                    {
                        Fs->UnmapFileView(View);
                        View = nullptr;
                    }
                    Fs->CloseFile(Mapping);
                }
                Fs->CloseFile(Handle);
                Handle = NO_FILE_HANDLE;
            }
            if (Fs != nullptr)
            {
                Fs->Release();
                Fs = nullptr;
            }
        }

        unsigned long Handle;
        unsigned long Size;
        unsigned long Mapping;
        const void* View;
        IFileSystem* Fs;

    private:
        ImageMappedFile(ImageMappedFile const&) = delete;
        ImageMappedFile& operator=(ImageMappedFile const&) = delete;
    };

    // The pixel depth -- the colour-map entry size for a colour-mapped image, else the pixel
    // depth -- equal to 32 means 8 alpha bits.
    // Retail: 0x005657d0
    bool TGAHasAlpha(unsigned char const* header)
    {
        unsigned char const bits =
            ((header[TGA_IMAGE_TYPE] & TGA_IMAGE_TYPE_MASK) == TGA_COLOUR_MAPPED)
                ? header[TGA_COLOUR_MAP_ENTRY_BITS]
                : header[TGA_PIXEL_DEPTH];
        int const alphaBits = (bits == 32) ? 8 : 0;
        return alphaBits > 0;
    }

    // The header words are signed.
    // Retail: 0x00565800
    int TGAPaletteEntries(unsigned char const* header)
    {
        unsigned char const type = (unsigned char)(header[TGA_IMAGE_TYPE] & TGA_IMAGE_TYPE_MASK);
        if (type == TGA_COLOUR_MAPPED)
        {
            short length = 0;
            short first = 0;
            memcpy(&length, header + TGA_COLOUR_MAP_LENGTH, sizeof(length));
            memcpy(&first, header + TGA_COLOUR_MAP_FIRST, sizeof(first));
            return (int)length + (int)first;
        }
        if (type == TGA_GREYSCALE)
            return TGA_GREYSCALE_ENTRIES;
        return 0;
    }

    short TGAShort(unsigned char const* at)
    {
        short value = 0;
        memcpy(&value, at, sizeof(value));
        return value;
    }

    // The number of set bits in one DIB colour mask.
    unsigned long CountMaskBits(unsigned long mask)
    {
        unsigned long count = 0;
        for (int bit = 0; bit < (int)(sizeof(mask) * CHAR_BIT); ++bit)
        {
            if ((mask & 1) != 0)
                ++count;
            mask >>= 1;
        }
        return count;
    }
} // namespace

// Retail: 0x00565080
IImage::~IImage()
{
}

CUIImage::CUIImage()
    : m_BigImage(nullptr)
{
}

// Retail: 0x00565010
CUIImage::~CUIImage()
{
    // Release, then the member's own release, which finds it null.
    Release();
    if (m_BigImage != nullptr)
    {
        m_BigImage->Release();
        m_BigImage = nullptr;
    }
}

// Retail: 0x005650d0
void CUIImage::Release()
{
    if (m_BigImage != nullptr)
    {
        m_BigImage->Release();
        m_BigImage = nullptr;
    }
}

// Only a BMP extension selects the bitmap loader. All other paths go to the TGA loader.
// Retail: 0x00565430
bool CUIImage::Load(char const* path)
{
    char const* const dot = strrchr(path, '.');
    if (dot != nullptr)
    {
        char const* const extension = dot + 1;
        if (_stricmp(extension, "bmp") == 0)
            return LoadBmp(path);
        // It also compares against "tga" and drops the result.
        (void)_stricmp(extension, "tga");
    }
    return LoadTGA(path);
}

// Retail: 0x005650f0
bool CUIImage::LoadBmp(char const* path)
{
    if (m_BigImage != nullptr)
        return true;

    // Data path, a '\\' unless it is empty or already ends in one, tgaPath, then path.
    std::string fullPath(g_Display.DataPath.CStr());
    if (!fullPath.empty() && fullPath[fullPath.size() - 1] != '\\')
        fullPath.append("\\");
    fullPath.append(GetIntroConfigState()->TGAPath.Text);
    fullPath.append(path);

    bool result = false;
    HBITMAP const bitmap = static_cast<HBITMAP>(
        LoadImageA(nullptr, fullPath.c_str(), IMAGE_BITMAP, 0, 0,
                   LR_LOADFROMFILE | LR_CREATEDIBSECTION));
    if (bitmap == nullptr)
        return result;

    DIBSECTION dib;
    memset(&dib, 0, sizeof(dib));
    if (GetObjectA(bitmap, sizeof(dib), &dib) == sizeof(dib))
    {
        unsigned long const compression = dib.dsBmih.biCompression;
        unsigned short const bitCount = dib.dsBmih.biBitCount;
        if ((compression == BI_RGB || compression == BI_BITFIELDS) &&
            (bitCount == 16 || bitCount == 24 || bitCount == 32))
        {
            unsigned long redBits = 8;
            unsigned long greenBits = 8;
            unsigned long blueBits = 8;
            if (compression != BI_RGB)
            {
                // BI_BITFIELDS: the widths are the masks' bit counts.
                redBits = CountMaskBits(dib.dsBitfields[0]);
                greenBits = CountMaskBits(dib.dsBitfields[1]);
                blueBits = CountMaskBits(dib.dsBitfields[2]);
            }
            unsigned long imageFormat = 0;
            PixelFormatFind(&imageFormat, bitCount, redBits, greenBits, blueBits, 0);
            unsigned long targetFormat = 0;
            PixelFormatFind(&targetFormat, 32, 8, 8, 8, 0);

            // SrcFormat is the 32-bit target format and DstFormat the DIB's own: ximage chooses
            // the texture format from SrcFormat and steps the pixels with DstFormat.
            BigImageDesc desc;
            desc.Size = sizeof(BigImageDesc);
            desc.InterfaceName = "BigImage";
            desc.Pipeline = DALib::g_Pipeline;
            desc.ImageSource = nullptr;
            desc.SrcFormat = &targetFormat;
            desc.DstFormat = &imageFormat;
            desc.Pixels = dib.dsBm.bmBits;
            desc.Width = (unsigned long)dib.dsBm.bmWidth;
            desc.Height = (unsigned long)dib.dsBm.bmHeight;
            desc.Pitch = (unsigned long)dib.dsBm.bmWidthBytes;
            desc.DrawTile = &ScreenQuadDrawBigImageTile;

            Release();
            if (DALib::g_Dacom->CreateInstance(&desc,
                                             reinterpret_cast<void**>(&m_BigImage)) == 0)
            {
                result = true;
            }
            else
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s", __FILE__, __LINE__, BIG_IMAGE_FAILED);
                result = false;
            }
        }
    }
    DeleteObject(bitmap);
    return result;
}

// Retail: 0x00565490
bool CUIImage::LoadTGA(char const* path)
{
    if (m_BigImage != nullptr)
        return true;

    // A "FileSystem" rooted at tgaPath under DALib::g_DataFileSystem.
    FileSystemDesc desc;
    desc.Init(GetIntroConfigState()->TGAPath.Text, "FileSystem");
    IFileSystem* subFs = nullptr;
    if (DALib::g_DataFileSystem->CreateInstance(&desc,
                                    reinterpret_cast<void**>(&subFs)) != 0)
    {
        if (subFs != nullptr)
        {
            subFs->Release();
            subFs = nullptr;
        }
        return false;
    }

    bool result = false;
    {
        ImageMappedFile mapped(subFs);
        if (mapped.Open(path, NO_FILE_HANDLE) >= 0)
        {
            unsigned char const* const header =
                static_cast<unsigned char const*>(mapped.View);

            unsigned long imageFormat = (unsigned long)PixelFormatFromD3D(0);
            unsigned char const type =
                (unsigned char)(header[TGA_IMAGE_TYPE] & TGA_IMAGE_TYPE_MASK);
            if (type == TGA_COLOUR_MAPPED && header[TGA_COLOUR_MAP_TYPE] == TGA_HAS_COLOUR_MAP)
                PixelFormatFind(&imageFormat, 8, 0, 0, 0, 0);
            else if (header[TGA_PIXEL_DEPTH] == 16)
                PixelFormatFind(&imageFormat, 16, 5, 5, 5, 0);
            else if (type == TGA_GREYSCALE)
                PixelFormatFind(&imageFormat, 8, 8, 0, 0, 0);
            else if (TGAHasAlpha(header))
                PixelFormatFind(&imageFormat, 0x20, 8, 8, 8, 8);
            else
                PixelFormatFind(&imageFormat, 0x18, 8, 8, 8, 0);

            // Anything under 32 bits fails.
            unsigned long const bpp = PixelFormatGetDesc((int)imageFormat)->Bpp;
            if (bpp >= 0x20)
            {
                // The header width and height are signed.
                long const width = (long)TGAShort(header + TGA_WIDTH);
                long const height = (long)TGAShort(header + TGA_HEIGHT);
                unsigned long const pitch =
                    ((bpp + 7) >> 3) * (unsigned long)width;
                unsigned long targetFormat = 0;
                PixelFormatFind(&targetFormat, 0x20, 8, 8, 8, 8);

                // The pixels follow the header, the id field and, for a colour-mapped image, the
                // palette.
                unsigned char const* pixels = nullptr;
                if ((header[TGA_IMAGE_TYPE] & TGA_IMAGE_TYPE_MASK) == TGA_COLOUR_MAPPED)
                    pixels = header + header[TGA_ID_LENGTH] +
                             (TGA_PALETTE_ENTRY_BYTES * TGAPaletteEntries(header) + TGA_HEADER_SIZE);
                else
                    pixels = header + header[TGA_ID_LENGTH] + TGA_HEADER_SIZE;

                BigImageDesc imageDesc;
                imageDesc.Size = sizeof(BigImageDesc);
                imageDesc.InterfaceName = "BigImage";
                imageDesc.Pipeline = DALib::g_Pipeline;
                imageDesc.ImageSource = nullptr;
                imageDesc.SrcFormat = &targetFormat; // see LoadBmp
                imageDesc.DstFormat = &imageFormat;
                imageDesc.Pixels = pixels;
                imageDesc.Width = (unsigned long)width;
                imageDesc.Height = (unsigned long)height;
                imageDesc.Pitch = pitch;
                imageDesc.DrawTile = &ScreenQuadDrawBigImageTile;

                Release();
                if (DALib::g_Dacom->CreateInstance(&imageDesc,
                                                 reinterpret_cast<void**>(&m_BigImage)) == 0)
                {
                    result = true;
                }
                else
                {
                    g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s", __FILE__, __LINE__,
                          BIG_IMAGE_FAILED);
                }
            }
        }
        // Every exit closes the mapping; the destructor then finds Fs already cleared.
        mapped.Close();
    }
    if (subFs != nullptr)
        subFs->Release();
    return result;
}

// Variables local to this file.
namespace
{
    int s_ImageWidescreenAlign = 0;
} // namespace

void ImageSetWidescreenAlign(int side)
{
    s_ImageWidescreenAlign = side;
}

// Draw the 4:3 image with the selected alignment. Only the render states are restored.
// Retail: 0x00565a10
void CUIImage::Draw()
{
    if (m_BigImage == nullptr)
        return;

    Win3DSetOrtho2D();

    ImageRenderStateSave cullMode(D3DRS_CULLMODE, D3DCULL_NONE);
    ImageRenderStateSave zFunc(D3DRS_ZFUNC, D3DCMP_ALWAYS);
    ImageRenderStateSave zWrite(D3DRS_ZWRITEENABLE, FALSE);
    ImageRenderStateSave zEnable(D3DRS_ZENABLE, FALSE);
    ImageRenderStateSave srcBlend(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    ImageRenderStateSave destBlend(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    ImageRenderStateSave alphaBlend(D3DRS_ALPHABLENDENABLE, TRUE);

    // The two stage tables are not restored.
    IRenderPipeline* pipeline = DALib::g_Pipeline;
    for (TextureStageSetting const* setting = IMAGE_STAGE0; setting->Type != 0; ++setting)
        pipeline->SetTextureStageState(0, setting->Type, setting->Value);
    pipeline = DALib::g_Pipeline;
    for (TextureStageSetting const* setting = IMAGE_STAGE1; setting->Type != 0; ++setting)
        pipeline->SetTextureStageState(1, setting->Type, setting->Value);

    RECT dest;
    // Hor+: the 4:3 picture keeps its own aspect instead of stretching -- centred, or against
    // the edge ImageSetWidescreenAlign asked for (the main menu logo). The original stretches
    // it over the whole surface: left 0, top = height, right = width, bottom 0.
    LONG const imageWidth = (LONG)(WidescreenEquivalentSurfaceWidth() + 0.5);
    LONG const spare = (LONG)g_RenderSurfaceWidth - imageWidth;
    if (s_ImageWidescreenAlign < 0)
        dest.left = 0;
    else if (s_ImageWidescreenAlign > 0)
        dest.left = spare;
    else
        dest.left = spare / 2;
    dest.top = (LONG)g_RenderSurfaceHeight;
    dest.right = dest.left + imageWidth;
    dest.bottom = 0;
    float const color[3] = {1.0f, 1.0f, 1.0f};
    m_BigImage->SetAlpha(1.0f);
    m_BigImage->SetColor(color);
    m_BigImage->Draw(nullptr, &dest);
}

// Retail: 0x00565d90
CUIImage* CreateImage()
{
    return new (std::nothrow) CUIImage();
}
