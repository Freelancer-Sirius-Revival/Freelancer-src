// The camera a cutscene puts in a fixed place.
//
// Retail: freelancer.exe, the static camera built by the in-flight controller.

#include "StaticCamera.h"

#include "SpaceCamera.h"
#include "Space/SpaceApp.h"
#include "Space/Letterbox.h"
#include "Interface/EventHandler.h"

// Start the letterbox before requesting cinematic invincibility.
// Retail: 0x0051e920
bool CStaticCamera::Activate(int const* viewRect4)
{
    const bool baseResult = CGameCamera::Activate(viewRect4);

    SetLetterboxTarget(LETTERBOX_AMOUNT_FULL, LETTERBOX_SLIDE_SPEED);

    NotifyCinematicView(true);

    return baseResult;
}

// Retail: 0x0051e980
void CStaticCamera::Deactivate()
{

    NotifyCinematicView(false);

    SetLetterboxTarget(LETTERBOX_AMOUNT_NONE, LETTERBOX_SLIDE_SPEED);
}

// Cancel returns the view to the player. The command stays available to others.
// Retail: 0x0051e9d0
bool CStaticCamera::HandleCommand(SpaceCommand* command)
{
    if (command->ID == USER_CANCEL)
        CSpaceApp::RequestCameraMode(SPACE_CAMERA_PLAYER);

    return false;
}
