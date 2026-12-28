// The playing sounds: a source without a position, a positioned one and a streamed one.
//
// Retail: freelancer.exe, Client\cmn\Sound.cpp and Sound.h.

#pragma once

#include "ISound.h"
#include "Common/Constants.h"
#include "EngBase/IEngineInstance.h"
#include "SoundManager/SoundManager.h"
#include "SoundStreamer/SoundStreamer.h"

#include <float.h>
#include <list>
#include <stddef.h>

// No fade runs.
const float NO_FADE_TIME = -1.f;

// The source is not heard.
const float MIXER_NO_SCORE = FLT_MAX;

struct CSoundSource;

// In the order of their start. Each entry holds a reference.
std::list<CSoundSource*>& PlayingSoundSources();

// A warning when a source is still alive. Also shrinks the memory pools.
void CheckAllSoundSourcesFreed();

// The volume change of the options, the ducking and the audio mode in dB.
float SourceCategoryDB(CSoundSource const* source);

inline bool IsStreamHandle(void const* handle)
{
    return handle != nullptr && handle != reinterpret_cast<void*>(STREAM_HANDLE_NOT_FOUND);
}

// One playing sound. Its memory comes from the pool for its size (SoundSourceAlloc).
struct CSoundSource : ISoundSource
{
    explicit CSoundSource(bool useSoundManager);

    // ISoundSource, src/include/SoundManager/SoundManager.h.
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    unsigned long DACOM_API MarkStarted() override;
    unsigned long DACOM_API GetStartTick() override;
    bool DACOM_API IsActive() const override;
    bool DACOM_API Is3d() const override;
    bool DACOM_API IsLooping() const override;
    int DACOM_API GetArchID() const override;
    Genresult DACOM_API GetAttenuation(float* out) override;
    Genresult DACOM_API GetPitch(float* out) override;
    Genresult DACOM_API GetPan(long* out) override;
    // Only a source with a position answers these; the others return GR_NO_VALUE.
    Genresult DACOM_API GetPosition(Vector* out) override;
    Genresult DACOM_API GetMinDistance(float* out) override;
    Genresult DACOM_API GetMaxDistance(float* out) override;
    Genresult DACOM_API GetConeAngles(unsigned long* inside,
                                      unsigned long* outside) override;
    Genresult DACOM_API GetConeOrientation(Vector* out) override;
    Genresult DACOM_API GetConeOutsideVolume(float* out) override;
    Genresult DACOM_API GetVelocity(Vector* out) override;
    Genresult DACOM_API GetEaxEnvironment(unsigned long* out) const override;
    Genresult DACOM_API GetSoundMode(unsigned long* out) const override;
    Genresult DACOM_API GetApplyMode(unsigned long* out) const override;

    bool __thiscall Start(void* arch, int extra) override;
    bool __thiscall AltStart(void* arch) override;
    void __thiscall Stop() override;
    void __thiscall SetStartOffset(int offset) override;

    void __thiscall Pause() override;
    void __thiscall Resume() override;
    bool __thiscall IsPaused() const override { return m_PauseTick != 0; }
    bool __thiscall IsFinished() override;
    unsigned long __thiscall GetDurationMs() override;
    void __thiscall ComputeMixerScore(const Vector* listener) override;
    void __thiscall SetAttenuation(float attenuation) override;
    void __thiscall SetPan(float newPan) override;
    void __thiscall SetLooping(bool looping) override { Looping = looping; }
    // Only a source with a position uses these.
    unsigned long __thiscall SetPosition(void const* /*position*/) override { return 0; }
    void __thiscall SetVelocity(const Vector* /*Velocity*/) override {}
    void __thiscall SetPose(int /*AttachHandle*/, const Transform* /*Transform*/) override {}
    void __thiscall SetPitch(float newPitch) override;
    // Retail: 0x00450870
    int __thiscall GetAttachHandle() const override { return INVALID_INSTANCE_INDEX; }

    // Retail: 0x0044fd00
    bool __thiscall IsFadedOut() const override { return false; }
    ~CSoundSource() override;
    // False when the sound has finished.
    // Retail: 0x00429690
    bool __thiscall Update(const Vector* listener, float /*DeltaSeconds*/) override
    {
        ComputeMixerScore(listener);
        return !IsFinished();
    }

    // Stop a source that is known to play.
    void StopLinked();

    static void* operator new(size_t size);
    static void operator delete(void* block, size_t size);

    // Without the limits of SetPitch and SetAttenuation.
    void StorePitch(float value) { m_Pitch = value; }
    void StoreAttenuation(float value) { m_AttenuationDB = value; }
    Archetype::ISound* GetArch() const { return m_Arch; }
    float GetMixerScale() const { return m_MixerScale; }

    SoundSourceType Type;
    bool Looping;
    bool Cockpit;            // belongs to the cockpit
    bool UsesSoundManager;   // plays through ISoundManager and holds a use of the archetype
    bool Started;

protected:
    int m_PauseTick;                // 0 while the sound runs

private:
    bool m_TickLatched;             // m_StartTick is a time, not an offset
    float m_Pitch;
    int m_StartTick;
    Archetype::ISound* m_Arch;

protected:
    float m_AttenuationDB;
    float m_Pan;

private:
    int m_RefCount;
    float m_MixerScale;             // the mixer's score, the highest first
    bool m_Playing;                 // in s_PlayingSources, which holds a reference
};

// A source that plays through IStreamer2.
struct CStreamedSource : CSoundSource
{
    CStreamedSource();

    bool __thiscall Start(void* arch, int extra) override;
    bool __thiscall AltStart(void* arch) override;
    void __thiscall Stop() override;
    void __thiscall SetStartOffset(int offset) override;
    void __thiscall Pause() override;
    void __thiscall Resume() override;
    bool __thiscall IsFinished() override;
    void __thiscall SetAttenuation(float attenuation) override;
    void __thiscall SetPan(float newPan) override;
    void __thiscall SetLooping(bool looping) override;
    bool __thiscall IsFadedOut() const override;
    bool __thiscall Update(const Vector* listener, float deltaSeconds) override;

    void ApplyVolume();
    // Start arch on the open stream, at offset in milliseconds.
    bool Restart(Archetype::ISound* arch, int offset);

    void SetFadeTargetDB(float value) { m_FadeTargetDB = value; }
    void SetFadeTime(float value) { m_FadeTime = value; }
    // time in seconds.
    void SetFade(float targetDB, float time)
    {
        m_FadeTargetDB = targetDB;
        m_FadeTime = time;
    }
    // Fade out; the source ends when the fade is complete.
    void BeginFadeOut(float targetDB, float time)
    {
        m_FadeTargetDB = targetDB;
        m_FadeTime = time;
        m_FadeOut = true;
    }
    bool HasStream() const { return IsStreamHandle(m_StreamHandle); }

private:
    void* m_StreamHandle;     // from IStreamer2; none when IsStreamHandle is false
    float m_FadeTargetDB;
    float m_FadeTime;         // seconds left, NO_FADE_TIME for no fade
    bool m_FadeOut;           // ends after the fade
};

// A source with a position. It can be attached to an engine instance.
struct CSpatialSource : CSoundSource
{
    CSpatialSource();

    bool DACOM_API Is3d() const override { return true; }

    Genresult DACOM_API GetPosition(Vector* out) override;
    Genresult DACOM_API GetConeAngles(unsigned long* inside,
                                      unsigned long* outside) override;
    Genresult DACOM_API GetConeOrientation(Vector* out) override;
    Genresult DACOM_API GetConeOutsideVolume(float* out) override;
    Genresult DACOM_API GetVelocity(Vector* out) override;
    // In world space, also when attached.
    unsigned long __thiscall SetPosition(void const* position) override;
    void __thiscall SetVelocity(const Vector* velocity) override;
    void __thiscall SetPose(int attachHandle, const Transform* pose) override;
    // Retail: 0x00428810
    int __thiscall GetAttachHandle() const override { return m_Source3DID; }

    // An attached source also moves by its own velocity.
    // Retail: 0x0042a020
    bool __thiscall Update(const Vector* listener, float deltaSeconds) override
    {
        if (m_Source3DID != INVALID_INSTANCE_INDEX)
            m_Position += m_Velocity * deltaSeconds;
        return CSoundSource::Update(listener, deltaSeconds);
    }

    bool HasCone() const;

    void SetConeAngles(float innerAngle, float outerAngle)
    {
        m_ConeInnerAngle = innerAngle;
        m_ConeOuterAngle = outerAngle;
    }
    void SetConeOutsideVolume(float volume) { m_ConeOutsideVolume = volume; }

private:
    Vector m_Position;       // relative to the attached instance, otherwise in world space
    Vector m_ConeDirection;
    Vector m_Velocity;
    float m_ConeInnerAngle;
    float m_ConeOuterAngle;
    float m_ConeOutsideVolume;
    int m_Source3DID;    // the attached engine instance or INVALID_INSTANCE_INDEX
};

bool IsBackgroundMusicSource(CStreamedSource const* source);

// Stop every source for which test is true. Stop removes the source from the list.
template <typename Test>
void StopSourcesIf(Test test)
{
    std::list<CSoundSource*>& sources = PlayingSoundSources();
    for (std::list<CSoundSource*>::iterator it = sources.begin(); it != sources.end();)
    {
        CSoundSource* const source = *it;
        ++it;
        if (test(source))
            source->Stop();
    }
}
