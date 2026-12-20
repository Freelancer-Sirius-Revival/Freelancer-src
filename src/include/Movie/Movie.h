// The public surface of movie.dll, the startup-movie player: the exported MediaPlayer namespace.
//
// Declared once here. freelancer.exe links the import library and calls SetApproach, Startup,
// PlayMovie, UpdateMovie, StopMovie and Shutdown directly; FreeMovie is exported but not called
// by the executable. The player behind them is MoviePlayer (src/Engine/Movie/MoviePlayer.h).
//
// Retail: movie.dll, namespace MediaPlayer.

#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#if defined(MOVIE_EXPORTS)
#define MOVIE_API __declspec(dllexport)
#else
#define MOVIE_API __declspec(dllimport)
#endif

namespace MediaPlayer
{
    // Inside the namespace, which is part of the decorated name of SetApproach.
    enum Approach
    {
        APPROACH_STANDARD = 0, // the DirectShow player
        APPROACH_MCI = 2,      // the MCI player of the original, which the decomp does not have
    };

    // Has no effect.
    MOVIE_API void __cdecl Startup();
    // Wait 300 ms, then return true while playback continues.
    MOVIE_API bool __cdecl UpdateMovie();
    // Release the DirectShow graph and restore the window procedure.
    MOVIE_API void __cdecl StopMovie();
    MOVIE_API long __cdecl PlayMovie(HWND hwnd, bool fullscreen, const char* path);
    // Has no effect.
    MOVIE_API void __cdecl FreeMovie();
    // Has no effect.
    MOVIE_API void __cdecl Shutdown();
    // Ignores its argument; the DirectShow player is the only one.
    MOVIE_API void __cdecl SetApproach(Approach approach);
}
