---
title: Effect light lifetime (CB-055) and light selection per object
summary: How the client attaches an effect light to a projectile and ends it with the projectile (CB-055), how it selects up to eight lights for each object in space, which draws those lights reach, and the spotlight cone change for Thorn scenes.
cover: media/object-lights-and-beam-lights/cover.svg
tags: [Rendering, Effects, Equipment]
audience:
  - contributors
  - modders
symbols:
  - CollectNearbyLights
  - CGameLight::DetachInstance
  - CCliEffectFactory::CreateEffectOneShotOn
  - CGameLight::Tick
  - StarSysApplyObjectLighting
  - CEngineLight::AffectsPoint
  - CEngineLight::SetLight
depends_on:
  - frame-draw-order
pipeline_test: false
---

## Scope

This guide documents the client code that creates effect lights and selects the lights for each object in space, and three differences from the original in that code.

| Part | Code | Original | Decomp |
|---|---|---|---|
| Effect light lifetime | [[CCliEffectFactory::CreateEffectOneShotOn]], [[CGameLight::Tick]], [[CGameLight::DetachInstance]] | A light with an animation keeps the engine instance of its object after the object is destroyed, so [[CGameLight::Tick]] reads a freed transform: the client crashes or the light follows another object. | The light ends with the object ([CB-055](../retail_bugs_fixed.md#cb-055)). Always active. |
| Lights per object | [[StarSysApplyObjectLighting]], [[CollectNearbyLights]] | 4 lights per object. | Up to 8, set by `[Lighting] object_light_count` ([deviation](../deviations.md#per-object-light-limit)). |
| Spotlight cone | [[CEngineLight::SetLight]] | A spotlight with equal inner and outer angles has no falloff. | The inner angle is reduced ([deviation](../deviations.md#spotlight-falloff-in-base-interiors)). Always active. |

All three are client-side only. The guide is for modders who add `lgt_effect` to a weapon effect or add lights to a system, and for contributors who change the light or effect code.

## CB-055: effect lights outlive their projectile

### Effect lights on projectiles

The `const_effect` of a `[Munition]` names an `[Effect]`. [[CClientBeamGameobj::ActivateEffects]] creates the beam from the effect's `vis_beam` and then calls [[CClientProjectileGameobj::PostCreateInit]], which starts the same effect through [[CCliEffectFactory::CreateEffectOneShotOn]]. When `lgt_radius` is greater than 0, `CreateEffectOneShotOn` creates a point light, attaches it to the engine instance of the bolt and binds the `[LightAnim]` that `lgt_effect` names.

| Key in `[Effect]` | Effect |
|---|---|
| `lgt_radius` | Initial range of the light. 0 or no line: no light. |
| `lgt_color` | Initial colour of the light. |
| `lgt_effect` | Name of a `[LightAnim]` in `DATA/FX/lightanim.ini`. |
| `lgt_range_scale` | Factor for the intensity of each animation frame (default 1). |
| `lgt_time_scale` | Factor for the time of each animation frame (default 1). |

Each `frame` of a `[LightAnim]` is time, red, green, blue, intensity. [[CGameLight::Tick]] moves the light to the transform of its engine instance and interpolates the animation: the colour, and the range as intensity × `lgt_range_scale` × `lgt_radius`. After the last frame the light ends. A light with an animation holds its own reference until then, so it outlasts its bolt when the animation is longer than the munition's `lifetime`.

The test data gives the Justice Mk I bolt (`li_laser_01_proj`, munition `lifetime = 0.8`) a light of 0.5 × 10 × 24 = 120 m range whose animation runs for 21 s. The stock `li_laser_01_proj` has only the `vis_beam` line.

```ini
; DATA/FX/effects.ini
[Effect]
nickname = li_laser_01_proj
effect_type = EFT_WEAPON_PROJ
vis_beam = li_laser_01_beam
lgt_effect = red_light
lgt_range_scale = 10
lgt_radius = 24

; DATA/FX/lightanim.ini
[LightAnim]
name = red_light
frame = 0, 255, 100, 0, 0.5
frame = 20, 255, 100, 0, 0.5
frame = 21, 0, 0, 0, 0
```

### Original behaviour

[[GameLightTickAll]] calls [[CGameLight::Tick]] for every active light. The original destructor of [[CClientGameobj]] releases the object without detaching the lights on its instance. When the bolt hits something or its lifetime ends before the light animation does, `Tick` reads the transform of the freed instance, so the client crashes, or the light follows another object that reuses the instance.

### CB-055 fix

The destructor of [[CClientGameobj]] in [[src/Freelancer/Client/Space/Objects/GameObj.cpp]] calls [[CGameLight::DetachInstance]] before it releases the object. `DetachInstance` clears the engine instance of every light attached to the instance or one of its descendants and ends the light: `AnimDetach` for a light with an animation, which also disables it, otherwise `Disable`. The light of a bolt therefore ends with the bolt.

:::excerpt CGameLight::DetachInstance
caption: DetachInstance reads the next light before it ends the current one, because ending a light can delete it.
:::

### CB-055 test capture at Newark Station

The probe scenarios park the player's ship above the deck of Newark Station. The first fires Justice Mk I bolts across the deck, once with the stock effect and once with the test data above.

:::media media/object-lights-and-beam-lights/newark_bolts_pair.png
caption: The same frame of both runs. Left: stock bolts. Middle: bolts with red_light. Right: the difference, four times brighter, which is the light of the bolts on the deck.
alt: A blue-grey station deck is orange under the passing bolts in the middle panel. The difference panel shows only the orange light on the deck.
recipe: tools/harnesses/fl_probe/scenarios/scene_beam_lights_newark.ini
:::

The second fires one volley with the test data at the deck, which the bolts hit within 0.2 s, and counts the lights on at one draw in every frame. The count returns to the two lights of the idle ship two frames after the last frame with the bolts, so the bolt lights end with the bolts and not after the 21 s animation. A build without the fix crashes in [[CGameLight::Tick]] after the first bolt ends, so this capture has no original half.

:::media media/object-lights-and-beam-lights/bolt_light_end.png
caption: Three frames of one run, times after the shot. Left: the two bolts in flight (1), 4 lights on at one draw. Middle: the last frame with the bolts, 4 lights. Right: the bolts have hit the deck and only the impact effect (2) is left, 2 lights, as before the volley.
alt: The player's ship on the station deck in three frames. Two white bolts fly ahead of it, then one spot near the deck, then a small white flash on the deck.
recipe: tools/harnesses/fl_probe/scenarios/scene_bolt_light_end.ini
:::

## Lights per object in space

[[CClientGameobj::UpdateDrawLighting]] calls [[StarSysApplyObjectLighting]] before an object is drawn. `StarSysApplyObjectLighting` sets the ambient colour (the system ambient plus the ambient option, blended towards the nebula ambient by the nebula fog factor) and the nebula fog. It then calls [[CollectNearbyLights]] with the limit `object_light_count` and passes the result to [[EngineLightApplyList]], which replaces the light list of the previous object. [[Rp9LightManager::Flush]] sends the changed lights and enable states to the Direct3D 9 device before the draw. With the lighting option off, the object gets white ambient light and no lights.

```mermaid
flowchart LR
  Obj["UpdateDrawLighting"] --> Apply["StarSysApplyObjectLighting<br/>ambient and fog"]
  Apply --> Collect["CollectNearbyLights<br/>limit object_light_count"]
  Collect --> Point["AffectsPoint<br/>3D range test"]
  Point --> List["EngineLightApplyList<br/>replace the light list"]
  List --> Flush["Rp9LightManager::Flush<br/>SetLight, LightEnable"]
  %% anchor Obj -> CClientGameobj::UpdateDrawLighting
  %% anchor Apply -> StarSysApplyObjectLighting
  %% anchor Collect -> CollectNearbyLights
  %% anchor Point -> CEngineLight::AffectsPoint
  %% anchor List -> EngineLightApplyList
  %% anchor Flush -> Rp9LightManager::Flush
```

### Light selection in CollectNearbyLights

1. It gathers the distinct lights of the light grid cells near the object and sorts them by range, longest first. A system `[LightSource]` with a range of several kilometres comes before an effect light.
2. It skips dynamic lights when the caller excludes them, and keeps a light when the horizontal (XZ) distance is less than the light's range plus the object's radius. It stops when the list holds `object_light_count` lights. [[CClientGameobj::UpdateDrawLighting]] excludes dynamic lights for suns, planets, moons and jump holes, and when the generic effect performance value is above 0.001.
3. [[CEngineLight::AffectsPoint]] removes from that list every disabled light and every non-directional light whose range plus the object's radius does not reach the object in three dimensions. A removed light leaves its slot empty: `CollectNearbyLights` does not go back to the lights it cut off in step 2.

:::excerpt CollectNearbyLights
from: int outCount = 0
to: return outCount
caption: The 3D test removes lights from the capped list without replacing them.
:::

### object_light_count: four versus eight lights

`[Lighting] object_light_count` in `decomp_extended.ini` is a client setting, 1 to 8, default 8. 4 is the original limit. 8 is the limit of the slot array in [[StarSysApplyObjectLighting]]. The lights of Thorn scenes are selected by [[GFLightsApplyNearest]] with a fixed limit of four; the setting does not apply there.

Probe scenario: six Liberty Navy elites explode at the same moment 30 m from the player's ship inside the Badlands nebula of New York. Each explosion adds one light with the `elite_flash_to_red` animation. At this position only one system light reaches the ship.

| `object_light_count` | System lights | Explosion lights used | Lights on the ship |
|---|---|---|---|
| 4, original | 1 | 3 of 6 | 4 |
| 8, decomp default | 1 | 6 of 6 | 7 |

:::media media/object-lights-and-beam-lights/lights_pair.png
caption: The same frame of both runs, 0.75 s after the explosions. Left: object_light_count = 4. Middle: 8. Right: the difference, three times brighter, which is the light of the three explosions that only eight lights let through. The lower row magnifies the player's ship.
alt: Six explosions around a fighter. The ship and the debris are warmer in the middle panel, and the difference panel shows the extra light on the hull.
recipe: tools/harnesses/fl_probe/scenarios/scene_object_lights_explosions.ini
:::

## Lit meshes and particle draws

Object lights reach only draws with fixed-function lighting on. In this Badlands frame a ship explodes at the upper left. Draw 111 in stage `s02` is a fragment of the ship, drawn with `LIGHTING`, `ZENABLE` and `ZWRITEENABLE` on, so the lights selected for the fragment light it. Draws 192 to 194 in stage `s05` are particles of the explosion, drawn with `LIGHTING` and `ZWRITEENABLE` off, `ZENABLE` on and additive blending (`DESTBLEND = ONE`). They are not lit, add their colour to the pixels behind them and are hidden where the fragment is in front.

:::frame media/scene-rendering-frame-anatomy/li01-badlands/frame.json
caption: Draw 111 has lighting and depth writes on. Draw 192 has both off and still tests against the depth of the debris.
recipe: tools/harnesses/fl_probe/scenarios/scene_anatomy_badlands.ini
stage: s02
:::

The frame viewer shows the `LIGHTING` state of each draw, not the number of lights; the light counts in the six-explosion table are from the probe's light counter. [Alchemy particle effects](#/guide/alchemy-effects) documents the particle draws.

## Spotlight falloff in Thorn scenes

Some Thorn spotlights use the same angle for the fully lit inner cone (`Theta`) and the outer edge (`Phi`), so the light has no falloff zone and leaves sharp bands, for example on faces when Trent first meets Orillion on the Osiris. `object_light_count` does not change this.

[[CEngineLight::SetLight]] sets `Theta` to `Phi` / 1.75 for a spot light whose two angles are equal and greater than 0. `Phi` keeps the value of the script. The ratio is from [BC46's lighting fix](../deviations.md#spotlight-falloff-in-base-interiors).
