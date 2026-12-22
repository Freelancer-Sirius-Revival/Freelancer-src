// The wire boxes.
//
// Retail: freelancer.exe, the Wire control classes.

#include "WireControls.h"

#include "NeuroNet/Chat/ChatInit.h"
#include "Core/GameOptions.h"
#include "Core/FrameTimer.h"
#include "Interface/EventHandler.h"
#include "Common/Fonts/IDsRdl.h"
#include "Common/Mouse.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Interface/UISounds.h"
#include "NNToolTipControl.h"
#include "UIPulse.h"
#include "Space/Cameras/SpaceCamera.h"
#include "ToolTipHoverInfo.h"
#include "Interface/Win3D.h"
#include "Common/Graphics/OpenGL.h"
#include "Interface/Win3DRenderables.h"
#include "Interface/WinFactory.h"

#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/DecompExtended.h"
#include "X86Math/X86Math.h"

#include <math.h>
#include <string.h>
#include <windows.h>

CWinfactory<CWireStaticControl> g_WireStaticControlFactory("WireStaticControl");
CWinfactory<CWireButtonControl> g_WireButtonControlFactory("WireButtonControl");
CWinfactory<CRichTextWireButtonControl> g_RichTextWireButtonControlFactory(
    "RichTextWireButtonControl");

namespace
{
    float const WIRE_BLINK_SECONDS = 1.0f;

    float s_WireLineWidth = 0.003f;

    const DecompExtended::Key WIRE_KEYS[] = {
        DecompExtended::Float("Interface", "wire_line_width", &s_WireLineWidth, 0.003f,
                            DecompExtended::SIDE_CLIENT, "screen units",
                            "Width of the lines that frame the NeuroNet panels (the wire boxes).")
            .AtLeast(0.0),
    };

    DecompExtended::Registration s_WireKeysRegistration(WIRE_KEYS);

    void WireBatchAddLine(Vector const* from, Vector const* to, unsigned long argb,
                          unsigned long rgb, float width)
    {
        g_ImmedBatchA.AddLine(from, to, argb, rgb, width);
    }

    // The corners are relative to centre.
    void AddWireEdge(Vector const& centre, Vector const& fromCorner, Vector const& toCorner,
                     ColorRGBA8 const& colour)
    {
        Vector const to = {centre.x + toCorner.x, centre.y + toCorner.y, centre.z + toCorner.z};
        Vector const from = {centre.x + fromCorner.x, centre.y + fromCorner.y,
                             centre.z + fromCorner.z};
        unsigned long const argb = ((unsigned long)colour.a << 24) |
                                   ((unsigned long)colour.r << 16) |
                                   ((unsigned long)colour.g << 8) |
                                   (unsigned long)colour.b;
        unsigned long const rgb = ((unsigned long)colour.r << 16) |
                                  ((unsigned long)colour.g << 8) |
                                  (unsigned long)colour.b;
        WireBatchAddLine(&from, &to, argb, rgb, s_WireLineWidth);
    }

    void SetIdentity9(Matrix* out)
    {
        MatrixSetIdentity(*out);
    }

    void FeedWireToolTip(CWireStaticControl* self, int aux)
    {
        ToolTipHoverInfo info;
        info.IDs = self->GetToolTipIDs();
        info.IDsAlt = self->GetToolTipIDs();
        info.AuxField = aux;
        info.WorldPos[0] = self->GetWireCenter().x;
        info.WorldPos[1] = self->GetWireCenter().y;
        info.WorldPos[2] = self->GetWireCenter().z;
        info.HalfExtents[0] = self->HalfExtents.x;
        info.HalfExtents[1] = self->HalfExtents.y;
        info.HalfExtents[2] = self->HalfExtents.z;
        info.Live = true;
        NNToolTipFeedHover(&info);
    }
} // namespace

void CWireStaticControl::StoreSoundName(char const* newSoundName)
{
    if (newSoundName == nullptr || newSoundName[0] == '\0')
        return;
    m_SoundName.assign(newSoundName);
    m_SoundSlot = FindUISoundSlot(m_SoundName.c_str());
}

// Retail: 0x005a3210
CWireStaticControl::CWireStaticControl()
{
    SetIdentity9(&m_WireOrientation);
    m_WireCenter = {0.0f, 0.0f, 0.0f};
    m_Colour = {0, 0, 0, 0};
    m_SoundSlot = 0;
    m_UseColour = false;
    m_FlushFlags = (unsigned char)(m_FlushFlags & ~WIRE2_FLUSH_BATCHERS);
    m_Blink = false;
    m_BlinkPhase = false;
    m_BlinkTimer = 0.0f;
    m_WireState = WIRE_LIT_WHILE_PRESSED | WIRE_PULSE_WHILE_HOVERED;
    m_ToolTipAux = 0;
}

// Retail: 0x005a3310
CWireStaticControl::~CWireStaticControl()
{
}

// Retail: 0x0053f330
bool CWireStaticControl::HitTest(Vector const* ray)
{
    return CWin3D::HitTest(ray);
}

// Retail: 0x005a3950
void CWireStaticControl::SetPosition(Vector const* newPosition)
{
    m_Attached = true;

    Vector placed;
    if ((m_PositionFlags & WIN_POSITION_ADD_OFFSET) != 0)
    {
        Vector attach;
        GetAttachPosition(&attach);
        placed.x = newPosition->x + attach.x;
        placed.y = attach.y + newPosition->y;
        placed.z = attach.z + newPosition->z;
    }
    else
    {
        placed = *newPosition;
    }
    CWinControl::SetPosition(&placed);

    if ((m_PositionFlags & WIN_POSITION_ADD_OFFSET) != 0)
    {
        m_WireCenter.x = Offset.x + Placement.translation.x;
        m_WireCenter.y = Offset.y + Placement.translation.y;
        m_WireCenter.z = Offset.z + Placement.translation.z;
    }
    else
    {
        m_WireCenter = Placement.translation;
    }
}

// Retail: 0x005a3a30
void CWireStaticControl::SetOrientation(Matrix const* newOrientation)
{
    // Does not turn the children, unlike CWinControl.
    m_Attached = true;
    Matrix attach;
    GetAttachOrientation(&attach);
    Matrix const result = MultiplyMatrices(*newOrientation, attach);
    Placement.rotation = result;
    m_WireOrientation = result;
}

// Retail: 0x005a3ea0
bool CWireStaticControl::Create(CWin3D* newParent, void* /*Data*/)
{
    // Also positions this control.
    CWin3D::Reparent(this, newParent);
    Win3DRegister(this);
    Flags = (unsigned char)((Flags & ~WIN3D_UNREGISTERED) | WIN3D_ACTIVE | WIN3D_VISIBLE);
    if (m_Parent != nullptr)
        m_Parent->SetPosition(&m_Parent->Placement.translation);
    return true;
}

void CWireStaticControl::UpdateBlink()
{
    if (!m_Blink)
        return;
    m_BlinkTimer += (float)GetClientFrameTimeCapped();
    while (m_BlinkTimer > WIRE_BLINK_SECONDS)
    {
        m_BlinkTimer -= WIRE_BLINK_SECONDS;
        m_BlinkPhase = !m_BlinkPhase;
    }
}

// Retail: 0x005a3aa0
void CWireStaticControl::Update()
{
    CWin3D::Update();
    UpdateBlink();
}

// A colour set by WIN_PROP_COLOUR replaces those of all states.
// Retail: 0x005a3420
void CWireStaticControl::Draw()
{
    if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_NEURONET) == 0)
        return;
    if (!HasFlag(WIN3D_VISIBLE))
        return;
    if ((m_WireState & WIRE_DRAW_INACTIVE) == 0 && !HasFlag(WIN3D_ACTIVE))
        return;
    if (m_Blink && m_BlinkPhase)
        return;

    DrawChildren();

    bool const savedLit = (m_WireState & WIRE_LIT) != 0;
    ColorRGBA8 colour;
    if (!HasFlag(WIN3D_ACTIVE))
    {
        m_WireState = (unsigned char)(m_WireState & ~(WIRE_PRESSED | WIRE_LIT));
        colour = {0x80, 0x80, 0x80, 0xff};
    }
    else if (savedLit || ((m_WireState & WIRE_LIT_WHILE_PRESSED) != 0 && (m_WireState & WIRE_PRESSED) != 0))
    {
        colour = {0xff, 0xff, 0x00, 0xff};
    }
    else if ((m_WireState & WIRE_FOCUSED) != 0 || ((m_WireState & WIRE_HOVERED) != 0 && (m_WireState & WIRE_PULSE_WHILE_HOVERED) != 0))
    {
        NNUIPulseBlend(&colour);
        ColorRGBA8 scratch = {0, 0, 0, 0};
        NNUIPulseBlend(&scratch);
    }
    else
    {
        colour = g_NNPaletteCyan;
    }
    if ((m_WireState & WIRE_ALWAYS_WHITE) != 0)
        colour = {0xff, 0xff, 0xff, 0xff};
    if (m_UseColour)
        colour = m_Colour;

    Vector const centre = {Placement.translation.x + Offset.x, Placement.translation.y + Offset.y,
                           Placement.translation.z + Offset.z};
    m_WireCenter = centre;
    Vector cornerA = {-HalfExtents.x, -HalfExtents.y, -HalfExtents.z};
    Vector cornerB = {-cornerA.x, cornerA.y, cornerA.z};

    if ((m_EdgeMask & WIRE_EDGE_BOTTOM) != 0)
        AddWireEdge(centre, cornerA, cornerB, colour);
    cornerA.x = -cornerA.x;
    cornerA.y = -cornerA.y;
    if ((m_EdgeMask & WIRE_EDGE_RIGHT) != 0)
        AddWireEdge(centre, cornerB, cornerA, colour);
    cornerB.x = -cornerB.x;
    cornerB.y = -cornerB.y;
    if ((m_EdgeMask & WIRE_EDGE_TOP) != 0)
        AddWireEdge(centre, cornerA, cornerB, colour);
    cornerA.x = -HalfExtents.x;
    cornerA.y = -HalfExtents.y;
    cornerA.z = -HalfExtents.z;
    if ((m_EdgeMask & WIRE_EDGE_LEFT) != 0)
        AddWireEdge(centre, cornerB, cornerA, colour);

    m_WireState = (unsigned char)((m_WireState & ~WIRE_LIT) | (savedLit ? WIRE_LIT : 0));
    PostDraw();

    if ((m_FlushFlags & WIRE2_FLUSH_BATCHERS) != 0)
    {
        Win3DImmedBatchFlushAll();
        Win3DImmedBatchReset();
    }
}

// Retail: 0x005a3c30
void CWireStaticControl::ShowToolTip()
{
    FeedWireToolTip(this, m_ToolTipAux);
}

// Retail: 0x005a3b00
intptr_t CWireStaticControl::SetProperty(int msg, uintptr_t param2, uintptr_t param3)
{
    switch (msg)
    {
    case WIN_PROP_LIT:
        m_WireState = (unsigned char)((m_WireState & ~WIRE_LIT) | ((param2 != 0) ? WIRE_LIT : 0));
        return 0;
    case WIN_NOTIFY_HIGHLIGHT:
        m_WireState = (unsigned char)(m_WireState | WIRE_FOCUSED);
        return 0;
    case WIN_NOTIFY_UNHIGHLIGHT:
        m_WireState = (unsigned char)(m_WireState & ~WIRE_FOCUSED);
        return 0;
    case WIN_PROP_COLOUR:
        m_Colour = *reinterpret_cast<ColorRGBA8 const*>(param2);
        m_UseColour = param3 == 1;
        return 0;
    case WIN_PROP_DRAW_INACTIVE:
        m_WireState = (unsigned char)(m_WireState & ~WIRE_DRAW_INACTIVE);
        if (param2 != 0)
            m_WireState = (unsigned char)(m_WireState | WIRE_DRAW_INACTIVE);
        return 0;
    case WIN_PROP_BLINK:
        m_Blink = false;
        if (param2 != 0)
            m_Blink = true;
        return 0;
    default:
        return CWinControl::SetProperty(msg, param2, param3);
    }
}

// Retail: 0x005a3360
void CWireStaticControl::Init(Vector const* newOffset, Vector const* newHalfExtents,
                             bool alwaysWhite, bool newNoZEnable,
                             int newToolTipIDs, unsigned newEdgeMask)
{
    m_EdgeMask = (newEdgeMask != 0) ? newEdgeMask : WIRE_EDGE_ALL;
    Offset = *newOffset;
    m_WireCenter.x = Offset.x + Placement.translation.x;
    m_WireCenter.y = Offset.y + Placement.translation.y;
    m_WireCenter.z = Offset.z + Placement.translation.z;
    HalfExtents = *newHalfExtents;
    m_WireState = (unsigned char)((m_WireState & ~WIRE_ALWAYS_WHITE) | (alwaysWhite ? WIRE_ALWAYS_WHITE : 0));
    m_NoZEnable = newNoZEnable;
    m_ToolTipIDs = newToolTipIDs;
}

CWireButtonControl::CWireButtonControl()
{
    m_ButtonState = (unsigned char)((m_ButtonState & ~WIRE_BUTTON_CAPTURED) | WIRE_BUTTON_ENABLED);
    m_CommandID = 0;
}

// Retail: 0x005a3db0
CWireButtonControl::~CWireButtonControl()
{
    if ((m_ButtonState & WIRE_BUTTON_CAPTURED) != 0)
        CWin3D::RemoveCapture(this);
}

// Retail: 0x005a42c0
bool CWireButtonControl::HitTest(Vector const* ray)
{
    return CWinControl::HitTest(ray);
}

// While pressed, the look and the parent follow the mouse off and back onto the button.
// Retail: 0x005a4080
void CWireButtonControl::Update()
{
    CWin3D::Update();
    UpdateBlink();

    if ((m_ButtonState & WIRE_BUTTON_CAPTURED) == 0)
        return;

    Vector ray;
    Win3DCursorRay(&ray);

    if (HitTest(&ray))
    {
        if ((m_WireState & WIRE_PRESSED) != 0)
            return;
        m_WireState = (unsigned char)(m_WireState | WIRE_PRESSED);
        TellParent(WIN_NOTIFY_CAPTURED_ENTER);
        if (m_Parent == nullptr)
            return;
        NNUIPulseReset();
        TellParent(WIN_NOTIFY_HIGHLIGHT);
        return;
    }
    if ((m_WireState & WIRE_PRESSED) == 0)
        return;
    m_WireState = (unsigned char)(m_WireState & ~WIRE_PRESSED);
    TellParent(WIN_NOTIFY_CAPTURED_LEAVE);
    TellParent(WIN_NOTIFY_UNHIGHLIGHT);
}

// Retail: 0x005a42d0
void CWireButtonControl::MouseEnter(Vector const* /*ray*/)
{
    if (m_Parent != nullptr)
    {
        NNUIPulseReset();
        TellParent(WIN_NOTIFY_HIGHLIGHT);
    }
    m_WireState = (unsigned char)(m_WireState | WIRE_HOVERED);
    if ((m_ButtonState & WIRE_BUTTON_ENABLED) != 0)
        PlayUIRolloverSound();
}

// Retail: 0x005a4330
void CWireButtonControl::MouseLeave(Vector const* /*ray*/)
{
    if (m_ToolTipIDs != 0)
        NNToolTipHideGlobal();
    TellParent(WIN_NOTIFY_UNHIGHLIGHT);
    m_WireState = (unsigned char)(m_WireState & ~WIRE_HOVERED);
}

// Activates on the release over the button.
// Retail: 0x005a4380
bool CWireButtonControl::MouseEvent(Win3DMouseEvent const* event)
{
    if ((m_ButtonState & WIRE_BUTTON_ENABLED) == 0)
        return false;
    if (IsMouseHeldElsewhere())
        return false;

    if ((m_ButtonState & WIRE_BUTTON_CAPTURED) != 0)
    {
        if (event->Button != WIN3D_MOUSE_LEFT || event->Action != WIN3D_MOUSE_RELEASE)
            return false;
        m_WireState = (unsigned char)(m_WireState & ~WIRE_PRESSED);
        m_ButtonState = (unsigned char)(m_ButtonState & ~WIRE_BUTTON_CAPTURED);
        CWin3D::RemoveCapture(this);

        Vector ray;
        Win3DCursorRayFromNearPlane(&ray);

        if (!HitTest(&ray))
        {
            TellParent(WIN_NOTIFY_RELEASE);
            m_WireState = (unsigned char)(m_WireState & ~WIRE_HOVERED);
            return true;
        }

        PlayButtonClickSound(m_SoundSlot, m_SoundName);

        if ((m_ButtonState & WIRE_BUTTON_DOUBLE_CLICK) != 0)
        {
            // A parent that does not handle the double click gets a click.
            if (TellParent(WIN_NOTIFY_DOUBLE_CLICK) == 0)
                TellParent(WIN_NOTIFY_CLICK);
            return true;
        }
        Activate();
        return true;
    }

    if (event->Button != WIN3D_MOUSE_LEFT)
        return false;
    if (event->Action != WIN3D_MOUSE_PRESS && event->Action != WIN3D_MOUSE_DOUBLE_CLICK)
        return false;
    if (event->Action == WIN3D_MOUSE_DOUBLE_CLICK)
        m_ButtonState = (unsigned char)(m_ButtonState | WIRE_BUTTON_DOUBLE_CLICK);
    else
        m_ButtonState = (unsigned char)(m_ButtonState & ~WIRE_BUTTON_DOUBLE_CLICK);
    TellParent(WIN_NOTIFY_PRESS);
    m_WireState = (unsigned char)(m_WireState | WIRE_PRESSED);
    m_ButtonState = (unsigned char)(m_ButtonState | WIRE_BUTTON_CAPTURED);
    if (m_Parent != nullptr)
    {
        NNUIPulseReset();
        TellParent(WIN_NOTIFY_HIGHLIGHT);
    }
    CWin3D::PushCapture(this);
    return true;
}

// Retail: 0x005a46c0
void CWireButtonControl::ShowToolTip()
{
    FeedWireToolTip(this, m_CommandID);
}

// Retail: 0x005a4690
intptr_t CWireButtonControl::SetProperty(int msg, uintptr_t param2, uintptr_t param3)
{
    if (msg == BUTTON_PROP_GET_COMMAND)
    {
        *reinterpret_cast<int*>(param2) = m_CommandID;
        return 0;
    }
    return CWireStaticControl::SetProperty(msg, param2, param3);
}

// Retail: 0x005a3e50
void CWireButtonControl::Activate()
{
    if (m_CommandID != 0)
    {
        HUDPostCommand((unsigned)m_CommandID, false);
        return;
    }
    TellParent(WIN_NOTIFY_CLICK);
}

// Retail: 0x005a3ee0
void CWireButtonControl::Init(char const* newSoundName, Vector const* newOffset,
                             Vector const* newHalfExtents, bool alwaysWhite,
                             bool newNoZEnable, int newToolTipIDs, int newCommandID,
                             unsigned newEdgeMask)
{
    CWireStaticControl::Init(newOffset, newHalfExtents, alwaysWhite, newNoZEnable,
                            newToolTipIDs, newEdgeMask);
    m_CommandID = newCommandID;
    StoreSoundName(newSoundName);
}

CRichTextWireButtonControl::CRichTextWireButtonControl()
{
    m_TextWinRef = &m_TextWin;
    m_TextWin = nullptr;
}

CRichTextWireButtonControl::~CRichTextWireButtonControl()
{
}

// The text is a child window that takes no mouse input.
// Retail: 0x005a4810
void CRichTextWireButtonControl::Init(char const* newSoundName, Vector const* newOffset,
                                     Vector const* newHalfExtents, bool alwaysWhite,
                                     bool newNoZEnable, int newToolTipIDs,
                                     unsigned captionIDs, int newCommandID,
                                     unsigned newEdgeMask)
{
    CWireStaticControl::Init(newOffset, newHalfExtents, alwaysWhite, newNoZEnable,
                            newToolTipIDs, newEdgeMask);
    m_CommandID = newCommandID;
    StoreSoundName(newSoundName);

    std::string nickname(GetName());
    nickname.append("Text");
    m_TextWin = static_cast<CRichTextWin*>(
        WinFactoryCreate(nickname.c_str(), "RichTextWin", this, nullptr));
    if (m_TextWin == nullptr)
        return;

    // At the upper left corner of the box.
    Vector attachOffset;
    attachOffset.x = Offset.x - HalfExtents.x;
    attachOffset.y = Offset.y + HalfExtents.y;
    attachOffset.z = Offset.z;
    m_TextWin->SetAttachOffset(&attachOffset);
    m_TextWin->SetNormSize(HalfExtents.x + HalfExtents.x,
                         HalfExtents.y + HalfExtents.y);
    m_TextWin->SetAutoScrollbar(false);
    m_TextWin->SetNeverHit(true);
    m_TextWin->SetAlignMode(RICH_ALIGN_MIDDLE);

    if (captionIDs == 0)
        return;

    RenderDisplayList caption;
    CStyleNode style(TEXT_STYLE_BUTTON);
    RdlAppendNode(caption, style.Clone());
    CJustifyNode justify(TEXT_JUSTIFY_CENTER);
    RdlAppendNode(caption, justify.Clone());
    LoadIDsIntoRdl(captionIDs, caption);
    m_TextWin->AppendContent(caption);
}

// Retail: 0x005a4b50
void CWireStaticControl::JoinColumn(CWinControl* const* controls, int count)
{
    CWireStaticControl* prev = nullptr;
    for (int index = 0; index < count; ++index)
    {
        CWireStaticControl* const cur = static_cast<CWireStaticControl*>(controls[index]);
        CWireStaticControl* const next = (index + 1 != count)
                                            ? static_cast<CWireStaticControl*>(controls[index + 1])
                                            : nullptr;

        // Under the mouse or focused, without a selected neighbour.
        unsigned char const state = cur->m_WireState;
        bool const focused = (state & WIRE_FOCUSED) != 0;
        bool alone = false;
        if (focused || (state & WIRE_HOVERED) != 0)
        {
            alone = true;
            if (next != nullptr && (next->m_WireState & WIRE_LIT) != 0)
                alone = false;
            else if (prev != nullptr && (prev->m_WireState & WIRE_LIT) != 0)
                alone = false;
        }

        if (next == nullptr || !next->HasFlag(WIN3D_VISIBLE) || !next->HasFlag(WIN3D_ACTIVE)
            || (cur->m_WireState & WIRE_LIT) != 0 || alone)
        {
            cur->m_EdgeMask = WIRE_EDGE_ALL;
        }
        else if (!focused && (cur->m_WireState & WIRE_HOVERED) == 0)
        {
            if (prev != nullptr && (prev->m_WireState & (WIRE_HOVERED | WIRE_FOCUSED | WIRE_LIT)) != 0)
                cur->m_EdgeMask = WIRE_EDGE_RIGHT | WIRE_EDGE_LEFT;
            else
                cur->m_EdgeMask = WIRE_EDGE_TOP | WIRE_EDGE_RIGHT | WIRE_EDGE_LEFT;
        }
        else
        {
            cur->m_EdgeMask = WIRE_EDGE_RIGHT | WIRE_EDGE_LEFT;
            if (prev == nullptr || (prev->m_WireState & WIRE_LIT) == 0)
                cur->m_EdgeMask = WIRE_EDGE_TOP | WIRE_EDGE_RIGHT | WIRE_EDGE_LEFT;
            if ((next->m_WireState & WIRE_LIT) == 0)
                cur->m_EdgeMask |= WIRE_EDGE_BOTTOM;
        }

        // When only the lower row has its own colour, the upper row draws the shared edge.
        if (prev != nullptr && (prev->m_EdgeMask & WIRE_EDGE_BOTTOM) == 0 &&
            (cur->m_EdgeMask & WIRE_EDGE_TOP) != 0 && !prev->m_UseColour && cur->m_UseColour)
        {
            prev->m_EdgeMask |= WIRE_EDGE_BOTTOM;
            cur->m_EdgeMask &= ~(unsigned)WIRE_EDGE_TOP;
        }

        prev = cur;
    }
}
