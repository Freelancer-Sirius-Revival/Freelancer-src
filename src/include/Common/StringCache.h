// The pool of the strings from ini files, number parsing, and the loading screen.
//
// Retail: Common.dll.

#pragma once

#include "Common/IDTypes.h"

COMMON_API const char* __cdecl StringIndex(const char* text, unsigned int index);
COMMON_API double __cdecl ParseNumber(const char* text);
// Never null; the pointer stays valid until the process ends. Equal strings (without case) share
// one pointer unless temporary is set. When the pool is full the result is the empty string.
COMMON_API char* __cdecl StringAlloc(const char* text, bool temporary);
// Names the client whose packet the calling thread handles (1 to 128, 0 for none). The log line
// about a full pool lists the bytes that the game data and each client took.
COMMON_API void __cdecl StringCacheSetSource(GameClientID clientID);
// The client that StringCacheSetSource named on this thread. 0 in single player.
COMMON_API GameClientID __cdecl StringCacheGetSource();

// The value of a field in a comma-separated list. Reads plain decimal numbers only, unlike
// ParseNumber.
COMMON_API double __cdecl ValueNum(const char* text, unsigned int index);

// Drops the index of the pool. The strings stay valid.
COMMON_API void __cdecl StringShutdown();

class ILoadingScreen
{
public:
    virtual void Refresh() = 0;
    virtual void Start() = 0;
};

COMMON_API void __cdecl RegisterLoadingScreen(ILoadingScreen* screen);
COMMON_API void __cdecl RefreshLoadingProgress();
