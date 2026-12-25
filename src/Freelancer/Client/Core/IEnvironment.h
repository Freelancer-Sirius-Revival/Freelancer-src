// The base of the client states, and their types.
//
// Retail: freelancer.exe, the IInputEvent / IEnvironment hierarchy.

#pragma once

enum ClientState : int;

enum EnvironmentType : int
{
    ENVIRONMENT_SPACE = 0,            // CSpaceApp
    ENVIRONMENT_GAMEFLOW = 1,         // CGF, the base
    ENVIRONMENT_INTRO = 2,            // CIntroFocus
    ENVIRONMENT_MISSION_BRIEFING = 3,  // CMissionBriefing
};

struct IEnvironment
{
    virtual EnvironmentType GetEnvironmentType() const = 0;
    // Once, when the engine starts.
    virtual void PreInit() = 0;
    // Once, when the program ends.
    virtual void Shutdown() = 0;
    virtual void Resize(int width, int height) = 0;
    // False ends the program, except in the main menu.
    virtual bool Init(int param) = 0;
    virtual void Destroy() = 0;
    // Draws one frame and returns the next state.
    virtual ClientState Update(float deltaSeconds) = 0;
};
