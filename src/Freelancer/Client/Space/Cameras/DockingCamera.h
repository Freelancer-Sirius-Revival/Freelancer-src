// The camera that watches the player's ship fly into a docking ring or to a mooring point. It stays
// in place, turns after the ship and fades the screen out at the end of the sequence.
//
// Retail: freelancer.exe, the docking camera.

#pragma once

#include "GameCam.h"

struct CDockingCamera : CGameCamera
{
    void Attach(const IObjRW* object) override;
    bool Activate(const int* viewRect4) override;
    void Deactivate() override;
    void Update(float deltaSeconds) override;

private:
    bool m_FadePending;
    float         m_TotalSeconds;      // the length of the docking sequence
    float         m_ElapsedSeconds;

public:
    CDockingCamera();

    // seconds: the length of the docking sequence.
    void BeginSequence(float seconds);
};
