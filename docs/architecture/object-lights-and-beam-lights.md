---
title: Object lighting and beam bolt effects
summary: Light selection, beam attachment and cleanup when an object is destroyed.
audience:
  - contributors
  - modders
symbols:
  - CollectNearbyLights
  - CGameLight::DetachInstance
  - CCliEffectFactory::CreateEffectOneShotOn
  - CGameLight::Tick
depends_on:
  - scene-rendering-frame-anatomy
pipeline_test: false
---

## Lighting overview

The client selects Direct3D 9 fixed-function lights for each object. The original prioritizes system lights, often leaving no room for bolts or explosions in its four slots. The decomp defaults to eight slots (`[Lighting] object_light_count` in `decomp_extended.ini`) and removes effect lights (`lgt_effect` in `effects.ini`) when their bolts expire.

## Lights per object

### Light selection

[[StarSysApplyObjectLighting]] runs before each object is drawn. It sets the ambient colour (the system's, blended towards a nebula's when the object is inside one) and asks [[CollectNearbyLights]] for the lights that reach the object's bounding sphere. That function sorts every light of the light grid in reach by range, largest first, and keeps the first `object_light_count`. The system's `[LightSource]` entries have ranges of kilometres, an effect light some hundred metres, so the effect lights are the ones left out. When the performance setting asks for it, and for planets, suns, moons and jump holes, it skips dynamic lights entirely.

:::excerpt StarSysApplyObjectLighting
from: The shared tail: the ambient, the nearby lights, the light list
to: CollectNearbyLights\(lightSlots, s_ObjectLightCount
caption: The lights of one object: at most object_light_count, largest range first
:::

[[EngineLightApplyList]] then turns these lights on and the previous object's off ([[CEngineLight::ClearRegisteredList]]); RP9 maps them to Direct3D light indices without a limit of its own. Direct3D 9's fixed-function pipeline lights a vertex with at most `D3DCAPS9::MaxActiveLights` lights, 8 on hardware vertex processing devices, so 8 is the key's upper bound.

| `[Lighting] object_light_count` | Effect |
|---|---|
| 1 to 8, default 8 | The most lights on one object at a draw. 4 is the original's fixed number. |

How many slots the system's lights take depends on the place: near Planet Manhattan two light sources of New York reach a ship; inside the Badlands nebula only the system's main light does, and every other slot is free for effect lights.

### Ship lighting above four lights

The pair shows the player's ship inside the Badlands at one moment: six Liberty Navy elites, placed 30 m from it, explode together, and each explosion carries a light (`elite_flash_to_red`). With four lights per object the system's light and three explosion lights light the ship; with eight, all six. The third panel is the difference of the two pictures, and the row below magnifies the ship. The clip below shows four Liberty Navy elites attacking the ship with bolts that the scenario gives a red light.

:::media media/object-lights-and-beam-lights/lights_pair.png
caption: The same frame of both runs, 0.75 s after the explosions: left with four lights per object (the original), middle with eight (the default), right their difference three times brighter; below, the ship magnified
alt: Two views of a fighter among explosions and their difference; the left ship and the debris are darker, the middle ones lit warmer, and the difference shows the ship and a wreck lit only with eight lights
recipe: tools/harnesses/fl_probe/scenarios/scene_object_lights_explosions.ini
:::

:::media media/object-lights-and-beam-lights/lights_attack.mp4
caption: Four seconds of the attack with eight lights per object
recipe: tools/harnesses/fl_probe/scenarios/scene_object_lights.ini
:::

## Lights on beam bolts

### Beam light attachment

A beam munition's `const_effect` names an `[Effect]` with `vis_beam`; with `lgt_effect`, `lgt_range_scale` and `lgt_radius` the same effect gives a light:

```ini
[Effect]
nickname = li_laser_01_proj
effect_type = EFT_WEAPON_PROJ
vis_beam = li_laser_01_beam
lgt_effect = red_light
lgt_range_scale = 10
lgt_radius = 24
```

[[CClientBeamGameobj::ActivateEffects]] creates the beam from `vis_beam`. At its end [[CClientProjectileGameobj::PostCreateInit]] runs the same effect once more as a one-shot effect, and [[CCliEffectFactory::CreateEffectOneShotOn]] creates the light: it attaches it to the bolt's engine instance, enables it and gives it the `lgt_effect` animation of `lightanim.ini`. The one-shot effect has no particle and no sound, so the factory keeps nothing of it; the light stays on the game light list, which [[GameLightTickAll]] ticks every frame, until its animation ends.

The pair shows the player's ship parked above the deck of Newark Station firing its two Justice Mk I guns across the deck. The stock `li_laser_01_proj` has no `lgt_effect`; on the right the data above gives it a red-orange light (`red_light`, intensity 0.5), and the deck under the bolts turns orange. No key is involved: the difference is the data change alone.

:::media media/object-lights-and-beam-lights/newark_bolts_pair.png
caption: The same frame of both runs, 0.7 s after the guns open fire: left the stock bolts, middle the bolts with a light, right the difference of the two four times brighter, which shows the light on the deck
alt: The player's ship from behind above Newark Station's deck, firing towards the station's tower; the deck is blue-grey on the left, tinted orange in the middle, and the difference panel shows the deck in orange and the rest black
recipe: tools/harnesses/fl_probe/scenarios/scene_beam_lights_newark.ini
:::

:::media media/object-lights-and-beam-lights/newark_bolts_loop.webp
caption: The bolts with a light, 1.2 s of fire at one third of the game's speed
recipe: tools/harnesses/fl_probe/scenarios/scene_beam_lights_newark.ini
:::

### Dangling light references

A bolt lasts less than a second. Its light animation can last longer, depending on `lightanim.ini`. After impact or expiry, [[CGameLight::Tick]] can request a transform through freed instance callbacks. This can crash the client or attach the light to another object that reused the instance record.

### Light cleanup on object destruction

The client destructor calls [[CGameLight::DetachInstance]] before releasing the object. It clears references to the instance and its children, then disables the affected lights or detaches their animations.

:::excerpt CGameLight::DetachInstance
caption: Light cleanup before instance release
:::

## Lighting configuration

- `DATA/FX/effects.ini` `[Effect]`: `lgt_effect` (a `[LightAnim]` name), `lgt_range_scale` and `lgt_radius` give an effect a light; on a `vis_beam` effect the light rides the bolt.
- `DATA/FX/lightanim.ini` `[LightAnim]`: `frame = <time>, <r>, <g>, <b>, <intensity>` keys; the light ends after the last key, or with its bolt.
- `decomp_extended.ini` `[Lighting] object_light_count`: 1 to 8 lights per object, default 8.
- System INI `[LightSource]`: the system's lights, which come first by range.

## Image capture

The `fl_probe` harness (`tools/harnesses/README.md`) ran `scene_object_lights.ini` twice, with `--setting '[Lighting] object_light_count = 4'` and with the scenario's own 8. The scenario stages `lights/attack_msn.ini` (four Navy elites hostile to the invulnerable player), gives the bolts of their guns (`li_laser_02_proj`, `li_laser_03_proj`) a red-orange light of intensity 0.3 through `data_prepend` and `data_append`, watches the ship from an orbit camera, and counts the lights on at each draw with `light_count` (the probe hooks RP9's `SetLightEnable` and `DestroyLight`). The missions and full passes check the same with numbers: `space_light_count.ini` (more than four with 8) and `space_light_count_4.ini` (at most four), and `crash_beam_light.ini` for the bolt light that outlives its bolt. The Newark pictures come from `scene_beam_lights_newark.ini`, run once with `--set data_files=off` (the stock bolts) and once with its own `data_prepend` and `data_append` of the bolt light; the guns fire from a fixed frame and the virtual clock runs unpaced, so both runs show the same frames.
