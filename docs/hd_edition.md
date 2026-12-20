# Freelancer: HD Edition compatibility

This page compares the decomp with [Freelancer: HD Edition](https://github.com/FLHDE/freelancer-hd-edition)
for players and modders who use the mod. The decomp's default settings are those of the mod.
The page lists the mod's fixes that the decomp applies, the `decomp_extended.ini` keys for the
mod's options and the parts of the mod that the decomp does not contain.

HD Edition changes the original game through binary patches (`FLDOCS/BinaryEdits.patch`) and
plugins including FLSharp, flplusplus and Jason's Freelancer Patch (`jflp.dll`).

The decomp implements many of these changes directly in C++. The mod's artwork, game data
and DLLs are not part of the decomp. [Plugins built for the original game](dll_inventory.md#plugins-and-mods-built-for-the-original)
are incompatible with the rebuilt binaries.

This comparison uses HD Edition 0.8. See [contributors](../CREDITS.md),
the [settings reference](ini/decomp_extended.md) and the [bug list](retail_bugs_fixed.md)
for individual credits, configuration details and fix IDs.

## Fixes that are always active

The decomp applies these fixes automatically. The source column credits the HD Edition patch or plugin. The IDs refer to the [bug list](retail_bugs_fixed.md).

| Original behaviour | HD Edition source | Fix ID |
|---|---|---|
| Equal spotlight angles can wash out hangars and leave black bands on faces on modern Windows. | [BC46's lighting fix](https://github.com/FLHDE/fl-lighting-bug-fix) | [Spotlight falloff](deviations.md#spotlight-falloff-in-base-interiors) |
| An NPC's dock request repeats the ship's number after the dash, where the other lines name a member number rolled from 1 to 5. | byte patch | GA-070 |
| The main menu entries light up and take clicks in a strip that grows with the screen height. | byte patch | CB-070 |
| The location frame, tab and room buttons of a base's nav bar flicker when the cursor is off, a fade runs or a NeuroNet screen opens. | byte patch | CB-073 |
| The target panel's Request to Trade button flickers when the panel is maximised. | byte patch | CB-074 |
| The server truncates an asteroid field's `empty_cube_frequency` to a whole number, so server and clients disagree on which cubes of the field are empty. | byte patch | GA-074 |
| A player waypoint in another system counts as reached; the nav map's waypoint and route buttons take the player's own marker as the clicked item. | FLSharp | CB-131 |
| The process does not end when a modal loop, such as the disconnect dialog, receives the quit message. | FLSharp | CB-132 |
| The server filter dialog crashes the game when the server list page is gone after the dialog closes. | FLSharp | CB-133 |
| The server filter dialog reuses the previous frame's duration for every frame while open. | FLSharp | CB-134 |
| Opening Load Game crashes the client if a save names a ship missing from the installed game data. | FLSharp | CB-135 |
| After a launch, the ship's auto-level and level camera disagree with the HUD toggles. | FLSharp | CB-136 |
| Position updates leave the throttle value uninitialised, so other players usually see zero throttle. | FLSharp | CB-137 |
| Delays between [position updates](architecture/netcode-ship-updates.md) can grow to several seconds, so other players see the ship drift off course. | FLSharp | CB-202 |
| The server calls into a DLL of `freelancer.ini` that failed to load. | FLSharp | GA-131 |
| Clicking another dealer during a camera transition opens the menu before the camera arrives. | FLSharp | CB-160 |
| The client queues clicks on dealers during room transitions. Processing a queued click can crash the game. | FLSharp | CB-161 |
| Repurchasing the current ship can trigger a false cheat detection if the base sells its equipment only as part of the ship package. | FLSharp | GA-160 |
| The base information lists write the spaces before their first item in the title style. | FLSharp | CB-162 |
| Taking the mouse in a window moves the Windows cursor to the window's centre. | FLSharp | CB-163 |
| The full-screen cursor starts in the top left corner. | FLSharp | CB-164 |
| The information window, mission messages and comm captions cut pilot names at 23 characters. | FLSharp | CB-165 |
| The third-person camera jumps for one frame when the view switches to it. | FLSharp | CB-166 |
| The maneuver panel is drawn with its buttons unset for a few frames after an undock. | FLSharp | CB-167 |
| Inventory and dealer infocards can show the wrong item after the list changes or an item sells out. | FLSharp | CB-168 |
| The sub-target keys act while the panel's sub-target buttons are hidden and write into the contact list. | FLSharp | CB-169 |
| The formation list key switches the panel to the formation list when the player's ship flies in no formation. | FLSharp | CB-170 |
| The Request to Trade button is drawn twice while the target panel moves or scales. | FLSharp | CB-171 |
| The music test sound of the options does not play while background music that has ended is still bound. | FLSharp | CB-172 |
| At exit the process waits for tens of seconds for the list server connection to close. | FLSharp | CB-190 |
| Waypoints are called Unknown Object in the target view and the information window; a player waypoint is numbered by its place in the list. | FLSharp | CB-141 |
| A launcher's one-shot sound is damped by its number of barrels and played off the launcher. | FLSharp | CB-138 |
| The muzzle flash plays at the first barrel only. | FLSharp | CB-142 |
| The lights of a trade lane ring do not come back after the lane is disrupted. | FLSharp | CB-140 |
| A solar that a mission creates shows no infocard in the information window. | FLSharp | CB-143 |
| A ship of no faction shows an empty faction in the information window. | FLSharp | CB-139 |
| A shield generator's card gives its full capacity, including the part below its offline threshold. | FLSharp | CB-173 |
| The third-person camera follows the ship faster at a higher frame rate. | FLSharp | CB-174 |
| The player's ship lights fail to illuminate nearby objects. | FLSharp | CB-175 |

## Settings keys

The defaults of the decomp's `decomp_extended.ini` are the values of HD Edition's express installation. [Defaults that differ from HD Edition](#defaults-that-differ-from-hd-edition) lists the exceptions. [Deviations](deviations.md#defaults-that-differ-from-the-original) gives the value of the original for each key.

### From the byte patches

| Key | Default | Function |
|---|---|---|
| `[Graphics] low_detail_texture_size` | 8192 | Largest texture size, in pixels, while the high detail textures option is off. |
| `[Graphics] gamma_min` | 0.75 | Display gamma at the lowest setting of the gamma slider. |
| `[Graphics] texture_mip_filter` | linear | Filter between mipmap levels. |
| `[Graphics] frame_cap_sleep` | false | true makes the frame-rate cap sleep 1 ms between its checks of the time. |
| `[Cinematics] escape_skips_all` | true | Escape skips every letterboxed sequence, also those the story marks unskippable. |
| `[Chat] input_max_chars` | 127 | Maximum characters per chat message. |
| `[Chat] history_lines` | 127 | Lines of the chat history window. |
| `[Dealer] rank_requirement` | true | Goods above the player's rank cannot be bought; false allows them (the installer's option to remove level requirements). |
| `[Interface] smooth_text_blink` | true | Highlighted texts pulse smoothly. |
| `[NavMap] group_position_poll_interval` | 1 s | How often the nav map asks for the group members' positions. |
| `[Sound] sound_elements_min`, `sound_elements_max` | 32, 120 | Range of the total sound elements slider. |
| `[Sound] interface_volume_follows_sfx`, `ambience_volume_follows_music` | true, true | The effects and music sliders also set the interface and ambience volumes; false corresponds to the installer's advanced audio options. |
| `[Sound] mute_when_inactive` | true | Sound and music fall silent while the window is inactive. |
| `[Display] draw_when_inactive` | false | true makes a game in a window keep drawing while the window is inactive, and single player keep simulating (the installer's option to keep running in the background). |
| `[ContactList] range_far_limit` | 999,999 m | Range from which the contact list shows Far. |
| `[ContactList] rebuild_interval` | 1.5 s | Time between rebuilds of the contact list. |
| `[StatusPanel] refresh_interval` | 0.1 s | Time between refreshes of the weapon list. |
| `[Gauges] speed_text_max`, `cruise_speed_text_cap` | 99,999 m/s | Highest speeds the speed read-out shows. |
| `[TargetPanel] name_typewriter` | false | true makes the target panel type the target's name out. |
| `[Countermeasure] fire_with_weapons` | false | true makes the fire weapons command also drop countermeasures. |
| `[MainMenu] show_online_notice` | false | true shows the online-play notice before multiplayer. |
| `[Startup] play_movies` | false | true plays the intro movies before the main menu. |
| `[Damage] explosion_hull_falloff` | false | true makes explosion damage to the hull fall off with distance; false gives large ships and bases the full damage. Read by the server. |
| `[Saves] encrypt_saves` | false | true writes character files encrypted. Read by the server. |

### From `jflp.dll`

| Key | Default | Function |
|---|---|---|
| `[Interface] sector_letter_first` | true | Sector names put the letter first (Sector C4). |
| `[Controls] roll_in_mouse_flight` | true | The roll keys work in mouse flight. |
| `[Controls] diagonal_strafe` | true | Two strafe keys held together strafe diagonally. |
| `[Inventory] extra_equipment_stats` | true | Infocards list the values of power plants, engines, scanners, tractor beams and armour. |

### From flplusplus

The original game can report a missing MP3 codec when it cannot find the Fraunhofer driver by name, even if another decoder works. [flplusplus suppresses the warning on Wine](https://github.com/FLHDE/flplusplus/blob/master/flplusplus/src/codec.cpp). The decomp selects the Fraunhofer driver by either of its two names, lets ACM select a decoder when neither is installed, and reports the affected file if loading fails ([deviation entry](deviations.md#soundmanager--soundstreamer-fraunhofer-acm-decode-only-sound-acm-decode-only)).

The [flplusplus plugin](https://github.com/FLHDE/flplusplus) uses one multiplier for three distances. The decomp
provides separate controls for model detail, the default system draw range (originally 20 km)
and the object search radius (originally 10 km). With HD Edition's multiplier of 15, flplusplus
sets the search radius to 150 km and the draw range to its upper limit of 40 km.

| Key | Default | Function |
|---|---|---|
| `[Graphics] lod_range_scale` | 15 | Factor on the level-of-detail distances of ships, solars and equipment. |
| `[Space] default_draw_range` | 40,000 m | Draw range of a system without `space_farclip`. |
| `[Space] object_query_range` | 150,000 m | Radius within which small solars are collected for drawing. |
| `[Effects] distance_scale` | 15 | Factor on the distances from which effects are drawn. |
| `[Graphics] character_detail_scale` | 15 | Factor on the detail distances of characters in bases and cutscenes. |
| `[Asteroids] distance_scale` | 1 | Factor on the fill distance of asteroid fields. |
| `[Graphics] max_fps` | 200 | Frame-rate limit. |
| `[Graphics] vsync` | true | Frames are shown on the monitor's vertical blank; false shows each frame at once. |
| `[Docking] max_request_distance` | 0 | A dock request is accepted from any distance. A distance sets the limit; the original's is 10,000 m. |
| `[Lighting] object_light_count` | 10 | Lights per object. The graphics device lowers it to the number of lights it can have active at once, 8 on most devices ([light limit](deviations.md#per-object-light-limit)). |
| `[Paths] user_folder`, `documents_folder`, `folders_beside_game` | Freelancer, My Games, false | Folders of saves and settings; folders beside the game. |
| `[Paths] screenshot_folder`, `screenshot_root` | FreelancerShots, auto | Subfolder for screenshots and where it is created. With `folders_beside_game = false`, auto is the user's Pictures folder. |
| `[Screenshots] format`, `name_with_place` | png, false | File format of screenshots; ship, base and system in the file name. |
| `[Saves] reuse_restart_file` | false | true makes single player load the existing `Restart.fl`; false writes it anew at every login. Read by the server. |
| `[Log] spew_to_console` | false | The log also goes to a console window. |
| `[Log] warn_missing_start_location` | false | Report when the local server leaves the choice of start room to the base. |
| `[Log] spew_timestamps` | true | Prefix each client log message with the local date and time. |
| `[FLServer] log_timestamps` | true | Prefix each line of FLServer's console and log file with the local date and time. |
| `[ShipPreview] zoom_speed`, `zoom_inverse`, `zoom_min_distance`, `zoom_max_distance` | 3, false, 0, 100 | The mouse wheel zooms the ship previews. |
| `[Mouse] touchpad_scrolling` | false | Touchpad scrolling acts as the mouse wheel. |
| `[Mouse] confine_cursor` | false | Keep the cursor inside a framed or borderless window even outside mouse flight. |
| `[ServerList] direct_servers` | 127.0.0.1:2302 | Servers that the server list asks directly. |

![Planet Manhattan and Newark Station seen from 13 km, and below two framed places magnified: on the right, with HD Edition's values, ships, trade lane rings and docking rings appear there](media/hd_edition/distance_keys_pair.png)

Both views show Planet Manhattan and Newark Station from 13 km. The left uses Freelancer 1.1
distances. The right uses the defaults for `lod_range_scale`, `default_draw_range`,
`object_query_range` and `[Effects] distance_scale`. The enlarged areas show ships and rings
outside the original 10 km search radius.

### From FLSharp

| Key | Default | Function |
|---|---|---|
| `[Dealer] show_reputation_requirement` | true | Dealers show the reputation required to buy an unavailable item. |
| `[Group] formation_with_hostile_members` | true | The player can join the formation of a group member who is hostile to him. |
| `[Mouse] hide_cursor_outside_window` | true | In a window the game's cursor is hidden outside it, which stops the cursor flickering at the edge. |
| `[Fixes] ammo_per_barrel` | true | Each projectile of a multi-barrel launcher costs one round (GA-132). Read by the server. |

### From the other plugins

| Key | Default | Function | Plugin |
|---|---|---|---|
| `[Comm] player_faction`, `player_formation`, `player_number`, `player_second_number` | player, 1, 1, 1 | The call sign NPCs give the player (Freelancer Alpha 1-1). Read by the server. | Call Sign |
| `[StatusPanel] show_refire_delay` | true | The weapon list shows the seconds until a slow weapon can fire again. | DelayDisplay |
| `[TurretView] wheel_zoom`, `wheel_zoom_inverse`, `wheel_zoom_max_distance` | true, true, 1000 | The mouse wheel moves the turret view's camera. | Turret Zoom |
| `[MainMenu] new_intro_each_visit` | true | A new pick of the intro scene on each visit of the main menu. | MultiIntro |
| `[ArrivalText] show_zone_names`, `zone_names_caps` | true, true | Captions when the ship enters or leaves a named zone. | Zone |
| `[Controls] radio_key_hails` | true | The RADIO key hails the target. | Hail |
| `[TargetPanel] switch_to_target_toggles_top_down` | true | The switch-to-target key flips the target view to the top-down view and back. | Dynamic Target Screen |
| `[Chat] input_history_keys` | true | Ctrl+Up and Ctrl+Down step through the lines sent in the chat input. | Console |
| `[Visibility] npc_view_distance` | 6,500 m | Distance within which a multiplayer client sees NPC ships, solars and loot; the original's is 2,500 m. Read by the server. | FLHook crash_catcher |
| `[NpcLife] persist_distance_mp` | 6,500 m | In multiplayer, NPC ships within this distance of a player do not expire; the original's is 2,500 m. Read by the server. | FLHook crash_catcher |

The crash_catcher plugin has a third value, `npcSpawnDistance` (6,500 m). It overwrites the number 3,750 in a start-up routine of `content.dll` that has already run when the plugin loads, so it changes nothing on a running server, and the decomp changes no default for it. The number is the decomp's `[SpacePop] density_radius_sp`.

### Defaults that differ from HD Edition

| Key | Decomp default | HD Edition | Reason |
|---|---|---|---|
| `[Physics] slow_motion_extra_damping` | true | false | true gives slowly moving objects extra damping, so they come to rest; false lets planets keep turning. Client and server must have the same value, and an original client or server has the damping. The default keeps the decomp [compatible with both](deviations.md#defaults-that-differ-from-the-original). |
| `[MainMenu] intro_bases` | 3 | 4 | The stock data defines three intro bases. Set 4 with data that defines four, as HD Edition's does. |
| `[Reputation] story_factions` | the story factions of the stock game | the list of the mod's `storyfactions.ini` | The list belongs to the installed data. Read by client and server. |
| `[Graphics] multisample_count`, `texture_mag_filter`, `texture_min_filter`, `max_anisotropy` | 4, anisotropic, anisotropic, 16 | chosen by the installer for the graphics wrapper | The decomp sets them on its own Direct3D 9 device. |
| `[Display] mode` | borderless | full screen on Windows, borderless on Wine | [Display modes](deviations.md#display-modes-and-gamma-correction). |
| `[Hud] hide_key` | 0 (none) | the key of the HUDless plugin | The decomp assigns no key. While the HUD is hidden, the comm window and the chat window are not drawn, as in the mod. The mod discards chat that arrives meanwhile; the decomp keeps it in the chat history. |

In multiplayer, the draw distances, mouse-flight roll, diagonal strafing and turret zoom
can give players an advantage over players of the original game. Check the server rules.
Server settings apply on the host, including the local server in single player.

## Features without a key

These [built-in changes](deviations.md#built-in-client-and-server-changes) need no
`decomp_extended.ini` setting. Custom fonts and territory captions depend on the installed game data.

- **HD Edition byte patches.** The game skips the CPU speed test on first launch,
  has no 20 or 30 fps cap in bases and cutscenes, and keeps planets and suns at
  their finest tessellation. Load and save buttons take clicks over their full width (half-width
  0.13). The player information page shows worth in multiplayer. The contact list's Ships filter
  lists other players, and the target panel's sub-target buttons show for every ship with
  sub-targets.
- **Group-member and trade-request display** (FLSharp): hostile members of the player's group are
  shown and treated as neutral, the information window gives `GROUP MEMBER` as a group member's
  attitude, and the targeting cursor over another player takes the contact list's pink (group) and
  purple (trade request) colours.
- **Mouse-wheel list scrolling** (Wheel Scroll plugin): the mouse wheel scrolls the list, info
  card or chat history under the cursor.
- **Alt+Enter** (`jflp.dll`) switches between a framed window and the display mode the game
  started in, the borderless window or full screen.
- **Servers of another version** (`jflp.dll`): in the server list they can be selected and show
  their details; Connect stays unavailable for them.
- **Level of detail in widescreen** (`jflp.dll`): on a screen wider than 4:3, objects change
  their level of detail at the distances they have on 4:3.
- **Copy and paste** (FLSharp): Ctrl+C and Ctrl+V in every input box.
  Pasted text passes the box's own filters and length limit; nothing is copied from a password
  box.
- **Word editing** (Console plugin): Ctrl+Left and Ctrl+Right move by a word, Ctrl+Backspace
  and Ctrl+Delete delete a word, in every input box.
- **Cyrillic typing** (cyrillic_chat): with a keyboard layout of code page 1251, typed characters
  are Cyrillic, including the rouble sign (₽) and the hryvnia sign (₴); other layouts are
  unchanged. The stock fonts were not checked for the two signs.
- **Saves folder in the log** (flplusplus): the client and FLServer log the folder of saves and
  accounts once at start.
- **Start without DirectPlay** (0.8): the game starts when the DirectPlay client cannot be
  created ([crash list](crash_offsets.md#dalibdll)). Multiplayer connections then fail.
- **Test sounds** (FLSharp): the interface and ambience volume sliders that a
  mod's options data adds play and stop their test sounds as the other volume sliders do.
- **Custom fonts** (flplusplus): the font files named in the `[FontFiles]` section of the
  data's `fonts.ini` are loaded for the game alone, so a mod's fonts need no installation.
- **Territory captions** (Territory): a data folder with `universe\territory.ini` gets the system
  arrival captions that file defines, with the house's name for the systems of a house.
- **Saves folder message** (flplusplus): when the single player login fails because the folder of
  the saved games cannot be set up, a message names that folder.
- **Large address aware** (byte patch): `freelancer.exe` can use up to 4 GB of memory on a 64-bit
  Windows. **DPI-aware** (byte patch): both programs are drawn at the display's real
  resolution on a scaled desktop. Both are described in [deviations.md](deviations.md#windows-compatibility).

## Differences in display settings

| HD Edition feature | In the decomp |
|---|---|
| Widescreen of `jflp.dll` and the HUD positions of HUD Shift | [Hor+ cameras](deviations.md#widescreen-resolutions-and-hor-cameras-widescreen) show more at the sides. The interface stays centred at 4:3 with corner windows at the screen edges. |
| A resolution list of up to 127 modes (FLSharp) | Options lists up to 32 modes in total. It lists resolutions matching the desktop aspect ratio first, followed by supported 4:3 modes and the current resolution if needed. |

## Features outside the decomp

| Part of HD Edition | Reason |
|---|---|
| Art: textures, models, effects, interface art, icons, music | The decomp contains no art of the mod. |
| The mod's data fixes (Jason's Freelancer Patch 1.25, the unofficial 1.4 patch, SDK/QuickFix, the mod's own) | The decomp contains code only and no game data. |
| Advanced Widescreen HUD | A new HUD layout with its own art, in closed DLLs. |
| Console plugin (single player commands) | A cheat tool; the decomp's developer switches are in `[Developer]`. Its word editing is implemented (see above). |
| FLHook and its server plugins | A server framework built for the original program files; it does not load into the decomp's server. |
| MP Rep | It changes multiplayer progression for every player of a server. |
| [flplusplus THN player](https://github.com/FLHDE/flplusplus/blob/master/flplusplus/src/thnplayer.cpp) | Optional developer tool for previewing standalone scenes. The decomp omits this mode. |
| FLSharp correction for button text as multiplayer menus slide out | The text controls cannot discard a previously drawn label during the animation. |
| FLSharp weapon animation correction | The model type that the engine uses for the animation target is not identified. |
| Numeric Damage | Its source is not available; where and in which form it shows hull and shield values is not documented. |
| Ranks | Its source is not available; the meaning of the fields of its `ranks.ini` is not documented. |
| EULA dialog skipped | The decomp shows the EULA dialog of the original. |
| Graphics API wrappers and ReShade | Separate programs outside the game's code. |
