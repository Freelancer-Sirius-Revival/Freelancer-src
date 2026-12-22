// The client while the player flies: start, frames, cameras, and the pending requests to land or
// jump.
//
// Retail: freelancer.exe, Client\space\space.cpp (class SpaceApp).

#include "SpaceApp.h"
#include "Common/Geometry.h"

#include "GameFlow/CharacterInfoDB.h"
#include "NeuroNet/Chat/ChatInit.h"
#include "Network/LoginMgr.h"
#include "Core/MainCommandHandler.h"
#include "NeuroNet/NNArrivalText.h"
#include "Space/HUD/HUDTarget.h"
#include "Common/CmnMisc.h"
#include "Common/Universe.h"
#include "DACOM/DACOM.h"
#include "Core/Player.h"
#include "Space/Effects/ClientEquipFX.h"
#include "Core/FrameTick.h"
#include "Core/RenderMgr.h"
#include "Core/ClientState.h"
#include "Space/Effects/ClientFuse.h"
#include "Space/Objects/ClientShipGameobj.h"
#include "Space/Objects/ClientObjDB.h"
#include "CockpitLoad.h"
#include "Space/Effects/EffectTypeBucket.h"
#include "Common/Graphics/GameLight.h"
#include "Common/Graphics/FadeToBlack.h"
#include "Core/GameOptions.h"
#include "Interface/EventHandler.h"
#include "Space/HUD/HUD.h"
#include "Space/HUD/HUD_Status.h"
#include "Space/HUD/HUDTargetableObjects.h"
#include "Common/Mouse.h"
#include "GameFlow/GF.h"
#include "Space/Effects/GateTunnel.h"
#include "Space/Effects/JumpEffect.h"
#include "Interface/LoadingScreen.h"
#include "Interface/KeyMap.h"
#include "Common/Audio/ClientSoundArch.h"
#include "NeuroNet/Dialogs/NNExit.h"
#include "NeuroNet/NNModal.h"
#include "PlayerBehavior.h"
#include "PlayerSpawn.h"
#include "Common/Audio/SoundConfig.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/Cameras/GameCam.h"
#include "Letterbox.h"
#include "SceneObjDraw.h"
#include "Space/Environment/StarSphere.h"
#include "Space/Environment/StarSys.h"
#include "Space/Effects/TradeLaneRingRuntime.h"
#include "Interface/Win3D.h"
#include "Interface/Win3DRenderables.h"
#include "Interface/Controls/ButtonMontage.h"
#include "Common/AnimDB.h"
#include "Common/Archetype.h"
#include "Common/IObjInspectImpl.h"
#include "Common/PhySys.h"
#include "DALib/DALib.h"
#include "Core/Globals.h"
#include "Core/FrameTimer.h"
#include "Render/IRenderPipeline.h"
#include "Common/Object.h"
#include "Common/INIReader.h"
#include "Common/PlayerStartStates.h"
#include "Common/DecompExtended.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Network/ServerConnect.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

// Helpers local to this file.
namespace
{
    // [TurretView] suspend_auto_level
    bool s_TurretViewSuspendsAutoLevel = false;

    const DecompExtended::Key SPACE_APP_KEYS[] = {
        DecompExtended::Bool("TurretView", "suspend_auto_level", &s_TurretViewSuspendsAutoLevel,
                           false, DecompExtended::SIDE_CLIENT,
                           "Auto level is off while the turret view is up, so the ship does not "
                           "roll back level under the turning camera; leaving the view restores "
                           "the player's auto level setting."),
    };

    DecompExtended::Registration s_SpaceAppKeysRegistration(SPACE_APP_KEYS);

    ClientState s_SpaceNextState = CLIENT_STATE_STAY;

    // The base of a landing that is over. 0 for none.
    unsigned s_PendingLandBase = 0;

    // The system of a jump that is over. 0 for none.
    unsigned s_PendingJumpSystem = 0;

    // The death camera is slower with a solar this near. In meters and meters per second.
    constexpr float DEATH_CROWDED_RADIUS = 50.0f;
    constexpr float DEATH_CROWDED_MAX_DRIFT_SPEED = 100.0f;
    constexpr float DEATH_OPEN_MAX_DRIFT_SPEED = 200.0f;

    // Null when the class of the player's object does not fit.
    CEqObj* PlayerEqObj(CObject::Class objectClass)
    {
        CBase const* const base = static_cast<IObjInspectImpl*>(GetPlayerObjRW());
        return base != nullptr ? ObjectCast<CEqObj>(base->Cobject(), objectClass) : nullptr;
    }

    // Retail: 0x00543f00
    bool GetDockCameraCsys(IObjRW const* port, int portIndex, Transform* csys)
    {
        char name[0x40];
        sprintf_s(name, "%s%c", "HPDockCam", portIndex + 'A');
        return port->GetHardpoint(name, &csys->translation, &csys->rotation) == 0;
    }
} // namespace

// Gives the view back to the player after a launch, and starts the docking view.
// Retail: 0x0054b230
void CSpaceApp::UpdateSpaceDocking()
{
    if (m_SpaceReady)
    {
        // A script can keep the camera after the launch.
        CEqObj* const eqObj = PlayerEqObj(CObject::CLASS_SHIP);
        if (eqObj != nullptr && !eqObj->IsControlExcluded(CONTROL_EXCLUSION_CINEMATIC))
        {
            m_SpaceReady = false;
            if (!m_ScriptCameraLatch)
                SwitchCameraMode("player", nullptr);
        }
    }
    else if (!m_DockingPending)
    {
        CGameCamera* const cam = GetActiveCamera();
        IObjRW* const watchedObjRW = WatchedObject(cam->GetWatched());
        // Only while the camera watches the player's ship.
        CEqObj* const eqObj = PlayerEqObj(CObject::CLASS_SHIP);
        if (eqObj != nullptr && watchedObjRW == GetPlayerObjRW())
        {
            IObjRW const* port = nullptr;
            int portIndex = 0;
            m_DockingPending = eqObj->GetBehaviorInterface()->GetDockingPort(port, portIndex);
            if (m_DockingPending)
                BeginDocking(eqObj, port, portIndex);
        }
    }

    IObjRW* const playerObjRW = GetPlayerObjRW();
    if (!m_DockingPending || playerObjRW == nullptr)
        return;

    CClientShipGameobj const* const ship = static_cast<CClientShipGameobj const*>(playerObjRW);
    JumpState const dockState = ship->GetJumpState();
    if (m_DockingActive)
    {
        if (dockState == JUMP_STATE_NONE)
        {
            m_DockingActive = false;
            m_DockingPending = false;
        }
    }
    else if (dockState != JUMP_STATE_NONE)
    {
        m_DockingActive = true;
    }
}

void CSpaceApp::BeginDocking(CEqObj* eqObj, IObjRW const* port, int portIndex)
{
    IServer* const server = GetLocalServerInterface();
    if (server != nullptr)
    {
        server->SPRequestInvincibility(static_cast<CSimple*>(eqObj)->GetID(), true,
                                       INVINCIBILITY_DOCKING, GetPlayerConnectionID());
    }
    // Only rings and stations have a docking camera.
    unsigned portType = 0;
    if (port != nullptr)
        port->GetType(portType);
    if ((portType & (OBJ_DOCKING_RING | OBJ_STATION)) != 0)
    {
        Transform dockCsys;
        TransformSetIdentity(dockCsys);
        if (GetDockCameraCsys(port, portIndex, &dockCsys))
        {
            SetDockingCameraTransform(&dockCsys);
        }
    }
    if (GetHUDStatus()->RearView)
        HUDPostCommand(USER_REARVIEW_CAMERA_MODE_OFF, false);
    if (GetHUDStatus()->TurretView)
        HUDPostCommand(USER_AUTO_TURRET, false);
    if (!IsLetterboxVisible())
    {
        SetLetterboxTarget(LETTERBOX_AMOUNT_FULL, LETTERBOX_SLIDE_SPEED);
        SetClientMouseCursorDrawFlag(false);
    }
    eqObj->SetControlExclusion(CONTROL_EXCLUSION_CINEMATIC);
}

CSpaceApp g_SpaceApp;

// Retail: 0x00549300
CSpaceApp::CSpaceApp()
{
    m_CameraReady = false;
    m_ActiveCamera = nullptr;
    m_PlayerLostHandled = false;
    m_LeaveRequested = false;

    ClearPlayerShipWatcher();

    m_DockingPending = false;
    m_DockingActive = false;
    m_SpaceReady = false;
    m_ScriptCameraLatch = false;
    m_InitInProgress = false;
    m_PlayerPreference = SPACE_CAMERA_THIRD_PERSON;
}

// Retail: 0x00548f30
CSpaceApp::~CSpaceApp()
{
}

// Retail: 0x0054bd30
IEnvironment* GetSpaceState()
{
    return &g_SpaceApp;
}

// Retail: 0x004b5010
EnvironmentType CSpaceApp::GetEnvironmentType()
{
    return ENVIRONMENT_SPACE;
}

// Retail: 0x00401e90
void CSpaceApp::PreInit()
{
}

// Retail: 0x0054a540
void CSpaceApp::Resize(int width, int height)
{
    CGameCamera* const active = m_ActiveCamera;
    if (active == nullptr)
        return;
    int viewRect[VIEW_RECT_EDGE_COUNT];
    viewRect[VIEW_RECT_LEFT] = 0;
    viewRect[VIEW_RECT_TOP] = 0;
    viewRect[VIEW_RECT_RIGHT] = width - 1;
    viewRect[VIEW_RECT_BOTTOM] = height - 1;
    active->ApplyViewport(viewRect);
}

// Back to the turret view when that is still on, else to the view of the player.
void CSpaceApp::RestoreViewAfterRear()
{
    if (m_ActiveCamera == &m_RearView)
    {
        CHUD_Status* const status = GetHUDStatus();
        if (status->TurretView)
        {
            if (m_CameraReady)
                SwitchCameraMode("turret", nullptr);
        }
        else if (m_CameraReady)
        {
            SwitchCameraMode("player", nullptr);
        }
    }
    GetHUDStatus()->UpdateSpecialModeCaptions();
}

// False when the event was not used.
// Retail: 0x0054a580
bool CSpaceApp::OnEvent(unsigned msgID)
{
    CHUD_Status* status = nullptr;

    switch (msgID)
    {
    case USER_COCKPIT_CAMERA_MODE:
        // Between first and third person.
        if (HUDIsMousePickBlocked())
            return false;
        if (m_PlayerPreference == SPACE_CAMERA_FIRST_PERSON)
        {
            m_PlayerPreference = SPACE_CAMERA_THIRD_PERSON;
            if (m_CameraReady)
                SwitchCameraMode("third_person", nullptr);
            SetGameSessionFlags(SESSION_FIRST_PERSON, false);
            return true;
        }
        if (m_PlayerPreference == SPACE_CAMERA_THIRD_PERSON)
        {
            m_PlayerPreference = SPACE_CAMERA_FIRST_PERSON;
            if (m_CameraReady)
                SwitchCameraMode("first_person", nullptr);
            SetGameSessionFlags(SESSION_FIRST_PERSON, true);
            return true;
        }
        return true;

    case USER_AUTO_TURRET:
        if (HUDIsMousePickBlocked())
            return false;
        status = GetHUDStatus();
        status->TurretView = !status->TurretView;
        if (GetHUDStatus()->TurretView)
        {
            IBehaviorManager* const manager =
                GetBehaviorManager(GetPlayerObjRW());
            if (manager != nullptr)
                manager->ResetCurrentBehaviorDirection();
            if (s_TurretViewSuspendsAutoLevel)
                SetPlayerAutoLevel(false);
            if (m_CameraReady)
                SwitchCameraMode("turret", nullptr);
        }
        else
        {
            if (s_TurretViewSuspendsAutoLevel)
                SetPlayerAutoLevel(PlayerStart::g_AutoLevel);
            HUDPostCommand(USER_LOOK_ROTATE_CAMERA_RESET, false);
            if (m_CameraReady)
                SwitchCameraMode("player", nullptr);
        }
        GetHUDStatus()->UpdateSpecialModeCaptions();
        return true;

    case USER_REARVIEW_CAMERA_MODE:
        // The rear view is on while the key is down. While the HUD takes no mouse pick, the view
        // can only be turned off.
        if (HUDIsMousePickBlocked() && !GetHUDStatus()->RearView)
            return false;
        GetHUDStatus()->RearView = HUDCommandRecord()->KeyDown;
        if (GetHUDStatus()->RearView)
        {
            if (m_CameraReady)
                SwitchCameraMode("rearview", nullptr);
            GetHUDStatus()->UpdateSpecialModeCaptions();
            return true;
        }
        RestoreViewAfterRear();
        return true;

    case USER_REARVIEW_CAMERA_MODE_OFF:
        GetHUDStatus()->RearView = false;
        RestoreViewAfterRear();
        return true;

    case USER_CANCEL:
        return SkipToDockTarget();

    default:
        return false;
    }
}

// In single player Cancel ends the docking at once.
bool CSpaceApp::SkipToDockTarget()
{
    if (!SinglePlayer())
        return false;
    if (!m_DockingPending)
        return false;
    CEqObj* const eqObj = PlayerEqObj(CObject::CLASS_SHIP);
    if (eqObj == nullptr)
        return false;
    IBehaviorManager* const manager = eqObj->GetBehaviorInterface();
    if (manager == nullptr)
        return false;
    IObjRW const* port = nullptr;
    int portIndex = -1;
    manager->GetDockingPort(port, portIndex);
    if (port == nullptr)
        return false;
    unsigned dockTarget = 0;
    port->GetDockTarget(dockTarget);
    if (dockTarget == 0)
        return false;
    const unsigned connection = GetPlayerConnectionID();
    GetLocalServerInterface()->Dock(dockTarget, connection);
    return true;
}

// Retail: 0x00549830
void CSpaceApp::LoadCamerasINI()
{
    INIReader reader;
    if (!reader.Open(GetFullFilename("cameras.ini"), false))
        return;

    while (reader.ReadHeader())
    {
        CSpaceCamera* camera = nullptr;
        if (reader.IsHeader("WinCamera"))
            camera = Win3DGetCamera();
        else if (reader.IsHeader("CockpitCamera"))
            camera = &m_FirstPerson;
        else if (reader.IsHeader("ThirdPersonCamera"))
            camera = &m_ThirdPerson;
        else if (reader.IsHeader("TurretCamera"))
            camera = SpaceCameraOf(&m_Turret);
        else if (reader.IsHeader("RearViewCamera"))
            camera = SpaceCameraOf(&m_RearView);
        else if (reader.IsHeader("DeathCamera"))
            camera = SpaceCameraOf(&m_Death);
        else
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Unknown camera type? (%s)",
                  __FILE__, __LINE__,
                  reader.GetHeaderPtr());
            continue;
        }

        while (reader.ReadValue())
        {
            const char* const name = reader.GetNamePtr();
            const char* const value = reader.GetValueString();
            if (!AsCamera(camera)->SetProperty(name, value))
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: [%s] unknown property '%s = %s'",
                      __FILE__, __LINE__,
                      reader.GetHeaderPtr(), name, value);
            }
        }
    }
}

// Starts at the camera that is also the sound listener.
// Retail: 0x0054b900
void CSpaceApp::ArmDeathCamera()
{
    CDeathCamera* const death = &g_SpaceApp.m_Death;

    ISpatialPartition* const bucket =
        GetClientObjDB()->GetBucket(OBJ_SOLAR_NO_WAYPOINT_MASK);
    bool crowded = false;
    if (bucket != nullptr)
    {
        Geometry::Sphere query;
        const Vector* const cameraPos = AsCamera(g_SpaceApp.m_ActiveCamera)->GetPosition();
        query.center = *cameraPos;
        query.radius = DEATH_CROWDED_RADIUS;
        SpatialQueryResult result;
        result.Capacity = _countof(result.Items);
        result.Count = 0;
        if (SpatialFill(bucket, &query, &result) != 0)
        {
            if (GetHUDStatus()->RearView)
                HUDPostCommand(USER_REARVIEW_CAMERA_MODE_OFF, false);
            if (GetHUDStatus()->TurretView)
                HUDPostCommand(USER_AUTO_TURRET, false);
            death->MaxDriftSpeed = DEATH_CROWDED_MAX_DRIFT_SPEED;
            crowded = true;
        }
        else
        {
            if (GetHUDStatus()->RearView)
                HUDPostCommand(USER_REARVIEW_CAMERA_MODE_OFF, false);
        }
    }
    if (!crowded)
        death->MaxDriftSpeed = DEATH_OPEN_MAX_DRIFT_SPEED;

    death->DriftDamping = 0.5f;
    if (g_SpaceApp.m_ActiveCamera == &g_SpaceApp.m_FirstPerson)
        SwitchCameraMode("third_person", GetPlayerObjRW());

    CSpaceCamera* const listener = static_cast<CSpaceCamera*>(GetClientSoundListenerObject());
    const Transform listenerXform = AsCamera(listener)->GetTransform();
    CSpaceCamera* const deathBase = death;
    deathBase->MarkViewDirty();
    deathBase->WorldXform.rotation = listenerXform.rotation;
    deathBase->WorldXform.translation = listenerXform.translation;
    death->ShakeOrientation = listenerXform.rotation;
    death->DriftPosition = listenerXform.translation;
    death->RestartShake();
    death->DriftSpeed = 1.0f;

    CEqObj* const eqObj = PlayerEqObj(CObject::CLASS_EQ_OBJ);
    if (eqObj != nullptr && !eqObj->IsControlExcluded(CONTROL_EXCLUSION_FLIGHT))
        eqObj->SetControlExclusion(CONTROL_EXCLUSION_FLIGHT);

    SwitchCameraMode("death", GetPlayerObjRW());
}

// Retail: 0x0054bb50
void CSpaceApp::SetStaticCameraTransform(const Transform* csys)
{
    // Stored also without a running space client.
    CSpaceCamera* const staticObject = &g_SpaceApp.m_Static;
    staticObject->MarkViewDirty();
    staticObject->WorldXform.rotation = csys->rotation;
    staticObject->WorldXform.translation = csys->translation;

    if (g_SpaceApp.m_CameraReady)
        SwitchCameraMode("static", nullptr);
}

// Retail: 0x00548ef0
void SetPendingLandBase(unsigned const* baseID)
{
    s_PendingLandBase = *baseID;
}

// Retail: 0x0054bc60
void EnterBaseFromDock(unsigned const* baseID)
{
    SetPlayerBaseID(*baseID);
    SetPlayerLocationID(0);
    s_SpaceNextState = CLIENT_STATE_DOCKED;
}

// Retail: 0x00548ed0
void SetPendingJumpSystem(unsigned const* systemID)
{
    s_PendingJumpSystem = *systemID;
}

// Helpers local to this file.
namespace
{
    // A jump comes first. A landing then waits for a later frame.
    // Retail: 0x0054a940
    void ProcessPendingSystemSwitch()
    {
        if (s_PendingJumpSystem != 0)
        {
            // The destination of the gate is missing in the client's data. The player leaves
            // space as if the server did not answer.
            if (Universe::GetSystem(s_PendingJumpSystem) == nullptr)
            {
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: jump to system %u, which this client does not have; "
                      "leaving space\n",
                      __FILE__, __LINE__, s_PendingJumpSystem);
                if (SinglePlayer())
                    SetClientQuitRequested(true);
                else
                    g_ServerDisconnected = true;
                s_PendingJumpSystem = 0;
                return;
            }

            IObjRW* const playerRW = GetPlayerObjRW();
            CObject* object = nullptr;
            if (playerRW != nullptr)
            {
                CObject* const candidate = static_cast<CClientGameobj*>(playerRW)->GetObject();
                if (candidate != nullptr &&
                    IsObjectClass(candidate, CObject::CLASS_OBJECT))
                {
                    object = candidate;
                }
            }

            // The server removed the ship in the same frame.
            if (object == nullptr)
            {
                g_Fdump(FDUMP_WARNING,
                      "%s(%d) : *** WARNING: jump to system %u without a ship of the player; "
                      "ignored\n",
                      __FILE__, __LINE__, s_PendingJumpSystem);
                s_PendingJumpSystem = 0;
                return;
            }

            RefreshLoadingProgress();

            PhySys::CreateParms parms;
            parms.Mass = object->GetMass();
            parms.InertiaSet = 1;

            Vector inertia;
            if (object->BodyPtr != nullptr)
            {
                inertia = PhySys::GetMomentOfInertia(object);
            }
            else
            {
                inertia = {0.0f, 0.0f, 0.0f};
            }
            parms.Inertia = inertia;

            parms.EnableCollisions = PhySys::GetCollisionState(object) ? 1 : 0;
            Vector angularDamping = parms.AngularDamping;
            PhySys::GetDamping(object, parms.LinearDamping, angularDamping);
            parms.AngularDamping = angularDamping;
            strcpy(parms.Name, PhySys::GetCollisionGroup(object));

            object->UnmakePhysical();
            StarSysLeave(playerRW);
            SetPlayerStarSystemID(s_PendingJumpSystem);
            StarSysEnter(s_PendingJumpSystem);

            parms.SystemID = s_PendingJumpSystem;
            object->RemakePhysical(parms, 0.0f);

            IServer* const server = GetLocalServerInterface();
            if (server != nullptr)
                server->SystemSwitchOutComplete(GetPlayerShipID(), GetPlayerConnectionID());

            s_PendingJumpSystem = 0;
            return;
        }

        if (s_PendingLandBase == 0)
            return;

        SetPlayerBaseID(s_PendingLandBase);
        SetPlayerLocationID(0);
        s_SpaceNextState = CLIENT_STATE_BASE;
        s_PendingLandBase = 0;
    }

    // Needed before the client enters the system.
    bool LoadSpaceSceneSlice()
    {
        JumpEffectINILoad();
        LoadSolarStarArchINI();
        RefreshLoadingProgress();
        return true;
    }
} // namespace

// Types and helpers local to this file.
namespace
{
    struct ScopedFlag
    {
        explicit ScopedFlag(bool* flag)
            : Flag(flag)
        {
            *Flag = true;
        }

        // Retail: 0x0054aeb0
        ~ScopedFlag()
        {
            *Flag = false;
        }

        ScopedFlag(ScopedFlag const&) = delete;
        ScopedFlag& operator=(ScopedFlag const&) = delete;

        bool* Flag;
    };

    // The server did not answer: single player quits, multiplayer disconnects.
    void QuitOrDisconnect()
    {
        if (SinglePlayer())
            SetClientQuitRequested(true);
        else
            g_ServerDisconnected = true;
    }
} // namespace

// Creates the ship once the server has answered, then waits for its launch. A missing answer
// quits the game or disconnects, but the result is true then, too.
// Retail: 0x0054ab40
bool CSpaceApp::Init(int)
{
    // Cleared at every exit, also by an exception.
    ScopedFlag initInProgress(&m_InitInProgress);

    LoadingScreenStart();
    NNSystemInit(true);
    RefreshLoadingProgress();

    m_CameraReady = true;
    RegisterAcceleratorGroup("IDR_SPACE");

    GetLocalServerInterface()->RequestCreateShip(GetPlayerConnectionID());

    ClearPlayerCreateShipResponse();
    WaitForServerResponse(GetPlayerCreateShipAnsweredByte(), 5.0f, 60.0f);

    if (!*GetPlayerCreateShipAnsweredByte())
    {
        QuitOrDisconnect();
        s_SpaceNextState = CLIENT_STATE_STAY;
        return true;
    }

    // Without the archetype of the ship in the client's data the player leaves space as if the
    // server did not answer.
    if (Archetype::GetShip(GetPlayerShipArchetypeID()) == nullptr)
    {
        QuitOrDisconnect();
        s_SpaceNextState = CLIENT_STATE_STAY;
        return true;
    }

    // The same for the system, which a base of universe.ini can name wrongly.
    if (Universe::GetSystem(GetPlayerStarSystemID()) == nullptr)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: launch into system %u, which this client does not have; "
              "leaving space\n",
              __FILE__, __LINE__, GetPlayerStarSystemID());
        QuitOrDisconnect();
        s_SpaceNextState = CLIENT_STATE_STAY;
        return true;
    }

    RefreshLoadingProgress();
    LoadSpaceSceneSlice();

    {
        char lightAnimPath[MAX_PATH];
        GetFileSysPath(lightAnimPath, "fx\\lightanim.ini", nullptr);
        LightAnimationLoad(lightAnimPath);
    }
    ClientFuseDB::LoadAll();
    {
        char gateTunnelPath[MAX_PATH];
        GetFileSysPath(gateTunnelPath, g_Display.GateTunnels.Text, nullptr);
        CGateTunnel::LoadINI(gateTunnelPath);
    }
    PreloadClientSoundArchesByCategory(1);

    RefreshLoadingProgress();
    StarSysEnter(GetPlayerStarSystemID());
    RefreshLoadingProgress();

    SpawnPlayerShip();

    RefreshLoadingProgress();
    GetLocalServerInterface()->Update();
    RefreshLoadingProgress();

    InitPlayerCockpitSlice();

    m_DockingPending = false;
    RefreshLoadingProgress();
    InstallCamera(nullptr, false);
    ResetCameraShakeAmount();
    RefreshLoadingProgress();

    LoadCamerasINI();
    RefreshLoadingProgress();

    FadeIn(true);

    m_PlayerLostHandled = false;
    m_LeaveRequested = false;

    {
        const unsigned eventIDs[] = {USER_NEXT_OBJECT, USER_PREV_OBJECT, USER_CANCEL,
                                     USER_COCKPIT_CAMERA_MODE, USER_REARVIEW_CAMERA_MODE_OFF,
                                     USER_REARVIEW_CAMERA_MODE, USER_AUTO_TURRET};
        for (int index = 0; index < (int)_countof(eventIDs); ++index)
            RegisterEvent(eventIDs[index]);
    }

    RefreshLoadingProgress();
    NNArrivalTextShowSystemNow();

    // Otherwise the last choice of the player stays.
    m_SpaceReady = true;
    if (TestGameSessionFlags(SESSION_FIRST_PERSON))
        m_PlayerPreference = SPACE_CAMERA_FIRST_PERSON;

    if (m_ActiveCamera == nullptr)
        SwitchCameraMode("player", nullptr);

    WaitForServerResponse(GetPlayerLaunchAcknowledgedByte(), 5.0f, 60.0f);
    if (!*GetPlayerLaunchAcknowledgedByte())
        QuitOrDisconnect();

    // Single player shows the chat only when it is allowed there.
    s_SpaceNextState = CLIENT_STATE_STAY;
    if (ChatWindowAllowed())
        ChatShowMsgWin(true);

    RefreshLoadingProgress();
    return s_SpaceNextState == CLIENT_STATE_STAY;
}

// Objects move before the camera follows the player.
void CSpaceApp::UpdateSpaceSimulation(float deltaSeconds)
{
    s_SpaceNextState = CLIENT_STATE_STAY;
    ClientObjDB_UpdateAll(deltaSeconds);
    AnimDB::Update(deltaSeconds);
    PhySys::Update(StarSysGetActiveSystemID(), deltaSeconds);
    // The client moves beams after the physics.
    ClientObjDB_MoveBeams(deltaSeconds);
    ClientObjDB_ProcessCollisions();

    TradeLaneDetachTick(deltaSeconds);
    if (GetGameOption(GAME_OPT_LIGHTING) != 0)
    {
        GameLightTickAll(deltaSeconds);
        LightGridRebuild();
    }

    UpdateSpaceDocking();
    CGameCamera* const camera = GetActiveCamera();
    if (camera != nullptr)
        camera->Update(deltaSeconds);

    StarSysUpdate(deltaSeconds);
    TickMaterialAnimationPlayback(deltaSeconds);
}

// Mouse flight reads the cursor after the physics, for the next frame.
void CSpaceApp::DrawSpaceFrame(float deltaSeconds)
{
    Win3DImmedBatchReset();
    ButtonMontageEnsure();
    UpdateMouseFlightDirection();
    HUDTargetableObjectsHideAlertsInLetterbox();

    CGameCamera* const camera = GetActiveCamera();
    if (camera != nullptr)
    {
        camera->BeginFrame();
        camera->DrawScene(SCENE_LAYER_ALL, 0);
    }

    Win3DImmedBatchFlushAll();
    NNMontageFlushButtons();
    UIOverlayPrepPipeline();
    Win3DDrawAll();

    if (deltaSeconds > 0.0f && !IsClientServerTickPaused())
    {
        CSpaceCamera* const fadeCamera = GetActiveCamera();
        UpdateFade(deltaSeconds);
        DrawFade(AsCamera(fadeCamera));
    }
}

// Back to the view of the player, or the message that his ship is lost.
void CSpaceApp::HandleFinishedCamera()
{
    CGameCamera* const camera = GetActiveCamera();
    if (camera == nullptr || !camera->IsFinished())
        return;

    IObjRW* const player = GetPlayerObjRW();
    if (player != nullptr)
    {
        SwitchCameraMode("player", player);
        m_ScriptCameraLatch = false;
    }
    else if (!m_PlayerLostHandled)
    {
        NNExitPostShipLostMessage();
        m_PlayerLostHandled = true;
    }
}

// A pause in single player stops the simulation, but not the sound and the menu.
// Retail: 0x0054b000
ClientState CSpaceApp::Update(float deltaSeconds)
{
    if (GetActiveCamera() == nullptr)
        return CLIENT_STATE_MENU;

    if (!ShouldSkipLocalServerTick())
        UpdateSpaceSimulation(deltaSeconds);

    SetClientAudioMode(GetActiveCamera()->GetSoundMode());
    TickClientSoundMixer(GetActiveCamera(), deltaSeconds);

    bool const sceneBegun = BeginClientRenderFrame();
    if (sceneBegun)
    {
        DrawSpaceFrame(deltaSeconds);
        EndClientRenderScene();
    }

    // After the drawing, also when nothing was drawn. The menu can have changed the pause.
    ClientObjDB_Reap();
    if (!ShouldSkipLocalServerTick())
        ClientObjDB_UpdateRemotePhysics(deltaSeconds);
    ProcessPendingSystemSwitch();

    IObjRW* const player = GetPlayerObjRW();
    if (player != nullptr)
    {
        SetPlayerLastPosition(&player->GetPosition().x);
        SetPlayerLastOrientation(&player->GetTransform().rotation.e[0][0]);
    }

    HandleFinishedCamera();
    if (m_LeaveRequested)
        s_SpaceNextState = CLIENT_STATE_MENU;

    if (sceneBegun)
        PresentClientRenderFrame();
    CLoadingScreen::Reset();
    return s_SpaceNextState;
}

// The cameras and the system go before the resources of the scene.
// Retail: 0x0054aec0
void CSpaceApp::Destroy()
{
    UnregisterAcceleratorGroup("IDR_SPACE");

    UnregisterAllEvents();

    ResetEngineInstanceCache();

    CharacterInfoDB::ResetScripts();

    InstallCamera(nullptr, false);

    ReleaseCameraParts();

    HUDElementListShutdown();

    m_SpaceReady = false;
    m_ScriptCameraLatch = false;
    m_DockingPending = false;
    g_NNScreenUp = false;
    m_DockingActive = false;

    CEqObj* const eqObj = PlayerEqObj(CObject::CLASS_SHIP);
    if (eqObj != nullptr && eqObj->IsControlExcluded(CONTROL_EXCLUSION_ALL))
        eqObj->SetControlExclusion(CONTROL_EXCLUSION_NONE);

    m_CameraReady = false;

    StarSysLeave(nullptr);

    MouseSetCursor("Arrow", true);

    CObject::ShrinkHeaps();

    SpaceDrawQueueRelease();

    ClientFuseDB::Clear();

    JumpEffectDescsClear();

    ClearSolarStarArchShapes();

    GateTunnelsClear();

    EffectTypeListKillAll();

    LightGridReset();
    CGameLight::ReleaseAll();

    GameLightHeapShrink();
    LightAnimationFreeAll();

    StopAllClientSounds();
    UnloadClientSoundArchesByCategory(1);

    NNSystemShutdown();
}

// Retail: 0x0054ab20
void CSpaceApp::Shutdown()
{
    StarSysLeaveWithoutPlayer();
    Destroy();
    CObject::ShrinkHeaps();
    SpaceDrawQueueRelease();
}
