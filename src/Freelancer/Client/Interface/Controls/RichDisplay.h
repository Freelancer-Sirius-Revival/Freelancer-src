// Windows with formatted text: a RenderDisplayList is drawn into a GDI bitmap, which is copied to
// an image and drawn over the window.
//
// Retail: freelancer.exe, Client\Interface\RichDisplay.cpp.

#pragma once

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
    // The wheel over a window that follows another one scrolls the bar of the other one.
    bool MouseWheelEvent(int value) override;
    intptr_t SetProperty(int msg, uintptr_t value, uintptr_t extra) override;

    // Builds m_LayoutList and sets m_LayoutHeight. The result is not used.
    virtual bool Relayout();
    virtual ToolTipHoverInfo* GetToolTipHoverInfo();
    // The tool tip of SetToolTipEnabled. SetToolTipIDs has no effect on these windows.
    void SetToolTipText(int ids) { GetToolTipHoverInfo()->IDsAlt = ids; }

    void SetDrawFrame(bool draw);
    void SetFrameColor(const ColorRGBA8& colour);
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

    CBaseRichTextWin(const CBaseRichTextWin&) = delete;
    CBaseRichTextWin& operator=(const CBaseRichTextWin&) = delete;
};

class CRichTextWin : public CBaseRichTextWin  // retail: RichTextWin
{
public:
    static constexpr const char* FACTORY_NAME = "RichTextWin";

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
