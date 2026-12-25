# Freelancer DLL inventory

This page lists the modules of the client and the server with the source folder of each, the original
files that the game needs, and the address ranges of the original modules. It is for contributors who
look for a module or an address. The [startup guide](architecture/startup-and-module-wiring.md) describes
which program loads which module and in what order, and the [module notes](re/) describe single modules.

The solution builds every module with a source folder into `bin\`. The programs also need the original
[resource DLLs](#resource-dlls) and the licence dialog. The interfaces shared between modules are in
`src/include/`.

## Engine

`ReadFile.dll` to `flmaterials.dll` are the `[Libraries]` of `bin/DACOM.INI`.

| DLL | Purpose | Sources |
|-----|------|-----------|
| `dacom.dll` | component manager, INI parser (`IProfileParser`), log output (`FDUMP`) | `src/Engine/DACOM` |
| `DALib.dll` | starts the engine; DirectPlay client and server | `src/Engine/DALib` |
| `ReadFile.dll` | file access (folders, UTF files, memory) and `SearchPath` | `src/Engine/ReadFile` |
| `x86math.dll` | vectors, matrices and quaternions | `src/Engine/X86Math` |
| `EngBase.dll` | `Animation`, `Hardpoint`, `Engine`, `ChannelArchetype` | `src/Engine/EngBase` |
| `system.dll` | `SystemContainer`, which loads the `[System]` components | `src/Engine/System` |
| `RP9.dll` | render pipeline on Direct3D 9 ([guide](architecture/d3d8-to-d3d9-pipeline-rp9.md)); in the original `rp8.dll` on Direct3D 8 | `src/Engine/RP9` |
| `SoundManager.dll`, `SoundStreamer.dll` | sound effects (DirectSound) and streamed audio | `src/Engine/SoundManager`, `src/Engine/SoundStreamer` |
| `Deformable2.dll` | character meshes, skinning, inverse kinematics | `src/Engine/Deformable2` |
| `Thorn.dll` | `.thn` scene scripts with Lua, curves | `src/Engine/Thorn` |
| `Shading.dll` | textures, materials, batching | `src/Engine/Shading` |
| `RendComp.dll` | `VMesh`, `TriMesh`, `SphereMesh`, `RenderManager` | `src/Engine/RendComp` |
| `alchemy.dll` | particle effects | `src/Engine/Alchemy` |
| `ximage.dll` | large images | `src/Engine/XImage` |
| `flmaterials.dll` | materials of the game | `src/Engine/FLMaterials` |
| `zlib.dll` | compression of network packets | `src/ThirdParty/zlib` |
| `Common.dll` | code shared by client and server: objects, archetypes, AI behaviours, physics, INI reader | `src/Game/Common`, `src/ThirdParty/IVP`, `src/ThirdParty/qhull` |
| `movie.dll` | intro videos | `src/Engine/Movie` |
| `imeui.dll` | Chinese, Japanese and Korean text input | `src/Engine/IMEUI` |
| `luaprofile.dll` | Lua component `"ILua"`; the game does not load it | `src/Engine/LuaProfile` |

`zlib`, `IVP`, `qhull` and Lua are [third-party libraries](third_party.md).

## Client, game world, server

| DLL | Purpose | Sources |
|-----|------|-----------|
| `freelancer.exe` | game client: menu, space, bases, interface | `src/Freelancer` |
| `Content.dll` | missions, NPC population, base characters. The original file is in `DLLS\BIN`; the decomp's `freelancer.ini` (`path = .`) loads the file beside the program instead | `src/Game/Content` |
| `Server.dll` | server side of the world, also in single player | `src/Game/Server` |
| `rpclocal.dll` | connection between client and `Server.dll` in single player | `src/Network/RPCLocal` |
| `remoteserver.dll`, `RemoteClient.dll` | multiplayer connection: the first in the client, the second in the server | `src/Network/RemoteServer`, `src/Network/RemoteClient`, `src/Network/RemoteCommon` |
| `FLServer.exe` | dedicated server | `src/FLServer` |
| `gundll.dll` | registration with a list server and the server list of the client ([protocol](re/list_server_protocol.md)) | `src/Network/GunDll` |
| `listserver.exe` | [list server](listserver.md), not part of the original | `src/ListServer` |
| `console_client.dll`, `console_server.dll` | single player console, a [plugin](plugins.md), not part of the original | `plugins/console` |
| `flhook_server.dll` | [FLHook](../plugins/flhook/README.md), a plugin of the dedicated server, not part of the original. It has its own solution. | `plugins/flhook` |

## Resource DLLs

| DLL | Purpose | Source |
|-----|------|-----------|
| `resources.dll`, `infocards.dll`, `misctext.dll`, `nameresources.dll`, `equipresources.dll`, `offerbriberesources.dll`, `misctextinfo2.dll`, `serverresources.dll` | texts, infocards, menus and dialogs of the original, without code | original files, from the `EXE` folder of the game installation |
| `DecompResources.dll` | texts of the decomp's own features; without it the programs show the built-in English texts | `src/Game/Resources/DecompResources` |

The page on [resource DLLs](re/resources.md) describes these files and how to add a text or a translation.

## Not rebuilt by the decomp

| DLL | Purpose | In the decomp |
|-----|------|-------------|
| `EBUEula.dll` | licence dialog | both programs call the original file |
| `dw15.exe` | Microsoft error reporting after a crash | both programs start the original file |
| `unicows.dll` | Unicode layer for Windows 9x | not needed |
| `debuglib.dll` | developer library: debug messages over TCP and a small HTTP server; the original names it in `dacomsrv.ini` but creates none of its components | left out |
| `jflp.dll`, `HudShift.dll` | mods that patch code at fixed addresses | crash the game when added to `bin/DACOM.INI`, see [below](#plugins-and-mods-built-for-the-original) |

## Plugins and mods built for the original

Data mods (INI files, models, textures and sounds) work with the decomp. A binary plugin built
for Freelancer 1.1, such as a server plugin, a hook library or a client mod like `jflp.dll` or
`HudShift.dll`, can crash the game:

- **Code addresses.** A patch written for a fixed address in Freelancer 1.1 can overwrite
  unrelated instructions in the rebuilt module.
- **Export names and ordinals.** Renamed functions such as `PlayerDB::Logout` (originally
  `PlayerDB::logout`) and changed parameter types give other exported names, so `Common.dll` and
  `Server.dll` have only some of the original names. A plugin with a missing name does not load. An
  import by ordinal can call the wrong function, because the ordinals follow the alphabetical order
  of the exports.
- **Standard library objects.** Strings, lists, vectors and maps have another layout than in the
  original, for example 28 bytes instead of 16 for a string. A function that exchanges them
  between DLLs fails even when its name is unchanged.

Use one build for all game modules.

## Address ranges of the original modules

An address in a source comment is that of the original module at its preferred image base. Some
ranges overlap, so check the module name as well. Windows can load a DLL at another address.

| Module | Start | End |
|--------|-----------|-----|
| `FLServer.exe` | `0x00400000` | `0x00432000` |
| `freelancer.exe` | `0x00400000` | `0x00686000` |
| `alchemy.dll` | `0x06200000` | `0x06260000` |
| `Common.dll` | `0x06260000` | `0x065a4000` |
| `dacom.dll` | `0x065b0000` | `0x065bb000` |
| `DALib.dll` | `0x065c0000` | `0x065cd000` |
| `debuglib.dll` | `0x065d0000` | `0x065eb000` |
| `deformable2.dll` | `0x065f0000` | `0x06606000` |
| `engbase.dll` | `0x06610000` | `0x0662e000` |
| `equipresources.dll` | `0x06630000` | `0x066f0000` |
| `flmaterials.dll` | `0x066f0000` | `0x0670a000` |
| `imeui.dll` | `0x06710000` | `0x06720000` |
| `infocards.dll` | `0x06720000` | `0x067ff000` |
| `luaprofile.dll` | `0x06800000` | `0x06811000` |
| `misctext.dll` | `0x06820000` | `0x06a57000` |
| `misctextinfo2.dll` | `0x06a60000` | `0x06ab7000` |
| `movie.dll` | `0x06ac0000` | `0x06ae7000` |
| `nameresources.dll` | `0x06af0000` | `0x06b3b000` |
| `RemoteClient.dll` | `0x06b30000` | `0x06b79000` |
| `offerbriberesources.dll` | `0x06b40000` | `0x06b62000` |
| `readfile.dll` | `0x06b70000` | `0x06b7d000` |
| `remoteserver.dll` | `0x06bd0000` | `0x06c19000` |
| `rendcomp.dll` | `0x06c20000` | `0x06c3b000` |
| `resources.dll` | `0x06c40000` | `0x06cf7000` |
| `Server.dll` | `0x06ce0000` | `0x06da0000` |
| `rp8.dll` | `0x06d00000` | `0x06d7b000` |
| `rpclocal.dll` | `0x06d80000` | `0x06dc1000` |
| `serverresources.dll` | `0x06e90000` | `0x06eaa000` |
| `content.dll` | `0x06ea0000` | `0x06fe5000` |
| `shading.dll` | `0x06eb0000` | `0x06edb000` |
| `soundmanager.dll` | `0x06ee0000` | `0x06eef000` |
| `soundstreamer.dll` | `0x06ef0000` | `0x06f05000` |
| `system.dll` | `0x06f10000` | `0x06f16000` |
| `thorn.dll` | `0x06f20000` | `0x06f66000` |
| `x86math.dll` | `0x06f70000` | `0x06f77000` |
| `ximage.dll` | `0x06f80000` | `0x06f87000` |
| `ebueula.dll` | `0x10000000` | `0x10013000` |
| `gundll.dll` | `0x10000000` | `0x1007e000` |
| `zlib.dll` | `0x10000000` | `0x10011000` |
| `dw15.exe` | `0x30000000` | `0x3002d000` |
| `unicows.dll` | `0x7f2d0000` | `0x7f30c000` |
