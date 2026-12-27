// The base classes of the in-flight cameras. CGameCamera watches an object, measures its own
// velocity and draws the scene; CHUDCamera adds input and the HUD.
//
// Retail: freelancer.exe, Client\space\Gamecam.cpp.

#pragma once

// CSpaceCamera
//   CGameCamera
//     CHUDCamera
//       CFirstPersonCamera
//       CThirdPersonCamera
//       CTurretCamera
//       CRearViewCamera
//     CScriptCamera
//     CDeathCamera
//     CDockingCamera
//     CStaticCamera

#include "SpaceCamera.h"
#include "Interface/EventHandler.h"

#include "Common/Watchable.h"
#include "Common/Audio/SoundConfig.h"

#include <stddef.h>

struct SpaceCommand; // SpaceCamera.h
class CClientShipGameobj; // Objects/ClientShipGameobj.h

// CGameCamera::m_Flags
enum GameCameraFlag
{
    GAME_CAMERA_CLEAR_COLOUR = 0x1, // clear the colour buffer to m_ClearColor
    GAME_CAMERA_CLEAR_DEPTH = 0x2   // clear the depth buffer
};

// A camera in space: the object it watches, its velocity and the clear colour.
struct CGameCamera : CSpaceCamera
{
    ~CGameCamera() = default;
    void GetVelocity(Vector* out3) override;
    bool SetProperty(const char* key, const char* value) override;
    virtual void ScaleEnvironmentEffects();
    virtual const char* GetName() const;
    virtual void Attach(const IObjRW* object);
    virtual void ApplyViewport(const int* viewRect4);
    virtual bool IsFinished() const;
    virtual bool Activate(const int* viewRect4);
    virtual void Deactivate();
    virtual void Update(float deltaSeconds);
    virtual bool FilterCommand(SpaceCommand* command);
    virtual bool HandleCommand(SpaceCommand* command);
    virtual void DrawScene(unsigned layerFlags, unsigned unused);
    // The sound environment the frame uses: CLIENT_AUDIO_MODE_HUD in CHUDCamera and the four
    // cockpit cameras, CLIENT_AUDIO_MODE_SPACE in CGameCamera and the cameras built on it.
    virtual ClientAudioMode GetSoundMode() const;

    const BaseWatcher& GetWatched() const { return m_Watched; }
    void ClearWatched() { m_Watched.Set(nullptr); }
    void SetFlags(unsigned char flags) { m_Flags = (unsigned char)(m_Flags | flags); }
    // rgb: the bytes R, G, B.
    void SetClearColor(const unsigned char* rgb);

protected:
    BaseWatcher    m_Watched;
    float          m_BaseHalfFovXDeg;  // the angle zoom effects return to, in degrees
    Vector         m_LastPosition;     // at the last update
    Vector         m_Velocity;         // metres per second

    // GameCameraFlag. New cameras clear nothing.
    unsigned char  m_Flags;
    unsigned char  m_ClearColor[3] = {}; // R, G, B

public:
    CGameCamera();

    // Moves the letterbox, clears what m_Flags asks for and applies the camera to Win3D. Runs
    // before DrawScene.
    void BeginFrame();

    // Clears the whole surface. With a letterbox the bars stay black.
    void Clear();

private:
    // Picks the nebula that controls the scene and queues the others for drawing.
    void SelectFieldControllers();
    // Queues the asteroid fields for drawing.
    void EnqueueAsteroidFarHelpers();
    // Queues the planet rings for drawing.
    void EnqueuePlanetRingPieces();
    // The view of a player ship inside a jump tunnel. The colour of the jump effect becomes the
    // clear colour.
    void DrawJumpTunnel(CClientShipGameobj* ship);
    // The space_color of the system, or the fog colour of the nebula once the camera is fully
    // inside.
    void UpdateClearColor();
};

// A camera with the HUD and the keyboard input of the cockpit.
struct CHUDCamera : CGameCamera, CEventHandler
{
    ~CHUDCamera() = default;
    const char* GetName() const override;
    void Attach(const IObjRW* object) override;
    void ApplyViewport(const int* viewRect4) override;
    bool IsFinished() const override;
    bool Activate(const int* viewRect4) override;
    void Deactivate() override;
    void Update(float deltaSeconds) override;
    // Offers the command to the HUD elements unless a NeuroNet window is open.
    bool FilterCommand(SpaceCommand* command) override;
    bool HandleCommand(SpaceCommand* command) override;
    void DrawScene(unsigned layerFlags, unsigned unused) override;
    ClientAudioMode GetSoundMode() const override;
    bool OnEvent(unsigned msgID) override;

public:
    // Deactivate of the four cockpit cameras: stops all commands, then runs the one of this class.
    void DerivedDeactivate();

    // Lets the shake fade and starts it again after a hit or during a jump.
    void UpdateShake();

    // Updates the shake and turns orientation by it.
    void ApplyShake(Matrix* orientation);

protected:
    // Draws the scene, then the HUD in front of it.
    void DrawSceneAndHUD(unsigned layerFlags, unsigned unused);
};

inline CSpaceCamera* SpaceCameraOf(CGameCamera* cam) { return cam; }
inline CSpaceCamera* SpaceCameraOf(CHUDCamera* cam)  { return cam; }

// In degrees.
extern const float GAME_CAMERA_DEFAULT_HALF_FOV_X_DEG;

// Where the eye is on a ship without the hardpoint "HpCockpit": metres along z from the origin.
constexpr float NO_COCKPIT_HARDPOINT_Z = -4.0f;

const char* GameCameraGetName();
const char* HUDCameraGetName();

// For a new session.
void ResetCameraShakeAmount();

// For a launch or an arrival in a system: the zones around the player count as entered again.
void ResetEnteredZones();

// Turns by a random angle of at most amplitude radians about y, then about z.
Matrix RandomShakeRotation(float amplitude);

// Keeps the forward column of m and builds the other two around up. When forward is nearly parallel
// to up, the right column of m stays. out must not be m.
void CameraOrientFromForwardAndUp(Matrix* out, const Matrix* m, const Vector* up);

// Null when the object is gone.
IObjRW* GameCameraGetTarget(const CGameCamera* cam);

struct CEqObj;
struct IObjRW;

// The object as a ship, or null when it is none.
CEqObj* GameCameraShipOf(IObjRW* object);
CEqObj* GameCameraWatchedShip(const CGameCamera* cam);
