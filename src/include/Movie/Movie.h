// The public surface of movie.dll, the startup-movie player: the exported MediaPlayer namespace.
//
// freelancer.exe imports PlayMovie, UpdateMovie and StopMovie. All three use MoviePlayer
// (src/Engine/Movie/MoviePlayer.h).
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
    // Wait 300 ms, then return true while playback continues.
    MOVIE_API bool __cdecl UpdateMovie();
    // Release the DirectShow graph and restore the window procedure.
    MOVIE_API void __cdecl StopMovie();
    MOVIE_API long __cdecl PlayMovie(HWND hwnd, bool fullscreen, const char* path);
}
