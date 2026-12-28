// Lays out, measures and draws text and numbers.
//
// Retail: freelancer.exe, Client\cmn\Font.cpp.

#include "FontString.h"
#include "Decomp/BitCast.h"
#include "Decomp/MsvcrtNumericFormat.h"
#include "Decomp/TextBuffer.h"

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

// Changes when the display changes. Never 0, which marks a layout that has not been made.
// writer is FontDeviceReset, which bumps it and wraps 0 back to 1.
int g_FontLayoutGeneration = 1;

namespace
{

// Above this width, shadows are 2 pixels away from the text.
int const REFERENCE_SURFACE_WIDTH = 800;

// Direct3D 9: the centres of texels and pixels must lie on each other.
float const HALF_PIXEL_OFFSET = 0.5f;

float const MIN_VIEW_DEPTH = 0.001f;

int const NUMBER_TEXT_CAPACITY = 0x20;

unsigned NumberPackColor(unsigned char alpha, unsigned source);

// The number glyphs by font.
std::map<unsigned, NumberFace*> s_NumberFaceMap;

enum BreakKind
{
    WRAP_BREAK_NONE = -1,
    WRAP_BREAK_SPACE,
    WRAP_BREAK_NEWLINE,
    WRAP_BREAK_END,
    WRAP_BREAK_OVERFLOW
};

// The next piece of a line, up to and including a break.
struct WrapChunk
{
    int Length;
    float Width;
    BreakKind Break;
};

// A piece that does not fit ends before the character that is too wide.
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
        else if (chunk.Width + adv > widthLeft)
        {
            chunk.Break = WRAP_BREAK_OVERFLOW;
            return chunk;
        }
        ++chunk.Length;
        chunk.Width += adv;
    }
    return chunk;
}

// Break the text into lines at spaces and line breaks. Lines after maxLines are left out.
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

            // What does not fit starts the next line.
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
                widthLeft -= chunk.Width;
            }
            lineDone = chunk.Break != WRAP_BREAK_SPACE;
            firstChunk = false;
        } while (!lineDone);

        lines.push_back(line);
    }
    return lines;
}

} // namespace

void CFontStringChild::FreeGlyphList()
{
    if (m_GlyphHead != nullptr)
    {
        FontAtlasFreePages(m_GlyphHead);
    }
}

// Retail: 0x004142a0
void HUDWideText::Reserve(unsigned need)
{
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

// Retail: 0x00414a40
int* CFontStringChild::GetSize(int* outWH)
{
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

// A left trim moves the text to the left inside its box.
// Retail: 0x00412e50
void CFontStringChild::Paint(void const* origin, float trimLeft, float trimRight)
{
    FontStringDrawOrigin const* const org = static_cast<FontStringDrawOrigin const*>(origin);

    if (GetGameOption(GAME_OPT_TEXT) == 0)
        return;
    if (m_Text.empty())
        return;

    // The distance of the shadow.
    float const scale = (int)g_RenderSurfaceWidth > REFERENCE_SURFACE_WIDTH ? 2.0f : 1.0f;
    float originX = std::floor(org->x);
    float const originY = std::floor(org->y);
    int size[2];
    GetSize(size);

    int clipLeft = 0;
    int clipRight = (int)g_RenderSurfaceWidth - 1;
    int const trimLeftInt = (int)std::floor(trimLeft);
    int const trimRightInt = (int)std::floor(trimRight);
    if (trimRightInt > 0 || trimLeftInt > 0)
    {
        float const shifted = originX - trimLeftInt;
        clipRight = (int)(shifted + size[0] - trimRightInt);
        if (clipRight < 0)
            clipRight = 0;
        if (clipRight > (int)g_RenderSurfaceWidth - 1)
            clipRight = (int)g_RenderSurfaceWidth - 1;
        if (trimLeftInt > 0)
        {
            clipLeft = (int)originX;
            originX = shifted;
            if (clipLeft < 0)
                clipLeft = 0;
        }
    }

    ScreenQuadSetMaterialKey(FontAtlasMaterialKey());
    FontAtlasPage const* row = EnsurePages(true);
    if (row == nullptr)
        return;

    float const clipLeftF = (float)clipLeft;
    float const clipRightF = (float)clipRight;
    for (; row != nullptr; row = row->NextY)
    {
        for (FontAtlasPage const* col = row; col != nullptr; col = col->NextX)
        {
            float const x0 = col->SrcX + originX - HALF_PIXEL_OFFSET;
            float const y0 = col->SrcY + originY - HALF_PIXEL_OFFSET;
            float u0 = 0.0f;
            float v0 = 0.0f;
            float u1 = (float)col->UsedW / col->PageW;
            float v1 = (float)col->UsedH / col->PageH;
            TextureFrame const frame = {col->Texture, 0.0f, 0.0f, 0.0f, 0.0f};
            ScreenQuadBeginBatchFrame(&frame, SCREEN_QUAD_BLEND_SRCALPHA_INVSRCALPHA, false);
            float clipX0 = x0;
            float clipY0 = y0;
            float x1 = x0 + col->UsedW;
            float y1 = y0 + col->UsedH;
            float shadowX0 = x0 + scale;
            float shadowY0 = y0 + scale;
            float shadowX1 = x1 + scale;
            float shadowY1 = y1 + scale;
            if (ScreenQuadClip1D(&clipX0, &x1, &u0, &u1, clipLeftF, clipRightF,
                                 x1 - x0 + 1.0f) == SCREEN_QUAD_CLIP_REJECTED)
                continue;
            // All further rows are also below the screen.
            if (ScreenQuadClip1D(&clipY0, &y1, &v0, &v1, 0.0f,
                                 (float)((int)g_RenderSurfaceHeight - 1),
                                 y1 - clipY0 + 1.0f) == SCREEN_QUAD_CLIP_REJECTED)
                return;

            // The shadow, as transparent as the text.
            if (m_Shadow)
            {
                float shadowU0 = 0.0f;
                float shadowV0 = 0.0f;
                float shadowU1 = (float)col->UsedW / col->PageW;
                float shadowV1 = (float)col->UsedH / col->PageH;
                if (ScreenQuadClip1D(&shadowX0, &shadowX1, &shadowU0, &shadowU1, clipLeftF,
                                     clipRightF, shadowX1 - shadowX0 + 1.0f) != SCREEN_QUAD_CLIP_REJECTED &&
                    ScreenQuadClip1D(&shadowY0, &shadowY1, &shadowV0, &shadowV1, 0.0f,
                                     (float)((int)g_RenderSurfaceHeight - 1),
                                     shadowY1 - shadowY0 + 1.0f) != SCREEN_QUAD_CLIP_REJECTED)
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

    // A number stays until the next layout.
    if (!m_Text.empty())
    {
        m_Children.clear();
    }
    m_Text = newText;
    m_LayoutGen = 0;
}

// The width in the world becomes a wrap width in pixels.
// Retail: 0x004145d0
void FontString::SetScale(float worldSize, float viewDepth)
{
    CSpaceCamera const* const cam = Win3DGetCamera();
    float depth = std::fabs(viewDepth);
    if (depth < MIN_VIEW_DEPTH)
    {
        depth = 1.0f;
    }
    int const key = (int)std::floor(
        (cam->XScale / cam->ZNear) * (cam->ZNear / depth) * worldSize + 0.5);
    if (key != m_ScaleKey)
    {
        m_ScaleKey = key;
        m_LayoutGen = 0;
    }
}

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

// Returns the number of lines.
size_t FontString::CreateWrappedChildren()
{
    float const wrapWidth = (float)(unsigned)m_ScaleKey;
    std::vector<std::wstring> lines =
        FontStringWordWrap(FontIface, m_Text, wrapWidth, (unsigned)m_MaxLines);
    for (unsigned index = 0; index < lines.size(); ++index)
    {
        // Remove the spaces at the end, but keep at least one character.
        std::wstring& line = lines[index];
        while (line.length() > 1 && line.back() == L' ')
            line.pop_back();
        EnsureChild(index, FONT_CHILD_TEXT)->SetText(line.c_str());
    }
    return lines.size();
}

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

// Without a text or font the old children and extents stay.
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
        // A text of which at least one character fits stays whole.
        if (FontIface->ProbeString(m_ScaleKey, m_Text.c_str(), FONT_LENGTH_TO_NUL) > 0)
        {
            lineCount = 1;
            EnsureChild(0, FONT_CHILD_TEXT)->SetText(m_Text.c_str());
        }
    }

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

// Retail: 0x004142f0
void FontStringDrawOrigin::DrawChildAligned(CFontStringElement* child, float trimLeft,
                                             float trimRight) const
{
    int size[2] = {0, 0};
    child->GetSize(size);

    FontStringDrawOrigin local;
    if (HorizontalAlign == FONT_ALIGN_CENTER)
        local.x = (Scale - size[0]) * 0.5f + x;
    else if (HorizontalAlign == FONT_ALIGN_END)
        local.x = Scale + x - size[0];
    else
        local.x = x;
    if (VerticalAlign == FONT_ALIGN_CENTER)
        local.y = (Height - size[1]) * 0.5f + y;
    else if (VerticalAlign == FONT_ALIGN_END)
        local.y = Height + y - size[1];
    else
        local.y = y;
    // Not used by the children.
    BitCopy(local.Scale, size[0]);
    BitCopy(local.Height, size[1]);
    local.HorizontalAlign = FONT_ALIGN_START;
    local.VerticalAlign = FONT_ALIGN_START;

    child->Paint(&local, trimLeft, trimRight);
}

// Leaves x and y at the last line drawn.
// Retail: 0x004143c0
void FontStringDrawOrigin::DrawChildren(FontString* self, float trimLeft, float trimRight)
{
    if (self == nullptr)
    {
        return;
    }
    float const savedX = x;
    float const savedY = y;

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
        int size[2] = {0, 0};
        child->GetSize(size);
        unsigned const lineOffset = (unsigned)size[1] * i;
        x = savedX;
        y = lineOffset + savedY;
        DrawChildAligned(child, trimLeft, trimRight);
    }
}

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

namespace
{

wchar_t const NUMBER_GLYPH_TEXT[NUMBER_GLYPH_COUNT] = L"-.0123456789MK%/";
char const NUMBER_GLYPH_CHARS[NUMBER_GLYPH_COUNT] = "-.0123456789MK%/";

// Unknown characters show as '-', the terminator as the last glyph.
unsigned char s_NumberGlyphMap[0x100];
bool s_NumberGlyphMapBuilt = false;

} // namespace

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

namespace
{

// Leaves Glyph null when the glyphs cannot be drawn.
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

void NumberFaceBuildTable(NumberFace* face, FontAtlasPage const* page)
{
    face->FontKey->GetCharWidths(NUMBER_GLYPH_TEXT, NUMBER_GLYPH_COUNT, face->Advance);

    float const vRatio = (float)page->UsedH / page->PageH;
    float previous = 0.0f;
    float sum = 0.0f;
    for (unsigned index = 0; index < NUMBER_GLYPH_COUNT; ++index)
    {
        sum += face->Advance[index];
        face->UV[index].v0 = 0.0f;
        float const u1 = sum / page->PageW;
        face->UV[index].u0 = previous;
        face->UV[index].u1 = u1;
        face->UV[index].v1 = vRatio;
        previous = u1;
    }
}

} // namespace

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
    LayoutGen = g_FontLayoutGeneration;
    FontAtlasPage const* const page = currentGlyph->EnsurePages(false);
    if (page == nullptr)
    {
        return;
    }
    NumberFaceBuildTable(this, page);
}

namespace
{

// Exchanges red and blue: source is 0xAABBGGRR, the result a D3DCOLOR.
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
    wmemcpy(Text, source, len);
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

// Null when the font has no glyphs.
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
    FormatToBuffer(format, "%%.%df%c", decimals, (int)suffix);
    Printf(format, value);
}

// Retail: 0x00414f50
void CNumberStringChild::FormatInt(int value, char suffix)
{
    Printf("%d%c", value, (int)suffix);
}

// Retail: 0x00414db0
void CNumberStringChild::Printf(char const* format, ...)
{
    // The extra byte keeps a text that is cut terminated.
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

    m_Glyphs.clear();
    for (char const* it = buffer; *it != '\0'; ++it)
    {
        m_Glyphs.push_back(s_NumberGlyphMap[(unsigned char)(*it)]);
    }

    m_LayoutGen = 0;
}

// Only whole glyphs are drawn.
// Retail: 0x004137a0
void CNumberStringChild::Paint(void const* origin, float, float)
{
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
    FontAtlasPage const* const page = glyph->EnsurePages(false);
    if (page == nullptr)
    {
        return;
    }

    ScreenQuadSetMaterialKey(FontAtlasMaterialKey());
    // The distance of the shadow.
    float const scale = (int)g_RenderSurfaceWidth > REFERENCE_SURFACE_WIDTH ? 2.0f : 1.0f;
    FontStringDrawOrigin const* const org = static_cast<FontStringDrawOrigin const*>(origin);
    float const x0 = std::floor(org->x) - HALF_PIXEL_OFFSET;
    float const y0 = std::floor(org->y) - HALF_PIXEL_OFFSET;
    TextureFrame const frame = {page->Texture, 0.0f, 0.0f, 0.0f, 0.0f};
    ScreenQuadBeginBatchFrame(&frame, SCREEN_QUAD_BLEND_SRCALPHA_INVSRCALPHA, true);
    if (face->LayoutGen != g_FontLayoutGeneration)
    {
        face->Rebuild();
    }
    int size[2] = {0, 0};
    GetSize(size);

    float const x1 = x0 + size[0] + scale;
    float const y1 = y0 + size[1] + scale;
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
    if (ScreenQuadClip1D(&clipY0, &clipY1, &clipV0, &clipV1, 0.0f,
                         (float)(screenH - 1),
                         y1 - y0 + 1.0f) == SCREEN_QUAD_CLIP_REJECTED)
    {
        return;
    }
    if (ScreenQuadClip1D(&clipX0, &clipX1, &clipU0, &clipU1, 0.0f,
                         (float)(screenW - 1),
                         x1 - x0 + 1.0f) == SCREEN_QUAD_CLIP_REJECTED)
    {
        return;
    }

    float penX = x0;
    for (unsigned char const index : m_Glyphs)
    {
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
        penX += advance;
        NumberGlyphUV const& uv = face->UV[index];

        if (glyphX0 < clipX0)
        {
            continue;
        }
        if (penX >= clipX1)
        {
            return;
        }

        // The shadow, as transparent as the number.
        if (m_Shadow)
        {
            float shadowX0 = glyphX0 + scale;
            float const shadowY0 = clipY0 + scale;
            float shadowX1 = penX + scale;
            float shadowU0 = uv.u0;
            float shadowU1 = uv.u1;
            if (ScreenQuadClip1D(&shadowX0, &shadowX1, &shadowU0, &shadowU1, 0.0f,
                                 (float)(screenW - 1), shadowX1 - shadowX0 + 1.0f) != SCREEN_QUAD_CLIP_REJECTED)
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

        float const glyphY1 = clipY1 - scale;
        if (glyphY1 < clipY0)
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

// Returns a reference; release it with NumberFaceRelease. Null without a font.
// Retail: 0x00413710
NumberFace* NumberFaceGetOrCreate(IFont* fontKey)
{
    if (fontKey == nullptr)
    {
        return nullptr;
    }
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
    // face must not be null.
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
