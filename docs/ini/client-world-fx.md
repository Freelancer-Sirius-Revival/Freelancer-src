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
| `space_color` | byte x3 (`float[0..2]`) | `0, 0, 64` | RGB clear colour of space. |
| `space_farclip` | float | 41000 (`[Space] default_draw_range` + 1000) | Far clip distance. Values below 1000 are raised to 1000; the draw range becomes the value minus 1000. |

The defaults for the far clip are re-applied (`SpaceResetFarClip`) at the start of every system load. The same section is also parsed by Common and Content (see [world-data.md](world-data.md)).

### 1.2 `[Music]`

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `space` | id (`str`) | 0 | Nickname of the music track for ordinary flight. |
| `danger` | id (`str`) | 0 (silence) | Track played while the player ship's scanner lists an object hostile to the player and no battle music runs. The scanner is checked every 2 seconds. |
| `battle` | id (`str`) | 0 (silence) | Track played when the player damages a hostile object, a hostile object damages the player, or the player targets a hostile object. It plays for at least [`MUSIC_CROSS_FADE_DELAY`](goods-loadouts-constants.md#constants) seconds (default 30) after the last such event. |
| `explore` | (value unused) | - | Obsolete. Logs the warning "explore music is obsolete in system file %s, valid types are space, danger and battle". |

The three ids are zeroed each time a system is entered and are given to the music state machine; a scripted override takes precedence, and a zone with a `music` key (zone property mask 0x400000) at the player's position replaces the `space` track. The nicknames are sound-archetype nicknames (see [client-audio-misc.md](client-audio-misc.md)); their existence is not checked at load time.

### 1.3 `[Archetype]` (preload list)

Pins archetypes and sounds so they are resident before the player arrives. The section is repeatable and every key may repeat; each occurrence adds one entry. Entries are released again when the system is left (`ReleaseSystemPreloads`).

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `snd` | id (`str`) | - | Sound nickname to preload (client sound archetype). |
| `voice` | id (`str[0]`), id (`str[1]`) | - | `voice = <voice nickname>, <message nickname>`. A voice that does not exist logs "Voice %u is invalid"; a message that does not exist in that voice logs "Voice message %u is invalid for voice %u". |
| `ship` | id (`str`) | - | Ship archetype nickname. |
| `equipment` | id (`str`) | - | Equipment archetype nickname. |
| `simple` | id (`str`) | - | Simple (explosion/debris) archetype nickname. |
| `solar` | id (`str`) | - | Solar archetype nickname. |
| `asteroid` | id (`str`) | - | Asteroid archetype nickname. |

Any other key logs the warning "unknown (or old-style) preload archetype (<line>)". A name that is not a known archetype of that kind logs "Failed to preload archetype". Names are looked up in what the archetype files have already loaded ([archetypes-and-equipment.md](archetypes-and-equipment.md)).

### 1.4 `[Ambient]`

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `color` | byte x3 (`float[0..2]`) | `0, 0, 0` | System ambient light RGB. The renderer adds the user's ambient game option (clamped at 255). |

### 1.5 `[Background]` (star sphere meshes)

At the start of each `[Background]` section all three layer names are reset to the empty string, so a section replaces the previous one completely. Each value is the name of a mesh (model archetype) loaded as a star sphere layer; a name that cannot be loaded logs the error "couldnt create starsphere %s" when the layer is first needed.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nebulae` | str (whole value) | empty | Nebula layer (layer 0). |
| `basic_stars` | str (whole value) | empty | Basic star layer (layer 1). |
| `complex_stars` | str (whole value) | empty | Complex star layer (layer 2). |
| `file` | str (whole value) | empty | Alias: writes layer 2, exactly like `complex_stars`; the last of the two keys in the file wins. |

The [star sphere detail setting](../../src/Freelancer/Client/Space/Environment/StarSys.cpp) selects the visible layers.

| Detail | Visible layers |
|---|---|
| Up to 0.001 | None |
| Above 0.001 through 0.5 | Nebulae |
| Above 0.5 through 0.75 | Basic stars and nebulae |
| Above 0.75 | Complex stars and nebulae |

The renderer draws basic stars first, then complex stars, then nebulae. When game option 0x19 (`[BACKGROUND]`) or 0x1a (`STARS`) is 0, `StarSphereDraw` draws no layer.

### 1.6 `[Dust]`

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `spacedust` | str (whole value) | empty | Name of the system-wide space dust effect, handed to `SpaceDustSetSystemDust`. (The zone-level `spacedust` key is read by Common, see [world-data.md](world-data.md).) |

### 1.7 `[LightSource]`

Each `[LightSource]` section creates one game light, reads its keys with `CEngineLight::ReadValue` ([EngineLight.cpp](../../src/Freelancer/Client/Common/Graphics/EngineLight.cpp)) and then enables the light. Positional numbers are read with `atof` (`ValueNum`), so hexadecimal and base-N forms that `GetValueFloat` accepts are **not** understood here.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `type` | enum, one word | none (-1) | `AMBIENT`, `POINT`, `CONE` or `DIRECTIONAL` (case-insensitive; internal ids -2, 1, 2, 3). Anything else logs the error "invalid [LightSource] type = '%s'" and sets type -1. Set it before `pos`/`direction`: those keys behave differently per type. |
| `pos` | number x3 | `0, 0, 0` | Light position. The Z axis is negated for the Direct3D copy; for `DIRECTIONAL` lights only the stored position changes. |
| `range` | number | 0 | `Range` in metres of the Direct3D light: a point or cone light does not light vertices farther away than this. |
| `color` | number x3 | `1, 1, 1` | RGB in 0..255; clamped to 0..255 per channel and stored in whole 1/255 steps. |
| `attenuation` | number x3 | `0, 1, 0` | The Direct3D `Attenuation0`, `Attenuation1` and `Attenuation2` of the light: at distance d the light is scaled by 1 / (a0 + a1*d + a2*d^2). |
| `direction` | number x3 | none | Direction vector, normalised on read (a zero vector divides by zero, not guarded). Ignored for the Direct3D copy of `POINT` lights. |
| `ambient_curve` | str (whole value) | none | Name of a graph (from `igraph.ini`, `[Data] igraph`) stored as the light's ambient curve. An unknown name shows a message box "Error: unknown graph name". |
| `atten_curve` | graph name (`str[0]`), optional type (`str[1]`) | none | `atten_curve = <graph>[, <type>]`. The optional second parameter is a light type (same words as `type`) applied first. The graph becomes the distance falloff curve (evaluated over `0..range`); on an `AMBIENT` light it is stored as the ambient curve instead. Unknown graph: message box. |
| `color_curve` | graph name (`str[0]`), number (`[1]`) | none | `color_curve = <graph>, <period seconds>`: the graph's colour multiplies the light colour over time; the time wraps at the period. Unknown graph: message box. |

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
| `file` | str (whole value), max 255 chars | empty | Asteroid field INI (section 3), data-path relative. |
| `zone` | str (whole value), max 63 chars | empty | Nickname of the zone of this system that the field fills. The last `file` and the last `zone` of the section are used, so one section creates exactly one field. |

The first `[Asteroids]` section of a load also loads Common's asteroid data for the system (`CmnAsteroid::Load`). A zone that does not exist logs the error "AsteroidField (%s) linked to missing Zone (%s)" and the field is not loaded. The server and Common read the same section ([server.md](server.md), [world-data.md](world-data.md)).

### 1.11 `[Nebula]`

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `file` | str (whole value), max 255 chars | - | Nebula INI (section 4), data-path relative. Every `file` key creates a new nebula object; if a section contains several, only the last one is loaded (the earlier ones are dropped without being freed). No `file` key means nothing is loaded. |
| `zone` | str (whole value), max 63 chars | empty | Nickname of the zone that bounds the nebula (last occurrence wins). A missing zone logs the error "Nebula linked to missing Zone (%s)"; the loader then continues without a guard. |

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
| `nickname` | str (whole value) | - | Record key. |
| `radius` | float | 1000 | Radius of the star in metres. |
| `star_glow` | str (whole value) | built-in glow | Nickname of a `[star_glow]` block (outer glow billboard). Applied once: after one succeeds, later `star_glow` keys are ignored; a failed lookup can be retried by a later key. |
| `star_center` | str (whole value) | none | Nickname of a `[star_glow]` block used as the bright centre. Every occurrence replaces the previous one; a failed lookup leaves no centre. |
| `lens_glow` | str (whole value) | built-in body | Nickname of a `[lens_glow]` block (corona/body). Applied once, as for `star_glow`. |
| `lens_flare` | str (whole value) | empty flare | Nickname of a `[lens_flare]` block. Applied once. |
| `spines` | str (whole value) | empty | Nickname of a `[spines]` block. Applied once. |
| `intensity_fade_in` | float | 1.0 | Seconds for the star to fade in; exactly 0 is replaced by 1e-7. |
| `intensity_fade_out` | float | 1.0 | Seconds to fade out; exactly 0 becomes 1e-7. |
| `zone_occlusion_fade_in` | float | 2.0 | Fade-in time of the sun's zone occlusion. Stored into the zone-occlusion fade-in field (the original mistakenly stored it into the intensity fade-in field and left zone occlusion at 2.0; see CB-025 in [retail_bugs_fixed.md](../retail_bugs_fixed.md)). Exactly 0 is replaced by 1e-7. |
| `zone_occlusion_fade_out` | float | 2.0 | The same for the fade-out field. |

### 2.2 `[star_glow]`

Used for both `star_glow` and `star_center`. Colours are plain floats (0..1), not 0..255.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | str (whole value) | - | Record key (see lookup rule). |
| `shape` | str (whole value), max 31 chars | empty | Shape name in the StarArch shape library. |
| `scale` | float | 1.0 | Size multiplier (times the star radius). |
| `inner_color` | float x3 | `1, 1, 1` | Colour at the centre of the billboard. |
| `outer_color` | float x3 | `1, 1, 1` | Colour at the rim. |
| `alpha` | float | 1.0 | Read and stored; no code uses it. The billboard alpha comes from the caller: 1 for the normal draw, `[NebulaLight] sun_burnthrough_intensity` * inside fade through a nebula (`StarGlowDesc::DrawBillboard`). |

### 2.3 `[lens_glow]`

[StarSphere.cpp](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp). After the block is read, the blended colour is recomputed from `inner_color`, `outer_color` and `interior_tween` and the corona geometry is rebuilt.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | str (whole value) | - | Record key. |
| `shape` | str (whole value), max 31 chars | empty | Shape name in the StarArch shape library, the texture of the corona drawn around the star on screen. It is blended additively. When the name is not found, a warning is logged and no corona is drawn. |
| `radius_scale` | float | 2.0 | Corona size relative to the star's on-screen size (multiplies the star's pixel scale). |
| `inner_color` | float x3 | `1, 1, 1` | Red, green, blue (0..1) of the corona's centre vertex. The interior ring takes a mix of this and `outer_color` (`interior_tween`). |
| `outer_color` | float x3 | `1, 1, 1` | Red, green, blue (0..1) of the corona's outer ring vertices. The colour is blended towards `inner_color` across the corona. |
| `glow_fade_in_seconds` | float | 0.25 | Seconds a corona sample takes to rise from 0 to full alpha when the occlusion in front of it clears (`SunEffectBody::UpdateOcclusion`, step `dt / glow_fade_in_seconds`). |
| `glow_fade_out_seconds` | float | 0.25 | Seconds a corona sample takes to fall from full alpha to 0 when it becomes occluded. |
| `interior_tween` | float | 0.5 | Blend factor between the inner and outer colour for the interior slots; also the inner/outer radius fraction of the interior ring. Not validated. |
| `interior_ray_tween` | float | 1.0 | Scale applied to the on-screen offsets of the outer corona points (used from detail level 3). Not validated. |
| `max_LOD` | float, converted to unsigned | 5 | Highest corona detail level; the active level is also lowered by the `SunEffect` performance setting. Not validated (negative values are undefined). |

### 2.4 `[lens_flare]`

[StarSphere.cpp](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp). The previous bead list is freed when the block is looked up, even if the lookup then fails.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | str (whole value) | - | Record key. |
| `bead` | float x6 | - | One flare bead per key (repeatable). The six numbers are stored unchanged; the code does not name them. |
| `min_radius` | float | 5.0 | Lower limit in pixels of the star's on-screen radius from which the bead sizes are computed. A distant star keeps flare beads of at least this base size. |
| `max_radius` | float | 800 | Upper limit in pixels of the same radius, so the beads stop growing as the star comes closer. Not validated (a value below `min_radius` makes `max_radius` win). |
| `shape` | str (whole value), max 31 chars | empty | Shape name of the bead texture. |

### 2.5 `[spines]`

[StarSphere.cpp](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp). The spine list is freed when the block is looked up.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | str (whole value) | - | Record key. |
| `radius_scale` | float | 1.0 | Multiplier applied to the first two numbers of every spine after the block is read. |
| `shape` | str (whole value), max 31 chars | empty | Shape name. |
| `min_radius` | float | 1.0 | Lower limit in pixels of the star's on-screen radius from which the spine lengths and widths are computed. |
| `max_radius` | float | 1000 | Upper limit in pixels of the same radius, so the spines stop growing as the star comes closer. Not validated (a value below `min_radius` makes `max_radius` win). |
| `spine` | float x9 | - | One spine per key (repeatable), nine numbers stored in order (not named in the code). The spines are spread evenly around a circle in file order (angle `2*pi*index/count`). |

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
* Unknown sections and keys have no effect. Integer conversions truncate towards zero.

### 3.1 `[TexturePanels]`

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `file` | str (whole value) | - | Shape-library INI for this field (`GetFullFilename`). Repeatable. |

### 3.2 `[Field]`

`ParseFieldSection` in [CliAsteroid.cpp](../../src/Freelancer/Client/Space/Environment/CliAsteroid.cpp).

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `cube_size` | float, truncated to int | 250 | Edge length of one cube of the field; also handed to Common's field loader. |
| `fill_dist` | float, truncated to int | 1200 | Distance around the camera in which cubes are populated; multiplied by the detail-slider scale before it is given to the common field. |
| `LOD` | float, truncated to int | 0 | Level of detail forced on the asteroid meshes; clamped to `0..(lod count - 1)` of each mesh when applied. |
| `tint_field` | float x3 (0..255) | `1, 1, 1` (after /255) | Sets **both** diffuse and ambient tint (each /255). |
| `diffuse_color` | float x3 (0..255) | `1, 1, 1` | Diffuse tint only; later of `tint_field`/`diffuse_color` wins. |
| `ambient_color` | float x3 (0..255) | `1, 1, 1` | Ambient tint only. |
| `ambient_increase` | float x3, truncated to bytes | `0, 0, 0` | Extra ambient added to bands (each /255 when applied). |
| `empty_cube_frequency` | float | 0 | Fraction of cubes left empty. The [server](server.md#asteroid-fields-on-the-server) uses the same fraction in multiplayer. |
| `max_alpha` | float | 1.0 | Maximum alpha of the field's asteroids (the "full" alpha before fading). Not validated. |
| `test_asteroid_placement` | presence only | off | The value is ignored. When present, the near-asteroid draw pass returns at once: the cube asteroids are not drawn (a placement-debug switch). |
| `contains_fog_zone` | presence only | off | The value is ignored. When present and the camera is inside a nebula, the field's ambient pass takes its fog factor from that nebula. |

### 3.3 `[Band]` and `[ExclusionBand]`

A band is a ring of "spoke" meshes around the zone. `[Band]` (at most one is meaningful; a later one re-parses into the same band) belongs to the field's own zone; each `[ExclusionBand]` creates an additional band and takes the zone named by its `zone` key. Both use the same value parser (`AsteroidBand::ParseINI`).

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `shape` | str (whole value) | none | Shape name in the field's shape library. A name that is not found logs the shape-library warning and leaves no shape. |
| `texture_aspect` | float | 1.0 (the stored value is the key times 1.15) | Aspect ratio of one spoke; the ring circumference is divided by `aspect * height` to get the number of ring points. |
| `height` | float | 1000 | Height of a spoke. The four `fade` distances are multiplied by it when the band is built, and it is then halved for use. |
| `offset_dist` | float | 0 | Distance mode: the ring radius is the zone size (per axis, X and Z) **minus** this value. Clears the percent mode. |
| `offset_percent` | float | - | Percent mode: the ring radius is the zone size **times** this value (1.0 = the zone edge). The last of `offset_dist`/`offset_percent` in the section selects the mode. |
| `color_shift` | float x3 | `1, 1, 1` | Red, green, blue multipliers of the `[Field]` `diffuse_color` and `ambient_color` for this band. Each product is capped at 1. The band's vertex colours are computed from the results when the band is lit. |
| `fade` | float x4 | `1500, 2500, 100000, 130000` | Four distances a, b, c, d, **in units of the band `height`** (they are multiplied by it). A spoke is invisible nearer than `a`, fades in between `a` and `b`, is fully visible from `b` to `c`, fades out between `c` and `d` and is invisible beyond `d`. Not validated (ascending order is assumed). |
| `vert_increase` | float, truncated to int | 1 | Multiplier of the number of ring points; values below 1 are raised to 1. |
| `render_parts` | float, truncated to int | 1 | Number of parts the ring is split into for drawing; values below 1 are raised to 1 and the value is limited to half the number of ring points. |
| `cull_mode` | float, truncated to int | 0 | Culling mode of the band mesh (passed through; the accepted numbers are not checked). |
| `ambient_intensity` | float | 1.0 | Multiplier of the ambient part of the band's lighting: the system ambient colour plus `ambient_increase`, times the tinted `ambient_color`, plus the ambient of nearby directional lights. Light from the directional lights is not scaled. The lit colour is capped at 1 per channel. Not validated. |
| `zone` (`[ExclusionBand]` only) | str (whole value) | field zone | Zone nickname of the exclusion zone this band surrounds; repeatable, the last valid one wins. An unknown zone logs "Exband (exclusion zone band) linked to missing Zone (%s)". |

### 3.4 `[AsteroidBillboards]`

Distant billboard rocks (`AsteroidBillboardBlock::ParseINI`). Read once; a later section re-parses into the same block.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `shape` | str (whole value) | none | Shape name in the field's shape library. |
| `count` | float, truncated to int | 100 | Number of billboard rocks. The field may raise it to the exclusion manager's maximum. |
| `size` | float x2 | 500 / 100 | Minimum and maximum rock size. The two parameters are swapped when the second is smaller, so order does not matter. |
| `start_dist` | float | 1500 | Nearest depth in metres of the billboard sphere ahead of the camera, times `0.75 + 0.25 * detail^2`. With that depth a, the sphere has radius r = a*tan 35 degrees / (1 - tan 35 degrees) and spans the depths a to a + 2r (`EnsureRocks`). The sphere is computed only for values above 0. |
| `fade_dist_percent` | float | 0.3 | Width of the fade band inside the sphere surface as a fraction of the sphere radius: a billboard in the band fades out towards the surface. Beyond the sphere centre the band widens with depth to `(1 + fade_dist_percent) / 2` of the radius at the far edge (`FadeRock`). Clamped to `0..1`. |
| `ambient_intensity` | float | 1.0 | Multiplier of the ambient part of the billboard lighting: the current scene ambient colour times the `[Field]` `ambient_color` (capped at 1) and `color_shift`. Light from nearby directional lights is not scaled. Not validated. |
| `color_shift` | float x3 | `1, 1, 1` | Red, green, blue multipliers of the `[Field]` `diffuse_color` for the billboards (product capped at 1) and of their ambient light (not capped). |

### 3.5 `[DynamicAsteroids]`

Moving asteroids that are spawned around the camera (`CliDynamicAsteroid::ParseINI` in [CliDynamicAsteroidGameobj.cpp](../../src/Freelancer/Client/Space/Environment/CliDynamicAsteroidGameobj.cpp)). Each section creates one manager. The tint of the enclosing field is applied to it after parsing.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `asteroid` | str[0] | none | Nickname of a `[DynamicAsteroid]` archetype ([archetypes-ships-solars-asteroids.md](archetypes-ships-solars-asteroids.md)). A miss logs the warning "dynamic asteroid archetype (%s) not found" and nothing is spawned. |
| `count` | float, truncated to int | 10 | Number of simultaneously live asteroids; scaled by the asteroid detail setting (`count * scale + 0.5`, scale between 0.5 and 1) before use. |
| `placement_radius` | float | 150 | Radius around the camera in which asteroids are placed; an inner radius of 70% of it is derived. |
| `max_velocity` | float | 50 | Largest velocity per world axis in m/s that an asteroid gets each time it is placed. Each axis takes `u × abs(u) × max_velocity` with `u` uniform in -1..1, so low speeds are more frequent and the speed can reach about 1.73 × `max_velocity`. |
| `max_angular_velocity` | float | 5 | Largest spin per axis of the asteroid's own frame in radians per second. Each axis takes a uniform value in `-max_angular_velocity..max_angular_velocity` each time the asteroid is placed. |
| `color_shift` | float x3 | `1, 1, 1` | Per-channel multiplier of the field's `diffuse_color` and `ambient_color` for these asteroids, each product capped at 1 (`ApplyParentTints`). |
| `zone` | str (whole value) | field zone | The field loader reads the spawn zone in a second pass. The last valid zone wins. Unknown names log "DynamicAsteroids, linked to missing Zone (%s)". Without a valid name, asteroids spawn in the field's own zone. |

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
* The loader skips unknown sections and ignores all keys in `[ObjectFog]`. No code reads the `[properties]` section (stock `flag = nebula`) or the `[Fog]` key `fog_enabled` of the stock files.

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
| `bit_radius` | float | unset | Half-width in metres of an exterior bit, a quad facing the camera. Each bit gets 1 ± `bit_radius_random_variation` times it, scaled down to 0.707 at Nebula detail 0 (`Rebuild`). A bit nearer to the camera than its half-width fades out (`DrawExteriorBits`). The key also sets the inward shift of `move_bit_percent`. |
| `color` | float x3 (/255) | unset | Colour that multiplies the texture of every exterior bit (`DrawExteriorBits`). The fill sheets use `[Fog] color` instead. |
| `shape` | str (whole value) | - | Adds one shape (shape-library name). At most eight are kept, further `shape` keys are ignored. All bits use the texture of the first shape, each with the texture rectangle of its own shape (`DrawExteriorBits`). A shape that is not found logs an error, and the nebula then has no exterior bits, as it has without any `shape` key (`Rebuild`). |
| `shape_weights` | float, one parameter per shape read so far | all 1.0 | Relative selection weight of each shape, normalised to sum 1 (`Rebuild`). Must come after the `shape` keys. |
| `fill_shape` | str (whole value) | none | Texture of two fill sheets through the zone centre, coloured with `[Fog] color`. One sheet spans 1.15 times the longer horizontal zone extent, the other 1.15 times the vertical extent, and each turns about its axis to face the camera and fades out when viewed along that axis (`DrawFillSheets`). The sheets are drawn while the camera's inside fade is below 1. Without the key, or with a name that is not found, no sheets are drawn. |
| `plane_slices` | float, truncated to int | 1 | Number of latitude rings of exterior bits (`Rebuild`). Two more bits sit at the poles. 0 or less creates no bits. |
| `min_bits` | float, truncated to int | 4 | Number of bits in the first and last ring. The rings in between step linearly to `max_bits`. Both counts are scaled by the Nebula detail option (0.35 at detail 0). |
| `max_bits` | float, truncated to int | 8 | Number of bits in the middle ring, and in the only ring when `plane_slices` is 1. |
| `bit_radius_random_variation` | float | 0 | Relative random size variation v: each bit's half-width is a uniform 1 - v to 1 + v times `bit_radius` (`Rebuild`). Clamped to `0..0.9999`. |
| `equator_bias` | float | stored 0 (equivalent to `equator_bias = 1`) | Pulls the rings towards the equator: ring i points along a direction with height `(2(i+1)/(plane_slices+1) - 1) × (1 - equator_bias)`, so 0 spreads the rings from pole to pole and 1 puts all of them on the equator (`Rebuild`). Not validated. |
| `move_bit_percent` | float | 0.75 | Every bit is moved `move_bit_percent × bit_radius` metres from the zone surface towards the zone centre (`BitShrink`). Not validated. |
| `opacity` | float | 0.75 | Alpha 0..1 of the exterior bits, lowered by the Nebula detail option (to half at detail 0). The bits fade out while the camera's inside fade rises from 0.5 to 1 (`DrawExteriorBits`). |

### 4.3 `[Clouds]`

`NebulaClouds::ParseINI`. All defaults are re-applied at the start of every `[Clouds]` section. The switch key `disable_lightning_flash` is a float truncated to int, 0 = off.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `puff_count` | float, truncated to int | 0 | Number of puffs in the layer, times `0.5 + 0.5 ×` the Nebula detail option and rounded (`RebuildBits`). While the camera's inside fade f is below 0.3, at most f / 0.3 of them are shown (`NebulaClouds::Update`). |
| `puff_radius` | float | 50 | Half-width in metres of a puff quad. Each puff gets 0.8 to 1.2 times it, scaled down to 0.707 at Nebula detail 0 (`NebulaCloudPuff::Fill`). It also widens the layer's sphere to `max_distance/2 + puff_radius`. |
| `puff_colora`, `puff_colorb` | float x3 (/255) | unset | The two colours puffs are blended between: each puff takes a random colour between them, which multiplies the texture (`NebulaCloudPuff::Fill`). **Both spellings fill the next free slot in file order**: the first key read becomes colour 1 (and also seeds colour 2), the second becomes colour 2, further ones are ignored. |
| `puff_shape` | str (whole value) | - | Adds one puff shape, at most eight. Later keys are ignored. All puffs use the texture of the first shape, each with the texture rectangle of its own shape (`DrawClouds`). A shape that is not found logs "Texture Shape (%s) not found for [Clouds] in file (%s)": a missing first shape (or no `puff_shape` key) hides the layer, a missing later shape hides the puffs that pick it. |
| `puff_weights` | float, one parameter per shape read so far | all 1.0 | Selection weights, normalised to sum 1 after the section. Must come after the `puff_shape` keys. |
| `puff_opacity` | (value ignored) | - | Recognised but ignored. |
| `puff_max_alpha` | float | 0.75 | Alpha 0..1 of a puff once the camera's inside fade reaches 0.1. Below that it scales linearly. `near_fade_distance` and a fade towards the far edge of the layer sphere (from 0.7 of its radius) reduce it further, and a puff below alpha 0.02 is not drawn (`DrawClouds`). |
| `puff_drift` | float | 0 | Maximum puff speed in m/s: each puff moves with a random velocity inside a sphere of this radius, drawn again when the puff respawns (`NebulaClouds::Update`). |
| `lightning_shape` | str[0..3] (four shape names) | null shapes | Four shape names, each up to 31 characters. A miss stores null. Read and stored. No code uses them. |
| `lightning_color` | float x3 (/255) | unset | Colour added to a puff while it flashes, times a random flicker 0..1 and `lightning_intensity`, clamped at 1 per channel (`PuffDiffuse`). |
| `lightning_gap` | float | unset | Pause before a puff's first flash and between its flashes: a random 0.8 to 1.5 times `lightning_gap` seconds, drawn for each puff (`NebulaClouds::Update`). |
| `lightning_duration` | float | 0 | Seconds a puff flashes. 0 or less turns the cloud lightning off. |
| `lightning_size` | float | 1.0 | Read and stored; no code uses it. |
| `llight_range` | float | 0 | Ignored. The original stores it, and it enters only a nearest-distance value that no code reads; the decomp does not read the key. |
| `llight_color` | float x3 (/255) | unset | Ignored. The original stores it and no code uses it; the decomp does not read the key. |
| `lightning_intensity` | float | 1.0 | Multiplier of `lightning_color` in a flash. 0 or less turns the flash colour off (`PuffDiffuse`). |
| `max_distance` | float | 1500 | Size in metres of the layer sphere, which has the radius R = `max_distance/2 + puff_radius` and a centre at least R ahead of the camera (`NebulaClouds::Update`). Puffs that leave the sphere are hidden and respawn on its surface. Puffs on the far side fade out between 0.7 R and R from the centre (`DrawClouds`). |
| `near_fade_distance` | float x2 | `50, 100` | Two depths in metres along the view direction: a puff nearer than the first is hidden, between the two it fades in (`DrawClouds`). If the second is smaller they are swapped and the warning "near_fade_distances are flipped" is logged. A first value above 0 also moves the centre of the layer sphere further ahead of the camera (`NebulaClouds::ParseINI`). |
| `no_cloud_blend` | switch | off | Ignored. The original stores it and no code uses it; the decomp does not read the key. |
| `zwrite_clouds` | switch | off | Ignored. The original stores it and no code uses it; the decomp does not read the key. `DrawClouds` always draws with depth writes off. |
| `disable_clouds` | switch | off | Ignored. The original stores it and no code uses it; the decomp does not read the key. |
| `disable_wisps` | switch | off | Ignored. The original stores it and no code uses it; the decomp does not read the key. |
| `disable_lightning_flash` | switch | off | Non-zero stops puffs from taking `lightning_color` while they flash (`PuffDiffuse`). |
| `disable_lightning_bolts` | switch | off | Ignored. The original stores it and no code uses it; the decomp does not read the key. |
| `disable_batcher` | switch | off | Ignored. The original stores it and no code uses it; the decomp does not read the key. |

### 4.4 `[Fog]`

`ParseFogSection`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `distance` | float | 10000 | Length in metres of the fog range: inside the zone the fog ends `near + distance` from the camera, and the camera's inside fade (its depth below the zone surface divided by `near + distance`) reaches 1 at that depth (`CNebulaEffect::Update`). An object less deep than `distance` gets a longer fog end, divided by the square of its depth / `distance` (`FogFactor`), and its ambient reaches `[NebulaLight] ambient` at that depth. With the camera deeper than `distance`, the far clip becomes the fog end + 500 m, at least 5,000 m and at most the normal far clip with `[Space] clamp_field_far_plane` of [decomp_extended.ini](decomp_extended.md#space) (`FogFarClamp`). |
| `near` | float | 0 | Distance in metres from the camera to the fog start inside the zone. Outside, the fog starts at the camera's distance from the zone surface plus `near`. |
| `color` | float x3 (/255) | unset | Fog colour of objects, each channel capped at 1.0 (effects fade to black instead). Also the colour of the fill sheets, of the screen overlay whose alpha is the inside fade (`DrawFogOverlay`) and of the clear colour while the camera is fully inside (with `[BackgroundLightning]` added). |

### 4.5 `[Lightning]`

Whole-nebula lightning (`NebulaLightning::LoadINI`). The section draws nothing: no code loads the bolt texture, builds the bolts or advances the countdown, and `NebulaLightning::Draw` returns while the countdown is negative or the texture is null ([dormant features](../architecture/dormant-features.md)). The loader assigns no defaults: keys that are absent keep whatever the object held. In the original, a `gap` of 0 or less or no `gap` key crashes the client when the camera enters the nebula (XS-009 in [retail_bugs_fixed.md](../retail_bugs_fixed.md#xs-009)). No stock nebula file has the section.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `gap` | float | unset | Sets the countdown once, to -0.8 to -1.5 times `gap` seconds. The key has no visible effect: the countdown never changes and the texture is never loaded. |
| `color` | float x3 (/255) | unset | Read and stored. Only `NebulaLightning::Draw` uses it, which draws nothing (see the section text). |
| `size` | float | unset | Read and stored; no code uses it. |
| `duration` | float | unset | Read and stored; no code uses it. |

### 4.6 `[BackgroundLightning]`

The flashing of the sky colour while the camera is fully inside the nebula. The defaults apply without the section, so every nebula flashes unless `duration` is 0 or less.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `gap` | float | 10 | The countdown to the first flash is `gap` seconds (1 second without the key). Each later pause between flashes is a random 0.8 to 1.5 times `gap` seconds. The countdown runs only while the camera is fully inside the nebula (`FillFogRGB`). |
| `duration` | float | 0.5 | Seconds a flash lasts. 0 or less turns the background lightning off. |
| `color` | float x3 (/255) | `0.25, 0.25, 0.25` | Colour added to the fog colour during a flash, times a random flicker from 0 to `intensity` each frame and clamped at 1 per channel. The result is the clear colour while the camera is fully inside the nebula (`FillFogRGB`). |
| `intensity` | float | 1.0 | Upper bound of the random flicker factor that multiplies `color`. |

### 4.7 `[DynamicLightning]`

A positive `duration` creates a [directional light](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp) when the nebula loads. It lights the objects during each flash while the camera is fully inside the nebula and is switched off when the camera leaves the zone. The defaults apply without the section, so every nebula has this light unless `duration` is 0 or less.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `gap` | float | 3.0 | Pause between flashes: a random 0.8 to 1.5 times `gap` seconds. The first flash comes after 1 second. At each pause the light takes a new random direction (`AmbientTick`). |
| `duration` | float | 0.5 | Seconds the light is on per flash. 0 or less creates no light. |
| `color` | float x3 (/255) | `1, 1, 1` | Colour of the directional light, times a random flicker from 0 to `ambient_intensity` each frame and clamped at 1 per channel (`AmbientTick`). |
| `ambient_intensity` | float | 0.25 | Upper bound of the flicker factor that multiplies `color`. It scales the directional light, not the ambient light. |
| `intensity_increase` | float | 0.75 | Added to `ambient_intensity` while a `[BackgroundLightning]` flash is on. |

### 4.8 `[NebulaLight]`

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `ambient` | byte x3 | not set (flag off) | Ambient colour inside the nebula (0..255 each, kept as bytes). Giving the key also turns the override on. An object's ambient light blends from the system ambient to this colour by its depth in the zone divided by `[Fog] distance`, reaching it at that depth (`StarSysApplyObjectLighting`). |
| `sun_burnthrough_intensity` | float | 0.5 | Alpha of each star's glow billboard, drawn over the fog while the camera is in or partly in the nebula, multiplied by the camera's inside fade. The star centre billboard uses the square of that alpha (`CStarSphere::DrawBillboard`). |
| `sun_burnthrough_scaler` | float | 1.75 | Half-width of those billboards as a multiple of the star radius, further times the `scale` of `star_glow` or `star_center`. |

### 4.9 `[Exclusion Zones]`

`ParseExclusionZonesSection`. This section header has exactly this spelling (with the space). Place `exclusion` before `fog_far` and `zone_shell`. These two keys apply to the last valid zone in the section. `shell_scalar`, `max_alpha` and `exclusion_tint` change the mesh of the latest `zone_shell` in the section that loaded or reused a mesh, and every zone that names the same mesh shares these values.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `exclusion` | str (whole value) | - | Zone nickname of this system. Cloud puffs deeper in the zone than immersion 0.9 (by the zone's `edge_fraction`) are hidden, and while the camera is in the zone its `fog_far` and shell apply and the far clip is at least the zone diameter + 500 m (`FogFarClamp`). An unknown zone logs "AsteroidField linked to missing Exclusion Zone (%s)" and is skipped. A zone without a positive `edge_fraction` or not inside the nebula logs an error and is still used. |
| `fog_far` | float | -1 (no change) | Fog end in metres inside this exclusion zone: while the camera is in the zone, the fog end blends from `near + distance` towards `fog_far` by the camera's immersion 0..1, if `fog_far` is beyond the fog start (`CNebulaEffect::Update`). An object's fog end blends between `near + distance` and that value by the object's immersion (`FogFactor`). |
| `zone_shell` | str (whole value) | none | Model file of the shell drawn around the zone while the camera is in it, path relative to the Data directory (stock `solar\nebula\generic_exclusion.3db`). A model already loaded for this nebula is reused. A model that cannot be loaded leaves no shell. |
| `shell_scalar` | float | 1.0 | The shell mesh is scaled by zone radius × `shell_scalar` / 1000, so a mesh of radius 1000 matches the zone at 1.0 (`DrawExclusionShell`). Values below 1.0 are raised to 1.0. |
| `max_alpha` | float | 1.0 | Shell alpha at full fade-in: the alpha is `max_alpha × clamp((immersion - 0.2) × 1.25, 0, 1)`, so the shell appears at immersion 0.2 and reaches `max_alpha` at 1 (`DrawExclusionShell`). Values above 1.0 are lowered to 1.0. |
| `exclusion_tint` | float x3 (/255) | `0, 0, 0`; `1, 1, 1` with `[Fixes] nebula_shell_untinted` of [decomp_extended.ini](decomp_extended.md) (default off) | Tint of the shell, each channel capped at 1.0. Without this key the shell is black and does not show. Enabling the fix draws such shells untinted. |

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
