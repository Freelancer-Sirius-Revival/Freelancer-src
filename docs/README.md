# Freelancer Decomp: documentation

Freelancer Decomp reconstructs the Freelancer 1.1 game client, dedicated server and engine
in C++. See [project goals](MISSION.md) for the compatibility requirements.

## Documentation by task

| Task | Reference |
|---|---|
| Build, install and run the game | [Setup instructions](../README.md) |
| Configure the decomp | [Settings, defaults and valid ranges](ini/decomp_extended.md) |
| Edit game data | [INI files, sections and keys](ini/README.md) |
| Compare the decomp with Freelancer 1.1 | [Behaviour and default settings](deviations.md) |
| Check a known bug | [Fixed bugs](retail_bugs_fixed.md) and [retained bugs](retail_bugs_kept.md) |
| Diagnose an original game crash | [Crash offsets, causes and fixes](crash_offsets.md) |
| Review multiplayer checks and logs | [Server security and anti-cheat](security.md) |
| Check how a packet is validated | [Network packet reference](network_hardening.md) |
| Find features from Freelancer: HD Edition | [HD Edition comparison](hd_edition.md) |
| Enable dormant features | [Developer switches in freelancer.ini](developer_switches.md) |
| Run a list server | [List server setup](listserver.md) |
| Locate a module in the source tree | [DLL inventory](dll_inventory.md) |
| Identify a third-party library or its replacement | [Third-party dependencies](third_party.md) |
| Contribute code | [Code style and contribution rules](code_style.md) |
| Call another module | [Cross-DLL interfaces](cross_dll_protocol.md) |
| Compare the current C runtime with the 2003 version | [C runtime compatibility](crt_compat.md) |

## Module pages (`re/`)

| Area | Pages |
|---|---|
| Engine core | [dacom](re/dacom.md) (object manager, INI parser) · [dalib](re/dalib.md) · [readfile](re/readfile.md) (file system) · [x86math](re/x86math.md) · [system](re/system.md) · [engbase](re/engbase.md) · [zlib](re/zlib.md) · [winmain](re/winmain.md) · [resources](re/resources.md) (resource DLLs) · [movie](re/movie.md) · [imeui](re/imeui.md) (input of Chinese, Japanese and Korean text) · [luaprofile](re/luaprofile.md) |
| Rendering | [render](re/render.md) (pipeline, meshes, images) · [shading](re/shading.md) (textures, materials) · [alchemy](re/alchemy.md) (particle effects) · [deformable2](re/deformable2.md) (characters) · [rp9](re/rp9.md) (the Direct3D 9 render pipeline) |
| Audio | [audio](re/audio.md) |
| Scripting | [thorn](re/thorn.md) (cutscene scripts) · [thorn_thn_format](re/thorn_thn_format.md) (the `.thn` file format) |
| Game data and logic | [common](re/common.md) · [common_archetype](re/common_archetype.md) · [common_physys](re/common_physys.md) · [content](re/content.md) · [content_mission_script](re/content_mission_script.md) (the mission script format) |
| Client | [freelancer](re/freelancer.md) · [freelancer_cliobj](re/freelancer_cliobj.md) · [equip_fx_factory](re/equip_fx_factory.md) · [dealer_equip_stats](re/dealer_equip_stats.md) · [options_screen](re/options_screen.md) |
| Server and network | [server](re/server.md) · [rpclocal](re/rpclocal.md) (packets between client and server) · [packet_format_quirks](re/packet_format_quirks.md) (legacy packet formats) · [gundll](re/gundll.md) (the list server library) · [list_server_protocol](re/list_server_protocol.md) (the protocol between the game and a list server) |

## INI reference pages (`ini/`)

The [INI reference](ini/README.md) lists each section, key, type and default alongside the
source code that reads it.

| Area | Pages |
|---|---|
| Parsing and engine | [parsers](ini/parsers.md) (both INI parsers, text and binary formats) · [engine-dacom](ini/engine-dacom.md) (`DACOM.INI`, `dacomsrv.ini`) · [freelancer-ini](ini/freelancer-ini.md) (`freelancer.ini`) · [decomp_extended](ini/decomp_extended.md) (the decomp's settings file) · [data-driven-files](ini/data-driven-files.md) (files referenced by other INI files) |
| World and state | [world-data](ini/world-data.md) (universe, systems, bases, markets, costumes) · [saves-and-initial-world](ini/saves-and-initial-world.md) (`InitialWorld.ini`, save games, new-character templates) · [systems-and-bases](ini/systems-and-bases.md) (zones, jump data, `mBases.ini`, news) |
| Archetypes | [archetypes-and-equipment](ini/archetypes-and-equipment.md) · [archetypes-weapons](ini/archetypes-weapons.md) · [archetypes-ships-solars-asteroids](ini/archetypes-ships-solars-asteroids.md) · [goods-loadouts-constants](ini/goods-loadouts-constants.md) |
| AI and missions | [ai-and-encounters](ini/ai-and-encounters.md) (pilots, formations, encounters, factions, loot) · [missions](ini/missions.md) (mission scripts) · [missions-conditions](ini/missions-conditions.md) · [missions-actions](ini/missions-actions.md) · [missions-objlist](ini/missions-objlist.md) (object lists) · [missions-saves](ini/missions-saves.md) · [missions-support](ini/missions-support.md) (support tables) · [random-missions](ini/random-missions.md) |
| Server | [server](ini/server.md) (start-up configuration of the dedicated server) |
| Client | [client-ui-config](ini/client-ui-config.md) (key map, options, fonts, cameras) · [client-ui-config-windows](ini/client-ui-config-windows.md) (windows, HUD, infocard tables) · [client-world-fx](ini/client-world-fx.md) (client side of systems, star sphere, asteroids, nebulae) · [client-world-fx-effects](ini/client-world-fx-effects.md) (effects, light animations, client fuses) · [client-world-fx-archetypes](ini/client-world-fx-archetypes.md) (client-only archetype keys) · [client-audio-misc](ini/client-audio-misc.md) (sounds, voices, effect types, shapes) |

## Code explorer pages (`architecture/`, `atlas/`)

The [Code Explorer](../tools/explorer/README.md) displays guides alongside the source code.

| Page | Topic |
|---|---|
| [architecture/README.md](architecture/README.md) | The format of a guide and how guides are validated. |
| [architecture/game-loop.md](architecture/game-loop.md) | Trace one flight frame from input through simulation, audio and rendering. |
| [architecture/flight-response.md](architecture/flight-response.md) | Compare thrust and drag with the chase camera and dust effects during a boost. |
| [architecture/d3d8-to-d3d9-pipeline-rp9.md](architecture/d3d8-to-d3d9-pipeline-rp9.md) | Inspect individual draws in space and at a base and trace them to Direct3D 9. |
| [architecture/system-anatomy.md](architecture/system-anatomy.md) | Match New York's zones to patrol routes, NPC spawns, trade lanes and environmental effects. |
| [architecture/asteroid-fields-and-nebulae.md](architecture/asteroid-fields-and-nebulae.md) | Separate distant billboards from nearby ice and compare distance fog with cloud puffs. |
| [architecture/ship-anatomy.md](architecture/ship-anatomy.md) | Inspect Defender hardpoints, installed equipment and collision groups during a wing separation. |
| [architecture/engine-and-light-upgrades.md](architecture/engine-and-light-upgrades.md) | Buy and flight-test a faster engine, trace a ship trade and change one running light. |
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

- **Original** or **retail** means Freelancer 1.1.
- **Decomp** refers to this project's source code and binaries. **Decomp-only** identifies
  additions to Freelancer 1.1.
- **Addresses** such as `FUN_0049aa30`, `.text:065c3730` and `0x065c3730` refer to functions
  or instructions in the original binaries. Use the [module address ranges](dll_inventory.md#address-ranges-of-the-retail-modules)
  to identify the DLL. In the source, `// Retail: 0x0049aa30` identifies the corresponding
  original function.
