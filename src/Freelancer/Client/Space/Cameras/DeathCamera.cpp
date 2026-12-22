// The camera after the player's ship is destroyed: it shakes, then drifts away.
//
// Retail: freelancer.exe, the death camera built by the in-flight controller.

#include "DeathCamera.h"

#include "Common/IObjInspectImpl.h"
#include "Common/Solar.h"

#include "X86Math/X86Math.h"

#include <algorithm>

namespace
{
    // In metres per second, seconds, and speed lost per second.
    const float DEATH_DRIFT_SPEED = 1.0f;
    const float DEATH_SHAKE_DURATION = 1.5f;
    const float DEATH_DRIFT_DAMPING = 0.85f;
    const float DEATH_MAX_DRIFT_SPEED = 100.0f;

    // For a ship in an atmosphere.
    const float DEATH_SHIP_MAX_DRIFT_SPEED = 50.0f;

    // The camera drifts along -x when there is no object.
    const float DEATH_FALLBACK_DIRECTION_X = -1.0f;

    // The shake ends after this time.
    const float SHAKE_WINDOW_SECONDS = 2.0f;

    const float SHAKE_TIME_SCALE = 0.5f;

    // In radians, at the start.
    const float SHAKE_AMPLITUDE_SCALE = 0.03f;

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

    IObjRW* const watchee = WatchedObject(this->m_Watched);
    if (watchee == nullptr)
    {
        DriftDirection = {DEATH_FALLBACK_DIRECTION_X, 0.0f, 0.0f};
        return;
    }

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

    // A slow wreck drifts slowly.
    float const length = Length(DriftDirection);
    if (length > MaxDriftSpeed)
        DriftDirection *= MaxDriftSpeed / length;
}

// Retail: 0x00549450
bool CDeathCamera::IsFinished()
{
    return ShakeTimer == 0.0f;
}

// A frame that reaches zero still applies the final shake and drift step.
// Retail: 0x00549620
void CDeathCamera::Update(float deltaSeconds)
{
    if (IsFinished())
        return;

    // Stops at exactly 0, which IsFinished tests.
    ShakeTimer = std::max<float>(ShakeTimer - deltaSeconds, 0.0f);

    float const elapsed = ShakeDuration - ShakeTimer;
    if (elapsed < SHAKE_WINDOW_SECONDS)
    {
        // Falls with the square of the time left.
        float const timeLeft = (SHAKE_WINDOW_SECONDS - elapsed) * SHAKE_TIME_SCALE;
        float const amplitude = timeLeft * timeLeft * SHAKE_AMPLITUDE_SCALE;
        ShakeOrientation = MultiplyMatrices(RandomShakeRotation(amplitude), ShakeOrientation);
    }

    CSpaceCamera* const base = this;

    base->WorldXform.rotation = ShakeOrientation;

    DriftSpeed = std::max<float>(DriftSpeed - deltaSeconds * DriftDamping, 0.0f);
    DriftPosition += DriftDirection * (deltaSeconds * DriftSpeed);

    base->WorldXform.translation = DriftPosition;
    base->MarkViewDirty();
}
