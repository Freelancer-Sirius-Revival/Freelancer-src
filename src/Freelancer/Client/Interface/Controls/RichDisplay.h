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

    bool HitTest(const Vector* ray) override;
    void SetPosition(const Vector* newPosition) override;
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void UpdateInactive() override;
    void Draw() override;
    // WIN_MSG_SCROLL comes from the scroll bars.
    bool ProcessMessage(unsigned msg, unsigned scrollBar, unsigned extra) override;
    // A window that uses the scroll bar of another window passes the wheel to it.
    bool MouseWheelEvent(int value) override;
    intptr_t SetProperty(int msg, uintptr_t value, uintptr_t extra) override;

    // Builds m_LayoutList and sets m_LayoutHeight. The result is not used.
    virtual bool Relayout();
    virtual ToolTipHoverInfo* GetToolTipHoverInfo();

    void SetDrawFrame(bool draw);
    void SetFrameColor(const ColorRGBA8& colour);
    void SetNeverHit(bool never);
    void SetToolTipEnabled(bool enabled);
    void SetScrollOrigin(int scrollX, int scrollY);
    void GetScrollOrigin(int* outScrollX, int* outScrollY);
    void SetAutoScrollbar(bool autoFlag);
    // The vertical scroll bar of owner also scrolls this window, which should have none of its
    // own. Both windows must live equally long, as children of the same parent do.
    void ShareScrollBarV(CBaseRichTextWin* owner);
    void ScrollToEnd();
    void ScrollToTop();
    void SetKeepScrolledToEnd(bool keep);
    void SetAlignMode(RichTextAlign mode);
    void SetSkipUpload(bool skip);
    CUIScroll* CreateScrollBarV();
    void ShowScrollBarV(bool show);
    float GetScrollBarGap() const;
    void SetAttachOffset(const Vector* newOffset);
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
    // ShareScrollBarV: the window whose scroll bar scrolls this one, and the window that the scroll
    // bar of this one scrolls too. Null without one.
    CBaseRichTextWin* m_ScrollOwner;
    CBaseRichTextWin* m_ScrollFollower;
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
    void RedrawSurface();
    void DrawFrameLines();
    void RebuildSurface(int width, int height);

    CBaseRichTextWin(const CBaseRichTextWin&) = delete;
    CBaseRichTextWin& operator=(const CBaseRichTextWin&) = delete;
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
    virtual void CreateWithText(CWin3D* newParent, const wchar_t* text, float width,
                                float height);

    void ClearContent();
    void AppendContent(const RenderDisplayList& source);
    // Appends a copy of the node.
    void AppendNode(const CRDLNode& node);
    // The style is the id of a text style and applies to the text that follows.
    void AppendStyle(unsigned short style);
    void AppendJustify(TextJustify justify);
    void AppendImage(const CTextRenderContext::CTextImage* image);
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
    CRichTextWin(const CRichTextWin&) = delete;
    CRichTextWin& operator=(const CRichTextWin&) = delete;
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
    bool MouseEvent(const Win3DMouseEvent* event) override;
    virtual void CreateSized(CWin3D* newParent, float width, float height);
    virtual bool OnKeyDown(const HUDCmdRecord* record);
    virtual bool OnChar(const HUDCmdRecord* record);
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
    void SetText(const wchar_t* text, const TextRenderAttributes* attr);
    // Copies at most maxChars - 1 characters and a terminator. Returns the number written with the
    // terminator. With maxChars <= 0 writes nothing and returns the length of the text.
    int GetText(wchar_t* buffer, int maxChars);
    // Shows the window and gives it the input focus.
    void Activate();
    void Deactivate(bool hide);
    void SetCaseMode(RichTextCase mode);
    void SetFilterIsAllowList(bool allowList);
    void AddFilterChars(const wchar_t* chars, int count);
    void SetReplacementChar(wchar_t ch);
    void RebuildDisplay();
    // Limits the position to the text and takes the attributes of the character before it.
    void SetCaret(int position);

    const RenderDisplayList& GetPrefix() const { return m_Prefix; }
    RenderDisplayList& GetPrefix() { return m_Prefix; }
    const RenderDisplayList& GetTextDisplay() const { return m_TextDisplay; }
    const RenderDisplayList& GetFixedStyle() const { return m_FixedStyle; }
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
    bool AllowsFormatKey(const HUDCmdRecord* record, unsigned attributes) const;

    CRichTextEditWin(const CRichTextEditWin&) = delete;
    CRichTextEditWin& operator=(const CRichTextEditWin&) = delete;
};
