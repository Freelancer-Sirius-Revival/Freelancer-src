Freelancer Decomp 1.0
The game, the dedicated server and the engine DLLs of Freelancer (2003), rebuilt in C++ from the
original program files. It contains no game data and plays with an installed Freelancer.

You need: an installed Freelancer, Windows 10 or 11, and the Microsoft Visual C++ Redistributable
x86 (https://learn.microsoft.com/cpp/windows/latest-supported-vc-redist). Multiplayer also needs
the Windows feature DirectPlay (Legacy Components).

1. Copy your Freelancer folder (the one with DATA, EXE and DLLS) to a new place, for example
   C:\Games\Freelancer Decomp. Or, to use the installation itself, copy its EXE folder to
   EXE.original first.
2. Copy everything in this archive's EXE folder into that Freelancer folder's EXE folder and
   replace the files there.
3. Start EXE\freelancer.exe for the game, EXE\FLServer.exe for the dedicated server.

Settings: EXE\decomp_extended.ini lists every setting, commented out at its default. The programs
also read a decomp_extended.ini in DATA; where both set a key, the one in EXE counts.
Back to the original: delete the copy, or replace EXE with EXE.original.
More: README.md (the full README), docs\ (differences, fixes, settings), LICENSES\, CREDITS.md.
Source and all documents: https://github.com/chaosgrid/Freelancer-Decomp (links in the
documents to source files and to documents not in this archive lead there).
