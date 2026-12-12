---
title: Sound and voice
summary: 3D audio, streaming, dialogue and radio chatter.
icon: sound
order: 13
---
Sound has three layers. SoundManager.dll mixes short sounds and 3D sources on DirectSound ([[CSoundManager]]) and SoundStreamer.dll streams music and long dialogue ([[CSoundStreamer]]). The client keeps the `[Sound]` archetypes and plays them by nickname ([[PlayClientSoundArch]]). NPC radio chatter is composed on the server by Content's GCS conversations, which pick voice lines of the speaker's voice and send them to the players as comms.

## Entry points
- [[CSoundManager]]: the sound-effect component: mixing, the listener, 3D sources and reverb.
- [[CSoundStreamer]]: the streaming component for music and voice-over.
- [[StreamingSound]]: one stream: opening, decoding and refilling its buffer.
- [[PlayClientSoundArch]]: plays a client sound archetype.
- [[Archetype::ISound]]: the sound interface of client archetypes.
- [[CGcsConversationManager]]: Content's manager of radio conversations.
- [[PickVoiceLine]]: picks a numbered voice line of a voice.
- [[LoadVoiceLines]]: reads the durations of the voice lines.

## Modules
- SoundManager: sound effects and 3D sources.
- SoundStreamer: music and streamed dialogue.
- Freelancer: sound archetypes, voices and the comm window in `src/Freelancer/Client/Common/Audio` and [[src/Freelancer/Client/Space/HUD/HUDComm.cpp]].
- Content: radio chatter and voice data in `src/Game/Content/Comms`.

## Data files
- DATA/AUDIO/sounds.ini [Sound]: sound effects; `music.ini`, `engine_sounds.ini` and the other sound files have the same form.
- DATA/AUDIO/voices_space_male.ini [Voice] [Sound] [mVoiceProp]: the voices of NPC pilots and their lines.
- DATA/AUDIO/soundcfg.ini [CFG]: music fade and the mixing values.
- DATA/MISSIONS/voice_properties.ini [mVoiceProp]: properties of the voices Content uses.
