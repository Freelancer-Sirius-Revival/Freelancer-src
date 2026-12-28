# Mission script files (Content.dll)

`Content.dll` loads an INI script when a story mission or `GenericMission` starts. `[Mission]` sets the title, offer and reward. Other sections define characters, ships, solar objects, loot, objectives and dialogue. Each `[Trigger]` combines one condition with the actions to run when it becomes true.

Where the code checks a value, the tables list the accepted ones. See [related files](#related-files) for individual trigger conditions (`Cnd_*`), actions (`Act_*`) and NPC orders (`[ObjList]`).

## File locations and loading order

* Story missions have hard-coded paths ([StoryMissions.cpp](../../src/Game/Content/Missions/StoryMissions.cpp)):

  | Mission controller | Path (relative to Data) |
  |---|---|
  | `Mission_01a` | `Missions\M01a\m01a.ini` |
  | `Mission_01b` | `Missions\M01b\m01b.ini` |
  | `Mission_02` ... `Mission_13` | `Missions\M02\m02.ini` ... `Missions\M13\m13.ini` |
  | `GenericMission` | taken from the save game: the second value of `Mission = GenericMission, <path>` in `[StoryInfo]` ([Story.cpp](../../src/Game/Content/Missions/Story.cpp)); the path is passed through unchanged and is not validated |

* RTC scripts (`Act_AddRTC` targets, `missions\m01a\M001a_s006x_Li01_02_nrml.ini`, `missions\m01a\rtc_success.ini`) are a different file type, see [missions-support.md](missions-support.md#rtc-scripts-characterencounter-files).

See [Loading a custom mission from a save](../architecture/mission-scripting.md#loading-a-custom-mission-from-a-save) for a working `GenericMission` example and [Campaign order in Content.dll](../architecture/mission-scripting.md#campaign-order-in-contentdll) for the code that defines the chapters.

## Conventions used in the tables

* **Index** `0`, `1`, ... is the position of the comma-separated value on the line. `empty(i)` means `IsValueEmpty(i)` (value absent or blank).
* See [common types](parsers.md#conventions-used-in-the-other-pages) for `int`, `float`, `bool`, `str` and `id`. `nick` is the same hash as `id`, made with `pub::GetNicknameID`, typically for objects defined elsewhere.
* An **object name** selects one object. The game looks for `Player`, a ship nickname and a `[MsnFormation]` nickname (which selects the leader of the formation), all in any case, then for a `[MsnLoot]` or `[MsnSolar]` nickname (exact case), then for an object with that nickname in the system files. `label =` entries are not searched.
* A **label** selects every spawned object of the mission that has this label. Each object has its own nickname and its `label =` entries as labels. Give several records the same label to apply group actions and conditions to every member.
* `str (47)` means that the game stores at most 47 characters of the value and cuts off the rest.

## Load order inside a mission file

`CMissionScript::LoadMission` ([MissionScript.cpp](../../src/Game/Content/Missions/MissionScript.cpp)) first calls the base `CMissionObject::LoadMission` ([MissionObjectLoad.cpp](../../src/Game/Content/Missions/MissionObjectLoad.cpp)), which processes the first-pass sections in file order. The script loader then rewinds to read `[Trigger]`, `[NPC]` and `[Dialog]` (to register costumes). Both passes skip unknown headers without a message.

| Header | Pass | Meaning | Section |
|---|---|---|---|
| `[Mission]` | 1 | title/offer text ids, reward, NPC ship archetype file | [below](#mission) |
| `[MsnLoot]` | 1 | a loot crate the mission can spawn | [below](#msnloot) |
| `[MsnSolar]` | 1 | a mission solar object | [below](#msnsolar) |
| `[MsnShip]`, `[MsnFormation]` | 1 | a mission ship or formation | [below](#msnship--msnformation) |
| `[MsnRandEnc]` | 1 | a random attack encounter owned by the mission | [below](#msnrandenc) |
| `[ObjList]` | 1 | a named list of AI directives | [missions-objlist.md](missions-objlist.md) |
| `[MetaBehavior]` | 1 | a named list of guide behaviours | [below](#metabehavior) |
| `[Dialog]` | 1, 2 | scripted comm dialog | [below](#dialog) |
| `[NNObjective]` | 1 | a navigation-network (NN) objective text entry | [below](#nnobjective) |
| `[NPC]` | 2 | mission NPC character record | [below](#npc) |
| `[Trigger]` | 2 | one trigger | [below](#trigger) |

Sections of the **save game** that these classes also read/write (`[MissionState]`, `[TriggerSave]`, `[MsnShipSave]`, ...) are in [missions-saves.md](missions-saves.md).

## `[Mission]`

Read by `LoadMissionHeaderValues` ([MissionObjectLoad.cpp](../../src/Game/Content/Missions/MissionObjectLoad.cpp)). May appear several times; each occurrence updates the same mission object.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `mission_title` | 0: string-table id | int | none (text unset) | Title of the mission. Unknown id is not reported. |
| `mission_offer` | 0: string-table id | int | none | Text of the mission offer. |
| `reward` | 0: money | int | 0 | Reward in credits. Group shares it when the mission succeeds. |
| `npc_ship_file` | 0: path relative to Data | str | none | File with additional `[NPCShipArch]` records for this mission, in the format of `missions\npcships.ini` (see [ai-and-encounters.md](ai-and-encounters.md)). If the file cannot be opened, no records are loaded and nothing is logged. |

## `[NPC]`

Mission character record (name, appearance, voice, ship archetype). Read by `LoadMsnNpc` ([NpcArchetypes.cpp](../../src/Game/Content/NPCs/NpcArchetypes.cpp)) from pass 2; a record is stored under the id of its `nickname` (unique insert: a repeated nickname keeps the first record). The same keys without `space_costume`/`npc_ship_arch` are used by `missions\specific_npc.ini` (see [missions-support.md](missions-support.md#specific_npcini)).

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `nickname` | 0: name | id | 0 | Name of the character. `[MsnShip] npc =` refers to it. |
| `space_costume` | 0: head part, 1: body part, 2...: accessories | str | zeros | Costume of the character in comm window: head, body and up to 8 accessories. |
| `voice` | 0: voice nickname | str | 0 | Voice of the character. Names can have up to 79 characters. |
| `npc_ship_arch` | 0: `[NPCShipArch]` nickname | id | cleared | Ship and pilot of the character: record of `npcships.ini` or of the mission's `npc_ship_file`. |
| `affiliation` | 0: faction nickname | str | `0xFFFFFFFF` | Faction of the character. Without a faction that has `[FactionProps]`, ships of this character are not created. |
| `individual_name` | 0: string-table id | int | 0 | String id of the character's name. |

## `[MsnLoot]`

One loot crate definition. Each header adds a record; keys are applied to the newest record by `LoadMissionLootValues` ([MissionObjectLoad.cpp](../../src/Game/Content/Missions/MissionObjectLoad.cpp)). Spawned by `Act_SpawnLoot`.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `nickname` | 0: name | str (47 chars) | empty | Name of the loot. It also counts as a label. |
| `archetype` | 0: equipment nickname | str | 0 | Equipment or commodity inside the crate. |
| `string_id` | 0: id | int | 0 | String id of the crate's name. |
| `position` | 0,1,2: x,y,z | float | 0,0,0 | World position. |
| `rel_pos_obj` | 0: object name | str (47) | empty | Object from which the crate has the distance `rel_pos_offset`. `position` is then not used, even if this key has an empty value. |
| `rel_pos_offset` | 0,1,2: x,y,z | float | 0,0,0 | Distance (x, y, z) from `rel_pos_obj`. |
| `orientation` | 0..3: W,X,Y,Z quaternion | float | identity | Rotation of the crate as a quaternion. `0, 0, 0, 0` logs an error and gives no rotation. |
| `velocity` | 0,1,2 | float | 0 | Speed of the crate when it is created. |
| `angular_velocity` | 0,1,2 | float | 0 | Rotation speed of the crate when it is created. |
| `equip_amount` | 0: count | int | 0 | Number of units in the crate. |
| `health` | 0: scale | float | 0 | Hit points of the crate as a share of the maximum: `1` = undamaged. |
| `label` | 0: label | id | none | Additional name for conditions and actions that accept labels. Repeatable. |
| `can_jettison` | 0 | bool | record flag "cannot jettison" = 0 (that is, can be jettisoned) | `false`: player cannot jettison this loot. |

## `[MsnSolar]`

A solar object the mission places in space. Parsed by `LoadMissionSolarValues` ([MissionObjectLoad.cpp](../../src/Game/Content/Missions/MissionObjectLoad.cpp)); spawned by `Act_SpawnSolar` or at mission start.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `nickname` | 0: name | str (47) | empty | Name of the solar. It also counts as a label. |
| `position` | 0,1,2 | float | 0,0,0 | Position of the solar in the system. |
| `orientation` | 0..3: W,X,Y,Z | float | identity | Rotation of the solar as a quaternion. |
| `faction` | 0: faction nickname | str | `0xFFFFFFFF` | Faction of the solar. |
| `string_id` | 0: id | int | none | String id of the solar's name. |
| `pilot` | 0: pilot personality nickname | id | not set | Pilot of the solar: nickname from `pilots_population.ini` or `pilots_story.ini` (see [ai-and-encounters.md](ai-and-encounters.md)). With an unknown name the solar has no pilot. |
| `archetype` | 0: solar archetype nickname | nick | 0 | Solar archetype. |
| `loadout` | 0: loadout nickname | str | 0 | Loadout of the solar. |
| `system` | 0: system nickname | str | 0 | System in which the solar is created. |
| `base` | 0: base nickname | str | 0 | Base that ships enter when they dock at this solar. |
| `voice` | 0: voice nickname | str | 0 | Voice of the solar in comm messages. |
| `radius` | 0 | float | 150.0 | Free space that the solar needs when it is created, as a radius in metres. If another object is inside this radius, the solar is created at the nearest free place that the game finds. `0`: this is not checked. |
| `label` | 0: label | id | none | Additional name for conditions and actions that accept labels. Repeatable. |
| `costume` | 0: head, 1: body, 2...: accessories | str | zeros | Costume of the solar's character in comm window, written like `[NPC] space_costume`. |
| `visit` | 0 | str | 0 | `unknowable`: player never discovers this solar (visit flag `0x80`). Case-insensitive. Any other word is ignored. |

## `[MsnShip]` / `[MsnFormation]`

Both headers use the same parser (`LoadMissionShipValues`, [MissionObjectLoad.cpp](../../src/Game/Content/Missions/MissionObjectLoad.cpp)). Each section creates a group with a template ship in its last slot. Ship settings apply to that template.

**Put all ship settings before `formation =` or `ship =`.** Either key removes the template and turns the group into a formation or a set of references to existing ships. A ship setting after either key is left out with an error line. A group whose `ship` lines name no known ship is also left out with an error line.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `nickname` | 0: name | str (47) | empty | Name of the group and of its ship. It also counts as a label. |
| `npc` | 0: `[NPC]` nickname | id | cleared | `[NPC]` record of the pilot. It sets name, faction, voice, costume and ship. |
| `random_name` | 0 | bool | false | `true`: pilot has a random name. |
| `label` | 0: label | id | none | Additional name for conditions and actions that accept labels. Repeatable. |
| `init_objectives` | 0: `[ObjList]` nickname | id | none | [`[ObjList]`](missions-objlist.md) that the ship follows after it is created. It is ignored if `init_metabehavior` comes before it. |
| `init_metabehavior` | 0: `[MetaBehavior]` nickname | id | none | `[MetaBehavior]` that the ship follows after it is created. It is ignored if `init_objectives` comes before it. |
| `jumper` | 0 | bool | false | `true`: ship follows the player through jump gates and jump holes. |
| `cargo` | 0: good nickname, 1: count | str, float | none | Cargo of the ship: `[0]` good, `[1]` number of units (a fraction is cut off). Repeatable. A line with an unknown good is ignored. |
| `hit_points` | 0 | int | -1 (use archetype) | Hit points of the ship when it is created and when it is created again after a load or respawn. |
| `radius` | 0 | float | 7.0 | Free space that the ship needs when it is created, as a radius in metres. It works like `[MsnSolar] radius`. |
| `system` | 0: system nickname | str | not set | System in which the ships are created. Unknown system is ignored. |
| `position` | 0,1,2 | float | 0,0,0 | Position at which the group is created. |
| `rel_pos` | 0: heading (degrees), 1: `Player`, ship or formation name, 2: range (optional) | float, str (47), float | heading 0, range 2500.0 | Creates the group near another ship instead of at `position`: `[0]` direction in degrees, `[1]` `Player` or a ship of the mission, `[2]` distance in metres. If this ship does not exist, the origin of the system is used instead. |
| `orientation` | 0..3: W,X,Y,Z | float | identity | Rotation of the group when it is created, as a quaternion. |
| `arrival_obj` | 0: solar object nickname, 1: dock port index (optional) | str (47), int | empty / -1 | Ships launch from this object: `[0]` solar, `[1]` its dock port. Ships named before this line then need no free space (`radius` is 0). |
| `formation` | 0: formation nickname | id | `CreateID("transport_liberty")` | Formation from `formations.ini` (see [ai-and-encounters.md](ai-and-encounters.md)). After this key the group has only ships from `ship` lines. Keys of a single ship, such as `npc` or `cargo`, have no effect in this section. |
| `ship` | 0: nickname of an earlier `[MsnShip]` group | str (47) | none | Adds the ship of an earlier `[MsnShip]` to this formation. This `[MsnShip]` **no longer exists as a group of its own**. An unknown name is ignored. After this key, keys of a single ship have no effect in this section. |

## `[MsnRandEnc]`

A random trade lane/space attack encounter owned by the mission. Keys read by `CMissionObject::LoadMission` ([MissionObjectLoad.cpp](../../src/Game/Content/Missions/MissionObjectLoad.cpp)).

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `nickname` | 0: name | str (31), id | empty | Name for `Act_EnableEnc` and `Act_DisableEnc`. Saves use it too. |
| `encounter_type` | 0: type | str | none | Kind of encounter: `TL_Attack` (attack on a trade lane) or `SP_Attack` (attack in space), case-insensitive. All following keys are [encounter parameters](ai-and-encounters.md). **Write `nickname` before `encounter_type`.** A section without a valid `encounter_type` is ignored and logged. |

## `[NNObjective]`

One entry of the "navigation network" objective list shown in the mission journal. Read by `LoadNNObjective` ([MissionObjective.cpp](../../src/Game/Content/Missions/MissionObjective.cpp)); the same function loads these sections from the save game. A section without a valid `type` line is dropped.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `nickname` | 0: name or number | id | cleared | Name of the objective for `Act_SetNNObj`, `Act_SetNNState` and `Act_SetNNHidden`. Names must not start with a number, because the game then uses this number as id. Saves do this. |
| `type` | 0: type; 1...: type-specific | see below | none | Kind of objective: `navmarker` (2), `base` (1), `ids` (3) or `rep_inst` (4), case-insensitive. Values after it depend on the kind. Numbers work too. 5 to 8 exist only as numbers and are written by saves. Line with any other word or number is ignored. |
| `state` | 0 | int or word | 0 (see note) | `ACTIVE`: objective is shown. `HIDDEN`: objective is hidden. Numbers are sent to the client as state, as in saves. Any other word counts as state 10 (the state of `ACTIVE` and `HIDDEN`) and does not change `hidden`. Without this key the state is 0. |
| `hidden` | 0 | bool | false | `true`: objective is hidden. |

Type-specific values (value 0 is the type itself):

| `type` | Name | Values |
|---|---|---|
| 1 | `base` | 1: base nickname or number (number if it starts with a digit or `-`; else `pub::GetBaseID`), 2: string-table id |
| 2 | `navmarker` | 1: system nickname or number, 2: string id, 3: string id of the marker's name, inserted in the text of value 2, 4,5,6: x,y,z (float) |
| 3 | `ids` | 1: string id |
| 4 | `rep_inst` | 1: system, 2: string id, 3: string id of the marker's name, 4,5,6: x,y,z, 7: object name (47 chars) |
| 5, 6 | (unnamed) | 1: string id, 2: system id (number), 3: rep instance (int), 4: string id of the marker's name, 5: system id of the marker, 6,7,8: z,y,x (float). |
| 7, 8 | (unnamed) | no values are parsed |

Positions in types 2 and 4 are `x = value 4`, `y = value 5`, `z = value 6`.

## `[Dialog]`

Scripted comm conversation, started by `Act_StartDialog`. Read by `MissionDialog::Load` ([MissionDialogs.cpp](../../src/Game/Content/Missions/MissionDialogs.cpp)). The **first** value line of the section is read unconditionally and must be `nickname`; otherwise the whole section is skipped ([MissionObjectLoad.cpp](../../src/Game/Content/Missions/MissionObjectLoad.cpp)). A repeated dialog nickname keeps the first dialog.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `nickname` | 0: name | id | n/a | Name of the dialog for `Act_StartDialog`. It must be the first line. |
| `system` | 0: system nickname | str | none | Dialog starts only while the player is in this system. Without this key it never starts. |
| `line` | 0: speaker, 1: target, 2: comm text nickname | str, str, nick | n/a | One spoken line: speaker, target and text. Speaker and target are `Player` (exact case), an NPC ship in this system or a space object, given by nickname. Labels do not work. If the speaker or the target of the first line does not exist, the dialog does not start. |

The first line plays when the dialog starts. Each other line plays after the line before it in the file, with a pause of 0.5 seconds (1 second after the first line if its target is a player).

A new dialog removes the waiting lines of its speakers from earlier dialogs. Removed lines are not spoken. When the line before a removed line ends, the removed line counts as finished for `Cnd_CommComplete` within about a second, and the lines after it in its dialog follow in the same way ([CB-290](../retail_bugs_fixed.md#cb-290)). A line that the new dialog has too is spoken only there.

## `[MetaBehavior]`

A named list of guide behaviours. A section without `MB_GotoGuide` or `MB_DockGuide` is left out with an error line. `[MsnShip] init_metabehavior` and `Act_GiveMB` assign the first guide of the list to an NPC. Read by `LoadMetaBehavior` ([Guides.cpp](../../src/Game/Content/Guides/Guides.cpp)).

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `nickname` | 0: name | id | `CreateID("")` | Name of the list. If a name occurs twice, the first list counts. |
| `system` | - | - | - | No effect. |
| `MB_GotoGuide` | see below | | | Ship flies to a position or an object (goto guide). |
| `MB_DockGuide` | see below | | | Ship docks (dock guide). |

`MB_GotoGuide`:

| Index | Type | Default | Meaning |
|---|---|---|---|
| 0 | str (47) | empty | Target object name. |
| 1,2,3 | float | 0 | First position x,y,z. |
| 4,5,6 | float | 0 | Destination x,y,z. |
| 7 | int | 0 | Range. The fraction is cut off. |
| 8 | bool | true | Optional. `StartFollowing` of the guide directive, as value 13 of [`Guide`](missions-objlist.md#directives). |
| 9 | str | priority 0 | Optional. `NORMAL` -> priority 1, `ALWAYS_EXECUTE` -> priority 0, anything else leaves priority 0. |

`MB_DockGuide`:

| Index | Type | Meaning |
|---|---|---|
| 0 | str (47) | Target object name. |
| 1,2,3 | float | First position x,y,z. |
| 4 | nick | Dock target nickname (`pub::GetNicknameID`). |
| 5 | float | Range. |

## `[Trigger]`

Use a separate `[Trigger]` section for each trigger and put `nickname` first. The section is read by `CMissionScript::LoadTriggerSection` and `Trigger::Load` ([MissionScript.cpp](../../src/Game/Content/Missions/MissionScript.cpp)). Keys before the first `nickname` and additional `nickname` lines have no effect. If another section already defines that nickname, the loader skips the whole section.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `nickname` | 0: name | id | n/a | Name of the trigger for `Act_ActTrig`, `Act_DeactTrig`, `Cnd_WatchTrigger` and `Act_Save`. |
| `InitState` | 0 | str | `INACTIVE` | `ACTIVE`: trigger waits for its condition from mission start. `INACTIVE`: another trigger must activate it first. `COMPLETE`: trigger counts as already finished. Case-insensitive. Any other word counts as `INACTIVE`. |
| `repeatable` | 0 | bool | false | `true`: trigger can fire again after it has fired. |
| `system` | - | - | - | Has no effect. |
| `Cnd_*` | per condition | | | Condition that must be true before the actions run. **Use exactly one.** A second `Cnd_*` replaces the first and logs a warning. Without a condition the trigger is ignored, and an error is logged. This error names a misspelt condition with its line. |
| `Act_*` | per action | | | **Actions that run when the condition is true**, in file order. Any number of lines, one action per line. |

The loader uses `stricmp` and takes the first match in the condition and action tables. It skips unknown keys with a [warning in the log](parsers.md#iteration-model). Each condition or action reads arguments by position in `Parse`, ignoring extras and treating missing values as empty strings or zero.

`CMissionScript::ActivateTrigger` and `CMissionScript::DispatchTriggerEvent` process a trigger in this order:

1. `InitState = ACTIVE` at mission start or `Act_ActTrig` activates the trigger. `ActivateTrigger` calls the condition's `OnActivate` and tests it once without an event.
2. If the condition is already true, the actions run immediately. Otherwise `DispatchTriggerEvent` tests the condition each time one of its messages arrives. Polled conditions use the heartbeat.
3. `Trigger::Fire` sets the trigger `COMPLETE`, runs every action in file order and, when `repeatable` is set, returns the trigger to `ACTIVE`.

### Corrections of the story missions

After `CMissionScript::LoadMissionINI` has read the script of a story mission, `CorrectMissionTriggers` ([MissionCorrections.cpp](../../src/Game/Content/Missions/MissionCorrections.cpp)) adds the actions of this table behind the actions of the trigger. The files stay unchanged.

| Script | Trigger | Added action | Line that the trigger must have | Bug |
|---|---|---|---|---|
| `Missions\M02\m02.ini` | `escorts_destroyed` | `Act_DeactTrig = wait_for_770` | `Act_ActTrig = start_stage4_attack` | [CB-296](../retail_bugs_fixed.md#cb-296) |
| `Missions\M03\m03.ini` | `commcomplete_DX_M03_0740_JUNI` | `Act_DeactTrig = commcomplete_DX_M03_0710_JUNI` | `Act_GiveObjList = convoy_frm, ol_transport1_to_lab` | [CB-295](../retail_bugs_fixed.md#cb-295) |
| `Missions\M06\m06.ini` | `dst_jumpthegunfail` | `Act_ActTrig = com_0140` | `Act_ActTrig = com_jtgun_finalfail` | [CB-298](../retail_bugs_fixed.md#cb-298) |
| `Missions\M06\m06.ini` | `dst_jumpthegun` | `Act_DeactTrig = tm_2` | `Act_DeactTrig = tm_getset` | [CB-299](../retail_bugs_fixed.md#cb-299) |
| `Missions\M06\m06.ini` | `dst_jumpthegun` | `Act_DeactTrig = tm_1` | `Act_DeactTrig = tm_getset` | [CB-299](../retail_bugs_fixed.md#cb-299) |
| `Missions\M09\m09.ini` | `tr_to_ku07` | `Act_DeactTrig = at_nebula_attack` | `Act_ActTrig = at_nebula_attack` | [CB-297](../retail_bugs_fixed.md#cb-297) |
| `Missions\M09\m09.ini` | `near_blood_dragon_base` | `Act_ActTrig = at_nebula_attack` | `Act_ActTrig = commcomplete_DX_M09_0380_OZU` | [CB-297](../retail_bugs_fixed.md#cb-297) |
| `Missions\M10\m10.ini` | `mrp_accept` | `Act_RemoveRTC = missions//m10//M010_s055d_Ku06_01_reoffer.ini` | `Act_RemoveRTC = missions//m10//M010_s055a_Ku06_01_offer.ini` | [CB-302](../retail_bugs_fixed.md#cb-302) |
| `Missions\M10\m10.ini` | `approaching_bw05_hole` | `Act_ActTrig = near_bw05_hole` | `Act_ActTrig = fail_timer_60` | [CB-303](../retail_bugs_fixed.md#cb-303) |
| `Missions\M10\m10.ini` | `reap_hakkera_and_cobo` | `Act_DeactTrig = fail_timer_bw05_30`<br>`Act_DeactTrig = fail_timer_bw05_60`<br>`Act_DeactTrig = fail_23962` | `Act_Jumper = hakkera, false` | [CB-303](../retail_bugs_fixed.md#cb-303) |
| `Missions\M10\m10.ini` | `kill_timers` | `Act_DeactTrig = fail_54501` | `Act_DeactTrig = fail_timer_60_rh04` | [CB-303](../retail_bugs_fixed.md#cb-303) |
| `Missions\M12\m12.ini` | `king_dies` | `Act_ChangeState = FAIL, 24152` | `Act_ChangeState = FAIL, 24355` | [CB-301](../retail_bugs_fixed.md#cb-301) |
| `Missions\M12\m12.ini` | `juni_dies` | `Act_ChangeState = FAIL, 24150` | `Act_ChangeState = FAIL, 24350` | [CB-301](../retail_bugs_fixed.md#cb-301) |
| `Missions\M13\m13.ini` | `goto_hole_story` | `Act_Invulnerable = king, true, false, 0.9` | `Act_ActTrig = wait_until_after_launch` | [CB-300](../retail_bugs_fixed.md#cb-300) |

Mission 10 also gets a trigger that its script does not have:

```ini
[Trigger]
nickname = near_bw05_hole
Cnd_DistVec = inside, Player, 7962, 0, 2831, 100
Act_DeactTrig = fail_timer_30
Act_DeactTrig = fail_timer_60
Act_DeactTrig = fail_23957
```

A script gets either all of its actions or none. If a trigger or the line in the fourth column is missing, the script runs as it is in the file. The comparison of the line ignores upper and lower case and comments, but not the spaces after the commas. To turn the correction off in a mod, write one of the lines with an additional value, which the game ignores.

## Related files

* [Events and arguments for trigger conditions](missions-conditions.md)
* [Trigger actions and campaign examples](missions-actions.md)
* [NPC orders and guide warnings](missions-objlist.md)
* [Mission progress and trigger state in saves](missions-saves.md)
* [Bar scripts, voices, characters and story stages](missions-support.md)
* [Random missions and vignette generation](random-missions.md)
* [Formations, pilot personalities and encounters](ai-and-encounters.md)
