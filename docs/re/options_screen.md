# Options screen: files and storage

The Options window stores graphics and sound settings in `PerfOptions.ini` and key bindings in `UserKeyMap.ini`. The game's data files define the available controls and their initial values.

The original window class is `NN_Preferences : WinControl` (vtable `0x005d4a5c`). Comments in `src/Freelancer/Client/NeuroNet/NNPreferences.{h,cpp}` document its layout, slots and methods.

## Files

| File | Contents | Decomp code |
|---|---|---|
| `<user>\PerfOptions.ini` | floating-point performance/sound parameters, optional `[Display]` section | `LoadPerfOptions` / `SavePerfOptions` (`PerfOptions.cpp`); the window saves through `SavePerfOptions("PerfOptions.ini")` |
| `DATA\INTERFACE\optlist.ini` | list of rows for the three options pages (by IDS); its defaults drive the first-run seeding (below) | `CNNPreferences` (`OPT_LIST_PATH`), seeding — `CNNPreferences::SeedGraphicsDefaults` |
| `DATA\INTERFACE\keylist.ini` | groups and key list of the Controls page (`USER_*`) | `CNNPreferences` (`KEY_LIST_PATH`) |
| `DATA\INTERFACE\KeyMap.ini` | base `KeyCmd` entries and groups | `LoadKeyMapINI` (`KeyMap.cpp`) |
| `<user>\UserKeyMap.ini` | user overrides | `LoadUserKeyMapINI`, `SaveUserKeyMapINI`, path — `EnsureUserKeyMapPath` |

Changes on the Controls page take effect immediately. `UpdateKeyCmdBinding` updates the `KeyCmd` table in `KeyMap.cpp`.

## Related data outside the options screen

- The graphics preset (`default_graphics`) is chosen on the first run by the hardware probe `ProbeMachineGraphicsLevel` (`PerfOptions.cpp`). Retail took the minimum of CPU and GPU via `QueryDeviceAbility` and `Timing::GetMachineSpeed`; the decomp skips the 2003 CPU speed test (`cpuScore = 1.0f`, see [deviations.md](../deviations.md#always-on-modern-improvements)) and uses the GPU score. The registry of options is described in `src/Freelancer/Client/Core/PerfOptions.h`.
- First-run seeding (`CNNPreferences::SeedGraphicsDefaults`, `FUN_004a9380` in the original) does three things in one call:
  1. `PrefOption::ParseLine` (`FUN_004afd80`) applies `Default * 0.01` to every option listed in `optlist.ini`, regardless of its type.
  2. The probe sets `default_graphics` and `general_graphics`.
  3. `ApplyPercent` (`FUN_004b0370`) sets every row that has a default, through the setters of the Options screen. A slider gets `Default * 0.01`. A toggle is on when `Default > 0.999`. The difficulty row `0x57f` gets `Default * 0.5`. Then it applies the graphics preset.

  Step 3 overwrites step 1 before any frame runs or the file is written. Only the rows `0x534` and `0x657` keep the value of step 1, on a device that lacks the matching ability. The first launch enables the cockpit and transition scripts and sets difficulty to `1.0`. The stock screen never shows the difficulty row (index 18 of `[Video]`), because a page shows the rows 0..13 of its section. The values and the meaning of the keys are in [client-ui-config.md](../ini/client-ui-config.md#33-first-run-seeding).
- `game_options` (`GetGameOption`, `DAT_00679be8` in the original) is a separate table of debug switches. The menu that edited it is cut from the shipped build, so the original does not write to it after initialization and the options window does not touch it; in the decomp `[Developer] option = <name>, <value>` sets entries at startup. Details are in `GameOptions.h` and [developer_switches.md](../developer_switches.md#developer-option-table).
