# Options screen: files and storage

The Options window stores graphics and sound settings in `PerfOptions.ini` and key bindings in `UserKeyMap.ini`. The game's data files define the available controls and their initial values. This page documents these files, the first-run defaults and the developer switches.

The original window class is `NN_Preferences : WinControl` (vtable `0x005d4a5c`). Comments in `src/Freelancer/Client/NeuroNet/NNPreferences.{h,cpp}` document its layout, slots and methods.

## Files

| File | Contents | Decomp code |
|---|---|---|
| `<user>\PerfOptions.ini` | floating-point performance/sound parameters, optional `[Display]` section | `LoadPerfOptions` / `SavePerfOptions` (`PerfOptions.cpp`); the window saves through `SavePerfOptions("PerfOptions.ini")` |
| `DATA\INTERFACE\optlist.ini` | list of rows for the three options pages (by IDS); first-run seeding (below) reads its defaults | `CNNPreferences` (`OPT_LIST_PATH`), seeding — `CNNPreferences::SeedGraphicsDefaults` |
| `DATA\INTERFACE\keylist.ini` | groups and key list of the Controls page (`USER_*`) | `CNNPreferences` (`KEY_LIST_PATH`) |
| `DATA\INTERFACE\KeyMap.ini` | base `KeyCmd` entries and groups | `LoadKeyMapINI` (`KeyMap.cpp`) |
| `<user>\UserKeyMap.ini` | user overrides | `LoadUserKeyMapINI`, `SaveUserKeyMapINI`, path — `EnsureUserKeyMapPath` |

Changes on the Controls page take effect immediately. `UpdateKeyCmdBinding` updates the `KeyCmd` table in `KeyMap.cpp`.

## First-run defaults

- On the first run, the hardware probe `ProbeMachineGraphicsLevel` (`PerfOptions.cpp`) chooses the graphics preset (`default_graphics`). The original takes the minimum of the CPU score (`Timing::GetMachineSpeed`) and the GPU score (`QueryDeviceAbility`). The decomp skips the CPU speed test (`cpuScore = 1.0f`, see [deviations.md](../deviations.md#built-in-client-and-server-changes)) and uses the GPU score. The registry of options is described in `src/Freelancer/Client/Core/PerfOptions.h`.
- First-run seeding (`CNNPreferences::SeedGraphicsDefaults`, `FUN_004a9380` in the original) does three things in one call:
  1. `PrefOption::ParseLine` (`FUN_004afd80`) applies `Default * 0.01` to every option listed in `optlist.ini`, regardless of its type.
  2. The probe sets `default_graphics` and `general_graphics`.
  3. `ApplyPercent` (`FUN_004b0370`) sets every row that has a default, through the setters of the Options screen. A slider gets `Default * 0.01`. A toggle is on when `Default > 0.999`. The difficulty row `0x57f` gets `Default * 0.5`. Then it applies the graphics preset.

  Step 3 overwrites step 1 before any frame runs or the file is written. Only the rows `0x534` and `0x657` keep the value of step 1, on a device that lacks the matching ability. The first launch enables the cockpit and transition scripts and sets difficulty to `1.0`. The stock screen never shows the difficulty row (index 18 of `[Video]`), because a page shows the rows 0..13 of its section. The values and the meaning of the keys are in [client-ui-config.md](../ini/client-ui-config.md#33-first-run-seeding).

## Developer switches

`game_options` (`GetGameOption`, `0x00679be8` in the original) stores debug switches separately from menu preferences. The original has no menu that edits these switches. The decomp reads `[Developer] option = <name>, <value>` at startup. See [developer options](../developer_switches.md#developer-option-table).
