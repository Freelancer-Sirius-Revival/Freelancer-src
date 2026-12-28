# Credits

## Disclaimer

Freelancer was developed by Digital Anvil and published by Microsoft in 2003. All rights for Freelancer and its original domains, names etc are their property.

The base of this project is a decompilation based on Freelancer’s original binaries, created by the help of AI tools (see below).
The decompilation has been done to ensure the game Freelancer can live on, with as many as possible bugs fixed and improvements that can be built on top of that.
Over the years the community tried to bring Freelancer back with official support from Microsoft, but there have been just no answers to it. Thus we take this into our own hands.

## Authors

- **Giperion**: [initial decompilation](https://github.com/FreelancerDecomp/Freelancer-Decomp).
- **chaosgrid**: [refactoring, naming, documentation, comparison with the original game, bug fixes and network hardening](https://github.com/chaosgrid/Freelancer-Decomp).
- **Skotty**: Further individualized development for [Freelancer: Sirirus Revival](https://github.com/Freelancer-Sirius-Revival).

## Contributors

- **SomeeName**: collisions of moving ships, a server hang with large messages, particles in bases
  after loading a save, colours and ship labels of the HUD, and the builds of `RP8.dll` and `RP9.dll`.
- **Mathero11**: cargo scans by patrols.

## (Partially) Integrated Plugins for Freelancer

The following list of Plugins for Freelancer was used to either take parts of their source code directly,
or re-implementing the ideas they shaped in more fitting ways for this project.
The licenses of these plugins, if provided, can be found in the third-party-licenses directory.

- [BC46](https://github.com/BC46)
  - [FLSharp](https://github.com/BC46/FLSharp)
  - [Freelancer lighting bug fix](https://github.com/FLHDE/fl-lighting-bug-fix)

- [Callum](https://github.com/CallumDev), [BC46](https://github.com/BC46) and others
  - [flplusplus](https://github.com/FLHDE/flplusplus)

- [Jason Hood](https://github.com/adoxa)
  - [Ammo Limit](http://adoxa.altervista.org/freelancer/plugins.html#ammolimit)
  - [Check Loot Volume](http://adoxa.altervista.org/freelancer/plugins.html#chklootvol)
  - [Dynamic Asteroid Extensions](http://adoxa.altervista.org/freelancer/plugins.html#dynastex)
  - [Equip Mass](http://adoxa.altervista.org/freelancer/plugins.html#equipmass)
  - [Fixed Mounts](http://adoxa.altervista.org/freelancer/plugins.html#fixedmounts)
  - [Group Mine](http://adoxa.altervista.org/freelancer/plugins.html#groupmine)
  - [Hail](http://adoxa.altervista.org/freelancer/plugins.html#hail)
  - [Healing](http://adoxa.altervista.org/freelancer/plugins.html#healing)
  - [HUD Shift](http://adoxa.altervista.org/freelancer/plugins.html#hudshift)
  - [HUDless](http://adoxa.altervista.org/freelancer/plugins.html#hudless)
  - [Jason's Freelancer Patch v1.25](http://adoxa.altervista.org/freelancer/index.html)
  - [Moors](http://adoxa.altervista.org/freelancer/plugins.html#moors)
  - [MP Rep](http://adoxa.altervista.org/freelancer/plugins.html#mprep)
  - [Names](http://adoxa.altervista.org/freelancer/plugins.html#names)
  - [Persistent Destructibles](http://adoxa.altervista.org/freelancer/plugins.html#persistentdestructibles)
  - [Scroller](http://adoxa.altervista.org/freelancer/plugins.html#scroller)
  - [Shield Offline](http://adoxa.altervista.org/freelancer/plugins.html#shieldoffline)
  - [Story Factions](http://adoxa.altervista.org/freelancer/plugins.html#storyfactions)
  - [Territory](http://adoxa.altervista.org/freelancer/plugins.html#territory)
  - [Territory MP](http://adoxa.altervista.org/freelancer/plugins.html#territorymp)
  - [Turret Zoom](http://adoxa.altervista.org/freelancer/plugins.html#turretzoom)
  - [Unit Repair](http://adoxa.altervista.org/freelancer/plugins.html#unitrepair)
  - [Wheel Scroll](http://adoxa.altervista.org/freelancer/plugins.html#wheelscroll)
  - [Zone](http://adoxa.altervista.org/freelancer/plugins.html#zone)

- [Jeider](https://github.com/Jeider) & [Might_Impress/Whiskas T-Mech](https://www.moddb.com/members/might-impress)
  - [Freelancer Advanced Widescreen HUD](https://www.moddb.com/mods/freelacer-advanced-widescreen-hud)

- [Laz](https://github.com/Lazrius)
  - MuzzleCone

- [Might_Impress/Whiskas T-Mech](https://www.moddb.com/members/might-impress)
  - [Compact Factions Display](https://www.moddb.com/games/freelancer/addons/compact-factions-display)
  - HudInventory

## The Starport wiki lists

The project used three community-built lists from The Starport to provide bug fixes or changed constants.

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
in the original program files, and patches that change them.

Authors named on the page: adoxa, Adoxa, Aingar, BC46, Bejaymac, Cannon, Cheese on Toast, Crazy,
Dev, DiscountMarkiplier, fox, Fox, foxUnit01, FriendlyFire, FuryFreelancer, Gold_Sear, HeIIoween,
He||oween, Jeider, Jolly_Roger, josbyte, Laz, Legion, Lord of Lunacy, M0tah, OutCast, Rimshot,
Schmackbolzen, Sethernis, Skotty, Stone-D, Syd, Ven, Venemon, viper, Vital, w0dk4, WhiskasTM,
Xerx, Zephyer.

## Indirect contributions

The AI models used for this project were trained on public material, which includes what the Freelancer community has published over more than twenty years.
It is likely that many individual names are missing in the lists above.

## AI models

Most of the reverse-engineering work of the initial decompilation was done with Claude Opus 5.5
at high reasoning effort.

The further work used mainly Claude Fable 5.2, Claude Opus 5.6, Claude Opus 5.5 and Claude Sonnet 5.5, and to smaller extents Gemini 4 Neon and GPT 6.3 Astra, all at high or extra-high reasoning effort.

## Libraries and fonts

- **zlib-ng 2.3.3**, by the zlib-ng authors, based on zlib by Jean-loup Gailly and Mark Adler: the network compression of `DALib.dll`.
- **Lua 3.2.2**, by TeCGraf, PUC-Rio: the scene scripts of Thorn.
- **Ipion Virtual Physics**: the physics engine, rebuilt from the original's code.

### List server protocol

The project used these community sources to check the rebuilt list server library and
protocol description.

- In The Starport's "Freelancer network protocols" thread, ariaxu shared recordings of
  dedicated server registration traffic. Crazy, w0dk4, Cannon, Omicron and Alex. also
  contributed to the discussion.
- M0tah and adoxa discussed the client's server list version check in a separate Starport thread.
- Crazy operates fllistserver.com, a community list server that original clients and servers
  can use by changing the hostname in `freelancer.ini`.
- algr000's open-zone project documents the same message family for Dungeon Siege's
  ZoneMatch server over DirectPlay 8.
