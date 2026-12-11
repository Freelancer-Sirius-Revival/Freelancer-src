# Freelancer DLL inventory

This page lists the modules of the client and server: what each original DLL does, where its code is in the decomp, and whether the decomp rebuilds it.

Details of a module are in `docs/re/<module>.md`, where such a page exists. Facts about single functions are in the comments at the functions. Calls through the vtable of another module are described in [cross_dll_protocol.md](cross_dll_protocol.md).

Status: **decomp** means the module is built from the sources named in its row. **none** means the decomp does not rebuild it.

The original DLLs with code are never loaded; the original's resource DLLs, which hold only texts and dialogs, are used as shipped (see [Resource DLLs](#resource-dlls)). `bin/DACOM.INI` sets `DllPath = .\`, and every `[Libraries]` entry points into `bin\`. The original game lists its libraries in `[Libraries]` of its own `DACOM.INI`. The file `FL_DevOnlyLibs.ini` of the original is not in the repository. The list server library `gundll.dll` is not in `[Libraries]`: both programs load it by the path `..\exe\gundll.dll`. Every configuration builds `gundll.dll` into its own output folder (`bin\`, `bin_debug\`, `binasan\`). For a game started from one of these folders the path names the repository's `EXE\` folder, to which the Release build copies its library; the Debug and DebugASan games load that Release copy. In a game installation, where the program folder is itself named `EXE`, the path names the program folder, and the library is there with the other files of `bin\`.

## Engine (the DACOM chain, order as in `[Libraries]`)

| DLL | Role | Sources | Status |
|-----|------|-----------|--------|
| `dacom.dll` | core: `COManager`, the built-in INI parser (`IProfileParser`), CRC registry, `FDUMP`, `LogStream` | `src/Engine/DACOM` | decomp |
| `DALib.dll` | `DALib::Startup/Shutdown`, brings up the rest of the engine; in retail pulls in zlib by ordinal | `src/Engine/DALib` | decomp |
| `ReadFile.dll` | `FileSystem` (DOS/UTF/MEM), `SearchPath` | `src/Engine/ReadFile` | decomp |
| `x86math.dll` | `3DMathEngine` | `src/Engine/X86Math` | decomp |
| `EngBase.dll` | `Animation`, `Hardpoint`, `Engine`, `ChannelArchetype` | `src/Engine/EngBase` | decomp |
| `system.dll` | `SystemContainer`, loading of `[System]` components | `src/Engine/System` | decomp |
| `rp8.dll` (decomp: `RP9.dll`) | render pipeline; the decomp is a Direct3D 9 pipeline (`DirectX9`), see [rp9.md](re/rp9.md) | `src/Engine/RP9` | decomp |
| `SoundManager.dll` / `SoundStreamer.dll` | SFX (DirectSound/EAX) and streaming audio (ACM); create DirectSound via `CoCreateInstance` | `src/Engine/SoundManager`, `src/Engine/SoundStreamer` | decomp |
| `Deformable2.dll` | deformable meshes, skinning, IK | `src/Engine/Deformable2` | decomp |
| `Thorn.dll` | THORN: `.thn` scene scripts, embedded Lua 3.2, curves | `src/Engine/Thorn` | decomp |
| `Shading.dll` | textures, materials, batcher | `src/Engine/Shading` | decomp |
| `RendComp.dll` | `VMesh`, `TriMesh`, `SphereMesh`, `RenderManager` | `src/Engine/RendComp` | decomp |
| `alchemy.dll` | particles / FX | `src/Engine/Alchemy` | decomp |
| `ximage.dll` | `BigImage` (large intro/RichDisplay rasters) | `src/Engine/XImage` | decomp |
| `flmaterials.dll` | FL game materials, `FLAppearance` | `src/Engine/FLMaterials` | decomp |
| `zlib.dll` | C API (not DACOM, not in `[Libraries]`); retail `DALib` imports it by ordinal | `src/ThirdParty/zlib` | decomp |
| `Common.dll` | shared runtime: `Csys`, INI, networking, hardpoint, physical objects. About 3.9k exports, C++ classes, not factories. `freelancer.exe` links against the decomp's `Common.lib` | `src/Game/Common` (+ `src/ThirdParty/IVP`, `src/ThirdParty/qhull`) | decomp |
| `luaprofile.dll` | Lua 3.2 VM, the DACOM component `"ILua"`; not loaded in retail, not in `[Libraries]`. `IProfileParser` is answered by the built-in dacom parser | `src/Engine/LuaProfile` | decomp |
| `movie.dll` | intro video (`MediaPlayer::*`, WM ASF Reader graph) | `src/Engine/Movie` | decomp |
| `imeui.dll` | IME UI (CJK) | `src/Engine/IMEUI` | decomp |

`IVP` (physics) and `qhull` are part of the `Common` build; the libraries of other parties are described in [third_party.md](third_party.md). The interfaces shared between modules are in `src/include/`.

## Client, game world, server

| DLL | Role | Sources | Status |
|-----|------|-----------|--------|
| `freelancer.exe` | entry point, menu, space, UI | `src/Freelancer` | decomp |
| `Content.dll` | missions, AI, populators; loaded from `[Initial SP DLLs]` after engine initialisation; lives in `DLLS/BIN/` in the original game's installation; in this project it is built into `bin\` and loaded from there (the `path` key of `[Initial SP DLLs]` and `[Initial MP DLLs]` in `bin\freelancer.ini` is `.`) | `src/Game/Content` | decomp |
| `rpclocal.dll` | local SP server, a thin wrapper over `Server.dll` (`IServer`) | `src/Network/RPCLocal` | decomp |
| `Server.dll` | server side of the world (SP and dedicated) | `src/Game/Server` | decomp |
| `FLServer.exe` | dedicated server | `src/FLServer` | decomp |
| `remoteserver.dll` / `RemoteClient.dll` | MP transport (client and server sides of one `Network\` code base) | `src/Network/RemoteServer`, `src/Network/RemoteClient`, `src/Network/RemoteCommon` | decomp |
| `gundll.dll` | list server library: a COM object over DirectPlay 8 through which the dedicated server registers with a list server and the client fetches the server list; not a DACOM component, loaded by DALib's `CGunWrapper` from `..\exe\gundll.dll`. See [gundll.md](re/gundll.md) and [list_server_protocol.md](re/list_server_protocol.md) | `src/Network/GunDll` | decomp; built into `bin\`, copied to `EXE\` by the Release build |
| `listserver.exe` | list server: a DirectPlay 8 server with which dedicated servers register and from which clients fetch the server list, through the original or the rebuilt `gundll.dll`; not part of the original game, not loaded by it. See [listserver.md](listserver.md) | `src/ListServer` | decomp-only program; built into `bin\` |

## Resource DLLs

| DLL | Role | Sources | Status |
|-----|------|-----------|--------|
| `resources.dll`, `infocards.dll`, `misctext.dll`, `nameresources.dll`, `equipresources.dll`, `offerbriberesources.dll`, `misctextinfo2.dll`, `serverresources.dll` | the texts, infocards, menus and dialogs of the original game; DLLs without code | the game installation's `EXE` folder; the set-up copies them into `bin\` | none; used as shipped |
| `DecompResources.dll` | the texts of the decomp's own features; without it the programs show the built-in English texts | `src/Game/Resources/DecompResources` | decomp-only DLL; built into `bin\` |

More in [resources.md](re/resources.md).

## Not rebuilt by the decomp

| DLL | Role | Comment |
|-----|------|-------------|
| `jflp.dll`, `HudShift.dll` | mods: patch code at fixed addresses | must **not** be added to `bin/DACOM.INI`: the game crashes; status: none. See "Plugins and mods built for the original" below |
| `ebueula.dll` | EULA dialog | none; a third-party retail binary, called from `freelancer.exe` as is |
| `unicows.dll` | Layer for Unicode (Win9x) | none, not needed on Win10+ |
| `debuglib.dll` | developer library: a TCP channel for debug messages (`DebugServer`, `DebugClient`) and a small HTTP server (`HTTPServer`); named in the original's `dacomsrv.ini`, its components are created by no module of the original | none; left out, see [deviations.md](deviations.md) |

## Plugins and mods built for the original

A module built for the original game's program files does not work with the decomp and must not be added to its library lists. This applies to server plugins and hook libraries, and to client mods that are DLLs (`jflp.dll`, `HudShift.dll` above). Mods that consist of data files only (ini files, models, textures, sounds) are not affected.

Three things differ, and each alone is enough:

- **Code addresses.** Such modules patch bytes at fixed addresses of the original program files and replace entries of its tables. The decomp's files have other addresses, so a patch overwrites unrelated code.
- **Export names and ordinals.** The decomp's modules export other names than the original's. Functions and classes follow the decomp's naming rules (`PlayerDB::Logout`, where the original exports `PlayerDB::Logout`), and several parameter types are declared differently (`wchar_t`, `bool`, `float` and standard library types). Of the 3859 names that the original `Common.dll` exports, 1155 exist in the decomp's `Common.dll`; of the 524 names of `Server.dll`, 377. The ordinals differ as well, because an ordinal follows from the alphabetical order of the module's own name list. A module that imports a missing name is not loaded. A module that imports by ordinal is loaded and calls another function.
- **Standard library objects.** Strings, lists, vectors and maps of the original's 1998 standard library have another size and layout than those of the current one (a string has 16 bytes there and 28 here; a list iterator 4 and 12). A function that takes or returns such an object cannot be called correctly from a module built for the original, whatever its name.

For the same reasons the decomp's modules and the original's cannot be mixed: all of them come from one build.

## Client startup order

The client starts in this order:

1. `freelancer.exe` `WinMain` calls `DALib::Startup`, which reads `DACOM.INI` and loads `[Libraries]`.
2. It opens the `FileSystem` and checks that the components are present (`IHardpoint`, `IRenderer`, `ITextureLibrary`, `IMaterialLibrary`, `IAlchemy`, `IMaterialBatcher`).
3. The render pipeline (RP9) is initialised.
4. The resource DLLs named in `freelancer.ini` are loaded.

The server module and the Content modules are not part of the start-up. They are loaded each time a game starts (a new game, a loaded game or a connection to a server), and at start-up only when `[Login]` in `freelancer.ini` names a login and a character:

1. `StartServer` loads the server module: in single player the module named by `local_server` in `[Freelancer]` (`rpclocal.dll`, which loads `Server.dll`), in multiplayer `RemoteServer.dll`.
2. In single player, the `Startup` of `Server.dll` reads the game data through `DataConfig` and loads the Content modules listed in `[Initial SP DLLs]`.
3. The client connects to the server and logs in.

## Address ranges of the retail modules

These are the address ranges of the original program files at their preferred load addresses (image bases), taken from their PE headers. An address in the comments and documents is an address in this range of its module; find the row whose range contains it. The ranges of some modules overlap, because the original's image bases collide: Windows loads such a module at another address, but the addresses in the comments are always those of the image base.

| Module | ImageBase | End | Size |
|--------|-----------|-----|------|
| `FLServer.exe` | `0x00400000` | `0x00432000` | 200 KiB |
| `freelancer.exe` | `0x00400000` | `0x00686000` | 2584 KiB |
| `alchemy.dll` | `0x06200000` | `0x06260000` | 384 KiB |
| `Common.dll` | `0x06260000` | `0x065a4000` | 3344 KiB |
| `dacom.dll` | `0x065b0000` | `0x065bb000` | 44 KiB |
| `DALib.dll` | `0x065c0000` | `0x065cd000` | 52 KiB |
| `debuglib.dll` | `0x065d0000` | `0x065eb000` | 108 KiB |
| `deformable2.dll` | `0x065f0000` | `0x06606000` | 88 KiB |
| `engbase.dll` | `0x06610000` | `0x0662e000` | 120 KiB |
| `equipresources.dll` | `0x06630000` | `0x066f0000` | 768 KiB |
| `flmaterials.dll` | `0x066f0000` | `0x0670a000` | 104 KiB |
| `imeui.dll` | `0x06710000` | `0x06720000` | 64 KiB |
| `infocards.dll` | `0x06720000` | `0x067ff000` | 892 KiB |
| `luaprofile.dll` | `0x06800000` | `0x06811000` | 68 KiB |
| `misctext.dll` | `0x06820000` | `0x06a57000` | 2268 KiB |
| `misctextinfo2.dll` | `0x06a60000` | `0x06ab7000` | 348 KiB |
| `movie.dll` | `0x06ac0000` | `0x06ae7000` | 156 KiB |
| `nameresources.dll` | `0x06af0000` | `0x06b3b000` | 300 KiB |
| `RemoteClient.dll` | `0x06b30000` | `0x06b79000` | 292 KiB |
| `offerbriberesources.dll` | `0x06b40000` | `0x06b62000` | 136 KiB |
| `readfile.dll` | `0x06b70000` | `0x06b7d000` | 52 KiB |
| `remoteserver.dll` | `0x06bd0000` | `0x06c19000` | 292 KiB |
| `rendcomp.dll` | `0x06c20000` | `0x06c3b000` | 108 KiB |
| `resources.dll` | `0x06c40000` | `0x06cf7000` | 732 KiB |
| `Server.dll` | `0x06ce0000` | `0x06da0000` | 768 KiB |
| `rp8.dll` | `0x06d00000` | `0x06d7b000` | 492 KiB |
| `rpclocal.dll` | `0x06d80000` | `0x06dc1000` | 260 KiB |
| `serverresources.dll` | `0x06e90000` | `0x06eaa000` | 104 KiB |
| `content.dll` | `0x06ea0000` | `0x06fe5000` | 1300 KiB |
| `shading.dll` | `0x06eb0000` | `0x06edb000` | 172 KiB |
| `soundmanager.dll` | `0x06ee0000` | `0x06eef000` | 60 KiB |
| `soundstreamer.dll` | `0x06ef0000` | `0x06f05000` | 84 KiB |
| `system.dll` | `0x06f10000` | `0x06f16000` | 24 KiB |
| `thorn.dll` | `0x06f20000` | `0x06f66000` | 280 KiB |
| `x86math.dll` | `0x06f70000` | `0x06f77000` | 28 KiB |
| `ximage.dll` | `0x06f80000` | `0x06f87000` | 28 KiB |
| `ebueula.dll` | `0x10000000` | `0x10013000` | 76 KiB |
| `gundll.dll` | `0x10000000` | `0x1007e000` | 504 KiB |
| `zlib.dll` | `0x10000000` | `0x10011000` | 68 KiB |
| `dw15.exe` | `0x30000000` | `0x3002d000` | 180 KiB |
| `unicows.dll` | `0x7f2d0000` | `0x7f30c000` | 240 KiB |
