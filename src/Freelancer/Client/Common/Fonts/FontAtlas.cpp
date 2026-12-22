// Draws strings with GDI and copies them into texture pages.
//
// Retail: freelancer.exe, Client\cmn\Font.cpp.

#include "FontAtlas.h"

#include "IFont.h"
#include "FontImp.h"
#include "FontString.h"
#include "Render/PixelFormat.h"

#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "Render/IRenderPipeline.h"

#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>
#include <wchar.h>

namespace
{
int const ATLAS_SIDE = 256;

// The alpha bit of a 16-bit pixel.
unsigned const PIXEL_1555_ALPHA = 0x8000u;

// The bitmap header and the pixels.
struct FontAtlasScratch
{
    BITMAPINFOHEADER Header;
    unsigned short Bits[ATLAS_SIDE * ATLAS_SIDE];

    BITMAPINFO* Info() { return reinterpret_cast<BITMAPINFO*>(&Header); }
};

HBITMAP s_AtlasBitmap = nullptr;
HGDIOBJ s_AtlasPrevObj = nullptr;
std::unique_ptr<FontAtlasScratch> s_AtlasScratch;
HDC s_AtlasDc = nullptr;
unsigned s_AtlasMaxW = 0;
unsigned s_AtlasMaxH = 0;
unsigned s_AtlasMaterialKey = DACOM_CRC::GetCRC32("font");
unsigned s_AtlasDrawColor = 0;

std::vector<FontAtlasPage*> s_AtlasFreePages;

unsigned RoundUpPow2(unsigned value)
{
    if ((value & (value - 1)) == 0)
    {
        return value;
    }
    unsigned result = (value > 0x40) ? 0x80u : 1u;
    while (result < value)
    {
        result <<= 1;
    }
    return result;
}

IRenderPipeline* Pipe()
{
    return DALib::g_Pipeline;
}

// Reuse the first free page that is large enough, or create one.
// Retail: 0x00412cc0
FontAtlasPage* CreateAtlasPage(unsigned needW, unsigned needH)
{
    for (std::vector<FontAtlasPage*>::iterator it = s_AtlasFreePages.begin();
         it != s_AtlasFreePages.end(); ++it)
    {
        FontAtlasPage* const page = *it;
        if (page->PageW >= needW && page->PageH >= needH)
        {
            s_AtlasFreePages.erase(it);
            return page;
        }
    }

    FontAtlasPage* const page = new FontAtlasPage();

    unsigned long format = 0;
    PixelFormatFind(&format, 0x10, 5, 5, 5, 1);

    unsigned const texW = RoundUpPow2(needW);
    page->PageW = texW;
    unsigned const texH = RoundUpPow2(needH);
    page->PageH = texH;
    page->Texture = nullptr;

    unsigned format32 = (unsigned)format;
    Genresult const gr = DALib::g_Pipeline->CreateTexture(
        (int)texW, (int)texH, &format32, 1, 0, &page->Texture);
    if (gr != GR_OK)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
              __FILE__, __LINE__,
              "FontString - failed to create texture");
        delete page;
        return nullptr;
    }
    return page;
}

// Selects a font and restores the previous one at the end of the scope.
struct AtlasFontSelection
{
    HDC Dc;
    HGDIOBJ Previous;

    // Retail: 0x00412cb0
    AtlasFontSelection(HDC deviceContext, HGDIOBJ font)
        : Dc(deviceContext)
        , Previous(SelectObject(deviceContext, font))
    {
    }

    ~AtlasFontSelection()
    {
        SelectObject(Dc, Previous);
    }

    AtlasFontSelection(AtlasFontSelection const&) = delete;
    AtlasFontSelection& operator=(AtlasFontSelection const&) = delete;
};

// Whether the pages are large enough for the string.
bool GridCovers(FontAtlasPage const* head, unsigned width, unsigned height)
{
    unsigned sumW = 0;
    for (FontAtlasPage const* page = head; page != nullptr; page = page->NextX)
    {
        sumW += page->PageW;
    }
    if (sumW < width)
    {
        return false;
    }
    unsigned sumH = 0;
    for (FontAtlasPage const* page = head; page != nullptr; page = page->NextY)
    {
        sumH += page->PageH;
    }
    return sumH >= height;
}

// Pages for a string of this size. Null when it is empty or a texture cannot be created.
FontAtlasPage* CreateAtlasGrid(unsigned width, unsigned height)
{
    FontAtlasPage* head = nullptr;
    FontAtlasPage* rowTail = nullptr;
    for (int leftH = (int)height; leftH > 0;
         leftH -= (int)s_AtlasMaxH)
    {
        unsigned tileH = (unsigned)leftH;
        if (tileH >= s_AtlasMaxH)
        {
            tileH = s_AtlasMaxH;
        }
        int const srcY = (int)height - leftH;
        FontAtlasPage* previous = nullptr;
        for (int leftW = (int)width; leftW > 0;
             leftW -= (int)s_AtlasMaxW)
        {
            unsigned tileW = s_AtlasMaxW;
            if ((unsigned)leftW < tileW)
            {
                tileW = (unsigned)leftW;
            }
            FontAtlasPage* const page = CreateAtlasPage(tileW, tileH);
            if (page == nullptr)
            {
                FontAtlasFreePages(head);
                return nullptr;
            }
            if (previous != nullptr)
            {
                previous->NextX = page;
            }
            else if (head == nullptr)
            {
                head = page;
                rowTail = page;
            }
            else
            {
                rowTail->NextY = page;
                rowTail = page;
            }
            page->SrcX = (int)width - leftW;
            page->SrcY = srcY;
            previous = page;
        }
    }
    return head;
}

// Copy the shared bitmap into the page's texture, as much as the page uses.
bool UploadAtlasPage(FontAtlasPage const* page)
{
    SelectObject(s_AtlasDc, s_AtlasPrevObj);
    GetDIBits(s_AtlasDc, s_AtlasBitmap, 0, s_AtlasMaxH, s_AtlasScratch->Bits, s_AtlasScratch->Info(),
              DIB_RGB_COLORS);
    SelectObject(s_AtlasDc, s_AtlasBitmap);
    unsigned short const* source = s_AtlasScratch->Bits;

    RpLockedSurface lockOut;
    lockOut.Format = PixelFormatFromD3D(D3DFMT_UNKNOWN);
    IRenderPipeline* const pipeline = DALib::g_Pipeline;
    if (pipeline->LockTexture(page->Texture, 0, &lockOut) != GR_OK)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
              __FILE__, __LINE__,
              "FontString - Could not lock texture.");
        return false;
    }

    // Every pixel that is not black is opaque.
    unsigned long const pitch = (unsigned long)lockOut.Pitch;
    unsigned char* destRow = static_cast<unsigned char*>(lockOut.Bits);
    for (unsigned rowsLeft = page->UsedH; rowsLeft != 0; --rowsLeft)
    {
        unsigned short* const dest = reinterpret_cast<unsigned short*>(destRow);
        for (unsigned col = 0; col < page->UsedW; ++col)
        {
            unsigned short const pixel = source[col];
            dest[col] = (unsigned short)(
                ((pixel != 0) ? PIXEL_1555_ALPHA : 0u) | pixel);
        }
        source += s_AtlasMaxW;
        destRow += pitch;
    }
    DALib::g_Pipeline->UnlockTexture(page->Texture, 0);
    return true;
}

} // namespace

// Retail: 0x00412670
void FontAtlasEnsureScratch()
{
    s_AtlasMaxW = ATLAS_SIDE;
    s_AtlasMaxH = ATLAS_SIDE;

    s_AtlasScratch.reset(new FontAtlasScratch());
    BITMAPINFOHEADER& hdr = s_AtlasScratch->Header;
    hdr.biSize = sizeof(BITMAPINFOHEADER);
    hdr.biWidth = (LONG)s_AtlasMaxW;
    hdr.biHeight = -(LONG)s_AtlasMaxH;
    hdr.biPlanes = 1;
    hdr.biBitCount = 16;
    hdr.biCompression = BI_RGB;
    hdr.biSizeImage = sizeof(s_AtlasScratch->Bits);

    HDC screen = GetDC(nullptr);
    s_AtlasDc = CreateCompatibleDC(screen);
    s_AtlasBitmap = CreateCompatibleBitmap(screen, (int)s_AtlasMaxW, (int)s_AtlasMaxH);
    GetDIBits(s_AtlasDc, s_AtlasBitmap, 0, 1, nullptr, s_AtlasScratch->Info(), DIB_RGB_COLORS);
    ReleaseDC(nullptr, screen);

    s_AtlasPrevObj = SelectObject(s_AtlasDc, s_AtlasBitmap);
    SetTextAlign(s_AtlasDc, TA_LEFT | TA_TOP);
    SetBkColor(s_AtlasDc, RGB(0, 0, 0));
    SetBkMode(s_AtlasDc, TRANSPARENT);
    SetTextColor(s_AtlasDc, RGB(255, 255, 255));
}

// Retail: 0x004180c0
void FontDeviceReset()
{
    // 0 is never used: it marks a layout that has not been made.
    ++g_FontLayoutGeneration;
    if (g_FontLayoutGeneration == 0)
    {
        g_FontLayoutGeneration = 1;
    }
    NumberFaceResetAll();
    FontAtlasReleaseScratch();
    FontAtlasEnsureScratch();
}

void FontAtlasReleaseScratch()
{
    s_AtlasScratch.reset();
    SelectObject(s_AtlasDc, s_AtlasPrevObj);
    DeleteObject(s_AtlasBitmap);
    DeleteDC(s_AtlasDc);
}

void FontAtlasReleasePagePool()
{
    while (!s_AtlasFreePages.empty())
    {
        FontAtlasPage* const page = s_AtlasFreePages.front();
        IRenderPipeline* const rp = Pipe();
        if (rp != nullptr)
        {
            rp->DestroyTexture(page->Texture);
        }
        delete page;
        s_AtlasFreePages.erase(s_AtlasFreePages.begin());
    }
}

// Retail: 0x00413e80
void FontAtlasFreePages(FontAtlasPage*& head)
{
    FontAtlasPage* row = head;
    while (row != nullptr)
    {
        FontAtlasPage* const nextRow = row->NextY;
        FontAtlasPage* col = row;
        while (col != nullptr)
        {
            FontAtlasPage* const nextCol = col->NextX;
            col->NextY = nullptr;
            col->NextX = nullptr;
            s_AtlasFreePages.push_back(col);
            col = nextCol;
        }
        row = nextRow;
    }
    head = nullptr;
}

unsigned FontAtlasMaterialKey()
{
    return s_AtlasMaterialKey;
}

void FontAtlasSetMaterialKey(unsigned key)
{
    s_AtlasMaterialKey = key;
}

unsigned FontAtlasDrawColor()
{
    return s_AtlasDrawColor;
}

// Retail: 0x00417780
void FontAtlasSetDrawColor(unsigned packedRGBA)
{
    s_AtlasDrawColor = packedRGBA;
}

// Without skipSizeCheck the string must fit on a single page. After an error the remaining parts
// are still drawn into the bitmap, but not copied.
// Retail: 0x004127d0
bool CFontStringChild::Rasterize(bool skipSizeCheck)
{
    if (m_Font == nullptr)
    {
        return false;
    }

    // GetSize can discard the pages.
    int size[2];
    GetSize(size);
    int const rawW = size[0];
    int const rawH = size[1];
    unsigned checkW = (unsigned)rawW;
    unsigned checkH = (unsigned)rawH;

    if (!skipSizeCheck)
    {
        checkW = RoundUpPow2(checkW);
        checkH = RoundUpPow2(checkH);
        if (checkW > s_AtlasMaxW || checkH > s_AtlasMaxH)
        {
            return false;
        }
    }

    // Keep pages that are large enough. The same height means that they already show the text.
    if (m_GlyphHead != nullptr)
    {
        if (!GridCovers(m_GlyphHead, checkW, checkH))
        {
            FontAtlasFreePages(m_GlyphHead);
        }
        else if (m_GlyphHead->ContentH == (unsigned)rawH)
        {
            return true;
        }
    }

    if (m_GlyphHead == nullptr)
    {
        m_GlyphHead = CreateAtlasGrid(checkW, checkH);
        if (m_GlyphHead == nullptr)
        {
            return false;
        }
    }

    bool ok = true;
    FontAtlasPage* row = m_GlyphHead;
    HFONT const font = m_Font->GetHFont();
    AtlasFontSelection const selection(s_AtlasDc, font);

    for (int leftH = rawH; leftH > 0; leftH -= (int)s_AtlasMaxH)
    {
        unsigned tileH = (unsigned)leftH;
        if (tileH >= s_AtlasMaxH)
        {
            tileH = s_AtlasMaxH;
        }
        FontAtlasPage* page = row;
        for (int leftW = rawW; leftW > 0; leftW -= (int)s_AtlasMaxW)
        {
            unsigned tileW = s_AtlasMaxW;
            if ((unsigned)leftW < tileW)
            {
                tileW = (unsigned)leftW;
            }
            int const srcX = page->SrcX;
            int const srcY = page->SrcY;
            page->UsedW = tileW;
            page->UsedH = tileH;
            RECT clip;
            clip.left = 0;
            clip.top = 0;
            clip.right = (LONG)tileW;
            clip.bottom = (LONG)tileH;

            if (ExtTextOutW(s_AtlasDc, -srcX, -srcY, ETO_OPAQUE, &clip, m_Text.c_str(),
                            (UINT)m_Text.length(), nullptr) == FALSE)
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
                      __FILE__, __LINE__,
                      "FontString - ExtTextOutW failed.\n");
                ok = false;
            }
            else if (ok)
            {
                ok = UploadAtlasPage(page);
            }
            page = page->NextX;
        }
        row = row->NextY;
    }

    if (ok)
    {
        m_GlyphHead->ContentH = (unsigned)rawH;
    }
    return ok;
}
