// The death camera: shake, then drift, after the player's ship is destroyed.
//
// The in-flight controller's constructor builds it inline; the class is declared in
// DeathCamera.h.
//
// Retail: freelancer.exe, the death camera built by the in-flight controller.

#include "DeathCamera.h"

#include "Common/IObjInspectImpl.h"
#include "Common/Solar.h"

#include "X86Math/X86Math.h"

#include <algorithm>

// Helpers local to this file.
namespace
{
    // The four literals the controller writes after the base ctor.
    const float DEATH_DRIFT_SPEED = 1.0f;
    const float DEATH_SHAKE_DURATION = 1.5f;
    const float DEATH_DRIFT_DAMPING = 0.85f;
    const float DEATH_MAX_DRIFT_SPEED = 100.0f;

    // The attach slot's override for a live ship: half the speed cap, and the same damping the
    // controller already wrote -- written again.
    const float DEATH_SHIP_MAX_DRIFT_SPEED = 50.0f;

    // The no-object drift direction: straight along -X.
    const float DEATH_FALLBACK_DIRECTION_X = -1.0f;

    // The shake lives inside a two-second window.
    const float SHAKE_WINDOW_SECONDS = 2.0f;

    const float SHAKE_TIME_SCALE = 0.5f;

    // The amplitude is quadratic in the time left.
    const float SHAKE_AMPLITUDE_SCALE = 0.03f;

    // The object class mask Attach() tests. All of its bits must be set.
    const unsigned EQ_OBJ_SHIP_TYPE_MASK = CObject::CLASS_SHIP;
} // namespace

CDeathCamera::CDeathCamera()
    : DriftSpeed(DEATH_DRIFT_SPEED)
    , ShakeDuration(DEATH_SHAKE_DURATION)
    , DriftDamping(DEATH_DRIFT_DAMPING)
    , MaxDriftSpeed(DEATH_MAX_DRIFT_SPEED)
{
}

// Capture the starting velocity for drift. The death sequence supplies the shake timer.
// Retail: 0x00549470
void CDeathCamera::Attach(IObjRW* object)
{
    CWatchable const* const target =
        (object != nullptr) ? static_cast<CWatchable const*>(object) : nullptr;

    if (target != this->m_Watched.Target())
        this->m_Watched.Set(target);

    // With nothing watched, the drift points along -X.
    IObjRW* const watchee = WatchedObject(this->m_Watched);
    if (watchee == nullptr)
    {
        DriftDirection = {DEATH_FALLBACK_DIRECTION_X, 0.0f, 0.0f};
        return;
    }

    // A ship in an atmosphere gets a lower speed cap.
    CObject const* const watchedObject = static_cast<IObjInspectImpl*>(watchee)->GetCObject();
    if (watchedObject != nullptr &&
        ((unsigned)watchedObject->ObjectClass & EQ_OBJ_SHIP_TYPE_MASK) == EQ_OBJ_SHIP_TYPE_MASK &&
        static_cast<CShip const*>(watchedObject)->GetAtmosphereSolar() != nullptr)
    {
        MaxDriftSpeed = DEATH_SHIP_MAX_DRIFT_SPEED;
        DriftDamping = DEATH_DRIFT_DAMPING;
    }

    IObjInspect* const inspect = watchee;
    const Vector velocity = inspect->GetVelocity();
    DriftDirection = velocity;

    // The drift is CLAMPED, not normalised: a slow wreck drifts slowly, a fast one is capped.
    float const length = Length(DriftDirection);
    if (length > MaxDriftSpeed)
        DriftDirection *= MaxDriftSpeed / length;
}

// Retail: 0x00549450
bool CDeathCamera::IsFinished()
{
    // Exact equality with 0.0 only (NaN is false).
    return ShakeTimer == 0.0f;
}

// A frame that reaches zero still applies the final shake and drift step.
// Retail: 0x00549620
void CDeathCamera::Update(float deltaSeconds)
{
    // It asks IsFinished() first; a finished camera does nothing, not even copy its orientation
    // out.
    if (IsFinished())
        return;

    // The timer runs down and is clamped at zero, which keeps the equality test above
    // reachable.
    ShakeTimer = std::max<float>(ShakeTimer - deltaSeconds, 0.0f);

    // The shake only happens during the first two seconds.
    float const elapsed = ShakeDuration - ShakeTimer;
    if (elapsed < SHAKE_WINDOW_SECONDS)
    {
        // Amplitude falls off with the SQUARE of the time left in the window.
        float const timeLeft = (SHAKE_WINDOW_SECONDS - elapsed) * SHAKE_TIME_SCALE;
        float const amplitude = timeLeft * timeLeft * SHAKE_AMPLITUDE_SCALE;
        ShakeOrientation = MultiplyMatrices(RandomShakeRotation(amplitude), ShakeOrientation);
    }

    CSpaceCamera* const base = this;

    base->WorldXform.rotation = ShakeOrientation;

    // The drift decays, then moves the camera one step along the drift direction.
    DriftSpeed = std::max<float>(DriftSpeed - deltaSeconds * DriftDamping, 0.0f);
    DriftPosition += DriftDirection * (deltaSeconds * DriftSpeed);

    base->WorldXform.translation = DriftPosition;
    base->MarkViewDirty();
}
