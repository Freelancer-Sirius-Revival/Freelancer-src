// The button controls.
//
// Retail: freelancer.exe, class ButtonControl.

#include "NNButtonControl.h"
#include "Space/HUD/WidescreenHUDShiftScope.h"

#include "Core/GameOptions.h"
#include "Core/FrameTimer.h"
#include "Interface/EventHandler.h"
#include "Common/Mouse.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Interface/UISounds.h"
#include "ButtonMontage.h"
#include "NNToolTipControl.h"
#include "UIPulse.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/Cameras/ThirdPersonCamera.h"
#include "ToolTipHoverInfo.h"
#include "Interface/Win3D.h"
#include "Interface/Win3DEngineSubmit.h"
#include "Common/Graphics/OpenGL.h"
#include "Interface/WinFactory.h"

#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/DecompExtended.h"
#include "Resources/StringIDs.h"
#include "X86Math/X86Math.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"

#include <math.h>
#include <string.h>

CWinfactory<CNNButtonControl> g_ButtonControlFactory("ButtonControl");
CWinfactory<CNNToggleButtonControl> g_ToggleButtonControlFactory("ToggleButtonControl");
CWinfactory<CNNRichTextButtonControl> g_RichTextButtonControlFactory("RichTextButtonControl");

namespace
{
    // Colour of a selected or pressed button, without and with "action_button".
    ColorRGBA8 s_ButtonSelectedColour = {0xff, 0xff, 0x00, 0xff};
    ColorRGBA8 s_ActionButtonSelectedColour = {0xff, 0xff, 0x00, 0xff};

    const DecompExtended::Key BUTTON_KEYS[] = {
        DecompExtended::Colour("Interface", "button_selected_colour", &s_ButtonSelectedColour,
                             DecompExtended::Rgba(255, 255, 0, 255), DecompExtended::COLOUR_RGBA,
                             DecompExtended::SIDE_CLIENT,
                             "Colour of a selected 3D button (or one lit while pressed); its "
                             "glow stays yellow."),
        DecompExtended::Colour("Interface", "action_button_selected_colour",
                             &s_ActionButtonSelectedColour, DecompExtended::Rgba(255, 255, 0, 255),
                             DecompExtended::COLOUR_RGBA, DecompExtended::SIDE_CLIENT,
                             "Colour of a selected 3D button marked action_button (in its "
                             "control's ini or by the code that creates it); its glow stays "
                             "yellow."),
    };

    DecompExtended::Registration s_ButtonKeysRegistration(BUTTON_KEYS);

    float const BUTTON_BLINK_SECONDS = 1.0f;
    // Below or above these angles, in degrees, a mesh that turns back stops at 0.
    float const SPIN_REST_LOW_DEGREES = 1.0f;
    double const SPIN_REST_HIGH_DEGREES = 359.0;
    // Size of an icon without a tile.
    float const DEFAULT_ICON_SIZE = 0.022f;
    float const SQRT2 = 1.41421354f;

    bool HasInstance(CWinControl const* control)
    {
        return control->GetMeshHolder().EngineInstance !=
               INVALID_INSTANCE_INDEX;
    }

    // Compared without case. Null when no tile has the name.
    ButtonMontageTile* FindMontageTileForPath(char const* path)
    {
        if (!g_ButtonMontageLoaded)
            LoadButtonMontage();
        int const count = (int)g_ButtonMontageTiles.size();
        for (int index = 0; index < count; ++index)
        {
            if (_stricmp(g_ButtonMontageTiles[index].Name.c_str(), path) == 0)
                return &g_ButtonMontageTiles[index];
        }
        return nullptr;
    }

    // Draws the icon, or the mesh when there is no icon.
    // Retail: 0x00559aa0
    void ButtonDrawBody(CNNButtonControl* button, ColorRGBA8 const& colour)
    {
        float size = DEFAULT_ICON_SIZE;
        ButtonMontageTile* const tile = button->MontageTile;
        if (tile != nullptr)
        {
            size = tile->Scale;
            if (size == 0.0f)
            {
                Vector centre;
                DALib::g_Engine->GetInstanceExtent(button->GetMeshHolder().EngineInstance, INSTANCE_EXTENT_SELF, &size,
                                                 &centre);
            }
        }
        size = size * SQRT2;

        Vector where;
        if (HasInstance(button))
        {
            const Vector* const placed = button->GetMeshHolder().GetPosition();
            where = *placed;
        }
        else
        {
            where.x = button->Offset.x + button->Placement.translation.x;
            where.y = button->Placement.translation.y + button->Offset.y;
            where.z = button->Placement.translation.z + button->Offset.z;
        }

        if (NNMontageDrawTileAt(tile, &where, colour, size, MONTAGE_MIRROR_NONE, 0.0f))
            return;
        if (!HasInstance(button))
            return;
        button->GetMeshHolder().SetColor(colour);
        button->GetMeshHolder().SubmitWin3DEngineInstance(Win3DGetCamera(), false, 1.0f, 0);
    }
} // namespace

// Retail: 0x0055a490
void ButtonKeyCommandLookup(char const* keyName, int* outCommandID, int* outToolTipIDs)
{
    *outCommandID = 0;
    *outToolTipIDs = 0;
    if (_stricmp(keyName, "tractor") == 0)
    {
        *outCommandID = USER_TRACTOR_BEAM;
        *outToolTipIDs = IDS_TIP_TOGGLE_TRACTOR_BEAM;
        return;
    }
    if (_stricmp(keyName, "next") == 0)
    {
        *outCommandID = USER_NEXT_TARGET;
        *outToolTipIDs = IDS_TIP_NEXT_TARGET;
        return;
    }
    if (_stricmp(keyName, "prev") == 0)
    {
        *outCommandID = USER_PREV_TARGET;
        *outToolTipIDs = IDS_TIP_PREVIOUS_TARGET;
        return;
    }
    if (_stricmp(keyName, "next_subtarget") == 0)
    {
        *outCommandID = USER_NEXT_SUBTARGET;
        *outToolTipIDs = IDS_TIP_NEXT_SUB_TARGET;
        return;
    }
    if (_stricmp(keyName, "prev_subtarget") == 0)
    {
        *outCommandID = USER_PREV_SUBTARGET;
        *outToolTipIDs = IDS_TIP_PREVIOUS_SUB_TARGET;
    }
}

// Retail: 0x0055a560
CNNButtonControl::CNNButtonControl()
    : m_ToolTip2IDs(0)
    , m_ButtonBits(0)
    , m_ButtonOptionBits(0)
    , m_Spin(false)
    , m_Blink(false)
    , m_BlinkPhase(false)
    , m_UseColour(false)
    , m_Glow(false)
    , MontageTile(nullptr)
    , m_SpinAngle(0.0f)
    , m_SpinSpeed(180.0f)
    , m_BlinkTimer(0.0f)
    , m_GlowARGB(0)
    , m_CommandID(0)
    , m_UISoundSlot(0)
{
    m_Colour = {0, 0, 0, 0};
    m_ButtonBits = (unsigned char)(m_ButtonBits & BUTTON_DOUBLE_CLICK);
    m_ButtonOptionBits = (unsigned char)((m_ButtonOptionBits & ~(BUTTON_NO_MESH_RENDER | BUTTON_DRAW_WHILE_INACTIVE)) |
        BUTTON_ENABLED | BUTTON_LIGHT_WHILE_PRESSED | BUTTON_PULSE_WHEN_HOVERED);
}

// Retail: 0x0055d610
CNNButtonControl::~CNNButtonControl()
{
    if ((m_ButtonBits & BUTTON_CAPTURED) != 0)
        CWin3D::RemoveCapture(this);
}

// Retail: 0x0055b4a0
void CNNButtonControl::SetPosition(Vector const* newPosition)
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

    if (!HasInstance(this))
        return;
    Vector instance;
    if ((m_PositionFlags & WIN_POSITION_ADD_OFFSET) != 0)
    {
        instance.x = Offset.x + Placement.translation.x;
        instance.y = Offset.y + Placement.translation.y;
        instance.z = Offset.z + Placement.translation.z;
    }
    else
    {
        instance = Placement.translation;
    }
    DALib::g_Engine->SetInstancePosition(m_MeshHolder.EngineInstance, &instance);
    DALib::g_Engine->UpdateInstance(m_MeshHolder.EngineInstance, 0, 0.0f);
}

// Retail: 0x0055b5c0
void CNNButtonControl::SetOrientation(Matrix const* newOrientation)
{
    // Does not turn the children, unlike CWinControl.
    m_Attached = true;
    Matrix attach;
    GetAttachOrientation(&attach);
    Placement.rotation = MultiplyMatrices(*newOrientation, attach);
    if (!HasInstance(this))
        return;
    DALib::g_Engine->SetInstanceOrientation(m_MeshHolder.EngineInstance, &Placement.rotation);
    DALib::g_Engine->UpdateInstance(m_MeshHolder.EngineInstance, 0, 0.0f);
}

// Later keys replace what earlier ones set; "event" and "tooltip" both set the tool tip.
// Retail: 0x0055a6b0
bool CNNButtonControl::Create(CWin3D* newParent, void* data)
{
    CWin3D::Reparent(this, newParent);
    Win3DRegister(this);
    Flags = (unsigned char)((Flags & ~WIN3D_UNREGISTERED) | WIN3D_ACTIVE | WIN3D_VISIBLE);

    INIReader* const ini = static_cast<INIReader*>(data);
    if (ini != nullptr)
    {
        while (ini->ReadValue())
        {
            if (ini->IsValue("mesh"))
            {
                SetMesh(ini->GetValueString(), 0);
                continue;
            }
            if (ini->IsValue("mesh2"))
            {
                m_Mesh2.assign(ini->GetValueString());
                continue;
            }
            if (ini->IsValue("button_sound"))
            {
                char const* const value = ini->GetValueString();
                if (value[0] == '\0')
                    continue;
                m_SoundName.assign(value);
                m_UISoundSlot = FindUISoundSlot(m_SoundName.c_str());
                continue;
            }
            if (ini->IsValue("event"))
            {
                char const* const value = ini->GetValueString();
                if (value != nullptr && value[0] == '\0')
                    continue;
                ButtonKeyCommandLookup(value, &m_CommandID, &m_ToolTipIDs);
                if (m_CommandID != 0 || m_ToolTipIDs != 0)
                    RefreshAttachment();
                continue;
            }
            if (ini->IsValue("offset"))
            {
                Offset = ini->GetVector();
                if (!HasInstance(this))
                    continue;

                Vector placed;
                placed.z = Offset.z + Placement.translation.z;
                placed.y = Offset.y + Placement.translation.y;
                placed.x = Placement.translation.x + Offset.x;
                DALib::g_Engine->SetInstancePosition(m_MeshHolder.EngineInstance, &placed);
                DALib::g_Engine->UpdateInstance(m_MeshHolder.EngineInstance, 0, 0.0f);
                continue;
            }
            if (ini->IsValue("hardpoint"))
            {
                // Does not set m_HardpointName.
                MatrixSetIdentity(m_AttachXform.rotation);
                m_AttachXform.translation = {0.0f, 0.0f, 0.0f};
                if (newParent == nullptr)
                    continue;
                CWinControl* const parentControl = newParent->AsWinControl();
                if (parentControl == nullptr)
                    continue;
                parentControl->GetHardpointTransform(ini->GetValueString(), &m_AttachXform);
                continue;
            }
            if (ini->IsValue("mouse_size"))
            {
                HalfExtents = ini->GetVector();
                continue;
            }
            if (ini->IsValue("no_mesh_render"))
            {
                unsigned char const bit = (ini->GetValueFloat(0) != 0.0f) ? BUTTON_NO_MESH_RENDER : 0;
                m_ButtonOptionBits = (unsigned char)((m_ButtonOptionBits & ~BUTTON_NO_MESH_RENDER) | bit);
                continue;
            }
            if (ini->IsValue("action_button"))
            {
                unsigned char const bit = (ini->GetValueFloat(0) != 0.0f) ? BUTTON_ACTION : 0;
                m_ButtonBits = (unsigned char)((m_ButtonBits & ~BUTTON_ACTION) | bit);
                continue;
            }
            if (ini->IsValue("no_color_change"))
            {
                unsigned char const bit = (ini->GetValueFloat(0) != 0.0f) ? BUTTON_NO_COLOR_CHANGE : 0;
                m_ButtonBits = (unsigned char)((m_ButtonBits & ~BUTTON_NO_COLOR_CHANGE) | bit);
                continue;
            }
            if (ini->IsValue("no_z_enable"))
            {
                m_NoZEnable = ini->GetValueFloat(0) != 0.0f;
                continue;
            }
            if (ini->IsValue("tooltip"))
            {
                m_ToolTipIDs = (int)ini->GetValueFloat(0);
                continue;
            }
            if (ini->IsValue("tooltip2"))
                m_ToolTip2IDs = (int)ini->GetValueFloat(0);
        }

        MontageTile = FindMontageTileForPath(m_MeshPath);
    }

    // Also positions this control.
    if (m_Parent != nullptr)
        m_Parent->SetPosition(&m_Parent->Placement.translation);
    return true;
}

// Retail: 0x0055b660
void CNNButtonControl::Update()
{
    CWin3D::Update();

    // While pressed, the look and the parent follow the mouse off and back onto the button.
    if ((m_ButtonBits & BUTTON_CAPTURED) != 0)
    {
        Vector ray;
        Win3DCursorRay(&ray);
        if (HitTest(&ray))
        {
            if ((m_ButtonBits & BUTTON_LIT_WHILE_PRESSED) == 0)
            {
                m_ButtonBits = (unsigned char)(m_ButtonBits | BUTTON_LIT_WHILE_PRESSED);
                TellParent(WIN_NOTIFY_CAPTURED_ENTER);
                if (m_Parent != nullptr)
                {
                    NNUIPulseReset();
                    TellParent(WIN_NOTIFY_HIGHLIGHT);
                }
            }
        }
        else if ((m_ButtonBits & BUTTON_LIT_WHILE_PRESSED) != 0)
        {
            m_ButtonBits = (unsigned char)(m_ButtonBits & ~BUTTON_LIT_WHILE_PRESSED);
            TellParent(WIN_NOTIFY_CAPTURED_LEAVE);
            TellParent(WIN_NOTIFY_UNHIGHLIGHT);
        }
    }

    if (!m_Blink)
        return;
    m_BlinkTimer += (float)GetClientFrameTimeCapped();
    while (m_BlinkTimer > BUTTON_BLINK_SECONDS)
    {
        m_BlinkTimer -= BUTTON_BLINK_SECONDS;
        m_BlinkPhase = !m_BlinkPhase;
    }
}

// Order: children, body, glow. A turning button shows its mesh, not the icon, while the mouse is
// over it.
// Retail: 0x0055af90
void CNNButtonControl::Draw()
{
    // Decomp-only: some owners draw their children without the loop of Win3D, so the shift is set
    // here.
    WidescreenHUDShiftScope const widescreenScope(WidescreenHUDShiftPixelsFor(this), true);
    m_GlowARGB = 0;
    if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_NEURONET) == 0)
        return;
    if (GetGameOption(GAME_OPT_DRAW_BUTTON_CONTROLS) == 0)
        return;
    if (!HasFlag(WIN3D_VISIBLE))
        return;
    if ((m_ButtonOptionBits & BUTTON_DRAW_WHILE_INACTIVE) == 0 && !HasFlag(WIN3D_ACTIVE))
        return;
    if (m_Blink && m_BlinkPhase)
        return;

    DrawChildren();
    bool const savedSelected = (m_ButtonBits & BUTTON_SELECTED) != 0;

    if (m_Spin)
        UpdateSpin();

    ColorRGBA8 glow = {0, 0, 0, 0};
    ColorRGBA8 body = {0, 0, 0, 0};
    if (!HasFlag(WIN3D_ACTIVE))
    {
        m_ButtonBits = (unsigned char)(m_ButtonBits & ~(BUTTON_SELECTED | BUTTON_LIT_WHILE_PRESSED));
        glow = {0x80, 0x80, 0x80, 0xff};
        body = {0x80, 0x80, 0x80, 0xff};
    }
    else if ((m_ButtonBits & BUTTON_SELECTED) != 0 || ((m_ButtonOptionBits & BUTTON_LIGHT_WHILE_PRESSED) != 0 && (m_ButtonBits & BUTTON_LIT_WHILE_PRESSED) != 0))
    {
        glow = {0xff, 0xff, 0x00, 0xff};
        body = (m_ButtonBits & BUTTON_ACTION) != 0 ? s_ActionButtonSelectedColour
                                                   : s_ButtonSelectedColour;
    }
    else if ((m_ButtonBits & BUTTON_FOCUSED) != 0 ||
             ((m_ButtonBits & BUTTON_HOVERED) != 0 &&
              (m_ButtonOptionBits & BUTTON_PULSE_WHEN_HOVERED) != 0))
    {
        NNUIPulseBlend(&body);
        NNUIPulseBlend(&glow);
    }
    else
    {
        glow = g_NNPaletteCyan;
        body = g_NNPaletteCyan;
    }
    if ((m_ButtonBits & BUTTON_NO_COLOR_CHANGE) != 0)
        body = {0xff, 0xff, 0xff, 0xff};
    if (m_UseColour)
    {
        body = m_Colour;
        glow = m_Colour;
    }

    if ((m_ButtonOptionBits & BUTTON_NO_MESH_RENDER) == 0)
    {
        if (m_Spin && (m_ButtonBits & BUTTON_HOVERED) != 0)
        {
            if (HasInstance(this))
            {
                m_MeshHolder.SetColor(body);
                m_MeshHolder.SubmitWin3DEngineInstance(Win3DGetCamera(), false, 1.0f, 0);
            }
        }
        else
        {
            ButtonDrawBody(this, body);
        }
    }

    Win3DDisable(WIN3D_DEPTH_TEST);
    if (((m_ButtonOptionBits & BUTTON_NO_MESH_RENDER) != 0 || m_Glow) && HasInstance(this))
    {
        m_GlowARGB = ((unsigned long)glow.a << 24) |
                   ((unsigned long)glow.r << 16) |
                   ((unsigned long)glow.g << 8) |
                   (unsigned long)glow.b;
        SubmitWin3DTintedEngineInstanceWrapped(Win3DGetCamera(), m_MeshHolder.EngineInstance,
                                              true, glow, true, 1.0f, 0);
    }
    Win3DDisable(WIN3D_DEPTH_TEST);

    m_ButtonBits = (unsigned char)((m_ButtonBits & ~BUTTON_SELECTED) | (savedSelected ? BUTTON_SELECTED : 0));
    PostDraw();
}

// Turns while the mouse is over the button, then back to 0 the short way at twice the speed.
void CNNButtonControl::UpdateSpin()
{
    double const frame = GetClientFrameTimeCapped();
    if (m_SpinSpeed > 0.0f)
    {
        double const step = frame * m_SpinSpeed;
        if ((m_ButtonBits & BUTTON_HOVERED) != 0)
        {
            m_SpinAngle = (float)(step + m_SpinAngle);
        }
        else if (m_SpinAngle > 180.0f)
        {
            double const angle = step + step + m_SpinAngle;
            m_SpinAngle = (float)angle;
            if (angle > SPIN_REST_HIGH_DEGREES)
                m_SpinAngle = 0.0f;
        }
        else
        {
            double const angle = m_SpinAngle - (step + step);
            m_SpinAngle = (float)angle;
            if (angle < SPIN_REST_LOW_DEGREES)
                m_SpinAngle = 0.0f;
        }
    }
    if (m_SpinAngle >= 360.0f)
        m_SpinAngle = m_SpinAngle - 360.0f;
    else if (m_SpinAngle <= -360.0f)
        m_SpinAngle = m_SpinAngle + 360.0f;

    Vector angles = {0.0f, m_SpinAngle, 0.0f};
    Matrix spun = RotateMatrix(angles);
    DALib::g_Engine->SetInstanceOrientation(m_MeshHolder.EngineInstance, &spun);
    DALib::g_Engine->UpdateInstance(m_MeshHolder.EngineInstance, 0, 0.0f);
}

// Retail: 0x0055b8a0
void CNNButtonControl::MouseEnter(Vector const* /*ray*/)
{
    if (m_Parent != nullptr)
    {
        NNUIPulseReset();
        TellParent(WIN_NOTIFY_HIGHLIGHT);
    }
    m_ButtonBits = (unsigned char)(m_ButtonBits | BUTTON_HOVERED);
    if ((m_ButtonOptionBits & BUTTON_ENABLED) != 0)
        PlayUIRolloverSound();
}

// Retail: 0x0055b900
void CNNButtonControl::MouseLeave(Vector const* /*ray*/)
{
    if (m_ToolTipIDs != 0)
        NNToolTipHideGlobal();
    TellParent(WIN_NOTIFY_UNHIGHLIGHT);
    m_ButtonBits = (unsigned char)(m_ButtonBits & ~BUTTON_HOVERED);
}

// Activates on the release over the button. A double click only tells the parent.
// Retail: 0x0055b950
bool CNNButtonControl::MouseEvent(Win3DMouseEvent const* event)
{
    if ((m_ButtonOptionBits & BUTTON_ENABLED) == 0)
        return false;
    if (IsMouseHeldElsewhere())
        return false;

    if ((m_ButtonBits & BUTTON_CAPTURED) != 0)
    {
        if (event->Button != WIN3D_MOUSE_LEFT || event->Action != WIN3D_MOUSE_RELEASE)
            return false;
        m_ButtonBits = (unsigned char)(m_ButtonBits & ~(BUTTON_CAPTURED | BUTTON_LIT_WHILE_PRESSED));
        CWin3D::RemoveCapture(this);

        Vector ray;
        Win3DCursorRayFromNearPlane(&ray);

        if (!HitTest(&ray))
        {
            TellParent(WIN_NOTIFY_RELEASE);
            m_ButtonBits = (unsigned char)(m_ButtonBits & ~BUTTON_HOVERED);
            return true;
        }

        PlayButtonClickSound(m_UISoundSlot, m_SoundName);

        if ((m_ButtonBits & BUTTON_DOUBLE_CLICK) != 0)
        {
            TellParent(WIN_NOTIFY_DOUBLE_CLICK);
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
        m_ButtonBits = (unsigned char)(m_ButtonBits | BUTTON_DOUBLE_CLICK);
    else
        m_ButtonBits = (unsigned char)(m_ButtonBits & ~BUTTON_DOUBLE_CLICK);
    TellParent(WIN_NOTIFY_PRESS);
    m_ButtonBits = (unsigned char)(m_ButtonBits | BUTTON_CAPTURED | BUTTON_LIT_WHILE_PRESSED);
    if (m_Parent != nullptr)
    {
        NNUIPulseReset();
        TellParent(WIN_NOTIFY_HIGHLIGHT);
    }
    CWin3D::PushCapture(this);
    return true;
}

// The command is given so that the tool tip can show its key.
// Retail: 0x0055bde0
void CNNButtonControl::ShowToolTip()
{
    ToolTipHoverInfo info;
    info.IDs = m_ToolTipIDs;
    info.IDsAlt = m_ToolTipIDs;
    info.AuxField = m_CommandID;
    if (HasInstance(this))
    {
        Transform xform = *DALib::g_Engine->GetInstanceTransform(m_MeshHolder.EngineInstance);
        info.WorldPos[0] = xform.translation.x;
        info.WorldPos[1] = xform.translation.y;
        info.WorldPos[2] = xform.translation.z;
    }
    else
    {
        info.WorldPos[0] = Placement.translation.x + Offset.x;
        info.WorldPos[1] = Offset.y + Placement.translation.y;
        info.WorldPos[2] = Offset.z + Placement.translation.z;
    }
    info.HalfExtents[0] = HalfExtents.x;
    info.HalfExtents[1] = HalfExtents.y;
    info.HalfExtents[2] = HalfExtents.z;
    info.Live = true;
    NNToolTipFeedHover(&info);
}

// Retail: 0x0055bc30
intptr_t CNNButtonControl::SetProperty(int msg, uintptr_t param2, uintptr_t param3)
{
    switch (msg)
    {
    case WIN_PROP_LIT:
        m_ButtonBits = (unsigned char)((m_ButtonBits & ~BUTTON_SELECTED) |
                                       (param2 != 0 ? BUTTON_SELECTED : 0));
        return 0;
    case WIN_NOTIFY_HIGHLIGHT:
        m_ButtonBits = (unsigned char)(m_ButtonBits | BUTTON_FOCUSED);
        return 0;
    case WIN_NOTIFY_UNHIGHLIGHT:
        m_ButtonBits = (unsigned char)(m_ButtonBits & ~BUTTON_FOCUSED);
        return 0;
    case BUTTON_PROP_GET_COMMAND:
        *reinterpret_cast<int*>(param2) = m_CommandID;
        return 0;
    case BUTTON_PROP_NO_MESH_RENDER:
        m_ButtonOptionBits = (unsigned char)((m_ButtonOptionBits & ~BUTTON_NO_MESH_RENDER) |
                                             (param2 != 0 ? BUTTON_NO_MESH_RENDER : 0));
        return 0;
    case WIN_PROP_COLOUR:
        m_Colour = *reinterpret_cast<ColorRGBA8 const*>(param2);
        m_UseColour = param3 == 1;
        return 0;
    case WIN_PROP_DRAW_INACTIVE:
        m_ButtonOptionBits = (unsigned char)((m_ButtonOptionBits & ~BUTTON_DRAW_WHILE_INACTIVE) |
                                             (param2 != 0 ? BUTTON_DRAW_WHILE_INACTIVE : 0));
        return 0;
    case BUTTON_PROP_GLOW:
        m_Glow = param2 != 0;
        return 0;
    case BUTTON_PROP_SPIN:
        m_Spin = param2 == 1;
        return 0;
    case WIN_PROP_BLINK:
        m_Blink = param2 != 0;
        return 0;
    default:
        return CWinControl::SetProperty(msg, param2, param3);
    }
}

// Retail: 0x0055a660
void CNNButtonControl::Activate()
{
    if (m_CommandID != 0)
    {
        HUDPostCommand((unsigned)m_CommandID, false);
        return;
    }
    TellParent(WIN_NOTIFY_CLICK);
}

// The command and tool tip ids replace those found by keyCommandName.
// Retail: 0x0055ac30
void CNNButtonControl::Init(char const* newMeshPath, char const* newMesh2,
                           char const* newSoundName, char const* keyCommandName,
                           Vector const* newOffset, char const* hardpoint,
                           Vector const* newHalfExtents, bool noMeshRender,
                           bool actionButton, bool noColorChange,
                           bool newNoZEnable, int newToolTipIDs, int newToolTip2IDs,
                           int newCommandID)
{
    if (newMeshPath != nullptr)
    {
        strcpy(m_MeshPath, newMeshPath);
        MontageTile = FindMontageTileForPath(m_MeshPath);
        // The scale of a tile is the icon's size, so no mesh is needed when it is set.
        if (MontageTile == nullptr || MontageTile->Scale == 0.0f)
            SetMesh(newMeshPath, 0);
    }
    if (newMesh2 != nullptr)
        m_Mesh2.assign(newMesh2);
    if (newSoundName != nullptr && newSoundName[0] != '\0')
    {
        m_SoundName.assign(newSoundName);
        m_UISoundSlot = FindUISoundSlot(m_SoundName.c_str());
    }
    if (keyCommandName != nullptr && keyCommandName[0] != '\0')
    {
        ButtonKeyCommandLookup(keyCommandName, &m_CommandID, &m_ToolTipIDs);
        if (m_CommandID != 0 || m_ToolTipIDs != 0)
            RefreshAttachment();
    }

    Offset = *newOffset;
    if (HasInstance(this))
    {
        Vector const placed = Offset + Placement.translation;
        DALib::g_Engine->SetInstancePosition(m_MeshHolder.EngineInstance, &placed);
        DALib::g_Engine->UpdateInstance(m_MeshHolder.EngineInstance, 0, 0.0f);
    }

    if (hardpoint != nullptr)
    {
        strcpy(m_HardpointName, hardpoint);
        MatrixSetIdentity(m_AttachXform.rotation);
        m_AttachXform.translation = {0.0f, 0.0f, 0.0f};
        if (m_Parent != nullptr)
        {
            CWinControl* const parentControl = m_Parent->AsWinControl();
            if (parentControl != nullptr)
                parentControl->GetHardpointTransform(hardpoint, &m_AttachXform);
        }
    }

    HalfExtents = *newHalfExtents;
    m_ButtonOptionBits = (unsigned char)((m_ButtonOptionBits & ~BUTTON_NO_MESH_RENDER) | (noMeshRender ? BUTTON_NO_MESH_RENDER : 0));
    m_ButtonBits = (unsigned char)((m_ButtonBits & ~BUTTON_ACTION) | (actionButton ? BUTTON_ACTION : 0));
    m_ButtonBits = (unsigned char)((m_ButtonBits & ~BUTTON_NO_COLOR_CHANGE) | (noColorChange ? BUTTON_NO_COLOR_CHANGE : 0));
    m_NoZEnable = newNoZEnable;
    m_ToolTipIDs = newToolTipIDs;
    m_ToolTip2IDs = newToolTip2IDs;
    m_CommandID = newCommandID;
}

namespace
{
    // The second glow is turned by half a turn about y.
    double const TOGGLE_GLOW_ANGLE = PI_FLOAT;

    bool HasToggleInstance(CNNToggleButtonControl const* control)
    {
        return control->GetToggleMesh().EngineInstance !=
               INVALID_INSTANCE_INDEX;
    }

    void FeedToggleToolTip(CNNToggleButtonControl* control, int ids)
    {
        ToolTipHoverInfo info;
        info.IDs = ids;
        info.IDsAlt = ids;
        Transform xform =
            *DALib::g_Engine->GetInstanceTransform(control->GetMeshHolder().EngineInstance);
        info.WorldPos[0] = xform.translation.x;
        info.WorldPos[1] = xform.translation.y;
        info.WorldPos[2] = xform.translation.z;
        info.HalfExtents[0] = control->HalfExtents.x;
        info.HalfExtents[1] = control->HalfExtents.y;
        info.HalfExtents[2] = control->HalfExtents.z;
        info.Live = true;
        NNToolTipFeedHover(&info);
    }
} // namespace

CNNToggleButtonControl::CNNToggleButtonControl()
    : m_SecondState(false)
    , m_UISoundSlotState0(0)
    , m_UISoundSlotState1(0)
{
}

// Retail: 0x0055d710
CNNToggleButtonControl::~CNNToggleButtonControl()
{
}

void CNNToggleButtonControl::PlaceToggleMesh()
{
    if (HasToggleInstance(this))
    {
        Vector placed;
        placed.x = Offset.x + Placement.translation.x;
        placed.y = Offset.y + Placement.translation.y;
        placed.z = Offset.z + Placement.translation.z;
        DALib::g_Engine->SetInstancePosition(m_ToggleMesh.EngineInstance, &placed);
        DALib::g_Engine->UpdateInstance(m_ToggleMesh.EngineInstance, 0, 0.0f);
        if (HasInstance(this))
        {
            Transform xform = *DALib::g_Engine->GetInstanceTransform(m_MeshHolder.EngineInstance);
            DALib::g_Engine->SetInstanceOrientation(m_ToggleMesh.EngineInstance, &xform.rotation);
            DALib::g_Engine->UpdateInstance(m_ToggleMesh.EngineInstance, 0, 0.0f);
        }
    }
    RefreshAttachment();
}

// Retail: 0x0055bfd0
bool CNNToggleButtonControl::Create(CWin3D* newParent, void* data)
{
    bool const result = CNNButtonControl::Create(newParent, data);

    // The second mesh takes its colour from the first.
    if (m_Mesh2.c_str()[0] != '\0')
    {
        m_ToggleMesh.LoadFromPath(m_Mesh2.c_str(), 0, false);
        DALib::g_Engine->SetInstanceUserData(m_ToggleMesh.EngineInstance, &m_MeshHolder.GetInstanceColor());
        PlaceToggleMesh();
    }

    // Both states start with the same sound.
    m_SecondState = false;
    m_SoundState0 = m_SoundName;
    m_SoundState1 = m_SoundName;
    m_UISoundSlotState0 = FindUISoundSlot(m_SoundState0.c_str());
    m_UISoundSlotState1 = FindUISoundSlot(m_SoundState1.c_str());
    return result;
}

// Without a command: the parent gets the click.
// Retail: 0x0055c1c0
void CNNToggleButtonControl::Init(char const* newMeshPath, char const* newMesh2,
                                 char const* newSoundName, char const* keyCommandName,
                                 Vector const* newOffset, char const* hardpoint,
                                 Vector const* newHalfExtents, bool noMeshRender,
                                 bool actionButton, bool noColorChange,
                                 bool newNoZEnable, int newToolTipIDs,
                                 int newToolTip2IDs)
{
    CNNButtonControl::Init(newMeshPath, newMesh2, newSoundName, keyCommandName, newOffset,
                          hardpoint, newHalfExtents, noMeshRender, actionButton,
                          noColorChange, newNoZEnable, newToolTipIDs, newToolTip2IDs,
                          0);

    if (newMesh2 != nullptr)
    {
        m_ToggleMesh.LoadFromPath(newMesh2, 0, false);
        DALib::g_Engine->SetInstanceUserData(m_ToggleMesh.EngineInstance, &m_MeshHolder.GetInstanceColor());
        PlaceToggleMesh();
    }

    m_SecondState = false;
    m_SoundState0 = m_SoundName;
    m_SoundState1 = m_SoundName;
    m_UISoundSlotState0 = FindUISoundSlot(m_SoundState0.c_str());
    m_UISoundSlotState1 = FindUISoundSlot(m_SoundState1.c_str());
}

// Retail: 0x0055c510
void CNNToggleButtonControl::SetPosition(Vector const* newPosition)
{
    CNNButtonControl::SetPosition(newPosition);
    if (!HasToggleInstance(this))
        return;
    if (!HasInstance(this))
        return;
    Transform xform = *DALib::g_Engine->GetInstanceTransform(m_MeshHolder.EngineInstance);
    DALib::g_Engine->SetInstanceMatrix(m_ToggleMesh.EngineInstance, &xform);
    DALib::g_Engine->UpdateInstance(m_ToggleMesh.EngineInstance, 0, 0.0f);
}

// Retail: 0x0055c5a0
void CNNToggleButtonControl::SetOrientation(Matrix const* newOrientation)
{
    m_Attached = true;
    Matrix attach;
    GetAttachOrientation(&attach);
    Placement.rotation = MultiplyMatrices(*newOrientation, attach);
    if (HasInstance(this))
    {
        DALib::g_Engine->SetInstanceOrientation(m_MeshHolder.EngineInstance, &Placement.rotation);
        DALib::g_Engine->UpdateInstance(m_MeshHolder.EngineInstance, 0, 0.0f);
    }
    if (!HasToggleInstance(this))
        return;
    if (!HasInstance(this))
        return;
    Transform xform = *DALib::g_Engine->GetInstanceTransform(m_MeshHolder.EngineInstance);
    DALib::g_Engine->SetInstanceOrientation(m_ToggleMesh.EngineInstance, &xform.rotation);
    DALib::g_Engine->UpdateInstance(m_ToggleMesh.EngineInstance, 0, 0.0f);
}

// Retail: 0x0055c690
void CNNToggleButtonControl::Update()
{
    if (!m_ToggleMesh.HasInstance() && m_Mesh2.c_str()[0] != '\0')
    {
        m_ToggleMesh.LoadFromPath(m_Mesh2.c_str(), 0, false);
        PlaceToggleMesh();
    }

    CWin3D::Update();

    Vector mouseRay;
    Win3DGetMouseRay(&mouseRay);
    if (HitTest(&mouseRay))
    {
        if (m_SecondState)
        {
            if (m_ToolTip2IDs != 0)
                FeedToggleToolTip(this, m_ToolTip2IDs);
        }
        else if (m_ToolTipIDs != 0)
        {
            FeedToggleToolTip(this, m_ToolTipIDs);
        }
    }

    // As in CNNButtonControl::Update, but without a change of m_ButtonBits.
    if ((m_ButtonBits & BUTTON_CAPTURED) != 0)
    {
        Vector ray;
        Win3DCursorRayFromNearPlane(&ray);

        bool const hit = HitTest(&ray);
        unsigned char const bits = m_ButtonBits; // after HitTest, which can change them
        if (hit)
        {
            if ((bits & BUTTON_HOVERED) == 0)
            {
                TellParent(WIN_NOTIFY_CAPTURED_ENTER);
                if (m_Parent != nullptr)
                {
                    NNUIPulseReset();
                    TellParent(WIN_NOTIFY_HIGHLIGHT);
                }
            }
        }
        else if ((bits & BUTTON_LIT_WHILE_PRESSED) != 0)
        {
            TellParent(WIN_NOTIFY_CAPTURED_LEAVE);
            TellParent(WIN_NOTIFY_UNHIGHLIGHT);
        }
    }

    if (!m_Blink)
        return;
    m_BlinkTimer += (float)GetClientFrameTimeCapped();
    while (m_BlinkTimer > BUTTON_BLINK_SECONDS)
    {
        m_BlinkTimer -= BUTTON_BLINK_SECONDS;
        m_BlinkPhase = !m_BlinkPhase;
    }
}

// The glow is drawn a second time with half a turn about y.
// Retail: 0x0055c3b0
void CNNToggleButtonControl::Draw()
{
    // The second mesh takes the place of the first for the call of the base class.
    InstanceIndex instance = 0;
    if (m_SecondState)
    {
        instance = m_ToggleMesh.EngineInstance;
        const InstanceIndex saved = m_MeshHolder.EngineInstance;
        m_MeshHolder.EngineInstance = instance;
        CNNButtonControl::Draw();
        m_MeshHolder.EngineInstance = saved;
    }
    else
    {
        instance = m_MeshHolder.EngineInstance;
        CNNButtonControl::Draw();
    }

    Win3DDisable(WIN3D_DEPTH_TEST);
    if (m_GlowARGB != 0 && instance != INVALID_INSTANCE_INDEX)
    {
        Matrix saved = *DALib::g_Engine->GetInstanceOrientation(instance);
        float const c = (float)cos(TOGGLE_GLOW_ANGLE);
        float const s = (float)sin(TOGGLE_GLOW_ANGLE);
        Matrix turned;
        turned.e[0][0] = c;
        turned.e[0][1] = 0.0f;
        turned.e[0][2] = s;
        turned.e[1][0] = 0.0f;
        turned.e[1][1] = 1.0f;
        turned.e[1][2] = 0.0f;
        turned.e[2][0] = -s;
        turned.e[2][1] = 0.0f;
        turned.e[2][2] = c;
        DALib::g_Engine->SetInstanceOrientation(instance, &turned);
        DALib::g_Engine->UpdateInstance(instance, 0, 0.0f);
        ColorRGBA8 const glow = {(unsigned char)(m_GlowARGB >> 16), (unsigned char)(m_GlowARGB >> 8),
                                 (unsigned char)m_GlowARGB, (unsigned char)(m_GlowARGB >> 24)};
        SubmitWin3DTintedEngineInstanceWrapped(Win3DGetCamera(), instance, true, glow, true, 1.0f,
                                               0);
        DALib::g_Engine->SetInstanceOrientation(instance, &saved);
    }
    Win3DDisable(WIN3D_DEPTH_TEST);
}

// Retail: 0x0055cd20
bool CNNToggleButtonControl::MouseEvent(Win3DMouseEvent const* event)
{
    if (m_SecondState)
    {
        m_SoundName = m_SoundState1;
        m_UISoundSlot = m_UISoundSlotState1;
    }
    else
    {
        m_SoundName = m_SoundState0;
        m_UISoundSlot = m_UISoundSlotState0;
    }
    return CNNButtonControl::MouseEvent(event);
}

// Setting the state does not notify the parent.
// Retail: 0x0055cf90
intptr_t CNNToggleButtonControl::SetProperty(int msg, uintptr_t param2, uintptr_t param3)
{
    switch (msg)
    {
    case WIN_PROP_OFFSET:
    {
        Offset = *reinterpret_cast<Vector const*>(param2);
        if (HasInstance(this))
        {
            Vector placed;
            if ((m_PositionFlags & WIN_POSITION_ADD_OFFSET) != 0)
            {
                placed.x = Offset.x + Placement.translation.x;
                placed.y = Offset.y + Placement.translation.y;
                placed.z = Offset.z + Placement.translation.z;
            }
            else
            {
                placed = Placement.translation;
            }
            DALib::g_Engine->SetInstancePosition(m_ToggleMesh.EngineInstance, &placed);
            DALib::g_Engine->UpdateInstance(m_ToggleMesh.EngineInstance, 0, 0.0f);
        }
        return CNNButtonControl::SetProperty(msg, param2, param3);
    }
    case BUTTON_TOGGLE_PROP_GET_STATE:
        *reinterpret_cast<bool*>(param2) = m_SecondState;
        return 0;
    case BUTTON_TOGGLE_PROP_SET_STATE:
        m_SecondState = param2 == 0;
        return 0;
    case BUTTON_TOGGLE_PROP_SOUNDS:
        if (param2 != 0)
        {
            m_SoundState0.assign(reinterpret_cast<char const*>(param2));
            m_UISoundSlotState0 = FindUISoundSlot(m_SoundState0.c_str());
        }
        if (param3 != 0)
        {
            m_SoundState1.assign(reinterpret_cast<char const*>(param3));
            m_UISoundSlotState1 = FindUISoundSlot(m_SoundState1.c_str());
        }
        return 0;
    default:
        return CNNButtonControl::SetProperty(msg, param2, param3);
    }
}

// The click is sent before the state changes.
// Retail: 0x0055cc90
void CNNToggleButtonControl::Activate()
{
    CNNButtonControl::Activate();
    m_SecondState = !m_SecondState;
    TellParent(WIN_NOTIFY_TOGGLED, m_SecondState);
}

