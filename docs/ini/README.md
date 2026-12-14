# INI reference

Freelancer reads engine settings from `DACOM.INI`, game settings from `freelancer.ini` and
content from thousands of linked data tables. Each reference page lists the sections and keys
the code reads, their types, defaults and allowed values, and the source files that parse them.

Start with [INI parsers](parsers.md) for text and binary (BINI) formats, comments, `@include`,
positional values and path resolution.

*Not validated* means the parser accepts the value without checking it. The reference flags
interpretations inferred from names or surrounding code. Examples use synthetic data except for
single-line calls in `missions-conditions.md` and `missions-actions.md`.

## Contents

| Area | Page | Topics |
|------|------|----------------|
| Parsing | [parsers.md](parsers.md) | `INI_Reader` and the DACOM `IProfileParser`; value parsing rules; path resolution |
| Engine | [engine-dacom.md](engine-dacom.md) | `DACOM.INI` / `dacomsrv.ini`: `[Libraries]`, `DllPath`, `DACOM` env var, and the sections of every engine module |
| Master file | [freelancer-ini.md](freelancer-ini.md) | `freelancer.ini`: every section/key and the `[Data]` file lists |
| Decomp | [decomp_extended.md](decomp_extended.md) | `decomp_extended.ini` settings for hardcoded game values, optional `[Fixes]` settings, display and interface |
| State | [saves-and-initial-world.md](saves-and-initial-world.md) | `InitialWorld.ini`, `.fl` save games, new-character templates |
| Discovery | [data-driven-files.md](data-driven-files.md) | Files loaded through references in other INI files |
| World | [world-data.md](world-data.md) | `universe.ini`, systems (Common side), bases, rooms, markets, costumes, new character, fuses, reputation |
| Archetypes | [archetypes-and-equipment.md](archetypes-and-equipment.md) | archetype loader, `inherit`, equipment sections |
| | [archetypes-weapons.md](archetypes-weapons.md) | guns, munitions, mines, countermeasures; hardpoint-type names |
| | [archetypes-ships-solars-asteroids.md](archetypes-ships-solars-asteroids.md) | ships, solars, asteroids, collision groups, asteroid fields |
| | [goods-loadouts-constants.md](goods-loadouts-constants.md) | `constants.ini`, goods, loadouts |
| Content (single-player logic) | [systems-and-bases.md](systems-and-bases.md) | zones, jump data, shortest-path tables, `mBases.ini`, news |
| | [ai-and-encounters.md](ai-and-encounters.md) | pilot personalities, formations, encounters, factions, NPC ships, loot |
| | [missions.md](missions.md) | mission script files; [conditions](missions-conditions.md) · [actions](missions-actions.md) · [object lists](missions-objlist.md) · [saves](missions-saves.md) · [support tables](missions-support.md) |
| | [random-missions.md](random-missions.md) | random-mission tables and vignette generator |
| Server | [server.md](server.md) | `FLServer.exe` / `Server.dll` start-up configuration |
| Client | [client-ui-config.md](client-ui-config.md) | key map, preferences, performance options, start-up/login, fonts, cursors, cameras |
| | [client-ui-config-windows.md](client-ui-config-windows.md) | window definitions, HUD, rollover/infocard/knowledge tables |
| | [client-world-fx.md](client-world-fx.md) | client side of system files, star sphere, asteroids, nebulae |
| | [client-world-fx-effects.md](client-world-fx-effects.md) | effects, light animations, gate/jump effects, client fuses |
| | [client-world-fx-archetypes.md](client-world-fx-archetypes.md) | client-only keys of archetype records, `[LOD]` |
| | [client-audio-misc.md](client-audio-misc.md) | sound and voice archetypes, effect types, shape databases, debris, graphs |

## Page conventions

- Each page starts with its purpose and a *File location* paragraph (file name, how the path is built).
- Key tables use the columns **Key · Type · Default · Meaning / allowed values · Source**; *Source*
  links to the code that parses the key.
- Positional values (comma-separated lists read by index) are listed in index order.
- Keys that may repeat (one line per entry) are called out in the page text.

## Keeping it current

Update the corresponding reference page whenever you change how `src/` reads an INI file.
These pages document the implementation. Runtime testing does not cover every data file.
