// The exports of movie.dll (Movie/Movie.h).
//
// Retail: movie.dll, namespace MediaPlayer.

#include "Movie/Movie.h"
#include "MoviePlayer.h"

// Constants local to this file.
namespace
{
    constexpr DWORD UPDATE_MOVIE_DELAY_MS = 300;
} // namespace

namespace MediaPlayer
{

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
