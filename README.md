# Freelancer Decomp

Freelancer Decomp reconstructs the Freelancer client, dedicated server and engine DLLs in C++
from the binaries of Freelancer 1.1 (Digital Anvil / Microsoft, 2003). It runs on Windows 10
and 11 and needs the game data of an existing installation.

The [documentation](docs/README.md) covers configuration, modding and development.

## Repository layout

```
src\          the Visual Studio solution (Freelancer.sln) and all source code
bin\          Release binaries, configuration files and resource DLLs
EXE\          the rebuilt gundll.dll, copied here by the Release build
docs\         documentation
tools\        the code explorer, the settings file generator and the test harness
EBUEula.dll   the license dialog of the original game
EULA.RTF      the license text the dialog shows
```

## Prerequisites

- A Freelancer installation with the `DATA` folder and eight resource DLLs in `EXE`.
  You can use modded game data. The repository excludes the game data.
- Visual Studio 2026 (platform toolset v145) with the *Desktop development with C++* workload,
  the *C++ MFC for latest v145 build tools (x86 & x64)* component (the dedicated server's window
  uses MFC) and a Windows 10 or 11 SDK. No DirectX SDK is needed. Everything builds as 32-bit.
- For the Debug and DebugASan configurations, Python 3 on the `PATH`: a build step copies the
  configuration files and the resource DLLs from `bin\` into their output folders.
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

Edit the configuration files in `bin\`. These are `DACOM.INI`, `dacomsrv.ini`,
`freelancer.ini`, `flconfigdatabase.txt`, `NewPlayer.fl`, `MPNewCharacter.fl` and the
`decomp_extended.ini` template. Debug and DebugASan builds copy them to their output folders
with the `bin\` paths rewritten.

## Installing and running

The programs read the game data from `..\DATA`, relative to their own folder. There are two
ways to set this up:

- **In the repository.** Copy the `DATA` folder of an installed Freelancer into the repository
  root, next to `src` and `bin`. Copy the eight resource DLLs from the installation's `EXE`
  folder into `bin\`: `resources.dll`, `infocards.dll`, `misctext.dll`, `nameresources.dll`,
  `equipresources.dll`, `offerbriberesources.dll`, `misctextinfo2.dll` and
  `serverresources.dll`. Start `bin\freelancer.exe` (the game) or `bin\FLServer.exe` (the
  dedicated server) from inside `bin\`. Without `resources.dll` the programs stop at start
  with a message that names the missing file. `FLServer.exe` also needs `serverresources.dll`.
- **In a game installation.** Copy the contents of `bin\` into the `EXE` folder of a copy of the
  Freelancer installation, replacing the original program files there. The installation's own
  resource DLLs stay in place, and its `DATA` folder is then `..\DATA`.

The client and server reuse the original resource DLLs for text, infocards, menus and dialogs.
They also load `EBUEula.dll` from the repository or installation root for the licence dialog.
The solution builds [DecompResources.dll](docs/re/resources.md) for new interface text.
If the DLL is missing, the programs display the built-in English text.

The solution builds the list server library `gundll.dll` from `src\Network\GunDll`. The
original `gundll.dll` is not used. The client and the dedicated server load the DLL from
`..\EXE\gundll.dll`. In the repository the Release build copies it to `EXE\`. In a game
installation the copy from `bin\` replaces the original file in the `EXE` folder.

The solution builds the optional [list server](docs/listserver.md) `listserver.exe` from
`src\ListServer`. Dedicated servers register with it so players can find them in the
multiplayer browser.

## Differences from the original

The default gameplay values, economy, AI and physics are those of Freelancer 1.1. The decomp
preserves the original network packet and save file formats.

- **Display.** The client uses Direct3D 9 and starts in a borderless window at desktop
  resolution. Widescreen cameras show more to the sides while the interface keeps its 4:3
  proportions. Set `[Display] mode` to `fullscreen` or `window` for the other modes. The
  gamma slider also works in the windowed modes.
- **Defaults.** You can restore the [original client defaults](docs/deviations.md#defaults-that-differ-from-the-original).
  Mouse-wheel scrolling in lists is built in. The client skips the startup CPU benchmark and
  has no 20 or 30 fps cap in bases.
- **Bug fixes.** Most [fixes](docs/retail_bugs_fixed.md) are always active. Five
  [optional fixes](docs/deviations.md#optional-fixes), off by default, affect game
  balance, AI or nebula visuals. Enable them individually under `[Fixes]`. See also
  [bugs retained for compatibility](docs/retail_bugs_kept.md).
- **Community features.** The decomp reimplements features from
  [Freelancer: HD Edition](docs/hd_edition.md) in C++. The repository contains none of the
  mod's artwork, game data or plugins. See [credits](CREDITS.md).
- **Server checks.** FLServer validates network packets and player reports and limits
  pending logins. The [server guide](docs/security.md) explains when the server logs a
  report, rejects a request or disconnects a player.

## Settings file

Use `decomp_extended.ini` to adjust display options, interface behaviour, gameplay limits
and values that Freelancer 1.1 hardcodes. The [settings reference](docs/ini/decomp_extended.md)
lists the default, valid range and reader for each key.

The game reads `DATA\decomp_extended.ini` first, then applies overrides from the file beside
the executable. To override a mod setting, uncomment the corresponding key in the local
template and change its value. Keys missing from both files use the built-in defaults.

## Compatibility

- The decomp client can join an original Freelancer server.
- Data mods can supply INI files, models, textures and sounds.
- [Binary plugins and patches](docs/dll_inventory.md) that depend on the original code
  addresses or exported names are incompatible. This includes server plugins, hook libraries
  and client DLL mods.

## Code Explorer

Run the [Code Explorer](tools/explorer/README.md) locally with Python to browse source files,
follow symbol references and inspect module dependencies, class hierarchies, INI keys and
original code addresses. Search by symbol, setting or phrase to open a matching source file,
document or guide section.

## License

The source code of Freelancer Decomp is released into the public domain under
[The Unlicense](LICENSE). This does not cover third-party code and files in the repository: the
libraries under `src\ThirdParty\zlib\vendor` and `src\ThirdParty\qhull\vendor` keep their own
licenses, and the files taken from the original game (`EBUEula.dll` and `EULA.RTF`) and the game
data remain the property of their owners.

## Credits

See [CREDITS.md](CREDITS.md).
