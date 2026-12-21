# Story progress and mission state in single-player saves

`Content.dll` saves story progress, active missions, random missions and player state in the single-player `.fl` file. Each controller writes its own sections and reads them back on load. See [save files and initial world state](saves-and-initial-world.md) for the file format and the `[Player]`, `[Group]` and `[Time]` sections that the server and common code write.

## File locations and loading order

Each controller scans the [save file](saves-and-initial-world.md) independently. During `PLAYER_SAVE` the controllers receive a `FILE*` only in single player. During `PLAYER_LOAD` each controller rewinds the shared [`INIReader`](parsers.md), reads its sections and restores the previous position.

## `[StoryInfo]`

Written and read by the `Story` controller ([Story.cpp:373](../../src/Game/Content/Missions/Story.cpp#L373), [Story.cpp:389](../../src/Game/Content/Missions/Story.cpp#L389)).

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `ship_bought` | 0 | bool (`true`/`false`) | false | Set when the player buys a ship in story stages 15 to 22 or accepts Mission 7. The first such purchase sets the reputation with `[Story] ship_purchase_reputation_group` when `[Story] ship_purchase_sets_reputation` is true. | [L447](../../src/Game/Content/Missions/Story.cpp#L447) |
| `Mission` | 0: controller name<br>1: path (only `GenericMission`) | str | `No_Mission` | Name of the story mission controller to create on load: `Mission_01a`, `Mission_01b`, `Mission_02` .. `Mission_13`, `GenericMission`, or `No_Mission` (no mission). For `GenericMission` value 1 is the mission script path (see [missions.md](missions.md#file-locations-and-loading-order)). **The writer emits only value 0**, so a saved `GenericMission` loses its path. Unknown names silently leave the mission without a controller. | [L406](../../src/Game/Content/Missions/Story.cpp#L406) |
| `MissionNum` | 0: story stage number | int | 0 | Current story stage (0..42; see [stage names](missions-support.md#story-stage-names)). Reading this key sends `PLAYER_LOAD` and `MISSION_START` to the story mission. Written only if a mission is active or the stage is not 0. | [L425](../../src/Game/Content/Missions/Story.cpp#L425) |
| `delta_worth` | 0 | float | -1.0 | Absolute net worth target (cash plus assets) for the next story mission (`-1` = none). | [L442](../../src/Game/Content/Missions/Story.cpp#L442) |
| `debug` | 0 | bool | false | Story debug flag. Read and written back; no other code uses it. | [L451](../../src/Game/Content/Missions/Story.cpp#L451) |

Written format: `[StoryInfo]`, `ship_bought = true|false`, then `Mission = <name>`, `MissionNum = <n>` and `delta_worth = <float>` when a mission is active or the stage is not 0, then `debug = 0|1`.

After missions 1 to 5, 7 and 8, `CStory` stores the player's net worth plus the mission's `[Story] next_mission_worth` gain in `delta_worth` and starts the next mission once the net worth reaches that value and no other mission is active. With a gain of 0 the next mission starts without waiting, also when a free-flight save is loaded. With a positive gain a loaded save keeps its saved target.

## `[Mission01aSave]`, `[Mission01bSave]`

Only these two story missions write a section of their own ([StoryMissions.cpp:121](../../src/Game/Content/Missions/StoryMissions.cpp#L121), [StoryMissions.cpp:224](../../src/Game/Content/Missions/StoryMissions.cpp#L224)); the other missions rely on `[MissionState]`.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `MissionStateNum` | 0 | int | - | The mission's state (`FAIL`/`SUCCEED`/`NO_STATE` codes). In `Mission_01a` it is written only after the player entered the first base and, on load, sets the current and previous state and re-sends objectives unless it is 3. In `Mission_01b` it is read after the script re-creates the post-acceptance state. | [Mission01a L142](../../src/Game/Content/Missions/StoryMissions.cpp#L142), [Mission01b L266](../../src/Game/Content/Missions/StoryMissions.cpp#L266) |

## `[mPlayer]`

Content player state ([ContentPlayerState.cpp:276](../../src/Game/Content/Core/ContentPlayerState.cpp#L276) writes, [ContentPlayerStateLoad.cpp:294](../../src/Game/Content/Core/ContentPlayerStateLoad.cpp#L294) reads).

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `locked_gate` | 0: gate id | uint | none | Registers a gate lock for this player (repeatable). | [ContentPlayerStateLoad.cpp:298](../../src/Game/Content/Core/ContentPlayerStateLoad.cpp#L298) |
| `vnpc` | 0..3 | uint | none | A virtual NPC record `base id, npc id, talk count, mission state` (read as four unsigned numbers; the writer appends `; <base nickname>, <npc name>` as a comment after the numbers). | [ContentPlayerStateLoad.cpp:303](../../src/Game/Content/Core/ContentPlayerStateLoad.cpp#L303) |
| `rumor` | 0, 1 | uint | none | A rumor the player has heard: rumor id and count. | [ContentPlayerStateLoad.cpp:332](../../src/Game/Content/Core/ContentPlayerStateLoad.cpp#L332) |
| `can_dock` | 0 | bool | per-state default | Player docking allowed (`Act_PlayerCanDock`). | [ContentPlayerStateLoad.cpp:312](../../src/Game/Content/Core/ContentPlayerStateLoad.cpp#L312) |
| `dock_exception` | 0: object id | uint | none | Exception to `can_dock` (repeatable). | [ContentPlayerStateLoad.cpp:316](../../src/Game/Content/Core/ContentPlayerStateLoad.cpp#L316) |
| `can_tl` | 0 | bool | per-state default | Trade lanes allowed (`Act_PlayerCanTradelane`). | [ContentPlayerStateLoad.cpp:321](../../src/Game/Content/Core/ContentPlayerStateLoad.cpp#L321) |
| `tlr_exception` | 0, 1: ring ids | uint | none | Exception pair (repeatable). | [ContentPlayerStateLoad.cpp:325](../../src/Game/Content/Core/ContentPlayerStateLoad.cpp#L325) |
| `ship_type_killed` | 0: ship type id, 1: count | uint, int | none | Kill statistic per ship archetype (repeatable). | [ContentPlayerStateLoad.cpp:72](../../src/Game/Content/Core/ContentPlayerStateLoad.cpp#L72) |
| `rm_completed` / `rm_aborted` / `rm_failed` | 0: random-mission type (0..255), 1: count | uchar, int | none | Random-mission statistics per mission type (repeatable). | [ContentPlayerStateLoad.cpp:79](../../src/Game/Content/Core/ContentPlayerStateLoad.cpp#L79) |
| `total_cash_earned` | 0 | float | 0 | Statistic. | [ContentPlayerStateLoad.cpp:100](../../src/Game/Content/Core/ContentPlayerStateLoad.cpp#L100) |
| `total_time_played` | 0 | float | 0 | Statistic (seconds). | [ContentPlayerStateLoad.cpp:105](../../src/Game/Content/Core/ContentPlayerStateLoad.cpp#L105) |
| `sys_visited` / `base_visited` / `holes_visited` | 0: id | uint | none | Visited system / base / jump hole ids; duplicates are ignored (repeatable). | [ContentPlayerStateLoad.cpp:110](../../src/Game/Content/Core/ContentPlayerStateLoad.cpp#L110) |

The loader ignores other `[mPlayer]` keys. After loading, the player rank and "money needed for next rank" are recalculated from the toughness table ([missions-support.md](missions-support.md#ptoughini)).

## `[locked_gates]`

Written by `SaveContentGateLocks` and read by `LoadContentGateLocks` ([GateLocks.cpp:257](../../src/Game/Content/SpaceSupport/GateLocks.cpp#L257), [GateLocks.cpp:233](../../src/Game/Content/SpaceSupport/GateLocks.cpp#L233)).

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `locked_gate` | 0: gate id | uint | none | Gate locked for everybody (registered for player 0). | [L241](../../src/Game/Content/SpaceSupport/GateLocks.cpp#L241) |
| `npc_locked_gate` | 0: gate id | uint | none | Gate locked for NPCs. | [L246](../../src/Game/Content/SpaceSupport/GateLocks.cpp#L246) |

The section is only written when at least one lock exists.

## `[MissionState]` and the script's state

Written by `CMissionScript::SaveMissionState` ([MissionScript.cpp:1588](../../src/Game/Content/Missions/MissionScript.cpp#L1588)) between `[MissionState]` and `[BStoryMissionDone]` ([MissionScript.cpp:926](../../src/Game/Content/Missions/MissionScript.cpp#L926)); read by `LoadMissionState` ([MissionScript.cpp:1639](../../src/Game/Content/Missions/MissionScript.cpp#L1639)). The loader stops at the `[BStoryMissionDone]` header. All keys are in the one `[MissionState]` section.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `mission_accepted` | 0 | bool/int (`1`/`0` written) | - | Marks the player's active mission. On load, `true` rejoins the mission as a group and notifies the story controller. | [L1685](../../src/Game/Content/Missions/MissionScript.cpp#L1685) |
| `att_clamp` | 0 | bool (`true`/`false`) | - | Random-population attack clamp. | [L1699](../../src/Game/Content/Missions/MissionScript.cpp#L1699) |
| `tradelane_attacks` | 0 | bool | - | Trade lane attacks enabled. | [L1705](../../src/Game/Content/Missions/MissionScript.cpp#L1705) |
| `scan_clamp` | 0 | bool | - | Scan clamp: while set, patrol cargo-scan routes pick no scan target (`CCargoScanRoute::FindScanTarget`). Set when the player accepts the mission offer and cleared when the mission ends. | [L1710](../../src/Game/Content/Missions/MissionScript.cpp#L1710) |
| `gcs_clamp` | 0 | bool | - | GCS clamp. | [L1715](../../src/Game/Content/Missions/MissionScript.cpp#L1715) |
| `random_pop` | 0 | bool | - | Random population enabled. | [L1720](../../src/Game/Content/Missions/MissionScript.cpp#L1720) |
| `hostile_clamp` | 0 | bool | - | Hostile clamp (written with a trailing space: `hostile_clamp = false `). | [L1725](../../src/Game/Content/Missions/MissionScript.cpp#L1725) |
| `msn_offer` | 0: string id | int | - | Mission offer text id; applied only when non-zero. | [L1732](../../src/Game/Content/Missions/MissionScript.cpp#L1732) |
| `msn_title` | 0: string id | int | - | Mission title text id; applied only when non-zero. | [L1737](../../src/Game/Content/Missions/MissionScript.cpp#L1737) |
| `nnpath` | 0: travel string id, 1: target string id, 2,3,4: x,y,z, 5: label, 6: system id | int, int, float, str, uint | - | The active NN path (`Act_NNPath`); written only while active. Hides all objectives when read. Value 5 is applied when non-empty. | [L1742](../../src/Game/Content/Missions/MissionScript.cpp#L1742) |
| `rtc` | 0: script path, 1: repeatable | str (127), bool | - | One line per unfinished RTC script. On load the first `rtc` line releases any scripts the mission constructor started. The loader then queues each saved script from the beginning with its repeatable flag. | [L1653](../../src/Game/Content/Missions/MissionScript.cpp#L1653) |
| `ambi_scene` | 0: path, 1: room id, 2: base id | str, uint, uint | - | An ambient scene started by `Act_AddAmbient`. | [L1665](../../src/Game/Content/Missions/MissionScript.cpp#L1665) |
| `friendly_fire_excused` | 0: label | str (47) | - | A label from `Act_DisableFriendlyFire` (repeatable). | [L1678](../../src/Game/Content/Missions/MissionScript.cpp#L1678) |
| `story_cue` | - | int | - | Always written as 0: nothing sets it. The loader has no handler for it. | [L1624](../../src/Game/Content/Missions/MissionScript.cpp#L1624) |

Place `[NNObjective]` sections after `[MissionState]`. The loader clears the objective list and reads only objectives that follow this header. Use the [mission script format](missions.md#nnobjective) with numeric `nickname` and `state` values.

### `[TriggerSave]`

One section per active trigger, or a single section when `Act_Save` is pending. Written at [MissionScript.cpp:1607](../../src/Game/Content/Missions/MissionScript.cpp#L1607) and [L1630](../../src/Game/Content/Missions/MissionScript.cpp#L1630); read at [L1757](../../src/Game/Content/Missions/MissionScript.cpp#L1757).

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `trigger` | 0: trigger id (numeric `CreateID`) | uint | - | The first `trigger` line clears the triggers active at script startup. After loading, the game activates each saved trigger. Its condition's `Load` function reads the remaining lines in the section. | [L1761](../../src/Game/Content/Missions/MissionScript.cpp#L1761) |
| *condition state* | see [missions-conditions.md](missions-conditions.md) | | | One line written by the active condition: `Cnd_Timer = <elapsed>`, `Cnd_Destroyed = <count>`, `Cnd_DistShip = <timer>, <distance>`, `Cnd_DistVec = ...`, `Cnd_DistVecLbl = <timer>`, `Cnd_LootAcquired = <count>`, `Cnd_ProjHit = <count>`, `Cnd_ProjHitShipToLbl = <count>`, `Cnd_TetherBroke = <a>, <b>`, `Cnd_NPCSystemEnter = <label>,<id>, ...`, `Cnd_NPCSystemExit = ...`. Conditions not listed write nothing. | |

The [integer parser](parsers.md#parameters-and-getters) preserves the 32-bit pattern of decimal trigger IDs above `INT_MAX`.

## Mission object sections (ships, solars, vibes)

`CMissionObject::SaveMission` ([MissionObjectSave.cpp:641](../../src/Game/Content/Missions/MissionObjectSave.cpp#L641)) writes a snapshot of the active mission. `LoadMissionSave` ([MissionObjectSave.cpp:953](../../src/Game/Content/Missions/MissionObjectSave.cpp#L953)) recreates the respawn tables from it. Each ship has a `[MsnShipSave]` section. An optional `[MetaBehavior]` or `[MObjective]` immediately before it preserves the original guide line or [directive lines](missions-objlist.md). Each group has a `[MsnWingSave]` section and each random encounter group has a `[MsnRandEncSave]` section.

| Section | Key / entry | Values | Type | Meaning | Source |
|---|---|---|---|---|---|
| `[MsnShipSave]` | `nickname` | 0 | str (47) | Ship name. | [L829](../../src/Game/Content/Missions/MissionObjectSave.cpp#L829) |
| | `npc` | 0: `[NPC]` id | uint | Character record id (numeric hash). | [L831](../../src/Game/Content/Missions/MissionObjectSave.cpp#L831) |
| | `random_name`, `jumper`, `original_jump_flag` | 0 | bool (`0`/`1`) | Flags. | [L833](../../src/Game/Content/Missions/MissionObjectSave.cpp#L833) |
| | `label` | 0: label id | int | One label hash per line (repeatable). | [L839](../../src/Game/Content/Missions/MissionObjectSave.cpp#L839) |
| | `ol_priority` | 0 | int | Directive priority. | [L841](../../src/Game/Content/Missions/MissionObjectSave.cpp#L841) |
| | `hit_pts` | 0 | int | Current hit points. | [L843](../../src/Game/Content/Missions/MissionObjectSave.cpp#L843) |
| | `radius` | 0 | float | Ship radius. | [L845](../../src/Game/Content/Missions/MissionObjectSave.cpp#L845) |
| `[MsnWingSave]` | `nickname` | 0 | str | Group name; takes the `[MsnShipSave]` sections that precede it. | [L929](../../src/Game/Content/Missions/MissionObjectSave.cpp#L929) |
| | `position` | 0,1,2 | float | Position (written when no arrival object). | [L931](../../src/Game/Content/Missions/MissionObjectSave.cpp#L931) |
| | `orientation` | 0..8 | float | 3x3 rotation matrix, row-major. | [L937](../../src/Game/Content/Missions/MissionObjectSave.cpp#L937) |
| | `arrival_obj` | 0 | uint | Arrival object id (written instead of position for jumpers still outside). | [L939](../../src/Game/Content/Missions/MissionObjectSave.cpp#L939) |
| | `formation` | 0 | uint | Formation id hash. | [L941](../../src/Game/Content/Missions/MissionObjectSave.cpp#L941) |
| | `ship` | 0 | str | Written (one per ship) but **not read** by the loader. | [L687](../../src/Game/Content/Missions/MissionObjectSave.cpp#L687) |
| `[MsnRandEncSave]` | `rand_enc_owner` | 0 | uint | Owning `[MsnRandEnc]` id. | [L876](../../src/Game/Content/Missions/MissionObjectSave.cpp#L876) |
| | `position`, `orientation`, `ol_priority`, `hit_pts` | as above | | Leader placement. | [L878](../../src/Game/Content/Missions/MissionObjectSave.cpp#L878) |
| | `num_ships` | 0 | int | Ship count in the group. | [L890](../../src/Game/Content/Missions/MissionObjectSave.cpp#L890) |
| | `ship_type` | 0...: class ids, then `END` | uint | Up to 32 ship class ids per line; reading stops at the first value that is exactly `END`. One line per choice. | [L892](../../src/Game/Content/Missions/MissionObjectSave.cpp#L892) |
| | `names` | 0...: names, then `END` | str (47) | Up to 32 ship names, terminated by `END`. | [L906](../../src/Game/Content/Missions/MissionObjectSave.cpp#L906) |
| `[MsnSolarSave]` | `solar_name` | 0 | str (47) | A spawned `[MsnSolar]` to respawn (repeatable). | [L986](../../src/Game/Content/Missions/MissionObjectSave.cpp#L986) |
| `[MarkObj]` | `name` | 0 | str (47) | An object marked by `Act_MarkObj` (repeatable). | [L988](../../src/Game/Content/Missions/MissionObjectSave.cpp#L988) |
| `[Invulnerables]` | `invulnerable` | 0: name, 1: duration, 2: flag | str, float, bool | Written `name, %f, 0\|1`. | [L994](../../src/Game/Content/Missions/MissionObjectSave.cpp#L994) |
| `[Decloaked]` | `decloaked` | 0 | str (47) | A decloaked object name (written as `decloaked= name`). | [L1006](../../src/Game/Content/Missions/MissionObjectSave.cpp#L1006) |
| `[MsnVibeInfo]` | `vibe` | 0: name A or `empty`, 1: name B or `empty`, 2: rep A, 3: rep B, 4: attitude | str, str, int, int, float | One attitude relation between two parties; `empty` means the party is a reputation group (rep A / rep B) instead of an object. | [L1096](../../src/Game/Content/Missions/MissionObjectSave.cpp#L1096) |
| `[RandomEncounter]` | `nickname`, `enabled`, `encounter_type` and the encounter parameter keys | | | `SaveRandEncs` writes `nickname = <name>`, `enabled = <0\|1>, <count>` and the [encounter parameters](ai-and-encounters.md). `LoadRandEncsSave` applies `enabled` to all matching `[MsnRandEnc]` entries except `RandomMission`. Only `RandomMission` creates a new encounter from `encounter_type` (`TL_Attack` or `SP_Attack`, case-sensitive). The loader warns and skips other type values. | [L1019](../../src/Game/Content/Missions/MissionObjectSave.cpp#L1019) |
| `[NNObjective]` | as in mission scripts | | | Objectives, written by `SaveNNObjectives` at the end of `SaveMission` ([MissionObjective.cpp:624](../../src/Game/Content/Missions/MissionObjective.cpp#L624)): `nickname = <numeric id>`, `type = <n>, <values>`, `state = <n>`, `hidden = 0\|1`. | [MissionObjective.cpp:547](../../src/Game/Content/Missions/MissionObjective.cpp#L547) |

## `[RandomMission]`

Written by the random-mission controller (`DestroyMission`) and read by the Content player state; see [random-missions.md](random-missions.md#randommission-save-section).
