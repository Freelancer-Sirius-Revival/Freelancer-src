// The client while the player flies. GetSpaceState returns the only object.
//
// Retail: freelancer.exe, Client\space\space.cpp, class SpaceApp.

#pragma once

#include "Core/IEnvironment.h"
#include "Interface/EventHandler.h"
#include "Space/Cameras/FirstPersonCamera.h"
#include "Space/Cameras/ThirdPersonCamera.h"
#include "Space/Cameras/TurretCamera.h"
#include "Space/Cameras/RearViewCamera.h"
#include "Space/Cameras/DeathCamera.h"
#include "Space/Cameras/ScriptCamera.h"
#include "Space/Cameras/StaticCamera.h"
#include "Space/Cameras/DockingCamera.h"

#include <stddef.h>

struct CSpaceApp : public IEnvironment, public CEventHandler
{
    CSpaceApp();
    ~CSpaceApp();

    EnvironmentType GetEnvironmentType() const override;
    void PreInit() override;
    void Shutdown() override;
    void Resize(int width, int height) override;
    bool Init(int param) override;
    void Destroy() override;
    ClientState Update(float deltaSeconds) override;

    bool OnEvent(unsigned msgID) override;

    // Reads all four cockpit cameras. False when the file is missing or a camera has an aspect
    // that is not 4:3.
    static bool LoadCockpitCameras(const char* cockpitINIPath);

    // The new camera watches attachTarget, or keeps its object with null. First and third person
    // also become the choice for SPACE_CAMERA_PLAYER.
    static CGameCamera* SwitchCameraMode(SpaceCameraMode mode, const IObjRW* attachTarget);

    static CGameCamera* GetActiveCamera();

    // Null for another value.
    static CGameCamera* CameraForSlot(SpaceCameraMode slot);

    // Marks the view as changed at once, as after a switch of the camera.
    static void RaiseActiveCameraCut();

    // True from Init to Destroy.
    static bool IsCameraControllerReady();

    // True while Init runs. The HUD is not drawn then.
    static bool IsInitInProgress();

    static bool IsDockingCameraCurrent();

    // The port at which the player's ship docks. 0 when it does not dock.
    static int GetDockingPortIndex();

    // Does nothing without a running space client.
    static void RequestCameraMode(SpaceCameraMode mode);

    // Also switches to the docking camera.
    static void SetDockingCameraTransform(const Transform* csys);

    // Starts the fade of the docking camera. Another active camera gives an error line.
    static void BeginDockingCameraSequence(float seconds);

    // Lets the script scriptName watch object. Without transform the camera stays where it is.
    static void SetupScriptCamera(const IObjRW* object, const Transform* transform, const char* scriptName);

    static bool GetScriptCameraLatch();

    // Null removes the active camera. With force a camera that is already active starts again.
    static void InstallCamera(CGameCamera* newCam, bool force);

    // Frees the cockpit mesh.
    static void ReleaseCameraParts();

    // After the loss of the player's ship.
    static void ArmDeathCamera();

    // Also switches to the static camera.
    static void SetStaticCameraTransform(const Transform* csys);

private:
    void RestoreViewAfterRear();
    bool SkipToDockTarget();

    bool               m_CameraReady;
    bool               m_PlayerLostHandled;  // the message about the lost ship is shown
    bool               m_LeaveRequested;     // the next frame returns CLIENT_STATE_MENU
    bool               m_InitInProgress;
    CFirstPersonCamera m_FirstPerson;
    CThirdPersonCamera m_ThirdPerson;
    CTurretCamera      m_Turret;
    CRearViewCamera    m_RearView;
    CDeathCamera       m_Death;
    CScriptCamera      m_Script;
    CStaticCamera      m_Static;
    CDockingCamera     m_Docking;
    CGameCamera*       m_ActiveCamera;
    // First or third person, for the view "player".
    SpaceCameraMode    m_PlayerPreference;
    bool               m_ScriptCameraLatch;
    bool               m_SpaceReady;         // from Init to the end of the launch
    bool               m_DockingPending;
    bool               m_DockingActive;
    int                m_DockingPortIndex;   // only valid with m_DockingPending

private:
    // Hands the values of cameras.ini to the cameras.
    void LoadCamerasINI();
    void UpdateSpaceSimulation(float deltaSeconds);
    void DrawSpaceFrame(float deltaSeconds);
    void HandleFinishedCamera();

    void UpdateSpaceDocking();
    void BeginDocking(CEqObj* eqObj, const IObjRW* port, int portIndex);

    CSpaceApp(const CSpaceApp&) = delete;
    CSpaceApp& operator=(const CSpaceApp&) = delete;
};

extern CSpaceApp g_SpaceApp;

struct CSpaceApp;

IEnvironment* GetSpaceState();

// The place of a camera at the dock: the hardpoint with this name and the letter of the port's
// docking_sphere hardpoint (HpDockMountC has HpDockCamC). False when the dock has none; csys is then
// the identity.
bool GetDockCameraCsys(const IObjRW* dock, const char* hardpoint, int portIndex, Transform* csys);

void SetPendingLandBase(const UniverseBaseID* baseID);

void SetPendingJumpSystem(const StarSystemID* systemID);

// The server has accepted the landing on this base. The player is in space until the landing action
// calls SetPendingLandBase.
void SetDockedBase(UniverseBaseID baseID);
