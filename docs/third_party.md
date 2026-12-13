# Third-party libraries

This page lists the code of other parties in the game: the libraries built into or shipped with the retail program files, where each one is in the decomp, which version each side has, how the decomp's copy differs from the upstream release, and how it differs from retail's copy where such a difference could reach a packet, a file, the physics state or a script result. It also lists the libraries and system parts that the decomp uses in place of the original's, the binaries of other parties that it uses as shipped, and the outside code of the code explorer. Module details are on the pages under [re/](re/). Differences that a run can observe are recorded in [deviations.md](deviations.md).

## Summary

| Library | Purpose in the game | Retail | Decomp | Retail version | Decomp version |
|---|---|---|---|---|---|
| zlib (with MiniZip) | deflate of the server's network blocks, inflate on the client | own DLL `zlib.dll`, imported by ordinal by `DALib.dll` | `src/ThirdParty/zlib`, builds `bin\zlib.dll` | 1.1.4 | 1.3.1 |
| qhull | convex hulls of two built-in physics shapes | built into `common.dll` | `src/ThirdParty/qhull` (static library), linked into `Common.dll` | `ipion 99/07/10` | qhull 2002.1, adjusted to retail |
| Lua | `.thn` scene scripts (Thorn); the unused `"ILua"` component (luaprofile) | built into `thorn.dll` and `luaprofile.dll` | `src/Engine/Thorn/lua32` in `Thorn.dll`, `src/Engine/LuaProfile/lua32` in `luaprofile.dll` | `Lua 3.2` | Lua 3.2.2 with local changes |
| Ipion Virtual Physics (IVP) | physics simulation and collision | built into `common.dll` | `src/ThirdParty/IVP`, compiled into `Common.dll` | no version string | rebuilt from retail |
| D3DX 8.1 with IJG libjpeg | texture and image file loading | built into `rp8.dll` | none; `src/Engine/RP9/Image.cpp` replaces it | libjpeg `6a  7-Feb-96` | - |

## zlib

### Purpose

DALib's network codec `DPNetCodec` (`src/Engine/DALib/DPNetCodec.cpp`) holds one deflate stream at level 6 (`Z_DEFAULT_COMPRESSION`, default memory level and strategy) and one inflate stream. Every call is one-shot with `Z_FINISH` and is followed by `deflateReset` or `inflateReset`. `DPNetCodec::Compress` refuses inputs shorter than 0x20 bytes.

- Compression runs only on the server. `CDPClientProxy::SendMsgs` (`src/Engine/DALib/DPClientProxy.cpp`) packs queued messages into blocks of up to 0x400 bytes (a larger message below 0x7fff bytes forms its own block; one of 0x7fff bytes or more goes out raw), deflates each block and sends the deflated bytes when they are not longer than the block, the raw block otherwise. The bytes go into the DirectPlay packets to the client.
- Decompression runs on the client. `CDPClient::DispatchMsgs` (`src/Engine/DALib/DPClient.cpp`) inflates every received block into a 0x7fff-byte buffer and passes the raw block on when `inflate` does not return `Z_STREAM_END`.

No other code of the game calls zlib. No file, save or archive goes through it, and the gz and MiniZip functions of the DLL have no caller.

### Retail

`EXE\zlib.dll`, its own DLL. Version resource: FileVersion `1.1.4.0`, LegalCopyright `(C) 1995-2002 Jean-loup Gailly & Mark Adler`. Strings: `deflate 1.1.4 Copyright 1995-2002 Jean-loup Gailly`, `inflate 1.1.4 Copyright 1995-2002 Mark Adler`, `unzip 0.18 Copyright 1998-2002 Gilles Vollant` and `zip 0.18 Copyright 1998-2002 Gilles Vollant`. The export table has ordinal base 1, 87 slots and 65 names. `DALib.dll` is the only retail module that imports it, by ordinal: 4 `deflate`, 6 `deflateEnd`, 8 `deflateInit_`, 10 `deflateReset`, 19 `inflate`, 20 `inflateEnd`, 22 `inflateInit_`, 23 `inflateReset`. The calling convention and the full export list are in [re/zlib.md](re/zlib.md).

### Decomp

`src/ThirdParty/zlib/vendor` holds zlib 1.3.1 and MiniZip. `src/ThirdParty/zlib/zlib.vcxproj` builds them with `ZLIB_WINAPI` into `bin\zlib.dll`. `src/ThirdParty/zlib/zlib.def` places the 65 names at retail's ordinals. `zlibVersion` is exported from `FreelancerZlibVersion` (`src/ThirdParty/zlib/ZlibVersion.c`), which returns `"1.1.4"`. The version resource (`src/ThirdParty/zlib/zlib.rc`) carries retail's values, FileVersion `1.1.4.0`. The built DLL has the same names at the same ordinals as retail's, with `__stdcall` functions (`adler32 = _adler32@12`). The decomp's `DALib.dll` imports the same eight ordinals.

### Differences

Upstream: the files in `src/ThirdParty/zlib/vendor` are those of the zlib 1.3.1 release (`zlib-1.3.1.tar.gz`, MiniZip from its `contrib/minizip`) without changes. The local files are outside `vendor`: `zlib.def`, `ZlibVersion.c` and `zlib.rc`.

Retail's copy: for the calls the game makes, the two DLLs produce the same bytes. Inputs of 32 to 32,766 bytes (19,848 inputs: random bytes, zeros, text, binary records, low-entropy bytes and runs), deflated through each DLL with the codec's sequence of calls and output sizes, give byte-identical output and the same return codes, and each DLL inflates the other's output back to the input. A decomp server therefore sends the same bytes as a retail server for the same block, and chooses between deflated and raw blocks in the same way. On the client, a raw block passes `inflate` in either version only if it forms a complete zlib stream with a matching Adler-32 checksum.

### Licence notice

`src/ThirdParty/zlib/vendor/LICENSE` (the zlib licence, `(C) 1995-2022 Jean-loup Gailly and Mark Adler`) and the notice at the top of `src/ThirdParty/zlib/vendor/zlib.h`. The MiniZip files carry their own notices in their headers (Gilles Vollant, Even Rouault, Mathias Svensson) and in `src/ThirdParty/zlib/vendor/minizip/MiniZip64_info.txt`.

### Open points

- The equality of the compressed bytes rests on the sample above and is not shown for every input.
- The behaviour of the two `inflate` versions on malformed or truncated streams is not compared. The client reaches it only with a raw block or a damaged packet.

## qhull

### Purpose

IVP builds a convex ledge from a set of points in `IVP_SurfaceBuilder_Pointsoup::convert_pointsoup_to_compact_ledge_internal` (`src/ThirdParty/IVP/ivp_compact_builder/ivp_surface_builder_pointsoup.cpp`). It calls `qh_new_qhull` in three dimensions with the options `qhull Qs Pp C-0 W1e-14 E1.0e-18`. If qhull fails, IVP retries with `qhull Qs QJ%G C-0 Pp W1e-14 E1.0e-18`, starting with a joggle of `1e-12f`. If conversion to a ledge fails, IVP can also retry with a reduced set of points. A failed joggled call or a conversion that removes no points updates the joggle to `(float)(((double)Joggle + 1e-12f) * 1.2f)`. Retries stop when it reaches `0.02f`. `try_to_build_convex_ledge_from_qhull_result` turns every facet into a plane of the ledge and reads its vertices with `qh_facet3vertex`.

The game reaches this for two shapes:

- the default part, a pyramid of five points (`PhyArch::GetDefaultPart`, `src/Game/Common/Physics/PhySys.cpp`);
- the box phantom, eight corners from the half extents (`PhySys::CreatePhantom`, `src/Game/Common/Physics/Phantom.cpp`).

The collision hulls of ships, stations and other objects come precompiled in the `.sur` files and are copied as stored (`src/Game/Common/Physics/PhyArch.cpp`). They do not pass through qhull. qhull's error reports go to `ivp_message` (`src/ThirdParty/IVP/ivp_utility/ivp_message_router.cpp`).

### Retail

Built into `common.dll`. Strings: the version `ipion 99/07/10`, the two option lines `qhull Qs Pp C-0 W1e-14 E1.0e-18` and `qhull Qs QJ%G C-0 Pp W1e-14 E1.0e-18`, and `*** Qhull failed. Retrying with different parameters.`. The option texts of later qhull releases are absent: `common.dll` has no `Qtriangulate`, `Q10-no-narrow` or `Q11-trinormals`.

### Decomp

`src/ThirdParty/qhull/vendor`, built by `src/ThirdParty/qhull/qhull.vcxproj` as a static library that `Common.dll` links. `qhull.h` sets `qh_VERSION` to `"ipion 99/07/10"`; its comment states that the source is qhull 2002.1.

### Differences

Upstream: every source file in `src/ThirdParty/qhull/vendor` differs from the qhull 2002.1 release; `COPYING.txt` and `README.txt` are unchanged. The changes bring the code to retail's behaviour, and each one carries a comment with the retail address. The comments describe retail's copy as the qhull 2.6 algorithm. By kind:

- Features that retail lacks are removed: triangulated output (`Qt`, `qh_triangulate`), `qh_findbesthorizon`, `qh_check_output` and `qh_check_points`, the options `Q10`, `Q11` and `QTn`, and their statistics (`global.c`, `poly2.c`, `stat.h`).
- Functions follow retail's form: among others `qh_findbest`, `qh_findbestnew` and `qh_sharpnewfacets` (`geom.c`, `geom2.c`), and the outside distance that 2002.1 computes in the macro `qh_DISToutside` (`user.h`).
- Constants: `qh_MAXnarrow` is -0.98 and `qh_WARNnarrow` -0.9999; `qh_CPUclock` and `qh_SECticks` are 1, so qhull never calls `clock` (`user.h`).
- Floating-point order: `qh_distplane` sums the products from the highest coordinate down and adds the offset last (`geom.c`). `qh_randomfactor` in `geom2.c` multiplies by `RANDOMa`, which `global.c` computes during initialization.
- Messages: most error reports go to `ivp_message` (declared in `mem.h`) in place of `fprintf(qh ferr, ...)`. `qh_errexit` skips the report when `qh ferr` is null, which it is for the game's calls.
- The version string.

Retail's copy: the game passes the same two option lines as retail. The comments record the adjusted functions one by one; a comparison of the whole library with retail's copy is not part of the tree.

### Licence notice

`src/ThirdParty/qhull/vendor/COPYING.txt` (the qhull licence of The Geometry Center, `Qhull, Copyright (c) 1993-2002`) and the copyright line in the header of each file (`copyright (c) 1993-2002, The Geometry Center`).

### Open points

- The decomp's qhull is not compared with retail's copy function by function beyond the adjustments recorded in the comments. This is judged not to matter for the game: the only inputs are a pyramid of five points and the eight corners of a box.
- For joggled retries, `qh_RANDOMtype 5` selects qhull's Park–Miller generator (`qh_rand` in `geom2.c`). Its seed has not been compared with retail's.

## Lua

### Purpose

Thorn runs the `.thn` scene scripts (menu intros, rooms, cutscenes) as Lua 3.2 chunks, and its native scene reads the globals the chunk produces. The shipped scripts are Lua bytecode. See [re/thorn.md](re/thorn.md) and [re/thorn_thn_format.md](re/thorn_thn_format.md). `luaprofile.dll` provides the DACOM component `"ILua"`, which no retail module creates and which retail does not load; see [re/luaprofile.md](re/luaprofile.md).

### Retail

Built into `thorn.dll` and into `luaprofile.dll`, each with its own copy. Both carry the strings `$Lua: Lua 3.2 Copyright (C) 1994-1999 TeCGraf, PUC-Rio $` and `Lua 3.2` (the value of `_VERSION`). `Lua 3.2` is the `LUA_VERSION` of the Lua 3.2 release; 3.2.1 and 3.2.2 carry their own numbers.

### Decomp

- `src/Engine/Thorn/lua32`, compiled by `src/Engine/Thorn/Thorn.vcxproj` into `Thorn.dll`: the core, `lmathlib.c`, `liolib.c` and `lstrlib.c` (`lstrlib.c` supplies helpers to `liolib.c`; `lua_strlibopen` is not called). The parser comes from `lparser_stub.c`, which includes `src/Engine/LuaProfile/lua32/src/lparser.c`.
- `src/Engine/LuaProfile/lua32`, compiled by `src/Engine/LuaProfile/luaprofile.vcxproj` into `luaprofile.dll`: the core with the base library only, and `lua32_layout.c` (size checks of `lua_State` and `TObject`).

Both are based on Lua 3.2.2. `ORIGIN.txt` in each folder names the source archive (`lua-3.2.2.tar.gz`; Thorn's also gives its SHA-256) and summarises the local changes.

### Differences

Upstream (Lua 3.2.2), Thorn's copy:

- `include/lua.h`: `LUA_VERSION` is `"Lua 3.2"`, retail's `_VERSION`.
- `include/lauxlib.h`, with its users in `lbuiltin.c`, `lib/liolib.c`, `lib/lstrlib.c` and `lundump.c`: number to integer conversions go through `LuaAuxRetailInt`, the low word of a 64-bit truncation, as retail's MSVCRT `_ftol` gives it.
- `lobject.c`, `lobject.h`, `lundump.c`: number parsing (`luaO_str2d`, `LuaParseStoredNumber`, `LuaParseSignedNumberObject`) follows retail's x87 code.
- `lvm.c`: `luaV_tostring` formats numbers with `MsvcrtFormatLuaNumber` (`src/include/Decomp/MsvcrtNumericFormat.h`), retail's MSVCRT `%.16g` output.
- `lib/lmathlib.c`: the math functions use retail's x87 instructions (`FSIN`, `FCOS`, `FPTAN`, `FPATAN`).
- `llex.c`: the source directives (`$debug`, `$nodebug`, `$endinput`, `$end`, `$if`) are processed in retail's order; `#include <stdio.h>` for `sprintf`.
- `ldo.c`: `lua_dofile` reopens every binary input in binary mode, including `stdin`, as Lua 3.2 does (3.2.2 skips `stdin`).
- `lib/lstrlib.c`: the range check of `strchar` lets equal and unordered values pass, as retail does.
- `lapi.c`, `lstring.c`, `ltable.c`, `ltm.c`: comments with retail addresses and renamed helpers.

Luaprofile's copy: `include/lua.h` (the version), `ldo.c` and `lvm.c` (as in Thorn), `llex.c` (the `$if` name test uses the CRT character class mask 0x103), `lbuiltin.c` (a compile-time check of the 34 base functions) and `lparser.c`. `lparser.c` is the parser of both DLLs: a number constant matches an existing one when the two are equal or unordered, and `code_number` converts as retail does. Both copies also correct the comment for `LEOP` in `lopcodes.h` to show the inclusive comparison (`<=`). The other files of luaprofile's copy are unchanged from 3.2.2.

Retail's copy: the floating-point differences that remain are in [deviations.md](deviations.md#thorn-shading-ivp-network-codecs-sound-floating-point-code-in-c-that-differs-only-on-inputs-or-x87-modes-the-game-does-not-produce) (`lobject.c`, `lvm.c`, `math_sqrt` in `lmathlib.c`). The number formatting is in [crt_compat.md](crt_compat.md), "Behaviour that is reproduced", and Lua's `io_date` under "Places where a difference can matter".

### Licence notice

`src/Engine/Thorn/lua32/COPYRIGHT` and `src/Engine/LuaProfile/lua32/COPYRIGHT`, the Lua copyright notice of the 3.2.2 release, unchanged.

### Open points

- Lua 3.2.2 fixes two faults of 3.2: `lua_settable` (`lapi.c`) reserves stack space for a tag method call, and `str_checkname` (`lparser.c`) reads the constant after the call that can move the constant table. The decomp keeps both. Whether retail's copies have them is not examined. The first matters only when the Lua stack is full, the second only when a name constant grows the table while a script is parsed; the shipped scripts are bytecode and are not parsed.

## Ipion Virtual Physics (IVP)

### Purpose

IVP simulates the rigid bodies, detects collisions, computes friction and answers ray and sphere queries. The game reaches it through `PhySys`; see [re/common_physys.md](re/common_physys.md).

### Retail

Built into `common.dll`. The library's class names appear in the RTTI and in the mangled export names of `common.dll` (for example `IVP_Controller_Phantom`, `IVP_Core`, `IVP_Collision_Filter_Coll_Group_Ident`). Other strings: `Tried to create physics before Ipion was initialized.` and the performance counter names `cu.ipion.hulls`, `cu.ipion.mdist`, `cu.ipion.cmdist`, `cu.ipion.ints` and `cu.ipion.ctrls`. `common.dll` has no version string of the library.

### Decomp

`src/ThirdParty/IVP`, in four folders: `ivp_physics`, `ivp_collision`, `ivp_compact_builder` and `ivp_utility`. The files are compiled as part of `src/Game/Common/Common.vcxproj` into `Common.dll`; there is no separate project. Each file header names its retail origin (`Retail: Common.dll (Ipion physics), ...`). The class and method names are the library's own, and the functions follow retail's, with the retail address in the comments. The tree holds no vendor release of the library and names no version.

### Differences

The decomp's IVP is rebuilt from retail's code, so there is no upstream release to compare it with. Its differences from retail are in [deviations.md](deviations.md): [indeterminate stack bytes are written as zeros](deviations.md#all-modules-indeterminate-stack-bytes-are-written-as-zeros) (`IVP_Contact_Point`); [guards against faults the original also has](deviations.md#all-modules-guards-against-faults-the-original-also-has) (freed memory in `IVP_ListManager::SplitOffCoreGroup`, empty interface slots and unused results); [x87 intermediates held in a `double`](deviations.md#commondll-physics-step-x87-intermediates-held-in-a-double-angles-can-differ-in-the-last-bits); and [floating-point code in C++ that differs only on inputs or x87 modes the game does not produce](deviations.md#thorn-shading-ivp-network-codecs-sound-floating-point-code-in-c-that-differs-only-on-inputs-or-x87-modes-the-game-does-not-produce). In short: the decomp defines values where retail leaves memory or registers undefined, frees a friction record once, and can differ from retail in the last bits of a trigonometric result inside the physics step, so a physics run does not reproduce retail's values bit for bit. One fault of retail is corrected ([retail_bugs_fixed.md](retail_bugs_fixed.md), CO-042) and one is kept ([retail_bugs_kept.md](retail_bugs_kept.md), CO-041).

### Licence notice

None. `src/ThirdParty/IVP` has no licence file, and the file headers carry no notice of another party.

### Open points

- The version of the library in retail and its origin beyond the names in `common.dll` are not established.

## Libraries and system parts that replace the original's

- **Direct3D 9 in place of Direct3D 8.** Retail's render pipeline `rp8.dll` draws through Direct3D 8. The decomp's `RP9.dll` does the same work on Direct3D 9 and answers the same interfaces; see [re/rp9.md](re/rp9.md).
- **D3DX 8.1 and IJG libjpeg in `rp8.dll`.** Retail's renderer links D3DX 8.1 statically (it imports no `d3dx8.dll`; strings such as `D3DXERR_INVALIDDATA`). D3DX brings the IJG JPEG library: `Copyright (C) 1996, Thomas G. Lane` and the version `6a  7-Feb-96`. The decomp replaces these functions with `src/Engine/RP9/Image.cpp`; see [re/rp9.md](re/rp9.md) and [re/render.md](re/render.md).
- **C runtime and standard library.** Retail's modules import `MSVCRT.dll` and `MSVCP60.dll`, the runtime and standard library of Visual C++ 6. The decomp uses the current UCRT and standard library; [crt_compat.md](crt_compat.md) lists where it reproduces the old behaviour.
- **MFC.** Retail's `FLServer.exe` imports `MFC42.DLL`, the MFC of Visual C++ 6. The decomp's `FLServer.exe` links MFC dynamically (`UseOfMfc` Dynamic in `src/FLServer/FLServer.vcxproj`) and imports `mfc140.dll`.
- **Regular expressions of the server's chat commands.** Retail's `server.dll` links the GRETA regular expression library statically; the decomp uses `std::wregex` ([deviations.md](deviations.md), "Server.dll: chat commands on std::wregex instead of GRETA").
- **SDK headers.** `src/include/SDK/D3D8Min.h`, `DPlay8Min.h` and `DSound8.h` are decomp-only headers in place of the DirectX 8 SDK headers: `D3D8Min.h` defines the D3D8 names on top of the Windows SDK's `d3d9.h`, `DPlay8Min.h` holds the DirectPlay 8 definitions that DALib, the list server library and the list server use, and `DSound8.h` includes the Windows SDK's DirectSound header with `DIRECTSOUND_VERSION` 0x0800. `src/include/SDK/DwSharedMem.h` stands in for the header of the Dr. Watson (`dw15.exe`) SDK, which the Windows SDK does not ship.

## Outside code and binaries used as shipped

- **MP3 decoding.** `soundmanager.dll` and `soundstreamer.dll` import `MSACM32.dll` and name the Windows codec `Fraunhofer IIS MPEG Layer-3 Codec (advanced)`; the codec is part of Windows and is not shipped with the game. See [deviations.md](deviations.md), "SoundManager / SoundStreamer: Fraunhofer ACM (decode only) (SOUND-ACM-DECODE-ONLY)".
- **`ebueula.dll`.** The EULA dialog (version resource: FileDescription `EulaDll`, FileVersion `1, 2001, 7, 3001`, CompanyName `Microsoft Corporation`). `freelancer.exe` calls the retail binary as shipped; see [dll_inventory.md](dll_inventory.md).
- **Resource DLLs.** `resources.dll`, `infocards.dll`, `misctext.dll`, `nameresources.dll`, `equipresources.dll`, `offerbriberesources.dll`, `misctextinfo2.dll` and `serverresources.dll` hold the original's texts, infocards, menus and dialogs and no code. The programs use the game installation's files as shipped; the repository and the release archive contain none of them. See [re/resources.md](re/resources.md).
- **`dw15.exe`.** Microsoft Application Error Reporting (FileVersion `10.0.3005`), shipped with retail. The crash filters of the decomp's `freelancer.exe` (`src/Freelancer/Client/Core/Main.cpp`) and `FLServer.exe` (`src/FLServer/CrashReport.cpp`) start the shipped binary as retail's do and hand it the shared block of `DwSharedMem.h`.
- **`unicows.dll`.** The Microsoft Layer for Unicode (FileVersion `1.0.3665.0`), shipped with retail for Windows 9x. The decomp has no counterpart.
- **MD5.** `DALib.dll` exports its own class `MD5Hash` (for example `?CalcValue@MD5Hash@@QAE_NXZ`); neither its code nor its strings carry a notice of another party. The decomp's class is `CMD5Hash` in `src/Engine/DALib/MD5Hash.cpp`, used by `CPlayerAccount` (`src/Game/Common/Core/PlayerAccount.cpp`).
- **CryptoAPI.** `gundll.dll` calls the Windows CryptoAPI (`CryptAcquireContextA`, `CryptImportKey`, `CryptEncrypt`, `CryptDecrypt` and others) and has no cryptographic code of its own. The decomp calls the same functions in `src/Network/GunDll/Crypto.cpp`.

## Code explorer

The code explorer (`tools/explorer`) is not part of the game. Its compiled web interface is in the repository under `tools/explorer/ui/`; the build (`tools/explorer/web/vite.config.ts`) bundles the npm packages of `tools/explorer/web/package.json` into it. The versions below are those of `tools/explorer/web/package-lock.json`. The page loads no code or font from another site.

### Fonts

Three font families, bundled from the Fontsource packages into `tools/explorer/ui/assets/` as latin subsets in woff2 and woff.

| Family | Use in the explorer | Package | Licence | Copyright |
|---|---|---|---|---|
| Barlow Semi Condensed | headings, navigation, panel titles, stat numbers | `@fontsource/barlow-semi-condensed` 5.3.1 | SIL Open Font License 1.1 | 2017 The Barlow Project Authors (`github.com/jpt/barlow`) |
| Barlow | interface text and guide text | `@fontsource/barlow` 5.3.1 | SIL Open Font License 1.1 | 2017 The Barlow Project Authors (`github.com/jpt/barlow`) |
| JetBrains Mono | code listings, paths, symbol names | `@fontsource/jetbrains-mono` 5.3.1 | SIL Open Font License 1.1 | 2020 The JetBrains Mono Project Authors (`github.com/JetBrains/JetBrainsMono`) |

The font files are the packages' files without changes. The build copies each package's licence text to `tools/explorer/ui/assets/licenses/<package>-LICENSE.txt`.

### Libraries

| Package | Use in the explorer | Version | Licence |
|---|---|---|---|
| `svelte` | the interface's components and their runtime | 5.60.2 | MIT |
| `cytoscape`, `cytoscape-elk` | graphs of modules and class hierarchies | 3.35.0, 2.4.0 | MIT |
| `elkjs` | layout of those graphs | 0.9.3 | EPL-2.0 |
| `mermaid` | diagrams in the guides | 11.17.2 | MIT |
| `marked` | Markdown of the guides | 15.0.12 | MIT |
| `shiki` | syntax highlighting of code listings | 1.29.2 | MIT |
| `minisearch` | the search | 7.2.0 | MIT |

The packages' own dependencies are bundled with them, among them `d3` 7.9.2 (ISC), `katex` 0.16.47 (MIT) and `dompurify` 3.5.1 (MPL-2.0 or Apache-2.0), all three through `mermaid`. The bundle keeps the licence comments that the packages' code marks for keeping (`/*!`), such as DOMPurify's; the packages' licence files are not copied into `tools/explorer/ui/`.
