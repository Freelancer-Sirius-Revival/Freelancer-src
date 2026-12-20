// The seven exported MediaPlayer functions of movie.dll, declared in include/Movie/Movie.h. They
// use the one MoviePlayer (MoviePlayer.cpp).
//
// Retail: movie.dll, namespace MediaPlayer.

#include "Movie/Movie.h"
#include "MoviePlayer.h"

namespace MediaPlayer
{

void __cdecl Startup()
{
}

// Wait 300 milliseconds before each poll, including the final one.
bool __cdecl UpdateMovie()
{
    Sleep(300);
    return MoviePlayer::Instance().IsPlaying();
}

void __cdecl StopMovie()
{
    MoviePlayer::Instance().Stop();
}

long __cdecl PlayMovie(HWND hwnd, bool fullscreen, const char* path)
{
    return MoviePlayer::Instance().Play(hwnd, fullscreen, path);
}

void __cdecl FreeMovie()
{
}

void __cdecl Shutdown()
{
}

// Ignores its argument: the decomp has only the DirectShow player.
void __cdecl SetApproach(Approach)
{
}

} // namespace MediaPlayer
