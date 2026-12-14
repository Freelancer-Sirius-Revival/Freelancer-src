---
title: Thorn cutscenes and camera animation
summary: How Thorn (.thn) Lua scripts drive cutscenes—launching from missions, moving cameras along motion paths, tracking look-at targets and returning control to flight.
cover: media/thorn-scenes/cover.svg
audience:
  - modders
  - contributors
symbols:
  - CActCallThorn::Execute
  - CScriptCamera::Activate
  - CThornEvent::TickPathAnim
  - CThornEvent::TickAttachEntity
  - CThornEvent::TickSpatialPropAnim
---

In the opening shot of Freeport 7, the camera approaches the station and tilts up towards its tower. To change **when the shot starts or cuts away**, edit the [mission triggers](#/guide/mission-scripting) in `m01a.ini`. To change **where the camera travels or looks**, edit `m01a_fp7_01.thn`. The script moves the camera along a 35-second path while a separate animation raises its target for the first 20 seconds.

## Starting a scene from a mission

These lines from `DATA/MISSIONS/M01A/m01a.ini` show the order of the camera-related actions. The full trigger also spawns the domes, transport and [three escorts](#/guide/npc-ai).

```ini
[Trigger]
nickname = tr_fp7_cam
system = FP7_system
Cnd_SpaceEnter = no_params
Act_SpawnSolar = fp7base
Act_CallThorn = missions\m01a\m01a_fp7_01.thn, fp7base
Act_ActTrig = tr_fp7_cam_end
```

`fp7base` is the nickname of a mission `[MsnSolar]`. Spawn it before the call. If [[CActCallThorn::Execute]] cannot resolve the object, the client never receives the script request. The script path is relative to `DATA`.

| Arguments after the script path | How the client places the scene |
|---|---|
| `, fp7base` | Uses the named object and keeps the script camera's starting transform. |
| None | Uses `Player` and keeps the starting transform. |
| `, 3600, 1000, -21000` | Uses `Player` and sets the origin to those integer coordinates with identity rotation. |

The camera aims at a separate marker called `Lookat_FP7`. The script already places the shot in system coordinates. Supplying the station coordinates again would shift the whole shot. [[IClientImpl::SendServerRequestSpaceScript]] selects the starting transform and [[CScriptCamera::Update]] advances Thorn in whole milliseconds each frame, composing the script's local camera pose onto that origin:

:::excerpt CScriptCamera::Update
from: const int deltaMs
to: base->MarkViewDirty\(\);
caption: CScriptCamera ticks Thorn playback and transforms the animated camera into world space.
:::

## Parallel events and timeline

Thorn evaluates all active events in a script against one shared clock (`m_Script->TickPlayback`). In `m01a_fp7_01.thn`, the camera move, the rising target marker and the `LOOK_AT` attachment all start at `0 s` and overlap for different durations:

:::media media/thorn-scenes/timeline.svg
caption: Parallel tracks in m01a_fp7_01.thn: the camera travels along Path_shot1 for 35 s while Lookat_FP7 rises during the first 20 s and stays tracked for 47.967 s.
alt: Horizontal timeline chart showing SET_CAMERA at 0 s, START_PATH_ANIMATION from 0 to 35 s, START_SPATIAL_PROP_ANIM from 0 to 20 s, and ATTACH_ENTITY LOOK_AT from 0 to 47.967 s.
symbols: [CThornEvent::TickPathAnim, CThornEvent::TickAttachEntity, CThornEvent::TickSpatialPropAnim]
:::

## Camera path and control points

:::media media/thorn-scenes/path.png
caption: The probe runs the opening script without the later cuts. It records the moving camera, then switches to an overhead view. The camera reaches the second control point around 15 seconds and the last at 35.
alt: Freeport 7 and the curved camera approach, with timestamps from 0 to 35 seconds.
symbols: [CThornEvent::TickPathAnim]
recipe: tools/harnesses/fl_probe/scenarios/scene_thorn_camera.ini
:::

The shipped `.thn` is compiled Lua 3.2. The loader in [[src/Engine/Thorn/ThornLuaLoadParser.cpp]] also accepts Lua 3.2 source. You can save a decoded copy as `missions\m01a\my_fp7.thn` under `DATA` and change only the path in `Act_CallThorn` to test it.

The script defines `duration` in seconds, an `entities` table of named objects and an `events` table. These two entries from `events` show the decoded camera move and monitor selection.

```lua
{ 0, START_PATH_ANIMATION, {"Camera_shot1", "Path_shot1"},
  { duration = 35, start_percent = 0, stop_percent = 1,
    flags = POSITION + ORIENTATION, offset = {0, 0, 0},
    front = NEG_Z_AXIS, up = Y_AXIS } },
{ 0, SET_CAMERA, {"Monitor_1", "Camera_shot1"} }
```

Each event starts at the time in its first field. At zero seconds, `Monitor_1` selects `Camera_shot1` and the path animation starts moving that camera. [[CScriptCamera::Activate]] connects the script's camera to the game view.

In `START_PATH_ANIMATION`, put the camera first and the path second. Reversing them makes the loader treat this event as an attachment. To stop halfway along the route, set `stop_percent = 0.5`. To reach that point at the original rate, also halve `duration` to `17.5`.

To reshape the route, find the `MOTION_PATH` entity named `Path_shot1`. Its `pathprops.path_data` string starts with `OPEN` and alternates position triples with orientation quaternions. The first position is `{-236.642, -60.018, 365.302}`, rounded to three decimals. [[CThornEvent::TickPathAnim]] rotates that point by the path entity's `spatialprops.orient` and adds its `pos`, placing the camera near `{2721.359, 1357.490, -21798.830}`. Move the path entity to shift all four points together.

:::excerpt CThornEvent::TickPathAnim
from: const float percent = EvaluateControlBackedCurve
to: Copy3\(&position, &worldPosition\);
caption: Path_shot1 samples a local position at the curve progress and transforms it by the motion path entity's pose.
:::

## Camera aim and vertical framing

:::media media/thorn-scenes/shot1.mp4
caption: Full 35-second sweep of Camera_shot1 approaching Freeport 7 while Lookat_FP7 tilts upward over the first 20 s (captured at the probe's 20 fps / 50 ms virtual clock; the convoy is omitted so the station and tower framing stay clear).
alt: Video of Camera_shot1 sweeping around Freeport 7 and tilting up toward the central tower.
symbols: [CScriptCamera::Update, CThornEvent::TickPathAnim, CThornEvent::TickAttachEntity]
recipe: tools/harnesses/fl_probe/scenarios/scene_thorn_camera.ini
:::

A `LOOK_AT` attachment keeps the moving camera facing a marker.

```lua
{ 0, ATTACH_ENTITY, {"Camera_shot1", "Lookat_FP7"},
  { duration = 47.967, flags = LOOK_AT, target_type = ROOT,
    target_part = "hpfx10", offset = {0, -28, 0},
    front = NEG_Z_AXIS, up = Y_AXIS } }
```

`target_type = ROOT` selects the marker itself. The string `hpfx10` has no effect in this mode. [[CThornEvent::TickAttachEntity]] points the camera 28 metres below the marker. Change the offset to `{0, 0, 0}` to aim higher without moving the camera.

The marker also moves. A `START_SPATIAL_PROP_ANIM` event raises `Lookat_FP7` from Y = 1025 to Y = 1114.433, the height of `Lookat_FP7_b`. [[CThornEvent::TickSpatialPropAnim]] applies that change over 20 seconds. To finish the upward tilt sooner, shorten this event's `duration`. Changing the attachment's `47.967` seconds instead would end tracking sooner.

## Camera cuts and return to flight

The first script declares `duration = 74.527`, but M01A schedules three more shots before the sequence ends. The trigger `cam_nomad_intro` calls `m01a_fp7_02.thn`, `fp7_attacker_vibes` calls `m01a_fp7_02b.thn` and `FP7_last_words` calls `m01a_fp7_03.thn`. If a longer camera move gets cut short, check the next `Act_CallThorn` and the trigger that activates it.

Freeport 7 ends with a forced landing. The trigger `tr_fp7_cam_end` waits 68.5 seconds and runs `Act_ForceLand = Li01_01_Base`. For a custom scene that returns to flight, put `Act_RevertCam = no_params` in the exit trigger. [[CActRevertCam::Execute]] requests the player camera and [[CMissionScript::RevertStaticCam]] clears the cutscene state, removes invulnerability and restores communications.
