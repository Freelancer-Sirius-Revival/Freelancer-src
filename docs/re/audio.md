# Audio: SoundManager and SoundStreamer

`SoundManager.dll` plays effects from memory, also at a position in space. `SoundStreamer.dll` plays music, ambience and the sound of cutscenes from a file while it is read. This page documents their startup, the sound formats, the limits and the background volume. [Engine configuration](../ini/engine-dacom.md#9-soundmanager-and-audioproperties) documents the INI keys. The guide [Sound, music and voice](../architecture/sound-and-voice.md) documents which sounds, music and voice lines the game plays.

| Code | Task |
|---|---|
| `src/Engine/SoundManager` | Effects, listener, EAX |
| `src/Engine/SoundStreamer` | Streams |
| `src/Freelancer/Client/Common/Audio` | Sound sources, volumes of the options, voices |

`DALib::Startup` starts the manager first and passes its DirectSound object to the streamer. If the manager fails, the streamer creates its own object. If one of them fails, the player gets a warning and the game continues without it. At shutdown the streamer must be released first.

## SoundManager

The client creates a sound archetype from a WAV file and plays it with an `ISoundSource` of its own. `MixerTick` reads its position, volume and range in each frame and ends the sound when the source is no longer active.

The number of sounds at the same time depends on the free hardware buffers and on `maxSoundChannels`. A sound that is out of range has no buffer.

## SoundStreamer

`CreateStream` opens a WAV file. A worker thread wakes every 40 ms and fills each stream that has less than 0.12 s of sound left. Of the other streams, it also fills the one with the least sound left. The streams are used by the client and the worker, so `SoundStreamer.cpp` locks `m_Lock` before it accesses the lists.

A stopped or finished stream can be started again. The handle is valid until `DestroyStream`.

## Sound formats

Both libraries read RIFF WAVE files. The chunks `fmt ` and `data` are required.

| Chunk | Effect |
|---|---|
| `fact` | Length in samples. The sound ends there |
| `trim` | Number of samples that are cut from the start, for the delay of an MP3 encoder. The streamer ignores a `trim` after `fmt `, `data` and `fact` |

Uncompressed files are played directly. Other formats, such as MP3 in a WAV file, are decoded by the audio codecs of Windows (ACM). For MP3, both libraries first look for the codec `Fraunhofer IIS MPEG Layer-3 Codec`, which Windows contains. The client logs the name of a file that cannot be opened.

## Background volume

DirectSound mutes the game when its window is not active. A positive [`[Sound] inactive_volume`](../ini/decomp_extended.md) creates the buffers with `DSBCAPS_GLOBALFOCUS`, and `UpdateAudioFocus` (`src/Freelancer/Client/Core/EngineSettings.cpp`) lowers the volume of both libraries while the window is inactive. 0.5 lowers it by 6 dB. The volumes of the options do not change.

## Limits

- `ISoundListenerPose` is declared but has no implementation. The client moves the listener with `SetListenerPosition`, `SetListenerVelocity` and `SetOrientationFromMatrix`.
- A lost DirectSound buffer is logged and not restored.
- The interface IDs of DirectSound are those that the original uses. They differ from the ones in the current Windows SDK, so use the constants in `SoundManagerInternal.h`.
