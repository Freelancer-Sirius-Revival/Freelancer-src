# movie.dll

`movie.dll` plays the intro movies through DirectShow. This page documents its exports and its playback paths. The decomp skips these movies by default. To enable them, set `[Startup] play_movies = true` in [decomp_extended.ini](../ini/decomp_extended.md).

This standalone DLL loads independently of DACOM. The implementation is in `src/Engine/Movie/`. The public header `src/include/Movie/Movie.h` declares six cdecl `MediaPlayer::*` exports. The original also exports `FreeMovie`, which has no effect and no caller; the decomp does not have it. As in the original executable, `PlayStartupMovies` in `src/Freelancer/Client/Core/EngineInit.cpp` uses six statically imported functions from `movie.lib`: `SetApproach`, `Startup`, `PlayMovie`, `UpdateMovie`, `StopMovie` and `Shutdown`.

Function addresses are in the comments at the definitions in `src/Engine/Movie/`. The exports use one `MoviePlayer` (`MoviePlayer.h`).

`SetApproach` ignores its argument. `Startup` and `Shutdown` have no effect.

- `PlayMovie` builds a `CLSID_FilterGraph` and `CLSID_WMAsfReader` graph (`IFileSourceFilter::Load`, `EnumPins` and `Render`, `IMediaControl::Run`). It returns while the movie is still playing.
- `PlayMovie` subclasses the window. The window procedure reads the graph events on notification `0x8001`. `EC_COMPLETE`, `EC_USERABORT`, Shift or Escape end the movie, which releases the COM objects and restores the window procedure.
- `UpdateMovie` calls `Sleep(0x12C)` and returns a byte that is non-zero while the movie plays. It does not poll `IMediaEvent`.

The original also sets an `IServiceProvider` as the graph's site, which hands the reader an `IWMAuthorizer` for `IID_IWMReader`; its `GetSharedData` runs an ElGamal exchange on a 160-bit elliptic curve with an RC4, MD4 and SHA-1 random generator. The decomp's graph has no site ([deviations](../deviations.md#moviedll-no-authorizer-for-the-windows-media-reader)).

The original also contains an MCI player (`MCIWndCreateA`, window class `MPMCIParent`), selected by an approach flag of 2. No code sets the flag to 2, so it never runs; the decomp does not have it.
