# Freelancer Decomp 1.2

You need Windows 11 and an installed copy of Freelancer.

## Changes since 1.1

### Highlights

- **HD Edition settings out of the box.** The default settings are now those of Freelancer: HD Edition 0.8: ships, stations and effects
  stay visible and detailed much farther away, NPCs in multiplayer are visible from 6.5 km, docking works from any distance, and
  the ship can roll and strafe diagonally in mouse flight. Every line can be set back in `decomp_extended.ini`.
- **About 80 further bugs of the original fixed.** You will notice these:
  - A bump no longer sounds like a heavy crash everywhere except near the centre of a system.
  - Exploding capital ships push their debris apart.
  - The ship's computer says "Anomaly detected" when you find a jump hole.
  - The walls of jump tunnels no longer flicker far from the centre of a system.
  - Scrolling the key map, the mission board and the objectives on the nav map works as it should.
- **Broken mod data no longer crashes the game.** Missing entries, wrong values and damaged models, textures, sounds and scenes
  are skipped, and the log names the line or the file.
- **Single player console and FLHook.** HD Edition's console for single player and its FLHook for the server are now part of the
  decomp, both as plugins and on by default. FLHook has 15 plugins, among them bounties, duels, a bank, mail, marks and repair on docking.

### For server operators

- FLServer starts with FLHook and the settings of HD Edition. Players notice that a ship takes and causes no damage in the first
  4 seconds after a launch, that FLHook writes the death messages, and that the server kicks after 2 hours in a base or 10 minutes in
  the character menu. The settings are in `FLHook.json`; `[Plugins] server =` in `decomp_extended.ini` turns FLHook off.
- The crash addresses that the community has collected over the years (169 entries) were checked one by one; each has a row that says
  what the decomp does there.
- The server refuses damaged or impossible packets, also those of a modified client.
- A long-running server no longer runs out of reputation IDs, which could hang it.
- FLServer saves all players when Windows shuts down.
- Characters with more than 255 items arrive complete.
- The server starts faster with many characters: it remembers their names and opens only character files that are new or have
  changed. With 10,000 characters a start takes 4 seconds instead of almost 3 minutes; the first start still reads every file
  and takes about 20 seconds.
- A limit of 1,000 messages per second and player protects the server from a flood. The fastest guns need about 130. The limit can be
  changed or switched off.

### Optional, off by default

- Debris with smoke trails in ship explosions, as the game data describes it: `[Fixes] debris_type_weights`.

### For developers

| Source code without third-party libraries | 1.1 | 1.2 |
|---|---|---|
| Lines | 649,000 | 515,000 |
| of these code, without comments and empty lines | 488,000 | 412,000 |
| Functions with more than 100 lines | 581 | 165 |
| Functions with more than 200 lines | 106 | 0 |
| Longest function | 1,085 lines | 196 lines |

The code has real names instead of numbered parameters and fields, standard containers instead of hand-written lists, typed records
and shorter functions. Three examples:

An NPC fires all its guns after heavy damage:

```cpp
// 1.1
unsigned char const forceAll = sys->Timers.GetTimers()[SystemManagerTimerTable::TIMER_FIRE_GUNS_DAMAGE].Active;
// 1.2
bool const forceAll = sys->DamageReactions.IsActive(DAMAGE_FIRE_GUNS);
```

A ship gets a new list of orders:

```cpp
// 1.1, shortened
std::list<CObjListDirective*>& items = m_Directives.Items;
for (std::list<CObjListDirective*>::iterator it = items.begin(); it != items.end(); ++it)
    (*it)->Release();
items.clear();
if (newList != &items)
    items = *newList;
for (std::list<CObjListDirective*>::iterator it = items.begin(); it != items.end(); ++it)
    (*it)->AddRef();
// 1.2
m_Directives = *newList;
```

The client's packets from the server went through one `switch` of 1,085 lines. Now a table names one function for each packet:

```cpp
{ FLPACKET_SERVER_LAND, HandlePacketAs<HandleServerLand> },
```

- Six new guides explain base interiors, launching, NPC population, ship explosions, the draw order of a frame and the server
  connection. The lists of deviations and of fixed bugs are 30 to 45 percent shorter. The website shows where each page lives in the
  repository.

Saves, characters and multiplayer stay compatible with the original game. A decomp client can play on an original server and the other
way round.

## Installation

1. Install the [Microsoft Visual C++ Redistributable for x86](https://learn.microsoft.com/cpp/windows/latest-supported-vc-redist).
   Multiplayer also requires DirectPlay under Windows Features > Legacy Components.
2. Copy your Freelancer folder, including `DATA`, `EXE` and `DLLS`, to a new location.
3. Extract `freelancer-decomp-1.2-win32.zip`. Copy the contents of the archive's `EXE` folder
   into the copy's `EXE` folder and replace the matching files.
4. Start `EXE\freelancer.exe` to play or `EXE\FLServer.exe` to host a dedicated server.
5. Check the main menu for `DECOMP 1.2`. To switch back, start the original installation.
