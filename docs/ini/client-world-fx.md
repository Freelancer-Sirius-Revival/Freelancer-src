# Client world, space and FX configuration (system file, star, asteroid, nebula)

This page documents the keys the client reads from a system INI file (background, music, lighting, client half of `[Object]`), from `solar\StarArch.ini` and from the asteroid field and nebula files that a system file names. See [visual effects](client-world-fx-effects.md) for jump sequences, light animations and fuses, and [client archetype keys](client-world-fx-archetypes.md) for `ICliObj::Read` and `[LOD]`.

**File locations.** In `universe.ini`, each `[system]` block specifies its system INI with `file =`. `Universe::GetFilename` resolves it relative to the directory of `universe.ini` (see [world-data.md](world-data.md) and [systems-and-bases.md](systems-and-bases.md)). The client opens it when the player enters a system (`StarSysEnter`, [StarSys.cpp](../../src/Freelancer/Client/Space/Environment/StarSys.cpp)).

`[Asteroids] file`, `[Nebula] file` and `[Object] ring` accept absolute paths or paths relative to the [Data directory](freelancer-ini.md). For `[TexturePanels] file` use a relative path because `GetFullFilename` always prepends that directory. The star file has a fixed path, `solar\StarArch.ini`.

## Notation

See [common types](parsers.md#conventions-used-in-the-other-pages). `byte` is a float without its fraction, of which only the low 8 bits are kept, so 300 becomes 44 and -1 becomes 255.

## 1. System file: client reader (`StarSysLoadINI`)

The code is in [StarSys.cpp](../../src/Freelancer/Client/Space/Environment/StarSys.cpp). Two passes run on the same file:

1. `PreloadSystemObjectArchetypes` reads only `[Object]` / `archetype =` and pins every named solar archetype until the load finishes.
2. `StarSysLoadINI` processes the sections below in file order. Other loaders handle [zones](world-data.md), [encounters](ai-and-encounters.md) and [system connections](systems-and-bases.md).

If the file cannot be opened the client logs the warning "unknown system (%s)" and goes on without reading anything. Every occurrence of a repeatable section (`[Object]`, `[LightSource]`, `[Asteroids]`, `[Nebula]`, `[Archetype]`, `[TexturePanels]`) is processed. Unknown keys inside a recognised section are ignored without a message except where noted.

### 1.1 `[SystemInfo]` (alias `[System]`)

Both header spellings run the same code.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `space_color` | byte x3 (`float[0..2]`) | `0, 0, 64` | Background colour of space: red, green, blue, 0 to 255. |
| `space_farclip` | float | 41000 (`[Space] default_draw_range` + 1000) | Draw distance in space, in metres: objects are drawn up to 1,000 m less than this value. Minimum 1,000. |

The same section is also parsed by Common and Content (see [world-data.md](world-data.md)).

### 1.2 `[Music]`

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `space` | id (`str`) | 0 | Nickname of the music track for ordinary flight. |
| `danger` | id (`str`) | 0 (silence) | Music while a hostile object is on the scanner of the player's ship and no battle music plays. The scanner is checked every 2 seconds. |
| `battle` | id (`str`) | 0 (silence) | Track played when the player damages a hostile object, a hostile object damages the player, or the player targets a hostile object. It plays for at least [`MUSIC_CROSS_FADE_DELAY`](goods-loadouts-constants.md#constants) seconds (default 30) after the last such event. |
| `explore` | (value unused) | - | No effect. Use `space`, `danger` or `battle`. It logs the warning "explore music is obsolete in system file %s, valid types are space, danger and battle". |

The three ids are zeroed each time a system is entered and are given to the music state machine; a scripted override takes precedence, and a zone with a `music` key (zone property mask 0x400000) at the player's position replaces the `space` track. The nicknames are sound-archetype nicknames (see [client-audio-misc.md](client-audio-misc.md)); their existence is not checked at load time.

### 1.3 `[Archetype]` (preload list)

Pins archetypes and sounds so they are resident before the player arrives. The section is repeatable and every key may repeat; each occurrence adds one entry. Entries are released again when the system is left (`ReleaseSystemPreloads`).

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `snd` | id (`str`) | - | Sound to preload: its nickname. |
| `voice` | id (`str[0]`), id (`str[1]`) | - | Voice line to preload: `voice = <voice nickname>, <message nickname>`. An unknown voice logs "Voice %s is invalid". An unknown message logs "Voice message %s is invalid for voice %s". |
| `ship` | id (`str`) | - | Ship archetype to preload: its nickname. |
| `equipment` | id (`str`) | - | Equipment archetype to preload: its nickname. |
| `simple` | id (`str`) | - | Simple archetype (explosion or debris) to preload: its nickname. |
| `solar` | id (`str`) | - | Solar archetype to preload: its nickname. |
| `asteroid` | id (`str`) | - | Asteroid archetype to preload: its nickname. |

Any other key logs the warning "unknown (or old-style) preload archetype (<line>)". A name that is not a known archetype of that kind logs "Failed to preload archetype". Names are looked up in what the archetype files have already loaded ([archetypes-and-equipment.md](archetypes-and-equipment.md)).

### 1.4 `[Ambient]`

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `color` | byte x3 (`float[0..2]`) | `0, 0, 0` | Ambient light of the system: red, green, blue, 0 to 255. The player's ambient setting is added, up to 255. |

### 1.5 `[Background]` (star sphere meshes)

At the start of each `[Background]` section all three layer names are reset to the empty string, so a section replaces the previous one completely. Each value is the name of a mesh (model archetype) loaded as a star sphere layer; a name that cannot be loaded logs the error "couldnt create starsphere %s" when the layer is first needed.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nebulae` | str (whole value) | empty | Model of the nebulae in the background of the system. |
| `basic_stars` | str (whole value) | empty | Model with the basic stars in the background of the system. |
| `complex_stars` | str (whole value) | empty | Model with the complex stars in the background of the system. |
| `file` | str (whole value) | empty | Another name of `complex_stars`. If both are set, the later key counts. |

The [star sphere detail setting](../../src/Freelancer/Client/Space/Environment/StarSys.cpp) selects the visible layers.

| Detail | Visible layers |
|---|---|
| Up to 0.001 | None |
| Above 0.001 through 0.5 | Nebulae |
| Above 0.5 through 0.75 | Basic stars and nebulae |
| Above 0.75 | Complex stars and nebulae |

The renderer draws basic stars first, then complex stars, then nebulae. When the game option `GAME_OPT_BACKGROUND_GROUP` or `GAME_OPT_STARS` is 0, `StarSphereDraw` draws no layer.

### 1.6 `[Dust]`

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `spacedust` | str (whole value) | empty | Space dust effect of the whole system. `spacedust` of a zone sets it for that zone ([world-data.md](world-data.md)). |

### 1.7 `[LightSource]`

Each `[LightSource]` section creates one game light, reads its keys with `CEngineLight::ReadValue` ([EngineLight.cpp](../../src/Freelancer/Client/Common/Graphics/EngineLight.cpp)) and then enables the light. Positional numbers are read with `atof` (`ValueNum`), so hexadecimal and base-N forms that `GetValueFloat` accepts are **not** understood here.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `type` | enum, one word | none (-1) | Type of light: `AMBIENT`, `POINT`, `CONE` or `DIRECTIONAL`. Upper and lower case do not matter. Do not use `CONE`, because no key sets its angle, which stays 0. Any other word logs "invalid [LightSource] type = '%s'". Write `type` before `pos` and `direction`, because they work differently for each type. |
| `pos` | number x3 | `0, 0, 0` | Position of the light. For a `DIRECTIONAL` light it matters only with a curve. |
| `range` | number | 0 | Range of the light in metres. A point or cone light does not light anything farther away. |
| `color` | number x3 | `1, 1, 1` | Colour of the light: red, green, blue. Clamped to `0..255`. |
| `attenuation` | number x3 | `0, 1, 0` | How the light gets weaker with distance: values a0, a1, a2. At distance d, the brightness is divided by a0 + a1*d + a2*d^2. |
| `direction` | number x3 | none | Direction in which the light shines. The length does not matter, but `0, 0, 0` is ignored and logged. A `POINT` light does not use it. |
| `ambient_curve` | str (whole value) | none | Brightness of an `AMBIENT` light over distance: name of a graph from `igraph.ini` (`[Data] igraph`). An unknown name shows a message box "Error: unknown graph name". |
| `atten_curve` | graph name (`str[0]`), optional type (`str[1]`) | none | Brightness of the light over distance, from 0 to `range`: `atten_curve = <graph>[, <type>]`. `<type>` is optional and sets `type` too. For an `AMBIENT` light this is the same as `ambient_curve`. An unknown graph shows a message box. |
| `color_curve` | graph name (`str[0]`), number (`[1]`) | none | Colour of the light over time: `color_curve = <graph>, <period seconds>`. The colour of the graph is multiplied by the colour of the light and starts again after each period. An unknown graph shows a message box. |

Graph names are defined by `[IGraph]` sections of `igraph.ini` (see [client-audio-misc.md](client-audio-misc.md#8-graph-library-igraph)).

### 1.8 `[Object]` (client half)

The client reads the visual keys `ring`, `burn_color`, `dock_script`, `jump_effect` and `star` of an object. [`[Object]`](world-data.md#25-object) describes all keys of the section.

### 1.9 `[TexturePanels]`

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `file` | str (whole value) | - | Shape-library INI (`[Texture]`/`[Shape]` records) added to the system's shape database. Repeatable; resolved with `GetFullFilename`. Format: [client-audio-misc.md](client-audio-misc.md#5-shape-databases-texture-and-shape). |

### 1.10 `[Asteroids]`

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `file` | str (whole value), max 255 chars | empty | INI file of the asteroid field. The path is relative to the Data directory. |
| `zone` | str (whole value), max 63 chars | empty | Nickname of the zone in this system that the field fills. Write one `[Asteroids]` section per field, because only the last `file` and `zone` of a section count. |

A zone that does not exist logs the error "AsteroidField (%s) linked to missing Zone (%s)" and the field is not loaded. The server and Common read the same section ([server.md](server.md), [world-data.md](world-data.md)).

### 1.11 `[Nebula]`

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `file` | str (whole value), max 255 chars | - | INI file of the nebula. The path is relative to the Data directory. If the key is repeated, the last one counts. A section without `file` has no effect. |
| `zone` | str (whole value), max 63 chars | empty | Nickname of the zone that the nebula fills. If the key is repeated, the last one counts. If the system has no such zone, the nebula is left out and an error is logged. |

Example (synthetic):

```ini
[Asteroids]
file = solar\asteroids\demo_field.ini
zone = Zone_Demo_field

[Nebula]
file = solar\nebula\demo_nebula.ini
zone = Zone_Demo_nebula
```

## 2. Star archetypes: `solar\StarArch.ini`

An object gets a visible star when its `[Object]` has `star = <nickname>` (section 1.8). The client loads `solar\StarArch.ini` as a shape library at the start of every space entry (`LoadSolarStarArchINI`, [StarSphere.cpp](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp)); the same file also holds the `[star]`, `[star_glow]`, `[lens_glow]`, `[lens_flare]` and `[spines]` records described here, read by `CStarSphere::Load`. Shape names used below are `[Shape]` names of that same file (format in [client-audio-misc.md](client-audio-misc.md#5-shape-databases-texture-and-shape)).

**Put `nickname` first in all five record types.** For each section of the requested type, the reader compares only the first `nickname`, ignoring case. It applies the keys after the first matching nickname, skips earlier keys and ignores later definitions. Missing records or files produce no warning.

### 2.1 `[star]`

Selected by the `star =` nickname of the object.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | str (whole value) | - | Nickname of the star. `star` of an `[Object]` names it. |
| `radius` | float | 1000 | Radius of the star in metres. |
| `star_glow` | str (whole value) | built-in glow | Outer glow of the star: nickname of a `[star_glow]` block. If the key is repeated, the first one with a known nickname counts. |
| `star_center` | str (whole value) | none | Bright centre of the star: nickname of a `[star_glow]` block. If the key is repeated, the last one counts. If its nickname is unknown, the star has no centre. |
| `lens_glow` | str (whole value) | built-in body | Corona of the star: nickname of a `[lens_glow]` block. If the key is repeated, the first one with a known nickname counts. |
| `lens_flare` | str (whole value) | empty flare | Lens flare of the star: nickname of a `[lens_flare]` block. If the key is repeated, the first one with a known nickname counts. |
| `spines` | str (whole value) | empty | Spines (rays) of the star: nickname of a `[spines]` block. If the key is repeated, the first one with a known nickname counts. |
| `intensity_fade_in` | float | 1.0 | Seconds in which the lens flare and the spines come back when nothing covers the star any more. `0`: at once. |
| `intensity_fade_out` | float | 1.0 | Seconds in which the lens flare and the spines fade when an object covers the star. `0`: at once. |
| `zone_occlusion_fade_in` | float | 2.0 | Seconds in which the glare of the star comes back after a nebula, an asteroid field or a trade lane has hidden it. `0`: at once. Original: always 2 seconds, because it stores this value as `intensity_fade_in` (CB-025 in [retail_bugs_fixed.md](../retail_bugs_fixed.md)). |
| `zone_occlusion_fade_out` | float | 2.0 | Seconds in which the glare of the star fades when a nebula, an asteroid field or a trade lane hides it. `0`: at once. Original: always 2 seconds. |

### 2.2 `[star_glow]`

Used for both `star_glow` and `star_center`. Colours are plain floats (0..1), not 0..255.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | str (whole value) | - | Nickname of this block. `star_glow` and `star_center` of a `[star]` name it. |
| `shape` | str (whole value), max 31 chars | empty | Texture of the glow: name of a shape in `solar\StarArch.ini`. |
| `scale` | float | 1.0 | Size multiplier (times the star radius). |
| `inner_color` | float x3 | `1, 1, 1` | Colour at the centre of the billboard. |
| `outer_color` | float x3 | `1, 1, 1` | Colour at the rim. |
| `alpha` | float | 1.0 | No effect. Alpha is 1. Inside a nebula, `[NebulaLight] sun_burnthrough_intensity` sets it. |

### 2.3 `[lens_glow]`

[StarSphere.cpp](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp). After the block is read, the blended colour is recomputed from `inner_color`, `outer_color` and `interior_tween` and the corona geometry is rebuilt.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | str (whole value) | - | Nickname of this block. `lens_glow` of a `[star]` names it. |
| `shape` | str (whole value), max 31 chars | empty | Texture of the corona around the star: name of a shape in `solar\StarArch.ini`. It brightens what is behind it. An unknown name logs a warning, and no corona is drawn. |
| `radius_scale` | float | 2.0 | Size of the corona relative to the star on the screen. |
| `inner_color` | float x3 | `1, 1, 1` | Colour of the corona at its centre: red, green, blue, 0 to 1. `interior_tween` sets how it changes to `outer_color`. |
| `outer_color` | float x3 | `1, 1, 1` | Colour of the corona at its rim: red, green, blue, 0 to 1. |
| `glow_fade_in_seconds` | float | 0.25 | Seconds in which a part of the corona comes back when nothing covers it any more. |
| `glow_fade_out_seconds` | float | 0.25 | Seconds in which a part of the corona fades out when an object covers it. |
| `interior_tween` | float | 0.5 | Position and colour of a ring between the centre and the rim of the corona. `0.5`: ring lies halfway and has an even mix of `inner_color` and `outer_color`. Higher values move it, and its colour, towards the rim. The value is not checked. |
| `interior_ray_tween` | float | 1.0 | Factor for the distance from the centre at which the game tests if the inner ring of the corona is covered. `1.0`: at the ring itself. Used from detail level 3. The value is not checked. |
| `max_LOD` | float, converted to unsigned | 5 | Highest corona detail level; the active level is also lowered by the `SunEffect` performance setting. A negative value counts as 0. |

### 2.4 `[lens_flare]`

[StarSphere.cpp](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp).

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | str (whole value) | - | Nickname of this block. `lens_flare` of a `[star]` names it. |
| `bead` | float x6 | - | One bead of the flare. Repeatable. Value 0: position on the line from the star (0) through the screen centre. Value 1: half the size of the bead, relative to the star's radius on the screen. Values 2 to 4: red, green, blue, 0 to 1. Value 5: alpha, 0 to 1. |
| `min_radius` | float | 5.0 | Smallest star radius on the screen, in pixels, for the size of the beads. Beads of a distant star do not get smaller than this radius gives. |
| `max_radius` | float | 800 | Largest star radius on the screen, in pixels, for the size of the beads. The beads stop growing when the star comes closer. If `max_radius` is below `min_radius`, only `max_radius` counts. |
| `shape` | str (whole value), max 31 chars | empty | Texture of the beads: name of a shape in `solar\StarArch.ini`. |

### 2.5 `[spines]`

[StarSphere.cpp](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp).

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | str (whole value) | - | Nickname of this block. `spines` of a `[star]` names it. |
| `radius_scale` | float | 1.0 | Factor for the length and width of every `spine`. |
| `shape` | str (whole value), max 31 chars | empty | Texture of the spines: name of a shape in `solar\StarArch.ini`. |
| `min_radius` | float | 1.0 | Smallest star radius on the screen, in pixels, for the length and width of the spines. |
| `max_radius` | float | 1000 | Largest star radius on the screen, in pixels, for the length and width of the spines. The spines stop growing when the star comes closer. If `max_radius` is below `min_radius`, only `max_radius` counts. |
| `spine` | float x9 | - | One spine. Repeatable; spines are spread evenly in a circle, in file order. Values 0 and 1: length and width, relative to the star's radius on the screen. Values 2 to 4: red, green, blue at the star, 0 to 1. Values 5 to 7: the same at the tip. Value 8: alpha, 0 to 1. |

Example (synthetic):

```ini
[star]
nickname = demo_star
radius = 2500
star_glow = demo_glow
lens_glow = demo_corona
intensity_fade_in = 1.5

[star_glow]
nickname = demo_glow
shape = demo_glow_shape
scale = 4
inner_color = 1, 0.9, 0.6
outer_color = 1, 0.5, 0.2
```

## 3. Asteroid field files (`[Asteroids] file =`)

The [client](../../src/Freelancer/Client/Space/Environment/CliAsteroid.cpp) reads visual settings. The [server](server.md#asteroid-fields-on-the-server) reads `cube_size`, `fill_dist` and `empty_cube_frequency` from `[Field]`. Both use [`AsteroidField::Load`](../../src/Game/Common/Objects/AsteroidField.cpp) for the [shared sections](archetypes-ships-solars-asteroids.md) `[Cube]`, `[Exclusion Zones]` and `[LootableZone]`.

**Section order matters.**

* Put `[TexturePanels]` before any band or billboard that uses its shapes. Shape names resolve immediately.
* Put `[Field]` before `[Band]` and `[AsteroidBillboards]` so both receive its tint. Exclusion bands receive the final tint after loading.
* A missing file leaves the field registered and logs `asteroid field ini file (%s) could not be opened`. A field without a zone logs `Asteroid field (%s) must be hooked up to a zone`.
* No program reads the section `[properties]` of the original's files.
* Integer conversions truncate towards zero.

### 3.1 `[TexturePanels]`

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `file` | str (whole value) | - | Shape library whose shapes this field can use: path of an INI file, relative to the Data directory. Repeatable. |

### 3.2 `[Field]`

`ParseFieldSection` in [CliAsteroid.cpp](../../src/Freelancer/Client/Space/Environment/CliAsteroid.cpp).

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `cube_size` | float, truncated to int | 250 | Edge length in metres of the cubes that make up the field. |
| `fill_dist` | float, truncated to int | 1200 | Distance in metres around the camera in which static asteroids are drawn. Asteroid detail option scales it. |
| `LOD` | float, truncated to int | 0 | Fixed level of detail of asteroid models. `0`: most detailed. A value above the last level of a model selects its last level. |
| `tint_field` | float x3 (0..255) | `1, 1, 1` (after /255) | Sets both `diffuse_color` and `ambient_color`, 0 to 255 per channel. If one of these keys follows later, it replaces its part. |
| `diffuse_color` | float x3 (0..255) | `1, 1, 1` | Diffuse tint of asteroids. If `tint_field` is also set, the later key counts. |
| `ambient_color` | float x3 (0..255) | `1, 1, 1` | Ambient tint of asteroids. If `tint_field` is also set, the later key counts. |
| `ambient_increase` | float x3, truncated to bytes | `0, 0, 0` | Extra ambient light on asteroids and bands, 0 to 255 per channel. |
| `empty_cube_frequency` | float | 0 | Fraction of cubes left empty. [Server](server.md#asteroid-fields-on-the-server) uses the same fraction in multiplayer. |
| `max_alpha` | float | 1.0 | Largest alpha of asteroids, 0 to 1. Fading with distance lowers it. The value is not checked. |
| `test_asteroid_placement` | presence only | off | For tests: with this key, static asteroids of the field are not drawn. Its value is ignored. |
| `contains_fog_zone` | presence only | off | For a field inside a nebula: while the camera is in the nebula, its ambient light also applies to the asteroids. The value of this key is ignored. |

### 3.3 `[Band]` and `[ExclusionBand]`

A band is a ring of "spoke" meshes around the zone. `[Band]` (at most one is meaningful; a later one re-parses into the same band) belongs to the field's own zone; each `[ExclusionBand]` creates an additional band and takes the zone named by its `zone` key. Both use the same value parser (`AsteroidBand::ParseINI`).

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `shape` | str (whole value) | none | Texture of the band: name of a shape in the shape library of the field. An unknown name logs a warning, and the band has no texture of its own. |
| `texture_aspect` | float | 1.0 (the stored value is the key times 1.15) | Width of one repeat of the texture along the ring, relative to `height`. Larger values stretch the texture and give the ring fewer points. The game multiplies the value by 1.15. |
| `height` | float | 1000 | Height of the band in metres. The `fade` distances are multiples of it. |
| `offset_dist` | float | 0 | Ring radius as a distance: the ring lies this many metres inside the edge of the zone. If `offset_percent` is also set, the later key counts. |
| `offset_percent` | float | - | Ring radius as a factor of the zone size. `1.0`: edge of the zone. If `offset_dist` is also set, the later key counts. |
| `color_shift` | float x3 | `1, 1, 1` | Red, green and blue factors that the band applies to `diffuse_color` and `ambient_color` of `[Field]`. Products are capped at 1. |
| `fade` | float x4 | `1500, 2500, 100000, 130000` | Four distances a, b, c, d from the camera, as multiples of `height`. The band fades in between a and b and fades out between c and d. It is invisible nearer than a and beyond d. Write the values in ascending order; they are not checked. |
| `vert_increase` | float, truncated to int | 1 | Number of ring points per repeat of the texture. Higher values make the ring rounder. Minimum 1. |
| `render_parts` | float, truncated to int | 1 | Number of parts into which the ring is split for drawing. Minimum 1, maximum half the number of ring points. |
| `cull_mode` | float, truncated to int | 0 | Sides of the band mesh that are not drawn: 0 none, 1 the back, 2 the front. |
| `ambient_intensity` | float | 1.0 | Brightness factor for ambient light on the band. Directional lights are not affected. The resulting colour is capped at 1 per channel. The value is not checked. |
| `zone` (`[ExclusionBand]` only) | str (whole value) | field zone | `[ExclusionBand]`: nickname of the exclusion zone that the band surrounds. If the key is repeated, the last valid zone counts. An unknown zone logs "Exband (exclusion zone band) linked to missing Zone (%s)". |

### 3.4 `[AsteroidBillboards]`

Distant billboard rocks (`AsteroidBillboardBlock::ParseINI`). Read once; a later section re-parses into the same block.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `shape` | str (whole value) | none | Texture of the billboards: name of a shape in the shape library of the field. |
| `count` | float, truncated to int | 100 | Number of billboard rocks. An exclusion zone with a larger `billboard_count` gets more rocks inside; the rest of the field does not change. |
| `size` | float x2 | 500 / 100 | Minimum and maximum rock size. The order of the two values does not matter. |
| `start_dist` | float | 1500 | Distance in metres from the camera to the nearest billboards. They fill a sphere ahead of the camera, which grows with this value: `1500` gives a sphere from 1,500 m to about 8,500 m. Lowest asteroid detail reduces the distance to 75%. The value must be above 0. |
| `fade_dist_percent` | float | 0.3 | Width of the soft edge of the billboard sphere, as a fraction of its radius. Billboards in this edge fade out towards the surface. The edge gets wider in the far half of the sphere. Clamped to `0..1`. |
| `ambient_intensity` | float | 1.0 | Brightness factor for ambient light on the billboards. Directional lights are not affected. The value is not checked. |
| `color_shift` | float x3 | `1, 1, 1` | Red, green and blue factors that the billboards apply to `diffuse_color` of `[Field]`. They also change the ambient light on the billboards. |

### 3.5 `[DynamicAsteroids]`

Moving asteroids that are spawned around the camera (`CliDynamicAsteroid::ParseINI` in [CliDynamicAsteroidGameobj.cpp](../../src/Freelancer/Client/Space/Environment/CliDynamicAsteroidGameobj.cpp)). Each section creates one manager. The tint of the enclosing field is applied to it after parsing.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `asteroid` | str[0] | none | Nickname of a `[DynamicAsteroid]` archetype ([archetypes-ships-solars-asteroids.md](archetypes-ships-solars-asteroids.md)). An unknown nickname logs the warning "dynamic asteroid archetype (%s) not found", and no asteroids appear. |
| `count` | float, truncated to int | 10 | Number of asteroids that exist at the same time. Asteroid detail option scales it by 0.5 to 1. |
| `placement_radius` | float | 150 | Radius in metres of the area in which asteroids appear. Its centre is 0.7 times this distance ahead of the camera. |
| `max_velocity` | float | 50 | Largest speed in m/s along each world axis. Each asteroid gets a random speed when it is placed; low speeds are more frequent. Total speed can reach about 1.73 times this value. |
| `max_angular_velocity` | float | 5 | Largest spin about each axis of the asteroid, in radians per second. Each asteroid gets a random spin when it is placed. |
| `color_shift` | float x3 | `1, 1, 1` | Red, green and blue factors that these asteroids apply to `diffuse_color` and `ambient_color` of the field. Products are capped at 1. |
| `zone` | str (whole value) | field zone | Nickname of the zone in which asteroids appear. If the key is repeated, the last valid zone counts. An unknown zone logs "DynamicAsteroids, linked to missing Zone (%s)". Without a valid zone, asteroids appear in the zone of the field. |
| `placement_offset` | float | - | No effect. The original's files contain this key, but the game does not read it. |

Example (synthetic):

```ini
[TexturePanels]
file = solar\asteroids\demo_shapes.ini

[Field]
cube_size = 400
fill_dist = 2000
tint_field = 200, 190, 180

[AsteroidBillboards]
shape = demo_rock
count = 150
size = 300, 800
```

## 4. Nebula files (`[Nebula] file =`)

**Put `[TexturePanels]` before `[Exterior]` and `[Clouds]`.** [`CNebulaEffect::Load`](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp) applies sections in file order and looks up each shape immediately. If the file cannot be read, the client logs `unable to open nebula file %s` and creates the nebula with default settings.

* Colours use `0..255` values divided by 255 unless stated otherwise.
* Switches truncate to integers before the client tests for a non-zero value. For example, `0.5` leaves a switch off.
* The loader ignores all keys in `[ObjectFog]`. No code reads the `[properties]` section (stock `flag = nebula`) or the `[Fog]` key `fog_enabled` of the stock files.

| Section | Purpose |
|---|---|
| `[TexturePanels]` | Shape libraries for the nebula. |
| `[Exterior]` | Cloud sprites that form the nebula's outer surface. |
| `[Clouds]` | One cloud layer of puff sprites inside the nebula (repeatable; each creates a layer). |
| `[Fog]` | Fog parameters inside the nebula. |
| `[Lightning]`, `[BackgroundLightning]`, `[DynamicLightning]` | Lightning: `[BackgroundLightning]` flashes the sky colour, `[DynamicLightning]` flashes a directional light, `[Lightning]` draws nothing. |
| `[NebulaLight]` | Ambient light and sun burn-through. |
| `[Exclusion Zones]` | Zones inside the nebula without cloud puffs, with their own fog end and an optional shell mesh. |

### 4.1 `[TexturePanels]`

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `file` | str (whole value) | - | Shape-library INI, path relative to the Data directory (`GetFullFilename`). Repeatable. `[Exterior]` and `[Clouds]` look up their shape names in all files read so far. |

### 4.2 `[Exterior]`

`ParseExteriorSection`. Defaults are those set when the nebula is created (`CNebulaEffect::CNebulaEffect`, `Load`).

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `bit_radius` | float | 0 (no bits are drawn) | Size of the cloud pictures around the nebula ("exterior bits"): half their width in metres. Without this key none are drawn. Lowest Nebula detail makes them about 30% smaller. A picture fades out when the camera is nearer than its half-width. `move_bit_percent` is a multiple of this value. |
| `color` | float x3 (/255) | 255, 255, 255 | Colour that multiplies the texture of the exterior bits. `fill_shape` uses `[Fog] color` instead. |
| `shape` | str (whole value) | - | Shape for the exterior bits. Repeatable, at most eight; further keys are ignored. All shapes must be in the same texture as the first one, because only that texture is used. If a shape does not exist, or without this key, the nebula has no exterior bits. |
| `shape_weights` | float, one parameter per shape read so far | all 1.0 | How often each shape is used, relative to the others. One value per `shape` key, in the same order. Write it after the `shape` keys. |
| `fill_shape` | str (whole value) | none | Texture that fills the nebula when seen from outside, coloured with `[Fog] color`. It is drawn on two crossed sheets through the zone centre, slightly larger than the zone. Each sheet turns to the camera and fades out when seen along its axis. Fully inside the nebula they are not drawn. Without this key, or with an unknown name, there are no sheets. |
| `plane_slices` | float, truncated to int | 1 | Number of rings of exterior bits between the two poles of the zone. One more bit is at each pole. `0` or less: no bits. |
| `min_bits` | float, truncated to int | 4 | Number of bits in the first and last ring. Towards the middle ring the number rises evenly to `max_bits`. Lowest Nebula detail reduces both numbers to 35%. |
| `max_bits` | float, truncated to int | 8 | Number of bits in the middle ring, and in the only ring when `plane_slices` is 1. |
| `bit_radius_random_variation` | float | 0 | Random size variation of the exterior bits. `0.2`: half-width is 80% to 120% of `bit_radius`. Clamped to `0..0.9999`. |
| `equator_bias` | float | stored 0 (equivalent to `equator_bias = 1`) | Moves the rings of exterior bits towards the equator of the zone. `0`: rings are spread from pole to pole. `1`: all rings lie on the equator, as without this key. The value is not checked. |
| `move_bit_percent` | float | 0.75 | Moves the exterior bits from the zone surface towards the zone centre, as a multiple of `bit_radius`. The value is not checked. |
| `opacity` | float | 0.75 | Alpha of the exterior bits, 0 to 1. Lowest Nebula detail halves it. The bits fade out while the camera goes from 50% to 100% of the depth `near + distance` of `[Fog]`. |

### 4.3 `[Clouds]`

`NebulaClouds::ParseINI`. All defaults are re-applied at the start of every `[Clouds]` section.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `puff_count` | float, truncated to int | 0 | Number of cloud puffs in this layer. Lowest Nebula detail halves it. Near the surface of the nebula fewer puffs are visible: all of them appear from 30% of the depth `near + distance` of `[Fog]`. |
| `puff_radius` | float | 50 | Half the width of a puff in metres. Each puff has 0.8 to 1.2 times this size. Lowest Nebula detail makes puffs about 30% smaller. The value also enlarges the area with puffs (see `max_distance`). |
| `puff_colora`, `puff_colorb` | float x3 (/255) | `1, 1, 1` | Two colours of the puffs: each puff has a random colour between them. **Only the order in the file counts**, not the letter: the first key gives colour 1, the second gives colour 2, further ones are ignored. With one key, all puffs have this colour. |
| `puff_shape` | str (whole value) | - | Shape for puffs. Repeatable, at most eight; further keys are ignored. All shapes must be in the same texture as the first one, because only that texture is used. An unknown shape logs "Texture Shape (%s) not found for [Clouds] in file (%s)". If it is the first, or without this key, the layer is not visible. Otherwise only its puffs are missing. |
| `puff_weights` | float, one parameter per shape read so far | all 1.0 | How often each shape is used, relative to the others. One value per `puff_shape` key, in the same order. Write it after the `puff_shape` keys. |
| `puff_opacity` | - | - | No effect. Use `puff_max_alpha`. |
| `puff_max_alpha` | float | 0.75 | Largest alpha of a puff, 0 to 1. It applies from one tenth of the depth `near + distance` of `[Fog]`; nearer to the surface of the nebula the puffs are more transparent. They also fade out near the camera (`near_fade_distance`) and at the far edge of the cloud area. A puff below alpha 0.02 is not drawn. |
| `puff_drift` | float | 0 | Largest speed of a puff in m/s. Each puff gets a random speed and direction, and new ones when it reappears. |
| `lightning_shape` | str[0..3] | - | Not used. |
| `lightning_color` | float x3 (/255) | `1, 1, 1` | Colour added to a puff while it flashes. A random flicker and `lightning_intensity` scale it. The result is capped at 1 per channel. |
| `lightning_gap` | float | 0 | Pause in seconds between flashes of a puff. Each pause is a random 0.8 to 1.5 times this value. The first flash also comes after such a pause. |
| `lightning_duration` | float | 0 | Seconds that a puff flashes. `0` or less: no lightning in the clouds. |
| `lightning_size` | float | 1.0 | Not used. |
| `llight_range` | float | 0 | Not used. |
| `llight_color` | float x3 (/255) | unset | Not used. |
| `lightning_intensity` | float | 1.0 | Brightness factor for `lightning_color`. `0` or less: puffs do not change colour in a flash. |
| `max_distance` | float | 1500 | Size in metres of the area with cloud puffs, a sphere ahead of the camera with radius `max_distance/2 + puff_radius`. Puffs that leave it disappear and reappear at its surface. Far puffs fade out in the outer 30% of the radius. |
| `near_fade_distance` | float x2 | `50, 100` | Two distances in metres ahead of the camera. Puffs nearer than the first are hidden; between the two they fade in. If the second is smaller, the values are swapped and "near_fade_distances are flipped" is logged. A first value above 0 can also move the cloud area farther ahead. |
| `no_cloud_blend` | switch | off | Not used. |
| `zwrite_clouds` | switch | off | Not used. |
| `disable_clouds` | switch | off | Not used. |
| `disable_wisps` | switch | off | Not used. |
| `disable_lightning_flash` | switch | off | Any value except `0`: puffs do not change colour in a flash. |
| `disable_lightning_bolts` | switch | off | Not used. |
| `disable_batcher` | switch | off | Not used. |

### 4.4 `[Fog]`

`ParseFogSection`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `distance` | float | 10000 | Fog range in metres: inside the nebula, the fog is complete at `near + distance` from the camera. At the same depth below the zone surface, the camera counts as fully inside. Objects less deep than `distance` have thinner fog, and at that depth they get the full ambient light of `[NebulaLight]`. With the camera deeper than `distance`, nothing is drawn beyond the end of the fog + 500 m, but at least 5,000 m are visible. `[Space] clamp_field_far_plane` of [decomp_extended.ini](decomp_extended.md#space) limits this to the normal draw distance. |
| `near` | float | 0 | Distance in metres from the camera at which the fog starts. Seen from outside, it starts this far behind the zone surface. |
| `color` | float x3 (/255) | 0, 0, 0 | Colour of the fog, capped at 1.0 per channel. Effects fade to black instead. The fill sheets, the overlay on the screen and the background inside the nebula have the same colour (`[BackgroundLightning]` is added to the background). |

### 4.5 `[Lightning]`

The section has no effect ([dormant features](../architecture/dormant-features.md)). In the original, a `gap` of 0 or less or no `gap` key crashes the client when the camera enters the nebula (XS-009 in [retail_bugs_fixed.md](../retail_bugs_fixed.md#xs-009)). No stock nebula file has the section.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `gap`, `size`, `duration` | float | - | No effect. Lightning is set in `[BackgroundLightning]`, `[DynamicLightning]` and `lightning_*` of `[Clouds]`. |
| `color` | float x3 (/255) | - | No effect. Lightning colour is set in `[BackgroundLightning]`, `[DynamicLightning]` and `[Clouds]`. |

### 4.6 `[BackgroundLightning]`

The flashing of the sky colour while the camera is fully inside the nebula. The defaults apply without the section, so every nebula flashes unless `duration` is 0 or less.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `gap` | float | 10 | Pause in seconds between flashes: a random 0.8 to 1.5 times this value. The first flash comes after exactly `gap` seconds (1 second without this key). Time counts only while the camera is fully inside the nebula. |
| `duration` | float | 0.5 | Seconds that a flash lasts. `0` or less: no background lightning. |
| `color` | float x3 (/255) | `0.25, 0.25, 0.25` | Colour of a flash, added to the fog colour of the background. It flickers at random between 0 and `intensity`. It is visible only while the camera is fully inside the nebula. The result is capped at 1 per channel. |
| `intensity` | float | 1.0 | Upper bound of the random flicker factor that multiplies `color`. |

### 4.7 `[DynamicLightning]`

A positive `duration` creates a [directional light](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp) when the nebula loads. It lights the objects during each flash while the camera is fully inside the nebula and is switched off when the camera leaves the zone. The defaults apply without the section, so every nebula has this light unless `duration` is 0 or less.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `gap` | float | 3.0 | Pause in seconds between flashes: a random 0.8 to 1.5 times this value. The first flash comes after 1 second. Each flash has a new random direction. |
| `duration` | float | 0.5 | Seconds that a flash lasts. `0` or less: no flashes. |
| `color` | float x3 (/255) | `1, 1, 1` | Colour of the flash on objects, a directional light. It flickers at random between 0 and `ambient_intensity`. The result is capped at 1 per channel. |
| `ambient_intensity` | float | 0.25 | Largest random brightness factor for `color` in a flash. In spite of its name it does not change ambient light. |
| `intensity_increase` | float | 0.75 | Added to `ambient_intensity` while a `[BackgroundLightning]` flash is on. |

### 4.8 `[NebulaLight]`

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `ambient` | byte x3 | not set (flag off) | Ambient colour inside the nebula, 0 to 255 per channel. Without this key, the ambient light of the system applies. The ambient light on an object changes gradually and has this colour from the depth `[Fog] distance`. |
| `sun_burnthrough_intensity` | float | 0.5 | How strongly stars shine through the nebula: alpha of their glow when the camera is fully inside. Nearer to the zone surface it is lower. For `star_center` the alpha is squared, so it is fainter. |
| `sun_burnthrough_scaler` | float | 1.75 | Size of the star glow that shines through the nebula, as a multiple of the star radius. `scale` of `star_glow` or `star_center` multiplies it. |

### 4.9 `[Exclusion Zones]`

`ParseExclusionZonesSection`. This section header has exactly this spelling (with the space). Place `exclusion` before `fog_far` and `zone_shell`. These two keys apply to the last valid zone in the section. `shell_scalar`, `max_alpha` and `exclusion_tint` change the mesh of the latest `zone_shell` in the section that loaded or reused a mesh, and every zone that names the same mesh shares these values.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `exclusion` | str (whole value) | - | Nickname of a zone in this system in which the nebula is clearer. Cloud puffs are hidden deeper in the zone than 90% of its edge (`edge_fraction`). While the camera is in the zone, `fog_far` and `zone_shell` below apply, and the draw distance is at least the zone diameter + 500 m. An unknown zone logs "Nebula linked to missing Exclusion Zone (%s)" and is skipped. A zone without a positive `edge_fraction`, or outside the nebula, logs an error but still works. |
| `fog_far` | float | -1 (no change) | End of the fog in metres while the camera is in this exclusion zone. In the edge of the zone the value changes gradually from `near + distance` of `[Fog]`. It works only if it is larger than `[Fog] near`. `-1`: fog does not change. |
| `zone_shell` | str (whole value) | none | Model file of the shell drawn around the zone while the camera is in it, path relative to the Data directory (stock `solar\nebula\generic_exclusion.3db`). A model already loaded for this nebula is reused. A model that cannot be loaded leaves no shell. |
| `shell_scalar` | float | 1.0 | Size of the shell relative to the zone, for a model with a radius of 1,000. `1.0`: shell matches the zone. Values below 1.0 count as 1.0. |
| `max_alpha` | float | 1.0 | Largest alpha of the shell, at most 1.0. The shell appears gradually as the camera moves through the edge of the zone, from 20% of the edge (`edge_fraction`). It has full alpha at the inner end. |
| `exclusion_tint` | float x3 (/255) | `1, 1, 1` | Tint of the shell, capped at 1.0 per channel. Without this key the shell has the colours of its texture. Original: without this key the shell is invisible, because it is black ([CB-177](../retail_bugs_fixed.md#cb-177)). |
| `color` | float x3 | - | No effect. A file of the original (`ku04_hiyo_cloud.ini`) contains this key, but the game does not read it. |

Example (synthetic):

```ini
[TexturePanels]
file = solar\nebula\demo_shapes.ini

[Exterior]
shape = puff_a
shape = puff_b
shape_weights = 2, 1
color = 120, 90, 160
opacity = 0.6

[Clouds]
puff_count = 40
puff_shape = puff_a
puff_colora = 140, 100, 180
puff_colorb = 100, 70, 150

[Fog]
distance = 6000
color = 40, 30, 60
```
