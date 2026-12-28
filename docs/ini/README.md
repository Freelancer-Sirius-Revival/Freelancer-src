# INI reference

These pages document the INI files that the client, the server and the engine read: for each file and section, every key with its type, default and effect, and the function that reads it. They are for modders who edit the data and contributors who change a reader.

The Code Explorer shows the same keys by [file and section, with a search over all of them](https://chaosgrid.github.io/Freelancer-Decomp/#/ini).

To change a game setting, start with [decomp_extended.ini](decomp_extended.md).
To find the files a mod loads, check the [data directory and file lists in freelancer.ini](freelancer-ini.md)
and [references between files](data-driven-files.md).
For text and binary (BINI) formats, comments, `@include` and path resolution, see [INI parsing](parsers.md).

## Contents

| Configuration | Topics |
|---------------|--------|
| [Engine](engine-dacom.md) | `DACOM.INI`, `dacomsrv.ini`, DLL search paths and engine modules |
| [Game](freelancer-ini.md) | `freelancer.ini`, startup, resources and `[Data]` file lists |
| [Decomp settings](decomp_extended.md) | `decomp_extended.ini`, gameplay, display, interface and optional fixes |
| [Server](server.md) | Startup settings for `FLServer.exe` and `Server.dll` |
| [Client preferences](client-ui-config.md) | Key bindings, performance, login, fonts, cursors and cameras |
| [Windows and HUD](client-ui-config-windows.md) | Controls, HUD layout, rollover text and infocards |

| Game data | Topics |
|-----------|--------|
| [World data](world-data.md) | `universe.ini`, systems, bases, rooms, markets, costumes, fuses and reputation |
| [Systems and bases](systems-and-bases.md) | Zones, jumps, shortest paths, `mBases.ini` and news |
| [Archetypes and equipment](archetypes-and-equipment.md) | Loading order, `inherit` and equipment sections |
| [Weapons](archetypes-weapons.md) | Guns, munitions, mines, countermeasures and hardpoint types |
| [Ships, solars and asteroids](archetypes-ships-solars-asteroids.md) | Collision groups, ship and solar properties, asteroid fields |
| [Goods, loadouts and constants](goods-loadouts-constants.md) | Trade goods, installed equipment and `constants.ini` |
| [AI and encounters](ai-and-encounters.md) | Pilots, formations, encounters, factions, NPC ships and loot |
| [Initial world and saves](saves-and-initial-world.md) | `InitialWorld.ini`, `.fl` files and new-character templates |

| Missions | Topics |
|----------|--------|
| [Mission scripts](missions.md) | Load order, mission objects, objectives and triggers |
| [Trigger conditions](missions-conditions.md) | `Cnd_*` tests and arguments |
| [Trigger actions](missions-actions.md) | `Act_*` commands and arguments |
| [NPC objectives](missions-objlist.md) | `[ObjList]` directives |
| [Mission saves](missions-saves.md) | Story progress, trigger state and mission objects in `.fl` files |
| [Support tables](missions-support.md) | Character encounters, bar scripts, voices, NPCs and story data |
| [Random missions](random-missions.md) | Difficulty, rewards, loot and vignette generation |

| Graphics and sound | Topics |
|--------------------|--------|
| [System visuals](client-world-fx.md) | Star spheres, stars, asteroids and nebulae |
| [Effects](client-world-fx-effects.md) | Light animations, jump gates, jump effects and fuses |
| [Archetype visuals](client-world-fx-archetypes.md) | Client-only keys and `[LOD]` |
| [Audio and other client tables](client-audio-misc.md) | Sounds, voice profiles, effect types, shapes, debris and graphs |

## Page conventions

- Defaults apply when a key is absent. An explicit zero or empty value can have a different effect.
- Comma-separated arguments appear in the order the reading function parses them. Repeatable keys take one entry per line.
- *Not validated* means the parser accepts a value without checking it. The game may still reject it later.
- Each section names the function that reads it, with a link to its source file.

## Updating the reference

Update the corresponding reference page whenever you change how `src/` reads an INI file.
