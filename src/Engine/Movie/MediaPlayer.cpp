// The three MediaPlayer exports of movie.dll (Movie/Movie.h) share one MoviePlayer.
//
// Retail: movie.dll, namespace MediaPlayer.

#include "Movie/Movie.h"
#include "MoviePlayer.h"

// Constants local to this file.
namespace
{
    // UpdateMovie waits this long before it reports whether the movie plays.
    constexpr DWORD UPDATE_MOVIE_DELAY_MS = 300;
} // namespace

namespace MediaPlayer
{

// Wait UPDATE_MOVIE_DELAY_MS before each poll, including the final one.
bool __cdecl UpdateMovie()
{
    Sleep(UPDATE_MOVIE_DELAY_MS);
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

} // namespace MediaPlayer
