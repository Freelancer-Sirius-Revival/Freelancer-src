---
title: Sound and voice
summary: 3D audio, streaming, dialogue and radio chatter.
icon: sound
order: 13
guides: [sound-and-voice]
---
SoundManager.dll mixes short effects and 3D sources through DirectSound ([[CSoundManager]]). SoundStreamer.dll streams music and longer dialogue ([[CSoundStreamer]]). The client looks up `[Sound]` definitions by nickname in [[PlayClientSoundArch]]. For NPC radio chatter, the server's GCS conversation system in Content.dll selects lines for the speaker's voice and sends them to players as comm messages.

## Entry points
- [[CSoundManager]]: mixing, listener position, 3D sources and reverb.
- [[CSoundStreamer]]: the streaming component for music and voice-over.
- [[StreamingSound]]: opens and decodes a stream and refills its buffer.
- [[PlayClientSoundArch]]: plays a client sound archetype.
- [[Archetype::ISound]]: the sound interface of client archetypes.
- [[CGcsConversationManager]]: starts the radio conversation for a game event and deletes it when it is finished.
- [[PickVoiceLine]]: selects a numbered line for a given voice.
- [[LoadVoiceLines]]: reads the durations of the voice lines.

## Modules
- SoundManager: sound effects and 3D sources.
- SoundStreamer: music and streamed dialogue.
- Freelancer: sound archetypes, voices and the comm window in `src/Freelancer/Client/Common/Audio` and [[src/Freelancer/Client/Space/HUD/HUDComm.cpp]].
- Content: radio chatter and voice data in `src/Game/Content/Comms`.

## Data files
- DATA/AUDIO/sounds.ini [Sound]: sound effects. Other sound files, including `music.ini` and `engine_sounds.ini`, use the same format.
- DATA/AUDIO/voices_space_male.ini [Voice] [Sound] [mVoiceProp]: the voices of NPC pilots and their lines.
- DATA/AUDIO/soundcfg.ini [CFG]: music fade and the mixing values.
- DATA/MISSIONS/voice_properties.ini [mVoiceProp]: properties of the voices Content uses.
