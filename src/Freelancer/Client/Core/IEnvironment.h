// The client state interfaces IInputEvent and IEnvironment, the two bases of every client
// state object (CGF, CSpaceApp, CIntroFocus, CMissionBriefing), and the environment type ids.
//
// Retail: freelancer.exe, the IInputEvent / IEnvironment hierarchy.

#pragma once

// Every client state object derives from IEnvironment, which derives from IInputEvent: CGF
// (GF.cpp), CSpaceApp (SpaceApp.h, which also derives from CEventHandler), CIntroFocus
// (MenuNavState.cpp) and CMissionBriefing (MissionBriefing.cpp). No other class has either base,
// and no virtual function is a destructor.
//
// The five window-message handlers (the message-shaped arguments, a bool answer) are in
// IInputEvent and the rest in IEnvironment.
//
// The functions declared before GetEnvironmentType are called by nothing; the window procedure
// feeds input through the Win3D manager and CEventHandler, not through them.
//
// The state machine calls OnEntryAnnounced on the state it enters next while the current state
// stays. The input handlers are named after the input command the CSpaceApp bodies build from
// their arguments (USER_KEY, USER_MOVE, USER_BUTTON, USER_WHEEL). Functions with no shared
// meaning keep SlotNN.

struct IInputEvent
{
    // A key message (a, message, wParam, lParam).
    virtual bool OnKeyMessage(unsigned a, unsigned message, unsigned wParam, unsigned lParam) = 0;
    virtual bool Slot01(unsigned a, unsigned b, unsigned c) = 0;
    // A mouse move (a, wParam, packed lParam).
    virtual bool OnMouseMove(unsigned a, unsigned wParam, unsigned long packed) = 0;
    // A mouse button (a, message, wParam, packed lParam).
    virtual bool OnMouseButton(unsigned a, unsigned message, unsigned wParam,
                               unsigned long packed) = 0;
    // A mouse wheel turn (a, wParam with the key-state bits, packed lParam).
    virtual bool OnMouseWheel(unsigned a, unsigned wParam, unsigned packed) = 0;
};

// IEnvironment::GetEnvironmentType's answers.
enum EnvironmentType : int
{
    ENVIRONMENT_SPACE = 0,            // CSpaceApp
    ENVIRONMENT_GAMEFLOW = 1,         // CGF, the base
    ENVIRONMENT_INTRO = 2,            // CIntroFocus
    ENVIRONMENT_MISSION_BRIEFING = 3,  // CMissionBriefing
};

struct IEnvironment : public IInputEvent
{
    // CGF forwards to ReleaseHoveredHotspot; the others are empty.
    virtual void Slot05() = 0;
    // Empty in all four classes.
    virtual void Slot06(unsigned a) = 0;
    // The environment type (EnvironmentType).
    virtual int GetEnvironmentType() = 0;
    // Once, from InitializeEngine. Empty in CSpaceApp and CIntroFocus.
    virtual void PreInit() = 0;
    // Once, from the atexit teardown. Empty in CIntroFocus.
    virtual void Shutdown() = 0;
    // Empty in all four classes.
    virtual void OnEntryAnnounced() = 0;
    // The render surface size. Empty in CMissionBriefing.
    virtual void Resize(int width, int height) = 0;
    // A failed Init returns the caller to a null state. The menu ignores the result.
    virtual bool Init(int param) = 0;
    // Leaves the state.
    virtual void Destroy() = 0;
    // One frame; the answer is the next state id (CLIENT_STATE_STAY = stay).
    virtual int Update(float deltaSeconds) = 0;
};
