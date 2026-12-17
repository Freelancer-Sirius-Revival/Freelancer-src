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

| Guide | Content |
|---|---|
| [Client frame and server tick order](architecture/game-loop.md) | Order of work in one client frame and one server tick, the split of elapsed time into system and physics steps, and where mouse steering is sampled. |
| [Ship top speed and chase camera](architecture/flight-response.md) | Top speed and damping from engine, thruster and hull values, and chase camera position and turn rate (CB-174). |
| [Frame draw order, draw buckets and mesh submission](architecture/frame-draw-order.md) | Draw order of a space frame and a base room frame, near and distant draw buckets, level of detail, face groups and material batching, with three captured frames. |
| [RP9: the Direct3D 8 render pipeline interface on Direct3D 9](architecture/d3d8-to-d3d9-pipeline-rp9.md) | How `RP9.dll` runs the Direct3D 8 render pipeline interface on Direct3D 9: draw functions, render states, samplers, texture formats, device creation, MGSDB adapter rules, display modes and presentation. |
| [System INI files, zones, trade lanes and environment (New York, Li01)](architecture/system-anatomy.md) | Readers of a system INI file, zone keys, mission zones (GA-055), trade lanes, jump gates, the client environment and system and zone space dust. |
| [NPC population spawning and lifetimes (New York, Li01)](architecture/npc-population.md) | Population spawning around players from zone encounters, formation placement, population exclusion spheres (GA-054) and NPC lifetimes. |
| [Asteroid field layers, billboard fades and nebula fog](architecture/asteroid-fields-and-nebulae.md) | The four layers of an asteroid field, a nebula from outside and inside, and the keys that set their counts and distances. |
| [Ship archetype, model, collision hull and equipment of the Liberty Defender](architecture/ship-anatomy.md) | How a ship is built from archetype, model, collision hull and loadout: hardpoints, equipment, collision groups, part separation, physics and damage. |
| [Ship goods, dealer listings and internal equipment](architecture/engine-and-light-upgrades.md) | Starting loadout of a ship good, listing conditions at the equipment dealer and mounting by equipment class, with a second engine for the Defender as the example. |
| [Alchemy effect lookup, emitter properties and particle draws](architecture/alchemy-effects.md) | Lookup from an `[Effect]` nickname to an effect in an `.ale` file, emitter properties by throttle and age, particle draws, and the bugs EN-021 and EN-022. |
| [Mission controllers, triggers and campaign progression](architecture/mission-scripting.md) | Story and `GenericMission` controllers, loading, activation, firing and saving of `[Trigger]` sections, and chapter progression. |
| [Thorn cutscenes in space, Act_CallThorn and script camera events](architecture/thorn-scenes.md) | How `Act_CallThorn` starts a Thorn script, how the script camera plays it, and how path, look-at and marker events move and aim the camera. |
| [NPC behaviour selection from state graphs, order priority and pilot personalities](architecture/npc-ai.md) | Behaviour selection from `state_graph.db` weights and readiness checks, the effect of order priority and formation role, and the pilot blocks of the Buzz manoeuvre. |
| [Random missions, population exclusion spheres and objective zones](architecture/random-mission-spawn-fixes.md) | Objective zone selection and population exclusion spheres of job board missions, and the fixes GA-054 and GA-055. |
| [Effect light lifetime (CB-055) and light selection per object](architecture/object-lights-and-beam-lights.md) | Effect lights on projectiles and their lifetime (CB-055), selection of up to eight lights per object, and the spotlight cone change. |
| [Multiplayer ship position updates and dead reckoning](architecture/netcode-ship-updates.md) | When client and server send `UPDATEOBJECT`, which clients receive it, dead reckoning between packets, and the fixes CB-137, CB-202 and GA-211. |
| [Multiplayer authority, client reports and server checks](architecture/netcode-authority.md) | Which multiplayer events the client decides and reports, which the server simulates, and the server checks on each client report. |
| [Program modules, startup order and IServer/IClient transports](architecture/startup-and-module-wiring.md) | Modules of both programs, DACOM components, startup and shutdown order, and the local and network transports of `IServer` and `IClient` calls. |
| [Developer switches, unused data hooks and unfinished features](architecture/dormant-features.md) | `[Developer]` switches, data edits and launch options for unused features (with the fix CB-176), and features that cannot be activated. |

See [writing and validating guides](architecture/README.md) to contribute a guide.

## Terms used in these pages

- **Original** or **retail** means Freelancer 1.1.
- **Decomp** refers to this project's source code and binaries. **Decomp-only** identifies
  additions to Freelancer 1.1.
- **Addresses** such as `FUN_0049aa30`, `.text:065c3730` and `0x065c3730` refer to functions
  or instructions in the original binaries. Use the [module address ranges](dll_inventory.md#address-ranges-of-the-retail-modules)
  to identify the DLL. In the source, `// Retail: 0x0049aa30` identifies the corresponding
  original function.
