# Story progress and mission state in single-player saves

`Content.dll` saves story progress, active missions, random missions and player state in the `.fl` file. The multiplayer character file has only the section `[mPlayer]` of this page. All other sections occur in single-player saves. See [save files and initial world state](saves-and-initial-world.md) for the file format and the `[Player]`, `[Group]` and `[Time]` sections that the server and common code write, and [Saved games and character files](../architecture/saves-and-character-files.md) for the steps of a save and a load.

## File locations and loading order

The story, the active mission, the random mission and the player state each read the whole [save file](saves-and-initial-world.md) for their own sections. The order of these groups in the file does not matter. The order within a mission does, as noted below.

## `[StoryInfo]`

Written by `CStory::OnSave` and read by `CStory::OnLoad` ([Story.cpp](../../src/Game/Content/Missions/Story.cpp)).

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `ship_bought` | 0 | bool (`true`/`false`) | false | Set when the player buys a ship in story stages 15 to 22 or accepts Mission 7. Settings named `[Story]` on this page are in [decomp_extended.ini](decomp_extended.md). The first such purchase sets the reputation with `[Story] ship_purchase_reputation_group` when `[Story] ship_purchase_sets_reputation` is true. |
| `Mission` | 0: controller name<br>1: path (only `GenericMission`) | str | `No_Mission` | Name of the story mission controller to create on load; put this key before `MissionNum`: `Mission_01a`, `Mission_01b`, `Mission_02` .. `Mission_13`, `GenericMission`, or `No_Mission` (no mission). For `GenericMission` value 1 is the mission script path (see [missions.md](missions.md#file-locations-and-loading-order)). **The writer emits only value 0**, so a saved `GenericMission` loses its path (see [loading a custom mission](../architecture/mission-scripting.md#loading-a-custom-mission-from-a-save)). An unknown name leaves the mission without a controller. |
| `MissionNum` | 0: story stage number | int | 0 | Current story stage (0..42; see [stage names](missions-support.md#story-stage-names)). Reading this key sends `PLAYER_LOAD` and `MISSION_START` to the story mission. Written only if a mission is active or the stage is not 0. |
| `delta_worth` | 0 | float | -1.0 | Absolute net worth target (cash plus assets) for the next story mission (`-1` = none). |
| `debug` | 0 | bool | false | No effect. |

Written format: `[StoryInfo]`, `ship_bought = true|false`, then `Mission = <name>`, `MissionNum = <n>` and `delta_worth = <float>` when a mission is active or the stage is not 0, then `debug = 0|1`.

After missions 1 to 5, 7 and 8, `CStory` stores the player's net worth plus the mission's `[Story] next_mission_worth` gain in `delta_worth` and starts the next mission once the net worth reaches that value and no other mission is active. With a gain of 0 the next mission starts without waiting, also when a free-flight save is loaded. With a positive gain a loaded save keeps its saved target.

## `[Mission01aSave]`, `[Mission01bSave]`

Only these two story missions write a section of their own ([StoryMissions.cpp](../../src/Game/Content/Missions/StoryMissions.cpp)); the other missions rely on `[MissionState]`.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `MissionStateNum` | 0 | int | - | The mission's state: 0 = failed, 1 = succeeded, 2 = no state, 3 = start of `Mission_01a`, 4 = start of `Mission_01b`. `[Mission01aSave]` is written only after the player has entered `Li01_01_Base`. |

## `[mPlayer]`

The state of the player in Content ([ContentPlayerState.cpp](../../src/Game/Content/Core/ContentPlayerState.cpp) writes, [ContentPlayerStateLoad.cpp](../../src/Game/Content/Core/ContentPlayerStateLoad.cpp) reads).

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `locked_gate` | 0: gate id | uint | none | Registers a gate lock for this player (repeatable). |
| `vnpc` | 0..3 | uint | none | A virtual NPC record `base id, npc id, talk count, mission state` (read as four unsigned numbers; the writer appends `; <base nickname>, <npc name>` as a comment after the numbers). |
| `rumor` | 0, 1 | uint | none | A rumor the player has heard: rumor id and count. |
| `can_dock` | 0 | bool | true | Player docking allowed (`Act_PlayerCanDock`). |
| `dock_exception` | 0: object id | uint | none | Exception to `can_dock` (repeatable). |
| `can_tl` | 0 | bool | true | Trade lanes allowed (`Act_PlayerCanTradelane`). |
| `tlr_exception` | 0, 1: ring ids | uint | none | Exception pair (repeatable). |
| `ship_type_killed` | 0: ship type id, 1: count | uint, int | none | Kill statistic per ship archetype (repeatable). |
| `rm_completed` / `rm_aborted` / `rm_failed` | 0: random-mission type (0..255), 1: count | uchar, int | none | Random-mission statistics per mission type (repeatable). |
| `total_cash_earned` | 0 | float | 0 | Statistic. |
| `total_time_played` | 0 | float | 0 | Statistic (seconds). |
| `sys_visited` / `base_visited` / `holes_visited` | 0: id | uint | none | Visited system / base / jump hole ids; duplicates are ignored (repeatable). |

The loader ignores other `[mPlayer]` keys. After loading, the player rank and "money needed for next rank" are recalculated from the toughness table ([missions-support.md](missions-support.md#ptoughini)).

## `[locked_gates]`

Written by `SaveContentGateLocks` and read by `LoadContentGateLocks` ([GateLocks.cpp](../../src/Game/Content/SpaceSupport/GateLocks.cpp)).

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `locked_gate` | 0: gate id | uint | none | Gate or jump hole locked for every player (repeatable). The value is the hash of its nickname as a decimal number. |
| `npc_locked_gate` | 0: gate id | uint | none | Gate or jump hole locked for the NPCs of the background population (repeatable). |

The initial world uses the same section. A save contains it only when at least one lock exists. Locks that apply to one player are saved as `[mPlayer] locked_gate`.

## `[MissionState]` and the script's state

Written by `CMissionScript::SaveMissionState` and read by `LoadMissionState`, both in [MissionScript.cpp](../../src/Game/Content/Missions/MissionScript.cpp). The loader stops at the `[BStoryMissionDone]` header. All keys are in the one `[MissionState]` section.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `mission_accepted` | 0 | bool/int (`1`/`0` written) | - | Marks the player's active mission. On load, `true` rejoins the mission as a group and notifies the story controller. |
| `att_clamp` | 0 | bool (`true`/`false`) | - | Random-population attack clamp. |
| `tradelane_attacks` | 0 | bool | - | Trade lane attacks enabled. |
| `scan_clamp` | 0 | bool | - | Scan clamp: while set, patrol cargo-scan routes pick no scan target (`CCargoScanRoute::FindScanTarget`). Set when the player accepts the mission offer and cleared when the mission ends. |
| `gcs_clamp` | 0 | bool | - | GCS clamp. |
| `random_pop` | 0 | bool | - | Random population enabled. |
| `hostile_clamp` | 0 | bool | - | `false` while `Act_HostileClamp = true` is in effect. |
| `msn_offer` | 0: string id | int | - | Mission offer text id; applied only when non-zero. |
| `msn_title` | 0: string id | int | - | Mission title text id; applied only when non-zero. |
| `nnpath` | 0: travel string id, 1: target string id, 2,3,4: x,y,z, 5: object name, 6: system id | int, int, float, str, uint | - | The active NN path (`Act_NNPath`); written only while active. Hides all objectives when read. Value 5 is applied when non-empty. |
| `rtc` | 0: script path, 1: repeatable | str (127), bool | - | One line per unfinished RTC script. On load the first `rtc` line releases any scripts the mission constructor started. The loader then queues each saved script from the beginning with its repeatable flag. |
| `ambi_scene` | 0: path, 1: room id, 2: base id | str, uint, uint | - | An ambient scene started by `Act_AddAmbient`. |
| `friendly_fire_excused` | 0: object name | str (47) | - | A name from `Act_DisableFriendlyFire` (repeatable). |
| `story_cue` | - | int | - | Always written as 0 and not read. |

Place `[NNObjective]` sections after `[MissionState]`. The loader clears the objective list and reads only objectives that follow this header. Use the [mission script format](missions.md#nnobjective) with numeric `nickname` and `state` values.

### `[TriggerSave]`

One section per active trigger. A save made by `Act_Save` has a single section with the trigger of that action. It contains no `rtc`, `ambi_scene`, `friendly_fire_excused` or condition state.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `trigger` | 0: trigger id (numeric `CreateID`) | uint | - | The first `trigger` line clears the triggers active at script startup. After loading, the game activates each saved trigger. Its condition's `Load` function reads the remaining lines in the section. |
| *condition state* | see [missions-conditions.md](missions-conditions.md) | | | One line written by the active condition: `Cnd_Timer = <elapsed>`, `Cnd_Destroyed = <count>`, `Cnd_DistShip = <timer>, <last distance squared>`, `Cnd_DistVec = ...`, `Cnd_DistVecLbl = <timer>`, `Cnd_LootAcquired = <count>`, `Cnd_ProjHit = <count>`, `Cnd_ProjHitShipToLbl = <count>`, `Cnd_TetherBroke = <accumulated seconds>, <last distance squared>`, `Cnd_NPCSystemEnter = <label>,<id>, ...`, `Cnd_NPCSystemExit = ...`. Conditions not listed write nothing. |

The [integer parser](parsers.md#parameters-and-getters) preserves the 32-bit pattern of decimal trigger IDs above `INT_MAX`.

## Mission object sections (ships, solars, vibes)

`CMissionObject::SaveMission` writes a snapshot of the active mission and `LoadMissionSave` recreates the respawn tables from it, both in [MissionObjectSave.cpp](../../src/Game/Content/Missions/MissionObjectSave.cpp). Each ship has a `[MsnShipSave]` section. An optional `[MetaBehavior]` or `[MObjective]` immediately before it preserves the original guide line or [directive lines](missions-objlist.md). Each group has a `[MsnWingSave]` section and each random encounter group has a `[MsnRandEncSave]` section.

| Section | Key / entry | Values | Type | Meaning |
|---|---|---|---|---|
| `[MsnShipSave]` | `nickname` | 0 | str (47) | Ship name. |
| | `npc` | 0: `[NPC]` id | uint | Character record id (numeric hash). |
| | `random_name`, `jumper`, `original_jump_flag` | 0 | bool (`0`/`1`) | Flags. |
| | `label` | 0: label id | int | One label hash per line (repeatable). |
| | `ol_priority` | 0 | int | Directive priority. |
| | `hit_pts` | 0 | int | Current hit points. |
| | `radius` | 0 | float | Ship radius. |
| `[MsnWingSave]` | `nickname` | 0 | str | Group name; takes the `[MsnShipSave]` sections that precede it. |
| | `position` | 0,1,2 | float | Position (written when no arrival object). |
| | `orientation` | 0..8 | float | 3x3 rotation matrix, row-major. |
| | `arrival_obj` | 0 | uint | Arrival object id (written instead of position for jumpers still outside). |
| | `formation` | 0 | uint | Formation id hash. |
| | `ship` | 0 | str | Written (one per ship) but **not read** by the loader. |
| `[MsnRandEncSave]` | `rand_enc_owner` | 0 | uint | Owning `[MsnRandEnc]` id. |
| | `position`, `orientation`, `ol_priority`, `hit_pts` | as above | | Leader placement. |
| | `num_ships` | 0 | int | Ship count in the group. |
| | `ship_type` | 0...: class ids, then `END` | uint | Up to 32 ship class ids per line; reading stops at the first value that is exactly `END`. One line per choice. |
| | `names` | 0...: names, then `END` | str (47) | Up to 32 ship names, terminated by `END`. |
| `[MsnSolarSave]` | `solar_name` | 0 | str (47) | A spawned `[MsnSolar]` to respawn (repeatable). |
| `[MarkObj]` | `name` | 0 | str (47) | An object marked by `Act_MarkObj` (repeatable). |
| `[Invulnerables]` | `invulnerable` | 0: name, 1: largest part of the hull that the object can lose, 2: players can damage it | str, float, bool | An object made invulnerable by `Act_Invulnerable` (repeatable). |
| `[Decloaked]` | `decloaked` | 0 | str (47) | A decloaked object name (written as `decloaked= name`). |
| `[MsnVibeInfo]` | `vibe` | 0: name A or `empty`, 1: name B or `empty`, 2: rep A, 3: rep B, 4: attitude | str, str, int, int, float | One attitude relation between two parties; `empty` means the party is a reputation group (rep A / rep B) instead of an object. |
| `[RandomEncounter]` | `nickname`, `enabled` (bool, NPC count), `encounter_type` and the encounter parameter keys | | | `SaveRandEncs` writes `nickname = <name>`, `enabled = <0\|1>, <count>` and the [encounter parameters](ai-and-encounters.md). `LoadRandEncsSave` applies `enabled` to all matching `[MsnRandEnc]` entries except `RandomMission`. Only `RandomMission` creates a new encounter from `encounter_type` (`TL_Attack` or `SP_Attack`, case-sensitive). The loader warns and skips other type values. |
| `[NNObjective]` | as in mission scripts | | | Objectives, written by `SaveNNObjectives` at the end of `SaveMission` ([MissionObjective.cpp](../../src/Game/Content/Missions/MissionObjective.cpp)): `nickname = <numeric id>`, `type = <n>, <values>`, `state = <n>`, `hidden = 0\|1`. |

## `[RandomMission]`

Written by the random-mission controller (`DestroyMission`). On load `CContentPlayerState::Load` selects the loader by `type`; see [random missions](random-missions.md#randommission-save-section).
