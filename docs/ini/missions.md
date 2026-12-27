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
| `mission_title` | 0: string-table id | int | none (text unset) | Title of the mission. An unknown ID is not reported. |
| `mission_offer` | 0: string-table id | int | none | Text of the mission offer. |
| `reward` | 0: money | int | 0 | Cash reward stored in the mission; split over the group when the mission succeeds. |
| `npc_ship_file` | 0: path relative to Data | str | none | Opens that file with `OpenContentDataINI` and loads `[NPCShipArch]` records into the mission-local NPC ship table (same format as `missions\npcships.ini`, see [ai-and-encounters.md](ai-and-encounters.md)). If the file cannot be opened, no records are loaded and no message is written. |

## `[NPC]`

Mission character record (name, appearance, voice, ship archetype). Read by `LoadMsnNpc` ([NpcArchetypes.cpp](../../src/Game/Content/NPCs/NpcArchetypes.cpp)) from pass 2; a record is stored under the id of its `nickname` (unique insert: a repeated nickname keeps the first record). The same keys without `space_costume`/`npc_ship_arch` are used by `missions\specific_npc.ini` (see [missions-support.md](missions-support.md#specific_npcini)).

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `nickname` | 0: name | id | 0 | Key of the record; also the name `[MsnShip] npc =` refers to. |
| `space_costume` | 0: head part, 1: body part, 2...: accessories | str | zeros | Costume shown in space comms. Names are resolved by `pub::GF::GetBodyPart` (head with type 1, body with type 0) and `pub::GF::GetAccessory`; up to 8 accessories (`COSTUME_ACCESSORY_CAPACITY`) are stored. |
| `voice` | 0: voice nickname | str | 0 | `pub::GetVoiceID`; names longer than 79 characters are truncated. |
| `npc_ship_arch` | 0: `[NPCShipArch]` nickname | id | cleared | Ship/pilot template from `npcships.ini` (or the mission's `npc_ship_file`). |
| `affiliation` | 0: faction nickname | str | `0xFFFFFFFF` | `pub::Reputation::GetReputationGroup`. |
| `individual_name` | 0: string-table id | int | 0 | Display name id of the character. |

## `[MsnLoot]`

One loot crate definition. Each header adds a record; keys are applied to the newest record by `LoadMissionLootValues` ([MissionObjectLoad.cpp](../../src/Game/Content/Missions/MissionObjectLoad.cpp)). Spawned by `Act_SpawnLoot`.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `nickname` | 0: name | str (47 chars) | empty | Record name; its `CreateID` is also added to the record's label list. |
| `archetype` | 0: equipment nickname | str | 0 | `pub::GetEquipmentID`. |
| `string_id` | 0: id | int | 0 | Name string id of the crate. |
| `position` | 0,1,2: x,y,z | float | 0,0,0 | World position. |
| `rel_pos_obj` | 0: object name | str (47) | empty | Position is relative to this object; setting the key also sets the relative-position flag (even for an empty value). |
| `rel_pos_offset` | 0,1,2: x,y,z | float | 0,0,0 | Offset from `rel_pos_obj`. |
| `orientation` | 0..3: W,X,Y,Z quaternion | float | identity | Normalised before use. `0, 0, 0, 0` logs an error and gives the identity. |
| `velocity` | 0,1,2 | float | 0 | Initial linear velocity. |
| `angular_velocity` | 0,1,2 | float | 0 | Initial angular velocity. |
| `equip_amount` | 0: count | int | 0 | Units in the crate. |
| `health` | 0: scale | float | 0 | Hit-point scale. |
| `label` | 0: label | id | none | Adds a label (may repeat). |
| `can_jettison` | 0 | bool | record flag "cannot jettison" = 0 (that is, can be jettisoned) | `false` marks the crate as not jettisonable. |

## `[MsnSolar]`

A solar object the mission places in space. Parsed by `LoadMissionSolarValues` ([MissionObjectLoad.cpp](../../src/Game/Content/Missions/MissionObjectLoad.cpp)); spawned by `Act_SpawnSolar` or at mission start.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `nickname` | 0: name | str (47) | empty | Name; its hash is also added as a label. |
| `position` | 0,1,2 | float | 0,0,0 | Position. |
| `orientation` | 0..3: W,X,Y,Z | float | identity | Quaternion, normalised. |
| `faction` | 0: faction nickname | str | `0xFFFFFFFF` | `pub::Reputation::GetReputationGroup`. |
| `string_id` | 0: id | int | none | Display name string id. |
| `pilot` | 0: pilot personality nickname | id | not set | Looked up in the [pilot personality table](ai-and-encounters.md) (`pilots_population.ini`, `pilots_story.ini`). An unknown name leaves the solar without a pilot. |
| `archetype` | 0: solar archetype nickname | nick | 0 | `pub::GetNicknameID`. |
| `loadout` | 0: loadout nickname | str | 0 | `pub::GetLoadoutID`. |
| `system` | 0: system nickname | str | 0 | `pub::GetSystemID`. |
| `base` | 0: base nickname | str | 0 | `pub::GetBaseID`. |
| `voice` | 0: voice nickname | str | 0 | `pub::GetVoiceID`. |
| `radius` | 0 | float | 150.0 | Clearance radius at spawn: when it is positive and `pub::SpaceObj::IsPosEmpty` reports the position occupied within this radius, the solar spawns at the position `pub::SpaceObj::GetEmptyPos` returns. |
| `label` | 0: label | id | none | Extra label (may repeat). |
| `costume` | 0: head, 1: body, 2...: accessories | str | zeros | Same grammar as `[NPC] space_costume`. |
| `visit` | 0 | str | 0 | Only the exact word `unknowable` (case-insensitive) has an effect: it sets the solar's visit flag to `0x80`. Anything else is ignored. |

## `[MsnShip]` / `[MsnFormation]`

Both headers use the same parser (`LoadMissionShipValues`, [MissionObjectLoad.cpp](../../src/Game/Content/Missions/MissionObjectLoad.cpp)). Each section creates a group with a template ship in its last slot. Ship settings apply to that template.

**Put all ship settings before `formation =` or `ship =`.** Either key removes the template and turns the group into a formation or a set of references to existing ships. A ship setting after either key is left out with an error line. A group whose `ship` lines name no known ship is also left out with an error line.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `nickname` | 0: name | str (47) | empty | Name of the group and of the template ship; its hash is added to the ship's labels. |
| `npc` | 0: `[NPC]` nickname | id | cleared | Character record of the pilot. |
| `random_name` | 0 | bool | false | Randomise the pilot name. |
| `label` | 0: label | id | none | Adds a label (may repeat). |
| `init_objectives` | 0: `[ObjList]` nickname | id | none | Initial directive list. Ignored if `init_metabehavior` was already set on this ship. |
| `init_metabehavior` | 0: `[MetaBehavior]` nickname | id | none | Initial guide. Ignored if `init_objectives` was already set. |
| `jumper` | 0 | bool | false | Ship arrives through a jump gate (also copied to the "original jump flag"). |
| `cargo` | 0: good nickname, 1: count | str, float | none | `pub::GetGoodID`; an unknown good skips the whole line. Count is `ftol(float)`. May repeat (appends). |
| `hit_points` | 0 | int | -1 (use archetype) | Sets both the start and the respawn hit points. |
| `radius` | 0 | float | 7.0 | Clearance radius at spawn, as `[MsnSolar] radius`. |
| `system` | 0: system nickname | str | not set | Only stored if the system exists in the content system table. |
| `position` | 0,1,2 | float | 0,0,0 | Spawn position of the group. |
| `rel_pos` | 0: heading (degrees), 1: `Player`, ship or formation name, 2: range (optional) | float, str (47), float | heading 0, range 2500.0 | Spawn at this heading and range from the player or an NPC ship of the mission; `position` is then ignored. If value 1 is no spawned ship, the origin of the system is used. |
| `orientation` | 0..3: W,X,Y,Z | float | identity | Orientation at spawn. |
| `arrival_obj` | 0: solar object nickname, 1: dock port index (optional) | str (47), int | empty / -1 | The ships launch from this object. Also sets the radius of the ships already in the group to 0. |
| `formation` | 0: formation nickname | id | `CreateID("transport_liberty")` | Formation from `formations.ini` (see [ai-and-encounters.md](ai-and-encounters.md)). Removes the template ship slot. |
| `ship` | 0: nickname of an earlier `[MsnShip]` group | str (47) | none | Pulls the first ship of the named earlier group into this group and **deletes that earlier group**. A name that matches no group is ignored. Removes the template slot. |

## `[MsnRandEnc]`

A random trade lane/space attack encounter owned by the mission. Keys read by `CMissionObject::LoadMission` ([MissionObjectLoad.cpp](../../src/Game/Content/Missions/MissionObjectLoad.cpp)).

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `nickname` | 0: name | str (31), id | empty | Name used by `Act_EnableEnc` / `Act_DisableEnc` and by the save game. |
| `encounter_type` | 0: type | str | none | `TL_Attack` (case-insensitive; creates the `TLParams`/`TLPzr` objects) or `SP_Attack` (`SPParams`/`SPPzr`). Any other value keeps the previous objects. A section without a valid `encounter_type` is left out with an error line. **Put `nickname` before `encounter_type`.** The populator reads every subsequent key as an [encounter parameter](ai-and-encounters.md). |

## `[NNObjective]`

One entry of the "navigation network" objective list shown in the mission journal. Read by `LoadNNObjective` ([MissionObjective.cpp](../../src/Game/Content/Missions/MissionObjective.cpp)); the same function loads these sections from the save game. A section without a valid `type` line is dropped.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `nickname` | 0: name or number | id | cleared | If value 0 parses (MSVCRT `atoi`) to a non-zero number it is used directly as the objective id (this is how saved games reload); otherwise `CreateID(name)`. Referenced by `Act_SetNNObj`, `Act_SetNNState`, `Act_SetNNHidden`. |
| `type` | 0: type; 1...: type-specific | see below | none | Creates the objective and parses the remaining values. Value 0 is either a number (first char digit or `-`; `0` skips the line) or a word: `navmarker` = 2, `base` = 1, `ids` = 3, `rep_inst` = 4 (case-insensitive). Anything else skips the line. Types 5–8 exist only as numbers (written by save games; 7 and 8 parse nothing). A number outside 1–8 skips the line. |
| `state` | 0 | int or word | 0 (see note) | A number is the state/type code that is sent to the client; the words `ACTIVE` or `HIDDEN` set the state code to 10 and the hidden flag to false / true. Other words give 10 with the hidden flag unchanged. If `state` is missing the code stays 0. |
| `hidden` | 0 | bool | false | Hidden flag of the objective. |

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
| `nickname` | 0: name | id | n/a | Dialog id (`CreateID`), referenced by `Act_StartDialog`. Must be the first line. |
| `system` | 0: system nickname | str | none | System in which the dialog may run. If the player is in another system or `system` is missing, the dialog does not start. |
| `line` | 0: speaker, 1: target, 2: comm text nickname | str, str, nick | n/a | One line of dialogue. Speaker and target are `Player` (exact case), the nickname of an NPC ship in the specified system or the nickname of a space object. Labels are not searched. If the speaker or the target of the first line does not exist, the dialog does not start. |

The first line plays when the dialog starts. Each other line plays after the line before it in the file, with a pause of 0.5 seconds (1 second after the first line if its target is a player).

A new dialog removes the waiting lines of its speakers from earlier dialogs. Removed lines are not spoken. When the line before a removed line ends, the removed line counts as finished for `Cnd_CommComplete` within about a second, and the lines after it in its dialog follow in the same way ([CB-290](../retail_bugs_fixed.md#cb-290)). A line that the new dialog has too is spoken only there.

## `[MetaBehavior]`

A named list of guide behaviours. A section without `MB_GotoGuide` or `MB_DockGuide` is left out with an error line. `[MsnShip] init_metabehavior` and `Act_GiveMB` assign the first guide of the list to an NPC. Read by `LoadMetaBehavior` ([Guides.cpp](../../src/Game/Content/Guides/Guides.cpp)).

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `nickname` | 0: name | id | `CreateID("")` | ID of the list; a duplicate id keeps the first list. |
| `system` | - | - | - | Recognised and ignored. |
| `MB_GotoGuide` | see below | | | Creates a goto guide. |
| `MB_DockGuide` | see below | | | Creates a dock guide. |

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
| `nickname` | 0: name | id | n/a | Trigger id used by `Act_ActTrig`, `Act_DeactTrig`, `Cnd_WatchTrigger`, `Act_Save`. |
| `InitState` | 0 | str | `INACTIVE` | `ACTIVE`, `INACTIVE` or `COMPLETE` (case-insensitive); any other word leaves the state `INACTIVE`. Triggers that are `ACTIVE` at load are activated by the mission-start message. |
| `repeatable` | 0 | bool | false | `true` re-arms the trigger after it fires; `false` has no effect. |
| `system` | - | - | - | Has no effect. |
| `Cnd_*` | per condition | | | **Use exactly one condition.** It determines which events wake the trigger. A second `Cnd_*` replaces the first with a warning in the log. With no condition, the loader logs an error and skips the trigger. The error names a misspelt condition with its line. |
| `Act_*` | per action | | | **Actions executed when the condition holds**, in file order. Any number; each line adds one action. |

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
