# Mission script files (Content.dll)

`Content.dll` loads an INI script when a story mission, `GenericMission` or scripted scene starts. `[Mission]` sets the title, offer and reward. Other sections define characters, ships, solar objects, loot, objectives and dialogue. Each `[Trigger]` combines one condition with the actions to run when it becomes true.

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
* A **label** names an object or group in this mission. At runtime, `GetLabelObjectID` and `GetLabelShipID` check `Player`, `[MsnShip]` and `[MsnFormation]` ship nicknames, `[MsnSolar]` nicknames, `[MsnLoot]` nicknames, then extra `label =` entries. Give several records the same label to apply group actions and conditions to every member.

* **`TString<N>`** truncates names at `N-1` characters (`TString<0x30>` = 47 chars, `TString<0x20>` = 31, `TString<0x40>` = 63, `TString<0x80>` = 127).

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
| `mission_title` | 0: string-table id | int | none (text unset) | Builds the mission title `FmtStr` (`begin_mad_lib(id)`); not validated. |
| `mission_offer` | 0: string-table id | int | none | Builds the mission offer text. |
| `reward` | 0: money | int | 0 | Cash reward stored in the mission; split over the group when the mission succeeds. |
| `npc_ship_file` | 0: path relative to Data | str | none | Opens that file with `OpenContentDataINI` and loads `[NPCShipArch]` records into the mission-local NPC ship table (same format as `missions\npcships.ini`, see [ai-and-encounters.md](ai-and-encounters.md)). The open result is not tested. |

## `[NPC]`

Mission character record (name, appearance, voice, ship archetype). Read by `LoadMsnNpc` ([NpcArchetypes.cpp](../../src/Game/Content/NPCs/NpcArchetypes.cpp)) from pass 2; a record is stored under the id of its `nickname` (unique insert: a repeated nickname keeps the first record). The same keys without `space_costume`/`npc_ship_arch` are used by `missions\specific_npc.ini` (see [missions-support.md](missions-support.md#specific_npcini)).

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `nickname` | 0: name | id | 0 (caller ignores `LoadMsnNpc`'s return value and inserts under id 0) | Key of the record; also the name `[MsnShip] npc =` refers to. |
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
| `rel_pos_obj` | 0: label | str (47) | empty | Position is relative to this object; setting the key also sets the relative-position flag (even for an empty value). |
| `rel_pos_offset` | 0,1,2: x,y,z | float | 0,0,0 | Offset from `rel_pos_obj`. |
| `orientation` | 0..3: W,X,Y,Z quaternion | float | identity | Normalised before use. `0, 0, 0, 0` logs an error and gives the identity. |
| `velocity` | 0,1,2 | float | 0 | Initial linear velocity. |
| `angular_velocity` | 0,1,2 | float | 0 | Initial angular velocity. |
| `equip_amount` | 0: count | int | 0 | Units in the crate. |
| `health` | 0: scale | float | 0 | Hit-point scale. |
| `label` | 0: label | id | none | Adds a label (may repeat). |
| `can_jettison` | 0 | bool | record flag "cannot jettison" = 0 (that is, can be jettisoned) | `false` marks the crate as not jettisonable. |

The loot record constructor also sets "can AI tractor" = 1 and "mission loot" = 0; neither is readable from the INI.

## `[MsnSolar]`

A solar object the mission places in space. Parsed by `LoadMissionSolarValues` ([MissionObjectLoad.cpp](../../src/Game/Content/Missions/MissionObjectLoad.cpp)); spawned by `Act_SpawnSolar` or at mission start.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `nickname` | 0: name | str (47) | empty | Name; its hash is also added as a label. |
| `position` | 0,1,2 | float | 0,0,0 | Position. |
| `orientation` | 0..3: W,X,Y,Z | float | identity | Quaternion, normalised. |
| `faction` | 0: faction nickname | str | `0xFFFFFFFF` | `pub::Reputation::GetReputationGroup`. |
| `string_id` | 0: id | int | none | Display name string id. |
| `pilot` | 0: pilot personality nickname | id | not set | Looked up in the pilot personality table (`pilots_*.ini`); the "has pilot" flag is set only when the lookup succeeds. |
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

**Put all ship settings before `formation =` or `ship =`.** Either key removes the template and turns the group into a formation or a set of references to existing ships. A ship setting after either key is left out with an error line.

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
| `rel_pos` | 0: heading (degrees), 1: label, 2: range | float, str (47), float | heading 0, range 2500.0 | Spawn relative to another object; sets the relative-position flag. The heading is multiplied by pi/180. Value 2 only overrides the range when not empty. |
| `orientation` | 0..3: W,X,Y,Z | float | identity | Sets the "has orientation" flag. |
| `arrival_obj` | 0: label, 1: id | str (47), int | empty / -1 | Arrive through this object; also clears the radius of every ship slot already present. Value 1 only when not empty. |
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
| `state` | 0 | int or word | 0 (see note) | A number is the state/type code that is sent to the client; the words `ACTIVE` or `HIDDEN` set the state code to 10 and the hidden flag to false / true. Other words give 10 with the hidden flag unchanged. If `state` is missing the code stays 0 (the original leaves it uninitialised). |
| `hidden` | 0 | bool | false | Hidden flag of the objective. |

Type-specific values (value 0 is the type itself):

| `type` | Name | Values |
|---|---|---|
| 1 | `base` | 1: base nickname or number (number if it starts with a digit or `-`; else `pub::GetBaseID`), 2: string-table id |
| 2 | `navmarker` | 1: system nickname or number, 2: string id, 3: string id of the marker's name, inserted in the text of value 2, 4,5,6: x,y,z (float) |
| 3 | `ids` | 1: string id |
| 4 | `rep_inst` | 1: system, 2: string id, 3: string id of the marker's name, 4,5,6: x,y,z, 7: label (47 chars) |
| 5, 6 | (unnamed) | 1: string id, 2: system id (number), 3: rep instance (int), 4: string id of the marker's name, 5: system id of the marker, 6,7,8: z,y,x (float). |
| 7, 8 | (unnamed) | no values are parsed |

Positions in types 2 and 4 are `x = value 4`, `y = value 5`, `z = value 6`.

## `[Dialog]`

Scripted comm conversation, started by `Act_StartDialog`. Read by `MissionDialog::Load` ([MissionDialogs.cpp](../../src/Game/Content/Missions/MissionDialogs.cpp)). The **first** value line of the section is read unconditionally and must be `nickname`; otherwise the whole section is skipped ([MissionObjectLoad.cpp](../../src/Game/Content/Missions/MissionObjectLoad.cpp)). A repeated dialog nickname keeps the first dialog.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `nickname` | 0: name | id | n/a | Dialog id (`CreateID`), referenced by `Act_StartDialog`. Must be the first line. |
| `system` | 0: system nickname | str | none | System in which the dialog may run. If the player is in another system `Act_StartDialog` fails; without `system` the dialog does nothing. |
| `line` | 0: speaker label, 1: target label, 2: comm text nickname | str, str, nick | n/a | One line of dialogue. Use `Player`, a mission name or a label for each participant. `Act_StartDialog` fails unless both speaker and target resolve to ships or solar objects in the specified system. |

`MissionDialog::Load` groups the lines by speaker and stores with each line the comm ID of the previous line in file order (0 for the first line). `MissionDialog::Start` queues every line on its speaker and plays the last line with a previous ID of 0 that it finds while scanning the speakers in `strcmp` order of their names, after 0.5 seconds (1 second for a player target).

Pass 2 ([MissionScript.cpp](../../src/Game/Content/Missions/MissionScript.cpp)) additionally scans every `line` whose value 1 is `Player` (case-insensitive) and registers the costume of the speaker (value 0) with the mission so it can be shown in the player's comm window.

## `[MetaBehavior]`

A named list of guide behaviours. `[MsnShip] init_metabehavior` and `Act_GiveMB` assign the first guide of the list to an NPC. Read by `LoadMetaBehavior` ([Guides.cpp](../../src/Game/Content/Guides/Guides.cpp)).

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `nickname` | 0: name | id | `CreateID("")` | ID of the list; a duplicate id keeps the first list. |
| `system` | - | - | - | Recognised and ignored. |
| `MB_GotoGuide` | see below | | | Creates a goto guide (type 5). Any other key name is ignored. The key name is tested with `stricmp`. |
| `MB_DockGuide` | see below | | | Creates a dock guide (type 6). |

`MB_GotoGuide`:

| Index | Type | Default | Meaning |
|---|---|---|---|
| 0 | str (47) | empty | Target object name. |
| 1,2,3 | float | 0 | First position x,y,z. |
| 4,5,6 | float | 0 | Destination x,y,z. |
| 7 | int | 0 | Range (stored as float; integer parse). |
| 8 | bool | true (internal flag = 1) | Only read when not empty. `StartFollowing` of the guide directive, as value 13 of [`Guide`](missions-objlist.md#directives). |
| 9 | str | priority 0 | Optional. `NORMAL` -> priority 1, `ALWAYS_EXECUTE` -> priority 0, anything else leaves priority 0. |

`MB_DockGuide`:

| Index | Type | Meaning |
|---|---|---|
| 0 | str (47) | Target object name. |
| 1,2,3 | float | First position x,y,z (destination is not written). |
| 4 | nick | Dock target nickname (`pub::GetNicknameID`). |
| 5 | float | Range. |

The whole source line is kept by the guide (`GetLinePtr`) so that the save game can re-emit it under `[MetaBehavior]`.

## `[Trigger]`

Use a separate `[Trigger]` section for each trigger and put `nickname` first. The parsers are `CMissionScript::LoadTriggerSection` ([MissionScript.cpp](../../src/Game/Content/Missions/MissionScript.cpp)) and `Trigger::Load`. `Trigger::Load` ignores additional `nickname` lines. Keys before the first `nickname` have no effect, even `State`, which the loader reads and discards. If another section already defines that nickname, the loader skips the whole section.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `nickname` | 0: name | id | n/a | Trigger id used by `Act_ActTrig`, `Act_DeactTrig`, `Cnd_WatchTrigger`, `Act_Save`. |
| `InitState` | 0 | str | `INACTIVE` | `ACTIVE`, `INACTIVE` or `COMPLETE` (case-insensitive); any other word leaves the state `INACTIVE`. Triggers that are `ACTIVE` at load are activated by the mission-start message. |
| `repeatable` | 0 | bool | false | `true` re-arms the trigger after it fires; `false` has no effect. |
| `system` | - | - | - | Recognised and ignored. |
| `State` (in the section, before `nickname`) | 0 | str | - | Evaluated with `MissionStateFromName` and the result discarded. |
| `Cnd_*` | per condition | | | **Use exactly one condition.** It determines which events wake the trigger. A second `Cnd_*` replaces the first and leaks the previous object. With no condition, the loader logs an error and skips the trigger. |
| `Act_*` | per action | | | **Actions executed when the condition holds**, in file order. Any number; each line adds one action. |

The loader uses `stricmp` and takes the first match in the condition and action tables. It skips unknown keys without a message. Each condition or action reads arguments by position in `Parse`, ignoring extras and treating missing values as empty strings or zero.

`CMissionScript::ActivateTrigger` and `CMissionScript::DispatchTriggerEvent` process a trigger in this order:

1. `InitState = ACTIVE` at mission start or `Act_ActTrig` activates the trigger. `ActivateTrigger` calls the condition's `OnActivate` and tests it once without an event.
2. If the condition is already true, the actions run immediately. Otherwise `DispatchTriggerEvent` tests the condition each time one of its messages arrives. Polled conditions use the heartbeat.
3. `Trigger::Fire` sets the trigger `COMPLETE`, runs every action in file order and, when `repeatable` is set, returns the trigger to `ACTIVE`.

## Related files

* [Events and arguments for trigger conditions](missions-conditions.md)
* [Trigger actions and campaign examples](missions-actions.md)
* [NPC orders and guide warnings](missions-objlist.md)
* [Mission progress and trigger state in saves](missions-saves.md)
* [Bar scripts, voices, characters and story stages](missions-support.md)
* [Random missions and vignette generation](random-missions.md)
* [Formations, pilot personalities and encounters](ai-and-encounters.md)
