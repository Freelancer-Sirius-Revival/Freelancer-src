---
title: Asteroid field layers, billboard fades and nebula fog
summary: How the client draws the four layers of an asteroid field and a nebula seen from outside and from inside, which keys of the field and nebula files set their counts and distances, and how [Asteroids] distance_scale moves the fade distances. Captures from Tau-31, Omicron Theta and Tau-37.
cover: media/asteroid-fields-and-nebulae/cover.svg
schematic: media/asteroid-fields-and-nebulae/schematic.svg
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
  - CliAsteroid::DrawNearField
  - AsteroidBillboardBlock::FadeRock
  - CNebulaEffect::Rebuild
  - CNebulaEffect::Update
  - NebulaClouds::DrawClouds
---

## Scope

This guide documents how the client draws asteroid fields and nebulae and which keys of the field and nebula files set their counts and distances.

| Part | Code | Data | Example |
|---|---|---|---|
| Layers of an asteroid field | [[CliAsteroid::Tick]] | `[Band]`, `[AsteroidBillboards]`, `[Cube]`, `[DynamicAsteroids]` | Tau-31 (`Bw10`) ice field |
| Static cells and collision objects | [[CmnAsteroid::AsteroidField::Load]], [[CliAsteroid::DrawNearField]], [[CmnAsteroid::AsteroidField::PopulateAsteroids]] | `[Field]`, `[Cube]` | Tau-31 |
| Billboard sphere and near fade | [[AsteroidBillboardBlock::EnsureRocks]], [[AsteroidBillboardBlock::FadeRock]], [[CliAsteroid::ApplyDetail]] | `[AsteroidBillboards]`, `[Field] fill_dist` | Tau-31 |
| Nebula seen from outside | [[CNebulaEffect::DrawFillSheets]], [[CNebulaEffect::Rebuild]], [[CNebulaEffect::DrawExteriorBits]] | `[Exterior]` | Omicron Theta (`Ew04`) |
| Nebula seen from inside | [[CNebulaEffect::Update]], [[NebulaClouds::DrawClouds]] | `[Fog]`, `[Clouds]`, `[Exclusion Zones]` | Malvinas cloud in Tau-37 (`Ew01`) |

Differences from the original:

- `[Asteroids] distance_scale` in [decomp_extended.ini](../ini/decomp_extended.md) multiplies `fill_dist` of every field (default 1). With 3, static cells are drawn and billboards start three times as far from the camera.
- `[Asteroids] draw_near_field = false` skips the draw of the static cells. The collision objects remain.
- [[CliAsteroid::DrawNearField]] culls cells with the horizontal field of view of the current aspect ratio (Hor+). The original uses the 4:3 angle.
- Server and client leave the same static cells empty ([GA-074](../retail_bugs_fixed.md#ga-074)).

## Layers of an asteroid field file

An `[Asteroids]` entry of a system INI pairs a zone with a field file. In `DATA/UNIVERSE/SYSTEMS/BW10/Bw10.ini` the entry pairs `Zone_Bw10_ice_crystals` with `DATA/SOLAR/ASTEROIDS/Bw10_ice_crystal_field.ini`, which defines all four layers. [[CliAsteroid::DrawFarPiece]] draws the band in the far pass. [[CliAsteroid::Tick]] draws the other three layers in the order of the table.

| Draws in the Tau-31 capture | Field section | Draw |
|---|---|---|
| 7–11 | `[Band]` | [[AsteroidBand::DrawPiece]] draws sections of a textured belt around the field with the shape `asteroid_icebelt_04`. |
| 52–53 | `[AsteroidBillboards]` | [[AsteroidBillboardBlock::EmitRock]] emits one triangle per billboard. The first batch writes depth. The second batch blends the fading billboards with depth writes off. |
| 54–102 | `[Cube]` | [[CliAsteroid::DrawCubes]] draws one visible, occupied cell per draw: the merged mesh of all `[Cube]` asteroids. |
| 103–111 | `[DynamicAsteroids]` | [[CliDynamicAsteroid::Draw]] draws one drifting asteroid per draw. Tau-31 has `count = 10`, and nine are drawn in this frame. |

:::frame media/asteroid-fields-and-nebulae/tau-31/frame.json
caption: Captured with distance_scale = 1. Stage 4: draw 52, 466 opaque billboards in one call. Stage 5: draw 53, 165 fading billboards. Stage 6: the static cells, one draw per cell.
recipe: tools/harnesses/fl_probe/field_comparison.py
stage: s04
:::

## Static cells: layout, empty cells and collision objects

### Cell layout from [Cube]

[[CmnAsteroid::AsteroidField::Load]] reads each `asteroid` line of `[Cube]` as a model, three offsets and three rotation angles in degrees. It clamps each offset to -1 to 1 and multiplies it by half of `cube_size`. Every occupied cell contains all `asteroid` lines of the section.

Tau-31 has `cube_size = 300` and six `asteroid` lines. The first line places its crystal 90 m along +X, 30 m along +Y and 30 m along -Z from the cell centre, before the cell rotation:

```ini
[Cube]
asteroid = ice_block_asteroid30, 0.6, 0.2, -0.2, 35, 10, 20
```

[[CmnAsteroid::ComputeCubeOrientation]] decides from the cube ID whether a cell is empty and how it is rotated. [[CmnAsteroid::ComputeCubeID]] computes the ID from the cell position, so a cell has the same content every time it is created.

- A cell is empty with the probability `empty_cube_frequency` of `[Field]` (0.4 in Tau-31). Inside an exclusion zone with its own `empty_cube_frequency`, that value applies.
- An occupied cell is rotated about each axis by one of four angles from `xaxis_rotation`, `yaxis_rotation` and `zaxis_rotation` in `[Cube]`. Without these lines, as in Tau-31, the angles are 0, 90, 180 and 270 degrees.

> **Original bug, fixed in the decomp:** [GA-074](../retail_bugs_fixed.md#ga-074)
>
> The server cuts `empty_cube_frequency` to a whole number, so in multiplayer it has asteroids in cells that the client shows as empty, and ships collide with them.

### Drawn cells and collision objects

Two functions use the cell layout independently:

- [[CliAsteroid::DrawNearField]] draws each occupied cell in the view whose centre is inside the field zone and not removed by an exclusion zone, up to the static cutoff ahead of the camera (next section).
- [[CmnAsteroid::AsteroidField::PopulateAsteroids]] creates the cube records whose asteroid objects take part in collisions ([[CmnAsteroid::AsteroidCube::Init]]): the eight cells around an observer and one cell along its view direction.

```mermaid
flowchart TD
    F["Field file"] --> C["[Cube] offsets and rotations"]
    C --> P["Cells around each observer"]
    P --> A["Asteroid objects for collision"]
    C --> M["Visible cells drawn as meshes"]
    F --> B["Billboards ahead of the camera"]
    %% anchor C -> CmnAsteroid::AsteroidField::Load
    %% anchor P -> CmnAsteroid::AsteroidField::PopulateAsteroids
    %% anchor A -> CmnAsteroid::AsteroidCube::Init
    %% anchor M -> CliAsteroid::DrawNearField
    %% anchor B -> AsteroidBillboardBlock::PlaceRock
```

With `[Asteroids] draw_near_field = false`, [[CliAsteroid::Tick]] skips `DrawNearField`, and [[CmnAsteroid::AsteroidField::PopulateAsteroidsInternal]] still creates the cells, so a ship collides with asteroids that are not drawn.

:::media media/asteroid-fields-and-nebulae/ice.mp4
caption: Tau-31 (Bw10), the same camera path at 240 m/s on both sides. Left: all layers. Right: draw_near_field = false. The large crystal that passes overhead on the left is a static cell and is missing on the right. The distant billboards and the small drifting asteroids are drawn in both views.
alt: A split view of the Tau-31 ice field with the static crystals visible on the left and hidden on the right.
symbols: [CliAsteroid::DrawNearField, AsteroidBillboardBlock::Draw]
recipe: tools/harnesses/fl_probe/field_comparison.py
:::

## Billboard sphere and near fade

### Billboard count and sphere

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

[[AsteroidBillboardBlock::EnsureRocks]] allocates `count` × (0.25 + 0.75 × detail) billboards, where detail is the asteroid detail option from 0 to 1. They are placed in a sphere ahead of the camera. With a = `start_dist` × (0.75 + 0.25 × detail²), the sphere has the radius r = a × tan 35 degrees / (1 - tan 35 degrees) and its centre a + r ahead of the camera, so it spans the depths a to a + 2r.

| Tau-31 at full detail | Value |
|---|---:|
| Billboards | 800 |
| Sphere radius | 2,336 m |
| Sphere centre ahead of the camera | 3,336 m |
| Sphere depth range | 1,000 to 5,671 m |

[[AsteroidBillboardBlock::PlaceRock]] moves a billboard that leaves the sphere to a random point on its surface. [[AsteroidBillboardBlock::FadeRock]] fades billboards near the sphere surface. `fade_dist_percent` sets the width of that fade as a fraction of the radius. Beyond the sphere centre the fade widens with depth.

### Static cutoff and billboard near fade

[[CliAsteroid::ApplyDetail]] computes the static cutoff F = `fill_dist` × (0.65 + 0.35 × detail) × `distance_scale` and passes F and F + 1.25 × `cube_size` to the billboards as near fade planes.

- [[CliAsteroid::DrawNearField]] draws cells whose centre lies up to F ahead of the camera and fades them out over the last half cube before F.
- [[AsteroidBillboardBlock::FadeRock]] hides every billboard nearer than F and fades billboards in between F and F + 1.25 × `cube_size`.

| Depth along the camera direction, Tau-31 at full detail | `distance_scale = 1` (default) | `distance_scale = 3` |
|---|---:|---:|
| Static cells start to fade | 1,100 m | 3,600 m |
| Static cells end, billboards start to fade in | 1,250 m | 3,750 m |
| Billboards fully visible | 1,625 m | 4,125 m |

A larger `fill_dist` keeps both fade widths and hides more of the sphere. When F reaches the far side of the sphere (5,671 m in Tau-31), no billboard is visible.

:::media media/asteroid-fields-and-nebulae/tau31_distance_scale.png
caption: Tau-31 from the camera of the frame capture at full detail. Left: distance_scale = 1, the default, the static cells end at 1,250 m and small billboards fill the distance. Right: distance_scale = 3, the static cells reach 3,750 m and their meshes fill most of the view.
alt: Two views of the Tau-31 ice field from one camera. The right view shows far more asteroid meshes than the left.
symbols: [CliAsteroid::ApplyDetail, CliAsteroid::DrawNearField]
recipe: tools/harnesses/fl_probe/field_comparison.py
:::

The Tau-31 frame capture has 111 draws, 49 of them static cells. With `distance_scale = 3`, the same frame has 924 draws.

:::excerpt AsteroidBillboardBlock::FadeRock
from: if \(depth < m_NearFadeStart\)
to: rock\.Alpha \*= .*;
caption: FadeRock sets the opacity to 0 before the near fade and multiplies it by the progress through the near fade.
:::

## Nebula exterior: fill sheets and edge patches

### Exterior layers in CNebulaEffect

A `[Nebula]` entry of a system INI pairs a zone with a nebula file. The client draws two layers of the nebula while the camera is outside the zone or less than `[Fog] near` + `distance` inside it (inside fade below 1, next section):

- [[CNebulaEffect::DrawFillSheets]] draws two crossing quads through the zone centre, scaled to 1.15 times the zone size, with the `fill_shape` texture tinted in the `[Fog] color`.
- [[CNebulaEffect::DrawExteriorBits]] draws the edge patches as camera-facing quads in one draw, sorted back to front. It skips each patch on the far side of the zone centre from the camera.

[[CNebulaEffect::Rebuild]] creates the edge patches in `plane_slices` rings around the zone and adds one patch at each pole. At full detail, the outer rings have `min_bits` patches and the middle ring `max_bits`, with linear steps between. Each patch has a random shape from the `shape` lines of `[Exterior]`, weighted by `shape_weights`, and a radius based on `bit_radius`.

### Omicron Theta nebulae

Omicron Theta (`Ew04`) has three nebulae. The orange sky is the `[Background] nebulae` model of `Ew04.ini`, not a nebula zone. In the capture, Napo is on the left and Orinoco on the right. Amarus is closer to the camera, spans 40 km along its long axis and overlaps both.

The three files `DATA/SOLAR/NEBULA/Ew04_*_edge_nebula.ini` list the same four `shape` lines and differ in the `[Exterior]` values of the table.

| Nebula | Fill draw | Edge draw | `bit_radius` | `min_bits`, `max_bits` | Patches created | Patches drawn |
|---|---:|---:|---:|---:|---:|---:|
| Orinoco | 22 | 23 | 6,000 m | 3, 6 | 14 | 7 |
| Napo | 24 | 25 | 4,000 m | 5, 12 | 24 | 12 |
| Amarus | 26 | 27 | 4,000 m | 5, 10 | 22 | 11 |

All three files have `plane_slices = 3`, so Orinoco has 3 + 6 + 3 patches in its rings and 2 at the poles, 14 in total. Each drawn patch is a quad of two triangles, so draw 23 has 14 triangles for seven patches. Napo's edge has smaller and more patches than Orinoco's.

:::frame media/asteroid-fields-and-nebulae/omicron-theta/frame.json
caption: Stage 8: Napo (left) and Orinoco (right), each with fill sheets and edge patches. Stage 7: Napo with its fill sheets only. Stages 9 and 10: Amarus, nearer the camera, over both. Stage 11: the sun glow.
recipe: tools/harnesses/fl_probe/field_comparison.py
stage: s08
:::

`[Clouds]` does not change the view from outside the zone: [[CNebulaEffect::Update]] updates the cloud puffs only while the camera is inside the zone or less than 300 m outside it, and their opacity is 0 outside the zone.

## Nebula interior: fog range and cloud puffs

### Fog range in CNebulaEffect::Update

[[CNebulaEffect::Update]] measures the depth d of the camera relative to the zone surface along the line from the zone centre through the camera, and sets the fog range from it:

| Camera | Fog start | Fog end |
|---|---|---|
| Outside the zone, d metres from the surface | d + `near` | d + `near` + `distance` |
| Inside the zone | `near` | `near` + `distance`. Inside a nebula exclusion zone with `fog_far`, the end moves towards `fog_far` with the camera's immersion in that zone. |

The inside fade rises from 0 at the surface to 1 at a depth of `near` + `distance`. The edge patches fade out while it rises from 0.5 to 1. At 1 the client draws neither fill sheets nor edge patches.

:::excerpt CNebulaEffect::UpdateInsideFade
from: const float depth =
to: m_InsideFade = -depth / fogSpan;
caption: UpdateInsideFade computes the depth relative to the zone surface and the inside fade.
:::

[[NebulaClouds::DrawClouds]] draws the `[Clouds]` puffs around the camera as quads in one blended draw with depth writes off. `puff_count` sets their number, `puff_radius` their size and `puff_max_alpha` their opacity. The opacity is 0 outside the zone and rises to `puff_max_alpha` at an inside fade of 0.1. `near_fade_distance = a, b` hides a puff nearer than a along the camera direction and fades it in between a and b.

The [Badlands frame breakdown](#/guide/frame-draw-order?section=fog-and-asteroids-in-the-badlands) shows how the client draws ships and effects in fog.

### Malvinas cloud in Tau-37

In Tau-37 (`Ew01`), `Zone_Ew01_Malvinas_cloud` and `Zone_Ew01_Malvinas_asteroids` are ellipsoids with the same centre, `-1789, 0, 17393`. The cloud has the semi-axes 20, 10 and 10 km and the asteroid zone 18, 8 and 8 km, so along each axis the cloud surface is 2 km beyond the asteroid zone surface. `DrawNearField` draws cells whose centre is inside the asteroid zone, so the first rocks are visible before the camera crosses the asteroid zone surface.

:::media media/asteroid-fields-and-nebulae/cloud.mp4
caption: Tau-37 (Ew01), camera moving at 300 m/s into the Malvinas field. The label changes to "Inside asteroid zone" at the time calculated from the zone dimensions. The first rocks appear about three seconds earlier.
alt: A clear forward view through blue fog into a field of dark rocks in Tau-37.
symbols: [CNebulaEffect::Update, NebulaClouds::DrawClouds]
recipe: tools/harnesses/fl_probe/field_comparison.py
:::

`DATA/SOLAR/NEBULA/Ew01_Malvinas_barrier_cloud.ini`:

| Section | Keys | Effect |
|---|---|---|
| `[Fog]` | `near = 0`, `distance = 1400`, `color = 170, 200, 255` | Inside the cloud the fog ends 1,400 m from the camera. The inside fade reaches 1 at a depth of 1,400 m. |
| `[Clouds]` | `puff_count = 15`, `puff_radius = 100`, `puff_max_alpha = 0.3`, `near_fade_distance = 125, 200` | 15 puffs of 100 m radius, at most 30% opaque, hidden nearer than 125 m and faded in up to 200 m. |

`Ew01_Malvinas_mineable_asteroids.ini` has no `[AsteroidBillboards]` section. In the capture, draws 5–26 are static cells, 27–36 drifting asteroids and 37 the cloud puffs. `[Fog] distance` sets how far the camera sees through the field. `puff_count` changes only the number of puffs, not the fog on the rocks.

:::frame media/asteroid-fields-and-nebulae/tau-37/frame.json
caption: Stage 3: static cells and drifting asteroids, the distant ones already fogged blue. Stage 4: draw 37 adds the cloud puffs in one blended draw with depth writes off.
recipe: tools/harnesses/fl_probe/field_comparison.py
stage: s04
:::

### Exclusion zones in asteroid and nebula files

An asteroid field file and a nebula file each list their exclusion zones in `[Exclusion Zones]`, independently of each other. An `exclusion` line in a field file removes the static cells whose centre is inside the zone. With `empty_cube_frequency` after the line, the zone sets the probability of an empty cell instead. `exclude_billboards` and `exclude_dynamic_asteroids` after the line also remove billboards and dynamic asteroids. An `exclusion` line in a nebula file with `fog_far` moves the fog end towards `fog_far` inside the zone.

| Zone | `Ew01_Malvinas_mineable_asteroids.ini` | `Ew01_Malvinas_barrier_cloud.ini` |
|---|---|---|
| `Zone_Ew01_to_Bw08_hole` | listed | not listed: the jump hole is in the normal fog of the cloud |
| `Zone_Ew01_Malvinas_exclusion_001` | listed | `fog_far = 5000` |
| `Zone_Ew01_Malvinas_exclusion_002` | listed | `fog_far = 3000` |

A clearing in an asteroid field inside a nebula needs a [zone in the system INI](#/guide/system-anatomy), an `exclusion` line for it in the field file, and, for a longer view in the clearing, an `exclusion` line with `fog_far` in the nebula file.

> **Original bug, fixed in the decomp:** [CB-177](../retail_bugs_fixed.md#cb-177)
>
> The shell of a nebula exclusion zone without `exclusion_tint` is black, so it cannot be seen. The decomp draws it untinted, which gives faint whitish wisps in the exclusion zones of five nebulae in Ku02 and Ku04.
