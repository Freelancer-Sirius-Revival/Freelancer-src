// The turret camera: ctor, ini loader, attach, activate, per-frame update and the view solver.
//
// The class is declared in TurretCamera.h.
//
// Retail: freelancer.exe, Client\space\Cockpit.cpp (the turret camera).

#include "TurretCamera.h"

#include "FirstPersonCamera.h"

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
#include "Space/PlayerBehavior.h"
#include "X86Math/X86Math.h"

#include <cstddef>
#include <math.h>
#include <string.h>

// Helpers local to this file.
namespace
{
    // ComputeView()'s constants.
    const float TURRET_YAW_WRAP = TWO_PI_FLOAT;
    const float TURRET_MOUSE_AIM_DELAY = 0.25f;

    // The bit of GetClientMouseButtons() for the left button.
    constexpr unsigned MOUSE_BUTTON_LEFT = 0x1;

    // A wheel notch without modifier keys multiplies the distance by WHEEL_ZOOM_NEAR_FACTOR
    // below WHEEL_ZOOM_FAR_DISTANCE and by WHEEL_ZOOM_FAR_FACTOR beyond; outwards it moves by
    // at least WHEEL_ZOOM_MIN_OUTWARD_STEP.
    constexpr float WHEEL_ZOOM_FAR_DISTANCE = 5000.0f;
    constexpr float WHEEL_ZOOM_NEAR_FACTOR = 1.5f;
    constexpr float WHEEL_ZOOM_FAR_FACTOR = 1.1f;
    constexpr float WHEEL_ZOOM_MIN_OUTWARD_STEP = 1.0f;

    // The limits of the camera's target pitch: in degrees as decomp_extended.ini gives them, and
    // in radians as ComputeView() clamps with them (pi/3 and -pi/3).
    float s_PitchMaxDegrees = 60.0f;
    float s_PitchMinDegrees = -60.0f;
    float s_PitchMax = 1.0471975803375244f;
    float s_PitchMin = -1.0471975803375244f;

    // Derives the radian limits again after decomp_extended.ini has set a pitch key.
    void UpdatePitchLimits()
    {
        s_PitchMax = (float)((double)s_PitchMaxDegrees * DEGREES_TO_RADIANS_DOUBLE);
        s_PitchMin = (float)((double)s_PitchMinDegrees * DEGREES_TO_RADIANS_DOUBLE);
    }

    const DecompExtended::Key TURRET_CAMERA_KEYS[] = {
        DecompExtended::Float("TurretView", "camera_pitch_max", &s_PitchMaxDegrees, 60.0f,
                            DecompExtended::SIDE_CLIENT, "degrees",
                            "Maximum upward angle of the turret camera.")
            .Range(0.0, 90.0),
        DecompExtended::Float("TurretView", "camera_pitch_min", &s_PitchMinDegrees, -60.0f,
                            DecompExtended::SIDE_CLIENT, "degrees",
                            "Lower pitch limit of the turret camera.")
            .Range(-90.0, 0.0),
    };

    DecompExtended::Registration s_TurretCameraKeysRegistration(TURRET_CAMERA_KEYS,
                                                               UpdatePitchLimits);

    // The mouse wheel moves the camera's distance behind the ship ([TurretView] wheel_zoom,
    // wheel_zoom_max_distance, wheel_zoom_inverse), and the distance the turret view started
    // with, restored when the view closes.
    bool s_WheelZoom = true;
    float s_WheelZoomMaxDistance = 1000.0f;
    bool s_WheelZoomInverse = true;
    bool s_TetherZSaved = false;
    float s_TetherZAtActivate = 0.0f;

    const DecompExtended::Key TURRET_ZOOM_KEYS[] = {
        DecompExtended::Bool("TurretView", "wheel_zoom", &s_WheelZoom, true,
                           DecompExtended::SIDE_CLIENT,
                           "In the turret view the mouse wheel moves the camera nearer to the "
                           "ship (wheel down) or farther away (wheel up) in place of the "
                           "throttle: by a factor of 1.5 a notch up to 5000 m, by 1.1 beyond; "
                           "with Shift by 10000 m, Ctrl 1000 m, Alt 100 m, Shift+Ctrl 10 m, "
                           "Ctrl+Alt 1 m. The distance returns to the camera file's tether when "
                           "the view closes. In multiplayer this gives the player a view of the "
                           "surroundings from far away; servers that forbid it need their own "
                           "check."),
        DecompExtended::Float("TurretView", "wheel_zoom_max_distance", &s_WheelZoomMaxDistance,
                            1000.0f, DecompExtended::SIDE_CLIENT, "m",
                            "Maximum distance behind the ship when wheel_zoom is enabled.")
            .AtLeast(0.0),
        DecompExtended::Bool("TurretView", "wheel_zoom_inverse", &s_WheelZoomInverse, true,
                           DecompExtended::SIDE_CLIENT,
                           "Reverses the wheel_zoom directions: wheel up moves the camera "
                           "nearer."),
    };

    DecompExtended::Registration s_TurretZoomKeysRegistration(TURRET_ZOOM_KEYS);

    // The camera distance after one wheel notch (outward true: farther) with the modifier keys
    // of the event (KEY_MOD_*).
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
            // A distance near 0 still moves out.
            if (outward && result < distance + WHEEL_ZOOM_MIN_OUTWARD_STEP)
                result = distance + WHEEL_ZOOM_MIN_OUTWARD_STEP;
        }

        if (result < 0.0f)
            result = 0.0f;
        if (result > s_WheelZoomMaxDistance)
            result = s_WheelZoomMaxDistance;
        return result;
    }

    // {orientation, position} into the camera's world transform.
    void StoreWorldView(CTurretCamera* cam, const Transform* view)
    {
        CSpaceCamera* const space = SpaceCameraOf(cam);
        space->WorldXform.rotation = view->rotation;
        space->WorldXform.translation = view->translation;
    }
} // namespace

// Retail: 0x0051a210
void CTurretCamera::Construct()
{
    // Z of the tether goes in first, then X and Y.
    CHUDCamera::Construct();

    m_Tether.z = 25.0f;
    m_Tether.x = 0.0f;
    m_Tether.y = 5.0f;

    m_Yaw = 0.0f;
    m_TargetYaw = 0.0f;
    m_Pitch = 0.0f;
    m_TargetPitch = 0.0f;
    m_YawKeyRate = 0.0f;
    m_PitchKeyRate = 0.0f;

    m_KeyRotateRate = 0.75f;       // nothing in the ini can move this
    m_YawRotateSpeed = 2.0f;
    m_PitchRotateSpeed = 1.5f;
    m_AccelSpeed = 5.0f;

    // m_MouseAimTime is not written here: the controller lives in zeroed static storage
    // (g_SpaceApp).
}

// With wheel zoom enabled, save the original tether and intercept the wheel before the throttle.
// Retail: 0x0051a640
bool CTurretCamera::Activate(int const* viewRect4)
{
    // The five turret ids registered on the event handler, then CHUDCamera's activate.
    static const unsigned TURRET_EVENTS[] = {USER_LOOK_ROTATE_CAMERA_LEFT, USER_LOOK_ROTATE_CAMERA_RIGHT,
                                              USER_LOOK_ROTATE_CAMERA_UP, USER_LOOK_ROTATE_CAMERA_DOWN,
                                              USER_LOOK_ROTATE_CAMERA_RESET};
    for (unsigned index = 0; index < _countof(TURRET_EVENTS); ++index)
        RegisterEvent(TURRET_EVENTS[index]);
    if (s_WheelZoom)
    {
        // Registered after the HUD's throttle wheel, so the camera sees the wheel first.
        RegisterEvent(USER_WHEEL);
        s_TetherZAtActivate = m_Tether.z;
        s_TetherZSaved = true;
    }
    return CHUDCamera::Activate(viewRect4);
}

// A missing ship returns true and leaves the caller's identity transform intact.
// Retail: 0x0051a7d0
bool CTurretCamera::ComputeView(Transform* outView, float deltaSeconds, bool)
{
    // The third argument (true from the attach, false from the update) is never read.
    CHUDCamera* const hud = this;

    // Not a watched ship (CObject::CLASS_SHIP) -> true.
    if (GameCameraWatchedShip(hud) == nullptr)
        return true;

    IObjRW* const object = GameCameraGetTarget(hud);
    Matrix const* const shipRot = &object->GetTransform().rotation;

    // This frame's yaw (a float) and pitch (kept double).
    float yaw = 0.0f;
    double pitch = 0.0;
    bool steer = true;
    if ((GetClientMouseButtons() & MOUSE_BUTTON_LEFT) == 0 && !IsMouseFlightLocked())
    {
        // Keys: the clock resets; each non-zero key rate (only an ordered zero skips) times its
        // speed and dt.
        m_MouseAimTime = 0.0f;
        if (m_YawKeyRate != 0.0f)
            yaw = (float)((double)m_YawRotateSpeed * m_YawKeyRate *
                                     deltaSeconds);
        if (m_PitchKeyRate != 0.0f)
            pitch = (double)m_PitchRotateSpeed * m_PitchKeyRate * deltaSeconds;
    }
    else
    {
        // Left button held or mouse flight locked: the clock runs (compared unrounded); under
        // 0.25s (or unordered) nothing steers yet, and nothing ever while mouse flight flies
        // the ship in the turret view.
        const double clock = GetClientFrameTimeCapped() + m_MouseAimTime;
        m_MouseAimTime = (float)clock;
        if (!(clock >= TURRET_MOUSE_AIM_DELAY) || g_TurretViewMouseFliesShip)
        {
            steer = false;
        }
        else
        {
            // The cursor's offset from the surface centre, normalised, times speed and dt.
            const double halfW = (double)(int)g_RenderSurfaceWidth * 0.5f;
            const double halfH = (double)(int)g_RenderSurfaceHeight * 0.5f;
            int cursorX = 0;
            int cursorY = 0;
            int cursorZ = 0;
            GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);
            yaw = (float)(((double)cursorX - halfW) / halfW *
                                     m_YawRotateSpeed * deltaSeconds);
            pitch = ((double)cursorY - halfH) / halfH * m_PitchRotateSpeed *
                    deltaSeconds;
        }
    }

    // Unless both are an ordered zero, move the targets.
    if (steer && (yaw != 0.0f || pitch != 0.0))
    {
        // Yaw target, wrapped into [0, 2*pi] by moving the current yaw along.
        const double yawTarget = (double)yaw + m_TargetYaw;
        m_TargetYaw = (float)yawTarget;
        if (yawTarget > TURRET_YAW_WRAP)
        {
            m_TargetYaw = (float)(yawTarget - TURRET_YAW_WRAP);
            this->m_Yaw = (float)((double)this->m_Yaw - TURRET_YAW_WRAP);
        }
        else if (yawTarget < 0.0)
        {
            m_TargetYaw = (float)(yawTarget + TURRET_YAW_WRAP);
            this->m_Yaw = (float)((double)this->m_Yaw + TURRET_YAW_WRAP);
        }

        // Pitch target, clamped to [s_PitchMin, s_PitchMax].
        const double pitchTarget = pitch + m_TargetPitch;
        m_TargetPitch = (float)pitchTarget;
        if (pitchTarget > s_PitchMax)
            m_TargetPitch = s_PitchMax;
        else if (pitchTarget < s_PitchMin)
            m_TargetPitch = s_PitchMin;
    }

    // Ease the current angles towards the targets by dt * accel_speed; over 1.0f they snap.
    {
        const double ease = (double)deltaSeconds * m_AccelSpeed;
        if (ease > 1.0f)
        {
            this->m_Yaw = m_TargetYaw;
            this->m_Pitch = m_TargetPitch;
        }
        else
        {
            this->m_Yaw = (float)(
                ((double)m_TargetYaw - this->m_Yaw) * ease + this->m_Yaw);
            this->m_Pitch = (float)(
                ((double)m_TargetPitch - this->m_Pitch) * ease + this->m_Pitch);
        }
    }

    // The ship's rotation turned by -yaw (columns 0 and 2; cos rounded to float, sin kept double).
    Matrix m = *shipRot;
    {
        const double angle = -(double)this->m_Yaw;
        const float cosA = (float)cos(angle);
        const double sinA = sin(angle);
        for (int row = 0; row < 3; ++row)
        {
            const double a = m.e[row][0];
            const double c = m.e[row][2];
            m.e[row][0] = (float)((double)cosA * a - sinA * c);
            m.e[row][2] = (float)(a * sinA + (double)cosA * c);
        }
    }
    // Then by -pitch (columns 1 and 2).
    {
        const double angle = -(double)this->m_Pitch;
        const float cosB = (float)cos(angle);
        const double sinB = sin(angle);
        for (int row = 0; row < 3; ++row)
        {
            const double b = m.e[row][1];
            const double c = m.e[row][2];
            m.e[row][1] = (float)((double)cosB * b + sinB * c);
            m.e[row][2] = (float)((double)cosB * c - b * sinB);
        }
    }

    // CameraOrientFromForwardAndUp() with the ship's up column into a matrix nothing reads; the
    // call is dead.
    {
        const Vector up = {shipRot->e[0][1], shipRot->e[1][1], shipRot->e[2][1]};
        Matrix discarded;
        CameraOrientFromForwardAndUp(&discarded, &m, &up);
    }

    hud->ApplyShake(&m);

    // The tether through the orientation, using the math engine the cockpit cameras share.
    Vector offset;
    MathEngineCached(g_FirstPersonMathEngine)->TransformMatrix(offset, m, m_Tether);

    // The watcher is read again.
    IObjRW* const again = GameCameraGetTarget(hud);
    Vector const& shipPos = again->GetPosition();

    outView->rotation = m;
    outView->translation.x = offset.x + shipPos.x;
    outView->translation.y = offset.y + shipPos.y;
    outView->translation.z = offset.z + shipPos.z;
    return false;
}

// Centre both angles and their targets before placing the camera at the tether distance.
// Retail: 0x0051a6a0
void CTurretCamera::Attach(IObjRW* object)
{
    // The view solve's answer is ignored.
    m_Yaw = 0.0f;
    m_Pitch = 0.0f;
    m_TargetYaw = 0.0f;
    m_TargetPitch = 0.0f;
    CHUDCamera::Attach(object);

    Transform view;
    TransformSetIdentity(view);
    ComputeView(&view, 0.0f, true);
    SpaceCameraOf(this)->MarkViewDirty();
    StoreWorldView(this, &view);
}

// Retail: 0x0051a730
void CTurretCamera::Update(float deltaSeconds)
{
    Transform view;
    TransformSetIdentity(view);
    ComputeView(&view, deltaSeconds, false);
    StoreWorldView(this, &view);
    SpaceCameraOf(this)->MarkViewDirty();
    CHUDCamera::Update(deltaSeconds);
}

// Rotation keys set rates for ComputeView. Wheel events adjust the tether immediately.
// Retail: 0x0051ac20
bool CTurretCamera::OnEvent(unsigned msgID)
{
    if (HUDIsMousePickBlocked())
        return false;
    if (CHUDCamera::OnEvent(msgID))
        return true;

    // The record's key-down byte decides between +/-m_KeyRotateRate and 0.
    const bool down = HUDCommandRecord()->KeyDown != 0;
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
        // Recentre.
        m_Yaw = 0.0f;
        m_Pitch = 0.0f;
        m_TargetYaw = 0.0f;
        m_TargetPitch = 0.0f;
        return true;
    case USER_WHEEL:
    {
        // [TurretView] wheel_zoom: registered only with the key on.
        int const wheel = GetClientMouseWheel();
        if (wheel == 0)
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
    // Same shape as the rear-view loader, four keys instead of one.
    bool ok = true;

    INIReader reader;
    if (!reader.Open(cockpitINIPath, false))
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: turret camera file not found '%s'\n",
              __FILE__, __LINE__, cockpitINIPath);
        ok = false;
    }

    while (reader.ReadHeader())
    {
        // [Turret] is recognised only to warn, like [ThirdPerson] and [RearView].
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
                const float x = reader.GetValueFloat(0);
                const float y = reader.GetValueFloat(1);
                const float z = reader.GetValueFloat(2);
                m_Tether = {x, y, z};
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

char const* CTurretCamera::GetName()
{
    return TurretCameraGetName();
}

// Restore the tether saved on entry so zoom lasts only for this view.
void CTurretCamera::Deactivate()
{
    if (s_TetherZSaved)
    {
        m_Tether.z = s_TetherZAtActivate;
        s_TetherZSaved = false;
    }
    DerivedDeactivate();
}

void CTurretCamera::DrawScene(unsigned layerFlags, unsigned param2)
{
    DrawSceneAndHUD(layerFlags, param2);
}
