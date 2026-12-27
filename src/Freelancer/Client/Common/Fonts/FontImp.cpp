// The TrueType fonts of fonts.ini: loading, scaling to the resolution and measuring text.
//
// Retail: freelancer.exe, Client\cmn\Font.cpp.

#include "FontImp.h"

#include "Common/ClientFileNames.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/FontQuality.h"
#include "DACOM/DACOM.h"
#include "FontAtlas.h"
#include "FontString.h"
#include "Core/Globals.h"
#include "Core/RenderMgr.h"
#include "Core/Widescreen.h"
#include "Common/Graphics/ScreenQuadState.h"

#include <cmath>
#include <cstring>
#include <cwchar>
#include <list>
#include <stdarg.h>
#include <stdio.h>

namespace
{
// The width of this text decides the scale of a font.
wchar_t const PANGRAM[] = L"In the beginning the Earth was without form and void.";

// 1 / 800.
float const PANGRAM_WIDTH_SCALE = 0.00125f;

// The font heights are meant for this resolution.
int const REFERENCE_SURFACE_WIDTH = 800;
double const REFERENCE_SURFACE_HEIGHT = 600.0;

double const PANGRAM_RATIO_TOLERANCE = 0.001;
int const MIN_SEARCH_HEIGHT = 4;

DWORD const NT4_MAJOR_VERSION = 4;

std::list<CFontImp> s_FontList;

// Whether Windows can measure a whole string in one call (later than NT 4).
bool s_FontWholeStringExtent = true;
bool s_FontOsVersionProbed = false;

// Retail: 0x004183c0
void FontIDFormat(FixedString<64>* dst, char const* fmt, ...)
{
    char buffer[0x40];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);
    *dst = buffer;
}
} // namespace

// Retail: 0x00417d50
CFontImp::CFontImp()
    : m_FixedHeight(0.0f)
    , m_InitLineHeight(0)
    , m_Dc(nullptr)
    , m_Font(nullptr)
    , m_RealizedHeight(0)
    , m_LayoutGeneration(0)
{
    m_Name.Length = 0;
    m_Name.Data[0] = '\0';
    m_ID.Length = 0;
    m_ID.Data[0] = '\0';
    m_Face.Length = 0;
    m_Face.Data[0] = '\0';
}

// Retail: 0x00416490
CFontImp::~CFontImp()
{
    // Delete the DC first: a font that is selected into a DC cannot be deleted.
    if (m_Dc != nullptr)
    {
        DeleteDC(m_Dc);
    }
    if (m_Font != nullptr)
    {
        DeleteObject(m_Font);
    }
}

// Retail: 0x00417ca0
void CFontImp::SetName(char const* nickname)
{
    if (m_ID.Length == 0)
    {
        m_ID = nickname;
    }
    m_Name = nickname;
}

// Retail: 0x00415ea0
bool CFontImp::Realize(int height)
{
    if (m_Font != nullptr)
    {
        if (m_RealizedHeight == height || height == m_Metrics.tmHeight)
        {
            return true;
        }
        DeleteObject(m_Font);
        m_Font = nullptr;
    }
    m_LogFont.lfHeight = height;
    m_Font = CreateFontIndirectA(&m_LogFont);
    if (m_Font == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: failed to create font %s height=%d\n", __FILE__, __LINE__,
              m_Name.Data, height);
        return false;
    }
    m_RealizedHeight = height;
    SelectObject(m_Dc, m_Font);
    GetTextMetricsA(m_Dc, &m_Metrics);
    m_LayoutGeneration = g_FontLayoutGeneration;
    return true;
}

// Retail: 0x00415e40
double CFontImp::MeasurePangramRatio(int height, int width)
{
    Realize(height);
    int extent[2];
    MeasureString(extent, PANGRAM, FONT_LENGTH_TO_NUL);
    return (double)extent[0] / width;
}

// Change the height one pixel at a time. Growing stops before the target is passed, shrinking after
// it.
// Retail: 0x00416f50
int CFontImp::SearchScaleDelta(float fixed, int screenW, int screenH, float target)
{
    int const startHeight = (int)std::floor(screenH * fixed + 0.5);
    int delta = 0;
    Realize(startHeight);
    int extent[2];
    MeasureString(extent, PANGRAM, FONT_LENGTH_TO_NUL);
    double ratio = (double)extent[0] / screenW;
    int const step = ratio > target ? -1 : 1;
    if (std::fabs(ratio - target) <= PANGRAM_RATIO_TOLERANCE)
        return delta;

    for (;;)
    {
        if ((unsigned)GetLineHeight() > (unsigned)(startHeight + delta))
        {
            break;
        }
        Realize(startHeight + step + delta);
        MeasureString(extent, PANGRAM, FONT_LENGTH_TO_NUL);
        ratio = (double)extent[0] / screenW;
        if (step > 0)
        {
            if (ratio > target)
            {
                break;
            }
            delta += step;
        }
        else
        {
            delta += step;
            if (ratio <= target)
            {
                break;
            }
            if (startHeight + delta <= MIN_SEARCH_HEIGHT)
            {
                break;
            }
        }
        if (std::fabs(ratio - target) <= PANGRAM_RATIO_TOLERANCE)
        {
            break;
        }
    }
    return delta;
}

namespace
{
    // The width that a 4:3 screen of this height would have. With the full width of a wide screen
    // the fonts would be too large for the interface.
    int FontSurfaceWidth()
    {
        return (int)std::floor(WidescreenEquivalentSurfaceWidth() + 0.5);
    }

    // Use the font files that [FontFiles] of fonts.ini names (relative to the DATA folder) without
    // installing them.
    void AddPrivateFontFiles(char const* iniPath, IFileSystem* filesys)
    {
        INIReader reader;
        if (!reader.Open(iniPath, false))
            return;
        while (reader.ReadHeader())
        {
            if (!reader.IsHeader("FontFiles"))
                continue;
            while (reader.ReadValue())
            {
                char const* const value = reader.GetValueString();
                if (value == nullptr || value[0] == '\0')
                    continue;
                char fontPath[MAX_PATH];
                GetFileSysPath(fontPath, value, filesys);
                if (AddFontResourceExA(fontPath, FR_PRIVATE, nullptr) == 0)
                    g_Fdump(FDUMP_WARNING, "WARNING:General:font file (%s) could not be added\n",
                            fontPath);
            }
        }
    }
} // namespace

// Retail: 0x00416110
int CFontImp::ComputeScaleDelta()
{
    if (m_FixedHeight == 0.0f)
    {
        return 0;
    }
    int const surfaceWidth = FontSurfaceWidth();
    std::map<int, int>::iterator const hit = m_ScaleDeltaByWidth.find(surfaceWidth);
    if (hit != m_ScaleDeltaByWidth.end())
    {
        return hit->second;
    }
    bool const hadFont = m_Font != nullptr;
    int const oldHeight = m_RealizedHeight;
    Realize((int)std::floor(m_FixedHeight * REFERENCE_SURFACE_HEIGHT + 0.5));
    int extent[2];
    MeasureString(extent, PANGRAM, FONT_LENGTH_TO_NUL);
    float const target = extent[0] * PANGRAM_WIDTH_SCALE;
    int const delta = SearchScaleDelta(m_FixedHeight, surfaceWidth,
                                       (int)g_RenderSurfaceHeight, target);
    m_ScaleDeltaByWidth[surfaceWidth] = delta;
    if (hadFont)
    {
        Realize(oldHeight);
    }
    return delta;
}

int CFontImp::ComputeScaleDeltaByRatio()
{
    if (m_FixedHeight == 0.0f)
    {
        return 0;
    }
    int const surfaceWidth = FontSurfaceWidth();
    std::map<int, int>::iterator const hit = m_ScaleDeltaByWidth.find(surfaceWidth);
    if (hit != m_ScaleDeltaByWidth.end())
    {
        return hit->second;
    }
    bool const hadFont = m_Font != nullptr;
    int const oldHeight = m_RealizedHeight;
    float const target = (float)MeasurePangramRatio(
        (int)std::floor(m_FixedHeight * REFERENCE_SURFACE_HEIGHT + 0.5),
        REFERENCE_SURFACE_WIDTH);
    int const delta = SearchScaleDelta(m_FixedHeight, surfaceWidth,
                                       (int)g_RenderSurfaceHeight, target);
    m_ScaleDeltaByWidth[surfaceWidth] = delta;
    if (hadFont)
    {
        Realize(oldHeight);
    }
    return delta;
}

// Set the generation first, because measuring calls this function again.
void CFontImp::RefreshScale(bool ratioTarget)
{
    if (m_LayoutGeneration == g_FontLayoutGeneration)
    {
        return;
    }
    m_LayoutGeneration = g_FontLayoutGeneration;
    float const base = GetFixedHeight() * (int)g_RenderSurfaceHeight;
    int const delta = ratioTarget ? ComputeScaleDeltaByRatio() : ComputeScaleDelta();
    Realize((int)std::floor(delta + base + 0.5));
}

// Retail: 0x00415a80
bool CFontImp::Init(FontDesc const& desc)
{
    // A second call replaces the DC and the font. The DC goes first, see the destructor.
    if (m_Dc != nullptr)
        DeleteDC(m_Dc);
    if (m_Font != nullptr)
        DeleteObject(m_Font);
    m_Font = nullptr;
    m_LayoutGeneration = 0;
    FontIDFormat(&m_ID, "%s", desc.Face);
    m_Face = desc.Face;
    memset(&m_LogFont, 0, sizeof(m_LogFont));
    m_LogFont.lfWeight = desc.Bold ? FW_BOLD : FW_NORMAL;
    m_LogFont.lfCharSet = DEFAULT_CHARSET;
    m_LogFont.lfOutPrecision = OUT_TT_PRECIS;
    m_LogFont.lfQuality = (BYTE)FontQuality::g_Quality; // [Fonts] quality of decomp_extended.ini
    strncpy(m_LogFont.lfFaceName, m_Face.Data, sizeof(m_LogFont.lfFaceName) - 1);
    m_LogFont.lfItalic = desc.Italic ? 1 : 0;
    m_LogFont.lfUnderline = desc.Underline ? 1 : 0;
    m_Dc = CreateCompatibleDC(nullptr);
    m_FixedHeight = desc.FixedHeight;
    RefreshScale(false);
    m_InitLineHeight = m_Metrics.tmHeight;
    return true;
}

// Retail: 0x00416550
char const* CFontImp::GetID()
{
    return m_ID.Data;
}

// Retail: 0x00416560
char const* CFontImp::GetName() const
{
    return m_Name.Data;
}

// Retail: 0x00416ad0
float CFontImp::GetFixedHeight() const
{
    return m_FixedHeight;
}

// Retail: 0x00416570
HFONT__* CFontImp::GetHFont()
{
    RefreshScale(false);
    return m_Font;
}

// Retail: 0x00416820
LOGFONTA const* CFontImp::GetLogFont()
{
    RefreshScale(false);
    return &m_LogFont;
}

// Retail: 0x00416dc0
float CFontImp::GetGlyphAdvance(wchar_t ch)
{
    RefreshScale(true);
    HDC const selectedDc = m_Dc;
    HGDIOBJ const previous = SelectObject(selectedDc, m_Font);
    UINT const glyph = (unsigned short)ch;
    INT width = 0;
    GetCharWidthW(m_Dc, glyph, glyph, &width);
    float const advance = (float)width;
    SelectObject(selectedDc, previous);
    return advance;
}

// Retail: 0x00416af0
int CFontImp::GetLineHeight()
{
    RefreshScale(false);
    if (m_Font != nullptr)
    {
        return m_Metrics.tmHeight;
    }
    return GetInitLineHeight();
}

// Retail: 0x00416ae0
int CFontImp::GetInitLineHeight() const
{
    return m_InitLineHeight;
}

// In pixels, 0 x 0 when the text is empty or cannot be measured.
// Retail: 0x00415f60
void CFontImp::MeasureString(int* outWH, wchar_t const* text, int len)
{
    RefreshScale(false);

    int width = 0;
    int height = 0;
    if (text != nullptr && len != 0)
    {
        HDC const selectedDc = m_Dc;
        HGDIOBJ const previous = SelectObject(selectedDc, m_Font);
        if (len == FONT_LENGTH_TO_NUL)
        {
            len = (int)wcslen(text);
        }

        if (!s_FontOsVersionProbed)
        {
            s_FontOsVersionProbed = true;
            OSVERSIONINFOA version;
            version.dwOSVersionInfoSize = sizeof(version);
#pragma warning(push)
#pragma warning(disable : 4996) // deprecated
            BOOL const versionFlag = GetVersionExA(&version);
#pragma warning(pop)
            if (versionFlag)
            {
                s_FontWholeStringExtent = version.dwMajorVersion > NT4_MAJOR_VERSION;
            }
            else
            {
                s_FontWholeStringExtent = false;
            }
        }

        SIZE extent;
        BOOL ok = FALSE;
        if (s_FontWholeStringExtent)
        {
            ok = GetTextExtentPointW(selectedDc, text, len, &extent);
        }
        else
        {
            extent.cx = 0;
            extent.cy = m_Metrics.tmHeight;
            unsigned const count = (unsigned)len;
            for (unsigned index = 0; index < count; ++index)
            {
                UINT const glyph = (unsigned short)text[index];
                INT glyphWidth = 0;
                ok = GetCharWidthW(selectedDc, glyph, glyph, &glyphWidth);
                if (!ok)
                {
                    break;
                }
                extent.cx += glyphWidth;
            }
        }

        if (ok)
        {
            width = extent.cx;
            height = extent.cy;
        }
        SelectObject(selectedDc, previous);
    }
    outWH[0] = width;
    outWH[1] = height;
}

// The number of characters that fit into maxWidth pixels.
// Retail: 0x004172b0
int CFontImp::ProbeString(int maxWidth, wchar_t const* text, int len)
{
    RefreshScale(true);
    int count = 0;
    unsigned sum = 0;
    unsigned index = 0;
    if (len == FONT_LENGTH_TO_NUL)
    {
        len = (int)wcslen(text);
    }
    HDC const selectedDc = m_Dc;
    HGDIOBJ const previous = SelectObject(selectedDc, m_Font);
    unsigned const limit = (unsigned)maxWidth;
    if ((unsigned)len > 0)
    {
        do
        {
            if (sum >= limit)
            {
                break;
            }
            UINT const glyph = (unsigned short)text[index];
            INT width = 0;
            GetCharWidthW(m_Dc, glyph, glyph, &width);
            unsigned const next = (unsigned)width + sum;
            if (next > limit)
            {
                break;
            }
            ++count;
            sum = next;
            ++index;
        } while (index < (unsigned)len);
    }
    SelectObject(selectedDc, previous);
    return count;
}

// Retail: 0x004170e0
int CFontImp::GetCharWidths(wchar_t const* text, int len, int* outWidths)
{
    RefreshScale(true);

    HDC const selectedDc = m_Dc;
    HGDIOBJ const previous = SelectObject(selectedDc, m_Font);
    if (len == FONT_LENGTH_TO_NUL)
    {
        len = (int)wcslen(text);
    }
    int sum = 0;
    for (unsigned index = 0; index < (unsigned)len; ++index)
    {
        UINT const glyph = (unsigned short)text[index];
        INT width = 0;
        GetCharWidthW(m_Dc, glyph, glyph, &width);
        sum += width;
        outWidths[index] = width;
    }
    SelectObject(selectedDc, previous);
    return sum;
}

// The font files first, so that the fonts below can use them.
// Retail: 0x00417800
int LoadFonts(char const* path, IFileSystem* filesys)
{
    char fullPath[MAX_PATH];
    int count = 0;
    GetFileSysPath(fullPath, path, filesys);
    AddPrivateFontFiles(fullPath, filesys);
    INIReader reader;
    if (!reader.Open(fullPath, false) || !reader.ReadHeader())
        return count;
    reader.WarnUnknownNames(FONT_NAMES);

    do
    {
        if (!reader.IsHeader("TrueType"))
        {
            continue;
        }
        FixedString<0x80> nickname;
        nickname.Length = 0;
        nickname.Data[0] = '\0';
        FixedString<0x80> fontName;
        fontName.Length = 0;
        fontName.Data[0] = '\0';
        float fixedHeight = 0.0f;
        while (reader.ReadValue())
        {
            if (reader.IsValue("nickname"))
            {
                char const* const value = reader.GetValueString();
                if (value == nullptr)
                {
                    nickname.Length = 0;
                    nickname.Data[0] = '\0';
                }
                else
                {
                    nickname.Length = CopyBoundedString(nickname.Data, sizeof(nickname.Data), value);
                }
            }
            else if (reader.IsValue("font"))
            {
                char const* const value = reader.GetValueString(0);
                if (value == nullptr)
                {
                    fontName.Length = 0;
                    fontName.Data[0] = '\0';
                }
                else
                {
                    fontName.Length = CopyBoundedString(fontName.Data, sizeof(fontName.Data), value);
                }
            }
            else if (reader.IsValue("fixed_height"))
            {
                fixedHeight = reader.GetValueFloat(0);
            }
        }
        {
            CFontImp temp;
            s_FontList.insert(s_FontList.end(), temp);
        }
        CFontImp* const imp = &s_FontList.back();
        imp->SetName(nickname.Data);

        FontDesc desc;
        desc.Face = fontName.Data;
        desc.FixedHeight = fixedHeight;
        desc.Bold = false;
        desc.Italic = false;
        desc.Underline = false;
        if (imp->Init(desc))
        {
            ++count;
        }
        else
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: failed to create FONT font %s", __FILE__, __LINE__, nickname.Data);
        }
    } while (reader.ReadHeader());
    return count;
}

// Retail: 0x004177b0
IFont* FindMenuFontImp(char const* nickname)
{
    for (CFontImp& font : s_FontList)
    {
        if (_stricmp(font.GetName(), nickname) == 0)
        {
            return &font;
        }
    }
    return nullptr;
}

// Retail: 0x004174a0
void FontShutdown()
{
    FontAtlasReleaseScratch();
    std::list<CFontImp>::iterator it = s_FontList.begin();
    while (it != s_FontList.end())
    {
        it = s_FontList.erase(it);
    }
    FontAtlasReleasePagePool();
    NumberFaceResetAll();
    ScreenQuadResetDrawBatchCache();
}
