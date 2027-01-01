---
title: Ship top speed and chase camera
summary: How engine, thruster and hull values set a ship's top speed and damping in normal flight, cruise and drag zones, and how the chase camera moves back with speed and limits its turn rate.
cover: media/flight-response/cover.svg
schematic: media/flight-response/schematic.svg
tags: [Physics, Cameras, Ships]
audience:
  - modders
  - contributors
symbols:
  - CShip::CollectForceComponents
  - CShip::Update
  - CThirdPersonCamera::Attach
  - CThirdPersonCamera::Solve
  - CThirdPersonCamera::TrackSpeed
  - CThirdPersonCamera::TurnAndPlace
  - CEEngine::GetCruiseThrust
  - Archetype::CCliShipArchetype::Read
---

## Scope

This guide documents two calculations of ship flight, with the Liberty Defender (hull `li_elite`, engine `ge_le_engine_01`) as example.

| Part | Code | Data and settings |
| --- | --- | --- |
| Top speed and damping (client and server) | [[CShip::Update]], [[CShip::CollectForceComponents]], [[CEEngine::GetCruiseThrust]] | `mass`, `linear_drag` in `shiparch.ini`; `max_force`, `linear_drag`, `cruise_speed` in `engine_equip.ini`; zone `drag_modifier`; `[Cruise] compensates_zone_drag` |
| Chase camera (client) | [[CThirdPersonCamera::Attach]], [[CThirdPersonCamera::Solve]], [[CThirdPersonCamera::TrackSpeed]], [[CThirdPersonCamera::TurnAndPlace]] | `camera_*` keys of `[Ship]` in `shiparch.ini`; `[Camera] chase_look_ahead_time` |

`[Cruise]` and `[Camera]` are sections of `decomp_extended.ini` ([reference](../ini/decomp_extended.md)). The camera turn limits differ from the original: the decomp scales them by the frame time ([CB-174](../retail_bugs_fixed.md#cb-174), always active).

## Top speed from thrust and linear drag

[[CShip::Update]] sets the linear damping of the physics body to linear drag divided by mass. The mass is the hull `mass` plus the `mass` of the equipment and cargo ([[CShip::GetMass]]); the original [counts only the hull](../deviations.md#weapons-equipment-and-objects). The linear drag is the hull `linear_drag`, plus the engine `linear_drag` while the engine is active (in cruise plus `CRUISE_DRAG`), multiplied by the `drag_modifier` of the ship's current zone. With forward force F the ship settles at F / drag; mass changes only the acceleration.

:::excerpt CShip::Update
from: float drag = shipArch->LinearDrag;
to: PhySys::SetDamping\(this
caption: Hull drag plus the drag of the active engine, multiplied by the zone's drag_modifier, divided by mass.
:::

Defender values: hull `mass = 150`, `linear_drag = 1`; `ge_le_engine_01` `max_force = 48000`, `linear_drag = 599`; thruster `ge_s_thruster_01` `max_force = 72000`. The thruster adds force and no drag.

| Configuration | Force / drag | Top speed |
| --- | --- | --- |
| Full throttle | 48,000 / (599 + 1) | 80 m/s |
| Full throttle and thruster | (48,000 + 72,000) / 600 | 200 m/s |
| Engine `max_force = 60000` | 60,000 / 600 | 100 m/s, 220 m/s with thruster |
| Hull `mass = 300` | 48,000 / 600 | 80 m/s, half the initial acceleration |

A lower engine `linear_drag` in `DATA/EQUIPMENT/engine_equip.ini` also raises the top speed, and the ship then slows down more slowly after the thruster is released. A change to an `[Engine]` section applies to every loadout with that engine; [Ship goods, dealer listings and internal equipment](#/guide/engine-and-light-upgrades) adds a separate engine instead. Clients and server must load the same values. [Ship physics](#/guide/ship-anatomy?section=physics-body-and-controllers) lists the strafe and steering values.

### Engine kill and zone drag

The engine drag counts only while the engine is active, so the Defender's damping is 600 / 150 = 4 per second at zero throttle and 1 / 150 per second after an engine kill.

In a zone with `drag_modifier = 2`, [[CShip::Update]] doubles the drag as soon as the zone is the ship's current zone, so the Defender reaches 40 m/s at full throttle.

[[CEEngine::GetCruiseThrust]] returns cruise speed × throttle × [[CShip::GetLinearDrag]]. In cruise, `GetLinearDrag` is the sum of hull `linear_drag`, engine `linear_drag` and `CRUISE_DRAG`, 1 + 599 + 3 = 603 for the Defender. The cruise speed is `cruise_speed` of the engine, or `CRUISING_SPEED` for an engine without it. `CRUISING_SPEED` (300) and `CRUISE_DRAG` (3) are `[EngineEquipConsts]` keys of `DATA/constants.ini`; the stock file sets neither, so the built-in defaults apply. With `[Cruise] compensates_zone_drag = true` (default), `GetLinearDrag` includes the zone's `drag_modifier`, so cruise reaches 300 m/s in every zone. With `false` it does not, and the Defender cruises at 150 m/s in the zone above. Client and server must use the same value.

[[CShip::GetSpeed]] returns force / drag from [[CShip::CollectForceComponents]]; AI behaviours and the engine rumble sound read this estimate. In a zone both the estimate and [[CShip::Update]] multiply the drag by `drag_modifier`.

> **Original bug, fixed in the decomp:** [CO-073](../retail_bugs_fixed.md#co-073)
>
> The estimate adds `drag_modifier × immersion` times the base drag, so in a zone with the default `drag_modifier = 1` the AI expects as little as half the real top speed. Its speed limits, formation speeds and braking distances are wrong there.

:::excerpt CShip::CollectForceComponents
from: The physics uses the full drag
to: GetDragModifier
caption: The estimate multiplies the drag by the drag_modifier of the current zone.
:::

## Chase camera position and speed look-ahead

[[CThirdPersonCamera::Attach]] reads the `HpCockpit` hardpoint of the ship model, (0, 0, -4) if the model has none, and copies the camera values that [[Archetype::CCliShipArchetype::Read]] reads from the ship's `[Ship]` section in `DATA/SHIPS/shiparch.ini`. Each frame, [[CThirdPersonCamera::Solve]] places the camera at `HpCockpit` + (0, `camera_offset[0]`, `camera_offset[1]` + look-ahead) in the camera's axes, where positive Z points aft. On the [Liberty Defender](#/guide/ship-anatomy?section=lights-engine-effects-cockpit-and-camera), `camera_offset = 8, 34` puts the camera 8 m above and 34 m aft of `HpCockpit` at rest.

```mermaid
flowchart LR
  Update["CThirdPersonCamera::Update"] --> Solve["Solve<br/>start from the ship orientation"]
  Solve --> Track["TrackSpeed<br/>look-ahead distance"]
  Track --> Level{"Level camera on?"}
  Level -->|Yes| Auto["AutoLevel<br/>adjust the up direction"]
  Level -->|No| Turn["TurnAndPlace<br/>limit the turn rate, place the camera"]
  Auto --> Turn
  Turn --> Shake["ApplyShake<br/>orientation only"]
  %% anchor Update -> CThirdPersonCamera::Update
  %% anchor Solve -> CThirdPersonCamera::Solve
  %% anchor Track -> CThirdPersonCamera::TrackSpeed
  %% anchor Auto -> CThirdPersonCamera::AutoLevel
  %% anchor Turn -> CThirdPersonCamera::TurnAndPlace
  %% anchor Shake -> CHUDCamera::ApplyShake
```

[[CThirdPersonCamera::TrackSpeed]] returns the look-ahead distance: speed × `[Camera] chase_look_ahead_time` (default 0.05 s) + `m_SpeedSlack`.

| Look-ahead in steady flight of the Defender (computed) | 0.05 s | 0.15 s |
| --- | ---: | ---: |
| Full throttle, 80 m/s | 4 m | 12 m |
| Thruster, 200 m/s | 10 m | 30 m |
| Cruise, 300 m/s | 15 m | 45 m |

`m_SmoothedSpeed` follows the ship's speed but rises by at most `m_AccelerationLimit` (40 m/s², more while the slack is large). `m_SpeedSlack` accumulates (speed - `m_SmoothedSpeed`) × frame time and does not go below 0. When the thruster starts, the slack grows and moves the camera farther back than the table states; once `m_SmoothedSpeed` overtakes the speed, the slack returns to 0. With `chase_look_ahead_time = 0` the camera keeps only this slack.

:::excerpt CThirdPersonCamera::TrackSpeed
from: m_SpeedSlack = std::max
to: return speed \* s_ChaseLookAheadTime
caption: m_SpeedSlack grows while the speed rises faster than m_AccelerationLimit and returns to 0 once m_SmoothedSpeed overtakes the speed.
:::

:::media media/flight-response/camera.mp4
caption: The same flight recorded with chase_look_ahead_time 0.05 s (left) and 0.15 s (right). Thruster from 2.6 s to 5.9 s and turn from 4.0 s to 5.9 s. On the right the camera is farther behind the ship while the speed is high.
alt: Two synchronised rear views of the Defender. The ship gets smaller on the right as it accelerates and grows again when the thruster cuts out.
symbols: [CThirdPersonCamera::TrackSpeed, CThirdPersonCamera::Solve]
recipe: tools/harnesses/fl_probe/scenarios/scene_flight_response.ini
:::

> **Original bug, fixed in the decomp:** [CB-166](../retail_bugs_fixed.md#cb-166)
>
> When the view switches back to third person, the ship seems to jump forward and back for a frame.

## Chase camera turn rate (CB-174)

[[CThirdPersonCamera::Solve]] starts from the ship's orientation. When the level camera is on and the ship's behaviour manager reports camera levelling, [[CThirdPersonCamera::AutoLevel]] adjusts the up direction. [[CThirdPersonCamera::TurnAndPlace]] turns this orientation by the steering input times the turn angles, limits the rate of that turn, and places the camera at the offset in the limited orientation, so while the player steers the camera swings round the ship. It then turns the view back towards the orientation before the turn by `camera_turn_look_ahead_slerp_amount`. With the Defender's value of 1 the camera changes its place but looks along the ship's direction.

The turn rate is the remaining angle divided by the frame time. `camera_angular_acceleration` caps its increase per frame, and `camera_angular_slerp_multiplier` caps the fraction of the remaining angle covered in one frame. Both caps are multiplied by 60 × frame time in seconds, which is 1 at 60 fps.

> **Original bug, fixed in the decomp:** [CB-174](../retail_bugs_fixed.md#cb-174)
>
> Both caps apply per frame, so the camera follows a turn of the ship faster at a higher frame rate.

:::excerpt CThirdPersonCamera::LimitTurn
from: const float frameScale
to: m_PrevAngularRate = \(float\)rate;
caption: Both turn limits are scaled to the frame time before the turn rate and the slerp fraction are capped.
:::

[[Archetype::CCliShipArchetype::Read]] reads these keys from the ship's `[Ship]` section. The `[ThirdPerson]` section of the cockpit INI is obsolete: [[CThirdPersonCamera::Load]] logs a warning and reads no key from it.

| Key | Defender | Effect |
| --- | --- | --- |
| `camera_offset` | 8, 34 | Height and distance aft of `HpCockpit`. A larger first value raises the camera and moves the ship down in the view. |
| `camera_angular_acceleration` | 0.05 | Maximum increase of the turn rate per 1/60 s. A larger value lets the camera follow a sudden turn sooner. |
| `camera_angular_slerp_multiplier` | not set, default 0.04 | Maximum fraction of the remaining angle covered per 1/60 s. |
| `camera_horizontal_turn_angle`, `camera_vertical_turn_up_angle`, `camera_vertical_turn_down_angle` | 17, 5, 25 | Angles in degrees for yaw, upward pitch and downward pitch, multiplied by the steering input on that axis. The reader clamps each to 0 to 90. |
| `camera_turn_look_ahead_slerp_amount` | 1 | 0: the camera looks along the turned orientation. 1: it looks along the orientation before the turn. Default 0.5. |
