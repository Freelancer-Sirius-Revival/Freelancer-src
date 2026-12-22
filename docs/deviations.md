# Deviations from the original

This page lists the known differences in behaviour between the decomp and Freelancer 1.1, apart from bug fixes. Bugs are listed in [fixed bugs](retail_bugs_fixed.md) and [retained bugs](retail_bugs_kept.md).

Entries are ordered from most to least impact:

1. [Player-visible changes](#player-visible-changes) that are active in a fresh installation.
2. [Optional settings](#optional-settings) and [optional fixes](#optional-fixes).
3. [Windows compatibility](#windows-compatibility).
4. [Testing and logging](#testing-and-logging).
5. [Uninitialised data and error handling](#uninitialised-data-and-error-handling).
6. [Omitted components and numerical differences](#omitted-components-and-numerical-differences).

A new entry goes into the first group that fits, before the entries that fewer players notice.

The economy, AI, save format and multiplayer protocol are the same as in the original. A decomp client can play on an original server and an original client on a decomp server. The default settings are those of [Freelancer: HD Edition](hd_edition.md), except where a value has to be the same on client and server. Three of them change gameplay, and [Gameplay and server](#defaults-that-differ-from-the-original) lists them with the setting for the original behaviour.

Technical references: [packet format quirks](re/packet_format_quirks.md), [why original binary plugins are incompatible](dll_inventory.md#plugins-and-mods-built-for-the-original) and [source changes with identical results](code_style.md#forms-that-give-the-same-result). Comments in `src/` refer to entries here by heading.

## Summary

"Active" is **Always** for a change without a setting, **Default** for a setting whose default differs from the original, and **Off** for a setting whose default is the original behaviour.

| Entry | Change | Noticed by | Active | Setting for the original behaviour |
|---|---|---|---|---|
| [Display modes and gamma correction](#display-modes-and-gamma-correction) | Starts in a borderless window at desktop resolution. The original starts in exclusive full screen. | Players | Default | `[Display] mode = fullscreen` |
| [Defaults that differ from the original](#defaults-that-differ-from-the-original) | The defaults of Freelancer: HD Edition for startup, interface, controls, chat, viewing distance, image quality, saves and three gameplay settings. | Players, server operators | Default | One key per row of the tables |
| [Weapon group controls](#weapon-group-controls) | Toggling a weapon does not change the saved group. A digit beside each weapon identifies its group. | Players | Default | `[WeaponGroups] explicit_assignment = false`, `[StatusPanel] show_weapon_groups = false` |
| [Widescreen resolutions and Hor+ cameras (WIDESCREEN)](#widescreen-resolutions-and-hor-cameras-widescreen) | Resolutions of any aspect ratio, same vertical view on wide screens, HUD windows at the screen edges. | Players with a display wider than 4:3 | Always | None |
| [Built-in client and server changes](#built-in-client-and-server-changes) | Twelve interface and renderer changes, for example mouse wheel scrolling in lists and no 20 or 30 fps cap in bases. | Players | Always | None |
| [Per-object light limit](#per-object-light-limit) | Up to ten lights per object instead of four, as many as the graphics device offers. | Players | Default | `[Lighting] object_light_count = 4` |
| [Spotlight falloff in base interiors](#spotlight-falloff-in-base-interiors) | The inner angle of every Thorn spotlight is divided by 1.75, so spotlights with equal angles get a falloff. | Players, in bases and cutscenes | Always | None |
| [Background audio](#background-audio) | Volume of the game while another window has focus. | Players | Off | Default is the original behaviour |
| [Optional fixes](#optional-fixes) | Five `[Fixes]` switches for bugs whose fix changes gameplay or artwork. | Players, server operators | Four off, `ammo_per_barrel` on | One key per fix |
| [freelancer.exe, FLServer.exe: DPI-aware manifest](#freelancerexe-flserverexe-dpi-aware-manifest) | No stretched picture and no missing desktop resolution above 100% display scaling. | Players | Always | None |
| [Frame limiter and 1 ms timer resolution](#frame-limiter-and-1-ms-timer-resolution) | The frame limiter polls the clock instead of sleeping about 15.6 ms. | Players | Default | `[Graphics] frame_cap_sleep = true` sleeps 1 to 2 ms |
| [DALib: IPv6 host enumeration answers dropped](#dalib-ipv6-host-enumeration-answers-dropped) | IPv6 answers to a host enumeration are discarded, so the client connects over IPv4. | Multiplayer players | Always | None |
| [freelancer.exe: large address aware](#freelancerexe-large-address-aware) | The client can use 4 GB of address space instead of 2 GB. | Players with large mods | Always | None |
| [FLServer: IRichEditOle reference across OnDestroy](#flserver-iricheditole-reference-across-ondestroy) | Closing the server window does not use a freed object. | Server operators | Always | None |
| [SoundManager / SoundStreamer: Fraunhofer ACM (decode only) (SOUND-ACM-DECODE-ONLY)](#soundmanager--soundstreamer-fraunhofer-acm-decode-only-sound-acm-decode-only) | The Fraunhofer MP3 driver is selected by its current Windows name as well. | Players with a second MP3 ACM codec | Always | None |
| [movie.dll: no authorizer for the Windows Media reader](#moviedll-no-authorizer-for-the-windows-media-reader) | The movie graph offers the Windows Media reader no certificate authorizer. | No one | Always | None |
| [movie.dll: no early crash filter](#moviedll-no-early-crash-filter) | An unhandled C++ exception before the client installs its crash filter goes to Windows Error Reporting instead of a Visual C++ runtime message box. | No one, without a crash at start-up | Always | None |
| [Source locations and nicknames in logs](#source-locations-and-nicknames-in-logs) | Log messages give the source file and line of the build and nicknames beside numeric IDs. | Modders, server operators | Always | None |
| [Repeated messages and fallback warnings](#repeated-messages-and-fallback-warnings) | Consecutive repeats of a log message are counted. Two warnings of the original are off. | Modders, server operators | Default | `[Log] spew_collapse_repeats = false`, `[Log] warn_missing_start_location = true`, `[Log] warn_internal_on_hardpoint = true` |
| [Multiple clients on one machine](#multiple-clients-on-one-machine) | A second client starts when `[Developer] allow_multiple_instances = true`. | Testers | Off | Default is the original behaviour |
| [Server log entries for string pool exhaustion](#server-log-entries-for-string-pool-exhaustion) | One additional log line names the source of a string pool overflow. | Server operators | Always | None |
| [All modules: guards against faults the original also has](#all-modules-guards-against-faults-the-original-also-has) | About 300 checks replace a crash, memory corruption or an undefined result. | Players and server operators, with invalid data only | Always | None |
| [Chat command matching in Server.dll](#chat-command-matching-in-serverdll) | Every chat message that starts with `/` reaches the command matcher. | Multiplayer players | Always | None |
| [Initial values for packet and save fields](#initial-values-for-packet-and-save-fields) | Fields the original leaves uninitialised start at zero. | No one | Always | None |
| [Sound archetype cleanup at shutdown](#sound-archetype-cleanup-at-shutdown) | Sound archetypes are freed at shutdown. | No one | Always | None |
| [FLServer dependencies and `DebugLib.dll`](#flserver-dependencies-and-debuglibdll) | `DebugLib.dll` is not built and not loaded. | No one | Always | None |
| [`gundll.dll` loaded from the program's folder](#gundlldll-loaded-from-the-programs-folder) | The client and the server load `gundll.dll` by name, not by the path `..\exe\gundll.dll`. | No one | Always | None |
| [Unused list server interfaces and messages](#unused-list-server-interfaces-and-messages) | gundll.dll interfaces and methods that Freelancer does not call are not built; message classes it does not use are a generic message. | No one | Always | None |
| [Local RPC packet encoding](#local-rpc-packet-encoding) | Local packet classes have header-only `Encode` and `Decode`. | No one | Always | None |
| [Physics precision in Common.dll](#physics-precision-in-commondll) | Trigonometry arguments pass through a `double`. | No one | Always | None |
| [Thorn camera property animation: fields interpolated with the progress rounded to float](#thorn-camera-property-animation-fields-interpolated-with-the-progress-rounded-to-float) | Progress is rounded to float before interpolation. | No one | Always | None |
| [RendComp: planet sphere vertices interpolated in double](#rendcomp-planet-sphere-vertices-interpolated-in-double) | Each vertex of a planet or star sphere is rounded to float once instead of after some partial products. | No one | Always | None |
| [Floating-point edge cases and x87 rounding modes](#floating-point-edge-cases-and-x87-rounding-modes) | Signalling NaNs, non-default precision or rounding modes and unmasked exceptions can give another result. | No one | Always | None |
| [Float copies through the x87 stack are plain assignments](#float-copies-through-the-x87-stack-are-plain-assignments) | A signalling NaN can survive a copy. | No one | Always | None |

## Player-visible changes

These changes are active in a fresh installation.

### Display modes and gamma correction

**Original.** The game starts in exclusive full screen at the resolution you chose in Options. Use `-w` or `+f` for a framed window. Alt+Enter switches between the two modes. The gamma slider only works in exclusive full screen because Direct3D applies the device gamma ramp there.

**Decomp.** Choose `[Display] mode` in `decomp_extended.ini`. Options has no mode selector.

- `borderless` (default) covers the monitor selected by `[Graphics] adapter` at its native resolution. Alt+Tab switches applications without resetting the graphics device. The window covers the taskbar while the game has focus.
- `window` opens the original framed window.
- `fullscreen` restores exclusive full screen.

In the original framed window, the cursor can leave the game even while you steer. In both windowed modes the decomp keeps it inside during mouse flight, whether you toggle it on or hold the left mouse button to steer. Opening a menu or a NeuroNet panel releases it. Set `[Mouse] confine_cursor = true` to keep it inside whenever the game has focus. Exclusive full screen always confines the cursor.

The command line takes precedence. Use `-w` or `+f` for a framed window and `-f` for exclusive full screen. Alt+Enter switches between a framed window and the configured full-screen mode. Starting in exclusive full screen also makes Alt+Enter use that mode.

In borderless mode, Options lists only the monitor's resolution. The client keeps `PerfOptions.ini [Display] size` for the other two modes. If borderless mode fails, the client tries a framed window, then exclusive full screen, and logs the fallback in `FLSpew.txt`.

In both windowed modes RP9 applies the gamma ramp with a pixel shader 2.0 pass before presenting the frame, so the gamma slider works there too. Exclusive full screen uses the device ramp. Screenshots on a secondary monitor capture that monitor's area.

**Source.** freelancer.exe (`src/Freelancer/Client/Core/RenderMgr.cpp`, `Window.cpp`, `EngineInit.cpp`, `Widescreen.cpp`, `PerfOptions.cpp`, `src/Freelancer/Client/Common/Mouse.cpp` and `src/Freelancer/Client/Space/PlayerBehavior.cpp`) and RP9.dll (`src/Engine/RP9/WindowGamma.cpp`, `RP9.cpp`, `Texture.cpp`).

### Defaults that differ from the original

The default settings are those of [Freelancer: HD Edition](hd_edition.md). The first five tables list client settings you can change independently of the server. The last table lists settings that the server reads. Two more defaults have separate examples for [display mode](#display-modes-and-gamma-correction) and [lights per object](#per-object-light-limit).

The last column gives the [decomp_extended.ini](ini/decomp_extended.md) key and value for the original behaviour. A missing or commented-out key uses the decomp default unless a mod supplies a value.

**Menus, previews and sound**

| Feature | Original Freelancer | Decomp default | Setting for original behaviour |
|---|---|---|---|
| Startup | Plays the introductory movies before the main menu. | Opens the main menu directly. | `[Startup] play_movies = true` |
| Multiplayer | Shows an online-play notice before the server list. | Opens the server list directly. | `[MainMenu] show_online_notice = true` |
| Escape during a cutscene | Skips a scene only if the story allows it. | Skips any cutscene. | `[Cinematics] escape_skips_all = false` |
| Highlighted menu text | Blinks on and off. | Fades in and out smoothly. | `[Interface] smooth_text_blink = false` |
| Ship previews | The mouse wheel leaves the camera in place. | Each notch moves the camera 3 m closer or farther away. | `[ShipPreview] zoom_speed = 0` |
| Screenshots | Saves BMP files. | Saves PNG files. | `[Screenshots] format = bmp` |
| Total sound elements | The slider ranges from 8 to 32 simultaneous sounds. | The slider ranges from 32 to 120. | `[Sound] sound_elements_min = 8`, `sound_elements_max = 32` |
| Main menu scene | One of the intro scenes is picked at startup and kept for the session. | Each return to the main menu picks a scene again. | `[MainMenu] new_intro_each_visit = false` |
| Sector names | Row number first (Sector 4C). | Column letter first (Sector C4). | `[Interface] sector_letter_first = false` |
| Zone captions | None. | A caption shows when the ship enters or leaves a named zone such as a nebula or an asteroid field. | `[ArrivalText] show_zone_names = false` |
| Equipment infocards | No values for power plants, engines, scanners, tractor beams and armour. | List those values. | `[Inventory] extra_equipment_stats = false` |
| Dealer message for a good that needs a better reputation | Says that the reputation is too low. | Names the required reputation. | `[Dealer] show_reputation_requirement = false` |
| Cursor in a window | The game's cursor is also drawn while the mouse is outside the window. | Hidden outside the window. | `[Mouse] hide_cursor_outside_window = false` |

**Flight controls and instruments**

| Feature | Original Freelancer | Decomp default | Setting for original behaviour |
|---|---|---|---|
| Target name | Appears one letter at a time. | Appears in full immediately. | `[TargetPanel] name_typewriter = true` |
| RADIO key (P by default) | Has no effect. Use the comm button in the target panel to hail a ship. | Hails the targeted ship, as the button does. | `[Controls] radio_key_hails = false` |
| Weapon list | Refreshes once per second. | Refreshes ten times per second. | `[StatusPanel] refresh_interval = 1` |
| Dock request | Fails with the "dock too far" voice beyond 10,000 m from the dock object. | Accepted from any distance. The autopilot flies to the object. | `[Docking] max_request_distance = 10000` |
| [Weapon groups](#weapon-group-controls) | Toggling a weapon also edits the active group. | Only Assign Weapon Group saves a selection in flight. | `[WeaponGroups] explicit_assignment = false` |
| Weapon numbers | Each number identifies a weapon slot. There is no group indicator. | A smaller digit beside the slot identifies one group. | `[StatusPanel] show_weapon_groups = false` |
| Voice line for a new jump hole | Silent: the game asks for a voice line that the stock files do not have. | Says "Anomaly detected" when the player discovers a jump hole. | `[Hud] jump_hole_voice = false` |
| Contact list | Rebuilds every 3 seconds. | Rebuilds every 1.5 seconds. | `[ContactList] rebuild_interval = 3` |
| Contact distance | Replaces the distance with "Far" from 99,999 m. | Shows a number until 999,999 m. | `[ContactList] range_far_limit = 99999` |
| Speed display | Shows dashes above 999 m/s. | Shows numbers up to 99,999 m/s. | `[Gauges] speed_text_max = 999` |
| Cruise speed display | Reads 300 m/s even if the ship is travelling faster. | Reports the higher speed up to 99,999 m/s. | `[Gauges] cruise_speed_text_cap = 300` |
| Roll keys in mouse flight | Have no effect: mouse flight holds the roll at zero. | Roll the ship. | `[Controls] roll_in_mouse_flight = false` |
| Two strafe keys held together | The last key pressed decides. | Strafe diagonally with the force of one strafe. | `[Controls] diagonal_strafe = false` |
| Countermeasures | The fire weapons command also drops them. | Only the countermeasure command drops them. | `[Countermeasure] fire_with_weapons = true` |
| Slow weapons | The weapon list shows the ammunition count only. | Shows the seconds until the weapon can fire again, for delays of at least one second. | `[StatusPanel] show_refire_delay = false` |
| Mouse wheel in turret view | Sets the throttle. | Moves the camera up to 1,000 m behind the ship. | `[TurretView] wheel_zoom = false` |
| Switch-to-target key | Shows the target in the expanded panel. | Also flips the target view between the view from behind and the top-down view. | `[TargetPanel] switch_to_target_toggles_top_down = false` |

Both speed settings change the read-out and not the speed of the ship.

**Multiplayer and chat**

| Feature | Original Freelancer | Decomp default | Setting for original behaviour |
|---|---|---|---|
| Group positions | While open, the nav map asks the server for positions every 30 seconds. | Requests positions once per second. | `[NavMap] group_position_poll_interval = 30` |
| Chat input | Accepts 80 characters per message. | Accepts 127 characters. | `[Chat] input_max_chars = 80` |
| Chat history | Keeps the last 32 messages. | Keeps the last 127 messages. | `[Chat] history_lines = 32` |
| Ctrl+Up and Ctrl+Down | Change the chat recipient, as Up and Down do. | Recall sent lines matching the text before the cursor. Up and Down still change the recipient. | `[Chat] input_history_keys = false` |
| Server list | Asks the list server and the local network. | Also asks `127.0.0.1:2302`, a server on the same computer. | `[ServerList] direct_servers =` (empty) |
| Formation with a group member whose faction is hostile | Refused. | Allowed. | `[Group] formation_with_hostile_members = false` |

**Viewing distance and model detail**

| Feature | Original Freelancer | Decomp default | Setting for original behaviour |
|---|---|---|---|
| Ships and small solar objects | The default draw range is 20 km. | The default is 40 km. | `[Space] default_draw_range = 20000` |
| Object search | The renderer looks for nearby small solars within 10 km of the camera. | Searches within 150 km. | `[Space] object_query_range = 10000` |
| Ships, equipment and stations | Switch to simpler models at distances specified in the game data. | The client multiplies those distances by 15 before applying the detail option. | `[Graphics] lod_range_scale = 1` |
| Particles and beams | Disappear beyond the effect's visibility distance. | Remain visible up to 15 times that distance. | `[Effects] distance_scale = 1` |
| Characters in bases and cutscenes | Use simpler models as the camera moves away. | Keep the same detail up to 15 times farther away. | `[Graphics] character_detail_scale = 1` |

The camera's far plane is 1 km beyond the draw range. If a system sets `space_farclip`, that value sets the far plane and the draw range ends 1 km closer. The object search has its own limit and covers small solars only. Ships, projectiles, loot and debris are drawn from their own lists. With the default values the draw range of 40 km is the nearer limit for a small solar.

**Image quality**

| Feature | Original Freelancer | Decomp default | Setting for original behaviour |
|---|---|---|---|
| Smoothing polygon edges | No multisample anti-aliasing. | Requests four samples per pixel. | `[Graphics] multisample_count = 0` |
| Enlarged textures | Uses linear filtering. | Requests anisotropic filtering. | `[Graphics] texture_mag_filter = linear` |
| Reduced textures | Uses linear filtering. | Requests anisotropic filtering to preserve detail on angled surfaces. | `[Graphics] texture_min_filter = linear` |
| Anisotropy | Uses a limit of 1, so there is no extra filtering at shallow angles. | Requests up to 16x anisotropic filtering. | `[Graphics] max_anisotropy = 1` |
| Mipmaps (smaller copies of a texture) | Picks the nearest size. The change can appear as a line across a surface. | Blends neighbouring sizes on every texture stage. | `[Graphics] texture_mip_filter = point` |
| Textures with the high detail textures option off | Halved until they fit 128 pixels. | Halved until they fit 8,192 pixels, so stock textures keep their size. | `[Graphics] low_detail_texture_size = 128` |
| Gamma slider | The lowest setting gives gamma 1. | The lowest setting gives gamma 0.75. | `[Graphics] gamma_min = 1` |

If the graphics card cannot provide four samples, the client logs the fallback and uses the highest lower count available or disables multisampling. It also caps anisotropy at the card's limit and uses linear filtering if anisotropic filtering is unavailable. Materials with their own filters keep them.

![Newark Station's tower and docking deck seen at a steep angle, and below them the tower's face magnified four times: on the right its panel lines are sharp, on the left blurred](media/deviations/graphics_defaults_pair.png)

Newark Station from 700 m with the original filtering and detail settings (left) and the decomp defaults (right). The enlargements show how anisotropic and trilinear filtering preserve the tower's panel lines at a steep angle. Both captures omit anti-aliasing because reading back the frame requires a back buffer without multisampling.

**Saves and logs**

| Feature | Original Freelancer | Decomp default | Setting for original behaviour |
|---|---|---|---|
| Character files | Written encrypted (`FLS1`). | Written as plain text. Both forms load. | `[Saves] encrypt_saves = true` |
| `Restart.fl` in single player | An existing file is reused. | Written anew from the new-game template at every login. | `[Saves] reuse_restart_file = true` |
| `FLSpew.txt` | Messages have no time. | Each message starts with the local date and time. | `[Log] spew_timestamps = false` |
| FLServer's console and log file | Lines have no time. | Each line starts with the local date and time. | `[FLServer] log_timestamps = false` |

**Gameplay and server**

The server reads these settings, in single player the local server.

One default of Freelancer: HD Edition is not taken. The original adds 0.1 to the linear and angular damping of every object that moves or turns slowly, which stops the rotation of planets. HD Edition removes this damping so that planets keep turning. Client and server each simulate the objects, so the value has to be the same on both: with different values a slow object comes to rest on one side and keeps moving on the other. The decomp keeps the original's damping, so that decomp and original clients and servers agree without a setting. `[Physics] slow_motion_extra_damping = false` on the server and every client gives HD Edition's behaviour.

| Feature | Original Freelancer | Decomp default | Setting for original behaviour |
|---|---|---|---|
| Explosion damage to the hull | Falls off with distance in three steps. | Every object the blast reaches takes the full hull damage. | `[Damage] explosion_hull_falloff = true` |
| Ammunition of multi-barrel launchers | One round per shot. | One round per projectile ([GA-132](retail_bugs_fixed.md#ga-132)). | `[Fixes] ammo_per_barrel = false` |
| NPC view distance in multiplayer | A client sees NPC ships, solars and loot within 2,500 m. | Within 6,500 m. | `[Visibility] npc_view_distance = 2500` |
| NPC lifetime in multiplayer | NPC ships within 2,500 m of a player do not expire. | Within 6,500 m. | `[NpcLife] persist_distance_mp = 2500` |
| Call sign NPCs give the player | The player's faction, formation Alpha and a number from the player's ID. | Freelancer Alpha 1-1. | `[Comm] player_faction =` (empty), `player_number = -1` |

### Weapon group controls

A weapon group is a numbered selection of weapons on your ship. The original game has six slots for groups. The number beside a weapon in the original HUD identifies its slot on the ship, so it does not show which group is active.

**Original Freelancer.** On launch the game activates group 1, creating it from the current selection if necessary. Toggling a weapon immediately changes the active group. Switching groups also writes the current selection back to the group you leave. You can overwrite a group without ever pressing Assign.

**Decomp default.** On launch the game activates group 1 if it exists. Otherwise it keeps the ship's initial selection without creating a group. You can try a different selection in flight and return to the saved one.

| Control | Original Freelancer | Decomp default |
|---|---|---|
| Toggle a weapon | Changes both the current selection and the active group. | Changes the current selection and clears the yellow group indicator. |
| Assign Weapon Group | Copies the current selection into the chosen group without switching to it. | Same. This is the only command that saves a selection in flight. |
| Activate Weapon Group | Saves the outgoing selection and loads the chosen group. | Loads the chosen group. Activating it again discards temporary changes. |
| Fire Weapon Group | Uses the group for this command without activating it. | Same. |

**Example.** Start with weapons A, B and C in group 1. Activate group 1, turn C off and use Assign Weapon Group 2. Now activate group 1 again.

- In the original, C stays off. Turning it off already edited group 1, so both groups contain A and B.
- With the decomp defaults, C comes back on. Group 1 still contains A, B and C. Group 2 contains A and B.

The decomp adds one small digit to the left of the weapon slot. Yellow marks membership in the active group. Otherwise the digit is grey and shows the most recently used group containing that weapon. If none has been used yet, it shows the lowest group number. A blank means the weapon belongs to no group. Assigning or firing a group can change a grey digit without making that group active.

Set `[WeaponGroups] explicit_assignment = false` for automatic editing and `[StatusPanel] show_weapon_groups = false` to hide the extra digit. These settings are independent. Automatic editing still fixes [CB-072](retail_bugs_fixed.md), where the original can load group 1 on launch but write later edits into the group active on the previous flight. Mounting or removing equipment follows the same inventory rules in either mode.

The original weapon list shows ammunition without a countdown. The decomp also shows the remaining seconds for delays of at least one second. Set `[StatusPanel] show_refire_delay = false` to hide them.

### Widescreen resolutions and Hor+ cameras (WIDESCREEN)

The original client offers 4:3 resolutions only. The decomp offers resolutions of any aspect ratio. On wider displays it keeps the same vertical view and shows more at either side (Hor+). This change is always active.

- The settings page holds five fixed 4:3 resolutions, each at 16 and 32 bit (`Create`, `FUN_004a9790`, `0x004a982f..0x004a98bc`). The selection is identified by width and colour depth.
- It accepts a device mode only when `Width * 3 == Height * 4` (`FUN_004af120`).
- Cameras store a horizontal half-angle and derive the vertical one from the viewport aspect (`FUN_0040fd60`, `FUN_0040f8c0`, `FUN_00556ce0`, `FUN_0041a140`).

On a wide screen the picture therefore loses its top and bottom, and the Win3D interface (camera `DAT_0067dbf8`) is cropped.

The decomp adapts the camera, resolution list and interface to the screen.

- For a full-width viewport the client treats the stored horizontal half-angle as the 4:3 value. It multiplies the tangent of that angle by `surface aspect / (4/3)` (`src/Freelancer/Client/Core/Widescreen.h`). The inverse conversions divide by the same factor. The target, comm, nav map and preview windows keep the original projection. Letterboxing crops only the height. The bars disappear above 1.85:1.
- The interface stays 4:3 in the centre, scaled by height. Code that tied its scale to the surface width takes `WidescreenEquivalentSurfaceWidth` instead. This covers font selection (`FUN_00416110`, `FUN_00416f50` and their cache key), the HUD bands (`FUN_004d5410`), contact captions, the steering circle, lead markers, the ticker, the nav map and the cursor. The loading picture is drawn 4:3 in the centre.
- Options builds its resolution list in this order. If there are more than 32 entries, it drops the smallest resolutions matching the desktop aspect ratio first.
  1. Every resolution of at least 800×600 within 1% of the desktop's aspect ratio (for example 1366×768 on 1920×1080), ascending, including modes above desktop size (omitted if the desktop is narrower than 4:3).
  2. Any of the original's five 4:3 modes (800×600, 1024×768, 1152×864, 1280×960, 1600×1200) reported by the device and not already listed.
  3. The currently running resolution, if not already listed.
- In a framed window, resolutions whose window plus frame exceed the desktop work area are omitted (except the active mode). On devices with more than 16 MB of VRAM each resolution is listed once at 32-bit (with a 16-bit entry only if currently active); on smaller devices modes are 16-bit as in the original. Selections match by width, height and colour depth, and the mode lookup (`FUN_004af120`) accepts any aspect ratio. The Defaults button chooses 1024×768×32 (with hardware T&L, else 800×600) or the first listed 800×600 entry; without a saved `[Display] size`, fullscreen starts at the desktop resolution when it is at least 800×600 and >=4:3 on a >16 MB device.
- Options scans the display modes once when it opens. General reuses that list when the opening slide or a tab flip finishes, so the last frame of the transition does not wait for a driver query.
- Corner HUD windows are placed at the screen edges. `HUD_Status` goes to the right. `HUD_Target`, `HUD_ContactList` and the comm window `HUD_Receiver` go to the left. The NeuroNet buttons `NN_MainButton` go to the right. In the main menu the buttons go to the left, `Version` to the right and the logo to the left edge.
- The windows keep their world positions. While a window is drawn, updated or receives the mouse (Win3D bypasses in `Win3D.cpp`), the Win3D camera `DAT_0067dbf8` is shifted (`src/Freelancer/Client/Space/HUD/WidescreenHUDShiftScope.cpp`), so meshes, Project/Unproject and mouse rays agree at any depth. Centred children (`SpecialModeText*`, `ScaledBackground`) are not shifted.
- `RendComp` uses the tangent of the original 4:3 half-angle for model detail (`src/Engine/RendComp/RenderManager.cpp`). At the same screen height, both aspect ratios select the same models.

![Planet Manhattan at 4:3 and 16:9 with the corner HUD windows at the screen edges](media/deviations/widescreen_pair.png)

Both images show the same frame at 1200 × 900 (left) and 1600 × 900 (right). The wider view includes more of Manhattan without cropping the top and bottom.

**Limitations.** Full-screen 2D images still stretch, except for the loading screen. Elements inside corner windows that use pixel offsets from the surface width bypass the camera shift.

### Built-in client and server changes

These client, renderer and server changes are always active.

- **First launch.** The original times the CPU and lowers the graphics settings on slower machines. The decomp skips the benchmark and uses the fast CPU preset (`src/Freelancer/Client/Core/PerfOptions.cpp`).
- **Bases and cutscenes.** The original caps these scenes at 20 or 30 fps, depending on the performance slider. The decomp applies only the overall `[Graphics] max_fps` cap (`src/Freelancer/Client/GameFlow/GF.cpp`).
- **Planets and suns.** The original simplifies sphere meshes with distance. The decomp keeps the finest mesh, so the outline does not change in steps (`src/Engine/RendComp/SphereMeshPlugin.cpp`).
- **Mouse wheel.** The original ignores the wheel over lists and infocards. The decomp scrolls the list, infocard or chat history under the cursor (`src/Freelancer/Client/Interface/Win3D.cpp`, `ScrollControl.h`, `UIScroll.h`).
- **Load and save buttons.** In the original, clicks near the edges of a visible button can miss. The decomp increases the clickable half-width from 0.089 to 0.13 (`src/Freelancer/Client/NeuroNet/NNLoadSave.cpp`).
- **Save names and timestamps.** The original reserves a fixed width for the date and time, so a four-digit year can push the minutes out of view. The decomp makes room for the timestamp and shortens long names in the list with an ellipsis. The full name stays in the save (`NNLoadSave.cpp`).
- **Text input indicator.** The original shows a grey circle beside text fields even when the input method editor (IME) is inactive. The decomp hides the idle circle. When entering text with an IME, for example Chinese characters, you still see the active mode and candidate list.
- **Sub-target arrows.** The original shows the arrows for capital ships only. The decomp also shows them for fighters and freighters with targetable equipment. In both games you can cycle through these targets by key (`src/Freelancer/Client/Space/HUD/HUDTarget.cpp`).
- **Ships filter.** The original lists other players under Important and All only. The decomp also lists them under Ships (`src/Freelancer/Client/Space/HUD/HUD_ContactList.cpp`).
- **Net worth.** The original player information page shows net worth in single player only. The decomp shows it in multiplayer too (`src/Freelancer/Client/NeuroNet/NNPlayerInfo.cpp`).
- **Group members and trade requests.** The original can mark a group member as an enemy because of their reputation. The decomp treats them as neutral for attack markers, battle music and nearest-enemy targeting. The information window says `GROUP MEMBER`. For group members and players requesting a trade, the cursor matches the pink or purple contact list entry (`src/Freelancer/Client/Space/Environment/StarSys.cpp`, `ClientShipGameobj.cpp`, `HUDTargetableObjects.cpp`, `NNHelp.cpp`).
- **Crash reports.** The original waits up to 60 seconds for `dxdiag.exe` to produce a hardware report for Dr. Watson. The decomp skips this step (`src/Freelancer/Client/Core/Main.cpp`, `src/FLServer/CrashReport.cpp`).

### Per-object light limit

**Original.** The client sorts lights by range and uses the four with the longest reach. In New York (`Li01`) the system light and three planet and moon lights can take all four slots, so nearby explosions do not light the ship.

**Decomp.** The client uses up to ten lights, leaving room for nearby effects. Set `[Lighting] object_light_count = 4` to restore the original limit. The setting accepts 1 to 10. The client lowers the count to the number of lights the graphics device can have active at once (`MaxActiveLights` of Direct3D 9). Devices with hardware vertex processing usually report 8, so most systems light an object with up to eight lights.

**Source.** `src/Freelancer/Client/Space/SceneObjDraw.cpp`, `StarSysApplyObjectLighting` (original `FUN_005554d0`, which calls `FUN_00537f40(slots, 4, ...)`).

![The ship and debris look warmer with eight lights. The difference image isolates the extra lighting.](media/deviations/object_lights_pair.png)

Six ships explode 30 m from the player in the New York Badlands: four lights (left), eight lights (centre) and the difference (right).

Guide: [Effect light lifetime (CB-055) and light selection per object](architecture/object-lights-and-beam-lights.md).

### Spotlight falloff in base interiors

**Original.** Some Thorn spotlights use the same angle for the fully lit inner cone and the outer edge. On modern Windows this can leave the underside of a ship brightly lit and cast sharp black bands across faces. Both are visible when Trent first meets Orillion on the Osiris.

**Decomp.** The client divides the inner angle of every spotlight by 1.75, following [BC46's lighting fix for Freelancer: HD Edition](https://github.com/FLHDE/fl-lighting-bug-fix). Light fades towards the original outer edge. Spotlights with separate inner and outer angles get the narrower inner cone too, as in the mod. In the Manhattan bar and on the landing pads of Manhattan and New London this changes no visible pixel.

Guide: [Thorn cutscenes in space, Act_CallThorn and script camera events](architecture/thorn-scenes.md#spotlight-cones-of-light-entities).

## Optional settings

The default of these settings is the original behaviour.

### Background audio

The original mutes the game when another window has focus. The decomp keeps this default. `[Sound] inactive_volume` in `decomp_extended.ini` sets the volume for that case: `0.5` halves the signal level, `1` keeps full volume and `0` mutes. Returning to the game restores the normal mix.

An explicit `inactive_volume` overrides `[Sound] mute_when_inactive`. Without `inactive_volume`, `mute_when_inactive = false` keeps full volume. Single-player pause and rendering settings are independent of volume.

## Optional fixes

Five of the six `[Fixes]` keys are off by default, so these bugs behave as in the original. `ammo_per_barrel` is on by default, as in Freelancer: HD Edition. [Retained bugs](retail_bugs_kept.md#optional-gameplay-and-visual-fixes) describes the effect of each fix on gameplay and artwork. The [bug list](retail_bugs_fixed.md#fix-settings) marks the fixes that are always active with a dash.

| Key | Original Freelancer | When enabled |
|---|---|---|
| `nebula_shell_untinted` | If a nebula has no tint for the boundary around a clear area, the boundary is usually invisible. | Draws the boundary without a tint. Faint clouds appear in five stock nebulas in Ku02 and Ku04. |
| `nebula_cloud_dest_blend` | Clouds whose puff texture has no alpha channel blend with the destination factor the previous draw left. | Blends them as the source plus the destination times the inverse source colour. No stock nebula or ring changes: all five stock cloud textures have an alpha channel. The switch affects modded clouds only. |
| `npc_loot_scan_skips_unwanted` | An NPC stops searching at the first crate it cannot or does not want to collect. | The NPC checks the remaining crates too. |
| `npc_attack_candidate_check` | In multiplayer, skipping a player who already has enough attackers can leave the next player exempt from the same check. | Applies the limit to that player too. |
| `turret_aim_wraparound` | As a target crosses behind a turret, the game can count the turret as aligned while it is still turning. | Checks the angle across that boundary correctly. |
| `ammo_per_barrel` | A multi-barrel launcher consumes one round for the whole volley. | Each projectile costs one round. |

## Windows compatibility

These changes are always active. Each replaces behaviour of the original that fails or degrades on current Windows.

### freelancer.exe, FLServer.exe: DPI-aware manifest

The original executables declare no DPI awareness, so above 100% desktop scaling Windows can stretch their picture, report a smaller desktop and scale the cursor coordinates. The game's resolution list may then omit the actual desktop mode.

Both decomp executables declare system DPI awareness, so Windows gives the game and server windows the actual desktop resolution (`<Manifest><EnableDpiAwareness>true` in `src/Freelancer/Freelancer.vcxproj` and `src/FLServer/FLServer.vcxproj`).

### Frame limiter and 1 ms timer resolution

At 200 fps the client has 5 ms per frame. If it finishes early, the original frame limiter (`FUN_0042d770`) calls `Sleep(1)` between time checks. With the default Windows timer interval, that call can take about 15.6 ms. Even with vsync off the game can end up at 60 fps or less.

By default `TickFrameTimer` (`src/Freelancer/Client/Core/FrameTimer.cpp`) checks the time without sleeping, which keeps one processor core busy. With `[Graphics] frame_cap_sleep = true` it calls `timeBeginPeriod(1)` before its first sleep, so each sleep typically takes 1 to 2 ms. The finer timer resolution lasts until the process exits.

### DALib: IPv6 host enumeration answers dropped

DirectPlay 8.1 answers a host enumeration with IPv4 addresses only. Current DirectPlay can also answer with IPv6 addresses, even when the client enumerates an IPv4 broadcast address. The original client parses the address as IPv4, so a link-local `fe80::` address without a scope ID fails the lookup and the client does not connect.

`CDPClient::HandleClientMsg` in `src/Engine/DALib/DPClient.cpp` discards `DPN_MSGID_ENUM_HOSTS_RESPONSE` replies whose hostname contains `:`, so the client can use the same host's IPv4 reply on retry.

The original `EnumerateHosts` (`.text:065c2870`) calls `IDirectPlay8Client::EnumHosts` without a hostname and queues every reply. `CLoginMgr` (`005acea9..005acf78`) parses the hostname with `inet_addr`. `CRemoteServerImpl::Connect` then builds `x-directplay:/hostname=<host>;port=<n>`.

### freelancer.exe: large address aware

The original client has 2 GB of address space, which mods with large textures and models can exhaust. On 64-bit Windows the decomp client can use 4 GB. `src/Freelancer/Freelancer.vcxproj` sets `<LargeAddressAware>true` (`/LARGEADDRESSAWARE`). FLServer.exe is unchanged.

### FLServer: IRichEditOle reference across OnDestroy

With MFC 14 and msftedit, closing the server window in the original call order uses a freed object. `src/FLServer/FLServerView.cpp` keeps the original call order and holds one extra reference (`AddRef`) until the query completes.

The original `CFLServerView::OnDestroy` (`.text:0040e170`) calls `CRichEditView::OnDestroy`, which releases `m_lpRichEditOle` but leaves the pointer set, before `m_pDocument->GetInPlaceActiveItem(this)` (vtbl+0xb8). With MFC42 and riched20 the control holds its own reference and the query returns NULL. With MFC 14 and msftedit the release drops the last reference, so the query calls `IRichEditOle::GetObject` through a freed vtable.

### SoundManager / SoundStreamer: Fraunhofer ACM (decode only) (SOUND-ACM-DECODE-ONLY)

The original looks for the ACM driver by the exact name `Fraunhofer IIS MPEG Layer-3 Codec (advanced)` (`SoundManager.dll` `LAB_06ee8c60`, `SoundStreamer.dll` `LAB_06ef3f10`). Current Windows names the driver `Fraunhofer IIS MPEG Layer-3 Codec (decode only)`, so the original finds no driver with that name. It then passes a null driver to ACM, which selects an installed decoder.

The decomp's SoundManager and SoundStreamer select the first driver with either name (`AcmDriverSearchCallback` in `src/include/SoundManager/AcmMp3Driver.h`) and decode the files through ACM. When no driver has either name, both pass a null driver to ACM, as the original does. The result differs from the original only when a second MP3 ACM codec is installed: the original uses the decoder ACM ranks first, the decomp the Fraunhofer driver.

### movie.dll: no authorizer for the Windows Media reader

The original sets a service provider (`IServiceProvider`) as the site of its movie graph. When the WM ASF Reader asks it for the service `IID_IWMReader`, it returns an `IWMAuthorizer` with four certificates, whose `GetSharedData` decrypts and re-encrypts a key with ElGamal on a 160-bit elliptic curve. Windows Media used this exchange to authorize readers of protected content.

The decomp's graph has no site, so the reader cannot ask for the authorizer. Measured on Windows 11 (build 26300): the reader asks the original's provider for the service three times per movie but never calls `GetCertCount`, `GetCert` or `GetSharedData`, and with every request refused the three intro movies play to their end with the picture shown.

**Source.** movie.dll (`MoviePlayer::BuildGraph` in `src/Engine/Movie/MoviePlayer.cpp`).

### movie.dll: no early crash filter

The original movie.dll links its own copy of the Visual C++ 6 C runtime. When the DLL loads, before `WinMain` of freelancer.exe runs, that runtime installs a process-wide unhandled exception filter. An unhandled C++ exception then shows the message box "Microsoft Visual C++ Runtime Library", "abnormal program termination" and ends the process with exit code 3, until `WinMain` installs the client's crash filter; other exceptions go to the filter installed before it. The runtime also creates a private heap, a TLS slot and an exit table at load, and the load fails when one of them cannot be created.

The decomp's movie.dll uses the current C runtime and installs no filter. An unhandled exception before the client's crash filter, or one in a run without that filter, goes to Windows Error Reporting.

**Source.** movie.dll (`src/Engine/Movie/`).

## Testing and logging

These changes affect log files and test setups. Gameplay is unchanged.

### Source locations and nicknames in logs

The original log messages often give a path on the developer's PC and a numeric ID. In the decomp, source locations point to the file and line in the build you ran. The server log and `FLSpew.txt` include known nicknames alongside IDs, for example `3197728322 (Li01_08)` for Newark Station. Unknown IDs and IDs shared by different nicknames stay numeric.

For obsolete `zoom_in` and `zoom_out` keys in a room's `[Hotspot]` section, the error message names the INI file. The original prints bytes from the `INIReader::GetName` function as text.

### Repeated messages and fallback warnings

The original client writes every occurrence to `FLSpew.txt`. The decomp prints the first message or pair and counts consecutive repeats. Errors and fatal messages always appear in full. Set `spew_collapse_repeats = false` under `[Log]` in `decomp_extended.ini` to see each occurrence.

Two warnings from the original are off by default. To find bases that fall back to their default room, enable `warn_missing_start_location` for single player. To find loadouts that specify a hardpoint for internal equipment, enable `warn_internal_on_hardpoint`.

Dockable Liberty battleships use a ship loadout that includes an engine. The original ignores the engine and warns that it cannot equip it. The decomp skips engines on stationary objects without a warning. Other unsupported items still produce a warning that names the object and the item.

The original can report a missing MP3 codec even when another decoder works. The decomp reports the file name if the sound fails to load.

### Multiple clients on one machine

`[Developer] allow_multiple_instances = true` in `bin/freelancer.ini` lets several clients run on one machine, for multiplayer tests. The key is commented out by default ([developer switches](developer_switches.md)).

The original `WinMain` (`FUN_005b2f50`) calls `CreateMutexA(NULL, FALSE, "FreelancerClient")` (`.text:005b2f87..005b2fac`). A null handle or `ERROR_ALREADY_EXISTS` (0xb7) makes it return 1 at `LAB_005b3385`.

The decomp creates the mutex at the same point. Before deciding whether to exit, it switches to the executable's directory so `ClientAllowsMultipleInstances` can read the local INI file. If the key is missing or false, a second client closes its mutex handle and exits as the original does. See `src/Freelancer/Client/Core/Main.cpp`.

### Server log entries for string pool exhaustion

On the first overflow of the string pool in a process, the decomp logs one additional line with the string and byte counts of game data and of clients, followed by up to three clients by bytes used:

`StringCache full: game data <bytes> bytes in <n> strings, clients <bytes> bytes in <n> strings; most from client <id>: <bytes> bytes in <n> strings`

The original `StringAlloc` (Common `06333ca0`) copies new names into a shared pool of 0x180000 bytes. Once full, each failed call logs `StringCache overflow! (1536 KB)` and returns the shared empty string (`06333dc5` for interned names, `06333d02` for temporary names). The message gives no indication of the source.

`CRemoteClientProxy::OnReceive` (`src/Network/RemoteClient/Transport.cpp`) calls `StringCacheSetSource` with the connection ID (1 to 128) while processing a message, then restores 0. Source 0 includes game data, single player and the client process. The source is thread-local, so activity on the FLServer window thread never counts against a client.

`src/Game/Common/Text/StringCache.cpp` keeps the original pool, allocation results and overflow messages. See [network input checks](network_hardening.md) for the effect of client-supplied names.

## Uninitialised data and error handling

These changes are always active. With valid data and normal calls the results are the same as in the original.

### All modules: guards against faults the original also has

The decomp checks about 300 places where invalid data or an unexpected state can cause a crash, corrupt memory or leave the result undefined. About 100 correspond to [community crash reports](crash_offsets.md).

- **Missing data or memory.** After a null pointer, failed lookup or failed allocation, the function skips the item or returns its usual failure result. For invalid files, saves or packets, the log identifies the file, section or ID where available.
- **Buffer limits.** Copies and formatted output stop at the buffer boundary. Lists ignore excess entries. The binary INI reader allows 0x1000 characters for joined parameters and 0x2000 bytes for a line. The log allows 0x400 bytes for a comment. The original limit of all three is 0x100. Common.dll's `FdumpHook` uses bounded `_vsnprintf`, and `ParseGUID` skips an unused copy of the string tail.
- **Invalid indices and stalled loops.** The code clamps a count or index, reports a failed lookup or stops a loop that makes no progress. For example, an encounter formation without an `arrival` entry enables every slot, including unused slot zero. If all real placements fail, `PlaceSpawnFormation` in Content.dll returns failure, where the original can keep drawing slot zero forever.
- **Object lifetime.** Error paths release their allocations. A freed block is neither read nor freed again.
- **Missing return values.** Empty interface slots and functions with unset results return fixed values. For example, Server.dll's `pub::Reputation::GetAttitude` and `SetAttitude` return -3 for an unknown second vibe. The original can return a leftover address or the bits of a float.

Guards of this kind, one row per fix:

| Module, function | Bug in the original | Decomp |
|---|---|---|
| freelancer.exe, `MiscUtilAppendRepInstanceName` | A `%R` name near the end of a formatted text is written past the buffer. | The name is cut at the end of the buffer. |
| RemoteClient.dll, RemoteServer.dll, `RPCServerPutWideText` | A character name or description that does not fit the 0x2800-byte stack buffer of CHARACTERINFO is written past it. | The encode fails before the copy, and the packet is encoded into the larger heap buffer. |
| Common.dll, `SetpointProperties::SetSegment` | A setpoint name of 16 or more characters in a .thn file overruns a 16-byte buffer. | The name is cut to 15 characters, with a warning. |
| dacom.dll, the INI parser (`INIDatabase::Parse`) | A key before the first section header dereferences a null section; malformed lines (a stray `]` or `=`, an unclosed section name, a value that does not end at the line end) hit a debug break, which ends the process when no debugger is attached. | The key is skipped and each case writes an FDUMP warning naming the file; the parse goes on or stops as the original's does after its break. |
| freelancer.exe, `FontIDFormat` | A font face name of more than about 50 characters overruns a 64-byte stack buffer. | The font ID is cut at 63 characters, the length it keeps anyway. |
| Server.dll, new character from the template | An unknown loadout in the new-character package crashes the server. | The character gets no equipment, with a warning. |
| Server.dll, `pub::AI::UpdateFormationState` | A formation with more than 16 followers reads unwritten stack slots as objects. | Only the first 16 followers are sent the formation. |
| Common.dll, `ICRSplineSegment::GetTFromPoint` | A spline whose second and third points are equal makes the search loop forever. | The search stops at the start point. |
| Content.dll, `LoadFactionGoods` | A `MarketGood` line before a known `faction` line crashes the server. | The line is left out, with an error. |
| freelancer.exe, the system switch | A jump into a system missing from the client's data crashes the client. | The client leaves space as on a lost connection, with an error. |
| freelancer.exe, `JumpGateEffect` | A gate whose jump effect is missing from the jump effect INI crashes the client. | The gate has no ring effects. |
| freelancer.exe, `CCliEquipLight::Init` | Effect shapes without `shine` crash the client at the first light. | The light has no flare. |
| freelancer.exe, ship dealer and base infocard | A ship package whose hull good or ship archetype is missing crashes the client. | The dealer row stays empty and cannot be selected, and the infocard leaves the ship out, with a warning. |
| freelancer.exe, `CHUD_Maneuvers` | A `hud.ini` with fewer than four `maneuver` lines reads past the list. | Unavailable empty buttons fill the panel, with a warning. |
| freelancer.exe, `EnsureUserKeyMapPath` | A user data path of more than about 244 characters overruns the path buffer. | The user key map is neither read nor written, with an error. |
| Content.dll, `BreakFormationAtDock` | A formation member that is neither in the system nor a player's ship crashes the server. | The member stays in the formation, with a warning. |
| freelancer.exe, `CNNNavMap::BuildSystemItems` | The nav map crashes without a current system. | The map shows no system objects. |
| Server.dll, `pub::Player::AddCargo`, `RemoveCargo`, `ForceLand` | A call for a ship in a jump crashes the server. | The call fails, with a warning. |
| Common.dll, `pub::StateGraph::GetStateGraph` | The id -1 of a missing state graph reads before the array. | The id -1 gives -1. |
| Common.dll, the universe loader | A zone's mesh handle is released twice at load, and the zone keeps the released handle. | The zone in the zone map keeps the handle. |
| Content.dll, `CMissionObject::LoadRandEncsSave` | An unknown `encounter_type` for `RandomMission` in a save leaves the encounter parameters null and crashes the loader. | The loader warns and skips that value. It also terminates long nicknames without matching a shorter name. |
| Content.dll, `Trigger::Load` | A second `Cnd_` line in a `[Trigger]` leaks the first condition and keeps its messages, which the second condition then reads as its own. | The second condition replaces the first, with a warning. |
| RemoteClient.dll, RemoteServer.dll, `CPopUpDialogPacket::Encode` | A pop-up whose title is longer than its text sends bytes read past the text block. | Zero bytes are sent in their place. The packet layout is unchanged. |
| freelancer.exe, loading a game | A failed reconnect or character selection leaves the client running a destroyed state. | The client returns to the main menu. |
| freelancer.exe, `IsClientLocationRoomLoaded` | A script whose `relocate_player` names a room the client does not know (mod data, another server) crashes the client when the script ends. | The room change is refused with an error, and the player stays in the room. |
| freelancer.exe, `CNavBar::SetINIValue` | A `navbar.ini` value of 128 or more characters overruns its 128-byte buffer. | The buffer holds the whole value. |
| freelancer.exe, `CNavBar::LayoutRoomButtons` | In a room without room buttons, part of a float table is passed as the mesh name of the maneuver frame. | The frame gets no mesh. The original's name loads nothing either. |
| freelancer.exe, `CFontImp::Init` | The font ID is formatted with `%s,%d` and no number, so it ends in a value read from the stack. | The ID is the face name. Nothing reads it. |
| freelancer.exe, `ScreenQuadResetDrawBatchCache` | With the default material key current, the batch cache keeps a pointer into the cleared map. | The pointer is cleared. |
| Server.dll, `pub::Player::ForceLand` | A player id that is not connected reads a player slot that does not exist. | The call returns the not-found result. |
| FLServer.exe, `CMainFrame::OnTimer` | RemoteClient.dll can report more clients than the 16 the server counted, for example while clients leave and join, and the entries past 16 overwrite the memory after the array. | The arrays hold the 128 clients RemoteClient.dll can report. The bandwidth log keeps its 16 columns. |
| RP9.dll, `ConvSeqGeneric`, `ConvIndexedGeneric` | A mesh whose vertex format declares more than two texture coordinate sets is read past the vertex source record. rp8.dll also writes past stack arrays. | Only the record's two sets are read. Further destination sets keep their bytes. |
| Common.dll, `PhyArch::Part` copy and assignment | A copied part shares the collision surface, and an assignment from a part without one keeps the freed surface, so the surface is freed twice. | Each part owns its copy of the surface. |
| Common.dll, `NewsBroadcastProperties` and `ScriptBehavior` copy constructors | The copy shares the logo texture name or the script strings, which both records free. | The copy owns its strings. |
| Common.dll, `FormationLeaderState::RequestRelease` | A release after the owner's ship is gone calls through a null pointer. | Nothing is requested, and the result is 0. |
| Common.dll, golem controller creation | Out of memory, the missing controller is used. | The part gets no golem. |
| Server.dll, `Server_RdlAppend` | Out of memory, a chat text node is written through a null pointer. | The node is left out. |
| Server.dll, `Server_VibeID_Alloc` and Content.dll, `CSystemInfo::RemoveMissionObject` | With all 4096 reputation IDs in use and zero allocated last, the search never ends. Removing a mission object without an ID can throw. | The search returns `NO_VIBE_ID` after one pass. Mission object cleanup skips that ID. |
| Server.dll, `PlayerData::ApplySavedCharacter` and `Teardown` | Replacing a character or closing a session frees the reputation record but leaves its ID reserved. | Both paths free the record and its ID. |
| EngBase.dll, `MixerWalkPlayback` | A mixer list of more than 256 nodes is written past the 256-entry evaluation stack. | The stack holds every node of the list. |
| EngBase.dll, `CMixerOverlay` | A blend on a detached joint can copy an uninitialised number of floats into a seven-float array. | An overlay without a joint copies no parameters. |
| EngBase.dll, `CTypedChannel::Collect` | A tick that crosses more than 64 event keys can overrun the key buffer. Before the first timestamp, the frame lookup can use time values as indices. A looping clip with no duration can recurse indefinitely. | Playback sends the first 64 keys, limits the scan to the frame array and stops a loop that cannot advance. |
| EngBase.dll, `CChannelArchetypeObject::Load` | A short read can leave a track owning the shared frame buffer. Missing frames and failed allocations can lead to invalid reads or writes during unpacking or playback. | The track skips a failed channel. The loader checks both frame sizes and keeps the shared buffer separate from the channel. |
| EngBase.dll, `CChannelArchetypeObject::DecompressFrames` | A channel whose packed frame flags are inconsistent keeps its frames in the shared unpack buffer; releasing the channel frees that buffer, which is later reused and freed again. | The channel keeps a copy of its packed frames in a block of its own. |
| EngBase.dll, `IChannel::CreateTyped` | After the report of an unknown channel type, the caller's channel owner is used and freed as a channel. | The call fails with -1 after the report. |
| EngBase.dll, `AnimPlayback::CloneTypedChannels` | An animation track whose map is neither a joint nor an object map, whose `Channel` node fails to load, or whose channel type is unknown crashes `IAnimation2::PlayScript`. | The track gets no playback channel and is reported as not mapped. |
| EngBase.dll, `IAnimation2::GetNamedDuration`, `GetScriptDuration` | The duration of an animation that has no loaded channel is read through a null pointer. | The duration is -1. |
| Deformable2.dll, `CEyeMaterialImpl::LoadFromFileSystem` | A short read leaks the text buffer. Text without a terminator can be read past the node. | The material frees the buffer and keeps the previous value. |
| Deformable2.dll, `CEyeMaterialImpl::SaveProperties` | Saving a cleared texture name reads a null string. | The material writes its default `(None)` marker. |
| Deformable2.dll, `CMeshArchetype::LoadFaceGroups`, `LoadGeometry` | A `.dfm` index or UV node whose size is not a whole number of entries is read past the end of its buffer. | Only whole entries are read. |
| Deformable2.dll, `CMeshArchetype::LoadFaceGroups` | A `.dfm` face group without index nodes, or with a strip of fewer than three indices, crashes the load. | The group has no triangles. |
| Deformable2.dll, `CMeshArchetype::LoadTables` | A `.dfm` bone id at or above the number of bones bound for the part writes past the per-bone vertex lists. | The vertex is not listed under that bone. |
| Deformable2.dll, `CMeshArchetype::LoadFaceGroups` | A negative face group count in a `.dfm` file crashes the load. | The mesh has no face groups. |
| RendComp.dll, `TriMeshReadLeaf` | A .3db TriMesh leaf whose size is not a whole number of elements is read past the end of its buffer; a "Points" leaf that fails to read leaves its freed buffer as the position stream, which is freed again. | Only whole elements are read; a pool that fails to read hands out no buffer. |
| RendComp.dll, `TriMeshGroup::ConvertStripToList` | With `[TriMesh] Tristrips = 0`, a .3db strip of fewer than two indices makes the triangle count wrap around, and the client crashes on the list allocation. | The strip becomes an empty triangle list. |
| RendComp.dll, `VMeshDataLoad`, `CFVMeshWire::CreateArchetype` | A `VMeshData` or `VWireData` leaf shorter than its header, or than the facegroups, indices and vertices its header counts, is read past the end of its buffer. | The leaf is refused with the error of a failed read, and the mesh or wireframe is not loaded. No stock leaf is refused. |
| RendComp.dll, `CFVMeshPartMesh::GetFaceGroupIndices`, `CFVMeshPartRenderable::CopyIndices` | Both readers assume every preceding facegroup contains one triangle. They can return triangles from a different group or part. | Both start at the part's `IndexStart`. The group reader skips the actual index counts of the preceding groups in the part. Both reject reads outside the index data. |
| rpclocal.dll, `DeliverCreateNewCharacter` | A new character name of more than 23 characters, which the packet can carry, is written past the name of the create-character record and past the record. | The name is cut to 23 characters. |
| Thorn.dll, `CV_CRSplinePath` and `CV_CROrientationSplinePath`, `Save` | A point text longer than `EstimateSize` predicts (points around 1e15, some closed paths) is written past the caller's buffer. | The text stops at the end of the buffer, and the save fails as when the text fills the buffer. |
| Thorn.dll, `IParamCurve::WrapEvaluate` | A period of 0, or the time `INT_MIN` with period -1, ends with an integer division fault. | Period 0 evaluates the curve at time 0, and period -1 at time -0. |
| Thorn.dll, the Hermite curves' evaluation | A NaN time reads past the end of the knot array. | The knot pair stops at the last knot. |
| Thorn.dll, `IParamCurve::AddKey`, `ReplaceKey` | A key with a NaN time is accepted; the evaluation then reads past the knot array, and the curve's values depend on memory contents. | A NaN time is refused like a time outside 0..1. A curve's keys are ordered with a stable sort; keys with a NaN time cannot occur. |
| Thorn.dll, `ICRSpline::SetClosed` of a spline path | On a path that has no points yet, the rebuild of the sample tables writes the first time entries of an empty table and faults. | The rebuild does nothing on a path without points; the closed flag is stored. |
| Thorn.dll, the Lua loader's `START_IK` event (`ForeachEvent`) | An `ik` props table without `end_effector` or `target_part` passes a null string to the string copy, which takes its length and faults. | A missing name stays null in the event record. |
| Thorn.dll, `IMotionPath::GetTransformAt`, `GetOrientationAt` of `CV_CROrientationSplinePath` | On an open path with one point the call succeeds with a rotation or quaternion from stack memory it never wrote. | The call fails and leaves the rotation or quaternion as the caller had it. |
| Thorn.dll, `SET_CAMERA` and `CAMERA_PROP_ANIM` events | An event whose camera is an entity of another kind gives the monitor camera values of zero. A `SET_CAMERA` event whose monitor is an entity of another kind links it and the camera to each other, and the link walks call each other until the stack overflows. | An event that names an entity which is neither a camera nor a monitor does nothing. |
| Deformable2.dll, `CMeshArchetype::LoadFaceGroups` | A `.dfm` mesh with `Group` nodes but a missing or zero face group count writes its first group past the end of the face group array. | The mesh has no face groups. |
| Deformable2.dll, `CIkEvent::Apply` and `SolveChain` | Reading a loose joint can write seven floats into a four-float quaternion. | IK reads into a seven-float buffer and uses the first four values. |
| Deformable2.dll, `CIkEvent::SolveChain` (the original's sphere-axis solver) | With a position target, the last link of a sphere-axis aim reads the joint id one past the joint array and asks the engine for its bone; an id without a parent bone crashes. | The last link's arm is zero, as in the solver without a sphere axis. |
| Deformable2.dll, `CIkEvent::SolveChain` | A locked first joint of an aim chain takes an uninitialised rotation step, and its Jacobian terms are written into the cells in front of the Jacobian. | The joint takes no step and adds no terms. |
| Deformable2.dll, `CIkEvent::StepJoints` | A position-only aim without a sphere axis measures its trial step against an end position an earlier solve left behind (or zero). | The trial end position is computed from the chain. |
| Deformable2.dll, `CIkEvent::HasLeftMixer` | A stopped aim whose end part is its root part, so that its chain has no joints, reads the first channel key past the end of an empty array. | An event without joints has left the mixer. |
| Deformable2.dll, `CDeformInstance::LoadPart` | A part name without an extension has no dot for the LOD digit to replace. A long stem can leave the skeleton name unterminated. | Append the digit to the stem and allow room for the skeleton prefix. Reject missing names and stems of MAX_PATH characters or more. |
| Deformable2.dll, `CDeformInstance::LoadPart` | Skipping a mesh or failing to load one can advance past the last LOD fraction. | Require a table for the LOD entries and stop at the last complete fraction read. |
| Deformable2.dll, `FLODHolder::AttachSkeleton` | A skeleton without bones leaves no root slot for drawing or teardown. | The part fails to load. |
| Deformable2.dll, `CDeformInstance::GetMeshStats` | A part that uses a VMesh library reads the DFM vertex, skinning and eye counters past the end of the wrapper. | Only DFM meshes contribute to these counters. |
| Deformable2.dll, `CVmeshWrapper::GetBoundSphere`, `CDeformInstance::DrawParts` | `CVmeshWrapper` inherits a bound sphere query that fails without writing, and `DrawParts` ignores the failure, seeding the radius from the `ICamera` pointer and reusing any earlier part's sphere. | `CVmeshWrapper::GetBoundSphere` reads `Center` and `Radius` from `IVMeshPart::GetRef`, and `DrawParts` uses fresh per-part outputs and treats a part without a bound sphere as `SPHERE_STRADDLING`. |
| Deformable2.dll, `CDeformInstance::ConnectParts`, `LoadPart` | A character part whose file cannot be opened, whose skeleton cannot be loaded or that has no meshes leaves the part without a LOD holder; `Create` then crashes on it, and the part's holder is never released. | `Create` fails for the whole character with an error line that names the file. The bone instances of the parts loaded so far are destroyed (unparented bones, then the root) before their holders are released. |
| alchemy.dll, `CFLBeamAppearance::SpawnParticle` | An `FLBeamAppearance.poolSize` of 0 in the Alchemy INI crashes the first beam spawn. | The spawn is dropped. |
| imeui.dll, `OnComposition` | An IMM error result (negative) is used as an index, and a composition that fills the 256-byte attribute array gets its terminator written one byte past the end. | An error gives an empty string and no attributes; a full array loses its last byte to the terminator. |
| freelancer.exe, `StarSysEnter` | Entering a system id the universe does not have logs "Player trying to ENTER invalid system" and then crashes reading the null system's file name. | The function returns after the error; the client stays without a system. |
| freelancer.exe, `StarSysLoadINI` | When the light heap cannot allocate a `[LightSource]` of a system file, the client calls `Load` on the null light and crashes. | The light is left out with an error in the log. |
| freelancer.exe, `CTexturePanels::Load` | A planet ring (`ring =` of a solar) whose zone the system does not have crashes the client on the null zone before the "planet ring must have zone" error is reached. | The error is logged and the ring stays invisible: `CTexturePanels::Update` returns while the zone is missing. |
| freelancer.exe, `CliDynamicAsteroid::ParseINI`, `Update` | An asteroid field's `[DynamicAsteroids]` section whose `asteroid` archetype is missing or has no mesh crashes the client when it loads or draws the field. | The field places no dynamic asteroids. |
| freelancer.exe, `CLoginMgr::SetSelectCharacterName` | A freelancer.ini `[Login] char` of more than 23 characters is written past the login manager's 24-character buffer. | The name is cut at 23 characters. |
| freelancer.exe, `LoginHistory::Load`, `Save` | A login history value in the registry (`MP\Logins\Login<n>`) of 0x400 or more characters, or one stored without a terminator, is decoded past the 0x400-character buffer; an account or password of more than 255 characters is written past the 0x400-byte hex buffer when the history is saved. | A value of 0x400 or more characters is not read, the value read gets a terminator, and a saved text is cut at 255 characters. |
| freelancer.exe, `ChangeClientLocation`, `GetClientCurrentLocationRuntime`, `GetClientRoomCamera`, `EnsureRoomRuntime` | Entering a location that is no room of a base ini file, or a room whose base is missing, reads through the null result of the room or base lookup and crashes the client. | Entering such a location stops the game with a fatal error that names it; the two getters answer none for an unknown room, and a room whose base is missing is loaded. |
| freelancer.exe, `AllocBatchNode` (screen quads) | When the allocation of a new batch of screen quads (2D icons, flares, text backgrounds) fails, the client writes through the null node and crashes. | The game stops with an out-of-memory fatal error. |
| freelancer.exe, `CGateTunnel::Update` | A jump tunnel whose object is not a ship calls through a null pointer to move the object along the tunnel. | Only a ship is moved. |
| Common.dll, `PhySys::DestroyPhantom` | A phantom created without a listener corrupts the listener list of its controller when it is destroyed. | The listener list is left as it is. |
| Common.dll, `PhySys::DetachPhantom` | A second detach of the same phantom frees the head of its owner's phantom list. | The owner's list is left as it is. |
| ReadFile.dll, `MapFileView` of the DOS and UTF file systems | A mapping token the file system does not know (the DOS file system answers a failed `CreateMapping` with 0, which callers pass on) gives the view address -1; callers test the view only for 0 and read from that address. | The call returns 0, the failure value of every other error. |
| freelancer.exe, `CNNNavMap::BuildTerrainPatches` | A system with more than 46 shown sphere or ellipsoid terrain zones, or whose terrain zones change texture more than 15 times in their order, overruns the nav map's terrain buffers. | The remaining zones get no terrain on the map. |
| freelancer.exe, `CWireStaticControl::ShowToolTip` | The tool tip of a wire static control passes an uninitialised field as its key command id, so the tip can name a key binding chosen by whatever the allocation held. | The field starts at 0: the tip names no key. |
| freelancer.exe, `CWinControl::LoadINI` | A section name of 256 or more characters in a control's INI file overruns a 256-byte stack buffer. | The name is cut at 255 characters. The control keeps at most 31 of them anyway. |
| freelancer.exe, `HUDDispatchCommand` | More than 32 event handlers registered for one command are written past a 32-entry stack array. | Only the first 32 handlers in registration order are collected; the newest of them is called first. |
| RendComp.dll, `CSphereAnim::Draw` | A sphere mesh (.sph) without a `Sides` leaf has no material slots, and drawing it reads the first slot of the empty list. | The sphere is not drawn. Every stock sphere has `Sides`. |
| RendComp.dll, `CSphereAnim::Draw` | A camera at the exact centre of a planet or sun (or a position that is not a number) faces none of the six faces, and the draw reads the corner list before the first face. | The sphere is not drawn in that frame. |
| rpclocal.dll, `IServerImpl::Startup` | A module path of 260 or more characters is copied into the 260-character path buffer without a terminator, and the client proxy's startup reads past the buffer. | The path is cut to 259 characters and terminated. |
| rpclocal.dll, `IServerImpl::Update` | An update of the single player server before `Connect` or after `Shutdown` reads its packets through a null connection. | The update does nothing. |
| rpclocal.dll, `DeliverSetReputation` | A display name of more than 23 characters is written past the 24-character name of the reputation record. | The name is cut to 23 characters. |
| rpclocal.dll, `DeliverSetGroupFeelings` | A group name of more than 15 characters is written past the 16-byte name of the group feelings record. | The name is cut to 15 characters. |
| rpclocal.dll, `CClientSaveGamePacket` | When the description copy of a SAVEGAME packet cannot be allocated (memory exhausted), the released packet frees its uninitialised description pointer. | The packet constructor sets the description to null. |
| rpclocal.dll, the packet senders and receivers | When memory runs out, a list element or a copied block is left out, or the whole packet is dropped, and the client or Server.dll goes on with a shorter list or without the call. | A failed allocation throws, and the program ends with the crash report. |
| rpclocal.dll, RemoteClient.dll and RemoteServer.dll, packet creation | The packet factory returns error 5 when it cannot allocate a packet. | The allocation throws and the affected game or server stops. A failed allocation while decoding a field still returns error 5. |
| IMEUI.dll, `LoadAppearanceString` | `LoadStringW` gets a capacity of 2048 for a buffer of 1024 wide characters. A long appearance string overruns it. | The call gets the capacity in wide characters. |
| IMEUI.dll, `Caret::UpdateCaret` | A visible caret updated before `SetBlink` reads an uninitialised flag. | Blinking starts off. |
| XImage.dll, registration of the big image factory | A failed allocation passes a null factory to the component manager and calls `Release` on it. | The factory stays unregistered. |
| SoundManager.dll, `CreateArchetypePcm`, `CreateArchetypeFromSource`, `CreateArchetypeFromWav` | On allocation failure the loader fills or releases a null archetype. | It logs the failure and returns `NO_ARCHETYPE_ID`. |
| Common.dll, `CRemotePhysicsSimulation` | Before `SetLogging`, `Tracef` and copies of the simulation read an uninitialised flag. | Logging starts off. |
| Common.dll, `CostumeDescriptions::LoadCostumes` | A nickname of 1024 bytes or more overruns the buffer for warning messages. | Warnings use the first 1023 bytes. The full name determines the costume ID. |
| Common.dll, `CShieldGeneratorArchetype::GetHPTypeByIndex` | Index 34 reads the munition beam index after the 34 default shield hardpoint types. | It returns `HP_TYPE_NONE` like other invalid indices. |
| Alchemy.dll, `CFXMeshAppearance::GetBoundingSphere` | With no particles the node transform reads a centre that no particle supplied. | The call returns `GR_GENERIC` without changing the sphere. |
| freelancer.exe, `CHUD_ContactList` | A player object that is not a ship causes a null read during the scanner or group lookup. A large object that is not a solar causes a null read of its ID. | The list uses the default radar range, shows no group membership and skips non-solars in the large solar list. |
| freelancer.exe, `CNNTrade` | A trade target that no longer has a ship causes a null read of its archetype or remaining cargo space. | The target details and cargo display skip the missing ship. |
| freelancer.exe, `CNNInventory::ResyncWithPlayerLoadout` | Equipment changes can trigger a hardpoint search through a missing ship view. | The inventory skips each search whose view is missing. |
| freelancer.exe, `CharacterLODSet::BuildDeformable` and `CreateCharacterObject` | A failed body load leaves the character without a usable LOD table or root bone. | The client releases the material references, logs the failed load and skips the character. |
| freelancer.exe, `CLoginMgr::OnAddHost` | The address of a server can overflow the 128-byte buffer used for IPv4 conversion. A failed hostname lookup can leave the name uninitialised. | The client keeps the full name and treats an oversized address as nonnumeric. A missing name stays empty. |
| freelancer.exe, `CChatControl::FillPrivate` | The player list places the other players behind the whole group. A group member that is missing in the name table leaves a gap, which is sorted and shown through a null name. | The list is built from the players that have a name. |
| freelancer.exe, `BestPathSetObjectives` | A server can send any number of objectives, but the nav map has 99 markers. The hundredth is written past the array. | The client keeps the first 99 and logs the mission. |
| freelancer.exe, `CNNNavMap::DrawRouteLines` and `CNNNavMap::DrawTradeLanes` | A shape that `NavMapTextures.ini` leaves out crashes the nav map. | The route or the frame of the trade lanes is not drawn. The log names the shape. |
| freelancer.exe, `NNHelpAppendBaseGoods` | The infocard of a base that has no `file` in `universe.ini` reads its market through a null pointer. | The infocard has no lists of goods. |
| freelancer.exe, `CNNNews::BuildTicker` | With a font whose characters have no width, the loop that moves the news ticker does not end. | The ticker stays empty. The log names the text style. |
| freelancer.exe, mission log, abort question, objective list, equipment stats and `CNNError::RunModalMessage` | Long texts are joined without a check of the buffer. `RunModalMessage` leaves a text of 1024 or more characters without a terminator. | The text is cut to the buffer. |
| freelancer.exe, `LoadHUDElementsFromINI` | A `hud.ini` without the section `[Waypoint]`, `[Status]`, `[Target]` or `[Targetable_Objects]` leads to null reads in space. | The missing element is created. The log names the section. |
| freelancer.exe, `CHUD_Waypoint::SetWaypoint` | A `solararch.ini` without the archetype `waypoint` crashes the game when a waypoint is selected. | The waypoint is not shown in space. The log names the archetype. |
| freelancer.exe, `CHUDTargetableObjects::DrawTargetCaption` | A name of 248 or more characters is written past the text buffer. | The text is cut to the buffer. |
| freelancer.exe, `CommVoice::Play` | A negative number in the text that gives the order of comm lines reads before the list of lines. | The number is skipped with a warning. |
| freelancer.exe, `CSpaceApp::Update` | When the server removes the player's ship in the frame of a system switch, the switch reads a null ship. | The switch is dropped with a warning. |
| freelancer.exe, effects of shield generators and tractor beams | An unknown name in `shield_collapse_sound`, `shield_rebuilt_sound`, `tractor_complete_snd` or `operating_effect` crashes the game when the ship is loaded. | The effect has no sound or picture. The log names an unknown sound. |
| freelancer.exe, `CGateTunnel::LoadINI` | A `[layer]` before the first `[gate_tunnel]` uses a null tunnel. | The section is skipped. The log names the file. |
| freelancer.exe, `NebulaClouds::DrawClouds` | When the vertex buffer cannot be locked, the clouds are written to a null address. | The clouds are not drawn in this frame. |
| freelancer.exe, `FormatFmtStrMadLib` | A template that begins with a number, or that has no text, leaves the text of the last use in front of the result. | The buffer is empty at the start. |
| Server.dll, loading a player file | An `equip` or `cargo` line that names no equipment, for example after a mod removed the item, stays in the loadout. The ship dealer of the client then reads a null archetype. | The item is left out. The log names the line. |
| DACOM.dll, `CFCOManager::LoadConfiguration` | A relative `DllPath` starting with a dot can loop forever or read past the string. The directory and value together can overflow the path buffer. | The loader consumes complete path components, keeps names such as `.mods` and reserves room for both strings. |
| SoundStreamer.dll, `CSoundStreamer::ShutdownDevice` | Deleting a second streamer refused by the factory clears the first streamer from the registry. Its destructor then skips device shutdown. | Only the registered streamer shuts down its device. |
| gundll.dll, `CGunClientEndpoint` | The first send reads an uninitialised completion value if the caller omits `SetHeaderWord`. | The value starts at zero. It stays in the local completion record. |
| SoundStreamer.dll, `CSoundStreamer::OpenOwnDirectSound` | The call to `Initialize` dereferences a null interface after `CoCreateInstance` fails. | Logs the error and returns failure before using the device. |
| Shading.dll, `CMaterialLibrary::RemoveMaterial` | Group zero can leave a null material in a slot that another group still holds. Removing the last group membership can leak the library reference. | Keeps the slot and the library reference while groups hold it. Releases both on final removal. |
| movie.dll, `Movie_LogNegativeCode` | Appending the trailing newline and terminator after a 1023-byte `wsprintfA` result writes the terminator one byte past the 1024-byte stack buffer. | Formats into 1023 bytes with `snprintf` so the newline and terminator stay within the buffer. |
| Common.dll, `CWatchable`, `BaseWatcher`, `CSimple` and `IObjInspectImpl` copy and assignment | Copying or assigning a watchable shares the source's watcher chain head, so destroying the copy detaches the source's watchers and leaves dangling links; copying or assigning a `BaseWatcher` copies the raw link pointers without updating either chain. | Copied watchables start with an empty chain and assignment preserves each watchable's own chain; copied or assigned watchers link independently through `BaseWatcher::Set`. |
| freelancer.exe, `MouseCursor::Animate` | A `mouse.ini` cursor whose `anim` has a rate but no frames, and that has no `shape`, divides by zero. | One frame is used, with an error in the log. |
| freelancer.exe, `SwappedMaterial::Swap` | A missing texture library of the mission or news vendor crashes the client when the vendor opens. | The screen keeps its own picture. |
| freelancer.exe, `LightAnimationLoad` | A `[LightAnim]` section with no `frame`, or with a single one at a later time than 0, makes the light read outside its frames. | The animation is left out, with an error. |
| freelancer.exe, `CThornLight::Stop` | When the running scripts have more than 64 lights, the end of a light without a place in the list writes in front of the list. | Such a light stays dark, with an error, and its end changes nothing. |
| freelancer.exe, `GFScript::SpawnSound` | A sound of a .thn file whose template is only "VoiceProfile" reads past the end of the name. | The sound has no voice line, with an error. |
| freelancer.exe, `CWinControl::SetMesh`, `CNNStaticControl::Create` | A `mesh` path or a `hardpoint` name of 256 or more characters overruns the buffer of the control. | The value is ignored, with an error. |
| freelancer.exe, `CUIImage::LoadTGA` | A TGA picture shorter than its size says, or with a negative height, is read past the end of the file. | The picture is not shown, with an error. |
| freelancer.exe, new multiplayer character | A new character file without a faction, or whose first faction has no base, package or pilot, crashes the client at the button for a new character. | The first complete faction is used. Without one the button does nothing and the log has an error. |
| freelancer.exe, ships in a base | A ship package whose hull or ship is missing, or a `dmg_obj` that does not exist, crashes the client in the room that shows the ship. | The package or the damage object is not shown, with an error. |
| freelancer.exe, `SetPlayerBaseID`, `LoadLocationBase` | A base that is not in the `universe.ini` of the client, or whose `system` is not, crashes the client without a message. | An unknown base ends the game with a message that names it. For an unknown system the infocard of the base stays without its dealers, with an error. |
| freelancer.exe, `FmtStr::Sprintf` | A currency sign (string 31) of more than about 18 characters overruns the buffer for numbers. | The buffer has 255 characters, and a longer currency sign is cut. |

The [list of fixes](retail_bugs_fixed.md) covers changes visible with stock game data, including two server hangs (GA-207 and GA-208).

### Chat command matching in Server.dll

The original can skip a slash command depending on what a stack slot contains. `IServerImpl::SubmitChat` (`0x06d191b0`) tests the slot with `CMP [ESP+0x24],ESI` (`.text:06d193f8`). Neither `BinaryRDLReader::extract_text_from_buffer` (Common `0632a8a0`) nor its caller writes that third output argument.

The decomp initialises the variable to 1, so every message starting with `/` reaches the command matcher (`s_ChatText[0] == '/'`, `.text:06d19402`). `std::wregex` matches the same eight patterns as the original GRETA library (`FUN_06d1be80`, `FUN_06d1f300`).

Code: `src/Game/Server/FLChatServer.cpp` (`Server_SubmitChat`).

### Initial values for packet and save fields

The original can leave padding, field tails and entire members uninitialised. A failed call or a missing INI key can also leave an output variable untouched. The game then reads, saves or transmits whatever bytes were already in memory.

The decomp starts these fields at zero unless an entry below specifies another value. Fields that the original explicitly writes keep their [original packet representation](re/packet_format_quirks.md).

**Network packets**

- Server.dll, `Server_NotifyRepChange` (`src/Game/Server/PubReputation.cpp`): the affiliation (`+0x08`) in multiplayer. RemoteClient.dll copies it into `SETREPUTATION` and sends it when it is not -1.
- Server.dll, `IServerImpl::CharacterSelect` (`src/Game/Server/IServerImpl.cpp`): `+0x04` (the attitude) of the `SETREPUTATION` argument, which RemoteClient.dll sends in multiplayer.
- Server.dll, `CharacterSet` (`src/include/Server/CharacterSet.h`): `SaveFailureCount`, which `CharacterInfoReq` does not write when its flag is set. RemoteClient.dll sends it in multiplayer, and the client reads it.
- Common.dll, `CCostumeHint::CCostumeHint` (`src/Game/Common/Bases/BaseProperties.cpp`, `06311370`): the accessory ids past the count. `Serialize` copies the whole costume, and in multiplayer it goes into the `LOADHINT` packet.
- freelancer.exe, `ClientObjDB_UpdateRemotePhysics` (`src/Freelancer/Client/Space/Objects/ClientObjDB.cpp`): `+0x28` of `SPObjUpdateInfo`, which remoteserver.dll sends to the server.
- freelancer.exe, `RequestPlayerBestPath` (`src/Freelancer/Client/Space/PlayerSpawn.cpp`): bytes `+0x09..+0x0b` of the request, which remoteserver.dll copies into the packet.

**Saved files**

- Server.dll, `PlayerData::SerializeToFile` (`src/Game/Server/CharacterFile.cpp`, `FUN_06d4ccd0`): the orientation copied into the character record. Only the `rotate` branch writes it; when that branch does not run (the character is docked, or its ship is not found), the original copies nine stack dwords into the record, and the decomp copies zeros. On a missing reputation vibe, `Vibe::Get` writes none of its out-parameters. The original then hands an unwritten stack word to `WideToHex` as the name pointer and writes unwritten affiliation, rank and relation count into the file. The decomp starts the name pointer at null and the other three at `0xffffffff`, 0 and 0, so it writes an empty `name`, `rank = 0` (the player's rank in single player) and no `house` or `rep_group` line.
- Content.dll, `CActNNPath::CActNNPath` (`src/Game/Content/Missions/MissionAct.cpp`): the position (`+0x0c`) of an action that gives neither a position nor a label and system, or whose object lookup fails. `Execute` copies it into the mission's NN path, which the save game holds.
- Content.dll, `MissionRandEncRespawn` (`Priority`) and `CMissionObject` (exit gate) (`src/Game/Content/Missions/MissionObject.h`): a `[MsnRandEncSave]` without `ol_priority` keeps the start value and writes it back as `ol_priority`; an NPC that jumped alone before any player jump is saved with the exit gate as `arrival_obj`.
- Content.dll, `CMissionObject::SnapshotVibeInfos` (`src/Game/Content/Missions/MissionObjectSave.cpp`): the reputations of the label rows, which go into the save game's `[MsnVibeInfo]`.
- Content.dll, `CRandomMissionData` (`src/Game/Content/RandomMissions/RandomMission.h`): `random_seed` (`+0x64`). A save without the key keeps the start value, writes it back and seeds `srand` with it.

**Animation channels**

- EngBase.dll starts each new `CTypedChannel` with `PlayState` and `PlayFlags` cleared. A channel waiting for its first `Play` stays stopped even when its memory previously held a playing channel.

### Sound archetype cleanup at shutdown

The original releases each sound archetype until its reference count reaches zero and then clears the set, but the objects and their file data stay allocated until the process exits. The decomp frees both before it clears the set, so the debug memory checker does not report them as leaks.

Module: freelancer.exe (`src/Freelancer/Client/Common/Audio/ClientSoundArch.cpp`, `ShutdownClientSoundArch`, original `FUN_0042b4d0`).

## Omitted components and numerical differences

No difference in play is known for the entries of this group.

### FLServer dependencies and `DebugLib.dll`

The decomp does not build `DebugLib.dll` and has no `[Libraries]` entry for it in `bin/dacomsrv.ini`, because its unused listeners have no authentication and its message handlers contain memory errors. Without the entry, DACOM's `AddLibrary` does not log "unable to find dll 'DebugLib.dll'" at every server start.

The original server loads `DebugLib.dll` between `Thorn.dll` and `RP9.dll` in `dacomsrv.ini`. The client omits it. The library provides a TCP debug channel (`DebugServer`, `DebugClient`, `GenericDebugMessage`) and an HTTP server (`HTTPServer`) with an HTML builder. Its version resource reads "Digital Anvil Component Libraries" 1.11.173.

`DllMain` calls `WSAStartup` and registers seven factories (`0x065D2350`). It calls `WSACleanup` on unload (`0x065D24AE`). Loading the library opens no sockets and starts no threads. No game module creates these components, and no setting enables them.

### `gundll.dll` loaded from the program's folder

The client and the dedicated server load the list server library by the name `gundll.dll`, so Windows takes the file beside the program. The original loads `..\exe\gundll.dll` relative to the current folder, which requires the program folder to be named `EXE`.

In a game installation the binaries are in `EXE\`, and both forms load the same file. The decomp's `bin\` folder runs without a separate `EXE\` folder.

Module: `freelancer.exe` (`CLoginMgr::CreateGun`, `src/Freelancer/Client/Network/LoginMgr.cpp`), `FLServer.exe` (`GunThreadProc`, `src/FLServer/FLServerApp.cpp`).

### Unused list server interfaces and messages

The decomp's gundll.dll implements the interface methods and message classes that Freelancer uses. The other interfaces and methods are not built. The other message types use a generic message class.

Freelancer uses only `IGunConnection`, `IGunHost` and `IGunBrowser`. DALib, `FLServer.exe` and `freelancer.exe` call `Initialize`, `Connect`, `Disconnect`, `GetStatus`, `GetLastError`, `DispatchQueue`, `CreateSession`, `SetProperty` and `RequestPage`.

The original also supports HTTP requests (`0x10002bb0`), accounts (`0x100030f0..0x100036df`), chat rooms (`0x100036e0..0x1000416f`), friends (`0x10004170..0x1000478f`) and row helpers (`0x10006e40..0x10006e7f`).

**COM interfaces.** The object has `IGunConnection`, `IGunHost` with `CreateSession` and `SetProperty`, and `IGunBrowser` with `RequestPage`. `QueryInterface` returns `E_NOINTERFACE` for the HTTP, account, chat, friends and row helper interfaces. The slot order of `IGunHost` and `IGunBrowser` differs from the original's, so the original `freelancer.exe`, `FLServer.exe` and DALib cannot use the decomp's gundll.dll. Inside the transport, the DirectPlay client has no host enumeration and no connection information method, and the endpoint has no record append.

The DirectPlay server and peer transports, the host glue, the asynchronous connect and the WinINet code are not built.

**Messages.** The original factory (`0x10008f80`) can construct 174 of the 179 message classes from text. The decomp implements the classes used by the game (Connect, ConInfo, ConnectRes, ConInfoRes, HostData, HostDataRes, Page, PageRes) and the local events ConnectEv, DisconnectEv and ConnectFailedEv.

Other recognised types use a generic 0x3c-byte message. It retains the type code, ready flag, parsed document and original header (none, Cx, or Cx and HR). Fields after the header read as zero. Missing or malformed fields do not cause the class-specific rejection of the original, and serialisation writes only `<Element header />`. MHostData (`0xC100`) skips shared record pool initialisation. DsRegisterServer and DsAddServerEv (`0xA104`, `0xA300`) skip `CLSIDFromString`.

Neither game reader uses those extra fields. DALib's `CGunWrapper::Read` (`0x065c5b30`) returns 0 for other types. `CLoginMgr::Read` (`0x005ab590`) handles only PageRes (`0x7204`). See [gundll.dll in the game](re/list_server_protocol.md#gundlldll-in-the-game).

Module: gundll.dll (`src/include/GunDll/GunDll.h`, `src/Network/GunDll/GunConnection.cpp`, `GunHost.cpp`, `GunBrowser.cpp`, `GunMessages.cpp`, `MessageFactory.cpp`, `GunDP8Client.cpp`).

### Local RPC packet encoding

All local packet classes of the decomp inherit `CDAPacket::Encode` and `CDAPacket::Decode`, which write nothing and report length 0 (`src/Network/RPCLocal/PacketClassesInternal.h`, `Transport.cpp`). The local client and server pass packets by pointer. Only RemoteClient and RemoteServer encode and decode payloads, and they use their own packet factories.

In the original, five of the 162 local packet classes inherit `CDAPacket::Encode` and `CDAPacket::Decode` (`0x06da13d0`, `0x06da1470`), which handle only the two-byte header. The other 157 classes also encode and decode individual fields (for example `LAB_06d91ed0` and `LAB_06d92350`). Create-object packets use a hardpoint dictionary (`FUN_06da2980`, `FUN_06da2a80`), which the decomp's rpclocal.dll does not build. The original counts the bytes of each encoded and decoded packet for `DumpPacketStats`. Local packets are never encoded, so the counts stay zero in both versions, and the decomp's `DumpPacketStats` writes only the header line of the file.

### Physics precision in Common.dll

Physics can produce slightly different numbers on the same inputs. No visible difference is known.

The original `FUN_06360a40` sets the x87 precision to a 64-bit significand for the simulation step. It can pass an intermediate value directly from an x87 register to `FSIN`, `FCOS`, `FPTAN` or `FPATAN`.

The decomp helpers use the same instructions and round the result to the original storage width. The compiler lacks an 80-bit type, so the argument passes through a `double` first. Its 53-bit significand can lose up to 11 low bits. Outside the physics step the game uses 24- or 53-bit precision, both of which fit in a `double`.

Code: `src/include/Math/X87Trig.h` (`X87Sin`, `X87Cos`, `X87Tan`, `X87Atan` and the `...F` variants), `src/ThirdParty/IVP/ivp_physics/ivp_environment.cpp` (`IVP_Sim_Unit_Manager::simulate_variable_time_step`).

### Thorn property animations: progress rounded to float

At the client's usual 24-bit precision, property animations match the original.

The original camera, spatial, audio and floor height property animation events keep the progress (the curve value at the elapsed time) in an 80-bit x87 register. The camera event evaluates `(target - captured) * progress + captured` for each selected field and stores the result as a float. Field of view and near and far clip distances affect the Thorn camera and linked cameras. The event also stores the aspect ratio. The spatial and floor height events compute their step share from the progress, and the audio event interpolates attenuation and pan.

The decomp rounds the progress to a float, as the light, fog and reverb events of the original do. At 53- or 64-bit precision, the difference for camera values below 2048 can reach 1.2e-4, or 2.4e-4 with directed rounding. When cancellation puts the result near zero, the relative difference can reach 6.6e-3.

Code: `src/Engine/Thorn/ThornEventPlayback.cpp` (`CThornPropertyAnimEvent::EvaluateProgress`, `InterpolateCameraProps`).

### RendComp: planet sphere vertices interpolated in double

The sphere mesh plugin builds one face patch per tessellation level and turns it for the six faces of a planet, star or atmosphere. The original computes each patch vertex between the face corners with some products rounded to float and others kept in an x87 register. The decomp interpolates the position between the corners in double, normalises it and rounds the unit vector, the scaled position and the texture coordinates to float once. A coordinate can differ from the original's by a rounding step of the float. In the `scene_hd_distances` picture of Planet Manhattan, 4 pixels change by one colour step.

Code: `src/Engine/RendComp/SphereMeshPlugin.cpp` (`SphereGeometry::Tessellate`, `SphereLerpUnit`).

### Floating-point edge cases and x87 rounding modes

Results and exception flags are the same as in the original except in the following cases of unusual inputs, precision settings or exception handling. The compiler generates the x87 instructions from C++ expressions (`/arch:IA32`) in the original order of operations, but the instructions can differ.

- A signalling NaN meets another NaN in one operation (Thorn vector, quaternion and interpolation helpers, the curve tangents, x86math's matrix and quaternion functions): the resulting NaN can have another payload or sign. Arithmetic, Lua numbers and `atof` produce only quiet NaNs.
- Under a 24-bit precision control, a count of 2^31 or more: Shading `PlaybackDuration` (the frame count), `GetLightDoubleProbe` (the index). The counts are sizes of containers in a 32-bit process.
- A Thorn curve value beyond the float range or below the normal float range: the original returns it in an x87 register with its full exponent, the decomp as a float (infinity, zero or a subnormal).
- A Thorn quaternion exp of a vector whose length is beyond the float range (a spline orientation's squad control): the vector part is another value, but the result is NaN in both.
- A Thorn axis rotation by a subnormal angle: a zero element of the rotation can have the other sign.
- Under a 53- or 64-bit precision control, the Thorn quaternion log and exp (spline orientations) round the sine to double before use, so the results can differ in the last bits. The game runs Thorn under the 24-bit precision control.
- Under a 64-bit precision control: Shading `TexturePlayback::Advance` compares and stores the elapsed time rounded to double. The game sets that precision only inside the physics step, which runs no Shading code.
- `simulate_variable_time_step` sets the 64-bit precision with `__control87_2`, which leaves a caller's control word with the reserved precision encoding 01 unchanged. Nothing in the game or the CRT sets that encoding.
- Lua `math_sqrt` differs by one unit in the last place under a directed rounding mode. The game leaves round-to-nearest set while scripts run.
- With x87 exceptions unmasked (the client's `+X` switch, FLServer's exception option) the same inputs trap, but the trap can come at another instruction, and with another exception code when several operands fault (for example in the position update of a sound source). The UPDATEOBJECT quantizer (`RPCUpdateQuantize`) traps before the packet's write pointer advances. Lua's number parser (`LuaParseSignedNumberObject`) has no `FWAIT` after its store, so a pending trap is reported at the next x87 instruction. The process ends at the trap in both forms.

Code: `src/Engine/Thorn/ThornMath.h`, `ParamCurve.cpp`, `SplinePath.cpp`, `SplineQuaternion.cpp`, `ThornEvent.cpp`, `ThornEventMath.cpp`, `ThornEventPlayback.cpp`, `ThornLuaLoadParser.cpp`, `ThornSceneHelpers.cpp`, `lua32/src/lobject.c`, `lua32/src/lvm.c`, `lua32/src/lib/lmathlib.c` (`math_sqrt`); `src/Engine/Shading/TextureLibrary.cpp` (`PlaybackDuration`, `TexturePlayback::Advance`); `src/ThirdParty/IVP/ivp_physics/ivp_environment.cpp` (`IVP_Sim_Unit_Manager::simulate_variable_time_step`); `src/Network/RemoteCommon/CommonPacketCodecs.cpp` (`RPCUpdateQuantize`); `src/Freelancer/Client/Common/Audio/ClientSoundArch.cpp` (`CSpatialSource::Update`).

### Float copies through the x87 stack are plain assignments

Only a signalling NaN can change during a copy.

The original copies a float (in two places a double) through the x87 stack with `FLD` and `FSTP`. Loading a signalling NaN raises the invalid-operation flag. With exceptions unmasked (client `+X` or FLServer's exception option), the load traps. Otherwise the store writes a quiet NaN.

The decomp uses C++ assignment. Debug builds emit the same x87 instructions. An optimised build can use an integer move, which preserves the signalling NaN and raises no flag. A later calculation or comparison can then raise the flag, for example when `BuildAxisFrame` takes the cross product of columns from `ReadColumn`.

A signalling NaN can come from raw file data (Shading frame rectangles and single-pass words), uninitialised memory (an unwritten matrix column in `BuildAxisFrame`) or a received packet. Arithmetic, Lua numbers and text conversions do not produce one.

Code: `src/Engine/Thorn/ParamCurve.cpp` (`CParamCurve::ReplaceKey`), `src/Engine/Thorn/ThornEventPlayback.cpp` (`ReadColumn`), `src/Engine/Thorn/ThornEntity.cpp` (`ApplyPsysSparam`), `src/Engine/Thorn/ThornLuaLoadParser.cpp` (`ReadVec3Complete`), `src/Engine/Thorn/ThornSceneHelpers.cpp` (`Transpose9`), `src/Engine/Shading/TextureLibrary.cpp` (the frame rectangles in `CTextureLibrary::LoadLegacyTextureRecord`), `src/Engine/Shading/Material.cpp` (`ReadSinglePassWord`), `src/Network/RemoteCommon/RPCWireStream.h` (`RPCWireStream::Put`, used by every encoder that writes a float field), `src/Network/RemoteCommon/ServerChannelCodecs.cpp` (`RPCServerCreateObjectRead`), `src/Network/RemoteCommon/ServerChannelCodecs01To1F.cpp` (`CDAPDamageSpaceObj::Decode`, the double of `CServerCharSelectVerifiedPacket::Encode` and `RPCServerCharacterRecord::FillFromInfo`), `src/Network/RemoteCommon/EquipmentCodecs.cpp` (`RPCServerEquipHandleFromVector`), `src/Network/RemoteClient/ClientImpl.cpp` (`CClientImpl::SendCommonPlayerTradeAddTradeEquip`), `src/Network/RemoteClient/ClientImplServerChannel.cpp` (`CClientImpl::SendServerSetAddItem`, `SendServerAdjustAttitude`, `SendServerSetHullStatus`, `SendServerObjectCargoUpdate`, `SendServerSetMusic`, `SendServerSendComm`), `src/Network/RemoteClient/FLServerPacketHandler.cpp` (`DispatchClientPacket`, the UPDATEOBJECT throttle), `src/Network/RemoteServer/IServerImpl.cpp` (`ReqHullStatus`, `ReqAddItem`, `ReqModifyItem`, `AddTradeEquip`, `ReqDifficultyScale`), `src/Network/RemoteServer/ServerPacketReceivers.cpp` (`RPCHandleIncomingPacket`, UPDATEOBJECT; `RPCHandleServerPacket`), `src/Freelancer/Client/GameFlow/RoomCamera.cpp` (`CRoomCamera::SetZNearValue`).
