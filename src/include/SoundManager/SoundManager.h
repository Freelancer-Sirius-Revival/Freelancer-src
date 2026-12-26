// The interfaces of soundmanager.dll: ISoundManager, which mixes the sounds, ISoundArchetype, the
// samples of a sound, and ISoundSource, a playing sound, which the client implements. See
// docs/re/audio.md.
//
// Retail: soundmanager.dll.

#pragma once

#include "DACOM/DACOM.h"
#include "Math/Math3D.h"
#include "SDK/DSound8.h"

// Options of ISoundManager::StartupDevice. The INI keys use2DHW, use3DHW, useEAX,
// rightHandedCoordinates, createAll2DInSoftware, 3D_SW_Algorithm (USER, BASIC, LIGHT, FULL, NONE)
// and useNoHW in [SoundManager] and [AudioProperties] change them.
enum SoundManagerFlag
{
    SOUND_FLAG_HW2D = 0x1,
    SOUND_FLAG_HW3D = 0x2,
    SOUND_FLAG_EAX = 0x4,
    SOUND_FLAG_RIGHT_HANDED = 0x10,
    SOUND_FLAG_ALL2D_IN_SOFTWARE = 0x20,
    SOUND_FLAG_ALG_USER = 0x40,
    SOUND_FLAG_ALG_BASIC = 0x80,
    SOUND_FLAG_ALG_LIGHT = 0x100,
    SOUND_FLAG_ALG_FULL = 0x200,
    SOUND_FLAG_ALG_MASK = 0x3C0,
    SOUND_FLAG_ALG_NONE = 0x400,
    SOUND_FLAG_NO_HW = 0x800,
};

// The archFlags of ISoundManager::CreateArchetype*. They select the capabilities of the DirectSound
// buffer.
enum SoundArchetypeFlag
{
    SOUND_ARCH_MUTE3D_AT_MAX_DISTANCE = 0x1, // silent beyond the maximum distance (3D only)
    SOUND_ARCH_FREQUENCY = 0x2,           // the pitch can change
    SOUND_ARCH3D = 0x8,
    SOUND_ARCH_PAN = 0x10,                // not together with SOUND_ARCH3D
    SOUND_ARCH_SOFTWARE = 0x20,           // mixed by the CPU
    SOUND_ARCH_LOOP_NOTIFY = 0x40,         // a notification at the end of the loop
};

struct ISoundSource;

struct SoundInstanceStatus
{
    ISoundSource* PlayKey;      // no reference is added
    unsigned long StatusFlags;
    unsigned long DsCapsFlags;  // the DSBCAPS_ flags of the buffer
};

struct ISoundManagerStatus : IDAComponent
{
    // GR_GENERIC for an index outside the list.
    virtual Genresult DACOM_API GetInstanceStatus(int index, SoundInstanceStatus* out) = 0;
};

// The format of PCM data.
struct SoundFormat
{
    unsigned short Channels;
    unsigned short BytesPerSample;
    unsigned long SamplesPerSec;
    unsigned short BlockAlign; // bytes for one sample of all channels
};

struct ISoundArchetype : IDAComponent
{
    virtual Genresult DACOM_API GetFormat(SoundFormat* out) = 0;
    virtual Genresult DACOM_API GetSamples(void* out) const = 0;         // not supported
    virtual unsigned long DACOM_API GetNumFrames() const = 0;
    virtual float DACOM_API GetGain() const = 0;
    virtual unsigned long DACOM_API GetChannelCount() const = 0;
    virtual unsigned long DACOM_API GetDurationMs() = 0;
    // Not supported.
    virtual Genresult DACOM_API SetSamples(void* unusedA, void* unusedB) = 0;
    virtual Genresult DACOM_API SetGain(float gain) = 0;
    virtual bool DACOM_API IsReady() const = 0;
    // Returns *end.
    virtual Genresult DACOM_API GetLoopRange(unsigned long* start,
                                             unsigned long* end) = 0;
};

// A sound that plays, implemented by the client and given to the manager with AttachPlayKey. The
// manager asks it in every tick where it is, how loud it is and whether it still plays.
// The manager calls the DACOM_API methods up to GetApplyMode, the client the methods after it.
// Sounds without a position return an error from the methods about position, distance, cone and
// velocity.
struct ISoundSource : IDAComponent
{
    // Marks the sound as started and stores the start tick, once.
    virtual unsigned long DACOM_API MarkStarted() = 0;
    // Calls MarkStarted when the start tick is not stored yet.
    virtual unsigned long DACOM_API GetStartTick() = 0;
    // True while the source is in the list of playing sounds.
    virtual bool DACOM_API IsActive() const = 0;
    virtual bool DACOM_API Is3d() const = 0;
    virtual bool DACOM_API IsLooping() const = 0;
    // The ID of the archetype in the sound manager.
    virtual int DACOM_API GetArchID() const = 0;
    // In dB.
    virtual Genresult DACOM_API GetAttenuation(float* out) = 0;
    virtual Genresult DACOM_API GetPitch(float* out) = 0;
    // From -10000 (left) to 10000 (right).
    virtual Genresult DACOM_API GetPan(long* out) = 0;
    // In world space.
    virtual Genresult DACOM_API GetPosition(Vector* out) = 0;
    // 10 when the source sets nothing.
    virtual Genresult DACOM_API GetMinDistance(float* out) = 0;
    // 500 when the source sets nothing. Sounds farther away are not played.
    virtual Genresult DACOM_API GetMaxDistance(float* out) = 0;
    // In degrees, as for DirectSound.
    virtual Genresult DACOM_API GetConeAngles(unsigned long* inside,
                                              unsigned long* outside) = 0;
    virtual Genresult DACOM_API GetConeOrientation(Vector* out) = 0;
    virtual Genresult DACOM_API GetConeOutsideVolume(float* out) = 0;
    virtual Genresult DACOM_API GetVelocity(Vector* out) = 0;
    // An environment number of EAX 2.0.
    virtual Genresult DACOM_API GetEaxEnvironment(unsigned long* out) const = 0;
    // 0 = normal, 1 = relative to the listener.
    virtual Genresult DACOM_API GetSoundMode(unsigned long* out) const = 0;
    // 0 = the 3D settings are applied together once per tick, 1 = at once.
    virtual Genresult DACOM_API GetApplyMode(unsigned long* out) const = 0;
    // extra is an offset in milliseconds. The list of playing sounds holds a reference until Stop.
    virtual bool __thiscall Start(void* arch, int extra) = 0;
    // For streamed sounds, which start here.
    virtual bool __thiscall AltStart(void* arch) = 0;
    virtual void __thiscall Stop() = 0;
    // Moves the start back by offset milliseconds; not for streamed sounds.
    virtual void __thiscall SetStartOffset(int offset) = 0;

    virtual void __thiscall Pause() = 0;
    // Moves the start tick by the length of the pause.
    virtual void __thiscall Resume() = 0;
    // A pause that began at tick 0 is reported as false.
    virtual bool __thiscall IsPaused() const = 0;
    // A looping sound finishes only when it is streamed and has faded out or lost its stream.
    virtual bool __thiscall IsFinished() = 0;
    virtual unsigned long __thiscall GetDurationMs() = 0;
    // The score decides which sounds get a channel.
    virtual void __thiscall ComputeMixerScore(const Vector* listener) = 0;
    // In dB, limited to -96 to 0.
    virtual void __thiscall SetAttenuation(float attenuation) = 0;
    // Limited to -10000 to 10000.
    virtual void __thiscall SetPan(float pan) = 0;
    virtual void __thiscall SetLooping(bool looping) = 0;
    // Does nothing for sounds without a position.
    virtual unsigned long __thiscall SetPosition(const void* position) = 0;

    virtual void __thiscall SetVelocity(const Vector* velocity) = 0;
    // attachHandle is the engine instance that the sound follows, or -1.
    virtual void __thiscall SetPose(int attachHandle, const Transform* pose) = 0;
    // Limited to -100 to 100.
    virtual void __thiscall SetPitch(float pitch) = 0;
    virtual int __thiscall GetAttachHandle() const = 0;

    // True for a streamed sound that has faded out.
    virtual bool __thiscall IsFadedOut() const = 0;
    virtual ~ISoundSource() {}
    // Moves the source with the object it follows, continues a fade and sets the score. False when
    // the sound has ended.
    virtual bool __thiscall Update(const Vector* listener, float deltaSeconds) = 0;
};

// The listener for ISoundManager::MixerTick. A negative return value keeps the current setting. The
// client passes null and sets the listener with SetOrientationFromMatrix, SetListenerPosition and
// SetListenerVelocity.
struct ISoundListenerPose : IDAComponent
{
    virtual int DACOM_API GetOrientation(Vector* outFront, Vector* outUp) = 0;
    virtual int DACOM_API GetPosition(Vector* out) = 0;
    virtual int DACOM_API GetVelocity(Vector* out) = 0;
    virtual int DACOM_API GetDistanceFactor(float* out) = 0;
    virtual int DACOM_API GetDopplerFactor(float* out) = 0;
    virtual int DACOM_API GetRolloffFactor(float* out) = 0;
};

struct ISoundManager : IDAComponent
{
    // The format of the primary buffer. SetPcmFormat does not read BytesPerSample.
    virtual Genresult DACOM_API SetPcmFormat(const SoundFormat& format) = 0;
    virtual Genresult DACOM_API GetPcmFormat(SoundFormat* out) = 0;
    virtual Genresult DACOM_API SetMasterGain(float gain) = 0;
    virtual Genresult DACOM_API SetMaxChannels(unsigned long count) = 0;
    virtual Genresult DACOM_API SetSpeakerConfig(unsigned long index) = 0;
    virtual float DACOM_API GetMasterGain() const = 0;
    virtual unsigned long DACOM_API GetMaxChannels() const = 0;
    virtual unsigned long DACOM_API GetSpeakerConfig() const = 0;
    virtual Genresult DACOM_API SetEaxPreview(int env, float vol, float decay,
                                              float damp) = 0;
    virtual Genresult DACOM_API GetEaxPreview(unsigned int* env, float* vol, float* decay,
                                              float* damp) = 0;
    virtual Genresult DACOM_API SetOrientation(const Vector* front, const Vector* up) = 0;
    // Uses columns 2 (front) and 1 (up).
    virtual Genresult DACOM_API SetOrientationFromMatrix(const Matrix* orient) = 0;
    virtual Genresult DACOM_API SetListenerPosition(const Vector* pos) = 0;
    virtual Genresult DACOM_API SetListenerVelocity(const Vector* vel) = 0;
    virtual Genresult DACOM_API SetDistanceFactor(float value) = 0;
    virtual Genresult DACOM_API SetDopplerFactor(float value) = 0;
    virtual Genresult DACOM_API SetRolloffFactor(float value) = 0;
    // GetOrientationSpace returns what SetOrientation got, GetOrientationMatrix what
    // SetOrientationFromMatrix got.
    virtual Genresult DACOM_API GetOrientationSpace(Vector* front, Vector* up) = 0;
    virtual Genresult DACOM_API GetOrientationMatrix(Matrix* out9) = 0;
    virtual Genresult DACOM_API GetListenerPosition(Vector* out) = 0;
    virtual Genresult DACOM_API GetListenerVelocity(Vector* out) = 0;
    virtual float DACOM_API GetDistanceFactor() const = 0;
    virtual float DACOM_API GetDopplerFactor() const = 0;
    virtual float DACOM_API GetRolloffFactor() const = 0;
    virtual Genresult DACOM_API EaxGetInstance(const void* id, const GUID* set, unsigned long prop,
                                               void* buf, unsigned long cb,
                                               unsigned long* pcb) = 0;
    virtual Genresult DACOM_API EaxSetInstance(const void* id, const GUID* set, unsigned long prop,
                                               void* data, unsigned long cb) = 0;
    virtual Genresult DACOM_API EaxGetPrimary(const GUID* set, unsigned long prop, void* buf,
                                              unsigned long cb, unsigned long* pcb) = 0;
    virtual Genresult DACOM_API EaxSetPrimary(const GUID* set, unsigned long prop, void* data,
                                              unsigned long cb) = 0;
    virtual int DACOM_API CreateArchetypePcm(const SoundFormat& format, unsigned long byteCount, unsigned long loopStart,
                                             unsigned long loopEnd, const void* samples,
                                             unsigned long archFlags) = 0;
    // source is a SoundPcmSource.
    virtual int DACOM_API CreateArchetypeFromSource(const void* source, unsigned long archFlags) = 0;
    // fileSystem is the open WAV file.
    virtual int DACOM_API CreateArchetypeFromWav(IDAComponent* fileSystem,
                                                 unsigned long archFlags) = 0;
    virtual Genresult DACOM_API DestroyArchetype(int id) = 0;
    // The caller gets a reference to an ISoundArchetype.
    virtual Genresult DACOM_API QueryArchetype(int id, void** out) = 0;
    // Adds a reference and inserts the source before index, or at the end.
    virtual Genresult DACOM_API AttachPlayKey(ISoundSource* playKey,
                                              unsigned long index) = 0;
    // Removes every entry of the source.
    virtual Genresult DACOM_API DetachPlayKey(ISoundSource* playKey) = 0;
    // A count of 0 removes all. A null key ends the call with an error; the keys before it stay
    // attached.
    virtual Genresult DACOM_API ReplaceAttachedList(void** keys, unsigned long count) = 0;
    virtual unsigned long DACOM_API GetAttachedCount() const = 0;
    virtual unsigned long DACOM_API GetPlayingCount() const = 0;
    virtual Genresult DACOM_API StartupDevice(HWND hwnd, unsigned long flags) = 0;
    virtual Genresult DACOM_API ShutdownDevice() = 0;
    // The caller gets a reference.
    virtual Genresult DACOM_API GetDirectSound(IDirectSound** out) const = 0;
    virtual unsigned long DACOM_API GetTickCountSlot() const = 0;
    // Writes the number of free hardware buffers. The first word of the record is not written.
    virtual Genresult GetDeviceSnapshot(void* out) = 0;
    // Gives the channels to the sources in the order of the list. listener may be null.
    virtual Genresult DACOM_API MixerTick(ISoundListenerPose* listener) = 0;
    virtual Genresult DACOM_API StopInstanceBuffer(const ISoundSource* playKey) = 0;
    virtual Genresult DACOM_API PlayInstanceBuffer(const ISoundSource* playKey) = 0;
    // Returns the reference count of the archetype, not a result code.
    virtual Genresult DACOM_API GetArchetypeFormat(int id, SoundFormat* out) = 0;
    virtual Genresult DACOM_API GetArchetypeSamples(int id, void* out) = 0;
    virtual unsigned long DACOM_API GetArchetypeFrames(int id) = 0;
    virtual float DACOM_API GetArchetypeGain(int id) = 0;
    virtual unsigned long DACOM_API GetArchetypeChannels(int id) = 0;
    // Not supported; returns GR_OK.
    virtual Genresult DACOM_API SetArchetypeSamples(void* unusedA, void* unusedB, void* unusedC) = 0;
    virtual bool DACOM_API GetArchetypeReady(int id) = 0;
};
