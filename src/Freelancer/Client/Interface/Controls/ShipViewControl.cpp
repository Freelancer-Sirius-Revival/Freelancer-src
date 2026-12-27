// CShipViewControl.
//
// Retail: freelancer.exe, Client\Interface\ShipViewControl.cpp, class ShipViewControl.

#include "ShipViewControl.h"

#include "Common/Graphics/EngineLight.h"
#include "GameFlow/ObjectShip.h"
#include "Space/Effects/EquipVisualSet.h"
#include "Core/FrameTimer.h"
#include "Space/HUD/HUD.h"
#include "Space/HUD/HUDTarget.h"
#include "ToolTipHoverInfo.h"
#include "UIPulse.h"
#include "Common/Graphics/OpenGL.h"
#include "Interface/Win3DEngineSubmit.h"
#include "Interface/WinFactory.h"

#include "Common/CliArch.h"
#include "Common/Archetype.h"
#include "Common/Csys.h"
#include "Common/GoodList.h"
#include "Common/INIReader.h"
#include "Common/DecompExtended.h"
#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Render/IRenderPipeline.h"
#include "Render/RenderPipeline.h"
#include "RendComp/RendComp.h"
#include "X86Math/X86Math.h"
#include "Common/EqObjArchetype.h"

#include <algorithm>
#include <math.h>
#include <string.h>

namespace
{
    CWinfactory<CShipViewControl> s_ShipViewControlFactory(CShipViewControl::FACTORY_NAME);

    // [ShipPreview] fixed_camera_distance.
    bool s_UseFixedCameraDistance = true;
    // [ShipPreview] camera_distance.
    float s_FixedCameraDistance = 14.0f;
    // [ShipPreview] zoom_speed, zoom_inverse, zoom_min_distance, zoom_max_distance.
    float s_PreviewZoomSpeed = 3.0f;
    bool s_PreviewZoomInverse = false;
    float s_PreviewZoomMinDistance = 0.0f;
    float s_PreviewZoomMaxDistance = 100.0f;

    const DecompExtended::Key SHIP_PREVIEW_KEYS[] = {
        DecompExtended::Bool("ShipPreview", "fixed_camera_distance", &s_UseFixedCameraDistance,
                           true, DecompExtended::SIDE_CLIENT,
                           "Ship previews of the ship dealer and the ship trader show all ships "
                           "from the same distance, so their sizes can be compared. false: each "
                           "ship fills the preview. Ship view of the inventory always fills it."),
        DecompExtended::Float("ShipPreview", "camera_distance", &s_FixedCameraDistance, 14.0f,
                            DecompExtended::SIDE_CLIENT, "m",
                            "Ship size that fills the preview with fixed_camera_distance, as a "
                            "radius. Larger values move the camera away, so ships look smaller.")
            .AtLeast(0.0),
        DecompExtended::Float("ShipPreview", "zoom_speed", &s_PreviewZoomSpeed, 3.0f,
                            DecompExtended::SIDE_CLIENT, "m per wheel notch",
                            "Distance that the camera of ship previews (dealers, inventory) moves "
                            "for each step of the mouse wheel. 0: mouse wheel has no effect, as "
                            "in the original.")
            .AtLeast(0.0),
        DecompExtended::Bool("ShipPreview", "zoom_inverse", &s_PreviewZoomInverse, false,
                           DecompExtended::SIDE_CLIENT,
                           "true: mouse wheel works in the opposite direction in ship previews."),
        DecompExtended::Float("ShipPreview", "zoom_min_distance", &s_PreviewZoomMinDistance,
                            0.0f, DecompExtended::SIDE_CLIENT, "m",
                            "Smallest zoom distance from the centre of the ship in ship "
                            "previews. With negative values the camera can pass through the ship."),
        DecompExtended::Float("ShipPreview", "zoom_max_distance", &s_PreviewZoomMaxDistance,
                            100.0f, DecompExtended::SIDE_CLIENT, "m",
                            "Largest zoom distance from the centre of the ship in ship previews."),
    };

    DecompExtended::Registration s_ShipPreviewKeysRegistration(SHIP_PREVIEW_KEYS);

    // Vertical.
    const float PREVIEW_FOV_Y_DEGREES = 25.0f;
    const float PREVIEW_Z_NEAR = 0.1f;
    const float PREVIEW_Z_FAR = 10000.0f;
    // For ships with a radius of 1 or more.
    const float MIN_FRAMED_REACH = 2.0f;
    const float MOUSE_RAY_PROJECT_DISTANCE = 1000.0f;
    // A hull is long when its two smaller extents are less than this share of the sum of all three.
    const float MINOR_EXTENTS_MAX_SHARE = 0.5f;
    const int NO_LIST_RANK = 9999;

    // Share of the bounding sphere that fits into the view. No ship reaches the edge of its sphere.
    const float FITTED_VIEW_SHARE = 0.9f;
    // Radius of a marker as a share of the height of the view.
    const float MARKER_RADIUS_SHARE = 0.045f;
    // The clickable part of the bounding sphere of equipment.
    const float EQUIPMENT_HIT_SHARE = 0.7f;
    const int NO_MARK = -1;

    const ColorRGBA8 MARK_SELECTED_COLOUR = {195, 184, 32, 0xff};
    const ColorRGBA8 MARK_EQUIPMENT_COLOUR = {135, 195, 224, 0xff};
    const ColorRGBA8 MARK_MOUNTABLE_COLOUR = {0x47, 0x95, 0xc5, 0xff};
    const ColorRGBA8 MARK_UNSUITABLE_COLOUR = {0x80, 0x80, 0x80, 0xff};

    const char* const MARKER_MESH = "Interface\\NeuroNet\\Inventory\\mountpoint.3db";

    IRenderPipeline* ShipViewPipeline()
    {
        return DALib::g_Pipeline;
    }

    void BuildYprOrientation(Matrix* m, const Vector* ypr)
    {
        HUDMatrixRotationY(m, ypr->x * DEGREES_TO_RADIANS_FLOAT);
        HUDMatrixRotateRows12(m, ypr->y * DEGREES_TO_RADIANS_FLOAT);
        HUDMatrixRotateRows01(m, ypr->z * DEGREES_TO_RADIANS_FLOAT);
    }

    // The axis of a hull that is much longer on one axis; false for others.
    bool FindDominantAxis(const float (&box)[6], Vector& outAxis)
    {
        outAxis = {0.0f, 0.0f, 0.0f};
        const float dx = box[0] - box[1];
        const float dy = box[2] - box[3];
        const float dz = box[4] - box[5];
        if (dx > dy && dx > dz && (dz + dy) / (dx + (dz + dy)) < MINOR_EXTENTS_MAX_SHARE)
        {
            outAxis.x = 1.0f;
        }
        else if (dy > dx && dy > dz && (dz + dx) / ((dz + dy) + dx) < MINOR_EXTENTS_MAX_SHARE)
        {
            outAxis.y = 1.0f;
        }
        else if (dz > dx && dz > dy && (dy + dx) / ((dz + dy) + dx) < MINOR_EXTENTS_MAX_SHARE)
        {
            outAxis.z = 1.0f;
        }
        else
        {
            return false;
        }
        return true;
    }

    bool IsListedBefore(const ShipViewHPEntry& left, const ShipViewHPEntry& right)
    {
        if (left.SortKey != right.SortKey)
            return left.SortKey < right.SortKey;
        return _stricmp(left.Name.c_str(), right.Name.c_str()) < 0;
    }
} // namespace

// Retail: 0x005836a0
CShipViewControl::CShipViewControl()
{
    m_ShipID.Clear();
    m_ShipHolder.Construct();
    m_Pickable = false;
    m_HasMarkFilter = false;
    m_MarkFilter = HARDPOINT_FILTER_WEAPONS;
    m_MountArchID = NO_ARCHETYPE_ID;
    m_HoverMark = NO_MARK;
    m_Ambient[3] = 0;
    m_Ambient[2] = 0;
    m_Ambient[1] = 0;
    m_Ambient[0] = 0;
    m_FramingRadius = 0.0f;
    m_FramedReach = 0.0f;
    m_ZoomOffset = 0.0f;
    Reset();

    m_ViewOffset = {0.0f, 0.0f, 0.0f};
    m_ViewSize = {0.0f, 0.0f, 0.0f};
    m_AttachPos = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(m_ObjectOrientation);

    m_RotSpeed = {0.0f, 0.0f, 0.0f};
    m_RotAccum.x = 0.0f;
    m_RotAccum.y = 0.0f;
    m_Ambient[0] = 0;
    m_Ambient[1] = 0;
    m_Ambient[2] = 0;
    m_Ambient[3] = 0xff;
    m_FovY = PREVIEW_FOV_Y_DEGREES;
    m_RotAccum.z = 0.0f;

    const float directions[3][3] = {
        {1.0f, 1.0f, -1.0f}, {-0.965f, 0.259f, 0.965f}, {-1.0f, -1.0f, 1.0f}};
    const unsigned char colors[3][4] = {
        {0xff, 0xff, 0xff, 0xff}, {0x32, 0x46, 0x64, 0xff}, {0x32, 0x46, 0x64, 0xff}};
    m_LightCount = 3;
    for (int index = 0; index < m_LightCount; ++index)
    {
        CEngineLight* const light = new CEngineLight(LIGHT_NONE);
        m_Lights[index] = light;
        light->SetType(LIGHT_DIRECTIONAL, false);

        const float x = directions[index][0];
        const float y = directions[index][1];
        const float z = directions[index][2];
        const float inverse = 1.0f / sqrtf(y * y + z * z + x * x);
        Vector direction;
        direction.x = -(x * inverse);
        direction.y = -(y * inverse);
        direction.z = -(z * inverse);
        light->SetDirection(&direction);
        light->SetColorBytes(colors[index]);
        light->Enable();
    }
}

// Retail: 0x00583c30
CShipViewControl::~CShipViewControl()
{
    for (CClientMeshHolder* const holder : m_MountHolders)
    {
        if (holder->EngineInstance != -1)
            holder->ReleaseWithAnim();
        delete holder;
    }

    for (int index = 0; index < m_LightCount; ++index)
        delete m_Lights[index];

    m_Visuals.reset();
    m_ShipHolder.ReleaseWithAnim();
}

// Does not release the mesh.
// Retail: 0x00583b90
void CShipViewControl::Reset()
{
    m_Instance = -1;
    m_SelInstance = -1;
    m_DragLast = {0.0f, 0.0f, 0.0f};
    m_DragYpr = {0.0f, 0.0f, 0.0f};
}

// Retail: 0x00583e30
bool CShipViewControl::Create(CWin3D* newParent, void* data)
{
    CWin3D::Create(newParent, nullptr);
    INIReader* const ini = static_cast<INIReader*>(data);
    if (ini == nullptr)
        return true;

    while (ini->ReadValue())
    {
        if (ini->IsValue("rot_speed"))
        {
            m_RotSpeed = ini->GetVector();
        }
        if (ini->IsValue("offset"))
        {
            m_ViewOffset = ini->GetVector();
        }
        if (ini->IsValue("object_ypr"))
        {
            m_ObjectYpr = ini->GetVector();
            BuildYprOrientation(&m_ObjectOrientation, &m_ObjectYpr);
        }
        if (ini->IsValue("viewSize"))
        {
            m_ViewSize = ini->GetVector();
        }
        else if (ini->IsValue("hardpoint"))
        {
            AttachToHardpoint(ini->GetValueString());
            m_AttachPos = m_AttachXform.translation;
        }
        // Known keys without an effect.
        for (const char* const name : {"show_rect", "show_wireframe", "rect_color", "wire_color"})
            ini->IsValue(name);
    }
    return true;
}

// Retail: 0x005842a0
void CShipViewControl::Init(const Vector* newRotSpeed, const Vector* newOffset, const Vector* newYpr,
                           const Vector* newViewSize, const char* hardpoint)
{
    m_RotSpeed = *newRotSpeed;
    m_ViewOffset = *newOffset;
    m_ObjectYpr = *newYpr;
    BuildYprOrientation(&m_ObjectOrientation, &m_ObjectYpr);
    m_ViewSize = *newViewSize;
    if (hardpoint != nullptr)
    {
        AttachToHardpoint(hardpoint);
        m_AttachPos = m_AttachXform.translation;
    }
}

// Retail: 0x00584470
void CShipViewControl::Draw()
{
    CWin3D::Draw(); // draws only the children
    if (m_Instance == -1)
        return;
    if ((m_ScreenRect[3] | m_ScreenRect[2] | m_ScreenRect[1] | m_ScreenRect[0]) == 0)
        return;

    CEngineLight::ClearRegisteredList();
    unsigned char ambientRGB[3];
    ambientRGB[0] = m_Ambient[0];
    ambientRGB[1] = m_Ambient[1];
    ambientRGB[2] = m_Ambient[2];
    EngineLightSetAmbientRGBBytes(ambientRGB);
    EngineLightApplyList(m_Lights, (unsigned)m_LightCount, AsCamera(&m_Camera), nullptr);

    m_Camera.SetFovY(m_FovY);
    m_Camera.SetViewport(m_ScreenRect);
    int savedViewport[4];
    Win3DGetViewport(WIN3D_QUERY_VIEWPORT, savedViewport);
    ICamera* const viewCamera = AsCamera(&m_Camera);
    Win3DSetViewport(viewCamera, __FILE__, __LINE__);

    IRenderPipeline* const pipe = ShipViewPipeline();
    const int* const view = viewCamera->GetViewport();
    int clearRect[4];
    clearRect[0] = 0;
    clearRect[1] = 0;
    clearRect[2] = view[2] - view[0] - 1;
    clearRect[3] = view[3] - view[1] - 1;
    pipe->ClearBuffers(D3DCLEAR_ZBUFFER, clearRect);
    Win3DApplyCameraPerspective(viewCamera);

    pipe->SetRenderState(D3DRS_ZENABLE, 1);
    pipe->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    pipe->SetRenderState(D3DRS_ZWRITEENABLE, 1);
    // RendComp does not use 0x200.
    DALib::g_Renderer->RenderInstance(viewCamera, m_Instance, 1.0f, DRAW_NO_CULL | 0x200, nullptr,
                                      nullptr);
    DrawHardpoints(*viewCamera);
    Win3DDisable(WIN3D_DEPTH_TEST);
    pipe->SetRenderState(D3DRS_ZENABLE, 0);
    pipe->SetRenderState(D3DRS_ZFUNC, D3DCMP_ALWAYS);
    pipe->SetRenderState(D3DRS_ZWRITEENABLE, 0);
    Win3DDisable(WIN3D_DEPTH_TEST);

    Win3DApplyCamera(AsCamera(Win3DGetCamera()));
    Win3DSetViewportRect(savedViewport[0], savedViewport[1], savedViewport[2],
                         savedViewport[3], __FILE__, __LINE__);
    const unsigned char white[3] = {0xff, 0xff, 0xff};
    CEngineLight::ClearRegisteredList();
    EngineLightSetAmbientRGBBytes(white);
}

void CShipViewControl::SetPosition(const Vector* newPosition)
{
    // The attachment of CWinControl is not used.
    CWin3D::SetPosition(newPosition);
}

// Retail: 0x005846b0
bool CShipViewControl::IsPositionInViewport(const Vector* position)
{
    // Changes m_ScreenRect.
    ComputeScreenRect(position, false);
    const CSpaceCamera* const winCamera = Win3DGetCamera();
    const int width = winCamera->Viewport[2] - winCamera->Viewport[0] + 1;
    const int height = winCamera->Viewport[3] - winCamera->Viewport[1] + 1;
    return m_ScreenRect[0] > 0 && m_ScreenRect[2] < width && m_ScreenRect[1] > 0 &&
           m_ScreenRect[3] < height;
}

// Retail: 0x00584740
void CShipViewControl::Update()
{
    if (m_ShipHolder.HasInstance())
        TurnShip();
    ComputeScreenRect(&Placement.translation, true);

    m_HoverMark = Win3DGetHover() == this ? FindMarkUnderMouse() : NO_MARK;
    if (m_HoverMark != NO_MARK)
        ShowMarkToolTip(m_Marked[(size_t)m_HoverMark]);
}

void CShipViewControl::TurnShip()
{
    if (m_RotSpeed.x == 0.0f && m_RotSpeed.y == 0.0f && m_RotSpeed.z == 0.0f)
    {
        DALib::g_Engine->SetInstanceOrientation(m_ShipHolder.EngineInstance, &m_ObjectOrientation);
        m_ShipHolder.Update();
        return;
    }

    m_RotAccum += m_RotSpeed * (float)GetClientFrameTimeCapped();

    Transform turned;
    Matrix* const m = &turned.rotation;
    HUDMatrixRotationY(m, (m_ObjectYpr.x + m_RotAccum.x) * DEGREES_TO_RADIANS_FLOAT);
    HUDMatrixRotateRows12(m, (m_RotAccum.y + m_ObjectYpr.y) * DEGREES_TO_RADIANS_FLOAT);
    HUDMatrixRotateRows01(m, (m_RotAccum.z + m_ObjectYpr.z) * DEGREES_TO_RADIANS_FLOAT);
    DALib::g_Engine->SetInstanceOrientation(m_ShipHolder.EngineInstance, m);
    m_ShipHolder.Update();

    CentreOnLongestAxis(turned);
}

void CShipViewControl::CentreOnLongestAxis(Transform& turned)
{
    if (m_ShipHolder.EngineInstance == -1 || m_Visuals != nullptr)
        return;
    const ArchetypeIndex arch = DALib::g_Engine->GetInstanceArchetype(m_ShipHolder.EngineInstance);
    if (arch == -1)
        return;
    float box[6];
    box[0] = 0.0f;
    box[1] = 0.0f;
    box[2] = 0.0f;
    box[3] = 0.0f;
    box[4] = 0.0f;
    box[5] = 0.0f;
    DALib::g_Renderer->GetBounds(arch, 1.0f, box);
    DALib::g_Engine->ReleaseHandle(arch);

    Vector axis;
    if (!FindDominantAxis(box, axis))
        return;

    float radius;
    Vector centre;
    DALib::g_Engine->GetInstanceExtent(m_Instance, INSTANCE_EXTENT_SUBTREE, &radius, &centre);
    turned.translation = centre;
    Vector along;
    along.x = radius * axis.x;
    along.y = axis.y * radius;
    along.z = axis.z * radius;
    const Vector tip = TransformPoint(turned, along);
    Transform moved;
    moved.rotation = turned.rotation;
    moved.translation.x = (tip.x - centre.x) * 0.5f;
    moved.translation.y = (tip.y - centre.y) * 0.5f;
    moved.translation.z = (tip.z - centre.z) * 0.5f;
    DALib::g_Engine->SetInstanceMatrix(m_ShipHolder.EngineInstance, &moved);
    DALib::g_Engine->UpdateInstance(m_ShipHolder.EngineInstance, 0, 0.0f);
}

// Retail: 0x00584bd0
bool CShipViewControl::HitTest(const Vector* ray)
{
    const Vector world = *ray * MOUSE_RAY_PROJECT_DISTANCE;
    float x;
    float y;
    float z;
    if (!AsCamera(Win3DGetCamera())->Project(&x, &y, &z, &world))
        return false;
    return m_ScreenRect[0] < x && m_ScreenRect[2] > x && m_ScreenRect[1] < y && m_ScreenRect[3] > y;
}

// Retail: 0x00584c80
void CShipViewControl::DragRotate(bool start)
{
    Vector ray;
    Win3DGetMouseRay(&ray);
    const Vector world = ray * MOUSE_RAY_PROJECT_DISTANCE;
    float x;
    float y;
    float z;
    if (!AsCamera(Win3DGetCamera())->Project(&x, &y, &z, &world))
        return;

    const float left = (float)m_ScreenRect[0];
    const float top = (float)m_ScreenRect[1];
    if (x <= left || x >= m_ScreenRect[2] || y <= top || y >= m_ScreenRect[3])
        return;

    const float halfWidth = (float)(m_ScreenRect[2] - m_ScreenRect[0]) * 0.5f;
    const float halfHeight = (float)(m_ScreenRect[3] - m_ScreenRect[1]) * 0.5f;
    Vector angles;
    angles.x = 180.0f - (left + halfWidth - x) / fabsf(halfWidth) * 90.0f;
    angles.y = -90.0f - (top + halfHeight - y) / fabsf(halfHeight) * 90.0f;
    angles.z = 0.0f;
    if (start)
    {
        m_DragLast = angles;
        return;
    }

    // Upside down, the mouse turns the ship the other way.
    float yawDelta = angles.x - m_DragLast.x;
    const float pitchDelta = angles.y - m_DragLast.y;
    const float rollDelta = -m_DragLast.z;
    if (m_DragYpr.y > 180.0f || m_DragYpr.y < -180.0f)
        yawDelta = -yawDelta;
    m_DragYpr.x = yawDelta + m_DragYpr.x;
    m_DragYpr.y = pitchDelta + m_DragYpr.y;
    m_DragYpr.z = rollDelta + m_DragYpr.z;
    m_DragLast = angles;

    if (m_DragYpr.x < -360.0)
    {
        float value = m_DragYpr.x;
        do
            value += 360.0f;
        while (value < -360.0);
        m_DragYpr.x = value;
    }
    if (m_DragYpr.y < -360.0)
    {
        float value = m_DragYpr.y;
        do
            value += 360.0f;
        while (value < -360.0);
        m_DragYpr.y = value;
    }
    if (m_DragYpr.x > 360.0)
    {
        float value = m_DragYpr.x;
        do
            value -= 360.0f;
        while (value > 360.0);
        m_DragYpr.x = value;
    }
    if (m_DragYpr.y > 360.0)
    {
        float value = m_DragYpr.y;
        do
            value -= 360.0f;
        while (value > 360.0);
        m_DragYpr.y = value;
    }

    m_ObjectYpr = m_DragYpr;
    BuildYprOrientation(&m_ObjectOrientation, &m_ObjectYpr);
}

// Retail: 0x00585070
void CShipViewControl::SetDragYpr(const Vector* ypr)
{
    m_DragYpr = *ypr;
}

// Retail: 0x005850f0
void CShipViewControl::LoadEquipment(const EquipDescList* list)
{
    // The instances of the old equipment are deleted.
    m_SelInstance = -1;
    m_Marked.clear();
    m_HoverMark = NO_MARK;
    if (m_Visuals != nullptr)
    {
        m_Visuals->Clear();
        m_Visuals.reset();
    }
    if (list == nullptr)
        return;

    m_Equipment.Clear();
    m_Equipment = *list;

    m_Visuals = std::make_unique<EquipVisualSet>();
    m_Visuals->Populate(m_Instance);

    // Only items on a hardpoint of the ship are shown.
    const CHardpointSummary* const summary = m_Visuals->GetSummary();
    std::list<EquipDesc>::iterator it = m_Equipment.begin();
    while (it != m_Equipment.end())
    {
        const EquipDesc& desc = *it;
        if (desc.IsInternal() || summary->FindName(desc.Hardpoint.Value) == -1)
        {
            it = m_Equipment.Erase(it);
            continue;
        }
        ++it;
    }
    m_Visuals->AttachAll(&m_Equipment);

    RefreshMarkedHardpoints();
}

// Retail: 0x00585380
void CShipViewControl::SetInstance(long newInstance, bool fixedDistance)
{
    // The parts with the hardpoints are deleted with the old mesh.
    m_Marked.clear();
    m_HoverMark = NO_MARK;

    if (newInstance == -1)
    {
        m_Instance = -1;
        if (m_ShipHolder.HasInstance())
            m_ShipHolder.ReleaseWithAnim();
        return;
    }
    m_Instance = newInstance;
    const InstanceIndex handle = newInstance;

    // The centre in the space of the instance.
    Transform xform = *DALib::g_Engine->GetInstanceTransform(handle);
    float radius = 0.0f;
    Vector centre;
    DALib::g_Engine->GetInstanceExtent(handle, INSTANCE_EXTENT_SUBTREE, &radius, &centre);
    const Vector world = TransformPoint(*DALib::g_Engine->GetInstanceTransform(handle), centre);
    Vector local = InverseTransformPoint(xform, world);

    const Vector extent = {radius, radius, radius};
    HUDInstanceBounds bounds;
    bounds.Min = local - extent;
    local = InverseTransformPoint(xform, world);
    bounds.Max = local + extent;
    bounds.ExpandChildren(handle, &xform, true);

    m_Center = (bounds.Max + bounds.Min) * 0.5f;
    m_FramingRadius =
        std::max<float>(bounds.Max.x - bounds.Min.x, bounds.Max.z - bounds.Min.z) * 0.5f;

    // The bounding sphere can have its centre beside the origin.
    float extentRadius = m_FramingRadius;
    Vector extentCentre;
    DALib::g_Engine->GetInstanceExtent(m_Instance, INSTANCE_EXTENT_SUBTREE, &extentRadius, &extentCentre);
    m_FramingRadius += Length(extentCentre);
    if (fixedDistance && s_UseFixedCameraDistance)
        m_FramingRadius = s_FixedCameraDistance;

    m_ZoomOffset = 0.0f;
    PlaceCamera();
    m_ScreenRect[3] = 0;
    m_ScreenRect[2] = 0;
    m_ScreenRect[1] = 0;
    m_ScreenRect[0] = 0;
}

// Retail: 0x00585630
void CShipViewControl::PlaceCamera()
{
    if (m_Instance == -1)
        return;

    if (m_FramingRadius < 1.0f)
        m_FramedReach = m_FramingRadius * 2.0f;
    else
        m_FramedReach = std::max<float>(
            m_FramingRadius / tanf(m_FovY * DEGREES_TO_RADIANS_FLOAT), MIN_FRAMED_REACH);

    const Transform& instance = *DALib::g_Engine->GetInstanceTransform(m_Instance);
    const Vector focus = TransformPoint(instance, m_Center);

    // Turned by -90 degrees about x.
    Transform eye = instance;
    for (int row = 0; row < 3; ++row)
    {
        const float y = eye.rotation.e[row][1];
        eye.rotation.e[row][1] = -eye.rotation.e[row][2];
        eye.rotation.e[row][2] = y;
    }

    const Vector back = {eye.rotation.e[0][2], eye.rotation.e[1][2], eye.rotation.e[2][2]};
    eye.translation = focus + back * m_FramedReach;
    m_Camera.MarkViewDirty();
    m_Camera.WorldXform.rotation = eye.rotation;
    m_Camera.WorldXform.translation = eye.translation;
}

bool CShipViewControl::MouseWheelEvent(int value)
{
    if (s_PreviewZoomSpeed == 0.0f || m_Instance == -1 || value == 0)
        return CWinControl::MouseWheelEvent(value);

    // The settings are for a ship at the fixed distance. A large ship that fits into the view is
    // further away.
    const float fixedReach = s_FixedCameraDistance / tanf(m_FovY * DEGREES_TO_RADIANS_FLOAT);
    const float scale = fixedReach > 0.0f ? std::max<float>(m_FramedReach / fixedReach, 1.0f) : 1.0f;

    // One step per event, whatever its value.
    const bool nearer = (value > 0) != s_PreviewZoomInverse;
    const float step = s_PreviewZoomSpeed * scale;
    float distance = m_FramedReach + m_ZoomOffset + (nearer ? -step : step);
    if (distance > s_PreviewZoomMaxDistance * scale)
        distance = s_PreviewZoomMaxDistance * scale;
    if (distance < s_PreviewZoomMinDistance)
        distance = s_PreviewZoomMinDistance;

    // Along the view axis, which points from the ship to the camera.
    const float move = distance - m_FramedReach - m_ZoomOffset;
    m_ZoomOffset = distance - m_FramedReach;
    const Matrix& rotation = m_Camera.WorldXform.rotation;
    m_Camera.MarkViewDirty();
    m_Camera.WorldXform.translation.x += rotation.e[0][2] * move;
    m_Camera.WorldXform.translation.y += rotation.e[1][2] * move;
    m_Camera.WorldXform.translation.z += rotation.e[2][2] * move;
    return true;
}

// Retail: 0x00585890
bool CShipViewControl::LoadMesh(const char* path, const char* materialPath, bool fixedDistance,
                               bool dpConnect)
{
    if (path == nullptr || path[0] == '\0')
        return m_Instance != -1;

    m_ShipHolder.ReleaseWithAnim();
    m_ShipHolder.LoadFromPath(path, materialPath, false);
    // The engine crashes on the transform of a missing instance.
    if (!m_ShipHolder.HasInstance())
    {
        SetInstance(-1, fixedDistance);
        return false;
    }
    if (dpConnect)
        GFShipApplyCollisionDamage(m_ShipHolder.EngineInstance);
    SetInstance(m_ShipHolder.EngineInstance, fixedDistance);

    // Moves the centre of the ship to the origin.
    float radius;
    Vector extentCentre;
    DALib::g_Engine->GetInstanceExtent(m_Instance, INSTANCE_EXTENT_SUBTREE, &radius, &extentCentre);
    Transform framed = *DALib::g_Engine->GetInstanceTransform(m_Instance);
    Vector delta = extentCentre - framed.translation;
    const Vector local = InverseRotateVector(framed.rotation, delta);
    Transform placed;
    MatrixSetIdentity(placed.rotation);
    placed.translation = local;
    DALib::g_Engine->SetInstanceMatrix(m_ShipHolder.EngineInstance, &placed);
    DALib::g_Engine->UpdateInstance(m_ShipHolder.EngineInstance, 0, 0.0f);
    if (!fixedDistance)
        FitCamera();
    return m_Instance != -1;
}

void CShipViewControl::FitCamera()
{
    float radius = 0.0f;
    DALib::g_Engine->GetInstanceExtent(m_Instance, INSTANCE_EXTENT_SUBTREE, &radius, &m_Center);
    m_FramingRadius = radius * FITTED_VIEW_SHARE;
    // The view is narrower than high, and the angle of the camera is the vertical one.
    const float aspect = m_ViewSize.y != 0.0f ? fabsf(m_ViewSize.x / m_ViewSize.y) : 1.0f;
    if (aspect > 0.0f && aspect < 1.0f)
        m_FramingRadius /= aspect;
    PlaceCamera();
}

// Retail: 0x00585a90
bool CShipViewControl::LoadShip(const IDString* newShipID, bool fixedDistance, bool dpConnect)
{
    LoadEquipment(nullptr);
    m_ShipID.ID = newShipID->ID;
    const Archetype::CShipArchetype* const ship = Archetype::GetShip((GameArchetypeID)m_ShipID.ID);
    if (ship == nullptr)
    {
        m_ShipID.Clear();
        SetInstance(-1, fixedDistance);
        return false;
    }

    // Keeps the material libraries loaded until the mesh has them.
    Archetype::CliMaterialEntry* entries[4];
    const int entryCount = Archetype::ResolveMaterialEntryList(
        Archetype::CliObjMaterialPaths(ship->Companion), entries, _countof(entries));
    LoadMesh(ship->DAArchetype.Value, 0, fixedDistance, dpConnect);
    for (int index = 0; index < entryCount; ++index)
        Archetype::ReleaseMaterialEntrySlot(&entries[index]);
    return true;
}

// Retail: 0x00585bd0
void CShipViewControl::SelectInstance(long newSelection, bool /*flag*/)
{
    if (newSelection != -1)
        m_SelInstance = newSelection;
}

// The original has three functions here, for a hardpoint class, an EquipDesc and a good. They also
// find the kind of the item, which nothing reads.
// Retail: 0x00585cd0, 0x00585d20, 0x00585d90
void CShipViewControl::ClearSelection(bool /*flag*/)
{
    m_SelInstance = -1;
}

// Retail: 0x00585e20
const char* CShipViewControl::GetHardpointOfInstance(long itemInstance) const
{
    if (itemInstance == -1 || m_Visuals == nullptr)
        return nullptr;
    for (int index = 0; index < m_Visuals->GetCount(); ++index)
    {
        if (m_Visuals->GetInstance(index) == itemInstance)
            return m_Visuals->GetSummary()->GetName(index);
    }
    return nullptr;
}

// Retail: 0x00585e80
long CShipViewControl::GetInstanceOnHardpoint(const char* name) const
{
    // Mounted items of older savegames can have no hardpoint name.
    if (m_Visuals == nullptr || name == nullptr)
        return -1;
    const CHardpointSummary* const summary = m_Visuals->GetSummary();
    for (int index = 0; index < summary->GetCount(); ++index)
    {
        if (_stricmp(summary->GetName(index), name) == 0)
            return m_Visuals->GetInstance(index);
    }
    return -1;
}

// Retail: 0x00585ef0
const char* CShipViewControl::FindHardpointForEquipDesc(const EquipDesc* desc,
                                                       bool firstMatch) const
{
    if (desc == nullptr)
        return nullptr;
    return FindHardpointForGood(Arch2Good(desc->ArchID), firstMatch);
}

// The hardpoints that take the hp_type of the good. Among several free ones, takes the one that the
// hardpoint list shows first.
// Retail: 0x00585f20
const char* CShipViewControl::FindHardpointForGood(TradeGoodID goodID, bool firstMatch) const
{
    if (m_Visuals == nullptr || goodID == NO_GOOD_ID)
        return nullptr;

    const CGoodInfo* const good = GoodList::FindByID(goodID);
    if (good == nullptr)
        return nullptr;
    const Archetype::CEquipmentArchetype* const equipment = Archetype::GetEquipment(good->ArchID);
    if (equipment == nullptr)
        return nullptr;

    const Archetype::CShipArchetype* const ship = Archetype::GetShipByName(m_ShipID);
    const CHardpointSummary* const summary = m_Visuals->GetSummary();
    if (summary == nullptr || ship == nullptr)
        return nullptr;
    std::vector<const char*> names; // free hardpoints

    for (const Archetype::LegalHardpoint& hardpoint : ship->LegalHardpoints)
    {
        const int summaryIndex = summary->FindName(hardpoint.Name.Value);
        if (summaryIndex == -1 || !ship->CanMount(*equipment, hardpoint.Name.Value))
            continue;
        if (firstMatch)
            return summary->GetName(summaryIndex);
        if (IsHardpointFree(summaryIndex))
            names.push_back(summary->GetName(summaryIndex));
    }

    if (names.empty())
        return nullptr;
    if (names.size() == 1)
        return names[0];
    return FindFirstListed(names);
}

const char* CShipViewControl::FindFirstListed(const std::vector<const char*>& names) const
{
    int best = 0;
    int bestRank = NO_LIST_RANK;
    const int nameCount = (int)names.size();
    const int listCount = (int)m_HPList.size();
    for (int nameIndex = 0; nameIndex < nameCount; ++nameIndex)
    {
        for (int listIndex = 0; listIndex < listCount; ++listIndex)
        {
            if (_stricmp(m_HPList[(size_t)listIndex].Name.c_str(), names[nameIndex]) !=
                0)
                continue;
            if (listIndex < bestRank)
            {
                bestRank = listIndex;
                best = nameIndex;
            }
            break;
        }
    }
    return names[(size_t)best];
}

// A negative coordinate clears the rectangle.
// Retail: 0x00586310
void CShipViewControl::ComputeScreenRect(const Vector* position, bool setCamera)
{
    const float baseX = m_AttachPos.x + m_ViewOffset.x;
    const float baseY = m_AttachPos.y + m_ViewOffset.y;
    const float baseZ = m_AttachPos.z + m_ViewOffset.z;
    const float pointX = baseX + position->x;
    const float pointY = baseY + position->y;
    const float pointZ = baseZ + position->z;
    ICamera* const winCamera = AsCamera(Win3DGetCamera());

    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    Vector corner;
    corner.x = pointX - m_ViewSize.x;
    corner.y = pointY - m_ViewSize.y;
    corner.z = pointZ - m_ViewSize.z;
    winCamera->Project(&x, &y, &z, &corner);
    m_ScreenRect[0] = (int)x;
    m_ScreenRect[1] = (int)y;
    corner.x = pointX + m_ViewSize.x;
    corner.y = pointY + m_ViewSize.y;
    corner.z = pointZ + m_ViewSize.z;
    winCamera->Project(&x, &y, &z, &corner);
    m_ScreenRect[2] = (int)x;
    m_ScreenRect[3] = (int)y;

    if (m_ScreenRect[0] < 0 || m_ScreenRect[1] < 0 || m_ScreenRect[2] < 0 || m_ScreenRect[3] < 0)
    {
        m_ScreenRect[3] = 0;
        m_ScreenRect[2] = 0;
        m_ScreenRect[1] = 0;
        m_ScreenRect[0] = 0;
        return;
    }
    if (!setCamera)
        return;

    m_Camera.SetViewport(m_ScreenRect);
    m_Camera.ZNear = PREVIEW_Z_NEAR;
    m_Camera.ZFar = PREVIEW_Z_FAR;
}

// The original collects the hp types of the hardpoint and sorts them into fixed groups.
const HardpointDisplay* CShipViewControl::GetHardpointDisplay(const char* hpName) const
{
    if (hpName == nullptr || m_ShipID.IsEmpty())
        return nullptr;
    const Archetype::CShipArchetype* const ship = Archetype::GetShipByName(m_ShipID);
    if (ship == nullptr)
        return nullptr;
    const Archetype::LegalHardpoint* const hardpoint = ship->FindHardpoint(hpName);
    if (hardpoint == nullptr)
        return nullptr;
    const HardpointDisplay* const display = HardpointDisplayFind(hardpoint->TypeIDs);
    return display != nullptr && display->IDsName != 0 ? display : nullptr;
}

bool CShipViewControl::CanMountOnHardpoint(GameArchetypeID archID, const char* hpName) const
{
    if (hpName == nullptr || m_ShipID.IsEmpty())
        return false;
    const Archetype::CEquipmentArchetype* const equipment = Archetype::GetEquipment(archID);
    const Archetype::CShipArchetype* const ship = Archetype::GetShipByName(m_ShipID);
    return equipment != nullptr && ship != nullptr && ship->CanMount(*equipment, hpName);
}

bool CShipViewControl::IsHardpointFree(int index) const
{
    return m_Visuals->GetInstance(index) == -1 && GetEquipmentOnHardpoint(index) == NO_ARCHETYPE_ID;
}

GameArchetypeID CShipViewControl::GetEquipmentOnHardpoint(int index) const
{
    const char* const name = m_Visuals->GetSummary()->GetName(index);
    for (const EquipDesc& item : m_Equipment)
    {
        if (item.Hardpoint.Value == nullptr || _stricmp(item.Hardpoint.Value, name) != 0)
            continue;
        const Archetype::CEquipmentArchetype* const equipment = Archetype::GetEquipment(item.ArchID);
        if (equipment != nullptr && !equipment->HPType.IsEmpty())
            return item.ArchID;
    }
    return NO_ARCHETYPE_ID;
}

// Retail: 0x005868c0
void CShipViewControl::SetViewSize(const float* newViewSize)
{
    m_ViewSize = {newViewSize[0], newViewSize[1], newViewSize[2]};
}

// Retail: 0x005868e0
void CShipViewControl::SetRotSpeed(const Vector* newRotSpeed)
{
    m_RotSpeed = *newRotSpeed;
}

// Retail: 0x00586900
void CShipViewControl::SetObjectYpr(const Vector* newYpr)
{
    m_ObjectYpr = *newYpr;
    BuildYprOrientation(&m_ObjectOrientation, &m_ObjectYpr);
}

// Retail: 0x00586a10
void CShipViewControl::SetAttachPosition(const Vector* newPosition)
{
    m_AttachPos = *newPosition;
}

// Sorted by the order of the types in hardpoint_types.ini, then by name.
// Retail: 0x00586b70
void CShipViewControl::BuildHardpointList()
{
    m_HPList.clear();
    if (m_Visuals == nullptr)
        return;

    const CHardpointSummary* const summary = m_Visuals->GetSummary();
    if (summary == nullptr)
        return;

    const Archetype::CShipArchetype* const ship = Archetype::GetShipByName(m_ShipID);
    for (int index = 0; index < summary->GetCount(); ++index)
    {
        summary->GetInfo(index);
        const char* const name = summary->GetName(index);
        const HardpointDisplay* const display = GetHardpointDisplay(name);
        if (display == nullptr)
            continue;
        ShipViewHPEntry entry;
        entry.IDs = display->IDsName;
        entry.Name = name;
        entry.SortKey = HardpointDisplayOrder(ship->FindHardpoint(name)->TypeIDs);
        entry.Filter = display->Filter;
        entry.IDsInfo = display->IDsInfo;
        m_HPList.push_back(entry);
    }
    std::stable_sort(m_HPList.begin(), m_HPList.end(), IsListedBefore);
    RefreshMarkedHardpoints();
}

// Retail: 0x00587050
int CShipViewControl::GetHardpointListCount() const
{
    return (int)m_HPList.size();
}

// Retail: 0x00587070
const ShipViewHPEntry* CShipViewControl::GetHardpointListEntry(int index) const
{
    if (index < 0 || (size_t)index >= m_HPList.size())
        return nullptr;
    return &m_HPList[(size_t)index];
}

void CShipViewControl::ShowHardpoints(const HardpointFilter* filter, GameArchetypeID archID,
                                      const char* selected)
{
    m_Pickable = true;
    m_HasMarkFilter = filter != nullptr;
    if (filter != nullptr)
        m_MarkFilter = *filter;
    m_MountArchID = archID;
    m_SelectedHardpoint = selected != nullptr ? selected : "";
}

void CShipViewControl::RefreshMarkedHardpoints()
{
    m_Marked.clear();
    m_HoverMark = NO_MARK;
    if (m_Visuals == nullptr || m_Visuals->GetSummary() == nullptr)
        return;

    // A part that was shot off takes its hardpoints with it.
    for (const ShipViewHPEntry& entry : m_HPList)
    {
        MarkedHardpoint mark;
        mark.Index = m_Visuals->GetSummary()->FindName(entry.Name.c_str());
        if (mark.Index == -1)
            continue;
        mark.Filter = entry.Filter;
        mark.IDsName = entry.IDs;
        mark.Free = IsHardpointFree(mark.Index);
        mark.ArchID = GetEquipmentOnHardpoint(mark.Index);
        m_Marked.push_back(mark);
    }
    LoadMarkers(m_Marked.size());
}

void CShipViewControl::LoadMarkers(size_t count)
{
    while (m_MountHolders.size() < count)
    {
        CClientMeshHolder* const holder = new CClientMeshHolder();
        holder->Construct();
        holder->LoadFromPath(MARKER_MESH, nullptr, true);
        m_MountHolders.push_back(holder);
    }
}

bool CShipViewControl::ProjectToView(const Vector& world, ScreenSpot& out)
{
    float depth = 0.0f;
    if (!m_Camera.Project(&out.X, &out.Y, &depth, &world))
        return false;
    out.PixelsPerMetre = fabsf(m_Camera.YScale) / depth;
    return true;
}

Vector CShipViewControl::GetMarkPosition(const MarkedHardpoint& mark) const
{
    const CHardpointSummary* const summary = m_Visuals->GetSummary();
    return TransformPoint(*DALib::g_Engine->GetInstanceTransform(summary->GetInstance(mark.Index)),
                          summary->GetInfo(mark.Index).Position);
}

float CShipViewControl::GetMarkerRadius() const
{
    return (float)(m_ScreenRect[3] - m_ScreenRect[1]) * MARKER_RADIUS_SHARE;
}

bool CShipViewControl::ProjectEquipment(const MarkedHardpoint& mark, ScreenSpot& out,
                                        float& outRadius)
{
    const InstanceIndex instance = m_Visuals->GetInstance(mark.Index);
    if (instance == INVALID_INSTANCE_INDEX)
        return false;
    float radius = 0.0f;
    Vector centre;
    DALib::g_Engine->GetInstanceExtent(instance, INSTANCE_EXTENT_SUBTREE, &radius, &centre);
    if (!ProjectToView(TransformPoint(*DALib::g_Engine->GetInstanceTransform(instance), centre), out))
        return false;
    outRadius = radius * out.PixelsPerMetre;
    return true;
}

bool CShipViewControl::HasMarker(const MarkedHardpoint& mark)
{
    if (!m_HasMarkFilter || mark.Filter != m_MarkFilter)
        return false;
    ScreenSpot spot;
    float radius = 0.0f;
    return mark.Free || !ProjectEquipment(mark, spot, radius) || radius < GetMarkerRadius();
}

bool CShipViewControl::CanTakeMountItem(const MarkedHardpoint& mark) const
{
    return m_MountArchID == NO_ARCHETYPE_ID ||
           CanMountOnHardpoint(m_MountArchID, m_Visuals->GetSummary()->GetName(mark.Index));
}

ColorRGBA8 CShipViewControl::GetMarkColour(int markIndex) const
{
    const MarkedHardpoint& mark = m_Marked[(size_t)markIndex];
    ColorRGBA8 colour = MARK_EQUIPMENT_COLOUR;
    if (_stricmp(m_Visuals->GetSummary()->GetName(mark.Index), m_SelectedHardpoint.c_str()) == 0)
        colour = MARK_SELECTED_COLOUR;
    else if (mark.Free && m_MountArchID == NO_ARCHETYPE_ID)
        colour = MARK_SELECTED_COLOUR;
    else if (mark.Free)
        colour = CanTakeMountItem(mark) ? MARK_MOUNTABLE_COLOUR : MARK_UNSUITABLE_COLOUR;

    if (markIndex == m_HoverMark)
        NNUIPulseBlendFrom(&colour, colour);
    return colour;
}

// Markers are drawn over the ship, so they come before equipment.
int CShipViewControl::FindMarkUnderMouse()
{
    if (!m_Pickable || m_Instance == -1 || m_Visuals == nullptr)
        return NO_MARK;

    Vector ray;
    Win3DGetMouseRay(&ray);
    const Vector mouseWorld = ray * MOUSE_RAY_PROJECT_DISTANCE;
    float mouseX = 0.0f;
    float mouseY = 0.0f;
    float mouseZ = 0.0f;
    if (!HitTest(&ray) ||
        !AsCamera(Win3DGetCamera())->Project(&mouseX, &mouseY, &mouseZ, &mouseWorld))
        return NO_MARK;
    m_Camera.SetFovY(m_FovY);

    int bestMarker = NO_MARK;
    int bestEquipment = NO_MARK;
    float bestMarkerShare = 1.0f;
    float bestEquipmentShare = 1.0f;
    for (int index = 0; index < (int)m_Marked.size(); ++index)
    {
        const MarkedHardpoint& mark = m_Marked[(size_t)index];
        const bool marker = HasMarker(mark);
        ScreenSpot spot;
        float radius = GetMarkerRadius();
        if (marker)
        {
            if ((mark.Free && !CanTakeMountItem(mark)) || !ProjectToView(GetMarkPosition(mark), spot))
                continue;
        }
        else
        {
            if (mark.Free || !ProjectEquipment(mark, spot, radius))
                continue;
            radius *= EQUIPMENT_HIT_SHARE;
        }
        if (radius <= 0.0f)
            continue;

        const float dx = spot.X - mouseX;
        const float dy = spot.Y - mouseY;
        const float share = sqrtf(dx * dx + dy * dy) / radius;
        float& bestShare = marker ? bestMarkerShare : bestEquipmentShare;
        if (share >= bestShare)
            continue;
        bestShare = share;
        (marker ? bestMarker : bestEquipment) = index;
    }
    return bestMarker != NO_MARK ? bestMarker : bestEquipment;
}

void CShipViewControl::DrawHardpoints(ICamera& camera)
{
    if (!m_Pickable || m_Visuals == nullptr)
        return;

    for (int index = 0; index < (int)m_Marked.size(); ++index)
    {
        const MarkedHardpoint& mark = m_Marked[(size_t)index];
        if (index != m_HoverMark && (!m_HasMarkFilter || mark.Filter != m_MarkFilter))
            continue;
        SubmitWin3DTintedEngineInstanceWrapped(&camera, m_Visuals->GetInstance(mark.Index), true,
                                               GetMarkColour(index), true, 1.0f, DRAW_NO_CULL);
    }

    // Like the other symbols of the interface, not in the dim light of the view.
    const unsigned char white[3] = {0xff, 0xff, 0xff};
    CEngineLight::ClearRegisteredList();
    EngineLightSetAmbientRGBBytes(white);
    // mountpoint.3db is visible only from behind.
    const SavedRenderState cullMode(DALib::g_Pipeline, D3DRS_CULLMODE, D3DCULL_NONE);

    // The markers face the camera and have the same size on the screen at every distance.
    Transform placed;
    placed.rotation = m_Camera.WorldXform.rotation;
    for (int index = 0; index < (int)m_Marked.size(); ++index)
    {
        const MarkedHardpoint& mark = m_Marked[(size_t)index];
        if (!HasMarker(mark))
            continue;
        placed.translation = GetMarkPosition(mark);
        ScreenSpot spot;
        if (!ProjectToView(placed.translation, spot))
            continue;

        CClientMeshHolder* const holder = m_MountHolders[(size_t)index];
        holder->SetMatrix(&placed);
        holder->Update();
        Vector centre;
        const float radius = holder->GetBoundingSphere(&centre);
        holder->SetColor(GetMarkColour(index));
        holder->SubmitWin3DEngineInstance(&camera, false,
                                          GetMarkerRadius() / (spot.PixelsPerMetre * radius),
                                          DRAW_NO_CULL);
    }
}

// The name of the equipment, or what the empty hardpoint is for.
void CShipViewControl::ShowMarkToolTip(const MarkedHardpoint& mark)
{
    int ids = mark.IDsName;
    const Archetype::CEquipmentArchetype* const equipment =
        mark.ArchID != NO_ARCHETYPE_ID ? Archetype::GetEquipment(mark.ArchID) : nullptr;
    if (equipment != nullptr)
        ids = equipment->IDsName;
    ScreenSpot spot;
    if (ids == 0 || !ProjectToView(GetMarkPosition(mark), spot))
        return;

    // From the pixels back to the window that contains the view.
    const float shareX = (spot.X - (float)m_ScreenRect[0]) / (float)(m_ScreenRect[2] - m_ScreenRect[0]);
    const float shareY = (spot.Y - (float)m_ScreenRect[1]) / (float)(m_ScreenRect[3] - m_ScreenRect[1]);
    const Vector centre = Placement.translation + m_AttachPos + m_ViewOffset;

    ToolTipHoverInfo info;
    info.IDs = ids;
    info.IDsAlt = ids;
    info.WorldPos.x = centre.x + (shareX * 2.0f - 1.0f) * m_ViewSize.x;
    info.WorldPos.y = centre.y + (shareY * 2.0f - 1.0f) * m_ViewSize.y;
    info.WorldPos.z = centre.z;
    info.HalfExtents.x = fabsf(m_ViewSize.y) * 2.0f * MARKER_RADIUS_SHARE;
    info.HalfExtents.y = info.HalfExtents.x;
    info.Live = true;
    NNToolTipFeedHover(&info);
}

bool CShipViewControl::MouseEvent(const Win3DMouseEvent* event)
{
    if (event->Button == WIN3D_MOUSE_LEFT &&
        (event->Action == WIN3D_MOUSE_PRESS || event->Action == WIN3D_MOUSE_DOUBLE_CLICK))
    {
        // The equipment can have changed since Update.
        const int hit = FindMarkUnderMouse();
        if (hit != NO_MARK)
        {
            const MarkedHardpoint mark = m_Marked[(size_t)hit];
            // The parent loads the equipment again, which deletes the name.
            const std::string name = m_Visuals->GetSummary()->GetName(mark.Index);
            TellParent(mark.Free ? WIN_NOTIFY_SHIP_VIEW_DROP : WIN_NOTIFY_SHIP_VIEW_PICK,
                       reinterpret_cast<uintptr_t>(name.c_str()));
            return true;
        }
    }
    return CWinControl::MouseEvent(event);
}

// Retail: 0x005a1020
CShipViewControl* CWinControl::CreateShipViewControl(const char* name, const Vector* rotSpeed,
                                                   const Vector* newOffset, const Vector* ypr,
                                                   const Vector* newViewSize, const char* hardpoint)
{
    CShipViewControl* const view = WinCreate<CShipViewControl>(name, this);
    if (view != nullptr)
        view->Init(rotSpeed, newOffset, ypr, newViewSize, hardpoint);
    return view;
}
