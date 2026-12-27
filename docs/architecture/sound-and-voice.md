---
title: Sound, music and voice
summary: How the client plays the sounds, music and voice lines of the INI files, what decides which of them are heard, how music is chosen in space and on bases, and how a radio message is built.
cover: media/sound-and-voice/cover.svg
schematic: media/sound-and-voice/schematic.svg
tags: [Modding, Missions, Multiplayer]
audience:
  - modders
  - contributors
symbols:
  - PlayClientSoundArch
  - TickClientSoundMixer
  - CSoundManager::MixerTick
  - CSoundStreamer
  - SystemMusic
  - ApplyLocationAudio
  - CGcsConversationManager
  - PickVoiceLine
  - CHUD_Receiver
depends_on: []
pipeline_test: false
---

## Scope

This guide documents the path of a sound from its `[Sound]` section to the speakers, the rules for its level, the choice of music and the radio messages between ships. The [last section](#/guide/sound-and-voice?section=adding-sounds-music-and-voice-lines) has INI examples for a new sound, a new music track and a new voice. The [sound and voice tables](../ini/client-audio-misc.md) list every key. [SoundManager and SoundStreamer](../re/audio.md) documents the two engine modules and the file formats.

| Part | Code | Section |
|---|---|---|
| Playback of a `[Sound]` | [[PlayClientSoundArch]], [[TickClientSoundMixer]] | [Nickname to mixer](#/guide/sound-and-voice?section=from-the-nickname-to-the-mixer) |
| Level, range and number of sounds | [[SourceCategoryDB]], [[CSoundManager::MixerTick]] | [What is heard](#/guide/sound-and-voice?section=what-is-heard) |
| Music in space | [[SystemMusic]] | [Music in space](#/guide/sound-and-voice?section=music-in-space) |
| Music and ambience on bases | [[ApplyLocationAudio]] | [Music on bases](#/guide/sound-and-voice?section=music-and-ambience-on-bases) |
| Choice of radio messages on the server | [[CGcsConversationManager]], [[PickVoiceLine]] | [Radio messages](#/guide/sound-and-voice?section=radio-messages) |
| Comm window and playback of messages | [[CHUD_Receiver]] | [Playback of messages](#/guide/sound-and-voice?section=playback-of-messages-on-the-client) |
| Options and settings | [[LoadClientSoundCfgINI]] | [Settings](#/guide/sound-and-voice?section=settings) |

All stock values are those of version 1.1. Levels are in decibels: 0 dB is the level of the file and -96 dB is silence.

## From the nickname to the mixer

`[Data] sounds` in `freelancer.ini` names the files with `[Sound]` sections. The key can be repeated. Each section becomes an archetype with its `nickname` as key, and a later section with the same nickname replaces the earlier one. Other files name a sound by this nickname, for example `one_shot_sound` of a gun or `snd_effect` of an [effect](#/guide/alchemy-effects?section=effect-lookup-from-ini-nickname-to-alchemy-effect).

```mermaid
flowchart TD
  Ini["[Sound] in sounds.ini, music.ini, ..."] --> Arch["CClientSoundArch<br/>file, range, attenuation, type"]
  Voice["[Voice] [Sound] in voices_*.ini"] --> Msg["CVoiceMsg<br/>one voice line"]
  Arch --> Play["PlayClientSoundArch"]
  Msg --> Play
  Play -->|streamer = true| Stream["CStreamedSource"]
  Play -->|with a position| Spatial["CSpatialSource"]
  Play -->|without a position| Flat["CSoundSource"]
  Stream --> Streamer["SoundStreamer.dll"]
  Spatial --> Tick["TickClientSoundMixer<br/>each frame: level, range, score"]
  Flat --> Tick
  Tick --> Mixer["SoundManager.dll<br/>one DirectSound buffer per heard sound"]
  %% anchor Arch -> LoadClientSoundArchINI
  %% anchor Msg -> CVoiceProfile::LoadClientVoicesINI
  %% anchor Play -> PlayClientSoundArch
  %% anchor Tick -> TickClientSoundMixer
  %% anchor Mixer -> CSoundManager::MixerTick
  %% anchor Streamer -> CSoundStreamer
```

[[PlayClientSoundArch]] creates one source for each playing sound. The caller decides whether the source has a position. A gun shot has the position of the gun; a button click has none.

:::excerpt PlayClientSoundArch
from: if \(arch->IsStreamer\(\)
to: source = new CSoundSource\(true\);
caption: The kind of source depends on streamer in the [Sound] section and on the caller.
:::

| | 2D sound | 3D source | Stream |
|---|---|---|---|
| Used for | interface, voice lines, sounds of the own cockpit | weapons, engines, explosions, stations | music and ambience, sound of cutscenes |
| Position | none, or left to right only | moves with its object | none |
| `range` | no effect | sets the audible distance | no effect |
| Loading | whole file at the first use | whole file at the first use | read during playback |
| Counts towards the sound limit | yes | yes | no |

Background music and ambience are always streamed, also without `streamer = true`. A 3D source is panned from left to right when its section has `is_2d = true` or when the option for 3D sound is off. Its `range` still applies then.

A file is loaded when a source first needs it, or in advance when the `[Archetype]` section of a system names it. If the file is missing, the log has the line `Sound filename "..." not found` and nothing plays.

> **Original bug, fixed in the decomp:** [EN-229](../retail_bugs_fixed.md#en-229)
>
> A cut or damaged wave file crashes or hangs the game.

## What is heard

### Level

The level of a source is the sum of four values:

- `attenuation` of the `[Sound]` section, from -96 to 0.
- The attenuation that the caller passes, for example the fade of a music track.
- The volume option of the category that `type` selects. Half of the slider is -10 dB, a quarter -20 dB.
- The ducking of the category.

| `type` | Volume option | Lowered while a message to the player plays |
|---|---|---|
| `normal` | sound effects | yes |
| `ambience` | music | yes |
| `music` | music | yes |
| `interface` | sound effects | no |
| `voice` | dialogue | no |

A track that plays as background music gets the music volume whatever its `type` is.

Ducking lowers sounds to make a voice audible. While the comm window shows a message to the player, effects, ambience and music fade by -9 dB in 0.2 s and return in 0.75 s (`ducking_spaceflight_*` in `audio\SoundCFG.ini`). In cutscenes the values are -10 dB and 0.25 s (`ducking_rtc_*`).

### Distance

`range = min, max` sets the distances of a 3D source in metres. Up to `min` the sound has its full level. Beyond it, the level falls by 6 dB for each doubling of the distance. At `max` the sound ends. A section without `range` uses 10 and 500 m, and a `range` with one value uses 30 times this value as `max`.

:::media media/sound-and-voice/range_level.svg
caption: Level of a gun shot (fire_laser1) and an engine loop (engine_li_fighter_loop) over the distance. Both end at about -18 dB.
alt: Two falling curves. The engine loop starts to fall at 30 m and ends at 250 m, the gun shot starts to fall at 60 m and ends at 500 m.
:::

The listener is the camera. Its distance to the player's ship is part of the distance to every other sound.

:::media media/sound-and-voice/range.png
caption: A fight around the player, seen from above. Four ships are inside the range of an engine loop. The shots of the other four are at the limit of the range of a gun shot or beyond it.
alt: Three circles of 250, 300 and 500 m around the player's ship. Four boxes with ships lie inside the inner circle and four near or outside the outer circle.
recipe: tools/harnesses/fl_probe/scenarios/scene_sound_range.ini
:::

### Number of sounds

[[TickClientSoundMixer]] gives each audible source a score in each frame. A 2D sound has the score 100. A 3D source has a score from its distance and `min`: 0 at `min`, about -9 at eight times `min`. The attenuation of the sound has no influence, so a quiet sound close to the listener has a higher score than a loud one far away. With equal scores the newer sound is first.

:::excerpt SubmitSources
from: Vc6Sort::Sort
to: sources\.resize\(maxVoices\);
caption: The sources with the highest scores go to the mixer.
:::

Two limits apply. The option for the total sound elements sets how many sources the client passes on. `maxSoundChannels` in the `[SoundManager]` section of `dacom.ini` sets how many of them SoundManager.dll plays. It is 128, more than the option allows. The original value is 24, so there the option has no effect above 24.

A source that is out of range or over the limit continues silently. When it is heard again, it plays from the position that it has reached by then.

> **Original bugs, fixed in the decomp:** [CB-138](../retail_bugs_fixed.md#cb-138), [CB-262](../retail_bugs_fixed.md#cb-262)
>
> - **CB-138.** The firing sound of a launcher with several barrels is too quiet, because each barrel counts as a launcher of its own.
> - **CB-262.** The sound of a collision depends on the distance from the centre of the system, so nearly every bump sounds like a heavy crash.

## Music in space

The `[Music]` section of a system file names three tracks: `space`, `danger` and `battle`. [[SystemMusic]] on the client chooses one of them for the player. The server has no part in the choice except for the music of a mission.

| State | Condition | Track |
|---|---|---|
| Battle | The player and a hostile object hit each other, or the player fires with a hostile object as target | `battle` |
| Danger | The scanner shows a hostile object. The check runs every 2 s. | `danger` |
| Space | Neither of the two | `Music` of the smallest zone around the player that has one, else `space` |
| Silent | The player jumps to another system, without danger or battle | none |
| Override | A mission has set an override track | the track of the mission |

A new state lasts at least 10 s (`MUSIC_CROSS_FADE_DELAY` in `constants.ini`). Each further hit in a battle starts these 10 s again. During the first 10 s of the danger state, a hit does not start the battle track. A state whose track is missing is silent.

Members of the player's group are not hostile for the music. In the original they can be, because of their reputation.

:::media media/sound-and-voice/music_states.svg
caption: Levels of the three Liberty tracks in New York while a hostile fighter arrives, attacks and is destroyed. The tracks fade in and out over 3 s.
alt: The space track plays for 12 seconds, then the danger track until second 35, then the battle track until second 53, then the space track again. Neighbouring tracks overlap for 3 seconds.
:::

At a change the old track fades to silence while the new one starts from its beginning and fades in. Both take `music_fade_time` of `SoundCFG.ini` (3 s). If the new state has the same track, it plays on.

A zone track is a sound for a place in most stock systems: `zone_field_debris` and `zone_badlands` have `type = ambience`, but they replace the space track and use the music volume. A debris field with such a zone has no music besides it until the state changes to danger.

### Music of a mission

`Act_PlayMusic = space, danger, battle, override, fade, once` replaces the tracks for one player. `none` leaves the track of the system. The fourth track has priority over all states. `Act_PlayMusic = no_params` restores the system's music. The server sends the values to the client, which applies them in [[StarSysSetMusicOverride]]. The [mission actions](../ini/missions-actions.md) page has the details.

When the player's ship is destroyed, the server sets `music_death` as override track in the same way.

## Music and ambience on bases

`[Room_Sound]` in a room file has two keys, `music` and `ambient`. [[ApplyLocationAudio]] applies both when the player enters the room:

```ini
[Room_Sound]
music = music_manhattan, oneshot
ambient = ambience_cityscape_heavy
```

- Without `oneshot`, the track repeats. If the next room names the same track, it plays on.
- With `oneshot`, the track plays once after the landing. When the player returns to the room from another room, it is silent.
- A room without `music` is silent. The equipment dealer on Manhattan has only `ambient`.

The change uses `music_fade_time` as in space. During a cutscene in a room, music and ambience fade by `ducking_rtc_down_by`.

> **Original bug, fixed in the decomp:** [CB-172](../retail_bugs_fixed.md#cb-172)
>
> The slider for the music volume plays no test sound after the music of a base has ended.

## Radio messages

A radio message is a list of short voice lines that play one after another. The server chooses the speaker, the voice and the lines. The client has the audio and plays it. No audio is sent.

```mermaid
sequenceDiagram
  participant Event as Game event
  participant Gcs as CGcsConversationManager
  participant Line as CGcsLine
  participant Server as Server.dll
  participant Client as CHUD_Receiver
  Event->>Gcs: ship attacks, asks to dock, ...
  Gcs->>Gcs: category allowed near this place?
  Gcs->>Line: role in the voice? pick numbered lines
  Line->>Server: SendComm: sender, receiver, voice, line IDs
  Server->>Client: to the receiver and to players within 10 km
  Client->>Client: queue, priority, distance
  Client->>Client: play the lines one after another
  Client-->>Gcs: end of the message (single player)
```

Single player uses the same path. Only the end of a message differs: the client of a single player game reports it. A multiplayer server waits for the sum of the durations plus 1.25 s.

### Voices and lines

A ship gets its voice from `voice` of its `[NPC]` in a mission, otherwise at random from the `voice` keys of its faction in `faction_prop.ini`. The `[Voice]` section and its `[Sound]` sections define the lines. Client and server read different keys of them:

| Key | Section | Read by | Effect |
|---|---|---|---|
| `msg` | `[Sound]` | both | Name of the line |
| `file` | `[Sound]` | client | Audio file. It has no effect when `DATA\AUDIO\<voice>.utf` exists. |
| `priority` | `[Sound]` | client | [Order of messages](#/guide/sound-and-voice?section=playback-of-messages-on-the-client) |
| `attenuation` | `[Sound]` | client | Level of the line |
| `duration` | `[Sound]` | server | Length in seconds. The server uses 5 s for a message with an unknown line. |
| `script` | `[Voice]` | client | Movement of head and body in the comm window |
| `supports_roles` | `[mVoiceProp]` | server | Kinds of messages that the voice can speak |
| `permutation_count` | `[mVoiceProp]` | server | Number of variants of a line |

The server reads durations only from three files with fixed names: `voices_space_male.ini`, `voices_space_female.ini` and `voices_recognizable.ini` in `DATA\AUDIO`. It reads `[mVoiceProp]` from these files and from `missions\voice_properties.ini`. For a voice in two of them, the first value of a key counts.

[[PickVoiceLine]] picks one variant of a line. With `permutation_count = gcs_combat_scream, 8`, the result is one of `gcs_combat_scream_01-` to `gcs_combat_scream_08-`. Low numbers are more likely than high ones. The character at the end belongs to the name: `-` marks a line with falling voice for the end of a sentence, `+` one that continues.

:::excerpt PickVoiceLine
from: int const count = voice->GetPermutationCount
to: \(int\)pick, suffix\);
caption: The number of the variant comes from a cosine of a random angle, which favours low numbers.
:::

A longer message has several parts. A request to dock consists of these lines:

| Part | Line |
|---|---|
| "This is" | `gcs_misc_thisis+` |
| Faction, formation and number of the ship | `msg_id_prefix` of the faction with `_short`, `gcs_refer_formationdesig_NN`, `gcs_misc_number_N`, `gcs_misc_dash`, `gcs_misc_number_N-` |
| "to" and the base | `gcs_misc_to`, `msg_id_prefix` of the base |
| Request | `gcs_dockrequest_request_NN+`, `gcs_dockrequest_todock-` |

The name of a base without `msg_id_prefix` is missing in the message. A faction without it has the line `gcs_refer_faction_player_short`.

### Limits on the server

The server limits the chatter around a place, so that a battle does not fill the channel. [[IsGcsCommAllowed]] compares the time since the last message of the same category within 10 km in the same system.

| Category | Shortest interval | Chance |
|---|---|---|
| Ship destroyed | none | 0.4 |
| Ship damaged | 6 s | 0.05 |
| Enemy in sights | 6 s | 1 |
| Attack, end of battle, flight, friendly fire, new leader | 3 s | 1 |
| Docking granted | 12 s | 1 |
| Patrol or trade report | 30 s | 1 |
| Every other category | 15 s | 1 |

> **Original bug, fixed in the decomp:** [GA-248](../retail_bugs_fixed.md#ga-248)
>
> The server compares only the coordinates, so a message in one system blocks messages at the same place in other systems.

Messages about docking that go to a player have no limit. `[Comm] npc_chatter = false` in [decomp_extended.ini](../ini/decomp_extended.md#comm) turns all of these messages off. Mission dialogue is separate: `Act_SendComm` and `Act_EtherComm` send one named line without these limits.

> **Original bug, fixed in the decomp:** [CB-210](../retail_bugs_fixed.md#cb-210)
>
> The ship's computer says nothing at a jump hole, because the game asks for a voice line that the stock files do not have.

## Playback of messages on the client

[[CHUD_Receiver]] has two channels: one for messages from or to the player, one for messages between others. Both can play at the same time. Each holds up to 16 waiting messages.

:::media media/sound-and-voice/comm_window.png
caption: A Navy pilot speaks to the player. The comm window at the top left shows the head, the name and the faction of the speaker. The voice is the example of the last section.
alt: The player's ship in front of Planet Manhattan with a fighter ahead. At the top left a small window shows a pilot with helmet and mask, above the words King and Liberty Navy.
recipe: tools/harnesses/fl_probe/scenarios/scene_sound_comm.ini
:::

The window opens only for messages to the player from a speaker with a costume. The highest `priority` among the lines of a message decides what happens while its channel is busy:

| Priority | Stock use | While another message plays |
|---|---|---|
| 0 and higher | mission dialogue | Waits. It ends a message with a negative priority. |
| -1, -2 | cargo scans | Waits, and ends a message with a lower priority. It is dropped while a message with a higher priority plays. |
| -3 and lower | combat -4 and -5, docking and patrols -6 | Ends a message with a lower priority and plays after it. Otherwise it is dropped. |

A message that ends another one starts when the channel is free, after the linger time of the ended message (0.5 s for most). A message from a speaker who is too far away ends none.

> **Original bug, fixed in the decomp:** [CB-284](../retail_bugs_fixed.md#cb-284)
>
> A message with a priority of -3 or lower ends a message of lower priority and is then dropped itself. In a battle the player hears neither to the end.

A message to the player has its full level at every distance. For other messages the level depends on the distance between the player's ship and the speaker:

| Message | Level at 0 m | Level at 3,500 m | Beyond |
|---|---|---|---|
| Priority above -3, for example a cargo scan | -2 dB | -16 dB | not played |
| Priority -3 and lower, for example combat | -8 dB | -24 dB | not played |

The values are the keys of `[CommConsts]` in `constants.ini`. The voice is also panned towards the direction of the speaker. While a message to the player plays, messages between others are lowered by another -12 dB (`ducking_comm_down_by`).

An unknown line is skipped with the warning `invalid MSG id` in the log. The other lines of the message play.

## Settings

| Setting | File | Effect |
|---|---|---|
| `[Data] sounds`, `[Data] voices` | `freelancer.ini` | Files with sounds and voices, one key for each file |
| `[CFG]` | `audio\SoundCFG.ini` | Fade time of music, [ducking](#/guide/sound-and-voice?section=level), panning of messages. The [table](../ini/client-audio-misc.md#3-soundcfgini) lists the keys that the game reads. |
| `[Constants] MUSIC_CROSS_FADE_DELAY`, `[CommConsts]` | `constants.ini` | Time between music changes, distances and levels of messages |
| `[SoundManager] maxSoundChannels` | `dacom.ini` | Sounds at the same time (128, original: 24) |
| Dialogue, effects and music volume, 3D sound | options, audio page | Volume of the categories. The effects slider also sets the interface volume, the music slider the ambience volume. |
| Total sound elements | options, video page | Sources that the client passes to the mixer |
| Maximum sound distance | options, video page | Factor for `max` of every `range` |
| Sound detail level | options, video page | Uses `lod1` or `lod2` of a `[Sound]` instead of the sound itself |

The game stores the options in `PerfOptions.ini`; the [table of options](../ini/client-ui-config.md#32-performance-option-keys) has the key names.

`decomp_extended.ini` adds these settings:

| Key | Default | Effect |
|---|---|---|
| `[Sound] inactive_volume` | 0 | Volume while another window has the focus. The original is always silent then. |
| `[Sound] interface_volume_follows_sfx`, `ambience_volume_follows_music` | true | `false` separates these two volumes from the sliders for effects and music. A mod can then add its own sliders, as HD Edition does. |
| `[Sound] sound_elements_min`, `sound_elements_max` | 32, 120 | Ends of the slider for the total sound elements. Original: 8 and 32. |
| `[Sound] load_sound_effects` | true | `false` loads no effects, voices and interface sounds |
| `[Comm] npc_chatter` | true | Radio messages between NPC ships |
| `[Comm] report_complete_in_multiplayer` | false | `true` makes the client report the end of a message to a multiplayer server too. Missions with `Cnd_CommComplete` need it there. |
| `[Comm] broadcast_distance` | 10000 | Distance in metres within which players receive messages between others |

The original looks for the MP3 driver of Windows by a name that current versions do not use. The decomp finds it by both names ([Windows compatibility](../deviations.md#windows-compatibility)).

## Adding sounds, music and voice lines

The files are WAV files with PCM or MP3 data. An `.mp3` file without a RIFF header does not work. Paths start in `DATA`.

### A sound

Add a file of your own to `[Data]` in `freelancer.ini`:

```ini
[Data]
sounds = audio\mod_sounds.ini
```

`audio\mod_sounds.ini` defines a gun shot:

```ini
[Sound]
nickname = mod_shot
file = audio\mod\shot.wav
range = 60, 500
attenuation = -7
crv_pitch = 9
```

`crv_pitch = 9` changes the pitch of each shot at random by up to 9 % of an octave. Use the nickname in the `[Munition]` section of a gun in `weapon_equip.ini`:

```ini
one_shot_sound = mod_shot
```

A mission plays a sound without a position with `Act_PlaySoundEffect = mod_shot`. The keys for engines, thrusters and shields are on the page of the [client archetypes](../ini/client-world-fx-archetypes.md).

> **Original bug, fixed in the decomp:** [CO-092](../retail_bugs_fixed.md#co-092)
>
> A gun with `turret_sound` is silent while its turret turns.

### A music track

```ini
[Sound]
nickname = mod_music_space
type = music
file = audio\mod\space.wav
attenuation = -6
streamer = true
```

The nickname can be used at three places:

| Place | Key |
|---|---|
| System file, for the whole system | `[Music] space = mod_music_space` |
| System file, for a zone | `music = mod_music_space` in the `[Zone]` |
| Room file of a base | `[Room_Sound] music = mod_music_space` |

### A voice and its lines

Add the voice to `audio\voices_space_male.ini`, which both client and server read:

```ini
[Voice]
nickname = mod_pilot
script = SC_MLHEAD_MOTION_WALLA_CASL_000LV_XA_%
script = SC_MLBODY_CHRB_IDLE_SMALL_000LV_XA_07

[Sound]
msg = mod_hello-
file = audio\mod\hello.wav
duration = 3.0
attenuation = -3
priority = 0

[Sound]
msg = gcs_combat_insights_01-
file = audio\mod\insights.wav
duration = 3.0
priority = -4

[mVoiceProp]
voice = mod_pilot
gender = male
supports_roles = combat_lev_1
permutation_count = gcs_combat_insights, 1
```

In a mission, `voice = mod_pilot` in an `[NPC]` section gives the voice to a ship, and this action lets the ship speak to the player:

```ini
Act_SendComm = navy1, Player, mod_hello-
```

With the role `combat_lev_1` the ship also uses the second line when it has an enemy in its sights.

- `msg` stands before `file` in each `[Sound]`.
- `duration` is the length of the file. With a value that is too short, a multiplayer server starts the next message while the line still plays.
- A voice with a role needs a `permutation_count` for each line of this role. Without it, the server sends a message without a valid line and the client plays nothing.
- All `[Sound]` sections of a voice belong in one `[Voice]` block. A second `[Voice]` with the same nickname is ignored together with its lines. `[Voice] extend = mod_pilot` adds lines to a voice in another file, but the server knows their duration only from the three files above.
- Every stock voice has a `.utf` file. A new line for such a voice needs an entry in this file with the ID of the line as name, for example `0x8A1B2C3D`.
