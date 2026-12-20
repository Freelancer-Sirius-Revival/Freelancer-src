// CTextRenderContext, CDeviceTRC (fonts, images and GDI output) and the rich text font tables.
//
// The context that RenderDisplayList::Execute draws or measures through; CDeviceTRC is the GDI
// implementation, with its WinFont cache. The display list is in RenderDisplayList.cpp.
//
// Retail: Common.dll, Common\RichDisplayList.cpp.

#include "TextInternal.h"
#include "Common/CmnMisc.h"
#include "Common/FontQuality.h"
#include "Common/DecompExtended.h"
#include "DACOM/DACOM.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <map>
#include <new>
#include <string>
#include <deque>
#include <list>
#include <vector>
#include <windows.h>

// ============================================================================
// CTextRenderContext -- base class, virtual device interface.
// ============================================================================

// Retail: 0x06327380
CTextRenderContext::CTextRenderContext()
    : m_CurrentAttrs()
    , Field_0x20(0)
    , m_DefaultAttrs()
    , Field_0x28(0)
{
    m_DefaultAttrs.Packed = DEFAULT_TEXT_ATTRIBS_PACKED;
    m_CurrentAttrs.Packed = DEFAULT_TEXT_ATTRIBS_PACKED;
    m_PosH = 0;
    m_PosV = 0;
    m_OriginH = 0;
    m_OriginV = 0;
}

// Retail: 0x06324e90
CTextRenderContext::CTextRenderContext(const CTextRenderContext& other)
    : m_StateStack(other.m_StateStack)
    , m_AttrStack(other.m_AttrStack)
    , m_CurrentAttrs(other.m_CurrentAttrs)
    , Field_0x20(0)
    , m_DefaultAttrs(other.m_DefaultAttrs)
    , Field_0x28(0)
{
    // Field_0x20 and Field_0x28 are not copied (zeroed here).
    m_PosV = other.m_PosV;
    m_PosH = other.m_PosH;
    m_OriginV = other.m_OriginV;
    m_OriginH = other.m_OriginH;
}

// Retail: 0x06324f60
CTextRenderContext& CTextRenderContext::operator=(const CTextRenderContext& other)
{
    // VC6 list::operator= on each list, same result as std::list's. Field_0x20 / Field_0x28
    // are left alone. No self-assignment test beyond the lists'.
    m_StateStack = other.m_StateStack;
    m_AttrStack = other.m_AttrStack;
    m_CurrentAttrs = other.m_CurrentAttrs;
    m_DefaultAttrs = other.m_DefaultAttrs;
    m_PosV = other.m_PosV;
    m_PosH = other.m_PosH;
    m_OriginV = other.m_OriginV;
    m_OriginH = other.m_OriginH;
    return *this;
}

// Retail: 0x06327c90
CTextRenderContext::~CTextRenderContext()
{
    // The two list destructors, m_AttrStack first.
}

// Retail: 0x06327470
const TextRenderAttributes& CTextRenderContext::GetCurrentAttributes()
{
    return m_CurrentAttrs;
}

// The most recently pushed attributes, else m_DefaultAttrs.
// Retail: 0x06327480
const TextRenderAttributes& CTextRenderContext::GetDefaultAttributes()
{
    if (m_AttrStack.size() == 0)
    {
        return m_DefaultAttrs;
    }
    return m_AttrStack.front();
}

// Retail: 0x063274a0
void CTextRenderContext::SetCurrentAttributes(const TextRenderAttributes& attrs)
{
    m_CurrentAttrs = attrs;
}

// Retail: 0x063274b0
void CTextRenderContext::SetDefaultAttributes(const TextRenderAttributes& attrs)
{
    m_DefaultAttrs = attrs;
}

// Despite the name it pushes the current attributes; GetDefaultAttributes returns them.
// Retail: 0x063274c0
void CTextRenderContext::PushDefaultAttributes()
{
    m_AttrStack.push_front(m_CurrentAttrs);
}

// Decomp-only: an empty stack is left alone. The original freed the head node itself.
// Retail: 0x06327510
void CTextRenderContext::PopDefaultAttributes()
{
    if (m_AttrStack.empty())
    {
        return;
    }
    m_AttrStack.pop_front();
}

// Retail: 0x06327540
void CTextRenderContext::ClearDefaultAttributes()
{
    m_AttrStack.clear();
}

// Retail: 0x06324e50
void CTextRenderContext::SetPos(int h, int v)
{
    m_PosH = h;
    m_PosV = v;
}

// Retail: 0x06324e70
void CTextRenderContext::SetOrigin(int h, int v)
{
    m_OriginH = h;
    m_OriginV = v;
}

// Retail: 0x063275a0
int CTextRenderContext::GetPosH()
{
    return m_PosH;
}

// Retail: 0x06327580
int CTextRenderContext::GetPosV()
{
    return m_PosV;
}

// Retail: 0x063275e0
int CTextRenderContext::GetOriginH()
{
    return m_OriginH;
}

// Retail: 0x063275c0
int CTextRenderContext::GetOriginV()
{
    return m_OriginV;
}

// Retail: 0x063275b0
void CTextRenderContext::SetPosH(int h)
{
    m_PosH = h;
}

// Retail: 0x06327590
void CTextRenderContext::SetPosV(int v)
{
    m_PosV = v;
}

// Retail: 0x063275f0
void CTextRenderContext::SetOriginH(int h)
{
    m_OriginH = h;
}

// Retail: 0x063275d0
void CTextRenderContext::SetOriginV(int v)
{
    m_OriginV = v;
}

// Saves the pen, attributes and clip rectangle. The origin and default stack stay separate.
// Retail: 0x06327690
void CTextRenderContext::PushState()
{
    State saved;
    saved.Attributes = m_CurrentAttrs.Packed;
    saved.Field_0x04 = 0; // nothing reads it
    saved.PosV = m_PosV;
    saved.PosH = m_PosH;
    GetClipRect(saved.ClipRect);
    m_StateStack.push_front(saved);
}

// Decomp-only: an empty stack is left alone. The original restored from the head node's
// uninitialised payload and freed the head.
// Retail: 0x06327700
void CTextRenderContext::PopState()
{
    if (m_StateStack.empty())
    {
        return;
    }
    const State& top = m_StateStack.front();
    m_CurrentAttrs.Packed = top.Attributes;
    m_PosV = top.PosV;
    m_PosH = top.PosH;
    SetClipRect(top.ClipRect);
    m_StateStack.pop_front();
}

// Clears stacked defaults and resets the current attributes without moving the pen.
// Retail: 0x06327600
void CTextRenderContext::ResetToDefault()
{
    // The "size %d" OutputDebugStringA is a leak diagnostic. The non-empty branch after the
    // clear is dead. m_PosH / m_PosV are not touched.
    if (m_AttrStack.size() != 0)
    {
        char buffer[0x2000];
        _snprintf(buffer, sizeof(buffer), "size %d\n", (int)m_AttrStack.size());
        OutputDebugStringA(buffer);
    }
    m_AttrStack.clear();
    if (m_AttrStack.size() == 0)
    {
        m_CurrentAttrs = m_DefaultAttrs;
    }
    else
    {
        m_CurrentAttrs = m_AttrStack.front();
    }
}

// Retail: 0x06327410
void CTextRenderContext::GetState(State& outState)
{
    outState.Attributes = m_CurrentAttrs.Packed;
    outState.PosH = m_PosH;
    outState.PosV = m_PosV;
    GetClipRect(outState.ClipRect);
}

// Retail: 0x06327440
void CTextRenderContext::SetState(const State& state)
{
    m_CurrentAttrs.Packed = state.Attributes;
    m_PosV = state.PosV;
    m_PosH = state.PosH;
    SetClipRect(state.ClipRect);
}

// CTextRenderContext's eleven device virtuals are pure.

// ============================================================================
// CDeviceTRC -- GDI-based text rendering context.
// ============================================================================

int CDeviceTRC::s_DropShadowX = 2;
int CDeviceTRC::s_DropShadowY = 2;

// Retail: 0x06327b40
CDeviceTRC::CDeviceTRC()
{
    m_MHdc = nullptr;
    m_ClipRect.left = 0;
    m_ClipRect.top = 0;
    m_ClipRect.right = 0;
    m_ClipRect.bottom = 0;
}

// Retail: 0x06327bf0
CDeviceTRC::CDeviceTRC(HDC dc)
{
    // m_ClipRect is zeroed.
    m_MHdc = dc;
    m_ClipRect.left = 0;
    m_ClipRect.top = 0;
    m_ClipRect.right = 0;
    m_ClipRect.bottom = 0;
}

// Retail: 0x063250f0
CDeviceTRC::CDeviceTRC(const CDeviceTRC& other)
    : CTextRenderContext(other)
{
    m_MHdc = other.m_MHdc;
    m_ClipRect = other.m_ClipRect;
}

CDeviceTRC::~CDeviceTRC()
{
}

// Retail: 0x06325200
CDeviceTRC& CDeviceTRC::operator=(const CDeviceTRC& other)
{
    CTextRenderContext::operator=(other);
    m_MHdc = other.m_MHdc;
    m_ClipRect = other.m_ClipRect;
    return *this;
}

// Constants local to this file.
namespace
{
    // The font table s_Font: 32 styles x 8 bold/italic/underline combinations of WinFont
    // entries. A font index is (Style << 3) | Combination, one byte of
    // TextRenderAttributes::Packed.
    const int MAX_FONT_INDICES = 32;
    const int SUB_ENTRIES_PER_FONT = 8;

    // ApplyDefaultStandardFonts repeats this many face and size patterns, starting at
    // FIRST_DEFAULT_FONT_PATTERN.
    const int DEFAULT_FONT_PATTERNS = 4;
    const int FIRST_DEFAULT_FONT_PATTERN = 2;

    // The screen heights at which fonts and images keep their size.
    const double FONT_REFERENCE_HEIGHT = 768.0;
    const double IMAGE_REFERENCE_HEIGHT = 600.0;

    // The major version of Windows NT 4.0.
    const DWORD NT4_MAJOR_VERSION = 4;

    // The colour of the drop shadow ExecuteText draws under the text.
    const COLORREF DROP_SHADOW_COLOR = 0x0A0A0A;

    // GetClipRgn's results without a region: no clipping region, and an error.
    const int CLIP_RGN_NONE = 0;
    const int CLIP_RGN_ERROR = -1;
} // namespace
CDeviceTRC::WinFont CDeviceTRC::s_Font[MAX_FONT_INDICES * SUB_ENTRIES_PER_FONT];

// The 32 standard styles. The FontDesc base is what SetStandardFont copies field by field
// (name, size, bold, italic, underline; its Field_0x0b byte is never written or read); Name
// points at the block's own NameBuffer.
struct StandardFontStyle : CTextRenderContext::FontDesc
{
    char NameBuffer[0x80];
};
// Types and helpers local to this file.
namespace
{
    StandardFontStyle s_StandardFonts[MAX_FONT_INDICES];

    // The face of the styles of patterns 0 and 1 before fonts.ini ([Fonts] default_face).
    char s_DefaultFontFace[0x20] = "Vibrocentric";

    // Gives all 32 styles the built-in plain defaults in a repeating cycle of the
    // DEFAULT_FONT_PATTERNS patterns.
    void ApplyDefaultStandardFonts()
    {
        const char* const names[DEFAULT_FONT_PATTERNS] = {
            s_DefaultFontFace, s_DefaultFontFace, "Arial Unicode MS", "Arial Unicode MS"
        };
        static const unsigned long sizes[DEFAULT_FONT_PATTERNS] = { 16, 18, 22, 26 };
        for (int i = 0; i < MAX_FONT_INDICES; ++i)
        {
            const int pattern = (i + FIRST_DEFAULT_FONT_PATTERN) % DEFAULT_FONT_PATTERNS;
            StandardFontStyle& style = s_StandardFonts[i];
            style.Name = style.NameBuffer;
            SafeStrcpy(style.NameBuffer, sizeof(style.NameBuffer), names[pattern]);
            style.Size = sizes[pattern];
            style.Bold = 0;
            style.Italic = 0;
            style.Underline = 0;
        }
    }

    // The static initializer of the defaults.
    struct DefaultStandardFontsInit
    {
        // Retail: 0x06325f20
        DefaultStandardFontsInit()
        {
            ApplyDefaultStandardFonts();
        }
    } s_DefaultStandardFontsInit;

    // The file is read after the static initializer and before fonts.ini, so the changed
    // callback applies the defaults again.
    const DecompExtended::Key FONT_KEYS[] = {
        DecompExtended::Text("Fonts", "default_face", s_DefaultFontFace, "Vibrocentric",
                           DecompExtended::SIDE_CLIENT,
                           "Font face of the text styles that fonts.ini does not set, in the "
                           "two of every four styles that do not use Arial Unicode MS."),
    };

    DecompExtended::Registration s_FontKeysRegistration(FONT_KEYS, ApplyDefaultStandardFonts);
} // namespace

// Eight rows of {bold, italic, underline} flags, indexed bold | italic<<1 | underline<<2.
struct RichFontCombination
{
    unsigned char Bold;
    unsigned char Italic;
    unsigned char Underline;
};
// Helpers local to this file.
namespace
{
    const RichFontCombination FONT_COMBINATIONS[SUB_ENTRIES_PER_FONT] = {
        {0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0}, {0, 0, 1}, {1, 0, 1}, {0, 1, 1}, {1, 1, 1},
    };

    // The font scale (screen height / 768) InitializeRichText sets.
    float s_RichTextFontScale = 1.0f;
} // namespace
namespace CmnText
{
    float g_RichTextImageScale = 1.0f; // declared in TextInternal.h (CImageNode reads it)
}
// Variables local to this file.
namespace
{
    bool s_RichTextInitialised = false;
    bool s_RichTextOsAboveNt4 = false;
} // namespace

// s_Font's element constructor. UnscaledSize and the TEXTMETRICA are not touched.
// Retail: 0x063277b0
CDeviceTRC::WinFont::WinFont()
{
    memset(&LogFont, 0, sizeof(LogFont));
    FontHandle = nullptr;
}

// s_Font's element destructor.
// Retail: 0x063277d0
CDeviceTRC::WinFont::~WinFont()
{
    if (FontHandle != nullptr)
    {
        DeleteObject(FontHandle);
        FontHandle = nullptr;
    }
}

// FontDesc to LOGFONTA. lfHeight is the unscaled size (UnscaledSize); the caller rescales it.
// Retail: 0x063277f0
void CDeviceTRC::WinFont::BuildRichTextLogFont(CTextRenderContext::FontDesc const& desc)
{
    UnscaledSize = (int)desc.Size;
    memset(&LogFont, 0, sizeof(LogFont));
    LogFont.lfHeight = UnscaledSize;
    LogFont.lfWidth = 0;
    LogFont.lfEscapement = 0;
    LogFont.lfOrientation = 0;
    LogFont.lfCharSet = DEFAULT_CHARSET;
    LogFont.lfOutPrecision = OUT_TT_PRECIS;
    LogFont.lfClipPrecision = CLIP_DEFAULT_PRECIS;
    LogFont.lfQuality = (BYTE)FontQuality::g_Quality;
    LogFont.lfPitchAndFamily = 0;
    LogFont.lfWeight = desc.Bold != 0 ? FW_BOLD : FW_NORMAL;
    strncpy(LogFont.lfFaceName, desc.Name, LF_FACESIZE - 1);
    LogFont.lfFaceName[LF_FACESIZE - 1] = '\0';
    LogFont.lfItalic = desc.Italic != 0 ? 1 : 0;
    LogFont.lfStrikeOut = 0;
    LogFont.lfUnderline = desc.Underline != 0 ? 1 : 0;
}

// Helpers local to this file.
namespace
{
    // The delete sweep over all 256 entries that InitializeRichText and ShutdownRichText inline.
    void ReleaseAllRichTextFonts(CDeviceTRC::WinFont* fonts)
    {
        for (int index = 0; index < MAX_FONT_INDICES * SUB_ENTRIES_PER_FONT; ++index)
        {
            CDeviceTRC::WinFont& entry = fonts[index];
            if (entry.FontHandle != nullptr)
            {
                DeleteObject(entry.FontHandle);
                entry.FontHandle = nullptr;
            }
        }
    }

    // One style's eight bold/italic/underline fonts, for CDeviceTRC::StaticSetFont and
    // ReinitializeRichTextFonts. Only each combination row's flag bytes are used (name and size
    // come from base).
    void RebuildRichTextStyleFonts(CDeviceTRC::WinFont* styleFonts,
                                   CTextRenderContext::FontDesc const& base, float scale)
    {
        for (int sub = 0; sub < SUB_ENTRIES_PER_FONT; ++sub)
        {
            CTextRenderContext::FontDesc desc = {};
            desc.Name = base.Name;
            desc.Size = base.Size;
            desc.Bold = FONT_COMBINATIONS[sub].Bold;
            desc.Italic = FONT_COMBINATIONS[sub].Italic;
            desc.Underline = FONT_COMBINATIONS[sub].Underline;

            CDeviceTRC::WinFont& entry = styleFonts[sub];
            entry.BuildRichTextLogFont(desc);

            if (entry.FontHandle != nullptr)
            {
                DeleteObject(entry.FontHandle);
                entry.FontHandle = nullptr;
            }

            entry.LogFont.lfHeight = (LONG)((double)entry.UnscaledSize * (double)scale);

            entry.FontHandle = CreateFontIndirectA(&entry.LogFont);
            if (entry.FontHandle != nullptr)
            {
                HDC tempDC = CreateCompatibleDC(nullptr);
                HGDIOBJ oldObj = SelectObject(tempDC, entry.FontHandle);
                GetTextMetricsA(tempDC, &entry.Metrics);
                SelectObject(tempDC, oldObj);
                DeleteDC(tempDC);
            }
            if (entry.FontHandle == nullptr)
            {
                g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s",
                      __FILE__, __LINE__,
                      "Failed to create font.\n");
            }
        }
    }
} // namespace

// Retail: 0x06326570
void __cdecl SetStandardFont(int styleIndex, CTextRenderContext::FontDesc const& desc)
{
    // No bounds check: an index outside 0..31 writes past the table.
    StandardFontStyle& style = s_StandardFonts[styleIndex];
    SafeStrcpy(style.NameBuffer, sizeof(style.NameBuffer), desc.Name);
    style.Name = style.NameBuffer;
    style.Bold = desc.Bold;
    style.Italic = desc.Italic;
    style.Underline = desc.Underline;
    style.Size = desc.Size;
}

// Drops previously loaded fonts and sets the scales for text, images and shadows.
// Retail: 0x06326340
bool __cdecl InitializeRichText(int screenHeight)
{
    if (s_RichTextInitialised)
    {
        ReleaseAllRichTextFonts(CDeviceTRC::s_Font);
        s_RichTextInitialised = false;
    }

    // The exe passes its surface height.
    s_RichTextFontScale = (float)((double)screenHeight / FONT_REFERENCE_HEIGHT);
    g_RichTextImageScale = (float)((double)screenHeight / IMAGE_REFERENCE_HEIGHT);

    // Doubled from the stored (float-rounded) scale.
    CDeviceTRC::s_DropShadowX = (int)((double)s_RichTextFontScale + (double)s_RichTextFontScale);
    CDeviceTRC::s_DropShadowY = CDeviceTRC::s_DropShadowX;

    // Fonts are not created here (see ReinitializeRichTextFonts). GetVersionExA is
    // version-shimmed on modern Windows; every answer above NT4 gives the same result.
    OSVERSIONINFOA version;
    memset(&version, 0, sizeof(version));
    version.dwOSVersionInfoSize = sizeof(version);
#pragma warning(push)
#pragma warning(disable : 4996)
    if (GetVersionExA(&version) != 0)
    {
        s_RichTextOsAboveNt4 = version.dwMajorVersion > NT4_MAJOR_VERSION;
    }
    else
    {
        s_RichTextOsAboveNt4 = false;
    }
#pragma warning(pop)

    s_RichTextInitialised = true;
    return true;
}

// Rebuilds all eight combinations of each standard font at the current scale.
// Retail: 0x06326410
void __cdecl ReinitializeRichTextFonts()
{
    // Fonts are scaled by s_RichTextFontScale.
    for (int styleIndex = 0; styleIndex < MAX_FONT_INDICES; ++styleIndex)
    {
        CDeviceTRC::WinFont* const styleFonts = &CDeviceTRC::s_Font[styleIndex * SUB_ENTRIES_PER_FONT];
        for (int sub = 0; sub < SUB_ENTRIES_PER_FONT; ++sub)
        {
            if (styleFonts[sub].FontHandle != nullptr)
            {
                DeleteObject(styleFonts[sub].FontHandle);
                styleFonts[sub].FontHandle = nullptr;
            }
        }

        StandardFontStyle const& style = s_StandardFonts[styleIndex];
        CTextRenderContext::FontDesc base = {};
        base.Name = style.Name;
        base.Size = style.Size;
        RebuildRichTextStyleFonts(styleFonts, base, s_RichTextFontScale);
    }
}

// Retail: 0x063265c0
void __cdecl ShutdownRichText()
{
    // The OS-version flag stays.
    ReleaseAllRichTextFonts(CDeviceTRC::s_Font);
    s_RichTextInitialised = false;
}

// Rebuilds one cached font family without changing its standard description.
// Retail: 0x06327d50
void __cdecl CDeviceTRC::StaticSetFont(int index, const FontDesc& desc, float scale)
{
    // No bounds check; the standard-style table is not touched.
    RebuildRichTextStyleFonts(&s_Font[index * SUB_ENTRIES_PER_FONT], desc, scale);
}

// Variables local to this file.
namespace
{
    std::string s_ImageRoot;
} // namespace

// A null or empty path (an empty "data path" in freelancer.ini) leaves the root empty, so
// image names stay relative to the working directory.
// Retail: 0x06327e60
void __cdecl CDeviceTRC::SetImageRoot(const char* path)
{
    if (path == nullptr || path[0] == '\0')
    {
        s_ImageRoot.clear();
        return;
    }
    s_ImageRoot = path;
    if (s_ImageRoot[s_ImageRoot.size() - 1] != '\\')
    {
        s_ImageRoot += '\\';
    }
}

// Retail: 0x06327fb0
void __cdecl CDeviceTRC::SetDropShadowOffset(int x, int y)
{
    s_DropShadowX = x;
    s_DropShadowY = y;
}

// Retail: 0x06327fd0
void __cdecl CDeviceTRC::ReleaseFont(int index)
{
    // No bounds check.
    for (int sub = 0; sub < SUB_ENTRIES_PER_FONT; sub++)
    {
        WinFont* entry = &s_Font[index * SUB_ENTRIES_PER_FONT + sub];
        if (entry->FontHandle != nullptr)
        {
            DeleteObject(entry->FontHandle);
            entry->FontHandle = nullptr;
        }
    }
}

// Retail: 0x06328010
int CDeviceTRC::GetCellWidth() const
{
    // The attribute byte is the flat (Style << 3) | Sub index into s_Font; no bounds check.
    // The width is tmMaxCharWidth, not tmAveCharWidth.
    unsigned char const combined = (unsigned char)(m_CurrentAttrs.Packed & TEXT_ATTR_FONT_BYTE);
    return s_Font[combined].Metrics.tmMaxCharWidth;
}

// Retail: 0x06328020
int CDeviceTRC::GetCellHeight() const
{
    // As GetCellWidth.
    unsigned char const combined = (unsigned char)(m_CurrentAttrs.Packed & TEXT_ATTR_FONT_BYTE);
    return s_Font[combined].Metrics.tmHeight;
}

// A null text writes only Ascent/Descent -- Width/Height are left as they
// were. No test of the DC.
// Retail: 0x06328030
void CDeviceTRC::GetTextVisualSize(const wchar_t* text, VisualSize& size, int len) const
{
    if (text == nullptr)
    {
        size.Ascent = 0;
        size.Descent = 0;
        return;
    }
    if (len == TEXT_TO_TERMINATOR)
    {
        len = (int)wcslen(text);
    }

    HDC const dc = m_MHdc;
    const WinFont& entry = s_Font[(unsigned char)(m_CurrentAttrs.Packed & TEXT_ATTR_FONT_BYTE)];
    HGDIOBJ const oldFont = SelectObject(dc, entry.FontHandle);
    SIZE textSize;
    if (GetTextExtentPoint32W(m_MHdc, text, len, &textSize))
    {
        size.Height = textSize.cy;
        size.Width = textSize.cx;
    }
    else
    {
        size.Width = 0;
        size.Height = 0;
    }
    size.Ascent = entry.Metrics.tmAscent;
    size.Descent = entry.Metrics.tmDescent;
    SelectObject(dc, oldFont);
}

// Retail: 0x063280f0
void CDeviceTRC::GetFontMetrics(int& ascent, int& descent) const
{
    // The cached metrics of the current font, as GetCellWidth; m_MHdc is never touched.
    unsigned char const combined = (unsigned char)(m_CurrentAttrs.Packed & TEXT_ATTR_FONT_BYTE);
    ascent = s_Font[combined].Metrics.tmAscent;
    descent = s_Font[combined].Metrics.tmDescent;
}

// Only fitCount is written. On NT4 and earlier a run exactly as wide as the limit fails.
// Retail: 0x06328120
void CDeviceTRC::GetTextFit(const wchar_t* text, int maxWidth, int& fitCount,
                              int*, VisualSize&, int len) const
{
    // The widths and size parameters are never touched. No test of the DC.
    if (text == nullptr || len == 0)
    {
        fitCount = 0;
        return;
    }

    // The font is selected before the wcslen.
    HDC const dc = m_MHdc;
    HGDIOBJ const oldFont = SelectObject(dc, s_Font[(unsigned char)(m_CurrentAttrs.Packed & TEXT_ATTR_FONT_BYTE)].FontHandle);
    if (len == TEXT_TO_TERMINATOR)
    {
        len = (int)wcslen(text);
    }

    if (s_RichTextOsAboveNt4)
    {
        SIZE extent;
        if (GetTextExtentExPointW(m_MHdc, text, len, maxWidth, &fitCount, nullptr, &extent) == 0)
        {
            fitCount = 0;
        }
    }
    else
    {
        // NT4 and earlier: per-character GetCharWidthW. A character that would reach maxWidth
        // exactly does not fit (>=).
        fitCount = 0;
        int totalWidth = 0;
        int remaining = len;
        const wchar_t* cur = text;
        while (remaining != 0)
        {
            int charWidth = 0;
            GetCharWidthW(m_MHdc, *cur, *cur, &charWidth);
            const int newTotal = totalWidth + charWidth;
            if (newTotal >= maxWidth)
            {
                break;
            }
            ++fitCount;
            ++cur;
            --remaining;
            totalWidth = newTotal;
        }
    }

    SelectObject(dc, oldFont);
}

// No test of the DC. The text (with its DROP_SHADOW_COLOR drop shadow) is drawn only when draw
// is set; m_PosH advances by the measured width either way.

// Retail: 0x06328240
void CDeviceTRC::ExecuteText(const wchar_t* text, bool draw, int len)
{
    if (text == nullptr)
    {
        return;
    }

    HDC const dc = m_MHdc;
    HGDIOBJ const oldFont = SelectObject(dc, s_Font[(unsigned char)(m_CurrentAttrs.Packed & TEXT_ATTR_FONT_BYTE)].FontHandle);
    if (len == TEXT_TO_TERMINATOR)
    {
        len = (int)wcslen(text);
    }
    if (draw)
    {
        SetTextAlign(m_MHdc, TA_LEFT | TA_TOP | TA_NOUPDATECP);
        SetBkColor(m_MHdc, 0);
        SetBkMode(m_MHdc, TRANSPARENT);
        SetTextColor(m_MHdc, DROP_SHADOW_COLOR);
        ExtTextOutW(m_MHdc, m_PosH + m_OriginH + s_DropShadowX, m_PosV + m_OriginV + s_DropShadowY,
                    ETO_CLIPPED, nullptr, text, len, nullptr);
        SetTextColor(m_MHdc, (m_CurrentAttrs.Packed >> TEXT_ATTR_COLOR_SHIFT) & TEXT_COLOR_RGB_MASK);
        ExtTextOutW(m_MHdc, m_PosH + m_OriginH, m_PosV + m_OriginV, ETO_CLIPPED, nullptr, text, len, nullptr);
    }

    // Decomp-only: SIZE starts zeroed, so a failed measure advances by 0.
    SIZE textSize = {};
    GetTextExtentPoint32W(m_MHdc, text, len, &textSize);
    m_PosH += textSize.cx;

    SelectObject(dc, oldFont);
}

// CDeviceTRC::CBMPImage: the GDI bitmap behind every image CDeviceTRC::CreateImage hands out.
class CDeviceTRC::CBMPImage : public CTextRenderContext::CTextImage  // retail: BMPImage
{
private:
    // Width / Height live in the CTextImage base (CImageNode reads them there).
    HDC m_SourceDC;
    HBITMAP m_Bitmap;
    HGDIOBJ m_OldBitmap;

public:
    HDC GetHdcSrc() const { return m_SourceDC; }

    // Called only from CreateImage.
    // Retail: 0x06327880
    explicit CBMPImage(const char* filename)
    {
        if (filename == nullptr)
        {
            Height = 0.0f;
            Width = 0.0f;
            m_SourceDC = nullptr;
            m_Bitmap = nullptr;
            m_OldBitmap = nullptr;
            return;
        }

        // A UNC or drive-qualified name is used as given; anything else is appended to the
        // image root verbatim (SetImageRoot keeps its trailing '\\').
        std::string path;
        const char* loadPath = filename;
        const bool unc = filename[0] == '\\' && filename[1] == '\\';
        if (!unc && filename[1] != ':')
        {
            path.assign(s_ImageRoot, 0, std::string::npos);
            path.append(filename);
            loadPath = path.c_str();
        }

        Height = 0.0f;
        Width = 0.0f;
        m_SourceDC = nullptr;
        m_OldBitmap = nullptr;
        m_Bitmap = (HBITMAP)LoadImageA(nullptr, loadPath, IMAGE_BITMAP, 0, 0,
                                      LR_LOADFROMFILE | LR_CREATEDIBSECTION);
        if (m_Bitmap == nullptr)
        {
            char buffer[0x2000];
            _snprintf(buffer, sizeof(buffer), "Failed to load image from \"%s\"\n", loadPath);
            g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s",
                  __FILE__, __LINE__, buffer);
            return;
        }

        // GetObjectA's result is not checked: the DIBSECTION is zeroed first, so a failure
        // leaves Width / Height at 0.
        HDC screenDC = GetDC(nullptr);
        m_SourceDC = CreateCompatibleDC(screenDC);
        if (m_SourceDC != nullptr)
        {
            DIBSECTION dib;
            memset(&dib, 0, sizeof(dib));
            GetObjectA(m_Bitmap, sizeof(dib), &dib);
            Width = (float)dib.dsBm.bmWidth;
            Height = (float)dib.dsBm.bmHeight;
            m_OldBitmap = SelectObject(m_SourceDC, m_Bitmap);
        }
        ReleaseDC(nullptr, screenDC);
    }

    // Retail: 0x06327af0
    virtual ~CBMPImage() override
    {
        if (m_SourceDC != nullptr)
        {
            SelectObject(m_SourceDC, m_OldBitmap);
            DeleteDC(m_SourceDC);
            m_SourceDC = nullptr;
            m_OldBitmap = nullptr;
        }
        if (m_Bitmap != nullptr)
        {
            DeleteObject(m_Bitmap);
            m_Bitmap = nullptr;
        }
    }
};

// Advances by the scaled image width even when drawing is disabled.
// Retail: 0x06328370
void CDeviceTRC::ExecuteImage(const CTextImage* img, bool draw)
{
    // Both axes are scaled by the one image scale (g_RichTextImageScale). Every image this
    // context draws came from its own CreateImage.
    const CBMPImage* const devImg = static_cast<const CBMPImage*>(img);
    if (draw)
    {
        StretchBlt(m_MHdc, m_OriginH + m_PosH, m_OriginV + m_PosV,
                   (int)((double)g_RichTextImageScale * devImg->Width),
                   (int)((double)g_RichTextImageScale * devImg->Height),
                   devImg->GetHdcSrc(), 0, 0,
                   (int)devImg->Width, (int)devImg->Height, SRCCOPY);
    }
    // The sum is formed before truncation.
    m_PosH = (int)((double)g_RichTextImageScale * devImg->Width + m_PosH);
}

// Offsets the rectangle by the origin for GDI. A zero width or height clears clipping.
// Retail: 0x063283f0
void CDeviceTRC::SetClipRect(const RECT& newClip)
{
    // The rectangle is cached, DC or not.
    if (m_MHdc != nullptr)
    {
        if (newClip.bottom == newClip.top || newClip.left == newClip.right)
        {
            SelectClipRgn(m_MHdc, nullptr);
        }
        else
        {
            RECT offsetRc = newClip;
            OffsetRect(&offsetRc, m_OriginH, m_OriginV);
            HRGN const hrgn = CreateRectRgnIndirect(&offsetRc);
            if (hrgn != nullptr)
            {
                if (SelectClipRgn(m_MHdc, hrgn) == 0)
                {
                    g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s",
                          __FILE__, __LINE__,
                          "Failed to select clipping region into DC\n");
                }
                DeleteObject(hrgn);
            }
        }
    }
    m_ClipRect = newClip;
}

// Returns the clip bounds relative to the origin and uses the cache if the query fails.
// Retail: 0x063284d0
void CDeviceTRC::GetClipRect(RECT& outRect)
{
    // An error leaves the cache as it was.
    if (m_MHdc != nullptr)
    {
        // Any region: GetClipRgn replaces its shape.
        HRGN const hrgn = CreateRectRgn(0, 0, 10, 10);
        const int result = GetClipRgn(m_MHdc, hrgn);
        if (result == CLIP_RGN_NONE)
        {
            m_ClipRect.left = 0;
            m_ClipRect.top = 0;
            m_ClipRect.right = 0;
            m_ClipRect.bottom = 0;
        }
        else if (result != CLIP_RGN_ERROR)

        {
            RECT rgnBox;
            GetRgnBox(hrgn, &rgnBox);
            OffsetRect(&rgnBox, -m_OriginH, -m_OriginV);
            m_ClipRect = rgnBox;
        }
        DeleteObject(hrgn);
    }
    outRect = m_ClipRect;
}

// The caller owns the image even if the bitmap failed to load.
// Retail: 0x06328590
CTextRenderContext::CTextImage* CDeviceTRC::CreateImage(const char* const filename)
{
    return new (std::nothrow) CBMPImage(filename);
}

// Retail: 0x063285f0
void CDeviceTRC::DestroyImage(CTextImage* img)
{
    delete img;
}

void CDeviceTRC::BindToDc(HDC dc)
{
    m_MHdc = dc;
}
