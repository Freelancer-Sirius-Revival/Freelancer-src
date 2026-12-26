// The camera a cutscene puts in a fixed place. USER_CANCEL returns the view to the player.
//
// Retail: freelancer.exe, the static camera.

#pragma once

#include "GameCam.h"

struct CStaticCamera : CGameCamera
{
    bool Activate(const int* viewRect4) override;
    void Deactivate() override;
    bool HandleCommand(SpaceCommand* command) override;
};
