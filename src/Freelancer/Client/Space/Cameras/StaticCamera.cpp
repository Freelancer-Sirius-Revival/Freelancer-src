// The static in-flight camera: activate, deactivate and the event slot that hands the view back.
//
// The class is declared in StaticCamera.h.
//
// Retail: freelancer.exe, the static camera built by the in-flight controller.

#include "StaticCamera.h"

#include "SpaceCamera.h"
#include "Space/SpaceApp.h"
#include "Space/Letterbox.h"
#include "Interface/EventHandler.h"

void StaticCameraConstruct(CStaticCamera* cam)
{
    // The controller runs the CGameCamera constructor directly; there is no constructor of its
    // own, so the class has no fields.
    cam->Construct();
}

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
    // The base Deactivate() does nothing and is not called.

    // The reverse of activate's order: notify BEFORE the bars here, AFTER them there.
    NotifyCinematicView(false);

    SetLetterboxTarget(LETTERBOX_AMOUNT_NONE, LETTERBOX_SLIDE_SPEED);
}

// Cancel returns the view to the player but leaves the command available for further routing.
// Retail: 0x0051e9d0
bool CStaticCamera::HandleCommand(SpaceCommand* command)
{
    if (command->ID == USER_CANCEL)
        CSpaceApp::RequestCameraMode("player");

    // Always false, whether or not the event matched.
    return false;
}
