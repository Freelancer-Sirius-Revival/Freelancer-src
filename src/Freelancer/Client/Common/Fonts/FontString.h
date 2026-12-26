// FontString, a text laid out into lines for drawing, and HUDWideText, a growing buffer for wide
// text.
//
// The text consists of children: CFontStringChild for a line of text, CNumberStringChild for a
// number.
//
// Retail: freelancer.exe, Client\cmn\Font.cpp.

#pragma once

#include "IFont.h"
#include "FontAtlas.h"

#include <stddef.h>
#include <string>
#include <utility>
#include <vector>

// For HUDWideText::Assign: copy up to the terminator.
const unsigned WIDE_LENGTH_TO_NUL = 0xffffffff;

// Dark grey, opaque.
const unsigned FONT_SHADOW_COLOR = 0xff080808;

const int FONT_NO_LINE_LIMIT = 0x7fff;
const int FONT_NO_WRAP_WIDTH = 0x7fff;

// A wide text on the heap. The owner calls Free. Capacity is in characters, with the terminator.
struct HUDWideText
{
    wchar_t* Text;
    unsigned Capacity;

    // Make room for need characters. The text stays.
    void Reserve(unsigned need);

    void Clear();

    void Free();

    // Copy len characters of source; a null source clears the text.
    void Assign(const wchar_t* source, unsigned len);
};

// A part of a FontString. The last Release deletes it. The destructor is not virtual, so do not
// delete one through this interface.
class CFontStringElement
{
public:
    virtual int AddRef() = 0;
    virtual int Release() = 0;
    virtual void BindFont(IFont* font) = 0;
    virtual IFont* GetFont() const = 0;
    virtual const wchar_t* GetText() const = 0;
    virtual void SetText(const wchar_t* text) = 0;
    // Writes width and height in pixels, and returns outWH.
    virtual int* GetSize(int* outWH) = 0;
    // The colour of the shadow; also turns the shadow on.
    virtual void SetColor(const unsigned* argb) = 0;
    virtual void SetShadow(bool value) = 0;
    // Cuts trimLeft and trimRight pixels from the sides. Numbers ignore the trims.
    virtual void Paint(const void* origin, float trimLeft, float trimRight) = 0;

protected:
    CFontStringElement() = default;
    ~CFontStringElement() = default;
};

enum FontChildKind : unsigned char
{
    FONT_CHILD_TEXT = 0,
    FONT_CHILD_NUMBER = 1
};

// A child and its kind. The slot holds a reference, so copies of a FontString share their children.
class FontStringChildSlot
{
public:
    // Takes over the reference of a new child.
    FontStringChildSlot(CFontStringElement* child, FontChildKind kind) : m_Child(child), m_Kind(kind) {}
    FontStringChildSlot(const FontStringChildSlot& other) : m_Child(other.m_Child), m_Kind(other.m_Kind)
    {
        if (m_Child != nullptr)
            m_Child->AddRef();
    }
    FontStringChildSlot(FontStringChildSlot&& other) noexcept
        : m_Child(std::exchange(other.m_Child, nullptr)), m_Kind(other.m_Kind)
    {
    }
    FontStringChildSlot& operator=(FontStringChildSlot other) noexcept
    {
        std::swap(m_Child, other.m_Child);
        std::swap(m_Kind, other.m_Kind);
        return *this;
    }
    ~FontStringChildSlot()
    {
        if (m_Child != nullptr)
            m_Child->Release();
    }

    CFontStringElement* operator->() const { return m_Child; }
    CFontStringElement* GetChild() const { return m_Child; }
    FontChildKind GetKind() const { return m_Kind; }

private:
    CFontStringElement* m_Child;    // null only after a move
    FontChildKind m_Kind;
};

// One line of text.
class CFontStringChild final : public CFontStringElement
{
public:
    CFontStringChild();
    ~CFontStringChild();

    int AddRef() override;
    int Release() override;
    void BindFont(IFont* font) override;
    IFont* GetFont() const override;
    const wchar_t* GetText() const override;
    void SetText(const wchar_t* text) override;
    int* GetSize(int* outWH) override;
    void SetColor(const unsigned* argb) override;
    void SetShadow(bool value) override;
    void Paint(const void* origin, float trimLeft, float trimRight) override;

private:
    void FreeGlyphList();

    std::wstring m_Text;
    IFont* m_Font;
    int m_RefCount;
    FontAtlasPage* m_GlyphHead;
    int m_CachedW;
    int m_CachedH;
    int m_LayoutGen;     // compared with g_FontLayoutGeneration
    unsigned m_Color;    // colour of the shadow
    bool m_Shadow;

public:
    bool Rasterize(bool skipSizeCheck);

    // Null when the text cannot be drawn.
    FontAtlasPage* EnsurePages(bool skipSizeCheck);
};

// A number, drawn from the shared glyphs of its font (NumberFace).
struct NumberFace;

class CNumberStringChild final : public CFontStringElement
{
public:
    CNumberStringChild();
    ~CNumberStringChild();

    int AddRef() override;
    int Release() override;
    void BindFont(IFont* font) override;
    IFont* GetFont() const override;
    // Always "".
    const wchar_t* GetText() const override;
    // Does nothing.
    void SetText(const wchar_t* text) override;
    int* GetSize(int* outWH) override;
    void SetColor(const unsigned* argb) override;
    void SetShadow(bool value) override;
    void Paint(const void* origin, float trimLeft, float trimRight) override;
    virtual void FormatFloat(float value, int decimals, char suffix);
    virtual void FormatInt(int value, char suffix);
    // Cut to 32 characters. Only "-.0123456789MK%/" can be shown.
    virtual void Printf(const char* format, ...);

private:
    CFontStringChild* EnsureFaceGlyph();

    std::vector<unsigned char> m_Glyphs; // indices into "-.0123456789MK%/"
    IFont* m_Font;
    int m_RefCount;
    unsigned m_Color;             // colour of the shadow
    bool m_Shadow;
    int m_LayoutGen;              // compared with g_FontLayoutGeneration
    int m_Width;
    int m_Height;
    NumberFace* m_FaceCache;
};

// The place of a glyph in the texture.
struct NumberGlyphUV
{
    float u0;
    float v0;
    float u1;
    float v1;
};

// With one for the terminator.
static const unsigned NUMBER_GLYPH_COUNT = 17;

// The number glyphs of a font, shared by all numbers in that font.
struct NumberFace
{
    CFontStringChild* Glyph;   // the glyphs as one string
    int LayoutGen;            // compared with g_FontLayoutGeneration
    int Advance[NUMBER_GLYPH_COUNT];
    NumberGlyphUV UV[NUMBER_GLYPH_COUNT];
    IFont* FontKey;
    int RefCount;

    void Rebuild();
};

NumberFace* NumberFaceGetOrCreate(IFont* fontKey);
void NumberFaceRelease(NumberFace* face);
// Discard the glyphs; they are made again when a number is drawn.
void NumberFaceResetAll();

// A text and the children it is laid out into. A copy shares the children.
struct FontString
{
    FontString();
    ~FontString();
    FontString(const FontString&) = default;
    FontString& operator=(const FontString&) = default;

private:
    std::wstring m_Text;
    int m_MaxLines = FONT_NO_LINE_LIMIT;
    std::vector<FontStringChildSlot> m_Children;
public:
    IFont* FontIface = nullptr;
private:
    int m_ExtentW = 0;
    int m_ExtentH = 0;
    int m_LayoutGen = 0;
    int m_WrapWidth = FONT_NO_WRAP_WIDTH; // in pixels
    bool m_MultiLine = false;

    friend struct FontStringDrawOrigin;

    size_t CreateWrappedChildren();
    void MeasureChildren();

public:
    // Never null.
    const wchar_t* GetText() const { return m_Text.c_str(); }
    void SetMaxLines(int maxLines) { m_MaxLines = maxLines; }
    // Does not update the layout.
    bool HasChildSlots() const { return !m_Children.empty(); }
    // The layout is made again at the next measure or draw.
    void InvalidateLayout() { m_LayoutGen = 0; }

    void EnableMultiLine()
    {
        if (!m_MultiLine)
        {
            m_MultiLine = true;
            m_LayoutGen = 0;
        }
    }

    // The extents stay.
    void ClearContents();

    void SetText(const wchar_t* text);
    void SetScale(float worldSize, float viewDepth);
    void SetFont(IFont* font);
    int* GetExtent(int* outWH);

    // The number of lines; updates the layout.
    int ChildCount();

    CFontStringElement* EnsureChild(unsigned index, FontChildKind kind);

    void Rebuild();

    // Replace the text by a number. format is a printf format without arguments.
    void SetNumberText(const char* format);
};

// The box a FontString is drawn into.
struct FontStringDrawOrigin
{
    float x;
    float y;
    float Scale; // width of the box; also the wrap width
    float Height; // height of the box
    unsigned HorizontalAlign; // FontAlign
    unsigned VerticalAlign; // FontAlign

    void DrawChildren(FontString* self, float trimLeft, float trimRight);

    void DrawChildAligned(CFontStringElement* child, float trimLeft, float trimRight) const;
};

extern int g_FontLayoutGeneration;
