// The windows with formatted text: layout, drawing, and the keys and caret of the editable one.
//
// Retail: freelancer.exe, Client\Interface\RichDisplay.cpp.

#include "RichDisplay.h"

#include "Interface/FLIMEInputBox.h"
#include "Core/FrameTimer.h"
#include "Interface/EventHandler.h"
#include "Common/Fonts/IDsRdl.h"
#include "Render/PixelFormat.h"
#include "Common/Graphics/ScreenQuadState.h"
#include "Interface/UIPage/UIPageDesc.h"
#include "Interface/UIPage/UIScroll.h"
#include "Common/Graphics/OpenGL.h"
#include "Interface/WinFactory.h"

#include "DALib/DALib.h"
#include "Common/Csys.h"
#include "DACOM/DACOM.h"
#include "DACOM/IIDs.h"
#include "XImage/XImage.h"
#include "Render/IRenderPipeline.h"
#include "X86Math/X86Math.h"

#include <algorithm>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wctype.h>

namespace
{
    // Control, and the bit above it, which is never set.
    constexpr unsigned CONTROL_MODIFIER_MASK = 0xc;

    // Of a new window, in world units.
    float const DEFAULT_NORM_WIDTH = 0.4f;
    float const DEFAULT_NORM_HEIGHT = 0.3f;
    // The bitmap has 16-bit A1R5G5B5 pixels; the alpha bit marks the drawn ones.
    int const SURFACE_BITS_PER_PIXEL = 0x10;
    int const SURFACE_BYTES_PER_PIXEL = 2;
    int const DIB_ROW_ALIGNMENT = 4;
    unsigned short const PIXEL_ALPHA_BIT = 0x8000;
    int const SCROLL_STEPS_PER_PAGE = 10;
    // How near to its end the text must be for SetKeepScrolledToEnd to follow it.
    int const KEEP_AT_END_SLACK_PIXELS = 60;
    // At the left and the right.
    int const TEXT_MARGIN_PIXELS = 2;
    // The caret is shorter by this at the top and at the bottom.
    float const CARET_INSET_PIXELS = 2.0f;
    // How long the caret is shown, then hidden.
    float const CARET_BLINK_SECONDS = 0.5f;
    // For a text without a maximum length.
    int const IME_DEFAULT_INPUT_CHARS = 0x50;
    // One step of the font index in TEXT_ATTR_FONT_MASK.
    unsigned const FONT_STYLE_STEP = 8;
    unsigned int const TRA_MASK_ALL = 0xffffffff;

    int s_ScrollVSerial = 1;

    // The next power of two; 0 stays 0, a negative size gives 1.
    int RoundSurfaceSize(int size)
    {
        if (size < 0)
            return 1;
        int result = 1;
        int rest = size;
        if ((size & (size - 1)) == 0)
        {
            while (rest != 0)
            {
                rest >>= 1;
                result <<= 1;
            }
            return result >> 1;
        }
        while (rest != 0)
        {
            rest >>= 1;
            result <<= 1;
        }
        return result;
    }
} // namespace

// Retail: 0x00579390
void RichTextSurface::Release()
{
    if (Dc != nullptr)
    {
        if (PreviousObject != nullptr)
            SelectObject(Dc, PreviousObject);
        if (Bitmap != nullptr)
            DeleteObject(Bitmap);
        DeleteDC(Dc);
    }
    Height = -1;
    Width = -1;
    PreviousObject = nullptr;
    Bitmap = nullptr;
    Dc = nullptr;
}

// Retail: 0x005793e0
CBaseRichTextWin::CBaseRichTextWin()
{
    m_Surface.Height = -1;
    m_Surface.Width = -1;
    m_Surface.Dc = nullptr;
    m_Surface.Bitmap = nullptr;
    m_Surface.PreviousObject = nullptr;
    m_Image = nullptr;

    m_DrawFrame = false;
    m_SkipUpload = false;
    m_FrameColor = {0x00, 0xff, 0x00, 0xff};
    m_ScrollY = 0;
    m_ScrollX = 0;
    m_Trc.SetOriginV(0);
    m_Trc.SetOriginH(0);
    m_ScrollBarH = nullptr;
    m_ScrollBarV = nullptr;
    m_AutoScrollbar = false;
    m_ScrollBarWidth = 0.02f;
    m_ScrollBarGap = 0.002f;
    m_LayoutHeight = 0;
    m_Pitch = 0;
    m_AlignMode = RICH_ALIGN_SCROLL;
    m_NeverHit = false;
    m_ToolTipEnabled = false;

    m_HoverInfo.IDs = (int)reinterpret_cast<intptr_t>(this);

    m_KeepScrolledToEnd = false;
    m_NormHeight = 0.0f;
    m_NormWidth = 0.0f;
    m_WorldRect[3] = 0.0f;
    m_WorldRect[2] = 0.0f;
    m_WorldRect[1] = 0.0f;
    m_WorldRect[0] = 0.0f;
    m_PixelHeight = 0;
    m_PixelWidth = 0;
    m_ScreenRect[3] = 0;
    m_ScreenRect[1] = 0;
    m_ScreenRect[2] = 0;
    m_ScreenRect[0] = 0;
    m_Alpha = 1.0f;
    m_AttachOffset.z = 0.0f;
    m_AttachOffset.y = 0.0f;
    m_AttachOffset.x = 0.0f;
    m_LayoutDirty = true;
    m_SurfaceDirty = true;
}

// Retail: 0x00579620
CBaseRichTextWin::~CBaseRichTextWin()
{
    if (m_Image != nullptr)
    {
        m_Image->Release();
        m_Image = nullptr;
    }

    m_Surface.Release();
}

// Retail: 0x0057aa80
bool CBaseRichTextWin::HitTest(Vector const* ray)
{
    if (m_NeverHit)
        return false;
    double const t = (double)Placement.translation.z / ray->z;
    float const pointY = (float)(t * ray->y);
    double const deltaX = t * ray->x - Placement.translation.x;
    if (deltaX < 0.0 || deltaX > (double)m_WorldRect[2] - m_WorldRect[0])
        return false;
    double const deltaY = (double)Placement.translation.y - pointY;
    if (deltaY < 0.0 || deltaY > (double)m_WorldRect[1] - m_WorldRect[3])
        return false;
    return true;
}

// Retail: 0x0057b0a0
void CBaseRichTextWin::SetPosition(Vector const* newPosition)
{
    Vector moved;
    moved.x = m_AttachOffset.x + newPosition->x;
    moved.y = m_AttachOffset.y + newPosition->y;
    moved.z = m_AttachOffset.z + newPosition->z;
    CWinControl::SetPosition(&moved);
}

// Retail: 0x0057a810
bool CBaseRichTextWin::Create(CWin3D* newParent, void* /*Data*/)
{
    bool const result = CWin3D::Create(newParent, nullptr);
    m_WorldRect[3] = 0.0f;
    m_WorldRect[2] = 0.0f;
    m_WorldRect[1] = 0.0f;
    m_WorldRect[0] = 0.0f;
    m_PixelHeight = 0;
    m_PixelWidth = 0;
    m_ScreenRect[3] = 0;
    m_ScreenRect[1] = 0;
    m_ScreenRect[2] = 0;
    m_ScreenRect[0] = 0;
    m_AttachOffset.z = 0.0f;
    m_AttachOffset.y = 0.0f;
    m_AttachOffset.x = 0.0f;
    m_LayoutDirty = true;
    m_SurfaceDirty = true;
    m_NormWidth = DEFAULT_NORM_WIDTH;
    m_NormHeight = DEFAULT_NORM_HEIGHT;
    EnsureSurface();
    return result;
}

void CBaseRichTextWin::FeedToolTipIfHovered()
{
    if (!m_ToolTipEnabled)
        return;
    ToolTipHoverInfo* const info = GetToolTipHoverInfo();
    if (info == nullptr)
        return;
    Vector ray;
    Win3DGetMouseRay(&ray);
    if (HitTest(&ray))
        NNToolTipFeedHover(info);
}

// Retail: 0x0057b0e0
void CBaseRichTextWin::Update()
{
    FeedToolTipIfHovered();
    CWin3D::Update();
}

// The tool tip also appears while the window is inactive.
// Retail: 0x0057b140
void CBaseRichTextWin::UpdateInactive()
{
    FeedToolTipIfHovered();
    CWin3D* child = m_ChildHead;
    while (child != nullptr)
    {
        if (!child->HasFlag(WIN3D_ACTIVE))
            child->UpdateInactive();
        child = child->GetNextSibling();
    }
}

// Retail: 0x0057ab10
void CBaseRichTextWin::Draw()
{
    if (!HasFlag(WIN3D_VISIBLE))
        return;

    EnsureSurface();

    if ((m_SurfaceDirty || m_LayoutDirty) && m_PixelWidth > 0 && m_PixelHeight > 0)
        RedrawSurface();

    DrawStaticMesh();

    if (m_Image != nullptr)
    {
        m_Image->SetAlpha(m_Alpha);
        float const white[3] = {1.0f, 1.0f, 1.0f};
        m_Image->SetColor(white);
        RECT src;
        src.left = 0;
        src.top = 0;
        src.right = m_ScreenRect[2] - m_ScreenRect[0] + 1;
        src.bottom = m_ScreenRect[3] - m_ScreenRect[1] + 1;
        RECT dest;
        dest.left = m_ScreenRect[0];
        dest.top = m_ScreenRect[1];
        dest.right = m_ScreenRect[2] + 1;
        dest.bottom = m_ScreenRect[3] + 1;
        m_Image->Draw(&src, &dest);

        if (m_DrawFrame)
            DrawFrameLines();
    }

    DrawChildren();
    PostDraw();
}

void CBaseRichTextWin::RedrawSurface()
{
    SelectClipRgn(m_Surface.Dc, nullptr);
    RECT fill;
    fill.left = 0;
    fill.top = 0;
    fill.right = m_Surface.Width;
    fill.bottom = m_Surface.Height;
    HBRUSH const brush = CreateSolidBrush(0);
    FillRect(m_Surface.Dc, &fill, brush);
    if (brush != nullptr)
        DeleteObject(brush);

    if (m_ScrollBarV != nullptr)
    {
        m_ScrollBarV->SetPage((float)m_PixelHeight);
        m_ScrollBarV->SetStep((float)(m_PixelHeight / SCROLL_STEPS_PER_PAGE));
    }

    RebuildLayoutIfDirty();

    switch (m_AlignMode)
    {
    case RICH_ALIGN_TOP:
        m_Trc.SetOriginV(0);
        m_Trc.SetOriginH(-m_ScrollX);
        break;
    case RICH_ALIGN_MIDDLE:
        m_Trc.SetOriginV((m_PixelHeight - m_LayoutHeight) / 2);
        m_Trc.SetOriginH(-m_ScrollX);
        break;
    case RICH_ALIGN_BOTTOM:
        m_Trc.SetOriginV(m_PixelHeight - m_LayoutHeight);
        m_Trc.SetOriginH(-m_ScrollX);
        break;
    default:
        break;
    }

    m_Trc.ResetToDefault();
    m_Trc.SetPosV(0);
    m_Trc.SetPosH(0);
    m_LayoutList.Execute(m_Trc, true);

    // GetDIBits needs the bitmap to be out of the DC.
    unsigned int const bufferBytes = (unsigned int)(m_Pitch * m_Surface.Height);
    std::vector<unsigned char> buffer(bufferBytes);
    struct DibInfo
    {
        BITMAPINFOHEADER Header;
        RGBQUAD Colors[1];
    };
    DibInfo info;
    memset(&info, 0, sizeof(info));
    info.Header.biSize = sizeof(info.Header);
    info.Header.biWidth = m_Surface.Width;
    info.Header.biHeight = -m_Surface.Height;
    info.Header.biPlanes = 1;
    info.Header.biBitCount = SURFACE_BITS_PER_PIXEL;
    info.Header.biSizeImage = bufferBytes;
    SelectObject(m_Surface.Dc, m_Surface.PreviousObject);
    int const lines = GetDIBits(m_Surface.Dc, m_Surface.Bitmap, 0,
                                (UINT)m_Surface.Height, buffer.data(),
                                reinterpret_cast<BITMAPINFO*>(&info), 0);
    SelectObject(m_Surface.Dc, m_Surface.Bitmap);

    if (lines != 0)
    {
        unsigned char* row = buffer.data();
        for (int y = 0; y < m_Surface.Height; ++y)
        {
            unsigned short* const pixels = reinterpret_cast<unsigned short*>(row);
            for (int x = 0; x < m_Surface.Width; ++x)
            {
                if (pixels[x] != 0)
                    pixels[x] = (unsigned short)(pixels[x] | PIXEL_ALPHA_BIT);
            }
            row += m_Pitch;
        }
    }

    if (!m_SkipUpload && m_Image != nullptr)
    {
        unsigned long format = (unsigned long)PixelFormatFromD3D(0);
        PixelFormatFind(&format, SURFACE_BITS_PER_PIXEL, 5, 5, 5, 1);
        Genresult const result = m_Image->SetFromBuffer(
            buffer.data(), &format, (unsigned long)m_Surface.Width,
            (unsigned long)m_Surface.Height, (unsigned long)m_Pitch);
        if (result == 0)
            m_SurfaceDirty = false;
        else
            g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s", __FILE__, __LINE__,
                  "Failed to set BigImage from a buffer.\n");
    }
}

void CBaseRichTextWin::DrawFrameLines()
{
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DDisable(WIN3D_CULL_FACE);
    DALib::g_Pipeline->SetRenderState(D3DRS_ZENABLE, 0);
    DALib::g_Pipeline->SetRenderState(D3DRS_ZWRITEENABLE, 0);
    DALib::g_Pipeline->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    Win3DBindModelview(nullptr, &Placement);
    Win3DColor4Ubv(m_FrameColor);
    Win3DDisable(WIN3D_TEXTURE2D);
    Win3DBegin(WIN3D_LINE_LOOP);
    Win3DVertex3f(0.0f, 0.0f, 0.0f);
    Win3DVertex3f(m_NormWidth, 0.0f, 0.0f);
    Win3DVertex3f(m_NormWidth, -m_NormHeight, 0.0f);
    Win3DVertex3f(0.0f, -m_NormHeight, 0.0f);
    Win3DEnd();
    Win3DEnable(WIN3D_DEPTH_TEST);
    Win3DSetDepthWrite(true);
}

// Retail: 0x0057afd0
bool CBaseRichTextWin::ProcessMessage(unsigned msg, unsigned scrollBar, unsigned param3)
{
    if (msg == WIN_MSG_SCROLL)
    {
        if (scrollBar == (unsigned)reinterpret_cast<uintptr_t>(m_ScrollBarV))
        {
            int const originX = m_ScrollX;
            SetScrollOrigin(originX, (int)m_ScrollBarV->GetValue());
            return true;
        }
        if (scrollBar == (unsigned)reinterpret_cast<uintptr_t>(m_ScrollBarH))
        {
            int originY;
            switch (m_AlignMode)
            {
            case RICH_ALIGN_SCROLL:
                originY = m_ScrollY;
                break;
            case RICH_ALIGN_TOP:
                originY = 0;
                break;
            case RICH_ALIGN_MIDDLE:
                originY = -((m_PixelHeight - m_LayoutHeight) / 2);
                break;
            case RICH_ALIGN_BOTTOM:
                originY = m_LayoutHeight - m_PixelHeight;
                break;
            default:
                // A mode that SetAlignMode does not know.
                originY = (int)msg;
                break;
            }
            SetScrollOrigin((int)m_ScrollBarH->GetValue(), originY);
            return true;
        }
    }
    return CWinControl::ProcessMessage(msg, scrollBar, param3);
}

// Retail: 0x0057ebb0
intptr_t CBaseRichTextWin::SetProperty(int msg, uintptr_t param2, uintptr_t param3)
{
    if (msg != WIN_PROP_OFFSET)
        return CWinControl::SetProperty(msg, param2, param3);
    SetAttachOffset(reinterpret_cast<Vector const*>(param2));
    return 1;
}

// Retail: 0x004b6c50
bool CBaseRichTextWin::Relayout()
{
    return true;
}

// Retail: 0x005798a0
ToolTipHoverInfo* CBaseRichTextWin::GetToolTipHoverInfo()
{
    return &m_HoverInfo;
}

// Retail: 0x00579860
void CBaseRichTextWin::SetDrawFrame(bool draw)
{
    m_DrawFrame = draw;
}

// Retail: 0x00579870
void CBaseRichTextWin::SetFrameColor(ColorRGBA8 const& colour)
{
    m_FrameColor = colour;
}

// Retail: 0x00579880
void CBaseRichTextWin::SetNeverHit(bool never)
{
    m_NeverHit = never;
}

// Retail: 0x00579890
void CBaseRichTextWin::SetToolTipEnabled(bool enabled)
{
    m_ToolTipEnabled = enabled;
}

// Ignores negative values.
// Retail: 0x005798b0
void CBaseRichTextWin::SetScrollOrigin(int newScrollX, int newScrollY)
{
    bool changed = false;
    if (newScrollX != m_ScrollX && newScrollX >= 0)
    {
        m_ScrollX = newScrollX;
        changed = true;
    }
    if (newScrollY != m_ScrollY && newScrollY >= 0)
        m_ScrollY = newScrollY;
    else if (!changed)
        return;

    m_Trc.SetOriginV(-m_ScrollY);
    m_Trc.SetOriginH(-m_ScrollX);
    m_SurfaceDirty = true;
    if (m_ScrollBarV != nullptr)
        m_ScrollBarV->SetValue((float)m_ScrollY);
    if (m_ScrollBarH != nullptr)
        m_ScrollBarH->SetValue((float)m_ScrollX);
}

// Retail: 0x00579970
void CBaseRichTextWin::GetScrollOrigin(int* outScrollX, int* outScrollY)
{
    *outScrollX = m_ScrollX;
    switch (m_AlignMode)
    {
    case RICH_ALIGN_SCROLL:
        *outScrollY = m_ScrollY;
        break;
    case RICH_ALIGN_TOP:
        *outScrollY = 0;
        break;
    case RICH_ALIGN_MIDDLE:
        *outScrollY = -((m_PixelHeight - m_LayoutHeight) / 2);
        break;
    case RICH_ALIGN_BOTTOM:
        *outScrollY = m_LayoutHeight - m_PixelHeight;
        break;
    default:
        break;
    }
}

// Retail: 0x005799f0
void CBaseRichTextWin::SetAutoScrollbar(bool autoFlag)
{
    m_AutoScrollbar = autoFlag;
    m_LayoutDirty = true;
    m_SurfaceDirty = true;
}

// Retail: 0x00579a10
void CBaseRichTextWin::ScrollToEnd()
{
    if (m_LayoutHeight > m_PixelHeight)
        SetScrollOrigin(m_ScrollX, m_LayoutHeight - m_PixelHeight);
    else
        SetScrollOrigin(m_ScrollX, 0);
}

// Retail: 0x00579a40
void CBaseRichTextWin::ScrollToTop()
{
    SetScrollOrigin(m_ScrollX, 0);
}

// Retail: 0x00579a50
void CBaseRichTextWin::SetKeepScrolledToEnd(bool keep)
{
    m_KeepScrolledToEnd = keep;
}

// Retail: 0x00579a60
void CBaseRichTextWin::SetAlignMode(RichTextAlign mode)
{
    m_AlignMode = mode;
    m_SurfaceDirty = true;
}

// Retail: 0x00579a90
void CBaseRichTextWin::SetSkipUpload(bool skip)
{
    m_SkipUpload = skip;
}

// The range is in pixels.
// Retail: 0x00579aa0
CUIScroll* CBaseRichTextWin::CreateScrollBarV()
{
    UIPayloadScrollCycle payload;
    payload.Right = m_ScrollBarWidth;
    payload.Bottom = m_NormHeight;
    payload.RangeMin = 0.0f;
    int const range = m_LayoutHeight > m_PixelHeight ? m_LayoutHeight : m_PixelHeight;
    payload.RangeMax = (float)range;
    payload.Page = (float)m_PixelHeight;
    payload.Step = (float)(m_PixelHeight / SCROLL_STEPS_PER_PAGE);
    payload.Horizontal = false;

    char name[0x2000];
    int const serial = s_ScrollVSerial;
    s_ScrollVSerial = serial + 1;
    sprintf(name, "ScrollV_%d", serial);

    CUIScroll* const created =
        static_cast<CUIScroll*>(WinFactoryCreate(name, "UIScroll", this, &payload));
    if (created == nullptr)
        return created;

    Vector along;
    along.x = m_ScrollBarGap + m_NormWidth;
    along.y = 0.0f;
    along.z = 0.0f;
    Vector const offset = RotateVector(Placement.rotation, along);
    created->SetOffset(offset.x, offset.y, offset.z);
    created->SetTransform(&Placement);
    return created;
}

// Hiding the scroll bar deletes it.
// Retail: 0x00579bd0
void CBaseRichTextWin::ShowScrollBarV(bool show)
{
    if (show)
    {
        if (m_ScrollBarV != nullptr)
            return;
        m_ScrollBarV = CreateScrollBarV();
        if (m_ScrollBarV != nullptr)
            m_ScrollBarV->SetValue((float)m_ScrollY);
        return;
    }
    if (m_ScrollBarV != nullptr)
    {
        delete m_ScrollBarV;
        m_ScrollBarV = nullptr;
    }
}

// Retail: 0x00579c30
float CBaseRichTextWin::GetScrollBarGap()
{
    return m_ScrollBarGap;
}

// Retail: 0x00579c40
void CBaseRichTextWin::SetAttachOffset(Vector const* newOffset)
{
    Vector const moved = Placement.translation - m_AttachOffset + *newOffset;
    m_AttachOffset = *newOffset;
    CWinControl::SetPosition(&moved);
}

// The bitmap follows in the next Draw.
// Retail: 0x00579cc0
void CBaseRichTextWin::SetNormSize(float width, float height)
{
    m_NormHeight = height;
    m_NormWidth = width;
    if (m_ScrollBarV != nullptr)
    {
        m_ScrollBarV->SetSize(m_ScrollBarWidth, height);
        Transform beside;
        TransformSetIdentity(beside);
        beside.translation.x = m_NormWidth;
        Transform placed = MultiplyTransforms(Placement, beside);
        m_ScrollBarV->SetTransform(&placed);
    }
    if (m_ScrollBarH == nullptr)
        return;

    m_ScrollBarH->SetSize(m_NormWidth, m_ScrollBarWidth);
    Transform below;
    TransformSetIdentity(below);
    below.translation.y = m_NormHeight;
    Transform placed = MultiplyTransforms(Placement, below);
    m_ScrollBarH->SetTransform(&placed);
}

// The bitmap has rounded sizes, so small changes of the pixel size do not need a new one.
// Retail: 0x00579e90
void CBaseRichTextWin::EnsureSurface()
{
    int viewX = 0;
    int viewY = 0;
    int viewW = 0;
    int viewH = 0;
    DALib::g_Pipeline->GetViewportRect(&viewX, &viewY, &viewW, &viewH);
    float m[16];
    DALib::g_Pipeline->GetProjection(m);

    Transform const& xform = Placement;

    // Double precision: the pixel edges are truncated from these sums.
    Vector const corner0 = {0.0f, 0.0f, 0.0f};
    Vector const world0 = TransformPoint(xform, corner0);
    float clip0[4];
    for (int row = 0; row < 4; ++row)
        clip0[row] = (float)((double)m[row * 4 + 2] * world0.z + m[row * 4 + 1] * world0.y +
                             m[row * 4 + 0] * world0.x + m[row * 4 + 3]);
    if (clip0[3] == 0.0f)
        return;
    double const invW0 = 1.0 / clip0[3];
    float const ndcX0 = (float)(clip0[0] * invW0);
    float const ndcY0 = (float)(invW0 * clip0[1]);

    Vector const corner1 = {m_NormWidth, -m_NormHeight, 0.0f};
    Vector const world1 = TransformPoint(xform, corner1);
    float clip1[4];
    for (int row = 0; row < 4; ++row)
        clip1[row] = (float)((double)m[row * 4 + 2] * world1.z + m[row * 4 + 1] * world1.y +
                             m[row * 4 + 0] * world1.x + m[row * 4 + 3]);
    if (clip1[3] == 0.0f)
        return;
    double const invW1 = 1.0 / clip1[3];

    m_WorldRect[0] = world0.x;
    m_WorldRect[1] = world0.y;
    m_WorldRect[2] = world1.x;
    m_WorldRect[3] = world1.y;

    double const ndcX1 = clip1[0] * invW1;
    float const ndcY1 = (float)(invW1 * clip1[1]);

    int const left = (int)((1.0 - ndcX0) * viewW * 0.5 + viewX);
    m_ScreenRect[0] = left;
    int const top = (int)((ndcY0 + 1.0) * viewH * 0.5 + viewY);
    m_ScreenRect[1] = top;
    int const right = (int)((1.0 - ndcX1) * viewW * 0.5 + viewX);
    m_ScreenRect[2] = right;
    int const bottom = (int)((ndcY1 + 1.0) * viewH * 0.5 + viewY);

    int const oldPixelWidth = m_PixelWidth;
    int const oldPixelHeight = m_PixelHeight;
    m_ScreenRect[3] = bottom;
    m_PixelWidth = right - left;
    m_PixelHeight = bottom - top;

    int const surfaceW = RoundSurfaceSize(m_PixelWidth);
    int const surfaceH = RoundSurfaceSize(m_PixelHeight);
    if (surfaceH > 0 && surfaceW > 0 && (m_Surface.Height != surfaceH || m_Surface.Width != surfaceW))
        RebuildSurface(surfaceW, surfaceH);

    if (oldPixelWidth != m_PixelWidth || oldPixelHeight != m_PixelHeight)
    {
        m_LayoutDirty = true;
        m_SurfaceDirty = true;
    }
    m_Trc.BindToDc(m_Surface.Dc);
}

// Keeps the old image when the new one cannot be created.
void CBaseRichTextWin::RebuildSurface(int width, int height)
{
    m_Surface.Release();
    m_Surface.Width = width;
    m_Surface.Height = height;
    HDC const screenDc = GetDC(nullptr);
    m_Surface.Dc = CreateCompatibleDC(screenDc);
    if (m_Surface.Dc != nullptr)
    {
        m_Surface.Bitmap = CreateCompatibleBitmap(screenDc, m_Surface.Width, m_Surface.Height);
        if (m_Surface.Bitmap != nullptr)
            m_Surface.PreviousObject = SelectObject(m_Surface.Dc, m_Surface.Bitmap);
    }
    ReleaseDC(nullptr, screenDc);

    m_Pitch = m_Surface.Width * SURFACE_BYTES_PER_PIXEL;
    m_SurfaceDirty = true;
    if ((m_Pitch & (DIB_ROW_ALIGNMENT - 1)) != 0)
        m_Pitch = m_Pitch - (m_Pitch & (DIB_ROW_ALIGNMENT - 1)) + DIB_ROW_ALIGNMENT;

    unsigned int const bufferBytes = (unsigned int)(m_Pitch * m_Surface.Height);
    std::vector<unsigned char> buffer(bufferBytes);

    unsigned long dstFormat = (unsigned long)PixelFormatFromD3D(0);
    unsigned long srcFormat = (unsigned long)PixelFormatFromD3D(0);
    PixelFormatFind(&dstFormat, SURFACE_BITS_PER_PIXEL, 5, 5, 5, 1);
    PixelFormatFind(&srcFormat, SURFACE_BITS_PER_PIXEL, 5, 5, 5, 1);
    BigImageDesc desc;
    desc.Size = sizeof(desc);
    desc.InterfaceName = "BigImage";
    desc.Pipeline = DALib::g_Pipeline;
    desc.ImageSource = nullptr;
    desc.SrcFormat = &srcFormat;
    desc.DstFormat = &dstFormat;
    desc.Pixels = buffer.data();
    desc.Width = (unsigned long)m_Surface.Width;
    desc.Height = (unsigned long)m_Surface.Height;
    desc.Pitch = (unsigned long)m_Pitch;
    desc.DrawTile = &ScreenQuadDrawBigImageTile;

    IDAComponent* instance = nullptr;
    if (DALib::g_Dacom->CreateInstance(&desc,
                                     reinterpret_cast<void**>(&instance)) == 0)
    {
        if (m_Image != nullptr)
        {
            m_Image->Release();
            m_Image = nullptr;
        }
        if (instance->QueryInterface(
                IID_IBigImage2, reinterpret_cast<void**>(&m_Image)) != 0)
            g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s", __FILE__, __LINE__,
                  "Failed to query IBigImage2 interface.\n");
    }
    else
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s", __FILE__, __LINE__,
              "Failed to create BigImage instance.\n");
    }
    if (instance != nullptr)
    {
        instance->Release();
        instance = nullptr;
    }
}

// Retail: 0x0057a610
CDeviceTRC* CBaseRichTextWin::GetDeviceTRC()
{
    return &m_Trc;
}

// Retail: 0x0057a620
void CBaseRichTextWin::MarkDirty(bool surface, bool layout)
{
    m_LayoutDirty = m_LayoutDirty || layout;
    if (m_LayoutDirty)
    {
        m_SurfaceDirty = true;
        return;
    }
    m_SurfaceDirty = m_SurfaceDirty || surface;
}

// Retail: 0x0057a680
void CBaseRichTextWin::RebuildLayoutIfDirty()
{
    if (m_Surface.Dc == nullptr || !m_LayoutDirty)
        return;

    m_Trc.ResetToDefault();
    m_Trc.SetPosV(0);
    m_Trc.SetPosH(0);
    RdlClear(m_LayoutList);
    m_LayoutHeight = m_PixelHeight;
    Relayout();

    if (m_AutoScrollbar)
    {
        if (m_ScrollBarV != nullptr)
        {
            if (m_LayoutHeight <= m_PixelHeight)
            {
                delete m_ScrollBarV;
                m_ScrollBarV = nullptr;
            }
        }
        else if (m_LayoutHeight > m_PixelHeight)
        {
            m_ScrollBarV = CreateScrollBarV();
            if (m_ScrollBarV != nullptr)
                m_ScrollBarV->SetValue((float)m_ScrollY);
        }
    }

    if (m_ScrollBarV != nullptr)
    {
        int const range = m_LayoutHeight > m_PixelHeight ? m_LayoutHeight : m_PixelHeight;
        m_ScrollBarV->SetRange(0.0f, (float)range);
    }

    if (m_KeepScrolledToEnd)
    {
        int const overflow = m_LayoutHeight - m_PixelHeight;
        if (overflow - m_ScrollY <= KEEP_AT_END_SLACK_PIXELS)
        {
            if (m_LayoutHeight > m_PixelHeight)
                SetScrollOrigin(m_ScrollX, overflow);
            else
                SetScrollOrigin(m_ScrollX, 0);
        }
    }

    m_LayoutDirty = false;
}

// Retail: 0x0057b1b0
CRichTextWin::CRichTextWin()
{
    m_SurfaceDirty = false;
    m_LayoutDirty = false;
    m_WordWrap = true;
}

// Retail: 0x0057b260
CRichTextWin::~CRichTextWin()
{
}

// Retail: 0x0057b5a0
bool CRichTextWin::Create(CWin3D* newParent, void* /*Data*/)
{
    bool const result = CWin3D::Create(newParent, nullptr);
    m_WorldRect[3] = 0.0f;
    m_WorldRect[2] = 0.0f;
    m_WorldRect[1] = 0.0f;
    m_WorldRect[0] = 0.0f;
    m_PixelHeight = 0;
    m_PixelWidth = 0;
    m_ScreenRect[3] = 0;
    m_ScreenRect[1] = 0;
    m_ScreenRect[2] = 0;
    m_ScreenRect[0] = 0;
    m_AttachOffset.z = 0.0f;
    m_AttachOffset.y = 0.0f;
    m_AttachOffset.x = 0.0f;
    m_LayoutDirty = true;
    m_SurfaceDirty = true;
    m_NormWidth = DEFAULT_NORM_WIDTH;
    m_NormHeight = DEFAULT_NORM_HEIGHT;
    EnsureSurface();
    RdlClear(m_Content);
    return result;
}

// Retail: 0x0057b530
void CRichTextWin::Update()
{
    m_Content.Update((float)GetClientFrameTimeCapped());
    FeedToolTipIfHovered();
    CWin3D::Update();
}

// Retail: 0x0057b320
bool CRichTextWin::Relayout()
{
    LayoutRichText(m_Trc, m_Content, m_PixelWidth - 2 * TEXT_MARGIN_PIXELS, m_LayoutList,
                   TEXT_MARGIN_PIXELS, 0, false, &m_LayoutHeight,
                   m_WordWrap);
    return true;
}

// Retail: 0x0057b7b0
void CRichTextWin::CreateWithText(CWin3D* newParent, wchar_t const* text, float width,
                                 float height)
{
    Create(newParent, nullptr);
    m_NormWidth = width;
    m_NormHeight = height;
    CTextNode empty;
    RdlAppendClone(m_Content, empty);
    CRDLNode* const back = m_Content.GetNodeList()->Prev->Node;
    static_cast<CTextNode*>(back)->SetText(text, -1);
}

// Retail: 0x0057b370
void CRichTextWin::ClearContent()
{
    if (m_Content.GetCount() == 0)
        return;
    RdlClear(m_Content);
    m_LayoutDirty = true;
    m_SurfaceDirty = true;
}

// Retail: 0x0057b3e0
void CRichTextWin::AppendContent(RenderDisplayList const& source)
{
    if (source.GetCount() == 0)
        return;
    RdlListNode* const sentinel = source.GetNodeList();
    for (RdlListNode* cell = sentinel->Next; cell != sentinel; cell = cell->Next)
    {
        RdlAppendNode(m_Content, cell->Node->Clone());
    }
    m_LayoutDirty = true;
    m_SurfaceDirty = true;
}

// Retail: 0x0057b470
void CRichTextWin::AppendNode(CRDLNode const& node)
{
    RdlAppendClone(m_Content, node);
    m_LayoutDirty = true;
    m_SurfaceDirty = true;
}

void CRichTextWin::AppendStyle(unsigned short style)
{
    CStyleNode const node(style);
    AppendNode(node);
}

void CRichTextWin::AppendJustify(TextJustify justify)
{
    CJustifyNode const node(justify);
    AppendNode(node);
}

void CRichTextWin::AppendImage(CTextRenderContext::CTextImage* image)
{
    CImageNode const node(image);
    AppendNode(node);
}

void CRichTextWin::AppendParagraph()
{
    CParagraphNode const node;
    AppendNode(node);
}

void CRichTextWin::AppendReference(RenderDisplayList& list)
{
    CRDLRefNode const node(list);
    AppendNode(node);
}

// Retail: 0x0057b520
void CRichTextWin::SetLayoutFlag(bool wordWrap)
{
    m_WordWrap = wordWrap;
}

namespace
{
    TextRenderAttributes const RICH_EDIT_DEFAULT_ATTR = {0xffffff00};
} // namespace

// Retail: 0x0057b8d0
CRichTextEditWin::CRichTextEditWin()
    : m_Caret(0)
    , m_SelectionStart(0)
    , m_SelectionEnd(0)
    , m_CaretVisible(true)
    , m_CaretTimer(CARET_BLINK_SECONDS)
    , m_CaretPeriod(CARET_BLINK_SECONDS)
    , m_CaretHeightScale(1.0f)
    , m_Editable(true)
    , m_CurrentAttr(RICH_EDIT_DEFAULT_ATTR)
    , m_FormatMask(-1)
    , m_FixedStyleFlag(false)
    , m_PasswordMode(false)
    , m_CaseMode(RICH_CASE_KEEP)
    , m_MaxLength(0)
    , m_ReplacementChar(L'_')
    , m_FilterIsAllowList(false)
    , m_IMEEnabled(true)
    , m_IMEBox(nullptr)
{
    m_CaretColor = {0xff, 0xff, 0xff, 0xff};

    if (IMEFocus::GetSingleton() != nullptr)
        m_IMEBox = new CFLIMEInputBox(this);
}

// Retail: 0x0057bbf0
CRichTextEditWin::~CRichTextEditWin()
{
    delete m_IMEBox;
}

// Retail: 0x0057c360
void CRichTextEditWin::Update()
{
    m_Content.Update((float)GetClientFrameTimeCapped());
    FeedToolTipIfHovered();
    CWin3D::Update();

    m_CaretTimer -= (float)GetClientFrameTimeCapped();
    if (m_CaretTimer > 0.0f)
        return;
    m_CaretVisible = !m_CaretVisible;
    while (m_CaretTimer < 0.0f)
        m_CaretTimer += m_CaretPeriod;
}

// Retail: 0x0057c440
void CRichTextEditWin::Draw()
{
    CBaseRichTextWin::Draw();

    if (m_IMEBox != nullptr)
        UpdateIMEBox();

    if (!HasFlag(WIN3D_VISIBLE))
        return;
    if (HUDGetInputFocus() != this)
        return;
    if (!m_CaretVisible)
        return;

    Win3DSetDepthWrite(false);
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DDisable(WIN3D_CULL_FACE);
    Win3DDisable(WIN3D_BLEND);
    Win3DPushProjection();
    Win3DSetOrtho2D();

    DrawCaret();

    Win3DPopProjection();
    Win3DEnable(WIN3D_DEPTH_TEST);
    Win3DSetDepthWrite(true);
}

void CRichTextEditWin::UpdateIMEBox()
{
    RECT rect;
    rect.left = m_ScreenRect[0];
    rect.top = m_ScreenRect[1];
    rect.right = m_ScreenRect[2];
    rect.bottom = m_ScreenRect[3];
    int bufferSize = m_MaxLength;
    if (!(bufferSize > 0))
        bufferSize = IME_DEFAULT_INPUT_CHARS;
    m_IMEBox->SetInputBufferSize((DWORD)bufferSize);
    m_IMEBox->Resize(&rect);
}

void CRichTextEditWin::DrawCaret()
{
    m_Trc.ResetToDefault();
    m_Trc.SetPosV(0);
    m_Trc.SetPosH(0);
    float posH = 0.0f;
    float posV = 0.0f;
    float caretHeight = 0.0f;
    int const index = m_Prefix.GetElementCount() + m_Caret;
    if (!m_LayoutList.GetElementPos(m_Trc, index, posH, posV, caretHeight))
        return;

    // Stays 0 for a mode that SetAlignMode does not know.
    int offsetV = 0;
    switch (m_AlignMode)
    {
    case RICH_ALIGN_SCROLL:
        offsetV = m_ScrollY;
        break;
    case RICH_ALIGN_TOP:
        offsetV = 0;
        break;
    case RICH_ALIGN_MIDDLE:
        offsetV = -((m_PixelHeight - m_LayoutHeight) / 2);
        break;
    case RICH_ALIGN_BOTTOM:
        offsetV = m_LayoutHeight - m_PixelHeight;
        break;
    default:
        break;
    }

    posH -= m_ScrollX;
    caretHeight = caretHeight * m_CaretHeightScale - CARET_INSET_PIXELS * 2.0f;
    posV += CARET_INSET_PIXELS - offsetV;

    if (posH < 0.0f || posH >= m_PixelWidth || posV >= m_PixelHeight || posV <= -caretHeight)
        return;

    if (posV < 0.0f)
    {
        caretHeight += posV;
        posV = 0.0f;
    }
    caretHeight = std::min<float>(caretHeight, m_PixelHeight - posV);

    posH += m_ScreenRect[0];
    posV += m_ScreenRect[1];

    Win3DColor4Ubv(m_CaretColor);
    Win3DDisable(WIN3D_TEXTURE2D);
    Win3DBegin(WIN3D_LINES);
    Win3DVertex3f(posH, posV, 0.0f);
    Win3DVertex3f(posH, posV + caretHeight, 0.0f);
    Win3DEnd();
}

// Retail: 0x0057d1d0
bool CRichTextEditWin::MouseEvent(Win3DMouseEvent const* event)
{
    CWin3D* const up = m_Parent;
    if (up != nullptr)
        return up->MouseEvent(event);
    return CWinControl::MouseEvent(event);
}

// Retail: 0x0057c330
void CRichTextEditWin::CreateSized(CWin3D* newParent, float width, float height)
{
    Create(newParent, nullptr);
    m_NormWidth = width;
    m_NormHeight = height;
}

bool CRichTextEditWin::AllowsFormatKey(HUDCmdRecord const* record, unsigned attributes) const
{
    return !m_FixedStyleFlag && (m_FormatMask & attributes) != 0 &&
           (record->Modifiers & CONTROL_MODIFIER_MASK) != 0;
}

// Enter and Escape reach the input method first, then the parent.
// Retail: 0x0057c9b0
bool CRichTextEditWin::OnKeyDown(HUDCmdRecord const* record)
{
    if (!HasFlag(WIN3D_ACTIVE))
        return false;

    bool result = false;
    if (!record->KeyDown)
        return result;

    if (m_SelectionStart == m_SelectionEnd)
    {
        unsigned const key = record->Key;
        if ((record->Modifiers & CONTROL_MODIFIER_MASK) != 0 && m_IMEBox == nullptr &&
            EditByWord(key))
            return true;

        result = true;
        switch (key)
        {
        case VK_BACK:
            if (m_Caret > 0)
            {
                SetCaret(m_Caret - 1);
                int const at = ClampedCellIndex(m_Caret);
                m_Cells.erase(m_Cells.begin() + at);
                RebuildDisplay();
            }
            break;
        case VK_TAB:
        case VK_INSERT:
            // Not used by the text, so that the parent can use them.
            if (m_IMEBox != nullptr)
                return false;
            result = false;
            break;
        case VK_RETURN:
            if (m_IMEBox != nullptr)
                m_IMEBox->HandleKey(key);
            if (m_Parent != nullptr)
                m_Parent->ProcessMessage(WIN_MSG_ENTER, (unsigned)reinterpret_cast<uintptr_t>(this), 0);
            return true;
        case VK_ESCAPE:
            if (m_IMEBox != nullptr)
                m_IMEBox->HandleKey(key);
            if (m_Parent != nullptr)
                m_Parent->ProcessMessage(WIN_MSG_ESCAPE, (unsigned)reinterpret_cast<uintptr_t>(this), 0);
            return true;
        case VK_END:
            if (m_IMEBox != nullptr)
                return false;
            SetCaret((int)m_Cells.size());
            break;
        case VK_HOME:
            if (m_IMEBox != nullptr)
                return false;
            SetCaret(0);
            break;
        case VK_LEFT:
            if (m_IMEBox != nullptr)
                return false;
            SetCaret(m_Caret - 1);
            break;
        case VK_RIGHT:
            if (m_IMEBox != nullptr)
                return false;
            SetCaret(m_Caret + 1);
            break;
        case VK_DELETE:
            if (!m_Cells.empty())
            {
                int const at = ClampedCellIndex(m_Caret);
                if (at != (int)m_Cells.size())
                {
                    m_Cells.erase(m_Cells.begin() + at);
                    SetCaret(m_Caret);
                    RebuildDisplay();
                }
            }
            break;
        case 'B':
            if (AllowsFormatKey(record, TEXT_ATTR_BOLD))
                m_CurrentAttr.Packed ^= TEXT_ATTR_BOLD;
            else
                result = false;
            break;
        case 'I':
            if (AllowsFormatKey(record, TEXT_ATTR_ITALIC))
                m_CurrentAttr.Packed ^= TEXT_ATTR_ITALIC;
            else
                result = false;
            break;
        case 'U':
            if (AllowsFormatKey(record, TEXT_ATTR_UNDERLINE))
                m_CurrentAttr.Packed ^= TEXT_ATTR_UNDERLINE;
            else
                result = false;
            break;
        case VK_ADD:
            if (AllowsFormatKey(record, TEXT_ATTR_FONT_MASK))
            {
                unsigned char const low = (unsigned char)(m_CurrentAttr.Packed & 0xff);
                if ((low & TEXT_ATTR_FONT_MASK) < TEXT_ATTR_FONT_MASK)
                {
                    unsigned char const newLow =
                        (unsigned char)((((low & TEXT_ATTR_FONT_MASK) + FONT_STYLE_STEP) & 0xffu) ^ (low & TEXT_ATTR_STYLE_MASK));
                    m_CurrentAttr.Packed = (m_CurrentAttr.Packed & ~0xffu) | newLow;
                }
            }
            else
            {
                result = false;
            }
            break;
        case VK_SUBTRACT:
            // The subtraction sets the low three bits; the xor puts the old ones back.
            if (AllowsFormatKey(record, TEXT_ATTR_FONT_MASK))
            {
                unsigned char const low = (unsigned char)(m_CurrentAttr.Packed & 0xff);
                if ((low & TEXT_ATTR_FONT_MASK) != 0)
                {
                    unsigned char const newLow = (unsigned char)(
                        (((low & TEXT_ATTR_FONT_MASK) - 1) & 0xffu) ^ ((unsigned)(~low) & TEXT_ATTR_STYLE_MASK));
                    m_CurrentAttr.Packed = (m_CurrentAttr.Packed & ~0xffu) | newLow;
                }
            }
            else
            {
                result = false;
            }
            break;
        default:
            // Copying and pasting leave the key to others too.
            if ((record->Modifiers & CONTROL_MODIFIER_MASK) != 0)
            {
                if (key == 'C')
                    CopyToClipboard();
                else if (key == 'V')
                    PasteFromClipboard();
            }
            result = false;
            break;
        }
    }

    if (m_IMEBox != nullptr)
        m_IMEBox->HandleKey(record->Key);
    return result;
}

// Control characters are taken but not inserted. The input method also gets a character that did
// not fit.
// Retail: 0x0057ceb0
bool CRichTextEditWin::OnChar(HUDCmdRecord const* record)
{
    if (!HasFlag(WIN3D_ACTIVE))
        return false;

    unsigned ch = (unsigned short)record->WParam;
    if (iswcntrl((wint_t)ch))
        return true;

    InsertTypedChar(ch);

    if (m_IMEBox != nullptr)
        m_IMEBox->HandleMultiByteChar((char)(ch & 0xff));
    return true;
}

namespace
{
    bool IsWordChar(wchar_t ch)
    {
        return iswalnum((wint_t)ch) != 0 || ch == L'_';
    }
} // namespace

int CRichTextEditWin::PreviousWordStart(int position) const
{
    while (position > 0 && !IsWordChar(m_Cells[position - 1].Ch))
        --position;
    while (position > 0 && IsWordChar(m_Cells[position - 1].Ch))
        --position;
    return position;
}

int CRichTextEditWin::NextWordStart(int position) const
{
    int const count = (int)m_Cells.size();
    while (position < count && IsWordChar(m_Cells[position].Ch))
        ++position;
    while (position < count && !IsWordChar(m_Cells[position].Ch))
        ++position;
    return position;
}

void CRichTextEditWin::EraseCells(int first, int last)
{
    if (first < last)
        m_Cells.erase(m_Cells.begin() + first, m_Cells.begin() + last);
    SetCaret(first);
    RebuildDisplay();
}

bool CRichTextEditWin::EditByWord(unsigned key)
{
    int const caret = ClampedCellIndex(m_Caret);
    switch (key)
    {
    case VK_LEFT:
        SetCaret(PreviousWordStart(caret));
        return true;
    case VK_RIGHT:
        SetCaret(NextWordStart(caret));
        return true;
    case VK_BACK:
        EraseCells(PreviousWordStart(caret), caret);
        return true;
    case VK_DELETE:
        EraseCells(caret, NextWordStart(caret));
        return true;
    default:
        return false;
    }
}

void CRichTextEditWin::InsertTypedChar(unsigned ch)
{
    if (m_CaseMode == RICH_CASE_UPPER)
        ch = towupper((wint_t)ch);
    else if (m_CaseMode == RICH_CASE_LOWER)
        ch = towlower((wint_t)ch);

    // An allow list replaces the characters it does not hold, a deny list those it does.
    wchar_t const lookup = (wchar_t)(ch & 0xffff);
    bool const inSet = m_FilterChars.find(lookup) != m_FilterChars.end();
    if (m_FilterIsAllowList ? !inSet : inSet)
        ch = (ch & 0xffff0000) | (unsigned short)m_ReplacementChar;

    if (m_SelectionStart == m_SelectionEnd &&
        !(m_MaxLength != 0 && (unsigned)m_Cells.size() >= (unsigned)m_MaxLength))
    {
        RichEditCell cell;
        cell.Ch = (wchar_t)(ch & 0xffff);
        cell.Attr = m_CurrentAttr;
        int const at = ClampedCellIndex(m_Caret);
        m_Cells.insert(m_Cells.begin() + at, cell);
        SetCaret(m_Caret + 1);
        RebuildDisplay();
    }
}

void CRichTextEditWin::PasteFromClipboard()
{
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT) || !OpenClipboard(nullptr))
        return;
    HANDLE const data = GetClipboardData(CF_UNICODETEXT);
    wchar_t const* const text = data != nullptr ? static_cast<wchar_t const*>(GlobalLock(data)) : nullptr;
    if (text != nullptr)
    {
        for (int index = 0; text[index] != L'\0'; ++index)
        {
            if (m_MaxLength != 0 && (unsigned)m_Cells.size() >= (unsigned)m_MaxLength)
                break;
            unsigned const ch = (unsigned short)text[index];
            if (!iswcntrl((wint_t)ch))
                InsertTypedChar(ch);
        }
        GlobalUnlock(data);
    }
    CloseClipboard();
}

void CRichTextEditWin::CopyToClipboard() const
{
    if (m_PasswordMode || m_Cells.empty() || !OpenClipboard(nullptr))
        return;
    size_t const length = m_Cells.size();
    HGLOBAL const data = EmptyClipboard() ? GlobalAlloc(GMEM_MOVEABLE, (length + 1) * sizeof(wchar_t)) : nullptr;
    wchar_t* const text = data != nullptr ? static_cast<wchar_t*>(GlobalLock(data)) : nullptr;
    if (text != nullptr)
    {
        for (size_t index = 0; index < length; ++index)
            text[index] = m_Cells[index].Ch;
        text[length] = L'\0';
        GlobalUnlock(data);
        // The clipboard owns the memory after a successful call.
        if (SetClipboardData(CF_UNICODETEXT, data) == nullptr)
            GlobalFree(data);
    }
    else if (data != nullptr)
    {
        GlobalFree(data);
    }
    CloseClipboard();
}

// Retail: 0x00401e90
void CRichTextEditWin::OnActivated()
{
}

// Retail: 0x00401e90
void CRichTextEditWin::OnDeactivating()
{
}

// Retail: 0x0057c930
bool CRichTextEditWin::OnEvent(unsigned msgID)
{
    if (msgID == USER_KEY)
        return OnKeyDown(HUDCommandRecord());
    if (msgID == USER_CHAR)
        return OnChar(HUDCommandRecord());
    if (msgID == USER_CANCEL)
    {
        // USER_CANCEL from the keyboard is posted again, for the windows behind this one.
        if (HUDCommandRecord()->WindowMessage != 0)
        {
            HUDPostCommand(USER_CANCEL, false);
            return true;
        }
    }
    return false;
}

// Retail: 0x0057bdb0
void CRichTextEditWin::SetMaxLength(int maxChars)
{
    if (maxChars >= 0)
        m_MaxLength = maxChars;
}

// Retail: 0x0057bdd0
void CRichTextEditWin::SetFixedStyle(bool fixed)
{
    bool const changed = fixed != m_FixedStyleFlag;
    m_FixedStyleFlag = fixed;
    if (changed)
        RebuildDisplay();
}

// Retail: 0x0057be00
void CRichTextEditWin::SetPasswordMode(bool password)
{
    bool const changed = password != m_PasswordMode;
    m_PasswordMode = password;
    if (changed)
        RebuildDisplay();
}

// Creating the input box clears the text.
// Retail: 0x0057be30
void CRichTextEditWin::SetIMEEnabled(bool enabled)
{
    m_IMEEnabled = enabled;
    if (enabled)
    {
        // ClearText creates the input box a second time.
        if (m_IMEBox != nullptr)
            return;
        if (IMEFocus::GetSingleton() == nullptr)
            return;
        m_IMEBox = new CFLIMEInputBox(this);
        ClearText();
        return;
    }
    if (m_IMEBox != nullptr)
    {
        delete m_IMEBox;
        m_IMEBox = nullptr;
    }
}

// A read-only window with the input focus also gets USER_CANCEL.
// Retail: 0x0057bfa0
void CRichTextEditWin::SetEditable(bool newEditable)
{
    if (m_Editable == newEditable)
        return;
    m_Editable = newEditable;
    if (HUDGetInputFocus() != this)
        return;
    if (m_Editable)
        UnregisterEvent(USER_CANCEL);
    else
        RegisterEvent(USER_CANCEL);
}

// Retail: 0x0057bff0
void CRichTextEditWin::ClearText()
{
    // The input box keeps its own copy of the text, so a new one is made.
    m_Cells.clear();
    m_SelectionEnd = 0;
    m_SelectionStart = 0;
    m_Caret = 0;
    RebuildDisplay();
    if (m_IMEBox != nullptr)
    {
        delete m_IMEBox;
        m_IMEBox = new CFLIMEInputBox(this);
    }
}

// Retail: 0x0057c0e0
void CRichTextEditWin::SetText(wchar_t const* text, TextRenderAttributes const* attr)
{
    m_Cells.clear();
    TextRenderAttributes const runAttr = (attr != nullptr) ? *attr : m_CurrentAttr;

    wchar_t const* p = text;
    while (*p != L'\0')
    {
        if (m_MaxLength != 0 && (unsigned)m_Cells.size() >= (unsigned)m_MaxLength)
            break;
        wchar_t ch;
        if (m_CaseMode == RICH_CASE_KEEP)
            ch = *p;
        else if (m_CaseMode == RICH_CASE_UPPER)
            ch = (wchar_t)towupper((wint_t)(*p));
        else
            ch = (wchar_t)towlower((wint_t)(*p));
        bool const inSet = m_FilterChars.find(ch) != m_FilterChars.end();
        if (m_FilterIsAllowList ? !inSet : inSet)
            ch = m_ReplacementChar;
        RichEditCell cell;
        cell.Ch = ch;
        cell.Attr = runAttr;
        m_Cells.push_back(cell);
        ++p;
    }

    int const count = (int)m_Cells.size();
    m_SelectionEnd = count;
    m_SelectionStart = count;
    m_Caret = count;
    RebuildDisplay();
}

// Retail: 0x0057c2c0
int CRichTextEditWin::GetText(wchar_t* buffer, int maxChars)
{
    int const count = (int)m_Cells.size();

    if (maxChars <= 0)
        return count;

    int limit = count;
    if (limit > maxChars - 1)
        limit = maxChars - 1;
    int index = 0;
    while (index < limit)
    {
        buffer[index] = m_Cells[index].Ch;
        ++index;
    }
    buffer[index] = L'\0';
    return index + 1;
}

// Notifies the derived class last.
// Retail: 0x0057c750
void CRichTextEditWin::Activate()
{
    ShowAndActivate();
    HUDPushInputFocus(this);
    RegisterEvent(USER_KEY);
    RegisterEvent(USER_CHAR);
    if (m_Editable)
        UnregisterEvent(USER_CANCEL);
    else
        RegisterEvent(USER_CANCEL);
    if (m_IMEBox != nullptr)
    {
        IMEFocus* const focus = IMEFocus::GetSingleton();
        if (focus != nullptr)
            focus->SetFocus(m_IMEBox, false);
    }
    OnActivated();
}

// Notifies the derived class first.
// Retail: 0x0057c7d0
void CRichTextEditWin::Deactivate(bool hide)
{
    OnDeactivating();
    UnregisterEvent(USER_KEY);
    UnregisterEvent(USER_CHAR);
    UnregisterEvent(USER_CANCEL);
    HUDPopInputFocus(this);
    if (hide)
        HideAndDeactivate();
    if (m_IMEEnabled)
    {
        IMEFocus* const focus = IMEFocus::GetSingleton();
        if (focus != nullptr)
            focus->SetFocus(nullptr, false);
    }
}

// Retail: 0x0057c840
void CRichTextEditWin::SetCaseMode(RichTextCase mode)
{
    m_CaseMode = mode;
}

// Retail: 0x0057c850
void CRichTextEditWin::SetFilterIsAllowList(bool allowList)
{
    m_FilterIsAllowList = allowList;
}

// Retail: 0x0057c860
void CRichTextEditWin::AddFilterChars(wchar_t const* chars, int count)
{
    if (chars == nullptr || count == 0)
        return;
    wchar_t const* p = chars + count;
    int remaining = count;
    do
    {
        --p;
        m_FilterChars.insert(*p);
        --remaining;
    } while (remaining != 0);
}

// Retail: 0x0057c920
void CRichTextEditWin::SetReplacementChar(wchar_t ch)
{
    m_ReplacementChar = ch;
}

// One node per run of characters with the same attributes, or one style for all.
// Retail: 0x0057d330
void CRichTextEditWin::RebuildDisplay()
{
    if (m_Content.GetCount() != 0)
    {
        RdlClear(m_Content);
        MarkDirty(true, true);
    }

    {
        CRDLRefNode const ref(m_Prefix);
        RdlAppendClone(m_Content, ref);
        MarkDirty(true, true);
    }
    {
        CRDLRefNode const ref(m_TextDisplay);
        RdlAppendClone(m_Content, ref);
        MarkDirty(true, true);
    }

    RdlClear(m_TextDisplay);
    if (m_Cells.empty())
        return;

    TextRenderAttributes runAttr = m_Cells[0].Attr;
    if (m_FixedStyleFlag)
    {
        CRDLRefNode const ref(m_FixedStyle);
        RdlAppendClone(m_TextDisplay, ref);
    }
    else
    {
        CTRANode const node(runAttr, TRA_MASK_ALL, 0);
        RdlAppendClone(m_TextDisplay, node);
    }

    int start = 0;
    if (!m_FixedStyleFlag)
    {
        int index = 0;
        while ((unsigned)index < (unsigned)m_Cells.size())
        {
            if (m_Cells[index].Attr.Packed != runAttr.Packed)
            {
                AppendTextRun(start, index - start);
                runAttr = m_Cells[index].Attr;
                CTRANode const node(runAttr, TRA_MASK_ALL, 0);
                RdlAppendClone(m_TextDisplay, node);
                start = index;
            }
            ++index;
        }
    }

    if ((unsigned)start < (unsigned)m_Cells.size())
        AppendTextRun(start, (int)m_Cells.size() - start);
}

// Retail: 0x0057d6a0
void CRichTextEditWin::SetCaret(int position)
{
    m_Caret = position;
    if (position < 0)
    {
        m_Caret = 0;
    }
    else if ((unsigned)position > (unsigned)m_Cells.size())
    {
        m_Caret = (int)m_Cells.size();
    }

    if (m_Cells.empty())
        return;
    int const count = (int)m_Cells.size();
    if (m_Caret == count)
        m_CurrentAttr = m_Cells[count - 1].Attr;
    else if (m_Caret > 0)
        m_CurrentAttr = m_Cells[m_Caret - 1].Attr;
    else
        m_CurrentAttr = m_Cells[0].Attr;
}

// Retail: 0x0057d1f0
void CRichTextEditWin::AppendTextRun(int start, int count)
{
    if (count <= 0)
        return;
    std::vector<wchar_t> buffer((size_t)count + 1);
    if (m_PasswordMode)
    {
        int index = 0;
        while (index < count)
        {
            buffer[index] = L'*';
            ++index;
        }
    }
    else
    {
        int index = 0;
        while (index < count)
        {
            buffer[index] = m_Cells[start + index].Ch;
            ++index;
        }
    }
    buffer[count] = L'\0';
    CTextNode const node(buffer.data(), -1);
    RdlAppendClone(m_TextDisplay, node);
}

int CRichTextEditWin::ClampedCellIndex(int position) const
{
    int const count = (int)m_Cells.size();
    int index = 0;
    int remaining = position;
    while (index != count && remaining > 0)
    {
        ++index;
        --remaining;
    }
    return index;
}

CWinfactory<CRichTextWin> g_RichTextWinFactory("RichTextWin");

CWinfactory<CRichTextEditWin> g_RichTextEditWinFactory("RichTextEditWin");
