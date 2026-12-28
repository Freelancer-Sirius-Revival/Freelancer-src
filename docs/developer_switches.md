# Developer switches in freelancer.ini

The section `[Developer]` of `freelancer.ini` enables features that the original contains but never runs, and options for tests. Only the decomp reads it. This page lists the keys and the values of `option`. [Developer switches, unused data hooks and unfinished features](architecture/dormant-features.md) describes what each feature does.

To enable a switch, remove the `;` before it in `bin\freelancer.ini` and restart the game or server.

```ini
[Developer]
nav_map_teleport = true
run_when_inactive = true
option = INVERSE MOUSE, 1
option = HUD, 0
```

The client writes each enabled switch to `%LOCALAPPDATA%\Freelancer\FLSpew.txt`, for example `Developer: nav_map_teleport is on`. The exception is `allow_multiple_instances`, which is read before the log is opened. FLServer logs only `missions_cannot_fail`, in its console.

## Keys

All keys except `option` are bools (`true`, `false`, `1` or `0`) with the default false. Each program reads the `freelancer.ini` beside its own EXE at startup.

| Key | Read by | Effect |
|---|---|---|
| `allow_multiple_instances` | Client | `true`: several clients can run on one machine. They use the same user folder, so they share saves and settings. `false`: second client ends at once |
| `nav_map_teleport` | Client | `true`: [button on nav map](architecture/dormant-features.md#nav-map-teleport-nav_map_teleport) moves the ship to the selected place |
| `nav_map_zone_outlines` | Client | `true`: system map shows [outlines of all zones](architecture/dormant-features.md#zone-outlines-on-the-system-map-nav_map_zone_outlines) |
| `run_when_inactive` | Client | `true`: [game continues](architecture/dormant-features.md#background-execution-run_when_inactive) while its window is inactive |
| `menu_layout_frames` | Client | `true`: menu pages show [frames around their controls](architecture/dormant-features.md#menu-layout-frames-menu_layout_frames) |
| `missions_cannot_fail` | Program that runs the missions | `true`: [story missions do not fail](architecture/dormant-features.md#mission-failure-prevention-missions_cannot_fail). It is read when the first mission is created |
| `server_traffic_panes` | FLServer | `true`: status bar of the server window shows [traffic](architecture/dormant-features.md#traffic-panes-in-the-server-window-server_traffic_panes) |
| `option` | Client | Sets one developer option: `<name>, <value>`. Write one line per option. The [table](#developer-option-table) lists the names |

FLServer does not read this section from `SrvLocal-freelancer.ini`.

## Multiplayer

The game does not send a switch to the server. Only the server's own `missions_cannot_fail` has an effect there, and only if the operator has added story missions to `[Initial MP DLLs]`.

`nav_map_teleport` sends the chat command `/teleport`. A server of the decomp moves the ship only for an administrator. An original server shows the command as chat text.

Use `option = DISABLE_COLLIDE` on a server of another operator only with permission. Switches that give an advantage there are cheating.

## Developer option table

- Names are not case-sensitive. Spaces and brackets are part of the name.
- A value is a decimal integer. The last line of a name applies.
- An unknown name or a missing value gives a warning in `FLSpew.txt`, and the line is ignored.
- A name in brackets is a group. The value 0 turns off the whole group, except for `[AUDIO]` and `[PLAYER]` (see the table).

| Name | Default | Effect |
|---|---|---|
| `[INTERFACE]` | 1 | 0: no interface controls, no HUD, no mouse cursor, no text windows. |
| `TEXT` | 1 | 0: font strings off. |
| `NEURONET` | 2 | 0: NeuroNet controls off. Any other value: on. |
| `HUD` | 1 | 0: no gauges, contact rows, target brackets and cruise bar (for screenshots). The corner panels, the weapon list and the NeuroNet buttons stay until `[INTERFACE]` is also 0. |
| `SHIP WIRES` | 1 | 0: ship wireframes off, the target view as well. |
| `TARGET WINDOW LOCK` | 0 | 1: the target view looks at the target in the target's own frame instead of along the player's line of sight. |
| `DRAW MOUSE` | 1 | 0: mouse cursor off. |
| `DRAW TEXT CONTROLS` | 1 | 0: NeuroNet text controls and tooltips off. |
| `DRAW BUTTON CONTROLS` | 1 | 0: NeuroNet buttons off. |
| `DRAW STATIC CONTROLS` | 1 | 0: static controls off. |
| `DRAW SCROLL BAR CONTROLS` | 1 | 0: scroll bars off. |
| `INVERSE MOUSE` | 0 | 1: mouse flight with the vertical axis inverted. The stock Controls screen has no such option. |
| `LIGHTING` | 2 | 0: flat lighting. Any other value: normal lighting. |
| `[BACKGROUND]` | 1 | 0: stars, background and space dust off. |
| `STARS` | 1 | 0: star sphere off. |
| `[OBJECTS]` | 1 | 0: ships, characters, solars and other objects off. |
| `CHARACTERS` | 1 | 0: characters in rooms off. |
| `SHIPS` | 1 | 0: ships off. |
| `PROJECTILES` | 1 | 0: projectiles not drawn. |
| `DEBRIS` | 1 | 0: debris not drawn. |
| `SOLAR` | 1 | 0: solars not drawn. |
| `ASTEROIDS` | 1 | 0: asteroids off. |
| `DYN_ASTEROIDS` | 1 | 0: dynamic asteroids off. |
| `PLANETS` | 1 | 0: planets off. |
| `SUN` | 1 | 0: suns off. |
| `[EFFECTS]` | 1 | 0: effects off. |
| `PARTICLES` | 1 | 0: particles off. |
| `NEBULA` | 1 | 0: nebulae off. |
| `SUN_EFFECTS` | 1 | 0: sun glow and lens flare off. |
| `FLASHLIGHTS` | 1 | 0: lights off. 1: lights with flares. Above 1: the lights of ship equipment have no flares. Below 0: as above 1, and the fixed lights of base rooms are off. |
| `TRADE_LANES` | 1 | 0: trade lane effect off. |
| `SHADOWS` | 1 | 0: room shadows off. |
| `ASTEROID_EXT` | 2 | 0: bands and billboards of asteroid fields off. 1: without billboards. 2: all. |
| `[AUDIO]` | 1 | 0: pitch bend off, and the number of sounds at once is 128 instead of `max_submitted_sounds`. 2: the engine rumble is highest at the top speed with thrusters. |
| `PITCH_BEND_SOUNDS` | 1 | 0: engine pitch bend off. |
| `[PLAYER]` | 0 | Must be above 0 for `AUTO_AIM`. No effect on its own. |
| `AUTO_AIM` | 0 | 5, with `[PLAYER]` above 0: the aim point does not snap onto a lead marker under the cursor. |
| `DISABLE_COLLIDE` | 0 | Not 0: collisions of the player's own ship off on this client, see [collisions of the player's ship](architecture/dormant-features.md#collisions-of-the-players-ship-disable_collide). |
| `SURFACE_HIT_EFFECTS` | 1 | 0: surface hit effects off. |
| `SPLASH_HIT_EFFECTS` | 0 | 1: splash hit effects also on the player's own ship. |
| `AMBIENT` | 0 | n: n added to each channel of the system's ambient light; a sum above 255 is cut to 255, a negative sum wraps round. |
| `LIKE_PETAL` | 0 | 1: base rooms without characters and ships. |
| `ALCHEMY_LOD` | 1 | 0: particle level of detail off. |
| `BATCH_PARTICLES` | 0 | 1: particles drawn through the material batcher (another drawing order). |
| `USE_DYN_VB` | 1 | A value other than 1: dynamic vertex buffers off. |
| `COPY_TO_DYN_VB` | 1 | A value other than 1: copying into dynamic vertex buffers off. |

These options have no effect: `[OUTLINES]`, `PHYS WIRES`, `PHYS SPHERES`, `SHIELDS`, `PHANTOMS`, `HOTSPOTS`, `BUTTONS`, `AUTO OPEN TARGET WINDOW`, `DISPLAY SHIP IDS`, `DISPLAY INTERFACE TIMING`, `DISPLAY PLAYER STATS`, `SWITCHING TARGETS CLEARS MANEUVER`, `VOL_MUSIC`, `VOL_VOICE`, `VOL_SFX`, `VOL_INTERFACE`, `VOL_AMBIENCE`, `VOICE PROFILE OFFSET`, `[MISC]`, `DETAIL_LEVELS`, `CHAR_PLACES`, `LIGHTS_DEBUG`, `COMM_LOG`, `[ALCHEMY_DEBUG]`.

`src/Freelancer/Client/Core/GameOptions.cpp` contains the table, `DeveloperSwitches.cpp` beside it reads the keys of the client.
