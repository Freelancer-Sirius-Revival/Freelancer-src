# Mission support tables: RTC scripts, voices, generic scripts, NPC records, story data

`Content.dll` uses these tables to place story characters, choose bar scenes and dialogue, time voice lines and set rank thresholds. The tables also define which offers and rumors an NPC can give at each story stage. See [mission scripts](missions.md) for the triggers that start encounters.

## File location / how it is found

The loader opens files relative to the Data directory with `OpenContentDataINI(relative path)` ([DataPath.cpp:16](../../src/Game/Content/Core/DataPath.cpp#L16)). [`freelancer.ini`](freelancer-ini.md) sets this directory. At startup, `LoadContentGameTables` ([GameTables.cpp:37](../../src/Game/Content/Core/GameTables.cpp#L37)) loads the following files once, in order.

1. `audio\voices_space_male.ini`, `audio\voices_space_female.ini`, `audio\voices_recognizable.ini`. Each file gets two passes, first for `[Voice]` and `[Sound]`, then for `[mVoiceProp]`.
2. `missions\empathy.ini`, `missions\voice_properties.ini`, `missions\formations.ini`, `missions\pilots_*.ini`, `missions\npcships*.ini`, `missions\faction_prop.ini`.
3. `equipment\commodities_per_faction.ini`, `missions\shipclasses.ini`, `ships\shiparch.ini` (second pass), `missions\lootprops.ini`.
4. `scripts\GCS\GCSExcl.ini`, `missions\PTough.ini`, `missions\RankDiff.ini`, `missions\news.ini`.

The loader silently skips missing files. For tables other than voices, voice properties, `GCSExcl` and `PTough`, see [AI and encounters](ai-and-encounters.md), [random missions](random-missions.md) and [systems and bases](systems-and-bases.md).

`missions\specific_npc.ini` is loaded by the `StoryLauncher` controller ([StoryLauncher.cpp:33](../../src/Game/Content/Missions/StoryLauncher.cpp#L33)) and `scripts\gcs\genericScripts.ini` by the base-support controller ([BaseSupport.cpp:200](../../src/Game/Content/Bases/BaseSupport.cpp#L200)).

[`INI_Reader`](parsers.md) matches keys and headers without regard to case and returns every occurrence of a repeated key.

## RTC scripts (`[CharacterEncounter]` files)

A real-time cutscene (RTC) script sets a bar character's position, Thorn scripts and mission offer. `Act_AddRTC` starts a script during a mission. The `Mission_01b` constructor also starts `missions\m01a\M001a_s006x_Li01_02_nrml.ini` and `missions\m01a\rtc_success.ini`. `CharacterEncounter::Load` reads each script ([RTCScripts.cpp:46](../../src/Game/Content/Bases/RTCScripts.cpp#L46)). If the file cannot be opened nothing is loaded.

### `[CharacterEncounter]`

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `Location` | 0: base nickname<br>1: room name | str (31)<br>str (63) | unset | Base and room the script belongs to (`pub::GetBaseID`, `pub::GF::FindLocation`). Later `relocate_player`/`start_room` default their base to this one. The script is only started if this base is the player's current base. | [L65](../../src/Game/Content/Bases/RTCScripts.cpp#L65) |
| `greet`, `walkup`, `action`, `offer`, `decision`, `accept`, `decline`, `reject` | 0: Thorn script name | str (63) | none | Script played at that stage of the encounter. Internal type codes: `greet` 0, `walkup` 1, `action` 2, `offer` 3, `decision` 4, `accept` 5, `decline`/`reject` 6 (both words give 6). The first matching entry of a type is used. | [L79](../../src/Game/Content/Bases/RTCScripts.cpp#L79) |
| `autoplay` | none | - | false | Presence of the key (any value) turns autoplay on. | [L92](../../src/Game/Content/Bases/RTCScripts.cpp#L92) |
| `mission_text_id` | 0: string id | int | 0 | Text of the mission the character offers. | [L96](../../src/Game/Content/Bases/RTCScripts.cpp#L96) |
| `nooffer_text_id` | 0: string id | int | 0 | Text shown when there is no offer. | [L102](../../src/Game/Content/Bases/RTCScripts.cpp#L102) |
| `relocate_player` | 0: room name or `Spaceflight`<br>1: base nickname (optional) | str (63)<br>str | 0 | Where the player is moved when the script runs; `Spaceflight` (case-insensitive) = launch to space. | [L106](../../src/Game/Content/Bases/RTCScripts.cpp#L106) |
| `start_room` | 0: room name<br>1: base nickname (optional) | str (63)<br>str | 0 | Room the script starts in. | [L122](../../src/Game/Content/Bases/RTCScripts.cpp#L122) |

Any other key is ignored (but still creates and discards an action record).

### `[Reserve]`

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `spot` | 0: placement name | str | none | A character placement ("spot") in the script's room that is reserved for the scene (`pub::GF::GetCharacterPlacementByName`); names that do not resolve are dropped. Repeatable. | [L146](../../src/Game/Content/Bases/RTCScripts.cpp#L146) |

### `[Char]`

One section per character role.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `actor` | 0: role name | str (31) | empty | Role name. Unless an `npc` was already given, a specific NPC (from `specific_npc.ini`) with the same nickname becomes the character. | [L162](../../src/Game/Content/Bases/RTCScripts.cpp#L162) |
| `spot` | 0: placement name | str | -1 | Placement the role stands at (the result of the lookup is not tested). | [L174](../../src/Game/Content/Bases/RTCScripts.cpp#L174) |
| `npc` | 0: specific NPC nickname | id | none | Selects the character from `specific_npc.ini`; replaces any earlier one. An unknown nickname is ignored. | [L180](../../src/Game/Content/Bases/RTCScripts.cpp#L180) |
| `fidget` | 0: fidget script name | str | empty | Idle animation script. | [L188](../../src/Game/Content/Bases/RTCScripts.cpp#L188) |

## `specific_npc.ini`

`missions\specific_npc.ini` defines the named story characters; read once by `CStoryLauncher` ([StoryLauncher.cpp:33](../../src/Game/Content/Missions/StoryLauncher.cpp#L33)). Every `[NPC]` section becomes a character description via `LoadNpcCharacterDesc` ([NpcArchetypes.cpp:234](../../src/Game/Content/NPCs/NpcArchetypes.cpp#L234)); a repeated nickname keeps the first. The same keys are used for the character records of `mBases.ini` (`[GF_NPC]`, [systems-and-bases.md](systems-and-bases.md)). A record is "complete" only when its body part, voice and individual name are non-zero; the loader result is not tested, so incomplete records are stored anyway.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `nickname` | 0 | id | empty | Key of the record. | [NpcArchetypes.cpp:202](../../src/Game/Content/NPCs/NpcArchetypes.cpp#L202) |
| `base_appr` | 0: costume nickname | str | none | Starts from a named costume (`pub::GetCostumeID`); applied only if the name resolves. Later `head`/`body`/... override single parts. | [L162](../../src/Game/Content/NPCs/NpcArchetypes.cpp#L162) |
| `head` | 0: body-part nickname | str | 0 | Head part (`pub::GF::GetBodyPart`, type 1). | [L169](../../src/Game/Content/NPCs/NpcArchetypes.cpp#L169) |
| `body` | 0 | str | 0 | Body part (type 0). | [L175](../../src/Game/Content/NPCs/NpcArchetypes.cpp#L175) |
| `lefthand`, `righthand` | 0 | str | 0 | Hand parts (types 2 and 3). | [L181](../../src/Game/Content/NPCs/NpcArchetypes.cpp#L181) |
| `accessory` | 0: accessory nickname | str | none | Appends an accessory (repeatable, capped at 8 via `COSTUME_ACCESSORY_CAPACITY`). | [L193](../../src/Game/Content/NPCs/NpcArchetypes.cpp#L193) |
| `voice` | 0: voice nickname | str | 0 | `pub::GetVoiceID`. | [L209](../../src/Game/Content/NPCs/NpcArchetypes.cpp#L209) |
| `individual_name` | 0: string id | int | 0 | Display name. | [L214](../../src/Game/Content/NPCs/NpcArchetypes.cpp#L214) |
| `affiliation` | 0: faction nickname | str | `0xFFFFFFFF` | Reputation group. | [L219](../../src/Game/Content/NPCs/NpcArchetypes.cpp#L219) |

## Generic bar scripts (`genericScripts.ini`)

`scripts\gcs\genericScripts.ini` lists the Thorn scripts bar characters pick for idle/"fidget" behavior. Read by `LoadGenericScripts` ([GenericScripts.cpp:113](../../src/Game/Content/Bases/GenericScripts.cpp#L113)) once per base-support controller. Only `[GenericScripts]` sections are read; the state `set_*` values are reset to "unset" at the start of every section.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `set_gender` | 0 | str | unset (2) | `male` (case-insensitive) = 0; any other word (e.g. `female`) = 1. | [L130](../../src/Game/Content/Bases/GenericScripts.cpp#L130) |
| `set_posture` | 0 | str | unset (2) | `stand` (case-insensitive) = 0; any other word (e.g. `sit`) = 1. | [L134](../../src/Game/Content/Bases/GenericScripts.cpp#L134) |
| `set_segment` | 0: segment name | str | unset (0x42) | Must be one of the 66 names below (case-insensitive); an unknown name leaves the segment unset. | [L138](../../src/Game/Content/Bases/GenericScripts.cpp#L138) |
| `script` | 0: Thorn script file name | str | none | Adds the script to the list of (posture, gender, segment) set by the preceding `set_*` lines. Repeatable. **All three `set_*` keys must come first**: with an unset/unknown value the code indexes beyond its table (undefined behavior, as in retail). Names are not checked for existence. | [L151](../../src/Game/Content/Bases/GenericScripts.cpp#L151) |

Valid `set_segment` names ([GenericScripts.cpp:64](../../src/Game/Content/Bases/GenericScripts.cpp#L64)): `FIDGET`, `A01aG`, `A02aG`, `A02cG`, `A02dG`, `A02eB`, `A03aG`, `A04aG`, `C01aR`, `D01aN`, `D01bG`, `D01cG`, `D01dG`, `D01fG`, `D01fGm`, `D01hG`, `D01kG`, `D01kGm`, `D02aP`, `D02aPm`, `D02bP`, `D02dP`, `D02eP`, `D03aN`, `D04aG`, `D04bB`, `D05aP`, `D05bP`, `D06aG`, `D07aG`, `D07bG`, `F01aB`, `F01bB`, `F01dG`, `F01eG`, `F01fG`, `F01jG`, `F02aP`, `F03aR`, `F03bR`, `F03cR`, `F03dR`, `F04aG`, `F04dG`, `F04fG`, `F04gP`, `F05aG`, `F05bG`, `F05cG`, `F06aP`, `F07aP`, `F07bP`, `F07cP`, `F08dR`, `F08bR`, `F08cR`, `F09bP`, `F10aR`, `F10bR`, `F10bRm`, `W01cG`, `W01bB`, `W02aF`, `W03bB`, `W04bP`, `W04cP`. The set is a fixed table in the code; `FIDGET` is the pool used for idle fidgets.

## `GCSExcl.ini`

`scripts\GCS\GCSExcl.ini` excludes specific scripts for each voice. `LoadGcsExclusions` ([GenericScripts.cpp:718](../../src/Game/Content/Bases/GenericScripts.cpp#L718)) reads only `[GCS_Exclusions]` sections.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `voice` | 0: voice nickname | str | - | Starts (or continues) the exclusion list of this voice (`pub::GetVoiceID`). An empty name leaves the previous voice's id in use. | [L737](../../src/Game/Content/Bases/GenericScripts.cpp#L737) |
| `script` | 0: script name | str | - | Script excluded for the current voice (repeatable). Comparison against `genericScripts.ini` names is case-insensitive and whole-name. A `script` before any `voice` writes through an invalid iterator (retail behavior; real files start with `voice`). | [L748](../../src/Game/Content/Bases/GenericScripts.cpp#L748) |

## Voices: `audio\voices_*.ini`, `missions\voice_properties.ini`

### Voice line durations (`voices_space_male.ini`, `voices_space_female.ini`, `voices_recognizable.ini`)

Read by `LoadVoiceLines` ([Voices.cpp:37](../../src/Game/Content/Comms/Voices.cpp#L37)) and sorted by (voice, message) so that comm lengths can be looked up. The three files share the voice table.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `[Voice]` `nickname` | 0: voice nickname | str | previous voice (0 at file start) | Selects the voice to which the following `[Sound]` sections belong (`pub::GetVoiceID`). | [L48](../../src/Game/Content/Comms/Voices.cpp#L48) |
| `[Sound]` `msg` | 0: message nickname | nick | 0 | Voice message id (`pub::GetNicknameID`). | [L58](../../src/Game/Content/Comms/Voices.cpp#L58) |
| `[Sound]` `duration` | 0: seconds | float | -1.0 | Length of the line. A `[Sound]` section whose duration stayed exactly -1.0 is dropped. | [L60](../../src/Game/Content/Comms/Voices.cpp#L60) |

### Voice properties (`[mVoiceProp]`)

Read from the same three voice files **and** from `missions\voice_properties.ini` by `LoadVoiceProperties` ([Voices.cpp:103](../../src/Game/Content/Comms/Voices.cpp#L103)). A section for a voice that already has a record updates that record; flags and counts are merged.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `voice` | 0: voice nickname | str | none | **Put `voice` first.** Later keys need the record it selects. Without `voice`, both retail and the decomp dereference a null pointer. | [L121](../../src/Game/Content/Comms/Voices.cpp#L121) |
| `gender` | 0 | str | no flag | `male` (case-insensitive) sets flag 0x1; `female` (**case-sensitive**) sets 0x2; other words do nothing. | [L148](../../src/Game/Content/Comms/Voices.cpp#L148) |
| `supports_roles` | 0...: role words | str | none | Case-sensitive words, each ORs flags: `combat_lev_1` 0x4000, `combat_lev_2` 0x4, `combat_lev_3` 0xc004, `scan` 0x8, `hail_hailee` 0x10, `hail_dock` 0x20, `dockrequest_dock` 0x40, `dockrequest_docker` 0x80, `behavior` 0x100, `misc_chatter` 0x200, `fidget` 0x400, `combat_dock` 0x800, `random_mission_ship` 0x1000, `mission_commission` 0x2000. Other words are ignored. | [L157](../../src/Game/Content/Comms/Voices.cpp#L157) |
| `permutation_count` | 0: message nickname<br>1: count | nick<br>int | none | How many variants (permutations) of that message exist for the voice; a repeated nickname keeps the first count. | [L193](../../src/Game/Content/Comms/Voices.cpp#L193) |

## `PTough.ini`

`missions\PTough.ini` maps net worth to player rank ("toughness"). `LoadPlayerToughnessScale` ([ContentPlayerStateLoad.cpp:129](../../src/Game/Content/Core/ContentPlayerStateLoad.cpp#L129)) reads only the first `[PlayerToughnessScale]` section.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `ptough_graph_pt` | 0: experience (net worth)<br>1: toughness (rank) | int, int | none | One graph point. Repeatable. The experience is forced to be non-decreasing (a smaller value is replaced by the previous maximum); toughness is clamped to `1..[Rank] max_level` (default 40 in [decomp_extended.md](decomp_extended.md#rank)). In multiplayer the table is extended past the last point by repeated `x + x/8` steps until it exceeds 999,999,999, with toughness equal to the table index. | [L145](../../src/Game/Content/Core/ContentPlayerStateLoad.cpp#L145) |

## Base NPC records (`bribe`, `know`, `rumor`)

These keys appear inside the `[GF_NPC]` sections of `missions\mBases.ini` (see [systems-and-bases.md](systems-and-bases.md#54-gf_npc-pass-2) for the full `[GF_NPC]` section); the parsers are in [BaseNpcRecords.cpp](../../src/Game/Content/Bases/BaseNpcRecords.cpp). Reputation levels (`level` below) index `[Bar] rumor_reputation_level_0..3` (defaults `0.0, 0.2, 0.4, 0.6`), and bribes are offered below `[Bar] bribe_target_reputation` (default `0.6`). A `rumor`/`rumor_type2` entry stores at most **8** rumor IDs (bounds-checked in the decomp), with weight `0x40` when bounded on both ends (`from > 0` and `to < 42`) or `(level + 1) * 5` otherwise.

## Story stage names

The NPC keys `rumor` and `rumor_type2` and the `rank_diff` key in `RankDiff.ini` use the names in `CONTENT_STAGE_NAMES` ([ContentStageNames.cpp:9](../../src/Game/Content/Core/ContentStageNames.cpp#L9)). Names are case-insensitive. The values match `MissionNum` in saved games.

For example, `MissionNum = 18` means the player has finished Mission 5 and is in free flight. Stage 19 loads Mission 6 and stage 20 records acceptance. The game skips stage 6, so use the values below when editing a save.

| Name | Value | Name | Value | Name | Value |
|---|---|---|---|---|---|
| `base_0_rank` | 0 | `mission_01a_loaded` | 1 | `mission_01a_accepted` | 2 |
| `mission_01b_loaded` | 3 | `mission_01b_accepted` | 4 | `freetime_01_02` | 5 |
| `mission_02_loaded` | 7 | `mission_02_accepted` | 8 | `freetime_02_03` | 9 |
| `mission_03_loaded` | 10 | `mission_03_accepted` | 11 | `freetime_03_04` | 12 |
| `mission_04_loaded` | 13 | `mission_04_accepted` | 14 | `freetime_04_05` | 15 |
| `mission_05_loaded` | 16 | `mission_05_accepted` | 17 | `freetime_05_06` | 18 |
| `mission_06_loaded` | 19 | `mission_06_accepted` | 20 | `freetime_06_07` | 21 |
| `mission_07_loaded` | 22 | `mission_07_accepted` | 23 | `freetime_07_08` | 24 |
| `mission_08_loaded` | 25 | `mission_08_accepted` | 26 | `freetime_08_09` | 27 |
| `mission_09_loaded` | 28 | `mission_09_accepted` | 29 | `freetime_09_10` | 30 |
| `mission_10_loaded` | 31 | `mission_10_accepted` | 32 | `freetime_10_11` | 33 |
| `mission_11_loaded` | 34 | `mission_11_accepted` | 35 | `freetime_11_12` | 36 |
| `mission_12_loaded` | 37 | `mission_12_accepted` | 38 | `freetime_12_13` | 39 |
| `mission_13_loaded` | 40 | `mission_13_accepted` | 41 | `mission_end` | 42 |

(The value 6 is unused.)
