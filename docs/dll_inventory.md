# Freelancer DLL inventory

This page lists the client and server modules of Freelancer with the source folder of each
module the decomp builds, the client's load order and the address ranges of the original
modules. The [module notes](re/) give implementation details and
[cross-DLL calls](cross_dll_protocol.md) the interface conventions.

`bin/DACOM.INI` sets `DllPath = .\`, so the engine loads the modules listed in `[Libraries]`
from `bin\`. The game also needs the original [resource DLLs](#resource-dlls) and licence
dialog. The repository does not contain the original `FL_DevOnlyLibs.ini`.

The client and the dedicated server load the rebuilt `gundll.dll` (`src/Network/GunDll`) from
`..\exe\gundll.dll`. The original DLL is not used. Each configuration builds a copy in its own
output folder, but only Release copies it to the repository's `EXE\` folder, so Debug and
DebugASan also load the Release copy. In a game installation the copy from `bin\` replaces the
original file in the `EXE\` folder.

## Engine (the DACOM chain, order as in `[Libraries]`)

| DLL | Role | Sources | Build |
|-----|------|-----------|--------|
| `dacom.dll` | core: `COManager`, the built-in INI parser (`IProfileParser`), CRC registry, `FDUMP`, `LogStream` | `src/Engine/DACOM` | built from source |
| `DALib.dll` | `DALib::Startup/Shutdown`, starts the rest of the engine; in the original imports zlib by ordinal | `src/Engine/DALib` | built from source |
| `ReadFile.dll` | `FileSystem` (DOS/UTF/MEM), `SearchPath` | `src/Engine/ReadFile` | built from source |
| `x86math.dll` | `3DMathEngine` | `src/Engine/X86Math` | built from source |
| `EngBase.dll` | `Animation`, `Hardpoint`, `Engine`, `ChannelArchetype` | `src/Engine/EngBase` | built from source |
| `system.dll` | `SystemContainer`, loading of `[System]` components | `src/Engine/System` | built from source |
| `rp8.dll` (decomp: `RP9.dll`) | render pipeline; the decomp is a Direct3D 9 pipeline (`DirectX9`), see [rp9.md](re/rp9.md) | `src/Engine/RP9` | built from source |
| `SoundManager.dll` / `SoundStreamer.dll` | SFX (DirectSound/EAX) and streaming audio (ACM); create DirectSound via `CoCreateInstance` | `src/Engine/SoundManager`, `src/Engine/SoundStreamer` | built from source |
| `Deformable2.dll` | deformable meshes, skinning, IK | `src/Engine/Deformable2` | built from source |
| `Thorn.dll` | THORN: `.thn` scene scripts, embedded Lua 3.2, curves | `src/Engine/Thorn` | built from source |
| `Shading.dll` | textures, materials, batcher | `src/Engine/Shading` | built from source |
| `RendComp.dll` | `VMesh`, `TriMesh`, `SphereMesh`, `RenderManager` | `src/Engine/RendComp` | built from source |
| `alchemy.dll` | particles / FX | `src/Engine/Alchemy` | built from source |
| `ximage.dll` | `BigImage` (large intro/RichDisplay rasters) | `src/Engine/XImage` | built from source |
| `flmaterials.dll` | FL game materials, `FLAppearance` | `src/Engine/FLMaterials` | built from source |
| `zlib.dll` | C API (not DACOM, not in `[Libraries]`); the original `DALib` imports it by ordinal | `src/ThirdParty/zlib` | built from source |
| `Common.dll` | shared runtime: `Csys`, INI, networking, hardpoint, physical objects. About 3.9k exports, C++ classes, not factories. `freelancer.exe` links against the decomp's `Common.lib` | `src/Game/Common` (+ `src/ThirdParty/IVP`, `src/ThirdParty/qhull`) | built from source |
| `luaprofile.dll` | Lua 3.2 VM, the DACOM component `"ILua"`; not loaded in the original, not in `[Libraries]`. The built-in dacom parser provides `IProfileParser` | `src/Engine/LuaProfile` | built from source |
| `movie.dll` | intro video (`MediaPlayer::*`, WM ASF Reader graph) | `src/Engine/Movie` | built from source |
| `imeui.dll` | IME UI (CJK) | `src/Engine/IMEUI` | built from source |

`IVP` (physics) and `qhull` are part of the `Common` build; see [third-party libraries](third_party.md) for details. The interfaces shared between modules are in `src/include/`.

## Client, game world, server

| DLL | Role | Sources | Build |
|-----|------|-----------|--------|
| `freelancer.exe` | entry point, menu, space, UI | `src/Freelancer` | built from source |
| `Content.dll` | missions, AI, populators; loaded from `[Initial SP DLLs]` after engine initialisation; in the original game's installation it is in `DLLS/BIN/`, in this project it is built into `bin\` and loaded from there (the `path` key of `[Initial SP DLLs]` and `[Initial MP DLLs]` in `bin\freelancer.ini` is `.`) | `src/Game/Content` | built from source |
| `rpclocal.dll` | local SP server, a thin wrapper over `Server.dll` (`IServer`) | `src/Network/RPCLocal` | built from source |
| `Server.dll` | server side of the world (SP and dedicated) | `src/Game/Server` | built from source |
| `FLServer.exe` | dedicated server | `src/FLServer` | built from source |
| `remoteserver.dll` / `RemoteClient.dll` | MP transport (client and server sides of one `Network\` code base) | `src/Network/RemoteServer`, `src/Network/RemoteClient`, `src/Network/RemoteCommon` | built from source |
| `gundll.dll` | list server library: a COM object over DirectPlay 8 through which the dedicated server registers with a list server and the client fetches the server list; not a DACOM component, loaded by DALib's `CGunWrapper` from `..\exe\gundll.dll`. See [gundll.md](re/gundll.md) and [list_server_protocol.md](re/list_server_protocol.md) | `src/Network/GunDll` | built from source into `bin\`; the Release build copies it to `EXE\` |
| `listserver.exe` | list server: a DirectPlay 8 server with which dedicated servers register and from which clients fetch the server list, through the original or the rebuilt `gundll.dll`; not part of the original game, not loaded by it. See [listserver.md](listserver.md) | `src/ListServer` | new program, built from source into `bin\` |

## Resource DLLs

| DLL | Role | Sources | Build |
|-----|------|-----------|--------|
| `resources.dll`, `infocards.dll`, `misctext.dll`, `nameresources.dll`, `equipresources.dll`, `offerbriberesources.dll`, `misctextinfo2.dll`, `serverresources.dll` | the texts, infocards, menus and dialogs of the original game; DLLs without code | the game installation's `EXE` folder; the setup copies them into `bin\` | original file, used as shipped |
| `DecompResources.dll` | the texts of the decomp's own features; without it the programs show the built-in English texts | `src/Game/Resources/DecompResources` | new DLL, built from source into `bin\` |

More in [resources.md](re/resources.md).

## Not rebuilt by the decomp

| DLL | Role | Comment |
|-----|------|-------------|
| `jflp.dll`, `HudShift.dll` | mods: patch code at fixed addresses | adding them to `bin/DACOM.INI` crashes the game. See [Plugins and mods built for the original](#plugins-and-mods-built-for-the-original) |
| `ebueula.dll` | EULA dialog | a third-party binary of the original, called from `freelancer.exe` as is |
| `unicows.dll` | Layer for Unicode (Win9x) | not needed on Windows 10 and later |
| `debuglib.dll` | developer library: a TCP channel for debug messages (`DebugServer`, `DebugClient`) and a small HTTP server (`HTTPServer`); named in the original's `dacomsrv.ini`, its components are created by no module of the original | left out, see [deviations.md](deviations.md) |

## Plugins and mods built for the original

Data mods (INI files, models, textures and sounds) work with the decomp. A binary plugin built
for Freelancer 1.1, such as a server plugin, a hook library or a client mod like `jflp.dll` or
`HudShift.dll`, can crash the game:

- **Code addresses.** A patch written for a fixed address in Freelancer 1.1 can overwrite
  unrelated instructions in the rebuilt module.
- **Export names and ordinals.** New names such as `PlayerDB::Logout` (originally
  `PlayerDB::logout`) and changes to parameter types alter exported symbols. The rebuilt
  `Common.dll` retains 1,155 of 3,859 original export names. `Server.dll` retains 377 of 524.
  A missing name prevents loading. An import by ordinal can call the wrong function because
  the ordinal depends on the alphabetical order of the exports.
- **Standard library objects.** A string occupies 16 bytes in the original standard library and
  28 bytes in the decomp's build. A list iterator occupies 4 and 12 bytes respectively. A function that
  exchanges strings, lists, vectors or maps across DLLs requires matching layouts even
  when its exported name is unchanged.

Use one build for all game modules.

## Client startup order

1. `freelancer.exe` `WinMain` calls `DALib::Startup`, which reads `DACOM.INI` and loads `[Libraries]`.
2. It opens the `FileSystem` and checks that the components are present (`IHardpoint`, `IRenderer`, `ITextureLibrary`, `IMaterialLibrary`, `IAlchemy`, `IMaterialBatcher`).
3. The render pipeline (RP9) is initialised.
4. The resource DLLs named in `freelancer.ini` are loaded.

The client loads server and content modules when starting a session (new game, saved game
or multiplayer connection). This happens during startup only if `[Login]` in
`freelancer.ini` specifies both a login and a character.

1. `StartServer` loads the server module: in single player the module named by `local_server` in `[Freelancer]` (`rpclocal.dll`, which loads `Server.dll`), in multiplayer `remoteserver.dll`.
2. In single player, the `Startup` of `Server.dll` reads the game data through `DataConfig` and loads the Content modules listed in `[Initial SP DLLs]`.
3. The client connects to the server and logs in.

## Address ranges of the original modules

Source comments use the preferred image base from each original PE header. Find the range
containing the address and check the module name. Some ranges overlap because multiple
modules request the same image base. Windows may relocate a DLL at runtime.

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
