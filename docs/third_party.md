# Third-party libraries

This page lists the third-party libraries of Freelancer 1.1 and of the decomp: purpose, version,
licence and local changes. It is for contributors who update a library and for packagers.

| Library | Purpose | Original | Decomp | Original version | Decomp version |
|---|---|---|---|---|---|
| [zlib](#zlib) with MiniZip | compression of the server's packets | `zlib.dll` | `src/ThirdParty/zlib`, builds `bin\zlib.dll` | 1.1.4 | 1.3.1 |
| [qhull](#qhull) | convex hulls of two built-in physics shapes | part of `common.dll` | `src/ThirdParty/qhull`, part of `Common.dll` | `ipion 99/07/10` | 2002.1 with local changes |
| [Lua](#lua) | `.thn` scene scripts, and the unused `luaprofile.dll` | part of `thorn.dll` and `luaprofile.dll` | `lua32` folders in `src/Engine/Thorn` and `src/Engine/LuaProfile` | 3.2 | 3.2.2 with local changes |
| [Ipion Virtual Physics](#ipion-virtual-physics-ivp) (IVP) | physics simulation and collision | part of `common.dll` | `src/ThirdParty/IVP`, part of `Common.dll` | unknown | rebuilt from the original |
| D3DX 8.1 with IJG libjpeg | loading of textures and images | part of `rp8.dll` | replaced by `src/Engine/RP9/Image.cpp` | libjpeg `6a  7-Feb-96` | - |
| Microsoft "GUN Dll" of the MSN Gaming Zone | registration with a list server, server list of the client | `gundll.dll` | `src/Network/GunDll`, builds `bin\gundll.dll` ([protocol](re/list_server_protocol.md)) | 0.50.142.1 | rebuilt from the original, only the interfaces the game calls |

## zlib

The server compresses packets with `deflate` and the client reads them with `inflate`
(`src/Engine/DALib/DPNetCodec.cpp`). The game does not use the gz and MiniZip functions.

- **Version:** the files in `src/ThirdParty/zlib/vendor` are those of zlib 1.3.1 and its
  `contrib/minizip`, unchanged.
- **Exports:** `zlib.def` gives the 65 names the ordinals of the original. `DALib.dll` imports eight
  functions by ordinal: 4 `deflate`, 6 `deflateEnd`, 8 `deflateInit_`,
  10 `deflateReset`, 19 `inflate`, 20 `inflateEnd`, 22 `inflateInit_`, 23 `inflateReset`. The
  functions are `__stdcall` (`ZLIB_WINAPI`), except `gzprintf`. The `__cdecl` functions of a standard
  `zlib1.dll` corrupt the stack.
- **Version number:** `zlibVersion` (`ZlibVersion.c`) and the version resource (`zlib.rc`) report
  1.1.4, as in the original.
- **Compatibility:** for 19,848 test inputs of 32 to 32,766 bytes, both versions give the same
  compressed bytes and return codes, and each reads the output of the other. Their behaviour on
  damaged streams is not compared.
- **Licence:** zlib licence, `(C) 1995-2022 Jean-loup Gailly and Mark Adler`, in
  `vendor/LICENSE` and `vendor/zlib.h`. The notices of MiniZip (Gilles Vollant, Even Rouault,
  Mathias Svensson) are in its headers and in `vendor/minizip/MiniZip64_info.txt`.

## qhull

IVP uses qhull to build a convex shape from points
(`src/ThirdParty/IVP/ivp_compact_builder/ivp_surface_builder_pointsoup.cpp`). The game builds only
two shapes this way: the default part, a pyramid of five points (`PhyArch::GetDefaultPart`), and the
box phantom with eight corners (`PhySys::CreatePhantom`). The hulls of ships, stations and other
objects are stored in the `.sur` files.

The base is qhull 2002.1. The original has an older version of the algorithm (2.6), so every source
file in `src/ThirdParty/qhull/vendor` is changed to give the results of the original:

- Features that the original does not have are removed: triangulated output, `qh_findbesthorizon`,
  `qh_check_output`, `qh_check_points`, and the options `Qt`, `Q10`, `Q11` and `QTn` with their
  statistics (`global.c`, `poly2.c`, `stat.h`).
- Functions such as `qh_findbest`, `qh_findbestnew` and `qh_sharpnewfacets` have the form of the
  original (`geom.c`, `geom2.c`), also the outside distance, which 2002.1 computes in the macro
  `qh_DISToutside` (`user.h`).
- `qh_MAXnarrow` is -0.98, `qh_WARNnarrow` is -0.9999, and qhull never calls `clock` (`user.h`).
- `qh_distplane` (`geom.c`) and `qh_randomfactor` (`geom2.c`) calculate in the order of the original.
- Most error reports go to `ivp_message` instead of a file.
- The version string is `ipion 99/07/10`.

Not compared with the original: functions without a source comment on the original, and the seed of
the random generator that a repeated attempt uses.

**Licence:** qhull licence, `Copyright (c) 1993-2002`, The Geometry Center, in `vendor/COPYING.txt`
and in the header of each file.

## Lua

`Thorn.dll` runs the `.thn` [scene scripts](re/thorn.md) with Lua. The scripts of the stock game are
[Lua bytecode](re/thorn_thn_format.md). `luaprofile.dll` provides the component `"ILua"`, which the game
does not load. Each DLL has its own copy of Lua 3.2.2, except the parser: Thorn compiles
`lparser.c` of the luaprofile copy. `ORIGIN.txt` in each `lua32` folder names the source archive and
the files.

Changes in Thorn's copy, which give the results of the original's Lua 3.2 and C runtime:

- `include/lua.h`: `LUA_VERSION` is `"Lua 3.2"`, which scripts read as `_VERSION`.
- `include/lauxlib.h`, `lbuiltin.c`, `lib/liolib.c`, `lib/lstrlib.c`, `lundump.c`: a number becomes an
  integer through `LuaAuxRetailInt`, the low 32 bits of a 64-bit truncation.
- `lobject.c`, `lobject.h`, `lundump.c`: number texts are read with the x87 calculation of the original.
- `lvm.c`: numbers are written as text in the [format of the old C runtime](crt_compat.md#numeric-conversions-and-formatting).
- `lib/lmathlib.c`: the math functions use x87 instructions.
- `llex.c`: the source directives (`$debug`, `$nodebug`, `$endinput`, `$end`, `$if`) are processed in the
  order of the original.
- `ldo.c`: `lua_dofile` reopens every binary input in binary mode, also `stdin`.
- `lib/lstrlib.c`: the range check of `strchar` accepts equal and unordered values.
- `lapi.c`, `lstring.c`, `ltable.c`, `ltm.c`: comments and renamed helpers only.

Changes in luaprofile's copy:

- `include/lua.h`, `ldo.c`, `lvm.c`: as in Thorn.
- `llex.c`: the name test of `$if` uses the character classes of the C runtime.
- `lparser.c` (used by both DLLs): a number constant matches an existing one when both are equal or
  unordered, and `code_number` converts as in the original.
- `lbuiltin.c`: a compile-time check of the 34 base functions.

In both copies the comment for `LEOP` in `lopcodes.h` is corrected to `<=`.

Lua 3.2.2 fixes two bugs of 3.2, and the decomp keeps the fixes: `lua_settable` reserves stack space
for a tag method, and `str_checkname` reads the constant after the constant table can move. Whether the
original has these bugs is not known.

**Licence:** Lua copyright notice of 3.2.2 (TeCGraf, PUC-Rio, 1994-1999), in the file `COPYRIGHT` of each
`lua32` folder.

## Ipion Virtual Physics (IVP)

IVP simulates rigid bodies, detects collisions, computes friction and answers ray and sphere
queries. The game calls it through [PhySys](re/common_physys.md).

The source is rebuilt from `common.dll`, with the class and function names of the library where
the original contains them. No release of the library is available for comparison, and its exact version is
unknown. The files are compiled in `src/Game/Common/Common.vcxproj`.

Known changes: unused fields are initialised, invalid memory accesses are checked, a friction record is
freed once, and the last bits of trigonometric results can [differ](deviations.md). The bug CO-041 is
[kept](retail_bugs_kept.md).

**Licence:** none. The folder has no licence file and the files have no third-party copyright notice.

## Replaced system libraries

- **Direct3D 8:** `RP9.dll` implements the interfaces of `rp8.dll` with Direct3D 9
  ([guide](architecture/d3d8-to-d3d9-pipeline-rp9.md)).
- **D3DX 8.1 and IJG libjpeg:** `rp8.dll` contains both (`Copyright (C) 1996, Thomas G. Lane`).
  `src/Engine/RP9/Image.cpp` [loads the images](architecture/d3d8-to-d3d9-pipeline-rp9.md#texture-formats-and-image-loading) instead.
- **C runtime and standard library:** the current ones of Visual C++ replace `MSVCRT.dll` and
  `MSVCP60.dll` ([compatibility](crt_compat.md)).
- **MFC:** `FLServer.exe` uses `mfc140.dll` instead of `MFC42.DLL`.
- **GRETA regular expressions:** the original `server.dll` contains this library for the chat commands.
  The decomp uses `std::wregex` (`src/Game/Server/FLChatServer.cpp`).
- **DirectX 8 SDK headers:** `D3D8Min.h`, `DPlay8Min.h` and `DSound8.h` in `src/include/SDK` define the
  needed parts with the headers of the Windows SDK.
- **Dr. Watson SDK header:** `src/include/SDK/DwSharedMem.h` replaces it, because the Windows SDK does
  not include it.

## FLHook

The server plugin [FLHook](../plugins/flhook/README.md) in `plugins/flhook` is a port of HD Edition's fork
(`FLHDE/FLHook`, 4.0.33 line). Its [NOTICE](../plugins/flhook/NOTICE) names the source commit and every change.
Only `flhook_server.dll` and the DLLs in `bin/plugins/` contain its code and these libraries, which vcpkg builds
in the versions of the `builtin-baseline` in `plugins/flhook/vcpkg.json`:

| Library | Use | Licence |
|---|---|---|
| `fmt`, `spdlog` | text formatting, logs | MIT |
| `nlohmann-json` | settings files | MIT |
| `magic-enum`, `refl-cpp` | names of enum values and members | MIT |
| `SQLite`, `SQLiteCpp` | mail and bank databases | public domain, MIT |

FLHook's own source files include two more, in `plugins/flhook/include/ext`:

| File | Use | Licence |
|---|---|---|
| `result.hpp` | return values with an error | MIT |
| `Wildcard.hpp` | wildcards in the ban list | GNU GPL version 2 or later |

**Licence:** GNU General Public License version 3, for the whole folder.

## Windows components and original files

- **MP3 codec:** `SoundManager.dll` and `SoundStreamer.dll` decode MP3 with the Fraunhofer codec of Windows
  (`MSACM32.dll`), as in the original. They also accept the name that the codec has in Windows 11
  ([Windows compatibility](deviations.md#windows-compatibility)).
- **CryptoAPI:** `gundll.dll` encrypts with the Windows CryptoAPI, as in the original.
- **`EBUEula.dll`:** the licence dialog (Microsoft, 1, 2001, 7, 3001). `freelancer.exe` and
  `FLServer.exe` call the original file.
- **Resource DLLs:** the programs read texts and dialogs from the eight
  [resource DLLs](re/resources.md) of the game installation. Neither the repository nor the release archive
  contains them.
- **`dw15.exe`:** Microsoft Application Error Reporting 10.0.3005. After a crash, `freelancer.exe` and
  `FLServer.exe` start the original file.
- **`unicows.dll`:** the Microsoft Layer for Unicode 1.0.3665.0 for Windows 9x. The decomp does not use it.

## Code Explorer

The [Code Explorer](../tools/explorer/README.md) runs separately from the game. Its build bundles these
packages into `tools/explorer/ui/` and loads nothing from the internet. The versions are those of
`tools/explorer/web/package-lock.json`.

| Font | Use | Package | Copyright |
|---|---|---|---|
| Barlow Semi Condensed | headings, navigation, numbers | `@fontsource/barlow-semi-condensed` 5.3.1 | 2017 The Barlow Project Authors (`github.com/jpt/barlow`) |
| Barlow | interface and guide text | `@fontsource/barlow` 5.3.1 | 2017 The Barlow Project Authors (`github.com/jpt/barlow`) |
| JetBrains Mono | code, paths, symbol names | `@fontsource/jetbrains-mono` 5.3.1 | 2020 The JetBrains Mono Project Authors (`github.com/JetBrains/JetBrainsMono`) |

The fonts have the SIL Open Font License 1.1 and are unchanged (Latin subsets). The licence texts are in
`tools/explorer/ui/assets/licenses/`.

| Library | Use | Version | Licence |
|---|---|---|---|
| `svelte` | interface | 5.60.2 | MIT |
| `cytoscape`, `cytoscape-elk` | graphs of modules and classes | 3.35.0, 2.4.0 | MIT |
| `elkjs` | layout of the graphs | 0.9.3 | EPL-2.0 |
| `mermaid` | diagrams in the guides | 11.17.2 | MIT |
| `marked` | Markdown | 15.0.12 | MIT |
| `shiki` | syntax highlighting | 1.29.2 | MIT |
| `minisearch` | search | 7.2.0 | MIT |

Mermaid also bundles `d3` 7.9.2 (ISC), `katex` 0.16.47 (MIT) and `dompurify` 3.5.1 (MPL-2.0 or
Apache-2.0). The bundle keeps licence comments marked `/*!`, but the build copies no separate licence
files of the libraries.
