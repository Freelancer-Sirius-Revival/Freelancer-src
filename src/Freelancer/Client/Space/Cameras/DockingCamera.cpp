// The camera that watches the player's ship dock.
//
// Retail: freelancer.exe, the docking camera.

#include "DockingCamera.h"

#include "Common/Graphics/FadeToBlack.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "SpaceCamera.h"
#include "Space/Letterbox.h"

#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"

#include <string.h>

namespace
{
    // In seconds. The fade starts this much earlier.
    const float DOCKING_ELAPSED_SEED = 0.1f;

    // Null without a ship.
    IObjRW* GetPlayerShipObjRW()
    {
        return ObjRwFromWatchable(GetPlayerShipWatcher());
    }
} // namespace

// Retail: 0x0051ea20
CDockingCamera::CDockingCamera()
    : m_FadePending(false)
    , m_TotalSeconds(0.0f)
    , m_ElapsedSeconds(0.0f)
{
}

// Cancel steering and strafing even when the watched object stays the same.
// Retail: 0x0051eaa0
void CDockingCamera::Attach(IObjRW* object)
{
    // The ship stops steering and strafing, because the docking sequence flies it.
    ResetPlayerBehaviorDirection();
    SetPlayerStrafeBurst(STRAFE_NONE);

    CWatchable const* const target =
        (object != nullptr) ? static_cast<CWatchable const*>(object) : nullptr;

    if (target != m_Watched.Target())
        m_Watched.Set(target);
}

// Retail: 0x0051ea50
bool CDockingCamera::Activate(int const* viewRect4)
{
    const bool baseResult = CGameCamera::Activate(viewRect4);

    SetLetterboxTarget(LETTERBOX_AMOUNT_FULL, LETTERBOX_SLIDE_SPEED);

    m_FadePending = false;

    return baseResult;
}

// Retail: 0x0051ea80
void CDockingCamera::Deactivate()
{
    SetLetterboxTarget(LETTERBOX_AMOUNT_NONE, LETTERBOX_SLIDE_SPEED);

    m_FadePending = false;
}

// Track the ship from a fixed point. The fade countdown continues if the ship disappears.
// Retail: 0x0051eae0
void CDockingCamera::Update(float deltaSeconds)
{
    IObjRW* const ship = GetPlayerShipObjRW();
    if (ship != nullptr)
    {
        // The camera only turns.
        WorldXform.rotation = LookMatrixYup(ship->GetPosition() - WorldXform.translation);
        MarkViewDirty();
    }

    if (!m_FadePending)
        return;

    m_ElapsedSeconds += deltaSeconds;

    // The screen is black when the sequence ends.
    if (m_TotalSeconds - m_ElapsedSeconds >= GetFadeDuration())
        return;

    m_FadePending = false;
    FadeOut();
}

// Retail: 0x0051ebd0
void CDockingCamera::BeginSequence(float seconds)
{
    m_FadePending = true;
    m_TotalSeconds = seconds;
    m_ElapsedSeconds = DOCKING_ELAPSED_SEED;
}
