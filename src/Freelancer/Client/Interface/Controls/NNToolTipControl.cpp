// The tool tip window.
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
#include "Space/HUD/WidescreenHUDShiftScope.h"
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

namespace
{
    CNNToolTipControl* s_ToolTipSingleton = nullptr;
    int s_TipCursorX = 0;
    int s_TipCursorY = 0;

    constexpr float TOOLTIP_FONT_SCALE = 0.35f;
    // Distance to the control or to the left edge of the screen.
    constexpr float TOOLTIP_MARGIN_X = 0.004f;

    ColorRGBA8 s_TooltipBackgroundColour = {0x43, 0x61, 0x70, 0xff};
    ColorRGBA8 s_TooltipTextColour = {0xb9, 0xf7, 0xff, 0xff};

    const DecompExtended::Key TOOLTIP_KEYS[] = {
        DecompExtended::Colour("Tooltip", "background_colour", &s_TooltipBackgroundColour,
                             DecompExtended::Rgba(67, 97, 112, 255), DecompExtended::COLOUR_RGBA,
                             DecompExtended::SIDE_CLIENT,
                             "Background colour for menu and HUD tooltips."),
        DecompExtended::Colour("Tooltip", "text_colour", &s_TooltipTextColour,
                             DecompExtended::Rgb(185, 247, 255), DecompExtended::COLOUR_RGBA,
                             DecompExtended::SIDE_CLIENT,
                             "Text colour for menu and HUD tooltips."),
    };

    DecompExtended::Registration s_TooltipKeysRegistration(TOOLTIP_KEYS);

    struct ProjectedPoint
    {
        float x;
        float y;
    };

    ProjectedPoint ProjectUIPoint(Vector const* position)
    {
        ProjectedPoint point;
        float depth;
        if (!AsCamera(Win3DGetCamera())->Project(&point.x, &point.y, &depth, position))
        {
            point.x = 0.0f;
            point.y = 0.0f;
        }
        return point;
    }
} // namespace

CNNToolTipControl::CNNToolTipControl()
    : m_WasVisible(false)
    , m_SuppressSameHover(false)
    , m_FedThisFrame(false)
    , m_GraceSeconds(0.0f)
    , m_CursorStillSeconds(0.0f)
    , m_DelayThreshold(0.25f)
    , m_OffsetY(-42.0f)
    , m_WidescreenShift(0.0f)
{
    m_Hover.Reset();
    InitToolTipDefaults();
}

// Retail: 0x004bd690
CNNToolTipControl::~CNNToolTipControl()
{
    if (s_ToolTipSingleton == this)
        s_ToolTipSingleton = nullptr;
}

// Retail: 0x004bd770
void CNNToolTipControl::InitToolTipDefaults()
{
    DrawLayer = 10;
    m_GraceSeconds = 0.0f;
    m_CursorStillSeconds = 0.0f;
    m_WasVisible = false;
    m_SuppressSameHover = false;
    m_FedThisFrame = false;
    m_DelayThreshold = 0.25f;
    m_OffsetY = -42.0f;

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
    CWin3D::Create(newParent, nullptr);
    InitTextDefaults();
    m_Width = 0.1f;
    m_Height = 0.1f;
    Flags &= ~WIN3D_VISIBLE;
    DrawSubLayer = 7;
    return true;
}

// Retail: 0x004bda70
void CNNToolTipControl::RepositionAfterCaption(ToolTipHoverInfo const* info)
{
    CSpaceCamera const* const cam = Win3DGetCamera();

    // Upper left corner of the screen.
    Vector topLeftLocal;
    cam->ScreenToNearPlane(topLeftLocal, (float)cam->Viewport[0],
                           (float)cam->Viewport[1]);

    Matrix orientation = cam->WorldXform.rotation;
    Vector const topLeft = RotateVector(orientation, topLeftLocal);

    // Lower right corner.
    Vector bottomRightLocal;
    cam->ScreenToNearPlane(bottomRightLocal, (float)cam->Viewport[2], (float)cam->Viewport[3]);
    orientation = cam->WorldXform.rotation;
    Vector const bottomRight = RotateVector(orientation, bottomRightLocal);

    Vector ray;
    Win3DGetMouseRay(&ray);

    // All positions here are on the plane z = -1.
    Vector position = ray * (-1.0f / ray.z);

    float const boundLeft = -topLeft.x / topLeft.z;
    float const boundRight = -bottomRight.x / bottomRight.z;
    float const boundBottom = -bottomRight.y / bottomRight.z;

    // Below the control when its place is known, otherwise at the mouse.
    if (info->Live)
    {
        Vector const corner = {info->WorldPos[0] - info->HalfExtents[0],
                               info->WorldPos[1] - info->HalfExtents[1], info->WorldPos[2]};
        position = corner * (-1.0f / corner.z);
        position.x += TOOLTIP_MARGIN_X;
        position.y -= 0.03f;
    }

    m_Text.SetScale(TOOLTIP_FONT_SCALE, Placement.translation.z);
    int extent[2] = {0, 0};
    m_Text.GetExtent(extent);

    // Four pixels wider than the text.
    float const width = (extent[0] + 4) / cam->XScale;
    if (position.x + width > boundRight)
        position.x = boundRight - width;
    if (position.x < boundLeft)
        position.x = boundLeft + TOOLTIP_MARGIN_X;

    float const vertBias = m_OffsetY * m_TextScale;
    if (position.y + vertBias < boundBottom)
        position.y -= vertBias * 1.5f;

    SetPosition(&position);
}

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

    WidescreenHUDShiftScope const widescreenScope(m_WidescreenShift, true);
    Win3DFlushBeforeOverlayDraw();

    Win3DSetDepthWrite(false);
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DDisable(WIN3D_CULL_FACE);

    m_Text.SetScale(TOOLTIP_FONT_SCALE, Placement.translation.z);
    int extent[2];
    m_Text.GetExtent(extent);
    m_Width = (float)(unsigned)extent[0];
    m_Height = (float)(unsigned)extent[1];

    ProjectedPoint const screen = ProjectUIPoint(&Placement.translation);
    if (m_DrawBackground)
        DrawTextBackground(screen.x, screen.y);

    FontAtlasSetDrawColor((unsigned)PackRGBA(m_ColorIdle));

    FontStringDrawOrigin origin;
    origin.x = screen.x + 1.0f;
    origin.y = screen.y;
    origin.Scale = m_Width;
    origin.Height = m_Height;
    origin.HorizontalAlign = FONT_ALIGN_CENTER;
    origin.VerticalAlign = FONT_ALIGN_START;
    origin.DrawChildren(&m_Text, 0.0f, 0.0f);

    Win3DEnable(WIN3D_DEPTH_TEST);
    Win3DSetDepthWrite(true);
}

// Retail: 0x004bd880
void CNNToolTipControl::ApplyHover(ToolTipHoverInfo const* info)
{
    m_Hover.IDs = info->IDs;
    m_Hover.IDsAlt = info->IDsAlt;
    m_Hover.WorldPos[0] = info->WorldPos[0];
    m_Hover.WorldPos[1] = info->WorldPos[1];
    m_Hover.WorldPos[2] = info->WorldPos[2];
    m_Hover.HalfExtents[0] = info->HalfExtents[0];
    m_Hover.HalfExtents[1] = info->HalfExtents[1];
    m_Hover.HalfExtents[2] = info->HalfExtents[2];
    m_Hover.Live = info->Live;
    m_WidescreenShift = WidescreenHUDCurrentShift();

    m_BackgroundColor = s_TooltipBackgroundColour;
    m_ColorIdle = s_TooltipTextColour;
    m_TextScale = 0.0011f;
    m_DrawBackground = true;

    wchar_t scratch[0x100];
    wchar_t resolved[0x800];
    if (info->Caption.Text == nullptr)
    {
        unsigned const n =
            GetIDsStringWWithRawFallback((unsigned)m_Hover.IDsAlt, scratch, 0x80);
        if (n == 0)
            scratch[0] = L'\0';
        wcscpy(resolved, scratch);
    }
    else
    {
        wcscpy(resolved, info->Caption.Text);
    }

    // A text of one space stands for no tool tip.
    if (_wcsicmp(resolved, L" ") == 0)
    {
        m_SuppressSameHover = false;
        Flags &= ~WIN3D_VISIBLE;
        return;
    }

    // AuxField is a command: its key is added in brackets.
    if (info->AuxField != 0)
    {
        KeyBindingLookup lookup = {};
        if (KeyMapFindActiveBinding((unsigned)info->AuxField, &lookup)
            && lookup.VirtualKey != 0)
        {
            KeyMapFormatBindingName(&lookup, scratch, _countof(scratch));
            wcscat(resolved, L" (");
            wcscat(resolved, scratch);
            wcscat(resolved, L")");
        }
    }

    SetText(resolved);
    RepositionAfterCaption(info);
}

// The rollover gets the record even when tool tips are off.
// Retail: 0x004bdea0
void CNNToolTipControl::UpdateFromHover(ToolTipHoverInfo const* info)
{
    m_FedThisFrame = true;
    if (!GetClientMouseCursorDrawFlag())
    {
        m_SuppressSameHover = false;
        Flags &= ~WIN3D_VISIBLE;
        return;
    }

    NNRolloverFeedHoverGlobal(info);

    PerfOption const* opt = FindPerfOption("enable_tooltips");
    if (opt->Applied < 0.999)
        return;

    if (m_SuppressSameHover)
    {
        bool const sameIDs = (m_Hover.IDs == info->IDs);
        bool const sameLive = (m_Hover.Live == info->Live);
        bool samePos = true;
        if (m_Hover.Live)
            samePos = (m_Hover.WorldPos[0] == info->WorldPos[0]
                        && m_Hover.WorldPos[1] == info->WorldPos[1]);
        if (sameIDs && sameLive && samePos)
        {
            Flags &= ~WIN3D_VISIBLE;
            return;
        }
        m_SuppressSameHover = false;
        m_GraceSeconds = 0.0f;
        m_CursorStillSeconds = 0.0f;
    }

    bool const needRebuild =
        (m_Hover.IDs != info->IDs) || (m_Hover.Live != info->Live)
        || (m_Hover.Live
            && (m_Hover.WorldPos[0] != info->WorldPos[0]
                || m_Hover.WorldPos[1] != info->WorldPos[1]))
        || !m_WasVisible || m_WidescreenShift != WidescreenHUDCurrentShift();
    if (needRebuild)
    {
        if (m_GraceSeconds <= 0.0f && m_CursorStillSeconds < m_DelayThreshold)
            return;
        ApplyHover(info);
    }
    ShowAndActivate();
}

// The tool tip stays visible only when it is fed again before the next draw. Another one follows
// without a delay when one was visible shortly before.
// Retail: 0x004bdda0
void CNNToolTipControl::TickToolTip(double deltaSeconds)
{
    if (!m_FedThisFrame)
    {
        Flags &= ~WIN3D_VISIBLE;
        m_SuppressSameHover = false;
    }
    m_FedThisFrame = false;

    if (!GetClientMouseCursorDrawFlag())
    {
        m_SuppressSameHover = false;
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

    m_WasVisible = HasFlag(WIN3D_VISIBLE);
    Flags &= ~WIN3D_VISIBLE;

    int cursorX = 0;
    int cursorY = 0;
    int cursorZ = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);
    if (s_TipCursorX == cursorX && s_TipCursorY == cursorY)
        m_CursorStillSeconds = (float)(m_CursorStillSeconds + deltaSeconds);
    else
    {
        s_TipCursorX = cursorX;
        s_TipCursorY = cursorY;
        m_CursorStillSeconds = 0.0f;
    }

    if ((GetClientMouseButtons() & 3) != 0)
        m_SuppressSameHover = true;
}

void CNNToolTipControl::HideNow()
{
    Flags &= ~WIN3D_VISIBLE;
    m_SuppressSameHover = false;
}

// Retail: 0x004be370
void NNToolTipFeedHover(ToolTipHoverInfo const* info)
{
    if (s_ToolTipSingleton == nullptr)
        return;
    s_ToolTipSingleton->UpdateFromHover(info);
}

void CNNToolTipControl::ReadHover(ToolTipHoverInfo* out) const
{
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

// Keeps the position and the buffer of the caption.
// Retail: 0x004963a0
void ToolTipHoverInfo::Reset()
{
    IDsAlt = 0;
    IDs = -1;
    AuxField = 0;
    Caption.Clear();
    Live = false;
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
    if (s_ToolTipSingleton == nullptr)
        return false;
    return s_ToolTipSingleton->BFedThisFrame();
}

CNNToolTipControl* GetNNToolTipSingleton()
{
    return s_ToolTipSingleton;
}

namespace
{
    CToolTipFactory s_ToolTipFactory("ToolTip");
} // namespace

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
