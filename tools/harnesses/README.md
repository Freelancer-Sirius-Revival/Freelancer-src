# In-game testing with `fl_probe`

This page documents the probe harness `fl_probe` for contributors who write or run a scenario: what the runner stages and what the probe hooks in the game (the numbered sections 1 to 14 below, cited elsewhere as "section N"), the scenario INI format with its steps, keys and logged events, the command line, the test tiers and the scenarios. `fl_probe` runs scenarios against the compiled game and a local `DATA` folder: a Python runner (`runner.py`) stages each test and a 32-bit DLL (`fl_probe.dll`) runs it in the game. The tests leave `src/`, `bin/` and `DATA/` unchanged.

See [usage](#usage) for build and run commands, [scenario format](#scenario-ini-format) for test inputs and [comparing runs](#comparing-runs-and-builds) for regression checks.

## Usage

```powershell
# From the repository root. With python -I (isolated mode, current folder not on the path) the
# form is: python -I tools/harnesses/fl_probe <command> ...
# Compile tools/harnesses/fl_probe/build/fl_probe.dll (32-bit x86)
python -m tools.harnesses.fl_probe build

# Run a scenario against staged freelancer.exe -w
python -m tools.harnesses.fl_probe run tools/harnesses/fl_probe/scenarios/menu_rp9_wireframe.ini
python -m tools.harnesses.fl_probe run tools/harnesses/fl_probe/scenarios/space_save_pilot.ini
python -m tools.harnesses.fl_probe run tools/harnesses/fl_probe/scenarios/space_flight_video.ini
python -m tools.harnesses.fl_probe run tools/harnesses/fl_probe/scenarios/space_frame_dissect.ini

# Run a test tier: quick, smoke, an area (crash, missions, settings, mp) with the quick pass, full,
# engine, compat, guide or measure (section "Test tiers"); --list names the scenarios without running them
python -m tools.harnesses.fl_probe pass quick
python -m tools.harnesses.fl_probe pass mp --list

# Override output directory
python -m tools.harnesses.fl_probe run tools/harnesses/fl_probe/scenarios/menu_rp9_wireframe.ini --out-dir path/to/out

# Stage the game binaries from another folder (default: bin/) and apply [expect.before]
python -m tools.harnesses.fl_probe run tools/harnesses/fl_probe/scenarios/s302_guide.ini --bin path/to/old/bin --expect before
python -m tools.harnesses.fl_probe run tools/harnesses/fl_probe/scenarios/s302_guide.ini --expect after
```

`--bin <dir>` stages `freelancer.exe`, the DLLs, PDBs and config templates from `<dir>` instead of `bin/`. When the folder differs from the one staged last, every file is copied again.

`run --setting '[Section] key = value'` (repeatable) writes a settings line beside the staged EXE (the `decomp_extended` key of the [scenario format](#scenario-ini-format)). `run --no-w` starts `freelancer.exe` without `-w`, so the game opens in its `[Display] mode` (borderless, window or fullscreen); every other run passes `-w`, the framed window, so captures keep their sizes.

`--set key=value` (repeatable, `run`, `repeat` and `compare`) replaces a `[probe]` setting of the scenario for this run, for the runner and the probe (environment variable `FL_PROBE_SET`), for example `--set virtual_clock=0 --set seed=off` for a run with the game's own clocks.

`run --label <name>` names the run's files `<scenario>.<name>.*`; `run --disturb` posts real-looking input to the game window during the run (section 3). Before a run the runner lists `freelancer.exe` and `FLServer.exe` processes it did not start (`other_game_processes` in the summary) and leaves them alone. The summary also has `client_s` (the game's wall time), `quit_to_exit_ms`, `quit_forced`, `frame_rate`, `input_isolation`, `disturbance` and the `animation_*` counts.

### Runs at the same time

Every command that builds, stages or starts the game (`run`, `pass`, `suite`, `repeat`, `compare`, `build`, `net-guard-test`) holds locks while it does so, so runs of several agents and working copies do not break each other:

- The tree lock (`tools/harnesses/.staging/.probe.lock`) guards the staging folder and the probe build of one working copy. Two runs in one working copy run one after the other; a pass takes the lock for each scenario, so another run can come between two of its scenarios.
- The machine lock (`%LOCALAPPDATA%\fl_probe\machine.lock`, `FL_PROBE_MACHINE_LOCK` names another file) guards what all working copies of the machine share: the multiplayer port, taken by every scenario that starts a server, and the owner's Freelancer folders, taken by a scenario that brings its own settings file (`exe_file`, `decompext_bad_lines.ini`). After taking it, a run waits until no `FLServer.exe` or `idle_connect.exe` started from a probe folder runs (a runner from before the locks).
- Single-player runs of different working copies run at the same time. The staged `freelancer.ini` has `[Developer] allow_multiple_instances = true`, so a second `freelancer.exe` starts; the runner's settings file beside the EXE sets `[Log] spew_file = fl_probe_spew_<hash>.txt` (a log file per working copy in `%LOCALAPPDATA%\Freelancer`; multiplayer runs as well) and, in single player, `[Paths] folders_beside_game = true`, so saves and `PerfOptions.ini` are in `.staging/My Games/Freelancer` (emptied before each run, with a copy of the owner's `PerfOptions.ini`). A scenario that sets its own `[Paths] documents_folder` keeps it below `.staging/`.

A lock is an operating-system lock on the file: the system frees it when the process ends, also when it is killed. The holder writes `<lock>.owner` (process id, start time, command, working copy, the processes it started) and removes it at the release; the next run that finds the file left behind prints that it took over the lock and ends the game processes the dead run left running. A run that finds a lock taken prints one line with the holder and waits, up to 30 minutes (`--lock-wait <minutes>`, or `FL_PROBE_LOCK_WAIT`), then fails with the holder named and nothing staged; a pass stops there. A pass leaves the time waited out of each scenario's time and its total (`lock_wait_s` in the summary and in `pass_<names>.json`).

When `freelancer.exe` exits with code 1 within 5 s while another `freelancer.exe` runs (a game staged by a runner from before `allow_multiple_instances`, which refuses a second instance), the runner prints `another game instance is running`, waits for that game to end within the same limit and runs the scenario again.

A build that writes `bin/` during staging: a file of `bin/` written less than 2 s ago, one that cannot be read and one that changes while it is copied stop the copy; the runner prints one line and tries again every 3 s for 60 s, then fails with the file named.

Two runs in one working copy cannot overlap: the staging folder (`DATA` junction and overlays, staged files, multiplayer user folders) is one fixed folder per working copy.

## Test tiers (`pass`)

Each scenario lists its tiers in `[probe] tier`. Use `pass <name> [<name> ...]` to run selected tiers in the order `quick`, `smoke`, `crash`, `missions`, `settings`, `mp`, `full`, `engine`, `compat`, `guide`, `measure`. The runner prints each result and elapsed time, reports the overall result and writes `.out/pass_<names>.json`. Each scenario uses the same checks as `run`, plus `[expect.after]` when available. `pass_expect` selects a different set for a scenario. `--expect <set>` changes the default. `--bin`, `--set` and `--force-build` apply to every run.

| Pass | Scenarios | When (owner's rule) |
|---|---|---|
| `quick` | `quick_space` | after any change not listed below: interface, texts, settings keys, comments, tools, documents with code moves |
| `smoke` | quick + `crash_goods`, `regress_trade`, `s302_gotovec`, `decompext_bad_lines`, `mp_session` | changes that touch several areas, before asking for `full` |
| `crash` | quick + `crash_*` with a tier (`crash_data_li01` holds the eleven Li01 data errors; their single files have no tier) | guards and data loading |
| `missions` | quick + `regress_*`, `s302_*`, `pop_sphere_system`, `rm_vignette_zones`, `rm_job_board` | mission scripts and Content |
| `settings` | quick + `decompext_*`, `space_light_count_4` | the `decomp_extended.ini` loader |
| `mp` | quick + `mp_*` and `decompext_mp*` with the tier | server and network code |
| `full` | every scenario with a tier except `smoke` only, `compat`, `guide` and `measure`: the areas, `engine` and `space_light_count` | before a merge commit of a wave; after changes to packet handling, physics, save files or startup order |
| `engine` | `client_channels`, `client_joint_dump`, `client_lane_entry`, `client_audio_focus` (also in `full`) | after changes to playback, joint blocks, lane entry effects or background audio |
| `compat` | `compat_original_server` | on request and before a release; never part of the other passes |
| `guide` | `scene_*`, `space_flight_video`, `space_frame_dissect`, `menu_rp9_wireframe`, `space_save_pilot` | the pictures and clips of the guides |
| `measure` | `mp_position_updates`, `mp_connection_lifecycle` | on request: scenes whose value is a measurement by hand (`update_pacing.py`, `docs/architecture/server-connection-lifecycle.md`); their checks run in `mp_lane_ride` and `mp_session` |

When you select multiple areas, the runner runs `quick` once, then each area in turn. For example, `pass crash settings` runs quick, crash and settings. `crash_goods` has only the `smoke` tier: its checks run in `full` through `crash_data_li01`. The wall times below are from one run of `pass full` with a Release build (time waited for the locks not counted). A tier's time is the sum of its scenarios' times in that run, `quick_space` included; `smoke` adds `crash_goods` (about 6 s), which `full` does not run. The `compat` time is from earlier runs.

| Pass | Scenarios | Wall time |
|---|---|---|
| `quick` | 1 | 7 s |
| `smoke` | 6 | about 77 s (`mp_session` 49 s) |
| `crash` | 12 | 71 s |
| `missions` | 16 | 156 s |
| `settings` | 7 | 93 s |
| `mp` | 17 | 808 s (`mp_anticheat_reports` 152 s, `mp_admin_teleport_accepted` 79 s, `mp_lane_ride` 74 s) |
| `full` | 51 | 1,060 s |
| `engine` | 3 | 7 s |
| `compat` | 1 | 55 to 66 s (the first run also copies the original installation, about 900 MB) |

`quick_space.ini` loads `regress/li01_space_save.fl` (Li01 near Planet Manhattan) with the virtual clock paced to real time and the session's render device, waits for `entered_space`, runs 3 s of game time, takes one screenshot (optional, skipped without a display adapter) and quits; the run fails on a fault, a failed heap check, an unexpected refused network attempt or an exit code other than 0.

## Source files of the probe

`runner.py` compiles these files (paths under `tools/harnesses/fl_probe/`) into `build/fl_probe.dll` when one of them is newer than the DLL.

| File | Contents |
| --- | --- |
| `fl_probe.cpp` | Event log, hook state, fault log and heap checks, startup |
| `probe/probe_internal.h` | Declarations used in more than one file |
| `probe/scenario.cpp` | Parser of the scenario files |
| `probe/step_runner.cpp` | Runs the steps |
| `probe/render_pipeline.cpp`, `null_d3d9.h` | Hooks of the render pipeline, choice of the render device, null device |
| `probe/input_and_window.cpp` | Virtual input, input isolation, message boxes, startup movies, end of the run |
| `probe/ui_controls.cpp`, `probe/client_state.cpp` | Interface controls and prompts; animations, HUD and ship of the client |
| `probe/virtual_clock.cpp` | Virtual clock, seed, hooks in modules loaded later |
| `probe/game_trace.cpp`, `probe/local_packets.cpp` | Game events and gameplay trace; single-player packets |
| `probe/capture.cpp`, `probe/frame_dissect.cpp` | Screenshots and clips; one frame as draw calls |
| `probe/scene_objects.cpp`, `probe/scene_markers.cpp`, `probe/scene_annotate.cpp` | Scene steps: places, cameras, markers, annotations, pairs |
| `probe/overlay.cpp` | Run overlay, installation of the pipeline hooks |
| `probe/net_guard.cpp` | Network guard |
| `probe/multiplayer.cpp` | User folders, registry, packet trace, wrong client reports |
| `probe/server_tests.cpp`, `probe/server_log.cpp` | Missile and solar tests; server settings, server log lines, watched objects, FLServer's window |
| `channel_probe.cpp`, `joint_probe.cpp` | Animation channel test, dump of the joint blocks |
| `idle_connect.cpp`, `net_guard_test.cpp` | Separate programs: connections without login, test of the network guard |

## Runtime setup and capture

The comments at the top of the source files in `fl_probe/probe/` describe the hooks. This section has what a scenario needs and produces.

### Staging

`runner.py` prepares a game folder in `tools/harnesses/.staging/`: a junction `DATA` to the repository's `DATA`, the EULA files, the EXE, DLL and PDB files and the configuration templates of `bin/` (or `--bin`), and `fl_probe.dll`. `bin/` and `DATA/` are not written. `decomp_extended.ini` is not copied. Changes in the staged configuration files:

- `fl_probe.dll` is in the `[Libraries]` lists.
- `DACOM.INI` has `LOCKABLE_BACKBUFFER = true`, which captures need. RP9 creates no multisampled device then, so edges are rougher than in normal play (`lockable_backbuffer`).
- No startup movies (`intro_movies`).
- `[Developer] run_when_inactive = true` and `allow_multiple_instances = true`.
- `[ListServer]` names `127.0.0.1`. The runner refuses staged `.ini` and `.cfg` files with an address outside this machine, also in comments.
- `[Login]` names the character of `save_file`.

The runner writes a settings file beside the staged EXE for every run: `[Graphics] frame_cap_sleep = true` (the virtual clock needs it), `[Plugins] game =` (no plugin), the name of the log file (`[Log] spew_file`) and, in single player, `[Paths] folders_beside_game = true`. A scenario line of the same key replaces the first two. Staged saves have a name with `fl_probe_` and are removed after the run.

A build needs its PDBs in the binary folder: control lookup, cursor position, game state, scene cameras, zone and effect markers and the fault log read addresses and offsets from them.

### Files of a run

Pictures and clips are in `--out-dir`, else in `[probe] out_dir`, else in `tools/harnesses/fl_probe/.out/<scenario>/`. The logs are always in `.out/<scenario>/`. With `--label` their names start with `<scenario>.<label>`.

| File | Contents |
|---|---|
| `<scenario>.log.jsonl` | Log events of the game's process, one JSON object per line. |
| `<scenario>.trace.jsonl` | Gameplay trace (`trace = true`) and local packets. |
| `<scenario>.server.log.jsonl`, `.server.trace.jsonl` | The same for FLServer. |
| `<scenario>.server_console.txt` | FLServer's console log. |
| `<scenario>.FLSpew.txt` | The lines this run added to the game's log file. |
| `<scenario>.idle.jsonl` | Results of the connections without login. |
| `server_user/`, `client_user/` | User folders of a multiplayer run, with the accounts. |
| `.out/pass_<names>.json` | Results of a pass. |

The run prints a summary: checks with observed values (`expect`), `passed`, the binary folder and the hash of its `Content.dll`, `render_device`, `exit_code`, times (`elapsed_s`, `client_s`, `quit_to_exit_ms`), `frame_rate`, answered message boxes, skipped screenshots, refused network attempts and the server's part (`server`). The exit code is 0 for a pass and 1 otherwise.

### Render device

The probe picks the device before RP9 creates it and logs `render_device` (`mode`):

| Mode | When | Pictures |
|---|---|---|
| `d3d9` | Direct3D 9 has a hardware device. | yes |
| `d3d9ex` | Only Direct3D 9Ex has an adapter. | yes |
| `null` | No Direct3D 9 adapter (a disconnected remote session), or `render_device = null`. | no: `screenshot`, `frame_dissect` and `video_start` fail with `no_display_adapter`; a step with `optional = true` is skipped |

### Input

The game gets the scenario's input inside its process. The desktop's cursor and keyboard do not change, and the game window needs no focus. With `input_isolation = true` (default) real keyboard and mouse input does not reach the game, and the window stays in the background while the game behaves as the active application. `input_dropped` logs the first five dropped messages, `input_isolation` the totals at the quit. `run --disturb` posts input to the game window during the run as a test of the isolation.

`mouse_click` finds a control in the game's list of interface objects, moves the cursor there, waits until the game highlights the control and the control stands still, and clicks. While a letterboxed sequence, a camera move or a menu slide runs, or the HUD refuses clicks (`hud_pick`), it waits. `control_target` has the control and how it was found (`method`, `lookups`). `dump_controls` lists the names for the selectors.

### Clocks and seed

Two runs of the same build differ through the frame times and the random seed. `virtual_clock = <fps>` gives every frame the same game time and `seed` (default 1 with the virtual clock) the same random numbers, so single-player runs repeat exactly. Outside the virtual clock are the sound threads (a voice line ends when the sound device has played it), the watchdog (`max_seconds`) and FLServer, which runs on the real clock. A frame that takes longer than one step advances the clock by its real time, at most six steps, with `virtual_clock_pace = realtime`; with `none` frames run as fast as possible.

### Dialogs, end of a run and faults

- The probe answers message boxes (`message_box`): Yes, Ignore, Cancel for Retry/Cancel, else OK. After a fatal error the game exits with code 1.
- A game prompt that no step answers ends the run after 5 s (`prompt_open`). A Windows dialog of the client or server that stays open for 3 s ends it too.
- At `quit` and at `max_seconds` the game window gets `WM_CLOSE`. A process that still runs after `quit_grace` seconds is ended by the probe (`quit_forced`).
- `fault_log = true` logs an exception as `fault` (module and offset) and one `fault_frame` per function with its source line. `heap_check` finds heap damage only at the next check, so the damaging code ran after the last frame that passed.

### Network guard

The probe refuses every network connection, message and name lookup whose target is not this machine, for the game, FLServer and the system libraries in their processes. A refused attempt is logged as `net_blocked` and fails the run unless `net_blocked.allow` names it ([Expectations](#expectations)). Lookups of certificate revocation hosts by Windows are refused and do not fail the run. When the guard cannot be installed, the process ends before the game starts.

`net-guard-test` tests the guard without the game: it tries the refused cases with addresses reserved for documentation, and the allowed cases on this machine.

### Multiplayer runs

With `multiplayer = true` the runner starts the staged FLServer, waits until it hosts a session, starts the game with the server as a direct entry of the server list, and closes the server after the game has exited. Requirements and limits:

- One multiplayer run at a time on a machine ([Runs at the same time](#runs-at-the-same-time)).
- Server and client have empty user folders and their own registry keys in memory, so the owner's accounts, saves and settings are not used. A scenario creates its character in every run or loads one with `mp_character`.
- The client connects to this machine's own address. Windows Firewall can ask about the program; the runner leaves the prompt open and lists it as `firewall_prompts`.
- The server passes when it hosted, ran, exited with code 0 without being killed, and its checks hold.
- `idle_connect.exe` (`idle_connections`) opens connections that never log in. They can take the lowest client ids; the server's tests follow the first client with a character (`game_player`).
- `original_server` runs a copy of an original installation's server in `.staging/original/`. The copy takes about 900 MB. Keys that need the PDBs of the server (`random_population`, `read_value`) and `freelancer_ini_client` / `freelancer_ini_server` do not work there.

### Logged events

Events that scenarios check most. `wait_event` can wait for the events marked with *. The comments in the sources describe the fields of the other events.

| Event | Fields and meaning |
|---|---|
| `entered_space`*, `entered_base`*, `launched`*, `docked`* | `ship`, `system`, `base`. The first place of the run, then each move between space and a base. |
| `money_changed`*, `cargo_changed`* | `value`, `delta`; `items`. Need `trace`. |
| `despawn`* | `id`, `last_hull`. A ship left the player's system. Needs `trace`. |
| `npc_ship_created`* | `ship_id` |
| `guide_not_followed`* | `ship_id`, `fail_text_id`, `fail_text_id_hex`; `no_fail` with the original's binaries |
| `lead_object`* | `ship_id`, `watched_id`, `progress`, `value`; also counted as `lead_object.progress_<n>` |
| `tether_object`* | `ship_id`, `watched_id`; `released` with the original's binaries |
| `mission_start`*, `player_mission_changed`*, `ship_in_sights`*, `jumpgate_act`*, `npc_turned_hostile`* and others | Other messages to a controller: `controller`, `msg`. `ControllerMessageName` in `probe/game_trace.cpp` has all names. |
| `mission_message`* | `type` (`failure`, `success`, `objective`, `history` and others), `text_id`, `text_id_hex`; also counted as `mission_message.<type>` |
| `npc_goto`* | A goto order for the ship of a marker `npc_route`. Counted only. |
| `send_comm`* | `sender`, `target`, `voice`, `line_count`, `first_line`, `duration` |
| `submit_directive`* | `ship_id`, `op_type`, `priority`, `result`; for a goto `goto_kind`, `dest`, `max_speed`, `tether_object`, `tether_near`, `tether_far` |
| `instant_tradelane`* | `ship_id`, `lane_id`, `exit_ring` (the next ring), `lane_speed_bits`, `lane_speed_hex` (the spawn offset in metres as float bits), `result` |
| `set_timer`* | `controller`, `timer_id`, `user_data`, `timeout` |
| `positions` | Player ship and ships with a directive (`trace_positions`); `npc_comm` with `muted` and `lines_left` (`trace_npc_comm`) |
| `rm_objective_zone`* | Zone picked for a random mission offer: `nickname`, `system`, `exclusion`, `candidates` |
| `rm_create` | `result` (0 ok, 1 no enemy group, 2 no offer, 3 no objective), `difficulty`, `offer_group`, `zone`, `dest_system`, `enemy_group`; `wait_event` waits for `rm_create.<result>`. The first 60. |
| `animation_started`, `animation_ended`, `animation_busy` | Letterboxed sequences; any animation that blocks clicks |
| `hud_pick` | `state` (`free`, `blocked`), `reason`. Whether the HUD takes clicks. |
| `control_target`, `mouse_click` | The control found and the click, with `step_frames` and `step_ms` |
| `dplay_connect`, `dplay_message` | The client's connect call; `kind` `connect_complete`, `enum_hosts_response` and others |
| `chat_packet`* | A chat message sent: kind `client` or `server`, `text`. The first 50. |
| `anticheat`*, `cheat_detected`*, `connection_limit`* | Server log lines about reports, the original's detector and connection limits: kind, `finding`, `hit`, `text` |
| `server_limit` | The connection limit lines of the server's console |
| `light_summary` | `max_enabled_lights` of the run (`light_count`) |
| `wait_state_done`, `wait_event_done`, `wait_event_elapsed`, `wait_control_done` | End of a wait, with the observed values |
| `scenario_stopped`, `wait_state_timeout`, `wait_event_timeout`, `wait_control_timeout`, `control_not_found` | Failed steps |

The trace has one line per event with `f` (frame), `t` (game seconds) and `event`. Besides the game events above it has `player`, `money`, `cargo` and `target` at every change, `spawn` and `despawn`, and every `trace_interval` a `state` line: the number of random numbers drawn so far (`rand`) and per ship `id`, `pos` (m), `rot` (degrees), `vel` (m/s), `hull`, `shield` (-1 without a shield) and `shield_up`. In multiplayer it has `packet` lines: `side`, `to`, `id` (channel × 256 + number, so `0x0201` is `FLPACKET_SERVER_CONNECTRESPONSE`), `size` and `hash`, for position reports (`0x0101`) also `obj`, `pos`, `throttle`, `ts` and `wall_ms`.

### Run overlay

A panel beside the game window shows title, purpose, step and progress of the run, in multiplayer also server events. It is not part of screenshots and videos unless `overlay_in_capture = true`.

## Scenario INI format

```ini
[probe]
max_seconds = 35
out_dir = docs/architecture/media/d3d8-to-d3d9-pipeline-rp9 ; optional repo-relative default
save_file = pilot_space_li01.fl                             ; optional fixture next to scenario
staged_save_name = fl_probe_pilot.fl                        ; must start with fl_probe_
char_name = fl_probe_pilot                                  ; matches [Player] name

[step_0]
action = wait
min_scene_frames = 5
seconds = 4.0

[step_1]
action = screenshot
path = intro-scene-solid.png

[step_2]
action = fill_mode
mode = wireframe

[step_3]
action = wait
frames = 3

[step_4]
action = screenshot
path = intro-scene-wireframe.png

[step_5]
action = quit
```

Supported `[probe]` settings:
- `max_seconds`: watchdog timeout in seconds (default `45`, at most `900`). The runner kills the process 15 s after it.
- `out_dir`: default repo-relative screenshot/video output directory.
- `save_file`, `staged_save_name`, `char_name`: optional single-player save fixture staging.
- `virtual_input`: `true` / `false` (auto-enabled when any input step is present).
- `video_width`, `video_height`, `video_fps`, `video_bitrate`: default H.264 `.mp4` recording settings (defaults: `960`, `540`, `30`, `2500000`).
- `trace_positions`: interval in seconds of the `positions` event (default `0`, off).
- `trace_npc_comm = <muted offset>, <lines offset>`: byte offsets of `m_CommMuted` and `m_CommLinesLeft` in `CContentNpcShip` for the staged Content.dll build; default off. Offsets that do not match the build give wrong values. `trace_npc_comm = pdb` reads both from the staged `Content.pdb` at runtime.
- `virtual_clock = <fps>`: the virtual clock of section 6, `1 / fps` seconds per frame (default `0`, real clocks). `virtual_clock_pace = realtime | none` (default `realtime`).
- `render_device = auto | null`: `auto` (default) takes the device the session offers (section 2); `null` takes the null device even on a display, so nothing is drawn, screenshots are skipped or fail as without a display adapter, and no compositor holds `Present` back: with `virtual_clock_pace = none` the game runs as fast as it can also in a background window.
- `control_lookup = fast | full`: how `mouse_click` and `wait_control` find a control (section 3; default `fast`).
- `info = <text>`: the step's line in the run overlay (section 13). The parser cuts a value at `;`.
- `on_failure = quit | continue` applies when `mouse_click` cannot find a control, `wait_control` exhausts its timeout and retries, or `wait_event` times out. Both settings fail the run. `quit` (default) skips the remaining steps and closes the game. It logs `scenario_stopped` with the step, action, reason, selector and expected event (`wait_for`). The runner prints `scenario stopped at step <n> (...)`. `continue` skips only the failed step.
- `multiplayer = true`: the run of section 12 (FLServer and the game on this machine). `mp_port`: the server's port (default `2402`). `mp_host`: the address the client connects to, `own` (default: this machine's first IPv4 address of an adapter that is up, link-local addresses excluded) or a literal that is loopback or one of this machine's addresses. The server's answer to the client's enumeration names this machine's own address, so the client connects there whatever `mp_host` is; `mp_connect_loopback = true` makes the probe set the host of the client's `IDirectPlay8Client::Connect` to `127.0.0.1` (`IDirectPlay8Address::AddComponent`; logged as `dplay_connect_loopback` with the address before and after). `mp_max_players`: the player limit in the server's `FLServer.cfg` (default `4`).
- `idle_connections = <1..16>` (multiplayer only): connections to the server that never log in, from `idle_connect.exe` (section 12). `idle_hold_seconds` (default `30`): how long they are held after the last connect at most (the hold ends when the server has closed every accepted connection); `idle_spacing_ms` (default `200`): the pause between two connects; `idle_source`: a source address in `127.0.0.0/8` for the device address (default: DirectPlay's choice).
- `seed = <n> | off`: `srand` value for `freelancer.exe` and `Server.dll` (default `1` with the virtual clock, otherwise `off`).
- `trace = true`: the gameplay trace of section 7. `trace_interval`: game seconds between `state` samples (default `1.0`). `trace_radius`: metres around the player's ship for `state` samples (default `10000`; negative: the whole system).
- `local_packet_trace = true` (single player; default off; `--set local_packet_trace=true`): every packet that crosses rpclocal.dll, the single player transport between freelancer.exe and Server.dll, as a `local_packet` line in the trace file of section 7, in the order of the pushes (written also without `trace`). The probe replaces the vtable slots of `IServerImpl::PushToServer` and `CLocalClientProxy::PushToClient` in the objects of rpclocal's `GetServerInterface` and `GetClientInterface` (the slots found by their symbols in the staged `rpclocal.pdb`; rpclocal reaches both functions only through these slots), once rpclocal.dll is loaded and again after a reload (`local_packet_hook` in the log with the slots). At the push, before the packet is queued, the line gets `dir` (`to_server`, `to_client`), `ch` and `op` (channel and opcode of the packet's `PacketID`), `type` (the class of the packet's vptr, its `vftable` symbol) and `fields`, the values of the class's members read from the packet object as `rpclocal.pdb` lays them out (base classes flattened, nested structs as objects). Left out because they differ between runs or hold no data: the `CDAPacket` base other than channel and opcode (use count, queue link, marshal state), padding members (`Pad` followed by `_` or a hex digit), the allocator bytes of the lists (`Allocator`, `AllocPad`) and pointer values: a pointer is `null` or `"ptr"`, except a `char` / `wchar_t` pointer (its text), a pointer to numbers or void whose length is another member of the struct (`<name>Size` in bytes, `<name>Count` / `<name>Length` / `<stem>Count` / `<stem>CharCount` in elements; up to 32 values, else `{"bytes": n, "fnv": "<FNV-1a>"}` of the block) and a pointer to a struct (its members, up to six pointers deep). An array with such a length member has only that many elements written (the others are never set, as the 8 `IDs` of a costume with `Count` 1); a struct with one pointer or array left without a length member and a member `Count` pairs these two. With these rules three runs of `regress_combat` on the virtual clock give the same 1477 packets, frames included. Lists (a `Head` / `_Myhead` pointer to nodes with `Next` and `Prev`), ranges (`Begin` / `_Myfirst` to `End` / `_Mylast`) and strings (`_Bx`, `_Mysize`, `_Myres`) are written as arrays and texts, by walking the nodes. Floats have 9 significant digits (doubles 17), a value that is no finite number is its bit pattern. The comment at the top of `probe/local_packets.cpp` lists the rules. Comparing two runs: `compare`, `repeat` and `compare-traces` add a `local packets:` line for single player traces (exact mode: the frame numbers count; with `--tolerance` they do not; `--ignore-event local_packet` leaves the packets out); `compare-local-packets <a> <b> [--no-frames] [--values-only]` compares the local packets of two traces or baselines alone: the counts per direction, channel and opcode, then the packets in order with their fields, and reports the first packet that differs with the path of the first different field. The default compares the class and member names too; use it when nothing in rpclocal's packet classes or payloads was renamed. `--values-only` compares the direction, channel, opcode and the member values in order without the class and member names; use it after a change that renames packet classes or payload members or turns written-out classes into templates. `save-local-packets <trace> <out>` writes a trace's local packets to a file. Baselines of the `regress_*` scenarios: `tools/harnesses/fl_probe/baselines/local_packet_trace/` (its README says how to regenerate them).
- `fault_log = true`: the fault handler of section 8 (default off).
- `heap_check = <frames>`: validate the heap at this frame interval and at shutdown (default `0`, off).
- `input_isolation = true | false`: real input kept away from the game and its window kept out of the foreground (section 3; default `true`, the client only).
- `skip_animations = true`: skippable letterboxed sequences and the camera moves between base rooms are skipped with Escape (section 3; default `false`).
- `run_permission_wait = false`: in a multiplayer run the server skips `WaitForServerRunPermission` and the client remoteserver.dll's `WaitForClientRunPermission`, so neither process waits for the other's frame (the two run-permission events are shared by all game processes of the session; default `true`).
- `server_busy_ms = <ms>`: the server busy-waits that long at the end of every other server frame, so the next frame's elapsed time is longer than the frame period, that frame does not sleep and the one after it is short (default `0`, off).
- `missile_trace = true`: the server's guided-missile trace (`missile_step` per physics step and missile, `missile_frame` per server frame while a missile flies, `missile_end`; the comment above `MissileTestTick` in `probe/server_tests.cpp` lists the fields). The probe hooks Server.dll's imports of `PhySys::Update`, `PhySys::AddToVelocity` and `PhySys::AddToAngularVelocityOS` (in Server.dll only `CSrvGuided::Seek` calls the last two, so each call is a steering call); a physics step is a `PhySys::Update` call after which the system's IVP time has moved.
- `missile_test = <launches>`: the missile trace, and the server fires that many lock-on missiles from the first player's ship: while it is docked the ship gets `missile_test_launcher` (default `missile01_mark01`) on `missile_test_hardpoint` (`HpWeapon02`) of loadout `missile_test_loadout` (`MP_ge_fighter`) and `missile_test_ammo_count` (`60`) rounds of `missile_test_ammo` (`missile01_mark01_ammo`); from `missile_test_delay` (`15`) real seconds after the launch into space, every `missile_test_interval` (`16`) seconds a crate (`pub::SpaceObj::CreateLoot`) `missile_test_range` (`700`) metres from the ship, `missile_test_angle` (`30`) degrees from its nose towards its x axis, moving at `missile_test_target_speed` (`0`) m/s along the ship's y axis; `IServerImpl::SetTarget` locks every equipment id of the ship on it and `IServerImpl::FireWeapon` fires them all at a point straight ahead, as a client's fire request does. The previous crate goes at the next launch; a hit destroys it (`target_gone` in `missile_end`). Server events `missile_launch`, `missile_tracked`, `missile_end`, `missile_hit` (counted, no log line) and `missile_test_done`, one interval after the last launch, with the totals over every traced missile: `launches`, `ended`, `hits`, `max_turn` (the largest turn rate after a physics step, rad/s), `turn_limit` (`missile_test_max_turn`, default `2.90333`, the max_angular_velocity of `missile01_mark01`) and `turn_over_steps` (steps whose turn rate is above the limit by more than 0.001 rad/s). The interval has to cover one missile's flight to its crate: about 3.5 s at 500 m and 4.6 s at 700 m; the next launch removes the crate.
- `light_count = true`: the light count of section 14 (`light_count` lines, `light_summary`).
- `lockable_backbuffer = false`: the staged `DACOM.INI` gets no `LOCKABLE_BACKBUFFER = true`. RP9 then may create the device with multisampling (`[Graphics] multisample_count`), and `screenshot`, `frame_dissect` and `video_start` cannot lock the back buffer; for measurements of the presentation with the game's own settings.
- `mute = true`: the runner mutes the game's sessions in the Windows volume mixer for the run (`probe_mute.py`); the game is not changed, and the summary gives the count as `audio_sessions_muted`. Windows keeps the mixer setting per executable path, so the staged `freelancer.exe` can stay muted in later runs of that working copy. `intro_movies.ini` sets it.
- `window_size = <width>, <height>`: the game's display size for this run. The runner writes `[Display] size` into the `PerfOptions.ini` the game reads (in single player the run's copy in `.staging/My Games/Freelancer`, or the owner's file for a run with its own settings file, which it restores after the run; in multiplayer the client's copy), so a framed window (`-w`) gets a client area and back buffer of that size; without the key the size is the owner's. `--set window_size=1200,900` takes a 4:3 picture of a scene.
- `group_feeling = <label>, <group>, <group>` (repeatable, requires `trace`) records the first faction's attitude towards the second when the player first enters a base or space. The probe calls `pub::Reputation::GetReputationGroup` and the group/group overload of `pub::Reputation::GetReputation`. The `group_feeling` event records `<label>` as the kind, both IDs, `result` and `value`. In single player the save's `[Group]` sections set all faction relations and its `house` lines the player's own reputation. Without `[Group]` sections every relation is neutral (0), so NPCs do not fight each other and random missions find no enemy faction. The hand-written scenario saves include the groups from `DATA/initialworld.ini`, as do `Restart.fl` and game-generated saves.
- `quit_grace = <seconds>`: time after the quit until the probe ends a process that has not exited (section 10; default `5`).
- `stage_file = <src> -> <dst>` (repeatable): copies `<src>` (relative to the scenario folder) to `<dst>` (relative to `tools/harnesses/.staging/`) before the game starts and removes it, with any folder left empty, afterwards. `<dst>` must not lie under `DATA`, `bin` or `EXE`. Content reads data files as `<data path>\<relative path>`, so a file staged as `fl_probe_msn/x.ini` is read by the game as `..\fl_probe_msn\x.ini` relative to `DATA`.
- `exe_file = <src> -> <name>` (repeatable): copies `<src>` beside the staged executables under the plain file name `<name>` for this run (not an executable, a library other than one named `fl_probe_*.dll`, a PDB or a configuration file the staging writes itself) and removes it afterwards. The staging copies no `decomp_extended.ini` from `bin\`, so this is how a scenario puts a settings file beside the EXE; the game reads the file of the `[Data] decomp_extended` name (else `decomp_extended.ini`) in the data folder and then beside the EXE, and the values of the one beside the EXE take precedence.
- `decomp_extended = [Section] key = value` (repeatable): a line of a `decomp_extended.ini` the runner writes beside the staged EXE for this run (under the `[Data] decomp_extended` name of the scenario's `freelancer_ini` lines, else `decomp_extended.ini`); `run --setting '[Section] key = value'` adds lines and replaces a scenario line of the same key. Every run's file starts with `[Graphics] frame_cap_sleep = true` and `[Plugins] game =` (no plugin of the game; section "Plugin scenarios"), which a scenario line of the same key replaces. A scenario states every setting it depends on this way (or through a staged file) instead of relying on a default; the fix switches are such keys (`[Fixes]`), so a before/after comparison is one build run with `--setting '[Fixes] <key> = false'` and with the scenario's own value. A scenario that also writes that name with `exe_file` is refused.
- `data_file`, `data_append`, `data_prepend = <src> -> <dst>`, `data_insert` and `data_replace = <src> -> <dst> @ [Section] key = value` (repeatable, one per destination) change staged game data for one run. Use an absolute source path or one relative to the scenario folder. The destination is a case-insensitive path below `DATA`, optionally starting with `DATA/`.
  - `data_file` replaces or adds a file. `data_append` adds the source after the game's text, decoding binary INI files first. `data_prepend` inserts the source before the game's text. Use it for loaders such as `mbases.ini` that accept the first section for a nickname.
  - `data_insert` adds the source lines at the end of the first `[Section]` of the game's text that has a `key = value` line (case-insensitive, spaces around commas ignored), decoding binary INI files first; no such section stops the run. Use it to add lines to a section whose later copy would replace the game's one, such as a `[Loadout]` (`scene_fx_mesh_tube.ini`).
  - `data_replace` puts the source lines in place of the first `key = value` line of that section (same match, same decoding); no such section stops the run. Use it where the position of a line counts, such as a row of `optlist.ini` (`scene_difficulty_row.ini`).
  - The runner replaces the `.staging/DATA` junction with a directory. It creates real directories along the path to each destination, copies other files in those directories and links other folders back to the game's folders. The original `DATA` remains untouched.
  - After the run, the runner unlinks junctions without following them, removes the staged directory and restores the original junction. It cleans up interrupted runs before the next test. For a comparison with stock data, `--set data_files=off` ignores all five settings for one run.
- `freelancer_ini = [Section] key = value` (repeatable): changes the staged `freelancer.ini` for this run. `[Section] key = value` replaces the key's lines in that section (or adds the line at the section's end; a missing section is added), `[Section] key += value` adds a line, `[Section] -key` removes the key's lines. The installed `freelancer.ini` is not written. In a multiplayer run `freelancer_ini` applies to both processes, `freelancer_ini_client` to the game only and `freelancer_ini_server` to FLServer only: with either of the two the runner writes the server's version as `bin/fl_probe_server.ini`, and the server's probe sends FLServer's opens of `freelancer.ini` there (`CreateFileA`, logged as `freelancer_ini_redirect`); the file is copied to `<out dir>/<scenario>.server_freelancer.ini` after the run. `--set freelancer_ini=off` drops all three for one run, for a comparison with the plain file. `--set freelancer_ini_drop=<key>, <key>` drops only the scenario's lines of those keys; `<key>:<text>` drops only the lines of that key whose value starts with the text (`option:ambient` drops `option += AMBIENT, 100` and keeps the other `option` lines). Example: `freelancer_ini = [Data] decomp_extended = fl_probe_decomp_extended.ini` with a `data_file` that stages `fl_probe_decomp_extended.ini`.
- `random_population = false`: the server's random population stays off (Content.dll's `s_SpacePopPopulationEnabled`, from the PDB; `random_population` events when the probe switches it off). Applies in the server's process and in single player.
- `player_invulnerable = true`: the first player's ship gets `pub::SpaceObj::SetInvincible(ship, true, false, 0)` after each launch (`player_invulnerable` with the ship id and the result). Applies in the server's process and in single player.
- `solar_spawn = true`: the server (its process, or single player) spawns a solar near the first player's ship with the calls of a random mission's solar (`CRmRuntimeMachine::SpawnSolar`): `pub::Reputation::Alloc`, `SetAffiliation` with `solar_spawn_faction` (default `fc_x_grp`, through `pub::Reputation::GetReputationGroup`) and `SetAttitude` -1 towards the player's reputation (`pub::Player::GetRep`); `pub::SpaceObj::CreateSolar` with `solar_spawn_arch` (`wplatform`), `solar_spawn_loadout` (`weapon_platform_li_01`), `solar_spawn_hitpts` (`1600`) and the nickname `solar_spawn_nickname` (`probe_wplatform_01`; the object id is its `CreateID`); `pub::AI::SubmitState` with a `CSetPersonalityParams` (state graph `NOTHING` as leader, the default `Personality` of Common.dll's constructor). The solar comes `solar_spawn_distance` (`500`) metres ahead along the ship's flight (along its nose when it is at rest) and `solar_spawn_side` (`0`) metres along its x axis, once the ship is in space, at least 2 s after the launch and slower than `solar_spawn_speed` (`5`) m/s, at the latest `solar_spawn_wait` (`20`) real seconds after the launch. Server events: `solar_spawn` (`ok`, `object`, every call's result, the position, the player's hull and shield); from the packet hook (multiplayer), `solar_create_packet` (`size` of each CREATESOLAR for the solar, wire id `0x0242`) and `solar_fireweapon` (counted per FIREWEAPON for the solar, wire id `0x0102`, the first five logged); `solar_spawn_seconds` (`30`) real seconds after the spawn `solar_test_done` with `server_beams` (the server's beams of the solar), `fireweapon`, `create_packets`, `create_size`, the player's `hull` and `shield` at the spawn and at the end and `solar_hull`.
- `projectile_count = true` (also on with `solar_spawn`, in every process): the probe replaces the `Init` entry of Common.dll's `CBeam` vtable (`CProjectile::Init`, which `CBeam` does not override; `projectile_hook` with the slot) and counts each beam the process creates under its owner id (`CProjectile::CreateParms::OwnerID`): `projectile_owner` at an owner's first beam, `solar_projectile` (counted; the first five logged) for the owner `CreateID(solar_spawn_nickname)`, and `projectile_summary` at the quit with the owners and their counts.
- `solar_spawn_attitude` (default `-1`): the solar's attitude towards the player (`0` neutral: a platform that does not fire).
- `solar_spawn_at = x, y, z`: the solar at this place of the player's system instead of ahead of the ship. By default, the probe calculates the position from the server's copy of the ship at spawn time. Just after launch from a docking ring, its velocity can reverse on a build without the GA-211 fix or reach thousands of metres per second with `hold_updates`. Use fixed coordinates if the solar must lie on the flight path. `solar_spawn` logs `ship_vel`, `forward` (the direction used), `fixed_place` and `distance`.
- `solar_watch = <s>` (default `1`; `0` off): sets the real-time interval between `solar_state` samples after spawn. The server records `distance`, `ship_pos`, `ship_speed`, the solar's `target` (`pub::SpaceObj::GetTarget`; a solar's turrets aim through their own gun targets, so it stays 0 for the stock platform), `attitude` and `reverse_attitude` (`pub::Reputation::GetAttitude` of the solar towards the player's reputation and back), `alive` (`pub::SpaceObj::ExistsAndAlive`, 0 alive), the solar's `beams` and FIREWEAPON packet counts and `first_shot_s`. The server immediately logs a target change as `solar_target`. The first FIREWEAPON for the solar is logged as `solar_first_shot` with `after_spawn_s`.
- `watch_object = <label>, <object>` (repeatable; the server's process and single player): the hull (`pub::SpaceObj::GetHealth`), shield and position of `player` (the first player's ship), `id:<nickname>` or an id, logged as `watch` (kind `<label>`) at the first read, when hull or shield change by more than 0.01, when the object has moved more than 100 m, and once when it is gone (`gone`).
- `ship_position_log = <ms>` (all processes, requires `trace`) sets the interval between `ship_pos` samples in real milliseconds. Set it to `1` for every client frame and server tick. The client reads its own position (`pos`) via `IObjInspect::GetPosition`. The server reads the first player's position via `pub::SpaceObj::GetLocation` and velocity (`vel`) via `pub::SpaceObj::GetMotion`. To align the samples, use `wall_ms` (UTC milliseconds from `GetSystemTimePreciseAsFileTime`, independent of the virtual clock).
- `rc_trace = true` (the server): Server.dll's calls of `PhySys::RCBegin` (a player's ship enters a system as a copy, seeded with the server's position and velocity) and `PhySys::RCSet` (a position report of the ship's owner) as trace lines `rc_begin` (`id`, `pos`, `vel`, `wall_ms`) and `rc_set` (`id`, `pos`, `ts`, the report's timestamp, `wall_ms`); `rc_trace_hooks` logs the patch. Works on the original server as well (exports of Common.dll). `update_pacing.py` reads them (`mp_position_updates.ini`). Each `rc_begin` also starts a watch of the copy for 3 real seconds, along the copy's forward axis at the first server tick after the seed (-z of `pub::SpaceObj::GetLocation`'s orientation): the log line `rc_handover` at the first `rc_set` of the ship (`id`, `gap_m`, the distance from the seed to the first report, `along_m`, its offset along the axis, `ts`, `after_ms` since the seed, `seed`, the seed's position, and `forward`, the axis) and at the end `launch_copy` (`id`, `back_m`, the largest drop of the copy's offset below the furthest offset reached, `tick_back_m`, the largest backward step between two ticks, `end_along_m`, `ticks`, `gone`), read every server tick.
- `server_objects = true` (multiplayer): every server tick the server's probe writes the id, type bits, position and velocity (`pub::SpaceObj::GetMotion`) of every ship of the server (Common.dll's `CObject::FindFirst`), the first player's ship and the wall clock into a named shared-memory block of this machine (`Local\fl_probe_server_objects`, no socket); the client's probe reads the newest block once per frame, before the frame's captures, for the place `server:` and the marker `server_ships` (section 14). The server logs `server_objects` with the ship count at the first write.
- `hold_updates = <s>` limits outgoing position reports for multiplayer demonstrations. The client probe drops `UPDATEOBJECT` packets (`CDPClient::Send`, ID `0x0101`) until the specified time has elapsed since the last forwarded packet. For example, `hold_updates = 1` allows at most one report per second. Between reports the server predicts the ship's movement. The client still treats dropped reports as sent.
- `receive_delay_ms = <ms>` (multiplayer client): every message DirectPlay hands to the game's client (`DPN_MSGID_RECEIVE`) is copied and given to the game's handler that much later by a thread of the probe, in the order it came (`receive_delay` at the first). The step `receive_delay` with `ms = <n>` changes the delay during the run (`receive_delay_step`); a message is never handed on before one that came earlier.
- `server_window_capture = <s>` (FLServer): sets the capture interval in real seconds. A probe thread finds FLServer's main window by its `msctls_statusbar32` child. For up to 40 captures, the thread logs `server_status_bar` with the status bar's panes (right edge and text of each, `SB_GETPARTS` and `SB_GETTEXTW` through `SendMessageTimeout`) and the window rectangle, and saves the window as `server_window_<n>.png` in the output folder (`PrintWindow`). A minimised window (the runner's default) is first shown without activation; `server_window = shown` (the scenario's `[probe]` or `--set server_window=shown`) starts it shown (`dev_server_traffic_panes.ini`, `scene_two_programs.ini`).
- `mp_character = <file>` (multiplayer, the decomp's server): a prepared character instead of one created in the run. Before the server starts, the runner writes into the server's user folder the fixture `scenarios/mpchar/accounts.cfg` (the server id), the folder of the account the client logs in with under that server id (`9c22227a-79bcaa4a-afe1c775-1cf27827`, folder and `name` file as `PlayerDB::CreateAccount` makes them) and the file, relative to the scenario folder, under the name the server gives the character's file (`Server_AccountDirName` of the `[Player]` `name`: `0e-aa5dab02.fl` for `fl_probe_pilot`). The file is plain text, which the server reads as it reads its own FLS1 files; nicknames stand for ids (`ship_archetype`, `equip`, `cargo`). A multiplayer file needs no `[Group]` sections (the server reads the feelings between groups from `initialworld.ini`); `rank` decides which ships the dealer sells. The scenario selects the character's row and Load (no New Character steps). Fixtures: `mpchar/li_fighter_li01.fl` (the new character the server makes, decoded), `mpchar/br_fighter_br01.fl` and `mpchar/br_fighter_loot_br01.fl` (Planet New London, a br_fighter with its package and two guns, rank 10, 100,000 credits; the second with four `rm_fusion_weapon_components`).
- `mp_admin = true` (multiplayer, the decomp's server): before the server starts, the runner writes the account of `mp_character` (the fixture `accounts.cfg` and the folder of `9c22227a-79bcaa4a-afe1c775-1cf27827` with its `name` file) into the server's staged user folder, with or without a prepared character, and an empty file `admin` in the account folder, which the server reads as admin rights (`CAccount::InitFromFolder`; the chat command `/teleport`, `docs/security.md`). The marker exists for this run only: the staged user folders are removed after it.
- Server log lines (the server's process): the probe replaces dacom.dll's `g_Fdump` (the shared logging function pointer) with a function that passes each line on and logs `LOG: anticheat <check> by ... client <n>: <finding>, hit <h>: ...` as `anticheat` (kind `<check>`, `finding`, `hit`, `text`; counted as `anticheat` and `anticheat.<check>`) and the original's `Possible cheating detected` as `cheat_detected`, and the connection limit lines (`Connections: ...`, DPServer.cpp) as `connection_limit` (kind `refused`, `login_timeout`, `pending_evicted`, `blocked`, `unblocked`, as the runner's `server_limit` lines; `text`), counted as `connection_limit.<kind>`; a client waits for one with `wait_event event = server.connection_limit.unblocked`. `server.anticheat.<check>.min_count` and similar checks read them.
- `log_present = true` (a D3D9 display): `present_params` at RP9's device creation and every `Reset` (`call`, `hr`, `windowed`, size, the presentation interval RP9 asked for and the one passed on, `swap_effect`, `multisample`, `multisample_quality`, `flags`, `back_buffers`, and `monitor_refresh`, the refresh rate of the monitor the device window is on). `log_hover = true`: `hover` (name, class, parent, cursor) whenever the interface object under the cursor (`s_Hover`) changes. `log_throttle = true`: `ship_throttle` when the client ship's throttle (`IObjInspect::GetThrottle`) changes; `s_PlayerThrottle` is only the last value the throttle keys or the wheel set. `log_window = true`: `window_state` (style, extended style, window and client rectangles, the monitor's rectangle and work area, the cursor clip, foreground, minimised, topmost, caption, popup) at every change and `fps` (frames of each real second).
- `read_value = <label>, <module>, <symbol>, <type>` (repeatable): reads a global variable of a game module (found in the module's PDB; a name in an anonymous namespace matches by its end) every frame and logs `read_value` (`kind` = label, `value`) at the first read and at every change. `<type>` is `float` (default), `double`, `int`, `byte` or `bool`. In a multiplayer run both processes read it; the server's events are checked with `server.read_value...`. Example: `read_value = lane_speed, common.dll, s_LaneTopSpeed, float`.
- `tier = <name>, ...` lists the test suites that include this scenario (`quick`, `smoke`, `crash`, `missions`, `settings`, `mp`, `full`, `engine`, `compat`, `guide`, `measure`; section "Test tiers"). Set `pass_expect = <set>` to use `[expect.<set>]` in place of `after` for this scenario.
- `original_server = <folder>` (multiplayer): the original installation whose `FLServer.exe` serves the client (section 12), relative to the repository; `original_server_libraries_off = <dll>, ...`: DACOM libraries left out of the copy's `dacomsrv.ini`.
- `title = <text>`, `purpose = <text>` (repeatable): the scenario's title and what it tests, for the run overlay (section 13). `overlay = false`: no overlay. `overlay_in_capture = true`: the overlay drawn into screenshots and video frames. `overlay_position = auto | right | inside` (default `auto`: right of the game's window, else left of it, else inside). `overlay_server_events = <event>, ...`: the server events a multiplayer client's overlay counts.

Supported `[step_N]` actions:
- `wait`: waits until `min_scene_frames` total 3D frames have rendered, then waits for `seconds`, `frames` (`SwapBuffers` calls), and `scene_frames` within the step.
- `fill_mode`: switches `mode` between `solid` and `wireframe`.
- `screenshot`: captures the current back buffer to `path` (resolved relative to `--out-dir` or `[probe] out_dir`). With `optional = true` the step is skipped, not failed, when the session has no D3D9 display adapter (render device `null`); the summary lists it under `skipped_screenshots`. Without it, and for `frame_dissect` and `video_start`, the runner stops with a message that names the step and the missing display adapter. `annotate = only | both | all | none` draws the markers and annotations of section 14 into the picture (`both` also keeps the plain one, `all` also writes the markers alone).
- `frame_dissect`: arms single-frame draw-call dissection on the next live 3D scene frame (`BeginScene` to `SwapBuffers`) and writes a complete bundle to `path` (or `--out-dir` / `[probe] out_dir` when omitted or `.`): `frame.json` (`schemaVersion: 1`, `kind: "fl-frame-capture"`), `final.png`, `stages/sNN.jpg` (full-resolution Q88 JPEG), `thumbs/dNNNN.jpg`, `masks/dNNNN.png`, and `assembly.mp4`. Supports optional `thumb_width` (`384`), `thumb_height` (`216`), `thumb_quality` (`60`), `assembly_video` (`true`/`false`), `video_width` (`960`), `video_height` (`540`), `video_fps` (`30`), and `video_bitrate` (`1000000`). `annotate = true` adds `final_annotated.png`, the markers and annotations of section 14 drawn into the dissected frame; `stage_overlays = true` adds `overlays/sNN.jpg`, the final picture with the pixels each stage changed (the union of its draws' masks) kept bright and outlined, the rest darkened, and the stage's id, draws and label in a band. A stage's label names what its draws' call stacks hold (a table of known functions in `probe/frame_dissect.cpp`, `kDissectCallerLabels`); a stage drawn into its own viewport is a HUD inset view. Call stacks (up to 12 frames) are captured via `CaptureStackBackTrace`, filtered to drop `RP9.dll` and `fl_probe.dll`, and resolved post-frame via DbgHelp against staged PDBs with repo-relative `src/...` paths.
- `video_start`: starts MP4 recording to `path` (optional `width`, `height`, `fps`, `bitrate` overrides); `annotate = true` draws the markers and annotations into the frames, `format = frames` writes PNG frames, `contact_sheet = true` adds a contact sheet (section 14).
- `clock = frames` on a `video_start` step selects frames by simulation frame number. Set `virtual_clock` at least as high as the output `fps`. For example, 600 frames at `virtual_clock = 60` produce 300 frames at 30 fps. Use `frames` for the matching wait. The default clock follows elapsed recording time.
- For repeatable single-player captures use `virtual_clock_pace = none`. Multiplayer keeps real-time pacing so the server can advance independently. A fixed video cadence does not synchronise network events across runs.
- `video_stop` drains both bounded queues before finalising the recording. Compare `frames_submitted` with `frames_written` and check `frame_clock`, `duration_s` (clip length) and `wall_s` (capture time). Deferred write errors fail this step.
- `key_down` / `key_up`: holds or releases `key` (supports single keys such as `W`, `S`, `A`, `D`, `SPACE`, `TAB`, `SHIFT`, `CTRL`, `ALT`, arrows, `F1`..`F12`, `VK_...`, modifier combos like `SHIFT+W`, or comma-separated lists).
- `key_tap`: presses `key`, holds for `frames` (default `2`) and optional `seconds`, then releases.
- `key_down` and `key_tap` wait until the HUD's pick has been free for 30 frames: the game drops a HUD command on the frame the HUD takes input again (after the launch cinematic, `CHUD_Maneuvers::OnEvent`), and a held key sends no second event. `PRINTSCREEN` (or `SNAPSHOT`) is the game's screenshot key.
- `client_report` (a multiplayer client): calls one method of the client's server interface (`g_Server`, an object of remoteserver.dll) with chosen values and the client's session id (`s_PlayerConnectionID`) through remoteserver.dll's exports, `count` times in one frame; refused (`client_report` with `ok` false, `client_report_refused`) unless the client's last DirectPlay connect named host `127.0.0.1` (`mp_connect_loopback`). The comment above `RunClientReport` in `probe/multiplayer.cpp` lists the reports (obj_collision, badlands_collision, munition, obj_update, mine, hail, launch_complete, jump_in_complete, hull_status, add_item, remove_item, set_cash, change_cash, good_buy, good_sell, dock) and their keys; an id is a number, `own_ship` (the id of the client's last position report, read from remoteserver.dll's `SPObjUpdate` entry) or `id:<nickname>`, a position `x, y, z`, `own` or `own_ahead:<m>`.
- `window`: `do = minimize`, `restore`, `deactivate` (the taskbar becomes the foreground window) or `activate` (the game's window again); logs `window_action`. Needs `input_isolation = false`. With `do = deactivate` and `reactivate_after = <s>` a thread of the probe, on the real clock and independent of the game's frames, captures the game's client area from the screen every `capture_every` seconds (default 1) while it is behind: `inactive_capture` with the real milliseconds since the step, the probe's frame count, whether the game is the foreground window, a hash and the mean brightness of the picture, and `<capture_path>_<n>.png` when `capture_path` is given; then it tries to bring the window back (`window_action` with `do` `reactivate`, counter `window_reactivated`). From this step on the game sees its real activation (`WM_ACTIVATEAPP`, `WM_KILLFOCUS`, foreground, focus and active window) although virtual input is on. The frame count shows whether the game presented frames meanwhile; screenshot steps during the time take the back buffer when the game draws. The screen capture can return a black picture (`PrintWindow` of the Direct3D window as well), and Windows can refuse the reactivation from the probe's thread (`ok` false) while the game still resumes its frames at that moment (`dev_run_when_inactive.ini`).
- `type_text` sends `text` to the focused control, one character every `char_frames` frames (default `2`). It posts `WM_CHAR` directly to the game window. The message pump (`KeyMapRouteInputMessage`) delivers each character and the probe logs `type_text` with the text and character count. By contrast, `key_tap` sends `WM_KEYDOWN` / `WM_KEYUP` and the virtual key state. `TranslateMessage` generates a character only if no game binding consumes the key, using the real keyboard state and layout. When creating a multiplayer character, click the name field before typing. The Create button (`SelectShip`) stays inactive and unavailable to lookup while the field is empty.
- `mouse_down` / `mouse_up`: presses or releases `button` (`left`, `right`, `middle`), optionally moving to `pos = x,y` first.
- `mouse_click`: moves to optional `pos = x,y` (`coords = auto|norm|pixel`), settles pointer hover, presses `button` for `frames` (default `2`), then releases.
- `mouse_click` with a control selector in place of `pos` clicks an interface control taken from the game's interface registry (section 3). A control must match every supplied selector. Available keys are `control` (the Win3D name, such as `BuySellTradeButton`), `control_class` (the RTTI class name, such as `CNNButtonControl`), `control_parent` (the name of any ancestor, such as `NavBar` or `NN_Dealer`), `control_data` (the `CWinControl` user data, decimal or `0x` hex; the navigation bar tabs and room buttons keep their tooltip ids there). `region = x0, y0, x1, y1` is the normalised part of the client area the control lies in (default `0, 0, 1, 1`); the registry match must lie in it or close to it, and a scan covers it. `grid` sets the spacing of the scan's points in pixels (default `16`). `timeout` is the time in seconds the step waits for the control to appear (default `30`). `min_rows = <n>`: the control must hold at least `n` entry rows (a table such as the server or character list). `settle = false` clicks without waiting for the control to stand still (section 3). `if_absent = skip`: a control that may not come (a prompt a setting can switch off) ends the step without a click once `timeout` has passed (`control_absent_skipped`), with no failure. `absent_if = <control>`: the step ends without a click as soon as this other control is shown, because the step's control cannot come any more then (the server list behind the multiplayer prompts: `absent_if = ServerTable`); the log line names it in `shown_instead`. Without access to the interface registry the time limit decides. A scan takes one frame per point, so a smaller region or a coarser grid makes it faster; with the virtual clock each frame also advances game time by `1 / fps` seconds.
- `wait_control`: waits until the control of the selector (keys and `region` as for `mouse_click`) is there (`state = present`, default) or not (`state = absent`), for at most `timeout` seconds (default `30`). Logs `wait_control_done`. `last_frame_ms` and `max_frame_ms` report the final and longest real frame intervals during the wait. Both are zero if the first lookup succeeds. With `retry_from = <step>` a step past its time limit goes back to that step (a click that the game has not taken yet, for example while a screen slides in), at most `retries` times (default `5`), and logs `wait_control_missed`; after the last retry, or without `retry_from`, it logs `wait_control_timeout`, which fails the run, and `on_failure` applies.
- `dump_controls`: logs every interface object of the registry as a `control` event (with its text for a text control; a contact-list row's name shows the list's row label, `CHUD_ContactList::m_RowLabels`), with `shown` for those that are active and visible, after a `dump_controls` event with the count and the camera values; with a selector only the matching objects (`matched`, of them shown `matched_shown`); without registry access it sweeps the region (`region`, `grid` as above) and logs every object hit.
- The game moves its cursor by the DirectInput mouse deltas times the mouse speed, so every move step also writes the target point into the game's cursor (`s_CursorX` / `s_CursorY` in `freelancer.exe`, addresses from the staged `freelancer.pdb`; logged once as `game_cursor`).
- `mouse_move`: smoothly interpolates pointer from optional `from = x0,y0` (defaults to current virtual cursor) to `to = x1,y1` over `seconds` and/or `frames` using `curve = smoothstep|linear` (`coords = auto|norm|pixel`; normalised `[0.0..1.0]` pairs scale resolution-independently across client dimensions).
- `wait_state` waits up to `timeout` seconds (default `60`) for all specified conditions to hold.
  - `animation = none` requires 15 consecutive frames without a letterboxed sequence, moving room camera, main menu slide or full-screen fade. This avoids gaps between successive animations.
  - `hud_pick = free` waits until the HUD accepts clicks. `target = set | none` checks whether the client's ship has a target. `npc_comm = unmuted` waits for an NPC announced by `npc_ship_created` with comm lines left to say.
  - `speed_below = <m/s>` and `speed_above = <m/s>` check speed. `near = x, y, z, r` requires the ship to be within `r` metres of the point. `moved = <m>` measures distance from the step's starting position. Single player reads the ship through Server.dll. Multiplayer reads the client ship object and estimates speed over at least 100 ms.
  - `effects = <type> >= <n>, ...` requires at least `n` live effects of each type with their centres on screen (section 14). Type names ignore case and the `EFT_` prefix. A trailing `*` matches a prefix and `a | b` sums counts. The probe logs `effects_waiting` counts once per second and final visible and live counts per type in `effects_in_view`.
  - The probe logs `wait_state_started`, then `wait_state_done` or `wait_state_timeout` with speed, distance, distance moved, letterbox, camera, fade, HUD pick, target and NPC comm states. A timeout fails the run and applies `on_failure`. For an optional condition use `on_timeout = continue`, which logs `wait_state_elapsed` without failing.
- `wait_event`: waits until the game-event counter `event` (an event name such as `guide_not_followed`, or `mission_message.failure`; in a multiplayer client `server.<event>` counts the events of the server's log, for example `server.missile_test_done`, and `server.<event>.<kind>` those with that `kind`, for example `server.connection_limit.unblocked`) has reached `count` (default `1`) since the game started (with `since_step = true` since the step began; `seen` in the log line counts the same way), or until `timeout` seconds (default `60`) have passed in this step. Logs `wait_event_done` or `wait_event_timeout`; a timeout fails the run, and `on_failure` decides whether the scenario ends there or continues with the next step. With `on_timeout = continue` the timeout is the planned end of the wait (an event that may or may not come within it): `wait_event_elapsed`, no failure.
- `quit`: posts `WM_CLOSE` to the game window.
- `camera`, `marker`, `annotate`, `interface`, `pair`, `pop_sphere`: the scene tools of section 14; each takes effect at once and the next step begins in the same frame.
- `receive_delay` (a multiplayer client): `ms = <n>`, the delay of `receive_delay_ms` from this step on; takes effect at once.
- `server_window` (a multiplayer client): asks the server's probe for a picture of FLServer's window, through a named file mapping and event of the session (`Local\fl_probe_server_window`, no socket; the server's probe listens from its first frame, `server_window_listen`). `view = summary | console | current` (default `current`): the server's probe posts `WM_COMMAND` 32780 (`CMD_VIEW_STATUS_SUMMARY`) or 32781 (`CMD_VIEW_CONSOLE`) only when the other view is active (both commands toggle; the summary form has no `WS_THICKFRAME`) and waits 700 ms; `size = <w>, <h>` gives the window that size without activation; `scroll = end` scrolls the console to its last line; then it paints the window again (`RedrawWindow`) and saves it (`PrintWindow`) at `path` (resolved as for `screenshot`). In these captures the summary form's labels and controls are not always all painted; `tries = <n>` (at most 8) takes that many captures 0.4 s apart and keeps the brightest. The server logs and counts `server_window` (`seq`, `view_before`, `view`, `switched`, `path`, `ok`, size, `hash`, `best_try`, `mean`); the client logs `server_window_request` and waits for the picture with `wait_event event = server.server_window`. A minimised window is first shown without activation. `command = <id>` (decimal or `0x` hex) posts that `WM_COMMAND` to the frame before the capture, after the view switch, the size and the scroll (MFC routes it to the active view first): the server's probe first sends `WM_INITMENUPOPUP` for the menu popup that holds the id, so the frame runs its update handlers as when the menu opens, and reads the item's state; after `command_wait` milliseconds (default 1500) every top-level window of the process that is new is logged with class and title, the first is saved as `<path>_command.png` (`PrintWindow`) and closed with `WM_CLOSE`, so a dialog does not stay open (`server_window_command` with `command`, `menu` (`popup`, `grayed`), `opened`, `captured`). Edit > Find (57636, `ID_EDIT_FIND`) is grayed in the summary view and opens the Find dialog in the console view.
- `ids_text` (client) immediately logs the text for each ID in `ids = <id>, <id>, ...` (decimal or `0x` hex).
  - The high word selects a loaded resource DLL. The list starts with `resources.dll`, followed by the `DLL` lines in the staged `freelancer.ini` file's `[Resources]` section, in order. The first lookup logs the list as `ids_text_access`.
  - As in `GetIDsStringWWithRawFallback`, the probe checks the string table first, then resource type 23 with the same number. Each `ids_text` event includes `module`, `module_loaded`, `kind` (`string`, `html`, `none`), `length` and `text` (up to 2,000 characters). `ids_text.empty` counts IDs without text.

## Expectations

After each run the runner checks the probe log against `[expect]`. Use `--expect <name>` to add the checks from `[expect.<name>]`, for example when comparing builds with different expected results.

```ini
[expect]
guide_not_followed.min_count = 1
mission_message.failure.text_id = 23175

[expect.before]
guide_not_followed.fail_text_id = 0x44160000
```

- The key is `<event>.<field>` or `<event>.<type>.<field>`. It selects the first log event with that `event` name and, when given, that `type` or `kind` value, and compares its `field` with the value. `#<n>` after the event name or after the type selects the n-th such event instead (counted from 1), for example `instant_tradelane#2.lane_id` or `idle_connect.refused#2.conn`, and `#last` the last one, for example `read_value#last.lane_speed.value`.
- The fields `min_count` and `max_count` compare the number of matching events instead (at least / at most the value).
- Values that parse as numbers (decimal or `0x` hex) compare as numbers; other values compare as case-insensitive text. A text value with `*` is a wildcard pattern (`*` any text, `?` one character).
- A value that starts with `>=`, `<=`, `>` or `<` compares the observed number with the number after it (`light_summary.max_enabled_lights = >4`).
- `spew.contains = <text>` and `spew.lacks = <text>` (repeatable) check the lines of the game's spew file written in this run (`FLSpew.txt`, named `fl_probe_spew_<hash>.txt` by the runner's settings file): some line holds the text, or none does (case-insensitive, `*` and `?` as above). In single player client and server write into the same file. The runner copies the file to `<out dir>/<scenario>.FLSpew.txt` (summary key `spew`). `spew.once = <text>` requires exactly one such line. The scenario parser cuts a value at `;`, so a pattern stops before a `;` of the line.
- `exit_code = <n>`: the game's exit code (default `0`; a fatal error answered by the probe gives `1`). With this key the run also passes when the game ends before its first 3D scene frame (a failed login, a fatal error at start).
- A run passes when every check holds, no `wait_event_timeout`, `wait_control_timeout`, `control_not_found`, `fault` (section 8) or failed `heap_check` was logged, and no prompt was open at the end. The summary lists each check with the observed value (`expect`), the traced `guide_not_followed`, `mission_message` and `tether_object` events (`game_events`), `passed`, the staged binaries folder (`bin`) and a short SHA-256 of its `Content.dll`, the render device (`render_device`), the answered message boxes (`message_boxes`) and the skipped optional screenshots (`skipped_screenshots`) and the control selectors without a match (`controls_not_found`). The exit code is `0` for a pass and `1` otherwise.

## Scenario groups

The head comment of a scenario file says what it tests, what a failure means and how to run it. `pass <tier> --list` lists the files of a tier.

| Files in `scenarios/` | Subject |
|---|---|
| `quick_space.ini` | The game starts, loads a save into Li01 space, draws and exits clean. |
| `crash_*.ini` | Data and save errors of `docs/crash_offsets.md`, one or more per file: the decomp logs the expected message or shows a fatal error. A build without the guards faults. |
| `regress_*.ini` | Regression runs in single player: flight, lane traffic, combat, launch, trade, repair, story, hostility between factions. |
| `s302_*.ini` | Guide, GotoVec and trade lane directives of NPCs (S3-02, GA-053). |
| `rm_*.ini`, `pop_sphere_system.ini` | Random mission offers and their zones, population exclusion spheres (GA-054, GA-055). |
| `client_*.ini` | Animation channels, joint blocks, trade lane entry cue (CB-203), background audio. |
| `decompext_*.ini`, `space_light_count_4.ini` | Loading of `decomp_extended.ini` (`docs/ini/decomp_extended.md`). |
| `plugin_*.ini`, `console_*.ini` | Plugin interface (`src/include/Decomp/Plugin.h`) and single player console (`plugins/console/`). |
| `options_timing.ini` | Time to open the Options screen and change its page. |
| `mp_*.ini` | Sessions with FLServer on this machine: join, trade, launch, dock, position reports, missiles, turret fire, report checks, ship purchases, connection limits. |
| `compat_original_server.ini` | The decomp's client on the original game's server. |
| `scene_*.ini`, `space_flight_video.ini`, `space_frame_dissect.ini`, `space_save_pilot.ini`, `menu_rp9_wireframe.ini` | Pictures and clips of the guides. |
| `space_light_count.ini` | Lights per object above the original's limit of four. |
| `intro_movies.ini` | The first intro movie plays to its end. |
| `dev_*.ini` | Developer switches (`docs/developer_switches.md`), read by hand. No tier. |

The fixtures (saves, mission scripts, data files) are in the subfolders of `scenarios/`.

### Regression, crash and mission scenarios

- They use the virtual clock (60 fps, seed 1) without pacing on the null render device, so a run takes as long as the game needs for its frames. `--set virtual_clock_pace=realtime` runs one at normal speed, `--set render_device=auto` draws it. A Direct3D 9 window in the background gets at most about 60 frames per second even without pacing.
- A test mission is a text script staged with `stage_file` and loaded by the save: `[StoryInfo] Mission = GenericMission, ..\fl_probe_msn\<name>.ini`. The scripts give the player's ship its orders, because the target keys select no object in these runs.
- A single-player save needs the `[Group]` sections of `DATA/initialworld.ini`. Without them all feelings between factions are 0: NPCs do not fight and random mission offers find no enemy faction.
- `suite` runs the crash scenarios only when `--only` names them (`suite --only "crash_*"`). A single file against a build without the guards: `run ... --bin path/to/old/bin`.

### Multiplayer scenarios

- They trace both sides. The client's virtual clock runs at real-time speed, because the server and DirectPlay use the real clock.
- `net_blocked.allow = *:1900, ff02::130, [ff02::130]:*` names the UPnP and IPv6 LAN requests that DirectPlay always sends and the network guard refuses.
- The position of the server's copy of a ship is not reliable shortly after a launch, so a test object on the flight path gets fixed coordinates (`solar_spawn_at`).
- A chat command or report check reads motion from 10 s after a launch; the scenarios wait 13 s.

### Settings file scenarios

`decompext_*.ini` stage their file as `DATA/fl_probe_decomp_extended.ini` and name it in `[Data] decomp_extended` of the staged `freelancer.ini`. The own name makes the comparison possible: with `--set freelancer_ini=off` the game does not find the file and uses the defaults, so the checks of changed values fail. `[Data] decomp_extended = none` turns loading off for one process (`freelancer_ini_server`, `freelancer_ini_client`).

### Paired captures

Many guide scenarios end with a `pair` step that reads the picture of an earlier run. Where the head comment gives no commands of its own:

1. Run the scenario with the build or setting to compare: `--bin <older-bin> --out-dir <dir>/before`. A fix that is always active needs a build from before the fix.
2. Run it with the current build: `--out-dir <dir>`.

## Animation channels and joint blocks

`client_channels.ini` samples an animation channel of a private mixer. The `channel_sample` events have the playhead, callback time and count, the binding and the mixer membership.

`client_joint_dump.ini` writes the joint blocks of every `.cmp` file under `DATA` into the trace. `compare` with two binary folders shows whether a change alters them.

## Comparing runs and builds

```powershell
# Run a scenario three times on bin/ and compare each trace with the first
python -m tools.harnesses.fl_probe repeat tools/harnesses/fl_probe/scenarios/regress_combat.ini --runs 3

# Run a scenario on two binary folders and compare the traces
python -m tools.harnesses.fl_probe compare tools/harnesses/fl_probe/scenarios/regress_combat.ini --bin path/to/old/bin --bin bin

# Compare two existing traces
python -m tools.harnesses.fl_probe compare-traces a.trace.jsonl b.trace.jsonl --tolerance frames=30,pos=50,vel=5,rot=5,hull=1

# Run every regression scenario once on bin/
python -m tools.harnesses.fl_probe suite

# Run two regression scenarios on bin/
python -m tools.harnesses.fl_probe suite --only trade --only launch

# Run every regression scenario at real-time pace
python -m tools.harnesses.fl_probe suite --pace realtime

# Run every regression scenario on two binary folders and require equal traces
python -m tools.harnesses.fl_probe suite --bin path/to/old/bin --bin bin --exact

# Prove the network guard without the game (section 11)
python -m tools.harnesses.fl_probe net-guard-test
```

- `suite` runs all `scenarios/regress_*.ini` files by default. Repeat `--only <name>` to select files by name without the extension, optionally omitting `regress_`. Patterns accept `*` and `?`.
  - Each scenario runs once per `--bin` folder (default `bin/`). With two folders, A runs first, then B. Add `--exact` to require matching traces using the same rules as `compare`.
  - A run must finish with all `[expect]` checks satisfied and only expected network refusals. Any `scenario_stopped`, `wait_event_timeout`, `wait_control_timeout`, `control_not_found`, `fault` or failed `heap_check` fails the run.
  - The runner prints `passed` or `failed` per scenario, or `same` or `differ` with comparison details for `--exact`. It includes run times and network refusals, followed by totals and elapsed time. If a run cannot start or produces no trace, the runner reports `failed (<reason>)` and continues. Exit code `0` requires all scenarios to pass and, with `--exact`, all traces to match.
  - `--set`, `--expect`, `--tolerance`, `--ignore-event` and `--force-build` apply to every run. Regression tests default to `virtual_clock_pace = none` and `render_device = null` for speed. Use `--pace realtime` when testing frame timing, audio or other code that reads the real clock.
- `repeat` writes `<scenario>.run<n>.trace.jsonl`; `compare` writes `<scenario>.A.trace.jsonl` and `<scenario>.B.trace.jsonl` (and the matching logs) under `.out/<scenario>/`. Each run must pass its `[expect]` checks.
- Without `--tolerance` the comparison is exact: line by line, frame numbers and every value included. This is the mode for runs with the virtual clock, which repeat exactly.
- With `--tolerance frames=..,pos=..,vel=..,rot=..,hull=..` (missing keys are `0`) each event kind is compared as its own sequence, so a different interleaving of kinds is accepted: the fields must be equal except `f`, `t` and `frame`, whose frame numbers may differ by `frames`; `state` samples are paired in order and their objects must be the same ships, with positions within `pos` metres per axis, velocities within `vel` m/s per axis, orientations within `rot` degrees (angle between the two rotations) and hull and shield within `hull`.
- `--ignore-event <kind>` (repeatable) leaves a trace event kind out of the comparison.
- The result is `same (<mode>, <n> trace lines)` with exit code `0`, or `differ (<mode>): <detail>` with the first differing line of each trace (line number after the ignored kinds are removed) and both paths, exit code `1`. `<detail>` names the first differing field (`.objs[3].pos[0]`), a value beyond tolerance (`state: objs[id 21].rot beyond tolerance`) or the line where one trace ends.

## Thorn tests (`thorn_tests`)

`thorn_tests` checks that a change to `Thorn.dll` (the scene script player) keeps its results. It runs without the game: two console programs (the replay and numeric tests, T1) load `dacom.dll`, `x86math.dll` and `Thorn.dll` from a copy of the binaries in `thorn_tests/.out/bins/<label>/` and write text logs. A run compares one hash per log with the reference in `thorn_tests/reference/`.

- Replay test (`thorn_replay.exe`): loads one scene script with the stock `.thn` files of `DATA` and the test's own scenes in `thorn_tests/scenes/` (named `SYNTHETIC\<file>`), attaches stub objects to the entities, plays the scene on a fixed schedule (frame by frame, a seek, a pause, a backward step, large steps, looped playback) and saves it. The log holds every entity and event record, every call Thorn makes into a stub with its arguments (floats exact), the clock after each tick, the saved text and Thorn's warnings. Each scene runs in its own process, once per profile: `client` attaches what `freelancer.exe` attaches and answers the same interfaces; `extended` also attaches hardpoints and sub-scenes, answers the light interface without D3D, and gives the engine a COM context, so user events exist.
- Numeric test (`thorn_numeric.exe`): calls the curve and path components directly with edge inputs, seeded random inputs and every curve and path of the stock scenes, and writes each result as exact bits (curve values also as the 80-bit x87 value). It runs once with the game's floating-point mode (24-bit precision, round to nearest, exceptions masked; `pc24`) and once with 53-bit precision (`pc53`, for information).
- Helper comparison test (T2, `thorn_t2.exe`, command `t2`): needs no game binaries. It compiles the plain C++ helpers of `src/Engine/Thorn/ThornMath.h` next to copies of the forms they replaced (x87 assembly, naked functions, staged stores; kept only in `thorn_t2.cpp`) and compares their result bits in `pc24` and `pc53`: each edge value (0, -0, 1 and its neighbours, large, small, subnormal, infinity, NaN) in each input position, 200,000 seeded random cases per check, and the keys of the stock curves and the points and orientations of the stock paths (taken from the numeric test's log of the reference binaries). A difference counts as `nan` (both results NaN), `tiny` (a subnormal or tiny input or a subnormal result) or `other`; an `other` difference in `pc24` makes the run fail. `--exhaustive` also compares the quaternion log and exp for every float input that decides their sine (several minutes on all cores). The log goes to `thorn_tests/.out/t2/t2.log`.

```bash
# From the repository root (python -I tools/harnesses/thorn_tests <command> in isolated mode)
# Compile the three programs into thorn_tests/build/
python -m tools.harnesses.thorn_tests build

# Compare the numeric helpers with their original forms (T2); --only <check name start>,
# --cases <n>, --exhaustive
python -m tools.harnesses.thorn_tests t2

# Copy bin/ (or --bin <folder>) into .out/bins/<commit>-<Thorn.dll hash>/, run both tests
# and compare with the reference
python -m tools.harnesses.thorn_tests all

# One test, a few scenes, or one profile; --keep-logs also writes the logs into .out
python -m tools.harnesses.thorn_tests replay "SCRIPTS\BASES\li_01_*" --profile client --keep-logs
python -m tools.harnesses.thorn_tests numeric

# Print the log difference of one scene or of the numeric groups between the reference's
# binaries and bin/ (--old <label> and --bins <label> pick other staged copies)
python -m tools.harnesses.thorn_tests diff "SCRIPTS\BASES\br_01_bar_ambi_int_01.thn"
python -m tools.harnesses.thorn_tests numeric-diff --fpu pc24 --group "curve CatmullRom*"

# Run both tests three times and compare the logs; make a run the new reference
python -m tools.harnesses.thorn_tests determinism --runs 3
python -m tools.harnesses.thorn_tests all --bins <label> --write-reference
```

The reference files name the staged binaries they come from (label, commit, hash of `Thorn.dll`). Keep that staged folder (or stage the same build again) so that `diff` can run the old binaries. `diff --ignore-ids` hides the event IDs. A full run of both tests takes two to three and a half minutes with eight scenes at a time (the replay test 110 to 195 s, the numeric test 5 to 9 s). Three runs of both tests on the same binaries give the same hashes.

What the tests do not reach:
- No stock scene has the event types `USER_EVENT`, `START_SUB_SCENE`, `REVERB_PROP_ANIM` and `SUBTITLE` or the entity types `HARDPOINT` and `SUB_SCENE`. Only the test's scenes in `scenes/` use them.
- The stubs return fixed values (the hardpoint transforms are made from the entity and hardpoint name). A behaviour that depends on what the real game objects return is not checked.
- The first `LinearPCurve` factory cannot be created by name; DACOM returns the one registered last.
- Scenes run with `SetComContext` only in the `extended` profile; the loader's `SetLoadParser` and `SetSaveParser`, `LoadFromPath`, `SaveToPath` and the editing calls (`AddEntity`, `AddEvent`, `UpdateEntity`, `RemoveEvent`) are not called.

The decomp guards five bugs of `Thorn.dll`, and the logs show the guarded results (docs/deviations.md): a path's `Save` stops at the end of the buffer when the point text is longer than `EstimateSize` predicts; `WrapEvaluate` with period 0 or with `INT_MIN` and period -1 returns a value instead of a division fault; `AddKey` and `ReplaceKey` refuse a NaN time; the Hermite curves stay inside their knot array for a NaN time; an orientation path with one point fails `GetTransformAt` and `GetOrientationAt`. The numeric test still gives `Save` a larger buffer and logs how many bytes it wrote, writes only `nan` for a NaN result, and fills the stack with zeros before each Thorn call.
