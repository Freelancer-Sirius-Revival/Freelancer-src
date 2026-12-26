// The client's sounds: the [Sound] archetypes, the playing sources, the mixer with its fades, and
// the thruster sound.
//
// The archetypes come from the sounds= files of freelancer.ini [Data]. A source plays an archetype
// (a CClientSoundArch or a CVoiceMsg) through ISoundManager.
//
// Retail: freelancer.exe, Client\cmn\SoundArch.cpp, Sound.cpp and Sound.h.

#pragma once

#include "DACOM/DACOM.h"
#include "Math/Math3D.h"
#include "ISound.h"

struct ICamera;
struct ISoundSource;

// Read every [Sound] of the file; returns the number of new archetypes. With force, an archetype
// that exists already is loaded again even if its file name is the same.
int LoadClientSoundArchINI(const char* fullPath, bool force);
// Null with a warning for an empty or unknown id.
Archetype::ISound* LookupClientSoundArch(const struct IDString* id);
// Take a use of every archetype of the category that has no wav yet. mask is SOUND_PERSIST_SPACE or
// SOUND_PERSIST_GAMEFLOW.
void PreloadClientSoundArchesByCategory(unsigned mask);
// "persistent = space" and "persistent = gameflow".
constexpr unsigned SOUND_PERSIST_SPACE = 0x1;
constexpr unsigned SOUND_PERSIST_GAMEFLOW = 0x2;
// Release one use of every archetype of the category that has no wav. Archetypes that the preload
// did load keep their use.
void UnloadClientSoundArchesByCategory(unsigned mask);

// Release every wav and free the archetypes.
void ShutdownClientSoundArch();

// Acquire creates the wav for the first use; Release destroys it after the last. A null arch gives
// false or 0.
bool AcquireClientSoundArch(Archetype::ISound* arch);
unsigned char ReleaseClientSoundArch(Archetype::ISound* arch);

// The same by id. Returns false for an empty or unknown id.
bool PreloadClientSoundArch(const struct IDString* id);
void UnloadClientSoundArch(const struct IDString* id);

// A positioned source. The caller owns one reference.
ISoundSource* CreateClientSoundSource3D();

// A source without a position. The caller owns one reference.
ISoundSource* CreateClientSoundSource();

class CClientEquippedObj;

// The looping sound of the ship's thrusters. This client's own ship also has an interior sound. The
// ship owns the reference.
ISoundSource* CreateClientThrusterSound(CClientEquippedObj* ship);
// Update the thruster sound: the total thrust sets the volume and the mean position of the
// thrusters is its position. In the first-person view the player's ship uses the interior sound. dt
// is ignored.
void TickClientThrusterSound(ISoundSource* sound, float dt);

// A positioned source that keeps a use of arch, for the sounds of engines. The caller owns the
// reference. arch must not be null.
ISoundSource* CreateClientEquipSoundEmitter(Archetype::ISound* arch);
Archetype::ISound* GetClientEquipSoundEmitterArch(ISoundSource* emitter);

enum SoundKeyFlag : unsigned
{
    SOUND_KEY_LOOP = 0x1,
    SOUND_KEY_SPATIAL = 0x2,
    SOUND_KEY_STREAMER = 0x4,
    SOUND_KEY_COCKPIT = 0x8,   // belongs to the cockpit
};

// How to play a sound.
struct SoundPlayKey
{
    unsigned Offset;      // milliseconds
    unsigned Flags;       // SoundKeyFlag bits
    Vector Position;      // world space; only for SOUND_KEY_SPATIAL
    float AttenuationDB;
};

// Only bit 0 of each value counts.
inline unsigned MakeSoundKeyFlags(unsigned streamer, unsigned spatial, unsigned loop)
{
    return ((streamer & 1) << 2) | ((spatial & 1) << 1) | (loop & 1);
}

// Without a key the sound plays from the start, without a position. A handle in *outHandle carries
// a reference for the caller. altStart only opens the stream of a streamed sound
// (RestartClientStreamedSound starts it).
bool PlayClientSoundArch(Archetype::ISound* arch, const SoundPlayKey* playKey,
                         ISoundSource** outHandle, bool altStart);
// Start arch on a source whose stream is open, at offset in milliseconds. False when it has no
// stream.
bool RestartClientStreamedSound(ISoundSource* handle, Archetype::ISound* arch, int offset);
// False when a source already plays arch.
bool PlayClientSoundArchIfIdle(Archetype::ISound* arch, const SoundPlayKey* playKey,
                               ISoundSource** outHandle);
// Set a source that plays arch back to its start, or start a new one.
void PlayOrRewindClientSoundArch(Archetype::ISound* arch, const SoundPlayKey* playKey, ISoundSource** outHandle);
// Stop every source that plays arch.
void StopClientSoundArch(const Archetype::ISound* arch);
// Stop the background music and ambience and every source that does not play keepArch, and end the
// ducking.
void StopAllClientSoundsExceptArch(const Archetype::ISound* keepArch);
// The same for all sources, with a warning when a source is still alive. Also shrinks the memory
// pools.
void StopAllClientSounds();
void PauseAllClientSounds();
void ResumePausedClientSounds();
int CountClientSoundArchSources(const Archetype::ISound* arch);

// The background source with a reference for the caller; false when there is none.
bool BindClientBackgroundMusic(ISoundSource** outSource);
bool BindClientBackgroundAmbient(ISoundSource** outSource);
// Music that has played to its end is not playing.
bool IsClientBackgroundMusicPlaying();
// Start the background music or ambience and fade out the one before. flags is 0 or SOUND_KEY_LOOP.
// A negative fade means music_fade_time.
constexpr float MUSIC_FADE_DEFAULT = -1.f;
bool SetClientBackgroundMusic(unsigned nicknameID, unsigned flags, float fade);
bool SetClientBackgroundAmbient(unsigned nicknameID, unsigned flags, float fade);
// Fade the background source to targetDB, at rate in dB per second. A target above 1e8 means the
// ducking level of the audio mode, a rate above 1e8 its ducking time.
void FadeClientBackgroundMusic(float targetDB, float rate);
void FadeClientBackgroundAmbient(float targetDB, float rate);

// Update the fades and the listener, and give the loudest sources to ISoundManager. Without a
// camera the listener stays where it is.
void TickClientSoundMixer(const ICamera* camera, float deltaSeconds);

// The camera whose velocity is the listener's velocity.
ICamera* GetClientSoundListenerObject();
void SetClientSoundListenerObject(ICamera* cameraOrNull);

// Only for a positioned source. The angles are in degrees.
void SetClientSoundSourceCone(ISoundSource* sourcePtr, float innerAngle, float outerAngle);
void SetClientSoundSourceConeOutsideVolume(ISoundSource* sourcePtr, float volume);

// Set it after PlayClientSoundArch, which sets the archetype's type.
void SetClientSoundSourceType(ISoundSource* sourcePtr, SoundSourceType type);

// One step of a fade between two levels, with the power changing linearly. *remaining is the time
// left; below 0 no fade runs and the function returns false.
bool ClientSoundFadeDB(float fromDB, float toDB, float dt, float* remaining, float* outDB);

// Lower the volume of all other sounds while a voice speaks in space. Calls are counted.
void PushClientSoundDucking();
void PopClientSoundDucking();

// The volume options, 0..1.
void SetClientAudioMusicVolume(float linear);
void SetClientAudioAmbientVolume(float linear);
void SetClientAudioSfxVolume(float linear);
void SetClientAudioInterfaceVolume(float linear);
void SetClientAudioVoiceVolume(float linear);

// The sound_level_of_detail option: 0 plays every archetype itself, 1 and 2 play the one that its
// `lod1` or `lod2` names. NONE there means silence.
void SetClientSoundLOD(int lod);

Archetype::ISound* GetClientSoundSourceArch(ISoundSource* source);
Archetype::ISound* GetClientSoundArchLinked(Archetype::ISound* arch);
float GetClientSoundArchRandomPitch(Archetype::ISound* arch);
unsigned GetClientSoundArchID(Archetype::ISound* arch);

// Create the wav of arch from the file GetFileName names. parentFs is the .utf of a voice profile
// that contains it, or null for the DATA folder. Returns NO_SM_ARCH_ID when it fails.
int CreateSoundArchWav(const Archetype::ISound* arch, IFileSystem* parentFs);
void DestroyClientSoundWav(int smArchID);
