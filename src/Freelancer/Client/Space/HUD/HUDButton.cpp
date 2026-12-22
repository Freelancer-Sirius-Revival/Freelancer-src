// Buttons of the HUD that spin while the mouse is over them.
//
// Retail: freelancer.exe, classes WinButton and HUD_Button.

#include "HUDButton.h"

#include "Space/CockpitLoad.h"
#include "Common/Csys.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/RichText.h"
#include "Core/GameOptions.h"
#include "Core/FrameTimer.h"
#include "Interface/EventHandler.h"
#include "Common/Mouse.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Interface/Win3DEngineSubmit.h"
#include "Common/Graphics/OpenGL.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "X86Math/X86Math.h"

#include <string.h>

// Helpers local to this file.
namespace
{
    // Constants local to this file.
    // The button returns at twice this speed. Within the snap distance of 0 or a full turn the
    // angle becomes 0.
    float const SPIN_DEGREES_PER_SECOND = 180.0f;
    double const SPIN_REST_SNAP_DEGREES = 1.0;

    void HolderSetMatrixAndUpdate(CClientMeshHolder* holder, Transform const* transform)
    {
        DALib::g_Engine->SetInstanceMatrix(holder->EngineInstance, transform);
        holder->Update();
    }
} // namespace

CWinButton::CWinButton()
{
    TransformSetIdentity(m_RestPose);
    m_Hover = false;
    m_SpinAngle = 0.0f;
}

// Retail: 0x0059f200
bool WinButtonProjectedRect(CClientMeshHolder* holder, float* outRect4)
{
    if (!holder->HasInstance())
        return false;

    float radius = 0.0f;
    Vector center;
    DALib::g_Engine->GetInstanceExtent(holder->EngineInstance, INSTANCE_EXTENT_SUBTREE, &radius, &center);
    const Vector* const pos = DALib::g_Engine->GetInstancePosition(holder->EngineInstance);
    Vector world;
    world.x = center.x + pos->x;
    world.y = center.y + pos->y;
    world.z = center.z + pos->z;

    ViewRect rect;
    float depth = 0.0f;
    if (GetProjectedBoundingBox(AsCamera(Win3DGetCamera()), world, radius, &rect, depth) == 0)
        return false;

    outRect4[0] = (float)rect.Left;
    outRect4[1] = (float)rect.Top;
    outRect4[2] = (float)rect.Right;
    outRect4[3] = (float)rect.Bottom;
    return true;
}

// Retail: 0x0059f2e0
bool CWinButton::HitTest(Vector const*)
{
    float rect[4];
    if (!WinButtonProjectedRect(&m_MeshHolder, rect))
        return false;

    int cursorX = 0;
    int cursorY = 0;
    int cursorZ = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);
    float const y = (float)cursorY;
    float const x = (float)cursorX;
    if (!(x >= rect[0]))
        return false;
    if (!(x <= rect[2]))
        return false;
    if (!(y >= rect[1]))
        return false;
    if (!(y <= rect[3]))
        return false;
    return true;
}

// Retail: 0x004c9320
void CWinButton::SetPosition(Vector const* newPosition)
{
    m_RestPose.translation = *newPosition;
    Placement.rotation = m_RestPose.rotation;
    Placement.translation = m_RestPose.translation;
    HolderSetMatrixAndUpdate(&m_MeshHolder, &Placement);
}

// Retail: 0x004c92e0
void CWinButton::SetOrientation(Matrix const* newOrientation)
{
    Placement.rotation = *newOrientation;
    m_RestPose.rotation = Placement.rotation;
    m_RestPose.translation = Placement.translation;
    HolderSetMatrixAndUpdate(&m_MeshHolder, &Placement);
}

// Retail: 0x004c92b0
void CWinButton::SetTransform(Transform const& newTransform)
{
    Placement.rotation = newTransform.rotation;
    Placement.translation = newTransform.translation;
    HolderSetMatrixAndUpdate(&m_MeshHolder, &Placement);
}

// Spins the mesh about its Y axis and turns it back at double speed when the mouse has left.
// Retail: 0x0059f360
void CWinButton::Update()
{
    double const dt = GetClientFrameTimeCapped();

    double const delta = dt * SPIN_DEGREES_PER_SECOND;
    if (m_Hover)
    {
        m_SpinAngle = (float)(delta + m_SpinAngle);
    }
    else
    {
        // The angle returns to 0 the shorter way.
        double const delta2 = delta + delta;
        if (m_SpinAngle > 180.0f)
        {
            double const next = delta2 + m_SpinAngle;
            m_SpinAngle = (float)next;
            if (next > 360.0 - SPIN_REST_SNAP_DEGREES)
                m_SpinAngle = 0.0f;
        }
        else
        {
            double const next = m_SpinAngle - delta2;
            m_SpinAngle = (float)next;
            if (next < SPIN_REST_SNAP_DEGREES)
                m_SpinAngle = 0.0f;
        }
    }

    if (m_SpinAngle >= 360.0f)
        m_SpinAngle -= 360.0f;
    else if (m_SpinAngle <= -360.0f)
        m_SpinAngle += 360.0f;

    Vector angles = {0.0f, m_SpinAngle, 0.0f};
    Matrix const spin = RotateMatrix(angles);
    Transform live;
    live.rotation = MultiplyMatrices(m_RestPose.rotation, spin);
    live.translation = m_RestPose.translation;
    Placement.rotation = live.rotation;
    Placement.translation = live.translation;
    HolderSetMatrixAndUpdate(&m_MeshHolder, &Placement);

    CWin3D* child = m_ChildHead;
    while (child != nullptr)
    {
        CWin3D* const nextChild = child->GetNextSibling();
        if (child->HasFlag(WIN3D_ACTIVE))
            child->Update();
        else
            child->UpdateInactive();
        child = nextChild;
    }
}

// The game options hide the button with its children, the visible flag hides only the button.
// Retail: 0x0059f510
void CWinButton::Draw()
{
    if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_NEURONET) == 0)
        return;

    if (HasFlag(WIN3D_VISIBLE))
    {
        m_MeshHolder.SubmitWin3DEngineInstance(Win3DGetCamera(), false, 1.0f, 0);
        if ((m_DrawFlags & 1) != 0)
        {
            SubmitWin3DTintedEngineInstanceWrapped(Win3DGetCamera(), m_MeshHolder.EngineInstance, true,
                                                   m_TintRGBA, true, 1.0f, 0);
        }
    }

    if (m_ChildHead != nullptr)
        DrawChildren();
}

// Retail: 0x004c9380
void CWinButton::MouseOver(Vector const* ray)
{
    m_Hover = HitTest(ray);
}

// Retail: 0x004c93a0
void CWinButton::MouseLeave(Vector const*)
{
    m_Hover = false;
}

CHUD_Button::CHUD_Button(INIReader& reader)
{
    m_Action.Length = 0;
    m_Action.Data[0] = '\0';
    Placement.translation = {0.0f, 0.0f, -5.0f};
    m_CommandID = 0;

    while (reader.ReadValue())
    {
        if (reader.IsValue("action"))
        {
            char const* const value = reader.GetValueString();
            m_Action = value;
            m_CommandID = 0;
            if (m_Action == "radio")
                m_CommandID = USER_RADIO;
            else if (m_Action == "status")
                m_CommandID = USER_STATUS;
            else if (m_Action == "zoom")
                m_CommandID = USER_RADAR_ZOOM;
            else if (m_Action == "navmap")
                m_CommandID = USER_NAV_MAP;
            else if (m_Action == "toggle_manuevers")
                m_CommandID = USER_MANEUVER_WINDOW;
            else
                DebugPrint("Warning: unknown HUD_Button action %s\n", value);
        }
        else if (reader.IsValue("object"))
        {
            LoadMeshAndCreate(nullptr, reader.GetValueString(), 0);
        }
        else if (reader.IsValue("object_pos"))
        {
            Placement.translation = reader.GetVector();
            m_RestPose.translation = Placement.translation;
            SetTransform(m_RestPose);
        }
        else if (reader.IsValue("tool_tip_id"))
        {
            m_ToolTipIDs = (int)reader.GetValueFloat(0);
        }
    }
}

// Retail: 0x004c94b0
CHUD_Button::~CHUD_Button()
{
    CWinObject::Destroy();
}

// The button spins on while it is hidden.
// Retail: 0x004c93d0
void CHUD_Button::Update()
{
    bool const visible = IsCockpitResourceStringLoading() &&
                          GetGameOption(GAME_OPT_INTERFACE_GROUP) != 0 &&
                          GetGameOption(GAME_OPT_HUD) != 0;
    Flags = (unsigned char)((Flags & ~WIN3D_VISIBLE) | (visible ? WIN3D_VISIBLE : 0));
    if (m_Hover)
        CHUDItem::ShowToolTip();
    CWinButton::Update();
}

// Retail: 0x004c93b0
void CHUD_Button::Draw()
{
    Win3DDisable(WIN3D_DEPTH_TEST);
    CWinButton::Draw();
}

// Sends the space command of the button.
// Retail: 0x004c9430
bool CHUD_Button::MouseEvent(Win3DMouseEvent const* event)
{
    if (event->Button != WIN3D_MOUSE_LEFT)
        return false;
    if (event->Action != WIN3D_MOUSE_PRESS)
        return false;
    SpaceCommand command;
    memset(&command, 0, sizeof(command));
    command.ID = m_CommandID;
    if (m_CommandID == 0)
        return false;
    return SpaceSendCommand(&command);
}

// Retail: 0x004c8d40
CHUDItem* CHUD_ButtonFactory::Create(INIReader& reader)
{
    CHUD_Button* const button = new CHUD_Button(reader);
    return button;
}

// Variables local to this file.
namespace
{
    CHUD_ButtonFactory s_HUDButtonFactory("Button");
} // namespace
