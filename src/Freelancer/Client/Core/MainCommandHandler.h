// The key commands for the whole game: exit, pause, full screen and screen shot.
//
// Retail: freelancer.exe, Client\main.cpp.

#pragma once

// The request to leave the session. The next frame goes to the main menu and clears it.
bool ClientQuitRequested();
void SetClientQuitRequested(bool quit);

// Returns the number of the screen shot, or -1 without a folder for it. A file that could not be
// written is not reported.
int TakeClientScreenShot();
