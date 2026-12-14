---
title: Flight speed, chase camera and space dust
summary: How engine thrust, drag, speed-dependent chase camera lag and space dust zones work together to shape ship flight and boost feel.
cover: media/flight-response/cover.svg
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
  - SpaceDustUpdate
---

When the Defender boosts, the ship shrinks on screen and white streaks run past the cockpit. Three systems contribute. The physics simulation moves the ship, the chase camera pulls back as speed rises, and the client draws dust around the camera. You can change either visual cue without changing the flight path.

## Camera distance during a boost

:::media media/flight-response/camera.mp4
caption: At 2.6 s both pilots engage the thruster. Watch the size of the wings against the docking rings. The right view uses three times the normal speed-dependent camera offset.
alt: Two synchronised rear views of the Defender. The ship gets smaller on the right as it accelerates and grows again when the thruster cuts out.
symbols: [CThirdPersonCamera::TrackSpeed, CThirdPersonCamera::Solve]
recipe: tools/harnesses/fl_probe/scenarios/scene_flight_response.ini
:::

The two runs differ only in `[Camera] chase_look_ahead_time` in `decomp_extended.ini`. The probe replays the same inputs at 60 simulation frames per second. It samples positions every 0.1 s. The readout estimates speed from the displacement over 0.4 s, with shorter intervals at the ends. Both runs passed through the same recorded positions.

[[CThirdPersonCamera::Attach]] takes the position of `HpCockpit` and the ship's `camera_offset` from `DATA/SHIPS/shiparch.ini`. On the [Liberty Defender](#/guide/ship-anatomy?section=lights-engine-effects-cockpit-and-camera), `camera_offset = 8, 34` puts the camera 8 m up and 34 m aft of the hardpoint at rest.

[[CThirdPersonCamera::TrackSpeed]] adds **speed × look-ahead time** along the camera's local positive Z axis, towards the rear. These distances are added to the resting offset.

| Steady flight | Default 0.05 s | Test setting 0.15 s |
| --- | ---: | ---: |
| Full throttle, 80 m/s | 4 m | 12 m |
| With thruster, 200 m/s | 10 m | 30 m |
| Cruise, 300 m/s | 15 m | 45 m |

The camera pulls back farther for a moment when boost starts. The code tracks a second speed that can only rise at a limited rate. While the ship outruns that estimate, the difference accumulates as extra distance in `m_SpeedSlack`. As the estimate catches up, the extra distance decays. Setting the time to zero removes the steady contribution but leaves this transient movement.

:::excerpt CThirdPersonCamera::TrackSpeed
from: const double slackSum
to: return \(float\)\(lookAheadBase \+ m_SpeedSlack\);
caption: Extra camera distance (m_SpeedSlack) builds while acceleration outruns m_AccelerationLimit and decays once the smoothed speed catches up.
:::

## Thrust, drag and top speed

In straight flight outside a drag zone, the engine pushes forward and drag opposes velocity. At a steady speed the two forces balance. For the Defender's `ge_le_engine_01`, the engine contributes 599 units of linear drag and the hull contributes 1.

| Change | Calculation | Result |
| --- | --- | --- |
| Full throttle | 48,000 / (599 + 1) | 80 m/s |
| Add `ge_s_thruster_01` | (48,000 + 72,000) / 600 | 200 m/s |
| Raise engine `max_force` to 60,000 | 60,000 / 600 | 100 m/s, or 220 m/s with boost |
| Double hull mass from 150 to 300 | 48,000 / 600 | Still 80 m/s, with half the initial acceleration |

For a slower response at the same top speed, adjust mass in `shiparch.ini`. For a faster ship, adjust `max_force` in `DATA/EQUIPMENT/engine_equip.ini`. Lowering the engine's `linear_drag` also raises top speed, but it changes how quickly the ship slows after you release boost. Editing a shared engine affects every loadout that uses it. Keep physics values consistent on clients and server.

[[CShip::CollectForceComponents]] collects thrust and linear drag for engine, thruster, cruise, and trade-lane modes. [[CShip::Update]] computes active linear drag separately — summing hull `linear_drag`, active engine drag (omitted on engine kill because `engine->IsActive()` is false), and cruise drag (`CEEngine::GetCruiseDrag()` adds global `CRUISE_DRAG = 3` from `DATA/constants.ini` onto `engineArch->LinearDrag`), multiplying directly by the current zone's `drag_modifier`, and setting IVP linear damping from drag divided by mass. The [ship physics section](#/guide/ship-anatomy?section=physics-body-and-controllers) includes the cruise, strafe and steering values.

```mermaid
flowchart LR
  Mode["Flight mode"] --> Engine["Normal: engine thrust / (engine + hull drag)"]
  Mode --> Boost["Thruster: (engine + thruster thrust) / (engine + hull drag)"]
  Mode --> Cruise["Cruise: cruise thrust / (engine + hull + CRUISE_DRAG)"]
  Mode --> Kill["Engine kill: 0 thrust / hull drag only (glide)"]
  Engine --> Zone["Multiply drag by zone drag_modifier"]
  Boost --> Zone
  Cruise --> Zone
  Kill --> Zone
  Zone --> Body["CShip::Update sets IVP linear damping (drag / mass)"]
  %% anchor Mode -> CShip::CollectForceComponents
  %% anchor Body -> CShip::Update
```

:::excerpt CShip::CollectForceComponents
from: if \(thrustType == THRUST_EQUIP_ENGINE\)
to: outLinearDrag = \(float\)\(\(double\)\(GetCurrentZone
caption: Thrust and linear drag are summed per flight mode before hull drag and zone drag_modifier are applied.
:::

## Camera lag in a turn

Pause during the bank at about 5 s. The hull has rolled while the view is still catching up. [[CThirdPersonCamera::Solve]] starts from the ship's orientation. When camera levelling is active it also adjusts the up direction. [[CThirdPersonCamera::TurnAndPlace]] limits how quickly the view rotates, then uses that orientation to place the camera.

[[Archetype::CCliShipArchetype::Read]] reads the following keys from the ship's `[Ship]` section. The old `[ThirdPerson]` section in the cockpit INI is obsolete.

| Desired change | Ship setting |
| --- | --- |
| Move the ship down in the view at rest | Increase the first value of `camera_offset` to raise the camera. |
| Follow a sudden turn more quickly | Increase `camera_angular_acceleration` to let the turn rate build faster. `camera_angular_slerp_multiplier` caps the fraction of the remaining angle covered in a step. |
| Change the limits for yaw or pitch | Set `camera_horizontal_turn_angle`, `camera_vertical_turn_up_angle` and `camera_vertical_turn_down_angle` in degrees. The reader clamps each to 0–90. |

The original applies the first two rotation limits once per frame. Higher frame rates let the camera catch up faster. The decomp always scales both limits by 60 times the [frame duration](#/guide/game-loop) in seconds (CB-174 in [retail_bugs_fixed.md](../retail_bugs_fixed.md)). At 60 fps the factor is one.

## Space dust and zone boundaries

:::media media/flight-response/dust.mp4
caption: Both views use the default camera. The two system dust amounts are set to 0 on the left and 500 on the right. During the bank, the short streaks change direction across the view while the two long contrails stay attached to the wings.
alt: The Defender passes Manhattan with and without white dust streaks. The ship and the docking rings line up throughout the turn.
symbols: [SpaceDustSetSystemDust, SpaceDustUpdate]
recipe: tools/harnesses/fl_probe/scenarios/scene_flight_response.ini
:::

The system INI selects an effect with `[Dust] spacedust`. [[SpaceDustSetSystemDust]] stores that name and the two client settings from `[SpaceDust]` in `decomp_extended.ini`. The stock amounts are `system_dust_low_detail = 30` and `system_dust = 80`. The client interpolates between them using dust detail and multiplies by 0.002. At full detail 80 gives intensity 0.16 and the demonstration value 500 gives 1.0. These are effect intensities, so 500 does not guarantee 500 visible streaks.

[[SpaceDustUpdate]] places the effect **60 m ahead of the camera**. Above 0.75 dust detail it also tests that point against the [system's zones](#/guide/system-anatomy). The smallest matching zone with `spacedust` supplies a local effect. A zero `spacedust_maxparticles` selects the fallback of 50. The client fades the previous zone effect as the new one takes over.

This explains two common surprises when editing a field. The camera can sample a zone before the ship reaches it, and setting both system amounts to zero still leaves zone effects at high detail. The [wing ribbons](#/guide/alchemy-effects) have their own emitters and remain visible in either case.
