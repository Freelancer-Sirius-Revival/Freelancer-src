// The client state interface IEnvironment, the base of every client state object (CGF, CSpaceApp,
// CIntroFocus, CMissionBriefing), and the environment type ids.
//
// Retail: freelancer.exe, the IInputEvent / IEnvironment hierarchy.

#pragma once

// The client state ids (ClientState.h).
enum ClientState : int;

// IEnvironment::GetEnvironmentType's answers.
enum EnvironmentType : int
{
    ENVIRONMENT_SPACE = 0,            // CSpaceApp
    ENVIRONMENT_GAMEFLOW = 1,         // CGF, the base
    ENVIRONMENT_INTRO = 2,            // CIntroFocus
    ENVIRONMENT_MISSION_BRIEFING = 3,  // CMissionBriefing
};

// The base of CGF (GF.cpp), CSpaceApp (SpaceApp.h, which also derives from CEventHandler),
// CIntroFocus (MenuNavState.cpp) and CMissionBriefing (MissionBriefing.cpp). Input reaches the
// states through the Win3D manager and CEventHandler.
struct IEnvironment
{
    // The environment type (EnvironmentType).
    virtual EnvironmentType GetEnvironmentType() = 0;
    // Once, from InitializeEngine. Empty in CSpaceApp and CIntroFocus.
    virtual void PreInit() = 0;
    // Once, from the atexit teardown. Empty in CIntroFocus.
    virtual void Shutdown() = 0;
    // The render surface size. Empty in CMissionBriefing.
    virtual void Resize(int width, int height) = 0;
    // A failed Init returns the caller to a null state. The menu ignores the result.
    virtual bool Init(int param) = 0;
    // Leaves the state.
    virtual void Destroy() = 0;
    // One frame; the answer is the next state id (CLIENT_STATE_STAY = stay).
    virtual ClientState Update(float deltaSeconds) = 0;
};
