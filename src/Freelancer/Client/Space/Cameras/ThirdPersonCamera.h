// The third-person (chase) camera, one of the cockpit cameras the in-flight controller owns.
//
// Retail: freelancer.exe, Client\space\Cockpit.cpp (the third-person camera).

#pragma once

// The chase camera follows the ship's cockpit hardpoint. The ship archetype controls its
// offset and turn limits. USER_TOGGLE_LEVEL_CAMERA switches automatic levelling.

#include "GameCam.h"

#include <stddef.h>

class IBehaviorManager; // Common/IBehaviorManager.h


struct CThirdPersonCamera : CHUDCamera
{
    char const* GetName() override;
    void Attach(IObjRW* object) override;
    bool Activate(int const* viewRect4) override;
    void Deactivate() override;
    void Update(float deltaSeconds) override;
    void DrawScene(unsigned layerFlags, unsigned param2) override;
    bool OnEvent(unsigned msgID) override;

private:
    // Written from the "HpCockpit" hardpoint, or the fallback (0, 0, NO_COCKPIT_HARDPOINT_Z).
    // The solver adds it to the look offset.
    Vector m_HardpointPos;
    // The original's hardpoint orientation was here; nothing read it.

    // The original's copy of Solve()'s placement was here; Solve() returns it in the view.
    // The level-camera toggle that gates the auto-level branch is freelancer.exe's
    // PlayerStart::g_LevelCamera (Common/PlayerStartStates.h): the camera lives in g_SpaceApp,
    // which is built before decomp_extended.ini is read.

    // The look offset vector {0, camera_offset[0], camera_offset[1]} from the ship companion
    // (ctor default {0, 7, 60}).
    float m_LookOffsetX;                  // always 0
    float m_LookOffsetY;                  // ICliObj camera_offset[0]
    float m_LookOffsetZ;                  // ICliObj camera_offset[1]
    // The original's second offset vector, always zero and added to it, was here.

    // The camera orientation as of the last solve; seeded from the target on a reset.
    Matrix m_ResetOrient;

    // The original's second copy of the target's orientation was here; nothing read it.
    Vector m_LevelAxis;                 // reset to (0, 0, -1)
    float m_PrevAngularRate;              // the last frame's turn rate (rad/s)
    // The original's first copy of the target's orientation was here; Attach() uses a local.

    float m_AngularAcceleration;          // companion CamAngularAccel
    float m_AngularSlerpMultiplier;       // companion CamAngularSlerp
    float m_HorizontalTurnAngle;          // companion CamHorizontalTurnAngle (radians)
    float m_VerticalTurnUpAngle;          // companion CamVerticalTurnUpAngle (radians)
    float m_VerticalTurnDownAngle;        // companion CamVerticalTurnDownAngle (radians)
    float m_TurnLookAheadSlerpAmount;     // companion CamTurnLookAhead

    // The speed tracker Solve() runs every frame. None of these come from the ini.
    float m_PrevSpeed;                    // last frame's speed, for the acceleration
    // The look-ahead per m/s is not stored here: the .cpp reads it from s_ChaseLookAheadTime,
    // the [Camera] chase_look_ahead_time key (0.05 by default).
    float m_AccelerationLimit;            // ctor 40.0f; scaled by the slack
    float m_SmoothedSpeed;                // what the camera actually follows
    float m_SpeedSlack;                   // integrated (speed - smoothed), never negative
    float m_TurnRateScale;                // ctor 2.0f

    Vector m_UpAxis;                    // the up the camera levels towards
    // The original has a float here that the constructor zeroes; nothing reads it.

    // Set on every exit from the attach; the next update skips its own solve and clears it.
    bool m_JustAttached;

public:

    // Opens the cockpit ini and validates it; returns false when the file is missing
    // or the aspect ratio is off. Both cases emit an FDUMP warning.
    bool Load(const char* cockpitINIPath);

    // CHUDCamera's constructor, then this class's defaults (see the .cpp).
    void Construct();

    // The chase-camera solver into `outView`; false (`outView` untouched) when the watcher does not
    // hold a client ship. `reset` seeds the speed tracker, the level axis and the orientation
    // history from the ship.
    bool Solve(Transform* outView, float deltaSeconds, bool reset);

private:
    // Solve()'s phases.
    void ResetTracking(float speed, IBehaviorManager* manager);
    float TrackSpeed(float speed, float deltaSeconds);
    void AutoLevel(Matrix& m, Matrix const* shipRot, IBehaviorManager* manager, float deltaSeconds);
    void LevelToResetUp(Matrix& m, IBehaviorManager* manager, float deltaSeconds);
    void TurnAndPlace(Matrix& m, Matrix const* shipRot, Vector const& offsetPlusLookAhead,
                      Vector const& cameraOffset, float deltaSeconds, Vector& pos);
    Matrix ThrottleTurn(Vector const& localThrottle) const;
    float LimitTurn(float angle, float deltaSeconds);
};


// The class name, a plain string literal.
const char* ThirdPersonCameraGetName();


// out9 = a9 * b9 through the cockpit cameras' shared CI3DMathEngine into a local, copied out;
// returns out9. Called by TurnAndPlace.
Matrix* CockpitMulMatrix(Matrix* out9, const Matrix* a9, const Matrix* b9);
