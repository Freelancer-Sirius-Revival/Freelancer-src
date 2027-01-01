---
title: Adding a system
summary: How a mod adds a star system with INI files. The example is a small system with a sun, a planet and an asteroid field that a pair of jump gates connects with New York.
cover: media/adding-a-system/cover.svg
schematic: media/adding-a-system/schematic.svg
tags: [Modding, Star systems]
audience:
  - modders
symbols:
  - Universe::Startup
  - StarSysLoadINI
  - CmnAsteroid::AsteroidField::Load
  - InitSystemPathTables
  - WriteSystemPathTables
depends_on:
  - system-anatomy
pipeline_test: false
---

## Scope

This guide adds a star system to the game. The example is Halden, a system beside New York with a sun, a planet and an asteroid field. A jump gate in New York leads to it, and a second gate leads back.

| File | Content | Step |
|---|---|---|
| `DATA\UNIVERSE\universe.ini` | Name, file and map position of the system | [1](#/guide/adding-a-system?section=step-1-the-system-in-universe-ini) |
| `DATA\UNIVERSE\SYSTEMS\MOD_SYS01\mod_sys01.ini` (new) | Everything in the system | [2](#/guide/adding-a-system?section=step-2-light-background-and-music), [3](#/guide/adding-a-system?section=step-3-sun-and-planet), [4](#/guide/adding-a-system?section=step-4-the-asteroid-field), [5](#/guide/adding-a-system?section=step-5-the-gates) |
| `DATA\SOLAR\ASTEROIDS\mod_sys01_rocks.ini` (new) | Rocks of the asteroid field | [4](#/guide/adding-a-system?section=step-4-the-asteroid-field) |
| `DATA\UNIVERSE\SYSTEMS\LI01\Li01.ini` | Gate in New York | [5](#/guide/adding-a-system?section=step-5-the-gates) |
| `DATA\UNIVERSE\systems_shortest_path.ini` (delete) | Routes between the systems | [6](#/guide/adding-a-system?section=step-6-the-routes-of-the-nav-map) |
| `EXE\ModSystemText.dll` (new), `EXE\freelancer.ini` | Names and infocards | [7](#/guide/adding-a-system?section=step-7-names-and-infocards) |

The sections refer to each other by nickname:

```mermaid
flowchart LR
  U["[System] mod_sys01<br/>universe.ini"] -->|file| F["mod_sys01.ini"]
  A["[Object] Li01_to_mod_sys01<br/>Li01.ini"] -->|goto| B["[Object] mod_sys01_to_Li01<br/>mod_sys01.ini"]
  B -->|goto| A
  R["[Asteroids]<br/>mod_sys01.ini"] -->|zone| Z["[Zone]<br/>mod_sys01.ini"]
  R -->|file| K["mod_sys01_rocks.ini"]
```

`universe.ini` and `Li01.ini` are binary files. [Turn them into text](../ini/parsers.md#turning-a-bini-file-into-text) before you change them, and keep a copy of the original files. The game reads both forms.

The nickname of a system has at most 15 characters, because the game cuts longer ones in the [route files](../ini/systems-and-bases.md#4-shortest-path-tables-between-systems). Start each new nickname with a prefix of your mod, such as `mod_`, so that it does not replace an original one. The models, sounds and effects of the example are original ones.

The blocks below show the files of a test in the repository. The test jumps to Halden, passes the planet and the field, asks the nav map for a route and jumps back.

## Step 1: The system in universe.ini

Add at the end of `DATA\UNIVERSE\universe.ini`:

:::excerpt tools/harnesses/fl_probe/scenarios/modding/system/universe.ini
from: ^\[System\]
to: ^NavMapScale
:::

- `nickname` must be above `file`, because the game reads the system file at the `file` line. The path of `file` is relative to the folder of `universe.ini`.
- `pos` is the place on the universe map, a grid with the columns and rows 0 to 15. New York is at 7, 8.
- `NavMapScale` enlarges the nav map of the system. With 1 the map reaches 138 km from the centre in each direction, with 3 it reaches 46 km.
- `nav_map = false` leaves the nav map of the system empty, with the text "Nav Map not available".
- A [`[Territory]`](../ini/world-data.md#26-territory-names-on-the-universe-map-and-arrival-captions) section with the system in `systems` can put a name on the universe map and change the caption on arrival.
- `visit = 0` hides the system on the universe map until the player has been there.
- `msg_id_prefix` is the voice line with the name of the system. The original voices have no line for a new system.
- `strid_name` and `ids_info` are the numbers of the texts from step 7.

The [`[System]` reference](../ini/world-data.md#22-system-one-block-per-star-system) documents the keys.

## Step 2: Light, background and music

Create the folder `DATA\UNIVERSE\SYSTEMS\MOD_SYS01` with the file `mod_sys01.ini`. It starts with the sections for the whole system:

:::excerpt tools/harnesses/fl_probe/scenarios/modding/system/system.ini
from: ^\[SystemInfo\]
to: ^atten_curve
:::

- `[Music]` names the tracks for flight, for enemies on the scanner and for combat.
- `[Background]` names three models around the camera: two for the stars and one for the nebulae in the distance. The example uses those of California. Other models are in `DATA\SOLAR\STARSPHERE`.
- `[Ambient]` is the light on the side of an object that faces away from the sun.
- `[LightSource]` lights ships and planets from the position of the sun. Without it they have only the ambient light. The visible sun is an object of its own in step 3.

The [client reference](../ini/client-world-fx.md#1-system-file-client-reader-starsysloadini) documents the sections.

## Step 3: Sun and planet

:::excerpt tools/harnesses/fl_probe/scenarios/modding/system/system.ini
from: ^; Sun and planet
to: ^damage = 2000000
:::

- Positions are in metres from the centre of the system. The map shows x from west to east and z from north to south. y is the height.
- `archetype` is a `[Solar]` section of `DATA\SOLAR\solararch.ini`. The number at the end of the names of suns and planets is the radius in metres.
- `star` draws the glow of the sun. Without a correct `star` the sun is invisible.
- `atmosphere_range` is the distance from the centre at which ships on autopilot fly around the planet. It must be larger than the radius.
- A `[Zone]` with `damage` destroys ships that come too close. The value is the loss of hit points per second.

The references for [objects](../ini/world-data.md#25-object) and [zones](../ini/world-data.md#24-system-file-systemsxx01xx01ini-as-read-by-common) document the keys. A planet with a base needs more sections than this one.

## Step 4: The asteroid field

An asteroid field has a zone in the system file, which gives the place and the shape, and a file of its own with the rocks. The sections in the system file:

:::excerpt tools/harnesses/fl_probe/scenarios/modding/system/system.ini
from: ^; Asteroid field
to: ^property_flags = 65536
:::

- The three values of `size` are the radii of the ellipsoid along x, y and z.
- `property_flags = 64` draws rocks on the nav map. It has no effect on the field itself.
- The second zone is a clearing in the middle. The file of the field names it.

`DATA\SOLAR\ASTEROIDS\mod_sys01_rocks.ini`:

:::excerpt tools/harnesses/fl_probe/scenarios/modding/system/rocks.ini
from: ^\[TexturePanels\]
:::

- The field consists of cubes with an edge of `cube_size` metres. All cubes contain the rocks of `[Cube]`: archetype, position from -1 to 1 and rotation. `empty_cube_frequency` leaves a fifth of the cubes empty.
- `fill_dist` is the distance up to which the game draws the cubes. `[AsteroidBillboards]` draws small pictures of rocks behind them, and `[Band]` the belt that is visible from outside.
- `[TexturePanels]` must be above the sections with a `shape`, because it loads the file with the shapes.

The guide on [asteroid fields and nebulae](#/guide/asteroid-fields-and-nebulae?section=layers-of-an-asteroid-field-file) explains the layers, and the [reference](../ini/client-world-fx.md#3-asteroid-field-files-asteroids-file-) documents the keys. A nebula also has a zone and a file, with `[Nebula]` instead of `[Asteroids]` ([nebula files](../ini/client-world-fx.md#4-nebula-files-nebula-file-)).

## Step 5: The gates

A connection needs two gates, one in each system. The last section of `mod_sys01.ini` leads to New York:

:::excerpt tools/harnesses/fl_probe/scenarios/modding/system/system.ini
from: ^; Gate to New York
:::

Add the other gate at the end of `DATA\UNIVERSE\SYSTEMS\LI01\Li01.ini`:

:::excerpt tools/harnesses/fl_probe/scenarios/modding/system/new_york.ini
from: ^\[Object\]
to: ^loadout
:::

- `goto` names the other system, the gate in it where the ship arrives, and the look of the tunnel.
- `rotate` turns the entrance of the gate to the centre of the system. The second value is the angle of the position, atan2(x, z) in degrees: 135 for x = 20000, z = -20000. A ship on the other side of the gate has to fly around it.
- `loadout` adds turrets and lights, and `reputation` is the faction of the gate.
- `ids_info = 66145` is the original infocard of the jump gates.
- `visit = 1` shows the gate in New York on the nav map from the start. The name of an undiscovered gate is "Unknown Jump Gate".

For a jump hole, write `archetype = jumphole` and leave out `loadout`, `pilot`, `behavior` and `reputation`. The routes of the nav map do not use jump holes.

A system can have at most 10 gates and holes. New York has nine in the original files, so there is room for one more.

## Step 6: The routes of the nav map

The button "Best Path" of the nav map takes the route between two systems from `shortest_legal_path.ini` in `DATA\UNIVERSE`. The original file does not contain the new system, and the nav map answers "No best path."

Delete `DATA\UNIVERSE\systems_shortest_path.ini`. When the player loads or starts a game, the game calculates the routes from the gates and holes of all system files, and writes this file, `shortest_legal_path.ini` and `shortest_illegal_path.ini` again. Delete the file again after each change of a gate or hole.

A mod that is copied into an installation cannot delete a file. Add the three new files to such a mod.

## Step 7: Names and infocards

The texts are in a resource DLL. The gun guide describes [how to build it and how to calculate the numbers](#/guide/adding-a-gun?section=step-6-texts-in-your-own-dll).

:::excerpt tools/harnesses/fl_probe/scenarios/modding/system/text.rc
from: ^STRINGTABLE
:::

Add the DLL at the end of `[Resources]` in `EXE\freelancer.ini`:

```ini
DLL = ModSystemText.dll
```

It is the seventh DLL there, so the text 1 has the number 458753. The files of the system need no line in `freelancer.ini`, because `universe.ini` names the system file and the system file names the field.

## Check in the game

Load a game in New York and fly to the new gate in sector 4E.

:::media media/adding-a-system/planet.jpg
caption: Planet Arlen, seven kilometres from its centre. The light comes from the position of the sun, and the nebulae behind the planet are the background model.
alt: A Starflier seen from behind in front of a green-blue planet. The right side of the planet is lit. Violet and blue nebulae and stars are in the background.
recipe: tools/harnesses/fl_probe/scenarios/modding_system.ini
:::

:::media media/adding-a-system/field.jpg
caption: The asteroid field with the sun behind the ship.
alt: A Starflier seen from behind among brown rocks of different sizes in front of a dark nebula.
recipe: tools/harnesses/fl_probe/scenarios/modding_system.ini
:::

:::media media/adding-a-system/maps.jpg
caption: Left, the nav map of Halden after the flight. The planet and the field are on it because the ship was near them. Right, the last part of the best path from Halden to Planet Manhattan, from the new gate over a trade lane.
alt: Two nav maps. The left one shows a sun in the centre, Planet Arlen, the New York Jump Gate and a group of rocks. The right one shows New York with a violet line from the Halden Jump Gate to Planet Manhattan.
recipe: tools/harnesses/fl_probe/scenarios/modding_system.ini
:::

Fly to the new system through the gate. Search the log `%LOCALAPPDATA%\Freelancer\FLSpew.txt` for `ERROR` and `WARNING` after a visit, because the game reads most of the system file on arrival.

## Mistakes

### Mistakes in the log

The lines are without the time and the source file at their start.

| Mistake | Effect | Line in the log |
|---|---|---|
| No `pos` in `[System]` | Wrong place on the universe map | `..\DATA\universe\universe.ini: [System] mod_sys01 has no pos; it takes the position of the system before it` |
| No `msg_id_prefix` in `[System]` | None, as long as your mod has no voice line for the system | `System "mod_sys01" has no msg_id_prefix information, which it will need to be referred to by space GCS - See TAYBRO` |
| Wrong path of the system file | The ship stays in the jump tunnel | `[System] 0xb070af0e (mod_sys01) names file Systems\MOD_SYS01\mod_sys1.ini, which cannot be opened; the system is empty` |
| Wrong system in `goto` | The gate refuses the ship ("cannot dock") | `Jumpgate has invalid destination: Li1` |
| Wrong gate in `goto` | The ship arrives at another gate of the system | `names arrival object 0x8a820747 in system 0x83a78e4f (Li01), which does not exist; the ship arrives at another gate` |
| Wrong `archetype` | The object is missing | `Archetype "0xb7da5706 (planet_watblucld_2001)" not found while reading Solar object "0xb1e1ee00 (mod_sys01_planet)"` |
| Wrong `star` | The sun is invisible | `..\DATA\universe\Systems\MOD_SYS01\mod_sys01.ini: [Object] 0x9f7c1847 (mod_sys01_sun) names star med_yellow_sn, which stararch.ini does not have; the star is invisible` |
| Wrong `reputation` | The gate belongs to no faction | `..\DATA\universe\Systems\MOD_SYS01\mod_sys01.ini: [Object] mod_sys01_to_Li01 names reputation li_p_gr, which does not exist; the object has no reputation` |
| Wrong `pilot` | The gate has no pilot | `..\DATA\universe\Systems\MOD_SYS01\mod_sys01.ini: [Object] mod_sys01_to_Li01 names pilot pilot_solar_eas, which does not exist; the object has no pilot` |
| Wrong `loadout` | The gate has no turrets and lights | `0xbc7efe09 (mod_sys01_to_Li01): Unable to find [Loadout] 0xbe6e16cc (jumpgate_li_1).` |
| `atmosphere_range` below the radius | Ships on autopilot keep only the radius as distance | `Solar with Archetype(0x97da4306 (planet_watblucld_2000)) is larger than atmosphere 220f in INI File(..\DATA\universe\Systems\MOD_SYS01\mod_sys01.ini)!` |
| Misspelt key, here `rotate` | The key has its default | `..\DATA\universe\Systems\MOD_SYS01\mod_sys01.ini: line 26: [Object]: unknown key rotat; the line is ignored` |
| Wrong `shape` in `[Zone]` | The zone has no effect | `..\DATA\universe\Systems\MOD_SYS01\mod_sys01.ini line 42: [Zone] has invalid ZoneShape 'SPHER'; no point is inside it` |
| Wrong `zone` in `[Asteroids]` | No field | `AsteroidField (solar\asteroids\mod_sys01_rocks.ini) linked to missing Zone (Zone_mod_sys01_rock); the field is left out` |
| Wrong `file` in `[Asteroids]` | No field | `asteroid field ini file (solar\asteroids\mod_sys01_rock.ini) could not be opened` |
| Wrong `exclusion` | No clearing | `AsteroidField linked to missing Exclusion Zone (Zone_mod_sys01_rocks_exclusio) in file named (..\DATA\solar\asteroids\mod_sys01_rocks.ini)` |
| Wrong asteroid in `[Cube]` | This rock is missing | `..\DATA\solar\asteroids\mod_sys01_rocks.ini: [Cube] asteroid rock_asteroid61 names no asteroid archetype; the line is ignored` |
| Wrong `shape` in `[Band]` | No belt | `ShapeDB: unable to find shape 'asteroid_belt_044'` |
| Wrong model in `[Background]` | This part of the background is missing | `couldnt create starsphere solar\starsphere\starsphere_li2.cmp` |
| Wrong track in `[Music]` | No music | `unknown Sound archetype '0x8bf9bc0b (music_li_spac)'` |
| DLL not in `EXE` | No names | `Couldn't load ModSystemText.dll! Error code 126` |

A number such as `0xb1e1ee00` is the ID that the game calculates from a nickname.

### Mistakes without a line in the log

| Mistake | Effect |
|---|---|
| `systems_shortest_path.ini` not deleted | The nav map answers "No best path." for a route to or from the system. The gates work. |
| No `[LightSource]` | Ships, planets and asteroids are almost black. |
| No `property_flags` in the zone of the field | The nav map does not show the field. |
| Wrong angle in `rotate` of a gate | Ships fly around the gate before they enter it. |
| No `DLL` line, or wrong text numbers | No names, or the names of other things |

## Multiplayer

The server and all clients need the same `universe.ini`, system files and asteroid files. The server creates the planets, gates and asteroids from its own files, and each client draws them from its files.

- The server calculates the best path, so the route files are necessary only there. Delete `systems_shortest_path.ini` on the server and start it again.
- The text DLL is necessary only on the clients.

Ships of other factions do not appear in the example, because its zones have no population. The [population guide](#/guide/npc-population?section=npc-spawning) explains the keys for that.
