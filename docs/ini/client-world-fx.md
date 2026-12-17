# Client world, space and FX configuration (system file, star, asteroid, nebula)

This page documents the keys the client reads from a system INI file (background, music, lighting, client half of `[Object]`), from `solar\StarArch.ini` and from the asteroid field and nebula files that a system file names. See [visual effects](client-world-fx-effects.md) for jump sequences, light animations and fuses, and [client archetype keys](client-world-fx-archetypes.md) for `ICliObj::Read` and `[LOD]`.

**File locations.** In `universe.ini`, each `[system]` block specifies its system INI with `file =`. `Universe::GetFilename` resolves it relative to the directory of `universe.ini` (see [world-data.md](world-data.md) and [systems-and-bases.md](systems-and-bases.md)). The client opens it when the player enters a system (`StarSysEnter`, [StarSys.cpp:848](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L848)).

`[Asteroids] file`, `[Nebula] file` and `[Object] ring` accept absolute paths or paths relative to the [Data directory](freelancer-ini.md). For `[TexturePanels] file` use a relative path because `GetFullFilename` always prepends that directory. The star file has a fixed path, `solar\StarArch.ini`.

[INIReader](parsers.md) reads text and binary (BINI) files. Section and key names ignore case.

## Notation

| Type | Meaning |
|---|---|
| `float` | `GetValueFloat(i)`; `ParseNumber` of one comma-separated parameter, stored as `float`. `float[0..2]` means three parameters. |
| `int` | `GetValueInt(i)` (MSVCRT `atoi`: decimal, wraps modulo 2^32). |
| `bool` | `GetValueBool(i)`: text files accept exactly `true`/`1`/`false`/`0`; anything else logs "Invalid bool value" and gives `false`. |
| `str` (whole value) | `GetValueString()`: the whole right-hand side, commas included. |
| `str[i]` | `GetValueString(i)`: one trimmed comma-separated parameter. |
| `id` | `CreateID(string)`: 32-bit hash of the text; nicknames are matched through this hash. |
| `byte` | A float read from the file and converted with a truncating `ftol`; only the low 8 bits are kept, so 300 becomes 44 and -1 becomes 255. Not validated. |

If a scalar key repeats, the last value wins unless stated otherwise. The tables flag range checks where the loader imposes them.

## 1. System file: client reader (`StarSysLoadINI`)

[StarSys.cpp:268](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L268). Two passes run on the same file:

1. `PreloadSystemObjectArchetypes` ([L224](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L224)) reads only `[Object]` / `archetype =` and pins every named solar archetype until the load finishes.
2. `StarSysLoadINI` processes the sections below in file order. Other loaders handle [zones](world-data.md), [encounters](ai-and-encounters.md) and [system connections](systems-and-bases.md).

If the file cannot be opened the client logs the warning "unknown system (%s)" and goes on without reading anything. Every occurrence of a repeatable section (`[Object]`, `[LightSource]`, `[Asteroids]`, `[Nebula]`, `[Archetype]`, `[TexturePanels]`) is processed. Unknown keys inside a recognised section are ignored without a message except where noted.

### 1.1 `[SystemInfo]` (alias `[System]`)

Both header spellings run the same code ([L286](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L286)).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `space_color` | byte x3 (`float[0..2]`) | `0, 0, 64` | RGB clear colour of space. | [L290](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L290) |
| `space_farclip` | float | 61000 (`[Space] default_draw_range` + 1000) | Far clip distance. Values below 1000 are raised to 1000; the draw range becomes the value minus 1000. | [L296](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L296), [SceneObjDraw.cpp:2097](../../src/Freelancer/Client/Space/SceneObjDraw.cpp#L2097) |

The defaults for the far clip are re-applied (`SpaceResetFarClip`) at the start of every system load. The same section is also parsed by Common and Content (see [world-data.md](world-data.md)).

### 1.2 `[Music]`

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `space` | id (`str`) | 0 | Nickname of the music track for ordinary flight. | [L306](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L306) |
| `danger` | id (`str`) | 0 | Track when hostile ships are near. | [L308](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L308) |
| `battle` | id (`str`) | 0 | Track during combat. | [L310](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L310) |
| `explore` | (value unused) | - | Obsolete. Logs the warning "explore music is obsolete in system file %s, valid types are space, danger and battle". | [L312](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L312) |

The three ids are zeroed each time a system is entered ([L860](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L860)) and are given to the music state machine ([L1014](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L1014)); a scripted override takes precedence, and a zone with a `music` key (zone property mask 0x400000) at the player's position replaces the `space` track. The nicknames are sound-archetype nicknames (see [client-audio-misc.md](client-audio-misc.md)); their existence is not checked at load time.

### 1.3 `[Archetype]` (preload list)

Pins archetypes and sounds so they are resident before the player arrives. The section is repeatable and every key may repeat; each occurrence adds one entry. Entries are released again when the system is left (`ReleaseSystemPreloads`, [L498](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L498)).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `snd` | id (`str`) | - | Sound nickname to preload (client sound archetype). | [L324](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L324) |
| `voice` | id (`str[0]`), id (`str[1]`) | - | `voice = <voice nickname>, <message nickname>`. A voice that does not exist logs "Voice %u is invalid"; a message that does not exist in that voice logs "Voice message %u is invalid for voice %u". | [L332](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L332), [L199](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L199) |
| `ship` | id (`str`) | - | Ship archetype nickname. | [L342](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L342) |
| `equipment` | id (`str`) | - | Equipment archetype nickname. | [L344](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L344) |
| `simple` | id (`str`) | - | Simple (explosion/debris) archetype nickname. | [L346](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L346) |
| `solar` | id (`str`) | - | Solar archetype nickname. | [L348](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L348) |
| `asteroid` | id (`str`) | - | Asteroid archetype nickname. | [L350](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L350) |

Any other key logs the warning "unknown (or old-style) preload archetype (<line>)". A name that is not a known archetype of that kind logs "Failed to preload archetype". Names are looked up in what the archetype files have already loaded ([archetypes-and-equipment.md](archetypes-and-equipment.md)).

### 1.4 `[Ambient]`

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `color` | byte x3 (`float[0..2]`) | `0, 0, 0` | System ambient light RGB. The renderer adds the user's ambient game option (clamped at 255). | [L376](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L376), [L833](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L833) |

### 1.5 `[Background]` (star sphere meshes)

At the start of each `[Background]` section all three layer names are reset to the empty string, so a section replaces the previous one completely ([L384](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L384)). Each value is the name of a mesh (model archetype) loaded as a star-sphere layer; a name that cannot be loaded logs the error "couldnt create starsphere %s" when the layer is first needed.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `nebulae` | str (whole value) | empty | Nebula layer (layer 0). | [L396](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L396) |
| `basic_stars` | str (whole value) | empty | Basic star layer (layer 1). | [L392](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L392) |
| `complex_stars` | str (whole value) | empty | Complex star layer (layer 2). | [L394](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L394) |
| `file` | str (whole value) | empty | Alias: writes layer 2, exactly like `complex_stars`; the last of the two keys in the file wins. | [L398](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L398) |

The [star-sphere detail setting](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L730) selects the visible layers.

| Detail | Visible layers |
|---|---|
| Up to 0.001 | None |
| Above 0.001 through 0.5 | Nebulae |
| Above 0.5 through 0.75 | Basic stars and nebulae |
| Above 0.75 | Complex stars and nebulae |

The renderer draws basic stars first, then complex stars, then nebulae. When game option 0x19 (`[BACKGROUND]`) or 0x1a (`STARS`) is 0, `StarSphereDraw` draws no layer.

### 1.6 `[Dust]`

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `spacedust` | str (whole value) | empty | Name of the system-wide space dust effect, handed to `SpaceDustSetSystemDust`. (The zone-level `spacedust` key is read by Common, see [world-data.md](world-data.md).) | [L408](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L408) |

### 1.7 `[LightSource]`

Each `[LightSource]` section creates one game light, feeds every key to the light parser below and then enables the light ([StarSys.cpp:413](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L413), `CGameLight::Load` [GameLight.cpp:663](../../src/Freelancer/Client/Common/Graphics/GameLight.cpp#L663)). Key names here are compared with a case-insensitive string compare; an unrecognised key is ignored without a message. Positional numbers are read with `atof` on the comma-separated value text (`ValueNum`, [INIReader.cpp:317](../../src/Game/Common/INI/INIReader.cpp#L317)), so hexadecimal and base-N forms that `GetValueFloat` accepts are **not** understood here.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `type` | enum, one word | none (-1) | `AMBIENT`, `POINT`, `CONE` or `DIRECTIONAL` (case-insensitive; internal ids -2, 1, 2, 3). Anything else logs the error "invalid [LightSource] type = '%s'" and sets type -1. Set it before `pos`/`direction`: those keys behave differently per type. | [L709](../../src/Freelancer/Client/Common/Graphics/EngineLight.cpp#L709), [L552](../../src/Freelancer/Client/Common/Graphics/EngineLight.cpp#L552) |
| `pos` | number x3 | `0, 0, 0` | Light position. The Z axis is negated for the Direct3D copy; for `DIRECTIONAL` lights only the stored position changes. | [L664](../../src/Freelancer/Client/Common/Graphics/EngineLight.cpp#L664) |
| `range` | number | 0 | `Range` in metres of the Direct3D light: a point or cone light does not light vertices farther away than this. | [L681](../../src/Freelancer/Client/Common/Graphics/EngineLight.cpp#L681) |
| `color` | number x3 | `1, 1, 1` | RGB in 0..255; clamped to 0..255 per channel and stored in whole 1/255 steps. | [L687](../../src/Freelancer/Client/Common/Graphics/EngineLight.cpp#L687) |
| `attenuation` | number x3 | `0, 1, 0` | The Direct3D `Attenuation0`, `Attenuation1` and `Attenuation2` of the light: at distance d the light is scaled by 1 / (a0 + a1*d + a2*d^2). | [L715](../../src/Freelancer/Client/Common/Graphics/EngineLight.cpp#L715) |
| `direction` | number x3 | none | Direction vector, normalised on read (a zero vector divides by zero, not guarded). Ignored for the Direct3D copy of `POINT` lights. | [L725](../../src/Freelancer/Client/Common/Graphics/EngineLight.cpp#L725) |
| `ambient_curve` | str (whole value) | none | Name of a graph (from `igraph.ini`, `[Data] igraph`) stored as the light's ambient curve. An unknown name shows a message box "Error: unknown graph name". | [L752](../../src/Freelancer/Client/Common/Graphics/EngineLight.cpp#L752) |
| `atten_curve` | graph name (`str[0]`), optional type (`str[1]`) | none | `atten_curve = <graph>[, <type>]`. The optional second parameter is a light type (same words as `type`) applied first. The graph becomes the distance falloff curve (evaluated over `0..range`); on an `AMBIENT` light it is stored as the ambient curve instead. Unknown graph: message box. | [L770](../../src/Freelancer/Client/Common/Graphics/EngineLight.cpp#L770) |
| `color_curve` | graph name (`str[0]`), number (`[1]`) | none | `color_curve = <graph>, <period seconds>`: the graph's colour multiplies the light colour over time; the time wraps at the period. Unknown graph: message box. | [L780](../../src/Freelancer/Client/Common/Graphics/EngineLight.cpp#L780) |

Graph names are defined by `[IGraph]` sections of `igraph.ini` (see [client-audio-misc.md](client-audio-misc.md#8-graph-library-igraph)).

### 1.8 `[Object]` (client half)

`[Object]` sections are read three times: by Common (`CSolar::ReadObj`, which creates the object from its own keys such as `nickname`, `pos`, `archetype`. See [world-data.md](world-data.md)), by the client pre-pass (`archetype`, section 1), and by the client solar game object `CClientSolarGameobj::ReadINI` ([ClientSolarGameobj.cpp:319](../../src/Freelancer/Client/Space/Objects/ClientSolarGameobj.cpp#L319)), which re-reads the same section after Common finished ([SolarWorld.cpp:32](../../src/Freelancer/Client/Space/Environment/SolarWorld.cpp#L32)). The client half tests the keys below in this order and the first matching key wins. Every other key is ignored.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `archetype` | solar nickname (`str`) | - | Pre-pass only: pins the solar archetype while the system loads. An unknown nickname logs the error "unknown Solar archetype (%s)" and is not guarded afterwards. | [StarSys.cpp:239](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L239) |
| `ring` | `str[0]`, `str[1]` | - | `ring = <zone nickname>, <ini file>`: creates a texture-panel ring around the named zone of this system, read from the INI file (data-path relative). Repeatable; each key creates one ring. A ring whose zone the system does not have is left out with an error in the log. The ring file format (`[TexturePanels]`, `[Exterior]`, `[Clouds]`) is read by `CTexturePanels::Load` ([TexturePanels.cpp:881](../../src/Freelancer/Client/Space/Environment/TexturePanels.cpp#L881)); see [client-audio-misc.md](client-audio-misc.md). | [L325](../../src/Freelancer/Client/Space/Objects/ClientSolarGameobj.cpp#L325) |
| `burn_color` | float x3 | unset | Burn colour of the object, 0..255 per channel (divided by 255 on read). | [L344](../../src/Freelancer/Client/Space/Objects/ClientSolarGameobj.cpp#L344) |
| `dock_script` | str (whole value) | empty | Stored as the object's dock script name; truncated to 259 characters. | [L356](../../src/Freelancer/Client/Space/Objects/ClientSolarGameobj.cpp#L356) |
| `voice` | id (`str`) | 0 | Voice nickname stored on the solar object. | [L360](../../src/Freelancer/Client/Space/Objects/ClientSolarGameobj.cpp#L360) |
| `jump_effect` | id (`str`) | 0 (uses `jump_effect_default`) | Nickname of a `[JumpGateEffect]` block of the jump-effect file ([client-world-fx-effects.md](client-world-fx-effects.md)). | [L367](../../src/Freelancer/Client/Space/Objects/ClientSolarGameobj.cpp#L367) |
| `star` | str (whole value) | - | Nickname of a `[star]` block of `solar\StarArch.ini` (section 2). Creates a star sphere for this object. | [L371](../../src/Freelancer/Client/Space/Objects/ClientSolarGameobj.cpp#L371) |

After the keys, `ReadINI` stores the nebula that contains the object's position (`StarSysFindNebula`).

### 1.9 `[TexturePanels]`

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `file` | str (whole value) | - | Shape-library INI (`[Texture]`/`[Shape]` records) added to the system's shape database. Repeatable; resolved with `GetFullFilename`. Format: [client-audio-misc.md](client-audio-misc.md#5-shape-databases-texture-and-shape). | [L430](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L430) |

### 1.10 `[Asteroids]`

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `file` | str (whole value), max 255 chars | empty | Asteroid field INI (section 3), data-path relative. | [L447](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L447) |
| `zone` | str (whole value), max 63 chars | empty | Nickname of the zone of this system that the field fills. The last `file` and the last `zone` of the section are used, so one section creates exactly one field. | [L449](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L449) |

The first `[Asteroids]` section of a load also loads Common's asteroid data for the system (`CmnAsteroid::Load`). A zone that does not exist logs the error "AsteroidField (%s) linked to missing Zone (%s)" and the field is not loaded. The server and Common read the same section ([server.md](server.md), [world-data.md](world-data.md)).

### 1.11 `[Nebula]`

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `file` | str (whole value), max 255 chars | - | Nebula INI (section 4), data-path relative. Every `file` key creates a new nebula object; if a section contains several, only the last one is loaded (the earlier ones are dropped without being freed). No `file` key means nothing is loaded. | [L463](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L463) |
| `zone` | str (whole value), max 63 chars | empty | Nickname of the zone that bounds the nebula (last occurrence wins). A missing zone logs the error "Nebula linked to missing Zone (%s)"; the loader then continues without a guard. | [L470](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L470) |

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

An object gets a visible star when its `[Object]` has `star = <nickname>` (section 1.8). The client loads `solar\StarArch.ini` as a shape library at the start of every space entry (`LoadSolarStarArchINI`, [StarSphere.cpp:2515](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L2515)); the same file also holds the `[star]`, `[star_glow]`, `[lens_glow]`, `[lens_flare]` and `[spines]` records described here, read by `CStarSphere::Load` ([StarSphere.cpp:1472](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L1472)). Shape names used below are `[Shape]` names of that same file (format in [client-audio-misc.md](client-audio-misc.md#5-shape-databases-texture-and-shape)).

**Put `nickname` first in all five record types.** For each section of the requested type, the reader compares only the first `nickname`, ignoring case. It applies the keys after the first matching nickname, skips earlier keys and ignores later definitions. Missing records or files produce no warning.

### 2.1 `[star]`

Selected by the `star =` nickname of the object.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `nickname` | str (whole value) | - | Record key. | [L1500](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L1500) |
| `radius` | float | 1000 | Radius of the star in metres. | [L1513](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L1513) |
| `star_glow` | str (whole value) | built-in glow | Nickname of a `[star_glow]` block (outer glow billboard). Applied once: after one succeeds, later `star_glow` keys are ignored; a failed lookup can be retried by a later key. | [L1517](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L1517) |
| `star_center` | str (whole value) | none | Nickname of a `[star_glow]` block used as the bright centre. Every occurrence replaces the previous one; a failed lookup leaves no centre. | [L1523](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L1523) |
| `lens_glow` | str (whole value) | built-in body | Nickname of a `[lens_glow]` block (corona/body). Applied once, as for `star_glow`. | [L1545](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L1545) |
| `lens_flare` | str (whole value) | empty flare | Nickname of a `[lens_flare]` block. Applied once. | [L1540](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L1540) |
| `spines` | str (whole value) | empty | Nickname of a `[spines]` block. Applied once. | [L1550](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L1550) |
| `intensity_fade_in` | float | 1.0 | Seconds for the star to fade in; exactly 0 is replaced by 1e-7. | [L1555](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L1555) |
| `intensity_fade_out` | float | 1.0 | Seconds to fade out; exactly 0 becomes 1e-7. | [L1562](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L1562) |
| `zone_occlusion_fade_in` | float | 2.0 | Fade-in time of the sun's zone occlusion. Stored into the zone-occlusion fade-in field (the original mistakenly stored it into the intensity fade-in field and left zone occlusion at 2.0; see CB-025 in [retail_bugs_fixed.md](../retail_bugs_fixed.md)). Exactly 0 is replaced by 1e-7. | [L1569](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L1569) |
| `zone_occlusion_fade_out` | float | 2.0 | The same for the fade-out field. | [L1577](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L1577) |

### 2.2 `[star_glow]`

Used for both `star_glow` and `star_center` ([StarSphere.cpp:1993](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L1993)). Colours are plain floats (0..1), not 0..255.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `nickname` | str (whole value) | - | Record key (see lookup rule). | [L2010](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L2010) |
| `shape` | str (whole value), max 31 chars | empty | Shape name in the StarArch shape library. | [L2022](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L2022) |
| `scale` | float | 1.0 | Size multiplier (times the star radius). | [L2035](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L2035) |
| `inner_color` | float x3 | `1, 1, 1` | Colour at the centre of the billboard. | [L2039](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L2039) |
| `outer_color` | float x3 | `1, 1, 1` | Colour at the rim. | [L2048](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L2048) |
| `alpha` | float | 1.0 | Read and stored; no code uses it. The billboard alpha comes from the caller: 1 for the normal draw, `[NebulaLight] sun_burnthrough_intensity` * inside fade through a nebula (`StarGlowDesc::DrawBillboard`). | [L2057](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L2057) |

### 2.3 `[lens_glow]`

[StarSphere.cpp:2071](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L2071). After the block is read, the blended colour is recomputed from `inner_color`, `outer_color` and `interior_tween` and the corona geometry is rebuilt.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `nickname` | str (whole value) | - | Record key. | [L2088](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L2088) |
| `shape` | str (whole value), max 31 chars | empty | Shape name. | [L2100](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L2100) |
| `radius_scale` | float | 2.0 | Corona size relative to the star's on-screen size (multiplies the star's pixel scale). | [L2115](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L2115) |
| `inner_color` | float x3 | `1, 1, 1` | Inner colour (0..1). | [L2119](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L2119) |
| `outer_color` | float x3 | `1, 1, 1` | Outer colour (0..1). | [L2128](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L2128) |
| `glow_fade_in_seconds` | float | 0.25 | Seconds a corona sample takes to rise from 0 to full alpha when the occlusion in front of it clears (`SunEffectBody::UpdateOcclusion`, step `dt / glow_fade_in_seconds`). | [L2137](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L2137) |
| `glow_fade_out_seconds` | float | 0.25 | Seconds a corona sample takes to fall from full alpha to 0 when it becomes occluded. | [L2141](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L2141) |
| `interior_tween` | float | 0.5 | Blend factor between the inner and outer colour for the interior slots; also the inner/outer radius fraction of the interior ring. Not validated. | [L2145](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L2145) |
| `interior_ray_tween` | float | 1.0 | Scale applied to the on-screen offsets of the outer corona points (used from detail level 3). Not validated. | [L2149](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L2149) |
| `max_LOD` | float, converted to unsigned | 5 | Highest corona detail level; the active level is also lowered by the `SunEffect` performance setting. Not validated (negative values are undefined). | [L2153](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L2153) |

### 2.4 `[lens_flare]`

[StarSphere.cpp:2287](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L2287). The previous bead list is freed when the block is looked up, even if the lookup then fails.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `nickname` | str (whole value) | - | Record key. | [L2306](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L2306) |
| `bead` | float x6 | - | One flare bead per key (repeatable). The six numbers are stored unchanged; the code does not name them. | [L2318](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L2318) |
| `min_radius` | float | 5.0 | Lower bound of the flare radius. | [L2325](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L2325) |
| `max_radius` | float | 800 | Upper bound of the flare radius. | [L2329](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L2329) |
| `shape` | str (whole value), max 31 chars | empty | Shape name of the bead texture. | [L2333](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L2333) |

### 2.5 `[spines]`

[StarSphere.cpp:2374](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L2374). The spine list is freed when the block is looked up.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `nickname` | str (whole value) | - | Record key. | [L2394](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L2394) |
| `radius_scale` | float | 1.0 | Multiplier applied to the first two numbers of every spine after the block is read. | [L2406](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L2406) |
| `shape` | str (whole value), max 31 chars | empty | Shape name. | [L2410](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L2410) |
| `min_radius` | float | 1.0 | Lower bound of the spine radius. | [L2425](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L2425) |
| `max_radius` | float | 1000 | Upper bound. | [L2429](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L2429) |
| `spine` | float x9 | - | One spine per key (repeatable), nine numbers stored in order (not named in the code). The spines are spread evenly around a circle in file order (angle `2*pi*index/count`). | [L2433](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L2433) |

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

The [client](../../src/Freelancer/Client/Space/Environment/CliAsteroid.cpp#L477) reads visual settings. The [server](server.md#asteroid-fields-on-the-server) reads `cube_size`, `fill_dist` and `empty_cube_frequency` from `[Field]`. Both use [`AsteroidField::Load`](../../src/Game/Common/Objects/AsteroidField.cpp#L103) for the [shared sections](archetypes-ships-solars-asteroids.md) `[Cube]`, `[Exclusion Zones]` and `[LootableZone]`.

**Section order matters.**

* Put `[TexturePanels]` before any band or billboard that uses its shapes. Shape names resolve immediately.
* Put `[Field]` before `[Band]` and `[AsteroidBillboards]` so both receive its tint. Exclusion bands receive the final tint after loading.
* A missing file leaves the field registered and logs `asteroid field ini file (%s) could not be opened`. A field without a zone logs `Asteroid field (%s) must be hooked up to a zone`.
* Unknown sections and keys have no effect. Integer conversions truncate toward zero.

### 3.1 `[TexturePanels]`

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `file` | str (whole value) | - | Shape-library INI for this field (`GetFullFilename`). Repeatable. | [L523](../../src/Freelancer/Client/Space/Environment/CliAsteroid.cpp#L523) |

### 3.2 `[Field]`

[ParseFieldSection, CliAsteroid.cpp:404](../../src/Freelancer/Client/Space/Environment/CliAsteroid.cpp#L404).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `cube_size` | float, truncated to int | 250 | Edge length of one cube of the field; also handed to Common's field loader. | [L413](../../src/Freelancer/Client/Space/Environment/CliAsteroid.cpp#L413) |
| `fill_dist` | float, truncated to int | 1200 | Distance around the camera in which cubes are populated; multiplied by the detail-slider scale before it is given to the common field. | [L417](../../src/Freelancer/Client/Space/Environment/CliAsteroid.cpp#L417) |
| `LOD` | float, truncated to int | 0 | Level of detail forced on the asteroid meshes; clamped to `0..(lod count - 1)` of each mesh when applied. | [L421](../../src/Freelancer/Client/Space/Environment/CliAsteroid.cpp#L421) |
| `tint_field` | float x3 (0..255) | `1, 1, 1` (after /255) | Sets **both** diffuse and ambient tint (each /255). | [L426](../../src/Freelancer/Client/Space/Environment/CliAsteroid.cpp#L426) |
| `diffuse_color` | float x3 (0..255) | `1, 1, 1` | Diffuse tint only; later of `tint_field`/`diffuse_color` wins. | [L438](../../src/Freelancer/Client/Space/Environment/CliAsteroid.cpp#L438) |
| `ambient_color` | float x3 (0..255) | `1, 1, 1` | Ambient tint only. | [L444](../../src/Freelancer/Client/Space/Environment/CliAsteroid.cpp#L444) |
| `ambient_increase` | float x3, truncated to bytes | `0, 0, 0` | Extra ambient added to bands (each /255 when applied). | [L450](../../src/Freelancer/Client/Space/Environment/CliAsteroid.cpp#L450) |
| `empty_cube_frequency` | float | 0 | Fraction of cubes left empty. The [server](server.md#asteroid-fields-on-the-server) uses the same fraction in multiplayer. | [L456](../../src/Freelancer/Client/Space/Environment/CliAsteroid.cpp#L456) |
| `max_alpha` | float | 1.0 | Maximum alpha of the field's asteroids (the "full" alpha before fading). Not validated. | [L460](../../src/Freelancer/Client/Space/Environment/CliAsteroid.cpp#L460) |
| `test_asteroid_placement` | presence only | off | The value is ignored. When present, the near-asteroid draw pass returns at once ([L1648](../../src/Freelancer/Client/Space/Environment/CliAsteroid.cpp#L1648)): the cube asteroids are not drawn (a placement-debug switch). | [L464](../../src/Freelancer/Client/Space/Environment/CliAsteroid.cpp#L464) |
| `contains_fog_zone` | presence only | off | The value is ignored. When present and the camera is inside a nebula, the field's ambient pass takes its fog factor from that nebula ([L1190](../../src/Freelancer/Client/Space/Environment/CliAsteroid.cpp#L1190)). | [L468](../../src/Freelancer/Client/Space/Environment/CliAsteroid.cpp#L468) |

### 3.3 `[Band]` and `[ExclusionBand]`

A band is a ring of "spoke" meshes around the zone. `[Band]` (at most one is meaningful; a later one re-parses into the same band) belongs to the field's own zone ([L534](../../src/Freelancer/Client/Space/Environment/CliAsteroid.cpp#L534)); each `[ExclusionBand]` creates an additional band and takes the zone named by its `zone` key ([L548](../../src/Freelancer/Client/Space/Environment/CliAsteroid.cpp#L548)). Both use the same value parser ([AsteroidBand::ParseINI, L115](../../src/Freelancer/Client/Space/Environment/AsteroidBand.cpp#L115)).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `shape` | str (whole value) | none | Shape name in the field's shape library. A name that is not found logs the shape-library warning and leaves no shape. | [L127](../../src/Freelancer/Client/Space/Environment/AsteroidBand.cpp#L127) |
| `texture_aspect` | float | 1.0 (the stored value is the key times 1.15) | Aspect ratio of one spoke; the ring circumference is divided by `aspect * height` to get the number of ring points. | [L132](../../src/Freelancer/Client/Space/Environment/AsteroidBand.cpp#L132), [L600](../../src/Freelancer/Client/Space/Environment/AsteroidBand.cpp#L600) |
| `height` | float | 1000 | Height of a spoke. The four `fade` distances are multiplied by it when the band is built, and it is then halved for use. | [L138](../../src/Freelancer/Client/Space/Environment/AsteroidBand.cpp#L138), [L636](../../src/Freelancer/Client/Space/Environment/AsteroidBand.cpp#L636) |
| `offset_dist` | float | 0 | Distance mode: the ring radius is the zone size (per axis, X and Z) **minus** this value. Clears the percent mode. | [L142](../../src/Freelancer/Client/Space/Environment/AsteroidBand.cpp#L142), [L667](../../src/Freelancer/Client/Space/Environment/AsteroidBand.cpp#L667) |
| `offset_percent` | float | - | Percent mode: the ring radius is the zone size **times** this value (1.0 = the zone edge). The last of `offset_dist`/`offset_percent` in the section selects the mode. | [L147](../../src/Freelancer/Client/Space/Environment/AsteroidBand.cpp#L147), [L662](../../src/Freelancer/Client/Space/Environment/AsteroidBand.cpp#L662) |
| `color_shift` | float x3 | `1, 1, 1` | Per-channel multiplier of the band tint. | [L152](../../src/Freelancer/Client/Space/Environment/AsteroidBand.cpp#L152) |
| `fade` | float x4 | `1500, 2500, 100000, 130000` | Four distances a, b, c, d, **in units of the band `height`** (they are multiplied by it). A spoke is invisible nearer than `a`, fades in between `a` and `b`, is fully visible from `b` to `c`, fades out between `c` and `d` and is invisible beyond `d`. Not validated (ascending order is assumed). | [L158](../../src/Freelancer/Client/Space/Environment/AsteroidBand.cpp#L158), [L401](../../src/Freelancer/Client/Space/Environment/AsteroidBand.cpp#L401) |
| `vert_increase` | float, truncated to int | 1 | Multiplier of the number of ring points; values below 1 are raised to 1. | [L165](../../src/Freelancer/Client/Space/Environment/AsteroidBand.cpp#L165) |
| `render_parts` | float, truncated to int | 1 | Number of parts the ring is split into for drawing; values below 1 are raised to 1 and the value is limited to half the number of ring points. | [L172](../../src/Freelancer/Client/Space/Environment/AsteroidBand.cpp#L172), [L752](../../src/Freelancer/Client/Space/Environment/AsteroidBand.cpp#L752) |
| `cull_mode` | float, truncated to int | 0 | Culling mode of the band mesh (passed through; the accepted numbers are not checked). | [L179](../../src/Freelancer/Client/Space/Environment/AsteroidBand.cpp#L179) |
| `ambient_intensity` | float | 1.0 | Ambient lighting multiplier. | [L183](../../src/Freelancer/Client/Space/Environment/AsteroidBand.cpp#L183) |
| `zone` (`[ExclusionBand]` only) | str (whole value) | field zone | Zone nickname of the exclusion zone this band surrounds; repeatable, the last valid one wins. An unknown zone logs "Exband (exclusion zone band) linked to missing Zone (%s)". | [L567](../../src/Freelancer/Client/Space/Environment/CliAsteroid.cpp#L567) |

### 3.4 `[AsteroidBillboards]`

Distant billboard rocks ([AsteroidBillboardBlock::ParseINI, L1120](../../src/Freelancer/Client/Space/Environment/AsteroidBillboardBatch.cpp#L1093)). Read once; a later section re-parses into the same block.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `shape` | str (whole value) | none | Shape name in the field's shape library. | [L1103](../../src/Freelancer/Client/Space/Environment/AsteroidBillboardBatch.cpp#L1103) |
| `count` | float, truncated to int | 100 | Number of billboard rocks. The field may raise it to the exclusion manager's maximum. | [L1109](../../src/Freelancer/Client/Space/Environment/AsteroidBillboardBatch.cpp#L1109) |
| `size` | float x2 | 500 / 100 | Minimum and maximum rock size. The two parameters are swapped when the second is smaller, so order does not matter. | [L1113](../../src/Freelancer/Client/Space/Environment/AsteroidBillboardBatch.cpp#L1113) |
| `start_dist` | float | 1500 | Nearest depth in metres of the billboard sphere ahead of the camera, times `0.75 + 0.25 * detail^2`. With that depth a, the sphere has radius r = a*tan 35 degrees / (1 - tan 35 degrees) and spans the depths a to a + 2r (`EnsureRocks`). The sphere is computed only for values above 0. | [L1126](../../src/Freelancer/Client/Space/Environment/AsteroidBillboardBatch.cpp#L1126) |
| `fade_dist_percent` | float | 0.3 | Width of the fade band inside the sphere surface as a fraction of the sphere radius: a billboard in the band fades out toward the surface. Beyond the sphere centre the band widens with depth to `(1 + fade_dist_percent) / 2` of the radius at the far edge (`FadeRock`). Clamped to `0..1`. | [L1130](../../src/Freelancer/Client/Space/Environment/AsteroidBillboardBatch.cpp#L1130) |
| `ambient_intensity` | float | 1.0 | Ambient lighting multiplier. | [L1139](../../src/Freelancer/Client/Space/Environment/AsteroidBillboardBatch.cpp#L1139) |
| `color_shift` | float x3 | `1, 1, 1` | Per-channel multiplier of the tint. | [L1143](../../src/Freelancer/Client/Space/Environment/AsteroidBillboardBatch.cpp#L1143) |

### 3.5 `[DynamicAsteroids]`

Moving asteroids that are spawned around the camera ([CliDynamicAsteroid::ParseINI, CliDynamicAsteroidGameobj.cpp:394](../../src/Freelancer/Client/Space/Environment/CliDynamicAsteroidGameobj.cpp#L394)). Each section creates one manager. The tint of the enclosing field is applied to it after parsing.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `asteroid` | str[0] | none | Nickname of a `[DynamicAsteroid]` archetype ([archetypes-ships-solars-asteroids.md](archetypes-ships-solars-asteroids.md)). A miss logs the warning "dynamic asteroid archetype (%s) not found" and nothing is spawned. | [L398](../../src/Freelancer/Client/Space/Environment/CliDynamicAsteroidGameobj.cpp#L398) |
| `count` | float, truncated to int | 10 | Number of simultaneously live asteroids; scaled by the asteroid detail setting (`count * scale + 0.5`, scale between 0.5 and 1) before use. | [L417](../../src/Freelancer/Client/Space/Environment/CliDynamicAsteroidGameobj.cpp#L417) |
| `placement_radius` | float | 150 | Radius around the camera in which asteroids are placed; an inner radius of 70% of it is derived. | [L421](../../src/Freelancer/Client/Space/Environment/CliDynamicAsteroidGameobj.cpp#L421) |
| `max_velocity` | float | 50 | Upper bound of the random linear speed. | [L428](../../src/Freelancer/Client/Space/Environment/CliDynamicAsteroidGameobj.cpp#L428) |
| `max_angular_velocity` | float | 5 | Upper bound of the random spin. | [L432](../../src/Freelancer/Client/Space/Environment/CliDynamicAsteroidGameobj.cpp#L432) |
| `color_shift` | float x3 | `1, 1, 1` | Per-channel multiplier for the asteroid tint. | [L436](../../src/Freelancer/Client/Space/Environment/CliDynamicAsteroidGameobj.cpp#L436) |
| `zone` | str (whole value) | field zone | The field loader reads the spawn zone in a second pass. The last valid zone wins. Unknown names log "DynamicAsteroids, linked to missing Zone (%s)". Without a valid name, asteroids spawn in the field's own zone. | [CliAsteroid.cpp:617](../../src/Freelancer/Client/Space/Environment/CliAsteroid.cpp#L617) |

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

**Put `[TexturePanels]` before `[Exterior]` and `[Clouds]`.** [`CNebulaEffect::Load`](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L621) applies sections in file order and looks up each shape immediately. If the file cannot be read, the client logs `unable to open nebula file %s` and creates the nebula with default settings.

* Colours use `0..255` values divided by 255 unless stated otherwise.
* Switches truncate to integers before the client tests for a non-zero value. For example, `0.5` leaves a switch off.
* The loader skips unknown sections and ignores all keys in `[ObjectFog]`.

| Section | Purpose |
|---|---|
| `[TexturePanels]` | Shape libraries for the nebula. |
| `[Exterior]` | Cloud sprites that form the nebula's outer surface. |
| `[Clouds]` | One cloud layer of puff sprites inside the nebula (repeatable; each creates a layer). |
| `[Fog]` | Fog parameters inside the nebula. |
| `[Lightning]`, `[BackgroundLightning]`, `[DynamicLightning]` | Three independent lightning effects. |
| `[NebulaLight]` | Ambient light and sun burn-through. |
| `[Exclusion Zones]` | Zones in which the nebula is thinned out. |

### 4.1 `[TexturePanels]`

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `file` | str (whole value) | - | Shape-library INI (`GetFullFilename`). Repeatable. | [L696](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L696) |

### 4.2 `[Exterior]`

[ParseExteriorSection, L320](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L320). Defaults are those set when the nebula is created (`CNebulaEffect::CNebulaEffect`, `Load`).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `bit_radius` | float | unset | Radius in metres of an exterior bit (a camera-facing quad), before the random variation and the Nebula detail scale (`Rebuild`). Each bit is also moved `move_bit_percent * bit_radius` from the zone surface toward the centre. | [L324](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L324) |
| `color` | float x3 (/255) | unset | Vertex colour of every exterior bit (`DrawExteriorBits`). The fill sheets use `[Fog] color` instead. | [L328](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L328) |
| `shape` | str (whole value) | - | Adds one shape (shape-library name). At most eight are kept; further `shape` keys are ignored. A missing shape yields a null entry and the library's warning. | [L332](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L332) |
| `shape_weights` | float, one parameter per shape read so far | all 1.0 | Relative selection weight of each shape; must come after the `shape` keys. | [L351](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L351) |
| `fill_shape` | str (whole value) | none | Texture of the two crossing fill sheets through the zone centre, 1.15 times the zone size and coloured with `[Fog] color`, drawn while the camera's inside fade is below 1 (`DrawFillSheets`). Without it no sheets are drawn. | [L357](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L357) |
| `plane_slices` | float, truncated to int | 1 | Number of latitude rings of exterior bits (`Rebuild`); 0 or less creates no bits. | [L362](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L362) |
| `min_bits` | float, truncated to int | 4 | Number of bits in the first and last ring. The rings in between step linearly to `max_bits`. Both counts are scaled by the Nebula detail option (0.35 at detail 0). | [L366](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L366) |
| `max_bits` | float, truncated to int | 8 | Number of bits in the middle ring. | [L370](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L370) |
| `bit_radius_random_variation` | float | 0 | Relative random size variation; clamped to `0..0.9999` (stored as `1-v` and `1+v`). | [L374](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L374) |
| `equator_bias` | float | stored 0 (equivalent to `equator_bias = 1`) | Pulls the rings toward the equator: ring i points along a direction with height `(2(i+1)/(plane_slices+1) - 1) * (1 - equator_bias)`, so 0 spreads the rings from pole to pole and 1 puts all of them on the equator (`Rebuild`). Not validated. | [L386](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L386) |
| `move_bit_percent` | float | 0.75 | Every bit is moved `move_bit_percent * bit_radius` metres from the zone surface toward the zone centre (`BitShrink`). Not validated. | [L391](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L391) |
| `opacity` | float | 0.75 | Alpha 0..1 of the exterior bits, lowered by the Nebula detail option (to half at detail 0). The bits fade out while the camera's inside fade rises from 0.5 to 1 (`DrawExteriorBits`). | [L395](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L395) |

### 4.3 `[Clouds]`

[NebulaClouds::ParseINI, L594](../../src/Freelancer/Client/Space/Environment/NebulaClouds.cpp#L594). All defaults are re-applied at the start of every `[Clouds]` section. Switch keys (`no_cloud_blend` ... `disable_batcher`) are floats truncated to int, 0 = off.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `puff_count` | float, truncated to int | 0 | Number of puffs in the layer, multiplied by `0.5 + 0.5 *` the Nebula detail option (`RebuildBits`). | [L644](../../src/Freelancer/Client/Space/Environment/NebulaClouds.cpp#L644) |
| `puff_radius` | float | 50 | Half-width in metres of a puff quad. Each puff gets 0.8 to 1.2 times it, scaled down to 0.707 at Nebula detail 0 (`NebulaCloudPuff::Fill`). It also widens the layer's sphere to `max_distance/2 + puff_radius`. | [L648](../../src/Freelancer/Client/Space/Environment/NebulaClouds.cpp#L648) |
| `puff_colora`, `puff_colorb` | float x3 (/255) | unset | The two colours puffs are blended between. **Both spellings fill the next free slot in file order**: the first key read becomes colour 1 (and also seeds colour 2), the second becomes colour 2, further ones are ignored. | [L652](../../src/Freelancer/Client/Space/Environment/NebulaClouds.cpp#L652) |
| `puff_shape` | str (whole value) | - | Adds one puff shape, at most eight; later keys ignored. A missing shape logs "Texture Shape (%s) not found for [Clouds] in file (%s)" and a null shape is still stored. | [L675](../../src/Freelancer/Client/Space/Environment/NebulaClouds.cpp#L675) |
| `puff_weights` | float, one parameter per shape read so far | all 1.0 | Selection weights; normalised to sum 1 after the section. Must come after the `puff_shape` keys. | [L696](../../src/Freelancer/Client/Space/Environment/NebulaClouds.cpp#L696) |
| `puff_opacity` | (value ignored) | - | Recognised but ignored. | [L701](../../src/Freelancer/Client/Space/Environment/NebulaClouds.cpp#L701) |
| `puff_max_alpha` | float | 0.75 | Alpha 0..1 of a puff once the camera's inside fade reaches 0.1. Below that it scales linearly, and the near fade of `DrawClouds` reduces it further. | [L705](../../src/Freelancer/Client/Space/Environment/NebulaClouds.cpp#L705) |
| `puff_drift` | float | 0 | Maximum puff speed in m/s: each puff moves with a random velocity inside a sphere of this radius, drawn again when the puff respawns (`NebulaClouds::Update`). | [L709](../../src/Freelancer/Client/Space/Environment/NebulaClouds.cpp#L709) |
| `lightning_shape` | str[0..3] (four shape names) | null shapes | Four shape names, each up to 31 characters. A miss stores null. Read and stored. No code uses them. | [L713](../../src/Freelancer/Client/Space/Environment/NebulaClouds.cpp#L713) |
| `lightning_color` | float x3 (/255) | unset | Colour added to a puff while it flashes, times a random flicker 0..1 and `lightning_intensity`, clamped at 1 per channel (`PuffDiffuse`). | [L733](../../src/Freelancer/Client/Space/Environment/NebulaClouds.cpp#L733) |
| `lightning_gap` | float | unset | Pause between two flashes of a puff: a random 0.8 to 1.5 times `lightning_gap` seconds (`NebulaClouds::Update`). | [L737](../../src/Freelancer/Client/Space/Environment/NebulaClouds.cpp#L737) |
| `lightning_duration` | float | 0 | Seconds a puff flashes; 0 or less turns the cloud lightning off. | [L741](../../src/Freelancer/Client/Space/Environment/NebulaClouds.cpp#L741) |
| `lightning_size` | float | 1.0 | Read and stored; no code uses it. | [L745](../../src/Freelancer/Client/Space/Environment/NebulaClouds.cpp#L745) |
| `llight_range` | float | 0 | Read and stored. It enters only a nearest-distance value in `NebulaClouds::Update` that no code reads, so it has no effect. | [L749](../../src/Freelancer/Client/Space/Environment/NebulaClouds.cpp#L749) |
| `llight_color` | float x3 (/255) | unset | Read and stored; no code uses it. | [L753](../../src/Freelancer/Client/Space/Environment/NebulaClouds.cpp#L753) |
| `lightning_intensity` | float | 1.0 | Multiplier of `lightning_color` in a flash; 0 or less turns the flash colour off (`PuffDiffuse`). | [L757](../../src/Freelancer/Client/Space/Environment/NebulaClouds.cpp#L757) |
| `max_distance` | float | 1500 | Extent of the cloud volume; puffs are placed within a radius of `max_distance/2 + puff_radius` around the layer centre. | [L761](../../src/Freelancer/Client/Space/Environment/NebulaClouds.cpp#L761) |
| `near_fade_distance` | float x2 | `50, 100` | Two depths in metres along the view direction: a puff nearer than the first is hidden, between the two it fades in (`DrawClouds`). If the second is smaller they are swapped and the warning "near_fade_distances are flipped" is logged. | [L765](../../src/Freelancer/Client/Space/Environment/NebulaClouds.cpp#L765) |
| `no_cloud_blend` | switch | off | Read and stored; no code uses it. | [L780](../../src/Freelancer/Client/Space/Environment/NebulaClouds.cpp#L780) |
| `zwrite_clouds` | switch | off | Read and stored; no code uses it (`DrawClouds` always draws with depth writes off). | [L784](../../src/Freelancer/Client/Space/Environment/NebulaClouds.cpp#L784) |
| `disable_clouds` | switch | off | Read and stored; no code uses it. | [L788](../../src/Freelancer/Client/Space/Environment/NebulaClouds.cpp#L788) |
| `disable_wisps` | switch | not initialised by the loader | Read and stored; no code uses it. | [L792](../../src/Freelancer/Client/Space/Environment/NebulaClouds.cpp#L792) |
| `disable_lightning_flash` | switch | off | Non-zero stops puffs from taking `lightning_color` while they flash (`PuffDiffuse`). | [L796](../../src/Freelancer/Client/Space/Environment/NebulaClouds.cpp#L796) |
| `disable_lightning_bolts` | switch | off | Read and stored; no code uses it. | [L800](../../src/Freelancer/Client/Space/Environment/NebulaClouds.cpp#L800) |
| `disable_batcher` | switch | off | Read and stored; no code uses it. | [L804](../../src/Freelancer/Client/Space/Environment/NebulaClouds.cpp#L804) |

### 4.4 `[Fog]`

[ParseFogSection, L405](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L405).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `distance` | float | 10000 | Length in metres of the fog range: inside the zone the fog ends `near + distance` from the camera, and the camera's inside fade (its depth below the zone surface divided by `near + distance`) reaches 1 at that depth (`CNebulaEffect::Update`). Object ambient reaches `[NebulaLight] ambient` at a depth of `distance`. | [L409](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L409) |
| `near` | float | 0 | Distance in metres from the camera to the fog start inside the zone. Outside, the fog starts at the camera's distance from the zone surface plus `near`. | [L413](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L413) |
| `color` | float x3 (/255) | unset | Fog colour, each channel capped at 1.0. Also the colour of the fill sheets, of the screen overlay whose alpha is the inside fade (`DrawFogOverlay`) and of the clear colour while the camera is fully inside. | [L417](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L417) |

### 4.5 `[Lightning]`

Whole-nebula lightning ([NebulaLightning::LoadINI, L1319](../../src/Freelancer/Client/Space/Environment/NebulaClouds.cpp#L1291)). The loader assigns no defaults: keys that are absent keep whatever the object held. The first flash is scheduled at a random negative countdown scaled by `gap`.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `gap` | float | unset | Sets the first countdown to -0.8 to -1.5 times `gap` seconds. Nothing advances the countdown and `NebulaLightning::Draw` returns because no code loads the lightning texture, so the key has no visible effect. | [L1298](../../src/Freelancer/Client/Space/Environment/NebulaClouds.cpp#L1298) |
| `color` | float x3 (/255) | unset | Read and stored. Only `NebulaLightning::Draw` uses it, which draws nothing (see `gap`). | [L1300](../../src/Freelancer/Client/Space/Environment/NebulaClouds.cpp#L1300) |
| `size` | float | unset | Read and stored; no code uses it. | [L1306](../../src/Freelancer/Client/Space/Environment/NebulaClouds.cpp#L1306) |
| `duration` | float | unset | Read and stored; no code uses it. | [L1308](../../src/Freelancer/Client/Space/Environment/NebulaClouds.cpp#L1308) |

### 4.6 `[BackgroundLightning]`

[L429](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L429): the flashing of the sky behind the nebula.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `gap` | float | 10 | The countdown to the first flash is `gap` seconds. Each later pause between flashes is a random 0.8 to 1.5 times `gap` seconds (`FillFogRGB`). | [L433](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L433) |
| `duration` | float | 0.5 | Seconds a flash lasts; 0 or less turns the background lightning off. | [L439](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L439) |
| `color` | float x3 (/255) | `0.25, 0.25, 0.25` | Colour added to the fog colour during a flash, times a random flicker from 0 to `intensity` each frame and clamped at 1 per channel. The result is the clear colour while the camera is fully inside the nebula (`FillFogRGB`). | [L443](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L443) |
| `intensity` | float | 1.0 | Upper bound of the random flicker factor that multiplies `color`. | [L447](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L447) |

### 4.7 `[DynamicLightning]`

A positive `duration` (default `0.5`) creates a [white directional light](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L455) that illuminates the scene during each flash.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `gap` | float | 3.0 | Pause between flashes: a random 0.8 to 1.5 times `gap` seconds. At each pause the light takes a new random direction (`AmbientTick`). | [L459](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L459) |
| `duration` | float | 0.5 | Seconds the light is on per flash, while the camera is fully inside the nebula; 0 or less creates no light. | [L461](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L461) |
| `color` | float x3 (/255) | `1, 1, 1` | Colour of the directional light, times a random flicker from 0 to `ambient_intensity` each frame and clamped at 1 per channel (`AmbientTick`). | [L463](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L463) |
| `ambient_intensity` | float | 0.25 | Upper bound of the flicker factor that multiplies `color`. It scales the directional light, not the ambient light. | [L465](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L465) |
| `intensity_increase` | float | 0.75 | Added to `ambient_intensity` while a `[BackgroundLightning]` flash is on. | [L467](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L467) |

### 4.8 `[NebulaLight]`

[L473](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L473).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `ambient` | byte x3 | not set (flag off) | Ambient colour inside the nebula (0..255 each, kept as bytes). Giving the key also turns the override on. An object's ambient light blends from the system ambient to this colour by its depth in the zone divided by `[Fog] distance`, reaching it at that depth (`StarSysApplyObjectLighting`). | [L477](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L477) |
| `sun_burnthrough_intensity` | float | 0.5 | Alpha of the sun's glow billboard drawn through the nebula, multiplied by the camera's inside fade. The star centre uses the square of that alpha (`CStarSphere::DrawBillboard`). | [L484](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L484) |
| `sun_burnthrough_scaler` | float | 1.75 | Size of that billboard as a multiple of the star radius (further times the `star_glow` `scale`). | [L488](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L488) |

### 4.9 `[Exclusion Zones]`

[ParseExclusionZonesSection, L498](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L498). This section header has exactly this spelling (with the space). Place `exclusion` before `fog_far` and `zone_shell`. These settings apply to the last valid zone in the section. The remaining three keys apply only after `zone_shell` successfully loads a mesh.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `exclusion` | str (whole value) | - | Zone nickname of this system. An unknown zone logs "AsteroidField linked to missing Exclusion Zone (%s)" (the text says AsteroidField; it is the nebula reader) and is skipped. | [L508](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L508) |
| `fog_far` | float | unset | Fog end in metres inside this exclusion zone: while the camera is in the zone, the nebula's fog end blends toward `fog_far` by the immersion 0..1, when `fog_far` is beyond the fog start (`CNebulaEffect::Update`). | [L523](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L523) |
| `zone_shell` | str (whole value) | none | Mesh name (model archetype) of the shell drawn around the zone. A shell mesh already loaded for this nebula is reused; a mesh that cannot be loaded leaves no shell. | [L530](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L530) |
| `shell_scalar` | float | 1.0 | The shell mesh is scaled by zone radius * `shell_scalar` / 1000, so a mesh of radius 1000 matches the zone at 1.0 (`DrawExclusionShell`). Values below 1.0 are raised to 1.0. | [L581](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L581) |
| `max_alpha` | float | 1.0 | Shell alpha at full fade-in: the alpha is `max_alpha * clamp((immersion - 0.2) * 1.25, 0, 1)`, so the shell appears at immersion 0.2 and reaches `max_alpha` at 1 (`DrawExclusionShell`). Values above 1.0 are lowered to 1.0. | [L590](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L590) |
| `exclusion_tint` | float x3 (/255) | `0, 0, 0`; `1, 1, 1` with `[Fixes] nebula_shell_untinted` of [decomp_extended.ini](decomp_extended.md) (default off) | Tint of the shell; each channel is capped at 1.0. Without this key, the shell defaults to invisible black. Enabling the fix makes untinted shells visible. | [L599](../../src/Freelancer/Client/Space/Environment/NebulaEffect.cpp#L599) |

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
