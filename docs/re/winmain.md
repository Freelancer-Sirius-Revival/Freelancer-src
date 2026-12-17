# Client startup and command-line options

This page documents the startup sequence of `freelancer.exe` up to the first frame and the command-line flags it parses. The original `WinMain` is at `0x005b2f50` (`E:\FL\Scratch\Source\Client\main.cpp`). In the decomp, [Main.cpp](../../src/Freelancer/Client/Core/Main.cpp) handles startup, [RenderMgr.cpp](../../src/Freelancer/Client/Core/RenderMgr.cpp) creates the window and [EngineInit.cpp](../../src/Freelancer/Client/Core/EngineInit.cpp) loads the engine.

## Startup sequence

1. Check the `FreelancerClient` mutex and change the current directory to the executable's folder with `SetCurrentDirectory`, so the working directory set in Visual Studio has no effect. If the mutex already exists, the original exits with code 1 before the directory change. The decomp exits with code 1 after it, unless `[Developer] allow_multiple_instances` in `freelancer.ini` is true. See [deviations.md](../deviations.md) and [developer_switches.md](../developer_switches.md).
2. Check for `..\DATA\CHARACTERS\ANIMATIONS\FACIALMALE.ANM`. If it is missing, the client starts `FLServer.exe` and exits, as the original does.
3. Load the decomp strings and check for `resources.dll`. The decomp stops with an error if that file is missing. Then `RunEulaGate` (`0x005b2d60`) looks for `..\EBUEula.dll`, falls back to the DLL search path and calls `EBUEula`. Refusing the licence returns exit code 1.
4. `CoInitialize`, `LoadLibrary(resources.dll)`, `DACOM_GetDllVersion`.
5. Apply command-line flags and read `freelancer.ini` with `DisplaySettings::LoadStartupConfig` (`0x005621a0`). Once the data path is known, the decomp loads [decomp_extended.ini](../ini/decomp_extended.md). It opens the error and spew logs, reports any configuration errors, then reads `[Developer]` switches and login settings.
6. `RegisterClass("Freelancer")`, `CreateGameWindow` (`FUN_004246e0`).
7. `InitializeEngine` (`FUN_005b1300`):
   - `DALib::Startup` and `OpenData(data_path)` (loading `[Libraries]` from `DACOM.INI`).
   - Check the required engine components and report missing components through `g_Fdump`.
   - `Async::Startup`, `Timing::Init`, `Pipeline::Init`, `PerfOptions.ini`.
   - The display parameters of the command line (`DisplaySettings::ApplyCmdlineOverrides`, applied to the mode that `PerfOptions.ini` filled).
   - Render device check, `DataConfig::Startup`.
8. Enter the initial client state. Each loop iteration updates timing (`UpdateClientTiming`, `0x005b2360`) and processes window messages (`PumpMessages`, `0x005b0b60`). If `ClientPresentAllowed()` returns true, [TickClientFrame](../../src/Freelancer/Client/Core/FrameTick.cpp) runs the frame.

## Command line

`FUN_005b2cb0` (`ApplyClientCommandLineFlags`) parses `+G`/`-G`, `+P<port>` and `+S<host:port>`. Each flag requires a leading `+` or `-`. Both signs work, and the parser ignores letter case.

`DisplaySettings::ApplyCmdlineOverrides` (`FUN_004242e0`) parses the display parameters (windowed or full-screen mode). `InitializeEngine` calls it.

`WinMain` of the original has no other checks of the command line. The quick start in single player goes through the `[Login]` auto-login in `freelancer.ini` (`FUN_005b20a0`).

The build outputs go to `bin\`, alongside `DATA`. The executable reads game data from `..\DATA`.
