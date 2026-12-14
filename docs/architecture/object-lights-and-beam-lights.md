---
title: Beam light crash fix and per-object lighting
summary: How the client selects up to 8 dynamic lights per object, detaches lights on object destruction to prevent the retail beam-light crash, and layers lit geometry with additive effects.
cover: media/object-lights-and-beam-lights/cover.svg
audience:
  - contributors
  - modders
symbols:
  - CollectNearbyLights
  - CGameLight::DetachInstance
  - CCliEffectFactory::CreateEffectOneShotOn
  - CGameLight::Tick
  - StarSysApplyObjectLighting
depends_on:
  - d3d8-to-d3d9-pipeline-rp9
pipeline_test: false
---

In the original game, adding `lgt_effect` to a beam in `effects.ini` can crash the client when the bolt hits something or expires. The light animation can keep asking for the position of an object the game has already freed. The decomp fixes this by detaching the light before releasing the object ([CB-055](../retail_bugs_fixed.md)).

Two separate decisions determine whether you see that light. The animation must still be active, and the surface it illuminates must have a free light slot. The Newark deck isolates the first effect. Six simultaneous explosions in the Badlands show the slot limit.

## Beam light lifetime at Newark Station

The stock `li_laser_01_proj` effect draws the bolt without illuminating the deck. The second capture uses the same scene with a red-orange light attached to the bolt. The difference panel isolates the light cast on the station.

:::media media/object-lights-and-beam-lights/newark_bolts_pair.png
caption: Newark Station with stock bolts on the left and attached lights in the middle. The right panel magnifies the brightness difference four times.
alt: A blue-grey station deck turns orange under the passing bolts. The difference image isolates the affected area.
recipe: tools/harnesses/fl_probe/scenarios/scene_beam_lights_newark.ini
:::

### Visual effect and light animation

The probe changes the existing `[Effect]` in `DATA/FX/effects.ini` and adds a `[LightAnim]` in `DATA/FX/lightanim.ini`. The animation deliberately runs for 21 seconds. The bolt lasts at most 0.8 seconds.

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

[[CClientBeamGameobj::ActivateEffects]] creates the beam from `vis_beam`. [[CClientProjectileGameobj::PostCreateInit]] also starts the munition's `const_effect`. [[CCliEffectFactory::CreateEffectOneShotOn]] attaches the light to the bolt's engine instance. Each `frame` gives a time, red, green, blue and intensity.

### Object destruction and light cleanup

[[GameLightTickAll]] updates the light on the game light list. In the original client, [[CGameLight::Tick]] can request a transform through freed callbacks after impact or expiry. If another object reuses the same instance record, the light can follow that object instead.

The decomp calls [[CGameLight::DetachInstance]] in [[src/Freelancer/Client/Space/Objects/GameObj.cpp]] before releasing the instance. It checks the instance and its descendants. Detaching an animation also disables its light, so the deck loses the illumination as soon as the bolt disappears.

:::excerpt CGameLight::DetachInstance
caption: The loop saves the next light before disabling the current one because disabling can delete it.
:::

## Four versus eight lights per object

Six Liberty Navy elites explode simultaneously 30 m from the player inside the Badlands nebula. Each explosion adds one light with the `elite_flash_to_red` animation. Only one system light reaches the ship at this location.

| `[Lighting] object_light_count` | System lights | Explosion lights used | Total active |
|---|---|---|---|
| 4, original limit | 1 | 3 of 6 | 4 |
| 8, decomp default | 1 | 6 of 6 | 7 |

:::media media/object-lights-and-beam-lights/lights_pair.png
caption: The same instant 0.75 s after the explosions, with four slots on the left and eight in the middle. The right panel magnifies the difference three times.
alt: Six simultaneous explosions illuminate a fighter. A close-up of the hull and nearby debris shows the extra warm light with eight slots.
recipe: tools/harnesses/fl_probe/scenarios/scene_object_lights_explosions.ini
:::

### Light selection by range

[[StarSysApplyObjectLighting]] blends the system and nebula ambient colours, then asks [[CollectNearbyLights]] for a separate list for each object. The client setting `[Lighting] object_light_count` in `decomp_extended.ini` accepts 1–8.

1. Gather distinct lights from the grid and sort by decreasing range. A system `[LightSource]` reaching several kilometres usually comes before a nearby effect light.
2. Skip dynamic lights when the caller excludes them. Test horizontal distance against the light's range plus the object's radius. Stop when the candidate list reaches the slot limit.
3. [[CEngineLight::AffectsPoint]] checks each remaining local light in three dimensions. A light far above the ship can fail here. The client leaves that slot empty even if another light farther down the list would have passed.

:::excerpt CollectNearbyLights
from: int outCount = 0
to: return outCount
caption: The final test removes candidates from the capped list without searching for replacements.
:::

[[EngineLightApplyList]] switches from the previous object's lights to the new list. [[Rp9LightManager::Flush]] maps enabled lights to device indices before each draw.

## Lit geometry and additive particles in one frame

This is a **separate Badlands encounter** with a single explosion at the upper left. Select draw **111** in `s02` and turn on **Mask** to locate a fragment. Compare it with draws **192–194** in `s05`. The fragment receives lighting while its mesh is drawn. The later flash adds colour to visible pixels around it.

:::frame media/scene-rendering-frame-anatomy/li01-badlands/frame.json
caption: Draw 111 has lighting and depth writes on. Draw 192 has both off and still tests against the depth of the debris.
recipe: tools/harnesses/fl_probe/scenarios/scene_anatomy_badlands.ini
stage: s02
:::

The viewer's `LIGHTING` flag shows whether a draw uses fixed-function lighting. The active light counts in the six-explosion comparison come from the probe's separate light counter. To change the rings or sparks themselves, see [Alchemy particle effects](#/guide/alchemy-effects).

## Reproducing the lighting comparisons

- For Newark, run `scene_beam_lights_newark.ini` with `--set data_files=off` into the `stock` subdirectory, then with the staged light definition into its parent. Both runs use the same simulation timing.
- For the explosions, run `scene_object_lights_explosions.ini` with `--setting "[Lighting] object_light_count = 4"` into the `four` subdirectory, then with the default eight slots into its parent. The expected peak counts are four and seven.
