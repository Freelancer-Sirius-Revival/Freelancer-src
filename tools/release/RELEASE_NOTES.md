# Freelancer Decomp 1.2

Changes since 1.1

## Highlights

- **Default settings of Freelancer: HD Edition 0.8.** Ships, stations and effects stay visible and detailed at a greater distance,
  NPCs in multiplayer are visible from 6.5 km, dock requests are accepted from any distance, and the ship can roll and strafe
  diagonally in mouse flight. The values of the original can be set in `decomp_extended.ini`.
- **About 120 more bugs of the original fixed.** The most noticeable ones:
  - Light collisions had the sound of a heavy crash, except near the centre of a system.
  - Explosions of capital ships did not push the debris apart.
  - The pieces of most exploding ships and stations did not trail fire and did not explode at the end.
  - NPCs left all loot behind, although the game data names the loot that they want. Patrols now collect it, police and navy take
    only contraband of the commodities, and attackers take nanobots and shield batteries. They pass over crates that they do not
    want or that do not fit into their hold. `[Fixes] npc_loot_preference = false` turns the collecting off.
  - In story mission 2 the escorts did not fight when they were more than 400 m from the player.
  - Wingmen launched missiles and mines at a crate that the player had selected. They now fire only their guns at it.
  - In zones with radiation, such as parts of the Badlands, NPCs and the autopilot expected half the real top speed.
  - The ship's computer did not say "Anomaly detected" when the player found a jump hole.
  - The walls of jump tunnels flickered far from the centre of a system.
  - The barrels of guns did not move when they fired.
  - The warning light for an attacker behind the player's ship never came on.
  - In multiplayer the nav map showed friendly and hostile territory by the wrong reputation.
  - After a lost connection the menu had no scene in the background.
  - Scrolling in the key map, the mission board and the objectives of the nav map had several bugs.
- **Crashes from broken mod data fixed.** Missing entries, wrong values and damaged models, textures, sounds and scenes
  are skipped, and the log names the line or the file.
- **Window and full screen in Options.** The General page has the new options WINDOWED and BORDERLESS FULL SCREEN. The game keeps the
  choice, also after Alt+Enter. The open Options screen shows the new resolution after Alt+Enter; 1.1 kept showing the old one.
- **Reload time in the weapon list.** After a shot, slow weapons such as missile launchers show the seconds until the next one. The
  key `[StatusPanel] show_refire_delay` is gone.
- **Single player console and FLHook.** The decomp includes HD Edition's console for single player and its FLHook for the server.
  Both are plugins and on by default. FLHook has 15 plugins of its own, for example for bounties, duels, a bank, mail, marks and
  repair on docking.

## For server operators

- FLServer loads FLHook with the settings of HD Edition: players cannot damage each other in the first 4 seconds after a launch,
  FLHook writes the death messages, and players are kicked after 2 hours in a base or 10 minutes in the character menu. The settings
  are in `FLHook.json`. An empty `server =` under `[Plugins]` in `decomp_extended.ini` turns FLHook off.
- `help` in FLHook's console window lists the admin commands.
- FLHook warns at the start when its encrypted socket ports are open and `encryptionKey` in `FLHook.json` still has the published
  default value.
- `docs/crash_offsets.md` lists the 169 crash addresses known to the community and what the decomp does at each of them.
- The server rejects damaged packets and packets with impossible values, also from modified clients.
- The server could hang after a long time because it ran out of reputation IDs. This is fixed.
- FLServer saves all players when Windows shuts down.
- Characters with more than 255 items are sent completely.
- The server could crash at login when the characters of an account had a few hundred items in total. This is fixed.
- With 10,000 characters the server starts in 4 seconds instead of almost 3 minutes, because it keeps the character names in a file
  and opens only character files that are new or have changed. The first start reads every file and takes about 20 seconds.
- The server loads all systems at its start, which takes about a second. Errors in system files are in the server's console and in
  FLHook's window before players join, and the server does not pause when the first player enters a system.
  `[Server] preload_systems = false` turns this off.
- The server accepts at most 1,000 messages per second from a player. The fastest guns need about 130. The limit can be changed or
  turned off.

## For developers

| Source code without third-party libraries | 1.1 | 1.2 |
|---|---|---|
| Lines | 649,000 | 515,000 |
| of these code, without comments and empty lines | 488,000 | 411,000 |
| Functions with more than 100 lines | 581 | 163 |
| Functions with more than 200 lines | 106 | 0 |
| Longest function | 1,085 lines | 196 lines |

Numbered parameters and fields have names, hand-written lists are standard containers, records are typed, long functions are
split, and pointers that are only read are `const`. Three examples:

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

The client handled the packets of the server in one `switch` of 1,085 lines. 1.2 has a function for each packet and a table:

```cpp
{ FLPACKET_SERVER_LAND, HandlePacketAs<HandleServerLand> },
```

**How FLHook was ported.** The original FLHook writes the addresses of its functions into the memory of FLServer's DLLs. The
decomp's server calls its plugins itself, for example when a ship takes damage, and FLHook registers for these calls:

```cpp
// original FLHook: an address in server.dll and a function in assembler
{ 0x6D641EC, &Naked__AddDamageEntry, 4, 0, false },
// 1.2
Register(DECOMP_SERVER_DAMAGE_ENTRY, DECOMP_HOOK_BEFORE, OnDamageEntryBefore)
```

The port has no memory patches and no assembler. The server has functions for tasks that FLHook did in many steps, such as renaming
a character, and about 150 bugs of FLHook and its plugins are fixed. `plugins/flhook/README.md` has more examples,
`plugins/flhook/NOTICE` lists every change. Plugins compiled for the original FLHook do not load.
