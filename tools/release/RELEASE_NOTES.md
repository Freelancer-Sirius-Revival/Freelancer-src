# Freelancer Decomp 1.2.1

Changes since 1.2

## Story missions

- **Lost mission offers.** When the game was closed while a story mission was offered, the story did not go on from the automatic save.
  The offer now comes again after loading.
- **Missions that got stuck:**
  - Mission 3: when the pirates at the third buoy or the last enemy at the research station died at a certain moment.
  - Mission 6: after a second false start before the race. The mission now fails, as intended. A false start shortly before the start
    now stops the countdown.
  - Mission 7: when the player was already near the fleet battle at the end of the conversation after the launch.
- **Missions that failed without a mistake of the player:**
  - Mission 2: when Ashcroft's escorts died within about 10 seconds.
  - Mission 9: when the player met a patrol near the arch before the visit to the base of the Blood Dragons.
  - Mission 10: when the time at a jump hole ran out during the jump.
- **Smaller corrections:**
  - Mission 10: an offer that was refused first leaves the bar when it is accepted.
  - Mission 12: the message for the death of King or Juni names them. It said that the player had fled.
  - Mission 13: King is protected at the Osiris from the start. Before, he could die there, and the mission went on without a message.

## Other bugs of the original

- **Radio messages in combat.** A message in combat ended a less important one and was then dropped itself. It now plays.
- **Inventory during a fight.** Jettison and Trade Routes used another item than the selected one, or did nothing, when a part of the
  ship was hit while the inventory was open.
- **More sounds at the same time.** `DACOM.INI` limited the game to 24 sounds, whatever Options said. The limit is now 128.
- The game also reads names that are misspelt in its original data. Five jump gates now have their infocard on the nav map, and eleven
  zones have the space dust that their files name.
- After an interrupted jump the next one fades to white again.

## Bugs of 1.2

- The key map in Options scrolls to the last command again.
- Console: `system <system> <object>` places the ship at the object of the other system.

## Multiplayer

Only the server needs these fixes.

- Players who entered a system later saw hidden wrecks as whole ships, and wrecks and weapons platforms that were already destroyed.
  Now all players see the same.
- **Trades.** A modified client could take goods from the other player, duplicate guns and end the trade requests of others. The server
  now refuses this. It also refuses answers to a bar offer that only another player sees, and hails in the name of other ships.
- Pilots no longer stay silent because of a radio message at the same place in another system.
- FLHook: the event for a destroyed base has the IDs of base and object in the right fields.

## For mod makers

- **Typing errors in INI files.** The log names every section and key that the game does not know, with file and line.
  `[Log] warn_unknown_ini_names = false` turns this off.
- A character on a base that no longer exists starts at its last base or at the home base of new characters. Before, it started at the
  centre of the system, where its ship was destroyed.
- A launch from a base without a dock crashed the game. The ship now starts beside the base.
- Stations and goods with `hit_pts = 0` count as undamaged. Ships could not dock at such a station.
- An unknown base in `mBases.ini` no longer takes the factions of all bases after it.
- Dealers: goods with the price 0 no longer move the click to the wrong row, and long stats can be scrolled.
- In multiplayer, a station with a shield keeps the shield off while its hull is at 0.
- Goods whose nickname differs from that of their equipment: NPCs collect them, mounting them makes its sound, and FLHook no longer
  refuses their sale.
- Plugins: the exported variables of `constants.ini` in `Common.dll` are now fields of six structs, for example
  `g_GameConsts.LootUnseenRadius`. A plugin that uses them has to be built again.

## For developers

- IDs have their own types, for example for ships, bases, goods, factions and players. Mixing two kinds is a compile error.
- The compiler checks the record of every mission controller message.
- About 400 global variables are now local to a file or belong to an object. GunDll no longer uses `goto`.
- Five new guides: economy and dealers, flight HUD, interface, saves and character files, sound and voice.
