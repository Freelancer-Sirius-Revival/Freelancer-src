# Story progress and mission state in single-player saves

`Content.dll` saves story progress, active missions, random missions and player state in the `.fl` file. The multiplayer character file has only the section `[mPlayer]` of this page. All other sections occur in single-player saves. See [save files and initial world state](saves-and-initial-world.md) for the file format and the `[Player]`, `[Group]` and `[Time]` sections that the server and common code write, and [Saved games and character files](../architecture/saves-and-character-files.md) for the steps of a save and a load.

## File locations and loading order

The story, the active mission, the random mission and the player state each read the whole [save file](saves-and-initial-world.md) for their own sections. The order of these groups in the file does not matter. The order within a mission does, as noted below.

## `[StoryInfo]`

Written by `CStory::OnSave` and read by `CStory::OnLoad` ([Story.cpp](../../src/Game/Content/Missions/Story.cpp)).

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `ship_bought` | 0 | bool (`true`/`false`) | false | `true`: player has bought a ship in story stages 15 to 22 or has accepted Mission 7. The first purchase in these stages also sets the reputation with `[Story] ship_purchase_reputation_group`, if `[Story] ship_purchase_sets_reputation` is `true`. Both settings are in [decomp_extended.ini](decomp_extended.md). |
| `Mission` | 0: controller name<br>1: path (only `GenericMission`) | str | `No_Mission` | Story mission that is started on load: `Mission_01a`, `Mission_01b`, `Mission_02` to `Mission_13`, `GenericMission` or `No_Mission` (none). Put this key before `MissionNum`. For `GenericMission`, value 1 is the path of the mission script (see [missions.md](missions.md#file-locations-and-loading-order)). **Only value 0 is saved**, so a saved `GenericMission` loses its path (see [loading a custom mission](../architecture/mission-scripting.md#loading-a-custom-mission-from-a-save)). With an unknown name no mission starts. |
| `MissionNum` | 0: story stage number | int | 0 | Story stage, 0 to 42 (see [stage names](missions-support.md#story-stage-names)). On load, the story mission then receives the events `PLAYER_LOAD` and `MISSION_START`. It is saved only if a mission is active or the stage is not 0. |
| `delta_worth` | 0 | float | -1.0 | Net worth (cash plus assets) at which the next story mission starts. `-1`: none. |
| `debug` | 0 | bool | false | No effect. |

Written format: `[StoryInfo]`, `ship_bought = true|false`, then `Mission = <name>`, `MissionNum = <n>` and `delta_worth = <float>` when a mission is active or the stage is not 0, then `debug = 0|1`.

After missions 1 to 5, 7 and 8, `CStory` stores the player's net worth plus the mission's `[Story] next_mission_worth` gain in `delta_worth` and starts the next mission once the net worth reaches that value and no other mission is active. With a gain of 0 the next mission starts without waiting, also when a free-flight save is loaded. With a positive gain a loaded save keeps its saved target.

## `[Mission01aSave]`, `[Mission01bSave]`

Only these two story missions write a section of their own ([StoryMissions.cpp](../../src/Game/Content/Missions/StoryMissions.cpp)); the other missions rely on `[MissionState]`.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `MissionStateNum` | 0 | int | - | State of the mission: 0 failed, 1 succeeded, 2 no state, 3 start of `Mission_01a`, 4 start of `Mission_01b`. `[Mission01aSave]` is saved only after the player has entered `Li01_01_Base`. |

## `[mPlayer]`

The state of the player in Content ([ContentPlayerState.cpp](../../src/Game/Content/Core/ContentPlayerState.cpp) writes, [ContentPlayerStateLoad.cpp](../../src/Game/Content/Core/ContentPlayerStateLoad.cpp) reads).

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `locked_gate` | 0: gate id | uint | none | Gate or jump hole that is locked for this player. Repeatable. Value is the hash of its nickname, as a decimal number. |
| `vnpc` | 0..3 | uint | none | What the game remembers about an NPC in a base: base ID, NPC ID, number of talks, mission state. After the numbers follows a comment with the nickname of the base and the name of the NPC. |
| `rumor` | 0, 1 | uint | none | Rumour that the player has heard: rumour ID and count. |
| `can_dock` | 0 | bool | true | Player docking allowed (`Act_PlayerCanDock`). |
| `dock_exception` | 0: object id | uint | none | Object for which the opposite of `can_dock` applies. Repeatable. |
| `can_tl` | 0 | bool | true | Trade lanes allowed (`Act_PlayerCanTradelane`). |
| `tlr_exception` | 0, 1: ring ids | uint | none | Part of a trade lane for which the opposite of `can_tl` applies. The two values are the rings at its ends. Repeatable. |
| `ship_type_killed` | 0: ship type id, 1: count | uint, int | none | Kill statistic per ship archetype. Repeatable. |
| `rm_completed` / `rm_aborted` / `rm_failed` | 0: random-mission type (0..255), 1: count | uchar, int | none | Statistic of random missions per mission type. Repeatable. |
| `total_cash_earned` | 0 | float | 0 | Statistic: total cash earned. |
| `total_time_played` | 0 | float | 0 | Statistic: total time played in seconds. |
| `sys_visited` / `base_visited` / `holes_visited` | 0: id | uint | none | IDs of systems, bases and jump holes that the player has visited. Repeatable. Duplicates are ignored. |

The loader ignores other `[mPlayer]` keys. After loading, the player rank and "money needed for next rank" are recalculated from the toughness table ([missions-support.md](missions-support.md#ptoughini)).

## `[locked_gates]`

Written by `SaveContentGateLocks` and read by `LoadContentGateLocks` ([GateLocks.cpp](../../src/Game/Content/SpaceSupport/GateLocks.cpp)).

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `locked_gate` | 0: gate id | uint | none | Gate or jump hole that is locked for every player. Repeatable. Value is the hash of its nickname, as a decimal number. |
| `npc_locked_gate` | 0: gate id | uint | none | Gate or jump hole that is locked for NPCs of the background population. Repeatable. Value is the same kind of number as in `locked_gate`. |

The initial world uses the same section. A save contains it only when at least one lock exists. Locks that apply to one player are saved as `[mPlayer] locked_gate`.

## `[MissionState]` and the script's state

Written by `CMissionScript::SaveMissionState` and read by `LoadMissionState`, both in [MissionScript.cpp](../../src/Game/Content/Missions/MissionScript.cpp). The loader stops at the `[BStoryMissionDone]` header. All keys are in the one `[MissionState]` section.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `mission_accepted` | 0 | bool/int (`1`/`0` written) | - | `true`: player has accepted this mission. After loading, the player continues it. |
| `att_clamp` | 0 | bool (`true`/`false`) | - | `true`: ships of the random population do not attack the player and mission ships (`Act_RpopAttClamp`). |
| `tradelane_attacks` | 0 | bool | - | Trade lane attacks enabled. |
| `scan_clamp` | 0 | bool | - | `true`: patrols do not scan cargo. It is set when the player accepts the mission offer and cleared when the mission ends. |
| `gcs_clamp` | 0 | bool | - | `true`: no radio chatter of NPCs (`Act_GCSClamp`). |
| `random_pop` | 0 | bool | - | Random population enabled. |
| `hostile_clamp` | 0 | bool | - | `false`: no random encounters with factions that are hostile to the player. A script sets this with `Act_HostileClamp = true`. |
| `msn_offer` | 0: string id | int | - | Text ID of the mission offer. `0`: text of the script applies. |
| `msn_title` | 0: string id | int | - | Text ID of the mission title. `0`: text of the script applies. |
| `nnpath` | 0: travel string id, 1: target string id, 2,3,4: x,y,z, 5: object name, 6: system id | int, int, float, str, uint | - | Active navigation path of the player (`Act_NNPath`). It is saved only while it is active. Values 0 and 1: text IDs of the objectives, on the way and for the last part. Values 2 to 4: position. Value 5: label of the target object, may be empty. Value 6: system ID. On load all other objectives are hidden. |
| `rtc` | 0: script path, 1: repeatable | str (127), bool | - | RTC script that has not finished. Repeatable. Value 0: path. Value 1: script can repeat. After loading, each of these scripts starts from its beginning. They replace scripts that the mission itself starts. |
| `ambi_scene` | 0: path, 1: room id, 2: base id | str, uint, uint | - | Ambient scene started by `Act_AddAmbient`. |
| `friendly_fire_excused` | 0: object name | str (47) | - | Object that the player can attack without failing the mission (`Act_DisableFriendlyFire`). Repeatable. |
| `story_cue` | - | int | - | Always written as 0 and not read. |

Place `[NNObjective]` sections after `[MissionState]`. The loader clears the objective list and reads only objectives that follow this header. Use the [mission script format](missions.md#nnobjective) with numeric `nickname` and `state` values.

### `[TriggerSave]`

One section per active trigger. A save made by `Act_Save` has a single section with the trigger of that action. It contains no `rtc`, `ambi_scene`, `friendly_fire_excused` or condition state.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `trigger` | 0: trigger id (numeric `CreateID`) | uint | - | Active trigger. After loading, these triggers are active instead of the ones that the script starts with. The next line of the section is the saved state of its condition. |
| *condition state* | see [missions-conditions.md](missions-conditions.md) | | | Saved state of the condition, in one line: `Cnd_Timer = <elapsed>`, `Cnd_Destroyed = <count>`, `Cnd_DistShip = <timer>, <last distance squared>`, `Cnd_DistVec = ...`, `Cnd_DistVecLbl = <timer>`, `Cnd_LootAcquired = <count>`, `Cnd_ProjHit = <count>`, `Cnd_ProjHitShipToLbl = <count>`, `Cnd_TetherBroke = <accumulated seconds>, <last distance squared>`, `Cnd_NPCSystemEnter = <label>,<id>, ...`, `Cnd_NPCSystemExit = ...`. Other conditions save nothing. |

The [integer parser](parsers.md#parameters-and-getters) preserves the 32-bit pattern of decimal trigger IDs above `INT_MAX`.

## Mission object sections (ships, solars, vibes)

`CMissionObject::SaveMission` writes a snapshot of the active mission and `LoadMissionSave` recreates the respawn tables from it, both in [MissionObjectSave.cpp](../../src/Game/Content/Missions/MissionObjectSave.cpp). Each ship has a `[MsnShipSave]` section. An optional `[MetaBehavior]` or `[MObjective]` immediately before it preserves the original guide line or [directive lines](missions-objlist.md). Each group has a `[MsnWingSave]` section and each random encounter group has a `[MsnRandEncSave]` section.

| Section | Key / entry | Values | Type | Meaning |
|---|---|---|---|---|
| `[MsnShipSave]` | `nickname` | 0 | str (47) | Ship name. |
| | `npc` | 0: `[NPC]` id | uint | ID of the character record, as a number. |
| | `random_name`, `jumper`, `original_jump_flag` | 0 | bool (`0`/`1`) | `random_name`: ship has a random pilot name. `jumper`: ship follows the player through jump gates. `original_jump_flag`: value of `jumper` in the script. It is restored when the ship is destroyed. |
| | `label` | 0: label id | int | Hash of a label, one per line. Repeatable. |
| | `ol_priority` | 0 | int | Priority of its directives. |
| | `hit_pts` | 0 | int | Current hit points. |
| | `radius` | 0 | float | Ship radius. |
| `[MsnWingSave]` | `nickname` | 0 | str | Group name; takes the `[MsnShipSave]` sections that precede it. |
| | `position` | 0,1,2 | float | Position. It is saved only without `arrival_obj`. |
| | `orientation` | 0..8 | float | Orientation as a 3x3 rotation matrix, row by row. |
| | `arrival_obj` | 0 | uint | Jump gate through which the ship arrives. It is saved instead of a position for ships that still have to follow the player into the system. |
| | `formation` | 0 | uint | Formation ID, as a hash. |
| | `ship` | 0 | str | No effect: one line per ship is saved, but the game does not read it. |
| `[MsnRandEncSave]` | `rand_enc_owner` | 0 | uint | ID of the `[MsnRandEnc]` that the group belongs to. |
| | `position`, `orientation`, `ol_priority`, `hit_pts` | as above | | Placement of the leader. |
| | `num_ships` | 0 | int | Number of ships in the group. |
| | `ship_type` | 0...: class ids, then `END` | uint | Up to 32 ship class IDs per line. Reading stops at the first value that is exactly `END`. One line per choice. |
| | `names` | 0...: names, then `END` | str (47) | Up to 32 ship names. List ends with `END`. |
| `[MsnSolarSave]` | `solar_name` | 0 | str (47) | Spawned `[MsnSolar]` that is created again on load. Repeatable. |
| `[MarkObj]` | `name` | 0 | str (47) | Object marked by `Act_MarkObj`. Repeatable. |
| `[Invulnerables]` | `invulnerable` | 0: name, 1: largest part of the hull that the object can lose, 2: players can damage it | str, float, bool | Object made invulnerable by `Act_Invulnerable`. Repeatable. |
| `[Decloaked]` | `decloaked` | 0 | str (47) | Decloaked object, saved as `decloaked= name`. |
| `[MsnVibeInfo]` | `vibe` | 0: name A or `empty`, 1: name B or `empty`, 2: rep A, 3: rep B, 4: attitude | str, str, int, int, float | Attitude between two parties. Values 0 and 1: objects. `empty`: the party is a reputation group, given in value 2 or 3. Value 4: attitude. |
| `[RandomEncounter]` | `nickname`, `enabled` (bool, NPC count), `encounter_type` and the encounter parameter keys | | | Random encounter. Saved are `nickname = <name>`, `enabled = <0\|1>, <count>` and its [encounter parameters](ai-and-encounters.md). On load, `enabled` applies to every `[MsnRandEnc]` with this nickname, except `RandomMission`. Only for `RandomMission` a new encounter is created, from `encounter_type`: `TL_Attack` or `SP_Attack`, with exactly this case. Other types are ignored and logged. |
| `[NNObjective]` | as in mission scripts | | | Objectives of the player: `nickname = <numeric id>`, `type = <n>, <values>`, `state = <n>`, `hidden = 0\|1`. |

## `[RandomMission]`

Written by the random-mission controller (`DestroyMission`). On load `CContentPlayerState::Load` selects the loader by `type`; see [random missions](random-missions.md#randommission-save-section).
