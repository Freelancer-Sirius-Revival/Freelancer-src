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
| Engine core | [DACOM components and INI parsing](re/dacom.md), [DALib](re/dalib.md), [file access](re/readfile.md), [3D maths](re/x86math.md), [SystemContainer](re/system.md), [EngBase](re/engbase.md), [zlib](re/zlib.md) |
| Startup and resources | [Client startup](re/winmain.md), [resource DLLs](re/resources.md), [movie playback](re/movie.md), [IME text entry](re/imeui.md), [Lua profiles](re/luaprofile.md) |
| Rendering | [Rendering pipeline](re/render.md), [textures and materials](re/shading.md), [particle effects](re/alchemy.md), [character models](re/deformable2.md), [Direct3D 9 translation](re/rp9.md) |
| Audio and scenes | [SoundManager and SoundStreamer](re/audio.md), [Thorn scripts](re/thorn.md), [`.thn` file format](re/thorn_thn_format.md) |
| Game data and logic | [Common.dll](re/common.md), [archetypes](re/common_archetype.md), [physics](re/common_physys.md), [Content.dll](re/content.md), [story mission triggers](re/content_mission_script.md) |
| Client | [Client states and rendering](re/freelancer.md), [client archetype companions](re/freelancer_cliobj.md), [equipment effects](re/equip_fx_factory.md), [dealer stats](re/dealer_equip_stats.md), [options](re/options_screen.md) |
| Server and network | [Server modules](re/server.md), [single-player RPC](re/rpclocal.md), [packet compatibility](re/packet_format_quirks.md), [list server library](re/gundll.md), [list server protocol](re/list_server_protocol.md) |

## INI reference pages (`ini/`)

Find a file by task in the [INI reference](ini/README.md). For settings added by the decomp,
see [`decomp_extended.ini`](ini/decomp_extended.md). For text and binary syntax, see
[INI parsers](ini/parsers.md).

## Code Explorer guides and systems

Open the [Code Explorer](../tools/explorer/README.md) to follow symbol links, inspect captured
frames and step through diagrams. Search by setting, symbol or phrase to jump to a section.
The **Systems** pages connect modules, class trees and individual actions to their source files.

| Guide | Example |
|---|---|
| [Game loop and in-flight updates](architecture/game-loop.md) | Trace one flight frame from input through simulation, audio and rendering. |
| [Flight speed, chase camera and space dust](architecture/flight-response.md) | Calculate the Defender's top speed and see how the camera and dust respond to a boost. |
| [Frame rendering and Direct3D 9 translation](architecture/d3d8-to-d3d9-pipeline-rp9.md) | Inspect individual draws in space and at a base and trace them to Direct3D 9. |
| [Star system configuration (New York, Li01)](architecture/system-anatomy.md) | Match New York's zones to patrol routes, NPC spawns, trade lanes and environmental effects. |
| [Asteroid fields, billboards and nebulae](architecture/asteroid-fields-and-nebulae.md) | Separate distant billboards from nearby ice and compare distance fog with cloud puffs. |
| [Liberty Defender ship data and simulation](architecture/ship-anatomy.md) | Inspect Defender hardpoints, installed equipment and collision groups during a wing separation. |
| [Equipment dealers and ship upgrades](architecture/engine-and-light-upgrades.md) | Buy and flight-test a faster engine, trace a ship trade and change one running light. |
| [Alchemy effects for wing trails and ship explosions](architecture/alchemy-effects.md) | Compare a wing ribbon with the particle emitters in a ship explosion. |
| [Mission triggers, objectives and dialogue](architecture/mission-scripting.md) | Move King's turning point in a sample mission and trace an early arrival in M01A. |
| [Thorn cutscenes and camera animation](architecture/thorn-scenes.md) | Follow the FP7 opening scene from a mission action to camera movement in a Thorn script. |
| [NPC flight orders, state graphs and pilot personalities](architecture/npc-ai.md) | Compare NPC order priority, state graph weights and pilot settings in two flights. |
| [Random mission offers and spawns](architecture/random-mission-spawn-fixes.md) | Follow a job from the mission board to the first encounter and compare the two spawn fixes. |
| [Beam light crash fix and per-object lighting](architecture/object-lights-and-beam-lights.md) | Trace the beam light crash fix and see how the client selects lights for each object. |
| [Ship position synchronization](architecture/netcode-ship-updates.md) | Compare standard ship position updates with delayed and rate-limited reports. |
| [Multiplayer client and server authority](architecture/netcode-authority.md) | Identify which machine handles each event and which reports the server checks. |
| [Client and server startup](architecture/startup-and-module-wiring.md) | Trace client and dedicated server startup through the shared modules. |
| [Dormant features and developer settings](architecture/dormant-features.md) | Identify which features need a switch, extra data or code changes. |

See [writing and validating guides](architecture/README.md) to contribute a guide.

## Terms used in these pages

- **Original** or **retail** means Freelancer 1.1.
- **Decomp** refers to this project's source code and binaries. **Decomp-only** identifies
  additions to Freelancer 1.1.
- **Addresses** such as `FUN_0049aa30`, `.text:065c3730` and `0x065c3730` refer to functions
  or instructions in the original binaries. Use the [module address ranges](dll_inventory.md#address-ranges-of-the-retail-modules)
  to identify the DLL. In the source, `// Retail: 0x0049aa30` identifies the corresponding
  original function.
