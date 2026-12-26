// A room of a base: loading, camera movements, scripts and drawing.
//
// Retail: freelancer.exe, Client\gf\RoomControl.cpp.

#include "RoomControl.h"
#include "Decomp/BitCast.h"
#include "Decomp/TextOrEmpty.h"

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
#include <wrl/client.h>

namespace
{
    RoomCameraView ViewOfRoomDataCamera(const RoomCameraInfo& info)
    {
        RoomCameraView view;
        view.Pose.rotation = info.Frame.Orient;
        view.Pose.translation = info.Frame.Pos;
        view.HalfFovXDeg = info.Fov;
        view.ZNear = info.NearPlane;
        view.ZFar = info.FarPlane;
        return view;
    }

} // namespace

namespace
{
    constexpr float CAMERA_MOVE_SECONDS = 2.0f;
    // Size of the bulb as a share of the scale of its set.
    constexpr float FLASHLIGHT_BULB_SHARE = 0.25f;
    // Index for IFLAppearance::GetOverrideMaterial.
    constexpr unsigned long ENVMAP_OVERRIDE_MATERIAL = 4;
} // namespace

namespace
{
    // In the order of creation.
    std::list<CRoomObject*> s_RoomObjects;
} // namespace

// Retail: 0x005593c0
std::list<CRoomObject*>& GetRoomObjectList()
{
    return s_RoomObjects;
}

// Retail: 0x005593d0
CRoomObject::CRoomObject(CRoomRuntime* owner)
    : NoUpdate(false),
      Owner(owner),
      AmbientSource(nullptr),
      LitAmbient(true),
      LitDynamic(true),
      Fog(true),
      EnvMap(false),
      RunningLights(false),
      LightGroup(0),
      Layer(0),
      RenderMode(ROOM_RENDER_MESH),
      FloorHeight(0.0f),
      MaterialEntries()
{
    s_RoomObjects.push_back(this);
}

// Retail: 0x005594b0
CRoomObject::~CRoomObject()
{
    for (Archetype::CliMaterialEntry*& entry : MaterialEntries)
        Archetype::ReleaseMaterialEntrySlot(&entry);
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

// Retail: 0x00444050
bool CRoomObject::UsesRoomAmbient() const
{
    return LitAmbient;
}

// Retail: 0x00443850
void CRoomObject::SetFloorHeight(float value)
{
    FloorHeight = value;
}

// Retail: 0x00443860
float CRoomObject::GetFloorHeight() const
{
    return FloorHeight;
}

// Retail: 0x00450870
InstanceIndex CRoomObject::GetEngineInstance() const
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
void CRoomObject::OnHotspotEnter(unsigned long /*Cookie*/, const int* /*Point*/)
{
}

// Retail: 0x0053aaa0
void CRoomObject::OnHotspotLeave(unsigned long /*Cookie*/, const int* /*Point*/)
{
}

// Retail: 0x0053aaa0
void CRoomObject::OnHotspotClick(unsigned long /*Cookie*/, const int* /*Point*/)
{
}

namespace
{
    // Places with a special posture are for scripts and get no character.
    // Retail: 0x004356d0
    void BuildCharacterPlacements(std::vector<RoomCharPlacement>& placements,
                                  const std::vector<CharPlaceInfo*>& source)
    {
        for (CharPlaceInfo* const info : source)
        {
            if (info->Posture == SETPOINT_POSTURE_SPECIAL)
                continue;
            RoomCharPlacement placement;
            placement.Info = info;
            placement.Character = nullptr;
            placements.push_back(placement);
        }
    }

    // Retail: 0x00435b40
    bool CostumeHasParts(const Costume& cost)
    {
        return cost.PartIDs[COSTUME_HEAD] != 0 || cost.PartIDs[COSTUME_BODY] != 0 ||
               cost.PartIDs[COSTUME_LEFT_HAND] != 0 || cost.PartIDs[COSTUME_RIGHT_HAND] != 0 ||
               (int)cost.AccessoryCount > 0;
    }

    // A record with a name goes to the free place of that name, a player to the first free place
    // for its type and posture. A player of another session counts as SETPOINT_CHAR_RPC. Any other
    // character has no place. Returns null when no place is free.
    // Retail: 0x00435960
    CCharacterObject* CreatePlacedCharacter(std::vector<RoomCharPlacement>& placements,
                                            const CharacterProperties& props,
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
                const CharPlaceInfo* const info = placements[index].Info;
                if (charType == info->CharType && (int)props.Posture == info->Posture)
                {
                    found = index;
                    break;
                }
            }
        }
        else
        {
            Csys frame;
            frame.Pos = {0.0f, 0.0f, 0.0f};
            MatrixSetIdentity(frame.Orient);
            return CreateCharacterObject(props, nullptr, NO_CHARACTER_PLACEMENT, room, true, frame);
        }

        if (found == -1)
            return nullptr;
        CharPlaceInfo* const info = placements[found].Info;
        const Csys frame = info->Frame;
        CCharacterObject* const character = CreateCharacterObject(props, info, found, room, false, frame);
        placements[found].Character = character;
        return character;
    }
} // namespace

// Retail: 0x0044d1c0
void CRoomRuntime::DeleteButtons()
{
    for (CRoomButton* const button : m_Controllers)
        delete button;
    m_Controllers.clear();
}

// Retail: 0x00449260
CRoomRuntime::CRoomRuntime()
    : CRoomObject(nullptr)
{
    m_ShipPads.Init();

    m_BaseID = 0;
    m_RoomID = 0;
    m_Room = nullptr;

    for (unsigned index = 0; index < RoomData::ANIMATION_SLOTS; ++index)
        m_AnimationPlaybacks[index] = ANIM_PLAYBACK_NONE;

    m_FrameAmbient.r = 0.0f;
    m_FrameAmbient.g = 0.0f;
    m_FrameAmbient.b = 0.0f;
    GFFogReset();

    m_Camera = nullptr;
    m_SceneFlags[ROOM_START_SCRIPT_CHECKED] = false;
    m_SceneFlags[ROOM_ENTRY_SCRIPT_STARTED] = false;
    m_SceneFlags[ROOM_START_SCRIPT_REQUESTED] = false;
    m_SceneFlags[ROOM_START_SCRIPT_RAN] = false;
    for (unsigned index = 0; index < CHARACTER_SLOTS; ++index)
        m_Characters[index] = nullptr;
    m_CameraMoving = false;
    m_TrackCameraIndex = 0;
    m_CameraMoveSkippable = false;
}

// The scripts use the objects of the room, so they end first.
// Retail: 0x00449420
CRoomRuntime::~CRoomRuntime()
{
    // Also ends the scripts of other rooms.
    g_GFScriptManager.DestroyAll();
    DeleteButtons();

    for (FlashLight* const light : m_Flashlights)
        delete light;

    // The main prop closes its own script, so m_Scripts must not close it too.
    for (CObjectProp* const prop : m_Props)
    {
        if (prop->RoomMain)
            m_Scripts.Script = ANIM_SCRIPT_NONE;
        delete prop;
    }

    for (int characterSlot = 0; characterSlot < CHARACTER_SLOTS; ++characterSlot)
        DeleteCharacter(characterSlot);

    RoomCameraDestroy(m_Camera);
    m_Camera = nullptr;
    for (GFLightWrapper*& light : m_RoomLights)
        GFLightWrapperDestroy(&light);

    for (int animIndex = 0; animIndex < (int)m_Room->Animations.size(); ++animIndex)
        AnimScriptSetStopPlayback(&m_AnimationPlaybacks[animIndex]);

    m_Scripts.Destroy();
    m_MainInstance = ROOM_OBJECT_NO_INSTANCE;
    m_Room->Unfixup();

    SetFadeImmediate(FADE_LEVEL_COVERED);
}

// Creates the props whose priority is enabled in the graphics options.
// Retail: 0x0044a030
void CRoomRuntime::LoadProps()
{
    for (const RoomPropInfo* record : m_Room->Props)
    {
        if (!RtcSlider::IsEnabled((unsigned long)record->PriorityID))
            continue;

        PropData data;
        data.TemplateObject = record->TemplateName;
        data.Name = record->Name;
        data.Type = record->Category;
        data.Pos = record->Frame.Pos;
        data.Orient = record->Frame.Orient;
        data.Loadout = record->Loadout;

        CObjectProp* prop = new CObjectProp(this, data);
        m_Props.push_back(prop);
        prop->LitAmbient = record->LitAmbient;
        prop->LitDynamic = record->LitDynamic;
        prop->Fog = record->Fog;
        prop->RoomMain = record->RoomMain;
        prop->LightGroup = record->LightGroup;
        prop->Layer = record->Layer;
        prop->RenderMode = (RoomRenderMode)record->RenderType;
        prop->RunningLights = record->RunningLights;
        if (record->RoomMain)
        {
            m_MainInstance = prop->GetEngineInstance();
            m_MainScript = prop->GetMainScript();
        }
    }
}

// Retail: 0x0044a2f0
CObjectProp* CRoomRuntime::FindProp(const char* name)
{
    for (CObjectProp* const prop : m_Props)
    {
        if (strcmp(prop->GetName(), name) == 0)
            return prop;
    }
    return nullptr;
}

// Retail: 0x0044a380
void CRoomRuntime::AddProp(CObjectProp* prop)
{
    m_Props.push_back(prop);
}

// Retail: 0x0044c4a0
bool CRoomRuntime::IsCameraMoving() const
{
    return m_CameraMoving;
}

// Retail: 0x0044c490
void CRoomRuntime::ClearCameraMoving()
{
    m_CameraMoving = false;
    g_NNKeepPanelOpen = false;
}

// Retail: 0x0044d240
void CRoomRuntime::NotifyControllers(int buttonType)
{
    if (buttonType == -1)
        return;
    for (CRoomButton* const button : m_Controllers)
    {
        if ((int)button->GetLocation() == buttonType || button->GetBehavior() == buttonType)
            button->Activate();
    }
}

const RoomCameraInfo* CRoomRuntime::FindRoomDataCamera(const char* cameraName) const
{
    const std::vector<RoomCameraInfo*>& cameras = m_Room->Cameras;
    const int count = (int)cameras.size();
    for (int index = 0; index < count; ++index)
    {
        const RoomCameraInfo* const info = cameras[index];
        if (_stricmp(cameraName, info->Name.c_str()) == 0)
            return info;
    }
    return nullptr;
}

namespace
{
    bool CameraMoveNear(float a, float b, float eps)
    {
        return fabsf(a - b) < eps;
    }

    const float CAMERA_POS_EPS = 1e-7f;
    const float CAMERA_FOV_EPS = 1e-4f;
    const float CAMERA_QUAT_EPS = 1e-5f;

    bool IsSameCameraView(const RoomCameraView& a, const RoomCameraView& b)
    {
        const Quaternion quatA = MatrixToQuaternion(a.Pose.rotation);
        const Quaternion quatB = MatrixToQuaternion(b.Pose.rotation);
        return CameraMoveNear(a.Pose.translation.x, b.Pose.translation.x, CAMERA_POS_EPS) &&
               CameraMoveNear(a.Pose.translation.y, b.Pose.translation.y, CAMERA_POS_EPS) &&
               CameraMoveNear(a.Pose.translation.z, b.Pose.translation.z, CAMERA_POS_EPS) &&
               CameraMoveNear(a.HalfFovXDeg, b.HalfFovXDeg, CAMERA_FOV_EPS) &&
               CameraMoveNear(a.ZNear, b.ZNear, CAMERA_POS_EPS) &&
               CameraMoveNear(a.ZFar, b.ZFar, CAMERA_POS_EPS) &&
               CameraMoveNear(quatA.w, quatB.w, CAMERA_QUAT_EPS) &&
               CameraMoveNear(quatA.x, quatB.x, CAMERA_QUAT_EPS) &&
               CameraMoveNear(quatA.y, quatB.y, CAMERA_QUAT_EPS) &&
               CameraMoveNear(quatA.z, quatB.z, CAMERA_QUAT_EPS);
    }
} // namespace

// Retail: 0x0044bd50
bool CRoomRuntime::IsCameraAt(const char* cameraName) const
{
    const RoomCameraInfo* const info = FindRoomDataCamera(cameraName);
    if (info == nullptr)
        return false;
    return IsSameCameraView(ViewOfRoomDataCamera(*info), RoomCameraGetView(m_Camera));
}

// Retail: 0x0044c290
bool CRoomRuntime::SnapCamera(const char* cameraName)
{
    m_CameraMoving = false;
    g_NNKeepPanelOpen = false;
    const RoomCameraInfo* const info = FindRoomDataCamera(cameraName);
    if (info == nullptr)
        return false;

    RoomCameraSetView(m_Camera, ViewOfRoomDataCamera(*info));
    return true;
}

// Does nothing during another movement, or when the camera is already there.
// Retail: 0x0044ba60
bool CRoomRuntime::TrackCamera(const char* cameraName, RoomCameraDoneCallback done,
                               void* doneContext)
{
    if (m_CameraMoving)
        return false;
    const RoomCameraInfo* const info = FindRoomDataCamera(cameraName);
    if (info == nullptr)
        return false;

    m_CameraMoveElapsed = 0.0f;
    m_CameraMoveDuration = CAMERA_MOVE_SECONDS;
    m_CameraFrom = RoomCameraGetView(m_Camera);
    m_CameraTo = ViewOfRoomDataCamera(*info);
    m_CameraDone = done;
    m_CameraDoneContext = doneContext;

    m_CameraMoving = !IsSameCameraView(m_CameraFrom, m_CameraTo);
    g_NNKeepPanelOpen = m_CameraMoving;
    return m_CameraMoving;
}

void CRoomRuntime::FinishCameraMove()
{
    m_CameraMoving = false;
    g_NNKeepPanelOpen = false;
    RoomCameraSetView(m_Camera, m_CameraTo);
    if (m_CameraDone != nullptr)
        m_CameraDone(m_CameraDoneContext, false);
}

// Retail: 0x00449990
void CRoomRuntime::UpdateCameraMove(float delta)
{
    if (!m_CameraMoving)
        return;

    const double elapsed = (double)m_CameraMoveElapsed + delta;
    m_CameraMoveElapsed = (float)elapsed;
    const bool done = elapsed > m_CameraMoveDuration;

    if ((GFScriptSequenceSkipLatch() && m_CameraMoveSkippable) || done)
    {
        FinishCameraMove();
        return;
    }

    // The share of the way, slow at both ends.
    const float phase = m_CameraMoveElapsed / m_CameraMoveDuration * PI_FLOAT;
    const float t = (1.0f - cosf(phase)) * 0.5f;

    const RoomCameraView& from = m_CameraFrom;
    const RoomCameraView& to = m_CameraTo;
    RoomCameraView view;
    view.Pose.rotation = QuaternionToMatrix(BlendQuaternions(
        MatrixToQuaternion(from.Pose.rotation), MatrixToQuaternion(to.Pose.rotation), t));
    view.Pose.translation =
        from.Pose.translation + (to.Pose.translation - from.Pose.translation) * t;
    view.HalfFovXDeg = from.HalfFovXDeg + (to.HalfFovXDeg - from.HalfFovXDeg) * t;
    view.ZNear = from.ZNear + (to.ZNear - from.ZNear) * t;
    view.ZFar = from.ZFar + (to.ZFar - from.ZFar) * t;
    RoomCameraSetView(m_Camera, view);
}

// Retail: 0x0044ad80
bool CRoomRuntime::OnEvent(unsigned msgID)
{
    if (msgID != USER_CANCEL || !m_CameraMoving)
        return false;
    FinishCameraMove();
    return true;
}

// Retail: 0x0044bfd0
bool CRoomRuntime::TrackScriptCamera(bool stepForward, RoomCameraDoneCallback done,
                                     void* doneContext, bool repeatIfThere)
{
    // Moves to the next or the previous of the cameras Camera_Track_1, Camera_Track_2, ... With
    // repeatIfThere a camera at the current position is skipped once.
    const char* const FIRST_TRACK = "Camera_Track_1";
    char name[0x100];

    if (m_TrackCameraIndex == 0)
    {
        m_TrackCameraIndex = 1;
        if (repeatIfThere && IsCameraAt(FIRST_TRACK))
            return TrackScriptCamera(stepForward, done, doneContext, false);
        return TrackCamera(FIRST_TRACK, done, doneContext);
    }

    if (stepForward)
    {
        m_TrackCameraIndex += 1;
        sprintf(name, "Camera_Track_%d", m_TrackCameraIndex);
        if (repeatIfThere && IsCameraAt(name))
            return TrackScriptCamera(stepForward, done, doneContext, false);
        if (TrackCamera(name, done, doneContext))
            return true;
        // After the last camera follows the first one.
        m_TrackCameraIndex = 1;
        if (repeatIfThere && IsCameraAt(FIRST_TRACK))
            return TrackScriptCamera(stepForward, done, doneContext, false);
        return TrackCamera(FIRST_TRACK, done, doneContext);
    }

    m_TrackCameraIndex -= 1;
    if (m_TrackCameraIndex == 0)
    {
        // Before the first camera comes the last one.
        for (;;)
        {
            m_TrackCameraIndex += 1;
            sprintf(name, "Camera_Track_%d", m_TrackCameraIndex);
            if (FindRoomDataCamera(name) == nullptr)
                break;
        }
        m_TrackCameraIndex -= 1;
    }

    sprintf(name, "Camera_Track_%d", m_TrackCameraIndex);
    if (repeatIfThere && IsCameraAt(name))
        return TrackScriptCamera(false, done, doneContext, false);
    return TrackCamera(name, done, doneContext);
}

// Retail: 0x0044ad70
void CRoomRuntime::RequestCharacterScripts()
{
    m_SceneFlags[ROOM_START_SCRIPT_REQUESTED] = true;
}

// Retail: 0x00449c90
CCharacterObject* CRoomRuntime::FindCharacterByKey(unsigned key)
{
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
    for (int slot = 0; slot < CHARACTER_SLOTS; ++slot)
    {
        CCharacterObject* const character = m_Characters[slot];
        if (character == nullptr)
            continue;
        const CharPlaceInfo* const placement = character->GetPlacement();
        if (placement != nullptr && placement->CharType == SETPOINT_CHAR_PC)
            return character;
    }
    return nullptr;
}

// Retail: 0x00449d10
CCharacterObject* CRoomRuntime::FindCharacterByRole(CharacterRole role)
{
    for (int slot = 0; slot < CHARACTER_SLOTS; ++slot)
    {
        CCharacterObject* const character = m_Characters[slot];
        if (character != nullptr && character->GetRole() == role)
            return character;
    }
    return nullptr;
}

// Retail: 0x00449d50
CCharacterObject* CRoomRuntime::FindCharacterByName(const char* name)
{
    for (int slot = 0; slot < CHARACTER_SLOTS; ++slot)
    {
        CCharacterObject* const character = m_Characters[slot];
        if (character == nullptr)
            continue;
        const CharPlaceInfo* const placement = character->GetPlacement();
        if (placement == nullptr)
            continue;
        SetpointProperties setpoint;
        setpoint.ExtractFromName(placement->Name.c_str());
        if (setpoint.Valid && _stricmp(setpoint.Segment.c_str(), name) == 0)
            return character;
    }
    return nullptr;
}

// Retail: 0x00449e10
void CRoomRuntime::DeleteCharacter(int slot)
{
    const CCharacterObject* const character = m_Characters[slot];
    if (character == nullptr)
        return;
    if (character->GetPlacementIndex() != -1)
        m_Placements[character->GetPlacementIndex()].Character = nullptr;
    delete m_Characters[slot];
    m_Characters[slot] = nullptr;
}

// Retail: 0x00449e60
void CRoomRuntime::UpdateCharacter(const CharacterProperties& props)
{
    if (props.RoomID != m_RoomID)
        return;
    if (!CostumeHasParts(props.Cost))
        return;

    int slot = 0;
    for (slot = 0; slot < CHARACTER_SLOTS; ++slot)
    {
        const CCharacterObject* const character = m_Characters[slot];
        if (character != nullptr && character->GetProps().GetKey() == props.GetKey())
            break;
    }
    if (slot < CHARACTER_SLOTS)
    {
        CCharacterObject* const character = m_Characters[slot];
        character->ReplaceProps(props);
        character->UpdateHotspotEnabled();
        m_Characters[slot]->SetOwnScript(props.Script, 0);
        return;
    }

    int freeSlot = -1;
    for (slot = 0; slot < CHARACTER_SLOTS; ++slot)
    {
        if (m_Characters[slot] == nullptr)
        {
            freeSlot = slot;
            break;
        }
    }
    // A room with 64 characters ignores further ones. The original writes over other members.
    if (freeSlot == -1)
        return;
    CCharacterObject* const character = CreatePlacedCharacter(m_Placements, props, this);
    m_Characters[freeSlot] = character;
}

namespace
{
    void PlaySceneScripts(CRoomRuntime* room, const std::vector<RoomSceneScript>& scripts,
                          bool findable, ScriptEntryKind kind, bool loop)
    {
        for (const RoomSceneScript& script : scripts)
        {
            GFScriptSettings settings;
            settings.Findable = findable;
            settings.Loop = loop;
            settings.Letterbox = false;
            settings.RestoreCamera = false;
            settings.SoundsUseFade = script.SoundsUseFade;
            GFScriptSequence* const sequence = g_GFScriptManager.CreateSequence(room, settings);
            Csys frame;
            frame.SetIdentity();
            sequence->AddScript(script.Path.c_str(), kind, &frame, nullptr);
            sequence->Play();
        }
    }

    void PlayGoodscartScript(CRoomRuntime* room, const char* script)
    {
        GFScriptSettings settings;
        settings.PropsToRoom = true;
        settings.Transition = true;
        GFScriptSequence* const sequence = g_GFScriptManager.CreateSequence(room, settings);
        Csys frame;
        frame.SetIdentity();
        sequence->AddScript(script, SCRIPT_ENTRY_PLAIN, &frame, nullptr);
        sequence->Play();
    }

    void PlayPlacementScript(CRoomRuntime* room, CCharacterObject* character, const char* script)
    {
        GFScriptSettings settings;
        settings.BindMode = SCRIPT_BIND_MIRROR_FIRST;
        settings.RestorePlayer = false;
        settings.Transition = true;
        GFScriptSequence* const sequence = g_GFScriptManager.CreateSequence(room, settings);
        Csys frame;
        frame.SetIdentity();
        sequence->AddScript(script, SCRIPT_ENTRY_PLAIN, &frame, nullptr);
        sequence->AddMirror(character, nullptr);
        sequence->Play();
    }
} // namespace

// Looks for a character with an autoplay behaviour; the last one is used.
// Retail: 0x00449f40
bool CRoomRuntime::FindStartScript(int* outCharacterKey, int* outBehaviorKey)
{
    *outCharacterKey = 0;
    *outBehaviorKey = -1;
    bool found = false;
    const MirrorPropertyBucket<CharacterProperties>* const characters =
        GetClientLocationRoomCharacters(m_RoomID);
    const MirrorPropertyBucket<ScriptBehavior>* const behaviors =
        GetClientLocationRoomScriptBehaviors(m_RoomID);

    MetaNode<CharacterProperties>* characterNode = nullptr;
    while (characters->List.Traverse(characterNode, true))
    {
        const CharacterProperties* const character = characterNode->Data;
        if (character->BehaviorID == NO_BASE_DB_HANDLE)
            continue;

        const ScriptBehavior* behavior = nullptr;
        MetaNode<ScriptBehavior>* behaviorNode = nullptr;
        while (behavior == nullptr && behaviors->List.Traverse(behaviorNode, true))
        {
            if ((unsigned)behaviorNode->Data->BehaviorID == character->BehaviorID)
                behavior = behaviorNode->Data;
        }
        // The server has not sent this behaviour.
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
    // The room can have a record of a character that was not created.
    if (character == nullptr)
        return;
    StartCharacterBehaviorScript(character, this, character->GetPlacement(),
                                 (unsigned)behaviorKey, nullptr, nullptr);
    GetLocalServerInterface()
        ->GFObjSelect((unsigned)characterKey, GetPlayerConnectionID());
    m_SceneFlags[ROOM_START_SCRIPT_RAN] = true;
}

void CRoomRuntime::CheckStartScript()
{
    if (m_SceneFlags[ROOM_START_SCRIPT_CHECKED])
        return;
    int characterKey = 0;
    int behaviorKey = -1;
    if (FindStartScript(&characterKey, &behaviorKey))
        RunStartScript(characterKey, behaviorKey);
    m_SceneFlags[ROOM_START_SCRIPT_CHECKED] = true;
}

void CRoomRuntime::AddSceneScript(int type, const char* path, bool soundsUseFade)
{
    const RoomSceneScript script = {TextOrEmpty(path), soundsUseFade};
    switch (type)
    {
    case AMBIENT_SCRIPT_AMBIENT:
        m_SceneAmbient.push_back(script);
        break;
    case AMBIENT_SCRIPT_TRAFFIC:
        m_SceneTraffic.push_back(script);
        break;
    case AMBIENT_SCRIPT_ONCE:
        m_SceneOnce.push_back(script);
        break;
    }
}

// Retail: 0x0044a540
void CRoomRuntime::StartScenes()
{
    const RoomData* const room = this->m_Room;
    for (int recordIndex = 0; recordIndex < (int)room->AmbientScripts.size();
         ++recordIndex)
    {
        const AmbientScriptInfo& record = *room->AmbientScripts[recordIndex];
        if (RtcSlider::IsEnabled((unsigned long)record.Priority))
            AddSceneScript(record.Type, record.Path.c_str(), true);
    }

    const MirrorPropertyBucket<AmbientScriptProperties>* const scripts =
        GetClientLocationRoomAmbientScripts(m_RoomID);
    MetaNode<AmbientScriptProperties>* cursor = nullptr;
    while (scripts->List.Traverse(cursor, true))
    {
        const AmbientScriptProperties* const script = cursor->Data;
        AddSceneScript((int)script->ScriptID, script->Name, script->SoundsUseFade);
    }

    PlaySceneScripts(this, m_SceneAmbient, true, SCRIPT_ENTRY_PLAIN, true);
    PlaySceneScripts(this, m_SceneTraffic, false, SCRIPT_ENTRY_TRAFFIC, false);
    PlaySceneScripts(this, m_SceneOnce, false, SCRIPT_ENTRY_PLAIN, false);

    int startCharacterKey = 0;
    int startBehaviorKey = -1;
    if (FindStartScript(&startCharacterKey, &startBehaviorKey))
    {
        RoomControlSetLandingPending(false);
        return;
    }

    if (m_ShipPads.PlayLanding())
        m_SceneFlags[ROOM_ENTRY_SCRIPT_STARTED] = true;

    if (GFObjectShip() != nullptr && !room->GoodscartScript.empty() &&
        RtcSlider::IsEnabled((unsigned long)room->GoodscartPriorityID))
    {
        PlayGoodscartScript(this, room->GoodscartScript.c_str());
        m_SceneFlags[ROOM_ENTRY_SCRIPT_STARTED] = true;
    }

    for (int slot = 0; slot < CHARACTER_SLOTS; ++slot)
    {
        CCharacterObject* const character = m_Characters[slot];
        if (character == nullptr)
            continue;
        if (character->GetPlacementIndex() == -1)
            continue;
        const std::string& startScript = m_Placements[character->GetPlacementIndex()].Info->StartScript;
        if (startScript.empty())
            continue;
        PlayPlacementScript(this, character, startScript.c_str());
        m_SceneFlags[ROOM_ENTRY_SCRIPT_STARTED] = true;
    }

    RoomControlSetLandingPending(false);
}

// When an entry script plays, the start script waits until a script requests it.
// Retail: 0x0044aca0
void CRoomRuntime::PlayScenes()
{
    StartScenes();
    if (!m_SceneFlags[ROOM_ENTRY_SCRIPT_STARTED])
        CheckStartScript();
}

// Retail: 0x0044d200
void CRoomRuntime::UpdateButtons(float delta)
{
    for (CRoomButton* const button : m_Controllers)
        button->Update(delta);
}

// Retail: 0x0044ab70
void CRoomRuntime::Update(double deltaSeconds)
{
    const float delta = (float)deltaSeconds;

    UpdateCameraMove(delta);

    if (m_SceneFlags[ROOM_START_SCRIPT_REQUESTED])
    {
        CheckStartScript();
        m_SceneFlags[ROOM_START_SCRIPT_REQUESTED] = false;
    }

    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) != 0 && GetGameOption(GAME_OPT_FLASHLIGHTS) > 0)
    {
        for (FlashLight* const light : m_Flashlights)
            light->Update(delta);
    }

    UpdateButtons(delta);
}

namespace
{
    bool s_RoomControlLandingPending = false;
} // namespace

// Retail: 0x004489f0
void RoomControlSetLandingPending(bool value)
{
    s_RoomControlLandingPending = value;
}

// Retail: 0x004486d0
void RoomShipPad::Clear()
{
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
    desc.Shadow = true;
    desc.FloorHeight = Place->Frame.Pos.y;
    if (!Place->LaunchingScript.empty())
        MallocStrcpy(&desc.LaunchScript, Place->LaunchingScript.c_str());
    desc.Ship = Archetype::GetShip(GetPlayerShipArchetypeID());
    if (desc.Ship == nullptr)
    {
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: the player's ship 0x%08x is not in the ship files; it is not shown\n",
                __FILE__, __LINE__, GetPlayerShipArchetypeID());
        return;
    }
    desc.Equipment = &GetPlayerEquipDescList();
    Ship = new CObjectShip(Room, desc);
}

// Retail: 0x00448700
void RoomShipPad::CreateForSaleShip(unsigned goodID)
{
    DealerShipDesc desc;
    desc.Pos = Place->Frame.Pos;
    desc.Orient = Place->Frame.Orient;
    desc.Shadow = true;
    desc.Height = Place->Frame.Pos.y;
    const CGoodInfo* const package = GoodList::FindByID(goodID);
    const CGoodInfo* const hull = GoodList::FindByID(package->HullGoodID);
    desc.Ship = hull != nullptr ? Archetype::GetShip(hull->ShipArchID) : nullptr;
    if (desc.Ship == nullptr)
    {
        IDString name;
        name.ID = goodID;
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: [Good] %s has no hull with an existing ship; it is not shown\n",
                __FILE__, __LINE__, name.GetLogString());
        return;
    }
    // The package keeps its equipment in a vector, but the ship takes an EquipDescList.
    EquipDescList addons;
    addons.Assign(package->AddonLow.begin(), package->AddonLow.end());
    desc.Loadout = &addons;
    ForSale = new CDealerShipObject(Room, desc);
}

RoomShipPadTable::RoomShipPadTable()
    : Count(0), PlayerPad(-1)
{
}

// Retail: 0x004488d0
void RoomShipPadTable::Init()
{
    Count = 0;
    PlayerPad = -1;
}

// Retail: 0x004488f0
RoomShipPadTable::~RoomShipPadTable()
{
    for (RoomShipPad& pad : Pads)
        pad.Clear();
}

// Retail: 0x00448a60
void RoomShipPadTable::Build(CRoomRuntime* runtime, const ClientMarket* market)
{
    const std::vector<ShipPlaceInfo*>& placements = runtime->GetRoom()->ShipPlacements;
    Count = (int)placements.size();

    RoomShipPad blank = {};
    Pads.resize((size_t)Count, blank);

    int index = 0;
    for (index = 0; index < Count; ++index)
    {
        Pads[index].Room = runtime;
        Pads[index].Place = placements[index];
    }

    int found = -1;
    for (index = 0; index < Count; ++index)
    {
        const RoomShipPad& pad = Pads[index];
        if (pad.Ship == nullptr && pad.ForSale == nullptr && pad.Place->ForPlayerShip)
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

    std::list<const ClientMarketGood*> packages;
    ClientMarketCollectCategory(market, &packages, GOOD_CATEGORY_SHIP);

    // A package without a free pad is not shown.
    std::list<const ClientMarketGood*>::const_iterator it;
    for (it = packages.begin(); it != packages.end(); ++it)
    {
        int freePad = -1;
        for (index = 0; index < Count; ++index)
        {
            const RoomShipPad& pad = Pads[index];
            if (pad.Ship == nullptr && pad.ForSale == nullptr && pad.Place->ForSaleShip)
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
    return !Pads[PlayerPad].Place->LandingScript.empty();
}

// Retail: 0x00448a20
bool RoomShipPadTable::PlayLanding()
{
    if (!s_RoomControlLandingPending)
        return false;
    if (PlayerPad == -1)
        return false;
    const RoomShipPad& pad = Pads[PlayerPad];
    if (pad.Place->LandingScript.empty())
        return false;
    if (pad.Ship == nullptr)
        return false;
    pad.Ship->PlayLandingScript(pad.Place->LandingScript.c_str());
    return true;
}

// Retail: 0x0044ab60
bool CRoomRuntime::HasLandingScript() const
{
    return m_ShipPads.HasLandingScript();
}

// Retail: 0x00559380
void ClearRoomObjectList()
{
    s_RoomObjects.clear();
}

// Plays the animations of the ini file on the main prop. Logs an error for an unknown name.
// Retail: 0x004498b0
void CRoomRuntime::StartAnimations()
{
    const RoomData* room = this->m_Room;
    for (int index = 0; index < (int)room->Animations.size(); ++index)
    {
        const char* const name = room->Animations[index].Name.c_str();
        const int script = m_Scripts.Find(name);
        if (script == -1)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: animation name %s is not present in room mesh",
                  __FILE__, __LINE__, name);
            continue;
        }
        const unsigned long playback = m_Scripts.Play(m_MainInstance, script);
        m_AnimationPlaybacks[index] = playback;
        const unsigned long flags = room->Animations[index].Loop ? LOOP_FLAG_LOOP : 0u;
        DALib::g_Anim->EvalPlayback(playback, flags, CHANNEL_TIME_RESUME, 1.0f,
                                   0.0f, 1.0f, 1.0f, nullptr);
    }
}

// The lights of a set blink one after the other.
// Retail: 0x0044a3a0
void CRoomRuntime::LoadFlashlights()
{
    for (int setIndex = 0; setIndex < (int)m_Room->FlashLightSets.size();
         ++setIndex)
    {
        const FlashLightSetInfo* set = m_Room->FlashLightSets[setIndex];
        const int count = (int)set->GetCursor();
        if (count <= 0)
            continue;

        // The time between the lights is gap; the last one is followed by endpause.
        const float period = (count - 1) * set->GetGap() + set->GetEndPause();
        const float step = period > 0.0f ? set->GetGap() / period : 0.0f;

        const Vector black = {0.0f, 0.0f, 0.0f};
        for (int lightIndex = 0; lightIndex < (int)set->GetCursor(); ++lightIndex)
        {
            const float phase = -(lightIndex * step);
            const float bulbSize = set->GetScale() * FLASHLIGHT_BULB_SHARE;
            FlashLight* light = new FlashLight(set->GetColor(),
                                                 &black, period, phase, set->GetBlink(), bulbSize,
                                                 set->GetScale());
            light->SetFrame(set->GetFinalFrames()[lightIndex]);
            m_Flashlights.push_back(light);
        }
    }
}

// Retail: 0x004496b0
CRoomRuntime* CRoomRuntime::Create(RoomData* room)
{
    CRoomRuntime* const runtime = new CRoomRuntime();

    runtime->m_RoomID = room->RoomID;
    runtime->m_BaseID = room->BaseID;
    runtime->m_Room = room;
    runtime->m_MainInstance = ROOM_OBJECT_NO_INSTANCE;
    runtime->m_MainScript = ANIM_SCRIPT_NONE;
    runtime->LoadProps();
    room->Fixup(reinterpret_cast<long>(runtime->m_MainInstance));
    if (runtime->m_MainScript != ANIM_SCRIPT_NONE)
        runtime->m_Scripts.Load(runtime->m_MainScript);
    runtime->StartAnimations();

    for (const RoomLightInfo* const light : room->Lights)
    {
        runtime->m_RoomLights.push_back(
            GFLightWrapperCreate(&light->Frame, &light->D3d, &light->Direction, light->Type));
    }

    CRoomCamera* cam = RoomCameraCreate();
    runtime->m_Camera = cam;
    RoomCameraSetView(cam, ViewOfRoomDataCamera(room->Camera));

    BuildCharacterPlacements(runtime->m_Placements, room->CharacterPlacements);

    runtime->LoadFlashlights();

    runtime->m_ShipPads.Build(runtime, GetClientLocationBaseMarket(runtime->m_BaseID));

    runtime->BuildButtons();

    SetFadeTarget(FADE_LEVEL_CLEAR, 1.0f / GetFadeDuration());
    SetLetterboxTarget(LETTERBOX_AMOUNT_NONE, LETTERBOX_SLIDE_SPEED);
    SetClientMouseCursorDrawFlag(true);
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

ICamera* GetRoomRuntimeCamera(const CRoomRuntime* runtime)
{
    return runtime != nullptr ? runtime->GetCamera() : nullptr;
}

CRoomCamera* GetRoomRuntimeRoomCamera(const CRoomRuntime* runtime)
{
    return runtime != nullptr ? runtime->GetCamera() : nullptr;
}

// The lights of the room and those of scripts.
// Retail: 0x0044b450
void CRoomRuntime::CollectLights(ICamera* /*Camera*/)
{
    if (GetGameOption(GAME_OPT_LIGHTING) == 0)
        return;

    m_FrameAmbient.r = m_Room->AmbientColor.x;
    m_FrameAmbient.g = m_Room->AmbientColor.y;
    m_FrameAmbient.b = m_Room->AmbientColor.z;

    m_FrameLights.clear();
    for (GFLightWrapper* const wrapper : m_RoomLights)
    {
        if (wrapper != nullptr && wrapper->Light != nullptr)
            m_FrameLights.push_back(wrapper);
    }

    const int count = GFLightRegistryCount();
    for (int index = 0; index < count; ++index)
    {
        GFLightWrapper* const wrapper = GFLightRegistryGet(index);
        if (wrapper != nullptr && wrapper->Light != nullptr)
            m_FrameLights.push_back(wrapper);
    }
}

// Retail: 0x00559590
const int* CRoomObject::GetAmbientOverride() const
{
    if (AmbientSource == nullptr)
        return nullptr;
    return AmbientSource->GetAmbientRGB();
}

namespace
{
    template <typename FVisitType>
    void ForEachRoomObjectInLayer(CRoomRuntime* room, unsigned char layer, FVisitType visit)
    {
        for (CRoomObject* object : s_RoomObjects)
        {
            if (object->Owner != room)
                continue;
            if (object->Layer != layer)
                continue;
            visit(object);
        }
    }

    // Null when the renderer has no such interface.
    Microsoft::WRL::ComPtr<IFLAppearance> QueryAppearance()
    {
        Microsoft::WRL::ComPtr<IFLAppearance> appearance;
        DALib::g_Engine->QueryInterface(IID_IFLAppearance,
                                        reinterpret_cast<void**>(appearance.GetAddressOf()));
        return appearance;
    }

    void ApplyGlareLight(const RoomData& data, InstanceIndex instance)
    {
        const Vector* instancePos = DALib::g_Engine->GetInstancePosition(instance);
        Vector pos = {instancePos->x, instancePos->y, instancePos->z};
        Vector direction;
        if (data.GlareLightWorldSpaceDir)
        {
            direction = data.GlareLightDirection;
        }
        else
        {
            direction = Normalize(pos - data.GlareLightPosition);
        }
        float color[3] = {data.GlareLightColor.x, data.GlareLightColor.y,
                          data.GlareLightColor.z};
        const Microsoft::WRL::ComPtr<IFLAppearance> appearance = QueryAppearance();
        if (appearance != nullptr)
            appearance->SetDirectionalLight(&direction.x, color);
    }

    void DisableDirectionalLight()
    {
        const Microsoft::WRL::ComPtr<IFLAppearance> appearance = QueryAppearance();
        if (appearance != nullptr)
            appearance->SetDirectionalLightEnabled(false);
    }

    // Returns the material for drawing with an environment map, or null.
    void* ApplyEnvironmentMap(const CRoomObject* object)
    {
        if (!object->EnvMap || GetPerfOptionSlot(PERF_SLOT_USE_ENVIRONMENT_MAPS) <= 0.0f)
            return nullptr;
        const Microsoft::WRL::ComPtr<IFLAppearance> appearance = QueryAppearance();
        if (appearance == nullptr)
            return nullptr;

        void* envValue = nullptr;
        if (appearance->GetOverrideMaterial(ENVMAP_OVERRIDE_MATERIAL, &envValue) >= 0)
            appearance->SetInstanceValue((int)object->GetEngineInstance(), const_cast<char*>("envmapbasic"));
        return envValue;
    }
} // namespace

// Retail: 0x0044af60
void CRoomRuntime::DrawObject(const CRoomObject* object)
{
    const InstanceIndex instance = object->GetEngineInstance();
    if (instance == ROOM_OBJECT_NO_INSTANCE)
        return;

    LightObject(object);

    if (RtcSlider::IsEnabled("shadow_glare") && m_Room->GlareLight)
        ApplyGlareLight(*m_Room, instance);
    else
        DisableDirectionalLight();

    const RoomRenderMode mode = object->RenderMode;
    if (mode == ROOM_RENDER_MESH)
    {
        void* const envValue = ApplyEnvironmentMap(object);
        DALib::g_Renderer->RenderInstance(m_Camera, instance, 1.0f, DRAW_PICK_SWITCH, nullptr, envValue);
    }
    else if (mode == ROOM_RENDER_STARSPHERE)
    {
        const Microsoft::WRL::ComPtr<IFLAppearance> appearance = QueryAppearance();
        if (appearance != nullptr)
            appearance->DrawStarsphere(m_Camera, instance);
    }
    else if (mode == ROOM_RENDER_BACKDROP)
    {
        const Microsoft::WRL::ComPtr<IFLAppearance> appearance = QueryAppearance();
        if (appearance != nullptr)
            appearance->DrawBackdrop(m_Camera, instance);
    }
    else
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Invalid render type %d\n", __FILE__, __LINE__, mode);
    }

    DisableDirectionalLight();
}

// Retail: 0x0044b370
void CRoomRuntime::DrawShadow(unsigned long instance, float height, bool fixedShadow)
{
    if (GetGameOption(GAME_OPT_SHADOWS) == 0)
        return;
    if (!RtcSlider::IsEnabled("shadow_glare"))
        return;
    if (!m_Room->ShadowLight)
        return;
    const Microsoft::WRL::ComPtr<IFLAppearance> appearance = QueryAppearance();
    if (appearance == nullptr)
        return;
    unsigned long pair[2] = {instance, BitCast<unsigned long>(height)};
    if (fixedShadow)
        appearance->DrawFixedShadows(m_Camera, pair, reinterpret_cast<void*>(1),
                           reinterpret_cast<void*>((intptr_t)(-1)));
    else
        appearance->DrawFadingShadows(m_Camera, pair, reinterpret_cast<void*>(1),
                           reinterpret_cast<void*>((intptr_t)(-1)));
}

// Retail: 0x0044ae80
void CRoomRuntime::LightObject(const CRoomObject* object)
{
    const int fog = (GFFogIsActive() && object->Fog) ? 1 : 0;
    DALib::g_Pipeline->SetRenderState(D3DRS_FOGENABLE, fog);

    if (!object->UsesRoomAmbient())
    {
        GFSetSceneAmbient(0.0f, 0.0f, 0.0f);
    }
    else
    {
        const int* override = object->GetAmbientOverride();
        if (override == nullptr)
        {
            GFSetSceneAmbient(m_FrameAmbient.r, m_FrameAmbient.g, m_FrameAmbient.b);
        }
        else
        {
            GFSetSceneAmbient(override[0] / 255.0f, override[1] / 255.0f, override[2] / 255.0f);
        }
    }

    // The four best lights of the object's group.
    if (object->LitDynamic)
    {
        const InstanceIndex instance = object->GetEngineInstance();
        GFLightsApplyNearest(m_FrameLights.data(), (int)m_FrameLights.size(), instance,
                             object->LightGroup, m_Camera);
        return;
    }
    CEngineLight::ClearRegisteredList();
}

// Retail: 0x0044b570
void CRoomRuntime::Draw()
{
    RoomBatcherBegin();

    Win3DSetViewport(m_Camera, __FILE__, __LINE__);
    Win3DApplyCamera(m_Camera);
    Win3DSetDepthFunc(D3DCMP_LESS);
    Win3DEnable(WIN3D_DEPTH_TEST);
    Win3DSetDepthWrite(true);
    Win3DEnable(WIN3D_CULL_FACE);
    Win3DEnable(WIN3D_BLEND);
    Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);

    CollectLights(m_Camera);
    GFFogApply();

    // Negative layers come first: the background.
    std::set<signed char> layers;
    for (const CRoomObject* const object : s_RoomObjects)
    {
        if (object->Owner == this)
            layers.insert((signed char)object->Layer);
    }

    for (const signed char layer : layers)
    {
        ForEachRoomObjectInLayer(this, (unsigned char)layer, [this](CRoomObject* object) {
            RoomBatcherTagObject(this, object);
            object->DrawOpaque(m_Camera);
            RoomBatcherUntagObject();
        });
    }
    RoomBatcherEnd();

    for (const signed char layer : layers)
    {
        ForEachRoomObjectInLayer(this, (unsigned char)layer, [this](CRoomObject* object) {
            object->DrawTranslucent(m_Camera);
        });
    }

    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) != 0 && GetGameOption(GAME_OPT_FLASHLIGHTS) > 0)
        DrawFlashlightFlares(m_Flashlights.data(), (int)m_Flashlights.size(), m_Camera);

    // The objects may have changed the states. Effects are drawn in full light.
    Win3DSetDepthFunc(D3DCMP_LESS);
    Win3DEnable(WIN3D_DEPTH_TEST);
    Win3DSetDepthWrite(true);
    Win3DEnable(WIN3D_CULL_FACE);
    Win3DEnable(WIN3D_BLEND);
    Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);
    GFSetSceneAmbient(1.0f, 1.0f, 1.0f);
    CEngineLight::ClearRegisteredList();

    IRenderPipeline* pipe = DALib::g_Pipeline;
    int savedDither = 0;
    pipe->GetRenderState(D3DRS_DITHERENABLE, &savedDither);
    pipe->SetRenderState(D3DRS_DITHERENABLE, 0);

    if (DALib::g_Alchemy->BeginDraw() >= 0)
    {
        for (const signed char layer : layers)
        {
            ForEachRoomObjectInLayer(this, (unsigned char)layer, [this](CRoomObject* object) {
                object->DrawEffects(m_Camera);
            });
        }
        g_GFScriptManager.DrawEffects(this, m_Camera);
        DALib::g_Alchemy->EndDraw();
    }

    pipe->SetRenderState(D3DRS_DITHERENABLE, savedDither);
}
