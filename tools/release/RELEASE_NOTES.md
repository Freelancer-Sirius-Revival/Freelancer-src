# Freelancer Decomp 1.0

Freelancer Decomp rebuilds the Freelancer 1.1 game client, dedicated server and engine libraries
in C++ for Windows 10 and 11. You need an installed copy of Freelancer (Digital Anvil / Microsoft,
2003) for the game data and original text resources.

## Installation

1. Install the [Microsoft Visual C++ Redistributable for x86](https://learn.microsoft.com/cpp/windows/latest-supported-vc-redist).
   Multiplayer also requires DirectPlay under Windows Features > Legacy Components.
2. Copy your Freelancer folder, including `DATA`, `EXE` and `DLLS`, to a new location.
3. Extract `freelancer-decomp-1.0-win32.zip`. Copy the contents of the archive's `EXE` folder
   into the copy's `EXE` folder and replace the matching files.
4. Start `EXE\freelancer.exe` to play or `EXE\FLServer.exe` to host a dedicated server.
5. Check the main menu for `DECOMP 1.0`. To switch back, start the original installation.

If you tried an earlier 1.0 build, back up your edited INI files before replacing them.
Use the new templates and carry over your overrides. Some features previously controlled by switches are now
always enabled.

## Display and performance

- The game uses Direct3D 9 and starts in a borderless window at desktop resolution.
  Widescreen cameras show more to the sides. The HUD keeps its original proportions.
- The default space draw range is 60 km. The renderer looks for nearby objects within 30 km.
  A system's `space_farclip` still takes precedence over the default draw range.
- Ships, equipment and stations switch detail levels at three times the original distances.
  Particle and beam visibility and asteroid field fill distances also scale by three.
  The detail sliders still apply.
- Options keeps the original menu slides and tab rotations. The client queries the available
  display modes once when Options opens, so returning to General avoids another scan.

## Weapon group controls

In Freelancer 1.1, toggling a weapon also edits the active group. The decomp keeps those
changes temporary until you assign them. At launch the game activates group 1 if it exists.
Otherwise it keeps the ship's initial selection.

- **Assign Weapon Group** saves the current selection in a slot without activating it.
- **Activate Weapon Group** recalls that slot. Activate it again to undo temporary changes.
- **Fire Weapon Group** leaves the current selection unchanged.

The small number on each row is yellow for the active group. Otherwise the most recently
used group containing that weapon appears in grey. An unassigned weapon has no group number.
The launcher countdown is off by default.

To restore automatic group editing, set `explicit_assignment = false` under `[WeaponGroups]`
in `EXE\decomp_extended.ini`. To hide the extra column independently, set
`show_weapon_groups = false` under `[StatusPanel]`.

## Menus and text input

- Load Game and Save Game reserve enough room for the date and time, including minutes.
  Long descriptions end in an ellipsis in the list. Saves retain the full description.
- Text fields hide the grey circle when the input method editor is off. Active input modes
  retain their indicators and character suggestions.

## Settings and fixes

`EXE\decomp_extended.ini` lists 517 settings in 108 sections. Uncomment a key to override
its default. If `DATA\decomp_extended.ini` sets the same key, the value in `EXE` takes
precedence. The separate `[Developer]` header in `EXE\freelancer.ini` is active with all
switches commented out. Uncomment only the switches you want, then restart.

Crash, rendering and interface fixes are built in. Five changes to gameplay or artwork
are optional and off by default under `[Fixes]`.

| Key | Effect when enabled |
|---|---|
| `nebula_shell_untinted` | Shows nebula shells that lack a tint in the system data. |
| `npc_loot_scan_skips_unwanted` | Lets NPCs continue searching after finding loot they cannot use. |
| `npc_attack_candidate_check` | Checks the next potential target against the same attacker limits. |
| `turret_aim_wraparound` | Corrects the aim check when a target passes behind a turret mount. |
| `ammo_per_barrel` | Counts ammunition per projectile for multi-barrel launchers. |

The archive includes an indexed settings reference in `docs/ini/decomp_extended.md`,
a comparison with the original in `docs/deviations.md` and detailed lists of fixed and
retained bugs. The [source repository](https://github.com/chaosgrid/Freelancer-Decomp)
also includes the Code Explorer and illustrated guides to the engine, controls and modding.

## Compatibility and limits

- The client can play on an original Freelancer server. Data mods can supply their own
  INI files, models, textures and sounds. Binary patches and plugins such as FLHook
  depend on the original code addresses and exports and are incompatible.
- The decomp implements features from Freelancer: HD Edition in the game code.
  The archive contains no HD Edition artwork, game data or plugin DLLs.
- Set `mode = fullscreen` under `[Display]` for exclusive full screen. Display mode is
  configured in the INI file. Some full-screen 2D elements stretch on widescreen displays.
- Fixed-function lighting supports up to eight lights per object. Physics calculations
  can differ from the original in the last bits of intermediate angles.
- Multiplayer uses IPv4. The dedicated server checks incoming packets and player reports.
  Administrators can kick or ban players manually. See `docs/security.md` for the checks
  that can also disconnect a client.
- The original server's developer library `DebugLib.dll` is omitted. Unused account,
  chat room and friends functions in `gundll.dll` remain unimplemented.

See `CREDITS.md` for contributors, community projects and libraries, and `LICENSES` for
third-party licence texts.
