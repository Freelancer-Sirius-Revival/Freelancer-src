// The HUD button: CWinButton (spinning mesh with a projected-rectangle hit test) and the
// CHUD_Button element built on it, with its factory.
//
// The classes are declared in HUDButton.h.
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

#include <string.h>

// Helpers local to this file.
namespace
{
    // Constants local to this file.
    // CWinButton's spin speed in degrees per second while hovered (twice that back to rest),
    // and how close to a full turn or to 0 the angle snaps to 0.
    float const SPIN_DEGREES_PER_SECOND = 180.0f;
    double const SPIN_REST_SNAP_DEGREES = 1.0;

    // IEngine::SetInstanceMatrix on the holder's instance, then the holder's update.
    void HolderSetMatrixAndUpdate(CClientMeshHolder* holder, Transform const* transform)
    {
        DALib::g_Engine->SetInstanceMatrix(holder->EngineInstance, transform);
        holder->Update();
    }
} // namespace

// ============================================================================================
// CWinButton
// ============================================================================================

CWinButton::CWinButton()
{
    // The rest pose starts at identity.
    TransformSetIdentity(m_RestPose);
    m_Hover = 0;
    m_SpinAngle = 0.0f;
    m_SpinSpeed = SPIN_DEGREES_PER_SECOND;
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
bool CWinButton::HitTest(Vector const* ray)
{
    (void)ray;
    float rect[4];
    if (!WinButtonProjectedRect(&m_MeshHolder, rect))
        return false;

    int cursorX = 0;
    int cursorY = 0;
    int cursorZ = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);
    float const y = (float)cursorY;
    float const x = (float)cursorX;
    // Edges included; NaN rejects.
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
    Placement.translation = *newPosition;
    m_RestPose.translation = *newPosition;
    Placement.rotation = m_RestPose.rotation;
    Placement.translation = m_RestPose.translation;
    HolderSetMatrixAndUpdate(&m_MeshHolder, &Placement);
}

// Retail: 0x004c92e0
void CWinButton::SetOrientation(Matrix const* newOrientation)
{
    // The orientation, then the live orientation and position into the rest pose.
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

// Spin the hovered mesh about its rest pose and return at double speed on mouse leave.
// Retail: 0x0059f360
void CWinButton::Update()
{
    double const dt = GetClientFrameTimeCapped();

    // Only a positive speed moves the angle.
    if (m_SpinSpeed > 0.0f)
    {
        double const delta = dt * m_SpinSpeed;
        if (m_Hover != 0)
        {
            m_SpinAngle = (float)(delta + m_SpinAngle);
        }
        else
        {
            // Off the button the angle runs on at twice the speed to the nearer rest: past 180
            // it continues to 360 - SPIN_REST_SNAP_DEGREES and snaps to 0, otherwise it winds back
            // below SPIN_REST_SNAP_DEGREES and snaps.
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
    }

    // Wrap into (-360, 360); NaN is left alone.
    if (m_SpinAngle >= 360.0f)
        m_SpinAngle = (float)((double)m_SpinAngle - 360.0);
    else if (m_SpinAngle <= -360.0f)
        m_SpinAngle = (float)((double)m_SpinAngle + 360.0);

    // The rest orientation times RotateMatrix((0, angle, 0)), with the rest translation, into
    // the live transform and the instance.
    Vector angles = {0.0f, m_SpinAngle, 0.0f};
    Matrix const spin = RotateMatrix(angles);
    // g_Win3DObjectMath, acquired while still null.
    Transform live;
    MathEngineCached(g_Win3DObjectMath)->MulMatrix(live.rotation, m_RestPose.rotation, spin);
    live.translation = m_RestPose.translation;
    Placement.rotation = live.rotation;
    Placement.translation = live.translation;
    HolderSetMatrixAndUpdate(&m_MeshHolder, &Placement);

    // The CWin3D child walk.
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

// The interface options gate the whole subtree. Visibility gates only this button's mesh.
// Retail: 0x0059f510
void CWinButton::Draw()
{
    // GAME_OPT_INTERFACE_GROUP and GAME_OPT_NEURONET must both be on.
    if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_NEURONET) == 0)
        return;

    if (HasFlag(WIN3D_VISIBLE))
    {
        m_MeshHolder.SubmitWin3DEngineInstance(Win3DGetCamera(), 0, 1.0f, 0);
        // With bit 0 of m_DrawFlags the tinted pass.
        if ((m_DrawFlags & 1) != 0)
        {
            SubmitWin3DTintedEngineInstanceWrapped(Win3DGetCamera(), m_MeshHolder.EngineInstance, 1,
                                                   m_TintRGBA, 1, 1.0f, 0);
        }
    }

    if (m_ChildHead != nullptr)
        DrawChildren();
}

// Retail: 0x004c9380
void CWinButton::MouseOver(Vector const* ray)
{
    m_Hover = HitTest(ray) ? 1 : 0;
}

// Retail: 0x004c93a0
void CWinButton::MouseLeave(Vector const* ray)
{
    (void)ray;
    m_Hover = 0;
}

// ============================================================================================
// CHUD_Button
// ============================================================================================

CHUD_Button::CHUD_Button(INIReader& reader)
{
    // After the CWinButton part: the action string emptied, CHUDItem's name "Button", the
    // position (0, 0, -5) straight into Placement, m_CommandID = 0, then the ini keys.
    m_Action.Length = 0;
    m_Action.Data[0] = '\0';
    CHUDItem::m_Name = "Button";   // CHUDItem's name, not CWin3D's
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
            // Values 1, 0, 2 read in that order.
            float const y = reader.GetValueFloat(1);
            float const x = reader.GetValueFloat(0);
            float const z = reader.GetValueFloat(2);
            Placement.translation = {x, y, z};
            m_RestPose.translation = {x, y, z};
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
    // CWinObject::Destroy (release a bound instance, clear the two low flag bits, tear down
    // every child); then ~CHUDItem, the holder's destructor and ~CWin3D run as the bases
    // unwind.
    CWinObject::Destroy();
}

// Update hover feedback and the spin even when the cockpit hides the button.
// Retail: 0x004c93d0
void CHUD_Button::Update()
{
    // Visible only while IsCockpitResourceStringLoading() holds and GAME_OPT_INTERFACE_GROUP
    // and GAME_OPT_HUD are on.
    bool const visible = IsCockpitResourceStringLoading() &&
                          GetGameOption(GAME_OPT_INTERFACE_GROUP) != 0 &&
                          GetGameOption(GAME_OPT_HUD) != 0;
    Flags = (unsigned char)((Flags & ~WIN3D_VISIBLE) | (visible ? WIN3D_VISIBLE : 0));
    if (m_Hover != 0)
        CHUDItem::ShowToolTip();
    CWinButton::Update();
}

// Retail: 0x004c93b0
void CHUD_Button::Draw()
{
    // Depth test off, then CWinButton::Draw.
    Win3DDisable(WIN3D_DEPTH_TEST);
    CWinButton::Draw();
}

// Send the configured space command on the left button press.
// Retail: 0x004c9430
bool CHUD_Button::MouseEvent(Win3DMouseEvent const* event)
{
    if (event->Button != WIN3D_MOUSE_LEFT)
        return false;
    if (event->Action != WIN3D_MOUSE_PRESS)
        return false;
    SpaceCommand command;
    memset(&command, 0, sizeof(command));
    command.PostedFlag = 1;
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
