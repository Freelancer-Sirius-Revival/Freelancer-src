// The function of the BasePop controller (BasePop.cpp) for other controllers.
//
// Retail: Content.dll.

#pragma once

#include "Common/IDTypes.h"

// True when BasePop put characters into the room the player is in.
bool __cdecl BasePopHasPlayer(GameClientID playerID);
