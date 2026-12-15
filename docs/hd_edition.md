# Features of Freelancer: HD Edition in the decomp

[Freelancer: HD Edition](https://github.com/FLHDE/freelancer-hd-edition) changes the original
game through binary patches (`FLDOCS/BinaryEdits.patch`) and plugins including FLSharp,
flplusplus and Jason's Freelancer Patch (`jflp.dll`).

The decomp implements many of these changes directly in C++. The mod's artwork, game data
and DLLs remain separate. [Plugins built for the original game](dll_inventory.md#plugins-and-mods-built-for-the-original)
are incompatible with the rebuilt binaries.

This comparison uses HD Edition as of 29 November 2026. See [contributors](../CREDITS.md),
the [settings reference](ini/decomp_extended.md) and the [bug list](retail_bugs_fixed.md)
for individual credits, configuration details and fix IDs.

## Fixes that are always on

| Defect of the original | From | Entry |
|---|---|---|
| Equal spotlight angles can wash out hangars and leave black bands on faces on modern Windows. | [BC46's lighting fix](https://github.com/FLHDE/fl-lighting-bug-fix) | [Spotlight falloff](deviations.md#spotlight-falloff-in-base-interiors) |
| An NPC's dock request repeats the ship's number after the dash, where the other lines name a member number rolled from 1 to 5. | byte patch | GA-070 |
| The main menu entries light up and take clicks in a strip that grows with the screen height. | byte patch | CB-070 |
| The location frame, tab and room buttons of a base's nav bar flicker when the cursor is off, a fade runs or a NeuroNet screen opens. | byte patch | CB-073 |
| The target panel's Request to Trade button flickers when the panel is maximised. | byte patch | CB-074 |
| The server truncates an asteroid field's `empty_cube_frequency` to a whole number, so server and clients disagree on which cubes of the field are empty. | byte patch | GA-074 |
| A player waypoint in another system counts as reached; the nav map's waypoint and route buttons take the player's own marker as the clicked item. | FLSharp `waypoint_fixes` | CB-131 |
| The process does not end when a modal loop, such as the disconnect dialog, receives the quit message. | FLSharp `quit_message_fix` | CB-132 |
| The server filter dialog crashes the game when the server list page is gone after the dialog closes. | FLSharp `server_filter_crash_fix` | CB-133 |
| The server filter dialog reuses the previous frame's duration for every frame while open. | FLSharp `server_filter_speed_fix` | CB-134 |
| The load menu crashes if a save refers to a ship missing from the installed game data. | FLSharp `save_crash_fix` | CB-135 |
| After a launch, the ship's auto-level and level camera disagree with the HUD toggles. | FLSharp `flight_controls_fix` | CB-136 |
| The client's position update carries no throttle value; the decomp sends the ship's throttle, 0 under engine kill. | FLSharp `better_updates` (engine state) | CB-137 |
| The client sends a position update only when its prediction is off, with a backoff that lets many seconds pass; the copies of the ship on the server and on other clients get out of step. The decomp paces the updates: at least every 2 s, on engine kill and turns, at most every 40 ms (750 ms in a trade lane). | FLSharp `better_updates` (update pacing) | CB-202 |
| The server calls into a DLL of `freelancer.ini` that failed to load. | FLSharp `freelancer_dll_crash_fix` | GA-131 |
| Clicking another dealer during a camera transition opens the menu before the camera arrives. | FLSharp `dealer_menu_open_fix` | CB-160 |
| The client queues clicks on dealers during room transitions. Processing a queued click can crash the game. | FLSharp `dealer_crash_fix` | CB-161 |
| Repurchasing the current ship can trigger a false cheat detection if the base sells its equipment only as part of the ship package. | FLSharp `ship_buy_kick_fix` | GA-160 |
| The base information lists write the spaces before their first item in the title style. | FLSharp `base_info_spacing_fix` | CB-162 |
| Taking the mouse in a window moves the Windows cursor to the window's centre. | FLSharp `mouse_warp_fix` | CB-163 |
| The full-screen cursor starts in the top left corner. | FLSharp `mouse_pos_fix` | CB-164 |
| The information window, mission messages and comm captions cut pilot names at 23 characters. | FLSharp `pilot_names_fix` | CB-165 |
| The third-person camera jumps for one frame when the view switches to it. | FLSharp `camera_switch_fix` | CB-166 |
| The maneuver panel is drawn with its buttons unset for a few frames after an undock. | FLSharp `maneuver_frame_fix` | CB-167 |
| Inventory and dealer infocards can show the wrong item after the list changes or an item sells out. | FLSharp `equip_stat_flicker_fix` | CB-168 |
| The sub-target keys act while the panel's sub-target buttons are hidden and write into the contact list. | FLSharp `sub_target_fix` | CB-169 |
| The formation list key switches the panel to the formation list when the player's ship flies in no formation. | FLSharp `formation_list_fix` | CB-170 |
| The Request to Trade button is drawn twice while the target panel moves or scales. | FLSharp `target_trade_blink_fix` | CB-171 |
| The music test sound of the options does not play while background music that has ended is still bound. | FLSharp | CB-172 |
| At exit the process waits for tens of seconds for the list server connection to close. | FLSharp `post_game_deadlock_fix` | CB-190 |
| Waypoints are called Unknown Object in the target view and the information window; a player waypoint is numbered by its place in the list. | FLSharp `waypoint_name_fixes` | CB-141 |
| A launcher's one-shot sound is damped by its number of barrels and played off the launcher. | FLSharp `projectiles_sound_fix` | CB-138 |
| The muzzle flash plays at the first barrel only. | FLSharp `flash_particle_fix` | CB-142 |
| The lights of a trade lane ring do not come back after the lane is disrupted. | FLSharp `trade_lane_lights_fix` | CB-140 |
| A solar that a mission creates shows no infocard in the information window. | FLSharp `dynamic_solar_infocards` | CB-143 |
| A ship of no faction shows an empty faction in the information window. | FLSharp `blank_faction_fix` | CB-139 |
| A shield generator's card gives its full capacity, including the part below its offline threshold. | FLSharp `shield_capacity_fix` | CB-173 |
| The third-person camera follows the ship faster at a higher frame rate. | FLSharp `camera_motion_fix` | CB-174 |
| The player's ship lights fail to illuminate nearby objects. | FLSharp `player_lights_fix` | CB-175 |

## Fixes with a key in `[Fixes]`

One FLSharp fix changes gameplay balance, so it keeps an opt-in key in the `[Fixes]` section
([reference](ini/decomp_extended.md#fixes)); false gives the original's behaviour.

| Key | Default | Defect of the original | FLSharp switch | Entry |
|---|---|---|---|---|
| `ammo_per_barrel` | false | The server takes one round per shot, however many projectiles a multi-barrel launcher fires. Read by the server. | `projectiles_server_fix` | GA-132 |

## Settings keys

**Default** gives the value in `decomp_extended.ini`. **HD Edition** gives the equivalent
patch or plugin setting. An installer option depends on the choices made during installation.
A dash means there is no corresponding setting.

### From the byte patches

| Key | Default | Function | HD Edition |
|---|---|---|---|
| `[Physics] slow_motion_extra_damping` | true | Slowly moving objects get extra damping and come to rest; false lets planets keep turning. Client and server must have the same value. | false |
| `[Graphics] low_detail_texture_size` | 128 | Largest texture size, in pixels, while the high detail textures option is off. | 8192 |
| `[Graphics] gamma_min` | 1 | Display gamma at the lowest setting of the gamma slider. | 0.75 |
| `[Graphics] texture_mip_filter` | linear | Filter between mipmap levels. | linear |
| `[Graphics] multisample_count` | 4 | Anti-aliasing samples per pixel. | installer option |
| `[Graphics] texture_mag_filter`, `texture_min_filter`, `max_anisotropy` | anisotropic, anisotropic, 16 | Texture filters. | installer option |
| `[Graphics] frame_cap_sleep` | true | The frame-rate cap sleeps 1 ms between its checks of the time. | false |
| `[Cinematics] escape_skips_all` | true | Escape skips every letterboxed sequence, also those the story marks unskippable. | installer option |
| `[Chat] input_max_chars` | 127 | Maximum characters per chat message. | 127 |
| `[Chat] history_lines` | 127 | Lines of the chat history window. | 127 |
| `[Dealer] rank_requirement` | true | Goods above the player's rank cannot be bought; false allows them. | installer option (false) |
| `[Interface] smooth_text_blink` | true | Highlighted texts pulse smoothly. | true |
| `[NavMap] group_position_poll_interval` | 1 s | How often the nav map asks for the group members' positions. | 1 |
| `[Sound] sound_elements_min`, `sound_elements_max` | 8, 120 | Range of the total sound elements slider. | 32, 120 |
| `[Sound] interface_volume_follows_sfx`, `ambience_volume_follows_music` | true, true | The effects and music sliders also set the interface and ambience volumes. | installer option (false) |
| `[Sound] mute_when_inactive` | true | Sound and music fall silent while the window is inactive. | installer option (false) |
| `[Display] draw_when_inactive` | false | A game in a window keeps running while the window is inactive. | installer option (true) |
| `[ContactList] range_far_limit` | 999999 m | Range from which the contact list shows Far. | 999999 |
| `[ContactList] rebuild_interval` | 1.5 s | Time between rebuilds of the contact list. | 1.5 |
| `[StatusPanel] refresh_interval` | 0.1 s | Time between refreshes of the weapon list. | 0.1 |
| `[Gauges] speed_text_max`, `cruise_speed_text_cap` | 99999 m/s | Highest speeds the speed read-out shows. | 99999 |
| `[TargetPanel] name_typewriter` | false | The target panel types the target's name out. | false |
| `[Countermeasure] fire_with_weapons` | true | The fire weapons command also drops countermeasures. | false |
| `[MainMenu] show_online_notice` | false | The online-play notice shows before multiplayer. | false |
| `[Damage] explosion_hull_falloff` | true | Explosion damage to the hull falls off with distance; false gives large ships and bases the full damage. Read by the server. | false |
| `[Saves] encrypt_saves` | true | Character files are written encrypted. Read by the server. | false |
| `[Docking] max_request_distance` | 10000 m | Distance beyond which a dock request fails. | no limit |

The mod's borderless window is the decomp's default display mode, `[Display] mode = borderless`
([deviations.md](deviations.md), "Client: the game starts in a borderless window that covers the
monitor").

### From `jflp.dll`

| Key | Default | Function | HD Edition |
|---|---|---|---|
| `[Interface] sector_letter_first` | false | Sector names put the letter first (Sector C4). | true |
| `[Controls] roll_in_mouse_flight` | false | The roll keys work in mouse flight. | true |
| `[Controls] diagonal_strafe` | false | Two strafe keys held together strafe diagonally. | true |
| `[Inventory] extra_equipment_stats` | false | Info cards list the values of power plants, engines, scanners, tractor beams and armour. | true |

### From flplusplus

The original game can report a missing MP3 codec when it cannot find the Fraunhofer driver by name, even if another decoder works. [flplusplus suppresses the warning on Wine](https://github.com/FLHDE/flplusplus/blob/master/flplusplus/src/codec.cpp). The decomp lets ACM select a decoder on all systems and reports the affected file if loading fails.

The [flplusplus plugin](https://github.com/FLHDE/flplusplus) applies one `lod_scale` multiplier to three distances. The decomp
provides separate controls for model detail, the default system draw range (originally 20 km)
and the object search radius (originally 10 km). HD Edition uses a multiplier of 15, which
gives 300 km and 150 km respectively. Its `pbubble_scale` corresponds to `[Effects] distance_scale`.

| Key | Default | Function | HD Edition |
|---|---|---|---|
| `[Graphics] lod_range_scale` | 3 | Factor on the level-of-detail distances of ships, solars and equipment. | 15 |
| `[Space] default_draw_range` | 60000 m | Draw range of a system without `space_farclip`. | 300000 |
| `[Space] object_query_range` | 30000 m | Radius within which objects are collected for drawing. | 150000 |
| `[Effects] distance_scale` | 3 | Factor on the distances from which effects are drawn. | 15 |
| `[Graphics] character_detail_scale` | 15 | Factor on the detail distances of characters in bases and cutscenes. | 15 |
| `[Asteroids] distance_scale` | 3 | Factor on the fill distance of asteroid fields. | 1 |
| `[Graphics] max_fps` | 200 | Frame-rate limit. | 200 |
| `[Paths] user_folder`, `documents_folder`, `folders_beside_game` | Freelancer, My Games, false | Folders of saves and settings; folders beside the game. | Freelancer, -, false |
| `[Paths] screenshot_folder` | FreelancerShots | Subfolder for screenshots. | FreelancerShots |
| `[Paths] screenshot_root` | auto | Follow `folders_beside_game` or choose `pictures` or `game` independently of save files. | Pictures |
| `[Screenshots] format`, `name_with_place` | png, false | File format of screenshots; ship, base and system in the file name. | png, - |
| `[Saves] reuse_restart_file` | true | Single player loads the existing `Restart.fl`; false writes it anew at every login. Read by the server. | false |
| `[Log] spew_to_console` | false | The log also goes to a console window. | false |
| `[Log] warn_missing_start_location` | false | Report when the local server leaves the choice of start room to the base. | false |
| `[Log] spew_timestamps` | false | Prefix each client log message with local date and time to the millisecond. | second precision |
| `[ShipPreview] zoom_speed`, `zoom_inverse`, `zoom_min_distance`, `zoom_max_distance` | 3, false, 0, 100 | The mouse wheel zooms the ship previews. | 3, false, 0, 100 |
| `[Mouse] touchpad_scrolling` | false | Touchpad scrolling acts as the mouse wheel. | false |
| `[Mouse] confine_cursor` | false | The cursor stops at the edge of a framed window. | false |
| `[ServerList] direct_servers` | empty | Servers that the server list asks directly. | 127.0.0.1:2302 |

### From FLSharp

| Key | Default | Function | HD Edition |
|---|---|---|---|
| `[Dealer] show_reputation_requirement` | false | Dealers show the reputation required to buy an unavailable item. | installer option (true) |
| `[Group] formation_with_hostile_members` | false | The player can join the formation of a group member who is hostile to him. | true |
| `[Mouse] hide_cursor_outside_window` | false | In a window the game's cursor is hidden outside it, which stops the cursor flickering at the edge. | true |
| `[Lighting] object_light_count` | 8 | Maximum simultaneous lights per object. The decomp supports up to 8. | 10 |

### From the other plugins

| Key | Default | Function | Plugin | HD Edition |
|---|---|---|---|---|
| `[Comm] player_faction`, `player_formation`, `player_number`, `player_second_number` | empty, 1, -1, 1 | The call sign NPCs give the player. Read by the server. | Call Sign | player, 1, 1, 1 |
| `[StatusPanel] show_refire_delay` | false | The weapon list shows the seconds until a slow weapon can fire again. | DelayDisplay | true |
| `[TurretView] wheel_zoom`, `wheel_zoom_inverse`, `wheel_zoom_max_distance` | false, false, 200000 | The mouse wheel moves the turret view's camera. | Turret Zoom | true, true, 1000 |
| `[MainMenu] intro_bases`, `new_intro_each_visit` | 3, false | Number of intro scenes the main menu picks from; a new pick on each visit. | MultiIntro | 4, true |
| `[ArrivalText] show_zone_names`, `zone_names_caps` | false, false | Captions when the ship enters or leaves a named zone. | Zone | true, true |
| `[Hud] hide_key` | 0 (none) | A key that hides the HUD, then the cursor, then shows both. | HUDless | - |
| `[Controls] radio_key_hails` | true | The RADIO key hails the target. | Hail | true |
| `[TargetPanel] switch_to_target_toggles_top_down` | false | The switch-to-target key flips the target view to the top-down view and back. | Dynamic Target Screen | true |
| `[Reputation] story_factions` | the story factions of the stock game | Factions the reputation screen does not list. Read by client and server. | Story Factions | the list of the mod's `storyfactions.ini` |
| `[Chat] input_history_keys` | true | Ctrl+Up and Ctrl+Down step through the lines sent in the chat input. | Console | - |

Set `intro_bases = 4` only if the installed data defines four intro bases, as HD Edition does.

## Features without a key

These features are always on without a setting (see [deviations.md](deviations.md#always-on-modern-improvements)),
or change nothing until they are used or until the data contains the file they read.

- **Always-on byte-patch improvements** (byte patches): the first-start CPU speed test is skipped,
  bases and cutscenes are not capped at 20 or 30 frames per second, planets and suns always keep
  their finest tessellation, load and save buttons take clicks over their full width (half-width
  0.13), the player information page shows worth in multiplayer, the contact list's Ships filter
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
- **Copy and paste** (FLSharp `copy_paste_feature`): Ctrl+C and Ctrl+V in every input box.
  Pasted text passes the box's own filters and length limit; nothing is copied from a password
  box.
- **Word editing** (Console plugin): Ctrl+Left and Ctrl+Right move by a word, Ctrl+Backspace
  and Ctrl+Delete delete a word, in every input box.
- **Cyrillic typing** (cyrillic_chat): with a keyboard layout of code page 1251, typed characters
  are Cyrillic; other layouts are unchanged.
- **Test sounds** (FLSharp `more_test_sounds`): the interface and ambience volume sliders that a
  mod's options data adds play and stop their test sounds as the other volume sliders do.
- **Custom fonts** (flplusplus): the font files named in the `[FontFiles]` section of the
  data's `fonts.ini` are loaded for the game alone, so a mod's fonts need no installation.
- **Territory captions** (Territory): a data folder with `universe\territory.ini` gets the system
  arrival captions that file defines, with the house's name for the systems of a house.
- **Saves folder message** (flplusplus): when the single player login fails because the folder of
  the saved games cannot be set up, a message names that folder.
- **Large address aware** (byte patch): `freelancer.exe` can use up to 4 GB of memory on a 64-bit
  Windows. **DPI-aware** (byte patch): both programs are drawn at the display's real
  resolution on a scaled desktop. Both are described in [deviations.md](deviations.md#needed-on-current-windows).

## Features the decomp has in its own form

| HD Edition feature | In the decomp |
|---|---|
| Widescreen of `jflp.dll` and the HUD positions of HUD Shift | The decomp's own widescreen: Hor+ cameras, the interface in 4:3 in the centre and the corner windows moved to the screen edges ([deviations.md](deviations.md), "Client: widescreen resolutions, Hor+ cameras"). |
| A resolution list of up to 127 modes (FLSharp `better_resolutions`) | The options list the desktop's resolutions of its aspect ratio, up to 32, followed by the 4:3 resolutions of the original. |
| Up to 10 lights on an object (FLSharp `increased_light_limit`) | `[Lighting] object_light_count`, up to 8, the limit of Direct3D 9's fixed-function lights ([deviations.md](deviations.md), "Client: an object is lit by up to 8 lights"). |
| Intro movies skipped (installer option) | `[Startup] play_movies`, false by default. |

## Not taken

| Part of HD Edition | Reason |
|---|---|
| Art: textures, models, effects, interface art, icons, music | The decomp contains no art of the mod. |
| The mod's data fixes (Jason's Freelancer Patch 1.25, the unofficial 1.4 patch, SDK/QuickFix, the mod's own) | The decomp contains code only and no game data. |
| Advanced Widescreen HUD | A new HUD layout with its own art, in closed DLLs. |
| Console plugin (single player commands) | A cheat tool; the decomp's developer switches are in `[Developer]`. Its word editing is taken (above). |
| FLHook and its server plugins | A server framework built for the original program files; it does not load into the decomp's server. |
| MP Rep | It changes multiplayer progression for every player of a server. |
| [flplusplus THN player](https://github.com/FLHDE/flplusplus/blob/master/flplusplus/src/thnplayer.cpp) | Optional developer tool for previewing standalone scenes. The decomp omits this mode. |
| FLSharp `slide_ui_anim_fix` (button texts during the slide-out of the multiplayer menus) | It needs a way to drop a text control's drawn image that the decomp's text controls do not have. |
| FLSharp `weapon_anim_fix` | It needs the engine's model type of an animation target, which the decomp does not name. |
| Numeric Damage | Its source is not available; where and in which form it shows hull and shield values is not documented. |
| Ranks | Its source is not available; the meaning of the fields of its `ranks.ini` is not documented. |
| EULA dialog skipped | The decomp shows the EULA dialog of the original. |
| Graphics API wrappers and ReShade | Separate programs outside the game's code. |

## HD Edition's settings as keys

This example applies the HD Edition overrides that work with standard game data.
It omits `intro_bases = 4` and `story_factions`, which depend on the mod's files,
and the local server entry in `[ServerList] direct_servers`. The decomp requires a numeric
`[Docking] max_request_distance` and has no unlimited option.

For a new random scene each time you visit the main menu, also set
`new_intro_each_visit = true` under `[MainMenu]`.

```ini
[Graphics]
lod_range_scale = 15
low_detail_texture_size = 8192
gamma_min = 0.75
frame_cap_sleep = false

[Space]
default_draw_range = 300000
object_query_range = 150000

[Effects]
distance_scale = 15

[Asteroids]
distance_scale = 1

[StatusPanel]
show_refire_delay = true

[Physics]
slow_motion_extra_damping = false

[Sound]
sound_elements_min = 32

[Countermeasure]
fire_with_weapons = false

[Interface]
sector_letter_first = true

[Controls]
roll_in_mouse_flight = true
diagonal_strafe = true

[Inventory]
extra_equipment_stats = true

[Group]
formation_with_hostile_members = true

[Mouse]
hide_cursor_outside_window = true

[Comm]
player_faction = player
player_number = 1

[TurretView]
wheel_zoom = true
wheel_zoom_inverse = true
wheel_zoom_max_distance = 1000

[ArrivalText]
show_zone_names = true
zone_names_caps = true

[TargetPanel]
switch_to_target_toggles_top_down = true

[Saves]
reuse_restart_file = false
encrypt_saves = false

[Damage]
explosion_hull_falloff = false
```

![Planet Manhattan and Newark Station seen from 13 km, and below two framed places magnified: on the right, with HD Edition's values, ships, trade lane rings and docking rings appear there](media/hd_edition/distance_keys_pair.png)

Both views show Planet Manhattan and Newark Station from 13 km. The left uses Freelancer 1.1
distances. The right uses HD Edition values for `lod_range_scale`, `default_draw_range`,
`object_query_range` and `[Effects] distance_scale`. The enlarged areas show ships and rings
outside the original 10 km search radius. The decomp defaults to 30 km.

In multiplayer, higher draw distances, mouse-flight roll, diagonal strafing and turret zoom
can give players an advantage. Check the server rules before changing these settings.
All clients and the server must agree on `slow_motion_extra_damping`. Server settings apply
on the host, including the local server in single player.
