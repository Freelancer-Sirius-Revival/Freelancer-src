// The playing sounds: their memory, start and end, position, volume and score for the mixer.
//
// Retail: freelancer.exe, Client\cmn\Sound.cpp.

#include "ClientSoundSource.h"
#include "ClientSoundArch.h"
#include "SoundConfig.h"

#include "Common/Csys.h"
#include "Common/Heap.h"
#include "Common/Object.h"
#include "Core/PerfOptions.h"
#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "Decomp/BitCast.h"
#include "EngBase/EngBase.h"
#include "ReadFile/ReadFile.h"
#include "X86Math/X86Math.h"

#include <algorithm>
#include <math.h>
#include <stdlib.h>
#include <windows.h>
#include <wrl/client.h>

namespace
{
    const float FULL_CONE_DEGREES = 360.f;

    // In the order of their start. Each entry holds a reference.
    std::list<CSoundSource*> s_PlayingSources;

    // Counts every source that exists.
    int s_AliveSoundSourceCount = 0;

    // The memory pools, one per class.
    Heap s_SourceHeap(sizeof(CSoundSource), -1);
    Heap s_Source3DHeap(sizeof(CSpatialSource), -1);
    Heap s_StreamedHeap(sizeof(CStreamedSource), -1);

    // The getter has no value.
    const Genresult GR_NO_VALUE = (Genresult)0xfffffff9;
    const float FLAT_SOURCE_SCORE = 100.f;
    // In percent.
    const float PITCH_MAX = 100.f;
    // Hundredths of a dB.
    const float STREAM_VOLUME_FLOOR = -9600.f;
    const long STREAM_VOLUME_SILENT = -9999;
} // namespace

std::list<CSoundSource*>& PlayingSoundSources()
{
    return s_PlayingSources;
}

// Retail: 0x0044fce0
Genresult DACOM_API CSoundSource::QueryInterface(const char* /*Iid*/, void** /*Out*/)
{
    return GR_NO_VALUE;
}

unsigned long DACOM_API CSoundSource::AddRef()
{
    ++m_RefCount;
    return (unsigned long)m_RefCount;
}

// The destructor of a source that still plays releases once more, so the count can go below 0.
// Retail: 0x00429c70
unsigned long DACOM_API CSoundSource::Release()
{
    --m_RefCount;
    const int remaining = m_RefCount;
    if (remaining == 0)
        delete this;
    return (unsigned long)remaining;
}

// Starts the source if it has not started.
// Retail: 0x004298f0
unsigned long DACOM_API CSoundSource::GetStartTick()
{
    if (!m_TickLatched)
        MarkStarted();
    return (unsigned long)m_StartTick;
}

// Retail: 0x00429910
bool DACOM_API CSoundSource::IsActive() const
{
    return m_Playing;
}

// Retail: 0x0053f330
bool DACOM_API CSoundSource::Is3d() const
{
    return false;
}

bool DACOM_API CSoundSource::IsLooping() const
{
    return Looping;
}

// Retail: 0x00429940
int DACOM_API CSoundSource::GetArchID() const
{
    return m_Arch->GetSmArchID();
}

// In dB, limited to SILENCE_DB..0.
// Retail: 0x004299e0
Genresult DACOM_API CSoundSource::GetAttenuation(float* out)
{
    if (m_Arch == nullptr)
    {
        *out = 0.f;
        return GR_NO_VALUE;
    }

    const float total = m_Arch->GetAttenuation() + m_AttenuationDB + SourceCategoryDB(this);
    *out = std::clamp(total, SILENCE_DB, 0.0f);
    return GR_OK;
}

// Only for an archetype that allows it.
// Retail: 0x00429b80
Genresult DACOM_API CSoundSource::GetPitch(float* out)
{
    if (m_Arch != nullptr && m_Arch->IsPitchBendable() && m_Pitch != 0.f)
    {
        *out = m_Pitch;
        return GR_OK;
    }
    *out = 0.f;
    return GR_NO_VALUE;
}

// Retail: 0x00429330
void __thiscall CSoundSource::SetAttenuation(float attenuation)
{
    m_AttenuationDB = std::clamp(attenuation, SILENCE_DB, 0.f);
}

Genresult DACOM_API CSoundSource::GetPan(long* out)
{
    *out = m_Pan >= -0x1p63f && m_Pan < 0x1p63f
        ? (long)(long long)m_Pan : 0;
    return GR_OK;
}

void __thiscall CSoundSource::SetPan(float newPan)
{
    m_Pan = std::clamp(newPan, (float)DSBPAN_LEFT, (float)DSBPAN_RIGHT);
}

// Retail: 0x00454190
Genresult DACOM_API CSoundSource::GetPosition(Vector* /*Out*/)
{
    return GR_NO_VALUE;
}

// Retail: 0x0044fce0
Genresult DACOM_API CSoundSource::GetConeAngles(unsigned long* /*Inside*/,
                                                unsigned long* /*Outside*/)
{
    return GR_NO_VALUE;
}

// Retail: 0x00454190
Genresult DACOM_API CSoundSource::GetConeOrientation(Vector* /*Out*/)
{
    return GR_NO_VALUE;
}

// Retail: 0x00454190
Genresult DACOM_API CSoundSource::GetConeOutsideVolume(float* /*Out*/)
{
    return GR_NO_VALUE;
}

// Retail: 0x00454190
Genresult DACOM_API CSoundSource::GetVelocity(Vector* /*Out*/)
{
    return GR_NO_VALUE;
}

// Retail: 0x00429d30
Genresult DACOM_API CSpatialSource::GetPosition(Vector* out)
{
    if (m_Source3DID != INVALID_INSTANCE_INDEX)
        *out = TransformPoint(*DALib::g_Engine->GetInstanceTransform(m_Source3DID), m_Position);
    else
        *out = m_Position;
    return GR_OK;
}

// Retail: 0x00429ca0
unsigned long __thiscall CSpatialSource::SetPosition(const void* position)
{
    const Vector* const worldPos = static_cast<const Vector*>(position);
    if (m_Source3DID != INVALID_INSTANCE_INDEX)
        m_Position = InverseTransformPoint(*DALib::g_Engine->GetInstanceTransform(m_Source3DID), *worldPos);
    else
        m_Position = *worldPos;
    return 0;
}

Genresult DACOM_API CSoundSource::GetMinDistance(float* out)
{
    if (m_Arch == nullptr)
        return GR_NO_VALUE;
    *out = m_Arch->GetRangeMin();
    return GR_OK;
}

// The option for the sound distance scales only the far end.
Genresult DACOM_API CSoundSource::GetMaxDistance(float* out)
{
    if (m_Arch == nullptr)
        return GR_NO_VALUE;
    const float scale = GetPerfOptionSlot(PERF_SLOT_SOUND_MAX_DIST_SCALE);
    *out = m_Arch->GetRangeMax() * scale;
    return GR_OK;
}

// A full cone counts as no cone.
bool CSpatialSource::HasCone() const
{
    return m_ConeInnerAngle > 0.f || m_ConeOuterAngle < FULL_CONE_DEGREES;
}

// Retail: 0x00429ec0
Genresult DACOM_API CSpatialSource::GetConeAngles(unsigned long* inside,
                                                  unsigned long* outside)
{
    if (!HasCone())
        return GR_NO_VALUE;
    *inside = (unsigned long)(int)m_ConeInnerAngle;
    *outside = (unsigned long)(int)m_ConeOuterAngle;
    return GR_OK;
}

// In world space.
// Retail: 0x00429f60
Genresult DACOM_API CSpatialSource::GetConeOrientation(Vector* out)
{
    if (!HasCone())
        return GR_NO_VALUE;
    if (m_Source3DID != INVALID_INSTANCE_INDEX)
        *out = RotateVector(*DALib::g_Engine->GetInstanceOrientation(m_Source3DID), m_ConeDirection);
    else
        *out = m_ConeDirection;
    return GR_OK;
}

// Retail: 0x00429f20
Genresult DACOM_API CSpatialSource::GetConeOutsideVolume(float* out)
{
    if (!HasCone())
        return GR_NO_VALUE;
    *out = m_ConeOutsideVolume;
    return GR_OK;
}

// The velocity of the attached object, zero when the instance has none.
// Retail: 0x00429de0
Genresult DACOM_API CSpatialSource::GetVelocity(Vector* out)
{
    if (m_Source3DID == INVALID_INSTANCE_INDEX)
    {
        *out = m_Velocity;
        return GR_OK;
    }
    CObject* const user = static_cast<CObject*>(DALib::g_Engine->GetInstanceUserData(m_Source3DID));
    *out = user != nullptr ? user->GetVelocity() : Vector{0.0f, 0.0f, 0.0f};
    return GR_OK;
}

// Retail: 0x00454190
Genresult DACOM_API CSoundSource::GetEaxEnvironment(unsigned long* /*Out*/) const
{
    return GR_NO_VALUE;
}

// Retail: 0x00454190
Genresult DACOM_API CSoundSource::GetSoundMode(unsigned long* /*Out*/) const
{
    return GR_NO_VALUE;
}

// Retail: 0x00454190
Genresult DACOM_API CSoundSource::GetApplyMode(unsigned long* /*Out*/) const
{
    return GR_NO_VALUE;
}

// Retail: 0x00429dc0
void __thiscall CSpatialSource::SetVelocity(const Vector* velocity)
{
    m_Velocity = *velocity;
}

// Only the position is used; the orientation comes from the instance.
// Retail: 0x00429e70
void __thiscall CSpatialSource::SetPose(int attachHandle, const Transform* pose)
{
    m_Source3DID = attachHandle;
    m_Position = pose->translation;
}

// In percent.
// Retail: 0x004299a0
void __thiscall CSoundSource::SetPitch(float newPitch)
{
    m_Pitch = std::clamp(newPitch, -PITCH_MAX, PITCH_MAX);
}

// Retail: 0x0053f330
bool __thiscall CSoundSource::AltStart(void* /*ArchArg*/)
{
    return false;
}

// offset is in milliseconds. After the start, the start time is moved instead.
void __thiscall CSoundSource::SetStartOffset(int offset)
{
    if (m_TickLatched)
    {
        const unsigned now = DALib::g_Sound->GetTickCountSlot();
        m_StartTick = (int)(now - (unsigned)offset);
    }
    else
        m_StartTick = offset;
}

void __thiscall CSoundSource::Pause()
{
    if (DALib::g_Sound == nullptr)
        return;
    m_PauseTick = (int)DALib::g_Sound->GetTickCountSlot();
    DALib::g_Sound->StopInstanceBuffer(this);
}

// The start time moves by the length of the pause.
void __thiscall CSoundSource::Resume()
{
    if (DALib::g_Sound == nullptr)
        return;
    if (m_TickLatched)
    {
        const unsigned now = DALib::g_Sound->GetTickCountSlot();
        m_StartTick = (int)((unsigned)m_StartTick +
            now - (unsigned)m_PauseTick);
    }
    DALib::g_Sound->PlayInstanceBuffer(this);
    m_PauseTick = 0;
}

// In milliseconds, 0 without a wav. The pitch changes the length.
// Retail: 0x00429730
unsigned long __thiscall CSoundSource::GetDurationMs()
{
    if (m_Arch == nullptr)
        return 0;
    const int archID = m_Arch->GetSmArchID();
    if (archID == NO_SM_ARCH_ID)
        return 0;

    Microsoft::WRL::ComPtr<ISoundArchetype> archetype;
    DALib::g_Sound->QueryArchetype(archID, reinterpret_cast<void**>(archetype.GetAddressOf()));
    if (archetype == nullptr)
        return 0;
    unsigned long result = archetype->GetDurationMs();

    float pitch = 0.f;
    if (GetPitch(&pitch) != GR_OK)
        return result;

    pitch = std::clamp(pitch, -PITCH_MAX, PITCH_MAX);
    return (unsigned long)(result / pow(2.0, (double)pitch * 0.01f));
}

// A looping or not yet started sound is not finished; one without a wav is.
// Retail: 0x00429840
bool __thiscall CSoundSource::IsFinished()
{
    if (Looping)
        return false;
    if (m_Arch == nullptr || (DALib::g_Sound == nullptr && UsesSoundManager))
        return true;
    if (!Started || !UsesSoundManager)
        return false;
    if (m_Arch->GetSmArchID() == NO_SM_ARCH_ID)
        return true;

    const unsigned now = DALib::g_Sound->GetTickCountSlot();
    const unsigned duration = GetDurationMs();
    const unsigned end = (unsigned)m_StartTick + duration;
    return end < now;
}

// The offset in m_StartTick becomes a start time.
// Retail: 0x004298b0
unsigned long DACOM_API CSoundSource::MarkStarted()
{
    if (Started)
        return 0;
    if (UsesSoundManager && !m_TickLatched)
    {
        const unsigned now = DALib::g_Sound->GetTickCountSlot();
        m_StartTick = (int)(now - (unsigned)m_StartTick);
        m_TickLatched = true;
    }
    Started = true;
    return 0;
}

// A source that is silent or out of range gets MIXER_NO_SCORE. With a position the score is the
// level at the listener relative to the near end of the range, without one FLAT_SOURCE_SCORE.
void __thiscall CSoundSource::ComputeMixerScore(const Vector* listener)
{
    if (m_Arch != nullptr)
    {
        const float totalDB = m_Arch->GetAttenuation() + m_AttenuationDB + SourceCategoryDB(this);
        if (totalDB <= SILENCE_DB)
        {
            m_MixerScale = MIXER_NO_SCORE;
            return;
        }
    }

    if (!Is3d())
    {
        m_MixerScale = m_AttenuationDB <= SILENCE_DB ? MIXER_NO_SCORE : FLAT_SOURCE_SCORE;
        return;
    }

    Vector pos;
    GetPosition(&pos);
    const Vector offset = *listener - pos;
    const float distSq = Dot(offset, offset);

    float maxRange;
    if (GetMaxDistance(&maxRange) == GR_OK && maxRange * maxRange < distSq)
    {
        m_MixerScale = MIXER_NO_SCORE;
        return;
    }

    float minRange;
    if (GetMinDistance(&minRange) != GR_OK)
        minRange = 1.f;
    const float guess = BitCast<float>(FAST_INV_SQRT_SEED - (BitCast<int>(distSq) >> 1));
    const float inverseDistance = (1.5f - guess * guess * distSq * 0.5f) * guess;
    m_MixerScale = 10.0f * log10f(minRange * inverseDistance);
}

// The sum of GetAttenuation, in hundredths of a dB.
// Retail: 0x0042a420
void CStreamedSource::ApplyVolume()
{
    if (m_StreamHandle == nullptr)
        return;
    if (GetArch() == nullptr)
        return;
    const float totalDB = GetArch()->GetAttenuation() + m_AttenuationDB + SourceCategoryDB(this);
    const float hundredths = totalDB * 100.0f;
    long volume = hundredths > 0.f ? 0 : (long)hundredths;
    if (hundredths < STREAM_VOLUME_FLOOR)
        volume = STREAM_VOLUME_SILENT;
    DALib::g_Streamer->SetVolume(m_StreamHandle, volume);
}

// The fade changes the volume after the score is computed.
// Retail: 0x0042a6b0
bool __thiscall CStreamedSource::Update(const Vector* listener, float deltaSeconds)
{
    ComputeMixerScore(listener);
    if (IsFinished())
        return false;
    float fadedDB;
    if (ClientSoundFadeDB(m_AttenuationDB, m_FadeTargetDB, deltaSeconds, &m_FadeTime, &fadedDB))
        m_AttenuationDB = std::clamp(fadedDB, SILENCE_DB, 0.0f);
    ApplyVolume();
    return true;
}

// The list's reference is released last and can delete the source.
void CSoundSource::StopLinked()
{
    if (UsesSoundManager)
    {
        m_Arch->Release();
        DALib::g_Sound->DetachPlayKey(this);
    }
    s_PlayingSources.remove(this);
    m_Playing = false;
    Release();
}

// The count is already 0 here, so the Release in StopLinked does not delete a second time.
// Retail: 0x00429140
CSoundSource::~CSoundSource()
{
    if (m_Playing)
        StopLinked();
    --s_AliveSoundSourceCount;
}

// Retail: 0x004293e0
void __thiscall CSoundSource::Stop()
{
    if (IsActive())
        StopLinked();
}

// Retail: 0x004291c0
bool __thiscall CSoundSource::Start(void* archArg, int extra)
{
    Archetype::ISound* const arch = static_cast<Archetype::ISound*>(archArg);
    if (IsActive())
    {
        // The same sound continues at the new offset.
        if (arch->GetID() == this->m_Arch->GetID())
        {
            SetStartOffset(extra);
            return true;
        }
        Stop();
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: attempted to re-play active sound (%s)",
              __FILE__, __LINE__, arch->GetFileName());
    }
    if (arch == nullptr)
        return false;
    Archetype::ISound* const linked = arch->GetLinked();
    m_Arch = linked;
    if (linked == nullptr)
        return false;
    Type = linked->GetSourceType();
    m_StartTick = extra;
    Started = false;
    m_TickLatched = false;
    if (UsesSoundManager && (DALib::g_Sound == nullptr || !linked->Acquire()))
        return false;
    // The source is heard once TickClientSoundMixer gives it to ISoundManager.
    AddRef();
    s_PlayingSources.push_back(this);
    m_Playing = true;
    return true;
}

// Retail: 0x00429040
CSoundSource::CSoundSource(bool useSoundManager)
    : Type(SOUND_SOURCE_SFX), Looping(false), Cockpit(false), UsesSoundManager(useSoundManager),
      Started(false), m_PauseTick(0), m_TickLatched(false), m_Pitch(0.f), m_StartTick(0),
      m_Arch(nullptr), m_AttenuationDB(0.f), m_Pan(0.f), m_RefCount(1),
      m_MixerScale(MIXER_NO_SCORE), m_Playing(false)
{
    ++s_AliveSoundSourceCount;
}

// Retail: 0x00428850
CStreamedSource::CStreamedSource()
    : CSoundSource(false), m_StreamHandle(nullptr), m_FadeTargetDB(0.f), m_FadeTime(NO_FADE_TIME),
      m_FadeOut(false)
{
}

// Retail: 0x00428790
CSpatialSource::CSpatialSource()
    : CSoundSource(true), m_Position{}, m_ConeDirection{0.f, 0.f, 1.f}, m_Velocity{},
      m_ConeInnerAngle(0.f), m_ConeOuterAngle(FULL_CONE_DEGREES), m_ConeOutsideVolume(0.f),
      m_Source3DID(INVALID_INSTANCE_INDEX)
{
}

// The size tells the class. The classes without a pool use malloc.
// Retail: 0x00428f80
void* CSoundSource::operator new(size_t size)
{
    if (size == sizeof(CSoundSource))
        return s_SourceHeap.Malloc();
    if (size == sizeof(CStreamedSource))
        return s_StreamedHeap.Malloc();
    if (size == sizeof(CSpatialSource))
        return s_Source3DHeap.Malloc();
    return malloc(size);
}

// Retail: 0x00428fc0
void CSoundSource::operator delete(void* block, size_t size)
{
    if (size == sizeof(CSoundSource))
        s_SourceHeap.Free(block);
    else if (size == sizeof(CStreamedSource))
        s_StreamedHeap.Free(block);
    else if (size == sizeof(CSpatialSource))
        s_Source3DHeap.Free(block);
    else
        free(block);
}

// Returns whether the source has a stream, also when the start failed.
// Retail: 0x0042a2a0
bool CStreamedSource::Restart(Archetype::ISound* arch, int offset)
{
    if (DALib::g_Streamer != nullptr && IsStreamHandle(m_StreamHandle))
    {
        if (CSoundSource::Start(arch, offset))
        {
            ApplyVolume();
            DALib::g_Streamer->StartStream(m_StreamHandle);
            if (DALib::g_Streamer->QueryStatus(m_StreamHandle) == STREAM_STATUS_INVALID)
            {
                g_Fdump(FDUMP_WARNING,
                      "%s(%d) : *** WARNING: Bad streamer status upon starting sound %s",
                      __FILE__, __LINE__, arch->GetFileName());
            }
        }
    }
    return IsStreamHandle(m_StreamHandle);
}

// Retail: 0x0042a1d0
bool __thiscall CStreamedSource::Start(void* archArg, int extra)
{
    Archetype::ISound* const soundArch = static_cast<Archetype::ISound*>(archArg);
    AltStart(soundArch);
    Restart(soundArch, extra);
    return IsStreamHandle(m_StreamHandle);
}

// Open the stream. Without a streamer the call succeeds.
// Retail: 0x0042a210
bool __thiscall CStreamedSource::AltStart(void* archArg)
{
    const Archetype::ISound* const soundArch = static_cast<Archetype::ISound*>(archArg);
    if (DALib::g_Streamer == nullptr)
        return true;
    const unsigned long mode = IsLooping() ? STREAM_CREATE_LOOP : 0u;
    const char* const name = soundArch->GetFileName();
    m_StreamHandle = DALib::g_Streamer->CreateStream(name, DALib::g_DataFileSystem, mode);
    if (!IsStreamHandle(m_StreamHandle))
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Failed to start streamer sound %s", __FILE__, __LINE__, soundArch->GetFileName());
        return false;
    }
    return true;
}

// Retail: 0x0042a0c0
void __thiscall CStreamedSource::Stop()
{
    if (m_StreamHandle != nullptr)
    {
        DALib::g_Streamer->StopStream(m_StreamHandle);
        DALib::g_Streamer->DestroyStream(m_StreamHandle);
        m_StreamHandle = nullptr;
    }
    m_FadeTargetDB = 0.f;
    m_FadeTime = NO_FADE_TIME;
    CSoundSource::Stop();
}

// Retail: 0x00428880
void __thiscall CStreamedSource::SetStartOffset(int /*Offset*/)
{
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
          "Tried to restart streaming sound");
}

// The background music does not pause.
// Retail: 0x0042a3a0
void __thiscall CStreamedSource::Pause()
{
    if (IsBackgroundMusicSource(this))
        return;
    if (DALib::g_Streamer == nullptr)
        return;
    if (!IsStreamHandle(m_StreamHandle))
        return;
    m_PauseTick = 1;
    DALib::g_Streamer->StopStream(m_StreamHandle);
}

// Retail: 0x0042a3e0
void __thiscall CStreamedSource::Resume()
{
    if (IsBackgroundMusicSource(this))
        return;
    if (DALib::g_Streamer == nullptr)
        return;
    if (!IsStreamHandle(m_StreamHandle))
        return;
    DALib::g_Streamer->StartStream(m_StreamHandle);
    m_PauseTick = 0;
}

// Retail: 0x0042a350
bool __thiscall CStreamedSource::IsFinished()
{
    if (!IsStreamHandle(m_StreamHandle))
        return true;
    if (IsFadedOut())
        return true;
    const unsigned long status = DALib::g_Streamer->QueryStatus(m_StreamHandle);
    if (status == STREAM_STATUS_FINISHED || status == STREAM_STATUS_INVALID)
        return true;
    return CSoundSource::IsFinished();
}

// Also ends a fade.
// Retail: 0x0042a5d0
void __thiscall CStreamedSource::SetAttenuation(float attenuation)
{
    CSoundSource::SetAttenuation(attenuation);
    m_FadeTargetDB = m_AttenuationDB;
    m_FadeTime = 0.f;
    ApplyVolume();
}

// Retail: 0x0042a620
void __thiscall CStreamedSource::SetPan(float newPan)
{
    CSoundSource::SetPan(newPan);
    if (m_StreamHandle == nullptr)
        return;
    long pan = 0;
    GetPan(&pan);
    DALib::g_Streamer->SetPan(m_StreamHandle, pan);
}

// Looping must be set before the start; a later change only takes effect with the next stream.
// Retail: 0x0042a170
void __thiscall CStreamedSource::SetLooping(bool looping)
{
    if (looping == IsLooping())
        return;
    if (IsActive() && looping)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: streamed source %s attributes changing _after_ the stream "
              "was started",
              __FILE__, __LINE__, GetArch()->GetFileName());
    }
    Looping = looping;
}

// Retail: 0x0042a0a0
bool __thiscall CStreamedSource::IsFadedOut() const
{
    if (!m_FadeOut)
        return false;
    return m_AttenuationDB <= m_FadeTargetDB;
}

namespace
{
    // The sound of an engine; it holds a use of its archetype.
    struct CEquipSoundEmitter : CSpatialSource
    {
        // Retail: 0x00527a70
        explicit CEquipSoundEmitter(Archetype::ISound* arch)
            : m_EmitterArch(arch)
        {
            m_EmitterArch->Acquire();
        }

        // Retail: 0x00527b20
        ~CEquipSoundEmitter() override
        {
            CSoundSource::Stop();
            m_EmitterArch->Release();
        }

        Archetype::ISound* GetEmitterArch() const { return m_EmitterArch; }

    private:
        Archetype::ISound* m_EmitterArch;
    };
} // namespace

// Retail: 0x00503420
ISoundSource* CreateClientSoundSource3D()
{
    return new CSpatialSource();
}

// Retail: 0x00513460
ISoundSource* CreateClientSoundSource()
{
    return new CSoundSource(true);
}

ISoundSource* CreateClientEquipSoundEmitter(Archetype::ISound* arch)
{
    return new CEquipSoundEmitter(arch);
}

Archetype::ISound* GetClientEquipSoundEmitterArch(ISoundSource* emitter)
{
    return static_cast<CEquipSoundEmitter*>(emitter)->GetEmitterArch();
}

// A streamed sound has no position.
// Retail: 0x00428680
bool PlayClientSoundArch(Archetype::ISound* arch, const SoundPlayKey* playKey,
                         ISoundSource** outHandle, bool altStart)
{
    if (arch == nullptr)
        return false;

    const unsigned flags = playKey != nullptr ? playKey->Flags : 0;
    CSoundSource* source = nullptr;
    if (arch->IsStreamer() || (flags & SOUND_KEY_STREAMER) != 0)
        source = new CStreamedSource();
    else if ((flags & SOUND_KEY_SPATIAL) != 0)
        source = new CSpatialSource();
    else
        source = new CSoundSource(true);

    source->Cockpit = (flags & SOUND_KEY_COCKPIT) != 0;
    source->Looping = (flags & SOUND_KEY_LOOP) != 0;
    if (playKey != nullptr)
    {
        source->StoreAttenuation(playKey->AttenuationDB);
        // SetPosition only reads the position.
        source->SetPosition(const_cast<Vector*>(&playKey->Position));
    }
    source->StorePitch(arch->GetRandomPitch());

    const int offset = playKey != nullptr ? (int)playKey->Offset : 0;
    const bool ok = altStart ? source->AltStart(arch) : source->Start(arch, offset);

    // The list of playing sources holds its own reference.
    if (ok && outHandle != nullptr)
    {
        source->AddRef();
        *outHandle = source;
    }
    source->Release();
    return ok;
}

bool RestartClientStreamedSound(ISoundSource* handle, Archetype::ISound* arch, int offset)
{
    return static_cast<CStreamedSource*>(handle)->Restart(arch, offset);
}

// Retail: 0x004285f0
bool PlayClientSoundArchIfIdle(Archetype::ISound* arch, const SoundPlayKey* playKey,
                               ISoundSource** outHandle)
{
    if (CountClientSoundArchSources(arch) != 0)
        return false;
    return PlayClientSoundArch(arch, playKey, outHandle, false);
}

// Retail: 0x00428640
void PlayOrRewindClientSoundArch(Archetype::ISound* arch, const SoundPlayKey* playKey, ISoundSource** outHandle)
{
    for (CSoundSource* const source : s_PlayingSources)
    {
        if (source->GetArch() == arch)
        {
            source->SetStartOffset(0);
            return;
        }
    }
    PlayClientSoundArch(arch, playKey, outHandle, false);
}

// Retail: 0x004285c0
void StopClientSoundArch(const Archetype::ISound* arch)
{
    StopSourcesIf([arch](const CSoundSource* source) { return source->GetArch() == arch; });
}

// Retail: 0x00428000
int CountClientSoundArchSources(const Archetype::ISound* arch)
{
    int count = 0;
    for (const CSoundSource* const source : s_PlayingSources)
    {
        if (source->GetArch() == arch)
            ++count;
    }
    return count;
}

// Retail: 0x00428550
void PauseAllClientSounds()
{
    for (CSoundSource* const source : s_PlayingSources)
        source->Pause();
}

// Retail: 0x00428580
void ResumePausedClientSounds()
{
    for (CSoundSource* const source : s_PlayingSources)
    {
        if (source->IsPaused())
            source->Resume();
    }
}

Archetype::ISound* GetClientSoundSourceArch(ISoundSource* source)
{
    return static_cast<CSoundSource*>(source)->GetArch();
}

// Retail: 0x00429ea0
void SetClientSoundSourceCone(ISoundSource* sourcePtr, float innerAngle, float outerAngle)
{
    static_cast<CSpatialSource*>(sourcePtr)->SetConeAngles(innerAngle, outerAngle);
}

// Retail: 0x00429f10
void SetClientSoundSourceConeOutsideVolume(ISoundSource* sourcePtr, float volume)
{
    static_cast<CSpatialSource*>(sourcePtr)->SetConeOutsideVolume(volume);
}

void SetClientSoundSourceType(ISoundSource* sourcePtr, SoundSourceType type)
{
    static_cast<CSoundSource*>(sourcePtr)->Type = type;
}

void CheckAllSoundSourcesFreed()
{
    if (s_AliveSoundSourceCount != 0)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: sound reference count leaks detected: %d sounds",
              __FILE__, __LINE__, s_AliveSoundSourceCount);
    }
    s_SourceHeap.Shrink();
    s_Source3DHeap.Shrink();
    s_StreamedHeap.Shrink();
}
