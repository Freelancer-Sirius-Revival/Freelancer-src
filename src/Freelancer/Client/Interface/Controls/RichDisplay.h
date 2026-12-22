// CBaseRichTextWin, CRichTextWin and CRichTextEditWin: a CWinControl that lays a
// RenderDisplayList out into a GDI memory DC through a CDeviceTRC, copies the 16-bit DIB into an
// IBigImage2 and draws that image over the control's projected screen rectangle.
//
// Retail: freelancer.exe, Client\Interface\RichDisplay.cpp.

#pragma once

// CBaseRichTextWin's direct subclasses are CRichTextWin and CUIFastTable. CRichTextWin's are
// CRichTextEditWin, CMsgWin, CUIRichTextWin and CUITextMsgButton.

#include "Interface/EventHandler.h"
#include "ToolTipHoverInfo.h"
#include "Common/ColorRGBA8.h"
#include "Interface/WinControl.h"

#include "Common/RenderDisplayList.h"
#include "XImage/XImage.h"

#include <set>
#include <stddef.h>
#include <stdint.h>
#include <vector>
#include <windows.h>

class CUIScroll;
struct CFLIMEInputBox;

// CBaseRichTextWin::m_Surface -- the memory DC, its bitmap and the object it replaced.
struct RichTextSurface
{
    HDC Dc;
    HBITMAP Bitmap;
    HGDIOBJ PreviousObject;
    int Width;
    int Height;

    // The replaced object selected back, the bitmap and the DC
    // deleted, all five fields reset (sizes -1).
    void Release();
};

// CBaseRichTextWin::m_AlignMode (SetAlignMode): where the text sits vertically in the window.
enum RichTextAlign
{
    RICH_ALIGN_SCROLL = 0,    // the vertical scroll position decides
    RICH_ALIGN_TOP = 1,       // origin 0
    RICH_ALIGN_MIDDLE = 2,    // the layout centred
    RICH_ALIGN_BOTTOM = 3     // the layout end at the window bottom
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
    // WIN_MSG_SCROLL from the scrollbars
    bool ProcessMessage(unsigned msg, unsigned scrollBar, unsigned param3) override;
    // WIN_PROP_OFFSET sets the attach offset
    intptr_t SetProperty(int msg, uintptr_t param2, uintptr_t param3) override;

    // Returns true.
    virtual bool Relayout();
    virtual ToolTipHoverInfo* GetToolTipHoverInfo();

    void SetDrawFrame(bool draw);
    void SetFrameColor(ColorRGBA8 const& colour);
    void SetNeverHit(bool never);
    void SetToolTipEnabled(bool enabled);
    void SetScrollOrigin(int scrollX, int scrollY);
    void GetScrollOrigin(int* outScrollX, int* outScrollY);
    void SetAutoScrollbar(bool autoFlag);
    void ScrollToEnd();
    void ScrollToTop();
    void SetKeepScrolledToEnd(bool keep);
    void SetAlignMode(RichTextAlign mode);
    void SetSkipUpload(bool skip);
    // Build the "ScrollV_%d" CUIScroll beside the text.
    CUIScroll* CreateScrollBarV();
    void ShowScrollBarV(bool show);
    float GetScrollBarGap();
    void SetAttachOffset(Vector const* newOffset);
    void SetNormSize(float width, float height);
    // Project the control, then (re)build the DC, bitmap and image.
    void EnsureSurface();
    CDeviceTRC* GetDeviceTRC();
    void MarkDirty(bool surface, bool layout);
    void RebuildLayoutIfDirty();

protected:
    // The original holds a debug window pointer here that is only ever null.
    float m_NormWidth;
    float m_NormHeight;
    float m_WorldRect[4];
    int m_ScreenRect[4];
    int m_PixelWidth;
    int m_PixelHeight;
    int m_ScrollX;
    int m_ScrollY;
    // The original holds a second display list here that nothing fills or reads.
    RenderDisplayList m_LayoutList;
    int m_LayoutHeight;
    CDeviceTRC m_Trc;
    RichTextSurface m_Surface;
    int m_Pitch;
    IBigImage2* m_Image;
    CUIScroll* m_ScrollBarV;
    CUIScroll* m_ScrollBarH;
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

    // The ToolTip half of Update / UpdateInactive.
    void FeedToolTipIfHovered();

private:
    // The text laid out, drawn into m_Surface's bitmap and copied to m_Image.
    void RedrawSurface();
    // m_FrameColor's line around the window.
    void DrawFrameLines();
    // A new DC, bitmap and image of width x height pixels.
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
    // Lay out the content with a two-pixel margin on each side.
    bool Relayout() override;
    // Create, the size, then one CTextNode.
    virtual void CreateWithText(CWin3D* newParent, wchar_t const* text, float width,
                                float height);

    void ClearContent();
    // Append a clone of every node of source.
    void AppendContent(RenderDisplayList const& source);
    // Append a clone of node.
    void AppendNode(CRDLNode const& node);
    // Append one node: the style id of the text that follows, its justification, an image or a
    // paragraph end.
    void AppendStyle(unsigned short style);
    void AppendJustify(TextJustify justify);
    void AppendImage(CTextRenderContext::CTextImage* image);
    void AppendParagraph();
    // Append a node that refers to list; list must live as long as the content.
    void AppendReference(RenderDisplayList& list);
    // Applies on the next layout without forcing one.
    void SetLayoutFlag(bool wordWrap);

protected:
    RenderDisplayList m_Content;

private:
    bool m_WordWrap;

private:
    CRichTextWin(CRichTextWin const&) = delete;
    CRichTextWin& operator=(CRichTextWin const&) = delete;
};

// CRichTextEditWin: the editable rich text box, built by the "RichTextEditWin" window factory.
// Subclasses: CUITextEdit, CChatTextInputDisplay.
//
// How it edits: the text is a vector of cells (m_Cells) -- a character and the text attributes
// it was typed with. Every change rebuilds the source list (m_Content) as two references, one to
// m_Prefix and one to the generated m_TextDisplay, which RebuildDisplay refills: a CTRANode at
// every attribute change (or one reference to m_FixedStyle when m_FixedStyleFlag is set) and a
// CTextNode per run ('*' each in password mode). Keys and characters arrive through the
// CEventHandler base as events 1 and 2 while the box is the input focus (Activate); an IME box
// (m_IMEBox) exists only while an IMEFocus singleton does.

// CRichTextEditWin::m_CaseMode (SetCaseMode): the case typed and set characters are folded to.
enum RichTextCase
{
    RICH_CASE_KEEP = 0,
    RICH_CASE_UPPER = 1,
    RICH_CASE_LOWER = 2
};

// One element of CRichTextEditWin::m_Cells: the character and the attributes it was typed
// with.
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

    // The source list animated, the tool tip feed, CWin3D's child walk,
    // then the caret blink.
    void Update() override;
    // CBaseRichTextWin's draw, the IME box resized, then the caret line.
    void Draw() override;
    // A parent takes the event, else CWinControl's MouseEvent.
    bool MouseEvent(Win3DMouseEvent const* event) override;
    // Create with no data, then the size.
    virtual void CreateSized(CWin3D* newParent, float width, float height);
    // Event 1, a key.
    virtual bool OnKeyDown(HUDCmdRecord const* record);
    // Event 2, a character.
    virtual bool OnChar(HUDCmdRecord const* record);
    // Empty; Activate's tail call.
    virtual void OnActivated();
    // Empty; Deactivate's first call.
    virtual void OnDeactivating();

    // The CEventHandler entry: events 1 and 2, and USER_CANCEL.
    bool OnEvent(unsigned msgID) override;

    // A negative count is ignored.
    void SetMaxLength(int maxChars);
    // m_FixedStyleFlag; a change rebuilds the display.
    void SetFixedStyle(bool fixed);
    // m_PasswordMode; a change rebuilds the display.
    void SetPasswordMode(bool password);
    // m_IMEEnabled, and the IME box built or destroyed with it.
    void SetIMEEnabled(bool enabled);
    void SetEditable(bool newEditable);
    // Every cell dropped, caret 0, display rebuilt, the IME box rebuilt.
    void ClearText();
    // Replace the text; attr null means the current attributes.
    void SetText(wchar_t const* text, TextRenderAttributes const* attr);
    // Copy the first min(count, maxChars - 1) characters and a
    // terminator. Returns the number written including the terminator, or the cell count when
    // maxChars <= 0 (then nothing is written).
    int GetText(wchar_t* buffer, int maxChars);
    // Shown, input focus, events 1 / 2 (and 0xf while read-only), IME focus.
    void Activate();
    void Deactivate(bool hide);
    // 0 as typed, 1 upper case, 2 lower case.
    void SetCaseMode(RichTextCase mode);
    void SetFilterIsAllowList(bool allowList);
    // Insert count characters into the filter set, last one first.
    void AddFilterChars(wchar_t const* chars, int count);
    void SetReplacementChar(wchar_t ch);
    void RebuildDisplay();
    // Clamp to 0..count, then take the attributes of the cell before it.
    void SetCaret(int position);

    RenderDisplayList const& GetPrefix() const { return m_Prefix; }
    RenderDisplayList& GetPrefix() { return m_Prefix; }
    RenderDisplayList const& GetTextDisplay() const { return m_TextDisplay; }
    RenderDisplayList const& GetFixedStyle() const { return m_FixedStyle; }
    RenderDisplayList& GetFixedStyle() { return m_FixedStyle; }

protected:
    int m_Caret;
    // The selection, collapsed to the caret: always written together with it (the constructor,
    // SetText, ClearText), so no writer stores two different values. Key and character edits
    // run only when it is empty (m_SelectionStart == m_SelectionEnd).
    int m_SelectionStart;
    int m_SelectionEnd;
    // The original has an int here that the constructor sets to 4; nothing reads it.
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
    int m_FormatMask;                     // bit 0 bold, 1 italic, 2 underline, 0xf8 size
    bool m_FixedStyleFlag;
    RenderDisplayList m_FixedStyle;
    bool m_PasswordMode;
    RichTextCase m_CaseMode;
    int m_MaxLength;                      // 0 = no limit
    std::set<wchar_t> m_FilterChars;
    wchar_t m_ReplacementChar;
    bool m_FilterIsAllowList;
    bool m_IMEEnabled;
    CFLIMEInputBox* m_IMEBox;

    // A CTextNode of count cells from start ('*' each in password mode)
    // appended to the text list.
    void AppendTextRun(int start, int count);
    // The bounded advance every edit spells inline: begin() moved position cells, stopping at
    // end(); a position <= 0 stays at begin().
    int ClampedCellIndex(int position) const;
    // A typed character after OnChar's control-character test: the case mode, the filter, then
    // inserted at the caret unless the text is full or a selection is open.
    void InsertTypedChar(unsigned ch);
    // Ctrl+V: the clipboard's text typed in, character by character, as far as it fits.
    void PasteFromClipboard();
    // Ctrl+C: the whole text onto the clipboard (nothing from a password box).
    void CopyToClipboard() const;
    // Ctrl with Left / Right: the caret to the start of the current or previous word / of the
    // next word; Backspace / Delete: the text erased to those places. A word is a run of
    // letters, digits and '_'. False (nothing done) for any other key, Home and End among
    // them, which OnKeyDown handles as without Ctrl.
    bool EditByWord(unsigned key);
    // The start of the word at or before position, and the start of the word after it.
    int PreviousWordStart(int position) const;
    int NextWordStart(int position) const;
    // Erases the cells from first up to last (exclusive) and puts the caret at first.
    void EraseCells(int first, int last);

private:
    // m_IMEBox takes the input size and the screen rectangle.
    void UpdateIMEBox();
    // The caret line at m_Caret, clipped to the window, in the orthographic projection the
    // caller has set.
    void DrawCaret();
    // Whether the key comes with Control and the box lets the player change these attributes
    // (TEXT_ATTR_...).
    bool AllowsFormatKey(HUDCmdRecord const* record, unsigned attributes) const;

    CRichTextEditWin(CRichTextEditWin const&) = delete;
    CRichTextEditWin& operator=(CRichTextEditWin const&) = delete;
};
