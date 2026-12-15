# Deviations from the original

This page compares the original Freelancer with a fresh installation of the decomp. For example, the original starts in exclusive full screen and plays the opening movies. The decomp opens a borderless window at desktop resolution and goes straight to the main menu.

- [Default settings](#defaults-that-differ-from-the-original) compare the two games and give the INI values for restoring the original behaviour.
- The [weapon group example](#weapon-group-controls) shows how the same actions can leave you with different saved groups.
- [Always-on improvements](#always-on-modern-improvements) and [fixes](#fixes-always-on-and-opt-in) explain which changes are built in and which require a switch.

The default changes leave the economy, AI, physics, save format and multiplayer protocol compatible with the original. A decomp client can play on an original server and vice versa.

For individual defects, see [fixed bugs](retail_bugs_fixed.md) and [retained bugs](retail_bugs_kept.md). Technical references cover [packet format quirks](re/packet_format_quirks.md), [why original binary plugins are incompatible](dll_inventory.md#plugins-and-mods-built-for-the-original) and [source changes with identical results](code_style.md#forms-that-give-the-same-result). Comments in `src/` refer to entries here by heading.

## Player-visible changes

### Client: the game starts in a borderless window that covers the monitor

**Original.** The game starts in exclusive full screen at the resolution you chose in Options. Use `-w` or `+f` for a framed window. Alt+Enter switches between the two modes. The gamma slider only works in exclusive full screen because Direct3D applies the device gamma ramp there.

**Decomp.** Choose `[Display] mode` in `decomp_extended.ini`. Options has no mode selector.

- `borderless` (default) covers the monitor selected by `[Graphics] adapter` at its native resolution. Alt+Tab switches applications without resetting the graphics device. While the game has focus, it covers the taskbar and confines the cursor with `ClipCursor` and DirectInput.
- `window` opens the original framed window.
- `fullscreen` restores exclusive full screen.

The command line takes precedence. Use `-w` or `+f` for a framed window and `-f` for exclusive full screen. Alt+Enter switches between a framed window and the configured full-screen mode. Starting in exclusive full screen also makes Alt+Enter use that mode.

In borderless mode, Options lists only the monitor's resolution. The client keeps `PerfOptions.ini [Display] size` for the other two modes. If borderless mode fails, the client tries a framed window, then exclusive full screen, and logs the fallback in `FLSpew.txt`.

The gamma slider works in both windowed modes. RP9 applies the ramp with a pixel shader 2.0 pass before presenting the frame. Exclusive full screen still uses the device ramp. Screenshots on a secondary monitor capture that monitor's area.

**Source.** freelancer.exe (`src/Freelancer/Client/Core/RenderMgr.cpp`, `Window.cpp`, `EngineInit.cpp`, `Widescreen.cpp`, `PerfOptions.cpp`) and RP9.dll (`src/Engine/RP9/WindowGamma.cpp`, `RP9.cpp`, `Texture.cpp`).

### Client: widescreen resolutions, Hor+ cameras (WIDESCREEN)

The original client offers only 4:3 resolutions. On wider displays the decomp keeps the same vertical view and shows more at either side (Hor+). This change is always on.

- The settings page holds five fixed 4:3 resolutions, each at 16 and 32 bit (`Create`, `FUN_004a9790`, `0x004a982f..0x004a98bc`). The selection is identified by width and colour depth.
- It accepts a device mode only when `Width * 3 == Height * 4` (`FUN_004af120`).
- Cameras store a horizontal half-angle and derive the vertical one from the viewport aspect (`FUN_0040fd60`, `FUN_0040f8c0`, `FUN_00556ce0`, `FUN_0041a140`).

On a wide screen the picture therefore loses its top and bottom, and the Win3D interface (camera `DAT_0067dbf8`) is cropped.

The decomp adapts the camera, resolution list and interface to the screen.

- For a full-width viewport the client treats the stored horizontal half-angle as the 4:3 value. It multiplies the tangent of that angle by `surface aspect / (4/3)` (`src/Freelancer/Client/Core/Widescreen.h`). The inverse conversions divide by the same factor. The target, comm, nav map and preview windows keep the original projection. Letterboxing crops only the height. The bars disappear above 1.85:1.
- The interface stays 4:3 in the centre, scaled by height. Code that tied its scale to the surface width takes `WidescreenEquivalentSurfaceWidth` instead. This covers font selection (`FUN_00416110`, `FUN_00416f50` and their cache key), the HUD bands (`FUN_004d5410`), contact captions, the steering circle, lead markers, the ticker, the nav map and the cursor. The loading picture is drawn 4:3 in the centre.
- Options builds its resolution list in this order. If there are more than 32 entries, it drops the smallest resolutions matching the desktop aspect ratio first.
  1. Every resolution of at least 800×600 within 1 % of the desktop's aspect ratio (e.g. 1366×768 on 1920×1080), ascending, including modes above desktop size (omitted if the desktop is narrower than 4:3).
  2. Any of the original's five 4:3 modes (800×600, 1024×768, 1152×864, 1280×960, 1600×1200) reported by the device and not already listed.
  3. The currently running resolution, if not already listed.
- In a framed window, resolutions whose window plus frame exceed the desktop work area are omitted (except the active mode). On devices with more than 16 MB of VRAM each resolution is listed once at 32-bit (with a 16-bit entry only if currently active); on smaller devices modes are 16-bit as in the original. Selections match by width, height and colour depth, and the mode lookup (`FUN_004af120`) accepts any aspect ratio. The Defaults button chooses 1024×768×32 (with hardware T&L, else 800×600) or the first listed 800×600 entry; without a saved `[Display] size`, fullscreen starts at the desktop resolution when it is at least 800×600 and ≥4:3 on a >16 MB device.
- Options scans the display modes once when it opens. General reuses that list when the opening slide or a tab flip finishes. Repeated driver queries used to stall the last frame of the transition.
- Corner HUD windows sit at the screen edges. `HUD_Status` goes to the right. `HUD_Target`, `HUD_ContactList` and the comm window `HUD_Receiver` go to the left. The NeuroNet buttons `NN_MainButton` go to the right. In the main menu the buttons go to the left, `Version` to the right and the logo to the left edge.
- The world positions of those windows do not change. While a window is drawn, updated or receives the mouse (Win3D bypasses in `Win3D.cpp`), the Win3D camera `DAT_0067dbf8` is shifted (`src/Freelancer/Client/Space/HUD/WidescreenHUDShiftScope.cpp`). Meshes, Project/Unproject and mouse rays therefore agree at any depth. Centred children (`SpecialModeText*`, `ScaledBackground`) are not shifted.
- `RendComp` uses the tangent of the original 4:3 half-angle for model detail (`src/Engine/RendComp/RenderManager.cpp`). At the same screen height, both aspect ratios select the same models.

![Planet Manhattan at 4:3 and 16:9 with the corner HUD windows at the screen edges](media/deviations/widescreen_pair.png)

Both images show the same frame at 1200 ? 900 (left) and 1600 ? 900 (right). The wider view includes more of Manhattan without cropping the top and bottom.

**Limitations.** Full-screen 2D images still stretch, except for the loading screen. Elements inside corner windows that use pixel offsets from the surface width bypass the camera shift.

### Always-on modern improvements

These changes to the client, renderer and server are built in. There are no switches for them in `decomp_extended.ini`.

- **First launch** (`src/Freelancer/Client/Core/PerfOptions.cpp`). The original times the CPU and lowers graphics settings on slower machines. The decomp skips the benchmark and uses the fast CPU preset.
- **Bases and cutscenes** (`src/Freelancer/Client/GameFlow/GF.cpp`). The performance slider used to cap these scenes at 20 or 30 fps. Only the overall `[Graphics] max_fps` cap remains.
- **Planets and suns** (`src/Engine/RendComp/SphereMeshPlugin.cpp`). The original simplifies sphere meshes with distance. The decomp keeps the finest mesh so the outline no longer changes abruptly.
- **Mouse wheel** (`src/Freelancer/Client/Interface/Win3D.cpp`, `ScrollControl.h`, `UIScroll.h`). The original ignores the wheel over lists and info cards. The decomp scrolls the list, info card or chat history under the cursor.
- **Load and save buttons take clicks over their whole width** (`src/Freelancer/Client/NeuroNet/NNLoadSave.cpp`). In the original, clicks near the edges of a visible button can miss. The decomp increases the clickable half-width from 0.089 to 0.13.
- **Save names and timestamps** (`NNLoadSave.cpp`). The original reserves a fixed width for the date and time. A four-digit year can push the minutes out of view. The decomp makes room for the timestamp and shortens long names with an ellipsis in the list. The full name stays in the save.
- **Text input indicator.** The original shows a grey circle beside text fields even when the input method editor (IME) is inactive. The decomp hides the idle circle. When entering text with an IME, for example Chinese characters, you still see the active mode and candidate list.
- **Sub-target arrows** (`src/Freelancer/Client/Space/HUD/HUDTarget.cpp`). The original shows the arrows only for capital ships. The decomp also shows them on fighters and freighters with targetable equipment. In both games you can cycle through these targets by key.
- **Ships filter** (`src/Freelancer/Client/Space/HUD/HUD_ContactList.cpp`). Other players used to appear only under Important and All. They now appear under Ships too.
- **Net worth** (`src/Freelancer/Client/NeuroNet/NNPlayerInfo.cpp`). The player information page used to show net worth only in single player. It now shows it in multiplayer too.
- **Group members and trade requests** (`src/Freelancer/Client/Space/Environment/StarSys.cpp`, `ClientShipGameobj.cpp`, `HUDTargetableObjects.cpp`, `NNHelp.cpp`). The original can mark a group member as an enemy because of their reputation. The decomp treats them as neutral for attack markers, battle music and nearest-enemy targeting. The information window says `GROUP MEMBER`. For group members and players requesting a trade, the cursor matches the pink or purple contact list entry.
- **Crash reports** (`src/Freelancer/Client/Core/Main.cpp`, `src/FLServer/CrashReport.cpp`). The original waits up to 60 seconds for `dxdiag.exe` to produce a hardware report for Dr. Watson. The decomp skips this step.

### Defaults that differ from the original

Module: freelancer.exe, RP9.dll.

The tables compare 32 settings with the original game. Together with display mode and the number of lights per object, these make 34 client defaults that differ. You can change any of them independently of the server.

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
| Trade lane entry sound | Can play while the ship is still turning towards the ring. | Waits until the player joins the lane. | `[Fixes] tradelane_entry_timing = false` |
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
| Ships and small solar objects | The default draw range is 20 km. | The default is 60 km. | `[Space] default_draw_range = 20000` |
| Object search | The renderer looks for nearby objects within 10 km of the camera. | Searches within 30 km. | `[Space] object_query_range = 10000` |
| Ships, equipment and stations | Switch to simpler models at distances specified in the game data. | The client triples those distances before applying the detail option. | `[Graphics] lod_range_scale = 1` |
| Particles and beams | Disappear beyond the effect's visibility distance. | Remain visible up to three times that distance. | `[Effects] distance_scale = 1` |
| Asteroid fields | The detail setting controls how far around the camera the game fills the field with asteroids. | Fills three times as far at each setting. | `[Asteroids] distance_scale = 1` |
| Characters in bases and cutscenes | Use simpler models as the camera moves away. | Keep the same detail up to 15 times farther away. | `[Graphics] character_detail_scale = 1` |

The camera's far plane is 1 km beyond the draw range. If a system sets `space_farclip`, that value sets the far plane and the draw range ends 1 km closer. The object search has its own limit. A ship 40 km away is within the default 60 km draw range but outside the 30 km search.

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

Newark Station from 700 m with the original filtering and detail settings (left) and the decomp defaults (right). The enlargements show how anisotropic and trilinear filtering preserve the tower's panel lines at a steep angle. Both captures omit anti-aliasing because reading back the frame requires a back buffer without multisampling.

### Background audio

Original Freelancer mutes the game when another window has focus. The decomp keeps this default. To hear the game at half the normal signal level, set `inactive_volume = 0.5` under `[Sound]` in `decomp_extended.ini`. Use `1` for full volume or `0` for silence. Returning to the game restores the original mix.

An explicit `inactive_volume` overrides `mute_when_inactive`. Existing configurations with `mute_when_inactive = false` still play at full volume when the new key is absent. Single-player pause and rendering settings are independent of volume.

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

### Spotlight falloff in base interiors

**Original.** Some Thorn spotlights use the same angle for the fully lit inner cone and the outer edge. On modern Windows this can leave the underside of a ship brightly lit and cast sharp black bands across faces. Both are visible when Trent first meets Orillion on the Osiris.

**Decomp.** For these spotlights the client divides the inner angle by 1.75, following [BC46's lighting fix for Freelancer: HD Edition](https://github.com/FLHDE/fl-lighting-bug-fix). Light now fades toward the original outer edge. Spotlights with separate inner and outer angles keep their scripted values.

### Client: an object is lit by up to 8 lights

**Original.** The client sorts lights by range and uses the four with the longest reach. In New York (`Li01`), the system light and three planet and moon lights can fill all four slots. Nearby explosions then have no effect on the ship's lighting.

**Decomp.** The client uses up to eight lights, leaving room for nearby effects. Set `[Lighting] object_light_count = 4` to restore the original limit. The setting accepts 1 to 8. Eight is a common `MaxActiveLights` value for Direct3D 9 fixed-function lighting. The client cannot query the device limit here.

**Source.** `src/Freelancer/Client/Space/SceneObjDraw.cpp`, `StarSysApplyObjectLighting` (original `FUN_005554d0`, which calls `FUN_00537f40(slots, 4, ...)`).

![The ship and debris look warmer with eight lights. The difference image isolates the extra lighting.](media/deviations/object_lights_pair.png)

Six ships explode 30 m from the player in the New York Badlands. Compare four lights (left), eight lights (centre) and the difference (right).

See the guide [Object lights and beam lights](architecture/object-lights-and-beam-lights.md).

## Fixes: always on and opt-in

The [full list of fixes](retail_bugs_fixed.md) describes the original behaviour, the correction and where you can see the difference.

**Always-on fixes.** A dash in the key column means the fix is built in. These include crashes, hangs, memory corruption, missing effects and sounds, interface defects and server bugs.

**Trade lane entry.** Set `[Fixes] tradelane_entry_timing = false` to restore the original sound timing.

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

The original executables don't declare DPI awareness. Above 100% desktop scaling, Windows can stretch the picture, report a smaller desktop and scale the cursor coordinates. The game's resolution list may then omit the actual desktop mode.

Both decomp executables declare system DPI awareness. Windows uses the desktop resolution for the game and server windows (`<Manifest><EnableDpiAwareness>true` in `src/Freelancer/Freelancer.vcxproj` and `src/FLServer/FLServer.vcxproj`).

### Client: the frame cap's wait raises the timer resolution to 1 ms

At 200 fps the client has 5 ms per frame. If it finishes early, the original frame limiter (`FUN_0042d770`) calls `Sleep(1)` between time checks. With the default Windows timer interval, that call can take about 15.6 ms. Even with vsync off the game can end up at 60 fps or less.

`TickFrameTimer` (`src/Freelancer/Client/Core/FrameTimer.cpp`) calls `timeBeginPeriod(1)` before its first sleep. The finer timer resolution lasts until the process exits. Each sleep typically takes 1 to 2 ms. With `[Graphics] frame_cap_sleep = false`, the limiter neither sleeps nor changes the timer resolution.

### freelancer.exe: large address aware

The original client has 2 GB of address space, which mods with large textures and models can exhaust. On 64-bit Windows the decomp client can use 4 GB. `src/Freelancer/Freelancer.vcxproj` sets `<LargeAddressAware>true` (`/LARGEADDRESSAWARE`). FLServer.exe is unchanged.

### SoundManager / SoundStreamer: Fraunhofer ACM (decode only) (SOUND-ACM-DECODE-ONLY)

The original looks for the exact driver name `Fraunhofer IIS MPEG Layer-3 Codec (advanced)` (`SoundManager.dll` `LAB_06ee8c60`, `SoundStreamer.dll` `LAB_06ef3f10`). Windows now supplies the driver as `Fraunhofer IIS MPEG Layer-3 Codec (decode only)`, so the original lookup can fail even though the driver can decode the game's audio.

Both modules now use `AcmDriverSearchCallback` in `src/include/SoundManager/AcmMp3Driver.h`. It selects the first driver matching either name. ACM still opens and decodes the files. Other MP3 codecs remain unsupported.

### DALib: IPv6 host enumeration answers dropped

DirectPlay 8.1 returned only IPv4 addresses. The original `EnumerateHosts` (`.text:065c2870`) calls `IDirectPlay8Client::EnumHosts` without a hostname and queues every reply. `CLoginMgr` (`005acea9..005acf78`) parses the hostname with `inet_addr`. `CRemoteServerImpl::Connect` then builds `x-directplay:/hostname=<host>;port=<n>`.

Current DirectPlay can also return IPv6 addresses. A link-local `fe80::?` address without a scope ID fails the IPv4 lookup and prevents connection. Specifying an IPv4 broadcast address still allows IPv6 replies.

`CDPClient::HandleClientMsg` in `src/Engine/DALib/DPClient.cpp` discards `DPN_MSGID_ENUM_HOSTS_RESPONSE` replies whose hostname contains `:`. The client can then use the same host's IPv4 reply on retry.

### FLServer: IRichEditOle reference across OnDestroy

Closing the server window can leave MFC with a pointer to a freed object. The original `CFLServerView::OnDestroy` (`.text:0040e170`) calls `CRichEditView::OnDestroy` before `m_pDocument->GetInPlaceActiveItem(this)` (vtbl+0xb8). The first call releases `m_lpRichEditOle` but leaves the pointer in place. With MFC42 and riched20, the control retained its own reference and the query returned NULL.

With MFC 14 and msftedit, the release drops the last reference. The query would call `IRichEditOle::GetObject` through a freed vtable. `src/FLServer/FLServerView.cpp` keeps the original call order and holds one extra reference (`AddRef`) until the query completes.

### movie.dll: the onexit table initializer returns 0

The original initialiser `LAB_06acf888` allocates the onexit table and leaves its address in EAX (`06acf8ac..06acf8b6`). VC6 ignores that return value. The current C runtime treats any nonzero result from a `.CRT$XI` initialiser as a failure and stops loading the module.

`MovieInitOnexitTable` in `src/Engine/Movie/RuntimeExit.cpp` returns 0 after initialisation.

## Omitted components and numerical differences

### FLServer: `DebugLib.dll` is not built and not loaded

The original server loads `DebugLib.dll` between `Thorn.dll` and `RP9.dll` in `dacomsrv.ini`. The client omits it. The library provides a TCP debug channel (`DebugServer`, `DebugClient`, `GenericDebugMessage`) and an HTTP server (`HTTPServer`) with an HTML builder. Its version resource reads "Digital Anvil Component Libraries" 1.11.173.

`DllMain` calls `WSAStartup` and registers seven factories (`0x065D2350`). It calls `WSACleanup` on unload (`0x065D24AE`). Loading the library opens no sockets and starts no threads. No game module creates these components, and no setting enables them.

The decomp omits the library and its `[Libraries]` entry in `bin/dacomsrv.ini`. The unused listeners lack authentication and the message handlers contain memory errors. Removing the entry also prevents DACOM's `AddLibrary` from logging "unable to find dll 'DebugLib.dll'" at every server start.

### gundll.dll: interfaces and message types the game never reaches are not rebuilt

Module: gundll.dll (`src/Network/GunDll/GunUnused.cpp`, `GunHost.cpp`, `GunBrowser.cpp`, `GunMessages.cpp`, `MessageFactory.cpp`, `GunDP8Client.cpp`).

Freelancer uses only `IGunConnection`, `IGunHost` and `IGunBrowser`. DALib, `FLServer.exe` and `freelancer.exe` call `Initialize`, `Connect`, `Disconnect`, `GetStatus`, `GetLastError`, `DispatchQueue`, `CreateSession`, `SetProperty` and `RequestPage`.

The original also supports HTTP requests (`0x10002bb0`), accounts (`0x100030f0..0x100036df`), chat rooms (`0x100036e0..0x1000416f`), friends (`0x10004170..0x1000478f`) and row helpers (`0x10006e40..0x10006e7f`).

**COM interfaces.** `QueryInterface` still returns all eight interfaces. Each vtable slot preserves the original stack cleanup and `this` adjustment. The following methods check initialisation, connection, session and arguments as applicable, then return `E_NOTIMPL` (`0x80004001`).

- every method of the HTTP, account, chat, friends and row helper interfaces;
- `IGunHost` `DestroySession`, `AddPlayer`, `RemovePlayer`, `GetPlayerCount`, `EnumPlayers`, `GetProperty`, `DeleteProperty`, `GetPropertyCount`, `EnumProperties`;
- `IGunBrowser` `RequestViewList`, `RequestHeaderRow`, `RequestRowPage`;
- inside the transport, the DirectPlay client's host enumeration and connection information and the endpoint's record append, which nothing in the library calls.

The DirectPlay server and peer transports, the host glue, the asynchronous connect and the WinINet code are not built.

**Messages.** The original factory (`0x10008f80`) can construct 174 of the 179 message classes from text. The decomp implements the classes used by the game (Connect, ConInfo, ConnectRes, ConInfoRes, HostData, HostDataRes, Page, PageRes) and the local events ConnectEv, DisconnectEv and ConnectFailedEv.

Other recognised types use a generic 0x3c-byte message. It retains the type code, ready flag, parsed document and original header (none, Cx, or Cx and HR). Fields after the header read as zero. Missing or malformed fields no longer cause class-specific rejection, and serialisation writes only `<Element header />`. MHostData (`0xC100`) skips shared record pool initialisation. DsRegisterServer and DsAddServerEv (`0xA104`, `0xA300`) skip `CLSIDFromString`.

Neither game reader uses those extra fields. DALib's `CGunWrapper::Read` (`0x065c5b30`) returns 0 for other types. `CLoginMgr::Read` (`0x005ab590`) handles only PageRes (`0x7204`). See the [gundll reference](re/gundll.md).

### rpclocal: the packet classes have no field-by-field Encode and Decode

The local client and server pass packets by pointer. Only RemoteClient and RemoteServer encode and decode payloads, and they use their own packet factories.

In the original, five of the 162 local packet classes inherit `CDAPacket::Encode` and `CDAPacket::Decode` (`0x06da13d0`, `0x06da1470`). These methods handle only the two-byte header. The other 157 classes also encode and decode individual fields (for example `LAB_06d91ed0` and `LAB_06d92350`). Create-object packets use a hardpoint dictionary (`FUN_06da2980`, `FUN_06da2a80`).

All decomp classes inherit the header-only methods, which return 0 (`src/Network/RPCLocal/PacketClasses.h`, `Transport.cpp`). `RPCBuildHardpointDictionary` in `WireCreateObject.cpp` still builds the unused dictionary.

### Common.dll physics step: x87 intermediates held in a `double`, angles can differ in the last bits

Physics can produce slightly different numbers on the same inputs. No visible difference is known.

Code: `src/include/Math/X87Trig.h` (`X87Sin`, `X87Cos`, `X87Tan`, `X87Atan` and the `...F` variants), `src/ThirdParty/IVP/ivp_physics/ivp_environment.cpp` (`IVP_Sim_Unit_Manager::simulate_variable_time_step`).

The original `FUN_06360a40` sets x87 precision to a 64-bit significand for the simulation step. It can pass an intermediate value directly from an x87 register to `FSIN`, `FCOS`, `FPTAN` or `FPATAN`.

The decomp helpers use the same instructions and round the result to the original storage width. The compiler lacks an 80-bit type, so the argument passes through a `double` first. Its 53-bit significand can lose up to 11 low bits. Outside the physics step the game uses 24- or 53-bit precision, both of which fit in a `double`.

### alchemy.dll: sine and cosine of the particle angle on CPUs without SSE come from the CRT

All supported Windows systems use the SSE calculation (`FUN_0623f590`, reproduced as `ComputeSinCosSse`). Only the fallback for older CPUs differs.

Code: `src/Engine/Alchemy/AlDrawContext.cpp` (`ComputeSinCosFpu`).

The original `FUN_0623f6b0` computes the particle angle's cosine and sine with `FCOS` and `FSIN` and stores both as floats. The decomp calls `std::cos` and `std::sin`. These values scale the corner offsets of particle billboards.

For angles with magnitude below 2^63, the cosines match. The sine differs by one unit in the last place (at most 6e-8) for four angles, or two at 53-bit precision. At larger magnitudes the x87 instructions return the input unchanged, while the C runtime returns a value between -1 and 1.

### Thorn camera property animation: fields interpolated with the progress rounded to float

At the client's usual 24-bit precision, camera animation matches the original.

Code: `src/Engine/Thorn/ThornEventPlayback.cpp` (`InterpolateCameraProps`, called from `CThornEvent::TickCameraPropAnim`).

The original CAMERA PROP ANIM event keeps progress in an 80-bit x87 register. For each selected camera field it evaluates `(target - captured) * progress + captured` and stores the result as a float. Field of view and near and far clip distances affect the Thorn camera and linked cameras. The event also stores the aspect ratio.

The decomp rounds progress to a float before interpolation. At 53- or 64-bit precision, the difference for values below 2048 can reach 1.2e-4, or 2.4e-4 with directed rounding. When cancellation puts the result near zero, the relative difference can reach 6.6e-3.

### Thorn, Shading, IVP, network codecs, sound: floating-point code in C++ that differs only on inputs or x87 modes the game does not produce

The game normally produces identical results and exception flags. The following cases involve unusual inputs, precision settings or exception handling.

Code: `src/Engine/Thorn/SplineMath.h`, `ParamCurve.cpp`, `SplinePath.cpp`, `SplineQuaternion.cpp`, `ThornEvent.cpp`, `ThornEventPlayback.cpp`, `ThornLuaLoadParser.cpp`, `ThornSceneHelpers.cpp`, `lua32/src/lobject.c`, `lua32/src/lvm.c`, `lua32/src/lib/lmathlib.c` (`math_sqrt`); `src/Engine/Shading/TextureLibrary.cpp` (`PlaybackDuration`, `TexturePlayback::Advance`); `src/ThirdParty/IVP/ivp_physics/ivp_environment.cpp` (`IVP_Sim_Unit_Manager::simulate_variable_time_step`); `src/Network/RemoteCommon/CommonPacketCodecs.cpp` (`RPCUpdateQuantize`); `src/Freelancer/Client/Common/Audio/ClientSoundArch.cpp` (`CSpatialSource::Update`).

The compiler generates x87 instructions from C++ expressions (`/arch:IA32`). It preserves the order of operations, but the exact instructions can differ.

- A signalling NaN meets another NaN in one operation (Thorn vector, quaternion and interpolation helpers, the curve tangents): the resulting NaN can have another payload or sign. Arithmetic, Lua numbers and `atof` produce only quiet NaNs.
- Under a 24-bit precision control, a count of 2^31 or more: Shading `PlaybackDuration` (the frame count), Thorn `SampleParameter` with a step other than 0.0625 (every caller passes 0.0625), `GetLightDoubleProbe` (the index). The counts are sizes of containers in a 32-bit process.
- Under a 64-bit precision control: Shading `TexturePlayback::Advance` compares and stores the elapsed time rounded to double, and Thorn `CrossLookAtVector` can round a product once more. The game sets that precision only inside the physics step, which runs no Shading or Thorn code.
- `simulate_variable_time_step` sets the 64-bit precision with `__control87_2`, which leaves a caller's control word with the reserved precision encoding 01 unchanged. Nothing in the game or the CRT sets that encoding.
- Lua `math_sqrt` differs by one unit in the last place under a directed rounding mode. The game leaves round-to-nearest set while scripts run.
- With x87 exceptions unmasked (the client's `+X` switch, FLServer's exception option) the same inputs trap, but the trap can come at another instruction, and with another exception code when several operands fault (for example in the position update of a sound source). The UPDATEOBJECT quantizer (`RPCUpdateQuantize`) can store the packet's write pointer before or after the trap. Lua's number parser (`LuaParseSignedNumberObject`) has no `FWAIT` after its store, so a pending trap is reported at the next x87 instruction. The process ends at the trap in both forms.

### Float copies through the x87 stack are plain assignments

Only a signalling NaN can change during a copy.

Code: `src/Engine/Thorn/ParamCurve.cpp` (`ConstructHermiteRecord`, `CParamCurve::ReplaceKey`), `src/Engine/Thorn/ThornEventPlayback.cpp` (`ReadColumn`), `src/Engine/Thorn/ThornEntity.cpp` (`ApplyPsysSparam`), `src/Engine/Thorn/ThornLuaLoadParser.cpp` (`ReadVec3Complete`), `src/Engine/Thorn/ThornSceneHelpers.cpp` (`Transpose9`), `src/Engine/Shading/TextureLibrary.cpp` (the frame rectangles in `CTextureLibrary::LoadLegacyTextureRecord`), `src/Engine/Shading/Material.cpp` (`ReadSinglePassWord`), `src/Network/RemoteCommon/RPCWireStream.h` (`RPCWireStream::PutFloat`, used by every encoder that writes a float field), `src/Network/RemoteCommon/ServerChannelCodecs.cpp` (`RPCServerCreateObjectRead`), `src/Network/RemoteCommon/ServerChannelCodecs01To1F.cpp` (`CDAPDamageSpaceObj::Decode`, the double of `CServerCharSelectVerifiedPacket::Encode` and `RPCServerCharacterRecord::FillFromInfo`), `src/Network/RemoteCommon/EquipmentCodecs.cpp` (`RPCServerEquipHandleFromVector`), `src/Network/RemoteClient/ClientImpl.cpp` (`CClientImpl::SendCommonPlayerTradeAddTradeEquip`), `src/Network/RemoteClient/ClientImplServerChannel.cpp` (`CClientImpl::SendServerSetAddItem`, `SendServerAdjustAttitude`, `SendServerSetHullStatus`, `SendServerObjectCargoUpdate`, `SendServerSetMusic`, `SendServerSendComm`), `src/Network/RemoteClient/FLServerPacketHandler.cpp` (`DispatchClientPacket`, the UPDATEOBJECT throttle), `src/Network/RemoteServer/IServerImpl.cpp` (`ReqHullStatus`, `ReqAddItem`, `ReqModifyItem`, `AddTradeEquip`, `ReqDifficultyScale`), `src/Network/RemoteServer/ServerPacketReceivers.cpp` (`RPCHandleIncomingPacket`, UPDATEOBJECT; `RPCHandleServerPacket`), `src/Freelancer/Client/GameFlow/RoomCamera.cpp` (`CRoomCamera::SetZNearValue`).

The original copies a float (in two places a double) through the x87 stack with `FLD` and `FSTP`. Loading a signalling NaN raises the invalid-operation flag. With exceptions unmasked (client `+X` or FLServer's exception option), the load traps. Otherwise the store writes a quiet NaN.

The decomp uses C++ assignment. Debug builds emit the same x87 instructions. An optimised build can use an integer move, which preserves the signalling NaN and raises no flag. A later calculation or comparison can then raise the flag, for example when `BuildAxisFrame` takes the cross product of columns from `ReadColumn`.

A signalling NaN can come from raw file data (Shading frame rectangles and single-pass words), uninitialised memory (an unwritten matrix column in `BuildAxisFrame`) or a received packet. Arithmetic, Lua numbers and text conversions do not produce one.

### Star lens flare: bead and spine vectors grow in other steps than the original's, the bead draw order follows heap addresses

Overlapping lens flare highlights can look slightly different.

Code: `src/Freelancer/Client/Space/Environment/StarSphere.cpp` (`StarFXChild40::PushBead`, `StarFXChild40::PushSpine`, `StarFXChild40::LensFlareLoadFromINI`).

Both versions allocate each bead separately and sort the pointers by heap address before drawing (`FUN_00512b00`). The original bead and spine vectors (`FUN_00537260`, `FUN_005126f0`) double in capacity from one entry. The decomp starts at four.

That changes when allocations occur. The allocator can return addresses in a different order, which changes the draw order. The beads use additive blending, so the difference is barely visible.

## Additions for testing and for server logs

### Repeated messages and fallback warnings

The original client writes every occurrence to `FLSpew.txt`. The decomp prints the first message or pair and counts consecutive repeats. Errors and fatal messages always appear in full. Set `spew_collapse_repeats = false` under `[Log]` in `decomp_extended.ini` to see each occurrence.

Two warnings from the original are off by default. To find bases that fall back to their default room, enable `warn_missing_start_location` for single player. To find loadouts that specify a hardpoint for internal equipment, enable `warn_internal_on_hardpoint`.

The original can report a missing MP3 codec even when another decoder works. The decomp reports the file name if the sound fails to load.

### Client: single-instance guard can be switched off in freelancer.ini

To test multiplayer with several clients on one machine, set `allow_multiple_instances = true` under `[Developer]` in `bin/freelancer.ini`. The key is commented out by default. See [developer switches](developer_switches.md).

The original `WinMain` (`FUN_005b2f50`) calls `CreateMutexA(NULL, FALSE, "FreelancerClient")` (`.text:005b2f87..005b2fac`). A null handle or `ERROR_ALREADY_EXISTS` (0xb7) makes it return 1 at `LAB_005b3385`.

The decomp creates the mutex at the same point. Before deciding whether to exit, it switches to the executable's directory so `ClientAllowsMultipleInstances` can read the local INI file. If the key is missing or false, a second client closes its mutex handle and exits as before. See `src/Freelancer/Client/Core/Main.cpp`.

### Common, RemoteClient: the server's log says which client filled the string pool

The original `StringAlloc` (Common `06333ca0`) copies new names into a shared pool of 0x180000 bytes. Once full, each failed call logs `StringCache overflow! (1536 KB)` and returns the shared empty string (`06333dc5` for interned names, `06333d02` for temporary names). The message gives no indication of the source.

The decomp adds one line on the first overflow per process. It reports string and byte counts for game data and clients, then lists up to three clients by bytes used.

`StringCache full: game data <bytes> bytes in <n> strings, clients <bytes> bytes in <n> strings; most from client <id>: <bytes> bytes in <n> strings`

`CRemoteClientProxy::OnReceive` (`src/Network/RemoteClient/Transport.cpp`) calls `StringCacheSetSource` with the connection ID (1 to 128) while processing a message, then restores 0. Source 0 includes game data, single player and the client process. The source is thread-local, so activity on the FLServer window thread never counts against a client.

`src/Game/Common/Text/StringCache.cpp` keeps the original pool, allocation results and overflow messages. See [network input checks](network_hardening.md) for the effect of client-supplied names.

## Uninitialised data and error handling

### Server.dll: chat commands on std::wregex instead of GRETA

Code: `src/Game/Server/FLChatServer.cpp` (`Server_SubmitChat`).

The original can skip a slash command depending on what a stack slot contains. `IServerImpl::SubmitChat` (`0x06d191b0`) tests the slot with `CMP [ESP+0x24],ESI` (`.text:06d193f8`). Neither `BinaryRDLReader::extract_text_from_buffer` (Common `0632a8a0`) nor its caller writes that third output argument.

The decomp initialises the variable to 1. Every message starting with `/` now reaches the command matcher (`s_ChatText[0] == '/'`, `.text:06d19402`). `std::wregex` matches the same eight patterns as the original GRETA library (`FUN_06d1be80`, `FUN_06d1f300`).

### All modules: indeterminate stack bytes are written as zeros

The original can leave padding, field tails and entire members uninitialised. A failed call or a missing INI key can also leave an output variable untouched. The game then reads, saves or transmits whatever bytes were already in memory.

The decomp starts these fields at zero unless an entry below specifies another value. Fields that the original explicitly writes keep their [original packet representation](re/packet_format_quirks.md).

**Network packets**

- Server.dll, `Server_NotifyRepChange` (`src/Game/Server/PubReputation.cpp`): the affiliation (`+0x08`) in multiplayer. RemoteClient.dll copies it into `SETREPUTATION` and sends it when it is not -1.
- Server.dll, `IServerImpl::CharacterSelect` (`src/Game/Server/IServerImpl.cpp`): `+0x04` (the attitude) of the `SETREPUTATION` argument, which RemoteClient.dll sends in multiplayer.
- Server.dll, `CharacterSet` (`src/include/Server/CharacterSet.h`): `SaveFailureCount`, which `CharacterInfoReq` does not write when its flag is set. RemoteClient.dll sends it in multiplayer, and the client reads it.
- Common.dll, `CCostumeHint::CCostumeHint` (`src/Game/Common/Bases/BaseProperties.cpp`, `06311370`): the accessory ids past the count. `Serialize` copies the whole costume, and in multiplayer it goes into the `LOADHINT` packet.
- freelancer.exe, `ClientObjDB_UpdateRemotePhysics` (`src/Freelancer/Client/Space/Objects/ClientObjDB.cpp`): `+0x28` of `SPObjUpdateInfo`, which RemoteServer.dll sends to the server.
- freelancer.exe, `RequestPlayerBestPath` (`src/Freelancer/Client/Space/PlayerSpawn.cpp`): bytes `+0x09..+0x0b` of the request, which RemoteServer.dll copies into the packet.

**Saved files**

- Server.dll, `PlayerData::SerializeToFile` (`src/Game/Server/CharacterFile.cpp`, `FUN_06d4ccd0`): the orientation copied into the character record. Only the `rotate` branch writes it; when that branch does not run (the character is docked, or its ship is not found), the original copies nine stack dwords into the record, and the decomp copies zeros. On a missing reputation vibe, `Vibe::Get` writes none of its out-parameters. The original then hands an unwritten stack word to `WideToHex` as the name pointer and writes unwritten affiliation, rank and relation count into the file. The decomp starts the name pointer at null, on which `WideToHex` faults, and the other three at `0xffffffff`, 0 and 0, which are therefore never used.
- Content.dll, `CActNNPath::CActNNPath` (`src/Game/Content/Missions/MissionAct.cpp`): the position (`+0x0c`) of an action that gives neither a position nor a label and system, or whose object look-up fails. `Execute` copies it into the mission's NN path, which the save game holds.
- Content.dll, `MissionRandEncRespawn` (`Priority`) and `CMissionObject` (exit gate) (`src/Game/Content/Missions/MissionObject.h`): a `[MsnRandEncSave]` without `ol_priority` keeps the start value and writes it back as `ol_priority`; an NPC that jumped alone before any player jump is saved with the exit gate as `arrival_obj`.
- Content.dll, `CMissionObject::SnapshotVibeInfos` (`src/Game/Content/Missions/MissionObjectSave.cpp`): the reputations of the label rows, which go into the save game's `[MsnVibeInfo]`.
- Content.dll, `CRandomMissionData` (`src/Game/Content/RandomMissions/RandomMission.h`): `random_seed` (`+0x64`). A save without the key keeps the start value, writes it back and seeds `srand` with it.

### All modules: guards against faults the original also has

The decomp checks about 300 places where invalid data or an unexpected state can cause a crash, corrupt memory or leave the result undefined. About 100 correspond to [community crash reports](crash_offsets.md).

- **Missing data or memory.** After a null pointer, failed lookup or failed allocation, the function skips the item or returns its usual failure result. For invalid files, saves or packets, the log identifies the file, section or ID where available.
- **Buffer limits.** Copies and formatted output stop at the buffer boundary. Lists ignore excess entries. The binary INI reader allows 0x1000 characters for joined parameters and 0x2000 bytes for a line. The log allows 0x400 bytes for a comment. All three original limits were 0x100. Common.dll's `FdumpHook` uses bounded `_vsnprintf`, and `ParseGUID` skips an unused copy of the string tail.
- **Invalid indices and stalled loops.** The code clamps a count or index, reports a failed lookup or stops a loop that makes no progress. For example, an encounter formation without an `arrival` entry enables every slot, including unused slot zero. If all real placements fail, `PlaceSpawnFormation` in Content.dll now returns failure. Previously it could keep drawing slot zero forever.
- **Object lifetime.** Error paths release their allocations. A freed block is neither read nor freed again.
- **Missing return values.** Empty interface slots and functions with unset results return fixed values. For example, Server.dll's `pub::Reputation::GetAttitude` and `SetAttitude` return -3 for an unknown second vibe. The original can return a leftover address or the bits of a float.

Normal calls keep the original order, results and packet and file bytes. The [list of fixes](retail_bugs_fixed.md) covers changes visible with stock game data, including two server hangs (GA-207 and GA-208).

### Client: the sound archetypes' memory is freed at shutdown

Module: freelancer.exe (`src/Freelancer/Client/Common/Audio/ClientSoundArch.cpp`, `ShutdownClientSoundArch`, original `FUN_0042b4d0`).

The original releases each sound archetype until its reference count reaches zero, then clears the set. The objects and their file data remain allocated until the process exits.

The decomp frees both before clearing the set so the debug memory checker no longer reports them as leaks.
