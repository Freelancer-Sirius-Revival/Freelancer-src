// The font string: measuring, laying out, caching and drawing one text string through the font
// atlas, plus the numeric-string variant and the layout generation counter.
//
// The classes are declared in FontString.h.
//
// Retail: freelancer.exe, Client\cmn\Font.cpp.

#include "FontString.h"
#include "Decomp/BitCast.h"
#include "Decomp/MsvcrtNumericFormat.h"

#include "FontAtlas.h"
#include "FontImp.h"
#include "Core/GameOptions.h"
#include "Core/RenderMgr.h"
#include "Common/Graphics/ScreenQuadState.h"
#include "Interface/Win3D.h"
#include "Decomp/TextOrEmpty.h"
#include "Space/Cameras/SpaceCamera.h"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <map>
#include <new>
#include <vector>
#include <windows.h>

// ---------------------------------------------------------------------------
// Globals
// ---------------------------------------------------------------------------

// Starts at 1 (every cached layout starts at 0, so the first use always rebuilds). Its only
// writer is FontDeviceReset, which bumps it and wraps 0 back to 1.
int g_FontLayoutGeneration = 1;

// Types and helpers local to this file.
namespace
{

// The 800-pixel reference width: a wider surface draws shadows and number glyphs at scale 2.
int const REFERENCE_SURFACE_WIDTH = 800;

// The offset that puts texel centres on pixel centres (Direct3D 9).
double const HALF_PIXEL_OFFSET = 0.5;

// SetScale treats a nearer view depth as 1.
float const MIN_VIEW_DEPTH = 0.001f;

// CNumberStringChild::Printf formats into this many bytes.
int const NUMBER_TEXT_CAPACITY = 0x20;

// Text and numbers share the same screen-quad colour conversion.
unsigned NumberPackColor(unsigned char alpha, unsigned source);

// The number faces by font, key compared unsigned. At exit only the tree nodes are freed -- a
// face still referenced then is not deleted.
std::map<unsigned, NumberFace*> s_NumberFaceMap;

enum BreakKind
{
    WRAP_BREAK_NONE = -1,
    WRAP_BREAK_SPACE,
    WRAP_BREAK_NEWLINE,
    WRAP_BREAK_END,
    WRAP_BREAK_OVERFLOW
};

// The next piece of a line: the characters up to and including a break, or those that still fit.
struct WrapChunk
{
    int Length;
    float Width;
    BreakKind Break;
};

// A NUL is uncounted; CR/LF and space/tab are counted and break; any other character is counted
// while the width so far + its advance (unrounded x87 sum) is not greater than the width left,
// else overflow.
WrapChunk MeasureWrapChunk(IFont* font, wchar_t const* text, float widthLeft)
{
    WrapChunk chunk = {0, 0.0f, WRAP_BREAK_NONE};
    while (chunk.Break == WRAP_BREAK_NONE)
    {
        wchar_t const ch = text[chunk.Length];
        float const adv = font->GetGlyphAdvance(ch);
        if (ch == L'\0')
        {
            chunk.Break = WRAP_BREAK_END;
            return chunk;
        }
        if (ch == L'\r' || ch == L'\n')
        {
            chunk.Break = WRAP_BREAK_NEWLINE;
        }
        else if (ch == L' ' || ch == L'\t')
        {
            chunk.Break = WRAP_BREAK_SPACE;
        }
        else if (!((double)chunk.Width + (double)adv <= (double)widthLeft))
        {
            chunk.Break = WRAP_BREAK_OVERFLOW;
            return chunk;
        }
        ++chunk.Length;
        chunk.Width = (float)((double)adv + (double)chunk.Width);
    }
    return chunk;
}

// Greedy word-wrap via IFont::GetGlyphAdvance. Line breaks are not part of the lines; lines past
// maxLines are left out.
// Retail: 0x00418180
std::vector<std::wstring> FontStringWordWrap(IFont* font, std::wstring const& text, float maxWidth,
                                             unsigned maxLines)
{
    std::vector<std::wstring> lines;
    wchar_t const* cursor = text.c_str();
    int remain = (int)text.length();
    while (remain > 0 && lines.size() < maxLines)
    {
        std::wstring line;
        bool lineDone = false;
        bool firstChunk = true;
        float widthLeft = maxWidth;
        do
        {
            WrapChunk chunk = MeasureWrapChunk(font, cursor, widthLeft);
            // A character wider than the whole line gets a line of its own.
            if (firstChunk && chunk.Length == 0 && chunk.Break == WRAP_BREAK_OVERFLOW)
                chunk.Length = 1;

            // An overflow chunk after the first is left for the next line.
            if (firstChunk || chunk.Break != WRAP_BREAK_OVERFLOW)
            {
                for (int index = 0; index < chunk.Length; ++index)
                {
                    wchar_t const ch = cursor[index];
                    if (ch != L'\r' && ch != L'\n')
                        line.push_back(ch);
                }
                cursor += chunk.Length;
                remain -= chunk.Length;
                widthLeft = (float)((double)widthLeft - (double)chunk.Width);
            }
            lineDone = chunk.Break != WRAP_BREAK_SPACE;
            firstChunk = false;
        } while (!lineDone);

        lines.push_back(line);
    }
    return lines;
}

} // namespace

// The glyph grid back to the free-page pool (textures kept).
void CFontStringChild::FreeGlyphList()
{
    if (m_GlyphHead != nullptr)
    {
        FontAtlasFreePages(m_GlyphHead);
    }
}

// ---------------------------------------------------------------------------
// The {Text, Capacity} wide-string head (HUDWideText)
// ---------------------------------------------------------------------------

// Retail: 0x004142a0
void HUDWideText::Reserve(unsigned need)
{
    // Allocation results are stored unchecked.
    if (need <= Capacity)
        return;
    if (Text != nullptr)
    {
        Text = static_cast<wchar_t*>(realloc(Text, need * sizeof(wchar_t)));
        Capacity = need;
        return;
    }
    Text = static_cast<wchar_t*>(malloc(need * sizeof(wchar_t)));
    Text[0] = 0;
    Capacity = need;
}

// Retail: 0x00414280
void HUDWideText::Clear()
{
    if (Text != nullptr && Text[0] != 0)
        Text[0] = 0;
}

// Retail: 0x00444e20
void HUDWideText::Free()
{
    if (Text != nullptr)
    {
        free(Text);
        Text = nullptr;
        Capacity = 0;
    }
}

// ---------------------------------------------------------------------------
// CFontStringChild
// ---------------------------------------------------------------------------

// Retail: 0x004147a0
CFontStringChild::CFontStringChild()
    : m_Font(nullptr)
    , m_RefCount(1)
    , m_GlyphHead(nullptr)
    , m_CachedW(0)
    , m_CachedH(0)
    , m_LayoutGen(0)
    , m_Color(FONT_SHADOW_COLOR)
    , m_Shadow(true)
{
}

// Retail: 0x00414c50
CFontStringChild::~CFontStringChild()
{
    FreeGlyphList();
}

// Retail: 0x00414860
int CFontStringChild::AddRef()
{
    ++m_RefCount;
    return m_RefCount;
}

// Retail: 0x00414870
int CFontStringChild::Release()
{
    int const next = --m_RefCount;
    if (next < 1)
    {
        delete this;
        return next;
    }
    return next;
}

// Retail: 0x004148b0
void CFontStringChild::BindFont(IFont* font)
{
    if (m_Font == font)
    {
        return;
    }
    FreeGlyphList();
    m_LayoutGen = 0;
    m_Font = font;
}

// Retail: 0x004148a0
IFont* CFontStringChild::GetFont() const
{
    return m_Font;
}

// Retail: 0x004313f0
wchar_t const* CFontStringChild::GetText() const
{
    return m_Text.c_str();
}

// Invalidate the glyph grid only if the text changes. A null string compares equal to L"".
// Retail: 0x00414920
void CFontStringChild::SetText(wchar_t const* text)
{
    wchar_t const* const newText = TextOrEmpty(text);
    if (m_Text == newText)
    {
        return;
    }

    FreeGlyphList();
    m_Text = newText;
    m_LayoutGen = 0;
}

// Measure once per layout generation and recycle the grid if either dimension changes.
// Retail: 0x00414a40
int* CFontStringChild::GetSize(int* outWH)
{
    // The generation is stamped before the font test, so a null font also just returns the
    // cached size.
    if (m_LayoutGen != g_FontLayoutGeneration)
    {
        m_LayoutGen = g_FontLayoutGeneration;
        if (m_Font != nullptr)
        {
            int measure[2];
            m_Font->MeasureString(measure, m_Text.c_str(), FONT_LENGTH_TO_NUL);
            if (measure[0] != m_CachedW || measure[1] != m_CachedH)
            {
                FreeGlyphList();
                m_CachedW = measure[0];
                m_CachedH = measure[1];
            }
        }
    }
    outWH[0] = m_CachedW;
    outWH[1] = m_CachedH;
    return outWH;
}

// Retail: 0x00414830
void CFontStringChild::SetColor(unsigned const* argb)
{
    m_Color = *argb;
    SetShadow(true);
}

// Retail: 0x00414850
void CFontStringChild::SetShadow(bool value)
{
    m_Shadow = value;
}

// Draw each atlas tile with a separately clipped shadow. A left trim scrolls the text
// inside the original box.
// Retail: 0x00412e50
void CFontStringChild::Paint(void* origin, float trimLeft, float trimRight)
{
    // The second and third arguments are the left and right trim of the string box
    // (UIListBoxBase.cpp passes its overflow as the third).
    FontStringDrawOrigin const* const org = static_cast<FontStringDrawOrigin const*>(origin);

    if (GetGameOption(GAME_OPT_TEXT) == 0)
        return;
    if (m_Text.empty())
        return;

    // The shadow offset -- 2 above an 800-wide surface (signed), else 1.
    float const scale =
        (float)((int)g_RenderSurfaceWidth > REFERENCE_SURFACE_WIDTH ? 2 : 1);
    float originX = (float)std::floor((double)org->x);
    float const originY = (float)std::floor((double)org->y);
    int size[2];
    GetSize(size);

    int clipLeft = 0;
    int clipRight = (int)g_RenderSurfaceWidth - 1;
    int const trimLeftInt = (int)std::floor((double)trimLeft);
    int const trimRightInt = (int)std::floor((double)trimRight);
    if (trimRightInt > 0 || trimLeftInt > 0)
    {
        // The width is read unsigned.
        double const shifted = (double)originX - (double)trimLeftInt;
        clipRight = (int)((double)(unsigned)size[0] +
                                     shifted - (double)trimRightInt);
        if (clipRight < 0)
            clipRight = 0;
        if (clipRight > (int)g_RenderSurfaceWidth - 1)
            clipRight = (int)g_RenderSurfaceWidth - 1;
        // With a positive left trim the window starts at the old x and the string moves left
        // by the trim.
        if (trimLeftInt > 0)
        {
            clipLeft = (int)originX;
            originX = (float)shifted;
            if (clipLeft < 0)
                clipLeft = 0;
        }
    }

    ScreenQuadSetMaterialKey(FontAtlasMaterialKey());
    FontAtlasPage* row = EnsurePages(true);
    if (row == nullptr)
        return;

    float const clipLeftF = (float)clipLeft;
    float const clipRightF = (float)clipRight;
    for (; row != nullptr; row = row->NextY)
    {
        for (FontAtlasPage* col = row; col != nullptr; col = col->NextX)
        {
            // The offsets are read unsigned.
            float const x0 = (float)(
                (double)(unsigned)col->SrcX + originX - HALF_PIXEL_OFFSET);
            float const y0 = (float)(
                (double)(unsigned)col->SrcY + originY - HALF_PIXEL_OFFSET);
            // Divided by the signed page size.
            float u0 = 0.0f;
            float v0 = 0.0f;
            float u1 = (float)((double)col->UsedW /
                                          (double)(int)col->PageW);
            float v1 = (float)((double)col->UsedH /
                                          (double)(int)col->PageH);
            // A batch frame for every page, before any clipping. Only the texture is set: the
            // records carry their own UVs, so the frame's rectangle is zero.
            TextureFrame const frame = {col->Texture, 0.0f, 0.0f, 0.0f, 0.0f};
            ScreenQuadBeginBatchFrame(&frame, SCREEN_QUAD_BLEND_SRCALPHA_INVSRCALPHA, false);
            // The shadow quad is offset from the unclipped corners.
            float clipX0 = x0;
            float clipY0 = y0;
            float x1 = (float)((double)col->UsedW + x0);
            float y1 = (float)((double)col->UsedH + y0);
            float shadowX0 = (float)((double)x0 + scale);
            float shadowY0 = (float)((double)y0 + scale);
            float shadowX1 = (float)((double)x1 + scale);
            float shadowY1 = (float)((double)y1 + scale);
            // A page clipped away on x goes on to the next one.
            if (ScreenQuadClip1D(&clipX0, &x1, &u0, &u1, clipLeftF, clipRightF,
                                 (float)((double)x1 - x0 + 1.0)) == SCREEN_QUAD_CLIP_REJECTED)
                continue;
            // A page clipped away on y ends the whole paint.
            if (ScreenQuadClip1D(&clipY0, &y1, &v0, &v1, 0.0f,
                                 (float)((int)g_RenderSurfaceHeight - 1),
                                 (float)((double)y1 - clipY0 + 1.0)) == SCREEN_QUAD_CLIP_REJECTED)
                return;

            // The shadow quad first, with its own UVs; colour = the tint's alpha over this
            // string's colour.
            if (m_Shadow)
            {
                float shadowU0 = 0.0f;
                float shadowV0 = 0.0f;
                float shadowU1 = (float)(
                    (double)col->UsedW /
                    (double)(int)col->PageW);
                float shadowV1 = (float)(
                    (double)col->UsedH /
                    (double)(int)col->PageH);
                if (ScreenQuadClip1D(&shadowX0, &shadowX1, &shadowU0, &shadowU1, clipLeftF,
                                     clipRightF,
                                     (float)((double)shadowX1 - shadowX0 + 1.0)) !=
                        SCREEN_QUAD_CLIP_REJECTED &&
                    ScreenQuadClip1D(&shadowY0, &shadowY1, &shadowV0, &shadowV1, 0.0f,
                                     (float)((int)g_RenderSurfaceHeight - 1),
                                     (float)((double)shadowY1 - shadowY0 + 1.0)) !=
                        SCREEN_QUAD_CLIP_REJECTED)
                {
                    unsigned const color = NumberPackColor(
                        (unsigned char)(FontAtlasDrawColor() >> 24), m_Color);
                    ScreenQuadRecord record;
                    record.x0 = shadowX0;
                    record.y0 = shadowY0;
                    record.x1 = shadowX1;
                    record.y1 = shadowY1;
                    record.z = 1.0f;
                    record.rhw = 1.0f;
                    record.u0 = shadowU0;
                    record.v0 = shadowV0;
                    record.u1 = shadowU1;
                    record.v1 = shadowV1;
                    record.ColorBits = color;
                    ScreenQuadAppendRecord(record);
                }
            }

            // The page quad in the tint.
            unsigned const tint = FontAtlasDrawColor();
            unsigned const color = NumberPackColor((unsigned char)(tint >> 24), tint);
            ScreenQuadRecord record;
            record.x0 = clipX0;
            record.y0 = clipY0;
            record.x1 = x1;
            record.y1 = y1;
            record.z = 1.0f;
            record.rhw = 1.0f;
            record.u0 = u0;
            record.v0 = v0;
            record.u1 = u1;
            record.v1 = v1;
            record.ColorBits = color;
            ScreenQuadAppendRecord(record);
        }
    }
}

// ---------------------------------------------------------------------------
// FontString
// ---------------------------------------------------------------------------

// Retail: 0x004144b0
FontString::FontString() = default;

// Retail: 0x00444e50
FontString::~FontString() = default;

// Retail: 0x004144f0
void FontString::ClearContents()
{
    m_Text.clear();
    m_Children.clear();
    m_LayoutGen = 0;
}

// Retail: 0x004ea670
void FontString::SetFont(IFont* font)
{
    if (FontIface == font)
        return;
    FontIface = font;
    for (FontStringChildSlot const& child : m_Children)
        child->BindFont(FontIface);
    m_LayoutGen = 0;
}

// Retail: 0x00415860
void FontString::SetText(wchar_t const* text)
{
    wchar_t const* const newText = TextOrEmpty(text);
    if (m_Text == newText)
    {
        return;
    }

    // The children of an old text go; a number child, which has no text, stays until the next
    // layout.
    if (!m_Text.empty())
    {
        m_Children.clear();
    }
    m_Text = newText;
    m_LayoutGen = 0;
}

// Project the world size to a pixel width. Only a change in rounded width invalidates layout.
// Retail: 0x004145d0
void FontString::SetScale(float worldSize, float viewDepth)
{
    // XScale and ZNear come from the Win3D scene camera.
    CSpaceCamera const* const cam = Win3DGetCamera();
    float depth = std::fabs(viewDepth);
    if (depth < MIN_VIEW_DEPTH)
    {
        depth = 1.0f;
    }
    double const term =
        ((double)cam->XScale / (double)cam->ZNear) *
        ((double)cam->ZNear / (double)depth) *
        (double)worldSize +
        0.5;
    int const key = (int)std::floor(term);
    if (key != m_ScaleKey)
    {
        m_ScaleKey = key;
        m_LayoutGen = 0;
    }
}

// The child at index of the requested kind, created when missing. Returns the element.
// Retail: 0x00414640
CFontStringElement* FontString::EnsureChild(unsigned index, FontChildKind kind)
{
    if (index < m_Children.size() && m_Children[index].GetKind() == kind)
    {
        return m_Children[index].GetChild();
    }

    CFontStringElement* child = nullptr;
    if (kind == FONT_CHILD_NUMBER)
        child = new CNumberStringChild();
    else
        child = new CFontStringChild();
    child->BindFont(FontIface);

    FontStringChildSlot slot(child, kind);
    if (index < m_Children.size())
        m_Children[index] = std::move(slot);
    else
        m_Children.push_back(std::move(slot));
    return child;
}

// Create one text child per wrapped line and return the line count.
size_t FontString::CreateWrappedChildren()
{
    // The line limit and the wrap width are both read unsigned.
    float const wrapWidth = (float)(double)(unsigned)m_ScaleKey;
    std::vector<std::wstring> lines =
        FontStringWordWrap(FontIface, m_Text, wrapWidth, (unsigned)m_MaxLines);
    for (unsigned index = 0; index < lines.size(); ++index)
    {
        // Trailing spaces cut, never below one character.
        std::wstring& line = lines[index];
        while (line.length() > 1 && line.back() == L' ')
            line.pop_back();
        EnsureChild(index, FONT_CHILD_TEXT)->SetText(line.c_str());
    }
    return lines.size();
}

// Set the extents to the widest child (unsigned compare) and the summed heights.
void FontString::MeasureChildren()
{
    m_ExtentW = 0;
    m_ExtentH = 0;
    for (FontStringChildSlot const& child : m_Children)
    {
        int size[2] = {0, 0};
        child->GetSize(size);
        if ((unsigned)m_ExtentW < (unsigned)size[0])
        {
            m_ExtentW = size[0];
        }
        m_ExtentH += size[1];
    }
}

// Build one child per line and measure the widest line and total height. Missing text
// or font leaves the previous children and extents intact.
// Retail: 0x004155c0
void FontString::Rebuild()
{
    m_LayoutGen = g_FontLayoutGeneration;

    if (m_Text.empty() || FontIface == nullptr)
    {
        return;
    }

    size_t lineCount = 0;

    if (m_MultiLine)
    {
        lineCount = CreateWrappedChildren();
    }
    else
    {
        // IFont::ProbeString: anything that fits gives one line with the whole text.
        if (FontIface->ProbeString(m_ScaleKey, m_Text.c_str(), FONT_LENGTH_TO_NUL) > 0)
        {
            lineCount = 1;
            EnsureChild(0, FONT_CHILD_TEXT)->SetText(m_Text.c_str());
        }
    }

    // The children of further lines go.
    m_Children.erase(m_Children.begin() + lineCount, m_Children.end());
    MeasureChildren();
}

// Retail: 0x00414570
int* FontString::GetExtent(int* outWH)
{
    if (m_LayoutGen != g_FontLayoutGeneration)
    {
        Rebuild();
    }
    outWH[0] = m_ExtentW;
    outWH[1] = m_ExtentH;
    return outWH;
}

// Retail: 0x004145a0
int FontString::ChildCount()
{
    if (m_LayoutGen != g_FontLayoutGeneration)
    {
        Rebuild();
    }
    return (int)m_Children.size();
}

// The child's size, the box alignment, then the child's Paint with a local origin.
// Retail: 0x004142f0
void FontStringDrawOrigin::DrawChildAligned(CFontStringElement* child, float trimLeft,
                                             float trimRight) const
{
    int size[2] = {0, 0};
    child->GetSize(size);

    FontStringDrawOrigin local;
    // Centring reads the width unsigned, right alignment signed.
    unsigned const horizontalMode = HorizontalAlign;
    if (horizontalMode == FONT_ALIGN_CENTER)
    {
        double const span =
            (double)Scale - (double)(unsigned)size[0];
        local.x = (float)(span * 0.5 + (double)x);
    }
    else if (horizontalMode == FONT_ALIGN_END)
    {
        local.x = (float)((double)Scale +
                                     (double)x -
                                     (double)size[0]);
    }
    else
    {
        local.x = x;
    }
    unsigned const verticalMode = VerticalAlign;
    if (verticalMode == FONT_ALIGN_CENTER)
    {
        double const span =
            (double)Height - (double)(unsigned)size[1];
        local.y = (float)(span * 0.5 + (double)y);
    }
    else if (verticalMode == FONT_ALIGN_END)
    {
        local.y = (float)((double)Height +
                                     (double)y -
                                     (double)size[1]);
    }
    else
    {
        local.y = y;
    }
    // The local origin's Scale / Height take the bits of the integer {w, h} pair unconverted;
    // the child paints read only x and y.
    BitCopy(local.Scale, size[0]);
    BitCopy(local.Height, size[1]);
    local.HorizontalAlign = FONT_ALIGN_START;
    local.VerticalAlign = FONT_ALIGN_START;

    child->Paint(&local, trimLeft, trimRight);
}

// Use the box width for wrapping. Each line advances by its own height times its
// index, leaving the origin at the last line drawn.
// Retail: 0x004143c0
void FontStringDrawOrigin::DrawChildren(FontString* self, float trimLeft, float trimRight)
{
    if (self == nullptr)
    {
        return;
    }
    float const savedX = x;
    float const savedY = y;

    // The truncated width is the wrap key.
    int const scaleKey = (int)Scale;
    if (scaleKey != self->m_ScaleKey)
    {
        self->m_ScaleKey = scaleKey;
        self->m_LayoutGen = 0;
    }
    if (self->m_LayoutGen != g_FontLayoutGeneration)
    {
        self->Rebuild();
    }

    for (size_t i = 0; i < self->m_Children.size(); ++i)
    {
        CFontStringElement* const child = self->m_Children[i].GetChild();
        // Line i sits at y + h * i, the product read unsigned.
        int size[2] = {0, 0};
        child->GetSize(size);
        unsigned const lineOffset = (unsigned)size[1] * i;
        x = savedX;
        y = (float)((double)lineOffset + (double)savedY);
        DrawChildAligned(child, trimLeft, trimRight);
    }
}

// Pass the format directly to the numeric child and measure immediately.
// Retail: 0x004159a0
void FontString::SetNumberText(char const* format)
{
    if (!m_Text.empty())
    {
        ClearContents();
    }
    CNumberStringChild* const child = static_cast<CNumberStringChild*>(EnsureChild(0, FONT_CHILD_NUMBER));
    child->Printf(format);
    MeasureChildren();
}

// ---------------------------------------------------------------------------
// CNumberStringChild
// ---------------------------------------------------------------------------

// Helpers local to this file.
namespace
{

// The font uses wide text. Printf looks up the same glyphs by byte.
wchar_t const NUMBER_GLYPH_TEXT[NUMBER_GLYPH_COUNT] = L"-.0123456789MK%/";
char const NUMBER_GLYPH_CHARS[NUMBER_GLYPH_COUNT] = "-.0123456789MK%/";

// Printf maps the terminator to the last slot and unknown bytes to slot 0 ('-').
unsigned char s_NumberGlyphMap[0x100];
bool s_NumberGlyphMapBuilt = false;

} // namespace

// A stale grid goes back to the pool, an empty one is rasterised (Rasterize with the argument).
// The generation is not stamped here.
// Retail: 0x004152e0
FontAtlasPage* CFontStringChild::EnsurePages(bool skipSizeCheck)
{
    if (m_LayoutGen != g_FontLayoutGeneration && m_GlyphHead != nullptr)
    {
        FontAtlasFreePages(m_GlyphHead);
    }
    if (m_GlyphHead == nullptr)
    {
        Rasterize(skipSizeCheck);
    }
    return m_GlyphHead;
}

// Helpers local to this file.
namespace
{

// The glyph CFontStringChild of a face: the glyph text in the face's font, rasterized. When that
// gives no pages, the face stays without one.
void NumberFaceCreateGlyph(NumberFace* face)
{
    CFontStringChild* const glyph = new CFontStringChild();
    face->Glyph = glyph;
    glyph->BindFont(face->FontKey);
    glyph->SetText(NUMBER_GLYPH_TEXT);
    if (glyph->EnsurePages(false) == nullptr)
    {
        glyph->Release();
        face->Glyph = nullptr;
    }
}

// The advance / texture table of a face from its font and the first page of its glyphs.
void NumberFaceBuildTable(NumberFace* face, FontAtlasPage* page)
{
    face->FontKey->GetCharWidths(NUMBER_GLYPH_TEXT, NUMBER_GLYPH_COUNT, face->Advance);

    // UsedH read unsigned, PageH signed; kept in double for the loop.
    double const vRatio = (double)page->UsedH /
                          (double)(int)page->PageH;
    float previous = 0.0f;
    float sum = 0.0f;
    for (unsigned index = 0; index < NUMBER_GLYPH_COUNT; ++index)
    {
        sum = (float)((double)face->Advance[index] +
                                 (double)sum);
        face->UV[index].v0 = 0.0f;
        float const u1 =
            (float)((double)sum / (double)page->PageW);
        face->UV[index].u0 = previous;
        face->UV[index].u1 = u1;
        face->UV[index].v1 = (float)vRatio;
        previous = u1;
    }
}

} // namespace

// Rebuild the advance / texture table when the face's generation is stale.
// Retail: 0x00414070
void NumberFace::Rebuild()
{
    if (LayoutGen == g_FontLayoutGeneration)
    {
        return;
    }
    if (this->Glyph == nullptr)
    {
        NumberFaceCreateGlyph(this);
    }
    CFontStringChild* const currentGlyph = this->Glyph;
    if (currentGlyph == nullptr)
    {
        return;
    }
    // The generation is stamped before the pages are looked at.
    LayoutGen = g_FontLayoutGeneration;
    FontAtlasPage* const page = currentGlyph->EnsurePages(false);
    if (page == nullptr)
    {
        return;
    }
    NumberFaceBuildTable(this, page);
}

// Helpers local to this file.
namespace
{

// ARGB assembled for the paint quads: alpha given, then bytes 0, 1, 2 of source from high to
// low -- the red and blue bytes of a D3DCOLOR trade places.
unsigned NumberPackColor(unsigned char alpha, unsigned source)
{
    unsigned const b0 = source & 0xff;
    unsigned const b1 = (source >> 8) & 0xff;
    unsigned const b2 = (source >> 16) & 0xff;
    return ((unsigned)alpha << 24) | (b0 << 16) | (b1 << 8) | b2;
}

} // namespace

// Retail: 0x00413df0
void HUDWideText::Assign(wchar_t const* source, unsigned len)
{
    if (source == nullptr)
    {
        Clear();
        return;
    }
    if (len == WIDE_LENGTH_TO_NUL)
    {
        len = (unsigned)wcslen(source);
    }
    Reserve(len + 1);
    wcsncpy(Text, source, len);
    Text[len] = L'\0';
}

// Retail: 0x00414d10
CNumberStringChild::CNumberStringChild()
    : m_Font(nullptr)
    , m_RefCount(1)
    , m_Color(FONT_SHADOW_COLOR)
    , m_Shadow(true)
    , m_LayoutGen(0)
    , m_Width(0)
    , m_Height(0)
    , m_FaceCache(nullptr)
{
}

// Retail: 0x004154f0
CNumberStringChild::~CNumberStringChild()
{
    if (m_FaceCache != nullptr)
    {
        NumberFaceRelease(m_FaceCache);
    }
}

// Retail: 0x00414f70
int CNumberStringChild::AddRef()
{
    ++m_RefCount;
    return m_RefCount;
}

// Retail: 0x00414f80
int CNumberStringChild::Release()
{
    int const remaining = --m_RefCount;
    if (remaining < 1)
    {
        delete this;
    }
    return remaining;
}

// Retail: 0x00414fb0
void CNumberStringChild::BindFont(IFont* font)
{
    if (m_Font == font)
    {
        return;
    }
    m_Font = font;
    if (m_FaceCache != nullptr)
    {
        NumberFaceRelease(m_FaceCache);
        m_FaceCache = nullptr;
    }
    // m_LayoutGen is zeroed on every change, face or not.
    m_LayoutGen = 0;
}

// Retail: 0x00415070
IFont* CNumberStringChild::GetFont() const
{
    return m_Font;
}

// Retail: 0x00415080
wchar_t const* CNumberStringChild::GetText() const
{
    return L"";
}

// Retail: 0x0053e4a0
void CNumberStringChild::SetText(wchar_t const*)
{
}

// The glyph string of the font's number face, both created when missing; null when the face has
// no glyphs.
CFontStringChild* CNumberStringChild::EnsureFaceGlyph()
{
    if (m_FaceCache == nullptr)
    {
        m_FaceCache = NumberFaceGetOrCreate(m_Font);
    }
    if (m_FaceCache == nullptr)
    {
        return nullptr;
    }
    if (m_FaceCache->Glyph == nullptr)
    {
        NumberFaceCreateGlyph(m_FaceCache);
    }
    return m_FaceCache->Glyph;
}

// Use the shared number face for height and sum the advances of the selected glyphs.
// Retail: 0x00415090
int* CNumberStringChild::GetSize(int* outWH)
{
    if (m_LayoutGen != g_FontLayoutGeneration)
    {
        m_LayoutGen = g_FontLayoutGeneration;
        m_Width = 0;
        m_Height = 0;
        CFontStringChild* const glyph = EnsureFaceGlyph();
        if (glyph != nullptr)
        {
            int glyphSize[2] = {0, 0};
            glyph->GetSize(glyphSize);
            m_Height = glyphSize[1];
            for (unsigned char const index : m_Glyphs)
            {
                // Measuring a glyph string can leave the face stale.
                m_FaceCache->Rebuild();
                m_Width += m_FaceCache->Advance[index];
            }
        }
    }
    outWH[0] = m_Width;
    outWH[1] = m_Height;
    return outWH;
}

// Retail: 0x004154c0
void CNumberStringChild::SetColor(unsigned const* argb)
{
    m_Color = *argb;
    SetShadow(true);
}

// Retail: 0x004154e0
void CNumberStringChild::SetShadow(bool value)
{
    m_Shadow = value;
}

// Retail: 0x00414f00
void CNumberStringChild::FormatFloat(float value, int decimals, char suffix)
{
    char format[0xc];
    _snprintf(format, 10, "%%.%df%c", decimals, (int)suffix);
    Printf(format, (double)value);
}

// Retail: 0x00414f50
void CNumberStringChild::FormatInt(int value, char suffix)
{
    // The suffix is sign-extended.
    Printf("%d%c", value, (int)suffix);
}

// Translate formatted bytes into glyph indices. Unrecognized bytes display as a dash.
// Retail: 0x00414db0
void CNumberStringChild::Printf(char const* format, ...)
{
    // _vsnprintf into the capacity, with one more byte kept for a NUL, so output that does
    // not fit stays terminated (the original read past the buffer then).
    char buffer[NUMBER_TEXT_CAPACITY + 1];
    va_list args;
    va_start(args, format);
    MsvcrtNumericVsnprintf(buffer, NUMBER_TEXT_CAPACITY, format, args);
    va_end(args);
    buffer[NUMBER_TEXT_CAPACITY] = '\0';

    if (!s_NumberGlyphMapBuilt)
    {
        s_NumberGlyphMapBuilt = true;
        std::memset(s_NumberGlyphMap, 0, sizeof(s_NumberGlyphMap));
        for (unsigned index = 0; index < NUMBER_GLYPH_COUNT; ++index)
        {
            s_NumberGlyphMap[(unsigned char)NUMBER_GLYPH_CHARS[index]] = (unsigned char)index;
        }
    }

    // The byte is zero-extended for the map index (the original sign-extended it, so a byte
    // >= 0x80 read before the map).
    m_Glyphs.clear();
    for (char const* it = buffer; *it != '\0'; ++it)
    {
        m_Glyphs.push_back(s_NumberGlyphMap[(unsigned char)(*it)]);
    }

    m_LayoutGen = 0;
}

// Draw whole glyphs inside the horizontal clip, ignoring the text trim arguments.
// Retail: 0x004137a0
void CNumberStringChild::Paint(void* origin, float, float)
{
    // Only the origin is read; the two trailing arguments are not.
    if (m_Glyphs.empty())
    {
        return;
    }
    CFontStringChild* const glyph = EnsureFaceGlyph();
    if (glyph == nullptr)
    {
        return;
    }
    NumberFace* const face = m_FaceCache;
    // No release of the glyph on failure here.
    FontAtlasPage* const page = glyph->EnsurePages(false);
    if (page == nullptr)
    {
        return;
    }

    ScreenQuadSetMaterialKey(FontAtlasMaterialKey());
    // The shadow offset / pixel scale -- 2 above an 800-wide surface (signed), else 1.
    int const scaleInt = (int)g_RenderSurfaceWidth > REFERENCE_SURFACE_WIDTH ? 2 : 1;
    float const scale = (float)scaleInt;
    // The half-pixel offset is a double.
    FontStringDrawOrigin const* const org = static_cast<FontStringDrawOrigin const*>(origin);
    float const x0 = (float)(std::floor((double)org->x) - HALF_PIXEL_OFFSET);
    float const y0 = (float)(std::floor((double)org->y) - HALF_PIXEL_OFFSET);
    // The records below carry their own UVs, so the frame's rectangle is zero.
    TextureFrame const frame = {page->Texture, 0.0f, 0.0f, 0.0f, 0.0f};
    ScreenQuadBeginBatchFrame(&frame, SCREEN_QUAD_BLEND_SRCALPHA_INVSRCALPHA, true);
    if (face->LayoutGen != g_FontLayoutGeneration)
    {
        face->Rebuild();
    }
    int size[2] = {0, 0};
    GetSize(size);

    // The string box, w and h read unsigned, with the UV rect {0, glyph 0's V0, 1, glyph 0's V1}.
    float const x1 = (float)(
        (double)(unsigned)size[0] + x0 + scale);
    float const y1 = (float)(
        (double)(unsigned)size[1] + y0 + scale);
    float clipX0 = x0;
    float clipY0 = y0;
    float clipX1 = x1;
    float clipY1 = y1;
    float clipU0 = 0.0f;
    float clipV0 = face->UV[0].v0;
    float clipU1 = 1.0f;
    float clipV1 = face->UV[0].v1;
    int const screenW = (int)g_RenderSurfaceWidth;
    int const screenH = (int)g_RenderSurfaceHeight;
    // y first.
    if (ScreenQuadClip1D(&clipY0, &clipY1, &clipV0, &clipV1, 0.0f,
                         (float)(screenH - 1),
                         (float)((double)y1 - y0 + 1.0)) == SCREEN_QUAD_CLIP_REJECTED)
    {
        return;
    }
    if (ScreenQuadClip1D(&clipX0, &clipX1, &clipU0, &clipU1, 0.0f,
                         (float)(screenW - 1),
                         (float)((double)x1 - x0 + 1.0)) == SCREEN_QUAD_CLIP_REJECTED)
    {
        return;
    }

    // The pen starts at the unclipped X0.
    float penX = x0;
    for (unsigned char const index : m_Glyphs)
    {
        // NumberFace::Rebuild on a stale face, before and after the advance read.
        if (face->LayoutGen != g_FontLayoutGeneration)
        {
            face->Rebuild();
        }
        float const advance = (float)face->Advance[index];
        if (face->LayoutGen != g_FontLayoutGeneration)
        {
            face->Rebuild();
        }
        float const glyphX0 = penX;
        penX = (float)((double)advance + penX);
        NumberGlyphUV const& uv = face->UV[index];

        // A glyph starting left of the clipped box is skipped (ordered less only).
        if (glyphX0 < clipX0)
        {
            continue;
        }
        // One ending at or past the clipped right edge ends the string; unordered keeps drawing.
        if (penX >= clipX1)
        {
            return;
        }

        // The shadow quad: y from the clipped box top + scale down to the clipped box bottom,
        // clipped on x again; colour = the tint's alpha over this string's colour.
        if (m_Shadow)
        {
            float shadowX0 = (float)((double)glyphX0 + scale);
            float const shadowY0 = (float)((double)clipY0 + scale);
            float shadowX1 = (float)((double)penX + scale);
            float shadowU0 = uv.u0;
            float shadowU1 = uv.u1;
            if (ScreenQuadClip1D(&shadowX0, &shadowX1, &shadowU0, &shadowU1, 0.0f,
                                 (float)(screenW - 1),
                                 (float)((double)shadowX1 - shadowX0 + 1.0)) !=
                SCREEN_QUAD_CLIP_REJECTED)
            {
                unsigned const tint = FontAtlasDrawColor();
                unsigned const color =
                    NumberPackColor((unsigned char)(tint >> 24), m_Color);
                ScreenQuadRecord record;
                record.x0 = shadowX0;
                record.y0 = shadowY0;
                record.x1 = shadowX1;
                record.y1 = clipY1;
                record.z = 1.0f;
                record.rhw = 1.0f;
                record.u0 = shadowU0;
                record.v0 = clipV0;
                record.u1 = shadowU1;
                record.v1 = clipV1;
                record.ColorBits = color;
                ScreenQuadAppendRecord(record);
            }
        }

        // The glyph quad down to the clipped bottom - scale, skipped when that is above the top
        // (unordered too).
        float const glyphY1 = (float)((double)clipY1 - scale);
        if (!(glyphY1 >= clipY0))
        {
            continue;
        }
        unsigned const tint = FontAtlasDrawColor();
        unsigned const color = NumberPackColor((unsigned char)(tint >> 24), tint);
        ScreenQuadRecord record;
        record.x0 = glyphX0;
        record.y0 = clipY0;
        record.x1 = penX;
        record.y1 = glyphY1;
        record.z = 1.0f;
        record.rhw = 1.0f;
        record.u0 = uv.u0;
        record.v0 = clipV0;
        record.u1 = uv.u1;
        record.v1 = clipV1;
        record.ColorBits = color;
        ScreenQuadAppendRecord(record);
    }
}

// Return one reference to the shared face. The glyph grid is built on demand.
// Retail: 0x00413710
NumberFace* NumberFaceGetOrCreate(IFont* fontKey)
{
    if (fontKey == nullptr)
    {
        return nullptr;
    }
    // Insert (key, null) or land on the existing node.
    NumberFace*& slot =
        s_NumberFaceMap
            .insert(std::map<unsigned, NumberFace*>::value_type(
                (unsigned)reinterpret_cast<uintptr_t>(fontKey), nullptr))
            .first->second;
    if (slot != nullptr)
    {
        ++slot->RefCount;
        return slot;
    }
    // Only Glyph, LayoutGen, FontKey and RefCount are written. A failed allocation stores null
    // into the node.
    NumberFace* face = new (std::nothrow) NumberFace;
    if (face != nullptr)
    {
        face->Glyph = nullptr;
        face->LayoutGen = 0;
        face->FontKey = fontKey;
        face->RefCount = 1;
    }
    slot = face;
    return face;
}

void NumberFaceRelease(NumberFace* face)
{
    // The sequence CNumberStringChild::BindFont and its destructor share. The node is looked up
    // before the count drops. face must not be null.
    std::map<unsigned, NumberFace*>::iterator found =
        s_NumberFaceMap.find((unsigned)reinterpret_cast<uintptr_t>(face->FontKey));
    int const remaining = --face->RefCount;
    if (remaining <= 0)
    {
        if (face->Glyph != nullptr)
        {
            face->Glyph->Release();
        }
        delete face;
    }
    if (found != s_NumberFaceMap.end() && remaining <= 0)
    {
        s_NumberFaceMap.erase(found);
    }
}

// Discard the glyph grids without invalidating references to the faces.
void NumberFaceResetAll()
{
    for (auto& [fontKey, face] : s_NumberFaceMap)
    {
        if (face == nullptr)
        {
            continue;
        }
        if (face->Glyph != nullptr)
        {
            face->Glyph->Release();
            face->Glyph = nullptr;
        }
        face->LayoutGen = 0;
    }
}
