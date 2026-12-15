// RoomControl: the runtime of a base room. Loads the room's props, characters, flashlights and
// ship pads, steps the camera moves and buttons every frame, and draws the room. Declared in
// RoomControl.h.
//
// Retail: freelancer.exe, Client\gf\RoomControl.cpp.

#include "RoomControl.h"
#include "Decomp/BitCast.h"

#include "Alchemy/Alchemy.h"
#include "AnimScriptSet.h"
#include "Core/Player.h"
#include "NeuroNet/Economy/BaseMarket.h"
#include "Common/Graphics/FadeToBlack.h"
#include "Space/Effects/FlashLight.h"
#include "GF.h"
#include "Common/Mouse.h"
#include "Space/Letterbox.h"
#include "ObjectProp.h"
#include "Core/GameOptions.h"
#include "Space/PlayerSpawn.h"
#include "Network/ServerConnect.h"
#include "GameFlow/Thorn/ScriptLight.h"
#include "GameFlow/Thorn/ThornScene.h"
#include "CharacterObject.h"
#include "ObjectShip.h"
#include "GameFlow/Thorn/Script.h"
#include "LocationController.h"
#include "MirrorPropertyBucket.h"
#include "NeuroNet/NNMainButton.h"
#include "RoomCamera.h"
#include "RoomControlHotspot.h"
#include "Common/CliArch.h"
#include "Common/Graphics/MaterialLib.h"
#include "Common/Graphics/EngineLight.h"
#include "Core/PerfOptions.h"
#include "Common/Graphics/OpenGL.h"

#include "DALib/DALib.h"
#include "Common/Archetype.h"
#include "Common/Csys.h"
#include "X86Math/X86Math.h"
#include "Common/GoodList.h"
#include "Common/FLIDMaker.h"
#include "Common/IObjInspectImpl.h"
#include "Common/ScriptBehavior.h"
#include "Common/CmnMisc.h"
#include "Common/NewCharDB.h"
#include "Common/RTCSlider.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "DACOM/DACOM.h"
#include "EngBase/EngBase.h"
#include "Render/IFLAppearance.h"
#include "Render/IRenderPipeline.h"
#include "RendComp/RendComp.h"
#include "Shading/Shading.h"

#include <list>
#include <math.h>
#include <new>
#include <set>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

// Helpers local to this file.
namespace
{
    // The source path RoomControl.cpp hands FDUMP and Win3DSetViewport.
    char const ROOM_CONTROL_CPP[] = "E:\\FL\\Scratch\\Source\\Client\\gf\\RoomControl.cpp";

    // The RoomData camera installed on the room camera: its frame as one transform, then its
    // half fov, near and far planes as they are.
    void InstallRoomDataCamera(CRoomCamera* camera, RoomCameraInfo const& info)
    {
        Transform transform;
        transform.rotation = info.Frame.Orient;
        transform.translation = info.Frame.Pos;
        RoomCameraSetTransform(camera, &transform);
        RoomCameraSetHalfFovX(camera, info.Fov);
        RoomCameraSetZNear(camera, info.NearPlane);
        RoomCameraSetZFar(camera, info.FarPlane);
    }

} // namespace

// Variables local to this file.
namespace
{
    // Every CRoomObject, in construction order.
    std::list<CRoomObject*> s_RoomObjects;
} // namespace

// Retail: 0x005593c0
std::list<CRoomObject*>& GetRoomObjectList()
{
    return s_RoomObjects;
}

// Retail: 0x005593d0
CRoomObject::CRoomObject(CRoomRuntime* inOwner)
    : NoUpdate(0),
      Owner(inOwner),
      AmbientSource(nullptr),
      LitAmbient(1),
      LitDynamic(1),
      Fog(1),
      EnvMap(0),
      RunningLights(0),
      LightGroup(0),
      Layer(0),
      RenderMode(ROOM_RENDER_MESH),
      FloorHeight(0.0f),
      MaterialEntries()
{
    // Appended to the room-object list.
    s_RoomObjects.push_back(this);
}

// Retail: 0x005594b0
CRoomObject::~CRoomObject()
{
    // The size is re-read each pass.
    for (size_t index = 0; index < MaterialEntries.size(); ++index)
        Archetype::ReleaseMaterialEntrySlot(&MaterialEntries[index]);
    MaterialEntries.clear();

    std::list<CRoomObject*>::iterator it = s_RoomObjects.begin();
    for (; it != s_RoomObjects.end(); ++it)
    {
        if (*it == this)
        {
            s_RoomObjects.erase(it);
            break;
        }
    }
}

// Retail: 0x0044fd00
bool CRoomObject::Slot1()
{
    return false;
}

// Retail: 0x00444050
bool CRoomObject::UsesRoomAmbient()
{
    return LitAmbient != 0;
}

// Retail: 0x00443850
void CRoomObject::SetFloorHeight(float value)
{
    FloorHeight = value;
}

// Retail: 0x00443860
float CRoomObject::GetFloorHeight()
{
    return FloorHeight;
}

// Retail: 0x00450870
InstanceIndex CRoomObject::GetEngineInstance()
{
    return ROOM_OBJECT_NO_INSTANCE;
}

// Retail: 0x0053e4a0
void CRoomObject::DrawOpaque(ICamera* /*Camera*/)
{
}

// Retail: 0x0053e4a0
void CRoomObject::DrawTranslucent(ICamera* /*Camera*/)
{
}

// Retail: 0x0053e4a0
void CRoomObject::DrawEffects(ICamera* /*Camera*/)
{
}

// Retail: 0x0053aaa0
void CRoomObject::OnHotspotEnter(unsigned long /*Cookie*/, int const* /*Point*/)
{
}

// Retail: 0x0053aaa0
void CRoomObject::OnHotspotLeave(unsigned long /*Cookie*/, int const* /*Point*/)
{
}

// Retail: 0x0053aaa0
void CRoomObject::OnHotspotClick(unsigned long /*Cookie*/, int const* /*Point*/)
{
}

// ---------------------------------------------------------------------------
// The character placements (m_Placements) and the characters (m_Characters).
// ---------------------------------------------------------------------------

// Helpers local to this file.
namespace
{
    // The room's placements whose posture is not SETPOINT_POSTURE_SPECIAL, counted, the vector
    // grown to hold them, then each appended {placement, null}.
    // Retail: 0x004356d0
    void BuildCharacterPlacements(std::vector<RoomCharPlacement>& placements,
                                  std::vector<CharPlaceInfo*> const& source)
    {
        int wanted = 0;
        for (int index = 0; index < (int)source.size(); ++index)
        {
            if (source[index]->Posture != SETPOINT_POSTURE_SPECIAL)
                ++wanted;
        }
        // Reserves exactly that many, as the original does.
        if (placements.capacity() < (size_t)wanted)
            placements.reserve((size_t)wanted);
        for (int index = 0; index < (int)source.size(); ++index)
        {
            CharPlaceInfo* const info = source[index];
            if (info->Posture == SETPOINT_POSTURE_SPECIAL)
                continue;
            RoomCharPlacement placement;
            placement.Info = info;
            placement.Character = nullptr;
            placements.push_back(placement);
        }
    }

    // A costume worth drawing: any of the four part ids, or accessories.
    // Retail: 0x00435b40
    bool CostumeHasParts(Costume const& cost)
    {
        bool has = false;
        if (cost.PartIDs[COSTUME_HEAD] != 0)
            has = true;
        if (cost.PartIDs[COSTUME_BODY] != 0)
            has = true;
        if (cost.PartIDs[COSTUME_LEFT_HAND] != 0)
            has = true;
        if (cost.PartIDs[COSTUME_RIGHT_HAND] != 0)
            has = true;
        if ((int)cost.AccessoryCount > 0)
            has = true;
        return has;
    }

    // A character for props on a free placement: the one named by the record, else for a pc /
    // rpc record (a foreign session makes it SETPOINT_CHAR_RPC) the first of that char type and
    // posture; a free placement found -> CreateCharacterObject with it (scriptSpatial 0),
    // stored in the element. A record of another kind gets a character with no placement
    // (index -1, identity frame, scriptSpatial 1). No placement found -> null.
    // Retail: 0x00435960
    CCharacterObject* CreatePlacedCharacter(std::vector<RoomCharPlacement>& placements,
                                            CharacterProperties const& props,
                                            CRoomRuntime* room)
    {
        int charType = (int)props.CharType;
        if (props.SessionID != 0 && props.SessionID != GetPlayerConnectionID())
            charType = SETPOINT_CHAR_RPC;

        int found = -1;
        int index = 0;
        if (props.NameAnsi != nullptr && props.NameAnsi[0] != '\0')
        {
            for (index = 0; index < (int)placements.size(); ++index)
            {
                if (placements[index].Character != nullptr)
                    continue;
                if (placements[index].Info->IsNamed(props.NameAnsi))
                {
                    found = index;
                    break;
                }
            }
        }
        else if (charType == SETPOINT_CHAR_PC || charType == SETPOINT_CHAR_RPC)
        {
            for (index = 0; index < (int)placements.size(); ++index)
            {
                if (placements[index].Character != nullptr)
                    continue;
                CharPlaceInfo const* const info = placements[index].Info;
                if (charType == info->CharType && (int)props.Posture == info->Posture)
                {
                    found = index;
                    break;
                }
            }
        }
        else
        {
            // No placement, the identity frame.
            Csys frame;
            frame.Pos = {0.0f, 0.0f, 0.0f};
            MatrixSetIdentity(frame.Orient);
            return CreateCharacterObject(props, nullptr, -1, room, 1, frame);
        }

        // The -1 test is the original's own.
        if (found == -1)
            return nullptr;
        CharPlaceInfo* const info = placements[found].Info;
        Csys const frame = info->Frame;
        CCharacterObject* const character = CreateCharacterObject(props, info, found, room, 0, frame);
        placements[found].Character = character;
        return character;
    }
} // namespace

// The buttons and their count zeroed. Caller: the constructor.
// Retail: 0x0044ceb0
void CRoomRuntime::ClearButtons()
{
    for (int index = 0; index < CONTROLLER_SLOTS; ++index)
        m_Controllers[index] = nullptr;
    m_ControllerCount = 0;
}

// Every non-null button deleted and its slot cleared; the count (re-read each pass) is left
// as it is. Caller: the destructor.
// Retail: 0x0044d1c0
void CRoomRuntime::DeleteButtons()
{
    for (int index = 0; index < m_ControllerCount; ++index)
    {
        if (m_Controllers[index] != nullptr)
        {
            delete m_Controllers[index];
            m_Controllers[index] = nullptr;
        }
    }
}

// Retail: 0x00449260
CRoomRuntime::CRoomRuntime()
    : CRoomObject(nullptr)
{
    // The CRoomObject base with a null owner; the script table and the ship-pad table set up.
    m_Scripts.Init();
    m_ShipPads.Init();

    // m_MainInstance / m_MainScript are not written here; the zero-filled block
    // CRoomRuntime::Create hands in leaves them 0 until the room load sets -1.
    m_BaseID = 0;
    m_RoomID = 0;
    m_LocationBase = nullptr;
    m_Room = nullptr;

    for (unsigned index = 0; index < RoomData::ANIMATION_SLOTS; ++index)
        m_AnimationPlaybacks[index] = 0xffffffff;

    m_RoomLightCount = 0;
    for (unsigned index = 0; index < LIGHT_SLOTS; ++index)
        m_RoomLights[index] = nullptr;
    m_FrameLightCount = 0;
    for (unsigned index = 0; index < LIGHT_SLOTS; ++index)
        m_FrameLights[index] = nullptr;

    m_FrameAmbient.r = 0.0f;
    m_FrameAmbient.g = 0.0f;
    m_FrameAmbient.b = 0.0f;
    GFFogReset();

    m_SingleLightIndex = 0;
    m_SingleLight = 0;
    m_Camera = nullptr;
    m_SceneFlags[ROOM_START_SCRIPT_CHECKED] = 0;
    m_SceneFlags[ROOM_ENTRY_SCRIPT_STARTED] = 0;
    m_SceneFlags[ROOM_START_SCRIPT_REQUESTED] = 0;
    m_SceneFlags[ROOM_START_SCRIPT_RAN] = 0;
    for (unsigned index = 0; index < CHARACTER_SLOTS; ++index)
        m_Characters[index] = nullptr;
    m_PropCount = 0;
    for (unsigned index = 0; index < PROP_SLOTS; ++index)
        m_Props[index] = nullptr;
    for (unsigned index = 0; index < FLASHLIGHT_SLOTS; ++index)
        m_Flashlights[index] = nullptr;
    m_FlashlightCount = 0;

    ClearButtons();

    // One index of each array per pass.
    for (unsigned index = 0; index < ROOM_SCENE_SLOTS; ++index)
    {
        m_SceneAmbient[index] = nullptr;
        m_SceneTraffic[index] = nullptr;
        m_SceneOnce[index] = nullptr;
        m_SceneAmbientSoundsUseFade[index] = 1;
        m_SceneTrafficSoundsUseFade[index] = 1;
        m_SceneOnceSoundsUseFade[index] = 1;
    }
    m_SceneAmbientCount = 0;
    m_SceneTrafficCount = 0;
    m_SceneOnceCount = 0;
    m_CameraMoving = 0;
    m_TrackCameraIndex = 0;
    m_CameraMoveSkippable = 0;
}

// Stop all sequences before releasing the room objects they reference.
// Retail: 0x00449420
CRoomRuntime::~CRoomRuntime()
{
    // Every script sequence of any room is deleted. The scene counts are re-read each pass and
    // never written.
    g_GFScriptManager.DestroyAll();
    for (int sceneIndex = 0; sceneIndex < m_SceneAmbientCount; ++sceneIndex)
        MallocStrfree(&m_SceneAmbient[sceneIndex]);
    for (int sceneIndex = 0; sceneIndex < m_SceneTrafficCount; ++sceneIndex)
        MallocStrfree(&m_SceneTraffic[sceneIndex]);
    for (int sceneIndex = 0; sceneIndex < m_SceneOnceCount; ++sceneIndex)
        MallocStrfree(&m_SceneOnce[sceneIndex]);

    DeleteButtons();

    // Only when the RoomData has FlashLightSet records.
    if (!m_Room->FlashLightSets.empty())
    {
        for (int flashIndex = 0; flashIndex < m_FlashlightCount; ++flashIndex)
        {
            if (m_Flashlights[flashIndex] != nullptr)
                delete m_Flashlights[flashIndex];
            m_Flashlights[flashIndex] = nullptr;
        }
        m_FlashlightCount = 0;
    }

    // Deleting the room's main prop first sets m_Scripts.Script and m_MainScript to -1, because
    // the prop's own destructor closes that script.
    for (int propIndex = 0; propIndex < m_PropCount; ++propIndex)
    {
        if (m_Props[propIndex]->RoomMain == 1)
        {
            m_Scripts.Script = 0xffffffff;
            m_MainScript = 0xffffffff;
        }
        if (m_Props[propIndex] != nullptr)
            delete m_Props[propIndex];
        m_Props[propIndex] = nullptr;
    }
    m_PropCount = 0;

    for (int characterSlot = 0; characterSlot < CHARACTER_SLOTS; ++characterSlot)
        DeleteCharacter(characterSlot);

    RoomCameraDestroy(m_Camera);
    m_Camera = nullptr;
    for (int lightIndex = 0; lightIndex < m_RoomLightCount; ++lightIndex)
        GFLightWrapperDestroy(&m_RoomLights[lightIndex]);
    m_RoomLightCount = 0;
    m_FrameLightCount = 0;

    for (int animIndex = 0; animIndex < m_Room->AnimationCount; ++animIndex)
        AnimScriptSetStopPlayback(&m_AnimationPlaybacks[animIndex]);

    m_Scripts.Destroy();
    m_MainInstance = ROOM_OBJECT_NO_INSTANCE;
    m_MainScript = 0xffffffff;
    m_Room->Unfixup();

    SetFadeImmediate(1.0f);

    // Then the member destructors: m_ShipPads first, m_Placements, m_Scripts (a second pass
    // over the emptied table); then ~CEventHandler and ~CRoomObject.
}

// One CObjectProp per RoomData prop record whose priority the RtcSlider enables, its
// CRoomObject flags copied from the record; the record marked as the room's main prop hands
// its engine instance and main script to m_MainInstance / m_MainScript.
// Retail: 0x0044a030
void CRoomRuntime::LoadProps()
{
    m_PropCount = 0;
    for (unsigned index = 0; index < m_Room->Props.size(); ++index)
    {
        RoomPropInfo const* record = m_Room->Props[index];
        if (!RtcSlider::IsEnabled((unsigned long)record->PriorityID))
            continue;
        // A room with more props than the table holds (modded room data) keeps the first 0x80.
        if (m_PropCount >= (int)(sizeof(m_Props) / sizeof(m_Props[0])))
            break;

        PropData data;
        data.TemplateObject = record->TemplateName;
        data.Name = record->Name;
        data.Type = record->Category;
        data.Pos = record->Frame.Pos;
        data.Orient = record->Frame.Orient;
        data.Loadout = record->Loadout;

        CObjectProp* prop = new CObjectProp(this, data);
        m_Props[m_PropCount] = prop;
        prop->LitAmbient = record->LitAmbient ? 1 : 0;
        prop->LitDynamic = record->LitDynamic ? 1 : 0;
        prop->Fog = record->Fog ? 1 : 0;
        prop->RoomMain = record->RoomMain ? 1 : 0;
        prop->LightGroup = record->LightGroup;
        prop->Layer = record->Layer;
        prop->RenderMode = (int)record->RenderType;
        prop->RunningLights = record->RunningLights ? 1 : 0;
        if (record->RoomMain)
        {
            m_MainInstance = prop->GetEngineInstance();
            m_MainScript = prop->GetMainScript();
        }
        ++m_PropCount;
    }
}

// Retail: 0x0044a2f0
CObjectProp* CRoomRuntime::FindProp(char const* name)
{
    // The first prop whose name (null -> "") equals name byte for byte.
    for (int index = 0; index < m_PropCount; ++index)
    {
        if (strcmp(m_Props[index]->GetName(), name) == 0)
            return m_Props[index];
    }
    return nullptr;
}

// Retail: 0x0044a380
void CRoomRuntime::AddProp(CObjectProp* prop)
{
    // With the table full (a script spawning props into a room that has 0x80) the prop is
    // left out of the room: it is neither drawn nor freed with the room.
    if (m_PropCount >= (int)(sizeof(m_Props) / sizeof(m_Props[0])))
        return;
    m_Props[m_PropCount] = prop;
    ++m_PropCount;
}

// Retail: 0x0044c4a0
unsigned char CRoomRuntime::IsCameraMoving()
{
    return m_CameraMoving;
}

// Retail: 0x0044c490
void CRoomRuntime::ClearCameraMoving()
{
    m_CameraMoving = 0;
    g_NNKeepPanelOpen = 0;
}

// A single selection can activate multiple controllers by location or behaviour.
// Retail: 0x0044d240
void CRoomRuntime::NotifyControllers(int /*Unused*/, int b, int buttonType)
{
    if (buttonType == -1)
        return;
    if (b != 3)
        return;
    // The count is re-read each pass and the entries are not null-tested.
    for (int index = 0; index < m_ControllerCount; ++index)
    {
        CRoomButton* const button = m_Controllers[index];
        if ((int)button->GetLocation() == buttonType || button->GetBehavior() == buttonType)
            button->Activate();
    }
}

// Helpers local to this file.
namespace
{
    // The room camera move's lazily acquired 3DMathEngine (acquired on first use, at every
    // use site).
    CI3DMathEngine* s_RoomCameraMath = nullptr;

    CI3DMathEngine* RoomCameraMath()
    {
        return MathEngineCached(s_RoomCameraMath);
    }

} // namespace

// The RoomData camera named cameraName (DACOM stricmp on the name), or null; the loop
// SnapCamera and TrackCamera share.
RoomCameraInfo const* CRoomRuntime::FindRoomDataCamera(char const* cameraName)
{
    std::vector<RoomCameraInfo*> const& cameras = m_Room->Cameras;
    int const count = (int)cameras.size();
    for (int index = 0; index < count; ++index)
    {
        RoomCameraInfo const* const info = cameras[index];
        if (_stricmp(cameraName, info->Name) == 0)
            return info;
    }
    return nullptr;
}

// The part SnapCamera and TrackCamera share: the destination from the RoomData camera
// (orientation as a quaternion, position, half fov, near and far) and the start from m_Camera.
// The start's far plane is returned for the caller to store in m_CameraFromZFar.
float CRoomRuntime::SetCameraMoveEnds(RoomCameraInfo const* info)
{
    RoomCameraMath()->MatrixToQuaternion(m_CameraToQuat,
                                         info->Frame.Orient);
    m_CameraToPos = info->Frame.Pos;
    m_CameraToHalfFovX = info->Fov;
    m_CameraToZNear = info->NearPlane;
    m_CameraToZFar = info->FarPlane;

    CRoomCamera* const camera = m_Camera;
    RoomCameraMath()->MatrixToQuaternion(m_CameraFromQuat,
                                         *camera->GetOrientation());
    m_CameraFromPos = *camera->GetPosition();
    m_CameraFromHalfFovX = camera->GetHalfFovXDeg();
    m_CameraFromZNear = camera->GetZNear();
    return camera->GetZFar();
}

// m_Camera set to the transform {orient, pos}, then its half fov, near and far planes.
void CRoomRuntime::ApplyRoomCameraFrame(Matrix const& orient, Vector const* pos,
                                        float halfFovX, float zNear, float zFar)
{
    Transform transform;
    transform.rotation = orient;
    transform.translation = *pos;
    RoomCameraSetTransform(m_Camera, &transform);
    RoomCameraSetHalfFovX(m_Camera, halfFovX);
    RoomCameraSetZNear(m_Camera, zNear);
    RoomCameraSetZFar(m_Camera, zFar);
}

namespace
{
    // |a - b| < eps, unrounded; not-less or NaN fails.
    bool CameraMoveNear(float a, float b, double eps)
    {
        return fabs((double)a - (double)b) < eps;
    }

    // Doubles holding the floats 1e-7f / 1e-4f / 1e-5f.
    double const CAMERA_POS_EPS = (double)(1e-7f);
    double const CAMERA_FOV_EPS = (double)(1e-4f);
    double const CAMERA_QUAT_EPS = (double)(1e-5f);
} // namespace

// True when a RoomData camera of that name exists and m_Camera already stands on it: the same
// ends and tolerances TrackCamera tests, on local copies (nothing in the runtime is written).
// No camera of that name -> false.
// Retail: 0x0044bd50
bool CRoomRuntime::IsCameraAt(char const* cameraName)
{
    RoomCameraInfo const* const info = FindRoomDataCamera(cameraName);
    if (info == nullptr)
        return false;
    Quaternion toQuat;
    RoomCameraMath()->MatrixToQuaternion(toQuat,
                                         info->Frame.Orient);
    CRoomCamera* const camera = m_Camera;
    Quaternion fromQuat;
    RoomCameraMath()->MatrixToQuaternion(fromQuat,
                                         *camera->GetOrientation());
    Vector fromPos = *camera->GetPosition();
    float const fromHalfFovX = camera->GetHalfFovXDeg();
    float const fromZNear = camera->GetZNear();
    float const fromZFar = camera->GetZFar();
    return CameraMoveNear(info->Frame.Pos.x, fromPos.x, CAMERA_POS_EPS) &&
           CameraMoveNear(info->Frame.Pos.y, fromPos.y, CAMERA_POS_EPS) &&
           CameraMoveNear(info->Frame.Pos.z, fromPos.z, CAMERA_POS_EPS) &&
           CameraMoveNear(info->Fov, fromHalfFovX, CAMERA_FOV_EPS) &&
           CameraMoveNear(info->NearPlane, fromZNear, CAMERA_POS_EPS) &&
           CameraMoveNear(info->FarPlane, fromZFar, CAMERA_POS_EPS) &&
           CameraMoveNear(toQuat.w, fromQuat.w, CAMERA_QUAT_EPS) &&
           CameraMoveNear(toQuat.x, fromQuat.x, CAMERA_QUAT_EPS) &&
           CameraMoveNear(toQuat.y, fromQuat.y, CAMERA_QUAT_EPS) &&
           CameraMoveNear(toQuat.z, fromQuat.z, CAMERA_QUAT_EPS);
}

// Retail: 0x0044c290
bool CRoomRuntime::SnapCamera(char const* cameraName)
{
    // Any move stops before the lookup.
    m_CameraMoving = 0;
    g_NNKeepPanelOpen = 0;
    RoomCameraInfo const* const info = FindRoomDataCamera(cameraName);
    if (info == nullptr)
        return false;

    m_CameraFromZFar = SetCameraMoveEnds(info);

    // The destination goes back through the quaternion, as in the original.
    Matrix orient;
    RoomCameraMath()->QuaternionToMatrix(orient, m_CameraToQuat);
    ApplyRoomCameraFrame(orient, &m_CameraToPos, m_CameraToHalfFovX,
                         m_CameraToZNear, m_CameraToZFar);
    return true;
}

// Begin a two-second move unless another is running or the camera is already there.
// Retail: 0x0044ba60
bool CRoomRuntime::TrackCamera(char const* cameraName, RoomCameraDoneCallback done,
                               void* doneContext, void* b)
{
    if (m_CameraMoving != 0)
        return false;
    RoomCameraInfo const* const info = FindRoomDataCamera(cameraName);
    if (info == nullptr)
        return false;

    m_CameraMoving = 1;
    g_NNKeepPanelOpen = 1;
    m_CameraMoveElapsed = 0.0f;
    m_CameraMoveDuration = 2.0f;

    float const fromZFar = SetCameraMoveEnds(info);
    m_CameraFromZFar = fromZFar;
    m_CameraDone = done;
    m_CameraDoneContext = doneContext;
    m_CameraDoneB = b;

    // When the camera is already there (a NaN keeps the move) the move is dropped again. The far
    // test uses the returned value rather than m_CameraFromZFar (the same float).
    double const POS_EPS = CAMERA_POS_EPS;
    double const FOV_EPS = CAMERA_FOV_EPS;
    double const QUAT_EPS = CAMERA_QUAT_EPS;
    if (CameraMoveNear(m_CameraToPos.x, m_CameraFromPos.x, POS_EPS) &&
        CameraMoveNear(m_CameraToPos.y, m_CameraFromPos.y, POS_EPS) &&
        CameraMoveNear(m_CameraToPos.z, m_CameraFromPos.z, POS_EPS) &&
        CameraMoveNear(m_CameraToHalfFovX, m_CameraFromHalfFovX, FOV_EPS) &&
        CameraMoveNear(m_CameraToZNear, m_CameraFromZNear, POS_EPS) &&
        CameraMoveNear(m_CameraToZFar, fromZFar, POS_EPS) &&
        CameraMoveNear(m_CameraFromQuat.x, m_CameraToQuat.x, QUAT_EPS) &&
        CameraMoveNear(m_CameraFromQuat.y, m_CameraToQuat.y, QUAT_EPS) &&
        CameraMoveNear(m_CameraFromQuat.z, m_CameraToQuat.z, QUAT_EPS) &&
        CameraMoveNear(m_CameraFromQuat.w, m_CameraToQuat.w, QUAT_EPS))
    {
        m_CameraMoving = 0;
        g_NNKeepPanelOpen = 0;
    }

    return m_CameraMoving != 0;
}

// Both completion and skipping install the final camera frame before invoking the callback.
// Retail: 0x00449990
void CRoomRuntime::UpdateCameraMove(float delta)
{
    if (m_CameraMoving == 0)
        return;

    // Stored as a float; the unrounded sum is compared (a NaN is not done).
    double const elapsed = (double)delta +
                           (double)m_CameraMoveElapsed;
    m_CameraMoveElapsed = (float)elapsed;
    bool const done = elapsed > (double)m_CameraMoveDuration;

    if ((GFScriptSequenceSkipLatch() && m_CameraMoveSkippable != 0) || done)
    {
        m_CameraMoving = 0;
        g_NNKeepPanelOpen = 0;
        Matrix orient;
        RoomCameraMath()->QuaternionToMatrix(orient, m_CameraToQuat);
        ApplyRoomCameraFrame(orient, &m_CameraToPos, m_CameraToHalfFovX,
                             m_CameraToZNear, m_CameraToZFar);
        if (m_CameraDone != nullptr)
            m_CameraDone(m_CameraDoneContext, m_CameraDoneB, 0);
        return;
    }

    // pi, 1.0 and 0.5 are floats; t is stored as a float.
    double const phase = (double)m_CameraMoveElapsed /
                         (double)m_CameraMoveDuration *
                         (double)PI_FLOAT;
    float const t = (float)(1.0 - (cos(phase) + 1.0) * 0.5);

    // Pos = (To - From) * T + From. x's product and z's difference are rounded to floats on the
    // way, y stays on the x87 stack throughout.
    double const deltaX = (double)m_CameraToPos.x -
                          (double)m_CameraFromPos.x;
    double const deltaY = (double)m_CameraToPos.y -
                          (double)m_CameraFromPos.y;
    float const deltaZ = (float)((double)m_CameraToPos.z -
                                            (double)m_CameraFromPos.z);
    float const scaledX = (float)(deltaX * (double)t);
    Vector pos;
    pos.x = (float)((double)scaledX +
                                (double)m_CameraFromPos.x);
    pos.y = (float)(deltaY * (double)t +
                                (double)m_CameraFromPos.y);
    pos.z = (float)((double)deltaZ * (double)t +
                                (double)m_CameraFromPos.z);

    // Slerp, back to a matrix.
    Quaternion quat;
    RoomCameraMath()->QuatSlerp(quat, m_CameraFromQuat, m_CameraToQuat, t);
    Matrix orient;
    RoomCameraMath()->QuaternionToMatrix(orient, quat);
    Transform transform;
    transform.rotation = orient;
    transform.translation = pos;
    RoomCameraSetTransform(m_Camera, &transform);

    // Each (To - From) * T + From rounded once.
    RoomCameraSetHalfFovX(m_Camera,
                          (float)(((double)m_CameraToHalfFovX -
                                              (double)m_CameraFromHalfFovX) *
                                                 (double)t +
                                             (double)m_CameraFromHalfFovX));
    RoomCameraSetZNear(m_Camera,
                       (float)(((double)m_CameraToZNear -
                                           (double)m_CameraFromZNear) *
                                              (double)t +
                                          (double)m_CameraFromZNear));
    RoomCameraSetZFar(m_Camera,
                      (float)(((double)m_CameraToZFar -
                                          (double)m_CameraFromZFar) *
                                             (double)t +
                                         (double)m_CameraFromZFar));
}

// USER_CANCEL with a camera move running finishes the move at once, as the end of
// UpdateCameraMove does.
// Retail: 0x0044ad80
bool CRoomRuntime::OnEvent(unsigned msgID)
{
    if (msgID != USER_CANCEL || m_CameraMoving == 0)
        return false;
    m_CameraMoving = 0;
    g_NNKeepPanelOpen = 0;
    Matrix orient;
    RoomCameraMath()->QuaternionToMatrix(orient, m_CameraToQuat);
    ApplyRoomCameraFrame(orient, &m_CameraToPos, m_CameraToHalfFovX, m_CameraToZNear,
                         m_CameraToZFar);
    if (m_CameraDone != nullptr)
        m_CameraDone(m_CameraDoneContext, m_CameraDoneB, 0);
    return true;
}

// Retail: 0x0044bfd0
bool CRoomRuntime::TrackScriptCamera(int stepForward, RoomCameraDoneCallback done,
                                     void* doneContext, void* b, unsigned char repeatIfThere)
{
    // A step along the room's numbered "Camera_Track_%d" cameras, m_TrackCameraIndex the
    // current number (0 = none yet). Only the low byte of stepForward is tested: set steps
    // forward, clear backward. repeatIfThere: when the camera already stands on the chosen one
    // (IsCameraAt), the step is repeated from there with repeatIfThere clear, and that answer
    // is returned. Otherwise the answer is TrackCamera's move to it.
    bool const forward = (unsigned char)stepForward != 0;
    char const* const FIRST_TRACK = "Camera_Track_1";
    char name[0x100];

    if (m_TrackCameraIndex == 0)
    {
        // The first step goes to Camera_Track_1.
        m_TrackCameraIndex = 1;
        if (repeatIfThere != 0 && IsCameraAt(FIRST_TRACK))
            return TrackScriptCamera(stepForward, done, doneContext, b, 0);
        return TrackCamera(FIRST_TRACK, done, doneContext, b);
    }

    if (forward)
    {
        m_TrackCameraIndex += 1;
        sprintf(name, "Camera_Track_%d", m_TrackCameraIndex);
        if (repeatIfThere != 0 && IsCameraAt(name))
            return TrackScriptCamera(stepForward, done, doneContext, b, 0);
        if (TrackCamera(name, done, doneContext, b))
            return true;
        // No such camera, or already there -> back to 1.
        m_TrackCameraIndex = 1;
        if (repeatIfThere != 0 && IsCameraAt(FIRST_TRACK))
            return TrackScriptCamera(stepForward, done, doneContext, b, 0);
        return TrackCamera(FIRST_TRACK, done, doneContext, b);
    }

    m_TrackCameraIndex -= 1;
    if (m_TrackCameraIndex == 0)
    {
        // Below 1 wraps to the highest number whose camera exists
        // (counting up from 1 until a name has no RoomData camera; 0 when there is none).
        for (;;)
        {
            m_TrackCameraIndex += 1;
            sprintf(name, "Camera_Track_%d", m_TrackCameraIndex);
            if (FindRoomDataCamera(name) == nullptr)
                break;
        }
        m_TrackCameraIndex -= 1;
    }

    // The repeat passes stepForward = 0 (backward).
    sprintf(name, "Camera_Track_%d", m_TrackCameraIndex);
    if (repeatIfThere != 0 && IsCameraAt(name))
        return TrackScriptCamera(0, done, doneContext, b, 0);
    return TrackCamera(name, done, doneContext, b);
}

// Retail: 0x0044ad70
void CRoomRuntime::RequestCharacterScripts()
{
    // Read by the room update, which then runs the room characters' start script once.
    m_SceneFlags[ROOM_START_SCRIPT_REQUESTED] = 1;
}

// Retail: 0x00449c90
CCharacterObject* CRoomRuntime::FindCharacterByKey(unsigned key)
{
    // The first slot whose character's record key is key.
    for (int slot = 0; slot < CHARACTER_SLOTS; ++slot)
    {
        CCharacterObject* const character = m_Characters[slot];
        if (character != nullptr && character->GetProps().GetKey() == key)
            return character;
    }
    return nullptr;
}

// Retail: 0x00449cd0
CCharacterObject* CRoomRuntime::PlayerCharacter()
{
    // The first character on a placement whose char type is SETPOINT_CHAR_PC.
    for (int slot = 0; slot < CHARACTER_SLOTS; ++slot)
    {
        CCharacterObject* const character = m_Characters[slot];
        if (character == nullptr)
            continue;
        CharPlaceInfo const* const placement = character->GetPlacement();
        if (placement != nullptr && placement->CharType == SETPOINT_CHAR_PC)
            return character;
    }
    return nullptr;
}

// Retail: 0x00449d10
CCharacterObject* CRoomRuntime::FindCharacterByRole(int role)
{
    // The first character whose role is role.
    for (int slot = 0; slot < CHARACTER_SLOTS; ++slot)
    {
        CCharacterObject* const character = m_Characters[slot];
        if (character != nullptr && character->GetRole() == role)
            return character;
    }
    return nullptr;
}

// Retail: 0x00449d50
CCharacterObject* CRoomRuntime::FindCharacterByName(char const* name)
{
    // The first character on a placement whose setpoint segment
    // (SetpointProperties::ExtractFromName) is name (DACOM stricmp).
    for (int slot = 0; slot < CHARACTER_SLOTS; ++slot)
    {
        CCharacterObject* const character = m_Characters[slot];
        if (character == nullptr)
            continue;
        CharPlaceInfo const* const placement = character->GetPlacement();
        if (placement == nullptr)
            continue;
        SetpointProperties setpoint;
        setpoint.ExtractFromName(placement->Name);
        if (_stricmp(setpoint.Segment, name) == 0)
            return character;
    }
    return nullptr;
}

// The character in slot deleted: its placement freed, the object deleted, the slot cleared.
// Retail: 0x00449e10
void CRoomRuntime::DeleteCharacter(int slot)
{
    CCharacterObject* const character = m_Characters[slot];
    if (character == nullptr)
        return;
    if (character->GetPlacementIndex() != -1)
        m_Placements[character->GetPlacementIndex()].Character = nullptr;
    delete m_Characters[slot];
    m_Characters[slot] = nullptr;
}

// Refresh a known character in place. Only new characters need a free slot and placement lookup.
// Retail: 0x00449e60
void CRoomRuntime::UpdateCharacter(CharacterProperties const& props)
{
    // Only this room's records with a costume.
    if (props.RoomID != m_RoomID)
        return;
    if (!CostumeHasParts(props.Cost))
        return;

    int slot = 0;
    for (slot = 0; slot < CHARACTER_SLOTS; ++slot)
    {
        CCharacterObject* const character = m_Characters[slot];
        if (character != nullptr && character->GetProps().GetKey() == props.GetKey())
            break;
    }
    if (slot < CHARACTER_SLOTS)
    {
        // Updated in place: the hotspot re-gated and the record's idle script made the own one
        // (SetOwnScript with 0).
        CCharacterObject* const character = m_Characters[slot];
        character->ReplaceProps(props);
        character->UpdateHotspotEnabled();
        m_Characters[slot]->SetOwnScript(props.Script, 0);
        return;
    }

    // The first empty slot takes a new character (CreatePlacedCharacter).
    int freeSlot = -1;
    for (slot = 0; slot < CHARACTER_SLOTS; ++slot)
    {
        if (m_Characters[slot] == nullptr)
        {
            freeSlot = slot;
            break;
        }
    }
    // The original creates the character also when all 0x40 slots are taken and stores it over
    // the m_SceneFlags bytes in front of the array, where no slot owns it. Here nothing is
    // created then; the record is left out the way a record without a costume is.
    if (freeSlot == -1)
        return;
    CCharacterObject* const character = CreatePlacedCharacter(m_Placements, props, this);
    m_Characters[freeSlot] = character;
}

// Helpers local to this file.
namespace
{
    // StartScenes' three sequence loops: a sequence per path (findable only for the ambient
    // ones), the script added with an identity frame and no engine (loaded from the path). The
    // count is re-read from the room after every sequence, hence the reference.
    void PlayRoomSceneList(CRoomRuntime* runtime, char* const* paths,
                           unsigned char const* soundsUseFade, int const& count, unsigned char findable,
                           int kind, unsigned char loop)
    {
        for (int index = 0; index < count; ++index)
        {
            GFScriptSequence* const sequence =
                g_GFScriptManager.CreateSequence(runtime, findable);
            Csys frame;
            frame.SetIdentity();
            sequence->AddScript(paths[index], kind, &frame, nullptr);
            sequence->SetBindMode(SCRIPT_BIND_SEQUENCE);
            sequence->SetLoop(loop);
            sequence->SetLetterbox(0);
            sequence->SetApplySpatial(1);
            sequence->SetRestoreCamera(0);
            sequence->SetPriority(0);
            sequence->SetSoundsUseFade(soundsUseFade[index]);
            sequence->Play();
        }
    }
} // namespace

// The room character whose script behaviour is a start script. Each index gets a fresh walk to
// it. A character whose behaviour id the room does not hold is skipped (the original reads
// through null there). No break: the last such character wins. Callers: StartScenes,
// PlayScenes, the room update.
// Retail: 0x00449f40
bool CRoomRuntime::FindStartScript(int* outCharacterKey, int* outBehaviorKey)
{
    *outCharacterKey = 0;
    *outBehaviorKey = -1;
    bool found = false;
    MirrorPropertyBucket<CharacterProperties>* const characters =
        GetClientLocationRoomCharacters(m_RoomID);
    MirrorPropertyBucket<ScriptBehavior>* const behaviors =
        GetClientLocationRoomScriptBehaviors(m_RoomID);

    int characterCount = 0;
    MetaNode<CharacterProperties>* characterCursor = nullptr;
    while (characters->List.Traverse(characterCursor, true))
        ++characterCount;

    for (int characterIndex = 0; characterIndex < characterCount; ++characterIndex)
    {
        CharacterProperties const* character = nullptr;
        int step = 0;
        characterCursor = nullptr;
        while (characters->List.Traverse(characterCursor, true))
        {
            if (step == characterIndex)
            {
                character = characterCursor->Data;
                break;
            }
            ++step;
        }
        unsigned const behaviorID = character->BehaviorID;
        if (behaviorID == NO_BASE_DB_HANDLE)
            continue;

        ScriptBehavior const* behavior = nullptr;
        MetaNode<ScriptBehavior>* behaviorCursor = nullptr;
        while (behaviors->List.Traverse(behaviorCursor, true))
        {
            if ((unsigned)behaviorCursor->Data->BehaviorID == behaviorID)
            {
                behavior = behaviorCursor->Data;
                break;
            }
        }
        // The original reads the flag through null when the room has no behaviour with this id;
        // here the character is skipped, as one without a behaviour (-1) is above.
        if (behavior == nullptr)
            continue;
        if (behavior->Autoplay == 1)
        {
            *outCharacterKey = (int)character->GetKey();
            *outBehaviorKey = behavior->BehaviorID;
            found = true;
        }
    }
    return found;
}

// The "found" tail PlayScenes and the room update share. No live character with the key ->
// nothing (the original reads the placement through null). StartCharacterBehaviorScript, then
// IServer::GFObjSelect.
void CRoomRuntime::RunStartScript(int characterKey, int behaviorKey)
{
    CCharacterObject* character = nullptr;
    for (int slot = 0; slot < CHARACTER_SLOTS; ++slot)
    {
        CCharacterObject* const candidate = m_Characters[slot];
        if (candidate != nullptr && candidate->GetProps().GetKey() == (unsigned)characterKey)
        {
            character = candidate;
            break;
        }
    }
    // The original reads the placement through null when no live character has the key. Here
    // nothing happens then: no script, no GFObjSelect, the "start script ran" flag stays clear.
    if (character == nullptr)
        return;
    StartCharacterBehaviorScript(character, this, character->GetPlacement(),
                                 (unsigned)behaviorKey, nullptr, nullptr);
    GetLocalServerInterface()
        ->GFObjSelect((unsigned)characterKey, GetPlayerConnectionID());
    m_SceneFlags[ROOM_START_SCRIPT_RAN] = 1;
}

// Start the room's scene scripts: the RoomData "scene =" records and the room state's ambient
// scripts are collected and played; the original has no bound check and writes a 17th script
// of a kind past its 0x10 slots, over the flags and the count; here a script is left out once
// its kind is full. A room character with a start script (FindStartScript) skips the ship,
// goods-cart and character scripts.
// Retail: 0x0044a540
void CRoomRuntime::StartScenes()
{
    RoomData* const room = this->m_Room;
    for (int recordIndex = 0; recordIndex < (int)room->AmbientScripts.size();
         ++recordIndex)
    {
        AmbientScriptInfo const& record = *room->AmbientScripts[recordIndex];
        if (!RtcSlider::IsEnabled((unsigned long)record.Priority))
            continue;
        if (record.Type == AMBIENT_SCRIPT_AMBIENT)
        {
            if (m_SceneAmbientCount >= ROOM_SCENE_SLOTS)
                continue;
            MallocStrcpy(&m_SceneAmbient[m_SceneAmbientCount], record.Path);
            m_SceneAmbientSoundsUseFade[m_SceneAmbientCount] = 1;
            ++m_SceneAmbientCount;
        }
        else if (record.Type == AMBIENT_SCRIPT_TRAFFIC)
        {
            if (m_SceneTrafficCount >= ROOM_SCENE_SLOTS)
                continue;
            MallocStrcpy(&m_SceneTraffic[m_SceneTrafficCount], record.Path);
            m_SceneTrafficSoundsUseFade[m_SceneTrafficCount] = 1;
            ++m_SceneTrafficCount;
        }
        else if (record.Type == AMBIENT_SCRIPT_ONCE)
        {
            if (m_SceneOnceCount >= ROOM_SCENE_SLOTS)
                continue;
            MallocStrcpy(&m_SceneOnce[m_SceneOnceCount], record.Path);
            m_SceneOnceSoundsUseFade[m_SceneOnceCount] = 1;
            ++m_SceneOnceCount;
        }
    }

    MirrorPropertyBucket<AmbientScriptProperties>* const scripts =
        GetClientLocationRoomAmbientScripts(m_RoomID);
    int nodeCount = 0;
    MetaNode<AmbientScriptProperties>* cursor = nullptr;
    while (scripts->List.Traverse(cursor, true))
        ++nodeCount;
    for (int nodeIndex = 0; nodeIndex < nodeCount; ++nodeIndex)
    {
        // A walk that ran out would read through null; nodeIndex < nodeCount keeps it reachable.
        AmbientScriptProperties const* script = nullptr;
        int step = 0;
        cursor = nullptr;
        while (scripts->List.Traverse(cursor, true))
        {
            if (step == nodeIndex)
            {
                script = cursor->Data;
                break;
            }
            ++step;
        }
        if (script->ScriptID == AMBIENT_SCRIPT_AMBIENT)
        {
            if (m_SceneAmbientCount >= ROOM_SCENE_SLOTS)
                continue;
            MallocStrcpy(&m_SceneAmbient[m_SceneAmbientCount], script->Name);
            m_SceneAmbientSoundsUseFade[m_SceneAmbientCount] =
                (unsigned char)script->SoundsUseFade;
            ++m_SceneAmbientCount;
        }
        else if (script->ScriptID == AMBIENT_SCRIPT_TRAFFIC)
        {
            if (m_SceneTrafficCount >= ROOM_SCENE_SLOTS)
                continue;
            MallocStrcpy(&m_SceneTraffic[m_SceneTrafficCount], script->Name);
            m_SceneTrafficSoundsUseFade[m_SceneTrafficCount] =
                (unsigned char)script->SoundsUseFade;
            ++m_SceneTrafficCount;
        }
        else if (script->ScriptID == AMBIENT_SCRIPT_ONCE)
        {
            if (m_SceneOnceCount >= ROOM_SCENE_SLOTS)
                continue;
            MallocStrcpy(&m_SceneOnce[m_SceneOnceCount], script->Name);
            m_SceneOnceSoundsUseFade[m_SceneOnceCount] =
                (unsigned char)script->SoundsUseFade;
            ++m_SceneOnceCount;
        }
    }

    PlayRoomSceneList(this, m_SceneAmbient, m_SceneAmbientSoundsUseFade,
                      m_SceneAmbientCount, 1, SCRIPT_ENTRY_PLAIN, 1);
    PlayRoomSceneList(this, m_SceneTraffic, m_SceneTrafficSoundsUseFade,
                      m_SceneTrafficCount, 0, SCRIPT_ENTRY_TRAFFIC, 0);
    PlayRoomSceneList(this, m_SceneOnce, m_SceneOnceSoundsUseFade,
                      m_SceneOnceCount, 0, SCRIPT_ENTRY_PLAIN, 0);

    int startCharacterKey = 0;
    int startBehaviorKey = -1;
    if (FindStartScript(&startCharacterKey, &startBehaviorKey))
    {
        RoomControlSetLandingPending(0);
        return;
    }

    if (m_ShipPads.PlayLanding())
        m_SceneFlags[ROOM_ENTRY_SCRIPT_STARTED] = 1;

    if (GFObjectShip() != nullptr && room->GoodscartScript != nullptr &&
        RtcSlider::IsEnabled((unsigned long)room->GoodscartPriorityID))
    {
        GFScriptSequence* const sequence = g_GFScriptManager.CreateSequence(this, 0);
        Csys frame;
        frame.SetIdentity();
        sequence->AddScript(room->GoodscartScript, SCRIPT_ENTRY_PLAIN, &frame, nullptr);
        sequence->SetPropsToRoom(1);
        sequence->SetBindMode(SCRIPT_BIND_SEQUENCE);
        sequence->SetLetterbox(1);
        sequence->SetApplySpatial(1);
        sequence->SetRestoreCamera(1);
        sequence->SetPriority(0);
        sequence->SetTransition(1);
        sequence->Play();
        m_SceneFlags[ROOM_ENTRY_SCRIPT_STARTED] = 1;
    }

    // ROOM_ENTRY_SCRIPT_STARTED is set after each character, even when no sequence could be
    // made.
    for (int slot = 0; slot < CHARACTER_SLOTS; ++slot)
    {
        CCharacterObject* const character = m_Characters[slot];
        if (character == nullptr)
            continue;
        if (character->GetPlacementIndex() == -1)
            continue;
        char const* const startScript =
            m_Placements[character->GetPlacementIndex()].Info->StartScript;
        if (startScript == nullptr || startScript[0] == '\0')
            continue;
        GFScriptSequence* const sequence = g_GFScriptManager.CreateSequence(this, 0);
        if (sequence != nullptr)
        {
            Csys frame;
            frame.Pos = {0.0f, 0.0f, 0.0f};
            MatrixSetIdentity(frame.Orient);
            sequence->AddScript(startScript, SCRIPT_ENTRY_PLAIN, &frame, nullptr);
            sequence->AddMirror(m_Characters[slot], nullptr);
            sequence->SetBindMode(SCRIPT_BIND_MIRROR_FIRST);
            sequence->SetLetterbox(1);
            sequence->SetApplySpatial(1);
            sequence->SetRestorePlayer(0);
            sequence->SetRestoreCamera(1);
            sequence->SetPriority(0);
            sequence->SetDuckAmbient(0);
            sequence->SetDuckMusic(0);
            sequence->SetTransition(1);
            sequence->Play();
        }
        m_SceneFlags[ROOM_ENTRY_SCRIPT_STARTED] = 1;
    }

    RoomControlSetLandingPending(0);
}

// If an entry sequence starts, defer the next autoplay check until a script requests it.
// Retail: 0x0044aca0
void CRoomRuntime::PlayScenes()
{
    StartScenes();
    if (m_SceneFlags[ROOM_ENTRY_SCRIPT_STARTED] != 0)
        return;
    if (m_SceneFlags[ROOM_START_SCRIPT_CHECKED] != 0)
        return;
    int characterKey = 0;
    int behaviorKey = -1;
    if (FindStartScript(&characterKey, &behaviorKey))
        RunStartScript(characterKey, behaviorKey);
    m_SceneFlags[ROOM_START_SCRIPT_CHECKED] = 1;
}

// The count is re-read each pass and the entries are not null-tested.
// Retail: 0x0044d200
void CRoomRuntime::UpdateButtons(float delta)
{
    for (int index = 0; index < m_ControllerCount; ++index)
        m_Controllers[index]->Update(delta);
}

// Retail: 0x0044ab70
void CRoomRuntime::Update(double deltaSeconds)
{
    // Called every frame by the gameflow CRoomObject walk. The double is narrowed to float once
    // and every callee receives that float.
    float const delta = (float)deltaSeconds;

    UpdateCameraMove(delta);

    // Honour the deferred request only if the room has yet to check for a start script.
    if (m_SceneFlags[ROOM_START_SCRIPT_REQUESTED] != 0)
    {
        if (m_SceneFlags[ROOM_START_SCRIPT_CHECKED] == 0)
        {
            int characterKey = 0;
            int behaviorKey = -1;
            if (FindStartScript(&characterKey, &behaviorKey))
                RunStartScript(characterKey, behaviorKey);
            m_SceneFlags[ROOM_START_SCRIPT_CHECKED] = 1;
        }
        m_SceneFlags[ROOM_START_SCRIPT_REQUESTED] = 0;
    }

    // FlashLight::Update on each light; the count is re-read every iteration.
    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) != 0 && GetGameOption(GAME_OPT_FLASHLIGHTS) > 0)
    {
        for (int index = 0; index < m_FlashlightCount; ++index)
            m_Flashlights[index]->Update(delta);
    }

    UpdateButtons(delta);
}

// Variables local to this file.
namespace
{
    // RoomControlSetLandingPending's byte: the player's ship plays its pad's landing script in
    // the next room that starts its scenes (RoomShipPadTable::PlayLanding).
    unsigned char s_RoomControlLandingPending = 0;
} // namespace

// Retail: 0x004489f0
void RoomControlSetLandingPending(unsigned char value)
{
    s_RoomControlLandingPending = value;
}

// ---------------------------------------------------------------------------
// The ship-pad table (m_ShipPads).
// ---------------------------------------------------------------------------

// Retail: 0x004486d0
void RoomShipPad::Clear()
{
    // Ship first, then ForSale.
    if (Ship != nullptr)
    {
        delete Ship;
        Ship = nullptr;
    }
    if (ForSale != nullptr)
    {
        delete ForSale;
        ForSale = nullptr;
    }
}

// Retail: 0x004487f0
void RoomShipPad::CreatePlayerShip()
{
    ObjectShipDesc desc;
    desc.Pos = Place->Frame.Pos;
    desc.Orient = Place->Frame.Orient;
    desc.Shadow = 1;
    desc.FloorHeight = Place->Frame.Pos.y; // the pad's y
    MallocStrcpy(&desc.LaunchScript, Place->LaunchingScript);
    desc.Ship = Archetype::GetShip(GetPlayerShipArchetypeID());
    desc.Equipment = &GetPlayerEquipDescList();
    Ship = new CObjectShip(Room, desc);
}

// Retail: 0x00448700
void RoomShipPad::CreateForSaleShip(unsigned goodID)
{
    DealerShipDesc desc;
    desc.Pos = Place->Frame.Pos;
    desc.Orient = Place->Frame.Orient;
    desc.Shadow = 1;
    desc.Height = Place->Frame.Pos.y;
    // None of the three lookups is null-tested, as in the original.
    CGoodInfo const* const package = GoodList::FindByID(goodID);
    CGoodInfo const* const hull = GoodList::FindByID(package->HullGoodID);
    desc.Ship = Archetype::GetShip(hull->ShipArchID);
    // CGoodInfo keeps the addons in a vector (GoodList.h), so they are copied into an
    // EquipDescList first, as NN_Dealer does.
    EquipDescList addons;
    addons.Assign(package->AddonLow.begin(), package->AddonLow.end());
    desc.Loadout = &addons;
    ForSale = new CDealerShipObject(Room, desc);
}

RoomShipPadTable::RoomShipPadTable()
    : Count(0), PlayerPad(-1)
{
    // The runtime's constructor calls Init on this member; the vector starts empty.
}

// Retail: 0x004488d0
void RoomShipPadTable::Init()
{
    // The original also zeroes the vector's pointers, already so from its default
    // construction.
    Count = 0;
    PlayerPad = -1;
}

// Retail: 0x004488f0
RoomShipPadTable::~RoomShipPadTable()
{
    // Each pad cleared. The pads have no destructor of their own (the only resize, in Build,
    // runs on an empty table), so the clear runs here; std::vector frees the storage.
    for (size_t index = 0; index < Pads.size(); ++index)
        Pads[index].Clear();
}

// Place the player first, then assign sale ships to free pads in market order.
// Retail: 0x00448a60
void RoomShipPadTable::Build(CRoomRuntime* runtime, ClientMarket* market)
{
    std::vector<ShipPlaceInfo*> const& placements = runtime->GetRoom()->ShipPlacements;
    Count = (int)placements.size();

    // The pads resized, then the temporary cleared.
    RoomShipPad blank = {};
    Pads.resize((size_t)Count, blank);
    blank.Clear();

    int index = 0;
    for (index = 0; index < Count; ++index)
    {
        Pads[index].Room = runtime;
        Pads[index].Place = placements[index];
    }

    int found = -1;
    for (index = 0; index < Count; ++index)
    {
        RoomShipPad const& pad = Pads[index];
        if (pad.Ship == nullptr && pad.ForSale == nullptr && pad.Place->IsPlayerShip)
        {
            found = index;
            break;
        }
    }
    PlayerPad = found;

    if (PlayerPad != -1 && GetPlayerShipArchetypeID() != 0 &&
        RtcSlider::IsEnabled("player_ship"))
    {
        Pads[PlayerPad].CreatePlayerShip();
    }

    // The market's ship packages (category 3). The market is used without a null test.
    std::list<ClientMarketGood const*> packages;
    ClientMarketCollectCategory(market, &packages, GOOD_CATEGORY_SHIP);

    // No free for-sale pad -> the package is skipped and the walk goes on.
    std::list<ClientMarketGood const*>::const_iterator it;
    for (it = packages.begin(); it != packages.end(); ++it)
    {
        int freePad = -1;
        for (index = 0; index < Count; ++index)
        {
            RoomShipPad const& pad = Pads[index];
            if (pad.Ship == nullptr && pad.ForSale == nullptr && pad.Place->IsForSale)
            {
                freePad = index;
                break;
            }
        }
        if (freePad != -1)
            Pads[freePad].CreateForSaleShip((*it)->Info.GoodID);
    }
}

// Retail: 0x00448a00
bool RoomShipPadTable::HasLandingScript() const
{
    if (PlayerPad == -1)
        return false;
    return Pads[PlayerPad].Place->LandingScript != nullptr;
}

// Retail: 0x00448a20
bool RoomShipPadTable::PlayLanding()
{
    if (s_RoomControlLandingPending == 0)
        return false;
    if (PlayerPad == -1)
        return false;
    RoomShipPad const& pad = Pads[PlayerPad];
    char const* const script = pad.Place->LandingScript;
    if (script == nullptr)
        return false;
    if (pad.Ship == nullptr)
        return false;
    pad.Ship->PlayLandingScript(script);
    return true;
}

// Retail: 0x0044ab60
bool CRoomRuntime::HasLandingScript()
{
    return m_ShipPads.HasLandingScript();
}

// Retail: 0x00559380
void ClearRoomObjectList()
{
    // Every node unlinked and freed, the size decremented per node.
    s_RoomObjects.clear();
}

// Start every RoomData animation found in the room's main script: play it on the main instance
// into m_AnimationPlaybacks and evaluate it at -2 (looped with flag 2 when the RoomData marks
// it); FDUMP an error for a name the script does not have.
// Retail: 0x004498b0
void CRoomRuntime::StartAnimations()
{
    RoomData* room = this->m_Room;
    for (int index = 0; index < room->AnimationCount; ++index)
    {
        char const* name = room->Animations[index];
        int const script = m_Scripts.Find(name);
        if (script == -1)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: animation name %s is not present in room mesh",
                  ROOM_CONTROL_CPP, 0xed, name);
            continue;
        }
        unsigned long const playback = m_Scripts.Play(m_MainInstance, script);
        m_AnimationPlaybacks[index] = playback;
        unsigned long const flags = room->AnimationLoop[index] ? 2u : 0u;
        DALib::g_Anim->EvalPlayback(playback, flags, CHANNEL_TIME_RESUME, 1.0f,
                                   nullptr, AsOpaqueDword(1.0f), AsOpaqueDword(1.0f), nullptr);
    }
}

// Fill the available slots in frame order. Lights in one set share a period and start
// one gap apart.
// Retail: 0x0044a3a0
void CRoomRuntime::LoadFlashlights()
{
    // The size is re-read every iteration.
    for (int setIndex = 0; setIndex < (int)m_Room->FlashLightSets.size();
         ++setIndex)
    {
        FlashLightSetInfo* set = m_Room->FlashLightSets[setIndex];
        // The resolved frame count.
        int const count = (int)set->GetCursor();
        if (count <= 0)
            continue;

        // period = (count - 1) * gap + endpause, rounded to float.
        float const period = (float)(
            (double)(count - 1) * (double)set->GetGap() +
            (double)set->GetEndPause());
        // A NaN period keeps step 0.
        float step = 0.0f;
        if (period > 0.0)
            step = (float)((double)set->GetGap() /
                                      (double)period);

        Vector const black = {0.0f, 0.0f, 0.0f};
        // The count is re-read after every light.
        for (int lightIndex = 0; lightIndex < (int)set->GetCursor(); ++lightIndex)
        {
            // A room with more flashlights than the table holds (modded room data) keeps the
            // first 0x200.
            if (m_FlashlightCount >= (int)(sizeof(m_Flashlights) / sizeof(m_Flashlights[0])))
                return;
            float const phase =
                (float)(-((double)lightIndex * (double)step));
            float const bulbSize = (float)((double)set->GetScale() * 0.25);
            FlashLight* light = new FlashLight(set->GetColor(),
                                                 &black, period, phase, set->GetBlink(), bulbSize,
                                                 set->GetScale());
            // Placed on the set's resolved frame.
            m_Flashlights[m_FlashlightCount] = light;
            m_Flashlights[m_FlashlightCount]->SetFrame(set->GetFinalFrames()[lightIndex]);
            ++m_FlashlightCount;
        }
    }
}

// Build the room around its main prop before resetting the fade, cursor and frame timing.
// Retail: 0x004496b0
CRoomRuntime* CRoomRuntime::Create(RoomData* room)
{
    // The original leaves the bytes the constructor does not write indeterminate; here the
    // constructor gets a zero-filled block.
    void* memory = operator new(sizeof(CRoomRuntime));
    memset(memory, 0, sizeof(CRoomRuntime));
    CRoomRuntime* runtime = new (memory) CRoomRuntime();

    // The room load. The original finds the RoomData by room id; the caller already holds it.
    runtime->m_RoomID = room->RoomID;
    runtime->m_BaseID = room->BaseID;
    runtime->m_LocationBase = LookupClientLocationBase(runtime->m_BaseID);
    runtime->m_Room = room;
    runtime->m_MainInstance = ROOM_OBJECT_NO_INSTANCE;
    runtime->m_MainScript = 0xffffffff;
    runtime->LoadProps();
    room->Fixup(reinterpret_cast<long>(runtime->m_MainInstance));
    if (runtime->m_MainScript != 0xffffffff)
        runtime->m_Scripts.Load(runtime->m_MainScript);
    runtime->StartAnimations();

    // One light wrapper per RoomData light. A room with more lights than the table holds
    // (modded room data) keeps the first 0x80.
    int lightCount = (int)room->Lights.size();
    int const lightCapacity = (int)(sizeof(runtime->m_RoomLights) / sizeof(runtime->m_RoomLights[0]));
    if (lightCount > lightCapacity)
        lightCount = lightCapacity;
    for (int lightIndex = 0; lightIndex < lightCount; ++lightIndex)
    {
        RoomLightInfo* light = room->Lights[lightIndex];
        runtime->m_RoomLights[lightIndex] = GFLightWrapperCreate(
            &light->Frame, &light->D3d,
            &light->Direction, light->Type);
    }
    runtime->m_RoomLightCount = lightCount;

    CRoomCamera* cam = RoomCameraCreate();
    runtime->m_Camera = cam;
    InstallRoomDataCamera(cam, room->Camera);

    BuildCharacterPlacements(runtime->m_Placements, room->CharacterPlacements);

    runtime->LoadFlashlights();

    // The base's market is not null-tested.
    runtime->m_ShipPads.Build(runtime, GetClientLocationBaseMarket(runtime->m_BaseID));

    runtime->BuildButtons();

    // The fade opened at the speed of its current duration.
    SetFadeTarget(0.0f, (float)(1.0 / (double)GetFadeDuration()));
    SetLetterboxTarget(0.0f, 3.0f);
    SetClientMouseCursorDrawFlag(1);
    runtime->RegisterEvent(USER_CANCEL);
    MouseSetCursor("arrow", false);
    HoldGameflowTime();
    ClearHoveredHotspot();
    UnlockHotspotInput();
    return runtime;
}

// Retail: 0x00449400
void DestroyRoomRuntime(CRoomRuntime* runtime)
{
    delete runtime;
}

ICamera* GetRoomRuntimeCamera(CRoomRuntime* runtime)
{
    return runtime != nullptr ? runtime->GetCamera() : nullptr;
}

CRoomCamera* GetRoomRuntimeRoomCamera(CRoomRuntime* runtime)
{
    return runtime != nullptr ? runtime->GetCamera() : nullptr;
}

// Rebuilds the per-frame light list when the LIGHTING option is on (the camera argument is
// never read).
// Retail: 0x0044b450
void CRoomRuntime::CollectLights(ICamera* /*Camera*/)
{
    if (GetGameOption(GAME_OPT_LIGHTING) == 0)
        return;

    if (m_SingleLight != 0)
    {
        m_FrameAmbient.r = 0.0f;
        m_FrameAmbient.g = 0.0f;
        m_FrameAmbient.b = 0.0f;
        m_FrameLights[0] = m_RoomLights[m_SingleLightIndex];
        m_FrameLightCount = 1;
        return;
    }

    m_FrameAmbient.r = m_Room->AmbientColor.x;
    m_FrameAmbient.g = m_Room->AmbientColor.y;
    m_FrameAmbient.b = m_Room->AmbientColor.z;
    m_FrameLightCount = 0;

    for (int index = 0; index < m_RoomLightCount; ++index)
    {
        GFLightWrapper* wrapper = m_RoomLights[index];
        if (wrapper == nullptr || wrapper->Light == nullptr)
            continue;
        if (m_FrameLightCount >= LIGHT_SLOTS)
            continue;
        m_FrameLights[m_FrameLightCount] = wrapper;
        ++m_FrameLightCount;
    }

    // Then every enabled script light, same filter.
    const int count = GFLightRegistryCount();
    for (int index = 0; index < count; ++index)
    {
        GFLightWrapper* wrapper = GFLightRegistryGet(index);
        if (wrapper == nullptr || wrapper->Light == nullptr)
            continue;
        if (m_FrameLightCount >= LIGHT_SLOTS)
            continue;
        m_FrameLights[m_FrameLightCount] = wrapper;
        ++m_FrameLightCount;
    }
}

// Retail: 0x00559590
int const* CRoomObject::GetAmbientOverride() const
{
    if (AmbientSource == nullptr)
        return nullptr;
    return AmbientSource->GetAmbientRGB();
}

// Helpers local to this file.
namespace
{
    // The Draw layer walk: every object of room in room-object-list order whose layer byte is
    // layer.
    template <typename FVisitType>
    void ForEachRoomObjectInLayer(CRoomRuntime* room, unsigned char layer, FVisitType visit)
    {
        std::list<CRoomObject*>::iterator it = s_RoomObjects.begin();
        for (; it != s_RoomObjects.end(); ++it)
        {
            CRoomObject* object = *it;
            if (object->Owner != room)
                continue;
            if (object->Layer != layer)
                continue;
            visit(object);
        }
    }
} // namespace

// Apply lighting and glare for this instance, then disable the directional light after drawing.
// Retail: 0x0044af60
void CRoomRuntime::DrawObject(CRoomObject* object)
{
    const InstanceIndex instance = object->GetEngineInstance();
    if (instance == ROOM_OBJECT_NO_INSTANCE)
        return;

    LightObject(object);

    // The RoomData glare light: SetDirectionalLight, otherwise SetDirectionalLightEnabled(0).
    RoomData* data = m_Room;
    if (RtcSlider::IsEnabled("shadow_glare") && data->GlareLight)
    {
        // The instance position.
        const Vector* instancePos = DALib::g_Engine->GetInstancePosition(instance);
        Vector pos = {instancePos->x, instancePos->y, instancePos->z};
        Vector direction;
        if (data->GlareLightWorldSpaceDir)
        {
            // The world-space direction as it is.
            direction = data->GlareLightDirection;
        }
        else
        {
            // From the light position to the instance, normalised.
            direction.x = pos.x - data->GlareLightPosition.x;
            direction.y = pos.y - data->GlareLightPosition.y;
            direction.z = pos.z - data->GlareLightPosition.z;
            RoomVec3Normalize(&direction);
        }
        float color[3] = {data->GlareLightColor.x, data->GlareLightColor.y,
                          data->GlareLightColor.z};
        IFLAppearance* appearance = nullptr;
        if (DALib::g_Engine->QueryInterface(IID_IFLAppearance,
                                          reinterpret_cast<void**>(&appearance)) >= 0)
            appearance->SetDirectionalLight(&direction.x, color);
        // Release and clear.
        if (appearance != nullptr)
            appearance->Release();
    }
    else
    {
        IFLAppearance* appearance = nullptr;
        if (DALib::g_Engine->QueryInterface(IID_IFLAppearance,
                                          reinterpret_cast<void**>(&appearance)) >= 0)
            appearance->SetDirectionalLightEnabled(0);
        if (appearance != nullptr)
            appearance->Release();
    }

    int const mode = object->RenderMode;
    if (mode == ROOM_RENDER_MESH)
    {
        // The environment-map perf option compared with 0.0f; GetOverrideMaterial, then
        // SetInstanceValue.
        void* envValue = nullptr;
        if (object->EnvMap != 0 && GetPerfOptionSlot(PERF_SLOT_USE_ENVIRONMENT_MAPS) > 0.0f)
        {
            IFLAppearance* appearance = nullptr;
            bool haveEnv = false;
            if (DALib::g_Engine->QueryInterface(IID_IFLAppearance,
                                              reinterpret_cast<void**>(&appearance)) >= 0)
            {
                haveEnv = appearance->GetOverrideMaterial(4, &envValue) >= 0;
                appearance->Release();
                appearance = nullptr;
                if (haveEnv)
                {
                    const InstanceIndex envInstance = object->GetEngineInstance();
                    if (DALib::g_Engine->QueryInterface(IID_IFLAppearance,
                                                      reinterpret_cast<void**>(&appearance)) >= 0)
                    {
                        appearance->SetInstanceValue((int)envInstance,
                                          const_cast<char*>("envmapbasic"));
                    }
                    if (appearance != nullptr)
                        appearance->Release();
                }
            }
        }
        DALib::g_Renderer->RenderInstance(m_Camera, instance, 1.0f, DRAW_PICK_SWITCH, nullptr, envValue);
    }
    else if (mode == ROOM_RENDER_STARSPHERE)
    {
        // The QI result is tested for exactly 0 here.
        IFLAppearance* appearance = nullptr;
        if (DALib::g_Engine->QueryInterface(IID_IFLAppearance,
                                          reinterpret_cast<void**>(&appearance)) == 0)
            appearance->DrawStarsphere(m_Camera, instance);
        if (appearance != nullptr)
            appearance->Release();
    }
    else if (mode == ROOM_RENDER_BACKDROP)
    {
        IFLAppearance* appearance = nullptr;
        if (DALib::g_Engine->QueryInterface(IID_IFLAppearance,
                                          reinterpret_cast<void**>(&appearance)) == 0)
            appearance->DrawBackdrop(m_Camera, instance);
        if (appearance != nullptr)
            appearance->Release();
    }
    else
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Invalid render type %d\n", ROOM_CONTROL_CPP,
              0x6d1, mode);
    }

    // SetDirectionalLightEnabled(0) again.
    IFLAppearance* appearance = nullptr;
    if (DALib::g_Engine->QueryInterface(IID_IFLAppearance,
                                      reinterpret_cast<void**>(&appearance)) >= 0)
        appearance->SetDirectionalLightEnabled(0);
    if (appearance != nullptr)
        appearance->Release();
}

// Retail: 0x0044b370
void CRoomRuntime::DrawShadow(unsigned long instance, float height, unsigned char fixedShadow)
{
    // The shadow light is RoomData::ShadowLight.
    if (GetGameOption(GAME_OPT_SHADOWS) == 0)
        return;
    if (!RtcSlider::IsEnabled("shadow_glare"))
        return;
    if (!m_Room->ShadowLight)
        return;
    IFLAppearance* appearance = nullptr;
    if (DALib::g_Engine->QueryInterface(IID_IFLAppearance,
                                      reinterpret_cast<void**>(&appearance)) >= 0)
    {
        unsigned long pair[2] = {instance, BitCast<unsigned long>(height)};
        if (fixedShadow != 0)
            appearance->DrawFixedShadows(m_Camera, pair, reinterpret_cast<void*>(1),
                               reinterpret_cast<void*>((intptr_t)(-1)));
        else
            appearance->DrawFadingShadows(m_Camera, pair, reinterpret_cast<void*>(1),
                               reinterpret_cast<void*>((intptr_t)(-1)));
    }
    if (appearance != nullptr)
        appearance->Release();
}

// Thorn sets room ambient and dynamic lights independently.
// Retail: 0x0044ae80
void CRoomRuntime::LightObject(CRoomObject* object, float characterFill)
{
    int const fog = (GFFogIsActive() && object->Fog != 0) ? 1 : 0;
    DALib::g_Pipeline->SetRenderState(D3DRS_FOGENABLE, fog);

    // The override is scaled by 1/255 in double.
    if (!object->UsesRoomAmbient())
    {
        GFSetSceneAmbient(0.0f, 0.0f, 0.0f);
    }
    else
    {
        int const* override = object->GetAmbientOverride();
        if (override == nullptr)
        {
            GFSetSceneAmbient(m_FrameAmbient.r, m_FrameAmbient.g, m_FrameAmbient.b);
        }
        else
        {
            const double INV255 = 1.0 / 255.0;
            GFSetSceneAmbient((float)((double)override[0] * INV255),
                              (float)((double)override[1] * INV255),
                              (float)((double)override[2] * INV255));
        }
    }

    // Lit objects take the best four frame lights of their group, unlit ones clear the light
    // list.
    if (object->LitDynamic != 0)
    {
        const InstanceIndex instance = object->GetEngineInstance();
        GFLightsApplyNearest(m_FrameLights, m_FrameLightCount, instance,
                             object->LightGroup, m_Camera, characterFill);
        return;
    }
    CEngineLight::ClearRegisteredList();
}

// Only the opaque pass is batched. Translucent objects, flares and effects follow in that order.
// Retail: 0x0044b570
void CRoomRuntime::Draw()
{
    RoomBatcherBegin();

    Win3DSetViewport(m_Camera, ROOM_CONTROL_CPP, 0x748);
    Win3DApplyCamera(m_Camera);
    Win3DSetDepthFunc(2);
    Win3DEnable(WIN3D_DEPTH_TEST);
    Win3DSetDepthWrite(1);
    Win3DEnable(WIN3D_CULL_FACE);
    Win3DEnable(WIN3D_BLEND);
    Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);

    CollectLights(m_Camera);
    GFFogApply();

    // The layer set's compare is signed, so negative background layers precede
    // layer 0 in all three draw passes.
    std::set<signed char> layers;
    std::list<CRoomObject*>::iterator it = s_RoomObjects.begin();
    for (; it != s_RoomObjects.end(); ++it)
    {
        if ((*it)->Owner == this)
            layers.insert((signed char)(*it)->Layer);
    }

    // DrawOpaque, each object tagged into the batcher records.
    std::set<signed char>::iterator layerIt = layers.begin();
    for (; layerIt != layers.end(); ++layerIt)
    {
        ForEachRoomObjectInLayer(this, (unsigned char)(*layerIt), [this](CRoomObject* object) {
            RoomBatcherTagObject(this, object);
            object->DrawOpaque(m_Camera);
            RoomBatcherUntagObject();
        });
    }
    RoomBatcherEnd();

    for (layerIt = layers.begin(); layerIt != layers.end(); ++layerIt)
    {
        ForEachRoomObjectInLayer(this, (unsigned char)(*layerIt), [this](CRoomObject* object) {
            object->DrawTranslucent(m_Camera);
        });
    }

    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) != 0 && GetGameOption(GAME_OPT_FLASHLIGHTS) > 0)
        DrawFlashlightFlares(m_Flashlights, m_FlashlightCount, m_Camera);

    // The same states again; full-white ambient, the light list cleared.
    Win3DSetDepthFunc(2);
    Win3DEnable(WIN3D_DEPTH_TEST);
    Win3DSetDepthWrite(1);
    Win3DEnable(WIN3D_CULL_FACE);
    Win3DEnable(WIN3D_BLEND);
    Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);
    GFSetSceneAmbient(1.0f, 1.0f, 1.0f);
    CEngineLight::ClearRegisteredList();

    IRenderPipeline* pipe = DALib::g_Pipeline;
    int savedDither = 0;
    pipe->GetRenderState(D3DRS_DITHERENABLE, &savedDither);
    pipe->SetRenderState(D3DRS_DITHERENABLE, 0);

    // DrawEffects per layer inside Alchemy BeginDraw / EndDraw.
    if (DALib::g_Alchemy->BeginDraw() >= 0)
    {
        for (layerIt = layers.begin(); layerIt != layers.end(); ++layerIt)
        {
            ForEachRoomObjectInLayer(this, (unsigned char)(*layerIt), [this](CRoomObject* object) {
                object->DrawEffects(m_Camera);
            });
        }
        g_GFScriptManager.DrawEffects(this, m_Camera);
        DALib::g_Alchemy->EndDraw();
    }

    pipe->SetRenderState(D3DRS_DITHERENABLE, savedDither);
}
