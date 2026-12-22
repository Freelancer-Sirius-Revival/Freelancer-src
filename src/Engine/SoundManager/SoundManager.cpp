// The sound-effects component: DirectSound mixing of short sounds, the 3D listener, spatial
// sources, EAX reverb and the sound archetypes (decoded sample data shared by playing sources).
//
// CSoundManager implements ISoundManager and its status facet; the instance
// list holds the playing sources, and a DirectSound notification thread wraps looping buffers
// and retires finished one-shots. The WavLib WAV reader (WavLib.cpp) is linked in. The
// classes are declared in SoundManagerInternal.h, the ABI in src/include/SoundManager/SoundManager.h.
//
// Retail: SoundManager.dll, Src\SoundManager\SoundMan.cpp.

#include "SoundManagerInternal.h"
#include "DACOM/DacomComponentFactory.h"
#include "DACOM/ProfileValue.h"
#include "Decomp/BitCast.h"
#define ENGINE_SETTINGS_EXPORTS
#include "Decomp/EngineSettings.h"
#include "ReadFile/ReadFile.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstring>
#include <iterator>
#include <math.h>
#include <mmreg.h>
#include <new>
#include <stdint.h>
#include <stdlib.h>
#include <vector>

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "dsound.lib")
#pragma comment(lib, "winmm.lib")

// Constants local to this file.
namespace
{
    // The dacom.ini sections StartupDevice reads.
    const char SOUND_MANAGER_SECTION[] = "SoundManager";
    const char AUDIO_PROPERTIES_SECTION[] = "AudioProperties";
    // The archetype id of no archetype: the answer of a failed CreateArchetype* call, never a key
    // of the archetype map.
    constexpr int NO_ARCHETYPE_ID = -1;
    // GetSpeakerConfig's answer without a device or for a configuration not in SPEAKER_TABLE.
    constexpr unsigned long SPEAKER_CONFIG_UNKNOWN = 0xC;
    // speakerConfiguration's default: SPEAKER_TABLE entry 2, DSSPEAKER_STEREO.
    constexpr unsigned long DEFAULT_SPEAKER_CONFIG = 2;
    // max3DPan is a percentage of DSBPAN_RIGHT.
    constexpr unsigned long DEFAULT_MAX_3D_PAN_PERCENT = 100;
    constexpr unsigned long PAN_UNITS_PER_PERCENT = DSBPAN_RIGHT / 100;
    // The fewest channels when the hardware has free buffers and maxSoundChannels set none.
    constexpr unsigned long MIN_HW_MAX_CHANNELS = 8;
    // The distances a source has until its play key answers GetMinDistance / GetMaxDistance.
    constexpr float DEFAULT_MIN_DISTANCE = 10.0f;
    constexpr float DEFAULT_MAX_DISTANCE = 500.0f;
    // An archetype's gain is clamped to [ARCHETYPE_GAIN_MIN, 0] dB.
    constexpr float ARCHETYPE_GAIN_MIN = -100.0f;
    // DirectSound volumes are in hundredths of a decibel.
    constexpr float MILLIBELS_PER_DECIBEL = 100.0f;
    // A pitch is clamped to [-PITCH_LIMIT, PITCH_LIMIT]; PITCH_LIMIT is one octave.
    constexpr float PITCH_LIMIT = 100.0f;
    constexpr float OCTAVES_PER_PITCH_UNIT = 0.01f;
    constexpr unsigned long MILLISECONDS_PER_SECOND = 1000;
    constexpr float SECONDS_PER_MILLISECOND = 0.001f;
    // The magic number of the fast inverse square root.
    constexpr long INVERSE_SQRT_MAGIC = 0x5F3759DF;
    // MaybeMigrateHwSw: INSTANCE_WANT_HARDWARE shifted down by this is INSTANCE_HARDWARE.
    constexpr unsigned long WANT_HARDWARE_TO_HARDWARE_SHIFT = 3;

    // The wait per group of events when the notify thread has more than one group.
    constexpr DWORD NOTIFY_GROUP_WAIT_MS = 5;
    // ShutdownDevice waits this long for the notify thread to end.
    constexpr DWORD NOTIFY_EXIT_TIMEOUT_MS = 2000;

    // ISoundSource::GetApplyMode answers.
    constexpr unsigned long APPLY_MODE_DEFERRED = 0;
    constexpr unsigned long APPLY_MODE_IMMEDIATE = 1;
    // ISoundSource::GetSoundMode answers.
    constexpr unsigned long SOUND_MODE_NORMAL = 0;
    constexpr unsigned long SOUND_MODE_HEAD_RELATIVE = 1;

    // The EAX reverb: the number of standard environments, the ranges SetEaxPreview clamps the
    // volume, decay time (seconds) and damping to, and the property that takes all four values in
    // one call.
    constexpr unsigned int EAX_ENVIRONMENT_COUNT = 26;
    constexpr double EAX_REVERB_VOLUME_MIN = 0.0;
    constexpr double EAX_REVERB_VOLUME_MAX = 1.0;
    constexpr double EAX_REVERB_DECAY_MIN = 0.1;
    constexpr double EAX_REVERB_DECAY_MAX = 100.0;
    constexpr double EAX_REVERB_DAMPING_MIN = 0.0;
    constexpr double EAX_REVERB_DAMPING_MAX = 2.0;
    constexpr unsigned long EAX_REVERB_ALL_PROPERTIES = 0;
} // namespace

// Types and helpers local to this file.
namespace
{
    // The format of the probe buffers: 22050 Hz, 16-bit stereo PCM.
    void FillProbeFormat(WAVEFORMATEX* format)
    {
        format->wFormatTag = WAVE_FORMAT_PCM;
        format->nChannels = 2;
        format->nSamplesPerSec = 22050;
        format->nAvgBytesPerSec = 22050 * 4;
        format->nBlockAlign = 4;
        format->wBitsPerSample = 16;
        format->cbSize = 0;
    }

    // True when directSound creates a buffer of the smallest size with these flags.
    bool CanCreateProbeBuffer(IDirectSound* directSound, DWORD flags, WAVEFORMATEX* format)
    {
        DSBUFFERDESC probe = {};
        probe.dwSize = sizeof(probe);
        probe.dwFlags = flags;
        probe.dwBufferBytes = DSBSIZE_MIN;
        probe.lpwfxFormat = format;
        IDirectSoundBuffer* probeBuf = nullptr;
        const bool created = directSound->CreateSoundBuffer(&probe, &probeBuf, nullptr) >= 0;
        if (probeBuf != nullptr)
            probeBuf->Release();
        return created;
    }

    struct InstanceLock : CRITICAL_SECTION
    {
        InstanceLock() { InitializeCriticalSection(this); }
        ~InstanceLock() { DeleteCriticalSection(this); }
    };

    // The lock and s_MixerEvent exist as long as the DLL is loaded, so a notify thread that ShutdownDevice did not
    // wait for can still use them.
    InstanceLock s_InstanceLock;
    long s_FocusOffset = 0;

    long BufferVolume(long foreground)
    {
        long const adjusted = foreground + s_FocusOffset;
        return adjusted < DSBVOLUME_MIN ? DSBVOLUME_MIN : adjusted;
    }

    // The playing sounds. Two threads use the list: the client's thread, which makes every call to ISoundManager,
    // and the notify thread (NotifyThreadProc). Only the client's thread adds and removes instances. It holds
    // s_InstanceLock while it does, and walks the list without the lock. The notify thread holds the lock for
    // every access. Both threads write NotifyEvent, always under the lock.
    // s_RetiredEvents holds the events of removed instances until CloseRetiredEvents, also under the lock.
    std::vector<HANDLE> s_RetiredEvents;
    SoundInstanceList s_Instances;
    // Wakes the notify thread after a change of the list. Auto-reset.
    HANDLE const s_MixerEvent = CreateEventA(nullptr, FALSE, FALSE, nullptr);
    HANDLE s_NotifyThread = nullptr;
    // The number of the current notify thread. A thread with another number ends.
    std::atomic<unsigned long> s_NotifyGeneration = 0;

    // The notify thread can be waiting on the event, so the thread closes it before its next wait.
    void RetireNotifyEvent(HANDLE& notifyEvent)
    {
        if (notifyEvent == nullptr)
            return;
        EnterCriticalSection(&s_InstanceLock);
        s_RetiredEvents.push_back(notifyEvent);
        notifyEvent = nullptr;
        SetEvent(s_MixerEvent);
        LeaveCriticalSection(&s_InstanceLock);
    }

    // Called by the notify thread between two waits, and by ShutdownDevice after the end of the thread.
    void CloseRetiredEvents()
    {
        EnterCriticalSection(&s_InstanceLock);
        for (const HANDLE retired : s_RetiredEvents)
            CloseHandle(retired);
        s_RetiredEvents.clear();
        LeaveCriticalSection(&s_InstanceLock);
    }

    bool s_AllowHwToSw = false;
    bool s_AllowSwToHw = false;
    bool s_ForceFreqToSw = true;
    unsigned long s_NeverSetStartPos = 0;
    unsigned long s_DisplayExtraDebug = 0;
    unsigned long s_Ds3DCreateFlags = DSBCAPS_LOCDEFER | DSBCAPS_CTRLVOLUME | DSBCAPS_CTRL3D;

    const char DEFAULT_DEVICE_ID[] = "{00000000-0000-0000-0000-000000000000}";

    const unsigned long SPEAKER_TABLE[] = {
        DSSPEAKER_MONO,                             // 0 rejected by SetSpeakerConfig
        DSSPEAKER_HEADPHONE,                        // 1
        DSSPEAKER_STEREO,                           // 2
        DSSPEAKER_COMBINED(DSSPEAKER_STEREO, DSSPEAKER_GEOMETRY_MIN),     // 3
        DSSPEAKER_COMBINED(DSSPEAKER_STEREO, DSSPEAKER_GEOMETRY_NARROW),  // 4
        DSSPEAKER_COMBINED(DSSPEAKER_STEREO, DSSPEAKER_GEOMETRY_WIDE),    // 5
        DSSPEAKER_COMBINED(DSSPEAKER_STEREO, DSSPEAKER_GEOMETRY_MAX),     // 6
        DSSPEAKER_QUAD,                             // 7
        DSSPEAKER_SURROUND,                         // 8
        DSSPEAKER_5POINT1,                          // 9
        DSSPEAKER_7POINT1,                          // 10
    };

    // Calls through the DACOM FDUMP hook unconditionally. DACOM sets it to its default handler
    // at load.
    void Fdump(unsigned int flags, int line, const char* message)
    {
        FdumpAt((int)flags, __FILE__, line, message);
    }

    void FdumpCouldntCreateArchetype(int line, int archID)
    {
        char buf[0x2000];
        Fdump(FDUMP_WARNING, line,
              FormatFdumpText(buf, "SoundMgr:Couldn't create archetype %d.\n", archID));
    }

    // Signed-char range tests.
    bool IsGUIDHexDigit(char c)
    {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
    }

    // The cursor steps past the stop character, but not past the end of the text.
    unsigned long ParseGUIDField(const char*& cursor)
    {
        const char* field = cursor;
        while (*cursor != '\0' && IsGUIDHexDigit(*cursor))
            ++cursor;
        if (*cursor != '\0')
            ++cursor;
        return strtoul(field, nullptr, 16);
    }

    // Reads "{8-4-4-4-12}" hexadecimal digits. The default id and a text that ends too early give
    // the zero GUID, which is the default device. Digits are not checked.
    // Retail: 0x06ee6fd0
    void ParseGUIDString(const char* text, GUID* out)
    {
        if (strcmp(text, DEFAULT_DEVICE_ID) == 0)
        {
            memset(out, 0, sizeof(GUID));
            return;
        }
        const char* cursor = text;
        while (*cursor != '\0' && *cursor != '{')
            ++cursor;
        if (*cursor != '\0')
            ++cursor;
        const unsigned long data1 = ParseGUIDField(cursor);
        const unsigned long data2 = ParseGUIDField(cursor);
        const unsigned long data3 = ParseGUIDField(cursor);

        // The two groups of Data4 and the character between them.
        constexpr size_t DATA4_TEXT_LENGTH = 17;
        if (strlen(cursor) < DATA4_TEXT_LENGTH)
        {
            Fdump(FDUMP_WARNING, __LINE__,
                  "SoundManager: deviceID in [SoundManager] is not a complete GUID; the default "
                  "device is used.\n");
            memset(out, 0, sizeof(GUID));
            return;
        }

        unsigned char data4[8];
        char pair[3];
        pair[0] = cursor[0];
        pair[1] = cursor[1];
        pair[2] = '\0';
        cursor += 2;
        data4[0] = (unsigned char)strtoul(pair, nullptr, 16);
        pair[0] = cursor[0];
        pair[1] = cursor[1];
        pair[2] = '\0';
        cursor += 3;
        data4[1] = (unsigned char)strtoul(pair, nullptr, 16);
        for (int index = 2; index < 8; ++index)
        {
            pair[0] = cursor[0];
            pair[1] = cursor[1];
            pair[2] = '\0';
            cursor += 2;
            data4[index] = (unsigned char)strtoul(pair, nullptr, 16);
        }
        out->Data1 = data1;
        out->Data2 = (unsigned short)data2;
        out->Data3 = (unsigned short)data3;
        memcpy(out->Data4, data4, sizeof(data4));
    }

    // Retail: 0x06ee54e0
    void StoreVec3(Vector* dest, float x, float y, float z)
    {
        *dest = {x, y, z};
    }

    // Each component is rounded to float; Z and Y are computed first.
    // Retail: 0x06ee5500
    void SubVec3(Vector* out, const Vector* a, const Vector* b)
    {
        const float z = (float)((double)a->z - (double)b->z);
        const float y = (float)((double)a->y - (double)b->y);
        const float x = (float)((double)a->x - (double)b->x);
        *out = {x, y, z};
    }

    void NoticeArch(int line, const char* fmt, ISoundSource* playKey)
    {
        if (s_DisplayExtraDebug == 0)
            return;
        char text[0x2000];
        Fdump(FDUMP_NOTICE, line, FormatFdumpText(text, fmt, playKey->GetArchID()));
    }

    // The WAV sink CSoundArchetype::FillFromWav keeps on the stack.
    class CArchetypeWavSink final : public CWavSink
    {
    public:
        void Init(CSoundArchetype* archetype, IDirectSound* directSound, unsigned long flags)
        {
            m_Archetype = archetype;
            m_DirectSound = directSound;
            m_Flags = flags;
        }

    private:
        CSoundArchetype* m_Archetype;
        IDirectSound* m_DirectSound;
        unsigned long m_Flags;

    public:
        // No zero test on the block size; loop end is the frame count.
        // Retail: 0x06ee12f0
        unsigned char Consume(const unsigned short* fmt8, const void* samples,
                              unsigned long byteCount) override
        {
            const unsigned long frames = byteCount / fmt8[FMT8_BLOCK_ALIGN];
            const Genresult hr =
                m_Archetype->FillFromPcm(fmt8, byteCount, 0, frames, samples, m_DirectSound, m_Flags);
            return hr == GR_OK ? 1 : 0;
        }
    };

    // Used by MixerApplyInstance: the fast inverse square root, times x. The products are
    // kept in double (x87, /arch:IA32) and rounded to float once at the end.
    float QuakeDistance(float distSq)
    {
        long bits = *reinterpret_cast<long*>(&distSq);
        bits = INVERSE_SQRT_MAGIC - (bits >> 1);
        const float y = *reinterpret_cast<float*>(&bits);
        const double inverseDistance = y;
        const double squaredDistance = distSq;
        const double half = ((inverseDistance * inverseDistance) * squaredDistance) * (double)0.5f;
        return (float)((((double)1.5f - half) * inverseDistance) * squaredDistance);
    }

    // Used by MixerApplyInstance, only when DistSq > MinDistSq:
    // 10 * log10(minDistance / (minDistance + rolloffFactor * (dist * distanceFactor - minDistance)))
    // + clientAtten. No guard on the log argument.
    float SoftwareAttenuation(float minDistance, float dist, float distanceFactor,
                              float rolloffFactor, float clientAtten)
    {
        const double minimum = minDistance;
        const double beyondMinimum = (double)dist * distanceFactor - minimum;
        return (float)(10.0 * log10(minimum / (minimum + rolloffFactor * beyondMinimum)) + clientAtten);
    }

    // Clamp to [-100, 100], then pow(2.0, pitch * 0.01f). NaN is clamped by neither test.
    // The product is not rounded to float and _CIpow leaves the result on the FPU stack, so
    // the multiplier is a double.
    // Retail: 0x06ee1670
    double PitchToMultiplier(float pitch)
    {
        if (pitch < -PITCH_LIMIT)
            pitch = -PITCH_LIMIT;
        else if (pitch > PITCH_LIMIT)
            pitch = PITCH_LIMIT;
        return pow(2.0, (double)pitch * (double)OCTAVES_PER_PITCH_UNIT);
    }

    // MSVCRT ftol: truncate toward zero into a 64-bit integer and return the low 32 bits.
    unsigned long Ftol32(double value)
    {
        return (unsigned long)(long long)value;
    }

    // The duration, scaled by pitch when the archetype has SOUND_ARCH_FREQUENCY. A NaN
    // pitch is not "== 0" and goes on to the division. The duration is rounded to float first;
    // the division stays on the FPU.
    // Retail: 0x06ee16c0
    unsigned long ScaledDurationMs(CSoundArchetype* archetype, ISoundSource* playKey)
    {
        if (archetype == nullptr)
            return 0;
        unsigned long duration = archetype->GetDurationMs();
        if ((archetype->GetFlags() & SOUND_ARCH_FREQUENCY) == 0)
            return duration;
        float pitch = 0.0f;
        if (playKey->GetPitch(&pitch) != 0)
            return duration;
        if (pitch == 0.0f)
            return duration;
        const float durationF = (float)(unsigned long long)duration;
        return Ftol32((double)durationF / PitchToMultiplier(pitch));
    }

    // The Unlock result is ignored.
    // Retail: 0x06ee6410
    int UploadSoundBuffer(IDirectSoundBuffer* buffer, const void* samples, unsigned long byteCount)
    {
        void* ptr1 = nullptr;
        DWORD bytes1 = 0;
        if (buffer->Lock(0, 0, &ptr1, &bytes1, nullptr, nullptr, DSBLOCK_ENTIREBUFFER) < 0)
        {
            Fdump(FDUMP_ERROR, __LINE__, "Couldn't lock sound buffer.\n");
            return -1;
        }
        unsigned long copyBytes = byteCount;
        if (byteCount > bytes1)
            copyBytes = bytes1;
        memcpy(ptr1, samples, copyBytes);
        buffer->Unlock(ptr1, bytes1, nullptr, 0);
        return 0;
    }

    // Wraps the looping sound that signaled its event to LoopStartBytes and closes the event of a
    // one-shot. playPos keeps its value when GetCurrentPosition fails.
    void HandleNotifyEvent(HANDLE signaled, DWORD& playPos, unsigned long generation)
    {
        EnterCriticalSection(&s_InstanceLock);
        for (SoundInstance& instance : s_Instances)
        {
            if (instance.NotifyEvent != signaled)
                continue;
            const bool looping = instance.PlayKey->IsLooping();
            // The client called ShutdownDevice in IsLooping: the instance is gone.
            if (generation != s_NotifyGeneration)
                break;
            if (looping)
            {
                instance.Buffer->GetCurrentPosition(&playPos, nullptr);
                if (playPos > instance.LoopEndBytes)
                    instance.Buffer->SetCurrentPosition(instance.LoopStartBytes);
                ResetEvent(signaled);
            }
            else
            {
                CloseHandle(instance.NotifyEvent);
                instance.NotifyEvent = nullptr;
            }
        }
        LeaveCriticalSection(&s_InstanceLock);
    }

    // Waits until one of the events is set and returns it, null when the wait fails. One call of
    // WaitForMultipleObjects takes MAXIMUM_WAIT_OBJECTS events; more are polled in groups.
    HANDLE WaitForAnyEvent(const std::vector<HANDLE>& events)
    {
        const size_t groupSize = MAXIMUM_WAIT_OBJECTS;
        const DWORD timeout = events.size() <= groupSize ? INFINITE : NOTIFY_GROUP_WAIT_MS;
        for (;;)
        {
            for (size_t first = 0; first < events.size(); first += groupSize)
            {
                const size_t left = events.size() - first;
                const DWORD count = (DWORD)(left < groupSize ? left : groupSize);
                const DWORD wait = WaitForMultipleObjects(count, &events[first], FALSE, timeout);
                if (wait == WAIT_FAILED)
                    return nullptr;
                if (wait != WAIT_TIMEOUT)
                    return events[first + wait];
            }
        }
    }

    // The DirectSound notification thread; parameter is its number. Waits on every instance's notify event plus
    // s_MixerEvent; a looping sound wraps to LoopStartBytes, a one-shot's event is closed.
    // Retail: 0x06ee18e0
    DWORD WINAPI NotifyThreadProc(void* parameter)
    {
        const unsigned long generation = (unsigned long)reinterpret_cast<UINT_PTR>(parameter);
        // The play cursor keeps its value across iterations when GetCurrentPosition fails.
        DWORD playPos = 0;
        std::vector<HANDLE> events;
        while (generation == s_NotifyGeneration)
        {
            events.clear();
            EnterCriticalSection(&s_InstanceLock);
            CloseRetiredEvents();
            for (const SoundInstance& instance : s_Instances)
            {
                if (instance.NotifyEvent != nullptr)
                    events.push_back(instance.NotifyEvent);
            }
            LeaveCriticalSection(&s_InstanceLock);
            events.push_back(s_MixerEvent);

            const HANDLE signaled = WaitForAnyEvent(events);
            if (signaled == nullptr)
                break;
            if (signaled == s_MixerEvent)
                ResetEvent(s_MixerEvent);
            else
                HandleNotifyEvent(signaled, playPos, generation);
        }
        // A newer thread waits on the same event, and this one can have taken its signal.
        SetEvent(s_MixerEvent);
        return 0;
    }

    // Ends the notify thread and waits for it, without the instance lock, which the thread takes. A call from the
    // notify thread itself (a source's IsLooping) does not wait; the thread ends after the call.
    void StopNotifyThread()
    {
        if (s_NotifyThread == nullptr)
            return;
        ++s_NotifyGeneration;
        SetEvent(s_MixerEvent);
        if (GetThreadId(s_NotifyThread) != GetCurrentThreadId() &&
            WaitForSingleObject(s_NotifyThread, NOTIFY_EXIT_TIMEOUT_MS) != WAIT_OBJECT_0)
            Fdump(FDUMP_WARNING, __LINE__, "SoundManager: the notify thread did not end in time.\n");
        CloseHandle(s_NotifyThread);
        s_NotifyThread = nullptr;
    }

    // DirectSound's default minimum and maximum distances bound the distance.
    float ClampDsDistance(float value)
    {
        if (value < DS3D_DEFAULTMINDISTANCE)
            return DS3D_DEFAULTMINDISTANCE;
        if (value > DS3D_DEFAULTMAXDISTANCE)
            return DS3D_DEFAULTMAXDISTANCE;
        return value;
    }

    // A buffer and the DSBUFFERDESC that creates it. A stack object: the users call
    // ReleaseBuffer at each exit themselves; there is no destructor.
    struct DsBufferDescWrapper
    {
        // Retail: 0x06ee1000
        explicit DsBufferDescWrapper(WAVEFORMATEX* format)
        {
            Buffer = nullptr;
            memset(&Desc, 0, sizeof(Desc));
            Desc.dwSize = sizeof(Desc);
            Desc.lpwfxFormat = format;
            Desc.dwFlags = DSBCAPS_CTRL3D;
            Desc.dwBufferBytes = DSBSIZE_MIN;
        }

        // Retail: 0x06ee7600
        void ReleaseBuffer()
        {
            if (Buffer != nullptr)
            {
                Buffer->Release();
                Buffer = nullptr;
            }
        }

        IDirectSoundBuffer* Buffer;
        DSBUFFERDESC Desc;
    };
} // namespace

// Retail: 0x06ee11a0
SoundInstance::~SoundInstance()
{
    if (Buffer3d != nullptr)
        Buffer3d->Release();
    if (Buffer != nullptr)
    {
        Buffer->Stop();
        Buffer->Release();
    }
    RetireNotifyEvent(NotifyEvent);
    if (PlayKey != nullptr)
        PlayKey->Release();
}

// Single player may stop ticking immediately on deactivation. Update buffers already
// playing here, including looping sources, without restarting the mixer.
void __cdecl SoundManagerSetFocusOffset(long offset)
{
    if (s_FocusOffset == offset)
        return;
    s_FocusOffset = offset;
    EnterCriticalSection(&s_InstanceLock);
    for (const SoundInstance& instance : s_Instances)
    {
        if (instance.Buffer != nullptr)
            instance.Buffer->SetVolume(BufferVolume(instance.ForegroundVolume));
    }
    LeaveCriticalSection(&s_InstanceLock);
}

void __cdecl SoundManagerSetGlobalFocus(bool globalFocus)
{
    if (globalFocus)
        s_Ds3DCreateFlags |= DSBCAPS_GLOBALFOCUS;
    else
        s_Ds3DCreateFlags &= ~(unsigned long)DSBCAPS_GLOBALFOCUS;
}

// Select hardware by attachment order. A change of location requires the mixer to restart
// an existing buffer.
// Retail: 0x06ee5f00
bool CSoundManager::MaybeMigrateHwSw(SoundInstance* instance, unsigned long attachedIndex)
{
    unsigned long flags = instance->StatusFlags;
    if ((flags & (INSTANCE_SOFTWARE | INSTANCE_FREQUENCY)) != 0)
        return false;
    if (instance->NotifyEvent != nullptr)
        return false;
    if ((flags & INSTANCE_STARTED) != 0)
    {
        if (!s_AllowHwToSw && (flags & INSTANCE_HARDWARE) != 0)
            return false;
        if (!s_AllowSwToHw && (flags & INSTANCE_HARDWARE) == 0)
            return false;
    }
    flags &= ~INSTANCE_WANT_HARDWARE;
    instance->StatusFlags = flags;
    const bool is3d = instance->PlayKey->Is3d();
    if (is3d)
    {
        if ((m_CapsFlags & SOUND_FLAG_HW3D) != 0 && instance->DistSq < instance->MaxDistSq &&
            attachedIndex < m_FreeHwMixingBuffers)
            instance->StatusFlags |= INSTANCE_WANT_HARDWARE;
    }
    else if ((m_CapsFlags & SOUND_FLAG_ALL2D_IN_SOFTWARE) == 0 && (m_CapsFlags & SOUND_FLAG_HW2D) != 0 &&
             attachedIndex < m_FreeHwMixingBuffers)
    {
        instance->StatusFlags |= INSTANCE_WANT_HARDWARE;
    }
    flags = instance->StatusFlags;
    const bool needsRestart =
        ((((flags >> WANT_HARDWARE_TO_HARDWARE_SHIFT) ^ flags) & INSTANCE_HARDWARE) != 0);
    if (!needsRestart)
        return false;
    flags &= ~INSTANCE_HARDWARE;
    instance->StatusFlags = flags;
    if (s_DisplayExtraDebug != 0 && attachedIndex > m_FreeHwMixingBuffers)
    {
        char line[0x2000];
        Fdump(FDUMP_NOTICE, __LINE__,
              FormatFdumpText(
                  line, "Had to remove HW instance of arch %d with priority %d greater than %d.\n",
                  instance->PlayKey->GetArchID(), (int)attachedIndex,
                  (int)m_FreeHwMixingBuffers));
    }
    return needsRestart;
}

// Retail: 0x06ee11f0
CSoundArchetype::CSoundArchetype()
    : m_ChannelCount(0), m_BytesPerSample(0), m_SamplesPerSec(0), m_BlockAlign(0), m_LoopStart(0), m_LoopEnd(0),
      m_NumFrames(0), m_Gain(0.0f), m_DurationMs(0), m_Flags(0), m_Buffer(nullptr), m_SamplesReady(false)
{
}

// Retail: 0x06ee1220
CSoundArchetype::~CSoundArchetype()
{
    if (m_Buffer != nullptr)
    {
        m_Buffer->Release();
        m_Buffer = nullptr;
    }
}

// Retail: 0x06ee8190
IDAComponent* CSoundArchetype::FindInterface(const char* iid)
{
    return Iids::EqualNoNullTest(iid, IID_ISoundArchetype) ? this : nullptr;
}

// Retail: 0x06ee1530
Genresult DACOM_API CSoundArchetype::GetFormat(void* out)
{
    // The four format words. Returns the sample rate and block align as one dword.
    unsigned short* format = static_cast<unsigned short*>(out);
    format[FMT8_CHANNELS] = m_ChannelCount;
    format[FMT8_BYTES_PER_SAMPLE] = m_BytesPerSample;
    format[FMT8_SAMPLES_PER_SEC] = m_SamplesPerSec;
    format[FMT8_BLOCK_ALIGN] = m_BlockAlign;
    return (Genresult)((unsigned long)m_SamplesPerSec | ((unsigned long)m_BlockAlign << 16));
}

// Retail: 0x06ee1550
Genresult DACOM_API CSoundArchetype::GetSamples(void* /*Out*/)
{
    Fdump(FDUMP_ERROR, __LINE__, "SoundManager: get_samples() function is not supported.");
    return GR_OK;
}

unsigned long DACOM_API CSoundArchetype::GetNumFrames()
{
    return m_NumFrames;
}

// Retail: 0x06ee1590
float DACOM_API CSoundArchetype::GetGain()
{
    return m_Gain;
}

// Retail: 0x06ee15a0
unsigned long DACOM_API CSoundArchetype::GetChannelCount()
{
    return m_ChannelCount;
}

// Retail: 0x06ee15b0
unsigned long DACOM_API CSoundArchetype::GetDurationMs()
{
    return m_DurationMs;
}

// Retail: 0x06ee15f0
Genresult DACOM_API CSoundArchetype::SetSamples(void* /*param1*/, void* /*param2*/)
{
    Fdump(FDUMP_ERROR, __LINE__, "SoundManager: function set_samples() not supported.\n");
    return GR_OK;
}

// Retail: 0x06ee1620
Genresult DACOM_API CSoundArchetype::SetGain(float gain)
{
    // Clamp to [ARCHETYPE_GAIN_MIN, 0].
    m_Gain = gain;
    if (m_Gain > 0.0f)
        m_Gain = 0.0f;
    else if (m_Gain < ARCHETYPE_GAIN_MIN)
        m_Gain = ARCHETYPE_GAIN_MIN;
    m_SamplesReady = true;
    return GR_OK;
}

// Retail: 0x06ee15c0
bool DACOM_API CSoundArchetype::IsReady()
{
    return true;
}

// Retail: 0x06ee15d0
Genresult DACOM_API CSoundArchetype::GetLoopRange(unsigned long* start, unsigned long* end)
{
    // Returns m_LoopEnd.
    *start = m_LoopStart;
    *end = m_LoopEnd;
    return (Genresult)m_LoopEnd;
}

// Replace the shared sample buffer. Loop bounds are in frames until an instance is created.
// Retail: 0x06ee1330
Genresult CSoundArchetype::FillFromPcm(const unsigned short* fmt8, unsigned long byteCount,
                                       unsigned long loopStart, unsigned long loopEnd,
                                       const void* samples, IDirectSound* directSound,
                                       unsigned long flags)
{
    if (m_Buffer != nullptr)
    {
        m_Buffer->Release();
        m_Buffer = nullptr;
    }
    m_Flags = flags;
    m_ChannelCount = fmt8[FMT8_CHANNELS];
    m_BytesPerSample = fmt8[FMT8_BYTES_PER_SAMPLE];
    m_SamplesPerSec = fmt8[FMT8_SAMPLES_PER_SEC];
    m_BlockAlign = fmt8[FMT8_BLOCK_ALIGN];
    m_LoopStart = loopStart;
    m_LoopEnd = loopEnd;
    // Unsigned divisions with no zero guards.
    m_NumFrames = byteCount / m_BlockAlign;
    m_DurationMs = (m_NumFrames * MILLISECONDS_PER_SECOND) / m_SamplesPerSec;

    // The format's block align is NOT the input align but bits * channels * 0.125 through ftol,
    // truncated to a word.
    WAVEFORMATEX wave;
    wave.wFormatTag = WAVE_FORMAT_PCM;
    wave.nChannels = m_ChannelCount;
    wave.nSamplesPerSec = m_SamplesPerSec;
    const unsigned short bits =
        (unsigned short)((int)m_BlockAlign * 8 / (int)m_ChannelCount);
    wave.wBitsPerSample = bits;
    const unsigned short avgAlign = (unsigned short)(
        Ftol32((double)((int)bits * (int)m_ChannelCount) * 0.125));
    wave.nBlockAlign = avgAlign;
    wave.nAvgBytesPerSec = (unsigned long)avgAlign * m_SamplesPerSec;
    wave.cbSize = 0;

    DSBUFFERDESC desc = {};
    desc.dwSize = sizeof(desc);
    desc.dwBufferBytes = byteCount;
    desc.dwFlags = s_Ds3DCreateFlags;
    desc.lpwfxFormat = &wave;

    if ((flags & SOUND_ARCH3D) != 0 && (flags & SOUND_ARCH_PAN) != 0)
    {
        Fdump(FDUMP_WARNING, __LINE__, "SoundMgr:Archetype requested 3D and Pan controls, disabling pan.\n");
        m_Flags &= ~SOUND_ARCH_PAN;
    }
    if ((m_Flags & SOUND_ARCH3D) != 0)
        desc.dwFlags = (desc.dwFlags & ~DSBCAPS_CTRLPAN) | DSBCAPS_CTRL3D;
    else if ((m_Flags & SOUND_ARCH_PAN) != 0)
        desc.dwFlags = (desc.dwFlags & ~DSBCAPS_CTRL3D) | DSBCAPS_CTRLPAN;
    if ((m_Flags & SOUND_ARCH_FREQUENCY) != 0)
    {
        desc.dwFlags |= DSBCAPS_CTRLFREQUENCY;
        if (s_ForceFreqToSw)
            m_Flags |= SOUND_ARCH_SOFTWARE;
    }
    if ((m_Flags & SOUND_ARCH_MUTE3D_AT_MAX_DISTANCE) != 0 && (desc.dwFlags & DSBCAPS_CTRL3D) != 0)
        desc.dwFlags |= DSBCAPS_MUTE3DATMAXDISTANCE;
    if ((m_Flags & SOUND_ARCH_LOOP_NOTIFY) != 0 && (m_LoopStart != 0 || m_LoopEnd < m_NumFrames))
        desc.dwFlags |= DSBCAPS_GETCURRENTPOSITION2 | DSBCAPS_CTRLPOSITIONNOTIFY;
    if ((m_Flags & SOUND_ARCH_SOFTWARE) != 0)
        desc.dwFlags = (desc.dwFlags & ~DSBCAPS_LOCDEFER) | DSBCAPS_LOCSOFTWARE;

    if (directSound->CreateSoundBuffer(&desc, &m_Buffer, nullptr) < 0)
    {
        m_Buffer = nullptr;
        return GR_GENERIC;
    }
    // A failed upload keeps m_Buffer.
    if (UploadSoundBuffer(m_Buffer, samples, byteCount) < 0)
        return GR_GENERIC;
    m_SamplesReady = true;
    return GR_OK;
}

// Retail: 0x06ee1240
Genresult CSoundArchetype::FillFromWav(IDAComponent* fileSystem, IDirectSound* directSound,
                                       unsigned long flags)
{
    // The failure message takes the name from the file system's path. Nothing else reads the
    // file.
    CArchetypeWavSink sink;
    sink.Init(this, directSound, flags);
    IFileSystem* fs = static_cast<IFileSystem*>(fileSystem);
    if (WavLibLoad(fs, &sink) != 0)
        return GR_OK;
    char named[0x80];
    fs->GetFileSysPath(named, sizeof(named));
    char message[0x2000];
    Fdump(FDUMP_WARNING, __LINE__,
          FormatFdumpText(message, "SoundMgr:Couldn't load wav file <%s>.\n", named));
    return GR_GENERIC;
}

// Retail: 0x06ee8460
IDAComponent* CSoundManager::FindInterface(const char* iid)
{
    if (Iids::EqualNoNullTest(iid, IID_ISoundManager))
        return static_cast<ISoundManager*>(this);
    if (Iids::EqualNoNullTest(iid, IID_ISoundManagerStatus))
        return static_cast<ISoundManagerStatus*>(this);
    return nullptr;
}

// Retail: 0x06ee1b40
CSoundManager::CSoundManager()
    : m_MasterGain(0.0f), m_CurrentTickMs(0), m_FreeHwMixingBuffers(0), m_MaxChannels(0), m_EaxEnv(0),
      m_EaxVol(0.0f), m_EaxDecay(0.0f), m_EaxDamp(0.0f), m_SavedEaxEnv(0), m_SavedEaxVol(0.0f), m_SavedEaxDecay(0.0f), m_SavedEaxDamp(0.0f),
      m_Flags(SOUND_FLAG_HW2D | SOUND_FLAG_HW3D | SOUND_FLAG_RIGHT_HANDED | SOUND_FLAG_ALG_LIGHT), m_CapsFlags(0),
      m_FreeHw3DBuffers(0), m_SampleRate(22050), m_Channels(2), m_BitsPerSample(16), m_CoordScale(1),
      m_DistanceFactor(1.0f), m_DopplerFactor(1.0f), m_RolloffFactor(1.0f), m_Max3DPan((float)DSBPAN_RIGHT),
      m_Window(nullptr), m_NextArchID(1),
      m_Listener(nullptr), m_DirectSound(nullptr), m_Primary(nullptr),
      m_CoInitialized(false)
{
    m_Front = {0.0f, 0.0f, 1.0f};
    m_Up = {0.0f, 1.0f, 0.0f};
    m_Position = {};
    m_Velocity = {};
}

// Retail: 0x06ee1de0
CSoundManager::~CSoundManager()
{
    ShutdownDevice();
}

// The manager takes its bit count from the fourth word and ignores the second.
Genresult DACOM_API CSoundManager::SetPcmFormat(unsigned short* fmt)
{
    m_SampleRate = fmt[FMT8_SAMPLES_PER_SEC];
    m_Channels = fmt[FMT8_CHANNELS];
    m_BitsPerSample = (unsigned long)fmt[FMT8_BLOCK_ALIGN] << 3;
    return GR_OK;
}

// Retail: 0x06ee1ff0
Genresult DACOM_API CSoundManager::GetPcmFormat(unsigned short* fmt)
{
    fmt[FMT8_SAMPLES_PER_SEC] = (unsigned short)m_SampleRate;
    fmt[FMT8_CHANNELS] = (unsigned short)m_Channels;
    fmt[FMT8_BLOCK_ALIGN] = (unsigned short)(m_BitsPerSample >> 3);
    fmt[FMT8_BYTES_PER_SAMPLE] = (unsigned short)((unsigned long)fmt[FMT8_BLOCK_ALIGN] / m_Channels);
    return GR_OK;
}

Genresult DACOM_API CSoundManager::SetMasterGain(float gain)
{
    m_MasterGain = gain;
    return GR_OK;
}

Genresult DACOM_API CSoundManager::SetMaxChannels(unsigned long count)
{
    m_MaxChannels = count;
    return GR_OK;
}

Genresult DACOM_API CSoundManager::SetSpeakerConfig(unsigned long index)
{
    if (m_DirectSound == nullptr || index < 1 || index >= _countof(SPEAKER_TABLE))
        return GR_GENERIC;
    m_DirectSound->SetSpeakerConfig(SPEAKER_TABLE[index]);
    return GR_OK;
}

float DACOM_API CSoundManager::GetMasterGain()
{
    return m_MasterGain;
}

unsigned long DACOM_API CSoundManager::GetMaxChannels()
{
    return m_MaxChannels;
}

// Return the table index, or SPEAKER_CONFIG_UNKNOWN for an unavailable or unrecognised
// configuration.
unsigned long DACOM_API CSoundManager::GetSpeakerConfig()
{
    if (m_DirectSound == nullptr)
        return SPEAKER_CONFIG_UNKNOWN;
    DWORD config = 0;
    if (m_DirectSound->GetSpeakerConfig(&config) < 0)
        return SPEAKER_CONFIG_UNKNOWN;
    unsigned long index = 0;
    while (index < _countof(SPEAKER_TABLE))
    {
        if (SPEAKER_TABLE[index] == config)
            return index;
        ++index;
    }
    return SPEAKER_CONFIG_UNKNOWN;
}

// Save the previous EAX settings on first use so ShutdownDevice can restore them.
// Retail: 0x06ee2100
Genresult DACOM_API CSoundManager::SetEaxPreview(int env, float vol, float decay, float damp)
{
    // An out-of-range env becomes 0 (not clamped to the last one). The values are stored before the
    // SOUND_FLAG_EAX test. The probe buffer comes from DsBufferDescWrapper.
    if (m_DirectSound == nullptr)
        return GR_GENERIC;

    m_EaxEnv = ((unsigned int)env < EAX_ENVIRONMENT_COUNT) ? env : 0;
    // Each clamp compares the float against a double constant; NaN is stored unchanged.
    if ((double)vol < EAX_REVERB_VOLUME_MIN)
        m_EaxVol = (float)EAX_REVERB_VOLUME_MIN;
    else if ((double)vol > EAX_REVERB_VOLUME_MAX)
        m_EaxVol = (float)EAX_REVERB_VOLUME_MAX;
    else
        m_EaxVol = vol;
    if ((double)decay < EAX_REVERB_DECAY_MIN)
        m_EaxDecay = (float)EAX_REVERB_DECAY_MIN;
    else if ((double)decay > EAX_REVERB_DECAY_MAX)
        m_EaxDecay = (float)EAX_REVERB_DECAY_MAX;
    else
        m_EaxDecay = decay;
    if ((double)damp < EAX_REVERB_DAMPING_MIN)
        m_EaxDamp = (float)EAX_REVERB_DAMPING_MIN;
    else if ((double)damp > EAX_REVERB_DAMPING_MAX)
        m_EaxDamp = (float)EAX_REVERB_DAMPING_MAX;
    else
        m_EaxDamp = damp;

    if ((m_Flags & SOUND_FLAG_EAX) == 0)
        return GR_GENERIC;

    WAVEFORMATEX format;
    FillProbeFormat(&format);

    DsBufferDescWrapper wrapper(&format);
    if (m_DirectSound->CreateSoundBuffer(&wrapper.Desc, &wrapper.Buffer, nullptr) != 0)
    {
        wrapper.ReleaseBuffer();
        return GR_GENERIC;
    }

    IKsPropertySet* propertySet = nullptr;
    if (wrapper.Buffer->QueryInterface(IID_KS_PROPERTY_SET, reinterpret_cast<void**>(&propertySet)) !=
        0)
    {
        wrapper.ReleaseBuffer();
        return GR_GENERIC;
    }

    ULONG support = 0;
    if (propertySet->QuerySupport(DS_PROP_SET_EAX20_BUFFER, EAX_REVERB_ALL_PROPERTIES, &support) != 0 || (support & (KS_PROPERTY_SUPPORT_GET | KS_PROPERTY_SUPPORT_SET)) == 0)
    {
        propertySet->Release();
        wrapper.ReleaseBuffer();
        return GR_GENERIC;
    }

    if ((m_CapsFlags & SOUND_FLAG_EAX) == 0)
    {
        // The buffer is not pre-zeroed and the Get result is ignored; whatever is there lands
        // in the m_SavedEax* fields.
        unsigned long cached[4];
        propertySet->Get(DS_PROP_SET_EAX20_BUFFER, EAX_REVERB_ALL_PROPERTIES, nullptr, 0, cached,
                         sizeof(cached), nullptr);
        m_SavedEaxEnv = cached[0];
        BitCopy(m_SavedEaxVol, cached[1]);
        BitCopy(m_SavedEaxDecay, cached[2]);
        BitCopy(m_SavedEaxDamp, cached[3]);
        m_CapsFlags |= SOUND_FLAG_EAX;
    }

    struct EaxBlob
    {
        unsigned long Env;
        float Vol;
        float Decay;
        float Damp;
    };
    EaxBlob blob;
    blob.Env = (unsigned long)m_EaxEnv;
    blob.Vol = m_EaxVol;
    blob.Decay = m_EaxDecay;
    blob.Damp = m_EaxDamp;
    propertySet->Set(DS_PROP_SET_EAX20_BUFFER, EAX_REVERB_ALL_PROPERTIES, nullptr, 0, &blob, sizeof(blob));
    // The property set is released as on the failure paths.
    propertySet->Release();
    wrapper.ReleaseBuffer();
    return GR_OK;
}

// Retail: 0x06ee2350
Genresult DACOM_API CSoundManager::GetEaxPreview(unsigned int* env, float* vol, float* decay,
                                                float* damp)
{
    *env = (unsigned int)m_EaxEnv;
    BitCopy(*vol, m_EaxVol);
    BitCopy(*decay, m_EaxDecay);
    BitCopy(*damp, m_EaxDamp);
    return BitCast<Genresult>(*damp);
}

// Retail: 0x06ee6d50
void CSoundManager::ApplyListener()
{
    // Pushes the stored listener state as-is. Every listener call here and in the setters below
    // is DS3D_DEFERRED; the mixer commits them.
    if (m_Listener == nullptr)
        return;
    m_Listener->SetOrientation(m_Front.x, m_Front.y, m_Front.z, m_Up.x, m_Up.y, m_Up.z, DS3D_DEFERRED);
    m_Listener->SetPosition(m_Position.x, m_Position.y, m_Position.z, DS3D_DEFERRED);
    m_Listener->SetVelocity(m_Velocity.x, m_Velocity.y, m_Velocity.z, DS3D_DEFERRED);
    m_Listener->SetDistanceFactor(m_DistanceFactor, DS3D_DEFERRED);
    m_Listener->SetDopplerFactor(m_DopplerFactor, DS3D_DEFERRED);
    m_Listener->SetRolloffFactor(m_RolloffFactor, DS3D_DEFERRED);
}

// Retail: 0x06ee23d0
Genresult DACOM_API CSoundManager::SetOrientation(Vector* front, Vector* up)
{
    // Front is stored negated; both Z components are scaled by m_CoordScale.
    const float scale = (float)m_CoordScale;
    m_Front.x = -front->x;
    m_Front.y = -front->y;
    m_Front.z = -front->z * scale;
    m_Up.x = up->x;
    m_Up.y = up->y;
    m_Up.z = up->z * scale;
    if (m_Listener != nullptr)
    {
        m_Listener->SetOrientation(m_Front.x, m_Front.y, m_Front.z, m_Up.x, m_Up.y, m_Up.z, DS3D_DEFERRED);
    }
    return GR_OK;
}

// Retail: 0x06ee2380
Genresult DACOM_API CSoundManager::SetOrientationFromMatrix(const Matrix* orient)
{
    // Front = column 2, Up = column 1, passed on to SetOrientation.
    Vector inUp;
    Vector inFront;
    inUp = {orient->e[0][1], orient->e[1][1], orient->e[2][1]};
    inFront = {orient->e[0][2], orient->e[1][2], orient->e[2][2]};
    return SetOrientation(&inFront, &inUp);
}

// Retail: 0x06ee24a0
Genresult DACOM_API CSoundManager::SetListenerPosition(Vector* pos)
{
    // The scaled Z is stored back.
    const float scale = (float)m_CoordScale;
    m_Position.x = pos->x;
    m_Position.y = pos->y;
    m_Position.z = pos->z * scale;
    if (m_Listener != nullptr)
        m_Listener->SetPosition(m_Position.x, m_Position.y, m_Position.z, DS3D_DEFERRED);
    return GR_OK;
}

// Retail: 0x06ee2500
Genresult DACOM_API CSoundManager::SetListenerVelocity(Vector* vel)
{
    // The scaled Z is stored back.
    const float scale = (float)m_CoordScale;
    m_Velocity.x = vel->x;
    m_Velocity.y = vel->y;
    m_Velocity.z = vel->z * scale;
    if (m_Listener != nullptr)
        m_Listener->SetVelocity(m_Velocity.x, m_Velocity.y, m_Velocity.z, DS3D_DEFERRED);
    return GR_OK;
}

Genresult DACOM_API CSoundManager::SetDistanceFactor(float value)
{
    m_DistanceFactor = value;
    if (m_Listener != nullptr)
        m_Listener->SetDistanceFactor(value, DS3D_DEFERRED);
    return GR_OK;
}

Genresult DACOM_API CSoundManager::SetDopplerFactor(float value)
{
    m_DopplerFactor = value;
    if (m_Listener != nullptr)
        m_Listener->SetDopplerFactor(value, DS3D_DEFERRED);
    return GR_OK;
}

Genresult DACOM_API CSoundManager::SetRolloffFactor(float value)
{
    m_RolloffFactor = value;
    if (m_Listener != nullptr)
        m_Listener->SetRolloffFactor(value, DS3D_DEFERRED);
    return GR_OK;
}

// Retail: 0x06ee2730
Genresult DACOM_API CSoundManager::GetOrientationSpace(Vector* front, Vector* up)
{
    // Undoes SetOrientation's negation of Front.
    const float scale = (float)m_CoordScale;
    front->x = m_Front.x;
    front->y = m_Front.y;
    front->z = m_Front.z * scale;
    front->x = -front->x;
    front->y = -front->y;
    front->z = -front->z;
    up->x = m_Up.x;
    up->y = m_Up.y;
    up->z = m_Up.z * scale;
    return GR_OK;
}

// Retail: 0x06ee25f0
Genresult DACOM_API CSoundManager::GetOrientationMatrix(Matrix* out9)
{
    // Right comes from the stored m_Front / m_Up; SOUND_FLAG_RIGHT_HANDED picks the operand
    // order. Each term is a product of two floats (exact) and one subtraction, rounded
    // once to float. Column-major out: [0/3/6] Right (Z scaled), [1/4/7] Up, [2/5/8] Front.
    Vector spaceFront;
    Vector spaceUp;
    GetOrientationSpace(&spaceFront, &spaceUp);
    const double fx = m_Front.x;
    const double fy = m_Front.y;
    const double fz = m_Front.z;
    const double ux = m_Up.x;
    const double uy = m_Up.y;
    const double uz = m_Up.z;
    Vector right;
    if ((m_Flags & SOUND_FLAG_RIGHT_HANDED) != 0)
    {
        right = {static_cast<float>(uz * fy - fz * uy), static_cast<float>(fz * ux - uz * fx), static_cast<float>(fx * uy - ux * fy)};
    }
    else
    {
        right = {static_cast<float>(uy * fz - fy * uz), static_cast<float>(fx * uz - fz * ux), static_cast<float>(fy * ux - fx * uy)};
    }
    out9->e[0][0] = right.x;
    out9->e[0][1] = spaceUp.x;
    out9->e[0][2] = spaceFront.x;
    out9->e[1][0] = right.y;
    out9->e[1][1] = spaceUp.y;
    out9->e[1][2] = spaceFront.y;
    out9->e[2][0] = static_cast<float>((double)m_CoordScale * right.z);
    out9->e[2][1] = spaceUp.z;
    out9->e[2][2] = spaceFront.z;
    return GR_OK;
}

// Retail: 0x06ee27c0
Genresult DACOM_API CSoundManager::GetListenerPosition(Vector* out)
{
    out->x = m_Position.x;
    out->y = m_Position.y;
    out->z = m_Position.z * (float)m_CoordScale;
    return GR_OK;
}

// Retail: 0x06ee2810
Genresult DACOM_API CSoundManager::GetListenerVelocity(Vector* out)
{
    out->x = m_Velocity.x;
    out->y = m_Velocity.y;
    out->z = m_Velocity.z * (float)m_CoordScale;
    return GR_OK;
}

float DACOM_API CSoundManager::GetDistanceFactor()
{
    return m_DistanceFactor;
}

float DACOM_API CSoundManager::GetDopplerFactor()
{
    return m_DopplerFactor;
}

float DACOM_API CSoundManager::GetRolloffFactor()
{
    return m_RolloffFactor;
}

// Retail: 0x06ee2890
Genresult DACOM_API CSoundManager::EaxGetInstance(void* id, GUID* set, unsigned long prop, void* buf,
                                                 unsigned long cb, unsigned long* pcb)
{
    // The global instance list, matched on the play key. The Get result is ignored.
    Genresult result = GR_GENERIC;
    const SoundInstanceList::iterator found = FindInstanceByKey(id);
    if (found == s_Instances.end())
        return result;
    IKsPropertySet* propertySet = nullptr;
    if (found->Buffer->QueryInterface(IID_KS_PROPERTY_SET, reinterpret_cast<void**>(&propertySet)) != 0)
        return result;

    ULONG support = 0;
    propertySet->QuerySupport(*set, prop, &support);
    if ((support & KS_PROPERTY_SUPPORT_GET) != 0)
    {
        propertySet->Get(*set, prop, nullptr, 0, buf, cb, pcb);
        result = GR_OK;
    }
    propertySet->Release();
    return result;
}

// Retail: 0x06ee2a40
Genresult DACOM_API CSoundManager::EaxSetInstance(void* id, GUID* set, unsigned long prop, void* data,
                                                 unsigned long cb)
{
    // As EaxGetInstance.
    Genresult result = GR_GENERIC;
    const SoundInstanceList::iterator found = FindInstanceByKey(id);
    if (found == s_Instances.end())
        return result;
    IKsPropertySet* propertySet = nullptr;
    if (found->Buffer->QueryInterface(IID_KS_PROPERTY_SET, reinterpret_cast<void**>(&propertySet)) != 0)
        return result;

    ULONG support = 0;
    propertySet->QuerySupport(*set, prop, &support);
    if ((support & KS_PROPERTY_SUPPORT_SET) != 0)
    {
        propertySet->Set(*set, prop, nullptr, 0, data, cb);
        result = GR_OK;
    }
    propertySet->Release();
    return result;
}

// Retail: 0x06ee2940
Genresult DACOM_API CSoundManager::EaxGetPrimary(GUID* set, unsigned long prop, void* buf,
                                                unsigned long cb, unsigned long* pcb)
{
    // A 22050/16/2 probe buffer is created, but the property set is queried on the primary
    // buffer (m_Primary). The Get result is ignored.
    Genresult result = GR_GENERIC;
    if (m_DirectSound == nullptr)
        return result;

    WAVEFORMATEX format;
    FillProbeFormat(&format);

    DsBufferDescWrapper wrapper(&format);
    m_DirectSound->CreateSoundBuffer(&wrapper.Desc, &wrapper.Buffer, nullptr);
    if (wrapper.Buffer != nullptr)
    {
        IKsPropertySet* propertySet = nullptr;
        if (m_Primary->QueryInterface(IID_KS_PROPERTY_SET, reinterpret_cast<void**>(&propertySet)) == 0)
        {
            ULONG support = 0;
            propertySet->QuerySupport(*set, prop, &support);
            if ((support & KS_PROPERTY_SUPPORT_GET) != 0)
            {
                propertySet->Get(*set, prop, nullptr, 0, buf, cb, pcb);
                result = GR_OK;
            }
            propertySet->Release();
        }
    }
    wrapper.ReleaseBuffer();
    return result;
}

// Retail: 0x06ee2af0
Genresult DACOM_API CSoundManager::EaxSetPrimary(GUID* set, unsigned long prop, void* data,
                                                unsigned long cb)
{
    // As EaxGetPrimary.
    Genresult result = GR_GENERIC;
    if (m_DirectSound == nullptr)
        return result;

    WAVEFORMATEX format;
    FillProbeFormat(&format);

    DsBufferDescWrapper wrapper(&format);
    m_DirectSound->CreateSoundBuffer(&wrapper.Desc, &wrapper.Buffer, nullptr);
    if (wrapper.Buffer != nullptr)
    {
        IKsPropertySet* propertySet = nullptr;
        if (m_Primary->QueryInterface(IID_KS_PROPERTY_SET, reinterpret_cast<void**>(&propertySet)) == 0)
        {
            ULONG support = 0;
            propertySet->QuerySupport(*set, prop, &support);
            if ((support & KS_PROPERTY_SUPPORT_SET) != 0)
            {
                propertySet->Set(*set, prop, nullptr, 0, data, cb);
                result = GR_OK;
            }
            propertySet->Release();
        }
    }
    wrapper.ReleaseBuffer();
    return result;
}

// The caller owns a reference on success.
// Retail: 0x06ee31d0
CSoundArchetype* CSoundManager::LookupArchetype(int id)
{
    if (id == NO_ARCHETYPE_ID)
        return nullptr;
    for (const ArchMapEntry& entry : m_Archetypes)
    {
        if (entry.ID == id)
        {
            entry.Archetype->AddRef();
            return entry.Archetype;
        }
    }
    return nullptr;
}

// The manager takes the caller's reference.
int CSoundManager::InsertArchetype(CSoundArchetype* archetype)
{
    if (archetype == nullptr)
        return NO_ARCHETYPE_ID;
    const int id = (int)m_NextArchID;
    ++m_NextArchID;
    m_Archetypes.push_back({id, archetype});
    return id;
}

// Retail: 0x06ee4740
void CSoundManager::StopInstancesForArch(int archID)
{
    for (auto it = s_Instances.begin(); it != s_Instances.end();)
    {
        if (it->PlayKey->GetArchID() != archID)
        {
            ++it;
            continue;
        }
        EnterCriticalSection(&s_InstanceLock);
        it = s_Instances.erase(it);
        SetEvent(s_MixerEvent);
        LeaveCriticalSection(&s_InstanceLock);
    }
}

// Retail: 0x06ee4800
void CSoundManager::DestroyAllArchetypes()
{
    // Releasing an instance can call the client, so the size is read again for every archetype.
    for (size_t index = 0; index < m_Archetypes.size(); ++index)
    {
        StopInstancesForArch(m_Archetypes[index].ID);
        m_Archetypes[index].Archetype->Release();
    }
    m_Archetypes.clear();
}

// Releasing a source can delete it, and the source then calls DetachPlayKey. ClearAttached and StopAllInstances
// therefore empty the manager's list before they release anything.
void CSoundManager::ClearAttached()
{
    std::list<ISoundSource*> detached;
    detached.swap(m_AttachedSources);
    for (ISoundSource* const source : detached)
        source->Release();
}

void CSoundManager::StopAllInstances()
{
    SoundInstanceList stopped;
    EnterCriticalSection(&s_InstanceLock);
    stopped.swap(s_Instances);
    SetEvent(s_MixerEvent);
    LeaveCriticalSection(&s_InstanceLock);
}

SoundInstanceList::iterator CSoundManager::FindInstanceByKey(const void* playKey)
{
    return std::find_if(s_Instances.begin(), s_Instances.end(),
                        [playKey](const SoundInstance& instance) { return instance.PlayKey == playKey; });
}

bool CSoundManager::IsAttached(ISoundSource* playKey)
{
    return std::find(m_AttachedSources.begin(), m_AttachedSources.end(), playKey) != m_AttachedSources.end();
}

void CSoundManager::RefreshInstancePose(SoundInstance* instance)
{
    // DistSq stays on the FPU and is rounded once to float.
    if (instance->PlayKey->Is3d() == 0)
        return;
    instance->Position = m_Position;
    instance->MinDistance = DEFAULT_MIN_DISTANCE;
    instance->MaxDistance = DEFAULT_MAX_DISTANCE;
    instance->PlayKey->GetPosition(&instance->Position);
    instance->PlayKey->GetMaxDistance(&instance->MaxDistance);
    instance->PlayKey->GetMinDistance(&instance->MinDistance);
    instance->Position.z *= (float)m_CoordScale;
    instance->MaxDistSq = instance->MaxDistance * instance->MaxDistance;
    instance->MinDistSq = instance->MinDistance * instance->MinDistance;
    Vector delta;
    SubVec3(&delta, &instance->Position, &m_Position);
    instance->Direction = delta;
    const double dirX = instance->Direction.x;
    const double dirY = instance->Direction.y;
    const double dirZ = instance->Direction.z;
    instance->DistSq = (float)((dirX * dirX + dirY * dirY) + dirZ * dirZ);
}

bool CSoundManager::MixerAllowCreate(ISoundSource* playKey)
{
    // Inline in the mixer. A distance-culled archetype (SOUND_ARCH_MUTE3D_AT_MAX_DISTANCE) is
    // allowed only when max^2 > dist^2; equal and NaN deny.
    if (!playKey->Is3d())
        return true;
    const int archID = playKey->GetArchID();
    CSoundArchetype* archetype = LookupArchetype(archID);
    if (archetype == nullptr)
        return false;
    bool allow = true;
    if ((archetype->GetFlags() & SOUND_ARCH_MUTE3D_AT_MAX_DISTANCE) != 0)
    {
        // The position local is not pre-initialised; GetPosition fills it.
        Vector srcPos;
        playKey->GetPosition(&srcPos);
        srcPos.z *= (float)m_CoordScale;
        float maxDist = FLT_MAX;
        playKey->GetMaxDistance(&maxDist);
        // Each difference is rounded to float.
        const float dz = (float)((double)srcPos.z - m_Position.z);
        const float dy = (float)((double)srcPos.y - m_Position.y);
        const float dx = (float)((double)srcPos.x - m_Position.x);
        Vector delta;
        StoreVec3(&delta, dx, dy, dz);
        const double distSq = ((double)delta.z * delta.z +
                               (double)delta.y * delta.y) +
                              (double)delta.x * delta.x;
        const double maxSq = (double)maxDist * maxDist;
        if (!(maxSq > distSq))
            allow = false;
    }
    archetype->Release();
    return allow;
}

void CSoundManager::MixerApplyEax(SoundInstance* instance)
{
    // The tail of MixerApplyInstance. The QuerySupport result is ignored; only its SET bit is tested.
    if ((m_CapsFlags & SOUND_FLAG_EAX) == 0)
        return;
    unsigned long probe = 0;
    const int probeHr = instance->PlayKey->GetEaxEnvironment(&probe);
    if (probeHr != 0)
        return;
    IKsPropertySet* propertySet;
    if (instance->Buffer->QueryInterface(IID_KS_PROPERTY_SET, reinterpret_cast<void**>(&propertySet)) != 0)
        return;
    ULONG support = 0;
    propertySet->QuerySupport(DS_PROP_SET_EAX20_LISTENER, 1, &support);
    if ((support & KS_PROPERTY_SUPPORT_SET) != 0)
        propertySet->Set(DS_PROP_SET_EAX20_LISTENER, 1, nullptr, 0, &probe, sizeof(probe));
    propertySet->Release();
}

// Helpers local to this file.
namespace
{
    // Sets the pan when it differs from the buffer's. True when it was set.
    bool SetBufferPan(IDirectSoundBuffer* buffer, long wantPan)
    {
        long currentPan = 0;
        buffer->GetPan(&currentPan);
        if (wantPan == currentPan)
            return false;
        buffer->SetPan(wantPan);
        return true;
    }

    // Sets the buffer's frequency from the archetype's sample rate and the source's pitch.
    void ApplyPitch(SoundInstance* instance, CSoundArchetype* archetype)
    {
        // Unsigned clamp to [DSBFREQUENCY_MIN, DSBFREQUENCY_MAX].
        const int rate = (int)archetype->GetSamplesPerSec();
        float pitch;
        if (instance->PlayKey->GetPitch(&pitch) >= 0)
        {
            unsigned long frequency = Ftol32(PitchToMultiplier(pitch) * (double)rate);
            if (frequency > DSBFREQUENCY_MAX)
                frequency = DSBFREQUENCY_MAX;
            else if (frequency < DSBFREQUENCY_MIN)
                frequency = DSBFREQUENCY_MIN;
            if (instance->Buffer->SetFrequency(frequency) < 0)
            {
                char message[0x2000];
                Fdump(FDUMP_WARNING, __LINE__,
                      FormatFdumpText(message, "SoundMgr:Couldn't set freq to %d.\n",
                                        frequency));
            }
        }
    }
} // namespace

// Passes the source's sound cone to the 3D buffer.
void CSoundManager::ApplyConeSettings(SoundInstance* instance, unsigned long apply)
{
    ISoundSource* playKey = instance->PlayKey;
    IDirectSound3DBuffer* buffer3d = instance->Buffer3d;
    unsigned long inside = DS3D_DEFAULTCONEANGLE;
    unsigned long outside = DS3D_DEFAULTCONEANGLE;
    if (playKey->GetConeAngles(&inside, &outside) >= 0)
    {
        if (inside > DS3D_MAXCONEANGLE)
            inside = DS3D_MAXCONEANGLE;
        if (outside > DS3D_MAXCONEANGLE)
            outside = DS3D_MAXCONEANGLE;
        buffer3d->SetConeAngles(inside, outside, apply);

        // Zeroed vector, result ignored.
        Vector coneDir = {};
        playKey->GetConeOrientation(&coneDir);
        coneDir.z = (float)((double)m_CoordScale *
                                       (double)coneDir.z);
        buffer3d->SetConeOrientation(coneDir.x, coneDir.y, coneDir.z, apply);

        // Zeroed, result ignored; NaN passes both clamps.
        float outsideVol = 0.0f;
        playKey->GetConeOutsideVolume(&outsideVol);
        float scaledVol = outsideVol * MILLIBELS_PER_DECIBEL;
        if (scaledVol < (float)DSBVOLUME_MIN)
            scaledVol = (float)DSBVOLUME_MIN;
        else if (scaledVol > (float)DSBVOLUME_MAX)
            scaledVol = (float)DSBVOLUME_MAX;
        buffer3d->SetConeOutsideVolume((LONG)scaledVol, apply);
    }
}

// Passes mode, cone, velocity, distances and position of a 3D source to its 3D buffer.
void CSoundManager::ApplyBuffer3D(SoundInstance* instance, bool was3d, unsigned long apply)
{
    ISoundSource* playKey = instance->PlayKey;
    IDirectSound3DBuffer* buffer3d = instance->Buffer3d;
    if (!was3d)
        buffer3d->SetMode(DS3DMODE_NORMAL, apply);
    if ((m_CapsFlags & SOUND_FLAG_HW3D) != 0)
        instance->StatusFlags |= INSTANCE_WANT_HARDWARE;

    unsigned long soundMode = 0;
    if (playKey->GetSoundMode(&soundMode) >= 0)
    {
        unsigned long dsMode = DS3DMODE_NORMAL;
        if (soundMode == SOUND_MODE_HEAD_RELATIVE)
            dsMode = DS3DMODE_HEADRELATIVE;
        else if (soundMode != SOUND_MODE_NORMAL)
        {
            Fdump(FDUMP_WARNING, __LINE__, "Invalid sound mode specified.\n");
            dsMode = DS3DMODE_NORMAL;
        }
        buffer3d->SetMode(dsMode, apply);
    }

    ApplyConeSettings(instance, apply);

    Vector velocity = {};
    if (playKey->GetVelocity(&velocity) >= 0)
    {
        velocity.z = (float)((double)m_CoordScale *
                                        (double)velocity.z);
        buffer3d->SetVelocity(velocity.x, velocity.y, velocity.z, apply);
    }

    // The clamped distances are written back.
    instance->MinDistance = ClampDsDistance(instance->MinDistance);
    buffer3d->SetMinDistance(instance->MinDistance, apply);
    instance->MaxDistance = ClampDsDistance(instance->MaxDistance);
    buffer3d->SetMaxDistance(instance->MaxDistance, apply);
    buffer3d->SetPosition(instance->Position.x, instance->Position.y, instance->Position.z, apply);
}

// Pans a 3D source without a 3D buffer by its direction from the listener. True when the pan was
// set.
bool CSoundManager::ApplySoftware3DPan(SoundInstance* instance, float dist)
{
    // Listener right = Up x Front on the FPU; the normalised direction is stored
    // back as floats. No clamp on the pan.
    const double rightX = (double)m_Up.y * m_Front.z -
                          (double)m_Up.z * m_Front.y;
    const double rightY = (double)m_Front.x * m_Up.z -
                          (double)m_Front.z * m_Up.x;
    const double rightZ = (double)m_Front.y * m_Up.x -
                          (double)m_Front.x * m_Up.y;
    const double invDist = 1.0 / (double)dist;
    instance->Direction.x = (float)(invDist * instance->Direction.x);
    instance->Direction.y = (float)(invDist * instance->Direction.y);
    instance->Direction.z = (float)(invDist * instance->Direction.z);
    const double dot = ((double)instance->Direction.z * rightZ +
                        (double)instance->Direction.y * rightY) +
                       (double)instance->Direction.x * rightX;
    const long wantPan = (long)Ftol32(dot * m_Max3DPan);
    return SetBufferPan(instance->Buffer, wantPan);
}

// Apply the source settings to the duplicate buffer. Without a DirectSound 3D interface,
// compute attenuation and pan from the listener pose here.
// Retail: 0x06ee64c0
bool CSoundManager::MixerApplyInstance(SoundInstance* instance)
{
    // The mixer ignores the result. The listener pose is set by ApplyListenerFromSource, not
    // here.
    ISoundSource* playKey = instance->PlayKey;

    // The play key and DirectSound use opposite values for immediate and deferred updates.
    unsigned long apply = DS3D_DEFERRED;
    unsigned long applyMode = 0;
    const int applyHr = playKey->GetApplyMode(&applyMode);
    if (applyHr >= 0)
    {
        if (applyMode == APPLY_MODE_DEFERRED)
            apply = DS3D_DEFERRED;
        else if (applyMode == APPLY_MODE_IMMEDIATE)
            apply = DS3D_IMMEDIATE;
        else
        {
            Fdump(FDUMP_WARNING, __LINE__, "Invalid apply mode specified");
            apply = DS3D_DEFERRED;
        }
    }

    float clientAtten = 0.0f;
    playKey->GetAttenuation(&clientAtten);

    const bool was3d = instance->Is3DCache;
    const bool is3d = playKey->Is3d();
    instance->Is3DCache = is3d;

    // 3D: set when the sound just became 3D; 2D: set when it just stopped being 3D. Any
    // SetPan / SetVolume below sets it too.
    unsigned char changed;
    IDirectSound3DBuffer* buffer3d = instance->Buffer3d;
    if (is3d)
    {
        changed = !was3d ? 1 : 0;
        if (buffer3d != nullptr)
        {
            ApplyBuffer3D(instance, was3d, apply);
        }
        else
        {
            // Software 3D: Dist = DistSq * invsqrt(DistSq) (one Newton step).
            const float dist = QuakeDistance(instance->DistSq);
            if (instance->DistSq > instance->MinDistSq)
                clientAtten = SoftwareAttenuation(instance->MinDistance, dist, m_DistanceFactor,
                                                  m_RolloffFactor, clientAtten);

            if ((instance->DsCapsFlags & DSBCAPS_CTRLPAN) != 0 && ApplySoftware3DPan(instance, dist))
                changed = 1;
        }
    }
    else
    {
        changed = was3d;
        if (buffer3d != nullptr && was3d != 0)
            buffer3d->SetMode(DS3DMODE_DISABLE, apply);
        if ((instance->DsCapsFlags & DSBCAPS_CTRLPAN) != 0)
        {
            // Signed clamp.
            long clientPan = 0;
            if (playKey->GetPan(&clientPan) >= 0)
            {
                if (clientPan < DSBPAN_LEFT)
                    clientPan = DSBPAN_LEFT;
                else if (clientPan > DSBPAN_RIGHT)
                    clientPan = DSBPAN_RIGHT;
                if (SetBufferPan(instance->Buffer, clientPan))
                    changed = 1;
            }
        }
    }

    // The lookup result is not tested: DestroyArchetype stops every instance of that
    // archetype, so the source of an instance in the list always has one.
    CSoundArchetype* archetype = LookupArchetype(playKey->GetArchID());
    if ((instance->StatusFlags & INSTANCE_FREQUENCY) != 0)
        ApplyPitch(instance, archetype);
    const float archGain = archetype->GetGain();
    archetype->Release();

    // Computed on the FPU; NaN passes both clamps.
    double volume = (((double)archGain + m_MasterGain) + clientAtten) * MILLIBELS_PER_DECIBEL;
    if (volume > DSBVOLUME_MAX)
        volume = DSBVOLUME_MAX;
    else if (volume < DSBVOLUME_MIN)
        volume = DSBVOLUME_MIN;
    instance->ForegroundVolume = (long)Ftol32(volume);
    const long wantVolume = BufferVolume(instance->ForegroundVolume);
    long currentVolume = 0;
    instance->Buffer->GetVolume(&currentVolume);
    if (wantVolume != currentVolume)
    {
        instance->Buffer->SetVolume(wantVolume);
        changed = 1;
    }

    MixerApplyEax(instance);
    return changed;
}

// Retail: 0x06ee6070
bool CSoundManager::OneShotAlreadyExpired(ISoundSource* playKey)
{
    // Unsigned compare.
    if (playKey->IsLooping())
        return false;
    const int archID = playKey->GetArchID();
    CSoundArchetype* archetype = LookupArchetype(archID);
    if (archetype == nullptr)
        return true;
    const unsigned long durationMs = ScaledDurationMs(archetype, playKey);
    const unsigned long startTick = playKey->GetStartTick();
    archetype->Release();
    return m_CurrentTickMs > (durationMs + startTick);
}

// Retail: 0x06ee6e20
void CSoundManager::ApplyListenerFromSource(ISoundListenerPose* pose)
{
    // Position and velocity share one vector. The three factors share one float.
    // Each successful getter can see the value left by the preceding call.
    Vector inFront;
    Vector inUp;
    inFront = {0.0f, 0.0f, 1.0f};
    inUp = {0.0f, 1.0f, 0.0f};
    Vector inVec = {};
    float inScalar = 1.0f;
    if (pose->GetOrientation(&inFront, &inUp) >= 0)
        SetOrientation(&inFront, &inUp);
    if (pose->GetPosition(&inVec) >= 0)
        SetListenerPosition(&inVec);
    if (pose->GetVelocity(&inVec) >= 0)
        SetListenerVelocity(&inVec);
    if (pose->GetDistanceFactor(&inScalar) >= 0)
        SetDistanceFactor(inScalar);
    if (pose->GetDopplerFactor(&inScalar) >= 0)
        SetDopplerFactor(inScalar);
    if (pose->GetRolloffFactor(&inScalar) >= 0)
        SetRolloffFactor(inScalar);
    ApplyListener();
}

// Convert elapsed milliseconds to a pitch-adjusted byte offset. Return whether MixerTick
// should issue Play after positioning the buffer.
// Retail: 0x06ee6b70
unsigned char CSoundManager::MixerSetStartOffset(SoundInstance* instance)
{
    // The result gates the mixer's Play.
    ISoundSource* playKey = instance->PlayKey;
    unsigned long tick;
    if ((instance->StatusFlags & INSTANCE_STARTED) == 0)
    {
        playKey->MarkStarted();
        tick = playKey->GetStartTick();
    }
    else
    {
        tick = playKey->GetStartTick();
        if (instance->LastStartTick == tick)
            return 0;
    }
    instance->LastStartTick = tick;
    if (s_NeverSetStartPos != 0)
        return 1;
    CSoundArchetype* archetype = LookupArchetype(playKey->GetArchID());
    if (archetype == nullptr)
        return 0;
    unsigned long delta = m_CurrentTickMs - tick;
    if ((instance->StatusFlags & INSTANCE_FREQUENCY) != 0)
    {
        // A failed GetPitch clears INSTANCE_FREQUENCY.
        float pitch;
        double multiplier = 1.0;
        if (playKey->GetPitch(&pitch) == 0)
            multiplier = PitchToMultiplier(pitch);
        else
            instance->StatusFlags &= ~INSTANCE_FREQUENCY;
        delta = Ftol32((double)(unsigned long long)delta * multiplier);
    }
    unsigned long samples =
        Ftol32(((double)(unsigned long long)delta *
                (double)SECONDS_PER_MILLISECOND) *
               (double)(int)archetype->GetSamplesPerSec());
    // No zero-length loop guard.
    if (playKey->IsLooping() != 0 && samples > archetype->GetLoopEnd())
        samples = ((samples - archetype->GetLoopStart()) % (archetype->GetLoopEnd() - archetype->GetLoopStart())) +
                  archetype->GetLoopStart();
    const unsigned long byteOffset = (unsigned long)archetype->GetBlockAlign() * samples;
    const unsigned long maxBytes =
        archetype->GetNumFrames() * (unsigned long)archetype->GetBlockAlign();
    // A start offset past the end of the sound releases the looked-up archetype as the
    // other exit does.
    if (maxBytes <= byteOffset)
    {
        archetype->Release();
        return false;
    }
    if (s_DisplayExtraDebug != 0 && !playKey->IsLooping())
    {
        char line[0x2000];
        Fdump(FDUMP_NOTICE, __LINE__,
              FormatFdumpText(line, "Setting start offset %d for non-looping instance of %d.\n",
                                (int)byteOffset, playKey->GetArchID()));
    }
    instance->Buffer->SetCurrentPosition(byteOffset);
    archetype->Release();
    if ((instance->StatusFlags & INSTANCE_STARTED) == 0)
        return true;
    DWORD status = 0;
    instance->Buffer->GetStatus(&status);
    return (status & DSBSTATUS_PLAYING) == 0;
}

// Duplicate the shared buffer and retain the play key for the new instance.
// Retail: 0x06ee60e0
SoundInstance* CSoundManager::CreateInstanceFromKey(ISoundSource* playKey)
{
    // Appends the new instance to m_PendingInstances and returns it, or null on failure.
    char message[0x2000];
    const int archID = playKey->GetArchID();
    CSoundArchetype* archetype = LookupArchetype(archID);
    if (archetype == nullptr)
    {
        if (archID != NO_ARCHETYPE_ID)
            Fdump(FDUMP_WARNING, __LINE__,
                  FormatFdumpText(message, "SoundMgr:Couldn't create an instance of archetype %d.\n",
                                    archID));
        return nullptr;
    }

    SoundInstance* const instance = &m_PendingInstances.emplace_back();

    // A failed duplicate falls into the lookup-miss tail, so both warnings are emitted.
    if (m_DirectSound->DuplicateSoundBuffer(archetype->GetBuffer(), &instance->Buffer) < 0)
    {
        Fdump(FDUMP_WARNING, __LINE__,
              FormatFdumpText(message, "SoundMgr:Couldn't duplicate archetype buffer %d.\n", archID));
        archetype->Release();
        Fdump(FDUMP_WARNING, __LINE__,
              FormatFdumpText(message, "SoundMgr:Couldn't create an instance of archetype %d.\n",
                                archID));
        m_PendingInstances.pop_back();
        return nullptr;
    }
    IDirectSoundBuffer* dup = instance->Buffer;

    instance->PlayKey = playKey;
    playKey->AddRef();

    DSBCAPS caps = {};
    caps.dwSize = sizeof(caps);
    dup->GetCaps(&caps);
    instance->DsCapsFlags = caps.dwFlags;

    if ((caps.dwFlags & DSBCAPS_CTRL3D) != 0)
    {
        // The result is ignored.
        dup->QueryInterface(IID_DIRECT_SOUND3D_BUFFER_RETAIL, reinterpret_cast<void**>(&instance->Buffer3d));
        if (instance->Buffer3d != nullptr)
        {
            instance->StatusFlags |= INSTANCE_3D_BUFFER;
            instance->Is3DCache = true;
        }
        else
            instance->StatusFlags &= ~INSTANCE_3D_BUFFER;
    }

    if ((caps.dwFlags & DSBCAPS_CTRLFREQUENCY) != 0)
    {
        // The notice asks GetArchID again.
        DWORD dummyFreq = 0;
        if (dup->GetFrequency(&dummyFreq) >= 0)
            instance->StatusFlags |= INSTANCE_FREQUENCY;
        else if (s_DisplayExtraDebug != 0)
            Fdump(FDUMP_NOTICE, __LINE__,
                  FormatFdumpText(message, "Failed to get requested freq control for instance of %d.\n",
                                    playKey->GetArchID()));
    }

    if ((caps.dwFlags & DSBCAPS_LOCSOFTWARE) != 0)
        instance->StatusFlags = (instance->StatusFlags & ~INSTANCE_WANT_HARDWARE) | INSTANCE_SOFTWARE;

    if ((caps.dwFlags & DSBCAPS_CTRLPOSITIONNOTIFY) != 0)
    {
        const unsigned long align = archetype->GetBlockAlign();
        instance->LoopStartBytes = archetype->GetLoopStart() * align;
        instance->LoopEndBytes = archetype->GetLoopEnd() * align;
    }

    archetype->Release();

    RefreshInstancePose(instance);

    return instance;
}

// Retail: 0x06ee2be0
int DACOM_API CSoundManager::CreateArchetypePcm(void* fmt, unsigned long byteCount,
                                                unsigned long loopStart, unsigned long loopEnd,
                                                void* samples, unsigned long archFlags)
{
    CSoundArchetype* archetype = new (std::nothrow) CSoundArchetype();
    if (archetype == nullptr)
    {
        FdumpCouldntCreateArchetype(__LINE__, (int)m_NextArchID);
        return NO_ARCHETYPE_ID;
    }
    if (m_DirectSound == nullptr ||
        archetype->FillFromPcm(static_cast<unsigned short*>(fmt), byteCount, loopStart, loopEnd,
                               samples, m_DirectSound, archFlags) != GR_OK)
    {
        archetype->Release();
        FdumpCouldntCreateArchetype(__LINE__, (int)m_NextArchID);
        return NO_ARCHETYPE_ID;
    }
    return InsertArchetype(archetype);
}

// Retail: 0x06ee2dc0
int DACOM_API CSoundManager::CreateArchetypeFromSource(void* source, unsigned long archFlags)
{
    // CreateArchetypePcm's sequence with the arguments read from a PCM descriptor
    // (SoundPcmSource), read only once the device is known to exist.
    CSoundArchetype* archetype = new (std::nothrow) CSoundArchetype();
    if (archetype == nullptr)
    {
        FdumpCouldntCreateArchetype(__LINE__, (int)m_NextArchID);
        return NO_ARCHETYPE_ID;
    }
    const SoundPcmSource* desc = static_cast<const SoundPcmSource*>(source);
    if (m_DirectSound == nullptr ||
        archetype->FillFromPcm(desc->Format,
                               desc->ByteCount,
                               desc->LoopStart,
                               desc->LoopEnd,
                               desc->Samples, m_DirectSound,
                               archFlags) != GR_OK)
    {
        archetype->Release();
        FdumpCouldntCreateArchetype(__LINE__, (int)m_NextArchID);
        return NO_ARCHETYPE_ID;
    }
    return InsertArchetype(archetype);
}

// Retail: 0x06ee2f90
int DACOM_API CSoundManager::CreateArchetypeFromWav(IDAComponent* fileSystem,
                                                    unsigned long archFlags)
{
    CSoundArchetype* archetype = new (std::nothrow) CSoundArchetype();
    if (archetype == nullptr)
    {
        FdumpCouldntCreateArchetype(__LINE__, (int)m_NextArchID);
        return NO_ARCHETYPE_ID;
    }
    if (m_DirectSound == nullptr || archetype->FillFromWav(fileSystem, m_DirectSound, archFlags) != GR_OK)
    {
        archetype->Release();
        FdumpCouldntCreateArchetype(__LINE__, (int)m_NextArchID);
        return NO_ARCHETYPE_ID;
    }
    return InsertArchetype(archetype);
}

// Retail: 0x06ee3150
Genresult DACOM_API CSoundManager::DestroyArchetype(int id)
{
    const auto found = std::find_if(m_Archetypes.begin(), m_Archetypes.end(),
                                    [id](const ArchMapEntry& entry) { return entry.ID == id; });
    if (found == m_Archetypes.end())
        return GR_GENERIC;
    CSoundArchetype* const archetype = found->Archetype;
    m_Archetypes.erase(found);
    StopInstancesForArch(id);
    archetype->Release();
    return GR_OK;
}

// Retail: 0x06ee3250
Genresult DACOM_API CSoundManager::QueryArchetype(int id, void** out)
{
    if (out == nullptr)
        return GR_GENERIC;
    CSoundArchetype* archetype = LookupArchetype(id);
    if (archetype == nullptr)
    {
        *out = nullptr;
        return GR_GENERIC;
    }
    const Genresult result = archetype->QueryInterface(IID_ISoundArchetype, out);
    if (result != GR_OK)
    {
        Fdump(FDUMP_WARNING, __LINE__, "Failed to query the IID_ISoundArchetype.\n");
        archetype->Release();
        return GR_GENERIC;
    }
    archetype->Release();
    return GR_OK;
}

// Retail: 0x06ee32e0
Genresult DACOM_API CSoundManager::AttachPlayKey(ISoundSource* playKey, unsigned long index)
{
    // Inserts before the source with this index, or at the end.
    if (playKey == nullptr)
        return GR_GENERIC;
    playKey->AddRef();
    auto position = m_AttachedSources.end();
    if (index < m_AttachedSources.size())
        position = std::next(m_AttachedSources.begin(), (ptrdiff_t)index);
    m_AttachedSources.insert(position, playKey);
    return GR_OK;
}

// Retail: 0x06ee34d0
Genresult DACOM_API CSoundManager::DetachPlayKey(ISoundSource* playKey)
{
    // The matching instance first, then every entry of the attached list.
    const SoundInstanceList::iterator found = FindInstanceByKey(playKey);
    if (found != s_Instances.end())
    {
        EnterCriticalSection(&s_InstanceLock);
        s_Instances.erase(found);
        SetEvent(s_MixerEvent);
        LeaveCriticalSection(&s_InstanceLock);
    }
    // The last Release can delete the source, which then calls this function again.
    const size_t previousCount = m_AttachedSources.size();
    m_AttachedSources.remove(playKey);
    for (size_t removed = previousCount - m_AttachedSources.size(); removed > 0; --removed)
        playKey->Release();
    return GR_OK;
}

// Retail: 0x06ee33b0
Genresult DACOM_API CSoundManager::ReplaceAttachedList(void** keys, unsigned long count)
{
    // count == 0 stops every instance. A null key returns -1 at
    // once, leaving the keys already appended attached. No test on the key array pointer.
    ClearAttached();
    if (count == 0)
    {
        StopAllInstances();
        return GR_OK;
    }
    for (unsigned long index = 0; index < count; ++index)
    {
        if (keys[index] == nullptr)
            return GR_GENERIC;
        ISoundSource* key = static_cast<ISoundSource*>(keys[index]);
        m_AttachedSources.push_back(key);
        key->AddRef();
    }
    return GR_OK;
}

unsigned long DACOM_API CSoundManager::GetAttachedCount()
{
    return (unsigned long)m_AttachedSources.size();
}

unsigned long DACOM_API CSoundManager::GetPlayingCount()
{
    return (unsigned long)s_Instances.size();
}

// Retail: 0x06ee5b20
void CSoundManager::DumpDeviceNotices()
{
    char line[0x2000];
    const char* enabled = ((m_CapsFlags & SOUND_FLAG_HW2D) != 0) ? "ENABLED" : "DISABLED";
    const char* requested = ((m_Flags & SOUND_FLAG_HW2D) != 0) ? "" : " NOT";
    Fdump(FDUMP_NOTICE, __LINE__,
          FormatFdumpText(line, "SoundMgr:2D HW%s requested and %s with %d HW buffers available.\n",
                            requested, enabled, m_FreeHwMixingBuffers));

    enabled = ((m_CapsFlags & SOUND_FLAG_HW3D) != 0) ? "ENABLED" : "DISABLED";
    requested = ((m_Flags & SOUND_FLAG_HW3D) != 0) ? "" : " NOT";
    Fdump(FDUMP_NOTICE, __LINE__,
          FormatFdumpText(line,
                            "SoundMgr:3D HW%s requested and %s with %d 3D HW buffers available.\n",
                            requested, enabled, m_FreeHw3DBuffers));

    if ((m_CapsFlags & (SOUND_FLAG_HW2D | SOUND_FLAG_HW3D)) != 0)
    {
        requested = s_AllowHwToSw ? "" : " NOT";
        Fdump(FDUMP_NOTICE, __LINE__,
              FormatFdumpText(line, "SoundMgr:Transfer of HW buffers to SW while playing%s allowed.\n",
                                requested));
        requested = s_AllowSwToHw ? "" : " NOT";
        Fdump(FDUMP_NOTICE, __LINE__,
              FormatFdumpText(line, "SoundMgr:Transfer of SW buffers to HW while playing%s allowed.\n",
                                requested));
    }

    if ((m_CapsFlags & SOUND_FLAG_ALG_FULL) != 0)
        Fdump(FDUMP_NOTICE, __LINE__,
              FormatFdumpText(line, "SoundMgr:Using Full Algorithm for DSound3D SW buffers.\n"));
    else if ((m_CapsFlags & SOUND_FLAG_ALG_LIGHT) != 0)
        Fdump(FDUMP_NOTICE, __LINE__,
              FormatFdumpText(line, "SoundMgr:Using Light Algorithm for DSound3D SW buffers.\n"));
    else if ((m_CapsFlags & SOUND_FLAG_ALG_BASIC) != 0)
        Fdump(FDUMP_NOTICE, __LINE__,
              FormatFdumpText(line, "SoundMgr:Using Basic Algorithm for DSound3D SW buffers.\n"));
    else if ((m_CapsFlags & SOUND_FLAG_ALG_USER) != 0)
        Fdump(FDUMP_NOTICE, __LINE__,
              FormatFdumpText(line, "SoundMgr:Using User Default for DSound3D SW buffers.\n"));
    else if ((m_CapsFlags & SOUND_FLAG_ALG_NONE) != 0)
        Fdump(FDUMP_NOTICE, __LINE__,
              FormatFdumpText(line, "SoundMgr:Disabling DSound3D for SW buffers.\n"));

    if ((m_CapsFlags & SOUND_FLAG_RIGHT_HANDED) != 0)
        Fdump(FDUMP_NOTICE, __LINE__, FormatFdumpText(line, "SoundMgr:Using Right Handed Coordinates.\n"));
    if ((m_CapsFlags & SOUND_FLAG_ALL2D_IN_SOFTWARE) != 0)
        Fdump(FDUMP_NOTICE, __LINE__, FormatFdumpText(line, "SoundMgr:Forcing all 2D buffers to SW.\n"));
    if (s_ForceFreqToSw)
        Fdump(FDUMP_NOTICE, __LINE__,
              FormatFdumpText(line, "SoundMgr:Forcing all frequency controlled buffers to SW.\n"));
    if (s_NeverSetStartPos != 0)
        Fdump(FDUMP_NOTICE, __LINE__, FormatFdumpText(line, "SoundMgr:Offsetting start times disabled.\n"));
    if (s_DisplayExtraDebug != 0)
        Fdump(FDUMP_NOTICE, __LINE__, FormatFdumpText(line, "SoundMgr:Extra debug info enabled.\n"));

    enabled = ((m_CapsFlags & SOUND_FLAG_EAX) != 0) ? "ENABLED" : "DISABLED";
    Fdump(FDUMP_NOTICE, __LINE__, FormatFdumpText(line, "SoundMgr:EAX %s.\n", enabled));
    Fdump(FDUMP_NOTICE, __LINE__, FormatFdumpText(line, "SoundMgr:Max channels set to %d.\n", m_MaxChannels));
}

// Fall back to the default device, probe hardware support and start the primary buffer.
// Retail: 0x06ee5730
Genresult CSoundManager::CreateDirectSound()
{
    // An already-created device returns GR_GENERIC.
    if (m_DirectSound != nullptr)
        return GR_GENERIC;

    const HRESULT initHr = CoInitialize(nullptr);
    if (initHr < 0)
        return GR_GENERIC;
    m_CoInitialized = true;

    CoCreateInstance(CLSID_DIRECT_SOUND, nullptr, CLSCTX_INPROC_SERVER, IID_DIRECT_SOUND_RETAIL,
                     reinterpret_cast<void**>(&m_DirectSound));
    if (m_DirectSound == nullptr)
        return GR_GENERIC;

    HRESULT hr = m_DirectSound->Initialize(&m_DeviceGUID);
    if (hr < 0)
    {
        char warn[0x2000];
        Fdump(FDUMP_WARNING, __LINE__,
              FormatFdumpText(warn, "SoundManager:Couldn't create DSound device %s.\n",
                                m_DeviceIDString));
        hr = m_DirectSound->Initialize(nullptr);
        if (hr < 0)
        {
            Fdump(FDUMP_WARNING, __LINE__, "SoundManager:Couldn't initialize default DSound device.\n");
            m_DirectSound->Release();
            m_DirectSound = nullptr;
            return GR_GENERIC;
        }
    }

    m_DirectSound->SetCooperativeLevel(m_Window, DSSCL_PRIORITY);

    DSCAPS caps = {};
    caps.dwSize = sizeof(caps);
    m_DirectSound->GetCaps(&caps);
    m_FreeHw3DBuffers = caps.dwFreeHw3DAllBuffers;
    m_FreeHwMixingBuffers = caps.dwFreeHwMixingAllBuffers;
    if (caps.dwFreeHwMixingAllBuffers + caps.dwFreeHw3DAllBuffers != 0 && m_MaxChannels == 0)
    {
        unsigned long mix = caps.dwFreeHw3DAllBuffers;
        if (mix < caps.dwFreeHwMixingAllBuffers)
            mix = caps.dwFreeHwMixingAllBuffers;
        m_MaxChannels = mix;
        if (m_MaxChannels < MIN_HW_MAX_CHANNELS)
            m_MaxChannels = MIN_HW_MAX_CHANNELS;
    }

    DSBUFFERDESC primaryDesc = {};
    primaryDesc.dwSize = sizeof(primaryDesc);
    primaryDesc.dwFlags = DSBCAPS_PRIMARYBUFFER | DSBCAPS_CTRL3D;
    m_DirectSound->CreateSoundBuffer(&primaryDesc, &m_Primary, nullptr);
    if (m_Primary == nullptr)
    {
        Fdump(FDUMP_NOTICE, __LINE__, "SoundManager: Couldn't create primary sound buffer.\n");
        m_DirectSound->Release();
        m_DirectSound = nullptr;
        return GR_GENERIC;
    }

    m_CapsFlags &= ~(SOUND_FLAG_HW2D | SOUND_FLAG_HW3D);
    if ((caps.dwFlags & DSCAPS_EMULDRIVER) != 0 || caps.dwUnlockTransferRateHwBuffers != 0)
    {
        m_Flags &= ~(SOUND_FLAG_HW2D | SOUND_FLAG_HW3D);
        char isa[0x2000];
        Fdump(FDUMP_NOTICE, __LINE__,
              FormatFdumpText(isa, "ISA or slow sound card detected. Disabling HW buffers.\n"));
    }
    else
    {
        WAVEFORMATEX fmt;
        FillProbeFormat(&fmt);
        if ((m_Flags & SOUND_FLAG_HW2D) != 0)
        {
            if (CanCreateProbeBuffer(m_DirectSound, DSBCAPS_LOCHARDWARE, &fmt))
                m_CapsFlags |= SOUND_FLAG_HW2D;
        }
        if ((m_Flags & SOUND_FLAG_HW3D) != 0)
        {
            if (CanCreateProbeBuffer(m_DirectSound, DSBCAPS_LOCHARDWARE | DSBCAPS_CTRL3D, &fmt))
                m_CapsFlags |= SOUND_FLAG_HW3D;
        }
    }

    m_Primary->QueryInterface(IID_DIRECT_SOUND3D_LISTENER_RETAIL, reinterpret_cast<void**>(&m_Listener));

    unsigned long blockAlign = (m_Channels * m_BitsPerSample) >> 3;
    unsigned long avgBytes = m_SampleRate * blockAlign;
    WAVEFORMATEX primaryFmt = {};
    primaryFmt.wFormatTag = WAVE_FORMAT_PCM;
    primaryFmt.nChannels = (WORD)m_Channels;
    primaryFmt.nSamplesPerSec = m_SampleRate;
    primaryFmt.nAvgBytesPerSec = avgBytes;
    primaryFmt.nBlockAlign = (WORD)blockAlign;
    primaryFmt.wBitsPerSample = (WORD)m_BitsPerSample;
    m_Primary->SetFormat(&primaryFmt);

    SetEaxPreview(m_EaxEnv, m_EaxVol, m_EaxDecay, m_EaxDamp);
    m_Primary->Play(0, 0, DSBPLAY_LOOPING);
    DumpDeviceNotices();
    return GR_OK;
}

// [SoundManager] deviceID, as text and GUID.
void CSoundManager::ReadDeviceID()
{
    const std::string deviceID = ReadProfileString(SOUND_MANAGER_SECTION, "deviceID", DEFAULT_DEVICE_ID);
    strncpy_s(m_DeviceIDString, deviceID.c_str(), _TRUNCATE);
    ParseGUIDString(m_DeviceIDString, &m_DeviceGUID);
}

// [SoundManager] 3D_SW_Algorithm. The default is the algorithm m_Flags names.
void CSoundManager::ReadSoftware3DAlgorithm()
{
    const unsigned long algBits = m_Flags & SOUND_FLAG_ALG_MASK;
    const char* defaultName = "USER";
    if (algBits == SOUND_FLAG_ALG_FULL)
        defaultName = "FULL";
    else if (algBits == SOUND_FLAG_ALG_BASIC)
        defaultName = "BASIC";
    else if (algBits == SOUND_FLAG_ALG_LIGHT)
        defaultName = "LIGHT";
    else if (algBits == SOUND_FLAG_ALG_NONE)
        defaultName = "NONE";
    const std::string algorithm = ReadProfileString(SOUND_MANAGER_SECTION, "3D_SW_Algorithm", defaultName);
    m_Flags &= ~SOUND_FLAG_ALG_MASK;
    if (_stricmp(algorithm.c_str(), "FULL") == 0)
    {
        m_Flags |= SOUND_FLAG_ALG_FULL;
        m_CapsFlags |= SOUND_FLAG_ALG_FULL;
    }
    else if (_stricmp(algorithm.c_str(), "LIGHT") == 0)
    {
        m_Flags |= SOUND_FLAG_ALG_LIGHT;
        m_CapsFlags |= SOUND_FLAG_ALG_LIGHT;
    }
    else if (_stricmp(algorithm.c_str(), "BASIC") == 0)
    {
        m_Flags |= SOUND_FLAG_ALG_BASIC;
        m_CapsFlags |= SOUND_FLAG_ALG_BASIC;
    }
    else if (_stricmp(algorithm.c_str(), "USER") == 0)
    {
        m_Flags |= SOUND_FLAG_ALG_USER;
        m_CapsFlags |= SOUND_FLAG_ALG_USER;
    }
    else if (_stricmp(algorithm.c_str(), "NONE") == 0)
    {
        s_Ds3DCreateFlags = (s_Ds3DCreateFlags & ~DSBCAPS_CTRL3D) | DSBCAPS_CTRLPAN;
    }
}

// Apply audio profile overrides before opening DirectSound. Speaker selection follows
// creation of the primary buffer.
// Retail: 0x06ee3670
Genresult DACOM_API CSoundManager::StartupDevice(HWND hwnd, unsigned long flags)
{
    m_Window = hwnd;
    if (flags == 0)
    {
        Fdump(FDUMP_ERROR, __LINE__, "SoundManager: startup options must be non-zero.\n");
        return GR_GENERIC;
    }

    m_Flags = flags;
    if ((flags & SOUND_FLAG_NO_HW) != 0)
        m_Flags &= ~(SOUND_FLAG_HW2D | SOUND_FLAG_HW3D);

    if (ReadProfileUnsigned(AUDIO_PROPERTIES_SECTION, "useEAX", m_Flags & SOUND_FLAG_EAX) != 0)
        m_Flags |= SOUND_FLAG_EAX;
    else
        m_Flags &= ~SOUND_FLAG_EAX;

    m_EaxEnv = (int)ReadProfileUnsigned(AUDIO_PROPERTIES_SECTION, "reverbBaseEnvironment", 0);
    m_EaxVol = ReadProfileFloat(AUDIO_PROPERTIES_SECTION, "reverbMasterVolume", 0.0f);
    m_EaxDecay = ReadProfileFloat(AUDIO_PROPERTIES_SECTION, "reverbDecayTime", 0.1f);
    m_EaxDamp = ReadProfileFloat(AUDIO_PROPERTIES_SECTION, "reverbDamping", 1.0f);

    ReadDeviceID();
    ReadSoftware3DAlgorithm();

    if (ReadProfileUnsigned(SOUND_MANAGER_SECTION, "useNoHW", m_Flags & SOUND_FLAG_NO_HW) != 0)
        m_Flags &= ~(SOUND_FLAG_HW2D | SOUND_FLAG_HW3D);

    if (ReadProfileUnsigned(SOUND_MANAGER_SECTION, "rightHandedCoordinates",
                            m_Flags & SOUND_FLAG_RIGHT_HANDED) != 0)
    {
        m_Flags |= SOUND_FLAG_RIGHT_HANDED;
        m_CapsFlags |= SOUND_FLAG_RIGHT_HANDED;
        m_CoordScale = -1;
    }
    else
        m_Flags &= ~SOUND_FLAG_RIGHT_HANDED;

    if (ReadProfileUnsigned(SOUND_MANAGER_SECTION, "createAll2DInSoftware",
                            m_Flags & SOUND_FLAG_ALL2D_IN_SOFTWARE) != 0)
    {
        m_Flags |= SOUND_FLAG_ALL2D_IN_SOFTWARE;
        m_CapsFlags |= SOUND_FLAG_ALL2D_IN_SOFTWARE;
    }
    else
    {
        m_Flags &= ~SOUND_FLAG_ALL2D_IN_SOFTWARE;
        m_CapsFlags &= ~SOUND_FLAG_ALL2D_IN_SOFTWARE;
    }

    m_MaxChannels = ReadProfileUnsigned(SOUND_MANAGER_SECTION, "maxSoundChannels", m_MaxChannels);

    if (ReadProfileUnsigned(SOUND_MANAGER_SECTION, "use2DHW", m_Flags & SOUND_FLAG_HW2D) != 0)
        m_Flags |= SOUND_FLAG_HW2D;
    else
        m_Flags &= ~SOUND_FLAG_HW2D;

    if (ReadProfileUnsigned(SOUND_MANAGER_SECTION, "use3DHW", m_Flags & SOUND_FLAG_HW3D) != 0)
        m_Flags |= SOUND_FLAG_HW3D;
    else
        m_Flags &= ~SOUND_FLAG_HW3D;

    const bool hardware = (m_Flags & (SOUND_FLAG_HW2D | SOUND_FLAG_HW3D)) != 0;
    s_AllowHwToSw =
        ReadProfileUnsigned(SOUND_MANAGER_SECTION, "ALLOW_HW_TO_SW", s_AllowHwToSw ? 1 : 0) != 0 && hardware;
    s_AllowSwToHw =
        ReadProfileUnsigned(SOUND_MANAGER_SECTION, "ALLOW_SW_TO_HW", s_AllowSwToHw ? 1 : 0) != 0 && hardware;
    s_ForceFreqToSw =
        ReadProfileUnsigned(SOUND_MANAGER_SECTION, "FORCE_FREQ_CONTROL_TO_SW", s_ForceFreqToSw ? 1 : 0) != 0;
    s_NeverSetStartPos = ReadProfileUnsigned(SOUND_MANAGER_SECTION, "NEVER_SET_START_POS", s_NeverSetStartPos);
    s_DisplayExtraDebug =
        ReadProfileUnsigned(SOUND_MANAGER_SECTION, "DISPLAY_EXTRA_DEBUG_INFO", s_DisplayExtraDebug);

    // The 32-bit product is converted as unsigned.
    const unsigned long max3DPanPercent =
        ReadProfileUnsigned(SOUND_MANAGER_SECTION, "max3DPan", DEFAULT_MAX_3D_PAN_PERCENT);
    m_Max3DPan = (float)(unsigned long long)(max3DPanPercent * PAN_UNITS_PER_PERCENT);

    if (CreateDirectSound() < 0)
        return GR_GENERIC;
    if (ProfileHasKey(SOUND_MANAGER_SECTION, "speakerConfiguration"))
        SetSpeakerConfig(
            ReadProfileUnsigned(SOUND_MANAGER_SECTION, "speakerConfiguration", DEFAULT_SPEAKER_CONFIG));
    ApplyListener();
    return GR_OK;
}

// Helpers local to this file.
namespace
{
    // Gives the instance a new event that DirectSound sets at the loop end. The caller holds s_InstanceLock.
    bool ArmNotifyEvent(SoundInstance* instance)
    {
        RetireNotifyEvent(instance->NotifyEvent);
        instance->NotifyEvent = CreateEventA(nullptr, FALSE, FALSE, nullptr);
        if (instance->NotifyEvent == nullptr)
            return false;
        IDirectSoundNotify* notify = nullptr;
        if (instance->Buffer->QueryInterface(IID_DIRECT_SOUND_NOTIFY, reinterpret_cast<void**>(&notify)) < 0)
        {
            CloseHandle(instance->NotifyEvent);
            instance->NotifyEvent = nullptr;
            return false;
        }
        DSBPOSITIONNOTIFY pos;
        pos.dwOffset = instance->LoopEndBytes;
        pos.hEventNotify = instance->NotifyEvent;
        const HRESULT hr = notify->SetNotificationPositions(1, &pos);
        notify->Release();
        if (hr < 0)
            return false;
        instance->StatusFlags |= INSTANCE_NOTIFY;
        return true;
    }
} // namespace

// Start the shared notification thread on first use and arm an event at the loop end.
// Retail: 0x06ee1a40
bool CSoundManager::SetupInstanceNotify(SoundInstance* instance)
{
    if (s_NotifyThread == nullptr)
    {
        unsigned long tid = 0;
        void* const parameter = reinterpret_cast<void*>((UINT_PTR)s_NotifyGeneration.load());
        s_NotifyThread = CreateThread(nullptr, 0, NotifyThreadProc, parameter, 0, &tid);
        if (s_NotifyThread == nullptr)
        {
            Fdump(FDUMP_ERROR, __LINE__, "SoundManager: couldn't create thread for looping sounds.\n");
            return false;
        }
    }
    EnterCriticalSection(&s_InstanceLock);
    const bool armed = ArmNotifyEvent(instance);
    LeaveCriticalSection(&s_InstanceLock);
    return armed;
}

// Retail: 0x06ee4900
Genresult DACOM_API CSoundManager::ShutdownDevice()
{
    // The thread uses the instances and their events, so it ends before they are freed.
    StopNotifyThread();
    StopAllInstances();
    CloseRetiredEvents();
    // Shutdown drops the attached sources without releasing them.
    m_AttachedSources.clear();
    DestroyAllArchetypes();
    if ((m_CapsFlags & SOUND_FLAG_EAX) != 0)
        // The vol and damp values are swapped when the saved EAX state is restored.
        SetEaxPreview((int)m_SavedEaxEnv, m_SavedEaxDamp, m_SavedEaxDecay, m_SavedEaxVol);
    if (m_Primary != nullptr)
    {
        m_Primary->Release();
        m_Primary = nullptr;
    }
    if (m_Listener != nullptr)
    {
        m_Listener->Release();
        m_Listener = nullptr;
    }
    if (m_DirectSound != nullptr)
    {
        m_DirectSound->Release();
        m_DirectSound = nullptr;
    }
    if (m_CoInitialized)
        CoUninitialize();
    m_CoInitialized = false;
    return GR_OK;
}

// Return a reference the caller must release.
// Retail: 0x06ee4a90
Genresult DACOM_API CSoundManager::GetDirectSound(IDirectSound** out)
{
    // No check on out.
    if (m_DirectSound == nullptr)
    {
        *out = nullptr;
        return GR_GENERIC;
    }
    *out = m_DirectSound;
    m_DirectSound->AddRef();
    return GR_OK;
}

unsigned long DACOM_API CSoundManager::GetTickCountSlot()
{
    return GetTickCount();
}

// The record GetDeviceSnapshot fills; ISoundManager passes it as void*.
struct SoundDeviceSnapshot
{
    unsigned long Unwritten;              // GetDeviceSnapshot leaves it as it is
    unsigned long CapsFlags;
    unsigned long MaxChannels;
    unsigned long FreeHw3DBuffers;        // the count saved at device startup
    // The device's current DSCAPS counts and GUID; written only while there is a device.
    unsigned long FreeHw3DAllBuffers;
    unsigned long FreeHwMixingAllBuffers;
    GUID DeviceGUID;
};

// Retail: 0x06ee4ad0
Genresult CSoundManager::GetDeviceSnapshot(void* out)
{
    // No memset. The caps copies are dwFree*, not dwMax*.
    SoundDeviceSnapshot* snapshot = static_cast<SoundDeviceSnapshot*>(out);
    snapshot->CapsFlags = m_CapsFlags;
    snapshot->MaxChannels = m_MaxChannels;
    snapshot->FreeHw3DBuffers = m_FreeHw3DBuffers;
    if (m_DirectSound == nullptr)
        return GR_OK;

    // Only dwSize is set before GetCaps, whose result is ignored.
    DSCAPS caps;
    caps.dwSize = sizeof(caps);
    m_DirectSound->GetCaps(&caps);
    snapshot->FreeHw3DAllBuffers = caps.dwFreeHw3DAllBuffers;
    snapshot->FreeHwMixingAllBuffers = caps.dwFreeHwMixingAllBuffers;
    snapshot->DeviceGUID = m_DeviceGUID;
    return GR_OK;
}

// Stops every instance whose source is no longer attached. True when there was one.
bool CSoundManager::StopDetachedInstances()
{
    bool stopped = false;
    for (auto it = s_Instances.begin(); it != s_Instances.end();)
    {
        if (IsAttached(it->PlayKey))
        {
            ++it;
            continue;
        }
        EnterCriticalSection(&s_InstanceLock);
        it = s_Instances.erase(it);
        stopped = true;
        LeaveCriticalSection(&s_InstanceLock);
    }
    return stopped;
}

// Stops the instance of a source that does not play in this tick. True when there was one.
bool CSoundManager::StopSkippedSource(ISoundSource* playKey, bool channelLimitReached)
{
    bool stopped = false;
    const SoundInstanceList::iterator existing = FindInstanceByKey(playKey);
    if (existing != s_Instances.end())
    {
        // The notice is emitted inside the lock.
        EnterCriticalSection(&s_InstanceLock);
        s_Instances.erase(existing);
        stopped = true;
        if (channelLimitReached)
            NoticeArch(__LINE__,
                       "Had to stop instance of arch %d because max channels was exceeded.\n",
                       playKey);
        else
            NoticeArch(__LINE__,
                       "Had to stop instance of arch %d because it is no longer playing.\n",
                       playKey);
        LeaveCriticalSection(&s_InstanceLock);
    }
    else if (channelLimitReached)
        NoticeArch(__LINE__,
                   "Ignoring instance of arch %d because max channels was exceeded.\n",
                   playKey);
    else
        NoticeArch(__LINE__,
                   "Ignoring instance of arch %d because it is no longer playing.\n",
                   playKey);
    return stopped;
}

// Helpers local to this file.
namespace
{
    // The second try after a failed Play: in software when hardware was asked for, otherwise
    // without a location. locFlags follows the location used.
    HRESULT RestartInstance(SoundInstance* instance, DWORD playFlags, unsigned long& locFlags)
    {
        char line[0x2000];
        if (locFlags == DSBPLAY_LOCHARDWARE)
        {
            if (s_DisplayExtraDebug != 0)
                Fdump(FDUMP_NOTICE, __LINE__,
                      FormatFdumpText(
                          line, "Trying to restart instance of arch %d in SW because HW not available.\n",
                          instance->PlayKey->GetArchID()));
            // StartInstance therefore does not mark a successful retry as hardware.
            locFlags = DSBPLAY_LOCSOFTWARE;
            const HRESULT hr = instance->Buffer->Play(0, 0, playFlags | locFlags);
            if (hr >= 0)
            {
                instance->StatusFlags = (instance->StatusFlags & ~INSTANCE_HARDWARE) | locFlags;
                if (s_DisplayExtraDebug != 0)
                    Fdump(FDUMP_NOTICE, __LINE__, "SUCCEEDED!\n");
            }
            else if (s_DisplayExtraDebug != 0)
                Fdump(FDUMP_NOTICE, __LINE__, "FAILED!\n");
            return hr;
        }

        if (s_DisplayExtraDebug != 0)
            Fdump(FDUMP_NOTICE, __LINE__,
                  FormatFdumpText(
                      line, "Trying to restart instance of arch %d in for some unknown reason.\n",
                      instance->PlayKey->GetArchID()));
        const HRESULT hr = instance->Buffer->Play(0, 0, playFlags);
        if (hr >= 0)
        {
            instance->StatusFlags = (instance->StatusFlags & ~INSTANCE_HARDWARE) | INSTANCE_SOFTWARE;
            if (s_DisplayExtraDebug != 0)
                Fdump(FDUMP_NOTICE, __LINE__, "SUCCEEDED!\n");
        }
        else if (s_DisplayExtraDebug != 0)
            Fdump(FDUMP_NOTICE, __LINE__, "FAILED!\n");
        return hr;
    }
} // namespace

// Plays the buffer when MixerSetStartOffset says it is not playing. IsLooping is asked before
// MixerSetStartOffset.
void CSoundManager::StartInstance(SoundInstance* instance)
{
    const unsigned char looping = instance->PlayKey->IsLooping();
    const DWORD playFlags = looping != 0 ? DSBPLAY_LOOPING : 0;
    if (MixerSetStartOffset(instance) == 0)
        return;
    if (playFlags != 0 && (instance->DsCapsFlags & DSBCAPS_CTRLPOSITIONNOTIFY) != 0)
        SetupInstanceNotify(instance);
    unsigned long locFlags = 0;
    if ((instance->DsCapsFlags & DSBCAPS_LOCDEFER) != 0)
    {
        if ((instance->StatusFlags & INSTANCE_WANT_HARDWARE) != 0)
            locFlags = DSBPLAY_LOCHARDWARE;
        else
            locFlags = DSBPLAY_LOCSOFTWARE;
    }
    HRESULT hr = instance->Buffer->Play(0, 0, playFlags | locFlags);
    if (hr < 0)
    {
        if (hr == DSERR_BUFFERLOST)
            Fdump(FDUMP_ERROR, __LINE__, "Sound buffer was lost!");
        hr = RestartInstance(instance, playFlags, locFlags);
    }
    if (hr >= 0)
    {
        instance->StatusFlags |= INSTANCE_STARTED;
        if (locFlags == DSBPLAY_LOCHARDWARE)
            instance->StatusFlags |= INSTANCE_HARDWARE;
    }
}

// Existing instances that stay in use count against the channel limit alongside new ones.
// Attachment order determines which sources get a channel.
// Retail: 0x06ee4b50
Genresult DACOM_API CSoundManager::MixerTick(ISoundListenerPose* listenerPose)
{
    // Listener pose, prune detached instances, per attached key (active /
    // expired / start tick, pose and range cull, create into the pending list), splice, apply,
    // commit, play.
    bool instancesChanged = false;
    m_CurrentTickMs = GetTickCount();
    if (listenerPose != nullptr)
        ApplyListenerFromSource(listenerPose);

    if (StopDetachedInstances())
        instancesChanged = true;

    unsigned long channelsUsed = 0;
    unsigned long attachedIndex = 0;
    // The loop calls the client, which can attach and detach sources; the iterator stays valid as long as its own
    // source stays attached.
    for (auto attached = m_AttachedSources.begin(); attached != m_AttachedSources.end(); ++attached, ++attachedIndex)
    {
        ISoundSource* const playKey = *attached;
        const bool channelLimitReached = channelsUsed >= m_MaxChannels;
        if (channelLimitReached || !playKey->IsActive() || OneShotAlreadyExpired(playKey) ||
            m_CurrentTickMs < playKey->GetStartTick())
        {
            if (StopSkippedSource(playKey, channelLimitReached))
                instancesChanged = true;
            continue;
        }

        const SoundInstanceList::iterator existing = FindInstanceByKey(playKey);
        if (existing != s_Instances.end())
        {
            // Equal, greater and NaN all cull.
            RefreshInstancePose(&*existing);
            if (playKey->Is3d() != 0 && (existing->DsCapsFlags & DSBCAPS_MUTE3DATMAXDISTANCE) != 0 &&
                !(existing->DistSq < existing->MaxDistSq))
            {
                EnterCriticalSection(&s_InstanceLock);
                s_Instances.erase(existing);
                instancesChanged = true;
                LeaveCriticalSection(&s_InstanceLock);
            }
            else
            {
                ++channelsUsed;
                existing->AttachedIndex = attachedIndex;
                if (MaybeMigrateHwSw(&*existing, attachedIndex))
                {
                    existing->Buffer->Stop();
                    existing->StatusFlags &= ~INSTANCE_STARTED;
                }
            }
        }
        else if (MixerAllowCreate(playKey))
        {
            // The MaybeMigrateHwSw result is unused here.
            SoundInstance* const created = CreateInstanceFromKey(playKey);
            if (created != nullptr)
            {
                ++channelsUsed;
                created->AttachedIndex = attachedIndex;
                MaybeMigrateHwSw(created, attachedIndex);
            }
        }
    }

    if (!m_PendingInstances.empty())
    {
        EnterCriticalSection(&s_InstanceLock);
        instancesChanged = true;
        s_Instances.splice(s_Instances.end(), m_PendingInstances);
        LeaveCriticalSection(&s_InstanceLock);
    }

    for (SoundInstance& instance : s_Instances)
        MixerApplyInstance(&instance);

    if (m_Listener != nullptr)
        m_Listener->CommitDeferredSettings();

    for (SoundInstance& instance : s_Instances)
        StartInstance(&instance);

    if (instancesChanged)
        SetEvent(s_MixerEvent);

    return GR_OK;
}

Genresult DACOM_API CSoundManager::StopInstanceBuffer(ISoundSource* playKey)
{
    const SoundInstanceList::iterator found = FindInstanceByKey(playKey);
    if (found == s_Instances.end() || found->Buffer == nullptr)
        return GR_OK;
    found->Buffer->Stop();
    return GR_OK;
}

// Retail: 0x06ee6f70
Genresult DACOM_API CSoundManager::PlayInstanceBuffer(ISoundSource* playKey)
{
    const SoundInstanceList::iterator found = FindInstanceByKey(playKey);
    if (found == s_Instances.end() || found->Buffer == nullptr)
        return GR_OK;
    const unsigned char looping = playKey->IsLooping();
    const DWORD playFlags = looping != 0 ? DSBPLAY_LOOPING : 0;
    found->Buffer->Play(0, 0, playFlags);
    return GR_OK;
}

// Retail: 0x06ee5530
Genresult DACOM_API CSoundManager::GetArchetypeFormat(int id, void* out)
{
    // A hit returns Release's result.
    CSoundArchetype* archetype = LookupArchetype(id);
    if (archetype == nullptr)
        return GR_OK;
    archetype->GetFormat(out);
    return (Genresult)archetype->Release();
}

// Retail: 0x06ee5570
Genresult DACOM_API CSoundManager::GetArchetypeSamples(int id, void* out)
{
    // A miss returns 0 without an FDUMP.
    CSoundArchetype* archetype = LookupArchetype(id);
    if (archetype == nullptr)
        return GR_OK;
    const Genresult result = archetype->GetSamples(out);
    archetype->Release();
    return result;
}

unsigned long DACOM_API CSoundManager::GetArchetypeFrames(int id)
{
    CSoundArchetype* archetype = LookupArchetype(id);
    if (archetype == nullptr)
        return 0;
    const unsigned long frames = archetype->GetNumFrames();
    archetype->Release();
    return frames;
}

// Retail: 0x06ee55f0
float DACOM_API CSoundManager::GetArchetypeGain(int id)
{
    // The gain is read before Release.
    CSoundArchetype* archetype = LookupArchetype(id);
    if (archetype == nullptr)
        return 0.0f;
    const float value = archetype->GetGain();
    archetype->Release();
    return value;
}

// Retail: 0x06ee5630
unsigned long DACOM_API CSoundManager::GetArchetypeChannels(int id)
{
    CSoundArchetype* archetype = LookupArchetype(id);
    if (archetype == nullptr)
        return 0;
    const unsigned long count = archetype->GetChannelCount();
    archetype->Release();
    return count;
}

// Retail: 0x06ee5670
Genresult DACOM_API CSoundManager::SetArchetypeSamples(void* /*param1*/, void* /*param2*/,
                                                       void* /*param3*/)
{
    // Not supported: no lookup.
    Fdump(FDUMP_ERROR, __LINE__, "SoundManager: set_samples() not supported.");
    return GR_OK;
}

// Retail: 0x06ee56a0
bool DACOM_API CSoundManager::GetArchetypeReady(int id)
{
    CSoundArchetype* archetype = LookupArchetype(id);
    if (archetype == nullptr)
        return false;
    const bool ready = archetype->IsReady();
    archetype->Release();
    return ready;
}

// Retail: 0x06ee3620
Genresult DACOM_API CSoundManager::GetInstanceStatus(int index, SoundInstanceStatus* out)
{
    if (index < 0 || (size_t)index >= s_Instances.size())
        return GR_GENERIC;
    const auto instance = std::next(s_Instances.begin(), index);
    out->PlayKey = instance->PlayKey;
    out->StatusFlags = instance->StatusFlags;
    out->DsCapsFlags = instance->DsCapsFlags;
    return GR_OK;
}

// Retail: 0x06ee71f0
BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID /*Reserved*/)
{
    if (reason != DLL_PROCESS_ATTACH)
        return TRUE;

    DisableThreadLibraryCalls(instance);
    if (RegisterComponentFactory<CComponentFactoryOf<CSoundManager, ISoundManager>>(
            COMPONENT_NAME, DACOM_REGISTER_PRIORITY_LOWER) != GR_OK)
        Fdump(FDUMP_WARNING, __LINE__, "SoundManager: DllMain: unable to register component!\n");
    return TRUE;
}
