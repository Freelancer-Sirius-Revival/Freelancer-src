// The font string atlas: renders a string with GDI into a shared scratch bitmap and uploads it
// as 16-bit texture pages for the font string drawing code.
//
// The page record and the scratch setup are described in FontAtlas.h.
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
#include <vector>
#include <wchar.h>

// Types and helpers local to this file.
namespace
{

// Shared GDI scratch for glyph upload.
int const ATLAS_SIDE = 256;
HBITMAP s_AtlasBitmap = nullptr;
HGDIOBJ s_AtlasPrevObj = nullptr;
unsigned short* s_AtlasBits = nullptr;
BITMAPINFO* s_AtlasBmi = nullptr;
HDC s_AtlasDc = nullptr;
// Zero until FontAtlasEnsureScratch, their only writer, sets both to 256.
unsigned s_AtlasMaxW = 0;
unsigned s_AtlasMaxH = 0;
// Set at static initialisation; FontAtlasSetMaterialKey replaces it.
unsigned s_AtlasMaterialKey = DACOM_CRC::GetCRC32("font");
// Zero at static initialisation; the only writer after that is FontAtlasSetDrawColor.
unsigned s_AtlasDrawColor = 0;
unsigned s_AtlasTexBytes = 0;

// The free pages, which CreateAtlasPage reuses and FontAtlasFreePages fills.
std::vector<FontAtlasPage*> s_AtlasFreePages;

unsigned RoundUpPow2(unsigned value)
{
    // 0 is kept as it is.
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
    if (DALib::g_Pipeline == nullptr)
    {
        return nullptr;
    }
    return DALib::g_Pipeline;
}

// Reuse the first page large enough. Only new textures need power-of-two dimensions.
// Retail: 0x00412cc0
FontAtlasPage* CreateAtlasPage(unsigned needW, unsigned needH)
{
    // A reused page keeps the offsets, used size and content height its last string left
    // there.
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

    // 16-bit 5/5/5/1.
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
              "E:\\FL\\Scratch\\Source\\Client\\cmn\\Font.cpp", 0x192,
              "FontString - failed to create texture");
        delete page;
        return nullptr;
    }
    s_AtlasTexBytes += texW * texH * sizeof(*s_AtlasBits);
    return page;
}

// The font selection Rasterize holds over its draw loop. Its destructor restores the previous
// object on every exit.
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

// The 0x20028-byte block FontAtlasEnsureScratch mallocs: a packed DIB, the header s_AtlasBmi points at,
// then the 256 x 256 16-bit pixels (biSizeImage 0x20000) s_AtlasBits points at.
struct FontAtlasScratch
{
    BITMAPINFOHEADER Header;        // +0x00
    unsigned short Bits[ATLAS_SIDE * ATLAS_SIDE]; // +0x28
};

static_assert(offsetof(FontAtlasScratch, Bits) == 0x28, "atlas pixels +0x28");
static_assert(sizeof(FontAtlasScratch) == 0x20028, "atlas scratch 0x20028");

} // namespace

// Retail: 0x00412670
void FontAtlasEnsureScratch()
{
    // Its only caller is FontDeviceReset, which deletes the previous objects first: there is no
    // lazy latch and no allocation check. Only the header is zeroed; the pixel area is left as
    // malloc returns it.
    s_AtlasMaxW = ATLAS_SIDE;
    s_AtlasMaxH = ATLAS_SIDE;

    FontAtlasScratch* block = static_cast<FontAtlasScratch*>(std::malloc(sizeof(FontAtlasScratch)));
    memset(&block->Header, 0, sizeof(block->Header));
    s_AtlasBmi = reinterpret_cast<BITMAPINFO*>(block);
    s_AtlasBits = block->Bits;

    BITMAPINFOHEADER& hdr = s_AtlasBmi->bmiHeader;
    hdr.biSize = sizeof(BITMAPINFOHEADER);
    hdr.biWidth = (LONG)s_AtlasMaxW;
    hdr.biHeight = -(LONG)s_AtlasMaxH;
    hdr.biPlanes = 1;
    hdr.biBitCount = 16;
    hdr.biCompression = BI_RGB;
    hdr.biSizeImage = sizeof(block->Bits);

    HDC screen = GetDC(nullptr);
    s_AtlasDc = CreateCompatibleDC(screen);
    s_AtlasBitmap = CreateCompatibleBitmap(screen, (int)s_AtlasMaxW, (int)s_AtlasMaxH);
    GetDIBits(s_AtlasDc, s_AtlasBitmap, 0, 1, nullptr, s_AtlasBmi, DIB_RGB_COLORS);
    ReleaseDC(nullptr, screen);

    s_AtlasPrevObj = SelectObject(s_AtlasDc, s_AtlasBitmap);
    SetTextAlign(s_AtlasDc, TA_LEFT | TA_TOP);
    SetBkColor(s_AtlasDc, RGB(0, 0, 0));
    SetBkMode(s_AtlasDc, TRANSPARENT);
    SetTextColor(s_AtlasDc, RGB(255, 255, 255));
}

// Invalidate cached measurements and number glyphs before replacing the GDI scratch.
// Retail: 0x004180c0
void FontDeviceReset()
{
    // Called from the render-manager init. The layout generation skips 0 on wrap.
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
    std::free(s_AtlasBmi);
    s_AtlasBmi = nullptr;
    SelectObject(s_AtlasDc, s_AtlasPrevObj);
    DeleteObject(s_AtlasBitmap);
    DeleteDC(s_AtlasDc);
}

void FontAtlasReleasePagePool()
{
    // DALib::g_Pipeline is re-read for every page.
    while (!s_AtlasFreePages.empty())
    {
        FontAtlasPage* const page = s_AtlasFreePages.front();
        IRenderPipeline* const rp = Pipe();
        if (rp != nullptr)
        {
            rp->DestroyTexture(page->Texture);
            s_AtlasTexBytes -= page->PageH * page->PageW * sizeof(*s_AtlasBits);
        }
        delete page;
        s_AtlasFreePages.erase(s_AtlasFreePages.begin());
    }
}

// Return the entire grid to the pool without destroying its textures.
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

// The store half of the key swap in ClientIMEFocus.cpp (ClientIMESwapFontMaterialKey), the
// only writer.
void FontAtlasSetMaterialKey(unsigned key)
{
    s_AtlasMaterialKey = key;
}

unsigned FontAtlasDrawColor()
{
    return s_AtlasDrawColor;
}

// Retail: 0x00417780
void FontAtlasSetDrawColor(unsigned packedARGB)
{
    s_AtlasDrawColor = packedARGB;
}

// Draw into the shared bitmap one tile at a time. Number faces require a single page.
// After a failed draw or lock, continue drawing but skip further uploads.
// Retail: 0x004127d0
unsigned char CFontStringChild::Rasterize(unsigned char skipSizeCheck)
{
    if (m_Font == nullptr)
    {
        return 0;
    }

    // GetSize may itself send a stale grid back to the pool before m_GlyphHead is read below.
    // The grid is checked and built with the check extents, the text drawn with the raw ones.
    int size[2];
    GetSize(size);
    int const rawW = size[0];
    int const rawH = size[1];
    unsigned checkW = (unsigned)rawW;
    unsigned checkH = (unsigned)rawH;

    // With a zero argument both extents go to a power of two and must fit the scratch. The
    // original also sets a flag on a miss that nothing reads; it is left out.
    if (skipSizeCheck == 0)
    {
        checkW = RoundUpPow2(checkW);
        checkH = RoundUpPow2(checkH);
        if (checkW > s_AtlasMaxW || checkH > s_AtlasMaxH)
        {
            return 0;
        }
    }

    // An existing grid is kept when its first row's widths and first column's heights cover
    // the checked extents; with the head's content height equal to the raw height it needs no
    // redraw. A grid that does not cover goes back to the pool.
    if (m_GlyphHead != nullptr)
    {
        unsigned sumW = 0;
        for (FontAtlasPage* page = m_GlyphHead; page != nullptr; page = page->NextX)
        {
            sumW += page->PageW;
        }
        bool covers = sumW >= checkW;
        if (covers)
        {
            unsigned sumH = 0;
            for (FontAtlasPage* page = m_GlyphHead; page != nullptr; page = page->NextY)
            {
                sumH += page->PageH;
            }
            covers = sumH >= checkH;
        }
        if (covers)
        {
            if (m_GlyphHead->ContentH == (unsigned)rawH)
            {
                return 1;
            }
        }
        else
        {
            FontAtlasFreePages(m_GlyphHead);
        }
    }

    // Build the grid: unsigned clamps, signed loop tests, both limits re-read every step. The
    // pool's result is not tested.
    if (m_GlyphHead == nullptr)
    {
        FontAtlasPage* head = nullptr;
        FontAtlasPage* rowTail = nullptr;
        for (int leftH = (int)checkH; leftH > 0;
             leftH -= (int)s_AtlasMaxH)
        {
            unsigned tileH = (unsigned)leftH;
            if (tileH >= s_AtlasMaxH)
            {
                tileH = s_AtlasMaxH;
            }
            int const srcY = (int)checkH - leftH;
            FontAtlasPage* previous = nullptr;
            for (int leftW = (int)checkW; leftW > 0;
                 leftW -= (int)s_AtlasMaxW)
            {
                unsigned tileW = s_AtlasMaxW;
                if ((unsigned)leftW < tileW)
                {
                    tileW = (unsigned)leftW;
                }
                FontAtlasPage* const page = CreateAtlasPage(tileW, tileH);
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
                page->SrcX = (int)checkW - leftW;
                page->SrcY = srcY;
                previous = page;
            }
        }
        m_GlyphHead = head;
        if (head == nullptr)
        {
            return 0;
        }
    }

    // The HFONT from GetHFont is selected without a test.
    unsigned char ok = 1;
    FontAtlasPage* row = m_GlyphHead;
    HFONT const font = m_Font->GetHFont();
    AtlasFontSelection const selection(s_AtlasDc, font);

    // Row and column counts follow the raw extents alone (no null test on the page links).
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

            UINT const length =
                m_Text != nullptr ? (UINT)wcslen(m_Text) : 0;
            if (ExtTextOutW(s_AtlasDc, -srcX, -srcY, ETO_OPAQUE, &clip, m_Text, length,
                            nullptr) == FALSE)
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
                      "E:\\FL\\Scratch\\Source\\Client\\cmn\\Font.cpp", 0x329,
                      "FontString - ExtTextOutW failed.\n");
                ok = 0;
            }
            else if (ok != 0)
            {
                // GetDIBits over the full scratch height.
                SelectObject(s_AtlasDc, s_AtlasPrevObj);
                GetDIBits(s_AtlasDc, s_AtlasBitmap, 0, s_AtlasMaxH, s_AtlasBits, s_AtlasBmi,
                          DIB_RGB_COLORS);
                SelectObject(s_AtlasDc, s_AtlasBitmap);
                unsigned short const* source = s_AtlasBits;

                // Only the format word lockOut[4] is seeded, with PixelFormatFromD3D(0);
                // lockOut[2] is the pitch and lockOut[3] the bits.
                unsigned long lockOut[5];
                lockOut[4] = (unsigned long)PixelFormatFromD3D(0);
                IRenderPipeline* const pipeline =
                    DALib::g_Pipeline;
                if (pipeline->LockTexture(page->Texture, 0, lockOut) != GR_OK)
                {
                    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
                          "E:\\FL\\Scratch\\Source\\Client\\cmn\\Font.cpp", 0x34c,
                          "FontString - Could not lock texture.");
                    ok = 0;
                }
                else
                {
                    // Bit 15 (alpha) set on every non-zero pixel.
                    unsigned long const pitch = lockOut[2];
                    unsigned char* destRow = reinterpret_cast<unsigned char*>(lockOut[3]);
                    for (unsigned rowsLeft = tileH; rowsLeft != 0; --rowsLeft)
                    {
                        unsigned short* const dest = reinterpret_cast<unsigned short*>(destRow);
                        for (unsigned col = 0; col < tileW; ++col)
                        {
                            unsigned short const pixel = source[col];
                            dest[col] = (unsigned short)(
                                ((pixel != 0) ? 0x8000u : 0u) | pixel);
                        }
                        source += s_AtlasMaxW;
                        destRow += pitch;
                    }
                    // DALib::g_Pipeline is re-read.
                    DALib::g_Pipeline
                        ->UnlockTexture(page->Texture, 0);
                }
            }
            page = page->NextX;
        }
        row = row->NextY;
    }

    if (ok != 0)
    {
        m_GlyphHead->ContentH = (unsigned)rawH;
    }
    return ok;
}
