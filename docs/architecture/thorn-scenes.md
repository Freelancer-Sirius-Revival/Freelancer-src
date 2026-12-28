---
title: Thorn cutscenes in space, Act_CallThorn and script camera events
summary: How Act_CallThorn starts a Thorn script on the client, how CScriptCamera places and plays it, how the path, look-at and marker events of m01a_fp7_01.thn move and aim the Freeport 7 camera, how a scene ends, and the inner cone that the client sets for spotlights with equal cone angles.
cover: media/thorn-scenes/cover.svg
schematic: media/thorn-scenes/schematic.svg
tags: [Scripting, Cameras, Missions]
audience:
  - modders
  - contributors
symbols:
  - CActCallThorn::Execute
  - CScriptCamera::Activate
  - CThornPathEvent::Update
  - CThornAttachEvent::Update
  - CThornSpatialPropEvent::Update
  - CScriptCamera::Update
  - IClientImpl::SendServerRequestSpaceScript
  - CActRevertCam::Execute
  - CMissionScript::RevertStaticCam
---

## Scope

This guide documents how a mission script starts a Thorn cutscene in space and how the events of a Thorn script move and aim the camera. The example is `m01a_fp7_01.thn`, the first camera shot at Freeport 7 in mission 1.

| Part | Code and data |
|---|---|
| Start request on the server | `Act_CallThorn`, [[CActCallThorn::Execute]], [[pub::SpaceObj::RequestSpaceScript]] |
| Placement and playback on the client | [[IClientImpl::SendServerRequestSpaceScript]], [[CScriptCamera::Activate]], [[CScriptCamera::Update]] |
| Script file | `.thn` (Lua 3.2), [[src/Engine/Thorn/ThornLuaLoadParser.cpp]]; spotlight cones of `LIGHT` entities in [[CEngineLight::SetLight]] |
| Camera path and aim | `START_PATH_ANIMATION`, `ATTACH_ENTITY`, `START_SPATIAL_PROP_ANIM`; [[CThornPathEvent::Update]], [[CThornAttachEvent::Update]], [[CThornSpatialPropEvent::Update]] |
| End of a scene | [[CSpaceApp::HandleFinishedCamera]], `Act_RevertCam`, [[CMissionScript::RevertStaticCam]] |

The triggers in `m01a.ini` set when a shot starts and when the next `Act_CallThorn` replaces it. The `.thn` file sets where the camera travels and where it looks.

Scenes in the rooms of a base run through other classes. [[CGFScriptManager]] holds all running sequences. A [[GFScriptSequence]] plays its scripts one after another and shows the offer dialogs and the black bars. Each script is a [[GFScript]], and [[GFScript::Spawn]] creates one `CThorn...` object of `Client/GameFlow/Thorn` for each entity of the file, for example [[CThornCamera]] or [[CThornDeformable]]. [Base interiors](#/guide/base-interiors-and-characters) documents which scripts a room plays.

Decomp differences:

- `[Missions] play_space_scripts` in [`decomp_extended.ini`](../ini/decomp_extended.md#missions) (default `true`) turns the script request to the client off.
- Space script requests work in multiplayer ([GA-072](../retail_bugs_fixed.md#ga-072), [GA-200](../retail_bugs_fixed.md#ga-200)).
- A spotlight with equal inner and outer angles gets a smaller inner angle, so its light has a falloff zone ([spotlight cones](#/guide/thorn-scenes?section=spotlight-cones-of-light-entities)). Always active, client-side.

## Act_CallThorn and the space script request

These lines from `DATA/MISSIONS/M01A/m01a.ini` show the order of the camera-related actions. The full trigger also spawns the domes, the transport and the [three escorts](#/guide/npc-ai) and moves the player.

```ini
[Trigger]
nickname = tr_fp7_cam
system = FP7_system
Cnd_SpaceEnter = no_params
Act_SpawnSolar = fp7base
Act_CallThorn = missions\m01a\m01a_fp7_01.thn, fp7base
Act_ActTrig = tr_fp7_cam_end
```

The script path is relative to `DATA`. `fp7base` is the nickname of a mission `[MsnSolar]`, so `Act_SpawnSolar` must precede the call. When [[CActCallThorn::Execute]] cannot resolve the object, it returns without a request and changes no state. The client also ignores a request for an object that it does not have.

> **Original bugs, fixed in the decomp:** [GA-072](../retail_bugs_fixed.md#ga-072), [GA-200](../retail_bugs_fixed.md#ga-200)
>
> Space script requests fail in multiplayer. Stock multiplayer content has no `Act_CallThorn`.
>
> - **GA-072.** The client crashes on a request with a name.
> - **GA-200.** The packet code sends a request with an empty name with an uninitialised name size, so the server crashes or the request is lost.

`Act_CallThorn` has three argument forms. The script camera stores a **starting transform**: identity at program start, replaced only by a call with coordinates.

| Arguments after the script path | Object | Starting transform |
|---|---|---|
| `, fp7base` | The named object | Kept |
| None | `Player` | Kept |
| `, 3600, 1000, -21000` | `Player` | Identity rotation at these integer coordinates |

[[CScriptCamera::Update]] multiplies each camera pose of the script by the starting transform. The positions in `m01a_fp7_01.thn` are system coordinates and M01A passes no coordinates, so the starting transform stays identity. Passing the station coordinates would add them a second time and move the whole shot.

When the mission has a player, `Execute` also sets the mission's cutscene state: the player ship becomes invulnerable, the comms of the mission NPCs are muted, and the nag clamp and the population's GCS clamp are on. `Act_RevertCam` clears the whole state; `Act_Invulnerable`, `Act_NagClamp` and `Act_GCSClamp` change single parts of it.

:::excerpt CActCallThorn::Execute
from: pub::SpaceObj::RequestSpaceScript\(targetID
to: SpacePopSetGcsClampEnabled\(true\);
caption: Execute sends the request, then sets the cutscene state when the mission has a player.
:::

With `[Missions] play_space_scripts = false`, [[pub::SpaceObj::RequestSpaceScript]] returns without sending the request. `Execute` ignores the result, so the cutscene state is set without a scene.

```mermaid
flowchart TB
  Act["Act_CallThorn<br/>Resolve object, set cutscene state"] --> Pub["Send REQUEST_SPACE_SCRIPT<br/>to the mission player"]
  Pub --> Client["Client: find object<br/>select starting transform"]
  Client --> Setup["Store script, object and transform<br/>switch to the script camera"]
  Setup --> Activate["Load the .thn, bind MONITOR entity<br/>start playback at 0 s"]
  Activate --> Update["Each frame: tick events<br/>starting transform x camera pose"]
  Update -->|Scene time past duration| Player["Player camera"]
  %% anchor Act -> CActCallThorn::Execute
  %% anchor Pub -> pub::SpaceObj::RequestSpaceScript
  %% anchor Client -> IClientImpl::SendServerRequestSpaceScript
  %% anchor Setup -> CSpaceApp::SetupScriptCamera
  %% anchor Activate -> CScriptCamera::Activate
  %% anchor Update -> CScriptCamera::Update
  %% anchor Player -> CSpaceApp::HandleFinishedCamera
```

## Script camera playback on the client

[[CSpaceApp::SetupScriptCamera]] calls [[CScriptCamera::Setup]], which tears down a running script and stores the script name, the object and, for a call with coordinates, the starting transform. It then switches to the script camera, and [[CScriptCamera::Activate]]:

1. loads the `.thn` file through the script engine,
2. attaches the camera sink to the `MONITOR` entity of the script, so the game view shows the camera that the monitor selects,
3. attaches the object sink to an entity whose `userprops` contain `main_object`; that entity takes the position and orientation of the named object (`m01a_fp7_01.thn` has no such entity),
4. starts playback at 0 s.

Each frame, [[CScriptCamera::Update]] advances the scene by the frame time truncated to whole milliseconds, reads the camera pose from the camera sink and multiplies it by the starting transform. When frame times have a fractional millisecond part, the truncation makes the scene clock fall behind real time.

:::excerpt CScriptCamera::Update
from: const int deltaMs
to: SetView\(
caption: Update ticks the scene in whole milliseconds and transforms the camera pose by the starting transform.
:::

## Script file format

The shipped `.thn` files are compiled Lua 3.2. [[src/Engine/Thorn/ThornLuaLoadParser.cpp]] runs the file with `lua_dobuffer`, which also accepts Lua 3.2 source. A decompiled copy saved as `missions\m01a\my_fp7.thn` under `DATA` can be tested by changing only the path in `Act_CallThorn`.

The script defines three globals:

| Global | Content |
|---|---|
| `duration` | Scene length in seconds. `m01a_fp7_01.thn` has `74.527`. |
| `entities` | Named entities with `type`, `spatialprops` and type-specific properties, such as `pathprops` of a `MOTION_PATH`. |
| `events` | One row per event: start time in seconds from the start of playback, event type, entity names, properties. |

Two rows from `events`:

```lua
{ 0, START_PATH_ANIMATION, {"Camera_shot1", "Path_shot1"},
  { duration = 35, start_percent = 0, stop_percent = 1,
    flags = POSITION + ORIENTATION, offset = {0, 0, 0},
    front = NEG_Z_AXIS, up = Y_AXIS } },
{ 0, SET_CAMERA, {"Monitor_1", "Camera_shot1"} }
```

### Spotlight cones of LIGHT entities

The `lightprops` of a `LIGHT` entity give the outer cone angle of a spotlight as `cutoff` and the fully lit inner cone as `theta`, in degrees. Some stock spotlights have equal angles, so the light has no falloff zone and leaves sharp bands on faces. An example is `ambi_LtG00_eDoor_Blu_Spt_Orlln` (`cutoff` and `theta` 60) in `scripts\story\s064x_nrml_orillion_li_05_deck_01.thn`, the scene in which Trent meets Orillion on the Battleship Osiris in mission 10.

[[CEngineLight::SetLight]] sets the inner angle to the outer angle / 1.75 for a spotlight whose two angles are equal and greater than 0. The outer angle keeps the value of the script. The ratio is that of [BC46's lighting fix](../deviations.md#spotlight-falloff-in-base-interiors).

## Camera events of m01a_fp7_01.thn

Four of the eight events of `m01a_fp7_01.thn` act on the camera, all starting at 0 s:

| Event | Entities | `duration` | Effect |
|---|---|---|---|
| `SET_CAMERA` | `Monitor_1`, `Camera_shot1` | - | `Monitor_1` selects `Camera_shot1`. |
| `START_PATH_ANIMATION` | `Camera_shot1`, `Path_shot1` | 35 s | Moves the camera along `Path_shot1`. |
| `ATTACH_ENTITY`, `flags = LOOK_AT` | `Camera_shot1`, `Lookat_FP7` | 47.967 s | Turns the camera towards `Lookat_FP7`. |
| `START_SPATIAL_PROP_ANIM` | `Lookat_FP7`, `Lookat_FP7_b` | 20 s | Moves `Lookat_FP7` up to the height of `Lookat_FP7_b`. |

The other events move the transport and escort entities of the script: a 74 s path animation at 0 s and three `START_SPATIAL_PROP_ANIM` events at 30 s. The look-at attachment runs 12.967 s longer than the path animation, so the camera keeps tracking the marker after it stops at the end of the path.

:::media media/thorn-scenes/timeline.svg
caption: Camera events of m01a_fp7_01.thn: SET_CAMERA at 0 s, path animation from 0 to 35 s, marker animation from 0 to 20 s, LOOK_AT attachment from 0 to 47.967 s.
alt: Horizontal timeline chart showing SET_CAMERA at 0 s, START_PATH_ANIMATION from 0 to 35 s, START_SPATIAL_PROP_ANIM from 0 to 20 s, and ATTACH_ENTITY LOOK_AT from 0 to 47.967 s.
symbols: [CThornPathEvent::Update, CThornAttachEvent::Update, CThornSpatialPropEvent::Update]
:::

## Camera path: START_PATH_ANIMATION and Path_shot1

In `START_PATH_ANIMATION`, the first entity is the one that moves and the second is the path. When the second entity has a type from `COMPOUND` to `HARDPOINT`, which includes `CAMERA` and `MARKER`, the loader turns the event into `ATTACH_ENTITY`. Swapped entities therefore attach `Path_shot1` to the camera instead of moving the camera.

The event has no `param_curve`, so the path parameter rises linearly from `start_percent` to `stop_percent` over `duration`. `stop_percent = 0.5` stops the camera at the middle of the parameter range after 35 s at half the rate; with `duration = 17.5` as well, it stops there at the original rate.

The `MOTION_PATH` entity `Path_shot1` has `path_type = "CV_CROrientationSplinePath"`. Its `pathprops.path_data` string starts with `OPEN` and alternates four positions with four orientation quaternions. The positions are in the coordinates of the path entity. [[CThornPathEvent::Update]] rotates a path point by `spatialprops.orient` of `Path_shot1` and adds its `pos`, so the first point `{-236.642, -60.018, 365.302}` (rounded to three decimals) becomes `{2721.359, 1357.490, -21798.830}` in system coordinates. Changing `spatialprops` of the path entity moves all four points together; changing a triple in `path_data` moves one point.

:::excerpt CThornPathEvent::Update
from: const float percent = EvaluateControlBackedCurve
to: position = TransformPoint
caption: Update converts a point on Path_shot1 from path coordinates to system coordinates.
:::

:::media media/thorn-scenes/path.png
caption: The path of Camera_shot1 seen from above. Yellow: the four Path_shot1 positions in system coordinates. Cyan: the recorded camera position every 5 s; the camera passes the second position at 15 s and the last at 35 s. Green: Lookat_FP7 rising over 20 s.
alt: Freeport 7 and the curved camera approach, with timestamps from 0 to 35 seconds.
symbols: [CThornPathEvent::Update]
recipe: tools/harnesses/fl_probe/scenarios/scene_thorn_camera.ini
:::

## Camera aim: ATTACH_ENTITY with LOOK_AT and the rising marker

```lua
{ 0, ATTACH_ENTITY, {"Camera_shot1", "Lookat_FP7"},
  { duration = 47.967, flags = LOOK_AT, target_type = ROOT,
    target_part = "hpfx10", offset = {0, -28, 0},
    front = NEG_Z_AXIS, up = Y_AXIS } }
```

With `flags = LOOK_AT`, [[CThornAttachEvent::Update]] turns the camera towards the position of `Lookat_FP7` plus `offset`. The event has no `ENTITY_RELATIVE` flag, so the offset is in system axes and the aim point is 28 m below the marker. `offset = {0, 0, 0}` aims higher without moving the camera. `target_type = ROOT` selects the entity itself, so `target_part = "hpfx10"` has no effect.

`START_SPATIAL_PROP_ANIM` with `Lookat_FP7` and `Lookat_FP7_b` also moves the marker: `Lookat_FP7` rises from Y = 1025 to Y = 1114.433, the height of `Lookat_FP7_b`, over 20 s ([[CThornSpatialPropEvent::Update]]). A shorter `duration` on this event finishes the upward tilt sooner; a shorter `duration` on the attachment ends the tracking sooner.

:::media media/thorn-scenes/shot1.mp4
caption: Camera_shot1 without the transport and the escorts. The camera approaches the station and tilts up towards the tower while Lookat_FP7 rises.
alt: Video of Camera_shot1 sweeping around Freeport 7 and tilting up towards the central tower.
symbols: [CScriptCamera::Update, CThornPathEvent::Update, CThornAttachEvent::Update]
recipe: tools/harnesses/fl_probe/scenarios/scene_thorn_camera.ini
:::

## Scene end, script replacement and Act_RevertCam

When the scene time passes `duration` and the scene does not loop, playback stops, [[CScriptCamera::IsFinished]] returns true and [[CSpaceApp::HandleFinishedCamera]] switches the client to the player camera. The cutscene state on the server stays set.

A later `Act_CallThorn` replaces the running script: [[CScriptCamera::Setup]] tears it down, and the switch to the script camera activates it again with the new script at 0 s. M01A starts three more scripts at Freeport 7:

| Trigger | Script | Object |
|---|---|---|
| `cam_nomad_intro` | `m01a_fp7_02.thn` | `fp7base` |
| `fp7_attacker_vibes` | `m01a_fp7_02b.thn` | `fp7base` |
| `FP7_last_words` | `m01a_fp7_03.thn` | `Player` (no argument) |

`tr_fp7_cam_end`, activated by `tr_fp7_cam`, runs `Act_ForceLand = Li01_01_Base` after 68.5 s, so `m01a_fp7_01.thn` never reaches its `duration` of 74.527 s. To find why a longer camera move is cut short, check the next `Act_CallThorn` and the trigger that activates it.

A scene that returns to flight needs `Act_RevertCam = no_params` in the trigger that ends it. [[CActRevertCam::Execute]] sends `REVERT_CAMERA`, and [[IClientImpl::SendServerRevertCamera]] switches the client to the player camera. When the player is valid, [[CMissionScript::RevertStaticCam]] clears the cutscene state: it removes the invulnerability, clears the nag clamp, unmutes the NPC comms, gives the player ship an avoidance directive and turns the GCS clamp off.
