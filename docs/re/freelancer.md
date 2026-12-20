# Client states, interface and space rendering

`freelancer.exe` owns the window, input loop and active game state. Each state controls its own interface and rendering. Menus and base rooms play Thorn scenes, while the space state updates ships, cameras, effects and the HUD. This page documents the client states, the interface layer, the HUD and space rendering.

Function comments in `src/Freelancer/Client/` include original addresses (image base `0x00400000`). See [fixed bugs](../retail_bugs_fixed.md) and [kept bugs](../retail_bugs_kept.md).

File names below are given without their directory. The sources are in these subdirectories of `src/Freelancer/Client/`: `Common` (`Audio`, `Fonts`, `Graphics`), `Core`, `GameFlow` (`Thorn`), `Interface` (`Controls`, `Pages`, `UIPage`), `Network`, `NeuroNet` (`Chat`, `Dialogs`, `Economy`, `Missions`, `NavMap`) and `Space` (`Cameras`, `Effects`, `Environment`, `HUD`, `Objects`).

Related pages: [freelancer_cliobj.md](freelancer_cliobj.md) (client companions of archetypes), [equip_fx_factory.md](equip_fx_factory.md) (equipment FX), [options_screen.md](options_screen.md), [dealer_equip_stats.md](dealer_equip_stats.md), [winmain.md](winmain.md), [deviations.md](../deviations.md).

## Startup and the main loop

- [WinMain](winmain.md) checks the installation, loads settings, opens the window and starts the engine before entering the frame loop.
- `InitializeEngine` brings up `DALib`, the render pipeline and the buffers. It calls `DataConfig::Startup` with an `ICliObjFactory` and a `CProgressCB` (`DataConfigProgress.cpp`). The callback handles client-specific `[Data]` keys for fonts, sounds, voices, effects, the HUD and `intro`. The client then displays the splash screen. If intro movies are enabled, it plays the `[Startup]` movies through the statically imported `movie.dll` (`MediaPlayer::*`).
- **Client states.** Four classes implement `IEnvironment : IInputEvent` (15 slots, `IEnvironment.h`). `CGF` runs base rooms, `CSpaceApp` handles flight, `CIntroFocus` runs menus and `CMissionBriefing` displays briefings.
- `EnterClientState(id, prev)` (`ClientState.cpp`) handles exit (1), space (2), base (3), menu (6), game load (7) and mission briefing (8). IDs 4 and 5 invoke empty callbacks on `CGF` and `CSpaceApp`. Other IDs keep the previous state.
- **Frame order.** `TickClientFrame` (`FrameTick.cpp`) updates the Win3D windows, runs `TickLocalServer` and calls the active state's `Update`. A queued load in `g_PendingClientStateID` overrides the transition returned by `Update`.
- **Order of static initializers.** KeyMap event handlers of one id are called in reverse order of registration. The first one that returns `true` consumes the event. Some handlers are registered by static initializers, so the order of the `_initterm` table sets which handler receives a mouse event first. In the original, the NeuroNet window takes a click before the room hotspot does. In the decomp the linker sets the order of the `.CRT$XCU` segment, so `GF.cpp` is pinned with `#pragma init_seg(lib)`. A new static handler that shares an id with an existing one must be checked against the table `0x0060f000..0x006101bc`.

## Menu and base game flow

- Base scenes are Thorn scripts (`.thn`) run by `Thorn.dll`. For their entities the client creates `CThornComponent` objects (`Thorn_Component` in the original, created by `GFScript`; `Script*.cpp`, `Thorn*.cpp`). The types are 1 to 9 and 13: compound, deformable, camera, light, scene, psys, marker, sound, hardpoint wrapper.
- `RoomControl` (`RoomControl*.cpp`) draws the room: layers, object traversal, the Alchemy pass (`DAT_00679a10` is the `FRoomObject` registry), room cameras (`RoomCamera.cpp`, `find_camera` after `RoomData::Load`) and hotspots.
- Thorn and EngBase set the camera (`SetView`, `GeoSetPos/Orient`). If the frame is empty after slot 22 `SET_CAMERA`, check these modules first.
- The location and state of the base are in `LocationController.cpp` (`LocationController`: entry and exit, room music and ambience from `RoomData`).
- The character, server and account selection screens are `Page*.cpp`. The connection is in `Connect*.cpp`, `ServerConnect.cpp`, `LoginMgr.cpp` and `IntroConnect.cpp`.

## Interface layer

- **Win3D / WinControl.** `Win3D*.cpp` is the viewport host (perspective, matrices). `WinControl` and `WinControlChildren` are the base of GUI trees (child list, create/render/destroy cascade). The original has 93 classes derived from `Win3D` with their own function table, 69 of them from `WinControl`; the decomp has the same 93 classes.
- **NeuroNet (`NN_*`).** The window factories are `NN_MainButton`, `NN_Inventory`, `NN_Dealer`, `NN_Trade`, `NN_Repair`, `NN_NavMap`, `NN_Pause`, `NN_LoadSave`, `NN_Preferences`, `NN_Scanner`, `NN_News`, `NN_Exit`, `NN_Help` and others (`NN*.cpp`). The controls are `NNTextControl`, `NNStaticControl`, `NNButtonControl` and `NNGroupControl`. Button captions are drawn by `FontAtlas` and `FontImp`. `CFontStringChild::Rasterize` uses `ETO_OPAQUE`. Without it the letters of previous buttons stay in the shared bitmap.
- **Nav map zone outlines.** `CNNNavMap::DrawZoneOutlines` (`NeuroNetNavMap` in the original, `FUN_0049aa30`, `NNNavMapZones.cpp`) draws every zone of the current system as a closed loop of thin red bands on the system view:
  - A sphere or ellipsoid is drawn as 16-point rings, a box as its four top corners, a cylinder as the rectangle of its side. Rings and meshes get no outline.
  - It runs only while `m_DrawZoneOutlines` (`+0x898`) is set. In the original, the constructor (`0048e337`) sets this byte to zero and nothing changes it, so zone outlines never appear. The decomp's constructor stores the `freelancer.ini` key `[Developer] nav_map_zone_outlines` there (see [developer_switches.md](../developer_switches.md)).
  - A second flag (`+0xb48`), which only the constructor writes (zero), limits the outlines to object and nebula zones (property mask `0xffc0`). The decomp does not have it.
- **KeyMap.** The files are `interface/KeyMap.ini` and the user's `UserKeyMap.ini` (`KeyMap.cpp`). The controls settings page is part of `NN_Preferences` (`NNPreferences.*`, see [options_screen.md](options_screen.md)). `PerfOptions.cpp` is the registry of the performance options (`PerfOptions.ini` in the user directory; sections `[PerfVersion]`, `[PerfCount]`, `[PerfOptions]`, `[Display]`).
- **Text.** `IDs*` and `InfocardMap` handle the IDS strings of the resource DLLs. `RichDisplay` and `UIRichTextWin` handle RDL text. `FontString` handles drawing: `FontString::Paint` takes the clip from the surface size and shifts the shadow by 1 or 2 pixels depending on the screen width. The `TextControl 0x23` property sets horizontal cropping (left and right, in pixels). The news ticker uses it.
- **Transition scene setting.** The PerfOptions registry and the `GFScriptSequence` player share one state, `skip_transition_scripts`. A value below 0.5 (or NaN) skips landing and take-off scenes, and a value of 0.5 or above shows them.
- **Sound.** `ClientSoundArch.cpp` is the client mixer: sources (`Sound::Source`, streaming, spatial), ducking and background music. `SoundConfig.cpp` reads `audio\SoundCFG.ini` (`[CFG]`) and holds the Gf fader. `Voice.cpp` is the voice registry (`[Data] voices=`, `[Voice]`, `[VoiceSound]`).

## HUD

`HUD=` in `[Data]` gives the path to `interface\hud.ini`. When the cockpit is initialised, `LoadHUDElementsFromINI` (`HUD.cpp`) reads it and creates elements from the section headers through a chain of factories. Active elements receive the Notify, Event, Render and Shutdown broadcasts. The frame is drawn by `HUDElementListRender`.

The sections and their classes:

- `[Steer]`: the mouse-flight arrow.
- `[Core]` and `[Status]`: ship gauges (`HUD_Core.cpp`, `HUD_Status.cpp`) and weapon groups (`WeaponGroups.cpp`).
- `[Target]`: `HUDTarget*.cpp`.
- `[Targetable_Objects]`: brackets (`HUDTargetableObjects.cpp`) and lead markers (`HUDTargetableObjectsAlerts.cpp`).
- `[DamageIndicator]`.
- `[Receiver]`: `HUD_Comm`, radio queue and portrait (`HUDComm.cpp`).
- `[ContactList]`, `[Maneuvers]`, `[Waypoint]`, `[CruiseProgress]`.

The `HUD=` path is stored separately from the registry load. In widescreen mode the corner HUD windows are moved apart towards the edges (`WidescreenHUDShiftScope.*`).

## Space

- **Entering a system.** `SpaceApp.cpp` first loads the jump-effect INI and star archetypes. `StarSys.cpp` then reads the system INI (`[Object]`, `[Archetype]`, `[Nebula]`, stars) and builds the static scene.
- In single player, Server's `CStarSystem::AddPlayer` sends `CREATESHIP` and `CREATELOOT` itself (`IClient` slots 47 and 48). `CREATESOLAR` is sent only in multiplayer.
- Only multiplayer uses `UPDATEOBJECT` packets to update the positions and orientations of remote objects. In single player `CObserver::SendObjectUpdate` returns at once, because the objects share a process with the server.
- Client game objects: `GameObj.h`, `GameObj.cpp` (`CClientGameobj`, 0xac bytes), `EquippedObj.cpp` (the equipped object), `ClientSolarGameobj.cpp` (the solar object derived from it, 0x208), `ClientShipGameobj.cpp` and `Munition.cpp` (projectiles, loot). The `IObjDB` registry is `ClientObjDB.cpp`. Player spawn is `PlayerSpawn.cpp`.
- **Cameras.** `GameCam.cpp` defines the base class. The subclasses in `*Camera.cpp` implement first-person, third-person, rear, turret, script, static, docking and death cameras. They read their parameters from `shiparch.ini` through the `CCliShipArchetype` companion (`camera_offset`, angles, `camera_turn_look_ahead_slerp_amount`). The cockpit ini loaders are in `CockpitLoad.cpp`.
- **Draw order.** In `SceneObjDraw.cpp`, `EnqueueObject` separates distant objects from nearby meshes. `DrainBucket2Special` draws distant objects with depth testing and writes disabled. `DrainMeshAndAsteroids` restores depth testing and chooses the draw order based on whether the camera is inside a nebula. The exterior path draws the fog shell and exterior effects before the nearby meshes and asteroid fields.
- **Bucket sorting.** `SortBucketNodes` orders each bucket by descending squared distance. It uses insertion sort below 17 elements. Larger buckets use median-of-three partitioning and a final insertion pass. The original MSVC6 sort is unstable, so changing algorithms can reorder equally distant objects. `CameraApplyPerspective` restores the camera projection before each bucket is drawn.
- **Nebulae** (`NebulaEffect.cpp`, `JumpEffect.cpp` in the original). The `[Nebula]` section of the system INI creates a 0x2d0 object. The object loads the nebula file (`vtable[0](file, zone)`) and holds two trees: `+0x04` with nodes of 0x5c bytes, and `+0x38` with nodes of 0x18 bytes that hold meshes. It also holds the zone shell (`Exclusion::NebulaExclusionZone`) and lightning (billboard segments). Jump gates are in `GateTunnel.cpp`. Planet rings (`TexturePanels.cpp`) and the star glow (`StarSphere.cpp`) are separate classes and not part of a nebula.
- **Lights and fog.** Equipment lights go through a shared batch queue of screen quads (vertices `XYZRHW | DIFFUSE | SPECULAR | TEX1`). The fog for additive effects is black. The choice between vertex fog and table fog (`FogApplyColorAndRange`) depends on `QueryDeviceAbility(13)` (the W-fog of the device), not on `GetPipelineState(13)`. With vertex fog the alpha is taken from `SPECULAR`, which the batch zeroes. With the wrong mode, glints are hidden even on nearby objects.
- **Effects.** `SpaceEffectsDrawFrame` visits `g_EffectTypeBuckets` at three points in the frame. A `CBeamEffect` (type `0x2c`) draws two perpendicular billboards with texture `code_beam`, FVF `0x142` and additive blending. The effects share CPU vertex and index buffers submitted with `DrawIndexedPrimitiveUP`. See the [equipment effects and firing sequence](equip_fx_factory.md).
- **Alchemy FX and particles** (`VisEffectArch.cpp`, `.ale` files).
  - `ALELibLoad` opens an `.ale` as a UTF `IFileSystem`. It holds two directory nodes, `ALEffectLib\ALEffectLib` and `AlchemyNodeLibrary\AlchemyNodeLibrary`. The data is read inside the directory (`OpenNode`, then `OpenByDesc` of the same name), and `..` is called only at the end.
  - `LoadNodeLibrary` and `LoadALE` merge new libraries into the accumulated ones. Duplicates are dropped, and loading an already cached path is skipped.
  - An effect is created by `CreateEffect(lib, FxNode, crc)`. `crc` is the INI value `effect_crc`: the hash of the effect name from the alchemy CRC table (case-sensitive; it is neither `DACOM_CRC::GetCRC32` nor IEEE). The `FxNode` attaches to the Alchemy root and stays there when stopped.
  - Every frame, ScriptPsys calls `Slot3` (Thorn transforms to nodes), `Slot7` and `Slot8` (`SubmitNode` for a flagged node). In the menu nothing calls `Slot5` (emission).

## Single player and the server

In single player, Server.dll shares the client process. [rpclocal.dll](rpclocal.md) dispatches queued messages to `IClient` (126 methods, `src/include/RPC/IClient.h`). The client handles object creation, position updates, docking, launch, system changes and reputation updates in `IClient*.cpp`.

The server answers `RequestCreateShip` by a direct call of `REQUESTCREATESHIPRESP` (slot 61), not by a controller message.

`ConnectFlow.cpp` builds the connection. `Player.cpp` builds the equipment from `Loadout` and `EquipDescList`. `PlayerSpawn.cpp` handles the player's initial entry into space.

## Widescreen mode

The cameras work as "Hor+". The stored half horizontal angle is the angle on a 4:3 surface of the same height. With a full-width viewport and a surface wider than 4:3, the frustum is widened by the factor `WidescreenHorPlusScale`. The vertical angle and the whole Win3D interface stay as on 4:3, and the extra width is added at the sides (`Widescreen.h`, `WidescreenHUDShiftScope.*`).

The differences from the original are in the WIDESCREEN entry of [deviations.md](../deviations.md).

## Original code ranges without a function entry

Source comments refer to several `.text` ranges that lack a separate function entry in the original address table.

| Address range | Contents |
|---|---|
| `0x00412e41..0x0041353f` | `FontString` vt+0x24 `Paint` (clip by surface size, 1–2 pixel shadow, left/right string cropping) |
| `0x00504e5e..0x00504faf` | head of the nebula load (`Nebula` vt[0] `Load`) up to the section loop |
| `0x00534e5c..0x00534f43` | `IObjAffect` slot 16: tractor onto a single target |
| `0x00573eae..0x00573f75` | the `IntroFocus` driver: state exit/enter loop and polling |
| `0x00574380..0x0057490c` | menu `EnterState`: prologue, case table, case 1 (TypeSelect column, entering SP) |
| `0x00574fbe..0x00575293` | case 18: `PageCharacterSelectSingle` |
| `0x005753ac..0x0057542f` | `TextMsgButton::SetFlagsE4E5`, `Init` |
| `0x0059a69e..0x0059a75f` | `UIListBox` debug frame of slot 13 (unchanging `.bss` byte in the original; wired to `g_UIPageLayoutFrames` / `[Developer] menu_layout_frames` in the decomp) |
| `0x005a1cb8..0x005a1d3f` | `TextWin::SetFont` |
| `0x005b089a..0x005b09af` | `g_FatalErrorFn` handler |
| `0x005b8220..0x005b82cf` | not code: 11 `DIOBJECTDATAFORMAT` records from `dinput8.lib` |

## Frame troubleshooting

| Rendering symptom | Module to check |
|---|---|
| No live `Csys` after slot 22 (`SET_CAMERA`, spatial) | Thorn.dll (IGeo 3/4) |
| Fix/Cons joints, star sphere not at the origin | EngBase (`IEngine::CreateJoint`, `IEngine::DestroyJoint`) |
| No PSYS flashes, `CreateEffect hr=-8` | alchemy / effect library |
| Black nebula, SphereMesh seam | Shading / RendComp |
| `front_button.cmp` VMesh handle=0 | ReadFile/RendComp (`OpenNode`) |
