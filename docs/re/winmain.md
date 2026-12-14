# WinMain: client start-up order

`WinMain` initializes `freelancer.exe` and starts the game loop. The original entry point is `WinMain` (`FUN_005b2f50`, source file `E:\FL\Scratch\Source\Client\main.cpp`). The decomp is in `src/Freelancer/Client/Core/Main.cpp`, `src/Freelancer/Client/Core/EngineInit.cpp` and, for the game window (step 6, `CreateGameWindow`), `src/Freelancer/Client/Core/RenderMgr.cpp`. Ranges of the exe without a function entry are in [freelancer.md](freelancer.md).

## Order

1. Check the `FreelancerClient` mutex. If it already exists, the original exits immediately with code 1. The decomp records the result, calls `SetCurrentDirectory` to switch to the executable's folder and checks `[Developer] allow_multiple_instances` before deciding whether to exit. The Visual Studio working directory no longer applies after this switch. See [deviations.md](../deviations.md) and [developer_switches.md](../developer_switches.md).
2. Check for `..\DATA\CHARACTERS\ANIMATIONS\FACIALMALE.ANM`. If it is missing, the client starts `FLServer.exe` and exits, as the original does.
3. EULA (`FUN_005b2d60`, `RunEulaGate`): the third-party `EBUEula.dll` of the original is loaded from `..\EBUEula.dll`, else by its name from the search path, and its `EBUEula` export is called. If the user refuses, the return code is 1.
4. `CoInitialize`, `LoadLibrary(resources.dll)`, `DACOM_GetDllVersion`.
5. `ApplyClientCommandLineFlags`, then `DisplaySettings::LoadStartupConfig` (`FUN_005621a0`): `freelancer.ini` and the data path. Then, decomp-only, `DecompExtended::LoadAtStart` reads `decomp_extended.ini` ([decomp_extended.md](../ini/decomp_extended.md)). Then the error log of `[Error]`, the spew log, the decomp-only `[Developer]` switches and the login configuration. All of this happens before the window is created.
6. `RegisterClass("Freelancer")`, `CreateGameWindow` (`FUN_004246e0`).
7. `InitializeEngine` (`FUN_005b1300`):
   - `DALib::Startup` and `OpenData(data_path)` (loading `[Libraries]` from `DACOM.INI`).
   - A check that the required components are present (`FDUMP` on failure).
   - `Async::Startup`, `Timing::Init`, `Pipeline::Init`, `PerfOptions.ini`.
   - The display parameters of the command line (`DisplaySettings::ApplyCmdlineOverrides`, applied to the mode that `PerfOptions.ini` filled).
   - Render device check, `DataConfig::Startup`.
8. Game loop: `UpdateClientTiming` (`FUN_005b2360`) and `PumpMessages` (`FUN_005b0b60`).

## Command line

`FUN_005b2cb0` (`ApplyClientCommandLineFlags`) parses `+G`/`-G`, `+P<port>` and `+S<host:port>`. Each flag requires a leading `+` or `-`. Both signs work, and the parser ignores letter case.

`DisplaySettings::ApplyCmdlineOverrides` (`FUN_004242e0`) parses the display parameters (windowed or full-screen mode). `InitializeEngine` calls it.

`WinMain` of the original has no other checks of the command line. The quick start in single player goes through the `[Login]` auto-login in `freelancer.ini` (`FUN_005b20a0`).

The build outputs go to `bin\`, alongside `DATA`. The executable reads game data from `..\DATA`.
