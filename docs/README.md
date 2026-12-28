# Freelancer Decomp: documentation

Freelancer Decomp reconstructs the Freelancer 1.1 game client, dedicated server and engine
in C++. See [project goals](MISSION.md) for the compatibility requirements.

These pages, the guides and the source code can be read online in the Code Explorer at
<https://chaosgrid.github.io/Freelancer-Decomp>.

## Documentation by task

| Task | Reference |
|---|---|
| Build, install and run the game | [Setup instructions](../README.md) |
| Configure the decomp | [Settings, defaults and valid ranges](ini/decomp_extended.md) |
| Edit game data | [INI files, sections and keys](ini/README.md) |
| Read how a part of the game works | [Guides](#guides-architecture) |
| Compare the decomp with Freelancer 1.1 | [Behaviour and default settings](deviations.md) |
| Check a known bug | [Fixed bugs](retail_bugs_fixed.md) and [retained bugs](retail_bugs_kept.md) |
| Diagnose an original game crash | [Crash offsets, causes and fixes](crash_offsets.md) |
| Review multiplayer checks and logs | [Server security and anti-cheat](security.md) |
| Check how a packet is validated | [Network packet reference](network_hardening.md) |
| Find features from Freelancer: HD Edition | [HD Edition comparison](hd_edition.md) |
| Enable dormant features | [Developer switches in freelancer.ini](developer_switches.md) |
| Turn a plugin on or off, or build one | [Plugin interface](plugins.md) |
| Run a server with FLHook | [FLHook commands, settings and plugins](../plugins/flhook/README.md) |
| Run a list server | [List server setup](listserver.md) |
| Find a module in the source tree | [DLL inventory](dll_inventory.md) |
| Identify a third-party library or its replacement | [Third-party dependencies](third_party.md) |
| Contribute code | [Code style and contribution rules](code_style.md) |
| Test a change in the running game | [Test scenarios and commands](../tools/harnesses/README.md) |
| Call another module | [Cross-DLL interfaces](cross_dll_protocol.md) |
| Compare the current C runtime with the 2003 version | [C runtime compatibility](crt_compat.md) |

## Module pages (`re/`)

These pages describe file formats, protocols and components for contributors.

| Area | Pages |
|---|---|
| Engine core | [DACOM components](re/dacom.md), [file access](re/readfile.md), [EngBase](re/engbase.md) |
| Startup and resources | [Resource DLLs](re/resources.md) |
| Rendering | [Rendering pipeline](re/render.md), [textures and materials](re/shading.md), [particle effects](re/alchemy.md), [character models](re/deformable2.md) |
| Audio and scenes | [SoundManager and SoundStreamer](re/audio.md), [Thorn scripts](re/thorn.md), [`.thn` file format](re/thorn_thn_format.md) |
| Game data and logic | [Common.dll](re/common.md), [physics](re/common_physys.md), [Content.dll](re/content.md) |
| Client | [Client states, interface and HUD](re/freelancer.md) |
| Server and network | [Server modules](re/server.md), [packet compatibility](re/packet_format_quirks.md), [list server protocol and library](re/list_server_protocol.md) |

## Guides (`architecture/`)

Each guide explains one behaviour of the game with diagrams and links to the code. The
[Code Explorer](../tools/explorer/README.md) shows them with their figures, and its **Systems** pages
connect modules, class trees and single actions to the source files.

| Area | Guides |
|---|---|
| Programs | [modules and startup](architecture/startup-and-module-wiring.md), [frame and tick order](architecture/game-loop.md), [unused features](architecture/dormant-features.md) |
| Interface | [windows, controls, input and menu pages](architecture/hud-and-interface.md), [flight HUD](architecture/flight-hud.md) |
| Systems | [system files, zones and trade lanes](architecture/system-anatomy.md), [asteroid fields and nebulae](architecture/asteroid-fields-and-nebulae.md), [NPC population](architecture/npc-population.md) |
| Ships | [archetype, model and equipment](architecture/ship-anatomy.md), [dealer listings](architecture/engine-and-light-upgrades.md), [top speed and chase camera](architecture/flight-response.md), [destruction and debris](architecture/ship-explosions-and-debris.md) |
| Modding step by step | [adding a gun](architecture/adding-a-gun.md), [a ship](architecture/adding-a-ship.md), [NPC patrols](architecture/adding-npc-patrols.md), [a system](architecture/adding-a-system.md), [a base](architecture/adding-a-base.md) |
| Bases | [launch and docking](architecture/launching-from-a-base.md), [rooms and characters](architecture/base-interiors-and-characters.md), [goods, prices and dealers](architecture/economy-and-dealers.md) |
| Missions and AI | [story missions](architecture/mission-scripting.md), [random missions](architecture/random-mission-spawn-fixes.md), [NPC behaviour](architecture/npc-ai.md) |
| Rendering | [draw order](architecture/frame-draw-order.md), [Direct3D 9 pipeline](architecture/d3d8-to-d3d9-pipeline-rp9.md), [particle effects](architecture/alchemy-effects.md), [lights](architecture/object-lights-and-beam-lights.md), [Thorn scenes](architecture/thorn-scenes.md) |
| Sound | [sounds, music and radio messages](architecture/sound-and-voice.md) |
| Multiplayer | [connection](architecture/server-connection-lifecycle.md), [saves and character files](architecture/saves-and-character-files.md), [authority and server checks](architecture/netcode-authority.md), [ship position updates](architecture/netcode-ship-updates.md) |

[Writing and validating guides](architecture/README.md) describes the format.

## Terms used in these pages

- **Original** means Freelancer 1.1. File names and source comments say "retail" for the same thing.
- **Decomp** means the source code and programs of this project. **Decomp-only** marks what
  Freelancer 1.1 does not have.
- `// Retail: 0x0049aa30` in the source is the address of the original function. The [module address
  ranges](dll_inventory.md#address-ranges-of-the-original-modules) show which module it is in.
- **Stock** means the unmodified data files of Freelancer 1.1, or a client or server that
  sends only what the unmodified program sends.

## Spelling, terms and notation

- British spelling: behaviour, colour, initialise, armour, towards. Identifiers, INI keys and
  quoted game text keep their own spelling.
- One term per thing: original (not retail), bug (not defect), trade lane, jump gate, docking
  ring, nav map, job board, infocard, tooltip, callback, lookup, timestamp, startup, runtime,
  setup, file name, frame rate, back buffer, star sphere, single player (noun) and
  single-player (adjective), multiplayer, server operator, always active, INI file, ID.
- Module names as the build writes them: `freelancer.exe`, `FLServer.exe`, `Common.dll`,
  `remoteserver.dll`, `RemoteClient.dll`, `alchemy.dll`. A lowercase name such as `common.dll`
  means the file of the original.
- A setting is written `[Section] key`, with its value `[Section] key = value`.
- Multiplication is `×`. Minus, comparisons and arrows are ASCII (`-`, `<=`, `>=`, `->`), and
  an ellipsis is three dots, because these also occur in code and data.
- A range of numbers takes an en dash (0–2, 1,500–2,000 m). Angles are written with the word
  (30 degrees). An empty table cell is `-`. No dash separates parts of a sentence or a term
  from its explanation: a colon or a second sentence does.
- Quantities in sentences take a thousands separator and a space before the unit: 2,500 m,
  1,139 s, 50%. Values of INI keys, IDs, addresses and anything a reader copies into a file
  are written as the file needs them.
- "For example" and "that is" in place of "e.g." and "i.e."; no contractions.
- Headings are in sentence case.

## Explanations of keys and settings

The tables of the INI reference and the texts of the `decomp_extended.ini` keys in `src/` follow
one pattern:

1. The first sentence says what the key does in the game.
2. Another value gets its own sentence: `false: ...` or `0: ...`. It is left out if it is only the
   obvious opposite. If the default is false, the text starts with `true: ...`.
3. The original is named one way: "as in the original" or "Original: 2500."
4. Each sentence makes one statement, with about 25 words at most.
5. No filler "the" at the start of a sentence or after a colon: "Server starts faster". Inside a
   sentence the article stays where the sentence would sound broken without it.
6. Internal detail is given only if a reader needs it to choose a value. A surprising result gets
   a short reason: "because ...".

Example, `[Accounts] character_name_index`: "Server starts faster: it stores character names in
character_names.txt and opens only new or changed character files. false: it opens every
character file at each start, as in the original."
