# Deviations from the original

This page lists the known differences in behaviour between the decomp and Freelancer 1.1, except bug fixes. Bugs are on the pages [fixed bugs](retail_bugs_fixed.md) and [retained bugs](retail_bugs_kept.md).

The economy, AI and multiplayer protocol are the same as in the original. Saves have the same contents but [are not encrypted](#built-in-client-and-server-changes). A decomp client can play on an original server, and an original client on a decomp server. Mods that change only game data work with the decomp. Plugins built for the original programs do not ([reasons](dll_inventory.md#plugins-and-mods-built-for-the-original)).

- [Display modes and gamma correction](#display-modes-and-gamma-correction)
- [Defaults that differ from the original](#defaults-that-differ-from-the-original)
- [Weapon group controls](#weapon-group-controls)
- [Widescreen](#widescreen)
- [Built-in client and server changes](#built-in-client-and-server-changes)
- [Per-object light limit](#per-object-light-limit)
- [Spotlight falloff in base interiors](#spotlight-falloff-in-base-interiors)
- [Background audio](#background-audio)
- [Optional fixes](#optional-fixes)
- [Windows compatibility](#windows-compatibility)
- [Logs and testing](#logs-and-testing)
- [Checks on game data](#checks-on-game-data)
- [Sirius Revival additions](#sirius-revival-additions)
- [Components not built](#components-not-built)
- [Numerical differences](#numerical-differences)

## Display modes and gamma correction

The original starts in exclusive full screen, or with `-w` or `+f` in a framed window. The decomp has two options for the display mode on the General page of Options:

| WINDOWED | BORDERLESS FULL SCREEN | Display mode |
|---|---|---|
| disabled (default) | enabled (default) | A window without a frame that covers the monitor at the desktop resolution. Options lists only this resolution. Alt+Tab does not reset the graphics device. |
| disabled | disabled | Exclusive full screen, at the resolution selected in Options. |
| enabled | enabled or disabled | The framed window of the original, at the resolution selected in Options. |

![The General page of Options with the rows WINDOWED and BORDERLESS FULL SCREEN below RESOLUTION](media/deviations/display_options.png)

Alt+Enter turns WINDOWED on or off. `PerfOptions.ini` keeps the choice of the player. Until there is one, the game starts with `[Display] mode` of `decomp_extended.ini`: `borderless` (default), `window` or `fullscreen`. `-w` or `+f` (framed window) and `-f` (exclusive full screen) take precedence over both. If the borderless window fails at the start, the client tries a framed window, then exclusive full screen, and logs it.

The page has 14 rows. The new options replace its blank rows. If a mod has filled the page, they are left out.

In the original's framed window, the cursor can leave the game during mouse flight. In both windowed modes of the decomp it stays inside during mouse flight. `[Mouse] confine_cursor = true` keeps it inside whenever the game has focus.

The gamma slider works in all three modes, in the original only in exclusive full screen.

## Defaults that differ from the original

The default settings are those of [Freelancer: HD Edition](hd_edition.md), with [a few exceptions](hd_edition.md#defaults-that-differ-from-hd-edition). The last column gives the default of the decomp and the key of [decomp_extended.ini](ini/decomp_extended.md) with the value for the original behaviour. The defaults of the [display mode](#display-modes-and-gamma-correction), the [lights per object](#per-object-light-limit), the [index of character names](#built-in-client-and-server-changes) of FLServer, the [frame limiter](#windows-compatibility) and the [logs](#logs-and-testing) also differ.

In multiplayer, the larger viewing distances, roll in mouse flight, diagonal strafing and the zoom in turret view can be an advantage over players of the original. Check the rules of the server.

**Menus, previews and sound**

| Feature | Original | Decomp, and key for the original behaviour |
|---|---|---|
| Intro movies | Play before the main menu. | Skipped. `[Startup] play_movies = true` |
| Online-play notice before the server list | Shown. | Not shown. `[MainMenu] show_online_notice = true` |
| Escape in a cutscene | Skips it only if the story allows it. | Skips every cutscene. `[Cinematics] escape_skips_all = false` |
| Highlighted menu text | Blinks on and off. | Fades in and out. `[Interface] smooth_text_blink = false` |
| Mouse wheel in ship previews | No effect. | Moves the camera 3 m per notch. `[ShipPreview] zoom_speed = 0` |
| Screenshots | BMP files. | PNG files. `[Screenshots] format = bmp` |
| Slider for total sound elements | 8 to 32. | 32 to 120. `[Sound] sound_elements_min = 8`, `sound_elements_max = 32` |
| Sounds at the same time | At most 24. | At most 128. The slider for total sound elements can set fewer. `maxSoundChannels = 24` in `[SoundManager]` of `DACOM.INI` |
| Sector names | Row number first (Sector 4C). | Column letter first (Sector C4). `[Interface] sector_letter_first = false` |
| Captions on arrival in a system, at a base and after a trade lane | In capitals (NEW YORK SYSTEM, LIBERTY SPACE.). | As the names are written in the resources (New York System, LIBERTY Space.). No key. |
| Caption for entering a named zone, such as a nebula | None. | Shown, one line for each zone, also on arrival in the system and after a launch. Dangerous zones have a yellow, orange or red caption (`zone_colour_low`, `zone_colour_medium`, `zone_colour_high`). `[ArrivalText] show_zone_names = false` |
| Values of power plants, engines, scanners, tractor beams and armour in infocards | Not listed. | Listed. The stock game has no goods of these kinds, so only mods change. `[Inventory] extra_equipment_stats = false` |
| Dealer message for a good that needs a better reputation | Says that the reputation is too low. | Names the required reputation, in English in every language version. No key. |
| Game cursor while the mouse is outside the window | Drawn. | Hidden. `[Mouse] hide_cursor_outside_window = false` |

![A fighter in a blue nebula with the caption ENTERING TAHOE ICE CLOUD at the upper left](media/deviations/zone_caption.png)

The caption on entering the Tahoe Ice Cloud in California.

![Two infocards of an engine: both give a theoretical top speed of 0, the right one also a top speed of 80 m/s and a cruise charge time of 5 seconds](media/deviations/infocard_values_pair.png)

The infocard of an engine in a mod that sells engines, with `extra_equipment_stats` off (left) and on (right).

**Flight controls and instruments**

| Feature | Original | Decomp, and key for the original behaviour |
|---|---|---|
| Target name | Appears letter by letter. | Appears at once. `[TargetPanel] name_typewriter = true` |
| RADIO key (P) | No effect. | Hails the target, like the button of the target panel, whose tooltip names the key. No key. |
| Weapon list | Refreshed once per second. | Ten times per second. `[StatusPanel] refresh_interval = 1` |
| Dock request | Refused beyond 10,000 m. | Accepted from any distance. No key. |
| [Weapon groups](#weapon-group-controls) | Toggling a weapon also changes the active group. | Only Assign Weapon Group changes a group. `[WeaponGroups] explicit_assignment = false` |
| Digit for the weapon group in the weapon list | None. | Shown. `[StatusPanel] show_weapon_groups = false` |
| Voice line for a new jump hole | None: the game asks for a line that the stock files do not have. | "Anomaly detected". `[Hud] jump_hole_voice = false` |
| Contact list | Rebuilt every 3 s. | Every 1.5 s. `[ContactList] rebuild_interval = 3` |
| "Far" in place of the distance | From 99,999 m. | From 999,999 m. `[ContactList] range_far_limit = 99999` |
| Speed display | Dashes above 999 m/s. | Numbers up to 99,999 m/s. `[Gauges] speed_text_max = 999` |
| Speed display in cruise | At most 300 m/s. | Up to 99,999 m/s. `[Gauges] cruise_speed_text_cap = 300` |
| Roll keys in mouse flight | No effect. | Roll the ship. `[Controls] roll_in_mouse_flight = false` |
| Two strafe keys together | The last key counts. | Strafe diagonally with the force of one strafe. `[Controls] diagonal_strafe = false` |
| Fire weapons command | Also drops countermeasures. | Does not. No key. |
| Mouse wheel in turret view | Sets the throttle. | Moves the camera up to 1,000 m behind the ship. `[TurretView] wheel_zoom = false` |
| Target view | Takes the place of the contact list. | In a second window beside the contact list and the formation list, with names, rank and the buttons for sub-targets and trade. `[TargetPanel] always_show_wireframe = false`. See [second windows](#second-windows-of-the-hud-panels). |
| View of the player's ship | None. | In a second window beside the weapon list. No key. |
| Switch-to-target key | Shows the target in the expanded panel. | Also switches the target view between behind and top-down. `[TargetPanel] switch_to_target_toggles_top_down = false` |

**Multiplayer and chat**

| Feature | Original | Decomp, and key for the original behaviour |
|---|---|---|
| Positions of group members on the open nav map | Updated every 30 s. | Every second. `[NavMap] group_position_poll_interval = 30` |
| Length of a chat message | 80 characters. | 127 characters. `[Chat] input_max_chars = 80` |
| Chat history | 32 messages. | 127 messages. `[Chat] history_lines = 32` |
| Ctrl+Up and Ctrl+Down in the chat input | Change the recipient, like Up and Down. | Recall sent lines that start with the text before the cursor. `[Chat] input_history_keys = false` |
| Server list | Asks the list server and the local network. | Also asks `127.0.0.1:2302`, a server on the same computer. `[ServerList] direct_servers =` (empty) |
| Formation with a group member of a hostile faction | Refused. | Allowed. `[Group] formation_with_hostile_members = false` |

**Viewing distance, model detail and debris**

| Feature | Original | Decomp, and key for the original behaviour |
|---|---|---|
| Draw range in a system without `space_farclip` | 20 km. | 40 km. `[Space] default_draw_range = 20000` |
| Search range for small solars | 10 km. | 150 km. `[Space] object_query_range = 10000` |
| Distances at which ships, equipment and stations change to simpler models | As in the game data. | 15 times as far. `[Graphics] lod_range_scale = 1` |
| Distances at which particles and beams disappear | As in the game data. | 15 times as far. `[Effects] distance_scale = 1` |
| Distances at which characters in bases and cutscenes change to simpler models | As in the game data. | 15 times as far. `[Graphics] character_detail_scale = 1` |
| Debris near an exploding large ship or station | Stays in place, because the blasts of the game data do nothing ([CB-272](retail_bugs_fixed.md#cb-272)). | Is pushed away, with a tenth of the force in the game data. `[Effects] fuse_impulse_scale = 0` |
| Debris of an exploding ship or station | Plain pieces that disappear when the player looks away. | The debris of the game data: most pieces trail fire, and they explode at the end ([CO-075](retail_bugs_fixed.md#co-075)). No key. |

A small solar is drawn within the smaller of draw range and search range. The search range does not apply to ships, projectiles, loot and debris.

![Planet Manhattan and Newark Station seen from 13 km, and below two framed places magnified: on the right, ships, trade lane rings and docking rings appear there](media/hd_edition/distance_keys_pair.png)

Planet Manhattan and Newark Station from 13 km, with the distances of the original (left) and the defaults of the decomp, which are HD Edition's values (right).

**Image quality**

| Feature | Original | Decomp, and key for the original behaviour |
|---|---|---|
| Anti-aliasing | None. | Four samples per pixel. `[Graphics] multisample_count = 0` |
| Filter for enlarged textures | Linear. | Anisotropic. `[Graphics] texture_mag_filter = linear` |
| Filter for reduced textures | Linear. | Anisotropic. `[Graphics] texture_min_filter = linear` |
| Limit of the anisotropic filter | 1. | 16. `[Graphics] max_anisotropy = 1` |
| Filter between mipmap sizes | Nearest size, so a line can cross a surface where the size changes. | Blends two sizes. `[Graphics] texture_mip_filter = point` |
| Largest texture size with the option for high detail textures off | 128 pixels. | 8,192 pixels, so stock textures keep their size. `[Graphics] low_detail_texture_size = 128` |
| Gamma at the lowest setting of the slider | 1. | 0.75. `[Graphics] gamma_min = 1` |

If the graphics card does not support a value, the client uses a lower one and logs it. Materials with their own filters keep them.

![Newark Station's tower and docking deck seen at a steep angle, and below them the tower's face magnified four times: on the right its panel lines are sharp, on the left blurred](media/deviations/graphics_defaults_pair.png)

Newark Station from 700 m with the settings of the original (left) and of the decomp (right), both without anti-aliasing.

**Saves and logs**

| Feature | Original | Decomp, and key for the original behaviour |
|---|---|---|
| `Restart.fl` in single player | An existing file is used again. | Written anew from the new-game template at every login. `[Saves] reuse_restart_file = true` |
| `FLSpew.txt` | Messages without a time. | With local date and time. `[Log] spew_timestamps = false` |
| Console and log file of FLServer | Lines without a time. | With local date and time. `[FLServer] log_timestamps = false` |

**Gameplay and server**

In multiplayer, only the values in the `decomp_extended.ini` of the server count. In single player, the game reads them.

| Feature | Original | Decomp, and key for the original behaviour |
|---|---|---|
| Explosion damage to the hull | Falls off with distance in three steps. | Full damage to every object that the blast reaches. `[Damage] explosion_hull_falloff = true` |
| Ammunition of launchers with several barrels | One round per shot. | One round per projectile ([GA-132](retail_bugs_fixed.md#ga-132)). `[Fixes] ammo_per_barrel = false` |
| Loot that NPCs collect | None in the stock game. | The loot that the game data names ([GA-245](retail_bugs_fixed.md#ga-245)): patrols, scouts, traders and scavengers take all loot, attackers nanobots and shield batteries, freighters commodities, escorts and transports none. A faction with a list of goods takes only these commodities, for example police and navy Cardamine and Alien Artifacts. Ships of story missions take no loot, and no NPC takes the loot that belongs to a mission. `[Fixes] npc_loot_preference = false` |
| Crates that a collecting NPC passes over | Every crate behind the first one that it does not want. It can also wait beside a crate that does not fit into its hold. | Only those that it does not want or that do not fit ([CO-001](retail_bugs_fixed.md#co-001), [CO-102](retail_bugs_fixed.md#co-102)). `[Fixes] npc_loot_scan_skips_unwanted = false`, `npc_loot_scan_skips_oversized = false` |
| Escorts in story mission 2 | Do not fight when they are more than 400 m from the player. | Fight up to 50 km from the player, the distance in the mission file ([CO-100](retail_bugs_fixed.md#co-100)). No key. |
| Top speed that NPCs and the autopilot expect in a zone with damage or interference, such as the Badlands | Half the real one, so they misjudge formation speed and braking distance. | The real one ([CO-073](retail_bugs_fixed.md#co-073)). No key. |
| Loot outside the range of the tractor beam | Armoured transports fly to it. | Armoured transports stay on their course; fighters and freighters still fly to it ([CO-076](retail_bugs_fixed.md#co-076)). No key. |
| Weapons of a wingman whose leader has selected a crate or an asteroid | Guns, missiles, torpedoes and mines. | Guns only ([XS-011](retail_bugs_fixed.md#xs-011)). No key. |
| Reputation change when a player destroys a cargo pod of a depot | Always -0.1 with the owner. | `event = object_destruction` of the owner in `empathy.ini`, as for its ships. No key. |
| Attitude at or below which a base, jump gate or other docking target refuses a ship | -0.6. Ships with this attitude are also hostile. | -0.4, so some ships are refused that are not hostile yet. No key. |
| Jump gate whose faction is hostile to the ship | Lets the ship through. | Refuses the ship, like a base. Jump holes let every ship through. No key. |
| Highest rank that a line of `PTough.ini` can give | 40. | 100. No key. |
| Time after the last damage until the server repairs the hull at 0 and the disabled launchers of a static solar, such as a station or weapon platform, in multiplayer | 60 s. | 600 s. No key. |
| Distance at which a multiplayer client sees NPC ships, solars and loot | 2,500 m. | 10,000 m. No key. |
| Distance at which a multiplayer client sees other players | 5,000 m, members of the group 10,000 m. | 20,000 m for both. No key. |
| Distance to a player within which NPC ships do not expire, in multiplayer | 2,500 m. | 6,500 m. `[NpcLife] persist_distance_mp = 2500` |
| Call sign that NPCs give the player | Faction of the player, formation Alpha and a number from the player's ID. | Freelancer Alpha 1-1. `[Comm] player_faction =` (empty), `player_number = -1` |

## Weapon group controls

In the original, toggling a weapon changes the active group at once, and switching to another group also saves the current selection in the group that you leave. At launch the game activates group 1 and creates it from the current selection if it does not exist.

In the decomp, only Assign Weapon Group changes a group in flight. Toggling a weapon changes the current selection, and activating the group again restores the saved one. At launch the game activates group 1 if it exists and creates none.

The small digit to the left of the weapon slot is the group of the weapon:

- Yellow: the weapon is in the active group. Toggling a weapon clears the yellow colour.
- Grey: the most recently used group that contains the weapon, or the lowest one if none was used.
- No digit: the weapon is in no group.

![Three weapon lists with a missile launcher, four guns, a mine dropper and a countermeasure dropper: no group digits on the left, yellow digits beside the four guns in the centre, only grey digits on the right](media/deviations/weapon_groups_pair.png)

The four guns are in group 1, the missile launcher and the mine dropper in group 2: the original's list (left), the decomp's list with group 1 active (centre) and after weapon 4 was toggled off (right).

`[WeaponGroups] explicit_assignment = false` and `[StatusPanel] show_weapon_groups = false` restore the original behaviour independently of each other.

## Widescreen

The original offers 4:3 resolutions only. The decomp offers resolutions of any aspect ratio. A wide screen shows the same height as 4:3 and more at both sides. This is always active.

- In full screen and in the framed window, Options lists the resolutions from 800×600 with the aspect ratio of the desktop, the original's five 4:3 resolutions and the active one, at most 32. For the framed window it leaves out resolutions that do not fit on the desktop.
- Each resolution is listed once, with 32-bit colour. The original lists 16-bit colour as well.
- Without a saved resolution, full screen starts at the desktop resolution.
- The interface keeps its 4:3 shape and scales with the height. The status panel and the NeuroNet buttons are at the right edge, the target, contact and comm windows, the arrival text, the chat and the descriptions of buttons at the left edge.
- Cutscenes show the part of the scene that the original shows on 4:3, as large as possible. The bars at the top and bottom are thin at 16:9; screens wider than 1.85:1 get bars at the left and right. The scenes are made for 4:3: with more at both sides people wait or appear at the edges, and overlays and floors end inside the picture. `[Cinematics] original_picture = false` shows more at both sides, `letterbox_aspect = 1.333` shows the whole 4:3 picture.
- In 24 room views the walls, the ground or the sky of the set end inside a wide picture, for example in the bar on Planet New Berlin and on the deck of six Bretonia bases. These views are shown closer, on 16:9 by up to 30%, so they show less at the top and bottom than on 4:3.
- In 15 bars the camera stands close to a wall or a column, which would be cut open at the left edge of a wide picture. These views draw nearer objects than the original.

![Planet Manhattan at 4:3 and 16:9 with the corner HUD windows at the screen edges](media/deviations/widescreen_pair.png)

The same frame at 1200×900 (left) and 1600×900 (right).

![The landing of the freighter in the first cutscene at 16:9: on the left the blue news overlay ends before both edges, on the right it covers the picture](media/deviations/cutscene_picture_pair.png)

The first cutscene at 16:9 with `original_picture = false` (left) and with the default (right).

## Built-in client and server changes

These changes are always active. The [HD Edition page](hd_edition.md#features-without-a-key) lists further ones, for example copy and paste in input boxes and custom fonts.

- **Bases and cutscenes.** The original limits them to 20 or 30 fps. The decomp applies only `[Graphics] max_fps`.
- **Planets and suns.** The original simplifies them with distance. The decomp always draws the finest mesh, so the outline does not change in steps.
- **Mouse wheel.** It scrolls the list, infocard or chat history under the cursor, also in space, and moves the slider under the cursor. In the original it has no effect there, and in space it always sets the throttle.
- **Load and save buttons.** They take clicks over their full width. In the original, clicks near the edges miss.
- **Sub-target arrows.** The original shows them only for capital ships, the decomp for every ship with sub-targets.
- **Reload time in the weapon list.** After a shot, a weapon with a delay of at least 1 s shows the seconds until its next shot at the end of its row.
- <span id="second-windows-of-the-hud-panels"></span>**Second windows of the HUD panels.** As with the plugins of the mod Freelancer Advanced Widescreen HUD, the target panel shows the target beside the contact list, and the status panel shows the player's ship beside the weapon list, from above and with the colours of its damage. A click on a weapon of the ship switches it on or off. While `always_show_wireframe` is on, the button and the key for the target view leave the list open and only change between the view from behind and from above, and the keys for sub-targets also work while the list is open.
  - The size of an object in both views comes from the sphere around its complete model, as in the ship view of the inventory and at the ship dealer. In the original, equipment and shield also count, so the same ship can have different sizes. Guns are drawn in their default position, not as they were turned when the target was selected.
  - The models `HUD_target.cmp` and `HUD_shipinfo.cmp` in `DATA\INTERFACE\HUD` must contain the second window, and `interface.generic.vms` in `DATA\INTERFACE` its meshes. With the files of the original game, both views are drawn without a frame.
  - Do not load `HudTarget.dll`, `HudStatus.dll` or `HudShift.dll` as well. They change the original program at fixed addresses.
- **Names of players.** The contact list, the target panel and the labels in space show them like names of NPCs: font `HudSmall`, the same height in the row, and the colour of the attitude. The original uses the font `PlayerName` and sets the names a little lower, and it shows group members in pink and players who request a trade in purple. These two colours remain on the icon in the contact list and on the markers in space.
- **Ships filter of the contact list.** It also lists other players. The original lists them only under Important and All.
- **Trade window.** In a trade between two players, the items are sorted as in the inventory: the credits first, then weapons, ammunition, external equipment, internal equipment and commodities. The original lists them in the order in which they came on board.
- **Net worth.** The player information page also shows it in multiplayer.
- **Group members.** The original can mark a member of the player's group as an enemy because of the reputation. In the decomp, group members are neutral for attack markers, battle music and nearest-enemy targeting, and the information window says `GROUP MEMBER`.
- **Targeting cursor.** It has the pink or purple colour of the contact list for group members and for players who request a trade.
- **Saves.** The original encrypts character files (`FLS1`) and reads both forms. The decomp writes and reads only plain text, which the original can load too. Encrypted saves, multiplayer characters and templates next to the EXE do not load until a tool has decrypted them ([plain and encrypted files](architecture/saves-and-character-files.md#plain-and-encrypted-files)).
- **Server start.** The original opens every character file to read the name of the character. The decomp keeps the names in `Accts\MultiPlayer\character_names.txt` and opens only files that are new or have changed. The file can be deleted at any time. With `[Accounts] character_name_index = false` the server opens every file.
- **Systems on the server.** The original server loads a system when its first player arrives, and logs the errors in its files then. The decomp loads all systems when a multiplayer server starts. That takes about a second and 80 MB of memory. All errors in system files, such as an unknown archetype, loadout or encounter, are in the server's console before players join. The original game data gives ten harmless warnings about the tractor beam `ge_s_tractor_01` in the loadouts of battleships and liners that work as stations. `[Server] preload_systems = false` loads the systems as the original does.
- **Crash reports.** The original waits up to 60 seconds for a hardware report of `dxdiag.exe`. The decomp makes none.

![Two target windows with the wireframe of a Liberty Navy fighter: only the right one has two arrow buttons at the edge](media/deviations/subtarget_arrows_pair.png)

The target window for a fighter without (left) and with (right) the sub-target arrows.

![Two weapon lists: on the left a small yellow 0.7 at the end of the rows of the missile launcher and the mine dropper, on the right only their ammunition](media/deviations/reload_time_pair.png)

The weapon list after a missile and a mine were fired (left) and when both weapons are ready again (right).

![The information window of the player Wingman with the line ATTITUDE: GROUP MEMBER, and a pink arrow at the target window](media/deviations/group_member.png)

The information window of a group member. The pink targeting cursor points to the member's ship outside the view.

## Per-object light limit

The original lights an object with the four lights of the longest range. In New York, the system light and the lights of three planets and moons can take all four places, so an explosion does not light the ship. The decomp uses up to ten lights, or fewer if the graphics device supports fewer (usually 8). `[Lighting] object_light_count = 4` restores the original limit.

![The ship and debris look warmer with eight lights. The difference image isolates the extra lighting.](media/deviations/object_lights_pair.png)

Six ships explode 30 m from the player: at most four lights per object (left), at most eight (centre) and the difference (right).

## Spotlight falloff in base interiors

Some spotlights of cutscenes have the same angle for the fully lit inner cone and the outer edge. On current Windows this leaves the underside of a ship brightly lit and draws sharp black bands across faces, for example when Trent first meets Orillion on the Osiris.

The decomp divides the inner angle of every spotlight by 1.75, as [BC46's lighting fix](https://github.com/FLHDE/fl-lighting-bug-fix) of HD Edition does, so the light fades towards the outer edge. This is always active.

![Orillion's face in the hangar of the Osiris: on the left with bright areas and hard-edged dark bands, on the right evenly lit](media/deviations/spotlight_falloff_pair.png)

Orillion on the Osiris with the inner angles of the original (left) and of the decomp (right).

## Background audio

The original is silent while another window has focus. The decomp is too by default, but `[Sound] inactive_volume` can set a volume for this case: `0` is silent, `0.5` half the signal level, `1` the full volume.

## Optional fixes

The other fixes of bugs are always active. These four change what players lose or use up, so each has a key in `[Fixes]`. All are on by default; `false` restores the original. The number links to the entry in the list of [fixed bugs](retail_bugs_fixed.md).

| Key | Bug | Original | With the fix |
|---|---|---|---|
| `npc_loot_preference` | [GA-245](retail_bugs_fixed.md#ga-245) | NPCs collect no loot in the stock game, because `loot_preference` counts only in upper case. | NPCs collect the loot that their pilot and their faction name. |
| `npc_loot_scan_skips_unwanted` | [CO-001](retail_bugs_fixed.md#co-001) | An NPC that collects loot stops at the first crate that it does not want or cannot take. | It checks the other crates in range too, so the player loses more loot to NPCs. |
| `npc_loot_scan_skips_oversized` | [CO-102](retail_bugs_fixed.md#co-102) | An NPC that collects loot can choose a crate that does not fit into its hold, and stays beside it. | It skips crates of which not a single unit fits. |
| `ammo_per_barrel` | [GA-132](retail_bugs_fixed.md#ga-132) | A launcher with several barrels uses one round per shot. | It uses one round per projectile, as in HD Edition. |

## Windows compatibility

These changes are always active.

- **Display scaling.** Above 100% desktop scaling, Windows can stretch the picture of the original and hide the resolution of the desktop from it. The decomp's client and server get the real resolution.
- **Frame limiter.** The original sleeps between its checks of the time. Such a sleep can take 15.6 ms, so the game can stay at 60 fps or less. The decomp does not sleep, which keeps one processor core busy. With `[Graphics] frame_cap_sleep = true` it sleeps 1 to 2 ms.
- **IPv6 answers in the server search.** Current versions of DirectPlay can also answer a server search with IPv6 addresses, to which the game cannot connect. The decomp ignores them and uses the IPv4 answer of the same server.
- **Memory.** The original client can use 2 GB of memory, which large mods can exhaust. The decomp's client can use 4 GB on 64-bit Windows.
- **MP3 driver.** The original looks for the Fraunhofer MP3 driver by a name that current Windows does not use. The decomp finds it by both names. This makes a difference only if another MP3 driver is installed, which the original may use instead. If a sound cannot be loaded, the log names the file.

## Logs and testing

- **Names and places.** The log gives known nicknames beside IDs, for example `3197728322 (Li01_08)` for Newark Station. The source file and line in a message are those of the decomp.
- **Repeated messages.** `FLSpew.txt` gives equal messages in a row once, with the number of repetitions. Errors are always written in full. `[Log] spew_collapse_repeats = false` writes every message.
- **Warnings that are off.** The original warns when a base uses its default room and when a loadout names a hardpoint for internal equipment. Both are harmless, so the decomp writes these warnings only with `[Log] warn_missing_start_location = true` and `[Log] warn_internal_on_hardpoint = true`.
- **String pool.** The game keeps nicknames in a pool of 1,536 KB. When it is full, the original logs `StringCache overflow! (1536 KB)` for each further name. The decomp also logs once how much of the pool the game data and the clients use, with the three clients that use most (`StringCache full: ...`).
- **Several clients on one computer.** The original allows one. The decomp always allows more. They use the same user folder, so they share saves and settings.

## Checks on game data

Errors in game data, saved games and network messages that crash or hang the original have a defined result in the decomp. Usually the item with the error is left out and the log names the file, the section or the ID. Fields that the original leaves uninitialised start with a fixed value, usually zero. Correct data gives the same result as in the original.

These are errors that a mod can contain:

| Place | Error | Result in the decomp | In the log |
|---|---|---|---|
| **Settings and interface** | | | |
| `DACOM.INI`, `dacomsrv.ini` | Key before the first section | The key is skipped. | yes |
| | `]` missing after a section name, or other text at the end of a line | Reading of the file ends at this line. | yes |
| `DACOM.INI` | `FLBeamAppearance.poolSize = 0` | Beams are not drawn. | no |
| `hud.ini` | `[Waypoint]`, `[Status]`, `[Target]` or `[Targetable_Objects]` missing | The element has its default values. | yes |
| | Fewer than four `maneuver` lines | Empty buttons fill the panel. | yes |
| `mouse.ini` | `anim` without frames | One frame is used. | yes |
| `NavMapTextures.ini` | Shape of the route or the trade lanes missing | The route or the lanes are not drawn. | yes |
| Interface files | `mesh` or `hardpoint` of 256 or more characters | The value is ignored. | yes |
| | TGA picture shorter than its header says | The picture is not shown. | yes |
| | Font of the news ticker without character widths | The ticker stays empty. | yes |
| | Texture library of the mission or news vendor missing | The screen keeps its own picture. | yes |
| Text resources | Text longer than the game's buffer, also the currency sign (string 31) | The text is cut. | no |
| **Ships, equipment and effects** | | | |
| INI files of the game data | Section or key that the game does not know, for example misspelt | It is skipped, as in the original. The log names it with file and line, or in a BINI file with the nickname of the section, up to 100 per file and each place once. `[Log] warn_unknown_ini_names = false` switches this off. | yes |
| `[Good]` of a ship package | Hull or ship missing | The package is not shown and cannot be bought. | yes |
| Collision group of a ship | `dmg_obj` does not exist | The damaged part is not shown in a base. | yes |
| Shield generator, tractor beam | Unknown sound or `operating_effect` | No sound or effect. | sounds only |
| `solararch.ini` | Archetype `waypoint` missing | Waypoints are not shown in space. | yes |
| Effect shapes | `shine` missing | Lights on ships have no flare. | yes |
| `[LightAnim]` | No `frame`, or a single one after time 0 | The animation is left out. | yes |
| `[gate_tunnel]` | `[layer]` before the first tunnel | The section is skipped. | yes |
| **Systems and bases** | | | |
| `universe.ini` | Destination of a jump missing in the client's data | The client leaves space as after a lost connection. | yes |
| | Base without `file` | Its infocard lists no goods. Entering the base ends the game with a message. | message |
| | `system` of a base missing | The infocard of the base lists no dealers. | yes |
| System file | Jump effect of a gate missing | The gate has no ring effects. | yes |
| | Zone of a planet ring missing | The ring is not drawn. | yes |
| | More than 46 terrain zones, or their texture changes more than 15 times from one zone to the next | The other zones have no terrain on the nav map. | no |
| Asteroid field | `asteroid` of `[DynamicAsteroids]` missing or without a mesh | The field has no moving asteroids. | if missing |
| Rooms of a base | A script or the server names a room that no base has | The player stays in the present room, or starts in the start room of the base. | yes |
| | Start room of the base missing | The game ends with a message. | message |
| New characters | Loadout of the package missing | The character has no equipment. | yes |
| | Faction without base, package or pilot | The first complete faction is preselected. Without one, no character can be created. | if none |
| `[FactionGood]` | `MarketGood` before a known `faction` | The line is left out. | yes |
| Encounters | Formation without `arrival` | All ways to arrive are allowed. If none is possible, the formation does not appear. | no |
| **Missions and saved games** | | | |
| `[Trigger]` | Second condition (`Cnd_...`) | It replaces the first one. | yes |
| Objectives | More than 99 | The nav map shows the first 99. | yes |
| Saved game | `equip` or `cargo` names an unknown item | The item is left out. | yes |
| | Unknown `encounter_type` | The line is skipped. | yes |
| **Scripts (`.thn`)** | | | |
| Room markers | Name of 16 or more characters | The name is cut to 15 characters. | yes |
| Lights | More than 64 in the running scripts | The others stay dark. | yes |
| Sounds | Template `VoiceProfile` without a voice line | No voice. | yes |
| `SET_CAMERA`, `START_CAMERA_PROP_ANIM` | The entity is neither a camera nor a monitor | The event has no effect. | no |
| **Models** | | | |
| `.dfm` | File, skeleton or meshes missing, or a table that does not fit the mesh | The character is not shown. | yes |
| | Face group without indices | The group is not drawn. | no |
| `.3db`, `.cmp` | `VMeshData` or `VWireData` shorter than its header says | The mesh or wireframe is not loaded. | yes |
| `.sph` | `Sides` missing | The sphere is not drawn. | yes |

The [crash offsets](crash_offsets.md) list crashes of the original by address.

## Sirius Revival additions

These features are not in the original nor in the decomp this version is based on. Those without a key are always active.

### Landing pads

The original reads `docking_sphere = pad` as `ring`, and no stock object uses it. Now it is a docking point of its own for ships with `can_use_berths`: a player's ship lands at the base, and an NPC parks there as at a moor and stays in space. Both launch facing the pad, back out and then turn around. The original ends a player's launch after 15 s. That is enough for a way out of about 120 m, as at depots and mining bases. At large stations (more than 200 m) the player gets control back while the ship still faces the station. In multiplayer, the client and the server both need this version.

### Mooring points for players

Stations and mooring fixtures have mooring points for transports and capital ships, but in the original only NPCs can use them. A player's ship that moors stays in space.

Now a player's ship lands at the base when it moors, with the behaviour of adoxa's Moors plugin. In multiplayer, the client and the server both need this version.

- A ship uses moors when its `mission_property` in `shiparch.ini` is `can_use_small_moors`, `can_use_med_moors` or `can_use_large_moors` and it has no `can_use_berths`. No ship on sale in the stock game does, so this has a use only in mods.
- The Dock manoeuvre is offered for objects that have only mooring points, such as mooring fixtures. The station still refuses a ship that fits none of its terminals.
- At a base with several dockable objects the ship launches from the first one that has a free terminal for it. At a planet a moored ship leaves from the mooring fixture and not from the docking ring.
- The ship launches facing the moor and backs out. Then the player has control, and the ship still faces the moor. NPCs turn around after backing out, as in the original. The original ends a player's launch after 15 s, so a slow ship can hand back control before it has backed out completely.
- Mooring needs a base: at a mooring point of an object without one the ship stays in space.
- In multiplayer, other players see a ship that has moored disappear, because its player is in the base.

Some details differ from the plugin. The plugin launches a moored ship from the last dockable object of the base, whether or not that has a mooring point, and does not test for a base. In single player, ships that use berths still launch from the first berth, where the plugin picks a random one. The launch direction is exact at tilted stations too. Small mooring points follow the same rule as medium and large ones. The original knows `docking_sphere = moor_small` but ignores `mission_property = can_use_small_moors`, so no ship could use them, except an NPC with that name as its `npc_class`.

### Interface

- **Reputation in multiplayer.** The nav map and all dealers use the reputations that the server sends ([CB-279](retail_bugs_fixed.md#cb-279)). The original equipment dealer sells without the right check until the answer arrives. Now ships, equipment and commodities are greyed out and cannot be bought until the first answer after entering the base. The client asks when the player enters a base or opens a dealer or the nav map, every second until the first answer, and then every ten seconds while a dealer or a view of the nav map with coloured zones is open. The server also checks the reputation itself ([Required reputation](security.md#required-reputation)).
- **Ship dealer list.** The original lists only the first three ships of a base's market, in the order of their good ids. Now every ship is listed. The list has four rows; with more ships a scroll bar like the one of the equipment and commodity dealers appears beside it, and the mouse wheel scrolls too.
- **Systems without a nav map.** In the original, the nav map of the four story systems `St02`, `St03`, `St03b` and `St02c` is always empty and shows "Nav Map not available". Now [`nav_map = false`](ini/world-data.md) in the `[System]` of `universe.ini` does this for any system, and the fixed list is gone. The original game data does not have the line, so these four systems show their map until it is added to them.
- **Faction list of the player status.** In the original, `li_p_grp` is listed from the start and every other faction once the player has met it. Nine story factions are never listed and cannot become the affiliation of a player: `fc_ln_grp`, `fc_kn_grp`, `fc_rn_grp`, `fc_n_grp`, `fc_or_grp`, `fc_f_grp`, `fc_q_grp`, `fc_ouk_grp` and `fc_uk_grp`. Now [`visit`](ini/saves-and-initial-world.md#group-repeated-one-per-faction-group) in the `[Group]` of `initialworld.ini` decides for each faction whether it is listed, and the fixed lists are gone. Every faction can become the affiliation of a player. The original game data does not have the line. To get the list of the original, add `visit = 1` to `li_p_grp` and `visit = 128` to the nine story factions.
- **Layout of the player status.** The original shows six factions at a time. Now the list has eight lower and narrower rows, and the info card of a faction is wider, as with the FactionList plugin in the version of Freelancer: Sirius Revival. The plugin and its section in `HudShift.ini` are not needed, and its DLL must not be loaded, because it changes the original program at fixed addresses. The plugin's files `pstat_grandienthate.3db` and `pstat_grandientlove.3db` belong into `DATA\INTERFACE\NEURONET\INVENTORY`. Their bars are a third as high as the original ones, which would cover the lower edge of the names.
- **Territories.** In the original, the names of Liberty, Bretonia, Kusari and Rheinland on the universe map and their places are fixed, and they are always shown. Now they come from [`[Territory]`](ini/world-data.md#26-territory-names-on-the-universe-map-and-arrival-captions) sections in `universe.ini`, in any number, and a name appears only when the player has visited one of its systems. The caption on arrival with the house (`%s System, %s Space.`) was also fixed for the systems of the four houses. Now a section can set the caption of its systems, and all others have `%s System.` After a jump every caption appears after four seconds; in the original, one without a house appeared after two. The original game data does not have these sections, so until they are added the map shows no names and no caption names a house.
- **Player list.** In the original, the chat window in multiplayer lists the system of every player. Now it lists the name of the player's [`[Territory]`](ini/world-data.md#26-territory-names-on-the-universe-map-and-arrival-captions), or the name of the system when it has none, and the server sends only the string ID of that name, not the system. The list also changes when the player enters a base that belongs to another system; in the original it changes only at the next launch. The packet keeps its format. An original client on a decomp server shows `????` for every player, and a decomp client on an original server shows the systems. The original game data does not have these sections, so until they are added the list shows the systems as before.
- **Joining a server from the command line.** As with adoxa's Autoconnect plugin, the switches `-I` and `-L` join a server and load a character without a click, `-A` loads the autosave and `-N` starts a new game ([command line](ini/freelancer-ini.md#command-line-of-freelancerexe)). Unlike with the plugin, the server list stays open when the connection fails, quotation marks allow spaces in the names, and a new game does not depend on the name `Trent`. Only the client needs this version.
- **Ship view in the inventory.** The original contains a view of the player's ship for the inventory but never shows it. Now a button beside the credits or the info card replaces the texts of the list with the ship, in the player's inventory and in the inventory at the equipment and ship dealer, as with the HudInventory plugin. The weapons or external equipment of the chosen page are highlighted, and free hardpoints have a round marker. A click on equipment selects it in the list. On a base, a click on a free hardpoint mounts the selected item there, or chooses the hardpoint for the item to buy. Markers are blue where the item fits, grey where it does not, and yellow for the selection or without an item. A bar shows the health of the hull. Unlike in the plugin, the camera distance follows from the size of the undamaged ship, so there is no `HudInventory.ini`, and the icons of the list stay visible beside the ship.
  - The highlighting of equipment needs the option for ship wireframes. The markers do not.
  - The plugin's files `mountpoint.3db` and `gotoinven.3db` belong into `DATA\INTERFACE\NEURONET\INVENTORY`. The original game does not have them, and the ship view needs them.
  - Do not load `HudInventory.dll` as well. It changes the original program at fixed addresses.
  - Missing ships, equipment or models of equipment and saved items without a hardpoint name no longer crash the ship view.
- **Ship preview of the ship dealer.** The original shows every ship from the same distance, so large ships reach beyond the view. Now the distance depends on the size of the ship, as in the ship view of the inventory, so every ship fits into the view from every side.
- **Ship class names.** In the original, `ship_class` of a `[Ship]` is a number from 0 to 3 that selects one of four fixed names in the ship dealer: Light Fighter, Heavy Fighter, Freighter or Very Heavy Fighter. Now `ship_class_ids` is read instead, the string id of the name, so every ship can have its own class name. Without the line, the ship dealer shows no class. `ship_class` is no longer read. In ship data made for the original, change its values 0 to 3 to `ship_class_ids` 923 to 926.
- **Main menu backgrounds.** In the original, the main menu shows one of the three bases `Intro1_Base` to `Intro3_Base`, picked at random at start-up. Now [`intro.ini`](ini/client-ui-config.md#8-intro-screen-configuration-data-intro) lists the bases in `[IntroBases]`, in any number and with any name, and can ask for a new pick at each visit of the menu, as with the MultiIntro plugin. Without the list, as in the original's `intro.ini`, the menu has a black background.
- **Variants of faction and zone names.** The texts of random missions and bribes ask for a name in a certain variant: `%F0v1` gives "the Liberty Navy" and `%F0v2` "Liberty Navy". The original has these variants in fixed tables of `offerbriberesources.dll`, for 100 factions with an `ids_name` from 196846 and 199 zones with an `ids_name` from 261208. For any other name the text has a gap. Now the variants of names in an added resource DLL (`ids_name` from 458752, the eighth DLL) follow directly behind the name, as with adoxa's Names plugin: variant 1 is `ids_name` + 1. The stock texts use variants 1 to 3 for factions ("the Xenos", "Xeno", "The Xenos") and only variant 1 for zones ("the Badlands"), so a faction needs four ids in a row and a zone two. Unlike with the plugin, a name of the original DLLs outside the tables appears unchanged in every variant. Only the client needs this version.
- **Version line.** The original shows the version at the bottom right of the main menu and of the server list. Now it is in the top right corner of the options menu opened from the main menu and of the server list, in both with the version of the decomp behind the one of the game.

### Weapons, equipment and objects

- **One hardpoint type per item.** In the original, a `[Gun]` lists the hardpoint types it fits in `hp_gun_type` and a `[ShieldGenerator]` in `hp_shield_type`; without the list it fits every weapon or shield hardpoint. Now every equipment class names its one type in `hp_type`, and the two lists are no longer read. The player can mount an item only on a hardpoint of its type, engines and other internal equipment included, and an item without `hp_type` nowhere. The class texts of items and the names, pages and order of the hardpoints in the inventory come from [`hardpoint_types.ini`](ini/world-data.md#13-hardpoint-types-data-hardpoint_types). Dropping a weapon on a hardpoint checks its type too; the original takes any weapon on any weapon hardpoint. In multiplayer the server checks the equipment of players as well ([mounted equipment](security.md#mounted-equipment)). Loadouts are not checked, as in the original. See [equipment archetypes](ini/archetypes-and-equipment.md).
- **Collision group types.** In the original, `type` of a `[CollisionGroup]` is one of 19 fixed names, which give the part its name in the target window and the repair menu, and the computer voice says "engine critical" at every hit on an engine part below 5 %. Now the types come from [`collision_groups.ini`](ini/world-data.md#14-collision-group-types-data-collision_groups), with a name, any number of voice lines for damage and one for the destruction of the part. A damage line plays once when the part falls below its share of the hit points.
- **Destroyed solars on the nav map.** In the original, a solar of the system files that is destroyed in multiplayer stays on the nav map. The decomp's server reports the destroyed solars of a system to every player who enters it ([GA-247](retail_bugs_fixed.md#ga-247)). Now the client also hides their nav map markers, at once when a solar is destroyed in the player's system. The map of a system that the player has not entered since connecting, or a change while the player is elsewhere, is updated at the next entry. adoxa's PersistentDestructibles plugin instead lets the client infer them from missing messages and changes the saved visit flags, which stay unchanged here.
- **Refire delay.** In the original, a refused shot restarts the refire delay too: when the aim point is outside the firing angle, when energy or ammunition is missing, or in cruise, in a trade lane or while cloaked. A slow turret that turns to its target with the fire key held can lose a whole refire delay that way. Now only an actual shot starts the delay, as with Laz's MuzzleCone plugin, so the weapon fires as soon as nothing prevents it. This applies to guns, missile launchers, mine droppers and countermeasure droppers. With no ammunition left and the fire key held, the dry fire sound in the cockpit view still plays only once per refire delay. The client decides this for the player's weapons, the server for NPC weapons.
- **Firing angle per gun.** In the original, `MUZZLE_CONE_ANGLE` in `constants.ini` limits for all guns alike how far the aim point may be off the barrel's direction. A `[Gun]` can now set its own angle in degrees with `muzzle_cone`, as `muzzle_cone_override` does with Laz's MuzzleCone plugin. A small angle keeps slow turrets from firing sideways before they have turned to the target. Unlike with the plugin, `inherit` copies the value. Without the line nothing changes. The client decides this for the player's guns, the server for NPC guns, which normally fire only within 3 degrees anyway.
- **Cruise speed per engine.** In the original, `CRUISING_SPEED` in `constants.ini` is the cruise speed of all ships. An `[Engine]` can now set its own in m/s with `cruise_speed`, as with the MultiCruise plugin. Unlike with the plugin, `inherit` copies the value, and the AI always calculates with the value of the ship in question. Without the line, or with 0, nothing changes. The [speed check](security.md) of the server allows for a higher value. Client and server must run the same version and load the same values.
- **Mines in cruise.** In the original, a ship cannot drop mines in cruise. Now it can, NPC ships included. Client and server must run the same version.
- **Mines and groups.** In the original, a mine spares only the ship that dropped it while `owner_safe_time` runs. Now it spares the ships of the whole player group, as with adoxa's GroupMine plugin: it neither follows them nor detonates near them. With a negative `owner_safe_time` this lasts for the mine's whole life. If someone else sets the mine off, the explosion still damages group members in range. The group is no longer spared once the player who dropped the mine has docked or died. Only the server decides this.
- **Ammo limits.** In the original, `MAX_PLAYER_AMMO` in `constants.ini` limits every type of ammunition alike. A `[Munition]`, `[Mine]` or `[CounterMeasure]` can now set its own limit with `ammo_limit`, as with adoxa's AmmoLimit plugin. The value is a whole number of units. The plugin's `*` and `/` forms, which scale `MAX_PLAYER_AMMO`, are not supported. The limit applies when buying, to ammunition sold together with a weapon, when trading with other players and when collecting loot. Without the line nothing changes. Client and server must run the same version and load the same values.
- **No repair during a death fuse.** While a fuse with `death_fuse = true` or a `[destroy_root]` action burns on an object, nothing repairs it: no zone, projectile or explosion with negative damage, no repair droid and no nanobots, which are not used up. In the original, repair droids and nanobots still work, and a repair above the threshold of the fuse puts it out. Shield batteries still work. Only the server needs this version.
- **Repair weapons and repair zones.** With negative `hull_damage`, munitions and explosions repair the hull, equipment and collision groups they hit, as with adoxa's Healing plugin. In the original, such a hit destroys them. A working shield still takes damage, by the size of `hull_damage`, and nothing is repaired until it is down. A zone with negative `damage` repairs the ships inside it at the rate at which the same positive value damages them, and shows no radiation warning. The original ignores it. Repairs stop at the maximum hit points and do not restore destroyed parts. Armour and difficulty scale them like damage. The equipment dealer shows the hull damage as a negative number and the shield damage as a positive one. Unlike in the plugin, a repair of more than the ship's total hit points at once does not destroy it.
- **Equipment and cargo mass.** In the original, only the `mass` of the hull counts for a ship's flight. Now the `mass` of all equipment that is not destroyed is added, as in adoxa's EquipMass plugin, and on player ships also the `mass` of each unit of cargo. The plugin counts the cargo of NPC ships too, but the autopilot cannot steer fully loaded transports. Heavier ships accelerate and slow down less quickly, also in cruise, and collisions push them less. Top speed and turning do not change. Collision damage uses the new mass too. Equipment without a `mass` line counts as 1. Client and server must run the same version and load the same values.
- **Fixed equipment.** Equipment whose `[Good]` has a `price` of 0 belongs to the ship, as with adoxa's Fixed Mounts plugin. The player cannot unmount, sell or transfer it, and it stays on the old ship when the player buys another one. Its mount button is inactive, and the dealer hides the trade controls while it is selected. Mounting another internal item of the same class, for example a second scanner, leaves the fixed one in place. The original hides equipment with a market price of 0 while the ship is docked; now it is listed. The base information no longer names goods with a `price` of 0 under the commodities the base buys.
- **Dynamic asteroids.** The original ignores `hit_pts` and `mass` of `[DynamicAsteroid]`: every projectile hit destroys the drifting rock, and its mass is always 1. Both values now have an effect, as in adoxa's DynAstEx plugin, but without the plugin's random variance of 10%. A hit takes the munition's `hull_damage` off, and the asteroid explodes at 0. Without `hit_pts` the first hit still destroys it. Collisions with these asteroids still do no damage.
- **Resale value of ships and equipment.** The original dealer pays 80 % of the hull price for the player's old ship and 30 % of the market price for used equipment, both less the damage. Now it pays 50 % for both, and the net worth counts them with the same share. In multiplayer, the client and the server both need this version.
- **Energy damage.** In the original, `energy_damage` of a munition or explosion also drains the power of a target when no shield takes the hit. Now it only adds to the damage of shields. Only the server needs this version.
- **Ship type of players as a target.** In the original, a player's ship always counts as `FIGHTER` and as `FREIGHTER` in [`attack_preference` and `attack_order`](ini/ai-and-encounters.md), whatever its `type` in `shiparch.ini` is. Now its real `type` counts, as for NPC ships. A player's ship of type `MINING` is only matched by `ANYTHING`, because there is no word for this type. Only the server needs this version.

## Components not built

The game works without these parts of the original:

- `DebugLib.dll`, which the original FLServer loads but does not use.
- `luaprofile.dll`, a component for Lua scripts (`"ILua"`) that the original does not load.
- The component of `DACOM.dll` for regular expressions (`"RegExp"`). `zlib-ng2.dll` replaces `zlib.dll`.
- The functions of the list server library `gundll.dll` that the game does not call. The original's programs therefore cannot use the decomp's `gundll.dll`.
- The encoding of packets in single player, where client and server pass them by pointer.

## Numerical differences

Results can differ from the original in the last digits, because the decomp does not keep every intermediate value with the precision of an 80-bit register. No difference in play is known.
