// The camera behind the ship.
//
// Retail: freelancer.exe, Client\space\Cockpit.cpp (the third-person camera).

#include "ThirdPersonCamera.h"

#include "Space/Objects/ClientShipGameobj.h"
#include "Interface/EventHandler.h"
#include "Space/HUD/HUDTarget.h"
#include "Common/CliArch.h"
#include "FirstPersonCamera.h"
#include "Common/Graphics/OpenGL.h"

#include "Common/Archetype.h"
#include "Common/Object.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Common/PlayerStartStates.h"
#include "Common/DecompExtended.h"
#include "Core/FrameTimer.h"
#include "Space/Letterbox.h"
#include "DACOM/DACOM.h"
#include "X86Math/X86Math.h"
#include "Math/VectorX87.h"

#include <algorithm>
#include <cmath>
#include <string.h>

namespace
{
    const float EXPECTED_ASPECT = 1.333f;
    const float ASPECT_TOLERANCE = 0.05f;

    const float  MIN_DELTA_TIME = 9.999999747378752e-06f;
    const float  SLACK_ACCEL_SCALE = 0.019999999552965164f;
    const float  SLACK_THRESHOLD = 0.01f;
    const float  SLACK_CAP_SCALE = 0.03999999910593033f;
    const float  LEVEL_TURN_MIN_DOT = -0.9900000095367432f;
    const double LEVEL_TURN_MAX_DOT = 0.9998999834060669;
    const double LEVEL_UP_AGREE_DOT = 0.995;
    const double LEVEL_AXIS_MAX_DOT = 0.9999;
    const double MIN_TURN_ANGLE = 0.0001;
    const float  DOWN_TURN_YAW_SCALE = 0.800000011920929f;

    // The turn limits of the ship archetypes are per frame at this rate.
    constexpr float TURN_LIMIT_FRAME_RATE = 60.0f;

    // At a longer frame time a view switch does not place the camera ahead.
    constexpr float SWITCH_OFFSET_MAX_FRAME_TIME = 0.125f;

    // [Controls] level_camera_toggle: the key switches the levelling on and off.
    bool s_LevelCameraToggle = true;
    // The camera looks ahead by the way the ship makes in this time, in seconds.
    float s_ChaseLookAheadTime = 0.05f;

    const DecompExtended::Key THIRD_PERSON_KEYS[] = {
        DecompExtended::Bool("Controls", "level_camera_toggle", &s_LevelCameraToggle, true,
                           DecompExtended::SIDE_CLIENT,
                           "The level-camera key switches the level camera on and off; "
                           "otherwise it keeps the current state."),
        DecompExtended::Float("Camera", "chase_look_ahead_time", &s_ChaseLookAheadTime, 0.05f,
                            DecompExtended::SIDE_CLIENT, "s",
                            "The chase camera looks ahead by the "
                            "ship's speed multiplied by this time."),
    };

    DecompExtended::Registration s_ThirdPersonKeysRegistration(THIRD_PERSON_KEYS);

    // The up axis of the camera steers the ship (IBehaviorManager::SubmitCameraUp). The order of
    // the calculations here, in AutoLevel, LimitTurn and TurnAndPlace decides the last bit.

    // Retail: 0x0051a0c0
    Vector CrossExact(Vector const& a, Vector const& b)
    {
        return {(float)((double)a.y * b.z - (double)a.z * b.y),
                (float)((double)a.z * b.x - (double)b.z * a.x),
                (float)((double)a.x * b.y - (double)a.y * b.x)};
    }

    // Retail: 0x004cbf40
    double DotExact(Vector const& a, Vector const& b)
    {
        return (double)a.z * b.z + (double)a.y * b.y + (double)a.x * b.x;
    }

    // Turns by an angle in radians: pitch about the x axis, yaw about the y axis.
    void RotatePitchRows(Matrix& matrix, double angle)
    {
        const float cosA = (float)cos(angle);
        const double sinA = sin(angle);
        for (int row = 0; row < 3; ++row)
        {
            const double b = matrix.e[row][1];
            const double c = matrix.e[row][2];
            matrix.e[row][1] = (float)(sinA * c + b * cosA);
            matrix.e[row][2] = (float)(cosA * c - b * sinA);
        }
    }

    void RotateYawRows(Matrix& matrix, double angle)
    {
        const float cosA = (float)cos(angle);
        const double sinA = sin(angle);
        for (int row = 0; row < 3; ++row)
        {
            const double a = matrix.e[row][0];
            const double c = matrix.e[row][2];
            matrix.e[row][0] = (float)(cosA * a - sinA * c);
            matrix.e[row][2] = (float)(cosA * c + a * sinA);
        }
    }

    IObjRW* WatchedObject(CThirdPersonCamera* cam)
    {
        return GameCameraGetTarget(cam);
    }

    CEqObj* WatchedShip(CThirdPersonCamera* cam)
    {
        return GameCameraWatchedShip(cam);
    }

    // Added to the offset of the camera in the first solve after an attach, in the axes of the
    // ship.
    Vector s_SwitchOffset = {0.0f, 0.0f, 0.0f};
    bool s_SwitchOffsetSet = false;

    // The movement of the ship during one frame in its own axes. False in a letterboxed cutscene
    // and at a low frame rate. A ship in a trade lane moves at the lane speed, which its velocity
    // does not show.
    bool SwitchOffset(IObjRW* target, Vector& out)
    {
        if (IsLetterboxVisible())
            return false;
        const float frameTime = (float)GetClientFrameTimeCapped();
        if (!(frameTime <= SWITCH_OFFSET_MAX_FRAME_TIME))
            return false;

        Vector local = {0.0f, 0.0f, 0.0f};
        CObject* const object = const_cast<CObject*>(target->Cobject());
        if (object != nullptr && IsObjectClass(object, CObject::CLASS_SHIP) &&
            static_cast<CShip*>(object)->IsUsingTradelane())
        {
            local.z = -static_cast<CShip*>(object)->GetTradelaneSpeed();
        }
        else
        {
            const Vector velocity = target->GetVelocity();
            local = InverseRotateVector(target->GetTransform().rotation, velocity);
        }
        out = local * frameTime;
        return true;
    }
} // namespace

// The ship gets the state also when the key is disabled.
// Retail: 0x0051a190
bool CThirdPersonCamera::OnEvent(unsigned msgID)
{
    if (HUDIsMousePickBlocked())
        return false;
    if (CHUDCamera::OnEvent(msgID))
        return true;

    if (msgID != USER_TOGGLE_LEVEL_CAMERA)
        return false;

    if (s_LevelCameraToggle)
        PlayerStart::g_LevelCamera = !PlayerStart::g_LevelCamera;

    IObjRW* const target = WatchedObject(m_Watched);
    IBehaviorManager* const manager = GetBehaviorManager(target);
    if (manager != nullptr)
        manager->UpdateLevelCamera(PlayerStart::g_LevelCamera);
    return true;
}

// Retail: 0x005187c0
const char* ThirdPersonCameraGetName()
{
    return "ThirdPerson";
}

// Retail: 0x00518600
CThirdPersonCamera::CThirdPersonCamera()
{
    m_HardpointPos = {0.0f, 0.0f, 0.0f};

    m_LookOffset = {0.0f, 7.0f, 60.0f};

    m_SpeedSlack = 0.0f;
    m_SmoothedSpeed = 0.0f;
    m_PrevSpeed = 0.0f;
    m_AccelerationLimit = 40.0f;

    MatrixSetIdentity(m_ResetOrient);

    // In radians, except the slerp amount.
    m_VerticalTurnUpAngle = 0.1f;
    m_TurnLookAheadSlerpAmount = 0.5f;
    m_HorizontalTurnAngle = 0.2f;
    m_VerticalTurnDownAngle = 0.2f;

    m_UpAxis.y = 1.0f;
    m_UpAxis.x = 0.0f;
    m_UpAxis.z = 0.0f;

    m_TurnRateScale = 2.0f;
    m_LevelAxis = {0.0f, 0.0f, -1.0f};
    m_PrevAngularRate = 0.0f;
    m_JustAttached = false;

    m_AngularSlerpMultiplier = 2.0f;
    m_AngularAcceleration = 0.049087385f;  // pi / 64

}

// Retail: 0x00518ad0
bool CThirdPersonCamera::Activate(int const* viewRect4)
{
    RegisterEvent(USER_TOGGLE_LEVEL_CAMERA);
    return CHUDCamera::Activate(viewRect4);
}

// Retail: 0x00518af0
void CThirdPersonCamera::Attach(IObjRW* object)
{
    CHUDCamera::Attach(object);

    if (WatchedObject(m_Watched) == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
              "no object linked to third person camera");
        m_JustAttached = true;
        return;
    }

    // The archetype of the ship has the camera settings.
    CEqObj* const ship = WatchedShip(this);
    if (ship != nullptr)
    {
        const Archetype::CCliShipArchetype* const companion = static_cast<const Archetype::CCliShipArchetype*>(
            ship->GetArchetype()->Companion);
        if (companion != nullptr)
        {
            m_AngularSlerpMultiplier = companion->CamAngularSlerp;
            m_AngularAcceleration = companion->CamAngularAccel;
            m_HorizontalTurnAngle = companion->CamHorizontalTurnAngle;
            m_VerticalTurnUpAngle = companion->CamVerticalTurnUpAngle;
            m_VerticalTurnDownAngle = companion->CamVerticalTurnDownAngle;
            m_TurnLookAheadSlerpAmount = companion->CamTurnLookAhead;
            m_LookOffset = {0.0f, companion->CameraOffsetX, companion->CameraOffsetY};
        }
    }

    m_UpAxis = GetMatrixColumn(WatchedObject(this)->GetTransform().rotation, 1);

    // The cockpit position.
    long hardpointHandle = 0;
    HardpointInfo info;
    if (FindHardpointPS(WatchedObject(this)->GetIndex(), "HpCockpit", hardpointHandle, info))
    {
        m_HardpointPos = info.Position;
    }
    else
    {
        m_HardpointPos = {0.0f, 0.0f, NO_COCKPIT_HARDPOINT_Z};
    }

    // The first view after the switch. The ship moves on during this frame, so the camera is placed
    // ahead by that movement; otherwise the view would jump back in the next frame.
    Transform view;
    TransformSetIdentity(view);
    s_SwitchOffsetSet = SwitchOffset(WatchedObject(this), s_SwitchOffset);
    Solve(&view, 0.0f, true);
    s_SwitchOffsetSet = false;
    CSpaceCamera* const space = SpaceCameraOf(this);
    space->WorldXform.rotation = view.rotation;
    space->WorldXform.translation = view.translation;
    space->MarkViewDirty();
    m_JustAttached = true;
}

// The first update after an attach keeps the view that Attach computed.
// Retail: 0x00518e40
void CThirdPersonCamera::Update(float deltaSeconds)
{
    Transform view;
    TransformSetIdentity(view);

    if (!m_JustAttached)
    {
        if (Solve(&view, deltaSeconds, false))
        {
            CSpaceCamera* const space = SpaceCameraOf(this);
            space->WorldXform.rotation = view.rotation;
            space->WorldXform.translation = view.translation;
            space->MarkViewDirty();
        }
        else
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
                  "third person camera unable to calculate viewer transform, missin linked Ship*");
        }
    }

    CHUDCamera::Update(deltaSeconds);
    m_JustAttached = false;
}

// The shake changes only the orientation, not the place.
// Retail: 0x00518f20
bool CThirdPersonCamera::Solve(Transform* outView, float deltaSeconds, bool reset)
{
    if (WatchedShip(this) == nullptr)
        return false;

    const Matrix* const shipRot = &WatchedObject(this)->GetTransform().rotation;
    Matrix m = *shipRot;

    Vector const shipPosition = WatchedObject(this)->GetPosition();
    float const speed = Length(WatchedObject(this)->GetVelocity());

    IBehaviorManager* const manager = GetBehaviorManager(WatchedObject(this));

    if (reset)
    {
        ResetTracking(speed, manager);
    }

    const float lookAhead = TrackSpeed(speed, deltaSeconds);

    // In the frame of the ship.
    Vector cameraOffset = m_HardpointPos + m_LookOffset + Vector{0.0f, 0.0f, lookAhead};
    if (reset && s_SwitchOffsetSet)
        cameraOffset += s_SwitchOffset;

    // [Controls] The player and the ship can both switch the levelling off.
    if (PlayerStart::g_LevelCamera && manager != nullptr && manager->GetCameraLevelStatus())
    {
        AutoLevel(m, shipRot, manager, deltaSeconds);
    }

    if (reset)
    {
        m_ResetOrient = m;
        outView->translation = shipPosition + RotateVector(m, cameraOffset);
    }
    else
    {
        outView->translation =
            shipPosition + TurnAndPlace(m, shipRot, cameraOffset, deltaSeconds);
    }

    m_PrevSpeed = speed;
    CHUDCamera::ApplyShake(&m);
    outView->rotation = m;
    return true;
}

// Starts with the speed and the orientation of the ship.
void CThirdPersonCamera::ResetTracking(float speed, IBehaviorManager* manager)
{
    m_SmoothedSpeed = speed;
    m_PrevSpeed = speed;
    m_SpeedSlack = 0.0f;
    m_LevelAxis = {0.0f, 0.0f, -1.0f};
    m_ResetOrient = WatchedObject(this)->GetTransform().rotation;
    m_UpAxis = GetMatrixColumn(m_ResetOrient, 1);
    if (manager != nullptr)
    {
        manager->SetCameraMode(IBehaviorManager::CAMERA_MODE_LEVEL);
        manager->SubmitCameraUp(m_UpAxis);
    }
}

// Returns the distance to look ahead. It includes the gap that grows while the camera catches up
// with the ship.
float CThirdPersonCamera::TrackSpeed(float speed, float deltaSeconds)
{
    float acceleration = 0.0f;
    if (deltaSeconds > MIN_DELTA_TIME)
        acceleration = (speed - m_PrevSpeed) / deltaSeconds;

    // The gap grows while the camera is slower than the ship; a wider gap allows a faster catch-up.
    m_SpeedSlack = std::max<float>(m_SpeedSlack + (speed - m_SmoothedSpeed) * deltaSeconds, 0.0f);
    float const limit =
        (m_SpeedSlack * m_SpeedSlack * SLACK_ACCEL_SCALE + 1.0f) * m_AccelerationLimit;

    if (m_SpeedSlack > SLACK_THRESHOLD || acceleration > limit)
    {
        // At most a little faster than the ship.
        float const k = m_SpeedSlack * SLACK_CAP_SCALE;
        m_SmoothedSpeed = std::min<float>(m_SmoothedSpeed + limit * deltaSeconds, speed + k * k * speed);
    }
    else
    {
        m_SmoothedSpeed = speed;
    }
    return speed * s_ChaseLookAheadTime + m_SpeedSlack;
}

// Turns the up of m from m_UpAxis towards the up of the last frame.
void CThirdPersonCamera::LevelToResetUp(Matrix& m, IBehaviorManager* manager, float deltaSeconds)
{
    Vector const historyUp = GetMatrixColumn(m_ResetOrient, 1);
    manager->SubmitCameraUp(historyUp);

    Matrix levelled;
    CameraOrientFromForwardAndUp(&levelled, &m, &m_UpAxis);
    Quaternion const qFromUpAxis = MatrixToQuaternion(levelled);

    CameraOrientFromForwardAndUp(&levelled, &m, &historyUp);
    Quaternion const qFromHistory = MatrixToQuaternion(levelled);

    m = QuaternionToMatrix(
        BlendQuaternions(qFromUpAxis, qFromHistory, deltaSeconds * m_TurnRateScale));
    m_UpAxis = GetMatrixColumn(m, 1);
}

// While the player steers, the up axis of the last frame counts; otherwise the one the ship asks
// for.
void CThirdPersonCamera::AutoLevel(Matrix& m, Matrix const* shipRot, IBehaviorManager* manager, float deltaSeconds)
{
    if (manager->GetUserTurningInputState())
    {
        LevelToResetUp(m, manager, deltaSeconds);
        return;
    }

    Vector levelUp = manager->GetShipUpDirection();

    // A jump tunnel is always level in the world.
    IObjRW* const object = WatchedObject(m_Watched);
    if (object != nullptr)
    {
        CClientShipGameobj* const shipGo = static_cast<CClientShipGameobj*>(
            dynamic_cast<CClientGameobj*>(static_cast<IObjInspect*>(object)));
        const JumpState state = shipGo->GetJumpState();
        if ((state == JUMP_STATE_JUMP_OUT_TUNNEL || state == JUMP_STATE_JUMP_IN_TUNNEL) &&
            (levelUp.x != 0.0f || levelUp.y != 1.0f || levelUp.z != 0.0f))
        {
            levelUp = {0.0f, 1.0f, 0.0f};
            manager->SetShipUpDirection(levelUp);
        }
    }

    Matrix levelled;
    CameraOrientFromForwardAndUp(&levelled, &m, &levelUp);
    float dot = (float)DotExact(levelUp, m_UpAxis);
    float const upAgree =
        (float)DotExact(GetMatrixColumn(levelled, 1), GetMatrixColumn(*shipRot, 1));

    if (dot > LEVEL_TURN_MIN_DOT)
    {
        // Faster the closer the two ups are.
        if (std::abs(dot) < LEVEL_TURN_MAX_DOT)
        {
            Matrix fromUpAxis;
            CameraOrientFromForwardAndUp(&fromUpAxis, &m, &m_UpAxis);
            Quaternion const qTowards = MatrixToQuaternion(levelled);
            Quaternion const qFrom = MatrixToQuaternion(fromUpAxis);
            if (dot < 0.0f)
                dot = 0.0f;
            float const t =
                (float)(((double)dot + 1.0) * m_TurnRateScale * deltaSeconds * 0.5);
            levelled = QuaternionToMatrix(BlendQuaternions(qFrom, qTowards, t));
            levelUp = GetMatrixColumn(levelled, 1);
        }

        m_UpAxis = levelUp;
        m = levelled;
        manager->SubmitCameraUp(GetMatrixColumn(levelled, 1));
    }
    else if ((double)upAgree > LEVEL_UP_AGREE_DOT)
    {
        // Almost opposite, but the ship's own up agrees: taken over without a turn.
        m_UpAxis = levelUp;
    }
}

// The turn of the camera from the steering, in its own frame.
Matrix CThirdPersonCamera::ThrottleTurn(Vector const& localThrottle) const
{
    Matrix turn;
    MatrixSetIdentity(turn);
    if (localThrottle.x > 0.0f)
    {
        RotatePitchRows(turn, -((double)localThrottle.x * m_VerticalTurnUpAngle));
        RotateYawRows(turn, -((double)localThrottle.y * m_HorizontalTurnAngle));
    }
    else
    {
        // Downwards, with more yaw.
        RotatePitchRows(turn, -((double)localThrottle.x * m_VerticalTurnDownAngle));
        double const scale = (double)std::abs(localThrottle.x) * DOWN_TURN_YAW_SCALE + 1.0;
        RotateYawRows(turn, scale * -((double)localThrottle.y * m_HorizontalTurnAngle));
    }
    return turn;
}

// Returns how far to turn towards an angle in this frame, from 0 to 1. The turn rate and its growth
// are limited.
float CThirdPersonCamera::LimitTurn(float angle, float deltaSeconds)
{
    // The limits are per frame at TURN_LIMIT_FRAME_RATE (CB-174).
    const float frameScale = TURN_LIMIT_FRAME_RATE * deltaSeconds;
    const float angularAcceleration = m_AngularAcceleration * frameScale;
    const float angularSlerpMultiplier = m_AngularSlerpMultiplier * frameScale;
    const double invDt = 1.0f / (double)deltaSeconds;
    const float invDtStored = (float)invDt;
    double rate = invDt * angle;
    if (rate - m_PrevAngularRate > angularAcceleration)
        rate = (double)angularAcceleration + m_PrevAngularRate;
    float fraction = 1.0f;
    if ((double)angle > MIN_TURN_ANGLE)
        fraction = (float)((double)deltaSeconds / angle * rate);
    if (fraction > angularSlerpMultiplier)
    {
        fraction = angularSlerpMultiplier;
        rate = (double)invDtStored * fraction * angle;
    }
    m_PrevAngularRate = (float)rate;
    return fraction;
}

// Turns m for this frame and returns the offset of the camera from the ship. The look-ahead changes
// m afterwards.
Vector CThirdPersonCamera::TurnAndPlace(Matrix& m, Matrix const* shipRot, Vector const& cameraOffset,
                                        float deltaSeconds)
{
    Quaternion const qBeforeTurn = MatrixToQuaternion(m);

    Vector throttle = {0.0f, 0.0f, 0.0f};
    WatchedObject(this)->GetAxisThrottle(throttle);
    m = MultiplyMatrices(m, ThrottleTurn(InverseRotateVector(m, throttle)));

    // The axis that stays level, in the world.
    Vector const levelDir = RotateVector(*shipRot, m_LevelAxis);
    Vector const camUp = GetMatrixColumn(m, 1);

    // The orientation to turn towards. m itself when the axis is parallel to the up of the camera.
    Matrix targetFrame;
    if (std::abs(DotExact(camUp, levelDir)) < LEVEL_AXIS_MAX_DOT)
    {
        Vector right = CrossExact(levelDir, camUp);
        NormalizeX87(right);
        Vector up = CrossExact(right, levelDir);
        NormalizeX87(up);
        SetMatrixColumn(targetFrame, 0, right);
        SetMatrixColumn(targetFrame, 1, up);
        SetMatrixColumn(targetFrame, 2, -levelDir);
    }
    else
    {
        targetFrame = m;
    }

    Quaternion const qTarget = MatrixToQuaternion(targetFrame);
    Quaternion const qTurned = MatrixToQuaternion(m);

    // At most a quarter turn.
    float const cosValue =
        std::clamp((float)DotExact(GetMatrixColumn(m, 2), GetMatrixColumn(targetFrame, 2)), 0.0f, 1.0f);
    float const angle = (float)std::acos((double)cosValue);

    const float fraction = LimitTurn(angle, deltaSeconds);

    m = QuaternionToMatrix(BlendQuaternions(qTarget, qTurned, fraction));
    Vector const offset = RotateVector(m, cameraOffset);

    // In the frame of the ship.
    m_LevelAxis = -InverseRotateVector(*shipRot, GetMatrixColumn(m, 2));

    // The next frame starts from the orientation without the look-ahead.
    m_ResetOrient = m;
    Quaternion const qAfterTurn = MatrixToQuaternion(m);
    m = QuaternionToMatrix(BlendQuaternions(qAfterTurn, qBeforeTurn, m_TurnLookAheadSlerpAmount));
    return offset;
}

// Reads no settings: they come from the ship archetype. False when the file is missing or the view
// is not 4:3.
// Retail: 0x005187d0
bool CThirdPersonCamera::Load(const char* cockpitINIPath)
{
    bool ok = true;

    INIReader reader;
    if (!reader.Open(cockpitINIPath, false))
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: third person cockpit file not found '%s'\n",
              __FILE__, __LINE__, cockpitINIPath);
        ok = false;
    }

    // An obsolete [ThirdPerson] section only gives a warning.
    while (reader.ReadHeader())
    {
        if (reader.IsHeader("ThirdPerson"))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: [ThirdPerson] is obsolete in file %s\n",
                  __FILE__, __LINE__, cockpitINIPath);
        }
    }

    ICamera* const space = AsCamera(SpaceCameraOf(this));

    float const aspect = std::tan(space->GetHalfFovXDeg() * DEGREES_TO_RADIANS_FLOAT) /
                         std::tan(space->GetFovYDeg() * DEGREES_TO_RADIANS_FLOAT);

    if (std::abs(aspect - EXPECTED_ASPECT) >= ASPECT_TOLERANCE)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: cockpit aspect (%f) is not PC-compatible?\n",
              __FILE__, __LINE__, aspect);
        ok = false;
    }

    return ok;
}

char const* CThirdPersonCamera::GetName()
{
    return ThirdPersonCameraGetName();
}

void CThirdPersonCamera::Deactivate()
{
    DerivedDeactivate();
}

void CThirdPersonCamera::DrawScene(unsigned layerFlags, unsigned param2)
{
    DrawSceneAndHUD(layerFlags, param2);
}
