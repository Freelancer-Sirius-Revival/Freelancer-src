// SpaceApp, the in-flight client state: init, per-frame update, camera ini load, death and
// static camera arming, and the pending land / jump requests.
//
// The class is declared in SpaceApp.h, together with the free functions.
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
    // The turret view switches the ship's auto level off while it is up ([TurretView]
    // suspend_auto_level).
    bool s_TurretViewSuspendsAutoLevel = false;

    const DecompExtended::Key SPACE_APP_KEYS[] = {
        DecompExtended::Bool("TurretView", "suspend_auto_level", &s_TurretViewSuspendsAutoLevel,
                           false, DecompExtended::SIDE_CLIENT,
                           "Auto level is off while the turret view is up, so the ship does not "
                           "roll back level under the turning camera; leaving the view restores "
                           "the player's auto level setting."),
    };

    DecompExtended::Registration s_SpaceAppKeysRegistration(SPACE_APP_KEYS);

    // Landing and jump callbacks can request a state change during the simulation.
    ClientState s_SpaceNextState = CLIENT_STATE_STAY;

    // The base a landing ship asked for (SetPendingLandBase). ProcessPendingSystemSwitch reads
    // it (the base recorded, the location cleared, next state CLIENT_STATE_BASE, then zeroed).
    unsigned s_PendingLandBase = 0;

    // The system a jumping ship asked for and a flag beside it (SetPendingJumpSystem).
    // ProcessPendingSystemSwitch consumes the system and zeroes both; nothing reads
    // s_PendingJumpFlag (two writers only).
    unsigned s_PendingJumpSystem = 0;
    unsigned s_PendingJumpFlag = 0;

    // The radius around the camera in which a solar makes the death camera's surroundings
    // crowded: its drift is then limited to DEATH_CROWDED_MAX_DRIFT_SPEED, else
    // DEATH_OPEN_MAX_DRIFT_SPEED.
    constexpr float DEATH_CROWDED_RADIUS = 50.0f;
    constexpr float DEATH_CROWDED_MAX_DRIFT_SPEED = 100.0f;
    constexpr float DEATH_OPEN_MAX_DRIFT_SPEED = 200.0f;

    // Docking requires a ship. Shutdown also accepts other equipment-bearing objects.
    CEqObj* PlayerEqObj(CObject::Class objectClass)
    {
        CBase const* const base = static_cast<IObjInspectImpl*>(GetPlayerObjRW());
        return base != nullptr ? ObjectCast<CEqObj>(base->Cobject(), objectClass) : nullptr;
    }

    // The docking port's camera hardpoint "HPDockCam" + ('A' + portIndex), read through the
    // port's GetHardpoint; true when that answers 0.
    // Retail: 0x00543f00
    bool GetDockCameraCsys(IObjRW const* port, int portIndex, Transform* csys)
    {
        char name[0x40];
        sprintf_s(name, "%s%c", "HPDockCam", portIndex + 'A');
        return port->GetHardpoint(name, &csys->translation, &csys->rotation) == 0;
    }
} // namespace

// Restore the player view after launch and take control when docking starts.
// Retail: 0x0054b230
void CSpaceApp::UpdateSpaceDocking()
{
    if (m_SpaceReady != 0)
    {
        // A script can retain the camera after the launch cinematic ends.
        CEqObj* const eqObj = PlayerEqObj(CObject::CLASS_SHIP);
        if (eqObj != nullptr && !eqObj->IsControlExcluded(CONTROL_EXCLUSION_CINEMATIC))
        {
            m_SpaceReady = 0;
            if (m_ScriptCameraLatch == 0)
                SwitchCameraMode("player", nullptr);
        }
    }
    else if (m_DockingPending == 0)
    {
        // The object the active camera watches; null when nothing is watched.
        CGameCamera* const cam = GetActiveCamera();
        IObjRW* const watchedObjRW = WatchedObject(cam->GetWatched());
        // The camera must be watching exactly the player's ship.
        CEqObj* const eqObj = PlayerEqObj(CObject::CLASS_SHIP);
        if (eqObj != nullptr && watchedObjRW == GetPlayerObjRW())
        {
            IObjRW const* port = nullptr;
            int portIndex = 0;
            m_DockingPending = (char)(
                eqObj->GetBehaviorInterface()->GetDockingPort(port, portIndex) ? 1 : 0);
            if (m_DockingPending != 0)
            {
                // With the server connection shut down there is no one to tell.
                IServer* const server = GetLocalServerInterface();
                if (server != nullptr)
                {
                    server->SPRequestInvincibility(static_cast<CSimple*>(eqObj)->GetID(), true,
                                                   INVINCIBILITY_DOCKING, GetPlayerConnectionID());
                }
                // The port's type (skipped without a port) tested for a docking ring or station.
                unsigned portType = 0;
                if (port != nullptr)
                    port->GetType(portType);
                if ((portType & (OBJ_DOCKING_RING | OBJ_STATION)) != 0)
                {
                    Transform dockCsys;
                    TransformSetIdentity(dockCsys);
                    if (GetDockCameraCsys(port, portIndex, &dockCsys))
                    {
                        // The docking camera takes the port's camera hardpoint.
                        SetDockingCameraTransform(&dockCsys);
                    }
                }
                // HUD_Status is not null-tested.
                if (GetHUDStatus()->RearView == 1)
                    HUDPostCommand(USER_REARVIEW_CAMERA_MODE_OFF, 0);
                if (GetHUDStatus()->TurretView == 1)
                    HUDPostCommand(USER_AUTO_TURRET, 0);
                if (!IsLetterboxVisible())
                {
                    SetLetterboxTarget(LETTERBOX_AMOUNT_FULL, LETTERBOX_SLIDE_SPEED);
                    SetClientMouseCursorDrawFlag(0);
                }
                eqObj->SetControlExclusion(CONTROL_EXCLUSION_CINEMATIC);
            }
        }
    }

    // While docking with a player object, the ship Gameobj's jump state steers m_DockingActive:
    // raised once the state leaves JUMP_STATE_NONE, and when it is back at JUMP_STATE_NONE with
    // m_DockingActive raised both bytes drop.
    IObjRW* const playerObjRW = GetPlayerObjRW();
    if (m_DockingPending == 0 || playerObjRW == nullptr)
        return;

    CClientShipGameobj const* const ship = static_cast<CClientShipGameobj const*>(playerObjRW);
    int const dockState = ship->GetJumpState();
    if (m_DockingActive != 0)
    {
        if (dockState == JUMP_STATE_NONE)
        {
            m_DockingActive = 0;
            m_DockingPending = 0;
        }
    }
    else if (dockState != JUMP_STATE_NONE)
    {
        m_DockingActive = 1;
    }
}

// The in-flight client state, a global with a constructor and a destructor.
CSpaceApp g_SpaceApp;

// Retail: 0x00549300
CSpaceApp::CSpaceApp()
{
    // The CEventHandler base is constructed before this body.

    // The eight cameras, in this order.
    m_FirstPerson.Construct();
    m_ThirdPerson.Construct();
    m_Turret.Construct();
    m_RearView.Construct();
    m_Death.Construct();
    m_Script.Construct();
    StaticCameraConstruct(&m_Static);
    m_Docking.Construct();

    m_CameraReady = 0;
    m_ActiveCamera = nullptr;
    m_PlayerLostHandled = 0;
    m_LeaveRequested = 0;

    // The player ship watcher unhooked when it holds something.
    ClearPlayerShipWatcher();

    m_DockingPending = 0;
    m_DockingActive = 0;
    m_SpaceReady = 0;
    m_ScriptCameraLatch = 0;
    m_InitInProgress = 0;
    m_PlayerPreference = SPACE_CAMERA_THIRD_PERSON;
}

// Retail: 0x00548f30
CSpaceApp::~CSpaceApp()
{
    // Member destruction runs m_Docking, m_Static, m_Script, m_Death, m_RearView, m_Turret,
    // m_ThirdPerson, m_FirstPerson, then the CEventHandler base. Each HUD camera destroys its
    // CEventHandler base before CGameCamera's watcher.
}

// Retail: 0x0054bd30
IEnvironment* GetSpaceState()
{
    return &g_SpaceApp;
}

// OnKeyMessage, OnMouseMove, OnMouseButton and OnMouseWheel: vestigial pre-DirectInput
// window-message handlers that build an input event and offer it to the active camera and the
// watched gameobj. Nothing calls the IInputEvent window-message handlers on any IEnvironment
// state; these overrides return false.
// Retail: 0x0054a0e0
bool CSpaceApp::OnKeyMessage(unsigned param1, unsigned message, unsigned wParam, unsigned lParam)
{
    (void)param1;
    (void)message;
    (void)wParam;
    (void)lParam;
    return false;
}

// Returns false.
// Retail: 0x004b50e0
bool CSpaceApp::Slot01(unsigned param1, unsigned param2, unsigned param3)
{
    (void)param1;
    (void)param2;
    (void)param3;
    return false;
}

// Retail: 0x0054a210
bool CSpaceApp::OnMouseMove(unsigned param1, unsigned wParam, unsigned long packed)
{
    (void)param1;
    (void)wParam;
    (void)packed;
    return false;
}

// Retail: 0x0054a2e0
bool CSpaceApp::OnMouseButton(unsigned param1, unsigned message, unsigned wParam,
                              unsigned long packed)
{
    (void)param1;
    (void)message;
    (void)wParam;
    (void)packed;
    return false;
}

// Retail: 0x0054a450
bool CSpaceApp::OnMouseWheel(unsigned param1, unsigned wParam, unsigned packed)
{
    (void)param1;
    (void)wParam;
    (void)packed;
    return false;
}

// Empty.
// Retail: 0x00401e90
void CSpaceApp::Slot05()
{
}

// Empty.
// Retail: 0x0053e4a0
void CSpaceApp::Slot06(unsigned param1)
{
    (void)param1;
}

// Environment type ENVIRONMENT_SPACE.
// Retail: 0x004b5010
int CSpaceApp::GetEnvironmentType()
{
    return ENVIRONMENT_SPACE;
}

// Empty (InitializeEngine calls it).
// Retail: 0x00401e90
void CSpaceApp::PreInit()
{
}

// Empty (one case of the client state machine calls it).
// Retail: 0x00401e90
void CSpaceApp::OnEntryAnnounced()
{
}

// With an active camera: a local rectangle {0, 0, width - 1, height - 1} handed to the
// camera's ApplyViewport. No active camera: nothing.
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

// The two-way tail of OnEvent's rear-view release: back to "turret" when the turret view is
// still up, else to "player" -- each only when m_CameraReady is up -- then
// CHUD_Status::UpdateSpecialModeCaptions.
void CSpaceApp::RestoreViewAfterRear()
{
    CHUD_Status* const status = GetHUDStatus();
    if (status->TurretView != 0)
    {
        if (m_CameraReady != 0)
            SwitchCameraMode("turret", nullptr);
    }
    else if (m_CameraReady != 0)
    {
        SwitchCameraMode("player", nullptr);
    }
    GetHUDStatus()->UpdateSpecialModeCaptions();
}

// Handle view changes. In single player, Cancel can skip directly to the dock target.
// Retail: 0x0054a580
bool CSpaceApp::OnEvent(unsigned msgID)
{
    // Handled ids: the five cases below; every other id answers false.
    CHUD_Status* status = nullptr;

    switch (msgID)
    {
    case USER_COCKPIT_CAMERA_MODE:
        // The first/third-person toggle, refused while the mouse pick is blocked.
        if (HUDIsMousePickBlocked())
            return false;
        if (m_PlayerPreference == SPACE_CAMERA_FIRST_PERSON)
        {
            m_PlayerPreference = SPACE_CAMERA_THIRD_PERSON;
            if (m_CameraReady != 0)
                SwitchCameraMode("third_person", nullptr);
            SetGameSessionFlags(SESSION_FIRST_PERSON, false);
            return true;
        }
        if (m_PlayerPreference == SPACE_CAMERA_THIRD_PERSON)
        {
            m_PlayerPreference = SPACE_CAMERA_FIRST_PERSON;
            if (m_CameraReady != 0)
                SwitchCameraMode("first_person", nullptr);
            SetGameSessionFlags(SESSION_FIRST_PERSON, true);
            return true;
        }
        // Any other preference -- consumed, nothing done.
        return true;

    case USER_AUTO_TURRET:
        // The turret view toggle, refused while the mouse pick is blocked.
        if (HUDIsMousePickBlocked())
            return false;
        status = GetHUDStatus();
        status->TurretView = status->TurretView == 0 ? 1 : 0;
        if (GetHUDStatus()->TurretView != 0)
        {
            // The player's behaviour manager drops its steering direction.
            IBehaviorManager* const manager =
                GetBehaviorManager(GetPlayerObjRW());
            if (manager != nullptr)
                manager->ResetCurrentBehaviorDirection();
            if (s_TurretViewSuspendsAutoLevel)
                SetPlayerAutoLevel(false);
            if (m_CameraReady != 0)
                SwitchCameraMode("turret", nullptr);
        }
        else
        {
            if (s_TurretViewSuspendsAutoLevel)
                SetPlayerAutoLevel(PlayerStart::g_AutoLevel);
            // The look-rotate camera reset, then "player".
            HUDPostCommand(USER_LOOK_ROTATE_CAMERA_RESET, 0);
            if (m_CameraReady != 0)
                SwitchCameraMode("player", nullptr);
        }
        GetHUDStatus()->UpdateSpecialModeCaptions();
        return true;

    case USER_REARVIEW_CAMERA_MODE:
        // The rear view follows the key (the command record's key-down byte). With the mouse
        // pick blocked only a rear view already up gets through (to be released).
        if (HUDIsMousePickBlocked() && GetHUDStatus()->RearView == 0)
            return false;
        GetHUDStatus()->RearView = HUDCommandRecord()->KeyDown != 0 ? 1 : 0;
        if (GetHUDStatus()->RearView != 0)
        {
            if (m_CameraReady != 0)
                SwitchCameraMode("rearview", nullptr);
            GetHUDStatus()->UpdateSpecialModeCaptions();
            return true;
        }
        // Released -- only when the rear-view camera is the active one
        // does the view go back.
        if (m_ActiveCamera != &m_RearView)
        {
            GetHUDStatus()->UpdateSpecialModeCaptions();
            return true;
        }
        RestoreViewAfterRear();
        return true;

    case USER_REARVIEW_CAMERA_MODE_OFF:
        // Rear view off; the same tail as USER_REARVIEW_CAMERA_MODE's release.
        GetHUDStatus()->RearView = 0;
        if (m_ActiveCamera != &m_RearView)
        {
            GetHUDStatus()->UpdateSpecialModeCaptions();
            return true;
        }
        RestoreViewAfterRear();
        return true;

    case USER_CANCEL:
    {
        // Single player only, while docking: the player ship's docking port (the answer of
        // GetDockingPort unread), that port's dock target, and when it names one IServer::Dock.
        if (!SinglePlayer())
            return false;
        if (m_DockingPending == 0)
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

    default:
        return false;
    }
}

// Retail: 0x00549830
void CSpaceApp::LoadCamerasINI()
{
    INIReader reader;
    if (!reader.Open(GetFullFilename("cameras.ini"), false))
        return;

    while (reader.ReadHeader())
    {
        // [WinCamera] is the Win3D camera; the rest are the controller's own.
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

        // Every entry to the camera's SetProperty.
        while (reader.ReadValue())
        {
            const char* const name = reader.GetNamePtr();
            const char* const value = reader.GetValueString();
            if ((unsigned char)AsCamera(camera)->SetProperty(name, value) == 0)
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: [%s] unknown property '%s = %s'",
                      __FILE__, __LINE__,
                      reader.GetHeaderPtr(), name, value);
            }
        }
    }
}

// Start the death camera at the listener and limit drift near solar objects.
// Retail: 0x0054b900
void CSpaceApp::ArmDeathCamera()
{
    // The death camera is g_SpaceApp's m_Death.
    CDeathCamera* const death = &g_SpaceApp.m_Death;

    // The client ObjDB's spatial bucket for OBJ_SOLAR_NO_WAYPOINT_MASK.
    ISpatialPartition* const bucket =
        GetClientObjDB()->GetBucket(OBJ_SOLAR_NO_WAYPOINT_MASK);
    bool crowded = false;
    if (bucket != nullptr)
    {
        // Everything within DEATH_CROWDED_RADIUS of the active camera's position.
        Geometry::Sphere query;
        const Vector* const cameraPos = AsCamera(g_SpaceApp.m_ActiveCamera)->GetPosition();
        query.center = *cameraPos;
        query.radius = DEATH_CROWDED_RADIUS;
        SpatialQueryResult result;
        result.Capacity = _countof(result.Items);
        result.Count = 0;
        if (SpatialFill(bucket, &query, &result) != 0)
        {
            // Something close -- the rear view and the turret view closed when up, and the
            // drift limited.
            if (GetHUDStatus()->RearView == 1)
                HUDPostCommand(USER_REARVIEW_CAMERA_MODE_OFF, 0);
            if (GetHUDStatus()->TurretView == 1)
                HUDPostCommand(USER_AUTO_TURRET, 0);
            death->MaxDriftSpeed = DEATH_CROWDED_MAX_DRIFT_SPEED;
            crowded = true;
        }
        else
        {
            // Nothing close -- only the rear view is closed.
            if (GetHUDStatus()->RearView == 1)
                HUDPostCommand(USER_REARVIEW_CAMERA_MODE_OFF, 0);
        }
    }
    if (!crowded)
        death->MaxDriftSpeed = DEATH_OPEN_MAX_DRIFT_SPEED;

    // A first-person view goes to "third_person" on the player's object first.
    death->DriftDamping = 0.5f;
    if (g_SpaceApp.m_ActiveCamera == &g_SpaceApp.m_FirstPerson)
        SwitchCameraMode("third_person", GetPlayerObjRW());

    // The listener camera's transform into the death camera's World, its 3x3
    // into the shake matrix, its position into the drift accumulator.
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

    // The player's object is re-read.
    SwitchCameraMode("death", GetPlayerObjRW());
}

// Retail: 0x0054bb50
void CSpaceApp::SetStaticCameraTransform(const Transform* csys)
{
    // The transform and the view-dirty byte are written before the guard.
    CSpaceCamera* const staticObject = &g_SpaceApp.m_Static;
    staticObject->MarkViewDirty();
    staticObject->WorldXform.rotation = csys->rotation;
    staticObject->WorldXform.translation = csys->translation;

    if (g_SpaceApp.m_CameraReady != 0)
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
void SetPendingJumpSystem(unsigned const* systemID, bool flag)
{
    s_PendingJumpSystem = *systemID;
    s_PendingJumpFlag = flag ? 1u : 0u;
}

// Helpers local to this file.
namespace
{
    // A jump takes priority and leaves any pending landing for a later frame.
    // Retail: 0x0054a940
    void ProcessPendingSystemSwitch()
    {
        if (s_PendingJumpSystem != 0)
        {
            // A jump into a system this client does not have (a gate or hole whose goto names
            // a system missing from the client's data) leaves space as for a server that did not
            // answer.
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
                s_PendingJumpFlag = 0;
                s_PendingJumpSystem = 0;
                return;
            }

            // The player's object when its class has bit 0 set, else null.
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

            RefreshLoadingProgress();

            // The re-make parameters: the defaults with the object's mass and inertia.
            PhySys::CreateParms parms;
            parms.Mass = object->GetMass();
            parms.HasInertia = 1;

            // The moment of inertia when the object has a body, else zero.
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

            // The collision state, the dampings and the collision group name (strcpy, unbounded)
            // off the object as it is now.
            parms.EnableCollisions = PhySys::GetCollisionState(object) ? 1 : 0;
            Vector angularDamping = parms.AngularDamping;
            PhySys::GetDamping(object, parms.LinearDamping, angularDamping);
            parms.AngularDamping = angularDamping;
            strcpy(parms.Name, PhySys::GetCollisionGroup(object));

            // Out of the physics, out of the old system with the player gameobj, the new system
            // recorded and entered.
            object->UnmakePhysical();
            StarSysLeave(playerRW);
            SetPlayerStarSystemID(s_PendingJumpSystem);
            StarSysEnter(s_PendingJumpSystem);

            // Back into the physics in the new system, radius 0.
            parms.SystemID = s_PendingJumpSystem;
            object->RemakePhysical(parms, 0.0f);

            // The server is told the switch-out is complete. With the server connection shut down
            // there is no one to tell.
            IServer* const server = GetLocalServerInterface();
            if (server != nullptr)
                server->SystemSwitchOutComplete(GetPlayerShipID(), GetPlayerConnectionID());

            s_PendingJumpFlag = 0;
            s_PendingJumpSystem = 0;
            return;
        }

        // A landing ship's base: next state CLIENT_STATE_BASE (enter the base), and the request
        // consumed.
        if (s_PendingLandBase == 0)
            return;

        SetPlayerBaseID(s_PendingLandBase);
        SetPlayerLocationID(0);
        s_SpaceNextState = CLIENT_STATE_BASE;
        s_PendingLandBase = 0;
    }

    // The head of the space connect (CSpaceApp::Init): loads the jump effect ini and the solar
    // star archetypes before the system enter. The system INI load itself is in StarSys.cpp.
    bool LoadSpaceSceneSlice()
    {
        // The jump-gate FX INI (JumpGateEffect / JumpShipEffect sections).
        JumpEffectINILoad();
        LoadSolarStarArchINI();
        RefreshLoadingProgress();
        return true;
    }
} // namespace

// Types and helpers local to this file.
namespace
{
    // A local of CSpaceApp::Init: a pointer to a byte that is raised on construction and
    // dropped on scope exit.
    struct ScopedFlagByte
    {
        explicit ScopedFlagByte(unsigned char* flag)
            : Flag(flag)
        {
            *Flag = 1;
        }

        // Retail: 0x0054aeb0
        ~ScopedFlagByte()
        {
            *Flag = 0;
        }

        ScopedFlagByte(ScopedFlagByte const&) = delete;
        ScopedFlagByte& operator=(ScopedFlagByte const&) = delete;

        unsigned char* Flag;
    };
} // namespace

// Wait for ship creation before loading the system and for launch after camera setup.
// Retail: 0x0054ab40
bool CSpaceApp::Init(int param)
{
    // The argument is never read.
    (void)param;

    // m_InitInProgress raised for the whole init (IsInitInProgress reads it) and dropped by the
    // guard's destructor on every exit, the exception path included.
    ScopedFlagByte initInProgress(&m_InitInProgress);

    // The loading screen, the NN system.
    LoadingScreenStart();
    NNSystemInit(true);
    RefreshLoadingProgress();

    m_CameraReady = 1;
    RegisterAcceleratorGroup("IDR_SPACE");

    GetLocalServerInterface()->RequestCreateShip(GetPlayerConnectionID());

    ClearPlayerCreateShipResponse();
    WaitForServerResponse(GetPlayerCreateShipAnsweredByte(), 5.0f, 60.0f);

    // No answer -- single player raises the quit request (leave the frame loop), multiplayer
    // g_ServerDisconnected; next state CLIENT_STATE_STAY, return true.
    if (*GetPlayerCreateShipAnsweredByte() == 0)
    {
        if (SinglePlayer())
            SetClientQuitRequested(true);
        else
            g_ServerDisconnected = true;
        s_SpaceNextState = CLIENT_STATE_STAY;
        return true;
    }

    // Without a ship archetype the client can resolve (none, or one the server made up), the
    // client leaves space as for a server that did not answer. The original faults in
    // SpawnPlayerShip there.
    if (Archetype::GetShip(GetPlayerShipArchetypeID()) == nullptr)
    {
        if (SinglePlayer())
            SetClientQuitRequested(true);
        else
            g_ServerDisconnected = true;
        s_SpaceNextState = CLIENT_STATE_STAY;
        return true;
    }

    // LoadSpaceSceneSlice loads the jump effects and the solar star archetypes.
    RefreshLoadingProgress();
    LoadSpaceSceneSlice();

    // lightanim.ini, the fuse DB, the gate tunnels from [Data] gateTunnels, and the category-1
    // sound arches.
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

    // The result is dropped.
    SpawnPlayerShip();

    // The local server's update.
    RefreshLoadingProgress();
    GetLocalServerInterface()->Update();
    RefreshLoadingProgress();

    // The cockpit ini and the four cockpit camera loaders.
    InitPlayerCockpitSlice();

    // No camera installed, then the cockpit shake amount reset to 0.
    m_DockingPending = 0;
    RefreshLoadingProgress();
    InstallCamera(nullptr, false);
    ResetCameraShakeAmount();
    RefreshLoadingProgress();

    LoadCamerasINI();
    RefreshLoadingProgress();

    // Fade in from a covered screen.
    FadeIn(true);

    m_PlayerLostHandled = 0;
    m_LeaveRequested = 0;

    // Registered on the event handler, in this order.
    {
        const unsigned eventIDs[] = {USER_NEXT_OBJECT, USER_PREV_OBJECT, USER_CANCEL,
                                     USER_COCKPIT_CAMERA_MODE, USER_REARVIEW_CAMERA_MODE_OFF,
                                     USER_REARVIEW_CAMERA_MODE, USER_AUTO_TURRET};
        for (int index = 0; index < (int)_countof(eventIDs); ++index)
            RegisterEvent(eventIDs[index]);
    }

    // The system-arrival caption.
    RefreshLoadingProgress();
    NNArrivalTextShowSystemNow();

    // SESSION_FIRST_PERSON -> first person; otherwise the preference stays (the
    // ctor's third person, or the last choice).
    m_SpaceReady = 1;
    if (TestGameSessionFlags(SESSION_FIRST_PERSON))
        m_PlayerPreference = SPACE_CAMERA_FIRST_PERSON;

    if (m_ActiveCamera == nullptr)
        SwitchCameraMode("player", nullptr);

    // No launch answer -> the quit request (single player) or g_ServerDisconnected.
    WaitForServerResponse(GetPlayerLaunchAcknowledgedByte(), 5.0f, 60.0f);
    if (*GetPlayerLaunchAcknowledgedByte() == 0)
    {
        if (SinglePlayer())
            SetClientQuitRequested(true);
        else
            g_ServerDisconnected = true;
    }

    // Outside single player, or with chat in single player (Decomp-only; the next state being
    // CLIENT_STATE_STAY, which it always is here), the chat window is shown.
    s_SpaceNextState = CLIENT_STATE_STAY;
    if (ChatWindowAllowed() && s_SpaceNextState == CLIENT_STATE_STAY)
        ChatShowMsgWin(true);

    RefreshLoadingProgress();
    return s_SpaceNextState == CLIENT_STATE_STAY;
}

// Advance objects before the camera follows the player's new position.
void CSpaceApp::UpdateSpaceSimulation(float deltaSeconds)
{
    s_SpaceNextState = CLIENT_STATE_STAY;
    ClientObjDB_UpdateAll(deltaSeconds);
    AnimDB::Update(deltaSeconds);
    PhySys::Update(StarSysGetActiveSystemID(), deltaSeconds);
    // The client moves beams after physics. The dedicated server moves them first.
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

// Mouse flight samples the cursor here, after physics, for the next simulation update.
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
        GetActiveCamera()->DrawScene(SCENE_LAYER_ALL, 0);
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

// Return control to the player, or report the lost ship once the death camera finishes.
void CSpaceApp::HandleFinishedCamera()
{
    CGameCamera* const camera = GetActiveCamera();
    if (camera == nullptr || !camera->IsFinished())
        return;

    IObjRW* const player = GetPlayerObjRW();
    if (player != nullptr)
    {
        SwitchCameraMode("player", player);
        m_ScriptCameraLatch = 0;
    }
    else if (m_PlayerLostHandled == 0)
    {
        NNExitPostShipLostMessage();
        m_PlayerLostHandled = 1;
    }
}

// Pausing single player stops simulation while audio and the pause menu keep updating.
// Retail: 0x0054b000
int CSpaceApp::Update(float deltaSeconds)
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

    // Reap after drawing, even when the renderer skipped the scene. The pause state
    // may have changed while the interface was running.
    ClientObjDB_Reap();
    if (!ShouldSkipLocalServerTick())
        ClientObjDB_UpdateRemotePhysics(deltaSeconds);
    ProcessPendingSystemSwitch();

    IObjRW* const player = GetPlayerObjRW();
    if (player != nullptr)
    {
        SetPlayerLastPosition(&player->GetPosition().x);
        SetPlayerLastOrientation(&GetPlayerObjRW()->GetTransform().rotation.e[0][0]);
    }

    HandleFinishedCamera();
    if (m_LeaveRequested != 0)
        s_SpaceNextState = CLIENT_STATE_MENU;

    if (sceneBegun)
        PresentClientRenderFrame();
    CLoadingScreen::Reset();
    return s_SpaceNextState;
}

// Detach the cameras and leave the system before releasing shared scene resources.
// Retail: 0x0054aec0
void CSpaceApp::Destroy()
{
    // Drop the space accelerator group the init registered.
    UnregisterAcceleratorGroup("IDR_SPACE");

    // Drop every registration of this event handler.
    UnregisterAllEvents();

    // The engine-instance table reset.
    ResetEngineInstanceCache();

    // Every character script's reference count back to 0 and a fresh IAnimation2 script for
    // the gf\CharacterInfo.cpp database.
    CharacterInfoDB::ResetScripts();

    // Deactivate the active camera.
    InstallCamera(nullptr, false);

    // The first-person camera's parts released, the empty OnDisconnect on three others.
    ReleaseCameraParts();

    HUDElementListShutdown();

    // m_DockingPending is tested and only then cleared (the compare is on the value before the
    // other two stores).
    m_SpaceReady = 0;
    m_ScriptCameraLatch = 0;
    if (m_DockingPending != 0)
        m_DockingPending = 0;
    g_NNScreenUp = false;
    m_DockingActive = 0;

    CEqObj* const eqObj = PlayerEqObj(CObject::CLASS_SHIP);
    if (eqObj != nullptr && eqObj->IsControlExcluded(CONTROL_EXCLUSION_ALL))
        eqObj->SetControlExclusion(CONTROL_EXCLUSION_NONE);

    m_CameraReady = 0;

    StarSysLeave(nullptr);

    MouseSetCursor("Arrow", true);

    CObject::ShrinkHeaps();

    // The draw node heaps and draw queues released.
    SpaceDrawQueueRelease();

    ClientFuseDB::Clear();

    // The jump-effect descriptors freed.
    JumpEffectDescsClear();

    ClearSolarStarArchShapes();

    // Virtual-delete every gate tunnel.
    GateTunnelsClear();

    EffectTypeListKillAll();

    LightGridReset();
    // Drop one reference on every GameLight, virtual-delete at zero.
    CGameLight::ReleaseAll();

    GameLightHeapShrink();
    LightAnimationFreeAll();

    // Every sound stopped, the live-source leak warning.
    StopAllClientSounds();
    // Unload the sound arches by category mask.
    UnloadClientSoundArchesByCategory(1);

    AnimDB::Shutdown();

    // The NN system teardown.
    NNSystemShutdown();
}

// Retail: 0x0054ab20
void CSpaceApp::Shutdown()
{
    StarSysLeaveWithoutPlayer();
    // Destroy runs even when the atexit teardown already ran it on the current state.
    Destroy();
    CObject::ShrinkHeaps();
    // The draw queue released again.
    SpaceDrawQueueRelease();
}
