// The tool tip window and its factory: applying a hover, the delay timers, the cursor-anchored
// placement and drawing. See NNToolTipControl.h.
//
// Retail: freelancer.exe, class ToolTip.

#include "NNToolTipControl.h"

#include "Common/Fonts/FontAtlas.h"
#include "Common/Fonts/FontImp.h"
#include "Core/GameOptions.h"
#include "Common/Fonts/IDsStrings.h"
#include "Common/Mouse.h"
#include "Common/Fonts/RichFonts.h"
#include "Interface/KeyMap.h"
#include "NNRolloverControl.h"
#include "UIPulse.h"
#include "Core/PerfOptions.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/Letterbox.h"
#include "Interface/Win3D.h"

#include "Common/Csys.h"
#include "Common/DecompExtended.h"
#include "X86Math/X86Math.h"
#include "Common/Graphics/OpenGL.h"
#include "Interface/Win3DRenderables.h"

#include <cmath>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

// Types and helpers local to this file.
namespace
{
    CNNToolTipControl* s_ToolTipSingleton = nullptr;
    int s_TipCursorX = 0;
    int s_TipCursorY = 0;

    // The background colour ApplyHover gives the tool tip: bytes R, G, B, A in memory.
    unsigned long s_TooltipBackgroundColour = 0xFF706143;
    // The text colour ApplyHover gives the tool tip: bytes R, G, B, A in memory.
    unsigned long s_TooltipTextColour = 0xFFFFF7B9;

    const DecompExtended::Key TOOLTIP_KEYS[] = {
        DecompExtended::Colour("Tooltip", "background_colour", &s_TooltipBackgroundColour,
                             DecompExtended::Rgba(67, 97, 112, 255), DecompExtended::COLOUR_RGBA,
                             DecompExtended::SIDE_CLIENT,
                             "Background colour of the tool tips of the menus and the HUD."),
        DecompExtended::Colour("Tooltip", "text_colour", &s_TooltipTextColour,
                             DecompExtended::Rgb(185, 247, 255), DecompExtended::COLOUR_RGBA,
                             DecompExtended::SIDE_CLIENT,
                             "Text colour of the tool tips of the menus and the HUD."),
    };

    DecompExtended::Registration s_TooltipKeysRegistration(TOOLTIP_KEYS);

    // This file's 3DMathEngine, acquired on first use.
    CI3DMathEngine* s_ToolTipMath = nullptr;

    struct ProjectedPoint
    {
        float x;
        float y;
    };

    ProjectedPoint ProjectUIPoint(Vector const* position)
    {
        ProjectedPoint point;
        float depth;
        int const result = AsCamera(Win3DGetCamera())->Project(
            &point.x, &point.y, &depth, position);
        if ((unsigned char)result == 0)
        {
            point.x = 0.0f;
            point.y = 0.0f;
        }
        return point;
    }
} // namespace

CNNToolTipControl::CNNToolTipControl()
    : m_WasVisible(0)
    , m_SuppressSameHover(0)
    , m_FedThisFrame(0)
    , m_GraceSeconds(0.0f)
    , m_CursorStillSeconds(0.0f)
    , m_DelayThreshold(0.25f)
    , m_OffsetX(4.0f)
    , m_OffsetY(-42.0f)
{
    // The original leaves the world position and half extents as operator new returned them;
    // here they start at zero.
    m_Hover.Reset();
    InitToolTipDefaults();
}

// Retail: 0x004bd690
CNNToolTipControl::~CNNToolTipControl()
{
    // The member and base destructors do the rest.
    if (s_ToolTipSingleton == this)
        s_ToolTipSingleton = nullptr;
}

// Retail: 0x004bd770
void CNNToolTipControl::InitToolTipDefaults()
{
    // The WIN3D_VISIBLE clear after it belongs to the factory's Create.
    DrawLayer = 10;
    m_GraceSeconds = 0.0f;
    m_CursorStillSeconds = 0.0f;
    m_WasVisible = 0;
    m_SuppressSameHover = 0;
    m_FedThisFrame = 0;
    m_DelayThreshold = 0.25f;
    m_OffsetX = 4.0f;
    m_OffsetY = -42.0f;

    // The FontString was just constructed, so the original's child notify loop walks nothing.
    IFont* const tipFont = FindMenuFontImp("ToolTip");
    if (m_Text.FontIface != tipFont)
    {
        m_Text.FontIface = tipFont;
        m_Text.InvalidateLayout();
    }
    m_Text.EnableMultiLine();
}

// Retail: 0x0053f330
bool CNNToolTipControl::HitTest(Vector const* /*Ray*/)
{
    return false;
}

// Retail: 0x004bd830
bool CNNToolTipControl::Create(CWin3D* newParent, void* /*Data*/)
{
    CWin3D::Reparent(this, newParent);
    Win3DRegister(this);
    Flags = (unsigned char)((Flags & ~WIN3D_UNREGISTERED) | WIN3D_ACTIVE | WIN3D_VISIBLE);
    InitTextDefaults();
    m_Width = 0.1f;
    m_Height = 0.1f;
    Flags &= ~WIN3D_VISIBLE;
    DrawSubLayer = 7;
    return true;
}

// Place the caption at the cursor or the live control bounds, adjusting for the viewport edges.
// Retail: 0x004bda70
void CNNToolTipControl::RepositionAfterCaption(ToolTipHoverInfo const* info)
{
    // Every camera read is off the Win3D scene camera.
    CSpaceCamera* const cam = Win3DGetCamera();

    // The viewport's top-left corner on the near plane.
    Vector topLeftLocal;
    cam->ScreenToNearPlane(topLeftLocal, (float)cam->Viewport[0],
                           (float)cam->Viewport[1]);

    // Through this file's own engine.
    Matrix orientation = cam->WorldXform.rotation;
    Vector topLeft;
    MathEngineCached(s_ToolTipMath)->TransformMatrix(topLeft, orientation, topLeftLocal);

    // The bottom-right corner, with the other operation order, then Win3DTransformByMatrix.
    Vector bottomRightLocal;
    bottomRightLocal.x = (float)(
        ((double)cam->Viewport[2] - cam->ScreenCenterX) / cam->XScale * cam->ZNear);
    bottomRightLocal.y = (float)(
        ((double)cam->Viewport[3] - cam->ScreenCenterY) / cam->YScale * cam->ZNear);
    bottomRightLocal.z = -cam->ZNear;
    orientation = cam->WorldXform.rotation;
    Vector bottomRight;
    Win3DTransformByMatrix(bottomRight, orientation, bottomRightLocal);

    Vector ray;
    Win3DGetMouseRay(&ray);

    // The ray scaled onto z = -1; the reciprocal stays unrounded for all three products.
    double const rayScale = -1.0 / (double)ray.z;
    float posX = (float)((double)ray.x * rayScale);
    float posY = (float)((double)ray.y * rayScale);
    float posZ = (float)(rayScale * (double)ray.z);

    // Only the left edge of the top-left corner and the right / bottom of the bottom-right
    // corner are projected.
    float const boundLeft =
        (float)((double)topLeft.x * (-1.0 / (double)topLeft.z));
    double const boundScale = -1.0 / (double)bottomRight.z;
    float const boundRight = (float)((double)bottomRight.x * boundScale);
    float const boundBottom = (float)((double)bottomRight.y * boundScale);

    // A live hover anchors at its world box's corner instead. The reciprocal rounded to a float
    // scales Y and Z; X uses the unrounded one.
    if (info->Live != 0)
    {
        double const scale = -1.0 / info->WorldPos[2];
        float const storedScale = (float)scale;
        posX = (float)(((double)info->WorldPos[0] - info->HalfExtents[0]) * scale);
        posY = (float)(((double)info->WorldPos[1] - info->HalfExtents[1]) * storedScale);
        posZ = (float)((double)info->WorldPos[2] * storedScale);
        posX = (float)((double)posX + 0.004f);
        posY = (float)((double)posY - 0.03f);
    }

    // The caption's font scale at the current depth, then its extent.
    m_Text.SetScale(0.35f, Placement.translation.z);
    int extent[2] = {0, 0};
    m_Text.GetExtent(extent);

    // (width + 4), widened as unsigned, over (near/near)*xscale.
    double const extentW = (unsigned)extent[0] + 4;
    double const width = extentW / (((double)cam->ZNear / cam->ZNear) * cam->XScale);
    // The clamps are ordered compares: unordered values pass.
    if (posX + width > boundRight)
        posX = (float)(boundRight - width);
    if (posX < boundLeft)
        posX = (float)((double)boundLeft + 0.004f);

    double const vertBias = (double)m_OffsetY * m_TextScale;
    if (posY + vertBias < boundBottom)
        posY = (float)(posY - vertBias * 1.5f);

    Vector const newPosition = {posX, posY, posZ};
    SetPosition(&newPosition);
}

// Flush pending draws before the overlay. The bounds retain the previous dimensions while the
// background uses the new extent.
// Retail: 0x004bdfe0
void CNNToolTipControl::Draw()
{
    if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0)
    {
        return;
    }
    if (GetGameOption(GAME_OPT_DRAW_TEXT_CONTROLS) == 0)
    {
        return;
    }
    if (!HasFlag(WIN3D_VISIBLE))
    {
        return;
    }
    if (IsLetterboxVisible())
    {
        return;
    }

    Win3DFlushBeforeOverlayDraw();

    Win3DSetDepthWrite(0);
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DDisable(WIN3D_CULL_FACE);

    m_Text.SetScale(0.35f, Placement.translation.z);
    m_Bounds[3] = -m_Height;
    m_Bounds[2] = m_Width;
    m_Bounds[0] = 0.0f;
    m_Bounds[1] = 0.0f;
    int extent[2];
    m_Text.GetExtent(extent);
    m_Width = (float)(unsigned)extent[0];
    m_Height = (float)(unsigned)extent[1];

    ProjectedPoint const screen = ProjectUIPoint(&Placement.translation);
    if (m_DrawBackground != 0)
    {
        float const padW = m_Width + 3.0f;
        float const padH = m_Height + 2.0f;
        float const x0 = (float)std::floor((double)screen.x);
        float const y0 = (float)std::floor((double)screen.y);
        float const x1 = x0 + padW;
        float const y1 = y0 + padH;

        Win3DPushProjection();
        Win3DSetOrtho2D();

        unsigned char fillRGBA[4] = {
            (unsigned char)(m_BackgroundColor & 0xff),
            (unsigned char)((m_BackgroundColor >> 8) & 0xff),
            (unsigned char)((m_BackgroundColor >> 16) & 0xff),
            (unsigned char)((m_BackgroundColor >> 24) & 0xff)};
        Win3DColor4Ubv(fillRGBA);
        Win3DDisable(WIN3D_TEXTURE2D);
        Win3DBegin(WIN3D_QUADS);
        Win3DVertex3f(x0, y0, 0.0f);
        Win3DVertex3f(x1, y0, 0.0f);
        Win3DVertex3f(x1, y1, 0.0f);
        Win3DVertex3f(x0, y1, 0.0f);
        Win3DEnd();

        // The outline in the HUD chrome colour.
        Win3DColor4Ubv(g_HUDChromeColorRGBA);
        Win3DBegin(WIN3D_LINE_LOOP);
        Win3DVertex3f(x0, y0, 0.0f);
        Win3DVertex3f(x1, y0, 0.0f);
        Win3DVertex3f(x1, y1, 0.0f);
        Win3DVertex3f(x0, y1, 0.0f);
        Win3DEnd();

        Win3DPopProjection();
    }

    FontAtlasSetDrawColor(m_ColorIdle);

    FontStringDrawOrigin origin;
    origin.x = screen.x + 1.0f;
    origin.y = screen.y;
    origin.Scale = m_Width;
    origin.Height = m_Height;
    origin.HorizontalAlign = FONT_ALIGN_CENTER;
    origin.VerticalAlign = FONT_ALIGN_START;
    origin.DrawChildren(&m_Text, 0.0f, 0.0f);

    Win3DEnable(WIN3D_DEPTH_TEST);
    Win3DSetDepthWrite(1);
}

// Resolve the caption and append any active key binding before measuring the text.
// Retail: 0x004bd880
void CNNToolTipControl::ApplyHover(ToolTipHoverInfo const* info)
{
    // No test of info. Only the record's live fields; the caption, Text string and AuxField of
    // m_Hover stay untouched.
    m_Hover.IDs = info->IDs;
    m_Hover.IDsAlt = info->IDsAlt;
    m_Hover.WorldPos[0] = info->WorldPos[0];
    m_Hover.WorldPos[1] = info->WorldPos[1];
    m_Hover.WorldPos[2] = info->WorldPos[2];
    m_Hover.HalfExtents[0] = info->HalfExtents[0];
    m_Hover.HalfExtents[1] = info->HalfExtents[1];
    m_Hover.HalfExtents[2] = info->HalfExtents[2];
    m_Hover.Live = info->Live;

    // The background and text colours, the text scale and m_DrawBackground = 1.
    m_BackgroundColor = s_TooltipBackgroundColour;
    m_ColorIdle = s_TooltipTextColour;
    m_TextScale = 0.0011f;
    m_DrawBackground = 1;

    wchar_t scratch[0x100];
    wchar_t resolved[0x800];
    if (info->CaptionW == nullptr)
    {
        // The stored IDsAlt with a capacity of 0x80; on a miss the scratch is emptied, not
        // blanked.
        unsigned const n =
            GetIDsStringWWithRawFallback((unsigned)m_Hover.IDsAlt, scratch, 0x80);
        if (n == 0)
            scratch[0] = L'\0';
        wcscpy(resolved, scratch);
    }
    else
    {
        wcscpy(resolved, info->CaptionW);
    }

    // A single space clears visibility here. UpdateFromHover still calls ShowAndActivate.
    if (_wcsicmp(resolved, L" ") == 0)
    {
        m_SuppressSameHover = 0;
        Flags &= ~WIN3D_VISIBLE;
        return;
    }

    // AuxField is a key command id: the active binding is found and formatted, and
    // " (" / name / ")" are appended.
    if (info->AuxField != 0)
    {
        KeyBindingLookup lookup = {};
        if (KeyMapFindActiveBinding((unsigned)info->AuxField, &lookup)
            && lookup.VirtualKey != 0)
        {
            KeyMapFormatBindingName(&lookup, scratch, 0x100);
            wcscat(resolved, L" (");
            wcscat(resolved, scratch);
            wcscat(resolved, L")");
        }
    }

    SetText(resolved);
    RepositionAfterCaption(info);
}

// Feed rollovers even when tooltips are disabled. Suppress a clicked hover until its key or
// anchor changes.
// Retail: 0x004bdea0
void CNNToolTipControl::UpdateFromHover(ToolTipHoverInfo const* info)
{
    // No null test on info (the rollover's FeedHover reads it first).
    m_FedThisFrame = 1;
    if (GetClientMouseCursorDrawFlag() == 0)
    {
        m_SuppressSameHover = 0;
        Flags &= ~WIN3D_VISIBLE;
        return;
    }

    NNRolloverFeedHoverGlobal(info);

    // The applied value of "enable_tooltips" against 0.999 (a double): only a value below it
    // bails. No null test.
    PerfOption* opt = FindPerfOption("enable_tooltips");
    if ((double)opt->Applied < 0.999)
        return;

    if (m_SuppressSameHover != 0)
    {
        bool const sameIDs = (m_Hover.IDs == info->IDs);
        bool const sameLive = (m_Hover.Live == info->Live);
        bool samePos = true;
        if (m_Hover.Live != 0)
            samePos = (m_Hover.WorldPos[0] == info->WorldPos[0]
                        && m_Hover.WorldPos[1] == info->WorldPos[1]);
        if (sameIDs && sameLive && samePos)
        {
            Flags &= ~WIN3D_VISIBLE;
            return;
        }
        m_SuppressSameHover = 0;
        m_GraceSeconds = 0.0f;
        m_CursorStillSeconds = 0.0f;
    }

    bool const needRebuild =
        (m_Hover.IDs != info->IDs) || (m_Hover.Live != info->Live)
        || (m_Hover.Live != 0
            && (m_Hover.WorldPos[0] != info->WorldPos[0]
                || m_Hover.WorldPos[1] != info->WorldPos[1]))
        || (m_WasVisible == 0);
    if (needRebuild)
    {
        if (m_GraceSeconds <= 0.0f && m_CursorStillSeconds < m_DelayThreshold)
            return;
        ApplyHover(info);
    }
    ShowAndActivate();
}

// Save visibility for the next hover and clear it for this frame. Recent visibility bypasses the
// cursor delay.
// Retail: 0x004bdda0
void CNNToolTipControl::TickToolTip(double deltaSeconds)
{
    if (m_FedThisFrame == 0)
    {
        Flags &= ~WIN3D_VISIBLE;
        m_SuppressSameHover = 0;
    }
    m_FedThisFrame = 0;

    if (GetClientMouseCursorDrawFlag() == 0)
    {
        m_SuppressSameHover = 0;
        Flags &= ~WIN3D_VISIBLE;
        return;
    }

    unsigned char flagsByte = Flags;
    if ((flagsByte & WIN3D_VISIBLE) == 0)
    {
        Flags = (unsigned char)(flagsByte & ~WIN3D_ACTIVE);
        if (m_GraceSeconds > 0.0f)
        {
            m_GraceSeconds = (float)(m_GraceSeconds - deltaSeconds);
            if (m_GraceSeconds < 0.0f)
                m_GraceSeconds = 0.0f;
        }
    }
    else
    {
        m_GraceSeconds = m_DelayThreshold;
    }

    m_WasVisible = (unsigned char)HasFlag(WIN3D_VISIBLE);
    Flags &= ~WIN3D_VISIBLE;

    int cursorX = 0;
    int cursorY = 0;
    int cursorZ = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);
    if (s_TipCursorX == cursorX && s_TipCursorY == cursorY)
        m_CursorStillSeconds += deltaSeconds;
    else
    {
        s_TipCursorX = cursorX;
        s_TipCursorY = cursorY;
        m_CursorStillSeconds = 0.0f;
    }

    // A mouse press tells UpdateFromHover to keep the tip
    // hidden for the hover it was clicked on.
    if ((GetClientMouseButtons() & 3) != 0)
        m_SuppressSameHover = 1;
}

// NNToolTipHideGlobal's body; the original has no function of its own for it.
void CNNToolTipControl::HideNow()
{
    Flags &= ~WIN3D_VISIBLE;
    m_SuppressSameHover = 0;
}

// Retail: 0x004be370
void NNToolTipFeedHover(ToolTipHoverInfo const* info)
{
    // Only the singleton is tested; info is passed on as is.
    if (s_ToolTipSingleton == nullptr)
        return;
    s_ToolTipSingleton->UpdateFromHover(info);
}

void CNNToolTipControl::ReadHover(ToolTipHoverInfo* out) const
{
    // NNToolTipReadHover's body.
    out->IDs = m_Hover.IDs;
    out->IDsAlt = m_Hover.IDsAlt;
    out->WorldPos[0] = m_Hover.WorldPos[0];
    out->WorldPos[1] = m_Hover.WorldPos[1];
    out->WorldPos[2] = m_Hover.WorldPos[2];
    out->HalfExtents[0] = m_Hover.HalfExtents[0];
    out->HalfExtents[1] = m_Hover.HalfExtents[1];
    out->HalfExtents[2] = m_Hover.HalfExtents[2];
    out->Live = m_Hover.Live;
}

// Retail: 0x004be2f0
bool NNToolTipReadHover(ToolTipHoverInfo* out)
{
    if (s_ToolTipSingleton == nullptr)
        return false;
    s_ToolTipSingleton->ReadHover(out);
    return true;
}

// Clear the hover key and caption while keeping the allocated buffer and cached geometry.
// Retail: 0x004963a0
void ToolTipHoverInfo::Reset()
{
    IDsAlt = 0;
    IDs = -1;
    AuxField = 0;
    if (CaptionW != nullptr && CaptionW[0] != L'\0')
        CaptionW[0] = L'\0';
    Live = 0;
}

// Retail: 0x004be2b0
void NNToolTipTickGlobal(double deltaSeconds)
{
    if (s_ToolTipSingleton == nullptr)
        return;
    s_ToolTipSingleton->TickToolTip(deltaSeconds);
}

// Retail: 0x004be390
void NNToolTipHideGlobal()
{
    if (s_ToolTipSingleton == nullptr)
        return;
    s_ToolTipSingleton->HideNow();
}

// Retail: 0x004be2d0
bool NNToolTipWasFedThisFrame()
{
    // The singleton's m_FedThisFrame, false without one.
    if (s_ToolTipSingleton == nullptr)
        return false;
    return s_ToolTipSingleton->BFedThisFrame() != 0;
}

CNNToolTipControl* GetNNToolTipSingleton()
{
    return s_ToolTipSingleton;
}

CToolTipFactory g_ToolTipFactory("ToolTip");

// Retail: 0x004be420
CWin3D* CToolTipFactory::Create(CWin3D* parent, void* payload)
{
    CNNToolTipControl* const tip = new CNNToolTipControl();
    tip->Flags &= ~WIN3D_VISIBLE;
    s_ToolTipSingleton = tip;
    tip->ClassName = ClassName;
    if (!tip->Create(parent, payload))
    {
        delete tip;
        return nullptr;
    }
    return tip;
}
