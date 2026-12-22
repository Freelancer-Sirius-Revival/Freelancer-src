// The exports of movie.dll, which plays the startup movies.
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
    // Waits 300 ms; false when the movie has ended.
    MOVIE_API bool __cdecl UpdateMovie();
    MOVIE_API void __cdecl StopMovie();
    MOVIE_API long __cdecl PlayMovie(HWND hwnd, bool fullscreen, const char* path);
}
