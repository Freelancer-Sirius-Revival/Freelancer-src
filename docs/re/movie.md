# movie.dll

`movie.dll` plays the intro movies through DirectShow. This page documents its exports and its playback paths. The decomp skips these movies by default. To enable them, set `[Startup] play_movies = true` in [decomp_extended.ini](../ini/decomp_extended.md).

This standalone DLL loads independently of DACOM. The implementation is in `src/Engine/Movie/`. The public header `src/include/Movie/Movie.h` declares seven cdecl `MediaPlayer::*` exports. As in the original executable, `PlayStartupMovies` in `src/Freelancer/Client/Core/EngineInit.cpp` uses six statically imported functions from `movie.lib` — `SetApproach`, `Startup`, `PlayMovie`, `UpdateMovie`, `StopMovie` and `Shutdown`.

Function addresses and globals are in the comments at the definitions in `src/Engine/Movie/`. The big-number, random-stream and hash library behind the `IWMAuthorizer` (field arithmetic, RC4, MD4, SHA-1) is in `src/Engine/Movie/Crypto/`.

`SetApproach` ignores its argument and always selects DirectShow (approach 0).

- `PlayMovie` builds a `CLSID_FilterGraph` and `CLSID_WMAsfReader` graph (`IFileSourceFilter::Load`, `EnumPins` and `Render`, `IMediaControl::Run`). It returns while the movie is still playing.
- `PlayMovie` subclasses the window. The window procedure reads the graph events on notification `0x8001`. `EC_COMPLETE`, `EC_USERABORT`, Shift or Escape end the movie, which releases the COM objects and restores the window procedure.
- `UpdateMovie` calls `Sleep(0x12C)` and returns a byte that is non-zero while the movie plays. It does not poll `IMediaEvent`.
- The graph gets an `IServiceProvider` that returns an `IWMAuthorizer` for `IID_IWMReader`.

Approach 2 (MCI: `MCIWndCreateA`, class `MPMCIParent`) runs only when the approach flag is 2. `Startup` registers the parent window class only in that case. No code sets the flag to 2, so the MCI path never runs.
