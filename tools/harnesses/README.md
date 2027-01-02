# In-game testing with `fl_probe`

`fl_probe` runs scenarios in the compiled game with the local `DATA` folder. A Python runner stages a game folder and starts the game; a 32-bit DLL in the game gives input, records events and takes pictures. `src/`, `bin/` and `DATA/` do not change. This page describes the commands, the scenario files and the results. The section "Function coverage" describes how to find code that no scenario runs. The last three sections describe the tests of `Thorn.dll`, `Deformable2.dll`, `RendComp.dll` and `gundll.dll`, which run without the game.

## Requirements

- The [Release build](../../README.md#building) in `bin/`, with the PDB files, and Visual Studio, which compiles the probe and the test programs.
- `DATA` in the repository root and the eight resource DLLs in `bin/` ([Installing and running](../../README.md#installing-and-running)). Without `resources.dll` every scenario fails. The tests without the game need no resource DLLs.
- Python 3, without packages.
- DirectPlay for the multiplayer scenarios.

## Usage

From the repository root. With `python -I` the form is `python -I tools/harnesses/fl_probe <command> ...`.

```powershell
# Compile tools/harnesses/fl_probe/build/fl_probe.dll (32-bit x86); --force compiles it again
python -m tools.harnesses.fl_probe build

# Run one scenario
python -m tools.harnesses.fl_probe run tools/harnesses/fl_probe/scenarios/space_save_pilot.ini

# Run a test tier; --list only names its scenarios
python -m tools.harnesses.fl_probe pass quick
python -m tools.harnesses.fl_probe pass mp --list

# Another output folder
python -m tools.harnesses.fl_probe run tools/harnesses/fl_probe/scenarios/menu_rp9_wireframe.ini --out-dir path/to/out

# Binaries of another folder, with the checks of [expect.before]
python -m tools.harnesses.fl_probe run tools/harnesses/fl_probe/scenarios/s302_guide.ini --bin path/to/old/bin --expect before
python -m tools.harnesses.fl_probe run tools/harnesses/fl_probe/scenarios/s302_guide.ini --expect after
```

Options of `run`:

| Option | Meaning |
|---|---|
| `--bin <folder>` | EXE, DLL and PDB files and configuration templates of this folder instead of `bin/`. |
| `--set key=value` | Replaces a `[probe]` key for this run (can repeat; also `pass`, `suite`, `repeat`, `compare`). `--set virtual_clock=0 --set seed=off` runs with the game's own clocks. `--set "test_plugin=<name>"` adds a test plugin to those of the scenario. |
| `--setting '[Section] key = value'` | A line of the `decomp_extended.ini` beside the staged EXE (can repeat). |
| `--expect <name>` | Also checks `[expect.<name>]`. |
| `--out-dir <folder>` | Folder of the pictures and clips. |
| `--label <name>` | Names the log files `<scenario>.<name>.*`. |
| `--no-w` | Starts the game without `-w`, in its `[Display] mode`. Other runs use the framed window. |
| `--timeout <seconds>` | Ends the process after this time instead of 15 s after `max_seconds`. |
| `--disturb` | Posts keyboard and mouse messages to the game window during the run. |
| `--force-build` | Compiles the probe again. |

The runner lists other `freelancer.exe` and `FLServer.exe` processes (`other_game_processes`) and does not touch them. While another `FLServer.exe` runs, a multiplayer scenario is refused: its client could join that server.

### Runs at the same time

Every command that builds, stages or starts the game takes a lock, so several working copies can test on one machine:

- The tree lock (`tools/harnesses/.staging/.probe.lock`): one run at a time in a working copy. A pass takes it for each scenario.
- The machine lock (`%LOCALAPPDATA%\fl_probe\machine.lock`, or the file in `FL_PROBE_MACHINE_LOCK`): one scenario at a time that starts a server or that brings its own settings file (`exe_file`), because the port and `%LOCALAPPDATA%\Freelancer\FLSpew.txt` exist once.
- Other single-player runs of different working copies run at the same time. Their saves and `PerfOptions.ini` are in `.staging/My Games/Freelancer`, their log file has its own name in `%LOCALAPPDATA%\Freelancer`.

A run that finds a lock taken names the holder and waits up to 30 minutes (`--lock-wait <minutes>`, `FL_PROBE_LOCK_WAIT`), then fails. A pass does not count the time (`lock_wait_s`). The system frees the lock when its process ends; the next run then ends game processes that a stopped run left.

While a build writes `bin/`, the staging tries again every 3 s for 60 s, then fails and names the file.

### Unit tests

The unit tests of the Python runner need neither a build nor the game and take less than a minute. Run them after a change to `fl_probe/*.py`.

```powershell
python -m unittest discover -s tools/harnesses/fl_probe/tests
```

## Test tiers (`pass`)

Each scenario lists its tiers in `[probe] tier`. `pass <name> [<name> ...]` runs them in the order of the first table and writes `.out/pass_<names>.json`. An area runs `quick` first; several areas run it once. A pass applies `[expect.after]` where a scenario has it (`pass_expect` or `--expect <set>` name another set). `--bin`, `--set` and `--force-build` apply to every run.

| Pass | Scenarios | When |
|---|---|---|
| `quick` | `quick_space` | after any change not listed below: interface, texts, settings keys, comments, tools, documents with code moves |
| `smoke` | quick + `crash_goods`, `regress_trade`, `s302_gotovec`, `decompext_bad_lines`, `mp_session` | changes that touch several areas, before asking for `full` |
| `crash` | quick + `crash_*` with a tier (`crash_data_li01` has the Li01 data errors whose single files have no tier) | guards and data loading |
| `missions` | quick + `regress_*`, `s302_*`, `pop_sphere_system`, `rm_vignette_zones`, `rm_job_board`, `rm_save_load`, `rm_critical_loot`, `rm_won_mission`, `bar_*`, `comm_*`, `dialog_*`, `script_*`, `offer_*`, `npc_*`, `blast_planet_tumble`, `dealer_free_good`, `inventory_selection`, `mission_save`, `mission_save_leader`, `mission_load`, `player_weapons` | mission scripts, NPCs and Content |
| `settings` | quick + `decompext_*`, `space_light_count_4`, `options_timing`, `options_alt_enter` | the `decomp_extended.ini` loader |
| `menus` | quick + `ui_*` for one player, `options_key_map`, `options_display_mode`, `options_alt_enter`, `regress_wheel_list`, `regress_scroll_arrow`, `menu_load_game`, `menu_switch_*` | menus and windows: dealers, inventory, nav map, Options, save and load, HUD panels |
| `mp` | quick + `mp_*` and `decompext_mp*` with the tier | server and network code |
| `full` | every scenario of the areas and of `engine`, and `space_light_count`; without `space_light_count_4` and `options_timing` (`in_full = false`) | before a merge into `master`; after changes to packet handling, physics, save files or startup order |
| `menus_mp` | `ui_character_list`, `ui_chat_group`, `ui_target_panel`, `ui_trade`, `mp_formation_list`, `mp_auto_connect`, `mp_auto_connect_server` | before a release, and after changes to the server list, the character list, chat, groups, trade or the target panel; needs FLServer and runs in real time, so it is not part of `full` |
| `engine` | `client_channels`, `client_joint_dump`, `client_lane_entry`, `client_audio_focus` | after changes to playback, joint blocks, lane entry effects or background audio |
| `story` | `story_m<mission>` | after changes to the missions in `Content.dll`, to the AI or to the scenes; not part of `full` |
| `story_paths` | `story_m<mission>_*`: failed missions, refused offers, reminders, limits and starts from the saves of a mission | after the same changes as `story`; not part of `full` |
| `compat` | `compat_original_server`, `compat_original_client`, `compat_original_two_players` | on request and before a release; never part of the other passes |
| `release` | `ai_fixes`, `comm_priority`, `dialog_lines`, `npc_loot`, `npc_loot_scan`, `npc_loot_transport`, `mp_detector_loot`, `mp_detector_same_ship`, `mp_solar_shield` | before a release, and after changes to the code they test; slow, so they are not part of `missions`, `mp` and `full` |
| `guide` | `scene_*`, `space_flight_video`, `space_frame_dissect`, `menu_rp9_wireframe`, `space_save_pilot`, `modding_*` | the pictures and clips of the guides; `modding_*` checks the example mods of the guides for modders (files in `scenarios/modding/<example>/`) |
| `measure` | `mp_position_updates`, `mp_connection_lifecycle`, `intro_movies`, `mp_detector_third_ship`, `mp_admin_teleport_accepted` | on request: scenes whose value is a measurement by hand (`update_pacing.py`, `docs/architecture/server-connection-lifecycle.md`), whose checks run in `mp_lane_ride` and `mp_session`; `intro_movies` after changes to `movie.dll`; `mp_detector_third_ship` after changes to ship purchases or to the check of the equipment at a launch; `mp_admin_teleport_accepted` after changes to the teleport of the nav map |

Approximate times, without the waits for locks:

| Pass | Time |
|---|---|
| `quick` | 10 s |
| `smoke` | 2 minutes |
| `crash` | 2 minutes |
| `missions` | 9 minutes |
| `settings` | 5.5 minutes |
| `menus` | 2.5 minutes |
| `mp` | 20 minutes |
| `full` | 37 minutes |
| `menus_mp` | 3.5 minutes |
| `engine` | 20 s |
| `story` | 14 minutes |
| `story_paths` | 80 minutes |
| `compat` | 3 minutes; the first run also copies the original installation |
| `release` | 9 minutes |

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
| `probe/original_client.cpp` | Checks and addresses for the original game's client |
| `probe/story.cpp` | Steps for the original missions ([Story missions](#story-missions)) |
| `probe/server_tests.cpp`, `probe/server_log.cpp` | Missile and solar tests; server settings, server log lines, watched objects, FLServer's window |
| `channel_probe.cpp`, `joint_probe.cpp` | Animation channel test, dump of the joint blocks |
| `idle_connect.cpp`, `net_guard_test.cpp` | Separate programs: connections without login, test of the network guard |
| `second_player.cpp`, `second_player_client.h`, `second_player_module.cpp` | Separate program: a second or third logged-in player on the server ([Second player](#second-player)) |

## Runtime setup and capture

The comments at the top of the source files in `fl_probe/probe/` describe the hooks. This section has what a scenario needs and produces.

### Staging

`runner.py` prepares a game folder in `tools/harnesses/.staging/`: a junction `DATA` to the repository's `DATA`, the EXE, DLL and PDB files and the configuration templates of `bin/` (or `--bin`), and `fl_probe.dll`. `bin/` and `DATA/` are not written. `decomp_extended.ini` is not copied. Changes in the staged configuration files:

- `fl_probe.dll` is in the `[Libraries]` lists.
- `DACOM.INI` has `LOCKABLE_BACKBUFFER = true`, which captures need. RP9 creates no multisampled device then, so edges are rougher than in normal play (`lockable_backbuffer`).
- No startup movies (`intro_movies`).
- `[Developer] run_when_inactive = true`.
- `[ListServer]` names `127.0.0.1`. The runner refuses staged `.ini` and `.cfg` files with an address outside this machine, also in comments.
- `[Login]` names the character of `save_file`.

The runner writes a settings file beside the staged EXE for every run: `[Graphics] frame_cap_sleep = true` (the virtual clock needs it), the name of the log file (`[Log] spew_file`) and, in single player, `[Paths] folders_beside_game = true`. A scenario line of the same key replaces the first. Staged saves have a name with `fl_probe_` and are removed after the run.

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
| `<scenario>.socket.jsonl` | Answers of the server's port (`server_socket`). |
| `<scenario>.second.jsonl`, `<scenario>.third.jsonl` | Events of the second and of the third player. |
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
- `fault_log = true` logs an exception as `fault` (module and offset) and one `fault_frame` per function with its source line. `heap_check` logs the frame of the first failed check and the last frame that passed; damage inside a block can stay unnoticed.

### Network guard

The probe refuses every network connection, message and name lookup whose target is not this machine, for the game, FLServer and the system libraries in their processes. A refused attempt is logged as `net_blocked` and fails the run unless `net_blocked.allow` names it ([Expectations](#expectations)). Lookups of certificate revocation hosts by Windows are refused and do not fail the run. When the guard cannot be installed, the process ends before the game starts.

`net-guard-test` tests the guard without the game: it tries the refused cases with addresses reserved for documentation, and the allowed cases on this machine.

### Multiplayer runs

With `multiplayer = true` the runner starts the staged FLServer, waits until it hosts a session, starts the game with the server as a direct entry of the server list, and closes the server after the game has exited. Requirements and limits:

- One multiplayer run at a time on a machine ([Runs at the same time](#runs-at-the-same-time)).
- Server and client have empty user folders and their own registry keys in memory, so your accounts, saves and settings are not used. A scenario creates its character in every run or loads one with `mp_character`.
- The client connects to this machine's own address. Windows Firewall can ask about the program; the runner leaves the prompt open and lists it as `firewall_prompts`.
- The server passes when it hosted, ran, exited with code 0 without being killed, and its checks hold.
- `idle_connect.exe` (`idle_connections`) opens connections that never log in. They can take the lowest client ids; the server's tests follow the first client with a character (`game_player`).
- `second_player.exe` (`[second_step_N]`, `[third_step_N]`) is a second or third player beside the game's client ([Second player](#second-player)).
- `original_server` runs a copy of an original installation's server in `.staging/original/`. The copy takes about 900 MB. Keys that need the PDBs of the server (`random_population`, `read_value`) and `freelancer_ini_client` / `freelancer_ini_server` do not work there.
- `original_client` runs a copy of the original game's client in the same folder ([Original client](#original-client)).

### Original client

With `original_client = references/Freelancer_original` the `freelancer.exe` of an original installation joins the decomp's server. The runner copies the installation to `.staging/original/` and adds `fl_probe.dll` to the import table of the copied EXE, so that Windows loads the probe before the game runs any code. The EXE must be version 1.1; the probe ends the process when it does not know the build.

The original client writes saves and settings to the user's documents folder and its account to the registry. Two layers keep it away from yours:

- The probe answers these calls with the folders of the run and a registry in memory. Before the game starts, it checks the imports of every module of the game for calls that do not lead into the probe (event `original_module`), and ends the process when it finds one.
- The process has the low integrity level of Windows. Windows refuses it every write to your files and registry keys. Only the folders of the run are marked as writable for it (`original_client.py`).

Clicks, keys, `wait_state`, screenshots, the packet trace and the events of the client work as with the decomp's client. Keys that need the PDB of the EXE (`read_value`), `render_device`, `frame_dissect` and the settings of `decomp_extended.ini` for the client do not. The client draws with Direct3D 8 in a window, so the run needs a desktop.

To see that a scenario notices a packet that the server refuses wrongly, let a test DLL ignore one kind of packet. The run must fail:

```
python -I tools/harnesses/fl_probe run tools/harnesses/fl_probe/scenarios/compat_original_two_players.ini --set "test_plugin=refuse_call_server -> fl_probe_refuse_fire_server.dll"
```

`fl_probe/test_plugins/refuse_call_server.cpp` lists the kinds.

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
| `mission_objectives`* | The objectives sent to a player: `count`; of the first one `type`, `text_id`, `text_id_hex`; `position` and `destination`, the first and the last position in the list |
| `mission_message`* | `type` (`failure`, `success`, `objective`, `history` and others), `text_id`, `text_id_hex`; also counted as `mission_message.<type>` |
| `npc_goto`* | A goto order for the ship of a marker `npc_route`. Counted only. |
| `send_comm`* | `sender`, `target`, `voice`, `line_count`, `first_line`, `line_ids`, `duration` |
| `submit_directive`* | `ship_id`, `kind` (the name of the order), `op_type`, `priority`, `result`; for a goto `goto_kind`, `dest`, `max_speed`, `tether_object`, `tether_near`, `tether_far`; also counted as `submit_directive.<kind>` |
| `after_launch`* | The first order of an NPC ship after a launch: `ship_id`, `kind`, `launch_frames` since the launch order (0: the launch was replaced at once) |
| `instant_tradelane`* | `ship_id`, `lane_id`, `exit_ring` (the next ring), `lane_speed_bits`, `lane_speed_hex` (the spawn offset in metres as float bits), `result` |
| `set_timer`* | `controller`, `timer_id`, `user_data`, `timeout` |
| `story_mission`*, `story_mission_end`*, `trigger`*, `player_shoot_done`* | [Story missions](#story-missions) |
| `positions` | Player ship and ships with a directive (`trace_positions`); `npc_comm` with `muted` and `lines_left` (`trace_npc_comm`) |
| `rm_objective_zone`* | Zone picked for a random mission offer: `nickname`, `system`, `exclusion`, `candidates` |
| `rm_create` | `result` (0 ok, 1 no enemy group, 2 no offer, 3 no objective), `difficulty`, `offer_group`, `zone`, `dest_system`, `enemy_group`; `wait_event` waits for `rm_create.<result>`. The first 60. |
| `animation_started`, `animation_ended`, `animation_busy` | Letterboxed sequences; any animation that blocks clicks |
| `hud_pick` | `state` (`free`, `blocked`), `reason`. Whether the HUD takes clicks. |
| `control_target`, `mouse_click` | The control found and the click, with `step_frames` and `step_ms` |
| `dplay_connect`, `dplay_message` | The client's connect call; `kind` `connect_complete`, `enum_hosts_response` and others |
| `chat_packet`* | A chat message sent: kind `client` or `server`, `text`. The first 50. |
| `group_message`* | A group message sent: `kind` as for the event `group` of the [second player](#second-player), `side` (`client`, `server`), `to`, `player`; also counted as `group_message.<kind>` |
| `mark_packet`* | A mark on an object in space sent to a client: `kind` `set` or `cleared`, `to`, `object`; also counted as `mark_packet.<kind>` |
| `group_feeling`* | `kind` (the label), `value`; also counted as `group_feeling.<label>` |
| `local_packet`* | A packet of `local_packet_events`: `kind` (the text of the key that matched), `dir`, `frame` and the members of the packet's record in lower case; also counted as `local_packet.<text>` |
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
| `in_full` | `false`: the pass `full` leaves the scenario out; the passes of its tiers run it (`true`). |
| `pass_expect` | The set `[expect.<name>]` that a pass applies (`after`). |
| `max_seconds` | Real seconds until the watchdog quits the run (45, at most 900). The runner ends the process 15 s later; without the key 50 s after the start. |
| `quit_grace` | Seconds after the quit until the probe ends a process that still runs (5, at least 1). |
| `on_failure` | `quit` ends the run at a failed wait or click, `continue` goes on with the next step (`quit`). The run fails with both. |
| `stop_event` | A counted event (as for `wait_event`) that ends the run as a failed step does, for example `mission_message.failure` (none). |
| `out_dir` | Folder of the pictures, relative to the repository (`.out/<scenario>`). |
| `story_start` | Script of a story mission from `m01a` to `m13`: the run loads a save in which this mission starts. `m02, key_save_fly_to_debris` goes on at this save point (`Act_Save`) of the mission; `SAVE_POINTS` in `mission_script.py` lists the save points, `SAVE_POINT_REPUTATIONS` the reputations that the player has there. The save is then the `AutoSave.fl` of the run too. Not together with `save_file`. |
| `save_from` | Another single-player scenario with a check `autosave.<...>`: it runs first, and this run loads the `AutoSave.fl` that it has left. The run fails when the first one fails. |
| `steps_before = <scenario>, <event>` | The steps of another scenario up to the one that waits for this event run in front of the own steps. `<scenario>, <first event>, <last event>` begins behind the step that waits for the first event. All steps get new numbers; `<name>.joined.ini` beside the log has them. |
| `steps_after = <scenario>, <event>` | The steps of another scenario behind the one that waits for this event run after the own steps, to the end or with `<scenario>, <first event>, <last event>` to the last event and a `quit`. |
| `save_file`, `staged_save_name`, `char_name` | Save to load, its name during the run (`fl_probe_pilot.fl`; must have the form `fl_probe_*.fl`) and the `name` of its `[Player]` (`fl_probe_pilot`). |
| `virtual_clock` | Frames per game second of the virtual clock, 1 to 1000 (0, real clocks). |
| `virtual_clock_pace` | `realtime` or `none`, as fast as possible (`realtime`). |
| `seed` | Seed of the random numbers in `freelancer.exe` and `Server.dll`, or `off` (1 with the virtual clock, else `off`). Random missions keep their own seed. |
| `render_device` | `auto` or `null`, nothing drawn (`auto`). |
| `lockable_backbuffer` | `false`: the game's own presentation settings, no captures (`true`). |
| `window_size` | `<width>, <height>` of the game's picture (the size in your game settings). |
| `client_switches` | Words for the command line of `freelancer.exe`, such as `-A`, separated by spaces (none). |
| `virtual_input` | The scenario's input instead of the real one (on when a step needs it). |
| `input_isolation` | Real input kept away from the game, window in the background (`true`). |
| `control_lookup` | `fast` or `full`, a scan of every grid point (`fast`). |
| `skip_animations` | Skips letterboxed sequences and camera moves in bases with Escape (`false`). `all` also skips the scenes of story missions. Sends no Escape while a window is open over the sequence, such as the offer of a person in a bar. |
| `intro_movies` | `true` plays all startup movies, `first` the first one (`false`). |
| `mute` | Mutes the game in the Windows volume mixer (`false`). Windows keeps the setting for the path of the EXE, so later runs of the working copy can stay muted. |
| `random_population` | `false` keeps the random population off (`true`). |
| `player_invulnerable` | The first player's ship takes no damage (`false`). |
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
| `test_plugin = <name>`, `test_plugin = <name> -> <path>` | Builds `fl_probe/test_plugins/<name>.cpp` into `fl_probe_<name>.dll` and puts it beside the staged EXE, or at `<path>` below the staged `bin`. For a Debug or DebugASan build (`--bin`) the DLL is built with the debug runtime. The probe loads it: `*_client.dll` into the game, `*_server.dll` into FLServer and into the single player game (`fl_probe/test_plugins/test_plugin.h`). |
| `resource_dll = <src>.rc -> <name>.dll` | Builds a DLL with only the resources of `<src>.rc` (strings, infocards) and puts it beside the staged EXE. `<name>.dll` must not exist in `bin`. The game loads it with `freelancer_ini = [Resources] DLL += <name>.dll`. |
| `decomp_extended = [Section] key = value` | A line of the settings file beside the EXE. State every setting the scenario depends on. `--setting` replaces a line of the same key. Not together with an `exe_file` of that name. |
| `data_file = <src> -> <dst>` | Adds or replaces a file below `DATA` for this run. |
| `data_append`, `data_prepend` | The same form: adds the source after or before the game's text. `data_prepend` is for files where the first section of a nickname counts. |
| `data_insert = <src> -> <dst> @ [Section] key = value` | Adds the lines at the end of the first such section with this line. |
| `data_replace` | The same form: puts the lines in place of the first such line. |
| `data_remove = <dst>` | Leaves a file of the game out. A program that writes it again writes into the folder of the run. |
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
| `local_packet_events = <text>, ...` | Logs the packets whose class name contains one of the texts as `local_packet` events, without `local_packet_trace` (off). |
| `trace_positions` | Seconds between `positions` events (0, off). |
| `trace_npc_comm` | `pdb`, or the two offsets of the comm fields for the staged `Content.dll` (off). |
| `fault_log` | Logs exceptions with the call stack (`false`). |
| `heap_check` | Frames between two checks of all heaps, also at the quit (0, off). |
| `read_value = <label>, <module>, <symbol>, <type>` | Logs a global variable at every change; `<symbol>+4` reads 4 bytes behind its start, `<symbol>-><member>.<member>` a member of the object that it points to; `float`, `double`, `int`, `byte` or `bool` (`float`). Can repeat. |
| `watch_object = <label>, <object>` | Logs hull, shield and position as `watch` at a change. `parts` is the sum of the hit points of a ship's collision groups and equipment (-1 for other objects). The object is `player`, `id:<nickname>` or an id. Server or single player. Its events and `watch_summary` are described under [Sirius Revival scenarios](#sirius-revival-scenarios). Can repeat. |
| `destroy_solar = <system>, <solar>, <start, base or space>, <seconds>` | The server loads the system and destroys the solar of its system file, `<seconds>` after its start, after the first player's entry into a base or after the first player's ship is in that system. Logged as `destroy_solar` (kind `<solar>`). Repeatable |
| `destroy_group = <system>, <solar>, <number>, <start, base or space>, <seconds>` | The solar loses its `<number>`th collision group on the server, at the same times as `destroy_solar`. Players in the system are not told. Logged as `destroy_group` (kind `<solar>`). Repeatable |
| `dynamic_solar = <system>, <nickname>, <archetype>, <hit points>, <x>, <y>, <z>` | The server creates the solar at its start with `pub::SpaceObj::CreateSolar`, without a loadout. Logged as `dynamic_solar` (kind `<nickname>`). Repeatable |
| `group_feeling = <label>, <group>, <group>` | Logs the feeling of the first faction towards the second once. With `player` as the first name: the player's reputation with the faction at every change. Needs `trace`. Can repeat. |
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
| `mp_password` | Password of the server, at most 16 characters (none). |
| `mp_host` | `own` or an address of this machine (`own`). |
| `mp_connect_loopback` | The client connects to `127.0.0.1` (`false`). `client_report` needs it. |
| `mp_character` | Character file for the test account, plain text (none: the scenario creates one). `rank` decides which ships the dealer sells. |
| `mp_offline_character` | Character file for a second account, on which nobody logs in. Needs `mp_character` and another character name. |
| `mp_item_characters` | `<n>, <n>...`: up to five characters with that many items each in the test account, from 18. They are called `Probe_Miner1` and so on. |
| `mp_admin` | The test account has admin rights (`false`). |
| `account_file = <src> -> <name>.ini` | Copies a file into the test account's folder on the server. Can repeat. |
| `server_socket` | TCP port of the server that the runner connects to at `127.0.0.1` once the server runs (none). |
| `server_socket_line` | `<line>`: a line the runner sends to that port. `<line> -> <pattern>`: sends it once per second until a line of the answer matches. Can repeat, at most 32. |
| `original_server`, `original_server_libraries_off` | Folder of an original installation whose server runs; libraries to leave out of it. |
| `original_client` | Folder of an original installation whose client joins the decomp's server ([Original client](#original-client)). |
| `server_window` | `shown` starts FLServer's window visible (minimised). |
| `server_window_capture` | Real seconds between pictures of FLServer's window and its status bar, at most 40 (0, off). |
| `idle_connections` | Connections that never log in, 1 to 16 (0). |
| `idle_hold_seconds`, `idle_spacing_ms`, `idle_source` | How long they stay after the last connect (30); milliseconds between two (200); their source address in `127.0.0.0/8` (automatic). |
| `second_character` | A prepared character for the second player's account, a file as for `mp_character`. Without it the account is empty and `select_character` creates a character. |
| `second_name` | Name of the second player's character (`fl_probe_second`). |
| `second_admin` | The second player's account has admin rights (`false`). |
| `second_until_shutdown` | The server closes while the second player is still in the game (`false`). Its last step waits for the event `closed`. |
| `third_character`, `third_name`, `third_admin`, `third_until_shutdown` | The same for the third player (`fl_probe_third`). |
| `run_permission_wait` | `false`: client and server do not wait for each other's frame (`true`). |
| `server_busy_ms` | Milliseconds of extra work in every other server frame (0). |
| `hold_updates` | The client drops position reports until this many seconds after the last one sent (0, off). |
| `receive_delay_ms` | Milliseconds until a received message reaches the client (0). |
| `hold_player_stats` | The client drops the requests for the player stats, whose answer has the reputations, until the step `player_stats` with `hold = false` (`false`). Each request counts as `player_stats.held` or `player_stats.sent`. Needs `trace`. |
| `server_objects` | The client can read the server's ship positions, for the place `server:` and the marker `server_ships` (`false`). |
| `rc_trace` | Traces the server's copy of a player's ship after a launch: `rc_begin`, `rc_set`, `rc_handover`, `launch_copy` (`false`). |
| `missile_trace` | Traces guided missiles on the server (`false`). |
| `missile_test` | Number of missiles the server fires from the first player's ship at a crate (0). |
| `missile_test_object` | Nickname of the object to fire at instead of a crate. |
| `missile_test_range`, `_angle`, `_target_speed` | Crate: distance in metres (700), degrees off the nose (30), speed in m/s (0). |
| `missile_test_interval`, `_delay` | Seconds between two launches (16), longer than one flight, because the next launch removes the crate; seconds from the end of the ship's launch (the server closes the bay doors) to the first (15). |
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
| `frame_dissect` | Takes the next 3D frame apart into its draw calls: `frame.json`, `final.png`, `stages/`, `thumbs/`, `masks/`, `assembly.mp4` in the folder `path`. `thumb_width`, `thumb_height` (384, 216), `thumb_quality` 10 to 100 (60), `assembly_video` (`true`), `video_bitrate` (1000000), `annotate`, `stage_overlays` (`false`). `expect_drawn = <function>, <pixels>`: the draws with this function in their call stack change at least so many pixels. |
| `key_down`, `key_up` | `key`: letters, `SPACE`, `TAB`, `SHIFT`, `CTRL`, `ALT`, arrows, `F1` to `F12`, `PRINTSCREEN`, `VK_...`, combinations such as `SHIFT+W`, or a list. |
| `key_tap` | `key`, `frames` held (2), `seconds`. Like `key_down` it waits until the HUD has taken input for 30 frames. |
| `type_text` | `text` for the control with the key focus, `char_frames` per character (2). Click a name field first. `{objective}` and `{destination}` stand for the positions of the last `mission_objectives`. |
| `mouse_move` | `from` (the cursor), `to`, `seconds`, `frames`, `curve`: `smoothstep` or `linear` (`smoothstep`), `coords`: `auto`, `norm` (0 to 1) or `pixel` (`auto`). |
| `mouse_down`, `mouse_up` | `button`: `left`, `right`, `middle`; `pos`. |
| `mouse_wheel` | `notches` (1), negative towards the player. |
| `mouse_click` | `button`, `frames` held (2), `pos`, a selector or `character`: a person in a room of a base, by the string id of `individual_name`. With a selector or `character`: `timeout` (30 s), `settle`: wait until the control stands still (`true`), `if_absent = skip`: no failure when the control or the person does not appear, `absent_if = <control>`: ends the step without a click when that control is shown. |
| `wait_control` | A selector, `state`: `present` or `absent` (`present`), `timeout` (30 s), `retry_from`: step to go back to after the time limit, at most `retries` times (5). |
| `dump_controls` | Logs all interface objects, or those of a selector, as `control` events with `name`, `class`, `parent`, `text`, `shown`, `grey` (see `control_grey`) and screen point, a table also with its number of entries (`rows`). `label` is the `kind` of these events, for a check such as `control.price.text = $550` after `label = price`. |
| `wait_event` | `event`: a counted event, `server.<event>` or `server.<event>.<kind>` for the server's log, `second.<event>` or `second.<event>.<kind>` for the second player's; `count` (1); `since_step`: count from this step on (`false`); `timeout` (60 s); `on_timeout = continue`: no failure; `retry_from` and `retries` as for `wait_control`. |
| `wait_state` | All given conditions hold, within `timeout` (60 s); `on_timeout`. See below. |
| `window` | `do`: `minimize`, `restore`, `activate`, `deactivate`, `activate_plain`, `clear_clip`. Needs `input_isolation = false`. With `deactivate`: `reactivate_after` seconds, `capture_every` seconds (1), `capture_path`. |
| `ids_text` | `ids`: logs the texts of these string ids. |
| `client_report` | `report`, `count` and its values: sends a wrong report from a multiplayer client. The comment "Deliberately wrong client reports" in `probe/multiplayer.cpp` lists them. Only to `127.0.0.1`. |
| `receive_delay` | `ms`: new value of `receive_delay_ms`. |
| `player_stats` | `hold = true` or `false`: new value of `hold_player_stats`. |
| `nav_zones` | Logs `nav_zones` with the number of vertices by colour (`green`, `red`, `white`, `other`) of the zones that the nav map built last for its political, patrol, mission or mineable view. A sphere or ellipsoid has 17 vertices, a box 4, a cylinder 38. |
| `client_solar` | Logs `client_solar` with whether this process has the object of `solar = <nickname>` (`object`), the number of its collision groups (`groups`) and of those not destroyed (`groups_living`; both -1 without the object), and the state of its marker on the open nav map (`map`: `shown`, `hidden`, or `none` without a marker or a map) |
| `server_window` | Picture of FLServer's window at `path`: `view`: `summary`, `console`, `current` (`current`), `size`, `scroll = end`, `tries` 1 to 8, the brightest counts (1), `command`: menu command to send, `command_wait` ms (1500). Wait with `event = server.server_window`. |

A selector is one or more of `control` (name, or its beginning and a `*`, such as `TradeClose-*`), `control_class`, `control_parent` (name of any ancestor), `control_data` (number, such as the tooltip id of a tab), `control_text` (the text of a text control, any case) and `control_grey` (`true`: a text in an override colour; the dealers show a row that cannot be bought in one, except the selected row). `region = x0, y0, x1, y1` limits it to a part of the window (0 to 1), `grid` is the spacing of a scan in pixels, 2 to 64 (16), `min_rows` the entries a table must have (0).

Conditions of `wait_state`:

| Key | Holds when |
|---|---|
| `animation = none` | 15 frames without a letterboxed sequence, camera move, menu slide or fade. |
| `hud_pick = free` | The HUD takes clicks. |
| `target = set`, `none` | The ship has a target, or none. |
| `speed_below`, `speed_above` | Speed in m/s. |
| `near = x, y, z, r` | The ship is within `r` metres of the point. `objective, r` and `destination, r` take the positions of the last `mission_objectives`. |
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

A place is `x, y, z`, `player`, `ship:<id>`, `obj:<id>`, `object:<nickname>`, `label:<label>` ([Story missions](#story-missions)), `nearest:<type>` (`ship`, `station`, `planet`, `solar`, `lane`, `loot`, `missile`), each also with `@<hardpoint>` (single player) or `+local:x, y, z` (right, up, back in metres). In a multiplayer client also `server:player` and `server:<id>` (`server_objects`), for markers `round:player` and `round:other`.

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

### Story missions

A scenario of the group `story_*` plays an original mission with the script of the `DATA` folder. It needs these lines:

```ini
[probe]
test_plugin = story_server
skip_animations = all
trace = true
stop_event = mission_message.failure
```

The test DLL `test_plugins/story_server.cpp` reads the triggers of the running script missions once per frame and puts a report in front of the actions of each trigger. The scenario presses keys and clicks as a player does. These steps help the player. Each one waits until the game accepts it, at most `timeout` seconds (10), and it waits while a message stops the game.

| Action | Keys (default) |
|---|---|
| `player_move` | Moves the ship to `distance` metres (0) in front of the place `to`, on the line to its present position. `to` can also be `objective` or `destination`, the positions of the last `mission_objectives`. The ship looks at the place, or at `look_at`. |
| `player_follow` | Moves the ship as `player_move` does, now and during the next steps, whenever it is more than `beyond` metres (twice the `distance`) from `to`. `to = none` ends it. End it before the ship docks, jumps or enters a trade lane. The ship keeps the speed it has: give it an order, or it flies on, also into a planet. |
| `player_fly` | Gives the ship the order that the game's Goto key gives: it flies to `to`, a place or a moving object, and stops `distance` metres (0) before it. Ships that follow the player keep up. |
| `player_ring` | Passes the rings `rings` (nicknames, comma separated) one after the other in `seconds` each (0.2): places the ship `distance` metres (50) in front of a ring, then for the last 0.1 seconds behind it. |
| `player_target` | Selects `object`. Then the keys of the game act on it: `F3` docks, `F4` joins the formation, `O` scans the cargo. `B` collects the loot near the ship without a target. |
| `player_shoot` | Sends hits of the ship's first gun on the objects with the label `target` to the server, one object after the other, also during the next steps. `hits_per_frame` (1), `munition` (that of the gun), at most `ships` destroyed objects or `hits` hits (0, no limit). `attacker` (the player's ship): the ship whose hits they are, for example `label:<label>` of an enemy that destroys a friend. `target = none` ends it. |
| `protect` | The objects with the label `target` take no damage. `target = none` ends it for all labels. |
| `destroy` | The objects with the label `target` explode, also those that the mission has made invulnerable to weapons. `target = selected`: the target of the player's ship. In the game a collision destroys such a ship. |
| `save_game` | Saves the game in space as an automatic save, with the state of all missions. The save of `Act_Save` has no ships. |

`label:<label>` is the object with this label or nickname in the script that is nearest to the player.

| Event | Fields and meaning |
|---|---|
| `story_mission`* | A script mission runs: `mission` (the name of its file), `triggers`. Counted as `story_mission.<mission>`. |
| `trigger`* | `mission`, `name`, `change`: `on` (activated), `off` (deactivated), `fired`; `tick`, the frames in which the server was not stopped. Counted as `trigger_<change>.<name>`. A trigger is reported at most 100 times as `fired`, the last time with `last`. |
| `story_mission_end`* | The mission has ended: `fired`, the number of triggers that fired, and `active`, those that were still active. Counted as `story_mission_end.<mission>`. |
| `player_shoot_done`* | `player_shoot` has reached its limit: `destroyed`, `hits`. |

Clicks that a mission needs:

- A message in space stops the game until `mouse_click` with `control = MMOkButton`. First wait for the trigger that shows it.
- The offer of a mission: `control = OfferDialogAcceptButton` with `settle = false`, because the scene goes on behind it.
- The log after a failed mission: `control = LoadAutosaveButton` loads the automatic save in the same run.
- The briefing after the launch button: `control = NavMapContinueButton`. It takes no click while it opens, so the next step waits 3 s for the launch with `retry_from`.

A run can load a saved game of its mission. `story_mission.<mission>` then goes on counting (`count = 2` for the second start), and the trigger events and `story_mission_end` count from 0. `story.script` compares each part of the run with the script; the first triggers of a part are those of the save.

`mission_script.py` reads the script and checks the run against it. It also has two reports:

```powershell
# Triggers, conditions and actions of the 14 missions, and those that no mission uses
python -m tools.harnesses.fl_probe.mission_script table

# The triggers of a mission that a run did not reach
python -m tools.harnesses.fl_probe.mission_script coverage tools/harnesses/fl_probe/.out/story_m01a/story_m01a.log.jsonl
```

### Second player

A multiplayer scenario with `[second_step_N]` sections has a second player on the server. `second_player.exe` connects to `127.0.0.1` through the decomp's own `remoteserver.dll`, so it sends and reads the packets of the game, but it draws nothing and simulates no world. It reads the tables of the staged game data, because packets name ships by their place in them. It has an account of its own in the staged user folder of the server.

It starts with the server, before the game's client, and carries out its steps in the order of their numbers. After the last step it stays connected until the client has ended. A step that fails ends the program and fails the run, and so does a step that was not reached.

The server's tests follow the first client with a character, so let the second player wait for `server.entered_base` before `select_character`.

```ini
[probe]
second_character = mpchar/li_fighter_li01.fl

[second_step_0]
action = login

[second_step_1]
action = wait_event
event = server.entered_base
timeout = 90

[second_step_2]
action = select_character

[second_step_3]
action = enter_base

[second_step_4]
action = chat
to = fl_probe_pilot
text = hello

[expect]
second.chat.private#1.text = *hello
```

`[third_step_N]` sections add a third player in the same way, with an account of its own, `third_...` keys and `third....` checks. The steps of the game's client can wait only for events of the second player.

Every step can have `info`, a note for the reader. Steps that wait for the server or for a player have `timeout` in seconds (30).

| Action | Keys (default) |
|---|---|
| `login` | Connects and logs in. `account`: another account name; `expect`: the wanted result (`accepted`), a kind of the event `login`. After `disconnect` it connects again. |
| `select_character` | `name` (`second_name`), `create`: creates the character when the account does not have it (`true`), with `faction`, `base`, `package`, `pilot` of `newcharacter.ini` (`new_player`, `Li01_01_Base`, `ge_fighter`, `trent`). |
| `enter_base` | `base` (the character's), `room` (the character's, else `Cityscape` or `Deck`). |
| `enter_room` | Enters `room` of `base` (the character's) after it has left the room `from`. It can name another base than that of the player, as a changed client can. |
| `request_lists` | Asks for the missions and the news of the character's base and for the persons of its `room`. Without `enter_base` before, it does what only a changed client can. |
| `count_offers` | Counts the persons in the room that have an offer for the player. |
| `accept_foreign_offers` | Accepts the offers of the persons that the player does not see, of all ids up to `last` (200). |
| `launch` | Leaves the base and launches the ship. From then on the program reports the ship's position to the server. `leave_base = false` and `complete = false` leave out the reports of the base exit and of the end of the launch. |
| `fly_to` | In a straight line to `position` = `x, y, z`, or to `distance` metres (200) before the ship of `player`; `speed` in m/s (80). |
| `set_target` | The ship of `player`, or `object`: a nickname; without both no target. |
| `join_formation` | Asks for a place in formation behind the ship of `player`. The server grants it only to a member of the same group. |
| `hit` | Reports `count` hits (1) on the ship of `player`, one every `interval` seconds (0.2), as the client of the shooter does. `munition` (`li_gun01_mark01_ammo`): the own ship must have a gun for it, or the server refuses the report. Ends when the ship is destroyed. |
| `jettison` | Asks the server to drop `count` units (1) of the cargo `item`, a nickname, from the own ship. |
| `chat` | `text`; `to`: `console`, `universe`, `system`, `local`, `group` or the name of a player (`system`, for a text that starts with `/` `console`). |
| `group_invite`, `group_accept`, `group_leave` | `player`; `group_accept` without it takes the last invitation, and waits for one. |
| `trade_request`, `trade_start`, `trade_money`, `trade_item`, `trade_accept`, `trade_cancel`, `trade_stop` | A trade, for players in space (`mp_two_players_space.ini` has the clicks of the client's side). `trade_request`: `player`; `trade_start` accepts the last request, and waits for one; `trade_money`: `amount`; `trade_item`: `count` (1) of the cargo `item`, a nickname, with `pick` = `damaged` or `intact` the own item with the least or the most health, which is reported as `health` (its own); `trade_accept`: `accept` (`true`); `trade_stop`: ends the request of `player` (the own one). |
| `hail` | Hails `target`, a nickname, with the ship of `player` (the own one) in `system` (`Li01`). |
| `launch_complete` | Reports the end of a launch and of a jump-in in `system` (`Li01`) for `object`, a nickname, for the ship of `player` or for the own ship. |
| `collide` | Reports a collision of the own ship with `damage` hit points (20). |
| `camera_scene` | Asks for the invincibility of a camera scene. |
| `add_item` | Asks the server to put `count` (1) of `item`, a nickname, into the hold, as after a purchase. |
| `change_ship` | Asks the server for the ship archetype `ship`, a nickname, as after a purchase, and for an undamaged part. Without `ship` it asks for none. |
| `character_menu` | Asks for the list of characters, as the game does in the character menu. `select_character` can follow. |
| `disconnect` | Closes the connection. |
| `wait_event` | `event`: an event of the second player, `server.<event>` or `client.<event>` for the log of the server or of the game's client, also with `.<kind>`; `kind`, `player`, `text` with `*` and `?`; `count` (1); `since_step`: count from this step on (`false`). |
| `wait` | `seconds` (1). |

The comment at the top of `second_player.cpp` lists the events. The most used:

| Event | Fields and meaning |
|---|---|
| `login` | `kind`: `accepted`, `banned`, `already_logged_in`, `no_account`, `no_character`, `account_locked` |
| `chat` | A received line: `kind` `console`, `universe`, `system`, `local`, `group`, `private`; `player`: the other player of a private message; `text` with the name of the speaker in front. The server also sends every speaker their own line. |
| `group` | A group message: `kind` `invite_sent`, `invite_received`, `joined_group`, `member_joined`, `member_left`, `not_invited` and others; `player` |
| `player_joined`, `player_left` | `player`. The player list of the server. |
| `ship_created`, `ship_destroyed` | `kind` `own` or `other`, `player`, `ship`. The ships of players. |
| `ship_action` | What the server tells about the ship of another player. `kind` `fire` (`value`: the number of guns), `target` (the target's id), `equip`, `cruise`, `thrusters` (1 on, 0 off); `player` |
| `money` | `amount` |
| `affiliation` | `kind` `own` or `other`; `player` of another ship; `value`: the id of the new faction |
| `item_added` | `count`, `health`: an item that the server has put on the own ship |
| `damage` | The server has damaged the own ship. |
| `mark` | `kind` `set` or `cleared`; `player` of a ship; `object`. A mark that the server puts on an object. |
| `sound` | `sound`: the id of a sound effect the server plays. |
| `equipment` | `kind` `mine`, `countermeasure`, `tractor`, `item`; `player`: whose ship has launched or used it; `count`: the units taken or used |
| `loot_created` | Loot in space. The server creates dropped cargo about a second after the request. |
| `room_entered` | `room`: the room whose persons the server has sent after `enter_room` or `request_lists` |
| `base_lists` | `base`: the base whose missions and news the server has sent after `request_lists` |
| `offers` | From `count_offers`. `value`: the persons with an offer; `lost`: how many fewer than at the count before |
| `trade` | `kind` `requested`, `started`, `money`, `item`, `item_back`, `accepted`, `not_accepted`, `request_stopped`, `ended`; `player`: whose message it is; `value`: the money, the count of the item, or for `ended` the `TradeEndReason` (1: completed); `health` of an `item` |
| `closed` | `kind` `server` (the server ended the connection) or `helper` |

## Expectations

The runner checks the log of a run against `[expect]`, and with `--expect <name>` also against `[expect.<name>]`, for example when two builds have different results.

```ini
[expect]
guide_not_followed.min_count = 1
mission_message.failure.text_id = 23175

[expect.before]
guide_not_followed.fail_text_id = 0x44160000
```

| Key | Checks |
|---|---|
| `<event>.<field>` | The field of the first such event. |
| `<event>.<kind>.<field>` | The same for the first event with this `type` or `kind`. |
| `<event>#<n>...`, `<event>#last...` | The n-th or the last such event: `instant_tradelane#2.lane_id`, `idle_connect.refused#2.conn`, `read_value#last.lane_speed.value`. |
| `....min_count`, `....max_count` | The number of such events. |
| `socket.answer.<first word sent>....` | The answers to `server_socket_line` (`text`). |
| `server....`, `idle....`, `second....`, `third....` | The log of the server, of the connections without login, of the second or of the third player. |
| `net_blocked.allow = <pattern>, ...` | Refused network targets that do not fail the run; both processes, `server.net_blocked.allow` only the server. |
| `spew.contains`, `spew.lacks`, `spew.once` | A line of the game's log file has the text; none has it; exactly one has it. |
| `spew.order` | A line has the text, behind the line of the `spew.order` check before it. |
| `server.spew.contains`, `server.spew.lacks`, `server.spew.once`, `server.spew.order` | The same for the console log of FLServer (`<scenario>.server_console.txt`), which has the lines of the test DLLs too. |
| `spew.known` | Text of a warning or error that the run may log. With this key every other line with `WARNING` or `ERROR` fails the run. |
| `trace.formation = <m>, <x y z>, ...` | In one `state` line some NPC ship has another one within `<m>` metres of each place: right, up and back of it in metres, as `pos` of `formations.ini`. Needs `trace`. |
| `trace.path = <m>, <length>, <x y z>, <x y z>, ...` | Every NPC ship of the trace stays within `<m>` metres of the line through the points, and one flies `<length>` metres. Needs `trace`. |
| `autosave.contains`, `autosave.lacks` | A line of the `AutoSave.fl` that the run has left has the text; none has it. |
| `autosave.trigger` | The `AutoSave.fl` starts the mission with this trigger: the last `Act_Save` names it. |
| `story.script = <mission>` | The run follows the script: every activation, deactivation, objective and message has its cause in a trigger that fired, every trigger that fired has its effects, timers and conditions on lines and triggers fit. |
| `story.order = <trigger>, ...` | The triggers fired in this order. A further `story.order` continues behind the last trigger of the one before it. |
| `story.fired`, `story.not_fired = <trigger>, ...` | Each one fired; none fired. |
| `story.active_at_end = <trigger>, ...` | No other trigger was active when the mission ended. |
| `save.contains`, `save.lacks`, `second.save.contains`, `second.save.lacks`, `third.save....` | A line of the character file on the server at the end of the run has the text; none has it. `save` is the character of the client (`char_name`), `second.save` that of the second player, `third.save` that of the third. |
| `user_file.contains`, `user_file.lacks` | `<file> -> <text>`: a line of this file in the user folder has the text at the end of a single-player run; none has it. For example `PerfOptions.ini -> gamma_ramp = 0.5`. |
| `exit_code` | The game's exit code (0). With this key the game may end before its first 3D frame. |

- Numbers are decimal or `0x` hex. `>=`, `<=`, `>` and `<` before a number compare with it. Other values are text without case and without blanks at the ends; `*` is any text, `?` beside a `*` one character.
- A value ends at the first `;`, so a pattern stops before a `;` of the line.

A run passes when every check holds and the log has no `wait_event_timeout`, `wait_state_timeout`, `wait_control_timeout`, `control_not_found`, `scenario_stopped`, `fault` or failed `heap_check`, no prompt was open at the end and no unexpected network attempt was refused. In multiplayer the server's run must pass too, and the second player must have carried out all its steps.

## Scenario groups

The head comment of a scenario file says what it tests, what a failure means and how to run it. `pass <tier> --list` lists the files of a tier.

| Files in `scenarios/` | Subject |
|---|---|
| `quick_space.ini` | The game starts, loads a save into Li01 space, draws and exits clean. |
| `crash_*.ini` | Data and save errors of `docs/crash_offsets.md`, one or more per file: the decomp logs the expected message or shows a fatal error. A build without the guards faults. `crash_unknown_names*.ini` have misspelt sections and keys, which the log must name. `crash_misspelt_names.ini` has the misspelt keys of the original that count (CB-291, CB-292). |
| `regress_*.ini` | Regression runs in single player: flight, lane traffic, combat, launch, trade, repair, story, hostility between factions, an attack in a trade lane, cargo scans of a patrol, also after it has docked (GA-280), orders of a mission script, a ship that waits for its tether object (GA-282), help for friends, a trader that launches, arrivals out of a trade lane, a guide of a mission, a collision with an object without a `.sur` file. |
| `story_m<mission>.ini` | The original missions from their start to their success, with the scripts of the `DATA` folder ([Story missions](#story-missions)). |
| `story_m<mission>_fail_*.ini`, `_load_*.ini`, `_refuse.ini` and others | Failures of these missions, starts from their saves, refused offers, reminders and limits. |
| `npc_loot.ini` | An NPC takes the crate that its pilot and its faction want and leaves two others (GA-245). It also takes a crate whose good has another nickname than its item (GA-249). |
| `npc_loot_scan.ini` | An NPC passes over crates that it does not want or that do not fit into its hold (CO-001, CO-102). |
| `npc_loot_transport.ini` | An armoured transport leaves a crate outside the range of its tractor beam and takes one within it (CO-076). |
| `ai_fixes.ini` | The AI expects the real top speed in a zone with damage (CO-073), ships that share an `[ObjList]` keep their priority (GA-213), and the end of a mission unlocks the manoeuvres (GA-011). |
| `npc_escort_loot_target.ini` | An escort fires only its guns at the crate that the player has selected (XS-011). |
| `dealer_free_good.ini` | A click at the commodity trader buys the good of its row, also below a hidden good with the price 0 (CB-283). |
| `comm_priority.ini` | A comm message that ends one of lower priority plays, and the end of each message is reported once (CB-284). |
| `comm_other_system.ini` | The limit for comm messages counts each system for itself (GA-248). |
| `dialog_lines.ini` | The lines that a new mission dialog removes are not spoken, and triggers that wait for them fire in order (CB-290). A dialog that starts twice speaks no line more often than that. |
| `dialog_replaced.ini` | Mission 3 ends when the last enemy dies shortly before the bombers arrive (CB-290). |
| `save_unknown_base.ini` | A save whose base the game does not have starts at the home base of new characters (GA-250). |
| `regress_launch_no_dock.ini` | A launch from a base without a dock starts beside its station (GA-251). |
| `no_hit_points.ini` | A station and cargo with `hit_pts = 0` count as undamaged: the ship docks (GA-252). |
| `offer_*.ini` | The game is closed while the offer of mission 5 or 11 stands, and the offer comes again when the save is loaded (CB-289). |
| `regress_scroll_arrow.ini` | A held arrow of a scroll bar moves the list as fast at 240 frames per second as at 60 (CB-349). |
| `inventory_selection.ini` | The selected item of the inventory stays the same when a wing is damaged and when it is lost (CB-282). |
| `blast_planet_tumble.ini` | An explosion finds the planet beside it (CO-041), and ships tumble as their fuse says (GA-225). |
| `s302_*.ini` | Guide, GotoVec and trade lane directives of NPCs (S3-02, GA-053). |
| `rm_*.ini`, `pop_sphere_system.ini` | Random mission offers and their zones, population exclusion spheres (GA-054, GA-055). |
| `rm_save_load.ini` | A mission of a person in a bar: launch, load of the autosave, the mission starts again and is finished. |
| `bar_*.ini` | Persons in a bar: a mission is accepted and flown to its first objective; a bribe changes money and reputation; a rumour is told and information is bought. |
| `rm_critical_loot.ini` | A mission of a person in a bar: the player leaves the combat area and comes back within the countdown, collects the loot of the target and docks with it. |
| `rm_won_mission.ini` | The player docks in the 5 seconds between the last goal of a random mission and its reward (GA-278). |
| `mission_save.ini`, `mission_load.ini` | A mission with a wing, a ship, a depot and a random encounter in space is saved on a base and loaded; all of them are in space again after the launch. A trigger that waits for an NPC ship to enter the system (`Cnd_NPCSystemEnter`) goes on after the load. |
| `mission_save_leader.ini` | A formation with a new leader is saved in space (`save_game`) and loaded. The leader has the order it had at the save (GA-281). |
| `player_weapons.ini` | The keys for the tractor beam, mines, countermeasures, missiles, torpedoes, cruise disruptors, nanobots and shield batteries. |
| `client_*.ini` | Animation channels, joint blocks, trade lane entry cue (CB-203), background audio. |
| `decompext_*.ini`, `space_light_count_4.ini` | Loading of `decomp_extended.ini` (`docs/ini/decomp_extended.md`). |
| `hud_damage_arrows.ini` | A hit from the right and 30 degrees above lights the damage arrow on the right (CB-348). |
| `ui_waypoint_next_system.ini` | After a reached waypoint nothing is marked when the next one is in another system (CB-350). |
| `ui_waypoint_reached.ini` | A reached waypoint is removed with those before it (CB-347). |
| `options_timing.ini` | Time to open the Options screen and change its page. |
| `options_alt_enter.ini` | The open Options screen shows the resolution after Alt+Enter. |
| `options_display_mode.ini` | WINDOWED and BORDERLESS FULL SCREEN in Options: read from `PerfOptions.ini`, changed, with Alt+Enter, Cancel. |
| `options_key_map.ini` | The last command of each group of the key map can be reached and keeps its place after a key capture. |
| `menu_load_game.ini` | LOAD GAME of the main menu: the page shows the selected save and loads it. |
| `menu_switch_autosave.ini`, `menu_switch_new_game.ini` | The switches `-A` and `-N` of the command line: the game starts with the autosave or a new game. |
| `mp_auto_connect.ini`, `mp_auto_connect_server.ini` | The switch `-L` of the command line: joins a server with a password by its name and loads a character; joins without a character, and the player chooses one. |
| `ui_*.ini` | One window or menu each, used with clicks, keys and the mouse wheel; the checks read the texts of the controls, the credits, the cargo and the stored files. Lists are scrolled to their last row. The saves are in `scenarios/ui/`. The scenarios for one player draw nothing; `--set render_device=auto` draws them and writes their pictures. |
| `ui_character_list.ini`, `ui_chat_group.ini`, `ui_target_panel.ini`, `ui_trade.ini`, `mp_formation_list.ini` | The menus of a multiplayer session, four of them with a second player. |
| `mp_two_players*.ini` | Two players on FLServer: private messages and a group; a trade, equipment of the other ship and a duel in space. |
| `mp_trade_request.ini` | Three players: only the two players of a trade request can end it. |
| `mp_affiliation.ini` | Three players in two systems: the new affiliation of a player reaches this player and the player beside him (GA-284). |
| `mp_false_sale.ini` | The server refuses a sale that differs from its announcement and pays the next one (GA-285). |
| `mp_sales.ini` | Mounted, damaged and new equipment and parts of a stack are sold, and the server pays each sale (GA-285). |
| `mp_foreign_ids.ini` | Three players: the server refuses persons, a room and a ship that are not the sender's, and a negative count in a trade. |
| `mp_*.ini` | Sessions with FLServer on this machine: join, trade, launch, dock, position reports, missiles, turret fire, a gun that is shot off, report checks, ship purchases, connection limits, the message limit. |
| `mp_wreck_destroyed.ini` | A player who enters the system after two wrecks have lost their parts and one of them is destroyed sees the first without the parts (GA-246) and does not see the other (GA-247). |
| `mp_unknown_base.ini` | A character whose base the server does not have starts at its `last_base` with its equipment (GA-250). |
| `compat_original_server.ini` | The decomp's client on the original game's server. |
| `compat_original_client.ini` | The original game's client on the decomp's server: new character, trade with a dealer, flight, guns, dock, chat, second login. |
| `compat_original_two_players.ini` | The original game's client and `second_player.exe` on the decomp's server: group, chat, the actions of the ship, a trade. |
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

### Sirius Revival scenarios

- `regress_moor_transport.ini` and `regress_moor_dreadnought.ini`: `regress/moor_msn.ini` gives the player's `ge_transport` or `li_dreadnought` a Dock directive for Planet Manhattan's mooring fixture (`Dock = Li01_docking_fixture_1`). The ship docks at the medium or the large moor and launches again. `wait_state near` checks that it starts at a moor of that size (the fixture has three medium moors and one large one; the game picks a free one at random) and stops where the launch autopilot has backed it out; then it flies 100 m in reverse by hand, because it still faces the moor. In the original the ship never docks, so the first wait times out.
- `regress_moor_small.ini`: the same steps with a small moor, which the stock game does not have. The run adds one to the mooring fixture (`data_insert`) and gives `ge_repair` `mission_property = can_use_small_moors` (`data_replace`). The original ignores that value, so the first wait times out.
- `regress_pad_npc.ini`: an NPC docks at a landing pad, stays there for 20 s and launches; a second one appears at the pad and launches. Neither may despawn. The stock game has no pad, so the run adds one to the mooring fixture (`data_insert`).
- `regress_pad_player.ini`: the steps of `regress_moor_berth.ini` at the depot Li01_10 with its first berth changed to a pad. The fighter must back out, turn around and then fly away forwards.
- `regress_moor_berth.ini` runs the save and mission of `regress_launch.ini`. The fighter must still dock at the station and launch from its first berth.
- `regress_mine_in_cruise.ini`: the player drops two mines in cruise. The server must create both, and the ship must stay in cruise.
- `regress_cruise_speed_inherit.ini` and `regress_cruise_speed_slow.ini`: the player's engine has a `cruise_speed` above `CRUISING_SPEED` (1000, inherited from another engine) or below it (200). In cruise the ship must reach this speed and hold it. `mp_cruise_speed.ini` flies at 1000 m/s in multiplayer; the server writes no `anticheat` line.
- `regress_transport_steering.ini`: the ship of the player has `type = TRANSPORT` and looks along the positive z axis of the world. Mouse flight with the cursor above the centre must turn its nose up (CB-351).
- `regress_attack_type_match.ini` and `regress_attack_type_other.ini`: the ship of the player has `type = TRANSPORT`. A hostile ship with the only `attack_preference` `transport` must attack it, one with `fighter` and `freighter` must leave it alone.
- `mp_moor.ini`: the prepared character `mpchar/ge_transport_li01.fl` on Planet Manhattan has a ship that docks only at medium moors. It launches, must be at the mooring fixture (`wait_state near`), and after the launch autopilot docks there again with the steps of `mp_session.ini`. Client and server logs have `launched` and `docked`; the server writes no `anticheat` line.
- `mp_reputation_server.ini`: the server's own reputation test ([docs/security.md](../../docs/security.md#required-reputation)), with the character of the scenarios below. `client_report` steps send whole purchases in the client's order. Gold, a gun, a launcher with its ammo and the Clydesdale, all from reputation 0.9, are refused (`buy_reputation`), and so are an item, an equipment list and a ship with no purchase before them (`buy_unannounced`): neither the balance nor the cargo changes. Diamonds (-660) and a launcher with two missiles (-2012) are bought, although the missiles alone require 0.9. The launch at the end makes the server save, and its detector must find nothing.
- `mp_reputation_ships.ini`, `mp_reputation_equipment.ini`, `mp_reputation_commodities.ini` and `mp_reputation_nav_map.ini` check the player's reputations in multiplayer. `hold_player_stats` drops the client's requests at first, so no reply comes. The prepared character (`mpchar/br_fighter_reputation_br01.fl`, Planet New London) has reputation 0.7 with the base's faction.
  - The three dealer scenarios add market data with requirements of 0.9 and 0.5 (`reputation/market_*.ini`, `data_append`). Before the reply every row must be greyed out and the buy button missing. After it the probe selects a good from 0.9 (no buy button), then buys one from 0.5; the server's `money_changed` must show its price and no other purchase. The ship scenario selects the Piranha before the reply and checks that the same ship is bought after the rows have moved.
  - The map scenario reads the zones the map has built (`nav_zones`) in the political and patrol views, each with the neutral, hostile and friendly filters. Before the reply all zones are neutral. After it the numbers must match those worked out from the stock `BR01.ini` and the character's reputations.
- `mp_destroyed_solars.ini` checks solars of the system files that the server has already destroyed ([GA-247](../../docs/retail_bugs_fixed.md#ga-247)). The prepared character starts in a base of Br04 beside the jump gate to Br01 and has five wrecks of the two systems on the nav map. One wreck per system is destroyed before the client joins, one in Br04 while the client is in the base, and one in Br01 while the ship is there. In the base nothing is reported yet. After the launch and after the jump the wrecks destroyed before have no object and no marker, and the others keep both. The marker of the one destroyed last disappears from the open map; its object is not checked, because the client explodes it only when the camera comes within 10 km, as in the original.
- `mp_destroyed_groups.ini` checks solars that have lost a collision group ([GA-246](../../docs/retail_bugs_fixed.md#ga-246)). The prepared character starts in space in Br04 beside four ship wrecks, two from the system file and two that the server creates itself. Before the client joins, one of each kind loses a wing on the server. On the client these two must have lost it too, and the others must still have both.

- `watch_object` counts a change of the hull as the event `watch.<label>.hull` and a loss of the shield as `watch.<label>.shield_drop`, for `wait_event`.
- `watch_summary` (kind `<label>`) at the quit: `gone`; `hull_first`, `hull_last`, `hull_low`, `hull_high`, `hull_max` (the maximum hit points); `hull_step` (the first change, negative for damage), `hull_changes` and `hull_changes_shielded` (changes while the shield was up before and after); `shield_first`, `shield_last`, `shield_low`, `shield_step` (the first loss) and `shield_drops`; `parts_first`, `parts_last`, `parts_low`, `parts_high` and `parts_max`.
- `regress_damage_zone_*`, `regress_damage_gun_*` and `regress_damage_mine_*` (`_hurt` and `_repair`) check positive and negative damage of a radiation zone (300 per second), projectiles (`hull_damage` 150) and explosions (`hull_damage` 100) on the player's ship, with the same amounts for both signs. The ship starts with 960 of 1600 hull hit points, damaged equipment and collision groups, and a test shield of 300 without regeneration. A separate profile sets `DIFFICULTY_SCALE = 1`. The checks use `watch_summary`:
  - Zone: the hull and the parts change through the working shield, which stays at 300. The first step is 117 for both signs. The repair ends exactly at the maximum of the hull and of all parts.
  - Projectiles (a hostile platform with one two-barrel turret) and explosions (mines dropped by the ship): the shield loses the same amount for both signs, 120 a volley and 50 a mine, and the hull stays unchanged until it is down. Then the hull loses or gains 300 a volley and 400 a mine, and a repair stops at 1600. The mines also change the parts. The projectile tests do not check the parts, because the shots hit only the hull.
  - A build without the repair change passes the three `_hurt` scenarios and fails the three `_repair` ones.

### Settings file scenarios

`decompext_*.ini` stage their file as `DATA/fl_probe_decomp_extended.ini` and name it in `[Data] decomp_extended` of the staged `freelancer.ini`. The game finds a file of this name only through that key, so with `--set freelancer_ini=off` it uses the defaults and the checks of changed values fail. `[Data] decomp_extended = none` turns loading off for one process (`freelancer_ini_server`, `freelancer_ini_client`).

### Paired captures

Many guide scenarios end with a `pair` step that reads the picture of an earlier run. Where the head comment gives no commands of its own:

1. Run the scenario with the build or setting to compare: `--bin <older-bin> --out-dir <dir>/before`. A fix that is always active needs a build from before the fix.
2. Run it with the current build: `--out-dir <dir>`.

## Function coverage (`coverage`)

`coverage` shows which functions of `src` run in the scenarios. It compiles the solution with the compiler option `/Gh`: every function first calls `_penter` (`coverage/coverage_hook.cpp`), which marks it in a file. `bin/` does not change; everything the tool writes is in `coverage/build/`.

```powershell
# The coverage build in coverage/build/bin (about 8 minutes); --jobs <n> projects at a time
python -m tools.harnesses.coverage build

# Passes or single scenarios with this build, with the checks of `pass`
python -m tools.harnesses.coverage run full menus_mp story
python -m tools.harnesses.coverage run regress_trade

# Shares per module and folder; --depth <n> folder levels
python -m tools.harnesses.coverage report

# Functions that no scenario ran, of a folder; functions per scenario; --cached reads the last report again
python -m tools.harnesses.coverage report --missing src/Game/Content
python -m tools.harnesses.coverage report --scenarios
```

- `run` writes the marks of a scenario to `build/hits/<scenario>/`, one file for each process and module. They stay when the process is ended by the probe. A later run of the same scenario replaces them. `report` adds up all folders that are there. `build` deletes them, because the marks belong to one build.
- `build/coverage.json` has the result of `report`: for each function its file, line, size, modules, the programs that ran it (`freelancer.exe`, `flserver.exe`, `second_player.exe`) and the scenarios.
- A run takes up to a quarter longer than with `bin/`.

How to read the numbers:

- A function that ran is not a function that was checked. The list shows what no scenario reaches.
- The build inlines only functions in class bodies and with `inline`, and the linker merges no functions, so every other function has its own mark. In `bin/` many of them are inlined or merged.
- A function of a header that is inlined at every place, or has no caller, is not in the list. All instances of a template count as one function, and so do the copies of a header's function in several modules.
- `unused` are functions of `.cpp` files that nothing refers to. A virtual function or an export without a caller is not among them, because a table refers to it.
- Functions that the compiler writes itself (default constructors, deleting destructors) are left out.
- The other test programs (`thorn_tests`, `deform_tests`, `trimesh_tests`, `gundll_tests`) are not part of a run.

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

# Run every regression scenario once, or two of them
python -m tools.harnesses.fl_probe suite
python -m tools.harnesses.fl_probe suite --only trade --only launch

# At normal speed, for changes to frame timing, audio or other code that reads the real clock
python -m tools.harnesses.fl_probe suite --pace realtime

# On two binary folders, with equal traces required
python -m tools.harnesses.fl_probe suite --bin path/to/old/bin --bin bin --exact

# Compare the single-player packets of two traces or baselines
python -m tools.harnesses.fl_probe compare-local-packets a.trace.jsonl b.trace.jsonl

# Test the network guard without the game
python -m tools.harnesses.fl_probe net-guard-test
```

- Without `--tolerance` the traces must be equal line by line, which runs with the virtual clock are.
- `--tolerance frames=..,pos=..,vel=..,rot=..,hull=..` compares each kind of event as its own sequence. Frame numbers may differ by `frames`, positions by `pos` m and velocities by `vel` m/s per axis, orientations by `rot` degrees, hull and shield by `hull`. A missing key is 0; all other fields must be equal.
- `--ignore-event <kind>` leaves out a kind of event (can repeat).
- `--packet-vary <id>` (`repeat`, `compare`, multiplayer): messages with this id only have to occur in both runs. Without it this applies to the messages that follow real time.
- The result is `same` or `differ` with the first difference, exit code 0 or 1. `repeat` writes `<scenario>.run<n>.trace.jsonl`, `compare` `<scenario>.A.trace.jsonl` and `<scenario>.B.trace.jsonl`. Every run must also pass its checks.
- `suite` runs all `regress_*.ini`, or the names and patterns of `--only` (with or without `regress_`), once per `--bin`. A run that cannot start counts as failed and the suite goes on.
- With `local_packet_trace` the packets are compared too. `compare-local-packets` compares also the class and member names; `--values-only` leaves them out, for a change that renames them, and `--no-frames` leaves out the frame numbers. The baselines of the `regress_*` scenarios are in `fl_probe/baselines/local_packet_trace/`; its README has the commands to write them again.

## Thorn tests (`thorn_tests`)

`thorn_tests` checks that a change to `Thorn.dll` (the player of the scene scripts) keeps its results. Three console programs run without the game and write text logs; the logs are compared with the reference in `thorn_tests/reference/` by hash.

- **Replay test** (`thorn_replay.exe`): plays every stock scene script of `DATA` and the scenes in `thorn_tests/scenes/` (`SYNTHETIC\<file>`) with stub objects: frame by frame, with a seek, a pause, a backward step, large steps and looped, then saves it. The log has all records, every call into a stub with its arguments, the clock, the saved text and the warnings. The profile `client` attaches the objects `freelancer.exe` attaches; `extended` also attaches hardpoints and sub-scenes and sets a COM context, so user events exist.
- **Numeric test** (`thorn_numeric.exe`): calls the curve and path components with edge values, seeded random values and all stock curves and paths, and logs the exact bits. `pc24` is the game's floating-point mode; `pc53` is for information.
- **Helper test** (`thorn_t2.exe`, command `t2`): compares the helpers in `src/Engine/Thorn/ThornMath.h` with the forms they replaced, without game binaries: edge values, 200,000 random cases per check, the stock curves and paths. A difference is `nan`, `tiny` (subnormal values) or `other`; an `other` in `pc24` fails the run.

```bash
# From the repository root (python -I tools/harnesses/thorn_tests <command> in isolated mode)
# Compile the three programs into thorn_tests/build/
python -m tools.harnesses.thorn_tests build

# Helper test; --only <start of a check name>, --cases <n>,
# --exhaustive (every float input for the quaternion log and exp, several minutes)
python -m tools.harnesses.thorn_tests t2

# Copy bin/ (or --bin <folder>) into .out/bins/<commit>-<Thorn.dll hash>/, run the replay and
# numeric tests and compare with the reference
python -m tools.harnesses.thorn_tests all

# One test, a few scenes, or one profile; --keep-logs also writes the logs into .out
python -m tools.harnesses.thorn_tests replay "SCRIPTS\BASES\li_01_*" --profile client --keep-logs
python -m tools.harnesses.thorn_tests numeric

# Log difference between the reference's binaries and bin/ (--old <label> and --bins <label>
# pick other staged copies; --ignore-ids hides the event ids)
python -m tools.harnesses.thorn_tests diff "SCRIPTS\BASES\br_01_bar_ambi_int_01.thn"
python -m tools.harnesses.thorn_tests numeric-diff --fpu pc24 --group "curve CatmullRom*"

# Run both tests three times and compare the logs; make a run the new reference
python -m tools.harnesses.thorn_tests determinism --runs 3
python -m tools.harnesses.thorn_tests all --bins <label> --write-reference
```

A full run takes two to three and a half minutes. The reference files name the staged binaries they were made with; keep that folder, or stage the build again, for `diff`.

Not covered:

- What the real game objects return: the stubs return fixed values.
- `SetLoadParser`, `SetSaveParser`, `LoadFromPath`, `SaveToPath`, `AddEntity`, `AddEvent`, `UpdateEntity` and `RemoveEvent` are not called.
- `USER_EVENT`, `START_SUB_SCENE`, `REVERB_PROP_ANIM`, `SUBTITLE`, `HARDPOINT` and `SUB_SCENE` are in no stock scene, only in the test's own.
- The first `LinearPCurve` factory cannot be created by name.

The decomp guards five bugs of `Thorn.dll`, and the logs show the guarded results:

- `Save` of a path stops at the end of the buffer when the text is longer than `EstimateSize` predicts.
- `WrapEvaluate` with period 0, or with `INT_MIN` and period -1, returns a value instead of a division fault.
- `AddKey` and `ReplaceKey` refuse a NaN time.
- The Hermite curves stay inside their knot array for a NaN time.
- An orientation path with one point fails `GetTransformAt` and `GetOrientationAt`.

## Model tests (`deform_tests`, `trimesh_tests`)

Both run a console program without the game and compare its log with the files in their folder `reference/`.

- `deform_tests` loads `Deformable2.dll`: mode `ik` runs inverse kinematics on a made-up joint chain, mode `dfm`
  loads and draws every `.dfm` file of `DATA` into stand-in buffers.
- `trimesh_tests` loads `RendComp.dll`: `run` reads and edits a TriMesh, `editor` checks queries, locks,
  new groups and level of detail changes, `index-start` checks the vertex indices of a VMesh.

```powershell
python -m tools.harnesses.deform_tests run all
python -m tools.harnesses.trimesh_tests run
python -m tools.harnesses.trimesh_tests editor
```

Run them after a change to these DLLs. `record` makes the results of the current build the new reference.

## List server library tests (`gundll_tests`)

`gundll_tests` compiles the source files of `src/Network/GunDll` into a console program. The program runs the XML reader, the messages and the key exchange with good and broken input. It repeats each case with every allocation and every CryptoAPI call failing once. The log has the result of each case and the order in which memory blocks and keys are freed. `run` compares it with `reference/log.txt` and takes about 10 seconds, `record` writes the reference. The program opens no connection.

```powershell
python -m tools.harnesses.gundll_tests run
python -m tools.harnesses.gundll_tests run --src path/to/other/src
```
