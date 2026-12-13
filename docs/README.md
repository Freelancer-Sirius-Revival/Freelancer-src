# Freelancer Decomp: documentation

The decomp is the source code of the **Freelancer** game client, dedicated server and engine
(Digital Anvil / Microsoft, 2003), rebuilt in C++ from the program files of the original game.
What it is for and what it keeps unchanged: [MISSION.md](MISSION.md). How to build, install and
run it: the [README](../README.md) in the repository root.

## Documentation by task

| You want to | Read |
|---|---|
| Build, install and run the game | [../README.md](../README.md) |
| Change a setting of the decomp | [ini/decomp_extended.md](ini/decomp_extended.md): every key of `decomp_extended.ini`, with type, default and range |
| Know which ini files, sections and keys the code reads | [ini/README.md](ini/README.md) |
| Know where the decomp differs from the original | [deviations.md](deviations.md): every difference, the largest first |
| Know which bugs of the original are fixed, and which `[Fixes]` key switches each | [retail_bugs_fixed.md](retail_bugs_fixed.md) |
| Know which bugs of the original are kept, and why | [retail_bugs_kept.md](retail_bugs_kept.md) |
| Look up a crash offset of the original game | [crash_offsets.md](crash_offsets.md): the community's list, the cause in the code and what the decomp does |
| Run a server: what it checks, what it logs and what it does not do | [security.md](security.md) |
| Look up the checks on each network packet | [network_hardening.md](network_hardening.md) |
| Know which functions of Freelancer: HD Edition the decomp contains | [hd_edition.md](hd_edition.md) |
| Switch on features the original contains but never switches on | [developer_switches.md](developer_switches.md): the `[Developer]` section of `freelancer.ini` |
| Run a list server | [listserver.md](listserver.md) |
| See the modules and where their source is | [dll_inventory.md](dll_inventory.md) |
| Know which libraries of other parties the decomp contains, and which libraries and system parts replace the original's | [third_party.md](third_party.md) |
| Change code | [code_style.md](code_style.md): the code style and the rules for changing code |
| Call from one module into another | [cross_dll_protocol.md](cross_dll_protocol.md) |
| Know where the current C runtime behaves differently from the 2003 one | [crt_compat.md](crt_compat.md) |
| Work on one part of the game | the module pages below |
| Read the code with links and guides | the code explorer and its pages, below |

## Module pages (`re/`)

| Area | Pages |
|---|---|
| Engine core | [dacom](re/dacom.md) (object manager, ini parser) · [dalib](re/dalib.md) · [readfile](re/readfile.md) (file system) · [x86math](re/x86math.md) · [system](re/system.md) · [engbase](re/engbase.md) · [zlib](re/zlib.md) · [winmain](re/winmain.md) · [resources](re/resources.md) (resource DLLs) · [movie](re/movie.md) · [imeui](re/imeui.md) (input of Chinese, Japanese and Korean text) · [luaprofile](re/luaprofile.md) |
| Rendering | [render](re/render.md) (pipeline, meshes, images) · [shading](re/shading.md) (textures, materials) · [alchemy](re/alchemy.md) (particle effects) · [deformable2](re/deformable2.md) (characters) · [rp9](re/rp9.md) (the Direct3D 9 render pipeline) |
| Audio | [audio](re/audio.md) |
| Scripting | [thorn](re/thorn.md) (cutscene scripts) · [thorn_thn_format](re/thorn_thn_format.md) (the `.thn` file format) |
| Game data and logic | [common](re/common.md) · [common_archetype](re/common_archetype.md) · [common_physys](re/common_physys.md) · [content](re/content.md) · [content_mission_script](re/content_mission_script.md) (the mission script format) |
| Client | [freelancer](re/freelancer.md) · [freelancer_cliobj](re/freelancer_cliobj.md) · [equip_fx_factory](re/equip_fx_factory.md) · [dealer_equip_stats](re/dealer_equip_stats.md) · [options_screen](re/options_screen.md) |
| Server and network | [server](re/server.md) · [rpclocal](re/rpclocal.md) (packets between client and server) · [packet_format_quirks](re/packet_format_quirks.md) (oddities of the original packet format that are kept) · [gundll](re/gundll.md) (the list server library) · [list_server_protocol](re/list_server_protocol.md) (the protocol between the game and a list server) |

## INI reference pages (`ini/`)

What the code reads from each ini file: sections, keys, types, defaults and the reading source.
[ini/README.md](ini/README.md) describes the conventions of these pages.

| Area | Pages |
|---|---|
| Parsing and engine | [parsers](ini/parsers.md) (the two ini parsers, text and binary formats) · [engine-dacom](ini/engine-dacom.md) (`DACOM.INI`, `dacomsrv.ini`) · [freelancer-ini](ini/freelancer-ini.md) (`freelancer.ini`) · [decomp_extended](ini/decomp_extended.md) (the decomp's settings file) · [data-driven-files](ini/data-driven-files.md) (files that other ini files name) |
| World and state | [world-data](ini/world-data.md) (universe, systems, bases, markets, costumes) · [saves-and-initial-world](ini/saves-and-initial-world.md) (`InitialWorld.ini`, save games, new-character templates) · [systems-and-bases](ini/systems-and-bases.md) (zones, jump data, `mBases.ini`, news) |
| Archetypes | [archetypes-and-equipment](ini/archetypes-and-equipment.md) · [archetypes-weapons](ini/archetypes-weapons.md) · [archetypes-ships-solars-asteroids](ini/archetypes-ships-solars-asteroids.md) · [goods-loadouts-constants](ini/goods-loadouts-constants.md) |
| AI and missions | [ai-and-encounters](ini/ai-and-encounters.md) (pilots, formations, encounters, factions, loot) · [missions](ini/missions.md) (mission scripts) · [missions-conditions](ini/missions-conditions.md) · [missions-actions](ini/missions-actions.md) · [missions-objlist](ini/missions-objlist.md) (object lists) · [missions-saves](ini/missions-saves.md) · [missions-support](ini/missions-support.md) (support tables) · [random-missions](ini/random-missions.md) |
| Server | [server](ini/server.md) (start-up configuration of the dedicated server) |
| Client | [client-ui-config](ini/client-ui-config.md) (key map, options, fonts, cameras) · [client-ui-config-windows](ini/client-ui-config-windows.md) (windows, HUD, infocard tables) · [client-world-fx](ini/client-world-fx.md) (client side of systems, star sphere, asteroids, nebulae) · [client-world-fx-effects](ini/client-world-fx-effects.md) (effects, light animations, client fuses) · [client-world-fx-archetypes](ini/client-world-fx-archetypes.md) (client-only archetype keys) · [client-audio-misc](ini/client-audio-misc.md) (sounds, voices, effect types, shapes) |

## Code explorer pages (`architecture/`, `atlas/`)

The code explorer ([../tools/explorer/README.md](../tools/explorer/README.md)) renders these
pages next to the source.

| Pages | What they hold |
|---|---|
| [architecture/README.md](architecture/README.md) | The format of a guide and how guides are validated. |
| [architecture/game-loop.md](architecture/game-loop.md) | Trace one flight frame from input through simulation, audio and rendering. |
| [architecture/flight-response.md](architecture/flight-response.md) | Compare thrust and drag with the chase camera and dust effects during a boost. |
| [architecture/d3d8-to-d3d9-pipeline-rp9.md](architecture/d3d8-to-d3d9-pipeline-rp9.md) | Inspect individual draws in space and at a base and trace them to Direct3D 9. |
| [architecture/system-anatomy.md](architecture/system-anatomy.md) | Match New York's zones to patrol routes, NPC spawns, trade lanes and environmental effects. |
| [architecture/ship-anatomy.md](architecture/ship-anatomy.md) | Inspect Defender hardpoints, installed equipment and collision groups during a wing separation. |
| [architecture/alchemy-effects.md](architecture/alchemy-effects.md) | Compare a wing ribbon with the particle emitters in a ship explosion. |
| [architecture/mission-scripting.md](architecture/mission-scripting.md) | Run a checkpoint mission and test how early arrival affects King's dialogue in M01A. |
| [architecture/thorn-scenes.md](architecture/thorn-scenes.md) | Follow the FP7 opening scene from a mission action to camera movement in a Thorn script. |
| [architecture/npc-ai.md](architecture/npc-ai.md) | Compare NPC order priority, state graph weights and pilot settings in two flights. |
| [architecture/random-mission-spawn-fixes.md](architecture/random-mission-spawn-fixes.md) | Follow a job from the mission board to the first encounter and compare the two spawn fixes. |
| [architecture/object-lights-and-beam-lights.md](architecture/object-lights-and-beam-lights.md) | Trace the beam light crash fix and see how the client selects lights for each object. |
| [architecture/netcode-ship-updates.md](architecture/netcode-ship-updates.md) | Compare standard ship position updates with delayed and rate-limited reports. |
| [architecture/netcode-authority.md](architecture/netcode-authority.md) | Identify which machine handles each event and which reports the server checks. |
| [architecture/startup-and-module-wiring.md](architecture/startup-and-module-wiring.md) | Trace client and dedicated server startup through the shared modules. |
| [architecture/dormant-features.md](architecture/dormant-features.md) | Identify which features need a switch, extra data or code changes. |
| `atlas/` (`modules/`, `subjects/`, `trails/`, `trees/`) | The explorer's Systems pages: a page per module and per subject, trails that follow one action through the code, and class trees. |

## Terms used in these pages

- **The original**, also **retail**: the game as it was shipped, version 1.1.
- **The decomp**: this project's code and the programs built from it.
- **An address** such as `FUN_0049aa30`, `.text:065c3730` or `0x065c3730`: the address of a
  function or an instruction in the original game's program files.
  [dll_inventory.md](dll_inventory.md#address-ranges-of-the-retail-modules) says which module an
  address belongs to. A line `// Retail: 0x0049aa30` at a function's definition names the
  function of the original that it corresponds to.
- **Decomp-only**: code, settings or files that the original does not have.
