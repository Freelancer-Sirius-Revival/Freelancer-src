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
; What the scenario tests and what a failure means. How to run it.
[probe]
tier = guide
max_seconds = 35
save_file = pilot_space_li01.fl
staged_save_name = fl_probe_pilot.fl
char_name = fl_probe_pilot

[step_0]
action = wait_control
control = HUD_Status
timeout = 30

[step_1]
action = screenshot
path = space.png

[step_2]
action = quit

[expect]
entered_space.min_count = 1
```

A value ends at the first `;`. Comment lines above the first section are the head comment; its first sentence is the overlay's purpose when `purpose` is missing. Source paths are relative to the scenario's folder.

### `[probe]`: run

| Key | Meaning (default) |
|---|---|
| `tier` | [Test tiers](#test-tiers-pass) of the scenario, comma separated. |
| `pass_expect` | The set `[expect.<name>]` that a pass applies (`after`). |
| `max_seconds` | Real seconds until the watchdog quits the run (45, at most 900). The runner ends the process 15 s later; without the key 50 s after the start. |
| `quit_grace` | Seconds after the quit until the probe ends a process that still runs (5, at least 1). |
| `on_failure` | `quit` ends the run at a failed wait or click, `continue` goes on with the next step (`quit`). The run fails with both. |
| `out_dir` | Folder of the pictures, relative to the repository (`.out/<scenario>`). |
| `save_file`, `staged_save_name`, `char_name` | Save to load, its name during the run (`fl_probe_pilot.fl`; must have the form `fl_probe_*.fl`) and the `name` of its `[Player]` (`fl_probe_pilot`). |
| `virtual_clock` | Frames per game second of the virtual clock, 1 to 1000 (0, real clocks). |
| `virtual_clock_pace` | `realtime` or `none`, as fast as possible (`realtime`). |
| `seed` | Seed of the random numbers in `freelancer.exe` and `Server.dll`, or `off` (1 with the virtual clock, else `off`). Random missions keep their own seed. |
| `render_device` | `auto` or `null`, nothing drawn (`auto`). |
| `lockable_backbuffer` | `false`: the game's own presentation settings, no captures (`true`). |
| `window_size` | `<width>, <height>` of the game's picture (the owner's setting). |
| `virtual_input` | The scenario's input instead of the real one (on when a step needs it). |
| `input_isolation` | Real input kept away from the game, window in the background (`true`). |
| `control_lookup` | `fast` or `full`, a scan of every grid point (`fast`). |
| `skip_animations` | Skips letterboxed sequences and camera moves in bases with Escape (`false`). |
| `intro_movies` | `true` plays all startup movies, `first` the first one (`false`). |
| `mute` | Mutes the game in the Windows volume mixer (`false`). Windows keeps the setting for the path of the EXE, so later runs of the working copy can stay muted. |
| `random_population` | `false` keeps the random population off (`true`). |
| `player_invulnerable` | The first player's ship takes no damage after each launch (`false`). |
| `title`, `purpose` | Texts of the overlay; `purpose` can repeat. |
| `overlay`, `overlay_in_capture` | Show the panel (`true`); draw it into pictures (`false`). |
| `overlay_position` | `auto`, `right` or `inside` (`auto`). |
| `overlay_server_events` | Server events the panel counts (`entered_base, launched, docked, despawn`). |
| `video_width`, `video_height` | Size of clips in pixels, at least 64 (960, 540). |
| `video_fps`, `video_bitrate` | Frames per second, 1 to 120 (30); bits per second (2500000). |

### `[probe]`: staged files and settings

The entries of this table can repeat and are undone after the run.

| Key | Meaning |
|---|---|
| `stage_file = <src> -> <dst>` | Copies a file below `.staging/`, not into `DATA`, `bin` or `EXE`. The game reads `fl_probe_msn/x.ini` as `..\fl_probe_msn\x.ini`. |
| `exe_file = <src> -> <name>` | Copies a file beside the staged EXE, for example a settings file. No EXE, no PDB, a DLL only with the name `fl_probe_*.dll`. |
| `decomp_extended = [Section] key = value` | A line of the settings file beside the EXE. State every setting the scenario depends on. `--setting` replaces a line of the same key. Not together with an `exe_file` of that name. |
| `data_file = <src> -> <dst>` | Adds or replaces a file below `DATA` for this run. |
| `data_append`, `data_prepend` | The same form: adds the source after or before the game's text. `data_prepend` is for files where the first section of a nickname counts. |
| `data_insert = <src> -> <dst> @ [Section] key = value` | Adds the lines at the end of the first such section with this line. |
| `data_replace` | The same form: puts the lines in place of the first such line. |
| `freelancer_ini = [Section] key = value` | Replaces the key in the staged `freelancer.ini`. `key += value` adds a line, `-key` removes the key. |
| `freelancer_ini_client`, `freelancer_ini_server` | The same for one process of a multiplayer run. |

Binary INI files are converted to text first. Several `data_append` entries of one destination add their sources in order; of any other repeated destination the last entry counts. The runner replaces the junction `.staging/DATA` with a folder for the run; the files in `DATA/` do not change.

Only with `--set`: `data_files=off` leaves out all `data_*` entries, `freelancer_ini=off` all `freelancer_ini*` lines, `freelancer_ini_drop=<key>, <key>:<text>` the lines of these keys (with a value that starts with the text).

### `[probe]`: trace and measurements

| Key | Meaning (default) |
|---|---|
| `trace` | Gameplay trace (`false`). |
| `trace_interval`, `trace_radius` | Game seconds between `state` lines (1.0); metres around the player's ship, negative for the whole system (10000). |
| `local_packet_trace` | Every packet between `freelancer.exe` and `Server.dll` in single player as `local_packet` (`false`). `probe/local_packets.cpp` describes the fields. |
| `trace_positions` | Seconds between `positions` events (0, off). |
| `trace_npc_comm` | `pdb`, or the two offsets of the comm fields for the staged `Content.dll` (off). |
| `fault_log` | Logs exceptions with the call stack (`false`). |
| `heap_check` | Frames between two checks of all heaps, also at the quit (0, off). |
| `read_value = <label>, <module>, <symbol>, <type>` | Logs a global variable at every change; `float`, `double`, `int`, `byte` or `bool` (`float`). Can repeat. |
| `watch_object = <label>, <object>` | Logs hull, shield and position as `watch` at a change. The object is `player`, `id:<nickname>` or an id. Server or single player. Can repeat. |
| `group_feeling = <label>, <group>, <group>` | Logs the feeling of the first faction towards the second once. Needs `trace`. Can repeat. |
| `light_count` | Most lights on one object, as `light_count` every second (`false`). |
| `log_present`, `log_hover`, `log_throttle`, `log_window` | Log the device parameters, the control under the cursor, the ship's throttle, the window state and frames per second (`false`). |
| `ship_position_log` | Real milliseconds between `ship_pos` lines of client and server (0, off). Needs `trace`. |
| `projectile_count` | Counts the beams of each owner in every process (`false`). |
| `audio_focus_test`, `lane_trace`, `channel_trace`, `joint_dump` | Tests of the `client_*` scenarios (`false`). |

### `[probe]`: multiplayer

| Key | Meaning (default) |
|---|---|
| `multiplayer` | Runs FLServer and the game (`false`). |
| `mp_port`, `mp_max_players` | Server port (2402); player limit, 1 to 128 (4). |
| `mp_host` | `own` or an address of this machine (`own`). |
| `mp_connect_loopback` | The client connects to `127.0.0.1` (`false`). `client_report` needs it. |
| `mp_character` | Character file for the test account, plain text (none: the scenario creates one). `rank` decides which ships the dealer sells. |
| `mp_admin` | The test account has admin rights (`false`). |
| `original_server`, `original_server_libraries_off` | Folder of an original installation whose server runs; libraries to leave out of it. |
| `server_window` | `shown` starts FLServer's window visible (minimised). |
| `server_window_capture` | Real seconds between pictures of FLServer's window and its status bar, at most 40 (0, off). |
| `idle_connections` | Connections that never log in, 1 to 16 (0). |
| `idle_hold_seconds`, `idle_spacing_ms`, `idle_source` | How long they stay after the last connect (30); milliseconds between two (200); their source address in `127.0.0.0/8` (automatic). |
| `run_permission_wait` | `false`: client and server do not wait for each other's frame (`true`). |
| `server_busy_ms` | Milliseconds of extra work in every other server frame (0). |
| `hold_updates` | The client drops position reports until this many seconds after the last one sent (0, off). |
| `receive_delay_ms` | Milliseconds until a received message reaches the client (0). |
| `server_objects` | The client can read the server's ship positions, for the place `server:` and the marker `server_ships` (`false`). |
| `rc_trace` | Traces the server's copy of a player's ship after a launch: `rc_begin`, `rc_set`, `rc_handover`, `launch_copy` (`false`). |
| `missile_trace` | Traces guided missiles on the server (`false`). |
| `missile_test` | Number of missiles the server fires from the first player's ship at a crate (0). |
| `missile_test_range`, `_angle`, `_target_speed` | Crate: distance in metres (700), degrees off the nose (30), speed in m/s (0). |
| `missile_test_interval`, `_delay` | Seconds between two launches (16), longer than one flight, because the next launch removes the crate; seconds from the ship's launch to the first (15). |
| `missile_test_max_turn` | Turn limit of the check in rad/s (2.90333). |
| `missile_test_loadout`, `_hardpoint`, `_launcher`, `_ammo`, `_ammo_count` | Equipment (`MP_ge_fighter`, `HpWeapon02`, `missile01_mark01`, `missile01_mark01_ammo`, 60). |
| `solar_spawn` | The server or single player spawns a hostile object near the first player's ship (`false`). |
| `solar_spawn_arch`, `_loadout`, `_nickname`, `_faction`, `_hitpts` | The object (`wplatform`, `weapon_platform_li_01`, `probe_wplatform_01`, `fc_x_grp`, 1600). |
| `solar_spawn_distance`, `_side`, `_at` | Metres ahead (500) and to the side (0), or a fixed place `x, y, z`. |
| `solar_spawn_speed`, `_wait` | Spawns once the ship is slower than this in m/s (5), at the latest this many seconds after the launch (20). |
| `solar_spawn_attitude`, `_seconds` | Attitude towards the player (-1, hostile; 0 neutral); seconds until the result `solar_test_done` (30). |
| `solar_watch` | Seconds between `solar_state` lines (1; 0 off). |

`probe/server_tests.cpp` describes the events of the missile and solar tests.

### Steps

Steps run in the order of their numbers. Every step can have `info`, its line in the overlay.

| Action | Keys (default) |
|---|---|
| `wait` | `min_scene_frames`: 3D frames since the start; then `seconds`, `frames` and `scene_frames` within the step. |
| `quit` | Closes the game. |
| `fill_mode` | `mode`: `solid` or `wireframe`. |
| `screenshot` | `path`; `annotate`: `none`, `only`, `both` (also the plain picture), `all` (also the markers alone), `markers` (only the picture with markers) (`none`); `optional`: skipped without a display adapter (`false`). |
| `video_start` | `path`, `width`, `height`, `fps`, `bitrate`; `annotate` (`false`); `clock = frames`: frames by game time, needs `virtual_clock` of at least `fps`; `format = frames`: PNG files in `<name>_frames/`; `progress`: planned seconds, for a time bar; `contact_sheet`: eight frames in `<name>_sheet.png` (`false`). |
| `video_stop` | Ends the clip. The step fails when a frame could not be written. |
| `frame_dissect` | Takes the next 3D frame apart into its draw calls: `frame.json`, `final.png`, `stages/`, `thumbs/`, `masks/`, `assembly.mp4` in the folder `path`. `thumb_width`, `thumb_height` (384, 216), `thumb_quality` 10 to 100 (60), `assembly_video` (`true`), `video_bitrate` (1000000), `annotate`, `stage_overlays` (`false`). |
| `key_down`, `key_up` | `key`: letters, `SPACE`, `TAB`, `SHIFT`, `CTRL`, `ALT`, arrows, `F1` to `F12`, `PRINTSCREEN`, `VK_...`, combinations such as `SHIFT+W`, or a list. |
| `key_tap` | `key`, `frames` held (2), `seconds`. Like `key_down` it waits until the HUD has taken input for 30 frames. |
| `type_text` | `text` for the control with the key focus, `char_frames` per character (2). Click a name field first. |
| `mouse_move` | `from` (the cursor), `to`, `seconds`, `frames`, `curve`: `smoothstep` or `linear` (`smoothstep`), `coords`: `auto`, `norm` (0 to 1) or `pixel` (`auto`). |
| `mouse_down`, `mouse_up` | `button`: `left`, `right`, `middle`; `pos`. |
| `mouse_click` | `button`, `frames` held (2), `pos` or a selector. With a selector: `timeout` (30 s), `settle`: wait until the control stands still (`true`), `if_absent = skip`: no failure when it does not appear, `absent_if = <control>`: ends the step without a click when that control is shown. |
| `wait_control` | A selector, `state`: `present` or `absent` (`present`), `timeout` (30 s), `retry_from`: step to go back to after the time limit, at most `retries` times (5). |
| `dump_controls` | Logs all interface objects, or those of a selector, with name, class, parent, text and screen point. |
| `wait_event` | `event`: a counted event, `server.<event>` or `server.<event>.<kind>` for the server's log; `count` (1); `since_step`: count from this step on (`false`); `timeout` (60 s); `on_timeout = continue`: no failure. |
| `wait_state` | All given conditions hold, within `timeout` (60 s); `on_timeout`. See below. |
| `window` | `do`: `minimize`, `restore`, `activate`, `deactivate`, `activate_plain`, `clear_clip`. Needs `input_isolation = false`. With `deactivate`: `reactivate_after` seconds, `capture_every` seconds (1), `capture_path`. |
| `ids_text` | `ids`: logs the texts of these string ids. |
| `client_report` | `report`, `count` and its values: sends a wrong report from a multiplayer client. The comment "Deliberately wrong client reports" in `probe/multiplayer.cpp` lists them. Only to `127.0.0.1`. |
| `receive_delay` | `ms`: new value of `receive_delay_ms`. |
| `server_window` | Picture of FLServer's window at `path`: `view`: `summary`, `console`, `current` (`current`), `size`, `scroll = end`, `tries` 1 to 8, the brightest counts (1), `command`: menu command to send, `command_wait` ms (1500). Wait with `event = server.server_window`. |

A selector is one or more of `control` (name), `control_class`, `control_parent` (name of any ancestor) and `control_data` (number, such as the tooltip id of a tab). `region = x0, y0, x1, y1` limits it to a part of the window (0 to 1), `grid` is the spacing of a scan in pixels, 2 to 64 (16), `min_rows` the entries a table must have (0).

Conditions of `wait_state`:

| Key | Holds when |
|---|---|
| `animation = none` | 15 frames without a letterboxed sequence, camera move, menu slide or fade. |
| `hud_pick = free` | The HUD takes clicks. |
| `target = set`, `none` | The ship has a target, or none. |
| `speed_below`, `speed_above` | Speed in m/s. |
| `near = x, y, z, r` | The ship is within `r` metres of the point. |
| `moved` | Metres from the place at the start of the step. |
| `npc_comm = unmuted` | `trace_npc_comm` has read an NPC ship, and none has its comm muted. |
| `effects = <type> >= <n>, ...` | At least `n` live effects of the type on the screen. `*` at the end matches the rest of a name, `a \| b` adds two types. |

### Scene steps

These steps take effect at once. Markers and annotations are drawn into captures only.

`camera` sets the view until the next `camera` step. `mode`:

| Mode | Keys (default) |
|---|---|
| `game` | The game's camera (default). |
| `overview` | From above, north up: `center` or `target` (`player`), `radius` in metres over half the picture's width (30000). |
| `free` | `pos`, `look_at` or `target`, `velocity` in m/s. |
| `orbit` | `target`, `distance` in metres (60), `yaw` (0), `pitch` (15), `spin` in degrees per second (0), `frame`: `world` or `target`, angles relative to the object (`world`). |
| `follow` | `target`, `distance` behind (60), `height` above (15). |

All modes: `fov`, the horizontal half-angle at 4:3 in degrees (0, the game's), and `lock_target`: keeps the object the target names now (`false`).

A place is `x, y, z`, `player`, `ship:<id>`, `obj:<id>`, `object:<nickname>`, `nearest:<type>` (`ship`, `station`, `planet`, `solar`, `lane`, `loot`, `missile`), each also with `@<hardpoint>` (single player) or `+local:x, y, z` (right, up, back in metres). In a multiplayer client also `server:player` and `server:<id>` (`server_objects`), for markers `round:player` and `round:other`.

`marker` adds a marker with the key `id`; the same `id` replaces it, `clear = <id>` or `all` removes it. Common keys: `kind` (`box`), `at`, `to`, `label`, `color` (a name or `r, g, b`), `size` in pixels (box 14, others 18), `radius` in metres (0), `offset` in pixels, `width` of lines (2).

| Kind | Draws |
|---|---|
| `box`, `circle`, `sphere`, `label` | A shape at `at`; `sphere` with its real `radius`, `dashed = true`. |
| `line`, `arrow` | From `at` to `to`; `{m}` in the label is the distance. |
| `locator` | A point of the ship, with `radius` in metres. |
| `model_points` | The points `hardpoints` of the player's ship with labels at the margins. |
| `hardpoints` | The points `hardpoints` of the object at `at`. |
| `control` | A frame around the control `control`. `size` and `radius` are half its width and height in pixels. |
| `dim` | Darkens everything outside a circle: `dim` brightness (0.4), `feather` edge in pixels (40). |
| `ships`, `solars`, `lanes`, `loot`, `missiles` | All objects of the type. `labels`: `true`, `name`, `type`, `faction_type`; `labels_skip` and `filter` (regular expressions). Ships: `fresh` with `fresh_color` marks later arrivals, `color_by = faction`, `new_seconds` with `new_color` marks new NPC ships. |
| `zones` | Zones of the system's file that match `filter`: `fill` opacity (0), `dashed = <kind>, ...`, `labels`, `numbers = path`. Kinds: `path`, `field`, `exclusion`, `mission`, `lane`, `damage`, `population`, `other`; `color_<kind>`. |
| `spawn_points` | Where NPC ships were created since the step. |
| `track`, `camera_track` | The path of the player's ship; of the game's camera, from the time it is within `radius` of `at`, with a mark every `tick_seconds` (0). |
| `npc_route` | The path of the ship at `at`, its goto orders and its current behaviour. |
| `effects` | Live effects of `types`; `scaled` draws their size. |
| `rm_offers` | Zones of random mission offers; `picks` shows all picks, `alert_color`. |
| `pop_spheres` | Population exclusion spheres. |
| `surface` | Collision hull `part` (`Root`) of the `.sur` file `file` at `at`; `only`, `color_<name>`. |
| `rounds` | Shots and missiles by owner: `color`, `color_player`. |
| `server_ships` | Ships where the server has them: `player` (`false`), `missing` only ships the client does not have, `lines` to the client's position. |
| `sent_updates` | Where the client sent position reports. |
| `position_gap` | Distance between the client's and the server's position of a ship. |

| Action | Keys (default) |
|---|---|
| `annotate` | `title`, `caption`, `legend = <color>: <text>` (can repeat), `scale_bar` of an overview (`true`), `margin`: texts beside the picture instead of on it, screenshots only (`false`), `clear`. |
| `interface` | `hide`: HUD, texts and cursor off, or back on with `false` (`true`). Capture a frame later. |
| `pop_sphere` | `mode`: `add` or `remove`, `system` (the player's), `pos` (`player`), `radius` in metres (10000). |
| `pair` | Joins screenshots into `path` (`pair.png`), see below. |

Texts can have counts: `{<marker id>}`, `{<marker id>_all}`, `{ships}`, `{solars}`, `{lanes}`, `{spheres}`, `{lights}` (`light_count`), `{report_age}` and `{report_limit}` (`hold_updates`).

Keys of `pair`: `left`, `middle`, `right` (paths) with `<panel>_label` and `<panel>_sublabel`; `title`, `caption`, `legend`; `zoom = x0, y0, x1, y1` in source pixels adds a row of enlargements (can repeat), with `zoom_label` and `zoom_<panel>` for another place in one panel; `difference = <gain>` adds a panel with the difference of two pictures, with `difference_label`. `fit = height` joins pictures of different shape at one height: `panel_height` (the lowest), `gap` in pixels (6), `gap_arrow`, `gap_above`, `gap_below` (an arrow needs a gap of at least 40), `crop` and `box = <panel>, x0, y0, x1, y1, <n>`.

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
