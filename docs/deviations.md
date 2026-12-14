# Deviations from the original

This page compares the original Freelancer with a fresh installation of the decomp. For example, the original starts in exclusive full screen and plays the opening movies. The decomp opens a borderless window at desktop resolution and goes straight to the main menu.

- [Default settings](#defaults-that-differ-from-the-original) compare the two games and give the INI values for restoring the original behaviour.
- The [weapon group example](#weapon-group-controls) shows how the same actions can leave you with different saved groups.
- [Always-on improvements](#always-on-modern-improvements) and [fixes](#fixes-always-on-and-opt-in) explain which changes are built in and which require a switch.

The default changes leave the economy, AI, physics, save format and multiplayer protocol compatible with the original. A decomp client can play on an original server and vice versa.

For individual defects, see [fixed bugs](retail_bugs_fixed.md) and [retained bugs](retail_bugs_kept.md). Technical references cover [packet format quirks](re/packet_format_quirks.md), [why original binary plugins are incompatible](dll_inventory.md#plugins-and-mods-built-for-the-original) and [source changes with identical results](code_style.md#forms-that-give-the-same-result). Comments in `src/` refer to entries here by heading.

## Player-visible changes

### Client: the game starts in a borderless window that covers the monitor

Setting: `[Display] mode`. `[Display] mode = fullscreen` restores the original's start in exclusive full screen. Windowed gamma correction is always on without a key.
Module: freelancer.exe (`src/Freelancer/Client/Core/RenderMgr.cpp`, `Window.cpp`, `EngineInit.cpp`, `Widescreen.cpp`, `PerfOptions.cpp`), RP9.dll (`src/Engine/RP9/WindowGamma.cpp`, `RP9.cpp`, `Texture.cpp`).

**Original.** The game starts in exclusive full screen at the resolution of the options; `-w` (or `+f`) starts a window with a title bar. Alt+Enter switches between the two. In a window the gamma slider has no effect, because Direct3D applies a device gamma ramp only in exclusive full screen.
**Decomp.** `[Display] mode` has three values:
- `borderless` (the default): a frameless window over the whole monitor of `[Graphics] adapter` at the monitor's native resolution, so the interface is drawn 1:1 and widescreen adapts the cameras. The display mode is never switched, Alt+Tab is instant with no device reset, the taskbar is covered while focused, and the cursor is confined while active (`ClipCursor` plus DirectInput clamping) and released when unfocused.
- `window`: the original's framed window.
- `fullscreen`: the original's exclusive full screen.

Command-line flags `-w` / `+f` still force a framed window and `-f` forces exclusive full screen, overriding the key. In borderless mode the Options page lists only the monitor's resolution, while `PerfOptions.ini [Display] size` is preserved for framed and fullscreen modes. Alt+Enter switches between borderless and framed window (or between framed and exclusive full screen when the key is `fullscreen` or the game started full screen). Fallback from borderless to framed to fullscreen writes one line to `FLSpew.txt`.

In both windowed modes RP9 applies the gamma ramp in a pixel shader 2.0 pass before present so the gamma slider works as in full screen (exclusive full screen keeps the device gamma ramp), and screenshots on secondary monitors capture that monitor's area. The Options page has no mode selector; `[Display] mode` is the only control.
**Why.** A borderless window behaves like full screen without its costs: no display mode switch, instant task switching, no lost device, and screenshots and the movies work as in a window. Windowed gamma correction has no toggle because without it the Options gamma slider silently does nothing in borderless and framed windows, and no player benefits from a non-working slider.

### Client: widescreen resolutions, Hor+ cameras (WIDESCREEN)

Always on; no setting.
Module: freelancer.exe / Client.

The original offers only 4:3 resolutions.

- The settings page holds five fixed 4:3 resolutions, each at 16 and 32 bit (`Create`, `FUN_004a9790`, `0x004a982f..0x004a98bc`). The selection is identified by width and colour depth.
- It accepts a device mode only when `Width * 3 == Height * 4` (`FUN_004af120`).
- Cameras store a horizontal half-angle and derive the vertical one from the viewport aspect (`FUN_0040fd60`, `FUN_0040f8c0`, `FUN_00556ce0`, `FUN_0041a140`).

On a wide screen the picture therefore loses its top and bottom, and the Win3D interface (camera `DAT_0067dbf8`) is cropped.

The decomp adapts the camera, resolution list and interface to the screen.

- Hor+ cameras. The stored horizontal half-angle means the angle at 4:3 of the same height. A camera whose viewport covers the whole surface width widens the tangent by `surface aspect / (4/3)` (`src/Freelancer/Client/Core/Widescreen.h`). The inverse conversions divide by the same factor. HUD window viewports (target, comm, nav map, preview) are not wider than the surface and keep the original's maths. The letterbox keeps the full width and cuts only the height. At an aspect wider than 1.85 the bars do not go negative.
- The interface stays 4:3 in the centre, scaled by height. Code that tied its scale to the surface width takes `WidescreenEquivalentSurfaceWidth` instead. This covers font selection (`FUN_00416110`, `FUN_00416f50` and their cache key), the HUD bands (`FUN_004d5410`), contact captions, the steering circle, lead markers, the ticker, the nav map and the cursor. The loading picture is drawn 4:3 in the centre.
- The mode list of the settings page is built from the device modes (up to 32 entries, dropping the smallest desktop-aspect modes first):
  1. Every resolution of at least 800×600 within 1 % of the desktop's aspect ratio (e.g. 1366×768 on 1920×1080), ascending, including modes above desktop size (omitted if the desktop is narrower than 4:3).
  2. Any of the original's five 4:3 modes (800×600, 1024×768, 1152×864, 1280×960, 1600×1200) reported by the device and not already listed.
  3. The currently running resolution, if not already listed.
  In a framed window, resolutions whose window plus frame exceed the desktop work area are omitted (except the active mode). On devices with more than 16 MB of VRAM each resolution is listed once at 32-bit (with a 16-bit entry only if currently active); on smaller devices modes are 16-bit as in the original. Selections match by width, height and colour depth, and the mode lookup (`FUN_004af120`) accepts any aspect ratio. The Defaults button chooses 1024×768×32 (with hardware T&L, else 800×600) or the first listed 800×600 entry; without a saved `[Display] size`, fullscreen starts at the desktop resolution when it is at least 800×600 and ≥4:3 on a >16 MB device.
- Options scans the display modes once when it opens. General reuses that list when the opening slide or a tab flip finishes. Repeated driver queries used to stall the last frame of the transition.
- Corner HUD windows sit at the screen edges. `HUD_Status` goes to the right. `HUD_Target`, `HUD_ContactList` and the comm window `HUD_Receiver` go to the left. The NeuroNet buttons `NN_MainButton` go to the right. In the main menu the buttons go to the left, `Version` to the right and the logo to the left edge.
- The world positions of those windows do not change. While a window is drawn, updated or receives the mouse (Win3D bypasses in `Win3D.cpp`), the Win3D camera `DAT_0067dbf8` is shifted (`src/Freelancer/Client/Space/HUD/WidescreenHUDShiftScope.cpp`). Meshes, Project/Unproject and mouse rays therefore agree at any depth. Centred children (`SpecialModeText*`, `ScaledBackground`) are not shifted.
- The level of detail of models (`RendComp`, `src/Engine/RendComp/RenderManager.cpp`) is picked with the tangent of the camera's stored 4:3 half-angle when its frustum is widened, so a wide screen picks the levels of detail a 4:3 screen of the same height picks.

![The same space scene near Planet Manhattan at 1200 x 900 and at 1600 x 900: the 16:9 picture shows the same height of the scene with more of the planet and space at both sides, and its corner HUD windows sit at the screen edges](media/deviations/widescreen_pair.png)

The decomp at 4:3 (1200 × 900, left) and at 16:9 (1600 × 900, right), the same moment: the vertical view is the same, the 16:9 picture adds space at both sides. The original on a 16:9 screen keeps the horizontal view of the 4:3 picture and loses its top and bottom.

Known limits:

- Full-screen 2D elements other than the loading picture are stretched.
- Drawing inside corner windows that counts pixels from the surface width without a camera is not shifted.

### Always-on modern improvements

These changes to the client, renderer and server are built in. There are no switches for them in `decomp_extended.ini`.

- **First-start CPU speed test skipped** (`src/Freelancer/Client/Core/PerfOptions.cpp`). The original benchmarks the CPU at first start and lowers graphics options on slow 2003 processors; the decomp skips the test and rates every machine as fast. *Why:* every PC that runs Windows 10/11 far exceeds the 2003 threshold, and running a 2003 speed loop only delays start-up and risks misclassifying modern CPUs.
- **Base and cutscene frame-rate cap removed** (`src/Freelancer/Client/GameFlow/GF.cpp`). The original caps bases and base cutscenes at 20 or 30 frames per second from the performance slider; the decomp removes that cap (the overall `[Graphics] max_fps` cap still applies). *Why:* the 20/30 fps cap was a 2003 fill-rate workaround that makes base scenes stutter on modern displays.
- **Planets and suns keep their finest tessellation** (`src/Engine/RendComp/SphereMeshPlugin.cpp`). The original reduces sphere mesh detail with distance; the decomp always draws spheres at their finest tessellation level. *Why:* modern GPUs draw full-detail spheres at negligible cost, and removing distance-based drops eliminates visible silhouette popping.
- **Mouse wheel scrolls lists, info cards and chat history** (`src/Freelancer/Client/Interface/Win3D.cpp`, `ScrollControl.h`, `UIScroll.h`). The original ignores the mouse wheel over lists and info cards; the decomp scrolls the list under the cursor. *Why:* standard desktop UI input that conflicts with no other binding on those screens.
- **Load and save buttons take clicks over their whole width** (`src/Freelancer/Client/NeuroNet/NNLoadSave.cpp`). In the original, clicks near the edges of a visible button can miss. The decomp increases the clickable half-width from 0.089 to 0.13.
- **Save names and timestamps** (`NNLoadSave.cpp`). The original reserves a fixed width for the date and time. A four-digit year can push the minutes out of view. The decomp makes room for the timestamp and shortens long names with an ellipsis in the list. The full name stays in the save.
- **Text input indicator.** The original shows a grey circle beside text fields even when the input method editor (IME) is inactive. The decomp hides the idle circle. When entering text with an IME, for example Chinese characters, you still see the active mode and candidate list.
- **Sub-target buttons shown for every ship with sub-targets** (`src/Freelancer/Client/Space/HUD/HUDTarget.cpp`). The original hides the target panel's previous/next sub-target arrows for non-capital ships even when they carry targetable equipment; the decomp shows them for any ship with live sub-targets. *Why:* fighters and freighters have targetable weapons and thrusters that can already be cycled by key, so showing the arrows makes the target panel consistent.
- **Ships filter of the contact list lists other players** (`src/Freelancer/Client/Space/HUD/HUD_ContactList.cpp`). The original omits other players under the Ships filter (showing them only under Important and All); the decomp lists them under Ships as well. *Why:* other players fly ships, and hiding them under the Ships filter is surprising in multiplayer.
- **Player information page shows worth in multiplayer** (`src/Freelancer/Client/NeuroNet/NNPlayerInfo.cpp`). The original hides net worth on the player information page in multiplayer; the decomp shows it in both single player and multiplayer. *Why:* the value is already known to the client and useful to multiplayer players.
- **Consistent group-member and trade-request display** (`src/Freelancer/Client/Space/Environment/StarSys.cpp`, `ClientShipGameobj.cpp`, `HUDTargetableObjects.cpp`, `NNHelp.cpp`). In the original, a player who joins your group can still appear as an enemy because of their reputation. The decomp treats hostile group mates as neutral (contact and cursor colour, attack marks, battle music, information window and target-nearest-enemy). The targeting cursor over a group mate or a player who asked to trade takes the contact list's pink or purple colour, and the information window displays `GROUP MEMBER` as a group mate's attitude. *Why:* group mates are temporary allies; showing them as red enemies in the HUD, battle music and nearest-enemy key conflicts with group play.
- **Crash handler skips `dxdiag.exe`** (`src/Freelancer/Client/Core/Main.cpp`, `src/FLServer/CrashReport.cpp`). On an unhandled exception the original runs `dxdiag.exe` for up to 60 s to attach a hardware dump to Dr. Watson; the decomp skips spawning `dxdiag.exe`. *Why:* on current Windows `dxdiag` stalls process exit for several seconds to write a file that nothing sends anywhere.

Several internal mechanisms of the original (such as 24-bit TGA loading, asteroid cube-id range validation, resting-object freezing in physics, view-filtered object events, asteroid cube frustum culling and blend-state switching, saving costume accessories, nav map clamping and filter hiding) also have no toggles: they match the original's behaviour, and disabling them only breaks rendering, physics, networking or save integrity.

### Defaults that differ from the original

Module: freelancer.exe, RP9.dll.

The tables compare 31 settings with the original game. Together with display mode and the number of lights per object, these make 33 client defaults that differ. You can change any of them independently of the server.

To restore an original behaviour, find the section in [decomp_extended.ini](ini/decomp_extended.md) and set the key shown in the last column. For example, to watch the opening movies, set `play_movies = true` under `[Startup]`. A missing or commented-out key uses the decomp default unless a mod supplies a value.

**Menus, previews and sound**

| Feature | Original Freelancer | Decomp default | Setting for original behaviour |
|---|---|---|---|
| Startup | Plays the introductory movies before the main menu. | Opens the main menu directly. | `[Startup] play_movies = true` |
| Multiplayer | Shows an online-play notice before the server list. | Opens the server list directly. | `[MainMenu] show_online_notice = true` |
| Escape during a cutscene | Skips a scene only if the story allows it. | Skips any cutscene. | `[Cinematics] escape_skips_all = false` |
| Highlighted menu text | Blinks on and off. | Fades in and out smoothly. | `[Interface] smooth_text_blink = false` |
| Ship previews | The mouse wheel leaves the camera in place. | Each notch moves the camera 3 m closer or farther away. | `[ShipPreview] zoom_speed = 0` |
| Screenshots | Saves BMP files. | Saves PNG files. | `[Screenshots] format = bmp` |
| Total sound elements | The slider allows up to 32 simultaneous sounds. | The slider allows up to 120. | `[Sound] sound_elements_max = 32` |

**Flight controls and instruments**

| Feature | Original Freelancer | Decomp default | Setting for original behaviour |
|---|---|---|---|
| Target name | Appears one letter at a time. | Appears in full immediately. | `[TargetPanel] name_typewriter = true` |
| RADIO key (P by default) | Has no effect. Use the comm button in the target panel to hail a ship. | Hails the targeted ship, just like the button. | `[Controls] radio_key_hails = false` |
| Weapon list | Refreshes once per second. | Refreshes ten times per second. | `[StatusPanel] refresh_interval = 1` |
| [Weapon groups](#weapon-group-controls) | Toggling a weapon also edits the active group. | Only Assign Weapon Group saves a selection in flight. | `[WeaponGroups] explicit_assignment = false` |
| Weapon numbers | Each number identifies a weapon slot. There is no group indicator. | A smaller digit beside the slot identifies one group. | `[StatusPanel] show_weapon_groups = false` |
| Contact list | Rebuilds every 3 seconds. | Rebuilds every 1.5 seconds. | `[ContactList] rebuild_interval = 3` |
| Contact distance | Replaces the distance with "Far" from 99,999 m. | Shows a number until 999,999 m. | `[ContactList] range_far_limit = 99999` |
| Speed display | Shows dashes above 999 m/s. | Shows numbers up to 99,999 m/s. | `[Gauges] speed_text_max = 999` |
| Cruise speed display | Reads 300 m/s even if the ship is travelling faster. | Reports the higher speed up to 99,999 m/s. | `[Gauges] cruise_speed_text_cap = 300` |

Both speed settings affect the read-out only. The ship accelerates and flies at the same speeds in both games.

**Multiplayer and chat**

| Feature | Original Freelancer | Decomp default | Setting for original behaviour |
|---|---|---|---|
| Group positions | While open, the nav map asks the server for positions every 30 seconds. | Requests positions once per second. | `[NavMap] group_position_poll_interval = 30` |
| Chat input | Accepts 80 characters per message. | Accepts 127 characters. | `[Chat] input_max_chars = 80` |
| Chat history | Keeps the last 32 messages. | Keeps the last 127 messages. | `[Chat] history_lines = 32` |
| Ctrl+Up and Ctrl+Down | Change the chat recipient, as Up and Down do. | Recall sent lines matching the text before the cursor. Up and Down still change the recipient. | `[Chat] input_history_keys = false` |

**Viewing distance and model detail**

| Feature | Original Freelancer | Decomp default | Setting for original behaviour |
|---|---|---|---|
| Space camera | The far clipping plane cuts off the view at 20 km by default. | The default is 60 km. A system's `space_farclip` overrides either value. | `[Space] default_draw_range = 20000` |
| Object search | The renderer looks for nearby objects within 10 km of the camera. | Searches within 30 km. | `[Space] object_query_range = 10000` |
| Ships, equipment and stations | Switch to simpler models at distances specified in the game data. | The client triples those distances before applying the detail option. | `[Graphics] lod_range_scale = 1` |
| Particles and beams | Disappear beyond the effect's visibility distance. | Remain visible up to three times that distance. | `[Effects] distance_scale = 1` |
| Asteroid fields | The detail setting controls how far around the camera the game fills the field with asteroids. | Fills three times as far at each setting. | `[Asteroids] distance_scale = 1` |
| Characters in bases and cutscenes | Use simpler models as the camera moves away. | Keep the same detail up to 15 times farther away. | `[Graphics] character_detail_scale = 1` |

The camera limit alone does not determine when an object appears. For example, a ship 40 km away is inside the default 60 km view but outside the 30 km search for nearby objects.

**Image quality**

| Feature | Original Freelancer | Decomp default | Setting for original behaviour |
|---|---|---|---|
| Smoothing polygon edges | No multisample anti-aliasing. | Requests four samples per pixel. | `[Graphics] multisample_count = 0` |
| Enlarged textures | Uses linear filtering. | Requests anisotropic filtering. | `[Graphics] texture_mag_filter = linear` |
| Reduced textures | Uses linear filtering. | Requests anisotropic filtering to preserve detail on angled surfaces. | `[Graphics] texture_min_filter = linear` |
| Anisotropy | Uses a limit of 1, so there is no extra filtering at shallow angles. | Requests up to 16x anisotropic filtering. | `[Graphics] max_anisotropy = 1` |
| Mipmaps (smaller copies of a texture) | Picks the nearest size. The change can appear as a line across a surface. | Blends neighbouring sizes on every texture stage. | `[Graphics] texture_mip_filter = point` |

If the graphics card cannot provide four samples, the client logs the fallback and uses the highest lower count available or disables multisampling. It also caps anisotropy at the card's limit and uses linear filtering if anisotropic filtering is unavailable. Materials with their own filters keep them.

![Newark Station's tower and docking deck seen at a steep angle, and below them the tower's face magnified four times: on the right its panel lines are sharp, on the left blurred](media/deviations/graphics_defaults_pair.png)

Newark Station from 700 m with the original's values of the filtering and detail keys (left) and the decomp's defaults (right), and below them the tower's face magnified: anisotropic and trilinear filtering keep the texture detail of surfaces seen at a steep angle. Anti-aliasing is not in either picture: the pictures are read back from the frame, which needs a back buffer without multisampling.

### Weapon group controls

A weapon group is a numbered selection of weapons on your ship. The original game has six slots for groups. The number beside a weapon in the original HUD identifies its slot on the ship, so it cannot tell you which group is active.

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

The decomp adds one small digit to the left of the weapon slot. **Yellow** marks membership in the active group. Otherwise the digit is **grey** and shows the most recently used group containing that weapon. If none has been used yet, the lowest group number wins. A blank means the weapon belongs to no group. Assigning or firing a group can change a grey digit without making that group active.

Set `[WeaponGroups] explicit_assignment = false` for automatic editing and `[StatusPanel] show_weapon_groups = false` to hide the extra digit. These settings are independent. Automatic editing still fixes [CB-072](retail_bugs_fixed.md), where the original could load group 1 on launch but write later edits into the group active on the previous flight. Mounting or removing equipment follows the same inventory rules in either mode.

The original weapon list shows ammunition without a countdown. The decomp keeps that default. Set `[StatusPanel] show_refire_delay = true` to display the remaining seconds for delays of at least one second.

### Client: an object is lit by up to 8 lights

Setting: `[Lighting] object_light_count` (1 to 8, default 8). `[Lighting] object_light_count = 4` lights objects as the original does.
Module: freelancer.exe (`src/Freelancer/Client/Space/SceneObjDraw.cpp`, `StarSysApplyObjectLighting`, original `FUN_005554d0`).

**Original.** Before an object is drawn, `FUN_005554d0` collects the lights that reach it into a four-entry array (`FUN_00537f40(slots, 4, ...)`). The lights are sorted by range, largest first, so a system's light sources (Li01 has four: the system light and three planet and moon lights) take the slots before weapon and explosion lights, which have the smallest ranges.
**Decomp.** The array holds 8 entries and the count is the key. Hardware transform-and-lighting devices commonly report 8 for Direct3D 9's fixed-function lighting (`MaxActiveLights`); the client has no access to the device's figure, so 8 is the upper bound of the key.
**Why.** Dynamic lights of effects (weapon bolts, explosions) light nearby objects also near planets and stations, where the original leaves them out. Stock explosions then light nearby objects in systems with four light sources.

![The player's ship inside the Badlands, the same frame twice just after six ships exploded around it, with the difference of the two and the ship magnified: the left ship and debris are darker, the middle ones lit warmer](media/deviations/object_lights_pair.png)

Six ships explode 30 m around the player's ship inside the Badlands of New York: `object_light_count = 4` (left) and 8 (middle), and their difference (right).

See the guide [Object lights and beam lights](architecture/object-lights-and-beam-lights.md).

## Fixes: always on and opt-in

The [full list of fixes](retail_bugs_fixed.md) describes the original behaviour, the correction and where you can see the difference.

**Always-on fixes.** A dash in the key column means the fix is built in. These include crashes, hangs, memory corruption, missing effects and sounds, interface defects and server bugs.
**Optional fixes.** These five switches under `[Fixes]` are off by default. Both games behave as described in the middle column until you enable a switch. See [retained bugs](retail_bugs_kept.md#kept-by-default-a-fixes-key-switches-the-fix-on) for the effects on gameplay and artwork.

| Key | Original Freelancer and decomp default | When enabled |
|---|---|---|
| `nebula_shell_untinted` | If a nebula has no tint for the boundary around a clear area, the boundary is usually invisible. | Draws the boundary without a tint. Faint clouds appear in five stock nebulas in Ku02 and Ku04. |
| `npc_loot_scan_skips_unwanted` | An NPC stops searching at the first crate it cannot or does not want to collect. | The NPC checks the remaining crates too. |
| `npc_attack_candidate_check` | In multiplayer, skipping a player who already has enough attackers can leave the next player exempt from the same check. | Applies the limit to that player too. |
| `turret_aim_wraparound` | As a target crosses behind a turret, the game can count the turret as aligned while it is still turning. | Checks the angle across that boundary correctly. |
| `ammo_per_barrel` | A multi-barrel launcher consumes one round for the whole volley. | Each projectile costs one round. |

## Needed on current Windows

### freelancer.exe, FLServer.exe: DPI-aware manifest

Needed on current Windows, which scales the window of a program that does not declare itself DPI aware when the desktop is set to more than 100 %.
Modules: freelancer.exe and FLServer.exe (`src/Freelancer/Freelancer.vcxproj`, `src/FLServer/FLServer.vcxproj`, `<Manifest><EnableDpiAwareness>true`).

**Original.** Neither executable has a manifest entry for DPI awareness (Windows of 2003 had no such scaling).
**Decomp.** Both manifests declare the program system DPI aware.
**Why.** Without it Windows stretches the game's window so that the picture blurs, reports a scaled desktop size, so that the desktop-sized display mode and the widescreen list do not match the display, and moves the cursor in scaled units. The server window is drawn at the desktop's resolution.

### Client: the frame cap's wait raises the timer resolution to 1 ms

Needed on current Windows, where a process that does not ask for a finer timer resolution sleeps in steps of the default timer tick of 15.6 ms.
Module: freelancer.exe (`src/Freelancer/Client/Core/FrameTimer.cpp`, `TickFrameTimer`, original `FUN_0042d770`).

**Original.** While the frame-rate cap holds the next frame back, `FUN_0042d770` calls `Sleep(1)` between its checks of the time. No module of the game calls `timeBeginPeriod`, so unless a system component in the process raises the resolution, each `Sleep(1)` lasts a whole timer tick, about 15.6 ms on current Windows.
**Decomp.** The first time the wait sleeps, it calls `timeBeginPeriod(1)`; the resolution stays raised until the process ends. `Sleep(1)` then lasts about 1 to 2 ms. With `[Graphics] frame_cap_sleep = false` the wait does not sleep and the resolution is not changed.
**Why.** Without it, a frame that is ready in less than the cap's 5 ms (200 frames per second) waits a whole 15.6 ms timer tick, limiting the game to about 60 frames per second or less whenever the display does not wait for vertical blank (a window without vsync).

### freelancer.exe: large address aware

Needed on current 64-bit Windows with large texture and model data, which can exhaust a 2 GB address space.
Module: freelancer.exe (`src/Freelancer/Freelancer.vcxproj`, `<LargeAddressAware>true`). FLServer.exe is unchanged.

**Original.** freelancer.exe has the large-address-aware flag clear, so a 32-bit process gets 2 GB of address space.
**Decomp.** The linker sets the flag (`/LARGEADDRESSAWARE`); on 64-bit Windows the process gets 4 GB.
**Why.** Mods with high-resolution textures and models run out of address space at 2 GB.

### SoundManager / SoundStreamer: Fraunhofer ACM (decode only) (SOUND-ACM-DECODE-ONLY)

Needed on current Windows, whose system Fraunhofer codec reports the name `(decode only)`.

When the original lists the ACM drivers, it accepts only the exact name `Fraunhofer IIS MPEG Layer-3 Codec (advanced)` (`SoundManager.dll` `LAB_06ee8c60`, `SoundStreamer.dll` `LAB_06ef3f10`). The decomp also accepts the exact name `... (decode only)` in both modules, through the one callback both use (`AcmDriverSearchCallback`, `src/include/SoundManager/AcmMp3Driver.h`).

The system Fraunhofer ACM of current Windows reports the name `(decode only)`, and the original's lookup rejects such a driver although it decodes the game's MP3/WAV. The first matching driver is selected. Opening and decoding still go through ACM. Other MP3 codecs are not accepted.

### DALib: IPv6 host enumeration answers dropped

Needed with the current DirectPlay, which also answers over IPv6. IPv6 hosts are not supported.
Module: DALib (`src/Engine/DALib/DPClient.cpp`, `DPN_MSGID_ENUM_HOSTS_RESPONSE` case of the message handler `CDPClient::HandleClientMsg`).

**Original.** `EnumerateHosts` (.text:065c2870) builds a TCP/IP host address with no hostname and calls `IDirectPlay8Client::EnumHosts`. The handler queues every `ENUM_HOSTS_RESPONSE`. DirectPlay 8.1 was IPv4-only, so every sender was IPv4. The client stores the sender's `hostname` and parses it with `inet_addr` (`CLoginMgr`, 005acea9..005acf78). `CRemoteServerImpl::Connect` rebuilds `x-directplay:/hostname=<host>;port=<n>`.
**Decomp.** The handler reads the sender's `hostname` and does not queue an answer whose host contains `:`. The current dpnet.dll enumerates over IPv4 and IPv6, and a link-local `fe80::…` sender (no scope id) breaks `inet_addr` and Connect. The IPv4 answer of the same host arrives on the next retry.
**Why.** An explicit IPv4 broadcast hostname on the enumeration address does not stop the IPv6 answers. The decomp drops them in its own handler, which does not depend on the system.

### FLServer: IRichEditOle reference across OnDestroy

Needed with the current MFC and rich edit control, whose base `OnDestroy` drops the last reference to `IRichEditOle`.
Module: FLServer (`src/FLServer/FLServerView.cpp`, `CFLServerView::OnDestroy`).

**Original.** `CFLServerView::OnDestroy` (.text:0040e170) calls `CRichEditView::OnDestroy` first. Then it calls `m_pDocument->GetInPlaceActiveItem(this)` through vtbl+0xb8. MFC's base OnDestroy calls `m_lpRichEditOle->Release()` and leaves the pointer set. With the MFC42 and riched20 of 2003 the control still held its own reference, so the following query hit a live object and returned NULL.
**Decomp.** The same calls in the same order, plus one extra `AddRef` on `m_lpRichEditOle` taken around them and released after the query. Under MFC 14 with msftedit, the base `Release` drops the last reference, and `GetInPlaceActiveItem` → `IRichEditOle::GetObject` would jump through a freed vtable when the server window is closed.
**Why.** The original's call order is kept with the modern control.

### movie.dll: the onexit table initializer returns 0

Needed with the current C runtime, which treats a nonzero result of a `.CRT$XI` initializer as a failure.
Module: movie.dll (`src/Engine/Movie/RuntimeExit.cpp`, `MovieInitOnexitTable`).

**Original.** The initializer `LAB_06acf888` allocates the onexit table and returns with the table pointer still in EAX (`06acf8ac..06acf8b6`). The VC6 runtime that the original links calls these initializers without testing their result.
**Decomp.** The function returns 0. Under the current C runtime a nonzero result of an initializer in `.CRT$XI` makes the start-up of the module fail.
**Why.** The result has no meaning in the original, and nothing else reads it.

## Different by necessity

### FLServer: `DebugLib.dll` is not built and not loaded

A library of the original that the decomp leaves out.
Module: FLServer.exe (`bin/dacomsrv.ini`, section `[Libraries]`).

**Original.** `dacomsrv.ini` lists `DebugLib.dll` between `Thorn.dll` and `RP9.dll`, so the dedicated server loads it. The client's `dacom.ini` does not list it. The library is a general developer library (version resource "Digital Anvil Component Libraries" 1.11.173): a TCP channel for debug messages (`DebugServer`, `DebugClient`, `GenericDebugMessage`) and a small HTTP server (`HTTPServer`, with an HTML builder). When it is loaded, its `DllMain` calls `WSAStartup` and registers seven component factories (`0x065D2350`); at unload it calls `WSACleanup` (`0x065D24AE`). It opens no socket and starts no thread by itself. No module of the original names any of its components or interfaces, so nothing creates them, and no setting switches them on.
**Decomp.** The library is not built, and `bin/dacomsrv.ini` does not list it. The server therefore runs without the seven unused factories and without the library's `WSAStartup` / `WSACleanup` pair.
**Why.** The library has no effect in the original game. Its listeners, if a module created them, would accept connections on all network addresses without authentication, and its message handling has memory errors. With the entry kept and the file missing, DACOM's `AddLibrary` would log "unable to find dll 'DebugLib.dll'" at every server start.

### gundll.dll: interfaces and message types the game never reaches are not rebuilt

Parts of the original that the decomp leaves out.
Module: gundll.dll (`src/Network/GunDll/GunUnused.cpp`, `GunHost.cpp`, `GunBrowser.cpp`, `GunMessages.cpp`, `MessageFactory.cpp`, `GunDP8Client.cpp`).

**Original.** The library is the client of a whole service. Besides the connection, the host registration and the server list it has interfaces for an HTTP request (`0x10002bb0`), accounts (`0x100030f0..0x100036df`), chat rooms (`0x100036e0..0x1000416f`), friends (`0x10004170..0x1000478f`) and row helpers (`0x10006e40..0x10006e7f`), nine further host methods, three further server list requests, 179 message classes of which the factory (`0x10008f80`) builds 174 from received text, and DirectPlay server and peer transports.
**Decomp.** The COM surface is the original's: `QueryInterface` hands out all eight interfaces, every vtable has the original's slots, and every slot pops the original's number of bytes and makes the original's `this` adjustment. Not rebuilt, and answering with `E_NOTIMPL` (`0x80004001`) after the precondition checks the original makes first (not initialised, not connected, no session, a null argument):

- every method of the HTTP, account, chat, friends and row helper interfaces;
- `IGunHost` `DestroySession`, `AddPlayer`, `RemovePlayer`, `GetPlayerCount`, `EnumPlayers`, `GetProperty`, `DeleteProperty`, `GetPropertyCount`, `EnumProperties`;
- `IGunBrowser` `RequestViewList`, `RequestHeaderRow`, `RequestRowPage`;
- inside the transport, the DirectPlay client's host enumeration and connection information and the endpoint's record append, which nothing in the library calls.

The DirectPlay server and peer transports, the host glue, the asynchronous connect and the WinINet code are not built.

Received messages: the classes on the game's paths are rebuilt (Connect, ConInfo, ConnectRes, ConInfoRes, HostData, HostDataRes, Page, PageRes, and the local events ConnectEv, DisconnectEv, ConnectFailedEv). Every other type the original's factory builds becomes a generic message: the same type code, the ready flag set, the parsed document, and the header the original's base class reads (none, Cx, or Cx and HR, with the same rules); the object is 0x3c bytes, and everything behind the header is zero. A caller can tell the difference in three ways: the fields behind the header read zero; a message whose class in the original refuses it for a missing or malformed field is delivered with its header; serialising it writes only `<Element header />`. The class-specific parsing does not run: a received MHostData (`0xC100`) does not initialise the shared record pool, and DsRegisterServer and DsAddServerEv (`0xA104`, `0xA300`) do not call `CLSIDFromString`.
**Why.** The game obtains `IGunConnection`, `IGunHost` and `IGunBrowser` only (DALib, `FLServer.exe` and `freelancer.exe` hold no other interface id) and calls `Initialize`, `Connect`, `Disconnect`, `GetStatus`, `GetLastError`, `DispatchQueue`, `CreateSession`, `SetProperty` and `RequestPage`. Its two readers read at most the type code of a message of another type: DALib's `CGunWrapper::Read` (`0x065c5b30`) returns 0 at once, and `CLoginMgr::Read` (`0x005ab590`) acts on PageRes (`0x7204`) only. A stock game cannot notice. The module page is [re/gundll.md](re/gundll.md).

### rpclocal: the packet classes have no field-by-field Encode and Decode

Parts of the original that the decomp leaves out.
Module: rpclocal.dll (`src/Network/RPCLocal/PacketClasses.h`, `Transport.cpp`).

**Original.** Five of the 162 packet classes keep `CDAPacket`'s own Encode and Decode slots (`0x06da13d0`, `0x06da1470`: the two-byte header and nothing else); the other 157 override both with codecs that write and read the payload field by field (for example `LAB_06d91ed0` / `LAB_06d92350`), with a hardpoint-name dictionary (`FUN_06da2980`, `FUN_06da2a80`) for the create-object packets.
**Decomp.** Every class keeps `CDAPacket::Encode` and `CDAPacket::Decode` (`Transport.cpp`), which write or read the header only and return 0; the dictionary is still built (`RPCBuildHardpointDictionary`, `WireCreateObject.cpp`) and nothing reads it.
**Why.** Nothing calls these slots on an rpclocal packet: the local client and server hand packets to each other by pointer, and only RemoteClient and RemoteServer encode and decode, on packets from their own factories.

### Common.dll physics step: x87 intermediates held in a `double`, angles can differ in the last bits

The result of a trigonometric call inside the physics step can differ from the original's in the last bits.
Code: `src/include/Math/X87Trig.h` (`X87Sin`, `X87Cos`, `X87Tan`, `X87Atan` and the `...F` variants), `src/ThirdParty/IVP/ivp_physics/ivp_environment.cpp` (`IVP_Sim_Unit_Manager::simulate_variable_time_step`).

**Original.** `FUN_06360a40` sets the x87 precision control to a 64-bit significand for the whole simulation step. The original inlines `FSIN`, `FCOS`, `FPTAN` and `FPATAN` at each call site. An intermediate value that feeds the instruction stays in an x87 register at 64 bits.
**Decomp.** The helpers execute the same instruction and round the result once, to the width the original stores it at. Their argument is a `double`, though. A value that the original keeps in a register at 64 bits reaches the instruction rounded to 53 bits, because the compiler has no 80-bit type. An angle that comes out of a trigonometric call inside the step can therefore differ from the original's in the last bits (up to about 11 bits of the original's 64-bit significand are not in the argument). Outside the step, the precision control rounds such values to 24 or 53 bits, and a `double` holds them exactly. No visible effect is known. A physics run does not reproduce the original's values bit for bit.
**Why.** Holding the values at 64 bits would need 80-bit arithmetic in the source, which the compiler does not offer.

### alchemy.dll: sine and cosine of the particle angle on CPUs without SSE come from the CRT

On a CPU without SSE a billboard corner can differ from the original's in the last bits.
Code: `src/Engine/Alchemy/AlDrawContext.cpp` (`ComputeSinCosFpu`).

**Original.** `FUN_0623f6b0` computes the cosine and sine of a particle's angle with `FCOS` and `FSIN` and stores them as floats. It is used only when the CPU has no SSE; otherwise `FUN_0623f590` (the SSE polynomial, reproduced as `ComputeSinCosSse`) is used.
**Decomp.** `ComputeSinCosFpu` calls `std::cos` and `std::sin` on the float angle. For angles below 2^63 in magnitude the cosine is the same, and the sine differs for four angles (two under a 53-bit precision control) by one unit in the last place, at most 6e-8. For larger angles `FSIN` and `FCOS` return the angle unchanged, the CRT functions a value between -1 and 1. The values only scale the corner offsets of billboards. Every CPU that runs the supported Windows versions has SSE, so the function is not reached there.
**Why.** The x87 instructions have no C++ form with the same result bits.

### Thorn camera property animation: fields interpolated with the progress rounded to float

An interpolated camera field can differ from the original's in the last bits when the x87 precision control is wider than 24 bits.
Code: `src/Engine/Thorn/ThornEventPlayback.cpp` (`InterpolateCameraProps`, called from `CThornEvent::TickCameraPropAnim`).

**Original.** The CAMERA PROP ANIM tick keeps the event's progress, an 80-bit x87 value, in a register and computes each selected field (field of view, aspect, near and far clip distance) as `(target - captured) * progress + captured`. Only the field is stored as float.
**Decomp.** The progress is rounded to float first, and each field is computed from that float in C++. Under the client's 24-bit precision control the progress has at most 24 significant bits, and the fields are identical to the original's. Under a 53- or 64-bit precision control a field differs by at most 1.2e-4 for values below 2048, and by up to 2.4e-4 with a directed rounding mode; relative to a field that lies near zero by cancellation, up to 6.6e-3. The fields set the field of view and the clip distances of the Thorn camera (the aspect is stored only) and the cameras linked to it.
**Why.** The 80-bit progress has no C++ type, and the interpolation in C++ takes it as float.

### Thorn, Shading, IVP, network codecs, sound: floating-point code in C++ that differs only on inputs or x87 modes the game does not produce

A result can differ from the original's only for the inputs and x87 modes listed below, none of which the game produces.
Code: `src/Engine/Thorn/SplineMath.h`, `ParamCurve.cpp`, `SplinePath.cpp`, `SplineQuaternion.cpp`, `ThornEvent.cpp`, `ThornEventPlayback.cpp`, `ThornLuaLoadParser.cpp`, `ThornSceneHelpers.cpp`, `lua32/src/lobject.c`, `lua32/src/lvm.c`, `lua32/src/lib/lmathlib.c` (`math_sqrt`); `src/Engine/Shading/TextureLibrary.cpp` (`PlaybackDuration`, `TexturePlayback::Advance`); `src/ThirdParty/IVP/ivp_physics/ivp_environment.cpp` (`IVP_Sim_Unit_Manager::simulate_variable_time_step`); `src/Network/RemoteCommon/CommonPacketCodecs.cpp` (`RPCUpdateQuantize`); `src/Freelancer/Client/Common/Audio/ClientSoundArch.cpp` (`CSpatialSource::Update`).

**Original.** These functions use x87 instructions directly.
**Decomp.** They are C++ expressions of the same operations in the same order, compiled to x87 code (`/arch:IA32`). For every other input the results and the raised exception flags are the original's. The exceptions:

- A signalling NaN meets another NaN in one operation (Thorn vector, quaternion and interpolation helpers, the curve tangents): the resulting NaN can have another payload or sign. Arithmetic, Lua numbers and `atof` produce only quiet NaNs.
- Under a 24-bit precision control, a count of 2^31 or more: Shading `PlaybackDuration` (the frame count), Thorn `SampleParameter` with a step other than 0.0625 (every caller passes 0.0625), `GetLightDoubleProbe` (the index). The counts are sizes of containers in a 32-bit process.
- Under a 64-bit precision control: Shading `TexturePlayback::Advance` compares and stores the elapsed time rounded to double, and Thorn `CrossLookAtVector` can round a product once more. The game sets that precision only inside the physics step, which runs no Shading or Thorn code.
- `simulate_variable_time_step` sets the 64-bit precision with `__control87_2`, which leaves a caller's control word with the reserved precision encoding 01 unchanged. Nothing in the game or the CRT sets that encoding.
- Lua `math_sqrt` differs by one unit in the last place under a directed rounding mode. The game leaves round-to-nearest set while scripts run.
- With x87 exceptions unmasked (the client's `+X` switch, FLServer's exception option) the same inputs trap, but the trap can come at another instruction, and with another exception code when several operands fault (for example in the position update of a sound source). The UPDATEOBJECT quantizer (`RPCUpdateQuantize`) can store the packet's write pointer before or after the trap. Lua's number parser (`LuaParseSignedNumberObject`) has no `FWAIT` after its store, so a pending trap is reported at the next x87 instruction. The process ends at the trap in both forms.

**Why.** An exact form for these inputs would need the instructions as assembly.

### Float copies through the x87 stack are plain assignments

A copied float can differ from the original's only when it holds a signalling NaN.
Code: `src/Engine/Thorn/ParamCurve.cpp` (`ConstructHermiteRecord`, `CParamCurve::ReplaceKey`), `src/Engine/Thorn/ThornEventPlayback.cpp` (`ReadColumn`), `src/Engine/Thorn/ThornEntity.cpp` (`ApplyPsysSparam`), `src/Engine/Thorn/ThornLuaLoadParser.cpp` (`ReadVec3Complete`), `src/Engine/Thorn/ThornSceneHelpers.cpp` (`Transpose9`), `src/Engine/Shading/TextureLibrary.cpp` (the frame rectangles in `CTextureLibrary::LoadLegacyTextureRecord`), `src/Engine/Shading/Material.cpp` (`ReadSinglePassWord`), `src/Network/RemoteCommon/RPCWireStream.h` (`RPCWireStream::PutFloat`, used by every encoder that writes a float field), `src/Network/RemoteCommon/ServerChannelCodecs.cpp` (`RPCServerCreateObjectRead`), `src/Network/RemoteCommon/ServerChannelCodecs01To1F.cpp` (`CDAPDamageSpaceObj::Decode`, the double of `CServerCharSelectVerifiedPacket::Encode` and `RPCServerCharacterRecord::FillFromInfo`), `src/Network/RemoteCommon/EquipmentCodecs.cpp` (`RPCServerEquipHandleFromVector`), `src/Network/RemoteClient/ClientImpl.cpp` (`CClientImpl::SendCommonPlayerTradeAddTradeEquip`), `src/Network/RemoteClient/ClientImplServerChannel.cpp` (`CClientImpl::SendServerSetAddItem`, `SendServerAdjustAttitude`, `SendServerSetHullStatus`, `SendServerObjectCargoUpdate`, `SendServerSetMusic`, `SendServerSendComm`), `src/Network/RemoteClient/FLServerPacketHandler.cpp` (`DispatchClientPacket`, the UPDATEOBJECT throttle), `src/Network/RemoteServer/IServerImpl.cpp` (`ReqHullStatus`, `ReqAddItem`, `ReqModifyItem`, `AddTradeEquip`, `ReqDifficultyScale`), `src/Network/RemoteServer/ServerPacketReceivers.cpp` (`RPCHandleIncomingPacket`, UPDATEOBJECT; `RPCHandleServerPacket`), `src/Freelancer/Client/GameFlow/RoomCamera.cpp` (`CRoomCamera::SetZNearValue`).

**Original.** These functions move a float (in two places a double) by loading it onto the x87 stack (`FLD`) and storing it (`FSTP`). A signalling NaN is stored as a quiet NaN, and the load raises the invalid-operation flag, which traps when x87 exceptions are unmasked (the client's `+X` switch, FLServer's exception option).
**Decomp.** The copy is a C++ assignment. The compiler emits `FLD`/`FSTP` as the original does, or an integer move, which keeps a signalling NaN as it is and raises no flag. The Debug builds always use `FLD`/`FSTP`. Every value other than a signalling NaN is stored with the same bits. Where the copied value later enters arithmetic or a comparison (the columns that `ReadColumn` reads feed the cross product in `BuildAxisFrame`), a signalling NaN is quieted and raises the flag there. Arithmetic, Lua numbers and the text conversions never produce a signalling NaN. Raw words read from a file (the frame rectangles and single-pass words of Shading), uninitialised memory (a matrix column that `BuildAxisFrame` leaves unwritten) and the float fields of a received packet can hold one.
**Why.** An exact copy of a signalling NaN needs the instructions as assembly or a bit-level emulation.

### Star lens flare: bead and spine vectors grow in other steps than the original's, the bead draw order follows heap addresses

The draw order of the beads can differ from the original's for the same star.
Code: `src/Freelancer/Client/Space/Environment/StarSphere.cpp` (`StarFXChild40::PushBead`, `StarFXChild40::PushSpine`, `StarFXChild40::LensFlareLoadFromINI`).

**Original.** The bead pointer vector (`FUN_00537260`) and the spine record vector (`FUN_005126f0`) grow like the VC6 vector: the new capacity is the size plus the larger of the size and one (1, 2, 4, ...). Each bead is a separate heap block. After loading, the bead pointer list is sorted by pointer value (`FUN_00512b00`), so the beads are drawn in the order of their heap addresses.
**Decomp.** The vectors start at a capacity of four and double. Each bead is still a separate heap block, and the list is sorted by pointer value as in the original. The heap calls in between differ from the original's, so the allocator can place the blocks in another order, and the beads of a star can then be drawn in a different order. They are additive highlights, so the difference is a barely visible change in the image where they overlap.
**Why.** The order follows from the state of the allocator, which the decomp cannot reproduce.

## Additions for testing and for server logs

### Client: single-instance guard can be switched off in freelancer.ini

Setting: `allow_multiple_instances` of the `[Developer]` section of `freelancer.ini`; without it the client behaves as the original. The section and its other keys are described in [developer_switches.md](developer_switches.md).
Module: freelancer.exe (`src/Freelancer/Client/Core/Main.cpp`, `WinMain` and `ClientAllowsMultipleInstances`, original `FUN_005b2f50`).

**Original.** `WinMain` starts with `CreateMutexA(NULL, FALSE, "FreelancerClient")` (.text:005b2f87..005b2fac). A null handle, or `GetLastError() == ERROR_ALREADY_EXISTS` (0xb7), jumps to the exit (LAB_005b3385) and returns 1. Only one client runs per machine.
**Decomp.** The mutex is created at the same place. When it already exists (or the handle is null), the decomp does not exit there. It builds the folder path of the program and changes the current directory to it, which is what the original does next as well, and then decides by the key in `Freelancer.ini` of that folder (`bin/freelancer.ini` carries it commented out). If the key is missing or false, the client closes the mutex handle and leaves `WinMain` with 1. If it is true, the client carries on. A refused second client does nothing between the mutex and the exit except the change of directory and the read of the key.
**Why.** To test multiplayer by running several local clients against one FLServer. The key is read after the change of directory because the ini file is named relative to the program's folder.

### Common, RemoteClient: the server's log says which client filled the string pool

Always on; one more log line.
Module: Common.dll (`src/Game/Common/Text/StringCache.cpp`, `StringAlloc` and the export `StringCacheSetSource`), RemoteClient.dll (`src/Network/RemoteClient/Transport.cpp`, `CRemoteClientProxy::OnReceive`).

**Original.** `StringAlloc` (Common `06333ca0`) copies every new name into one static pool of 0x180000 bytes. When the pool is full it writes "StringCache overflow! (1536 KB)" to the log on every failing call (`06333dc5` for interned names, `06333d02` for temporary ones) and returns the shared empty string. The line does not say where the names came from.
**Decomp.** Common counts, per source, the strings copied into the pool and their bytes. Source 0 is everything not attributed to a client: the game's own data, the whole of single player and the client process. Sources 1 to 128 are the connection ids of RemoteClient.dll, which sets the source with `StringCacheSetSource` while it decodes and handles one client's message and sets it back to 0 afterwards (the source is per thread, so FLServer's window thread is never counted against a client). The original's line is written as before. The first time the pool is found full in a process, one more line follows through the same log function and level: `StringCache full: game data <bytes> bytes in <n> strings, clients <bytes> bytes in <n> strings; most from client <id>: <bytes> bytes in <n> strings`, with up to two further clients in descending order of bytes. `StringAlloc`'s results, the pool and its cursors are unchanged.
**Why.** A client can fill a server's pool with invented hardpoint names (see [network_hardening.md](network_hardening.md)); the decomp keeps the original's handling and names the client in the log.

## Minor: defined results where the original's are undefined

### Server.dll: chat commands on std::wregex instead of GRETA

Code: `src/Game/Server/FLChatServer.cpp` (`Server_SubmitChat`).

**Original.** `IServerImpl::SubmitChat` (`0x06d191b0`) tests `CMP [ESP+0x24],ESI` (`.text:06d193f8`) before the command pass. The slot is the third output argument of `BinaryRDLReader::extract_text_from_buffer`, which that function (Common `0632a8a0`) does not write and nothing in the frame writes before. Whether a message that starts with '/' runs a command therefore depends on what the stack held.
**Decomp.** The variable starts at 1, so the test reduces to `s_ChatText[0] == '/'` (`.text:06d19402`): every message that starts with '/' goes through the command pass. The commands are matched with `std::wregex` in place of the original's statically linked GRETA (`FUN_06d1be80`, `FUN_06d1f300`), set up to give the same matches for the eight patterns.

### All modules: indeterminate stack bytes are written as zeros

**Original.** Some bytes of a local record, a constructed object or an out-parameter are not written on some path: padding, field tails, members that a constructor leaves, locals that a failed call or a missing ini key does not fill. Their value is whatever the memory held.
**Decomp.** It writes 0, or the start value named in the list below.
**What a run shows.** Where the bytes go into a network packet or a file, the original sends or writes what the memory held, and the decomp sends or writes the fixed value. Where code reads them, the original goes on with what the memory held, and the decomp with the fixed value, which is one of the values that memory can hold. The packet bytes that the original does write are unchanged (see [re/packet_format_quirks.md](re/packet_format_quirks.md)).

Sent in a packet:

- Server.dll, `Server_NotifyRepChange` (`src/Game/Server/PubReputation.cpp`): the affiliation (`+0x08`) in multiplayer. RemoteClient.dll copies it into `SETREPUTATION` and sends it when it is not -1.
- Server.dll, `IServerImpl::CharacterSelect` (`src/Game/Server/IServerImpl.cpp`): `+0x04` (the attitude) of the `SETREPUTATION` argument, which RemoteClient.dll sends in multiplayer.
- Server.dll, `CharacterSet` (`src/include/Server/CharacterSet.h`): `SaveFailureCount`, which `CharacterInfoReq` does not write when its flag is set. RemoteClient.dll sends it in multiplayer, and the client reads it.
- Common.dll, `CCostumeHint::CCostumeHint` (`src/Game/Common/Bases/BaseProperties.cpp`, `06311370`): the accessory ids past the count. `Serialize` copies the whole costume, and in multiplayer it goes into the `LOADHINT` packet.
- freelancer.exe, `ClientObjDB_UpdateRemotePhysics` (`src/Freelancer/Client/Space/Objects/ClientObjDB.cpp`): `+0x28` of `SPObjUpdateInfo`, which RemoteServer.dll sends to the server.
- freelancer.exe, `RequestPlayerBestPath` (`src/Freelancer/Client/Space/PlayerSpawn.cpp`): bytes `+0x09..+0x0b` of the request, which RemoteServer.dll copies into the packet.

Written to a file:

- Server.dll, `PlayerData::SerializeToFile` (`src/Game/Server/CharacterFile.cpp`, `FUN_06d4ccd0`): the orientation copied into the character record. Only the `rotate` branch writes it; when that branch does not run (the character is docked, or its ship is not found), the original copies nine stack dwords into the record, and the decomp copies zeros. On a missing reputation vibe, `Vibe::Get` writes none of its out-parameters. The original then hands an unwritten stack word to `WideToHex` as the name pointer and writes unwritten affiliation, rank and relation count into the file. The decomp starts the name pointer at null, on which `WideToHex` faults, and the other three at `0xffffffff`, 0 and 0, which are therefore never used.
- Content.dll, `CActNNPath::CActNNPath` (`src/Game/Content/Missions/MissionAct.cpp`): the position (`+0x0c`) of an action that gives neither a position nor a label and system, or whose object look-up fails. `Execute` copies it into the mission's NN path, which the save game holds.
- Content.dll, `MissionRandEncRespawn` (`Priority`) and `CMissionObject` (exit gate) (`src/Game/Content/Missions/MissionObject.h`): a `[MsnRandEncSave]` without `ol_priority` keeps the start value and writes it back as `ol_priority`; an NPC that jumped alone before any player jump is saved with the exit gate as `arrival_obj`.
- Content.dll, `CMissionObject::SnapshotVibeInfos` (`src/Game/Content/Missions/MissionObjectSave.cpp`): the reputations of the label rows, which go into the save game's `[MsnVibeInfo]`.
- Content.dll, `CRandomMissionData` (`src/Game/Content/RandomMissions/RandomMission.h`): `random_seed` (`+0x64`). A save without the key keeps the start value, writes it back and seeds `srand` with it.

### All modules: guards against faults the original also has

About 300 places of the original read through a pointer that can be null, use an allocation that can fail or a lookup that can miss, index an array with a count or index that can be out of range, copy, format or store without a bound, loop on a state that does not move on, use memory that has been freed, or return a value they never set. The decomp tests these cases:

- A null pointer, a failed lookup or a failed allocation makes the function skip the element, refuse the request, return the result it gives for its other failures, or leave the case out of a list. Where the case comes from data (a file, a save, a packet), one line in the log names the file, section or id, as [crash_offsets.md](crash_offsets.md) shows for the cases of the community's crash list.
- A copy, format or store stops at the end of its buffer: a longer text is cut, further entries are ignored. In a few places the buffer is larger than the original's instead: the binary ini reader joins the parameters of a value into 0x1000 characters (original 0x100) and reads a line into 0x2000 bytes (original 0x100), and the log formats a comment into 0x400 bytes (original 0x100). Among the bounded copies are the error log hook of Common.dll (`FdumpHook`, a bounded `_vsnprintf`) and `ParseGUID`, which omits the original's unread copy of the string tail.
- A count or index outside its array is clamped or treated as "nothing found"; a loop that does not move forward ends.
- A block is freed once and not read after it is freed; an error path frees what it allocated.
- An empty interface slot or a function that leaves its result unset returns a fixed value. A plugin can see some of these values: `pub::Reputation::GetAttitude` and `SetAttitude` of Server.dll return -3 for an unknown second vibe, where the original returns a leftover address or float bits.

On the normal path the code does what the original does: the same calls in the same order, the same results, the same packet and file bytes. The case a guard covers either crashes or damages memory in the original, or gives a result that depends on what memory held, so there is no defined behaviour to reproduce. About 100 of the places are the ones of the community's crash list in [crash_offsets.md](crash_offsets.md). Most places carry a comment at the test that says which state it covers. Guards that change what a run of the stock game shows are listed as fixes in [retail_bugs_fixed.md](retail_bugs_fixed.md), among them the two hangs of the original server on stock data (GA-207, GA-208).

### Client: the sound archetypes' memory is freed at shutdown

Module: freelancer.exe (`src/Freelancer/Client/Common/Audio/ClientSoundArch.cpp`, `ShutdownClientSoundArch`, original `FUN_0042b4d0`).

**Original.** At shutdown every sound archetype is released until its count is 0, and the set is emptied. The archetype objects and the file data they hold stay allocated until the process ends.
**Decomp.** After the same releases, the decomp frees each archetype's file data and the archetype object, then empties the set.
**Why.** Nothing uses the memory after this point, and freeing it keeps the memory checker's report of the debug builds free of these blocks. A player notices nothing.
