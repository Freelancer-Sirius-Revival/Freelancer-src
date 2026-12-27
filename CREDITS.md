# Credits

## Authors

- **Giperion**: initial decompilation.
- **chaosgrid**: refactoring, naming, documentation, comparison with the original game,
  bug fixes and network hardening.

## Contributors

- **SomeeName**: collisions of moving ships, a server hang with large messages, particles in bases
  after loading a save, colours and ship labels of the HUD, and the builds of `RP8.dll` and `RP9.dll`.
- **Mathero11**: cargo scans by patrols.
- **Skotty**: bug reports and fixes from their fork of the decomp: the trail warning, the reputation in
  multiplayer, the background of the menu after a lost connection, the mouse wheel in space, places of
  texts on wide screens, loot that does not fit into the hold of an NPC, shields of destroyed
  stations, and the scroll bar for long stats at the dealers (these three after adoxa's plugins
  Check Loot Volume, Shield Offline and Scroller), the selected item of the inventory during damage,
  and lost parts of wrecks in multiplayer. The decomp has its own versions of them.

## AI models

Most of the reverse-engineering work of the initial decompilation was done with Claude Opus 5.5
at high reasoning effort.

The further work used mainly Claude Fable 5.2, Claude Opus 5.6, Claude Opus 5.5 and Claude Sonnet 5.5, and to smaller extents Gemini 4 Neon and GPT 6.3 Astra, all at high or extra-high reasoning effort.

## Freelancer: HD Edition

The decomp reimplements [features from Freelancer: HD Edition](docs/hd_edition.md) in C++.
The contributor names are taken from the mod's credits, patch list (`FLDOCS/BinaryEdits.patch`)
and plugin licences. The mod's repository provides no licence file for the byte patches.

| Author | Contribution | Licence of the source |
|---|---|---|
| BC46 (C.S. Melis in FLSharp's licence) | The FLSharp plugin: its fixes and settings. Most byte patches of the mod, among them the machine speed test, the frame wait, the nav bar and trade button flicker, the clickable areas of the main menu and the load and save page, the sub-target buttons, the large address space and the DPI awareness. With others: the gamma range (with adoxa), linear mipmaps (with Claude), countermeasures (with Venemon), the cutscene frame rate (with FriendlyFire), the server's asteroid cubes (with Aingar) and the cyrillic_chat plugin (with DF and OutCast). | FLSharp: MIT; cyrillic_chat: MIT |
| BC46 | [Freelancer lighting bug fix](https://github.com/FLHDE/fl-lighting-bug-fix). The decomp uses BC46's 1.75 divisor for the inner angle of Thorn spotlights when both cone angles are equal. | [MIT](https://github.com/FLHDE/fl-lighting-bug-fix/blob/main/LICENSE), Copyright 2024 Freelancer: HD Edition |
| Jason Hood (adoxa) | `jflp.dll` 1.27: Alt+Enter, server information of other versions, sector letter first, roll in mouse flight, diagonal strafing, extra equipment stats, level of detail in widescreen. The plugins AmmoLimit, Call Sign, Console (the commands of the [single player console](docs/plugins.md) and the word editing), DynAstEx, EquipMass, Fixed Mounts, GroupMine, Hail, Healing, HUDless, Moors, MPRep, PersistentDestructibles, Story Factions, Territory, Turret Zoom, Wheel Scroll and Zone. Byte patches: turning planets, the sound elements slider, unencrypted saves, worth in multiplayer, the target name typing effect, the online notice, sphere detail, the level requirements, anti-aliasing, sound while inactive; with others the borderless window (with Laz) and running while inactive (with Cannon). | plugins: "These plugins may be freely used by any mod." (the author's plugin page); `jflp.dll`: none stated |
| Callum McGing and flplusplus contributors | [flplusplus](https://github.com/FLHDE/flplusplus) and its [upstream project](https://github.com/TheStarport/flplusplus) inspired the distance scales, save and screenshot locations, screenshot formats, `Restart.fl` handling, console logging, timestamps, ship preview zoom, touchpad, cursor confinement, frame-rate cap, direct servers, private fonts and the saves folder message. | [BSD-3-Clause](https://github.com/FLHDE/flplusplus/blob/master/LICENSE.txt) |
| M0tah | The DelayDisplay plugin (refire delay); the MultiIntro plugin (more intro scenes; the decomp's version contains none of its code); the chat input length and chat history patches; the explosion damage patch. | DelayDisplay: none stated; MultiIntro: GPL-3.0 |
| Venemon | The Dynamic Target Screen plugin (top-down target view), in the mod's reimplementation; the group position refresh patch; the countermeasure patch with BC46. | Dynamic Target Screen: MIT |
| DF and OutCast | The rus_chat plugin, reimplemented as cyrillic_chat with BC46 (Cyrillic typing). | cyrillic_chat: MIT |
| Aingar | The server's asteroid cube fix, with BC46. | - |
| Cannon | Running while the window is inactive, with adoxa. | - |
| Claude | Linear mipmap filtering, with BC46. | - |
| Dev | The contact list's Far range and refresh time. | - |
| Fox | The weapon list's refresh time. | - |
| FriendlyFire | The cutscene frame rate, with BC46. | - |
| Laz | The borderless window, with adoxa. The MuzzleCone plugin. | - |
| MightImpress | The HudInventory plugin (ship view in the inventory). | none stated |
| Schmackbolzen | The low-detail texture size. | - |
| Stone-D | The limits of the speed read-out. | - |

The mod's credits file also names people whose work the decomp does not contain: art, game data,
the installer, tools, support and testing. They are Bidza, Bolte, Buck Danny, Caenen, DAVENAT0R,
dmutlu, DragonFire, FireFlyEx, Freestalker.fl, IrateRedKite, Jeider, Keenan Weaver, Raikkonen,
Skotty, Thaddeus and Whiskas T-Mech. The list of byte patches also names Rimshot and Whiskas, for
patches the decomp does not take.

## FLHook

The folder [plugins/flhook](plugins/flhook/README.md) contains a port of FLHook, the extension framework
for the Freelancer server, with 15 of its plugins. The source is
[HD Edition's fork](https://github.com/FLHDE/FLHook) of [The Starport's FLHook](https://github.com/TheStarport/FLHook)
(4.0.33 line). FLHook and the port are under the [GNU GPL version 3](plugins/flhook/LICENSE). The
[NOTICE](plugins/flhook/NOTICE) file names the source commit and every change.

- Development, as the fork's README states: mc_horst (initial development), w0dk4 (versions 1.5.5 to
  1.6.0, supervision of 1.6.0 to 2.0.0), FriendlyFire (supervision of 2.1.0 and later), Laz and
  Raikkonen (supervision of 4.0.0 and later).
- Thanked in this README: FriendlyFire (start of the rewrite), Nen (testing and plugins), Aingar
  (plugins and code quality), and all who worked on FLHook before.
- Contributors to the fork's repository, which includes the history of The Starport's: adoxa, Aingar,
  alley, BC46, cannon, Crazy, dwmunster, Friendly0Fire, friendlyfire, IrateRedKite, Lazrius, MrNen,
  Nekura, oliverpechey, raikkonen, Schmackbolzen, Shiniri, w0dk4, wire0, zibbizor.

The authors of the plugins, as their source files state:

| Plugin | Author | Ported to FLHook 4 by |
|---|---|---|
| `afk`, `betting`, `sound_manager`, `stats` | Raikkonen | - |
| `autobuy` | unknown | Aingar |
| `bountyhunt`, `kill_tracker` | \|\|KOS\|\|Acid | Raikkonen |
| `cash_manager` | Lazrius and MrNen | - |
| `condata` | w0dk4 | - |
| `crash_catcher` | Cannon | Laz |
| `mark` | M0tah | Raikkonen |
| `message`, `misc_commands`, `rename` | Cannon | Raikkonen |
| `restarts` | Cannon | Raikkonen and Nen |

## The Starport wiki lists

The project uses two community references from The Starport. The lists below preserve
each page's author names and spelling, including variants that may refer to the same person.

### Crash Offsets

<https://the-starport.com/wiki/fl-binaries/crash-offsets/>: offsets at which the original game
crashes, with their causes. The page collates the offsets of a thread of The Starport forum
(<https://the-starport.net/freelancer/forum/viewtopic.php?topic_id=2987>).
[docs/crash_offsets.md](docs/crash_offsets.md) maps each offset to the decomp's code.

Authors named on the page: adoxa, Aingar, Alex, BC46, Beaglerush, Caenen, Cellulanus,
Cpt_Rei_Fukai, Darklighter, drakohen, EngiN33R, FriendlyFire, Gold_Sear, HeIIoween, Helloween,
Huor, IrateRedKite, Jammi, Jeider, Jos_Naabal, JosByte, Katzenkebap, Laz, Livsi, Lord of the Hell,
Louva-Deus, McDyson, Nightstalker, Nova, Raikkonen, robocop, Tiger_MU, Ven.

### Limit Breaking 101 V2

<https://the-starport.com/wiki/fl-binaries/limit-breaking-v2>: offsets of limits and fixed values
in the original program files, and patches that change them. Many settings keys of
`decomp_extended.ini` expose the values of its entries. The page states: "This list was
originally compiled by Dev in the Lancers Reactor topic Limit Breaking 101. Credit for finding the
original offsets and otherwise starting this list go to Dev."

Authors named on the page: adoxa, Adoxa, Aingar, BC46, Bejaymac, Cannon, Cheese on Toast, Crazy,
Dev, DiscountMarkiplier, fox, Fox, foxUnit01, FriendlyFire, FuryFreelancer, Gold_Sear, HeIIoween,
He||oween, Jeider, Jolly_Roger, josbyte, Laz, Legion, Lord of Lunacy, M0tah, OutCast, Rimshot,
Schmackbolzen, Sethernis, Skotty., Stone-D, Syd, Ven, Venemon, viper, Vital, w0dk4, WhiskasTM,
Xerx, Zephyer.

## Reports

- Skotty [FLSR] reported two random mission bugs involving population exclusion spheres
  (GA-054) and exclusion zones for lawful missions (GA-055). See the
  [bug reports and fixes](docs/retail_bugs_fixed.md).

## Libraries and fonts

[docs/third_party.md](docs/third_party.md) describes each of them, with its licence notice.

- zlib 1.3.1, by Jean-loup Gailly and Mark Adler: the network compression of `DALib.dll`.
- Lua 3.2.2, by TeCGraf, PUC-Rio: the scene scripts of Thorn.
- Ipion Virtual Physics: the physics engine, rebuilt from the original's code.
- FLHook: {fmt} by Victor Zverovich, spdlog by Gabi Melman, JSON for Modern C++ by Niels Lohmann,
  Magic Enum by Daniil Goncharov, refl-cpp by Veselin Karaganev, SQLite, SQLiteCpp by Sebastien
  Rombauts, `result.hpp` by Matthew Rodusek and `Wildcard.hpp` by Florian Schintke.
- The Code Explorer: the fonts Barlow and Barlow Semi Condensed (The Barlow Project Authors) and
  JetBrains Mono (The JetBrains Mono Project Authors), and the libraries Svelte, Cytoscape.js,
  cytoscape-elk, elkjs, Mermaid, Marked, Shiki and MiniSearch.

## Indirect contributions

The AI models used for this project were trained on public material, which includes what the
Freelancer community has published over more than twenty years. The people in the first three
subsections below built a large part of that knowledge through three community projects.
They are named in recognition of that work. None of them took part in this project. The last
subsection names the public sources on the list server protocol.

The names are taken from each project's own credits and from the contributor lists of its
repositories, as of November 2026, in the spelling the source uses. A person can appear under
more than one name.

### FLHook 5 and the Discovery Freelancer fork

The section [FLHook](#flhook) names the people whose work the port contains. The versions named here
are not part of it.

- FLHook 5.0.0 and later: supervised by Laz and Aingar, as its README states. dsyalex is a further
  contributor to its repository.
- Contributors to the Discovery Freelancer fork: araxestroy, danswann, dd84ai, dsyalex, dsydalziel,
  ItsRaisu, JohnWildkins, lnvoker, PhoenixxClaw, VibrantClouds.
- Thanked in the README files of other forks: Niwo and the Hamburg City Server admin team.

### JFLP (Jason's Freelancer Patch)

- Author: Jason Hood (adoxa).
- Credited in its readme and in the patch notes it includes: Bakedpotato, Buck Danny, Crabtree,
  Crazy, Gibbon, Klaus, Louva-Deus, mknote, Moonhead, Phoenix, Raumpirat, Ruppet, Thaddeus,
  Lancer's Reactor, and the WTS team.

### FLUF (Freelancer Unified Framework)

- Lazrius (project creator) and Aingar (co-creator).
- Also credited in its README: BeagleRush, Nekomaru.
- Contributors to the repository: dsyalex, IrateRedKite, josbyte.

### List server protocol

The project used these community sources to check the rebuilt list server library and
protocol description. The people credited here published independent work and had no
direct involvement in the decomp.

- In The Starport's "Freelancer network protocols" thread, ariaxu shared recordings of
  dedicated server registration traffic. Crazy, w0dk4, Cannon, Omicron and Alex. also
  contributed to the discussion.
- M0tah and adoxa discussed the client's server list version check in a separate Starport thread.
- Crazy operates fllistserver.com, a community list server that original clients and servers
  can use by changing the hostname in `freelancer.ini`.
- algr000's open-zone project documents the same message family for Dungeon Siege's
  ZoneMatch server over DirectPlay 8.

## Original game

Freelancer was developed by Digital Anvil and published by Microsoft in 2003.

Microsoft's list server library `gundll.dll` identifies itself as "GUN Dll" version
0.50.142.1 for "MSN Gaming Zone" by Microsoft Corporation. The decomp does not use or ship
that file. `src/Network/GunDll` reimplements the parts of the library that Freelancer calls.
