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
#include "UIPulse.h"
#include "Common/Graphics/OpenGL.h"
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
#include "RendComp/RendComp.h"
#include "X86Math/X86Math.h"
#include "Common/EqObjArchetype.h"

#include <algorithm>
#include <math.h>
#include <string.h>

CWinfactory<CShipViewControl> g_ShipViewControlFactory("ShipViewControl");

namespace
{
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
                           "The ship previews of the ship dealer, the ship trader and the "
                           "inventory frame every ship at camera_distance; false frames each "
                           "ship to its own size."),
        DecompExtended::Float("ShipPreview", "camera_distance", &s_FixedCameraDistance, 14.0f,
                            DecompExtended::SIDE_CLIENT, "m",
                            "Radius those ship previews frame while fixed_camera_distance is "
                            "on; a larger value moves the camera further out.")
            .AtLeast(0.0),
        DecompExtended::Float("ShipPreview", "zoom_speed", &s_PreviewZoomSpeed, 3.0f,
                            DecompExtended::SIDE_CLIENT, "m per wheel notch",
                            "Camera movement per wheel notch in dealer "
                            "and inventory ship previews. Set to 0 "
                            "to let the interface handle scrolling.")
            .AtLeast(0.0),
        DecompExtended::Bool("ShipPreview", "zoom_inverse", &s_PreviewZoomInverse, false,
                           DecompExtended::SIDE_CLIENT,
                           "Reverse the mouse wheel direction in ship previews."),
        DecompExtended::Float("ShipPreview", "zoom_min_distance", &s_PreviewZoomMinDistance,
                            0.0f, DecompExtended::SIDE_CLIENT, "m",
                            "Minimum zoom distance from the ship's centre. "
                            "Negative values let the camera pass through the ship."),
        DecompExtended::Float("ShipPreview", "zoom_max_distance", &s_PreviewZoomMaxDistance,
                            100.0f, DecompExtended::SIDE_CLIENT, "m",
                            "Maximum zoom distance from the ship's centre."),
    };

    DecompExtended::Registration s_ShipPreviewKeysRegistration(SHIP_PREVIEW_KEYS);

    // Vertical.
    float const PREVIEW_FOV_Y_DEGREES = 25.0f;
    float const PREVIEW_Z_NEAR = 0.1f;
    float const PREVIEW_Z_FAR = 10000.0f;
    // For ships with a radius of 1 or more.
    float const MIN_FRAMED_REACH = 2.0f;
    float const MOUSE_RAY_PROJECT_DISTANCE = 1000.0f;
    // A hull is long when its two smaller extents are less than this share of the sum of all three.
    float const MINOR_EXTENTS_MAX_SHARE = 0.5f;
    int const NO_LIST_RANK = 9999;

    // The order of the hardpoint list.
    struct HPTypeCaption
    {
        int HPType;
        int IDs;
    };

    HPTypeCaption const SHIP_VIEW_HP_TYPE_CAPTIONS[] = {
        {HP_TYPE_GUN_SPECIAL1, 1525}, {HP_TYPE_GUN_SPECIAL2, 1526}, {HP_TYPE_GUN_SPECIAL3, 1527},
        {HP_TYPE_GUN_SPECIAL4, 1528}, {HP_TYPE_GUN_SPECIAL5, 1529}, {HP_TYPE_GUN_SPECIAL6, 1530},
        {HP_TYPE_GUN_SPECIAL7, 1531}, {HP_TYPE_GUN_SPECIAL8, 1532}, {HP_TYPE_GUN_SPECIAL9, 1533},
        {HP_TYPE_GUN_SPECIAL10, 1534}, {HP_TYPE_TURRET, 1524}, {HP_TYPE_TURRET_SPECIAL1, 1731},
        {HP_TYPE_TURRET_SPECIAL2, 1732}, {HP_TYPE_TURRET_SPECIAL3, 1733}, {HP_TYPE_TURRET_SPECIAL4, 1734},
        {HP_TYPE_TURRET_SPECIAL5, 1735}, {HP_TYPE_TURRET_SPECIAL6, 1736}, {HP_TYPE_TURRET_SPECIAL7, 1737},
        {HP_TYPE_TURRET_SPECIAL8, 1738}, {HP_TYPE_TURRET_SPECIAL9, 1739}, {HP_TYPE_TURRET_SPECIAL10, 1740},
        {HP_TYPE_TORPEDO, 1521}, {HP_TYPE_TORPEDO_SPECIAL1, 1741}, {HP_TYPE_TORPEDO_SPECIAL2, 1742},
        {HP_TYPE_MINE_DROPPER, 1522}, {HP_TYPE_COUNTERMEASURE_DROPPER, 1523}, {HP_TYPE_FIGHTER_SHIELD_SPECIAL1, 1700},
        {HP_TYPE_FIGHTER_SHIELD_SPECIAL2, 1701}, {HP_TYPE_FIGHTER_SHIELD_SPECIAL3, 1702}, {HP_TYPE_FIGHTER_SHIELD_SPECIAL4, 1704},
        {HP_TYPE_FIGHTER_SHIELD_SPECIAL5, 1705}, {HP_TYPE_FIGHTER_SHIELD_SPECIAL6, 1706}, {HP_TYPE_FIGHTER_SHIELD_SPECIAL7, 1707},
        {HP_TYPE_FIGHTER_SHIELD_SPECIAL8, 1708}, {HP_TYPE_FIGHTER_SHIELD_SPECIAL9, 1709}, {HP_TYPE_FIGHTER_SHIELD_SPECIAL10, 1710},
        {HP_TYPE_FIGHTER_SHIELD_GENERATOR, 1517}, {HP_TYPE_ELITE_SHIELD_SPECIAL1, 1711}, {HP_TYPE_ELITE_SHIELD_SPECIAL2, 1712},
        {HP_TYPE_ELITE_SHIELD_SPECIAL3, 1713}, {HP_TYPE_ELITE_SHIELD_SPECIAL4, 1714}, {HP_TYPE_ELITE_SHIELD_SPECIAL5, 1715},
        {HP_TYPE_ELITE_SHIELD_SPECIAL6, 1716}, {HP_TYPE_ELITE_SHIELD_SPECIAL7, 1717}, {HP_TYPE_ELITE_SHIELD_SPECIAL8, 1718},
        {HP_TYPE_ELITE_SHIELD_SPECIAL9, 1719}, {HP_TYPE_ELITE_SHIELD_SPECIAL10, 1720}, {HP_TYPE_ELITE_SHIELD_GENERATOR, 1518},
        {HP_TYPE_FREIGHTER_SHIELD_SPECIAL1, 1721}, {HP_TYPE_FREIGHTER_SHIELD_SPECIAL2, 1722}, {HP_TYPE_FREIGHTER_SHIELD_SPECIAL3, 1723},
        {HP_TYPE_FREIGHTER_SHIELD_SPECIAL4, 1724}, {HP_TYPE_FREIGHTER_SHIELD_SPECIAL5, 1725}, {HP_TYPE_FREIGHTER_SHIELD_SPECIAL6, 1726},
        {HP_TYPE_FREIGHTER_SHIELD_SPECIAL7, 1727}, {HP_TYPE_FREIGHTER_SHIELD_SPECIAL8, 1728}, {HP_TYPE_FREIGHTER_SHIELD_SPECIAL9, 1729},
        {HP_TYPE_FREIGHTER_SHIELD_SPECIAL10, 1730}, {HP_TYPE_FREIGHTER_SHIELD_GENERATOR, 1519}, {HP_TYPE_THRUSTER, 1520}};

    int const HP_CAPTION_COUNT = (int)(sizeof(SHIP_VIEW_HP_TYPE_CAPTIONS) / sizeof(HPTypeCaption));

    ShipViewHPGroup HPTypeGroup(int hpType)
    {
        if (hpType < HP_TYPE_GUN || hpType > HP_TYPE_FREIGHTER_SHIELD_SPECIAL10)
            return SHIP_VIEW_HP_OTHER;
        if (hpType == HP_TYPE_CARGO_POD)
            return SHIP_VIEW_HP_OTHER;
        if ((hpType >= HP_TYPE_SHIELD_GENERATOR && hpType <= HP_TYPE_THRUSTER) ||
            hpType >= HP_TYPE_FIGHTER_SHIELD_SPECIAL1)
            return SHIP_VIEW_HP_EQUIPMENT;
        return SHIP_VIEW_HP_WEAPONS;
    }

    IRenderPipeline* ShipViewPipeline()
    {
        return DALib::g_Pipeline;
    }

    void SetIdentity9(Matrix* m)
    {
        MatrixSetIdentity(*m);
    }

    void BuildYprOrientation(Matrix* m, Vector const* ypr)
    {
        HUDMatrixRotationY(m, ypr->x * DEGREES_TO_RADIANS_FLOAT);
        HUDMatrixRotateRows12(m, ypr->y * DEGREES_TO_RADIANS_FLOAT);
        HUDMatrixRotateRows01(m, ypr->z * DEGREES_TO_RADIANS_FLOAT);
    }

    void DeleteMountHolder(CClientMeshHolder* holder)
    {
        if (holder->EngineInstance != -1)
            holder->ReleaseWithAnim();
        delete holder;
    }

    // The axis of a hull that is much longer on one axis; false for others.
    bool FindDominantAxis(float const (&box)[6], Vector& outAxis)
    {
        outAxis = {0.0f, 0.0f, 0.0f};
        float const dx = box[0] - box[1];
        float const dy = box[2] - box[3];
        float const dz = box[4] - box[5];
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

    template <class CArchetype>
    bool TakesHPType(CArchetype const* equipment, int hpType)
    {
        int const typeCount = equipment->GetNumberOfHPTypes();
        for (int typeIndex = 0; typeIndex < typeCount; ++typeIndex)
        {
            if (hpType == (int)equipment->GetHPTypeByIndex(typeIndex))
                return true;
        }
        return false;
    }

    bool IsListedBefore(ShipViewHPEntry const& left, ShipViewHPEntry const& right)
    {
        if (left.SortKey != right.SortKey)
            return left.SortKey < right.SortKey;
        return _stricmp(left.Name.c_str(), right.Name.c_str()) < 0;
    }
} // namespace

// Retail: 0x005835f0
int ShipViewEquipmentHPClass(unsigned archID, Archetype::CEquipmentArchetype const** outWeapon,
                             Archetype::CEquipmentArchetype const** outShield)
{
    *outWeapon = nullptr;
    *outShield = nullptr;
    Archetype::CEquipmentArchetype* const equip = Archetype::GetEquipment(archID);
    if (equip == nullptr)
        return 0;
    int const hpType = (int)equip->GetHPType();
    if (hpType == HP_TYPE_NONE)
        return 1;
    if (hpType == HP_TYPE_GUN || hpType == HP_TYPE_TURRET || hpType == HP_TYPE_TORPEDO)
    {
        *outWeapon = equip;
        return HP_TYPE_GUN;
    }
    if (hpType == HP_TYPE_SHIELD_GENERATOR || hpType == HP_TYPE_FIGHTER_SHIELD_GENERATOR ||
        hpType == HP_TYPE_ELITE_SHIELD_GENERATOR || hpType == HP_TYPE_FREIGHTER_SHIELD_GENERATOR)
    {
        if (equip->GetClassType() == Archetype::A_CLASS_SHIELD_GENERATOR)
            *outShield = equip;
    }
    return hpType;
}

// Retail: 0x00583690
int ShipViewEquipDescHPClass(EquipDesc const* desc, Archetype::CEquipmentArchetype const** outWeapon,
                             Archetype::CEquipmentArchetype const** outShield)
{
    return ShipViewEquipmentHPClass(desc->ArchID, outWeapon, outShield);
}

// Retail: 0x00585b10
int ShipViewHPTypeClass(int hpType)
{
    switch (hpType)
    {
    case HP_TYPE_TORPEDO:
    case HP_TYPE_TORPEDO_SPECIAL1:
        return 1;
    case HP_TYPE_TORPEDO_SPECIAL2:
        return 2;
    case HP_TYPE_MINE_DROPPER:
        return 3;
    case HP_TYPE_TURRET:
    case HP_TYPE_TURRET_SPECIAL1:
    case HP_TYPE_TURRET_SPECIAL2:
    case HP_TYPE_TURRET_SPECIAL3:
    case HP_TYPE_TURRET_SPECIAL4:
    case HP_TYPE_TURRET_SPECIAL5:
    case HP_TYPE_TURRET_SPECIAL6:
    case HP_TYPE_TURRET_SPECIAL7:
    case HP_TYPE_TURRET_SPECIAL8:
    case HP_TYPE_TURRET_SPECIAL9:
    case HP_TYPE_TURRET_SPECIAL10:
        return 4;
    case HP_TYPE_COUNTERMEASURE_DROPPER:
        return 5;
    case HP_TYPE_SHIELD_GENERATOR:
    case HP_TYPE_FIGHTER_SHIELD_GENERATOR:
    case HP_TYPE_FIGHTER_SHIELD_SPECIAL1:
    case HP_TYPE_FIGHTER_SHIELD_SPECIAL2:
    case HP_TYPE_FIGHTER_SHIELD_SPECIAL3:
    case HP_TYPE_FIGHTER_SHIELD_SPECIAL4:
    case HP_TYPE_FIGHTER_SHIELD_SPECIAL5:
    case HP_TYPE_FIGHTER_SHIELD_SPECIAL6:
    case HP_TYPE_FIGHTER_SHIELD_SPECIAL7:
    case HP_TYPE_FIGHTER_SHIELD_SPECIAL8:
    case HP_TYPE_FIGHTER_SHIELD_SPECIAL9:
    case HP_TYPE_FIGHTER_SHIELD_SPECIAL10:
        return 6;
    case HP_TYPE_ELITE_SHIELD_GENERATOR:
    case HP_TYPE_ELITE_SHIELD_SPECIAL1:
    case HP_TYPE_ELITE_SHIELD_SPECIAL2:
    case HP_TYPE_ELITE_SHIELD_SPECIAL3:
    case HP_TYPE_ELITE_SHIELD_SPECIAL4:
    case HP_TYPE_ELITE_SHIELD_SPECIAL5:
    case HP_TYPE_ELITE_SHIELD_SPECIAL6:
    case HP_TYPE_ELITE_SHIELD_SPECIAL7:
    case HP_TYPE_ELITE_SHIELD_SPECIAL8:
    case HP_TYPE_ELITE_SHIELD_SPECIAL9:
    case HP_TYPE_ELITE_SHIELD_SPECIAL10:
        return 7;
    case HP_TYPE_FREIGHTER_SHIELD_GENERATOR:
    case HP_TYPE_FREIGHTER_SHIELD_SPECIAL1:
    case HP_TYPE_FREIGHTER_SHIELD_SPECIAL2:
    case HP_TYPE_FREIGHTER_SHIELD_SPECIAL3:
    case HP_TYPE_FREIGHTER_SHIELD_SPECIAL4:
    case HP_TYPE_FREIGHTER_SHIELD_SPECIAL5:
    case HP_TYPE_FREIGHTER_SHIELD_SPECIAL6:
    case HP_TYPE_FREIGHTER_SHIELD_SPECIAL7:
    case HP_TYPE_FREIGHTER_SHIELD_SPECIAL8:
    case HP_TYPE_FREIGHTER_SHIELD_SPECIAL9:
    case HP_TYPE_FREIGHTER_SHIELD_SPECIAL10:
        return 8;
    case HP_TYPE_THRUSTER:
        return 9;
    default:
        return 0;
    }
}

// Retail: 0x00584710
int ShipViewHPTypeTableCount()
{
    return HP_CAPTION_COUNT;
}

// Retail: 0x00584720
int ShipViewHPTypeTableType(int index)
{
    if (index < 0 || index >= HP_CAPTION_COUNT)
        return 0;
    return SHIP_VIEW_HP_TYPE_CAPTIONS[index].HPType;
}

// Retail: 0x005836a0
CShipViewControl::CShipViewControl()
{
    m_ShipID.Clear();
    m_ShipHolder.Construct();
    m_Ambient[3] = 0;
    m_Ambient[2] = 0;
    m_Ambient[1] = 0;
    m_Ambient[0] = 0;
    m_Visuals = nullptr;
    m_FramingRadius = 0.0f;
    m_FramedReach = 0.0f;
    m_ZoomOffset = 0.0f;
    Reset();

    m_ViewOffset = {0.0f, 0.0f, 0.0f};
    m_ViewSize = {0.0f, 0.0f, 0.0f};
    m_AttachPos = {0.0f, 0.0f, 0.0f};
    SetIdentity9(&m_ObjectOrientation);

    m_RotSpeed = {0.0f, 0.0f, 0.0f};
    m_RotAccum.x = 0.0f;
    m_RotAccum.y = 0.0f;
    m_Ambient[0] = 0;
    m_Ambient[1] = 0;
    m_Ambient[2] = 0;
    m_Ambient[3] = 0xff;
    m_FovY = PREVIEW_FOV_Y_DEGREES;
    m_RotAccum.z = 0.0f;

    float const directions[3][3] = {
        {1.0f, 1.0f, -1.0f}, {-0.965f, 0.259f, 0.965f}, {-1.0f, -1.0f, 1.0f}};
    unsigned char const colors[3][4] = {
        {0xff, 0xff, 0xff, 0xff}, {0x32, 0x46, 0x64, 0xff}, {0x32, 0x46, 0x64, 0xff}};
    m_LightCount = 3;
    for (int index = 0; index < m_LightCount; ++index)
    {
        CEngineLight* const light = new CEngineLight(LIGHT_NONE);
        m_Lights[index] = light;
        light->SetType(LIGHT_DIRECTIONAL, false);

        float const x = directions[index][0];
        float const y = directions[index][1];
        float const z = directions[index][2];
        float const inverse = 1.0f / sqrtf(y * y + z * z + x * x);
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
        DeleteMountHolder(holder);
    m_MountHolders.clear();

    for (int index = 0; index < m_LightCount; ++index)
    {
        if (m_Lights[index] != nullptr)
            delete m_Lights[index];
    }

    if (m_Visuals != nullptr)
    {
        delete m_Visuals;
        m_Visuals = nullptr;
    }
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
    if (ini == nullptr || !ini->ReadValue())
        return true;

    do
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
            SetIdentity9(&m_AttachXform.rotation);
            m_AttachXform.translation.z = 0.0f;
            m_AttachXform.translation.y = 0.0f;
            m_AttachXform.translation.x = 0.0f;
            if (newParent != nullptr)
            {
                CWinControl* const parentControl = newParent->AsWinControl();
                if (parentControl != nullptr)
                {
                    parentControl->GetHardpointTransform(ini->GetValueString(),
                                                         &m_AttachXform);
                    m_AttachPos = m_AttachXform.translation;
                }
            }
        }
        if (ini->IsValue("show_rect"))
            ini->GetValueFloat(0);
        if (ini->IsValue("show_wireframe"))
            ini->GetValueFloat(0);
        // The colours, like show_rect and show_wireframe, are not used.
        if (ini->IsValue("rect_color"))
        {
            ini->GetValueFloat(2);
            ini->GetValueFloat(1);
            ini->GetValueFloat(0);
            ini->GetValueFloat(3);
        }
        if (!ini->IsValue("wire_color"))
            continue;

        ini->GetValueFloat(2);
        ini->GetValueFloat(1);
        ini->GetValueFloat(0);
        ini->GetValueFloat(3);
    } while (ini->ReadValue());
    return true;
}

// Retail: 0x005842a0
void CShipViewControl::Init(Vector const* newRotSpeed, Vector const* newOffset, Vector const* newYpr,
                           Vector const* newViewSize, char const* hardpoint, bool /*showRect*/,
                           bool /*showWire*/, ColorRGBA8 const& /*newRectColor*/,
                           ColorRGBA8 const& /*newWireColor*/)
{
    m_RotSpeed = *newRotSpeed;
    m_ViewOffset = *newOffset;
    m_ObjectYpr = *newYpr;
    BuildYprOrientation(&m_ObjectOrientation, &m_ObjectYpr);
    m_ViewSize = *newViewSize;
    if (hardpoint != nullptr)
    {
        SetIdentity9(&m_AttachXform.rotation);
        m_AttachXform.translation.z = 0.0f;
        m_AttachXform.translation.y = 0.0f;
        m_AttachXform.translation.x = 0.0f;
        if (m_Parent != nullptr)
        {
            CWinControl* const parentControl = m_Parent->AsWinControl();
            if (parentControl != nullptr)
            {
                parentControl->GetHardpointTransform(hardpoint, &m_AttachXform);
                m_AttachPos = m_AttachXform.translation;
            }
        }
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
    m_Camera.SetViewportEx(m_ScreenRect, 1);
    int savedViewport[4];
    Win3DGetViewport(WIN3D_QUERY_VIEWPORT, savedViewport);
    ICamera* const viewCamera = AsCamera(&m_Camera);
    Win3DSetViewport(viewCamera, __FILE__, __LINE__);

    IRenderPipeline* const pipe = ShipViewPipeline();
    int const* const view = viewCamera->GetViewport();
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
    Win3DDisable(WIN3D_DEPTH_TEST);
    pipe->SetRenderState(D3DRS_ZENABLE, 0);
    pipe->SetRenderState(D3DRS_ZFUNC, D3DCMP_ALWAYS);
    pipe->SetRenderState(D3DRS_ZWRITEENABLE, 0);
    Win3DDisable(WIN3D_DEPTH_TEST);

    Win3DApplyCamera(AsCamera(Win3DGetCamera()));
    Win3DSetViewportRect(savedViewport[0], savedViewport[1], savedViewport[2],
                         savedViewport[3], __FILE__, __LINE__);
    unsigned char const white[3] = {0xff, 0xff, 0xff};
    CEngineLight::ClearRegisteredList();
    EngineLightSetAmbientRGBBytes(white);
}

void CShipViewControl::SetPosition(Vector const* newPosition)
{
    // The attachment of CWinControl is not used.
    CWin3D::SetPosition(newPosition);
}

// Retail: 0x005846b0
bool CShipViewControl::IsPositionInViewport(Vector const* position)
{
    // Changes m_ScreenRect.
    ComputeScreenRect(position, false);
    CSpaceCamera const* const winCamera = Win3DGetCamera();
    int const width = winCamera->Viewport[2] - winCamera->Viewport[0] + 1;
    int const height = winCamera->Viewport[3] - winCamera->Viewport[1] + 1;
    return m_ScreenRect[0] > 0 && m_ScreenRect[2] < width && m_ScreenRect[1] > 0 &&
           m_ScreenRect[3] < height;
}

// Retail: 0x00584740
void CShipViewControl::Update()
{
    if (m_ShipHolder.HasInstance())
        TurnShip();
    ComputeScreenRect(&Placement.translation, true);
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
    Vector const tip = TransformPoint(turned, along);
    Transform moved;
    moved.rotation = turned.rotation;
    moved.translation.x = (tip.x - centre.x) * 0.5f;
    moved.translation.y = (tip.y - centre.y) * 0.5f;
    moved.translation.z = (tip.z - centre.z) * 0.5f;
    DALib::g_Engine->SetInstanceMatrix(m_ShipHolder.EngineInstance, &moved);
    DALib::g_Engine->UpdateInstance(m_ShipHolder.EngineInstance, 0, 0.0f);
}

// Retail: 0x00584bd0
bool CShipViewControl::HitTest(Vector const* ray)
{
    Vector const world = *ray * MOUSE_RAY_PROJECT_DISTANCE;
    float x;
    float y;
    float z;
    AsCamera(Win3DGetCamera())->Project(&x, &y, &z, &world);
    return m_ScreenRect[0] < x && m_ScreenRect[2] > x && m_ScreenRect[1] < y && m_ScreenRect[3] > y;
}

// Retail: 0x00584c80
void CShipViewControl::DragRotate(bool start)
{
    Vector ray;
    Win3DGetMouseRay(&ray);
    Vector const world = ray * MOUSE_RAY_PROJECT_DISTANCE;
    float x;
    float y;
    float z;
    AsCamera(Win3DGetCamera())->Project(&x, &y, &z, &world);

    float const left = (float)m_ScreenRect[0];
    float const top = (float)m_ScreenRect[1];
    if (x <= left || x >= m_ScreenRect[2] || y <= top || y >= m_ScreenRect[3])
        return;

    float const halfWidth = (float)(m_ScreenRect[2] - m_ScreenRect[0]) * 0.5f;
    float const halfHeight = (float)(m_ScreenRect[3] - m_ScreenRect[1]) * 0.5f;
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
    float const pitchDelta = angles.y - m_DragLast.y;
    float const rollDelta = -m_DragLast.z;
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
void CShipViewControl::SetDragYpr(Vector const* ypr)
{
    m_DragYpr = *ypr;
}

// Retail: 0x005850f0
void CShipViewControl::LoadEquipment(EquipDescList const* list)
{
    if (m_Visuals != nullptr)
    {
        m_Visuals->Clear();
        delete m_Visuals;
        m_Visuals = nullptr;
    }
    if (list == nullptr)
        return;

    m_Equipment.Clear();
    m_Equipment = *list;

    m_Visuals = new EquipVisualSet();
    m_Visuals->Populate(m_Instance);

    // Only items on a hardpoint of the ship are shown.
    CHardpointSummary* const summary = m_Visuals->GetSummary();
    std::list<EquipDesc>::iterator it = m_Equipment.begin();
    while (it != m_Equipment.end())
    {
        EquipDesc const& desc = *it;
        if (desc.IsInternal() || summary->FindName(desc.Hardpoint.Value) == -1)
        {
            it = m_Equipment.Erase(it);
            continue;
        }
        ++it;
    }
    m_Visuals->AttachAll(&m_Equipment);

    for (CClientMeshHolder* const holder : m_MountHolders)
        DeleteMountHolder(holder);
    m_MountHolders.clear();
    int const count = m_Visuals->GetCount();
    if (m_MountHolders.capacity() < (size_t)(count < 0 ? 0 : count))
        m_MountHolders.reserve((size_t)(count < 0 ? 0 : count));
    for (int remaining = count; remaining > 0; --remaining)
    {
        CClientMeshHolder* const holder = new CClientMeshHolder();
        holder->Construct();
        holder->LoadFromPath("Interface\\NeuroNet\\Inventory\\mountpoint.3db", 0,
                             true);
        m_MountHolders.push_back(holder);
    }
}

// Retail: 0x00585380
void CShipViewControl::SetInstance(long newInstance, bool fixedDistance)
{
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
    Vector const world = TransformPoint(*DALib::g_Engine->GetInstanceTransform(handle), centre);
    Vector local = InverseTransformPoint(xform, world);

    Vector const extent = {radius, radius, radius};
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
    PlaceCamera(1);
    m_ScreenRect[3] = 0;
    m_ScreenRect[2] = 0;
    m_ScreenRect[1] = 0;
    m_ScreenRect[0] = 0;
}

// Retail: 0x00585630
void CShipViewControl::PlaceCamera(int placeMode)
{
    if (m_Instance == -1)
        return;

    if (m_FramingRadius < 1.0f)
        m_FramedReach = m_FramingRadius * 2.0f;
    else
        m_FramedReach = std::max<float>(
            m_FramingRadius / tanf(m_FovY * DEGREES_TO_RADIANS_FLOAT), MIN_FRAMED_REACH);

    Transform eye;
    Vector focus;
    if (placeMode == 1)
    {
        // Turned by -90 degrees about x.
        eye = *DALib::g_Engine->GetInstanceTransform(m_Instance);
        for (int row = 0; row < 3; ++row)
        {
            float const y = eye.rotation.e[row][1];
            eye.rotation.e[row][1] = -eye.rotation.e[row][2];
            eye.rotation.e[row][2] = y;
        }
        Vector centerVec = m_Center;
        focus = TransformPoint(*DALib::g_Engine->GetInstanceTransform(m_Instance), centerVec);
    }
    else if (placeMode == 0)
    {
        eye = *DALib::g_Engine->GetInstanceTransform(m_Instance);
        Vector centerVec = m_Center;
        focus = TransformPoint(eye, centerVec);
    }
    else
    {
        return;
    }

    Vector const back = {eye.rotation.e[0][2], eye.rotation.e[1][2], eye.rotation.e[2][2]};
    eye.translation = focus + back * m_FramedReach;
    m_Camera.MarkViewDirty();
    m_Camera.WorldXform.rotation = eye.rotation;
    m_Camera.WorldXform.translation = eye.translation;
}

bool CShipViewControl::MouseWheelEvent(int value)
{
    if (s_PreviewZoomSpeed == 0.0f || m_Instance == -1 || value == 0)
        return CWinControl::MouseWheelEvent(value);

    // One step per event, whatever its value.
    bool const nearer = (value > 0) != s_PreviewZoomInverse;
    float distance = m_FramedReach + m_ZoomOffset +
                     (nearer ? -s_PreviewZoomSpeed : s_PreviewZoomSpeed);
    if (distance > s_PreviewZoomMaxDistance)
        distance = s_PreviewZoomMaxDistance;
    if (distance < s_PreviewZoomMinDistance)
        distance = s_PreviewZoomMinDistance;

    // Along the view axis, which points from the ship to the camera.
    float const move = distance - m_FramedReach - m_ZoomOffset;
    m_ZoomOffset = distance - m_FramedReach;
    Matrix const& rotation = m_Camera.WorldXform.rotation;
    m_Camera.MarkViewDirty();
    m_Camera.WorldXform.translation.x += rotation.e[0][2] * move;
    m_Camera.WorldXform.translation.y += rotation.e[1][2] * move;
    m_Camera.WorldXform.translation.z += rotation.e[2][2] * move;
    return true;
}

// Retail: 0x00585890
bool CShipViewControl::LoadMesh(char const* path, char const* materialPath, bool fixedDistance,
                               bool dpConnect)
{
    if (path == nullptr || path[0] == '\0')
        return m_Instance != -1;

    m_ShipHolder.ReleaseWithAnim();
    m_ShipHolder.LoadFromPath(path, materialPath, false);
    if (dpConnect)
        GFShipApplyCollisionDamage(m_ShipHolder.EngineInstance);
    SetInstance(m_ShipHolder.EngineInstance, fixedDistance);

    // Moves the centre of the ship to the origin.
    float radius;
    Vector extentCentre;
    DALib::g_Engine->GetInstanceExtent(m_Instance, INSTANCE_EXTENT_SUBTREE, &radius, &extentCentre);
    Transform framed = *DALib::g_Engine->GetInstanceTransform(m_Instance);
    Vector delta;
    delta.x = extentCentre.x - framed.translation.x;
    delta.y = extentCentre.y - framed.translation.y;
    delta.z = extentCentre.z - framed.translation.z;
    Vector const local = InverseRotateVector(framed.rotation, delta);
    Transform placed;
    SetIdentity9(&placed.rotation);
    placed.translation = local;
    DALib::g_Engine->SetInstanceMatrix(m_ShipHolder.EngineInstance, &placed);
    DALib::g_Engine->UpdateInstance(m_ShipHolder.EngineInstance, 0, 0.0f);
    return m_Instance != -1;
}

// Retail: 0x00585a90
bool CShipViewControl::LoadShip(IDString const* newShipID, bool fixedDistance, bool dpConnect)
{
    LoadEquipment(nullptr);
    m_ShipID.ID = newShipID->ID;
    Archetype::CShipArchetype* const ship = Archetype::GetShip(m_ShipID.ID);

    // Keeps the material libraries loaded until the mesh has them.
    Archetype::CliMaterialEntry* entries[4];
    int const entryCount = Archetype::ResolveMaterialEntryList(
        Archetype::CliObjMaterialPaths(ship->Companion), entries, _countof(entries));
    LoadMesh(ship->DAArchetype.Value, 0, fixedDistance, dpConnect);
    for (int index = 0; index < entryCount; ++index)
        Archetype::ReleaseMaterialEntrySlot(&entries[index]);
    return true;
}

// Retail: 0x00585bd0
void CShipViewControl::SelectInstance(long newSelection, bool /*flag*/, int /*param3*/)
{
    if (newSelection == -1)
        return;
    m_SelInstance = newSelection;
    float radius;
    Vector centre;
    DALib::g_Engine->GetInstanceExtent(newSelection, INSTANCE_EXTENT_SUBTREE, &radius, &centre);
    const ArchetypeIndex arch = DALib::g_Engine->GetInstanceArchetype(newSelection);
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
}

// Retail: 0x00585cd0
void CShipViewControl::SelectHPClass(int /*hpClass*/, Archetype::CEquipmentArchetype const* /*weapon*/,
                                    Archetype::CEquipmentArchetype const* /*shield*/, bool /*flag*/)
{
    m_SelInstance = -1;
}

// The lookup logs an error for an unknown item.
// Retail: 0x00585d20
void CShipViewControl::SelectEquipDesc(EquipDesc const* desc, bool /*flag*/)
{
    Archetype::CEquipmentArchetype const* weapon = nullptr;
    Archetype::CEquipmentArchetype const* shield = nullptr;
    ShipViewEquipmentHPClass(desc->ArchID, &weapon, &shield);
    m_SelInstance = -1;
}

// The lookup logs an error for an unknown item.
// Retail: 0x00585d90
void CShipViewControl::SelectGood(unsigned goodID, bool /*flag*/)
{
    if (goodID != 0)
    {
        CGoodInfo const* const good = GoodList::FindByID(goodID);
        if (good != nullptr)
        {
            Archetype::CEquipmentArchetype const* weapon = nullptr;
            Archetype::CEquipmentArchetype const* shield = nullptr;
            ShipViewEquipmentHPClass(good->ArchID, &weapon, &shield);
        }
    }
    m_SelInstance = -1;
}

// Retail: 0x00585e20
char const* CShipViewControl::GetHardpointOfInstance(long itemInstance) const
{
    if (itemInstance == -1 || m_Visuals == nullptr)
        return nullptr;
    for (int index = 0; index < m_Visuals->GetCount(); ++index)
    {
        if (m_Visuals->GetInstance(index) == itemInstance && m_Visuals->GetSummary() != nullptr)
            return m_Visuals->GetSummary()->GetName(index);
    }
    return nullptr;
}

// Retail: 0x00585e80
long CShipViewControl::GetInstanceOnHardpoint(char const* name) const
{
    if (m_Visuals == nullptr)
        return -1;
    CHardpointSummary const* const summary = m_Visuals->GetSummary();
    if (summary == nullptr)
        return -1;
    for (int index = 0; index < summary->GetCount(); ++index)
    {
        if (_stricmp(summary->GetName(index), name) == 0)
            return m_Visuals->GetInstance(index);
    }
    return -1;
}

// Retail: 0x00585ef0
char const* CShipViewControl::FindHardpointForEquipDesc(EquipDesc const* desc,
                                                       bool firstMatch) const
{
    if (desc == nullptr)
        return nullptr;
    return FindHardpointForGood(Arch2Good(desc->ArchID), firstMatch);
}

// Among several free hardpoints for a weapon, takes the one that the hardpoint list shows first.
// Retail: 0x00585f20
char const* CShipViewControl::FindHardpointForGood(unsigned goodID, bool firstMatch) const
{
    if (m_Visuals == nullptr || goodID == 0)
        return nullptr;

    Archetype::CEquipmentArchetype const* weapon = nullptr;
    Archetype::CEquipmentArchetype const* shield = nullptr;
    CGoodInfo const* const good = GoodList::FindByID(goodID);
    int const hpClass =
        (good != nullptr) ? ShipViewEquipmentHPClass(good->ArchID, &weapon, &shield) : 0;

    Archetype::CShipArchetype const* const ship = Archetype::GetShipByName(m_ShipID);
    CHardpointSummary const* const summary = m_Visuals->GetSummary();
    std::vector<char const*> names; // free hardpoints for a weapon

    int const entryCount = (int)ship->LegalHps.size();
    for (int entryIndex = 0; entryIndex < entryCount; ++entryIndex)
    {
        Archetype::LegalHPTypes const& entry = ship->LegalHps[entryIndex];
        int const type = (int)entry.Type;

        // A weapon can fit on other hp types than its own.
        bool const weaponMatch =
            hpClass == HP_TYPE_GUN && weapon != nullptr &&
            TakesHPType(static_cast<Archetype::CGunArchetype const*>(weapon), type);

        // The same for a shield generator.
        bool const shieldMatch =
            shield != nullptr &&
            (hpClass == HP_TYPE_SHIELD_GENERATOR || hpClass == HP_TYPE_FIGHTER_SHIELD_GENERATOR ||
             hpClass == HP_TYPE_ELITE_SHIELD_GENERATOR || hpClass == HP_TYPE_FREIGHTER_SHIELD_GENERATOR) &&
            TakesHPType(static_cast<Archetype::CShieldGeneratorArchetype const*>(shield), type);

        if (type != hpClass && !weaponMatch && !shieldMatch)
            continue;

        int const hardpointCount = (int)entry.Hardpoints.size();
        for (int hardpointIndex = 0; hardpointIndex < hardpointCount; ++hardpointIndex)
        {
            char const* const legalName = entry.Hardpoints[hardpointIndex].Value;
            if (summary == nullptr)
                continue;
            for (int summaryIndex = 0; summaryIndex < summary->GetCount(); ++summaryIndex)
            {
                char const* const hpName = summary->GetName(summaryIndex);
                if (hpName == nullptr || _stricmp(hpName, legalName) != 0)
                    continue;
                if (firstMatch)
                    return hpName;
                if (m_Visuals->GetInstance(summaryIndex) != -1)
                    continue;
                if (!weaponMatch)
                    return hpName;
                names.push_back(hpName);
            }
        }

        if (!weaponMatch && !shieldMatch)
            break;
    }

    if (names.empty())
        return nullptr;
    if (names.size() == 1)
        return names[0];
    return FindFirstListed(names);
}

char const* CShipViewControl::FindFirstListed(std::vector<char const*> const& names) const
{
    int best = 0;
    int bestRank = NO_LIST_RANK;
    int const nameCount = (int)names.size();
    int const listCount = (int)m_HPList.size();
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
void CShipViewControl::ComputeScreenRect(Vector const* position, bool setCamera)
{
    float const baseX = m_AttachPos.x + m_ViewOffset.x;
    float const baseY = m_AttachPos.y + m_ViewOffset.y;
    float const baseZ = m_AttachPos.z + m_ViewOffset.z;
    float const pointX = baseX + position->x;
    float const pointY = baseY + position->y;
    float const pointZ = baseZ + position->z;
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

    m_Camera.SetViewportEx(m_ScreenRect, 1);
    m_Camera.ZNear = PREVIEW_Z_NEAR;
    m_Camera.ZFar = PREVIEW_Z_FAR;
}

// Retail: 0x00586510
bool CShipViewControl::HasHPType(int hpType) const
{
    for (int const type : m_HPTypes)
    {
        if (type == hpType)
            return true;
    }
    return false;
}

// Retail: 0x00586560
void CShipViewControl::CollectHPTypes(char const* hpName)
{
    m_HPTypes.clear();
    if (hpName == nullptr || m_ShipID.IsEmpty())
        return;
    Archetype::CShipArchetype const* const ship = Archetype::GetShipByName(m_ShipID);
    int const entryCount = (int)ship->LegalHps.size();
    for (int entryIndex = 0; entryIndex < entryCount; ++entryIndex)
    {
        Archetype::LegalHPTypes const& entry = ship->LegalHps[entryIndex];
        int const hardpointCount = (int)entry.Hardpoints.size();
        for (int hardpointIndex = 0; hardpointIndex < hardpointCount; ++hardpointIndex)
        {
            if (_stricmp(hpName, entry.Hardpoints[hardpointIndex].Value) == 0)
                m_HPTypes.push_back((int)entry.Type);
        }
    }
}

// Retail: 0x00586800
bool CShipViewControl::HasHPTypeGroup(ShipViewHPGroup group) const
{
    for (int const type : m_HPTypes)
    {
        if (HPTypeGroup(type) == group)
            return true;
    }
    return false;
}

// Retail: 0x005868c0
void CShipViewControl::SetViewSize(float const* newViewSize)
{
    m_ViewSize = {newViewSize[0], newViewSize[1], newViewSize[2]};
}

// Retail: 0x005868e0
void CShipViewControl::SetRotSpeed(Vector const* newRotSpeed)
{
    m_RotSpeed = *newRotSpeed;
}

// Retail: 0x00586900
void CShipViewControl::SetObjectYpr(Vector const* newYpr)
{
    m_ObjectYpr = *newYpr;
    BuildYprOrientation(&m_ObjectOrientation, &m_ObjectYpr);
}

// Retail: 0x00586a10
void CShipViewControl::SetAttachPosition(Vector const* newPosition)
{
    m_AttachPos = *newPosition;
}

// The highest type value wins.
int CShipViewControl::FindCaptionRow() const
{
    int bestRow = -1;
    int bestType = 0;
    for (int row = 0; row < HP_CAPTION_COUNT; ++row)
    {
        int const rowType = SHIP_VIEW_HP_TYPE_CAPTIONS[row].HPType;
        for (int const type : m_HPTypes)
        {
            if (rowType == type && rowType > bestType)
            {
                bestType = rowType;
                bestRow = row;
            }
        }
    }
    return bestRow;
}

// Sorted by the order of the hp types, then by name.
// Retail: 0x00586b70
void CShipViewControl::BuildHardpointList()
{
    m_HPList.clear();
    if (m_Visuals == nullptr)
        return;

    CHardpointSummary const* const summary = m_Visuals->GetSummary();
    std::vector<ShipViewHPEntry> collected;
    if (summary != nullptr)
    {
        for (int index = 0; index < summary->GetCount(); ++index)
        {
            summary->GetInfo(index);
            char const* const name = summary->GetName(index);
            CollectHPTypes(name);
            if (m_HPTypes.empty())
                continue;
            int const bestRow = FindCaptionRow();
            if (bestRow < 0)
                continue;
            int const bestType = SHIP_VIEW_HP_TYPE_CAPTIONS[bestRow].HPType;
            ShipViewHPEntry entry;
            entry.IDs = SHIP_VIEW_HP_TYPE_CAPTIONS[bestRow].IDs;
            entry.Name = name;
            entry.SortKey = bestRow;
            entry.Group = HPTypeGroup(bestType);
            entry.ClassValue = ShipViewHPTypeClass(bestType);
            collected.push_back(entry);
        }
    }

    // Descending, because the list is filled from the end.
    std::vector<int> order;
    int const collectedCount = (int)collected.size();
    for (int index = 0; index < collectedCount; ++index)
        order.push_back(index);
    int const last = collectedCount - 1;
    bool sorted = true;
    do
    {
        if (last <= 0)
            break;
        sorted = true;
        for (int index = 0; index < last; ++index)
        {
            ShipViewHPEntry const& left = collected[(size_t)order[index]];
            ShipViewHPEntry const& right = collected[(size_t)order[index + 1]];
            if (!IsListedBefore(left, right))
                continue;

            int const swapped = order[index];
            order[index] = order[index + 1];
            order[index + 1] = swapped;
            sorted = false;
        }
    } while (!sorted);

    for (int index = last; index >= 0; --index)
    {
        ShipViewHPEntry const& source = collected[(size_t)order[index]];
        ShipViewHPEntry copy;
        copy.IDs = source.IDs;
        copy.Name = source.Name;
        copy.SortKey = 0;
        copy.Group = source.Group;
        copy.ClassValue = source.ClassValue;
        m_HPList.push_back(copy);
    }
}

// Retail: 0x00587050
int CShipViewControl::GetHardpointListCount() const
{
    return (int)m_HPList.size();
}

// Retail: 0x00587070
ShipViewHPEntry const* CShipViewControl::GetHardpointListEntry(int index) const
{
    if (index < 0 || (size_t)index >= m_HPList.size())
        return nullptr;
    return &m_HPList[(size_t)index];
}

// Retail: 0x005a1020
CShipViewControl* CWinControl::CreateShipViewControl(char const* name, Vector const* rotSpeed,
                                                   Vector const* newOffset, Vector const* ypr,
                                                   Vector const* newViewSize, char const* hardpoint,
                                                   bool showRect, bool showWire,
                                                   ColorRGBA8 const& rectColor,
                                                   ColorRGBA8 const& wireColor)
{
    CWin3D* const created = WinFactoryCreate(name, "ShipViewControl", this, nullptr);
    if (created != nullptr)
    {
        static_cast<CShipViewControl*>(created)->Init(rotSpeed, newOffset, ypr, newViewSize,
                                                     hardpoint, showRect, showWire, rectColor,
                                                     wireColor);
    }
    return static_cast<CShipViewControl*>(created);
}
