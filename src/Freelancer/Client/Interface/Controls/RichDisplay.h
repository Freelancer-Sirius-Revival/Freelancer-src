// Windows with formatted text: a RenderDisplayList is drawn into a GDI bitmap, which is copied to
// an image and drawn over the window.
//
// Retail: freelancer.exe, Client\Interface\RichDisplay.cpp.

#pragma once

#include "Interface/EventHandler.h"
#include "ToolTipHoverInfo.h"
#include "Common/ColorRGBA8.h"
#include "Interface/WinControl.h"

#include "Common/RenderDisplayList.h"
#include "XImage/XImage.h"

#include <memory>
#include <set>
#include <stddef.h>
#include <stdint.h>
#include <vector>
#include <windows.h>

class CUIScroll;
struct CFLIMEInputBox;

// The bitmap that the text is drawn into.
struct RichTextSurface
{
    HDC Dc;
    HBITMAP Bitmap;
    HGDIOBJ PreviousObject;
    int Width;
    int Height;

    void Release();
};

// Vertical place of the text.
enum RichTextAlign
{
    RICH_ALIGN_SCROLL = 0,    // by the scroll position
    RICH_ALIGN_TOP = 1,
    RICH_ALIGN_MIDDLE = 2,
    RICH_ALIGN_BOTTOM = 3
};

class CBaseRichTextWin : public CWinControl  // retail: BaseRichTextWin
{
public:
    CBaseRichTextWin();
    ~CBaseRichTextWin() override;

    bool HitTest(Vector const* ray) override;
    void SetPosition(Vector const* newPosition) override;
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void UpdateInactive() override;
    void Draw() override;
    // WIN_MSG_SCROLL comes from the scroll bars.
    bool ProcessMessage(unsigned msg, unsigned scrollBar, unsigned extra) override;
    // The wheel over a window that follows another one scrolls the bar of the other one.
    bool MouseWheelEvent(int value) override;
    intptr_t SetProperty(int msg, uintptr_t value, uintptr_t extra) override;

    // Builds m_LayoutList and sets m_LayoutHeight. The result is not used.
    virtual bool Relayout();
    virtual ToolTipHoverInfo* GetToolTipHoverInfo();

    void SetDrawFrame(bool draw);
    void SetFrameColor(ColorRGBA8 const& colour);
    void SetNeverHit(bool never);
    void SetToolTipEnabled(bool enabled);
    void SetScrollOrigin(int scrollX, int scrollY);
    void GetScrollOrigin(int* outScrollX, int* outScrollY);
    void SetAutoScrollbar(bool autoFlag);
    // follower scrolls with this window, for two columns of one table. The scroll bar of this window
    // covers the longer of both texts, and follower should have none. Both need the same parent.
    void SetScrollFollower(CBaseRichTextWin* follower);
    void ScrollToEnd();
    void ScrollToTop();
    void SetKeepScrolledToEnd(bool keep);
    void SetAlignMode(RichTextAlign mode);
    void SetSkipUpload(bool skip);
    CUIScroll* CreateScrollBarV();
    void ShowScrollBarV(bool show);
    float GetScrollBarGap() const;
    void SetAttachOffset(Vector const* newOffset);
    void SetNormSize(float width, float height);
    // Calculates the pixel rectangle of the window and creates the bitmap and the image when their
    // size changes.
    void EnsureSurface();
    CDeviceTRC* GetDeviceTRC();
    void MarkDirty(bool surface, bool layout);
    void RebuildLayoutIfDirty();

protected:
    float m_NormWidth;
    float m_NormHeight;
    float m_WorldRect[4];
    int m_ScreenRect[4];
    int m_PixelWidth;
    int m_PixelHeight;
    int m_ScrollX;
    int m_ScrollY;
    RenderDisplayList m_LayoutList;
    int m_LayoutHeight;
    CDeviceTRC m_Trc;
    RichTextSurface m_Surface;
    int m_Pitch;
    IBigImage2* m_Image;
    CUIScroll* m_ScrollBarV;
    CBaseRichTextWin* m_ScrollFollower;  // null without one
    CBaseRichTextWin* m_ScrollLeader;    // the window that this one follows, or null
    float m_ScrollBarWidth;
    float m_ScrollBarGap;
    bool m_LayoutDirty;
    bool m_SurfaceDirty;
    bool m_DrawFrame;
    ColorRGBA8 m_FrameColor;
    bool m_AutoScrollbar;
    RichTextAlign m_AlignMode;
    ToolTipHoverInfo m_HoverInfo;
    bool m_ToolTipEnabled;
    bool m_NeverHit;
    bool m_SkipUpload;
    float m_Alpha;
    bool m_KeepScrolledToEnd;
    Vector m_AttachOffset;

    void FeedToolTipIfHovered();

private:
    // The height of the longer text of this window and its follower.
    int GetScrollHeight() const;
    void RedrawSurface();
    void DrawFrameLines();
    void RebuildSurface(int width, int height);

    CBaseRichTextWin(CBaseRichTextWin const&) = delete;
    CBaseRichTextWin& operator=(CBaseRichTextWin const&) = delete;
};

class CRichTextWin : public CBaseRichTextWin  // retail: RichTextWin
{
public:
    CRichTextWin();
    ~CRichTextWin() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    bool Relayout() override;
    // Create with a size and a text.
    virtual void CreateWithText(CWin3D* newParent, wchar_t const* text, float width,
                                float height);

    void ClearContent();
    void AppendContent(RenderDisplayList const& source);
    // Appends a copy of the node.
    void AppendNode(CRDLNode const& node);
    // The style is the id of a text style and applies to the text that follows.
    void AppendStyle(unsigned short style);
    void AppendJustify(TextJustify justify);
    void AppendImage(CTextRenderContext::CTextImage const* image);
    void AppendParagraph();
    // list must live as long as the content.
    void AppendReference(RenderDisplayList& list);
    // Takes effect with the next layout; does not cause one.
    void SetLayoutFlag(bool wordWrap);

protected:
    RenderDisplayList m_Content;

private:
    bool m_WordWrap;

private:
    CRichTextWin(CRichTextWin const&) = delete;
    CRichTextWin& operator=(CRichTextWin const&) = delete;
};

// CRichTextEditWin: an editable text. Each character has its own attributes (m_Cells). A change
// rebuilds the content as m_Prefix followed by m_TextDisplay. Keys and characters come as events
// while the window has the input focus (Activate).

// Applies to typed and to set characters.
enum RichTextCase
{
    RICH_CASE_KEEP = 0,
    RICH_CASE_UPPER = 1,
    RICH_CASE_LOWER = 2
};

struct RichEditCell
{
    wchar_t Ch;
    TextRenderAttributes Attr;
};

class CRichTextEditWin : public CRichTextWin, public CEventHandler  // retail: RichTextEditWin
{
public:
    CRichTextEditWin();
    ~CRichTextEditWin() override;

    void Update() override;
    void Draw() override;
    // The parent gets the event when there is one.
    bool MouseEvent(Win3DMouseEvent const* event) override;
    virtual void CreateSized(CWin3D* newParent, float width, float height);
    virtual bool OnKeyDown(HUDCmdRecord const* record);
    virtual bool OnChar(HUDCmdRecord const* record);
    // For derived classes.
    virtual void OnActivated();
    virtual void OnDeactivating();

    // Gets USER_KEY, USER_CHAR and USER_CANCEL.
    bool OnEvent(unsigned msgID) override;

    // In characters, 0 = no limit. A negative value is ignored.
    void SetMaxLength(int maxChars);
    // With a fixed style the whole text has the style of m_FixedStyle.
    void SetFixedStyle(bool fixed);
    // Shows '*' in place of the characters.
    void SetPasswordMode(bool password);
    void SetIMEEnabled(bool enabled);
    void SetEditable(bool newEditable);
    void ClearText();
    // attr null = the current attributes.
    void SetText(wchar_t const* text, TextRenderAttributes const* attr);
    // Copies at most maxChars - 1 characters and a terminator. Returns the number written with the
    // terminator. With maxChars <= 0 writes nothing and returns the length of the text.
    int GetText(wchar_t* buffer, int maxChars);
    // Shows the window and gives it the input focus.
    void Activate();
    void Deactivate(bool hide);
    void SetCaseMode(RichTextCase mode);
    void SetFilterIsAllowList(bool allowList);
    void AddFilterChars(wchar_t const* chars, int count);
    void SetReplacementChar(wchar_t ch);
    void RebuildDisplay();
    // Limits the position to the text and takes the attributes of the character before it.
    void SetCaret(int position);

    RenderDisplayList const& GetPrefix() const { return m_Prefix; }
    RenderDisplayList& GetPrefix() { return m_Prefix; }
    RenderDisplayList const& GetTextDisplay() const { return m_TextDisplay; }
    RenderDisplayList const& GetFixedStyle() const { return m_FixedStyle; }
    RenderDisplayList& GetFixedStyle() { return m_FixedStyle; }

protected:
    int m_Caret;
    bool m_CaretVisible;
    float m_CaretTimer;
    float m_CaretPeriod;
    ColorRGBA8 m_CaretColor;
    float m_CaretHeightScale;
    bool m_Editable;
    std::vector<RichEditCell> m_Cells;
    TextRenderAttributes m_CurrentAttr;
    RenderDisplayList m_Prefix;
    RenderDisplayList m_TextDisplay;
    int m_FormatMask;                     // TEXT_ATTR_... bits that the player can change
    bool m_FixedStyleFlag;
    RenderDisplayList m_FixedStyle;
    bool m_PasswordMode;
    RichTextCase m_CaseMode;
    int m_MaxLength;                      // 0 = no limit
    std::set<wchar_t> m_FilterChars;
    wchar_t m_ReplacementChar;
    bool m_FilterIsAllowList;
    bool m_IMEEnabled;
    std::unique_ptr<CFLIMEInputBox> m_IMEBox;

    void AppendTextRun(int start, int count);
    // position limited to the text.
    int ClampedCellIndex(int position) const;
    // Applies the case and the filter, and inserts the character when the text is not full.
    void InsertTypedChar(unsigned ch);
    // Inserts as much of the clipboard as fits, without control characters.
    void PasteFromClipboard();
    // Copies the whole text; nothing from a password field.
    void CopyToClipboard() const;
    // Ctrl with Left, Right, Backspace and Delete: moves or deletes by a word (letters, digits and
    // '_'). Returns false for other keys.
    bool EditByWord(unsigned key);
    // Start of the word at or before position, and of the next word.
    int PreviousWordStart(int position) const;
    int NextWordStart(int position) const;
    // Deletes [first, last) and puts the caret at first.
    void EraseCells(int first, int last);

private:
    void UpdateIMEBox();
    // Expects the orthographic projection.
    void DrawCaret();
    // Whether Ctrl is held and the player can change these attributes (TEXT_ATTR_...).
    bool AllowsFormatKey(HUDCmdRecord const* record, unsigned attributes) const;
    // Both return false when the key is not allowed.
    bool ToggleAttribute(HUDCmdRecord const* record, unsigned attribute);
    bool StepFontStyle(HUDCmdRecord const* record, int step);

    CRichTextEditWin(CRichTextEditWin const&) = delete;
    CRichTextEditWin& operator=(CRichTextEditWin const&) = delete;
};
