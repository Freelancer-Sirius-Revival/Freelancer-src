# Mission support tables: RTC scripts, voices, generic scripts, NPC records, story data

`Content.dll` uses these tables to place story characters, choose bar scenes and dialogue, time voice lines and set rank thresholds. The tables also define which offers and rumors an NPC can give at each story stage. See [mission scripts](missions.md) for the triggers that start encounters.

## File locations and loading order

At startup, `LoadContentGameTables` ([GameTables.cpp](../../src/Game/Content/Core/GameTables.cpp)) loads the following files once, in order.

1. `audio\voices_space_male.ini`, `audio\voices_space_female.ini`, `audio\voices_recognizable.ini`. Each file gets two passes, first for `[Voice]` and `[Sound]`, then for `[mVoiceProp]`.
2. `missions\empathy.ini`, `missions\voice_properties.ini`, `missions\formations.ini`, `missions\pilots_population.ini`, `missions\pilots_story.ini`, `missions\npcships.ini`, `missions\npcships_test.ini`, `missions\faction_prop.ini`.
3. `equipment\commodities_per_faction.ini`, `missions\shipclasses.ini`, `ships\shiparch.ini` (second pass), `missions\lootprops.ini`.
4. `scripts\GCS\GCSExcl.ini`, `missions\PTough.ini`, `missions\RankDiff.ini`, `missions\news.ini`.

The loader skips missing files without a message. For tables other than voices, voice properties, `GCSExcl` and `PTough`, see [AI and encounters](ai-and-encounters.md), [random missions](random-missions.md) and [systems and bases](systems-and-bases.md).

`missions\specific_npc.ini` is loaded by the `StoryLauncher` controller ([StoryLauncher.cpp](../../src/Game/Content/Missions/StoryLauncher.cpp)) and `scripts\gcs\genericScripts.ini` by the base-support controller ([BaseSupport.cpp](../../src/Game/Content/Bases/BaseSupport.cpp)).

## RTC scripts (`[CharacterEncounter]` files)

A real-time cutscene (RTC) script sets a bar character's position, Thorn scripts and mission offer. `Act_AddRTC` starts a script during a mission. `Mission_01b` also starts `missions\m01a\M001a_s006x_Li01_02_nrml.ini` and `missions\m01a\rtc_success.ini`. [`CharacterEncounter::Load`](../../src/Game/Content/Bases/RTCScripts.cpp) reads each script.

### `[CharacterEncounter]`

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `Location` | 0: base nickname<br>1: room name | str (31)<br>str (63) | unset | Base and room of the script. It starts only while the player is on this base. `relocate_player` and `start_room` below use this base if they name none. |
| `greet`, `walkup`, `action`, `offer`, `decision`, `accept`, `decline`, `reject` | 0: Thorn script name | str (63) | none | Script played at this stage of the encounter. `decline` and `reject` are the same stage. If a stage has several lines, the first one counts. |
| `autoplay` | none | - | false | If the key is present (with any value), the scene starts when the player enters the room. Without it, the player has to click the character. |
| `mission_text_id` | 0: string id | int | 0 | Text of the mission the character offers. |
| `nooffer_text_id` | 0: string id | int | - | Has no effect. |
| `relocate_player` | 0: room name or `Spaceflight`<br>1: base nickname (optional) | str (63)<br>str | 0 | Room to which the player is moved when the script runs, and optionally its base. `Spaceflight`: the player is launched into space. |
| `start_room` | 0: room name<br>1: base nickname (optional) | str (63)<br>str | 0 | Room in which the script starts, and optionally its base. |

The loader ignores other keys.

### `[Reserve]`

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `spot` | 0: placement name | str | none | Place in the room that is reserved for the scene: name of a character placement. Repeatable. Unknown names are ignored. |

### `[Char]`

One section per character role, up to 32 in a file. Further sections are left out with an error line. Put `[CharacterEncounter]` with its `Location` before `[Reserve]` and `[Char]`, because the spots are looked up in that room.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `actor` | 0: role name | str (31) | empty | Name of the role. If no `npc` line comes first, the character with this nickname in `specific_npc.ini` plays it. |
| `spot` | 0: placement name | str | -1 | Placement the role stands at. An unknown name is not reported. |
| `npc` | 0: specific NPC nickname | id | none | Selects the character from `specific_npc.ini`; replaces any earlier one. An unknown nickname is ignored. |
| `fidget` | 0: fidget script name | str | empty | Idle animation script. |

## `specific_npc.ini`

`missions\specific_npc.ini` defines the named story characters; read once by `CStoryLauncher` ([StoryLauncher.cpp](../../src/Game/Content/Missions/StoryLauncher.cpp)). Every `[NPC]` section becomes a character description via `LoadNpcCharacterDesc` ([NpcArchetypes.cpp](../../src/Game/Content/NPCs/NpcArchetypes.cpp)); a repeated nickname keeps the first. The same keys are used for the character records of `mBases.ini` (`[GF_NPC]`, [systems-and-bases.md](systems-and-bases.md)). Give every record a body, a voice and an individual name; missing ones are not reported.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `nickname` | 0 | id | empty | Nickname of the character. `actor` and `npc` of a `[Char]` section name it. |
| `base_appr` | 0: costume nickname | str | none | Costume of the character: sets its whole appearance and replaces parts given before. Later keys such as `head` and `body` replace single parts. An unknown name has no effect. |
| `head` | 0: body-part nickname | str | 0 | Head of the character. |
| `body` | 0 | str | 0 | Body of the character. |
| `lefthand`, `righthand` | 0 | str | 0 | Hands of the character. |
| `accessory` | 0: accessory nickname | str | none | Accessory of the character. Repeatable, at most 8. |
| `voice` | 0: voice nickname | str | 0 | Voice of the character. |
| `individual_name` | 0: string id | int | 0 | Id of the text with the character's name. |
| `affiliation` | 0: faction nickname | str | `0xFFFFFFFF` | Faction of the character. |

## Generic bar scripts (`genericScripts.ini`)

`scripts\gcs\genericScripts.ini` lists the Thorn scripts bar characters pick for idle/"fidget" behaviour. Read by `LoadGenericScripts` ([GenericScripts.cpp](../../src/Game/Content/Bases/GenericScripts.cpp)) once per base-support controller. Only `[GenericScripts]` sections are read; the `set_*` values are unset at the start of every section.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `set_gender` | 0 | str | unset | Gender of the characters that use the `script` lines below. `male`: male. Any other word: female. |
| `set_posture` | 0 | str | unset | Posture of the characters that use the `script` lines below. `stand`: standing. Any other word: sitting. |
| `set_segment` | 0: segment name | str | unset | Part of a bar conversation in which the `script` lines below are used: one of 66 names ([list](missions-support.md#generic-bar-scripts-genericscriptsini)). Upper and lower case do not matter. After an unknown name, `script` lines are ignored. |
| `script` | 0: Thorn script file name | str | none | Script for the posture, gender and segment set above it. Repeatable. **All three `set_*` keys must come first**, because without them the line is ignored and logged ([crash offset 63a98](../crash_offsets.md)). The game does not check if the script exists. |

Valid `set_segment` names: `FIDGET`, `A01aG`, `A02aG`, `A02cG`, `A02dG`, `A02eB`, `A03aG`, `A04aG`, `C01aR`, `D01aN`, `D01bG`, `D01cG`, `D01dG`, `D01fG`, `D01fGm`, `D01hG`, `D01kG`, `D01kGm`, `D02aP`, `D02aPm`, `D02bP`, `D02dP`, `D02eP`, `D03aN`, `D04aG`, `D04bB`, `D05aP`, `D05bP`, `D06aG`, `D07aG`, `D07bG`, `F01aB`, `F01bB`, `F01dG`, `F01eG`, `F01fG`, `F01jG`, `F02aP`, `F03aR`, `F03bR`, `F03cR`, `F03dR`, `F04aG`, `F04dG`, `F04fG`, `F04gP`, `F05aG`, `F05bG`, `F05cG`, `F06aP`, `F07aP`, `F07bP`, `F07cP`, `F08dR`, `F08bR`, `F08cR`, `F09bP`, `F10aR`, `F10bR`, `F10bRm`, `W01cG`, `W01bB`, `W02aF`, `W03bB`, `W04bP`, `W04cP`. `FIDGET` is the pool used for idle fidgets.

## `GCSExcl.ini`

`scripts\GCS\GCSExcl.ini` excludes specific scripts for each voice. `LoadGcsExclusions` ([GenericScripts.cpp](../../src/Game/Content/Bases/GenericScripts.cpp)) reads only `[GCS_Exclusions]` sections.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `voice` | 0: voice nickname | str | - | Voice that does not use the `script` lines below. A voice can appear several times. With an empty name, the lines below still belong to the previous voice. |
| `script` | 0: script name | str | - | Script that the current voice never uses. Repeatable. Write the whole name as in `genericScripts.ini`; upper and lower case do not matter. A `script` line before any `voice` line is ignored and logged ([crash offset 63a98](../crash_offsets.md)). |

## Voices: `audio\voices_*.ini`, `missions\voice_properties.ini`

### Voice line durations (`voices_space_male.ini`, `voices_space_female.ini`, `voices_recognizable.ini`)

Read by `LoadVoiceLines` ([Voices.cpp](../../src/Game/Content/Comms/Voices.cpp)) and sorted by (voice, message) so that comm lengths can be looked up. The three files share the voice table.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `[Voice]` `nickname` | 0: voice nickname | str | previous voice (0 at file start) | Voice to which the `[Sound]` sections below belong. |
| `[Sound]` `msg` | 0: message nickname | nick | 0 | Nickname of the voice message. |
| `[Sound]` `duration` | 0: seconds | float | -1.0 | Length of the voice line in seconds. A `[Sound]` section without this key is ignored. |

### Voice properties (`[mVoiceProp]`)

Read from the same three voice files **and** from `missions\voice_properties.ini` by `LoadVoiceProperties`. A section for a voice that already has a record updates that record; flags and counts are merged.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `voice` | 0: voice nickname | str | none | Voice that the keys below describe. **Put `voice` first**, because keys before it are ignored and logged. |
| `gender` | 0 | str | no flag | Gender of the voice: `male` or `female`. NPC pilots get a voice of their own gender. Write `female` in lower case, because other spellings are not recognised. Other words have no effect. |
| `supports_roles` | 0...: role words | str | none | Kinds of radio lines that this voice has: `combat_lev_1`, `combat_lev_2`, `combat_lev_3` (includes levels 1 and 2), `scan`, `hail_hailee`, `hail_dock`, `dockrequest_dock`, `dockrequest_docker`, `behavior`, `misc_chatter`, `fidget`, `combat_dock`, `random_mission_ship`, `mission_commission`. Several words are separated by commas. Write them in lower case, because other words are ignored. |
| `permutation_count` | 0: message nickname<br>1: count | nick<br>int | none | Number of variants of a message that this voice has: `<message>, <number>`. The game picks one at random. If a message is repeated, the first number counts. |

## `PTough.ini`

`missions\PTough.ini` maps [net worth](../architecture/economy-and-dealers.md#net-worth) to player rank ("toughness"). `LoadPlayerToughnessScale` ([ContentPlayerStateLoad.cpp](../../src/Game/Content/Core/ContentPlayerStateLoad.cpp)) reads only the first `[PlayerToughnessScale]` section.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `ptough_graph_pt` | 0: net worth (cash and value of all assets)<br>1: toughness (rank) | int, int | none | Rank of a player by net worth: `<net worth>, <rank>`. Repeatable, with rising net worth. Rank is limited to `1..[Rank] max_level` (default 40, [decomp_extended.md](decomp_extended.md#rank)). A net worth below the previous one is raised to it. Multiplayer: further ranks are added after the last line, each with a net worth one eighth higher, up to 999,999,999. Without the file they start at a net worth of 1. |

## Base NPC records (`bribe`, `know`, `rumor`)

These keys appear inside the `[GF_NPC]` sections of `missions\mBases.ini` (see [systems-and-bases.md](systems-and-bases.md#54-gf_npc-pass-2) for the full `[GF_NPC]` section); the parsers are in [BaseNpcRecords.cpp](../../src/Game/Content/Bases/BaseNpcRecords.cpp). Reputation levels (`level` below) index `[Bar] rumor_reputation_level_0..3` (defaults `0.0, 0.2, 0.4, 0.6`), and bribes are offered below `[Bar] bribe_target_reputation` (default `0.6`). A `rumor`/`rumor_type2` entry stores at most **8** rumor IDs. Its weight is 64 when it is bounded on both ends (`from > 0` and `to < 42`) and `(level + 1) * 5` otherwise.

## Story stage names

The NPC keys `rumor` and `rumor_type2` and the `rank_diff` key in `RankDiff.ini` use the names in `CONTENT_STAGE_NAMES` ([ContentStageNames.cpp](../../src/Game/Content/Core/ContentStageNames.cpp)). Names are case-insensitive. The values match `MissionNum` in saved games.

No stage has the value 6. For example, `MissionNum = 18` means the player has finished Mission 5 and is in free flight. Stage 19 loads Mission 6 and stage 20 records acceptance.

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
