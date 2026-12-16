---
title: Asteroid fields, billboards and nebulae
summary: Isolate Tau-31's ice billboards, inspect three nebulae from outside in Omicron Theta and fly into the Malvinas cloud in Tau-37.
cover: media/asteroid-fields-and-nebulae/cover.svg
tags: [Star systems, Rendering, Effects]
audience:
  - modders
  - contributors
symbols:
  - CliAsteroid::Tick
  - CmnAsteroid::AsteroidField
  - AsteroidBillboardBlock
  - CliDynamicAsteroid
  - CNebulaEffect
  - CNebulaEffect::DrawFillSheets
  - CNebulaEffect::DrawExteriorBits
  - NebulaClouds
---

The distant ice crystals in Tau-31 disappear as you approach them. These **billboards** are textured triangles scattered in front of the camera. The solid crystals occupy a separate grid, so increasing the billboard count adds no obstacles to the flight path.

Nebulae also use different effects at a distance and up close. In Omicron Theta, textured sheets and patches form the outlines of three clouds. Inside the Malvinas cloud in Tau-37, fog limits how far you can see through the asteroid field.

:::media media/asteroid-fields-and-nebulae/ice.mp4
caption: Tau-31 (Bw10), same camera path at 240 m/s. Watch the large crystal pass overhead on the left. The right view hides only the static meshes. Distant specks and small drifting pieces remain.
alt: A split view of the Tau-31 ice field with the static crystals visible on the left and hidden on the right.
symbols: [CliAsteroid::DrawNearField, AsteroidBillboardBlock::Draw]
recipe: tools/harnesses/fl_probe/field_comparison.py
:::

## Tau-31 ice field draw calls

The `[Asteroids]` entry in `DATA/UNIVERSE/SYSTEMS/BW10/Bw10.ini` pairs `Zone_Bw10_ice_crystals` with `DATA/SOLAR/ASTEROIDS/Bw10_ice_crystal_field.ini`. That one file defines four layers. Step through draws 52 to 54 to see where the client starts drawing solid ice.

:::frame media/asteroid-fields-and-nebulae/tau-31/frame.json
caption: Draw 52 adds 466 ice billboards in one call. Draw 53 adds 165 fading billboards. Select stage 6 to see the nearby ice.
recipe: tools/harnesses/fl_probe/field_comparison.py
stage: s04
:::

| Draws in this frame | Field section | What the client draws |
|---|---|---|
| 7–11 | `[Band]` | [[AsteroidBand::DrawPiece]] draws sections of a textured belt around the field. Its shape is `asteroid_icebelt_04`. |
| 52–53 | `[AsteroidBillboards]` | [[AsteroidBillboardBlock::EmitRock]] emits one triangle per crystal. The first batch writes depth. The second blends fading crystals with depth writes off. |
| 54–102 | `[Cube]` | [[CliAsteroid::DrawCube]] draws the static mesh for each visible, occupied grid cell. One draw can contain several crystals. |
| 103–111 | `[DynamicAsteroids]` | [[CliDynamicAsteroid::Draw]] draws individual drifting pieces. This field allows ten near the camera. Nine draws appear here. |

## Static crystal positions and collisions

Tau-31 uses `cube_size = 300` and six `asteroid` lines in `[Cube]`. Each line specifies a model, three offsets and three rotation angles. [[CmnAsteroid::AsteroidField::Load]] multiplies each offset by half the cube size.

```ini
[Cube]
asteroid = ice_block_asteroid30, 0.6, 0.2, -0.2, 35, 10, 20
```

This crystal sits **90 m right, 30 m up and 30 m along negative Z** from the cell centre before the cell rotates. With `empty_cube_frequency = 0.4`, roughly two cells in five are empty. The cube ID determines which cells stay empty and how the others rotate, so returning to the same location brings back the same layout.

```mermaid
flowchart TD
    F["Field INI"] --> C["Cube offsets and rotations"]
    C --> P["Nearby cells in the simulation"]
    P --> A["Asteroid objects for collision"]
    C --> M["Visible cells drawn as meshes"]
    F --> B["Billboards around the camera"]
    %% anchor C -> CmnAsteroid::AsteroidField::Load
    %% anchor P -> CmnAsteroid::AsteroidField::PopulateAsteroids
    %% anchor A -> CmnAsteroid::AsteroidCube::Init
    %% anchor M -> CliAsteroid::DrawNearField
    %% anchor B -> AsteroidBillboardBlock::PlaceRock
```

The comparison uses `[Asteroids] draw_near_field = false` in [decomp_extended.ini](../ini/decomp_extended.md) for the right view. [[CliAsteroid::Tick]] skips the static draw. [[CmnAsteroid::AsteroidField::PopulateAsteroidsInternal]] still creates nearby cubes for the simulation. A ship can hit an invisible crystal with this setting.

## Billboard density and fade distances

```ini
[Field]
cube_size = 300
fill_dist = 1250
empty_cube_frequency = 0.4

[AsteroidBillboards]
count = 800
start_dist = 1000
fade_dist_percent = 0.35
shape = asteroid_ice_block
size = 55, 75
```

At full detail, [[AsteroidBillboardBlock::EnsureRocks]] allocates 800 slots in a sphere ahead of the camera. With `start_dist = 1000`, the sphere starts 1 km ahead and extends to about 5.67 km. `fade_dist_percent` softens its outer edge. [[AsteroidBillboardBlock::PlaceRock]] replaces crystals that leave the sphere as the camera moves. Only a fraction of the 800 slots appear on screen.

A billboard inside that sphere can still be invisible. [[CliAsteroid::ApplyDetail]] hides billboards up to the static mesh cutoff, which depends on `fill_dist`, the detail slider and the decomp's `[Asteroids] distance_scale`. The captures use full detail and the original scale of 1.

| Depth along the camera direction | Original distances | Decomp default, scale 3 |
|---|---:|---:|
| Static cell centres start to fade | 1,100 m | 3,600 m |
| Static cells finish fading and billboards start to appear | 1,250 m | 3,750 m |
| Billboard near fade ends | 1,625 m | 4,125 m |

[[CliAsteroid::DrawNearField]] fades static cells over the last half cube (150 m). Billboards fade in over the next 375 m (`1.25 × cube_size`). Increasing `fill_dist` keeps both fades the same width but leaves less of the sphere visible. If the cutoff passes 5.67 km, no billboards appear with these settings.

:::excerpt AsteroidBillboardBlock::FadeRock
from: if \(depth < m_NearFadeEnd\)
to: return true;
caption: The client multiplies each billboard's existing opacity by its progress through the near fade.
:::

## Omicron Theta nebula outlines

Omicron Theta (`Ew04`) has three green nebulae against an orange sky. In this view the round clouds are Napo on the left and Orinoco on the right. Amarus lies closer to the camera. It spans 40 km along its long axis and overlaps both.

:::frame media/asteroid-fields-and-nebulae/omicron-theta/frame.json
caption: Start at stage 8 with Napo and Orinoco. Step back once to strip the ragged edge off Napo. Advance to stages 9 and 10 to see Amarus fill the gap, then stage 11 for the sun.
recipe: tools/harnesses/fl_probe/field_comparison.py
stage: s08
:::

The orange sky belongs to `[Background]` in `Ew04.ini`. Each `[Nebula]` entry adds a local cloud. [[CNebulaEffect::DrawFillSheets]] stretches the `fill_shape` texture across the zone and tints it with the fog colour. [[CNebulaEffect::DrawExteriorBits]] adds camera-facing patches around that smooth outline.

The three files matching `DATA/SOLAR/NEBULA/Ew04_*_edge_nebula.ini` use the same four patch textures. Their `[Exterior]` settings give each cloud a different edge.

| Nebula | Fill draw | Edge draw | `bit_radius` | Patches prepared | Patches drawn here |
|---|---:|---:|---:|---:|---:|
| Orinoco | 22 | 23 | 6,000 m | 14 | 7 |
| Napo | 24 | 25 | 4,000 m | 24 | 12 |
| Amarus | 26 | 27 | 4,000 m | 22 | 11 |

At full detail, `plane_slices = 3` gives [[CNebulaEffect::Rebuild]] three rings of patches. Orinoco uses `min_bits = 3` on each outer ring and `max_bits = 6` around the middle. Two caps bring the total to `3 + 6 + 3 + 2 = 14`. The renderer skips patches on the far side. Each visible patch is a quad, so draw 23 lists 14 triangles for seven patches.

To give a cloud a finer edge, try Napo's combination of smaller patches and a higher count. Changing `[Clouds] puff_count` affects the view from inside.

## Tau-37 fog and cloud puffs

In Tau-37 (`Ew01`), the Malvinas cloud and the mineable rocks share a centre at `-1789, 0, 17393`. They occupy two ellipsoids. Along the Z axis, the cloud extends 10 km from the centre and the rocks extend 8 km. At 300 m/s it takes about 6.7 seconds to cross the 2 km of fog between the two boundaries. Nearby rocks come into view before you cross the second boundary.

:::media media/asteroid-fields-and-nebulae/cloud.mp4
caption: Tau-37 (Ew01), approaching the Malvinas field at 300 m/s. The first rocks appear about three seconds before the camera crosses the asteroid zone boundary. The label tracks the camera position, calculated from the zone dimensions.
alt: A clear forward view through blue fog into a field of dark rocks in Tau-37.
symbols: [CNebulaEffect::Update, NebulaClouds::DrawClouds]
recipe: tools/harnesses/fl_probe/field_comparison.py
:::

`DATA/SOLAR/NEBULA/Ew01_Malvinas_barrier_cloud.ini` controls visibility inside the zone.

- **Visibility.** `[Fog]` sets `near = 0`, `distance = 1400` and `color = 170, 200, 255`. [[CNebulaEffect::Update]] measures how far the camera has penetrated the boundary along a line from the zone centre. The interior fade reaches full strength 1,400 m inside.
- **Moving patches.** `[Clouds]` requests 15 puffs with a radius of 100 m and a maximum opacity of 0.3. `near_fade_distance = 125, 200` fades the puffs away as they approach the camera.

:::frame media/asteroid-fields-and-nebulae/tau-37/frame.json
caption: Compare stages 3 and 4. The distant rocks are already blue in stage 3. Draw 37 adds the soft patches over them in one blended batch with depth writes off.
recipe: tools/harnesses/fl_probe/field_comparison.py
stage: s04
:::

The Malvinas asteroid file has no `[AsteroidBillboards]` section. Draws 5–26 are static rocks and 27–36 are drifting rocks. To see farther through the field, adjust fog distance first. Reducing `puff_count` removes patches of cloud but leaves the distance fog on the rocks.

### Clearings around bases and jump holes

Check both `[Exclusion Zones]` lists. `Ew01_Malvinas_mineable_asteroids.ini` excludes the jump hole to Bw08 from the rocks. The cloud file omits that exclusion, so the hole remains in fog. Both files list `Zone_Ew01_Malvinas_exclusion_001` and `_002`. The cloud file extends visibility there with `fog_far` values of 5,000 m and 3,000 m respectively.

For a new clearing, define the [zone in the system INI](#/guide/system-anatomy), reference it in the asteroid file to remove rocks, then add a nebula exclusion if the pilot should also see farther. The [Badlands frame breakdown](#/guide/d3d8-to-d3d9-pipeline-rp9) shows how the client draws ships and effects in fog.
