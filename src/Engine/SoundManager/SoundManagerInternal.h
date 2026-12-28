// Declarations private to SoundManager.dll: the sound archetype, the sound instances, the
// manager object, and the DirectSound and EAX identifiers it uses.
//
// The ABI that other modules see is src/include/SoundManager/SoundManager.h; the implementation is in
// SoundManager.cpp.
//
// Retail: SoundManager.dll.

#pragma once

#include "DACOM/AggregatedComponent.h"
#include "DACOM/CountedComponent.h"
#include "DACOM/DACOM.h"
#include "SoundManager/SoundManager.h"
#include "SoundManager/AcmMp3Driver.h"
#include "SDK/DSound8.h"
#include <mmreg.h>
#include <aviriff.h>
#include <stddef.h>

#include <list>
#include <vector>

static const char COMPONENT_NAME[] = "SoundManager";

// The IIDs end in E5 60 where the DirectSound SDK has A7 70.
static const GUID CLSID_DIRECT_SOUND = {
    0x47D4D946, 0x62E8, 0x11CF, {0x93, 0xBC, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00}};
static const GUID IID_DIRECT_SOUND_RETAIL = {
    0x279AFA83, 0x4981, 0x11CE, {0xA5, 0x21, 0x00, 0x20, 0xAF, 0x0B, 0xE5, 0x60}};
static const GUID IID_DIRECT_SOUND3D_LISTENER_RETAIL = {
    0x279AFA84, 0x4981, 0x11CE, {0xA5, 0x21, 0x00, 0x20, 0xAF, 0x0B, 0xE5, 0x60}};
static const GUID IID_DIRECT_SOUND3D_BUFFER_RETAIL = {
    0x279AFA86, 0x4981, 0x11CE, {0xA5, 0x21, 0x00, 0x20, 0xAF, 0x0B, 0xE5, 0x60}};
// IID_IDirectSoundNotify (SetupInstanceNotify).
static const GUID IID_DIRECT_SOUND_NOTIFY = {
    0xB0210783, 0x89CD, 0x11D0, {0xAF, 0x08, 0x00, 0xA0, 0xC9, 0x25, 0xCD, 0x16}};

// Failure to query IKsPropertySet only disables EAX.
static const GUID IID_KS_PROPERTY_SET = {
    0x31EFAC30, 0x515C, 0x11D0, {0xA9, 0xAA, 0x00, 0xAA, 0x00, 0x61, 0xBE, 0x93}};
static const GUID DS_PROP_SET_EAX20_LISTENER = {
    0x4A4E6FC0, 0xC341, 0x11D1, {0xB7, 0x3A, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00}};
static const GUID DS_PROP_SET_EAX20_BUFFER = {
    0x4A4E6FC1, 0xC341, 0x11D1, {0xB7, 0x3A, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00}};

// The four words of a PCM format as the archetypes, WavLib and ISoundManager's format calls
// pass it (fmt8).
enum Fmt8Word
{
    FMT8_CHANNELS = 0,
    FMT8_BYTES_PER_SAMPLE = 1,
    FMT8_SAMPLES_PER_SEC = 2,
    FMT8_BLOCK_ALIGN = 3,
    FMT8_WORDS = 4,
};

// The PCM descriptor ISoundManager::CreateArchetypeFromSource reads and hands to
// CSoundArchetype::FillFromPcm.
struct SoundPcmSource
{
    // FillFromPcm's fmt8: channels, bytes per sample, rate, block align.
    unsigned short Format[FMT8_WORDS];
    unsigned long LoopStart;
    unsigned long LoopEnd;
    unsigned long Unused;       // not read
    unsigned long ByteCount;
    void* Samples;
};

class CSoundArchetype final : public CCountedComponent<CSoundArchetype, ISoundArchetype>
{
public:
    CSoundArchetype();
    ~CSoundArchetype();

    IDAComponent* FindInterface(const char* iid);

    Genresult DACOM_API GetFormat(void* out) override;
    Genresult DACOM_API GetSamples(void* out) const override;
    unsigned long DACOM_API GetNumFrames() const override;
    float DACOM_API GetGain() const override;
    unsigned long DACOM_API GetChannelCount() const override;
    unsigned long DACOM_API GetDurationMs() override;
    Genresult DACOM_API SetSamples(void* unusedA, void* unusedB) override;
    Genresult DACOM_API SetGain(float gain) override;
    bool DACOM_API IsReady() const override;
    Genresult DACOM_API GetLoopRange(unsigned long* start, unsigned long* end) override;

    Genresult FillFromPcm(const unsigned short* fmt8, unsigned long byteCount,
                          unsigned long loopStart, unsigned long loopEnd, const void* samples,
                          IDirectSound* directSound, unsigned long flags);
    // The caller opens the file as an IFileSystem and this reads the RIFF straight out of its
    // mapping (WavLibLoad). No path is involved.
    Genresult FillFromWav(IDAComponent* fileSystem, IDirectSound* directSound,
                          unsigned long flags);

    unsigned short GetSamplesPerSec() const { return m_SamplesPerSec; }
    unsigned short GetBlockAlign() const { return m_BlockAlign; }
    unsigned long GetLoopStart() const { return m_LoopStart; }
    unsigned long GetLoopEnd() const { return m_LoopEnd; }
    unsigned long GetFlags() const { return m_Flags; }
    IDirectSoundBuffer* GetBuffer() const { return m_Buffer; }

private:
    unsigned short m_ChannelCount;
    unsigned short m_BytesPerSample;
    unsigned short m_SamplesPerSec;
    unsigned short m_BlockAlign;
    unsigned long m_LoopStart;
    unsigned long m_LoopEnd;
    unsigned long m_NumFrames;
    float m_Gain;
    unsigned long m_DurationMs;
    unsigned long m_Flags;
    IDirectSoundBuffer* m_Buffer;
    bool m_SamplesReady;
};

struct ArchMapEntry
{
    int ID;
    CSoundArchetype* Archetype;
};

// SoundInstance::StatusFlags.
enum InstanceStatus
{
    INSTANCE_HARDWARE = 0x1,      // playing in a hardware buffer
    INSTANCE_NOTIFY = 0x2,        // loop-end notification armed (SetupInstanceNotify)
    INSTANCE_SOFTWARE = 0x4,      // DSBCAPS_LOCSOFTWARE buffer
    INSTANCE_WANT_HARDWARE = 0x8,  // MaybeMigrateHwSw picked hardware
    INSTANCE_3D_BUFFER = 0x10,    // has an IDirectSound3DBuffer
    INSTANCE_FREQUENCY = 0x20,    // frequency control works
    INSTANCE_STARTED = 0x40,      // Play has been issued
};

// QuerySupport result bits of IKsPropertySet (KSPROPERTY_SUPPORT_GET / _SET).
enum KsPropertySupport
{
    KS_PROPERTY_SUPPORT_GET = 0x1,
    KS_PROPERTY_SUPPORT_SET = 0x2,
};

// One playing sound. The destructor stops and releases the buffers, gives up NotifyEvent (RetireNotifyEvent) and
// releases the source.
struct SoundInstance
{
    SoundInstance() = default;
    ~SoundInstance();
    SoundInstance(const SoundInstance&) = delete;
    SoundInstance& operator=(const SoundInstance&) = delete;

    ISoundSource* PlayKey = nullptr;
    IDirectSoundBuffer* Buffer = nullptr;
    IDirectSound3DBuffer* Buffer3d = nullptr;
    HANDLE NotifyEvent = nullptr;      // armed by SetupInstanceNotify
    unsigned long LoopStartBytes = 0;
    unsigned long LoopEndBytes = 0;    // notify offset / loop-end bytes
    unsigned long AttachedIndex = 0;   // the index of the source in the attached list, set by MixerTick
    unsigned long StatusFlags = 0;
    unsigned long DsCapsFlags = 0;
    float DistSq = 0.0f;
    float MaxDistance = 0.0f;
    float MaxDistSq = 0.0f;
    float MinDistance = 0.0f;
    float MinDistSq = 0.0f;
    Vector Position = {};
    Vector Direction = {};             // listener -> source
    bool Positional = false;
    unsigned long LastStartTick = 0;
    long ForegroundVolume = 0; // before the window focus adjustment
};

using SoundInstanceList = std::list<SoundInstance>;

class CSoundManager final : public CAggregatedComponent<CSoundManager, ISoundManager, ISoundManagerStatus>
{
public:
    CSoundManager();
    ~CSoundManager();

    IDAComponent* FindInterface(const char* iid);

    Genresult DACOM_API SetPcmFormat(unsigned short const* fmt) override;
    Genresult DACOM_API GetPcmFormat(unsigned short* fmt) override;
    Genresult DACOM_API SetMasterGain(float gain) override;
    Genresult DACOM_API SetMaxChannels(unsigned long count) override;
    Genresult DACOM_API SetSpeakerConfig(unsigned long index) override;
    float DACOM_API GetMasterGain() const override;
    unsigned long DACOM_API GetMaxChannels() const override;
    unsigned long DACOM_API GetSpeakerConfig() const override;
    Genresult DACOM_API SetEaxPreview(int env, float vol, float decay, float damp) override;
    Genresult DACOM_API GetEaxPreview(unsigned int* env, float* vol, float* decay, float* damp) override;
    Genresult DACOM_API SetOrientation(Vector const* front, Vector const* up) override;
    Genresult DACOM_API SetOrientationFromMatrix(const Matrix* orient) override;
    Genresult DACOM_API SetListenerPosition(Vector const* pos) override;
    Genresult DACOM_API SetListenerVelocity(Vector const* vel) override;
    Genresult DACOM_API SetDistanceFactor(float value) override;
    Genresult DACOM_API SetDopplerFactor(float value) override;
    Genresult DACOM_API SetRolloffFactor(float value) override;
    Genresult DACOM_API GetOrientationSpace(Vector* front, Vector* up) override;
    Genresult DACOM_API GetOrientationMatrix(Matrix* out9) override;
    Genresult DACOM_API GetListenerPosition(Vector* out) override;
    Genresult DACOM_API GetListenerVelocity(Vector* out) override;
    float DACOM_API GetDistanceFactor() const override;
    float DACOM_API GetDopplerFactor() const override;
    float DACOM_API GetRolloffFactor() const override;
    Genresult DACOM_API EaxGetInstance(void const* id, GUID const* set, unsigned long prop, void* buf,
                                       unsigned long cb, unsigned long* pcb) override;
    Genresult DACOM_API EaxSetInstance(void const* id, GUID const* set, unsigned long prop, void* data,
                                       unsigned long cb) override;
    Genresult DACOM_API EaxGetPrimary(GUID const* set, unsigned long prop, void* buf, unsigned long cb,
                                      unsigned long* pcb) override;
    Genresult DACOM_API EaxSetPrimary(GUID const* set, unsigned long prop, void* data,
                                      unsigned long cb) override;
    int DACOM_API CreateArchetypePcm(void* fmt, unsigned long byteCount, unsigned long loopStart,
                                     unsigned long loopEnd, void const* samples,
                                     unsigned long archFlags) override;
    int DACOM_API CreateArchetypeFromSource(void const* source, unsigned long archFlags) override;
    int DACOM_API CreateArchetypeFromWav(IDAComponent* fileSystem, unsigned long archFlags) override;
    Genresult DACOM_API DestroyArchetype(int id) override;
    Genresult DACOM_API QueryArchetype(int id, void** out) override;
    Genresult DACOM_API AttachPlayKey(ISoundSource* playKey, unsigned long index) override;
    Genresult DACOM_API DetachPlayKey(ISoundSource* playKey) override;
    Genresult DACOM_API ReplaceAttachedList(void** keys, unsigned long count) override;
    unsigned long DACOM_API GetAttachedCount() const override;
    unsigned long DACOM_API GetPlayingCount() const override;
    Genresult DACOM_API StartupDevice(HWND hwnd, unsigned long flags) override;
    Genresult DACOM_API ShutdownDevice() override;
    Genresult DACOM_API GetDirectSound(IDirectSound** out) const override;
    unsigned long DACOM_API GetTickCountSlot() const override;
    Genresult GetDeviceSnapshot(void* out) override;
    Genresult DACOM_API MixerTick(ISoundListenerPose* listenerPose) override;
    Genresult DACOM_API StopInstanceBuffer(ISoundSource const* playKey) override;
    Genresult DACOM_API PlayInstanceBuffer(ISoundSource const* playKey) override;
    Genresult DACOM_API GetArchetypeFormat(int id, void* out) override;
    Genresult DACOM_API GetArchetypeSamples(int id, void* out) override;
    unsigned long DACOM_API GetArchetypeFrames(int id) override;
    float DACOM_API GetArchetypeGain(int id) override;
    unsigned long DACOM_API GetArchetypeChannels(int id) override;
    Genresult DACOM_API SetArchetypeSamples(void* unusedA, void* unusedB, void* unusedC) override;
    bool DACOM_API GetArchetypeReady(int id) override;

    Genresult DACOM_API GetInstanceStatus(int index, SoundInstanceStatus* out) override;

    Genresult CreateDirectSound();
    bool OpenDevice();
    void DetectHardwareBuffers(const DSCAPS& caps);
    void SetPrimaryFormat();
    void DumpDeviceNotices();
    void ApplyListener();
    CSoundArchetype* LookupArchetype(int id) const;
    int InsertArchetype(CSoundArchetype* archetype);
    void DestroyAllArchetypes();
    void StopInstancesForArch(int archID);
    void ClearAttached();
    void StopAllInstances();
    SoundInstanceList::iterator FindInstanceByKey(const void* playKey) const;
    SoundInstance* CreateInstanceFromKey(ISoundSource* playKey);
    bool IsAttached(ISoundSource const* playKey) const;
    bool MixerApplyInstance(SoundInstance* instance);
    void MixerApplyEax(SoundInstance* instance);
    void RefreshInstancePose(SoundInstance* instance);
    bool MixerAllowCreate(ISoundSource* playKey);
    bool MaybeMigrateHwSw(SoundInstance* instance, unsigned long attachedIndex);
    unsigned char MixerSetStartOffset(SoundInstance* instance);
    void ApplyListenerFromSource(ISoundListenerPose* pose);
    bool OneShotAlreadyExpired(ISoundSource* playKey);
    bool SetupInstanceNotify(SoundInstance* instance);

private:
    void ReadDeviceID();
    void ReadSoftware3DAlgorithm();
    void ApplyConeSettings(SoundInstance* instance, unsigned long apply);
    void ApplyBuffer3D(SoundInstance* instance, bool was3d, unsigned long apply);
    bool ApplySoftware3DPan(SoundInstance* instance, float dist);
    bool StopDetachedInstances();
    bool StopSkippedSource(ISoundSource const* playKey, bool channelLimitReached);
    void StartInstance(SoundInstance* instance);

    char m_DeviceIDString[0x28] = {};
    GUID m_DeviceGUID = {};
    float m_MasterGain;
    unsigned long m_CurrentTickMs;       // GetTickCount() snapshot for MixerTick
    unsigned long m_FreeHwMixingBuffers; // DSCAPS::dwFreeHwMixingAllBuffers
    unsigned long m_MaxChannels;
    int m_EaxEnv;
    float m_EaxVol;
    float m_EaxDecay;
    float m_EaxDamp;
    unsigned long m_SavedEaxEnv;   // cached EAX preset for restore
    float m_SavedEaxVol;           // cached EAX volume for restore
    float m_SavedEaxDecay;         // cached EAX decay for restore
    float m_SavedEaxDamp;          // cached EAX damping for restore
    unsigned long m_Flags;
    unsigned long m_CapsFlags;
    unsigned long m_FreeHw3DBuffers; // DSCAPS::dwFreeHw3DAllBuffers
    unsigned long m_SampleRate;
    unsigned long m_Channels;
    unsigned long m_BitsPerSample;
    int m_CoordScale;
    Vector m_Front;
    Vector m_Up;
    Vector m_Position;
    Vector m_Velocity;
    float m_DistanceFactor;
    float m_DopplerFactor;
    float m_RolloffFactor;
    float m_Max3DPan;
    HWND m_Window;                // set by StartupDevice
    std::vector<ArchMapEntry> m_Archetypes; // in ascending id order
    std::list<ISoundSource*> m_AttachedSources; // in priority order; the list holds a reference to each
    // The instances MixerTick has created and not yet moved to the global list. Only the thread that calls
    // MixerTick uses it.
    SoundInstanceList m_PendingInstances;
    unsigned long m_NextArchID;
    IDirectSound3DListener* m_Listener;
    IDirectSound* m_DirectSound;
    IDirectSoundBuffer* m_Primary;
    bool m_CoInitialized;
};

// A one-method sink WavLib hands the decoded sound to. The only implementation is
// CArchetypeWavSink, which CSoundArchetype::FillFromWav keeps on the stack. It is consumed
// while the file mapping (PCM) or the ACM output buffer is still live.
class CWavSink
{
public:
    virtual unsigned char Consume(const unsigned short* fmt8, const void* samples,
                                  unsigned long byteCount) = 0;
};

struct IFileSystem;

// WavLib.cpp: map the file through the file system, walk RIFF/WAVE and hand the decoded sound
// to the sink. Returns the sink's result, 0 on any failure.
unsigned char WavLibLoad(IFileSystem* fileSystem, CWavSink* sink);

// The format of the probe buffers: 22050 Hz, 16-bit stereo PCM.
void FillProbeFormat(WAVEFORMATEX* format);
