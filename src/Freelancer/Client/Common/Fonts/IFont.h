// IFont, the interface of the fonts. CFontImp (FontImp.h) is the only implementation. The functions
// that measure text or give out the Windows font adjust its height to the resolution first.
//
// Retail: freelancer.exe, Client\cmn\Font.cpp (IFont, FontImp).

#pragma once

struct tagLOGFONTA;
struct HFONT__;

// Alignment of a text in its box. Other values mean the start.
enum FontAlign : unsigned
{
    FONT_ALIGN_START = 0,  // left or top
    FONT_ALIGN_CENTER = 1,
    FONT_ALIGN_END = 2,    // right or bottom
};

// For the len parameters: up to the terminator.
const int FONT_LENGTH_TO_NUL = -1;

class IFont
{
public:
    virtual char const* GetID() = 0;
    // The nickname in fonts.ini.
    virtual char const* GetName() = 0;
    // As a fraction of the screen height.
    virtual float GetFixedHeight() = 0;
    virtual HFONT__* GetHFont() = 0;
    virtual tagLOGFONTA const* GetLogFont() = 0;
    // In pixels. The name GetCharWidth is a macro in Windows.h.
    virtual float GetGlyphAdvance(wchar_t ch) = 0;
    // In pixels at the current resolution.
    virtual int GetLineHeight() = 0;
    // In pixels at the resolution of the start.
    virtual int GetInitLineHeight() = 0;
    // Writes width and height in pixels.
    virtual void MeasureString(int* outWH, wchar_t const* text, int len) = 0;
    // The number of leading characters that fit into maxWidth pixels.
    virtual int ProbeString(int maxWidth, wchar_t const* text, int len) = 0;
    // Writes the width of each character and returns the sum, in pixels.
    virtual int GetCharWidths(wchar_t const* text, int len, int* outWidths) = 0;
};

static_assert(sizeof(void*) == 4, "IFont is 32-bit exe");
