// CUIScroll and CUICycle: drawing, mouse handling and value changes of the PAGE_*.page scrollbar
// and cycle widgets. Declared in UIScroll.h.
//
// Retail: freelancer.exe, classes UIScroll and UICycle.

#include "UIScroll.h"

#include "Common/Csys.h"
#include "Core/GameOptions.h"
#include "Core/FrameTimer.h"
#include "Space/HUD/HUDTarget.h"
#include "Interface/Controls/UIPulse.h"
#include "Common/Graphics/ShapeDB.h"
#include "UIPage.h"
#include "UIPageDesc.h"
#include "Common/Graphics/OpenGL.h"
#include "Interface/WinFactory.h"

#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "Render/IRenderPipeline.h"
#include "X86Math/X86Math.h"

#include <string.h>

// Helpers local to this file.
namespace
{
    // CUIScroll's own lazily acquired 3DMathEngine, separate from UIWidgetMathEngine().
    CI3DMathEngine* s_UIScrollMath = nullptr;

    CI3DMathEngine* UIScrollMath()
    {
        return MathEngineCached(s_UIScrollMath);
    }

    // The one-time UITextures.ini load latch in the ctor.
    bool s_ScrollShapesLoaded = false;
    TexShape const* s_ScrollArrowShape = nullptr;
    TexShape const* s_ScrollTopBottomShape = nullptr;
    TexShape const* s_ScrollMidShape = nullptr;

    // g_UIShapeDB.Find: the named shape, or a warning and null.
    // Retail: 0x00595730
    TexShape const* ScrollShapeFind(char const* name)
    {
        return g_UIShapeDB.Find(name, SHAPE_DB_HEADER_LOWER);
    }

    // The thumb placement Relayout shares between both orientations. x87: track is a float,
    // pos stays double.
    void ScrollThumbSpan(float track, float rangeMin, float rangeMax, float value, float page,
                         bool stepMode, double* outPos, float* outThumb)
    {
        // Equal: thumb = whole track, position 0.
        if (rangeMax == rangeMin)
        {
            *outPos = 0.0;
            *outThumb = track;
            return;
        }
        float const range = (float)((double)rangeMax - rangeMin);
        double pos = ((double)value - rangeMin) * track / range;
        float thumb = (float)((double)track * page / range);
        if (thumb < 0.01f)
            thumb = 0.01f;
        if (stepMode)
            thumb = 0.0f;
        // pos is kept when thumb + pos <= track (or unordered).
        if ((double)thumb + pos > (double)track)
            pos = (double)track - thumb;
        *outPos = pos;
        *outThumb = thumb;
    }

    // The thumb's end-cap length along the track.
    float const SCROLL_THUMB_CAP = 0.002f;
    // The auto-repeat delay both MouseEvents arm after an arrow press.
    float const SCROLL_REPEAT_DELAY = 0.3f;
    // UICycle's auto-repeat interval.
    float const CYCLE_REPEAT_INTERVAL = 0.1f;
    // The step-mode track click moves a tenth of the range.
    float const SCROLL_TRACK_STEP_FRACTION = 0.1f;

    // A corner of a textured quad: its position and its texture coordinate.
    struct QuadCorner
    {
        float X;
        float Y;
        float U;
        float V;
    };

    // One textured quad of the thumb at z 0: the shape's texture, then the four corners in
    // drawing order, each texture coordinate before its vertex.
    void DrawTexturedQuad(TexShape const* shape, QuadCorner const& a, QuadCorner const& b,
                          QuadCorner const& c, QuadCorner const& d)
    {
        Win3DBindTexture(shape->GetGPUHandle(0));
        Win3DBegin(WIN3D_QUADS);
        Win3DTexCoord2f(a.U, a.V);
        Win3DVertex3f(a.X, a.Y, 0.0f);
        Win3DTexCoord2f(b.U, b.V);
        Win3DVertex3f(b.X, b.Y, 0.0f);
        Win3DTexCoord2f(c.U, c.V);
        Win3DVertex3f(c.X, c.Y, 0.0f);
        Win3DTexCoord2f(d.U, d.V);
        Win3DVertex3f(d.X, d.Y, 0.0f);
        Win3DEnd();
    }

    // A point inside a part rect: x0 <= x <= x1 and y1 <= y <= y0, false when unordered.
    bool ScrollRectContains(ScrollHitRect const& rect, float x, float y)
    {
        return x >= rect.x0 && x <= rect.x1 && y <= rect.y0 && y >= rect.y1;
    }

    // The control's own box: 0 <= x < width and -height < y <= 0.
    bool ScrollInsideBox(float x, float y, float width, float height)
    {
        if (!(x >= 0.0f))
            return false;
        if (!(x < width))
            return false;
        if (!(y <= 0.0f))
            return false;
        return -height < y;
    }
} // namespace

// Called at WinMain shutdown. The latch itself is left set, as in retail.
// Retail: 0x00595400
void UIScrollClearShapes()
{
    if (s_ScrollShapesLoaded)
        g_UIShapeDB.Clear();
}

// The first scrollbar loads the arrow and thumb textures shared by all instances.
// Retail: 0x00595420
CUIScroll::CUIScroll()
    : m_Active(true)
    , m_CustomColorFlag(false)
    , m_Width(0.0f)
    , m_Height(0.0f)
    , m_ArrowSize(0.0f)
    , m_StepMode(false)
    , m_DragPart(SCROLL_PART_NONE)
    , m_RepeatTimer(0.0f)
    , m_RangeMin(0.0f)
    , m_RangeMax(0.0f)
    , m_Value(0.0f)
    , m_Page(0.0f)
    , m_Step(0.0f)
    , m_Dragging(false)
    , m_DragOffset(0.0f)
    , m_DefaultPage(0.0f)
    , m_Horizontal(false)
{
    memcpy(m_CustomColor, &g_NNPaletteGrey, sizeof(m_CustomColor));
    ScrollHitRect* const rects[5] = { &m_TopArrow, &m_BottomArrow, &m_TrackBefore, &m_TrackAfter,
                                       &m_Thumb };
    for (int index = 0; index < 5; ++index)
    {
        rects[index]->x0 = 0.0f;
        rects[index]->y0 = 0.0f;
        rects[index]->x1 = 0.0f;
        rects[index]->y1 = 0.0f;
        rects[index]->Hot = false;
    }
    TransformSetIdentity(m_InverseLayout);
    m_ScrollOffset = {0.0f, 0.0f, 0.0f};
    m_DefaultPage = m_Page;

    if (!s_ScrollShapesLoaded)
    {
        s_ScrollShapesLoaded = true;
        g_UIShapeDB.Load("Interface\\UI\\UITextures.ini", DALib::g_DataFileSystem);
        s_ScrollArrowShape = ScrollShapeFind("HUD_sliderarrow");
        s_ScrollTopBottomShape = ScrollShapeFind("HUD_slidertextopbottom");
        s_ScrollMidShape = ScrollShapeFind("HUD_slidertexmid");
    }

    unsigned long const idleColor = g_NNPaletteCyan;
    m_ArrowIdleColor = idleColor;
    m_ArrowHotColor = idleColor;
    m_BarIdleColor = idleColor;
    m_BarHotColor = idleColor;

    m_HitRects.reserve(5);
    m_HitRects.push_back(&m_TopArrow);
    m_HitRects.push_back(&m_BottomArrow);
    m_HitRects.push_back(&m_Thumb);
}

// Retail: 0x00595800
CUIScroll::~CUIScroll()
{
}

// Retail: 0x00595f90
void CUIScroll::SetPosition(Vector const* newPosition)
{
    // newPosition + (Offset + m_ScrollOffset), then the inverse into m_InverseLayout. x87: the
    // X and Y sums stay double; Z's sum is rounded to float first.
    double const sumX = (double)Offset.x + m_ScrollOffset.x;
    double const sumY = (double)Offset.y + m_ScrollOffset.y;
    float const sumZ = (float)((double)Offset.z + m_ScrollOffset.z);
    Vector local;
    local.x = (float)(sumX + newPosition->x);
    local.y = (float)((double)newPosition->y + sumY);
    local.z = (float)((double)newPosition->z + sumZ);
    CWinControl::SetPosition(&local);

    Transform inverse;
    float scratch = 0.0f;
    UIScrollMath()->GeneralInverse(inverse, scratch,
                                   Placement);
    m_InverseLayout = inverse;
}

// Retail: 0x00595e90
bool CUIScroll::Create(CWin3D* newParent, void* payload)
{
    bool const result = CWin3D::Create(newParent, nullptr);
    if (payload != nullptr)
    {
        UIPayloadScrollCycle const* desc = static_cast<UIPayloadScrollCycle const*>(payload);
        m_Width = desc->Right;
        m_Height = desc->Bottom;
        m_RangeMin = desc->RangeMin;
        m_RangeMax = desc->RangeMax;
        m_Page = desc->Page;
        m_Step = desc->Step;
        m_Horizontal = desc->Horizontal != 0;
        m_DefaultPage = desc->Page;
    }

    // m_Height when m_Height <= m_Width (or unordered), else m_Width; times 0.2 in double.
    float const shorter = (m_Height > m_Width) ? m_Width : m_Height;
    m_ArrowSize = (float)((double)shorter * 0.2);
    Relayout();
    return result;
}

// Position arrows, thumb and track in local coordinates. Step mode reserves a fixed thumb length.
// Retail: 0x00595840
void CUIScroll::Relayout()
{
    // Step mode shrinks the range by one while the thumb is placed and restores
    // it at the end.
    bool const step = m_StepMode;
    if (m_Horizontal)
    {
        // Arrows at both ends along X.
        float const lead = static_cast<float>((double)m_Height + m_ArrowSize);
        double const tail = (double)m_Width - m_Height - m_ArrowSize;
        double arrows;
        if (step)
        {
            m_RangeMax = static_cast<float>((double)m_RangeMax - 1.0);
            arrows = (double)m_Height * 4.0;
        }
        else
        {
            arrows = (double)m_Height + m_Height;
        }
        float const track = static_cast<float>((m_Width - arrows) -
                                               ((double)m_ArrowSize + m_ArrowSize));
        double pos = 0.0;
        float thumb = 0.0f;
        ScrollThumbSpan(track, m_RangeMin, m_RangeMax, m_Value, m_Page, step, &pos, &thumb);

        if (step)
        {
            m_Thumb.x1 = static_cast<float>((double)m_Height + m_Height + pos + lead);
            m_Thumb.x0 = static_cast<float>(pos + lead);
        }
        else
        {
            m_Thumb.x0 = static_cast<float>(lead + pos);
            m_Thumb.x1 = static_cast<float>(thumb + pos + lead);
        }
        m_Thumb.y0 = 0.0f;
        m_Thumb.y1 = -m_Height;

        m_TopArrow.x0 = 0.0f;
        m_TopArrow.x1 = m_Height;
        m_TopArrow.y0 = 0.0f;
        m_TopArrow.y1 = -m_Height;

        m_BottomArrow.y0 = 0.0f;
        m_BottomArrow.x0 = static_cast<float>((double)m_Width - m_Height);
        m_BottomArrow.x1 = m_Width;
        m_BottomArrow.y1 = -m_Height;

        m_TrackBefore.x0 = lead;
        m_TrackBefore.x1 = m_Thumb.x0;
        m_TrackBefore.y0 = 0.0f;
        m_TrackBefore.y1 = -m_Height;

        m_TrackAfter.y0 = 0.0f;
        m_TrackAfter.x0 = m_Thumb.x1;
        m_TrackAfter.x1 = (float)tail;
        m_TrackAfter.y1 = -m_Height;
    }
    else
    {
        // Arrows at both ends along -Y.
        float const lead = static_cast<float>((double)m_Width + m_ArrowSize);
        double const tail = (double)m_Height - m_Width - m_ArrowSize;
        double arrows;
        if (step)
        {
            m_RangeMax = static_cast<float>((double)m_RangeMax - 1.0);
            arrows = (double)m_Width * 4.0;
        }
        else
        {
            arrows = (double)m_Width + m_Width;
        }
        float const track = static_cast<float>((m_Height - arrows) -
                                               ((double)m_ArrowSize + m_ArrowSize));
        double pos = 0.0;
        float thumb = 0.0f;
        ScrollThumbSpan(track, m_RangeMin, m_RangeMax, m_Value, m_Page, step, &pos, &thumb);

        if (step)
        {
            m_Thumb.x1 = m_Width;
            m_Thumb.y1 = static_cast<float>(-((double)m_Width + m_Width + pos + lead));
            m_Thumb.y0 = static_cast<float>(-(pos + lead));
        }
        else
        {
            m_Thumb.y0 = static_cast<float>(-(pos + lead));
            m_Thumb.x1 = m_Width;
            m_Thumb.y1 = static_cast<float>(-(thumb + pos + lead));
        }
        m_Thumb.x0 = 0.0f;

        m_TopArrow.x0 = 0.0f;
        m_TopArrow.x1 = m_Width;
        m_TopArrow.y0 = 0.0f;
        m_TopArrow.y1 = -m_Width;

        m_BottomArrow.x0 = 0.0f;
        m_BottomArrow.y0 = static_cast<float>(-((double)m_Height - m_Width));
        m_BottomArrow.x1 = m_Width;
        m_BottomArrow.y1 = -m_Height;

        m_TrackBefore.x0 = 0.0f;
        m_TrackBefore.y0 = -lead;
        m_TrackBefore.x1 = m_Width;
        m_TrackBefore.y1 = m_Thumb.y0;

        m_TrackAfter.x0 = 0.0f;
        m_TrackAfter.y0 = m_Thumb.y1;
        m_TrackAfter.x1 = m_Width;
        m_TrackAfter.y1 = static_cast<float>(-tail);
    }

    if (m_StepMode)
        m_RangeMax = static_cast<float>((double)m_RangeMax + 1.0);
}

// Clamp the page before computing the last possible starting value.
// Retail: 0x00595ca0
void CUIScroll::ClampValues()
{
    if (m_RangeMin > m_RangeMax)
        m_RangeMin = m_RangeMax;
    double const span = (double)m_RangeMax - m_RangeMin;
    if (span < m_Page)
    {
        if (m_StepMode)
            m_Page = 1.0f;
        else
            m_Page = (float)span;
    }
    if (m_Page < 0.0f)
        m_Page = 0.0f;
    if (m_Value < m_RangeMin)
        m_Value = m_RangeMin;
    double const last = (double)m_RangeMax - m_Page;
    if (last < m_Value)
        m_Value = (float)last;
}

// Retail: 0x00595d60
void CUIScroll::SetRange(float minimum, float maximum)
{
    m_RangeMin = minimum;
    m_RangeMax = maximum;
    ClampValues();
    Relayout();
}

// Retail: 0x00595d90
void CUIScroll::GetRange(float* outMin, float* outMax) const
{
    *outMin = m_RangeMin;
    *outMax = m_RangeMax;
}

// Retail: 0x00595db0
bool CUIScroll::SetValue(float value)
{
    m_Value = value;
    ClampValues();
    Relayout();
    return true;
}

void CUIScroll::ScrollByWheel(int lines)
{
    float const step = (m_Step > 0.0f) ? m_Step : 1.0f;
    float const before = m_Value;
    m_Value = (float)((double)m_Value + (double)lines * step);
    ClampValues();
    if (m_Value == before)
        return;
    Relayout();
    NotifyParent();
}

// Retail: 0x00595de0
bool CUIScroll::SetPage(float page)
{
    m_Page = page;
    m_DefaultPage = page;
    ClampValues();
    Relayout();
    return true;
}

// Retail: 0x00595e10
bool CUIScroll::SetStep(float step)
{
    m_Step = step;
    ClampValues();
    Relayout();
    return true;
}

// Retail: 0x00595e30
void CUIScroll::SetSize(float width, float height)
{
    m_Width = width;
    m_Height = height;
    if (height > width)
        m_ArrowSize = static_cast<float>((double)width * 0.2);
    else
        m_ArrowSize = static_cast<float>((double)height * 0.2);
    Relayout();
}

// Retail: 0x00595f30
void CUIScroll::SetArrowColors(unsigned long const* idle, unsigned long const* hot)
{
    m_ArrowIdleColor = *idle;
    m_ArrowHotColor = *hot;
}

// Retail: 0x00595f50
void CUIScroll::SetBarColors(unsigned long const* idle, unsigned long const* hot)
{
    m_BarIdleColor = *idle;
    m_BarHotColor = *hot;
}

// Move by the change in offset without recomputing the inverse used by hit tests.
// Retail: 0x005972d0
void CUIScroll::SetScrollOffset(Vector const* offset)
{
    // Old position - old offset + new offset, handed to CWinControl::SetPosition directly
    // (not the virtual call). x87: Z's difference is rounded to float first; X and
    // Y stay double.
    float const oldX = m_ScrollOffset.x;
    float const oldY = m_ScrollOffset.y;
    float const oldZ = m_ScrollOffset.z;
    m_ScrollOffset = *offset;
    float const deltaZ = (float)((double)Placement.translation.z - oldZ);
    Vector moved;
    moved.x = (float)((double)Placement.translation.x - oldX + m_ScrollOffset.x);
    moved.y = (float)((double)Placement.translation.y - oldY + m_ScrollOffset.y);
    moved.z = (float)((double)deltaZ + m_ScrollOffset.z);
    CWinControl::SetPosition(&moved);
}

Vector CUIScroll::RayToLocal(Vector const* ray) const
{
    // The ray scaled onto the z = Placement.translation.z plane (the quotient stays double),
    // then through m_InverseLayout.
    double const scale = (double)Placement.translation.z / ray->z;
    Vector scaled;
    scaled.x = (float)(ray->x * scale);
    scaled.y = (float)(ray->y * scale);
    scaled.z = (float)(ray->z * scale);
    Vector local;
    UIScrollMath()->TransformXform(local, m_InverseLayout, scaled);
    return local;
}

Vector CUIScroll::RayToLocalViaHUD(Vector const* ray) const
{
    // As RayToLocal, but the transform goes through the HUD target's math engine
    // (HUDTransformPoint) rather than this file's.
    double const scale = (double)Placement.translation.z / ray->z;
    Vector scaled;
    scaled.x = (float)(ray->x * scale);
    scaled.y = (float)(ray->y * scale);
    scaled.z = (float)(ray->z * scale);
    Vector local;
    HUDTransformPoint(&m_InverseLayout, &local, &scaled);
    return local;
}

// Send the scroll message first. A parent control also receives the resulting integer value.
void CUIScroll::NotifyParent()
{
    if (m_Parent == nullptr)
        return;
    m_Parent->ProcessMessage(WIN_MSG_SCROLL, (unsigned)reinterpret_cast<uintptr_t>(this), 0);
    CWinControl* const owner = m_Parent->AsWinControl();
    if (owner == nullptr)
        return;
    owner->SetProperty(WIN_NOTIFY_SCROLL_VALUE, reinterpret_cast<uintptr_t>(this),
                       (uintptr_t)(int)m_Value);
}

// A hit also sends a hover notification to the parent control.
// Retail: 0x005971e0
bool CUIScroll::HitTest(Vector const* ray)
{
    Vector const local = RayToLocal(ray);
    if (!ScrollInsideBox(local.x, local.y, m_Width, m_Height))
        return false;
    if (m_Parent != nullptr)
    {
        CWinControl* const owner = m_Parent->AsWinControl();
        if (owner != nullptr)
            owner->SetProperty(WIN_NOTIFY_HOVER, reinterpret_cast<uintptr_t>(AsWinControl()), 0);
    }
    return true;
}

// Retail: 0x00596050
void CUIScroll::Update()
{
    // A dragged thumb stays hot.
    CWin3D::Update();
    Vector ray;
    Win3DGetMouseRay(&ray);
    Vector const local = RayToLocal(&ray);
    for (size_t index = 0; index < m_HitRects.size(); ++index)
    {
        ScrollHitRect* const rect = m_HitRects[index];
        rect->Hot = ScrollRectContains(*rect, local.x, local.y);
    }
    if (m_Dragging)
        m_Thumb.Hot = true;
}

void CUIScroll::BeginDraw()
{
    Win3DBindModelview(nullptr, &Placement);
    DALib::g_Pipeline->SetRenderState(D3DRS_ZENABLE, 0);
    DALib::g_Pipeline->SetRenderState(D3DRS_ZWRITEENABLE, 0);
    DALib::g_Pipeline->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    DALib::g_Pipeline->SetRenderState(D3DRS_LIGHTING, 0);
    DALib::g_Pipeline->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    DALib::g_Pipeline->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    DALib::g_Pipeline->SetRenderState(D3DRS_ALPHABLENDENABLE, 1);
}

// Retail: 0x00596140
void CUIScroll::DrawArrowVertical(ScrollHitRect const* rect, bool draw, bool up)
{
    Win3DBindTexture(s_ScrollArrowShape->GetGPUHandle(0));
    if (draw)
    {
        if (rect->Hot)
        {
            unsigned long pulse = m_BarHotColor;
            NNUIPulseBlendFromARGB(&pulse, pulse);
            Win3DColor4Ubv(reinterpret_cast<unsigned char const*>(&pulse));
        }
        else
        {
            Win3DColor4Ubv(reinterpret_cast<unsigned char const*>(&m_ArrowHotColor));
        }
        Win3DBegin(WIN3D_TRIANGLES);
        float const midX = (float)(((double)rect->x1 + rect->x0) * 0.5);
        if (up)
        {
            Win3DTexCoord2f(1.0f, 1.0f);
            Win3DVertex3f(rect->x1, rect->y1, 0.0f);
            Win3DTexCoord2f(0.0f, 1.0f);
            Win3DVertex3f(rect->x0, rect->y1, 0.0f);
            Win3DTexCoord2f(1.0f, 0.0f);
            Win3DVertex3f(midX, rect->y0, 0.0f);
        }
        else
        {
            Win3DTexCoord2f(0.0f, 1.0f);
            Win3DVertex3f(rect->x0, rect->y0, 0.0f);
            Win3DTexCoord2f(1.0f, 0.0f);
            Win3DVertex3f(rect->x1, rect->y0, 0.0f);
            Win3DTexCoord2f(1.0f, 1.0f);
            Win3DVertex3f(midX, rect->y1, 0.0f);
        }
        Win3DEnd();
    }
    Win3DColor4Ubv(reinterpret_cast<unsigned char const*>(rect->Hot ? &m_BarIdleColor
                                                                     : &m_ArrowIdleColor));
}

// Retail: 0x005962c0
void CUIScroll::DrawArrowHorizontal(ScrollHitRect const* rect, bool draw, bool left)
{
    Win3DBindTexture(s_ScrollArrowShape->GetGPUHandle(0));
    if (draw)
    {
        if (rect->Hot)
        {
            unsigned long pulse = m_BarHotColor;
            NNUIPulseBlendFromARGB(&pulse, pulse);
            Win3DColor4Ubv(reinterpret_cast<unsigned char const*>(&pulse));
        }
        else
        {
            Win3DColor4Ubv(reinterpret_cast<unsigned char const*>(&m_ArrowHotColor));
        }
        Win3DBegin(WIN3D_TRIANGLES);
        float const midY = (float)(((double)rect->y0 + rect->y1) * 0.5);
        if (left)
        {
            Win3DTexCoord2f(1.0f, 1.0f);
            Win3DVertex3f(rect->x1, rect->y0, 0.0f);
            Win3DTexCoord2f(0.0f, 1.0f);
            Win3DVertex3f(rect->x1, rect->y1, 0.0f);
            Win3DTexCoord2f(1.0f, 0.0f);
            Win3DVertex3f(rect->x0, midY, 0.0f);
        }
        else
        {
            Win3DTexCoord2f(1.0f, 0.0f);
            Win3DVertex3f(rect->x0, rect->y0, 0.0f);
            Win3DTexCoord2f(1.0f, 1.0f);
            Win3DVertex3f(rect->x0, rect->y1, 0.0f);
            Win3DTexCoord2f(0.0f, 1.0f);
            Win3DVertex3f(rect->x1, midY, 0.0f);
        }
        Win3DEnd();
    }
    Win3DColor4Ubv(reinterpret_cast<unsigned char const*>(rect->Hot ? &m_BarIdleColor
                                                                     : &m_ArrowIdleColor));
}

// Drawing advances held arrows once per frame after the delay. Hiding scrollbars stops repeats.
// Retail: 0x00596450
void CUIScroll::Draw()
{
    // Nothing with GAME_OPT_DRAW_SCROLL_BAR_CONTROLS off.
    if (GetGameOption(GAME_OPT_DRAW_SCROLL_BAR_CONTROLS) == 0)
        return;

    // The four colours are rewritten every frame: the custom colour, or g_NNPaletteCyan.
    if (m_CustomColorFlag)
    {
        unsigned long custom = 0;
        memcpy(&custom, m_CustomColor, sizeof(custom));
        m_ArrowIdleColor = custom;
        m_ArrowHotColor = custom;
        m_BarIdleColor = custom;
        m_BarHotColor = custom;
    }
    else
    {
        m_ArrowIdleColor = g_NNPaletteCyan;
        m_ArrowHotColor = g_NNPaletteCyan;
        m_BarIdleColor = g_NNPaletteCyan;
        m_BarHotColor = g_NNPaletteCyan;
    }
    BeginDraw();

    ScrollHitRect const* const trackBefore = &m_TrackBefore;
    ScrollHitRect const* const trackAfter = &m_TrackAfter;
    if (m_Horizontal)
    {
        DrawArrowHorizontal(&m_BottomArrow, true, false);
        DrawArrowHorizontal(&m_TopArrow, true, true);
    }
    else
    {
        DrawArrowVertical(&m_BottomArrow, true, false);
        DrawArrowVertical(&m_TopArrow, true, true);
        // The track frame, drawn before the thumb in the vertical layout.
        Win3DColor4Ubv(reinterpret_cast<unsigned char const*>(&m_ArrowIdleColor));
        Win3DBegin(WIN3D_LINE_LOOP);
        Win3DVertex3f(trackAfter->x0, trackBefore->y0, 0.0f);
        Win3DVertex3f(trackAfter->x1, trackBefore->y0, 0.0f);
        Win3DVertex3f(trackAfter->x1, trackAfter->y1, 0.0f);
        Win3DVertex3f(trackAfter->x0, trackAfter->y1, 0.0f);
        Win3DEnd();
    }

    // The thumb: m_BarHotColor pulsed while hot and active, else m_ArrowHotColor.
    if (m_Thumb.Hot && m_Active)
    {
        unsigned long pulse = m_BarHotColor;
        NNUIPulseBlendFromARGB(&pulse, pulse);
        Win3DColor4Ubv(reinterpret_cast<unsigned char const*>(&pulse));
    }
    else
    {
        Win3DColor4Ubv(reinterpret_cast<unsigned char const*>(&m_ArrowHotColor));
    }
    ScrollHitRect const thumb = m_Thumb;
    if (m_Horizontal)
    {
        // The middle between the two caps, then a cap at each end, each SCROLL_THUMB_CAP long.
        float const lead = static_cast<float>((double)thumb.x0 + SCROLL_THUMB_CAP);
        float const tail = static_cast<float>((double)thumb.x1 - SCROLL_THUMB_CAP);

        DrawTexturedQuad(s_ScrollMidShape, {lead, thumb.y0, 1.0f, 0.0f},
                         {tail, thumb.y0, 1.0f, 1.0f}, {tail, thumb.y1, 0.0f, 1.0f},
                         {lead, thumb.y1, 0.0f, 0.0f});
        DrawTexturedQuad(s_ScrollTopBottomShape, {lead, thumb.y0, 1.0f, 1.0f},
                         {thumb.x0, thumb.y0, 1.0f, 1.0f}, {thumb.x0, thumb.y1, 1.0f, 0.75f},
                         {lead, thumb.y1, 1.0f, 0.75f});
        DrawTexturedQuad(s_ScrollTopBottomShape, {tail, thumb.y0, 0.0f, 0.25f},
                         {thumb.x1, thumb.y0, 1.0f, 0.25f}, {thumb.x1, thumb.y1, 1.0f, 0.0f},
                         {tail, thumb.y1, 0.0f, 0.0f});

        // The track frame, drawn after the thumb in the horizontal layout.
        Win3DColor4Ubv(reinterpret_cast<unsigned char const*>(&m_ArrowIdleColor));
        Win3DBegin(WIN3D_LINE_LOOP);
        Win3DVertex3f(trackBefore->x0, trackAfter->y0, 0.0f);
        Win3DVertex3f(trackAfter->x1, trackAfter->y0, 0.0f);
        Win3DVertex3f(trackAfter->x1, trackAfter->y1, 0.0f);
        Win3DVertex3f(trackBefore->x0, trackAfter->y1, 0.0f);
        Win3DEnd();
    }
    else
    {
        // The same three quads along -Y.
        float const lead = static_cast<float>((double)thumb.y0 - SCROLL_THUMB_CAP);
        float const tail = static_cast<float>((double)thumb.y1 + SCROLL_THUMB_CAP);

        DrawTexturedQuad(s_ScrollMidShape, {thumb.x0, lead, 0.0f, 0.0f},
                         {thumb.x1, lead, 1.0f, 0.0f}, {thumb.x1, tail, 1.0f, 1.0f},
                         {thumb.x0, tail, 0.0f, 1.0f});
        DrawTexturedQuad(s_ScrollTopBottomShape, {thumb.x0, lead, 1.0f, 1.0f},
                         {thumb.x1, lead, 1.0f, 1.0f}, {thumb.x1, thumb.y0, 1.0f, 0.75f},
                         {thumb.x0, thumb.y0, 1.0f, 0.75f});
        DrawTexturedQuad(s_ScrollTopBottomShape, {thumb.x0, thumb.y1, 0.0f, 0.25f},
                         {thumb.x1, thumb.y1, 1.0f, 0.25f}, {thumb.x1, tail, 1.0f, 0.0f},
                         {thumb.x0, tail, 0.0f, 0.0f});
    }

    // Auto-repeat of a held arrow. Below zero the timer steps the value once per
    // frame (it is never re-armed here); it counts down by the frame time either way.
    if (m_DragPart == SCROLL_PART_NONE)
        return;
    if (m_RepeatTimer < 0.0f)
    {
        bool stepped = true;
        if (m_DragPart == SCROLL_PART_UP)
            m_Value = static_cast<float>((double)m_Value - m_Step);
        else if (m_DragPart == SCROLL_PART_DOWN)
            m_Value = static_cast<float>((double)m_Step + m_Value);
        else
            stepped = false;
        if (stepped)
        {
            ClampValues();
            Relayout();
            NotifyParent();
        }
    }
    m_RepeatTimer = static_cast<float>((double)m_RepeatTimer - GetClientFrameTimeCapped());
}

// Retail: 0x00596b90
void CUIScroll::MouseOver(Vector const* ray)
{
    // While the thumb is dragged, map the mouse along the track to a
    // value (step mode: no grab offset and a truncated value), and on a change apply and notify.
    if (!m_Dragging || !m_Active)
        return;
    Vector const local = RayToLocal(ray);
    double const range = (double)m_RangeMax - m_RangeMin;
    double numerator = 0.0;
    double denominator = 0.0;
    if (m_Horizontal)
    {
        double const along = m_StepMode ? (double)local.x
                                        : (double)local.x + m_DragOffset;
        numerator = range * ((double)m_TrackBefore.x0 - along);
        denominator = (double)m_TrackBefore.x0 - m_TrackAfter.x1;
    }
    else
    {
        double const along = m_StepMode ? (double)local.y
                                        : (double)local.y + m_DragOffset;
        numerator = range * ((double)m_TrackBefore.y0 - along);
        denominator = (double)m_TrackBefore.y0 - m_TrackAfter.y1;
    }
    double newValue = numerator / denominator + m_RangeMin;
    if (m_StepMode)
        newValue = (double)(int)newValue;
    if (newValue == (double)m_Value)
        return;
    m_Value = (float)newValue;
    ClampValues();
    Relayout();
    NotifyParent();
}

// Retail: 0x00596d20
void CUIScroll::MouseLeave(Vector const* ray)
{
    (void)ray;
    m_DragPart = SCROLL_PART_NONE;
}

// A double click acts as a press. Only thumb drags capture the mouse.
// Retail: 0x00596d30
bool CUIScroll::MouseEvent(Win3DMouseEvent const* event)
{
    if (!m_Active)
        return false;
    if (event->Button != WIN3D_MOUSE_LEFT)
        return false;

    bool handled = false;
    Vector ray;
    Win3DGetMouseRay(&ray);
    Vector const local = RayToLocalViaHUD(&ray);
    m_DragPart = SCROLL_PART_NONE;
    int const kind = event->Action;
    bool const press = kind == WIN3D_MOUSE_PRESS || kind == WIN3D_MOUSE_DOUBLE_CLICK;
    if (!press && m_Parent != nullptr)
    {
        CWinControl* const owner = m_Parent->AsWinControl();
        if (owner != nullptr)
            owner->SetProperty(WIN_NOTIFY_RELEASE, reinterpret_cast<uintptr_t>(AsWinControl()), 0);
    }

    if (ScrollInsideBox(local.x, local.y, m_Width, m_Height))
    {
        if (ScrollRectContains(m_Thumb, local.x, local.y))
        {
            // Press on the thumb: start dragging it, keeping the grab offset.
            if (press)
            {
                m_Dragging = true;
                m_DragOffset = m_Horizontal ? m_Thumb.x0 - local.x : m_Thumb.y0 - local.y;
                if (Win3DGetCapture() != this)
                    CWin3D::PushCapture(this);
            }
        }
        else if (press)
        {
            bool changed = true;
            double newValue = 0.0;
            if (ScrollRectContains(m_TopArrow, local.x, local.y))
            {
                m_DragPart = SCROLL_PART_UP;
                newValue = (double)m_Value - m_Step;
                m_RepeatTimer = SCROLL_REPEAT_DELAY;
            }
            else if (ScrollRectContains(m_BottomArrow, local.x, local.y))
            {
                newValue = (double)m_Step + m_Value;
                m_DragPart = SCROLL_PART_DOWN;
                m_RepeatTimer = SCROLL_REPEAT_DELAY;
            }
            else if (ScrollRectContains(m_TrackBefore, local.x, local.y))
            {
                if (m_StepMode)
                {
                    // A tenth of the range down, truncated; one step when that is no change.
                    double const jump = (double)(int)(
                        (double)m_Value -
                        ((double)m_RangeMax - m_RangeMin) * SCROLL_TRACK_STEP_FRACTION);
                    if (jump != (double)m_Value)
                        newValue = jump;
                    else
                        newValue = (double)m_Value - 1.0;
                }
                else
                {
                    newValue = (double)m_Value - m_Page;
                }
            }
            else if (ScrollRectContains(m_TrackAfter, local.x, local.y))
            {
                if (m_StepMode)
                {
                    double const jump = (double)(int)(
                        ((double)m_RangeMax - m_RangeMin) * SCROLL_TRACK_STEP_FRACTION +
                        m_Value);
                    if (jump != (double)m_Value)
                        newValue = jump;
                    else
                        newValue = (double)m_Value + 1.0;
                }
                else
                {
                    newValue = (double)m_Page + m_Value;
                }
            }
            else
            {
                changed = false;
            }
            if (changed)
            {
                m_Value = (float)newValue;
                ClampValues();
                Relayout();
                NotifyParent();
            }
        }
        handled = true;
    }

    // A release ends a thumb drag.
    if (!press && m_Dragging)
    {
        m_Dragging = false;
        if (Win3DGetCapture() == this)
            CWin3D::RemoveCapture(this);
        return true;
    }
    if (handled)
        return true;
    return CWinControl::MouseEvent(event);
}

// The integer range property restores the default page and also sets visibility.
// Retail: 0x00597350
intptr_t CUIScroll::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    switch (msg)
    {
    case WIN_PROP_OFFSET:
    {
        // a -> float[3], the new scroll offset: move by its change (each difference and sum
        // rounded to float), then the inverse.
        float const* const newOffset = reinterpret_cast<float const*>(a);
        Vector old = m_ScrollOffset;
        m_ScrollOffset = {newOffset[0], newOffset[1], newOffset[2]};
        Vector base;
        base.x = (float)((double)Placement.translation.x - old.x);
        base.y = (float)((double)Placement.translation.y - old.y);
        base.z = (float)((double)Placement.translation.z - old.z);
        Vector moved;
        moved.x = (float)((double)base.x + m_ScrollOffset.x);
        moved.y = (float)((double)base.y + m_ScrollOffset.y);
        moved.z = (float)((double)base.z + m_ScrollOffset.z);
        CWinControl::SetPosition(&moved);
        Transform inverse;
        float scratch = 0.0f;
        UIScrollMath()->GeneralInverse(inverse, scratch,
                                       Placement);
        m_InverseLayout = inverse;
        return 1;
    }
    case SCROLL_PROP_SET_RANGE:
    {
        // (a, b) = the integer range. The page goes back to m_DefaultPage; a range shorter than
        // the page hides the bar, otherwise it is shown and the top grows by one.
        int const minimum = (int)a;
        int maximum = (int)b;
        m_Page = m_DefaultPage;
        if ((double)(maximum - minimum) < (double)m_Page)
        {
            HideAndDeactivate();
        }
        else
        {
            ShowAndActivate();
            maximum = (int)((double)maximum + 1.0);
        }
        m_RangeMin = (float)minimum;
        m_RangeMax = (float)maximum;
        ClampValues();
        Relayout();
        return 1;
    }
    case SCROLL_PROP_SET_VALUE:
        m_Value = (float)(int)a;
        ClampValues();
        Relayout();
        return 1;
    case SCROLL_PROP_GET_VALUE:
        return (int)m_Value;
    default:
        return CWinControl::SetProperty(msg, a, b);
    }
}

// Cycle arrows restart their repeat timer after each step.
// Retail: 0x00597560
void CUICycle::Draw()
{
    // The two arrows only (no option gate, no colour refresh), then the held-arrow
    // auto-repeat every CYCLE_REPEAT_INTERVAL. Step mode drops the top by one around the clamp.
    BeginDraw();
    if (m_Horizontal)
    {
        DrawArrowHorizontal(&m_BottomArrow, true, false);
        DrawArrowHorizontal(&m_TopArrow, true, true);
    }
    else
    {
        DrawArrowVertical(&m_BottomArrow, true, false);
        DrawArrowVertical(&m_TopArrow, true, true);
    }
    if (m_DragPart == SCROLL_PART_NONE)
        return;
    if (!(m_RepeatTimer < 0.0f))
    {
        m_RepeatTimer = static_cast<float>((double)m_RepeatTimer - GetClientFrameTimeCapped());
        return;
    }
    if (m_DragPart == SCROLL_PART_UP)
    {
        m_Value = static_cast<float>((double)m_Value - m_Step);
    }
    else if (m_DragPart == SCROLL_PART_DOWN)
    {
        m_Value = static_cast<float>((double)m_Step + m_Value);
    }
    else
    {
        m_RepeatTimer = CYCLE_REPEAT_INTERVAL;
        return;
    }
    if (m_StepMode)
        m_RangeMax = static_cast<float>((double)m_RangeMax - 1.0);
    ClampValues();
    if (m_StepMode)
        m_RangeMax = static_cast<float>((double)m_RangeMax + 1.0);
    Relayout();
    NotifyParent();
    m_RepeatTimer = CYCLE_REPEAT_INTERVAL;
}

// Only single presses on the arrows step the value. Other left-button events inside are consumed.
// Retail: 0x00597760
bool CUICycle::MouseEvent(Win3DMouseEvent const* event)
{
    // A press on an arrow steps by m_Step and arms the auto-repeat; anything else inside is
    // swallowed.
    if (!m_Active)
        return false;
    if (event->Button != WIN3D_MOUSE_LEFT)
        return false;
    Vector ray;
    Win3DGetMouseRay(&ray);
    Vector const local = RayToLocal(&ray);
    m_DragPart = SCROLL_PART_NONE;
    if (!ScrollInsideBox(local.x, local.y, m_Width, m_Height))
        return CWinControl::MouseEvent(event);
    if (event->Action != WIN3D_MOUSE_PRESS)
        return true;
    if (ScrollRectContains(m_TopArrow, local.x, local.y))
    {
        m_DragPart = SCROLL_PART_UP;
        m_Value = static_cast<float>((double)m_Value - m_Step);
    }
    else if (ScrollRectContains(m_BottomArrow, local.x, local.y))
    {
        m_DragPart = SCROLL_PART_DOWN;
        m_Value = static_cast<float>((double)m_Step + m_Value);
    }
    else
    {
        return true;
    }
    m_RepeatTimer = SCROLL_REPEAT_DELAY;
    if (m_StepMode)
        m_RangeMax = static_cast<float>((double)m_RangeMax - 1.0);
    ClampValues();
    if (m_StepMode)
        m_RangeMax = static_cast<float>((double)m_RangeMax + 1.0);
    Relayout();
    NotifyParent();
    return true;
}

CWinfactory<CUIScroll> g_UIScrollFactory("UIScroll");

CWinfactory<CUICycle> g_UICycleFactory("UICycle");
