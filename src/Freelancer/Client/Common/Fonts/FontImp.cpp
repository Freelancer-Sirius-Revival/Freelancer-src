// CFontImp, the TrueType font: realising the GDI face at the current resolution, measuring and
// auto-scaling text, and the font list loaded from fonts.ini.
//
// The class is described in FontImp.h. The widescreen adjustments are decomp-only.
//
// Retail: freelancer.exe, Client\cmn\Font.cpp.

#include "FontImp.h"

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

// Helpers local to this file.
namespace
{
// The calibration pangram every autoscale search measures.
wchar_t const PANGRAM[] = L"In the beginning the Earth was without form and void.";

// The reference width factor (1/800) of the ComputeScaleDelta target.
float const PANGRAM_WIDTH_SCALE = 0.00125f;

// The 800 x 600 reference surface the font heights are designed for.
int const REFERENCE_SURFACE_WIDTH = 800;
double const REFERENCE_SURFACE_HEIGHT = 600.0;

// The autoscale searches stop once the pangram ratio is this close to the target.
double const PANGRAM_RATIO_TOLERANCE = 0.001;
// The shrinking search stops at this pixel height.
int const MIN_SEARCH_HEIGHT = 4;

// Windows NT 4.0's major version; later versions measure the whole string in one call.
DWORD const NT4_MAJOR_VERSION = 4;

// The font list. At exit every font left in it is destroyed.
std::list<CFontImp> s_FontList;

// "Measure the whole string in one call", initially set. The first MeasureString settles it from
// the OS version: set when dwMajorVersion > 4, cleared when GetVersionExA fails.
bool s_FontWholeStringExtent = true;
// Once-guard of that probe, set before GetVersionExA is called.
bool s_FontOsVersionProbed = false;

// FixedString<64> formatting into a 0x40-byte stack buffer, cut at 0x3f characters, then the
// FixedString<64> assignment (strlen clamped to 0x3f, copy, terminator, length).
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
    // The DC is deleted first, so that the font is no longer selected into it when it is
    // deleted.
    if (m_Dc != nullptr)
    {
        DeleteDC(m_Dc);
        m_Dc = nullptr;
    }
    if (m_Font != nullptr)
    {
        DeleteObject(m_Font);
        m_Font = nullptr;
    }
    m_LayoutGeneration = 0;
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

// Reuse the face for either its requested height or the height GDI actually reported.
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
    // The measured width is read unsigned.
    Realize(height);
    int extent[2];
    MeasureString(extent, PANGRAM, FONT_LENGTH_TO_NUL);
    return (double)(unsigned)extent[0] / (double)width;
}

// Fit the calibration text one pixel at a time. Keep a shrinking step that crosses
// the target and discard a growing step that overshoots.
// Retail: 0x00416f50
int CFontImp::SearchScaleDelta(float fixed, int screenW, int screenH, float target)
{
    int const startHeight = (int)(
        std::floor((double)screenH * (double)fixed + 0.5));
    int delta = 0;
    Realize(startHeight);
    int extent[2];
    MeasureString(extent, PANGRAM, FONT_LENGTH_TO_NUL);
    // The width becomes a float once, every ratio divides by it.
    float const widthF = (float)screenW;
    double ratio = (double)(unsigned)extent[0] / widthF;
    // NaN takes 1.
    int step = -1;
    if (!(ratio > target))
    {
        step = 1;
    }
    // The tolerance is a double.
    if (!(std::fabs(ratio - target) > PANGRAM_RATIO_TOLERANCE))
        return delta;

    for (;;)
    {
        // Compared unsigned.
        if ((unsigned)GetLineHeight() > (unsigned)(startHeight + delta))
        {
            break;
        }
        Realize(startHeight + step + delta);
        MeasureString(extent, PANGRAM, FONT_LENGTH_TO_NUL);
        ratio = (double)(unsigned)extent[0] / widthF;
        if (step > 0)
        {
            // Growing -- stop before taking a step that overshoots.
            if (ratio > target)
            {
                break;
            }
            delta += step;
        }
        else
        {
            // Shrinking -- take the step, then stop at or below the target or the minimum
            // height.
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
        if (!(std::fabs(ratio - target) > PANGRAM_RATIO_TOLERANCE))
        {
            break;
        }
    }
    return delta;
}

// Helpers local to this file.
namespace
{
    // The surface width both scale-delta searches read: the width a 4:3 surface of this height
    // would have, so the pangram is fitted to the same share of the (Hor+, height-scaled)
    // interface as on 4:3 -- the full width would grow every font by the Hor+ factor. It is
    // also the cache key, which then tells 1280x720 from 1280x960.
    int FontSurfaceWidth()
    {
        return (int)std::floor(WidescreenEquivalentSurfaceWidth() + 0.5);
    }

    // Makes the font files that the [FontFiles] section of the fonts file names available to
    // this process only, so that the game needs no installed copy of them. Each value of the
    // section is a font file, relative to the data folder (fonts\agencyb.ttf); one that does not
    // load is logged. A file without the section adds nothing.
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

// Cache the height correction by effective surface width. Use the reference width
// multiplier here and division in ComputeScaleDeltaByRatio.
// Retail: 0x00416110
int CFontImp::ComputeScaleDelta()
{
    if (m_FixedHeight == 0.0f)
    {
        return 0;
    }
    // Cached per surface width.
    int const surfaceWidth = FontSurfaceWidth();
    std::map<int, int>::iterator const hit = m_ScaleDeltaByWidth.find(surfaceWidth);
    if (hit != m_ScaleDeltaByWidth.end())
    {
        return hit->second;
    }
    bool const hadFont = m_Font != nullptr;
    int const oldHeight = m_RealizedHeight;
    Realize((int)std::floor((double)m_FixedHeight * REFERENCE_SURFACE_HEIGHT + 0.5));
    int extent[2];
    MeasureString(extent, PANGRAM, FONT_LENGTH_TO_NUL);
    float const target = (float)((double)(unsigned)extent[0] *
                                            (double)PANGRAM_WIDTH_SCALE);
    int const delta = SearchScaleDelta(m_FixedHeight, surfaceWidth,
                                       (int)g_RenderSurfaceHeight, target);
    m_ScaleDeltaByWidth[surfaceWidth] = delta;
    if (hadFont)
    {
        Realize(oldHeight);
    }
    return delta;
}

// Glyph measurements divide by the reference width but share the same cache as whole strings.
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
        (int)std::floor((double)m_FixedHeight * REFERENCE_SURFACE_HEIGHT + 0.5),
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

// Stamp the generation before measuring so the search can call MeasureString again.
void CFontImp::RefreshScale(bool ratioTarget)
{
    if (m_LayoutGeneration == g_FontLayoutGeneration)
    {
        return;
    }
    m_LayoutGeneration = g_FontLayoutGeneration;
    float const base = (float)((double)GetFixedHeight() *
                                          (double)(int)g_RenderSurfaceHeight);
    int const delta = ratioTarget ? ComputeScaleDeltaByRatio() : ComputeScaleDelta();
    Realize((int)(
        std::floor((double)delta + (double)base + 0.5)));
}

// Retail: 0x00415a80
bool CFontImp::Init(FontDesc const& desc)
{
    // The previous handles are only forgotten.
    if (m_Font != nullptr)
    {
        m_Font = nullptr;
    }
    if (m_Dc != nullptr)
    {
        m_Dc = nullptr;
    }
    m_LayoutGeneration = 0;
    // The ID is the face name.
    FontIDFormat(&m_ID, "%s", desc.Face);
    m_Face = desc.Face;
    memset(&m_LogFont, 0, sizeof(m_LogFont));
    m_LogFont.lfWidth = 0;
    m_LogFont.lfEscapement = 0;
    m_LogFont.lfOrientation = 0;
    m_LogFont.lfWeight = desc.Bold ? FW_BOLD : FW_NORMAL;
    m_LogFont.lfCharSet = DEFAULT_CHARSET;
    m_LogFont.lfOutPrecision = OUT_TT_PRECIS;
    m_LogFont.lfClipPrecision = 0;
    m_LogFont.lfQuality = (BYTE)FontQuality::g_Quality; // [Fonts] quality
    m_LogFont.lfPitchAndFamily = 0;
    strncpy(m_LogFont.lfFaceName, m_Face.Data, sizeof(m_LogFont.lfFaceName) - 1);
    m_LogFont.lfFaceName[sizeof(m_LogFont.lfFaceName) - 1] = '\0';
    m_LogFont.lfItalic = desc.Italic ? 1 : 0;
    m_LogFont.lfUnderline = desc.Underline ? 1 : 0;
    m_LogFont.lfStrikeOut = 0;
    if (m_Dc == nullptr)
    {
        m_Dc = CreateCompatibleDC(nullptr);
    }
    m_FixedHeight = desc.FixedHeight;
    // The autoscale prelude (the generation is 0 here and g_FontLayoutGeneration never is, so
    // it always runs).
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
char const* CFontImp::GetName()
{
    return m_Name.Data;
}

// Retail: 0x00416ad0
float CFontImp::GetFixedHeight()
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
    // GetCharWidthW result not checked.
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
int CFontImp::GetInitLineHeight()
{
    return m_InitLineHeight;
}

// Measure in pixels. A failed OS probe or a major version through 4 selects per-glyph widths.
// Retail: 0x00415f60
void CFontImp::MeasureString(int* outWH, wchar_t const* text, int len)
{
    // outWH is the SIZE the caller passes by pointer; both halves are written on every path.
    RefreshScale(false);

    int width = 0;
    int height = 0;
    // A null string or a zero length measures as 0 x 0 without touching the DC.
    if (text != nullptr && len != 0)
    {
        HDC const selectedDc = m_Dc;
        HGDIOBJ const previous = SelectObject(selectedDc, m_Font);
        if (len == FONT_LENGTH_TO_NUL)
        {
            len = (int)wcslen(text);
        }

        // The one-time OS probe.
        if (!s_FontOsVersionProbed)
        {
            s_FontOsVersionProbed = true;
            OSVERSIONINFOA version;
            version.dwOSVersionInfoSize = sizeof(version);
#pragma warning(push)
#pragma warning(disable : 4996) // GetVersionExA is deprecated; retail calls it here.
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
            // Per-glyph sum through GetCharWidthW. The count is compared
            // unsigned, and the first failing glyph zeroes the result.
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

        // Any failure (or an empty loop) reports 0 x 0.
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

// Return the number of leading characters that fit, adding whole glyph widths in pixels.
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
    // Stop once the sum reaches maxWidth or the next character would pass it; both compares
    // are unsigned.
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
    // Unsigned index loop; GetCharWidthW's result is not checked.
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

// Register private files first so even earlier [TrueType] sections can use their faces.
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
        // A default CFontImp copied onto the list's end.
        {
            CFontImp temp;
            s_FontList.insert(s_FontList.end(), temp);
        }
        CFontImp* const imp = &s_FontList.back();
        imp->SetName(nickname.Data);
        // A test of the node pointer, which is never null.
        if (imp == nullptr)
            continue;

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
    // First list entry whose GetName() matches, DACOM stricmp.
    for (std::list<CFontImp>::iterator it = s_FontList.begin(); it != s_FontList.end(); ++it)
    {
        if (_stricmp(it->GetName(), nickname) == 0)
        {
            return &*it;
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
