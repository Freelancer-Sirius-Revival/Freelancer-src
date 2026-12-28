// The text renderers: CTextRenderContext and its GDI implementation CDeviceTRC.
//
// Retail: Common.dll, classes TextRenderContext and DeviceTRC.

#pragma once

#include "Common/RichText.h"

#include <windows.h>
#include <list>

struct VisualSize
{
    int Width;
    int Height;
    int Ascent;
    int Descent;
};

// The bits of TextRenderAttributes::Packed. The low byte (font style and switches) is the index
// into the fonts of CDeviceTRC.
enum TextAttr : unsigned int
{
    TEXT_ATTR_BOLD = 0x01,
    TEXT_ATTR_ITALIC = 0x02,
    TEXT_ATTR_UNDERLINE = 0x04,
    TEXT_ATTR_STYLE_MASK = 0x07,
    TEXT_ATTR_FONT_MASK = 0xf8,
    TEXT_ATTR_COLOR_MASK = 0xffffff00,
};

struct TextRenderAttributes
{
    unsigned long Packed;   // TextAttr
};

// The pen, the text attributes and the clip rectangle a display list is drawn with.
class COMMON_API CTextRenderContext  // retail: TextRenderContext
{
public:
    class CTextImage;

    struct State
    {
        unsigned long Attributes;
        int PosV;
        int PosH;
        RECT ClipRect;
    };

    struct FontDesc
    {
        char const* Name;
        unsigned long Size;     // at a screen height of 768
        unsigned char Bold;
        unsigned char Italic;
        unsigned char Underline;
    };

    class CTextImage  // retail: Image
    {
    public:
        virtual ~CTextImage() {}

        float Width = 0.0f;
        float Height = 0.0f;
    };

    virtual ~CTextRenderContext();

    CTextRenderContext();

    const TextRenderAttributes& GetCurrentAttributes() const;  // retail: get_current_attributes
    const TextRenderAttributes& GetDefaultAttributes() const;  // retail: get_default_attributes
    void SetCurrentAttributes(const TextRenderAttributes& attrs);  // retail: set_current_attributes
    void SetDefaultAttributes(const TextRenderAttributes& attrs);  // retail: set_default_attributes
    void PushDefaultAttributes();  // retail: push_default_attributes
    void PopDefaultAttributes();  // retail: pop_default_attributes
    void ClearDefaultAttributes();  // retail: clear_default_attributes

    void SetPos(int h, int v);  // retail: set_pos
    void SetOrigin(int h, int v);  // retail: set_origin
    int GetPosH() const;  // retail: get_pos_h
    int GetPosV() const;  // retail: get_pos_v
    int GetOriginH() const;  // retail: get_origin_h
    int GetOriginV() const;  // retail: get_origin_v
    void SetPosH(int h);  // retail: set_pos_h
    void SetPosV(int v);  // retail: set_pos_v
    void SetOriginH(int h);  // retail: set_origin_h
    void SetOriginV(int v);  // retail: set_origin_v

    void PushState();  // retail: push_state
    void PopState();  // retail: pop_state
    void ResetToDefault();  // retail: reset_to_default

    virtual int GetCellWidth() const = 0;
    virtual int GetCellHeight() const = 0;
    virtual void GetTextVisualSize(const wchar_t* text, VisualSize& size, int len) const = 0;
    virtual void GetFontMetrics(int& ascent, int& descent) const = 0;
    virtual void GetTextFit(const wchar_t* text, int maxWidth, int& fitCount,
                              int* widths, VisualSize& size, int len) const = 0;
    virtual void ExecuteText(const wchar_t* text, bool draw, int len) = 0;
    virtual void ExecuteImage(const CTextImage* img, bool draw) = 0;
    virtual void SetClipRect(const RECT& clipRect) = 0;
    virtual void GetClipRect(RECT& outRect) = 0;
    virtual CTextImage* CreateImage(const char* const filename) = 0;
    virtual void DestroyImage(CTextImage* img) = 0;

private:
    void GetState(State& outState);  // retail: get_state
    void SetState(const State& state);    // retail: set_state

    // The front element is the one pushed last.
    std::list<State> m_StateStack;
    std::list<TextRenderAttributes> m_AttrStack;

protected:
    TextRenderAttributes m_CurrentAttrs;

private:
    TextRenderAttributes m_DefaultAttrs;

protected:
    int m_PosV;
    int m_PosH;
    int m_OriginV;
    int m_OriginH;
};

// Frees all fonts and sets the scale of text (screenHeight / 768) and images (screenHeight / 600).
// ReinitializeRichTextFonts creates the fonts. Always true.
COMMON_API bool __cdecl InitializeRichText(int screenHeight);

// Creates the fonts of all standard styles at the current scale.
COMMON_API void __cdecl ReinitializeRichTextFonts();

// styleIndex is 0 to 31 and is not checked. The name is copied.
COMMON_API void __cdecl SetStandardFont(int styleIndex, CTextRenderContext::FontDesc const& desc);

COMMON_API void __cdecl ShutdownRichText();

// Draws through GDI.
class COMMON_API CDeviceTRC : public CTextRenderContext  // retail: DeviceTRC
{
public:
    CDeviceTRC();
    CDeviceTRC(HDC dc);
    virtual ~CDeviceTRC();

    // One font of the table s_Font: 32 styles with 8 combinations of bold, italic and underline
    // each. The index is (style << 3) | combination.
    class WinFont
    {
    public:
        ~WinFont();

        void Release();
        // Fills LogFont with the unscaled size.
        void BuildRichTextLogFont(CTextRenderContext::FontDesc const& desc);

        LOGFONTA LogFont{};
        int UnscaledSize = 0;
        HFONT FontHandle = nullptr;
        TEXTMETRICA Metrics{};
    };

    // Creates the eight fonts of one style, not kept in the table of SetStandardFont.
    // retail: static_set_font
    static void __cdecl StaticSetFont(int index, const FontDesc& desc, float scale);
    static void __cdecl SetImageRoot(const char* path);  // retail: set_image_root
    static void __cdecl SetDropShadowOffset(int x, int y);  // retail: set_drop_shadow_offset
    static void __cdecl ReleaseFont(int index);  // retail: release_font

    virtual int GetCellWidth() const override;  // retail: get_cell_width
    virtual int GetCellHeight() const override;  // retail: get_cell_height
    // retail: get_text_visual_size
    virtual void GetTextVisualSize(const wchar_t* text, VisualSize& size, int len) const override;
    // retail: get_font_metrics
    virtual void GetFontMetrics(int& ascent, int& descent) const override;
    // retail: get_text_fit
    virtual void GetTextFit(const wchar_t* text, int maxWidth, int& fitCount,
                              int* widths, VisualSize& size, int len) const override;
    // retail: execute_text
    virtual void ExecuteText(const wchar_t* text, bool draw, int len) override;
    virtual void ExecuteImage(const CTextImage* img, bool draw) override;  // retail: execute_image
    virtual void SetClipRect(const RECT& newClip) override;  // retail: set_clip_rect
    virtual void GetClipRect(RECT& outRect) override;  // retail: get_clip_rect
    virtual CTextImage* CreateImage(const char* const filename) override;  // retail: create_image
    virtual void DestroyImage(CTextImage* img) override;  // retail: destroy_image

    void BindToDc(HDC dc);    // retail: bind_to_dc

private:
    friend COMMON_API bool __cdecl InitializeRichText(int screenHeight);
    friend COMMON_API void __cdecl ReinitializeRichTextFonts();
    friend COMMON_API void __cdecl ShutdownRichText();

    class CBMPImage;

    static int s_DropShadowX;  // retail: mDropShadowX
    static int s_DropShadowY;  // retail: mDropShadowY
    WinFont const& CurrentFont() const;

    static WinFont s_Font[256];  // retail: mFont

    HDC m_MHdc;
    // Relative to the origin. All zero: no clipping.
    RECT m_ClipRect;
};
