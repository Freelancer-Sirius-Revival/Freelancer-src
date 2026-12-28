# Freelancer Decomp

Freelancer Decomp reconstructs the Freelancer client, dedicated server and engine DLLs in C++
from the binaries of Freelancer 1.1 (Digital Anvil / Microsoft, 2003). It runs on Windows 11
and needs the game data of an existing installation.

The [documentation](docs/README.md) covers configuration, modding and development. It can be
read online, together with the source code and the guides, at
<https://chaosgrid.github.io/Freelancer-Decomp>.

To play without building the programs, download the archive of the
[latest release](https://github.com/chaosgrid/Freelancer-Decomp/releases) and follow its `README.txt`.
The sections below describe the build from source.

## Repository layout

```
src\          the Visual Studio solution (Freelancer.sln) and all source code
bin\          configuration files; the Release build writes the programs into it
plugins\      plugins of the game and the server: the single player console and FLHook
docs\         documentation
tools\        the Code Explorer, the settings file generator, the tests and the release script
EBUEula.dll   the license dialog of the original game
EULA.RTF      the license text the dialog shows
```

## Prerequisites

- A Freelancer installation with the `DATA` folder and eight resource DLLs in `EXE`.
  You can use modded game data. The repository excludes the game data.
- Visual Studio 2026 (platform toolset v145) with the *Desktop development with C++* workload,
  the optional component *C++ MFC for x64/x86 (Latest MSVC)* (the dedicated server's window
  uses MFC) and a Windows SDK 10.0.x (the projects use the latest installed version). No DirectX SDK
  is needed. Everything builds as 32-bit.
- Python 3 on the `PATH` for the Debug and DebugASan configurations (a build step copies the
  configuration files and the resource DLLs from `bin\` into their output folders), the tests and the
  Code Explorer. No Python packages are needed.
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

`FLServer.exe` loads FLHook by default. [FLHook has its own solution](plugins/flhook/README.md#building),
`plugins\flhook\FLHook.sln`, which is built after this one. Without it the server runs and logs a warning.

Edit the configuration files in `bin\`. These are `DACOM.INI`, `dacomsrv.ini`,
`freelancer.ini`, `flconfigdatabase.txt`, `NewPlayer.fl`, `MPNewCharacter.fl` and the
`decomp_extended.ini` template. Debug and DebugASan builds copy them to their output folders
with the `bin\` paths rewritten.

After a change to the code, run the [tests](tools/harnesses/README.md). The [code style](docs/code_style.md)
describes the steps of a change and its rules.

## Installing and running

The programs read the game data from `..\DATA`, relative to their own folder. There are two
ways to set this up:

- **In the repository.** Copy the `DATA` folder of an installed Freelancer into the repository
  root, next to `src` and `bin`, or link it in a Command Prompt:
  `mklink /J DATA "<installation>\DATA"`. Copy the eight resource DLLs from the installation's
  `EXE` folder into `bin\`: `resources.dll`, `infocards.dll`, `misctext.dll`, `nameresources.dll`,
  `equipresources.dll`, `offerbriberesources.dll`, `misctextinfo2.dll` and
  `serverresources.dll`. Start `bin\freelancer.exe` (the game) or `bin\FLServer.exe` (the
  dedicated server) from inside `bin\`. Without `resources.dll` the programs stop at start
  with a message that names the missing file. `FLServer.exe` also needs `serverresources.dll`.
  For `bin_debug\` and `binasan\`, build again after the DLLs are in `bin\`.
- **In a game installation.** Copy the contents of `bin\` into the `EXE` folder of a copy of the
  Freelancer installation, replacing the original program files there. The installation's own
  resource DLLs stay in place, and its `DATA` folder is then `..\DATA`.

The client and server reuse the original resource DLLs for text, infocards, menus and dialogs.
They also load `EBUEula.dll` from the repository or installation root for the licence dialog.
The solution builds [DecompResources.dll](docs/re/resources.md) for new interface text.
If the DLL is missing, the programs display the built-in English text.

Dedicated servers register with a list server, so that players find them in the multiplayer
browser. `freelancer.ini` names the community list server `gun.fllistserver.com`. To run your own,
use [`listserver.exe`](docs/listserver.md), which the solution also builds.

## Differences from the original

The decomp keeps the economy, AI, physics, network packets and save files of Freelancer 1.1. Its
other default settings are those of Freelancer: HD Edition. The differences are of four kinds:

- **Display and interface.** Direct3D 9, a borderless window at desktop resolution,
  widescreen cameras and interface changes. [Deviations](docs/deviations.md) lists each one
  and the settings that restore the [original defaults](docs/deviations.md#defaults-that-differ-from-the-original).
- **Bug fixes.** The [fixes](docs/retail_bugs_fixed.md) are always active, except four
  [optional fixes](docs/deviations.md#optional-fixes) under `[Fixes]`. Some original bugs are
  [kept for compatibility](docs/retail_bugs_kept.md).
- **Features of [Freelancer: HD Edition](docs/hd_edition.md)**, rebuilt in C++ without the
  mod's artwork or game data ([credits](CREDITS.md)). Its single player console and its FLHook with
  15 plugins are [plugins](docs/plugins.md) of the decomp. Both are on by default
  ([`[Plugins]`](docs/ini/decomp_extended.md#plugins)).
- **Server checks.** FLServer validates network packets and player reports and limits
  pending logins ([server security](docs/security.md)).

## Settings file

Use `decomp_extended.ini` to adjust display options, interface behaviour, gameplay limits
and values that Freelancer 1.1 hardcodes. The [settings reference](docs/ini/decomp_extended.md)
lists the default, valid range and reader for each key.

The game reads `DATA\decomp_extended.ini` first, then applies overrides from the file beside
the executable. To override a mod setting, uncomment the corresponding key in the local
template and change its value. Keys missing from both files use the built-in defaults.

## Compatibility

- The decomp client can join an original Freelancer server, and an original client can join a
  decomp server.
- Data mods can supply INI files, models, textures and sounds.
- [Binary plugins and patches](docs/dll_inventory.md) that depend on the original code
  addresses or exported names are incompatible. This includes FLHook plugins compiled for the
  original server, hook libraries and client DLL mods.

## Code Explorer

Open the Code Explorer at <https://chaosgrid.github.io/Freelancer-Decomp>, or run the
[Code Explorer](tools/explorer/README.md) locally with Python, to browse source files,
follow symbol references and inspect module dependencies, class hierarchies, INI keys and
original code addresses. Search by symbol, setting or phrase to open a matching source file,
document or guide section.

## License

The source code of Freelancer Decomp is released into the public domain under
[The Unlicense](LICENSE). This does not cover third-party code and files in the repository: the
libraries under `src\ThirdParty\zlib\vendor` and `src\ThirdParty\qhull\vendor` keep their own
licenses, [FLHook](plugins/flhook/README.md) in `plugins\flhook` is under the GNU GPL version 3, and the files taken from the original game (`EBUEula.dll` and `EULA.RTF`) and the game
data remain the property of their owners.

## Credits

See [CREDITS.md](CREDITS.md).
