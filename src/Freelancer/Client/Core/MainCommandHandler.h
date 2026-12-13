// Declarations of the quit flag and the screen shot function of the global key-command handler
// object in MainCommandHandler.cpp.
//
// Retail: freelancer.exe, Client\main.cpp.

#pragma once

// main.cpp's global key-command handler: its constructor registers USER_EXIT_GAME, USER_PAUSE,
// USER_RESET, USER_FULLSCREEN and USER_SCREEN_SHOT, OnEvent handles them (USER_FULLSCREEN
// switches between full screen and a window), and the CEventHandler destructor unregisters them
// at exit.
//
// The object is a file-scope static in MainCommandHandler.cpp; nothing else calls into it.

// "Leave the session" flag. USER_EXIT_GAME sets it, as do the space state, the frame and the
// state machine; TickClientFrame (FrameTick.cpp) reads it: a set flag sends the frame to
// CLIENT_STATE_MENU (CIntroFocus) and is cleared there.
bool ClientQuitRequested();
void SetClientQuitRequested(bool quit);

// Pick the next free number using the configured format and optional place names.
// Return the number, or -1 if GetScreenShotPath fails.
int TakeClientScreenShot();
