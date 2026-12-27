# Freelancer: HD Edition compatibility

This page is for players and modders who use [Freelancer: HD Edition](https://github.com/FLHDE/freelancer-hd-edition). It lists which parts of the mod the decomp contains and which key of `decomp_extended.ini` belongs to each option. The comparison uses HD Edition 0.8.

HD Edition changes the original programs with byte patches and plugins such as FLSharp, flplusplus and Jason's Freelancer Patch (`jflp.dll`). The decomp has these changes in its own code. The mod's plugins do not work with the decomp's programs, and the mod's artwork and game data are not part of the decomp. [Contributors](../CREDITS.md) names the authors.

## Fixes that are always active

| Source in HD Edition | Fixes in the decomp |
|---|---|
| Byte patches | GA-070, GA-074, CB-070, CB-073, CB-074 |
| FLSharp | CB-131 to CB-143, CB-160 to CB-175, CB-190, CB-202, CO-104, GA-131, GA-160 |
| [BC46's lighting fix](https://github.com/FLHDE/fl-lighting-bug-fix) | [Spotlight falloff](deviations.md#spotlight-falloff-in-base-interiors) |

The [bug list](retail_bugs_fixed.md) describes each ID.

## Options and their keys

The default of each key is the value of the mod's express installation, except for [these keys](#defaults-that-differ-from-hd-edition). The [settings reference](ini/decomp_extended.md) describes each key, and [deviations](deviations.md#defaults-that-differ-from-the-original) gives the values of the original. A value after a key switches on an option that is off by default.

**Byte patches and options of the installer**

| Option | Key |
|---|---|
| Remove level requirements | `[Dealer] rank_requirement = false` |
| Keep running in the background | `[Display] draw_when_inactive = true` |
| Advanced audio options: own sliders for interface and ambience | `[Sound] interface_volume_follows_sfx = false`, `ambience_volume_follows_music = false` |
| Sound in the background | `[Sound] inactive_volume = 1` |
| Number of sound elements | `[Sound] sound_elements_min`, `sound_elements_max` |
| Textures and gamma | `[Graphics] low_detail_texture_size`, `texture_mip_filter`, `gamma_min` |
| Sleep of the frame limiter | `[Graphics] frame_cap_sleep = true` |
| No intro movies, no online-play notice | `[Startup] play_movies`, `[MainMenu] show_online_notice` |
| Escape skips every cutscene | `[Cinematics] escape_skips_all` |
| Chat length and history | `[Chat] input_max_chars`, `history_lines` |
| Pulsing text | `[Interface] smooth_text_blink` |
| Positions of group members on the nav map | `[NavMap] group_position_poll_interval` |
| Contact list | `[ContactList] range_far_limit`, `rebuild_interval` |
| Weapon list and speed display | `[StatusPanel] refresh_interval`, `[Gauges] speed_text_max`, `cruise_speed_text_cap` |
| Target name at once | `[TargetPanel] name_typewriter` |
| No countermeasures with the fire weapons command | `[Countermeasure] fire_with_weapons` |
| Full explosion damage to the hull at every distance (server) | `[Damage] explosion_hull_falloff` |
| Saves without encryption (server) | `[Saves] encrypt_saves` |

**`jflp.dll`**

| Option | Key |
|---|---|
| Sector names | `[Interface] sector_letter_first` |
| Roll in mouse flight, diagonal strafing | `[Controls] roll_in_mouse_flight`, `diagonal_strafe` |
| More values in infocards | `[Inventory] extra_equipment_stats` |

**flplusplus**

| Option | Key |
|---|---|
| Level of detail and draw distance | `[Graphics] lod_range_scale`, `[Space] default_draw_range`, `object_query_range` |
| Draw distance of effects, characters and asteroid fields | `[Effects] distance_scale`, `[Graphics] character_detail_scale`, `[Asteroids] distance_scale` |
| Frame rate | `[Graphics] max_fps`, `vsync` |
| Dock distance | `[Docking] max_request_distance` |
| [Lights per object](deviations.md#per-object-light-limit) | `[Lighting] object_light_count` |
| Folders of saves and settings | `[Paths] user_folder`, `documents_folder`, `folders_beside_game = true` |
| Screenshots | `[Paths] screenshot_folder`, `screenshot_root`, `[Screenshots] format`, `name_with_place = true` |
| `Restart.fl` written anew at every login (server) | `[Saves] reuse_restart_file` |
| Logs | `[Log] spew_to_console = true`, `spew_timestamps`, `warn_missing_start_location`, `[FLServer] log_timestamps` |
| Zoom in ship previews | `[ShipPreview] zoom_speed`, `zoom_inverse`, `zoom_min_distance`, `zoom_max_distance` |
| Touchpad, cursor in the window | `[Mouse] touchpad_scrolling = true`, `confine_cursor = true` |
| Servers that are asked directly | `[ServerList] direct_servers` |
| No warning about a missing MP3 codec | No key. The decomp uses [any installed MP3 driver](deviations.md#windows-compatibility). |

flplusplus has one multiplier for model detail, draw range and search range, the decomp a key for each. With the mod's multiplier of 15, both give a draw range of 40 km, the upper limit of flplusplus, and a search range of 150 km.

![Planet Manhattan and Newark Station seen from 13 km, and below two framed places magnified: on the right, with HD Edition's values, ships, trade lane rings and docking rings appear there](media/hd_edition/distance_keys_pair.png)

Planet Manhattan and Newark Station from 13 km, with the distances of Freelancer 1.1 (left) and with the defaults of the decomp (right).

**FLSharp and other plugins**

| Plugin | Option | Key |
|---|---|---|
| FLSharp | Required reputation at the dealer | `[Dealer] show_reputation_requirement` |
| FLSharp | Formation with a hostile group member | `[Group] formation_with_hostile_members` |
| FLSharp | Cursor hidden outside the window | `[Mouse] hide_cursor_outside_window` |
| FLSharp | Ammunition per barrel (server) | `[Fixes] ammo_per_barrel` |
| Call Sign | Call sign of the player (server) | `[Comm] player_faction`, `player_formation`, `player_number`, `player_second_number` |
| Turret Zoom | Mouse wheel in turret view | `[TurretView] wheel_zoom`, `wheel_zoom_inverse`, `wheel_zoom_max_distance` |
| MultiIntro | Any number of scenes for the main menu, a new one at each visit | `base` and `random_intro_on_menu_visit` in `[IntroBases]` of [`intro.ini`](ini/client-ui-config.md#8-intro-screen-configuration-data-intro), not in `decomp_extended.ini` |
| Zone | Captions of zones | `[ArrivalText] show_zone_names`, `zone_colour_low`, `zone_colour_medium`, `zone_colour_high` |
| Hail | RADIO key hails the target | Always active |
| Dynamic Target Screen | Top-down target view | `[TargetPanel] switch_to_target_toggles_top_down` |
| Console | Recall of sent chat lines | `[Chat] input_history_keys` |
| Console | Console commands in single player | `[Plugins] game`, by default `console` |
| FLHook crash_catcher | View distance and lifetime of NPCs in multiplayer (server) | `[Visibility] npc_view_distance`, `[NpcLife] persist_distance_mp` |

In multiplayer, only the values in the `decomp_extended.ini` of the server count for the keys marked "(server)". In single player, the game reads them.

The third value of crash_catcher, `npcSpawnDistance`, has no effect in the mod: the plugin changes it after `content.dll` has read it. In the decomp it is `[SpacePop] density_radius_sp`, with the value of the original.

In multiplayer, the draw distances, roll in mouse flight, diagonal strafing and the turret zoom can be an advantage over players of the original game. Check the rules of the server.

## Defaults that differ from HD Edition

| Key | Decomp | HD Edition | Reason |
|---|---|---|---|
| `[Physics] slow_motion_extra_damping` | true | false | With `true`, slow ships, loot and planets come to rest. With `false`, planets keep turning. Client and server must have the same value, otherwise a slow object stops on one side only. The original has this damping, so `true` works with original clients and servers. |
| `[Reputation] story_factions` | the story factions of the stock game | the list in the mod's `storyfactions.ini` | The list belongs to the game data. Client and server read it. |
| `[Graphics] multisample_count`, `texture_mag_filter`, `texture_min_filter`, `max_anisotropy` | 4, anisotropic, anisotropic, 16 | chosen by the installer for the graphics wrapper | The decomp needs no wrapper for them. |
| `[Display] mode` | borderless | full screen on Windows, borderless on Wine | See [display modes](deviations.md#display-modes-and-gamma-correction). |
| `[Hud] hide_key` | 0 (none) | the key of the HUDless plugin | The decomp assigns no key. While the HUD is hidden, comm window and chat window are hidden too. The mod discards chat that arrives in this time, the decomp keeps it in the chat history. |

## Features without a key

These features are always active. [Built-in changes](deviations.md#built-in-client-and-server-changes) describes the byte patches and the display of group members, [Windows compatibility](deviations.md#windows-compatibility) the use of 4 GB of memory and display scaling.

- **Mouse wheel** (Wheel Scroll): scrolls lists, infocards and the chat history.
- **Alt+Enter** (`jflp.dll`): switches between the framed window and the borderless window or full screen ([display modes](deviations.md#display-modes-and-gamma-correction)).
- **Servers of another version** (`jflp.dll`): the server list shows their details, but Connect is not available.
- **Level of detail on wide screens** (`jflp.dll`): the same distances as on 4:3.
- **Copy and paste** (FLSharp): Ctrl+C and Ctrl+V in every input box. The filter and the length limit of the box apply to pasted text. Passwords cannot be copied.
- **Word editing** (Console): Ctrl+Left and Ctrl+Right move by a word, Ctrl+Backspace and Ctrl+Delete delete one, in every input box.
- **Cyrillic typing** (cyrillic_chat): with a keyboard layout of code page 1251, including ₽ and ₴ if the font has them.
- **Test sounds** (FLSharp): the sliders for interface and ambience volume, which a mod can add to the options, play a test sound.
- **Animations of the ship for guns** (FLSharp): an underscore before the name in `use_animation` plays the animation of the ship or station that carries the gun, for guns that are part of its model.
- **Reload time in the weapon list** (DelayDisplay): the seconds until the next shot. The mod appends them to the ammunition count and always shows them, the decomp shows them [only while the weapon reloads](deviations.md#built-in-client-and-server-changes).
- **Custom fonts** (flplusplus): the game loads the font files in `[FontFiles]` of `fonts.ini`, so they need no installation.
- **Territory captions** (Territory): the arrival captions in `universe\territory.ini` of the data folder, with the name of the house. They are in capitals only with `caps = true` in `[Settings]`; in the plugin that is the default.
- **Folder of the saves** (flplusplus): client and FLServer write it to the log at the start. If it cannot be created, a message at the single player login names it.
- **Start without DirectPlay** (0.8): the game starts, but multiplayer does not work.

## Differences in display settings

- **Widescreen** (`jflp.dll`, HUD Shift): the picture shows more at the sides, and the corner windows of the HUD are at the [edges of the screen](deviations.md#widescreen).
- **Cutscenes on wide screens** (edited `.thn` files): the decomp shows the picture of 4:3 instead. `[Cinematics] original_picture = false` shows more at the sides, as the mod does, but without its changes to the scenes.
- **Resolutions** (FLSharp): Options lists at most 32 resolutions, in the mod up to 127. Resolutions with the aspect ratio of the desktop come first.

## Features outside the decomp

| Part of HD Edition | Reason |
|---|---|
| Textures, models, effects, interface art, icons, music | The decomp contains no art of the mod. |
| Data fixes (Jason's Freelancer Patch 1.25, the unofficial 1.4 patch, SDK/QuickFix, the mod's own) | The decomp contains no game data. |
| Advanced Widescreen HUD | It has its own art and closed DLLs. |
| The mod's compiled files of FLHook and its server plugins | They are built for the original programs. The decomp has a [port](../plugins/flhook/README.md) with all 15 plugins of the mod, on by default (`[Plugins] server = flhook`). |
| MP Rep: level requirements in multiplayer | They change the progress of every player of a server. The other part of the plugin, the reputation from the server at the ship dealer, is in the decomp (CB-279 in the [bug list](retail_bugs_fixed.md#cb-279)). |
| [flplusplus THN player](https://github.com/FLHDE/flplusplus/blob/master/flplusplus/src/thnplayer.cpp) | A developer tool that shows single scenes. |
| FLSharp: button text while multiplayer menus slide out | A text control cannot remove a label that is already drawn. |
| Numeric Damage | Its source is not available, and it is not documented where it shows the hull and shield values. |
| Ranks | Its source is not available, and the fields of its `ranks.ini` are not documented. |
| Skipped EULA dialog | The decomp shows the dialog of the original. |
| Graphics API wrappers, ReShade | They are separate programs. |
