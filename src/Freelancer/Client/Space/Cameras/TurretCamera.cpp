// The camera that turns around the ship.
//
// Retail: freelancer.exe, Client\space\Cockpit.cpp (the turret camera).

#include "TurretCamera.h"

#include "FirstPersonCamera.h"

#include "Common/ClientFileNames.h"
#include "Common/Object.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Common/DecompExtended.h"
#include "DACOM/DACOM.h"
#include "Core/RenderMgr.h"
#include "Core/FrameTimer.h"
#include "Interface/EventHandler.h"
#include "Interface/KeyMap.h"
#include "Space/HUD/HUDTarget.h"
#include "Common/Mouse.h"
#include "Interface/Win3D.h"
#include "Space/PlayerBehavior.h"
#include "X86Math/X86Math.h"

#include <algorithm>
#include <cstddef>
#include <string.h>

namespace
{
    const float TURRET_YAW_WRAP = TWO_PI_FLOAT;
    const float TURRET_MOUSE_AIM_DELAY = 0.25f;

    constexpr unsigned MOUSE_BUTTON_LEFT = 0x1;

    // One wheel notch without modifier keys multiplies or divides the distance by the factor.
    // Outwards it moves by at least WHEEL_ZOOM_MIN_OUTWARD_STEP.
    constexpr float WHEEL_ZOOM_FAR_DISTANCE = 5000.0f;
    constexpr float WHEEL_ZOOM_NEAR_FACTOR = 1.5f;
    constexpr float WHEEL_ZOOM_FAR_FACTOR = 1.1f;
    constexpr float WHEEL_ZOOM_MIN_OUTWARD_STEP = 1.0f;

    // The limits of the pitch, in degrees from decomp_extended.ini and in radians.
    float s_PitchMaxDegrees = 60.0f;
    float s_PitchMinDegrees = -60.0f;
    float s_PitchMax = 1.0471975803375244f;
    float s_PitchMin = -1.0471975803375244f;

    // After a change of the limits in degrees.
    void UpdatePitchLimits()
    {
        s_PitchMax = s_PitchMaxDegrees * DEGREES_TO_RADIANS_FLOAT;
        s_PitchMin = s_PitchMinDegrees * DEGREES_TO_RADIANS_FLOAT;
    }

    const DecompExtended::Key TURRET_CAMERA_KEYS[] = {
        DecompExtended::Float("TurretView", "camera_pitch_max", &s_PitchMaxDegrees, 60.0f,
                            DecompExtended::SIDE_CLIENT, "degrees",
                            "Largest angle by which the turret camera can turn up.")
            .Range(0.0, 90.0),
        DecompExtended::Float("TurretView", "camera_pitch_min", &s_PitchMinDegrees, -60.0f,
                            DecompExtended::SIDE_CLIENT, "degrees",
                            "Largest angle by which the turret camera can turn down, as a "
                            "negative value.")
            .Range(-90.0, 0.0),
    };

    DecompExtended::Registration s_TurretCameraKeysRegistration(TURRET_CAMERA_KEYS,
                                                               UpdatePitchLimits);

    // [TurretView] wheel_zoom, wheel_zoom_max_distance and wheel_zoom_inverse, and the distance to
    // restore when the view closes.
    bool s_WheelZoom = true;
    float s_WheelZoomMaxDistance = 1000.0f;
    bool s_WheelZoomInverse = true;
    bool s_TetherZSaved = false;
    float s_TetherZAtActivate = 0.0f;

    const DecompExtended::Key TURRET_ZOOM_KEYS[] = {
        DecompExtended::Bool("TurretView", "wheel_zoom", &s_WheelZoom, true,
                           DecompExtended::SIDE_CLIENT,
                           "Mouse wheel moves the turret camera closer or farther (direction: "
                           "wheel_zoom_inverse). Leaving the view resets it. false: mouse wheel "
                           "changes the throttle, as in the original. One step multiplies or "
                           "divides the distance by 1.5, beyond 5,000 m by 1.1. With keys a step "
                           "is fixed: Shift 10,000 m, Ctrl 1,000 m, Alt 100 m, Shift+Ctrl 10 m, "
                           "Ctrl+Alt 1 m. Multiplayer advantage: view from far away."),
        DecompExtended::Float("TurretView", "wheel_zoom_max_distance", &s_WheelZoomMaxDistance,
                            1000.0f, DecompExtended::SIDE_CLIENT, "m",
                            "Largest distance of the turret camera behind the ship with "
                            "wheel_zoom.")
            .AtLeast(0.0),
        DecompExtended::Bool("TurretView", "wheel_zoom_inverse", &s_WheelZoomInverse, true,
                           DecompExtended::SIDE_CLIENT,
                           "Direction of wheel_zoom. true: wheel up moves the camera closer. "
                           "false: wheel up moves it farther away."),
    };

    DecompExtended::Registration s_TurretZoomKeysRegistration(TURRET_ZOOM_KEYS);

    // The distance after one wheel notch. modifiers: KEY_MOD_*.
    float ZoomedTetherDistance(float distance, bool outward, unsigned modifiers)
    {
        unsigned const keys = modifiers & (KEY_MOD_SHIFT | KEY_MOD_CONTROL | KEY_MOD_ALT);
        float step = 0.0f;
        if (keys == (KEY_MOD_SHIFT | KEY_MOD_CONTROL))
            step = 10.0f;
        else if (keys == (KEY_MOD_CONTROL | KEY_MOD_ALT))
            step = 1.0f;
        else if (keys == KEY_MOD_SHIFT)
            step = 10000.0f;
        else if (keys == KEY_MOD_CONTROL)
            step = 1000.0f;
        else if (keys == KEY_MOD_ALT)
            step = 100.0f;

        float result = distance;
        if (step != 0.0f)
        {
            result = outward ? distance + step : distance - step;
        }
        else
        {
            float const factor =
                (distance < WHEEL_ZOOM_FAR_DISTANCE) ? WHEEL_ZOOM_NEAR_FACTOR : WHEEL_ZOOM_FAR_FACTOR;
            result = outward ? distance * factor : distance / factor;
            if (outward && result < distance + WHEEL_ZOOM_MIN_OUTWARD_STEP)
                result = distance + WHEEL_ZOOM_MIN_OUTWARD_STEP;
        }

        if (result < 0.0f)
            result = 0.0f;
        if (result > s_WheelZoomMaxDistance)
            result = s_WheelZoomMaxDistance;
        return result;
    }
} // namespace

// Retail: 0x0051a210
CTurretCamera::CTurretCamera()
    : m_Tether{0.0f, 5.0f, 25.0f}
    , m_Yaw(0.0f)
    , m_TargetYaw(0.0f)
    , m_Pitch(0.0f)
    , m_TargetPitch(0.0f)
    , m_YawKeyRate(0.0f)
    , m_PitchKeyRate(0.0f)
    , m_KeyRotateRate(0.75f)
    , m_YawRotateSpeed(2.0f)
    , m_PitchRotateSpeed(1.5f)
    , m_AccelSpeed(5.0f)
    , m_MouseAimTime(0.0f)
{
}

// The zoom lasts only for this view.
// Retail: 0x0051a640
bool CTurretCamera::Activate(int const* viewRect4)
{
    static const unsigned TURRET_EVENTS[] = {USER_LOOK_ROTATE_CAMERA_LEFT, USER_LOOK_ROTATE_CAMERA_RIGHT,
                                              USER_LOOK_ROTATE_CAMERA_UP, USER_LOOK_ROTATE_CAMERA_DOWN,
                                              USER_LOOK_ROTATE_CAMERA_RESET};
    for (unsigned index = 0; index < _countof(TURRET_EVENTS); ++index)
        RegisterEvent(TURRET_EVENTS[index]);
    if (s_WheelZoom)
    {
        // Registered after the throttle wheel of the HUD, so the camera gets the wheel first.
        RegisterEvent(USER_WHEEL);
        s_TetherZAtActivate = m_Tether.z;
        s_TetherZSaved = true;
    }
    return CHUDCamera::Activate(viewRect4);
}

// The turn of this frame in radians, from the keys or the mouse. False while the mouse does not
// steer the view.
bool CTurretCamera::ReadSteering(float deltaSeconds, float& outYaw, float& outPitch)
{
    outYaw = 0.0f;
    outPitch = 0.0f;
    if ((GetClientMouseButtons() & MOUSE_BUTTON_LEFT) == 0 && !IsMouseFlightLocked())
    {
        m_MouseAimTime = 0.0f;
        outYaw = m_YawKeyRate * m_YawRotateSpeed * deltaSeconds;
        outPitch = m_PitchKeyRate * m_PitchRotateSpeed * deltaSeconds;
        return true;
    }

    // The mouse steers after a short delay, and not while mouse flight flies the ship.
    m_MouseAimTime += (float)GetClientFrameTimeCapped();
    if (m_MouseAimTime < TURRET_MOUSE_AIM_DELAY || MouseFlightSteersInTurretView())
        return false;

    // The distance of the cursor from the centre, -1 to 1.
    float const halfWidth = (float)g_RenderSurfaceWidth * 0.5f;
    float const halfHeight = (float)g_RenderSurfaceHeight * 0.5f;
    int cursorX = 0;
    int cursorY = 0;
    int cursorZ = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);
    outYaw = ((float)cursorX - halfWidth) / halfWidth * m_YawRotateSpeed * deltaSeconds;
    outPitch = ((float)cursorY - halfHeight) / halfHeight * m_PitchRotateSpeed * deltaSeconds;
    return true;
}

void CTurretCamera::MoveTargetAngles(float yaw, float pitch)
{
    if (yaw == 0.0f && pitch == 0.0f)
        return;

    // The current yaw moves along, so the view does not turn back.
    m_TargetYaw += yaw;
    if (m_TargetYaw > TURRET_YAW_WRAP)
    {
        m_TargetYaw -= TURRET_YAW_WRAP;
        m_Yaw -= TURRET_YAW_WRAP;
    }
    else if (m_TargetYaw < 0.0f)
    {
        m_TargetYaw += TURRET_YAW_WRAP;
        m_Yaw += TURRET_YAW_WRAP;
    }

    m_TargetPitch = std::clamp(m_TargetPitch + pitch, s_PitchMin, s_PitchMax);
}

// Without a ship, outView stays as it is.
// Retail: 0x0051a7d0
void CTurretCamera::ComputeView(Transform* outView, float deltaSeconds)
{
    CHUDCamera* const hud = this;

    if (GameCameraWatchedShip(hud) == nullptr)
        return;

    IObjRW* const object = GameCameraGetTarget(hud);
    Matrix const* const shipRot = &object->GetTransform().rotation;

    float yaw = 0.0f;
    float pitch = 0.0f;
    if (ReadSteering(deltaSeconds, yaw, pitch))
        MoveTargetAngles(yaw, pitch);

    // Moves towards the target angles.
    float const ease = std::min<float>(deltaSeconds * m_AccelSpeed, 1.0f);
    m_Yaw += (m_TargetYaw - m_Yaw) * ease;
    m_Pitch += (m_TargetPitch - m_Pitch) * ease;

    Matrix m = MultiplyMatrices(MultiplyMatrices(*shipRot, RotationY(-m_Yaw)), RotationX(-m_Pitch));

    hud->ApplyShake(&m);

    outView->rotation = m;
    outView->translation = object->GetPosition() + RotateVector(m, m_Tether);
}

// The view starts straight behind the ship.
// Retail: 0x0051a6a0
void CTurretCamera::Attach(IObjRW const* object)
{
    m_Yaw = 0.0f;
    m_Pitch = 0.0f;
    m_TargetYaw = 0.0f;
    m_TargetPitch = 0.0f;
    CHUDCamera::Attach(object);

    Transform view;
    TransformSetIdentity(view);
    ComputeView(&view, 0.0f);
    SetView(view);
}

// Retail: 0x0051a730
void CTurretCamera::Update(float deltaSeconds)
{
    Transform view;
    TransformSetIdentity(view);
    ComputeView(&view, deltaSeconds);
    SetView(view);
    CHUDCamera::Update(deltaSeconds);
}

// Retail: 0x0051ac20
bool CTurretCamera::OnEvent(unsigned msgID)
{
    if (HUDIsMousePickBlocked())
        return false;
    if (CHUDCamera::OnEvent(msgID))
        return true;

    const bool down = HUDCommandRecord()->KeyDown;
    switch (msgID)
    {
    case USER_LOOK_ROTATE_CAMERA_LEFT:
        m_YawKeyRate = down ? -m_KeyRotateRate : 0.0f;
        return true;
    case USER_LOOK_ROTATE_CAMERA_RIGHT:
        m_YawKeyRate = down ? m_KeyRotateRate : 0.0f;
        return true;
    case USER_LOOK_ROTATE_CAMERA_UP:
        m_PitchKeyRate = down ? -m_KeyRotateRate : 0.0f;
        return true;
    case USER_LOOK_ROTATE_CAMERA_DOWN:
        m_PitchKeyRate = down ? m_KeyRotateRate : 0.0f;
        return true;
    case USER_LOOK_ROTATE_CAMERA_RESET:
        m_Yaw = 0.0f;
        m_Pitch = 0.0f;
        m_TargetYaw = 0.0f;
        m_TargetPitch = 0.0f;
        return true;
    case USER_WHEEL:
    {
        int const wheel = GetClientMouseWheel();
        if (wheel == 0)
            return true;
        if (MouseIsArrowCursor() && Win3DWheelUnderMouse())
            return true;
        bool const outward = (wheel > 0) != s_WheelZoomInverse;
        m_Tether.z = ZoomedTetherDistance(m_Tether.z, outward, HUDCommandRecord()->Modifiers);
        return true;
    }
    default:
        return false;
    }
}

// Retail: 0x0051a2a0
const char* TurretCameraGetName()
{
    return "Turret";
}

// Retail: 0x0051a2b0
bool CTurretCamera::Load(const char* cockpitINIPath)
{
    bool ok = true;

    INIReader reader;
    if (!reader.Open(cockpitINIPath, false))
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: turret camera file not found '%s'\n",
              __FILE__, __LINE__, cockpitINIPath);
        ok = false;
    }
    reader.WarnUnknownNames(KEYS_ONLY);

    while (reader.ReadHeader())
    {
        // An obsolete [Turret] section only gives a warning.
        if (reader.IsHeader("Turret"))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: [Turret] is obsolete in file %s\n",
                  __FILE__, __LINE__, cockpitINIPath);
            continue;
        }

        if (!reader.IsHeader("TurretCamera"))
            continue;

        while (reader.ReadValue())
        {
            if (reader.IsValue("tether"))
            {
                m_Tether = reader.GetVector();
            }
            else if (reader.IsValue("yaw_rotate_speed"))
            {
                m_YawRotateSpeed = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("pitch_rotate_speed"))
            {
                m_PitchRotateSpeed = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("accel_speed"))
            {
                m_AccelSpeed = reader.GetValueFloat(0);
            }
        }
    }

    return ok;
}

char const* CTurretCamera::GetName() const
{
    return TurretCameraGetName();
}

// Restores the distance.
void CTurretCamera::Deactivate()
{
    if (s_TetherZSaved)
    {
        m_Tether.z = s_TetherZAtActivate;
        s_TetherZSaved = false;
    }
    DerivedDeactivate();
}

void CTurretCamera::DrawScene(unsigned layerFlags, unsigned unused)
{
    DrawSceneAndHUD(layerFlags, unused);
}
