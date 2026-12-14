# Freelancer Decomp

The source code of **Freelancer** (Digital Anvil / Microsoft, 2003): the game client, the
dedicated server and the engine DLLs, rebuilt in C++ from the program files of the original
game. In these pages, "the decomp" is this rebuilt code and the programs built from it, and "the
original" is the game as it was shipped, version 1.1.

The decomp builds with a current Visual Studio and runs on Windows 10 and 11. It plays with the
game data of an installed Freelancer: the repository contains no game data.

Documentation: [docs/README.md](docs/README.md).

## Prerequisites

- An installed copy of Freelancer, for its `DATA` folder (a modded `DATA` folder works as well)
  and the eight resource DLLs of its `EXE` folder, which hold the game's texts.
- Visual Studio 2026 (platform toolset v145) with the *Desktop development with C++* workload,
  the *C++ MFC for latest v145 build tools (x86 & x64)* component (the dedicated server's window
  uses MFC) and a Windows 10 or 11 SDK. No DirectX SDK is needed. Everything builds as 32-bit.
- For the Debug and DebugASan configurations, Python 3 on the `PATH`: a build step copies the
  settings files and the resource DLLs from `bin\` into their output folders.
- For multiplayer and the list server, the Windows feature DirectPlay (Windows Features,
  "Legacy Components").

## Building

Build the `Release|Win32` configuration of `src\Freelancer.sln` in Visual Studio, or from a
Developer Command Prompt:

```
msbuild src\Freelancer.sln -t:Build -p:Configuration=Release -p:Platform=Win32
```

| Configuration | Output folder |
|---|---|
| Release | `bin\` |
| Debug | `bin_debug\` |
| DebugASan | `binasan\` (with AddressSanitizer) |

`bin\` also holds the settings files the programs start with: `DACOM.INI`, `dacomsrv.ini`,
`freelancer.ini`, `flconfigdatabase.txt`, `NewPlayer.fl`, `MPNewCharacter.fl` and the
template `decomp_extended.ini`. These are the files to edit; the Debug and DebugASan builds copy
them, with the paths adjusted, and with them the original's resource DLLs that the set-up puts
into `bin\` (see below).

## Installing and running

The programs find the game data at `..\DATA`, relative to their own folder. There are two ways to
set this up:

- **In the repository.** Copy the `DATA` folder of an installed Freelancer into the repository
  root, next to `src` and `bin`. Copy the eight resource DLLs from the installation's `EXE`
  folder into `bin\`: `resources.dll`, `infocards.dll`, `misctext.dll`, `nameresources.dll`,
  `equipresources.dll`, `offerbriberesources.dll`, `misctextinfo2.dll` and
  `serverresources.dll`. Start `bin\freelancer.exe` (the game) or `bin\FLServer.exe` (the
  dedicated server) from inside `bin\`. Without `resources.dll` the programs stop at start with
  a message that names the missing file.
- **In a game installation.** Copy the contents of `bin\` into the `EXE` folder of a copy of the
  Freelancer installation, replacing the original program files there. The installation's own
  resource DLLs stay in place, and its `DATA` folder is then `..\DATA`.

Every module the programs load is built from `src\`, apart from two parts of the original that
are used unchanged: the eight resource DLLs, which hold the game's texts, infocards, menus and
dialogs and come from the installation's `EXE` folder, and `EBUEula.dll`, the licence dialog
(from the repository root, or the installation root). The texts of the decomp's own features are
in `DecompResources.dll`, which the solution builds; without it the programs show the same texts
in English ([docs/re/resources.md](docs/re/resources.md)). The multiplayer server list library `gundll.dll` is loaded from `..\EXE\gundll.dll`: in a
game installation that is the program folder; for the repository, the Release build copies the
library to `EXE\`.

`src\ListServer` builds `listserver.exe`, a list server with which dedicated servers register
and from which clients fetch the server list ([docs/listserver.md](docs/listserver.md)). The game
does not need it.

## Differences from the original

The gameplay is the original's: the numbers, the economy, the AI and the physics are unchanged,
and so are the bytes of network packets and save files. The differences a player, server owner
or modder meets:

- **Modern defaults and always-on improvements.** The game starts in a borderless window that
  covers the monitor at the desktop's resolution (`[Display] mode`; exclusive full screen and a
  framed window are the other modes). 33 client settings (including `[Display] mode`,
  `[Lighting] object_light_count`, and the 31 settings under [Defaults that differ from the original](docs/deviations.md#defaults-that-differ-from-the-original))
  default to modern values and can be set back to the original's values, while unconditional
  improvements (such as windowed gamma, mouse-wheel list scrolling and removing the 2003 CPU speed
  test and base frame-rate cap) are always on. [docs/deviations.md](docs/deviations.md) lists all of
  them and explains why.
- **Bugs of the original are fixed.** Bug fixes with no gameplay or art trade-off are always on
  without a toggle; the 5 fixes that alter vanilla balance, AI behaviour or previously hidden
  stock nebula visuals are opt-in keys in `[Fixes]` of `decomp_extended.ini`, off by default
  ([docs/deviations.md](docs/deviations.md#fixes-always-on-and-opt-in)).
  [docs/retail_bugs_fixed.md](docs/retail_bugs_fixed.md) lists every fix, and
  [docs/retail_bugs_kept.md](docs/retail_bugs_kept.md) the bugs that are kept on purpose.
- **Features of Freelancer: HD Edition are part of the code.** The features of the patches
  and plugins of this community modification are written into the decomp as its own code. No
  art, data or plugin of HD Edition is used ([docs/hd_edition.md](docs/hd_edition.md); its
  authors are named in [CREDITS.md](CREDITS.md)).
- **Widescreen.** The cameras widen the view on screens wider than 4:3, and the interface stays
  in its 4:3 proportions ([docs/deviations.md](docs/deviations.md)).
- **Security checks.** The server checks packets and the reports of logged-in clients, and
  limits connections that have not logged in. It adds no automatic kick or ban; kicking and
  banning by hand from the server's accounts dialog work as in the original
  ([docs/security.md](docs/security.md)).
- **Current Windows.** Direct3D 9 in place of Direct3D 8, and the other changes the program
  needs to run on Windows 10 and 11 ([docs/deviations.md](docs/deviations.md)).

## Settings file

`decomp_extended.ini` holds the decomp's own settings: values the original keeps in its code
(distances, speeds, times, limits), the opt-in fixes of `[Fixes]`, and the display and interface
options. It has 517 keys in 108 sections. The programs read it from the data folder and from
beside the EXE; where both files set a key, the value beside the EXE counts, so a mod ships its
values in `DATA` and a player overrides them in the program folder. A key that is not set keeps
its default. `bin\decomp_extended.ini` is a template with every key commented out at its
default. The reference of every key is [docs/ini/decomp_extended.md](docs/ini/decomp_extended.md).

## Compatibility

- A decomp client plays on a server of the original game.
- Mods that consist of data files (ini files, models, textures, sounds) work.
- Plugins and patches built for the original program files do not load or do not work: server
  plugins, hook libraries and client DLL mods. The decomp's modules export other names and have
  other code addresses than the original's ([docs/dll_inventory.md](docs/dll_inventory.md)).

## Code explorer

`tools\explorer` is a web page for reading the code: the modules and their dependencies, the
source with links between symbols, class hierarchies, the ini keys the code reads, the addresses
of the original, and architecture guides. It runs locally with Python
([tools/explorer/README.md](tools/explorer/README.md)).

## Repository layout

```
src\          the Visual Studio solution (Freelancer.sln) and all source code
bin\          the Release build, the settings files and the resource DLLs of the set-up
EXE\          gundll.dll, copied here by the Release build
docs\         documentation
tools\        the code explorer, the settings file generator and the test harness
EBUEula.dll   the license dialog of the original game
EULA.RTF      the license text the dialog shows
```

## License

The source code of Freelancer Decomp is released into the public domain under
[The Unlicense](LICENSE). This does not cover third-party code and files in the repository: the
libraries under `src\ThirdParty\zlib\vendor` and `src\ThirdParty\qhull\vendor` keep their own
licenses, and the files taken from the original game (`EBUEula.dll` and `EULA.RTF`) and the game
data remain the property of their owners.

## Credits

See [CREDITS.md](CREDITS.md).
