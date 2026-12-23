// CNNStaticControl.
//
// Retail: freelancer.exe, Client\Interface\StaticControl.cpp, class StaticControl.

#include "NNStaticControl.h"
#include "Space/HUD/WidescreenHUDShiftScope.h"

#include "Common/Graphics/EngineLight.h"
#include "Core/GameOptions.h"
#include "Core/RenderMgr.h"
#include "Core/FrameTimer.h"
#include "UIPulse.h"
#include "ToolTipHoverInfo.h"
#include "Interface/Win3D.h"
#include "Interface/Win3DEngineSubmit.h"
#include "Common/Graphics/OpenGL.h"
#include "Interface/WinFactory.h"

#include "Common/Csys.h"
#include "Common/INIReader.h"
#include "X86Math/X86Math.h"

#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Render/IRenderPipeline.h"
#include "RendComp/RendComp.h"
#include "Decomp/BitCast.h"

#include <math.h>
#include <string.h>

CWinfactory<CNNStaticControl> g_StaticControlFactory("StaticControl");

namespace
{
    // Smallest squared difference from the start angles that Update corrects.
    float const ANGLE_EPSILON_SQUARED = 0.0001f;
    // Vertical, in degrees.
    float const WINDOW_FOV_Y = 35.0f;
    // z of the mesh while it is drawn with its own camera.
    float const WINDOW_DEPTH = -87.0f;
    // The viewport is this many pixels smaller than the box on each side.
    int const WINDOW_INSET_PIXELS = 2;
    // The two flags in an argument of WIN_PROP_RENDER_FLAGS.
    uintptr_t const RENDER_FLAGS_LOW_WORD = 0xffff;
    int const RENDER_FLAGS_HIGH_WORD_SHIFT = 16;

    bool HasInstance(CWinControl const* control)
    {
        return control->GetMeshHolder().EngineInstance !=
               INVALID_INSTANCE_INDEX;
    }

    // At offset + position, without a rotation.
    void PlaceInstanceAtOffset(CNNStaticControl* self)
    {
        Transform transform;
        TransformSetIdentity(transform);
        transform.translation = self->Offset + self->Placement.translation;
        DALib::g_Engine->SetInstanceMatrix(self->GetMeshHolder().EngineInstance, &transform);
        DALib::g_Engine->UpdateInstance(self->GetMeshHolder().EngineInstance, 0, 0.0f);
    }

    // Turns the matrix in the plane of two of its columns.
    void RotateColumns(Matrix* m, int colA, int colB, float angle)
    {
        float const c = cosf(angle);
        float const s = sinf(angle);
        for (int row = 0; row < 3; ++row)
        {
            float const a = m->e[row][colA];
            float const b = m->e[row][colB];
            m->e[row][colA] = c * a + s * b;
            m->e[row][colB] = c * b - s * a;
        }
    }

    // Replaces one angle of the mesh.
    void TurnInstanceAngle(CNNStaticControl* self, int colA, int colB, float oldAngle,
                           float newAngle)
    {
        Transform xform =
            *DALib::g_Engine->GetInstanceTransform(self->GetMeshHolder().EngineInstance);
        RotateColumns(&xform.rotation, colA, colB, -oldAngle);
        RotateColumns(&xform.rotation, colA, colB, newAngle);
        DALib::g_Engine->SetInstanceMatrix(self->GetMeshHolder().EngineInstance, &xform);
        DALib::g_Engine->UpdateInstance(self->GetMeshHolder().EngineInstance, 0, 0.0f);
    }

    bool INIFlag(INIReader* ini)
    {
        return ini->GetValueFloat(0) != 0.0;
    }
} // namespace

// Retail: 0x00587e40
CNNStaticControl::CNNStaticControl()
    : m_CurRoll(0.0f)
    , m_CurPitch(0.0f)
    , m_CurYaw(0.0f)
    , m_NoMeshRender(false)
    , m_NoWireRender(false)
    , m_NoColoring(false)
    , m_UseColours(false)
    , m_EnableRotation(false)
    , m_RenderToWindow(false)
    , m_ZClear(false)
    , m_ForceRadius(0.0f)
    , m_RotationSpeed(0.0f)
{
    m_StartYpr = {0.0f, 0.0f, 0.0f};
    m_MeshColour = {0, 0, 0, 0};
    m_WireColour = {0, 0, 0, 0};
}

// Retail: 0x00587f60
CNNStaticControl::~CNNStaticControl()
{
}

// The children get the position without the offset.
// Retail: 0x005896b0
void CNNStaticControl::SetPosition(Vector const* newPosition)
{
    Vector placed;
    if ((m_PositionFlags & WIN_POSITION_ADD_OFFSET) != 0)
    {
        Vector attach;
        GetAttachPosition(&attach);
        placed.x = attach.x + newPosition->x;
        placed.y = attach.y + newPosition->y;
        placed.z = attach.z + newPosition->z;
    }
    else
    {
        placed = *newPosition;
    }
    Placement.translation = placed;

    if (HasInstance(this))
    {
        Vector instance;
        if ((m_PositionFlags & WIN_POSITION_ADD_OFFSET) != 0)
        {
            instance.x = Placement.translation.x + Offset.x;
            instance.y = Placement.translation.y + Offset.y;
            instance.z = Placement.translation.z + Offset.z;
        }
        else
        {
            instance = Placement.translation;
        }
        DALib::g_Engine->SetInstancePosition(m_MeshHolder.EngineInstance, &instance);
        DALib::g_Engine->UpdateInstance(m_MeshHolder.EngineInstance, 0, 0.0f);
    }

    for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
        child->SetPosition(&Placement.translation);
}

// The angles turn only the mesh, not Placement.
// Retail: 0x00588d00
void CNNStaticControl::SetOrientation(Matrix const* newOrientation)
{
    Matrix attach;
    GetAttachOrientation(&attach);
    Matrix const result = MultiplyMatrices(*newOrientation, attach);
    Placement.rotation = result;
    if (!HasInstance(this))
        return;

    Matrix turned = result;
    RotateColumns(&turned, 1, 2, m_CurPitch);
    RotateColumns(&turned, 2, 0, m_CurYaw);
    RotateColumns(&turned, 0, 1, m_CurRoll);
    DALib::g_Engine->SetInstanceOrientation(m_MeshHolder.EngineInstance, &turned);
    DALib::g_Engine->UpdateInstance(m_MeshHolder.EngineInstance, 0, 0.0f);
}

// Retail: 0x00587fc0
bool CNNStaticControl::Create(CWin3D* newParent, void* data)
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
            if (ini->IsValue("mouse_size"))
            {
                HalfExtents = ini->GetVector();
                continue;
            }
            if (ini->IsValue("offset"))
            {
                Offset = ini->GetVector();
                if (HasInstance(this))
                    PlaceInstanceAtOffset(this);
                continue;
            }
            if (ini->IsValue("hardpoint"))
            {
                if (strlen(ini->GetValueString()) >= sizeof(m_HardpointName))
                {
                    g_Fdump(FDUMP_ERROR,
                            "%s(%d) : *** ERROR: %s: [%s] hardpoint has more than %d characters\n",
                            __FILE__, __LINE__, ini->GetFileName(), GetName(),
                            (int)sizeof(m_HardpointName) - 1);
                    continue;
                }
                strcpy(m_HardpointName, ini->GetValueString());
                MatrixSetIdentity(m_AttachXform.rotation);
                m_AttachXform.translation = {0.0f, 0.0f, 0.0f};
                if (newParent == nullptr)
                    continue;
                CWinControl* const parentControl = newParent->AsWinControl();
                if (parentControl == nullptr)
                    continue;
                m_Attached = parentControl->GetHardpointTransform(ini->GetValueString(),
                                                                 &m_AttachXform);
                continue;
            }
            if (ini->IsValue("no_z_enable"))
            {
                m_NoZEnable = INIFlag(ini);
                continue;
            }
            if (ini->IsValue("zclear"))
            {
                m_ZClear = INIFlag(ini);
                continue;
            }
            if (ini->IsValue("no_mesh_render"))
            {
                m_NoMeshRender = INIFlag(ini);
                continue;
            }
            if (ini->IsValue("no_wire_render"))
            {
                m_NoWireRender = INIFlag(ini);
                continue;
            }
            if (ini->IsValue("no_coloring"))
            {
                m_NoColoring = INIFlag(ini);
                continue;
            }
            if (ini->IsValue("render_to_window"))
            {
                m_RenderToWindow = INIFlag(ini);
                continue;
            }
            if (ini->IsValue("no_clear_render"))
            {
                // Not used; the read keeps the error message for a missing value.
                ini->GetValueFloat(0);
                continue;
            }
            if (ini->IsValue("force_radius"))
            {
                m_ForceRadius = (float)ini->GetValueFloat(0);
                continue;
            }
            if (ini->IsValue("rotation_speed"))
            {
                m_RotationSpeed = (float)ini->GetValueFloat(0);
                continue;
            }
            if (ini->IsValue("enable_rotation"))
            {
                m_EnableRotation = INIFlag(ini);
                continue;
            }
            if (!ini->IsValue("starting_yaw_pitch_roll"))
                continue;

            m_StartYpr = ini->GetVector();
            m_CurYaw = m_StartYpr.x;
            m_CurPitch = m_StartYpr.y;
            m_CurRoll = m_StartYpr.z;
        }
    }

    // Also positions this control.
    if (m_Parent != nullptr)
        m_Parent->SetPosition(&m_Parent->Placement.translation);
    return true;
}

// Retail: 0x00588e80
void CNNStaticControl::Update()
{
    CWin3D::Update();
    if (!HasInstance(this) || m_RotationSpeed == 0.0f)
    {
        CWin3D::Update();
        return;
    }

    Matrix const identity = {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f};
    if (m_EnableRotation)
    {
        m_CurYaw += (float)GetClientFrameTimeCapped() * m_RotationSpeed;
        SetOrientation(&identity);
        CWin3D::Update();
        return;
    }

    // The rotation is off: back to the start angles.
    Vector const off = m_StartYpr - Vector{m_CurYaw, m_CurPitch, m_CurRoll};
    if (off.x * off.x > ANGLE_EPSILON_SQUARED || off.y * off.y > ANGLE_EPSILON_SQUARED ||
        off.z * off.z > ANGLE_EPSILON_SQUARED)
    {
        m_CurPitch = m_StartYpr.y;
        m_CurYaw = m_StartYpr.x;
        m_CurRoll = m_StartYpr.z;
        SetOrientation(&identity);
    }
    CWin3D::Update();
}

// With m_RenderToWindow the mesh is moved in front of a separate camera while it is drawn.
// Retail: 0x00588770
void CNNStaticControl::Draw()
{
    // Decomp-only: some owners draw their children without the loop of Win3D, so the shift is set
    // here.
    WidescreenHUDShiftScope const widescreenScope(WidescreenHUDShiftPixelsFor(this), true);
    CWin3D::Draw();
    if (GetGameOption(GAME_OPT_NEURONET) == 0)
        return;
    if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_DRAW_STATIC_CONTROLS) == 0)
        return;
    CEngineLight::ClearRegisteredList();
    if (!HasInstance(this))
    {
        PostDraw();
        return;
    }

    ColorRGBA8 mesh;
    ColorRGBA8 wire;
    if (m_UseColours)
    {
        mesh = m_MeshColour;
        wire = m_WireColour;
    }
    else
    {
        mesh = g_NNPaletteCyan;
        wire = g_NNPaletteCyan;
    }
    if (!HasFlag(WIN3D_ACTIVE))
        wire = g_NNPaletteGrey;
    if (m_NoColoring)
        mesh = {0xff, 0xff, 0xff, 0xff};

    float radius = 0.0f;
    Vector centre;
    DALib::g_Engine->GetInstanceExtent(m_MeshHolder.EngineInstance, INSTANCE_EXTENT_SUBTREE, &radius, &centre);
    float scale = 1.0f;
    if (m_ForceRadius != 0.0f)
        scale = m_ForceRadius / radius;

    CSpaceCamera* viewCamera = Win3DGetCamera();
    int savedViewport[4];
    Vector placed;
    if (m_RenderToWindow)
    {
        Win3DGetViewport(WIN3D_QUERY_VIEWPORT, savedViewport);
        placed = *m_MeshHolder.GetPosition();
        int rect[4];
        if (!ProjectWindowRect(placed, rect))
            return;

        Vector const behind = {0.0f, 0.0f, WINDOW_DEPTH};
        m_MeshHolder.SetPosition(&behind);
        DALib::g_Engine->UpdateInstance(m_MeshHolder.EngineInstance, 0, 0.0f);
        m_Camera.SetViewport(rect);
        CSpaceCamera const* const sceneCamera = Win3DGetCamera();
        m_Camera.ZNear = sceneCamera->ZNear;
        m_Camera.ZFar = sceneCamera->ZFar;
        m_Camera.SetFovY(WINDOW_FOV_Y);
        Win3DSetViewport(AsCamera(&m_Camera), __FILE__, __LINE__);
        Win3DApplyCameraPerspective(AsCamera(&m_Camera));
        viewCamera = &m_Camera;
    }

    if (!m_NoMeshRender)
        DrawMesh(viewCamera, mesh, scale);

    Win3DDisable(WIN3D_DEPTH_TEST);
    if (!m_NoWireRender)
    {
        if (m_NoZEnable)
        {
            SubmitWin3DTintedEngineInstanceWrapped(viewCamera, m_MeshHolder.EngineInstance, true,
                                                   wire, false, scale, 0);
        }
        else
        {
            SubmitWin3DOutlinedEngineInstance(viewCamera, m_MeshHolder.EngineInstance, true, wire,
                                              scale, 0);
        }
    }

    if (m_RenderToWindow)
    {
        Win3DApplyCamera(AsCamera(Win3DGetCamera()));
        Win3DSetViewportRect(savedViewport[0], savedViewport[1], savedViewport[2],
                             savedViewport[3], __FILE__, __LINE__);
        m_MeshHolder.SetPosition(&placed);
    }
    Win3DDisable(WIN3D_DEPTH_TEST);
    PostDraw();
}

bool CNNStaticControl::ProjectWindowRect(Vector const& centre, int (&outRect)[4]) const
{
    ICamera* const winCamera = AsCamera(Win3DGetCamera());
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    Vector corner;
    corner.x = centre.x - HalfExtents.x;
    corner.y = centre.y - HalfExtents.y;
    corner.z = centre.z - HalfExtents.z;
    winCamera->Project(&x, &y, &z, &corner);
    int left = (int)x;
    int bottom = (int)y;
    corner.x = centre.x + HalfExtents.x;
    corner.y = centre.y + HalfExtents.y;
    corner.z = centre.z + HalfExtents.z;
    winCamera->Project(&x, &y, &z, &corner);
    int right = (int)x;
    int top = (int)y;
    if (left < 0 || top < 0 || right < 0 || bottom < 0)
    {
        bottom = 0;
        right = 0;
        top = 0;
        left = 0;
    }
    outRect[0] = left + WINDOW_INSET_PIXELS;
    outRect[1] = top + WINDOW_INSET_PIXELS;
    outRect[2] = right - WINDOW_INSET_PIXELS;
    outRect[3] = bottom - WINDOW_INSET_PIXELS;
    int const height = (int)g_RenderSurfaceHeight;
    if (outRect[1] >= height || outRect[3] >= height)
        return false;
    int const width = (int)g_RenderSurfaceWidth;
    if (outRect[0] >= width || outRect[2] >= width)
        return false;
    if (outRect[0] < 0 || outRect[2] < 0 || outRect[1] < 0 || outRect[3] < 0)
        return false;
    return true;
}

void CNNStaticControl::DrawMesh(CSpaceCamera* viewCamera, ColorRGBA8 const& colour, float scale)
{
    m_MeshHolder.SetColor(colour);
    if (m_NoZEnable)
    {
        Win3DEnable(WIN3D_DEPTH_TEST);
        if (m_ZClear)
        {
            // With zclear the mesh is drawn over everything and writes to the depth buffer.
            IRenderPipeline* const pipe = DALib::g_Pipeline;
            pipe->SetRenderState(D3DRS_ZFUNC, D3DCMP_ALWAYS);
            pipe->SetRenderState(D3DRS_ZWRITEENABLE, 1);
            Transform scaled;
            TransformSetIdentity(scaled);
            scaled.rotation = ScaleMatrix(scaled.rotation, scale);
            DALib::g_Renderer->RenderInstance(viewCamera, m_MeshHolder.EngineInstance, 1.0f, DRAW_ROTATE_OFFSET | DRAW_CONJUGATE,
                                   &scaled, nullptr);
        }
        else
        {
            m_MeshHolder.SubmitWin3DEngineInstance(viewCamera, true, scale, 0);
        }
    }
    else
    {
        Win3DDisable(WIN3D_DEPTH_TEST);
        m_MeshHolder.SubmitWin3DEngineInstance(viewCamera, false, scale, 0);
    }
}

// Retail: 0x00588fe0
bool CNNStaticControl::MouseEvent(Win3DMouseEvent const* event)
{
    // The release counts as a click too.
    if (event->Button != WIN3D_MOUSE_LEFT)
        return false;
    TellParent(event->Action == WIN3D_MOUSE_DOUBLE_CLICK ? WIN_NOTIFY_STATIC_DOUBLE_CLICK
                                                         : WIN_NOTIFY_STATIC_CLICK);
    return true;
}

// Retail: 0x005897d0
void CNNStaticControl::ShowToolTip()
{
    ToolTipHoverInfo info;
    info.IDs = m_ToolTipIDs;
    info.IDsAlt = m_ToolTipIDs;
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

// The angles are radians as float bits. Setting one also sets its start angle.
// Retail: 0x00589050
intptr_t CNNStaticControl::SetProperty(int msg, uintptr_t value, uintptr_t extra)
{
    switch (msg)
    {
    case STATIC_PROP_SET_ROLL:
    {
        float const angle = BitCast<float>(value);
        if (HasInstance(this))
            TurnInstanceAngle(this, 0, 1, m_CurRoll, angle);
        m_CurRoll = angle;
        m_StartYpr.z = angle;
        return 0;
    }
    case STATIC_PROP_GET_ROLL:
        return BitCast<intptr_t>(m_CurRoll);
    case STATIC_PROP_SET_PITCH:
    {
        float const angle = BitCast<float>(value);
        if (HasInstance(this))
            TurnInstanceAngle(this, 1, 2, m_CurPitch, angle);
        m_CurPitch = angle;
        m_StartYpr.y = angle;
        return 0;
    }
    case STATIC_PROP_GET_PITCH:
        return BitCast<intptr_t>(m_CurPitch);
    case STATIC_PROP_SET_YAW:
    {
        float const angle = BitCast<float>(value);
        if (HasInstance(this))
            TurnInstanceAngle(this, 2, 0, m_CurYaw, angle);
        m_CurYaw = angle;
        m_StartYpr.x = angle;
        return 0;
    }
    case STATIC_PROP_GET_YAW:
        return BitCast<intptr_t>(m_CurYaw);
    case STATIC_PROP_SET_INSTANCE:
    {
        // The control takes over the instance.
        m_MeshHolder.ReleaseWithAnim();
        m_MeshHolder.EngineInstance = value;
        m_StartYpr = {0.0f, 0.0f, 0.0f};
        m_CurRoll = 0.0f;
        m_CurPitch = 0.0f;
        m_CurYaw = 0.0f;
        if (HasInstance(this))
            PlaceInstanceAtOffset(this);
        return 0;
    }
    case STATIC_PROP_COLOURS:
        m_UseColours = true;
        m_MeshColour = *reinterpret_cast<ColorRGBA8 const*>(value);
        m_WireColour = *reinterpret_cast<ColorRGBA8 const*>(extra);
        return 0;
    case WIN_PROP_RENDER_FLAGS:
        // value holds NO_MESH_RENDER and NO_WIRE_RENDER, extra NO_Z_ENABLE and NO_COLORING.
        m_NoMeshRender = (value & RENDER_FLAGS_LOW_WORD) != 0;
        m_NoWireRender = (value >> RENDER_FLAGS_HIGH_WORD_SHIFT) != 0;
        m_NoZEnable = (extra & RENDER_FLAGS_LOW_WORD) != 0;
        m_NoColoring = (extra >> RENDER_FLAGS_HIGH_WORD_SHIFT) != 0;
        return 0;
    case STATIC_PROP_ENABLE_ROTATION:
    {
        m_EnableRotation = value == 1;
        if (m_EnableRotation)
            return 0;
        Matrix const identity = {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f};
        SetOrientation(&identity);
        return 0;
    }
    case STATIC_PROP_FORCE_RADIUS:
        m_ForceRadius = (float)(unsigned long long)(unsigned)value;
        return 0;
    default:
        return CWinControl::SetProperty(msg, value, extra);
    }
}

// Retail: 0x00588540
void CNNStaticControl::Init(char const* newMeshPath, Vector const* newOffset, char const* hardpoint,
                           Vector const* newHalfExtents, bool newNoZEnable,
                           bool newZClear, bool newNoMeshRender,
                           bool newNoWireRender, bool newNoColoring,
                           bool newRenderToWindow, bool /*newNoClearRender*/,
                           int newForceRadius, int newRotationSpeed,
                           bool newEnableRotation, Vector const* newStartYpr)
{
    if (newMeshPath != nullptr)
        SetMesh(newMeshPath, 0);
    HalfExtents = *newHalfExtents;
    Offset = *newOffset;
    if (HasInstance(this))
        PlaceInstanceAtOffset(this);

    if (hardpoint != nullptr)
    {
        strcpy(m_HardpointName, hardpoint);
        MatrixSetIdentity(m_AttachXform.rotation);
        m_AttachXform.translation = {0.0f, 0.0f, 0.0f};
        if (m_Parent != nullptr)
        {
            CWinControl* const parentControl = m_Parent->AsWinControl();
            if (parentControl != nullptr)
                m_Attached = parentControl->GetHardpointTransform(hardpoint, &m_AttachXform);
        }
    }

    m_NoZEnable = newNoZEnable;
    m_ForceRadius = (float)newForceRadius;
    m_ZClear = newZClear;
    m_NoMeshRender = newNoMeshRender;
    m_RotationSpeed = (float)newRotationSpeed;
    m_NoWireRender = newNoWireRender;
    m_NoColoring = newNoColoring;
    m_RenderToWindow = newRenderToWindow;
    m_EnableRotation = newEnableRotation;
    m_StartYpr = *newStartYpr;
    m_CurYaw = m_StartYpr.x;
    m_CurPitch = m_StartYpr.y;
    m_CurRoll = m_StartYpr.z;
}
