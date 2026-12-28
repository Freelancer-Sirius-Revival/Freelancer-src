// The windows with formatted text: layout and drawing.
//
// Retail: freelancer.exe, Client\Interface\RichDisplay.cpp.

#include "RichDisplay.h"

#include "Core/FrameTimer.h"
#include "Common/Fonts/IDsRdl.h"
#include "Render/PixelFormat.h"
#include "Common/Graphics/ScreenQuadState.h"
#include "Space/HUD/WidescreenHUDShiftScope.h"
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

namespace
{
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
    m_ScrollBarV = nullptr;
    m_ScrollFollower = nullptr;
    m_ScrollLeader = nullptr;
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
    m_AttachOffset = {0.0f, 0.0f, 0.0f};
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
    Vector moved = m_AttachOffset + *newPosition;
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
    m_AttachOffset = {0.0f, 0.0f, 0.0f};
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
    ToolTipHoverInfo const* const info = GetToolTipHoverInfo();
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
bool CBaseRichTextWin::ProcessMessage(unsigned msg, unsigned scrollBar, unsigned extra)
{
    if (msg == WIN_MSG_SCROLL && scrollBar == (unsigned)reinterpret_cast<uintptr_t>(m_ScrollBarV))
    {
        SetScrollOrigin(m_ScrollX, (int)m_ScrollBarV->GetValue());
        return true;
    }
    return CWinControl::ProcessMessage(msg, scrollBar, extra);
}

// Decomp-only.
bool CBaseRichTextWin::MouseWheelEvent(int value)
{
    if (m_ScrollLeader == nullptr || m_ScrollLeader->m_ScrollBarV == nullptr)
        return CWinControl::MouseWheelEvent(value);
    m_ScrollLeader->m_ScrollBarV->ScrollByWheel(Win3DWheelLines(value));
    return true;
}

// Retail: 0x0057ebb0
intptr_t CBaseRichTextWin::SetProperty(int msg, uintptr_t value, uintptr_t extra)
{
    if (msg != WIN_PROP_OFFSET)
        return CWinControl::SetProperty(msg, value, extra);
    SetAttachOffset(reinterpret_cast<Vector const*>(value));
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
    if (m_ScrollFollower != nullptr)
        m_ScrollFollower->SetScrollOrigin(m_ScrollFollower->m_ScrollX, m_ScrollY);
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

// Decomp-only.
void CBaseRichTextWin::SetScrollFollower(CBaseRichTextWin* follower)
{
    m_ScrollFollower = follower;
    follower->m_ScrollLeader = this;
}

// Decomp-only.
int CBaseRichTextWin::GetScrollHeight() const
{
    if (m_ScrollFollower == nullptr)
        return m_LayoutHeight;
    return std::max<int>(m_LayoutHeight, m_ScrollFollower->m_LayoutHeight);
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
    payload.RangeMax = (float)std::max<int>(GetScrollHeight(), m_PixelHeight);
    payload.Page = (float)m_PixelHeight;
    payload.Step = (float)(m_PixelHeight / SCROLL_STEPS_PER_PAGE);
    payload.Horizontal = false;

    char name[0x20];
    FormatToBuffer(name, "ScrollV_%d", s_ScrollVSerial);
    ++s_ScrollVSerial;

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
float CBaseRichTextWin::GetScrollBarGap() const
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

    // Decomp-only: the projection leaves out the camera, so the shift of a window at the edge of a
    // wide screen is applied here (WidescreenHUDShiftScope.h).
    Transform shifted = Placement;
    WidescreenHUDShearModelview(&Placement, &shifted);

    // Double precision: the pixel edges are truncated from these sums.
    Vector const corner0 = {0.0f, 0.0f, 0.0f};
    Vector const world0 = TransformPoint(xform, corner0);
    Vector const view0 = TransformPoint(shifted, corner0);
    float clip0[4];
    for (int row = 0; row < 4; ++row)
        clip0[row] = (float)((double)m[row * 4 + 2] * view0.z + m[row * 4 + 1] * view0.y +
                             m[row * 4 + 0] * view0.x + m[row * 4 + 3]);
    if (clip0[3] == 0.0f)
        return;
    double const invW0 = 1.0 / clip0[3];
    float const ndcX0 = (float)(clip0[0] * invW0);
    float const ndcY0 = (float)(invW0 * clip0[1]);

    Vector const corner1 = {m_NormWidth, -m_NormHeight, 0.0f};
    Vector const world1 = TransformPoint(xform, corner1);
    Vector const view1 = TransformPoint(shifted, corner1);
    float clip1[4];
    for (int row = 0; row < 4; ++row)
        clip1[row] = (float)((double)m[row * 4 + 2] * view1.z + m[row * 4 + 1] * view1.y +
                             m[row * 4 + 0] * view1.x + m[row * 4 + 3]);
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

    unsigned long pixelFormat = (unsigned long)PixelFormatFromD3D(0);
    unsigned long textureFormat = (unsigned long)PixelFormatFromD3D(0);
    PixelFormatFind(&pixelFormat, SURFACE_BITS_PER_PIXEL, 5, 5, 5, 1);
    PixelFormatFind(&textureFormat, SURFACE_BITS_PER_PIXEL, 5, 5, 5, 1);
    BigImageDesc desc;
    desc.Size = sizeof(desc);
    desc.InterfaceName = "BigImage";
    desc.Pipeline = DALib::g_Pipeline;
    desc.ImageSource = nullptr;
    desc.TextureFormat = &textureFormat;
    desc.PixelFormat = &pixelFormat;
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
    m_LayoutList.Clear();
    m_LayoutHeight = m_PixelHeight;
    Relayout();
    if (m_ScrollFollower != nullptr)
        m_ScrollFollower->RebuildLayoutIfDirty();
    if (m_ScrollLeader != nullptr)
        m_ScrollLeader->MarkDirty(false, true);

    int const scrollHeight = GetScrollHeight();
    if (m_AutoScrollbar)
    {
        if (m_ScrollBarV != nullptr)
        {
            if (scrollHeight <= m_PixelHeight)
            {
                delete m_ScrollBarV;
                m_ScrollBarV = nullptr;
            }
        }
        else if (scrollHeight > m_PixelHeight)
        {
            m_ScrollBarV = CreateScrollBarV();
            if (m_ScrollBarV != nullptr)
                m_ScrollBarV->SetValue((float)m_ScrollY);
        }
    }

    if (m_ScrollBarV != nullptr)
        m_ScrollBarV->SetRange(0.0f, (float)std::max<int>(scrollHeight, m_PixelHeight));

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
    m_AttachOffset = {0.0f, 0.0f, 0.0f};
    m_LayoutDirty = true;
    m_SurfaceDirty = true;
    m_NormWidth = DEFAULT_NORM_WIDTH;
    m_NormHeight = DEFAULT_NORM_HEIGHT;
    EnsureSurface();
    m_Content.Clear();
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
    m_Content.Append(CTextNode(text, -1));
}

// Retail: 0x0057b370
void CRichTextWin::ClearContent()
{
    if (m_Content.GetCount() == 0)
        return;
    m_Content.Clear();
    m_LayoutDirty = true;
    m_SurfaceDirty = true;
}

// Retail: 0x0057b3e0
void CRichTextWin::AppendContent(RenderDisplayList const& source)
{
    if (source.GetCount() == 0)
        return;
    m_Content.Append(source);
    m_LayoutDirty = true;
    m_SurfaceDirty = true;
}

// Retail: 0x0057b470
void CRichTextWin::AppendNode(CRDLNode const& node)
{
    m_Content.Append(node);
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

void CRichTextWin::AppendImage(CTextRenderContext::CTextImage const* image)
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
    CWinfactory<CRichTextWin> s_RichTextWinFactory("RichTextWin");
} // namespace
