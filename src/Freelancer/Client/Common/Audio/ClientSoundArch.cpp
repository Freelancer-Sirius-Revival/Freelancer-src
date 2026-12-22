// The client's sounds: the [Sound] archetypes, the playing sources, the mixer with its fades, and
// the thruster sound.
//
// Retail: freelancer.exe, Client\cmn\SoundArch.cpp, Sound.cpp and Sound.h.

#include "ClientSoundArch.h"
#include "Decomp/BitCast.h"
#include "Decomp/TextOrEmpty.h"
#include "Decomp/Vc6Sort.h"

#include "Core/PerfOptions.h"

#include "Space/Effects/ClientEquipFX.h"
#include "Common/Heap.h"
#include "Space/Objects/EquippedObj.h"
#include "Common/Equip.h"
#include "Common/Object.h"
#include "Common/Csys.h"
#include "Common/Constants.h"
#include "Space/PlayerSpawn.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "DACOM/DACOM.h"
#include "ReadFile/ReadFile.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "SoundManager/SoundManager.h"
#include "SoundConfig.h"
#include "SoundStreamer/SoundStreamer.h"
#include "X86Math/X86Math.h"
#include "Common/CmnMisc.h"
#include "Core/GameOptions.h"
#include "ISound.h"

#include <algorithm>
#include <cstdint>
#include <float.h>
#include <math.h>
#include <stddef.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <io.h>
#include <list>
#include <map>
#include <new>
#include <utility>
#include <windows.h>
#include <wrl/client.h>

namespace
{
    const float DEFAULT_RANGE_MIN = 50.f;
    const float DEFAULT_RANGE_MAX = 300.f;
    const unsigned DEFAULT_FLAGS = 0x10000000;
    // "range" with one value: the far end is this many times the near end.
    const float RANGE_MAX_FACTOR = 30.f;
    // No fade runs.
    const float NO_FADE_TIME = -1.f;
    const float FULL_CONE_DEGREES = 360.f;

    // CClientSoundArch::Flags. The comments give the INI keys.
    enum SoundArchFlag : unsigned
    {
        SOUND_ARCH_ATTENUATION_MASK = 0xff,      // dB, signed byte
        SOUND_ARCH_PITCH_RANGE_MASK = 0xff00,    // percent, signed byte
        SOUND_ARCH_TYPE_MASK = 0xf0000,
        SOUND_ARCH_PERSIST_SPACE = 0x100000,     // "persistent = space"
        SOUND_ARCH_PERSIST_GAMEFLOW = 0x200000,  // "persistent = gameflow"
        SOUND_ARCH_PITCH_BENDABLE = 0x1000000,   // "pitch_bendable"
        SOUND_ARCH_RANDOM_PITCH = 0x2000000,     // "crv_pitch"
        SOUND_ARCH_STREAMER = 0x4000000,        // "streamer"
        SOUND_ARCH2D = 0x8000000,              // "is_2d"
        SOUND_ARCH_LOD_RESOLVED = 0x20000000     // m_Linked is valid
    };
    const unsigned SOUND_ARCH_PITCH_RANGE_SHIFT = 8;
    const unsigned SOUND_ARCH_PITCH_BENDABLE_SHIFT = 24;
    const unsigned SOUND_ARCH_STREAMER_SHIFT = 26;
    const unsigned SOUND_ARCH2D_SHIFT = 27;
    const unsigned SOUND_ARCH_TYPE_SHIFT = 16;
    const unsigned SOUND_ARCH_PERSIST_SHIFT = 20;
    const unsigned SOUND_ARCH_PERSIST_FIELD = 0xf;

    // A [Sound] archetype. m_Linked is the archetype that plays at the current sound level of
    // detail: this one, the one `lod1` or `lod2` names, or null for NONE. The use count, the wav
    // and the random pitch are those of the linked archetype.
    struct CClientSoundArch : Archetype::ISound
    {
        CClientSoundArch();

        int GetSmArchID() override;
        char const* GetFileName() override;
        SoundSourceType GetSourceType() override;
        bool Acquire() override;
        int Release() override;
        int GetUseCount() override;
        int GetAttenuation() override;
        float GetRangeMin() override;
        float GetRangeMax() override;
        bool IsStreamer() override;
        bool Is2d() override;
        float GetRandomPitch() override;
        Archetype::ISound* GetLinked() override;
        bool IsPitchBendable() override;
        // Retail: 0x004b5010
        int GetPriority() override { return 0; }
        unsigned GetID() override { return m_NicknameID; }

        void ResolveLOD(int lod);
        bool Redefine(CClientSoundArch* src, bool force);
        bool ParseValue(INIReader& reader);
        static CClientSoundArch* Register(CClientSoundArch* arch, bool force);

        char* GetFile() const { return m_File; }
        float GetStoredRangeMin() const { return m_RangeMin; }
        float GetStoredRangeMax() const { return m_RangeMax; }

        void ResetRange()
        {
            m_RangeMax = SOUND_NO_RANGE;
            m_RangeMin = SOUND_NO_RANGE;
        }

        // The text is cut to 63 characters.
        void SetNickname(char const* nick)
        {
            m_NicknameID = CreateNicknameID(nick);
            strncpy(m_Nickname, nick, sizeof(m_Nickname) - 1);
            m_Nickname[sizeof(m_Nickname) - 1] = '\0';
        }

    private:
        // Takes the file name from src.
        void CopyFields(CClientSoundArch* src);
        // False when value is unknown.
        bool ParseType(char const* value);

        unsigned m_NicknameID;
        char* m_File;
        int m_SmArchID;
        float m_RangeMin;
        float m_RangeMax;
    public:
        unsigned Flags;
    private:
        unsigned m_LOD[2];
        CClientSoundArch* m_Linked;
        unsigned short m_UnlinkedUseCount; // uses while m_Linked is null
        unsigned short m_UseCount;
        unsigned m_RefCount;
        char m_Nickname[64];
    };

    enum SoundSourceFlag : unsigned char
    {
        SOURCE_LOOP = 0x01,
        SOURCE_COCKPIT = 0x02,       // belongs to the cockpit
        SOURCE_PLAYED = 0x04,        // plays through ISoundManager and holds a use of the archetype
        SOURCE_STARTED = 0x08,
        SOURCE_TICK_LATCHED = 0x10    // m_StartTick is a time, not an offset
    };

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
        bool DACOM_API IsActive() override;
        bool DACOM_API Is3d() override;
        bool DACOM_API IsLooping() override;
        int DACOM_API GetArchID() override;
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
        Genresult DACOM_API GetEaxEnvironment(unsigned long* out) override;
        Genresult DACOM_API GetSoundMode(unsigned long* out) override;
        Genresult DACOM_API GetApplyMode(unsigned long* out) override;

        bool __thiscall Start(void* arch, int extra) override;
        bool __thiscall AltStart(void* arch) override;
        void __thiscall Stop() override;
        void __thiscall SetStartOffset(int offset) override;

        void __thiscall Pause() override;
        void __thiscall Resume() override;
        bool __thiscall IsPaused() override { return m_PauseTick != 0; }
        bool __thiscall IsFinished() override;
        unsigned long __thiscall GetDurationMs() override;
        void __thiscall ComputeMixerScore(const Vector* listener) override;
        void __thiscall SetAttenuation(float attenuation) override;
        void __thiscall SetPan(float newPan) override;
        void __thiscall SetLooping(bool looping) override
        {
            Flags = (unsigned char)((Flags & ~SOURCE_LOOP) | (looping ? SOURCE_LOOP : 0u));
        }
        // Only a source with a position uses these.
        unsigned long __thiscall SetPosition(void* /*position*/) override { return 0; }
        void __thiscall SetVelocity(const Vector* /*Velocity*/) override {}
        void __thiscall SetPose(int /*AttachHandle*/, const Transform* /*Transform*/) override {}
        void __thiscall SetPitch(float newPitch) override;
        // Retail: 0x00450870
        int __thiscall GetAttachHandle() override { return INVALID_INSTANCE_INDEX; }

        // Retail: 0x0044fd00
        bool __thiscall IsFadedOut() override { return false; }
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

        static void operator delete(void* block, size_t size);

        // Without the limits of SetPitch.
        void StorePitch(float value) { m_Pitch = value; }
        Archetype::ISound* GetArch() const { return m_Arch; }
        void SetAttenuationDBBits(float const& bits) { BitCopy(m_AttenuationDB, bits); }
        float GetMixerScale() const { return m_MixerScale; }

        SoundSourceType Type;

    protected:
        int m_PauseTick;                // 0 while the sound runs
    public:
        unsigned char Flags;          // SoundSourceFlag bits

    private:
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

    // By nickname id. The map owns the archetypes.
    std::map<unsigned, CClientSoundArch*> s_SoundArchs;

    // In the order of their start. Each entry holds a reference.
    std::list<CSoundSource*> s_PlayingSources;

    // Counts every source that exists.
    int s_AliveSoundSourceCount = 0;

    // Its velocity is the listener's velocity.
    ICamera* s_SoundListenerObject = nullptr;

    bool IsStreamHandle(void* handle)
    {
        return handle != nullptr && handle != reinterpret_cast<void*>(STREAM_HANDLE_NOT_FOUND);
    }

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
        bool __thiscall IsFadedOut() override;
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

    CStreamedSource* s_BackgroundMusic = nullptr;
    CStreamedSource* s_BackgroundAmbient = nullptr;

    // A source with a position. It can be attached to an engine instance.
    struct CSpatialSource : CSoundSource
    {
        CSpatialSource();

        bool DACOM_API Is3d() override { return true; }

        Genresult DACOM_API GetPosition(Vector* out) override;
        Genresult DACOM_API GetConeAngles(unsigned long* inside,
                                          unsigned long* outside) override;
        Genresult DACOM_API GetConeOrientation(Vector* out) override;
        Genresult DACOM_API GetConeOutsideVolume(float* out) override;
        Genresult DACOM_API GetVelocity(Vector* out) override;
        // In world space, also when attached.
        unsigned long __thiscall SetPosition(void* position) override;
        void __thiscall SetVelocity(const Vector* velocity) override;
        void __thiscall SetPose(int attachHandle, const Transform* pose) override;
        // Retail: 0x00428810
        int __thiscall GetAttachHandle() override { return m_Source3DID; }

        // An attached source also moves by its own velocity.
        // Retail: 0x0042a020
        bool __thiscall Update(const Vector* listener, float deltaSeconds) override
        {
            if (m_Source3DID != INVALID_INSTANCE_INDEX)
            {
                const float zStep = deltaSeconds * m_Velocity.z;
                const float x = deltaSeconds * m_Velocity.x + m_Position.x;
                const float y = deltaSeconds * m_Velocity.y + m_Position.y;
                const float z = zStep + m_Position.z;
                m_Position.x = x;
                m_Position.y = y;
                m_Position.z = z;
            }
            ComputeMixerScore(listener);
            return IsFinished() == 0 ? 1u : 0u;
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

    // The memory pools, one per class.
    Heap s_SourceHeap(sizeof(CSoundSource), -1);
    Heap s_Source3DHeap(sizeof(CSpatialSource), -1);
    Heap s_StreamedHeap(sizeof(CStreamedSource), -1);

    // The volume options per category, in dB.
    float s_AudioVoiceDB = 0.f;
    float s_AudioInterfaceDB = 0.f;
    float s_AudioSfxDB = 0.f;
    float s_AudioAmbientDB = 0.f;
    float s_AudioMusicDB = 0.f;

    // The sound_level_of_detail option; 0 uses every archetype itself.
    int s_SoundLOD = 0;
    // `lod1` or `lod2` with this name means silence.
    unsigned const SOUND_NONE_ID = CreateID("NONE");

    float s_DuckTargetDB = 0.f;
    float s_DuckCurrentDB = 0.f;
    int s_DuckRefCount = 0;
    float s_DuckTimer = NO_FADE_TIME;
    Vector s_MixerListener = {0.f, 0.f, 0.f};
    const unsigned MIXER_MAX_ENTRIES = 0x80;
    CSoundSource* s_MixerRanked[MIXER_MAX_ENTRIES] = {};
    unsigned s_MixerRankedCount = 0;

    // The getter has no value.
    const Genresult GR_NO_VALUE = (Genresult)0xfffffff9;
    // The source is not heard.
    const float MIXER_NO_SCORE = FLT_MAX;
    const float AUDIO_MODE_MUTE_DB = -1e10f;
    const float FLAT_SOURCE_SCORE = 100.f;
    // In percent.
    const float PITCH_MAX = 100.f;
    // exp(dB * DB_TO_LN_POWER) is the power ratio: ln(10) / 10.
    const float DB_TO_LN_POWER = 0.230258509516716f;
    // 10^-9.6.
    const float SILENCE_POWER_RATIO = 2.5118898627773945e-10f;
    // Hundredths of a dB.
    const float STREAM_VOLUME_FLOOR = -9600.f;
    const long STREAM_VOLUME_SILENT = -9999;
    // Above this, a target or rate means the configured ducking value.
    const float DUCKING_CONFIG_THRESHOLD = 100000000.0f;
    const unsigned MIN_MIXER_VOICES = 8;

    void ReleaseComponent(void* component);

    // Retail: 0x0042b7b0
    CClientSoundArch::CClientSoundArch()
        : m_NicknameID(0), m_File(nullptr), m_SmArchID(NO_SM_ARCH_ID), m_RangeMin(DEFAULT_RANGE_MIN),
          m_RangeMax(DEFAULT_RANGE_MAX), Flags(DEFAULT_FLAGS), m_Linked(nullptr), m_UnlinkedUseCount(0),
          m_UseCount(0), m_RefCount(1)
    {
        m_LOD[0] = 0;
        m_LOD[1] = 0;
        m_Nickname[0] = '\0';
    }

    // Retail: 0x0042bee0
    int CClientSoundArch::GetSmArchID()
    {
        if (GetLinked() == this)
            return m_SmArchID;
        if (m_Linked != nullptr)
            return m_Linked->GetSmArchID();
        return NO_SM_ARCH_ID;
    }

    // Retail: 0x0042adc0
    char const* CClientSoundArch::GetFileName()
    {
        return m_File;
    }

    // Retail: 0x0042add0
    SoundSourceType CClientSoundArch::GetSourceType()
    {
        return (SoundSourceType)((Flags & SOUND_ARCH_TYPE_MASK) >> SOUND_ARCH_TYPE_SHIFT);
    }

    // Retail: 0x0042b910
    int CClientSoundArch::GetUseCount()
    {
        if (GetLinked() == this)
            return (short)m_UseCount;
        if (m_Linked != nullptr)
            return m_Linked->GetUseCount();
        return (short)m_UnlinkedUseCount;
    }

    // Retail: 0x0042ade0
    int CClientSoundArch::GetAttenuation()
    {
        return (signed char)(Flags & SOUND_ARCH_ATTENUATION_MASK);
    }

    // Retail: 0x0042adf0
    float CClientSoundArch::GetRangeMin()
    {
        return m_RangeMin;
    }

    // Retail: 0x0042ae00
    float CClientSoundArch::GetRangeMax()
    {
        return m_RangeMax;
    }

    // Retail: 0x0042ae10
    bool CClientSoundArch::IsStreamer()
    {
        return (Flags & SOUND_ARCH_STREAMER) != 0;
    }

    // Retail: 0x0042ae20
    bool CClientSoundArch::Is2d()
    {
        return (Flags & SOUND_ARCH2D) != 0;
    }

    // "crv_pitch" = N gives a random whole number from -N to N, in percent.
    // Retail: 0x0042bf10
    float CClientSoundArch::GetRandomPitch()
    {
        if (GetLinked() != this)
        {
            if (m_Linked == nullptr)
                return 0.f;
            return m_Linked->GetRandomPitch();
        }
        if ((Flags & SOUND_ARCH_RANDOM_PITCH) == 0)
            return 0.f;
        int const pitchRange = (signed char)(Flags >> SOUND_ARCH_PITCH_RANGE_SHIFT);
        if (pitchRange <= 0)
            return 0.f;
        return (float)(rand() % (2 * pitchRange + 1) - pitchRange);
    }

    // Retail: 0x0042ae30
    bool CClientSoundArch::IsPitchBendable()
    {
        return (Flags & SOUND_ARCH_PITCH_BENDABLE) != 0;
    }

    // The volume change for the audio mode: in space the cockpit's sounds are silent, in HUD mode
    // the others are quieter.
    // Retail: 0x00429950
    float SourceModeDB(CSoundSource const* source, int mode)
    {
        if (mode == CLIENT_AUDIO_MODE_HUD && (source->Flags & SOURCE_COCKPIT) == 0)
            return GetClientCockpitAttenuation();
        if (mode == CLIENT_AUDIO_MODE_SPACE && (source->Flags & SOURCE_COCKPIT) != 0)
            return AUDIO_MODE_MUTE_DB;
        return 0.f;
    }

    // The options, the ducking and the audio mode. Interface sounds and SOUND_SOURCE_VOICE are not
    // ducked; interface sounds are silent in space.
    float SourceCategoryDB(CSoundSource const* source)
    {
        int const mode = GetClientAudioMode();
        float base = 0.0f;
        float modeDB = 0.0f;
        bool duck = false;
        switch (source->Type)
        {
        case SOUND_SOURCE_SFX:
            base = s_AudioSfxDB;
            modeDB = SourceModeDB(source, mode);
            duck = true;
            break;
        case SOUND_SOURCE_INTERFACE:
            if (mode == CLIENT_AUDIO_MODE_SPACE)
                modeDB = AUDIO_MODE_MUTE_DB;
            else
                base = s_AudioInterfaceDB;
            break;
        case SOUND_SOURCE_VOICE:
            base = s_AudioVoiceDB;
            break;
        case SOUND_SOURCE_MUSIC:
            base = s_AudioMusicDB;
            duck = true;
            break;
        case SOUND_SOURCE_AMBIENT:
            base = s_AudioAmbientDB;
            modeDB = SourceModeDB(source, mode);
            duck = true;
            break;
        case SOUND_SOURCE_VOICE_DUCKED:
            base = s_AudioVoiceDB;
            duck = true;
            break;
        default:
            break;
        }
        if (duck)
            base += s_DuckCurrentDB;
        return base + modeDB;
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
        int const remaining = m_RefCount;
        if (remaining == 0)
            delete this;
        return (unsigned long)remaining;
    }

    // Starts the source if it has not started.
    // Retail: 0x004298f0
    unsigned long DACOM_API CSoundSource::GetStartTick()
    {
        if ((Flags & SOURCE_TICK_LATCHED) == 0)
            MarkStarted();
        return (unsigned long)m_StartTick;
    }

    // Retail: 0x00429910
    bool DACOM_API CSoundSource::IsActive()
    {
        return m_Playing;
    }

    // Retail: 0x0053f330
    bool DACOM_API CSoundSource::Is3d()
    {
        return false;
    }

    bool DACOM_API CSoundSource::IsLooping()
    {
        return (Flags & SOURCE_LOOP) != 0;
    }

    // Retail: 0x00429940
    int DACOM_API CSoundSource::GetArchID()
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

        float const total = m_Arch->GetAttenuation() + m_AttenuationDB + SourceCategoryDB(this);
        *out = std::clamp(total, SILENCE_DB, 0.0f);
        return GR_OK;
    }

    // Only for an archetype that allows it.
    // Retail: 0x00429b80
    Genresult DACOM_API CSoundSource::GetPitch(float* out)
    {
        if (m_Arch != nullptr && m_Arch->IsPitchBendable() && !(m_Pitch == 0.f))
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
        if (attenuation < SILENCE_DB)
            attenuation = SILENCE_DB;
        else if (attenuation > 0.f)
            attenuation = 0.f;
        m_AttenuationDB = attenuation;
    }

    Genresult DACOM_API CSoundSource::GetPan(long* out)
    {
        *out = m_Pan >= -0x1p63f && m_Pan < 0x1p63f
            ? (long)(long long)m_Pan : 0;
        return GR_OK;
    }

    void __thiscall CSoundSource::SetPan(float newPan)
    {
        if (newPan < (float)DSBPAN_LEFT)
            m_Pan = (float)DSBPAN_LEFT;
        else if (newPan > (float)DSBPAN_RIGHT)
            m_Pan = (float)DSBPAN_RIGHT;
        else
            m_Pan = newPan;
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
        {
            const InstanceIndex instance = m_Source3DID;
            Transform const* const instXform =
                DALib::g_Engine->GetInstanceTransform(instance);
            Vector const local = m_Position;
            *out = TransformPoint(*instXform, local);
            return GR_OK;
        }
        *out = m_Position;
        return GR_OK;
    }

    // Retail: 0x00429ca0
    unsigned long __thiscall CSpatialSource::SetPosition(void* position)
    {
        Vector const* const worldPos = static_cast<Vector const*>(position);
        if (m_Source3DID != INVALID_INSTANCE_INDEX)
        {
            const InstanceIndex instance = m_Source3DID;
            Transform const* const instXform =
                DALib::g_Engine->GetInstanceTransform(instance);
            Vector const local = InverseTransformPoint(*instXform, *worldPos);
            m_Position.x = local.x;
            m_Position.y = local.y;
            m_Position.z = local.z;
            return 0;
        }
        m_Position.x = worldPos->x;
        m_Position.y = worldPos->y;
        m_Position.z = worldPos->z;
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
        float const scale = GetPerfOptionSlot(PERF_SLOT_SOUND_MAX_DIST_SCALE);
        *out = m_Arch->GetRangeMax() * scale;
        return GR_OK;
    }

    int Ftol(float value)
    {
        return (int)value;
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
        *inside = (unsigned long)Ftol(m_ConeInnerAngle);
        *outside = (unsigned long)Ftol(m_ConeOuterAngle);
        return GR_OK;
    }

    // In world space.
    // Retail: 0x00429f60
    Genresult DACOM_API CSpatialSource::GetConeOrientation(Vector* out)
    {
        if (!HasCone())
            return GR_NO_VALUE;
        if (m_Source3DID != INVALID_INSTANCE_INDEX)
        {
            const InstanceIndex instance = m_Source3DID;
            Matrix const* const orient =
                DALib::g_Engine->GetInstanceOrientation(instance);
            Vector const local = m_ConeDirection;
            *out = RotateVector(*orient, local);
            return GR_OK;
        }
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
        if (m_Source3DID != INVALID_INSTANCE_INDEX)
        {
            const InstanceIndex instance = m_Source3DID;
            CObject* const user = static_cast<CObject*>(DALib::g_Engine->GetInstanceUserData(instance));
            if (user == nullptr)
            {
                *out = {0.0f, 0.0f, 0.0f};
                return GR_OK;
            }
            Vector const velocity = user->GetVelocity();
            *out = velocity;
            return GR_OK;
        }
        *out = m_Velocity;
        return GR_OK;
    }

    // Retail: 0x00454190
    Genresult DACOM_API CSoundSource::GetEaxEnvironment(unsigned long* /*Out*/)
    {
        return GR_NO_VALUE;
    }

    // Retail: 0x00454190
    Genresult DACOM_API CSoundSource::GetSoundMode(unsigned long* /*Out*/)
    {
        return GR_NO_VALUE;
    }

    // Retail: 0x00454190
    Genresult DACOM_API CSoundSource::GetApplyMode(unsigned long* /*Out*/)
    {
        return GR_NO_VALUE;
    }

    // Retail: 0x00429dc0
    void __thiscall CSpatialSource::SetVelocity(const Vector* velocity)
    {
        m_Velocity.x = velocity->x;
        m_Velocity.y = velocity->y;
        m_Velocity.z = velocity->z;
    }

    // Only the position is used; the orientation comes from the instance.
    // Retail: 0x00429e70
    void __thiscall CSpatialSource::SetPose(int attachHandle, const Transform* pose)
    {
        m_Source3DID = attachHandle;
        m_Position.x = pose->translation.x;
        m_Position.y = pose->translation.y;
        m_Position.z = pose->translation.z;
    }

    // In percent.
    // Retail: 0x004299a0
    void __thiscall CSoundSource::SetPitch(float newPitch)
    {
        if (newPitch > PITCH_MAX)
            m_Pitch = PITCH_MAX;
        else if (newPitch < -PITCH_MAX)
            m_Pitch = -PITCH_MAX;
        else
            m_Pitch = newPitch;
    }

    // Retail: 0x0053f330
    bool __thiscall CSoundSource::AltStart(void* /*ArchArg*/)
    {
        return false;
    }

    // offset is in milliseconds. After the start, the start time is moved instead.
    void __thiscall CSoundSource::SetStartOffset(int offset)
    {
        if ((Flags & SOURCE_TICK_LATCHED) != 0)
        {
            unsigned const now = DALib::g_Sound->GetTickCountSlot();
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
        if ((Flags & SOURCE_TICK_LATCHED) != 0)
        {
            unsigned const now = DALib::g_Sound->GetTickCountSlot();
            m_StartTick = (int)((unsigned)m_StartTick +
                now - (unsigned)m_PauseTick);
        }
        DALib::g_Sound->PlayInstanceBuffer(this);
        m_PauseTick = 0;
    }

    // The flag is set first, because Release, Acquire and GetUseCount below call GetLinked.
    // Retail: 0x0042bf90
    void CClientSoundArch::ResolveLOD(int lod)
    {
        Flags |= SOUND_ARCH_LOD_RESOLVED;
        if (m_Linked == nullptr)
            m_Linked = this;

        CClientSoundArch* target = this;
        // optlist.ini can give a level outside the range; it uses the last one.
        int const lastLevel = (int)(sizeof(m_LOD) / sizeof(m_LOD[0]));
        if (lod > lastLevel)
            lod = lastLevel;
        if (lod > 0)
        {
            unsigned const lodID = this->m_LOD[lod - 1];
            if (lodID != 0 && lodID != m_NicknameID)
            {
                if (lodID == SOUND_NONE_ID)
                {
                    target = nullptr;
                }
                else
                {
                    IDString lodName;
                    lodName.ID = lodID;
                    target = static_cast<CClientSoundArch*>(LookupClientSoundArch(&lodName));
                    if (target == nullptr)
                    {
                        IDString archName;
                        archName.ID = m_NicknameID;
                        g_Fdump(FDUMP_ERROR,
                              "%s(%d) : *** ERROR: [Sound] %s. Specified 'lod%d = %s' not found."
                              "  Sound won't play.",
                              __FILE__, __LINE__, archName.GetLogString(), lod,
                              lodName.GetLogString());
                    }
                }
            }
        }

        if (target == m_Linked)
            return;

        // Move the uses from the old link to the new one.
        int const uses = GetUseCount();
        for (int index = 0; index < uses; ++index)
        {
            Release();
            if (target != nullptr)
                target->Acquire();
        }
        m_Linked = target;
    }

    // Retail: 0x0042bf70
    Archetype::ISound* CClientSoundArch::GetLinked()
    {
        if ((Flags & SOUND_ARCH_LOD_RESOLVED) == 0)
            ResolveLOD(s_SoundLOD);
        return m_Linked;
    }

    // In milliseconds, 0 without a wav. The pitch changes the length.
    // Retail: 0x00429730
    unsigned long __thiscall CSoundSource::GetDurationMs()
    {
        if (m_Arch == nullptr)
            return 0;
        int const archID = m_Arch->GetSmArchID();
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

        if (pitch < -PITCH_MAX)
            pitch = -PITCH_MAX;
        else if (pitch > PITCH_MAX)
            pitch = PITCH_MAX;
        return (unsigned long)(result / pow(2.0, (double)pitch * 0.01f));
    }

    // A looping or not yet started sound is not finished; one without a wav is.
    // Retail: 0x00429840
    bool __thiscall CSoundSource::IsFinished()
    {
        if ((Flags & SOURCE_LOOP) != 0)
            return false;
        if (m_Arch == nullptr || (DALib::g_Sound == nullptr && (Flags & SOURCE_PLAYED) != 0))
            return true;

        if ((Flags & SOURCE_STARTED) == 0)
            return false;
        if ((Flags & SOURCE_PLAYED) == 0)
            return false;
        if (m_Arch->GetSmArchID() == NO_SM_ARCH_ID)
            return true;

        unsigned const now = DALib::g_Sound->GetTickCountSlot();
        unsigned const duration = GetDurationMs();
        unsigned const end = (unsigned)m_StartTick + duration;
        return end < now;
    }

    // The offset in m_StartTick becomes a start time.
    // Retail: 0x004298b0
    unsigned long DACOM_API CSoundSource::MarkStarted()
    {
        if ((Flags & SOURCE_STARTED) != 0)
            return 0;
        if ((Flags & SOURCE_PLAYED) != 0 && (Flags & SOURCE_TICK_LATCHED) == 0)
        {
            unsigned const now = DALib::g_Sound->GetTickCountSlot();
            m_StartTick = (int)(now - (unsigned)m_StartTick);
            Flags = (unsigned char)(Flags | SOURCE_TICK_LATCHED);
        }
        Flags = (unsigned char)(Flags | SOURCE_STARTED);
        return 0;
    }

    // A source that is silent or out of range gets MIXER_NO_SCORE. With a position the score is the
    // level at the listener relative to the near end of the range, without one FLAT_SOURCE_SCORE.
    void __thiscall CSoundSource::ComputeMixerScore(const Vector* listener)
    {
        if (m_Arch != nullptr)
        {
            float const totalDB = m_Arch->GetAttenuation() + m_AttenuationDB + SourceCategoryDB(this);
            if (totalDB <= SILENCE_DB)
            {
                m_MixerScale = MIXER_NO_SCORE;
                return;
            }
        }

        if (Is3d() == 0)
        {
            m_MixerScale = m_AttenuationDB <= SILENCE_DB ? MIXER_NO_SCORE : FLAT_SOURCE_SCORE;
            return;
        }

        Vector pos;
        GetPosition(&pos);
        Vector const offset = *listener - pos;
        float const distSq = Dot(offset, offset);

        float maxRange;
        if (GetMaxDistance(&maxRange) == GR_OK && maxRange * maxRange < distSq)
        {
            m_MixerScale = MIXER_NO_SCORE;
            return;
        }

        float minRange;
        if (GetMinDistance(&minRange) != GR_OK)
            minRange = 1.f;
        float const guess = BitCast<float>(FAST_INV_SQRT_SEED - (BitCast<int>(distSq) >> 1));
        float const inverseDistance = (1.5f - guess * guess * distSq * 0.5f) * guess;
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
        float const totalDB = GetArch()->GetAttenuation() + m_AttenuationDB + SourceCategoryDB(this);
        float const hundredths = totalDB * 100.0f;
        long volume = 0;
        if (hundredths < STREAM_VOLUME_FLOOR)
            volume = STREAM_VOLUME_SILENT;
        else if (hundredths > 0.f)
            volume = 0;
        else
            volume = (long)hundredths;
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

    // The highest score first.
    struct MixerRanksBefore
    {
        // Retail: 0x0042a970
        bool operator()(CSoundSource const* a, CSoundSource const* b) const
        {
            return a != nullptr && b != nullptr && b->GetMixerScale() < a->GetMixerScale();
        }
    };

    // The list's reference is released last and can delete the source.
    void CSoundSource::StopLinked()
    {
        if ((Flags & SOURCE_PLAYED) != 0)
        {
            m_Arch->Release();
            if ((Flags & SOURCE_PLAYED) != 0)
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
        if (IsActive() == 0)
            return;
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
        this->m_Arch = linked;
        if (linked == nullptr)
            return false;
        Type = linked->GetSourceType();
        m_StartTick = extra;
        Flags = (unsigned char)(Flags & ~(SOURCE_STARTED | SOURCE_TICK_LATCHED));
        if ((Flags & SOURCE_PLAYED) != 0)
        {
            if (DALib::g_Sound == nullptr)
                return false;
            if (!this->m_Arch->Acquire())
                return false;
        }
        // The source is heard once TickClientSoundMixer gives it to ISoundManager.
        AddRef();
        s_PlayingSources.push_back(this);
        m_Playing = true;
        return true;
    }

    // Retail: 0x00429040
    CSoundSource::CSoundSource(bool useSoundManager)
        : Type(SOUND_SOURCE_SFX), m_PauseTick(0),
          Flags((unsigned char)(useSoundManager ? SOURCE_PLAYED : 0u)),
          m_Pitch(0.f), m_StartTick(0), m_Arch(nullptr), m_AttenuationDB(0.f), m_Pan(0.f), m_RefCount(1),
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

    // Sizes without a pool use malloc.
    // Retail: 0x00428f80
    void* SoundSourceAlloc(unsigned size)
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
    void SoundSourceFree(void* ptr, unsigned size)
    {
        if (size == sizeof(CSoundSource))
        {
            s_SourceHeap.Free(ptr);
            return;
        }
        if (size == sizeof(CStreamedSource))
        {
            s_StreamedHeap.Free(ptr);
            return;
        }
        if (size == sizeof(CSpatialSource))
        {
            s_Source3DHeap.Free(ptr);
            return;
        }
        free(ptr);
    }

    void CSoundSource::operator delete(void* block, size_t size)
    {
        SoundSourceFree(block, (unsigned)size);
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
        Archetype::ISound* const soundArch = static_cast<Archetype::ISound*>(archArg);
        if (DALib::g_Streamer == nullptr)
            return true;
        unsigned long const mode = IsLooping() ? STREAM_CREATE_LOOP : 0u;
        char const* const name = soundArch->GetFileName();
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
        if (IsActive() == 0)
            return;
        StopLinked();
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
        if (this == s_BackgroundMusic)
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
        if (this == s_BackgroundMusic)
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
        unsigned long const status = DALib::g_Streamer->QueryStatus(m_StreamHandle);
        if (status == STREAM_STATUS_FINISHED || status == STREAM_STATUS_INVALID)
            return true;
        return CSoundSource::IsFinished();
    }

    // Also ends a fade.
    // Retail: 0x0042a5d0
    void __thiscall CStreamedSource::SetAttenuation(float attenuation)
    {
        float value = attenuation;
        if (attenuation < SILENCE_DB)
            value = SILENCE_DB;
        else if (attenuation > 0.f)
            value = 0.f;
        m_AttenuationDB = value;
        m_FadeTargetDB = value;
        m_FadeTime = 0.f;
        ApplyVolume();
    }

    // Retail: 0x0042a620
    void __thiscall CStreamedSource::SetPan(float newPan)
    {
        float value = newPan;
        if (newPan < (float)DSBPAN_LEFT)
            value = (float)DSBPAN_LEFT;
        else if (newPan > (float)DSBPAN_RIGHT)
            value = (float)DSBPAN_RIGHT;
        m_Pan = value;
        if (m_StreamHandle == nullptr)
            return;
        long panOut = 0;
        GetPan(&panOut);
        if (panOut < DSBPAN_LEFT)
            panOut = DSBPAN_LEFT;
        else if (panOut > DSBPAN_RIGHT)
            panOut = DSBPAN_RIGHT;
        DALib::g_Streamer->SetPan(m_StreamHandle, panOut);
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
        Flags = (unsigned char)((Flags & ~SOURCE_LOOP) | (looping ? SOURCE_LOOP : 0u));
    }

    // Retail: 0x0042a0a0
    bool __thiscall CStreamedSource::IsFadedOut()
    {
        if (!m_FadeOut)
            return false;
        return m_AttenuationDB <= m_FadeTargetDB;
    }

    int OpenWavFileSystem(char const* relPath, IFileSystem* parentFs, void** outFs)
    {
        if (outFs != nullptr)
            *outFs = nullptr;
        // parentFs null means the DATA folder.
        IComponentFactory* const factory = parentFs != nullptr
            ? static_cast<IComponentFactory*>(parentFs)
            : static_cast<IComponentFactory*>(DALib::g_DataFileSystem);

        FileSystemDesc desc;
        desc.Init(relPath, "FileSystem");
        desc.Implementation = parentFs != nullptr ? "UTF" : "DOS";

        return factory->CreateInstance(&desc, outFs);
    }

    void ReleaseComponent(void* component)
    {
        if (component == nullptr)
            return;
        static_cast<IDAComponent*>(component)->Release();
    }

    // A use counts even if the wav cannot be created; without a link the sound succeeds silently.
    // Retail: 0x0042b840
    bool CClientSoundArch::Acquire()
    {
        if (GetLinked() == this)
        {
            if (m_SmArchID == NO_SM_ARCH_ID && DALib::g_Sound != nullptr)
                m_SmArchID = CreateSoundArchWav(this, nullptr);
            ++m_UseCount;
            return m_SmArchID != NO_SM_ARCH_ID;
        }
        if (m_Linked != nullptr)
            return m_Linked->Acquire();
        ++m_UnlinkedUseCount;
        return true;
    }

    // Returns the uses that remain.
    // Retail: 0x0042b8a0
    int CClientSoundArch::Release()
    {
        if (GetLinked() == this)
        {
            if (m_UseCount != 0)
                --m_UseCount;
            if ((short)m_UseCount <= 0 && m_SmArchID != NO_SM_ARCH_ID)
            {
                DALib::g_Sound->DestroyArchetype(m_SmArchID);
                m_SmArchID = NO_SM_ARCH_ID;
            }
            return (short)m_UseCount;
        }
        if (m_Linked != nullptr)
            return m_Linked->Release();
        if (m_UnlinkedUseCount != 0)
            --m_UnlinkedUseCount;
        return (short)m_UnlinkedUseCount;
    }

    // The file name moves from src, because it is allocated. Bits 30 and 31 of the flags stay.
    void CClientSoundArch::CopyFields(CClientSoundArch* src)
    {
        m_NicknameID = src->m_NicknameID;
        if (m_File != src->m_File)
        {
            if (m_File != nullptr)
                free(m_File);
            m_File = src->m_File;
            src->m_File = nullptr;
        }
        m_SmArchID = src->m_SmArchID;
        m_RangeMin = src->m_RangeMin;
        m_RangeMax = src->m_RangeMax;
        Flags = (src->Flags & 0x3fffffff) | (Flags & 0xc0000000);
        m_LOD[0] = src->m_LOD[0];
        m_LOD[1] = src->m_LOD[1];
        m_Linked = src->m_Linked;
        m_UnlinkedUseCount = src->m_UnlinkedUseCount;
        m_UseCount = src->m_UseCount;
        memcpy(m_Nickname, src->m_Nickname, sizeof(m_Nickname));
    }

    // With the same file and without force, the loaded wav stays. Otherwise the uses are released
    // and taken again, which loads the new wav.
    // Retail: 0x0042bc70
    bool CClientSoundArch::Redefine(CClientSoundArch* src, bool force)
    {
        char const* const thisFile = TextOrEmpty(m_File);
        char const* const srcFile = TextOrEmpty(src->m_File);
        if (!force && strcmp(thisFile, srcFile) == 0)
        {
            int const keepSmArchID = m_SmArchID;
            CopyFields(src);
            m_SmArchID = keepSmArchID;
            return true;
        }
        int const uses = GetUseCount();
        for (int index = 0; index < uses; ++index)
            Release();
        CopyFields(src);
        for (int index = 0; index < uses; ++index)
            Acquire();
        return true;
    }

    // Add arch to the registry, or redefine the archetype of the same nickname. Two nicknames with
    // the same id are an error (null). The registered archetype takes over the file name.
    // Retail: 0x0042aef0
    CClientSoundArch* CClientSoundArch::Register(CClientSoundArch* arch, bool force)
    {
        IDString id;
        id.ID = arch->m_NicknameID;
        if (!id.IsEmpty())
        {
            std::map<unsigned, CClientSoundArch*>::iterator found = s_SoundArchs.find(id.ID);
            if (found != s_SoundArchs.end())
            {
                CClientSoundArch* const existing = found->second;
                IDString existingID;
                existingID.ID = existing->m_NicknameID;
                if (_stricmp(existingID.GetString(), id.GetString()) != 0)
                {
                    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Sound nickname collision (%s) and (%s)\n",
                          __FILE__, __LINE__, existingID.GetLogString(), id.GetLogString());
                    return nullptr;
                }
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Redefining sound '%s'.\n", __FILE__, __LINE__, id.GetLogString());
                existing->Redefine(arch, force);
                return existing;
            }
        }
        CClientSoundArch* const copy = new CClientSoundArch(*arch);
        std::pair<std::map<unsigned, CClientSoundArch*>::iterator, bool> inserted =
            s_SoundArchs.insert(std::pair<unsigned const, CClientSoundArch*>(id.ID, copy));
        if (!inserted.second)
        {
            copy->m_File = nullptr;
            delete copy;
            return inserted.first->second;
        }
        arch->m_File = nullptr;
        return copy;
    }

    bool CClientSoundArch::ParseType(char const* value)
    {
        static const char* const TYPES[] = {"normal", "interface", "voice", "music", "ambience"};
        static const SoundSourceType TYPE_IDS[] = {
            SOUND_SOURCE_SFX, SOUND_SOURCE_INTERFACE, SOUND_SOURCE_VOICE,
            SOUND_SOURCE_MUSIC, SOUND_SOURCE_AMBIENT
        };
        for (int index = 0; index < (int)(sizeof(TYPES) / sizeof(TYPES[0])); ++index)
        {
            if (_stricmp(value, TYPES[index]) == 0)
            {
                Flags = (((unsigned)TYPE_IDS[index] << SOUND_ARCH_TYPE_SHIFT) ^ Flags) &
                        SOUND_ARCH_TYPE_MASK ^ Flags;
                return true;
            }
        }
        return false;
    }

    // Any key but nickname. False for an unknown key.
    // Retail: 0x0042b940
    bool CClientSoundArch::ParseValue(INIReader& reader)
    {
        if (reader.IsValue("file"))
        {
            char const* path = reader.GetValueString();
            if (m_File != nullptr)
                free(m_File);
            m_File = path != nullptr ? _strdup(path) : nullptr;
            return true;
        }
        if (reader.IsValue("attenuation"))
        {
            int const atten = (int)reader.GetValueFloat(0);
            Flags = (Flags & ~SOUND_ARCH_ATTENUATION_MASK) |
                    ((unsigned)atten & SOUND_ARCH_ATTENUATION_MASK);
            return true;
        }
        if (reader.IsValue("range"))
        {
            m_RangeMin = reader.GetValueFloat(0);
            if (reader.IsValueEmpty(1))
                m_RangeMax = m_RangeMin * RANGE_MAX_FACTOR;
            else
                m_RangeMax = reader.GetValueFloat(1);
            return true;
        }
        if (reader.IsValue("persistent"))
        {
            char const* value = reader.GetValueString();
            if (_stricmp("space", value) == 0)
                Flags = (Flags & ~(SOUND_ARCH_PERSIST_GAMEFLOW | 0xc00000)) |
                        SOUND_ARCH_PERSIST_SPACE;
            else if (_stricmp("gameflow", value) == 0)
                Flags = (Flags & ~(SOUND_ARCH_PERSIST_SPACE | 0xc00000)) |
                        SOUND_ARCH_PERSIST_GAMEFLOW;
            else
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: unknown 'persistent' value %s.\n",
                      __FILE__, __LINE__, value);
            return true;
        }
        if (reader.IsValue("type"))
        {
            char const* value = reader.GetValueString();
            if (!ParseType(value))
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: unknown 'type' value %s.\n",
                      __FILE__, __LINE__, value);
            }
            return true;
        }
        if (reader.IsValue("streamer"))
        {
            unsigned const bit = reader.GetValueBool(0) ? 1u : 0u;
            Flags = (bit << SOUND_ARCH_STREAMER_SHIFT) ^ (Flags & ~SOUND_ARCH_STREAMER);
            return true;
        }
        if (reader.IsValue("is_2d"))
        {
            unsigned const bit = reader.GetValueBool(0) ? 1u : 0u;
            Flags = (bit << SOUND_ARCH2D_SHIFT) ^ (Flags & ~SOUND_ARCH2D);
            return true;
        }
        if (reader.IsValue("pitch_bendable"))
        {
            unsigned const bit = reader.GetValueBool(0) ? 1u : 0u;
            Flags = (bit << SOUND_ARCH_PITCH_BENDABLE_SHIFT) ^ (Flags & ~SOUND_ARCH_PITCH_BENDABLE);
            return true;
        }
        if (reader.IsValue("crv_pitch"))
        {
            Flags = Flags | SOUND_ARCH_PITCH_BENDABLE | SOUND_ARCH_RANDOM_PITCH;
            float const pitch = reader.GetValueFloat(0);
            unsigned char const pitchByte = (unsigned char)(int)pitch;
            Flags = (Flags & ~SOUND_ARCH_PITCH_RANGE_MASK) |
                    ((unsigned)pitchByte << SOUND_ARCH_PITCH_RANGE_SHIFT);
            return true;
        }
        // "lod1" sets both levels, "lod2" only the second.
        int lodIndex = 0;
        if (reader.IsValue("lod1"))
            lodIndex = 0;
        else if (reader.IsValue("lod2"))
            lodIndex = 1;
        else
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: unknown [Sound] parameter %s.\n",
                  __FILE__, __LINE__,
                  reader.GetNamePtr());
            return false;
        }
        unsigned const lodID = CreateID(reader.GetValueString());
        for (int fill = lodIndex; fill < 2; ++fill)
            m_LOD[fill] = lodID;
        return true;
    }

    // The caller owns the reference.
    bool BindSource(CStreamedSource* source, ISoundSource** outSource)
    {
        if (source == nullptr)
            return false;
        *outSource = source;
        source->AddRef();
        return true;
    }

    // The sound that is already in the slot keeps playing; another one fades out while the new one
    // fades in. A negative fade means music_fade_time.
    bool WriteBackgroundSource(CStreamedSource** slot, unsigned nicknameID,
                               unsigned flags, float fade, SoundSourceType sourceType)
    {
        IDString id;
        id.ID = nicknameID;

        float const silenceFloat = GetClientCrossFadeSilence();
        float fadeTime = GetClientMusicFadeTime();
        if (fade >= 0.f)
            fadeTime = fade;

        if (*slot != nullptr)
        {
            if (!id.IsEmpty())
            {
                Archetype::ISound* const current = LookupClientSoundArch(&id);
                if ((*slot)->GetArch() == current)
                    return true;
            }
            (*slot)->BeginFadeOut(silenceFloat, fadeTime);
            (*slot)->Release();
            *slot = nullptr;
        }
        if (id.IsEmpty())
            return false;

        SoundPlayKey playKey = {};
        playKey.Flags = SOUND_KEY_STREAMER | (flags & SOUND_KEY_LOOP);
        playKey.AttenuationDB = silenceFloat;

        ISoundSource* handle = nullptr;
        Archetype::ISound* const arch = LookupClientSoundArch(&id);
        if (!PlayClientSoundArch(arch, &playKey, &handle, false))
            return false;
        CStreamedSource* const source =
            static_cast<CStreamedSource*>(handle);
        *slot = source;
        source->Type = sourceType;
        source->SetFade(0.f, fadeTime);
        return true;
    }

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

    // The sound of all thrusters of a ship: outside at their mean position or, for the player's own
    // ship in the first-person camera, inside without a position.
    struct CThrusterSoundSource : CSoundSource
    {
        // Retail: 0x0052f3d0
        bool DACOM_API Is3d() override { return m_Exterior; }
        // Retail: 0x0052f3e0
        Genresult DACOM_API GetPosition(Vector* out) override
        {
            *out = m_ThrusterPosition;
            return GR_OK;
        }
        // Retail: 0x0052f430
        Genresult DACOM_API GetConeAngles(unsigned long* inside, unsigned long* outside) override
        {
            *inside = (unsigned long)Ftol(ThrusterEquipConsts::g_InsideConeAngle);
            *outside = (unsigned long)Ftol(ThrusterEquipConsts::g_OutsideConeAngle);
            return GR_OK;
        }
        // Retail: 0x0052f460
        Genresult DACOM_API GetConeOrientation(Vector* out) override
        {
            Transform const& xform = m_Ship->GetTransform();
            out->x = xform.rotation.e[0][2];
            out->y = xform.rotation.e[1][2];
            out->z = xform.rotation.e[2][2];
            return GR_OK;
        }
        // Retail: 0x0052f4b0
        Genresult DACOM_API GetConeOutsideVolume(float* out) override
        {
            *out = ThrusterEquipConsts::g_OutsideConeAttenuation;
            return GR_OK;
        }
        // Retail: 0x0052f400
        Genresult DACOM_API GetVelocity(Vector* out) override
        {
            Vector const velocity = m_Ship->GetVelocity();
            *out = velocity;
            return GR_OK;
        }
        // Retail: 0x0052f0a0
        ~CThrusterSoundSource() override
        {
            if (m_ExteriorArch != nullptr)
                m_ExteriorArch->Release();
            if (m_InteriorArch != nullptr)
                m_InteriorArch->Release();
        }

        // Create sets the archetypes.
        explicit CThrusterSoundSource(CClientEquippedObj* ship)
            : CSoundSource(true), m_Ship(ship), m_Exterior(true),
              m_InteriorArch(nullptr), m_ExteriorArch(nullptr)
        {
            m_ThrusterPosition = {0.0f, 0.0f, 0.0f};
        }

        // The other archetype when the wanted one is missing.
        Archetype::ISound* CurrentArch() const;
        // The next Tick starts the interior sound.
        void SwitchToInterior();
        static ISoundSource* Create(CClientEquippedObj* ship);
        void Tick();

    private:
        CClientEquippedObj* m_Ship;
        Vector m_ThrusterPosition;
        bool m_Exterior;                 // false: inside
        Archetype::ISound* m_InteriorArch; // only for this client's own ship
        Archetype::ISound* m_ExteriorArch;
    };

    Archetype::ISound* ThrusterLookupArch(IDString const& name)
    {
        return LookupClientSoundArch(&name);
    }

    Archetype::ISound* CThrusterSoundSource::CurrentArch() const
    {
        if (m_Exterior)
            return m_ExteriorArch != nullptr ? m_ExteriorArch : m_InteriorArch;
        return m_InteriorArch != nullptr ? m_InteriorArch : m_ExteriorArch;
    }

    void CThrusterSoundSource::SwitchToInterior()
    {
        Archetype::ISound* const interior = m_InteriorArch;
        m_Exterior = false;
        if (interior == nullptr)
        {
            m_InteriorArch = ThrusterLookupArch(ThrusterEquipConsts::g_InteriorSoundName);
            // Without an interior sound, CurrentArch keeps the exterior one.
            if (m_InteriorArch != nullptr)
                m_InteriorArch->Acquire();
        }
        Stop();
    }
} // namespace

// Retail: 0x0052efb0
ISoundSource* CThrusterSoundSource::Create(CClientEquippedObj* ship)
{
    void* const block = SoundSourceAlloc(sizeof(CThrusterSoundSource));
    if (block == nullptr)
        return nullptr;

    CThrusterSoundSource* const self = new (block) CThrusterSoundSource(ship);

    self->m_ExteriorArch = ThrusterLookupArch(ThrusterEquipConsts::g_ExteriorSoundName);
    if (self->m_ExteriorArch != nullptr)
        self->m_ExteriorArch->Acquire();

    // An object that is not a CSimple counts as this client's.
    CObject* const obj = ship->GetObject();
    unsigned const owner =
        (obj != nullptr && IsObjectClass(obj, CObject::CLASS_SIMPLE))
            ? static_cast<CSimple const*>(obj)->GetOwnerPlayer()
            : GetPlayerConnectionID();
    if (owner == GetPlayerConnectionID())
    {
        self->m_InteriorArch = ThrusterLookupArch(ThrusterEquipConsts::g_InteriorSoundName);
        if (self->m_InteriorArch != nullptr)
            self->m_InteriorArch->Acquire();
    }

    self->Flags = (unsigned char)(self->Flags | SOURCE_LOOP);
    return self;
}

ISoundSource* CreateClientThrusterSound(CClientEquippedObj* ship)
{
    return CThrusterSoundSource::Create(ship);
}

// A change of the view stops the sound; the next call starts the other one.
// Retail: 0x0052f110
void CThrusterSoundSource::Tick()
{
    if (CurrentArch() == nullptr)
        return;

    Vector positionSum = {0.0f, 0.0f, 0.0f};
    float sumThrust = 0.0f;
    int count = 0;
    for (CClientEquip* const wrapper : m_Ship->EquipFX)
    {
        CEquip* const equip = wrapper->GetEquip();
        if (equip->GetType() != EQUIP_TYPE_THRUSTER)
            continue;
        if (!equip->IsFunctioning())
            continue;
        CEThruster* const thruster = static_cast<CEThruster*>(equip);
        if (!thruster->CouldThrust())
            continue;
        Vector where;
        equip->GetConnectionPosition(&where, nullptr);
        ++count;
        positionSum += where;
        sumThrust += thruster->GetThrust();
    }

    if (count == 0 || sumThrust <= 0.0f)
    {
        if (IsActive() != 0)
            Stop();
        return;
    }

    m_ThrusterPosition = positionSum * (1.0f / count);

    if (IsActive() == 0)
        Start(CurrentArch(), 0);

    // The volume rises with the thrust between g_MinVolumeForce and g_MaxVolumeForce.
    float const rampLength = ThrusterEquipConsts::g_MaxVolumeForce - ThrusterEquipConsts::g_MinVolumeForce;
    float level;
    if (sumThrust < ThrusterEquipConsts::g_MinVolumeForce)
        level = 0.0f;
    else if (sumThrust > ThrusterEquipConsts::g_MaxVolumeForce)
        level = 1.0f;
    else
        level = (sumThrust - ThrusterEquipConsts::g_MinVolumeForce) / rampLength;
    SetAttenuation(10.0f * log10f(level * 0.8f + 0.2f));

    if (m_Ship->GetID() == GetPlayerCharacterID() && IsFirstPersonCameraCurrent())
    {
        if (!m_Exterior)
            return;
        SwitchToInterior();
        return;
    }

    if (!m_Exterior)
    {
        m_Exterior = true;
        Stop();
    }
}

void TickClientThrusterSound(ISoundSource* sound, float /*Dt*/)
{
    static_cast<CThrusterSoundSource*>(sound)->Tick();
}

// Retail: 0x0042b030
int LoadClientSoundArchINI(char const* fullPath, bool force)
{
    size_t const oldCount = s_SoundArchs.size();

    INIReader reader;
    if (reader.Open(fullPath, false))
    {
        while (reader.ReadHeader())
        {
            if (!reader.IsHeader("Sound"))
                continue;

            CClientSoundArch scratch;
            scratch.ResetRange();
            while (reader.ReadValue())
            {
                if (reader.IsValue("nickname"))
                {
                    char const* const nick = reader.GetValueString();
                    scratch.SetNickname(nick);
                }
                else
                {
                    scratch.ParseValue(reader);
                }
            }

            IDString id;
            id.ID = scratch.GetID();
            if (id.IsEmpty())
            {
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: Sound has no nickname.  Skipping. Filename(%s) "
                      "IniFile(%s).",
                      __FILE__, __LINE__, TextOrEmpty(scratch.GetFile()),
                      fullPath);
            }
            else
            {
                int const atten = (signed char)(scratch.Flags & SOUND_ARCH_ATTENUATION_MASK);
                int const clamped = std::clamp(atten, (int)SILENCE_DB, 0);
                if (clamped != atten)
                {
                    g_Fdump(FDUMP_WARNING,
                          "%s(%d) : *** WARNING: sound \"%s\" has attenuation out of valid range "
                          "(0, -96)\n",
                          __FILE__, __LINE__, TextOrEmpty(scratch.GetFile()));
                }
                scratch.Flags = (scratch.Flags & ~SOUND_ARCH_ATTENUATION_MASK) |
                                ((unsigned)clamped & SOUND_ARCH_ATTENUATION_MASK);

                if (scratch.GetStoredRangeMin() < 0.0f)
                {
                    scratch.ResetRange();
                }
                else if (!(scratch.GetStoredRangeMin() < scratch.GetStoredRangeMax()) &&
                         !_isnan(scratch.GetStoredRangeMin()) && !_isnan(scratch.GetStoredRangeMax()))
                {
                    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Sound archetype '%s' has invalid range.\n",
                          __FILE__, __LINE__, id.GetLogString());
                }
                CClientSoundArch::Register(&scratch, force);
            }
            // Null when the registered archetype took it over.
            if (scratch.GetFile() != nullptr)
                free(scratch.GetFile());
        }
    }

    return (int)(s_SoundArchs.size() - oldCount);
}

// Retail: 0x0042ae40
Archetype::ISound* LookupClientSoundArch(IDString const* id)
{
    if (!id->IsEmpty())
    {
        std::map<unsigned, CClientSoundArch*>::iterator found = s_SoundArchs.find(id->ID);
        if (found != s_SoundArchs.end())
            return static_cast<Archetype::ISound*>(found->second);
    }
    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: unknown Sound archetype '%s'", __FILE__, __LINE__,
          id->GetLogString());
    return nullptr;
}

// Retail: 0x0042acb0
void PreloadClientSoundArchesByCategory(unsigned mask)
{
    for (std::pair<unsigned const, CClientSoundArch*> const& entry : s_SoundArchs)
    {
        CClientSoundArch* const arch = entry.second;
        if ((((arch->Flags >> SOUND_ARCH_PERSIST_SHIFT) & mask) & SOUND_ARCH_PERSIST_FIELD) == 0)
            continue;
        if (arch->GetSmArchID() == NO_SM_ARCH_ID)
            arch->Acquire();
    }
}

// Retail: 0x0042ad30
void UnloadClientSoundArchesByCategory(unsigned mask)
{
    // An archetype that the preload did load has a wav now and keeps its use.
    for (std::pair<unsigned const, CClientSoundArch*> const& entry : s_SoundArchs)
    {
        CClientSoundArch* const arch = entry.second;
        if ((((arch->Flags >> SOUND_ARCH_PERSIST_SHIFT) & mask) & SOUND_ARCH_PERSIST_FIELD) == 0)
            continue;
        if (arch->GetSmArchID() == NO_SM_ARCH_ID)
            arch->Release();
    }
}

// Retail: 0x0042b4d0
void ShutdownClientSoundArch()
{
    for (std::pair<unsigned const, CClientSoundArch*> const& entry : s_SoundArchs)
    {
        CClientSoundArch* const arch = entry.second;
        while (arch->Release() != 0)
        {
        }
    }
    for (std::pair<unsigned const, CClientSoundArch*> const& entry : s_SoundArchs)
    {
        free(entry.second->GetFile());
        delete entry.second;
    }
    s_SoundArchs.clear();
}

bool AcquireClientSoundArch(Archetype::ISound* arch)
{
    if (arch == nullptr)
        return false;
    return arch->Acquire();
}

unsigned char ReleaseClientSoundArch(Archetype::ISound* arch)
{
    if (arch == nullptr)
        return 0;
    return (unsigned char)arch->Release();
}

// Retail: 0x00427a10
bool PreloadClientSoundArch(IDString const* id)
{
    if (id->IsEmpty())
        return false;
    Archetype::ISound* const arch = LookupClientSoundArch(id);
    if (arch == nullptr)
        return false;
    return AcquireClientSoundArch(arch);
}

// Retail: 0x00427a40
void UnloadClientSoundArch(IDString const* id)
{
    if (id->IsEmpty())
        return;
    Archetype::ISound* const arch = LookupClientSoundArch(id);
    if (arch == nullptr)
        return;
    ReleaseClientSoundArch(arch);
}

// Retail: 0x00503420
ISoundSource* CreateClientSoundSource3D()
{
    void* const block = SoundSourceAlloc(sizeof(CSpatialSource));
    if (block == nullptr)
        return nullptr;
    return static_cast<ISoundSource*>(new (block) CSpatialSource());
}

// Retail: 0x00513460
ISoundSource* CreateClientSoundSource()
{
    void* const block = SoundSourceAlloc(sizeof(CSoundSource));
    if (block == nullptr)
        return nullptr;
    return static_cast<ISoundSource*>(new (block) CSoundSource(true));
}

ISoundSource* CreateClientEquipSoundEmitter(Archetype::ISound* arch)
{
    void* const block = SoundSourceAlloc(sizeof(CEquipSoundEmitter));
    if (block == nullptr)
        return nullptr;
    CEquipSoundEmitter* const emitter = new (block) CEquipSoundEmitter(arch);
    return emitter;
}

Archetype::ISound* GetClientEquipSoundEmitterArch(ISoundSource* emitter)
{
    return static_cast<CEquipSoundEmitter*>(emitter)->GetEmitterArch();
}

// A streamed sound has no position.
// Retail: 0x00428680
bool PlayClientSoundArch(Archetype::ISound* arch, SoundPlayKey const* playKey,
                         ISoundSource** outHandle, bool altStart)
{
    Archetype::ISound* const soundArch = arch;
    if (soundArch == nullptr)
        return false;

    CSoundSource* source = nullptr;
    if (soundArch->IsStreamer() || (playKey != nullptr && (playKey->Flags & SOUND_KEY_STREAMER) != 0))
    {
        void* const block = s_StreamedHeap.Malloc();
        if (block == nullptr)
            return false;
        source = new (block) CStreamedSource();
    }
    else if (playKey != nullptr && (playKey->Flags & SOUND_KEY_SPATIAL) != 0)
    {
        void* const block = s_Source3DHeap.Malloc();
        if (block == nullptr)
            return false;
        source = new (block) CSpatialSource();
    }
    else
    {
        void* const block = s_SourceHeap.Malloc();
        if (block == nullptr)
            return false;
        source = new (block) CSoundSource(true);
    }

    // SetPosition only reads the position.
    if (playKey != nullptr)
    {
        if ((playKey->Flags & SOUND_KEY_COCKPIT) != 0)
            source->Flags |= SOURCE_COCKPIT;
        if ((playKey->Flags & SOUND_KEY_LOOP) != 0)
            source->Flags |= SOURCE_LOOP;
        source->SetAttenuationDBBits(playKey->AttenuationDB);
        source->SetPosition(const_cast<Vector*>(&playKey->Position));
    }
    source->StorePitch(soundArch->GetRandomPitch());

    int const extra = playKey != nullptr ? (int)playKey->Offset : 0;
    bool ok = false;
    if (!altStart)
        ok = source->Start(soundArch, extra);
    else
        ok = source->AltStart(soundArch);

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
bool PlayClientSoundArchIfIdle(Archetype::ISound* arch, SoundPlayKey const* playKey,
                               ISoundSource** outHandle)
{
    int count = 0;
    for (CSoundSource* const source : s_PlayingSources)
    {
        if (source->GetArch() == arch)
            ++count;
    }
    if (count != 0)
        return false;
    return PlayClientSoundArch(arch, playKey, outHandle, false);
}

// Retail: 0x00428640
void PlayOrRewindClientSoundArch(Archetype::ISound* arch, SoundPlayKey const* playKey, ISoundSource** outHandle)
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
void StopClientSoundArch(Archetype::ISound* arch)
{
    // Stop removes the source from the list.
    for (std::list<CSoundSource*>::iterator it = s_PlayingSources.begin(); it != s_PlayingSources.end();)
    {
        CSoundSource* const source = *it;
        ++it;
        if (source->GetArch() == arch)
            source->Stop();
    }
}

// Retail: 0x00428000
int CountClientSoundArchSources(Archetype::ISound* arch)
{
    int count = 0;
    for (CSoundSource* const source : s_PlayingSources)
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
        if (source->IsPaused() != 0)
            source->Resume();
    }
}

// Retail: 0x00428ba0
bool BindClientBackgroundMusic(ISoundSource** outSource)
{
    return BindSource(s_BackgroundMusic, outSource);
}

bool IsClientBackgroundMusicPlaying()
{
    return s_BackgroundMusic != nullptr && s_BackgroundMusic->HasStream() &&
           !s_BackgroundMusic->IsPaused();
}

// Retail: 0x00428bc0
bool BindClientBackgroundAmbient(ISoundSource** outSource)
{
    return BindSource(s_BackgroundAmbient, outSource);
}

// Retail: 0x004288e0
bool SetClientBackgroundMusic(unsigned nicknameID, unsigned flags, float fade)
{
    return WriteBackgroundSource(&s_BackgroundMusic, nicknameID, flags, fade, SOUND_SOURCE_MUSIC);
}

// Retail: 0x00428a40
bool SetClientBackgroundAmbient(unsigned nicknameID, unsigned flags, float fade)
{
    return WriteBackgroundSource(&s_BackgroundAmbient, nicknameID, flags, fade, SOUND_SOURCE_AMBIENT);
}

namespace
{
    // Values above DUCKING_CONFIG_THRESHOLD mean the ducking level and time of the audio mode.
    void FadeBackgroundSource(CStreamedSource* source, float targetDB, float rate)
    {
        if (source == nullptr)
            return;
        float downBy = 0.f;
        float downTime = 0.f;
        GetClientDuckingConfig(&downBy, &downTime, nullptr);
        float target = targetDB;
        if (targetDB > DUCKING_CONFIG_THRESHOLD)
            target = downBy;
        if (rate > DUCKING_CONFIG_THRESHOLD)
        {
            source->SetFadeTime(downTime);
            source->SetFadeTargetDB(target);
            return;
        }
        float current = 0.f;
        source->GetAttenuation(&current);
        source->SetFade(target, fabsf((target - current) / rate));
    }
} // namespace

// Retail: 0x00428c50
void FadeClientBackgroundMusic(float targetDB, float rate)
{
    FadeBackgroundSource(s_BackgroundMusic, targetDB, rate);
}

// Retail: 0x00428d00
void FadeClientBackgroundAmbient(float targetDB, float rate)
{
    FadeBackgroundSource(s_BackgroundAmbient, targetDB, rate);
}

// Retail: 0x00428db0
void PushClientSoundDucking()
{
    // Always the values for space, whatever the audio mode.
    if (s_DuckRefCount == 0)
    {
        s_DuckTimer = GetClientSpaceflightDuckDownTime();
        s_DuckTargetDB = GetClientSpaceflightDuckDownBy();
    }
    ++s_DuckRefCount;
}

// Retail: 0x00428de0
void PopClientSoundDucking()
{
    --s_DuckRefCount;
    if (s_DuckRefCount == 0)
    {
        s_DuckTargetDB = 0.f;
        s_DuckTimer = GetClientSpaceflightDuckUpTime();
    }
}

// Retail: 0x00428430
void StopAllClientSoundsExceptArch(Archetype::ISound* keepArch)
{
    if (s_BackgroundMusic != nullptr)
    {
        s_BackgroundMusic->Stop();
        s_BackgroundMusic->Release();
        s_BackgroundMusic = nullptr;
    }
    if (s_BackgroundAmbient != nullptr)
    {
        s_BackgroundAmbient->Stop();
        s_BackgroundAmbient->Release();
        s_BackgroundAmbient = nullptr;
    }
    // Stop removes the source from the list.
    for (std::list<CSoundSource*>::iterator it = s_PlayingSources.begin(); it != s_PlayingSources.end();)
    {
        CSoundSource* const source = *it;
        ++it;
        if (source->GetArch() != keepArch)
            source->Stop();
    }
    if (DALib::g_Sound != nullptr)
        DALib::g_Sound->MixerTick(nullptr);
    s_DuckTargetDB = 0.f;
    s_DuckCurrentDB = 0.f;
    s_DuckRefCount = 0;
    s_DuckTimer = NO_FADE_TIME;
}

// Retail: 0x004284f0
void StopAllClientSounds()
{
    StopAllClientSoundsExceptArch(nullptr);
    if (s_AliveSoundSourceCount != 0)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: sound reference count leaks detected: %d sounds",
              __FILE__, __LINE__, s_AliveSoundSourceCount);
    }
    s_SourceHeap.Shrink();
    s_Source3DHeap.Shrink();
    s_StreamedHeap.Shrink();
}

// Retail: 0x0040f130
ICamera* GetClientSoundListenerObject()
{
    return s_SoundListenerObject;
}

// Retail: 0x0040f140
void SetClientSoundListenerObject(ICamera* cameraOrNull)
{
    s_SoundListenerObject = cameraOrNull;
}

namespace
{
    void UpdateDuckingFade(float deltaSeconds)
    {
        ClientSoundFadeDB(s_DuckCurrentDB, s_DuckTargetDB, deltaSeconds, &s_DuckTimer, &s_DuckCurrentDB);
    }

    // Without a camera the listener stays where it is. The velocity comes from
    // s_SoundListenerObject.
    void UpdateMixerListener(ICamera* camera)
    {
        ISoundManager* const sound = DALib::g_Sound;
        if (camera != nullptr)
        {
            ICamera* const cam = camera;
            const Vector* const pos = cam->GetPosition();
            s_MixerListener = *pos;
            if (sound != nullptr)
            {
                sound->SetOrientationFromMatrix(cam->GetOrientation());
                sound->SetListenerPosition(&s_MixerListener);
                ICamera* const velSrc = s_SoundListenerObject;
                if (velSrc != nullptr)
                {
                    Vector vel = {};
                    velSrc->GetVelocity(&vel);
                    sound->SetListenerVelocity(&vel);
                }
            }
        }
        else if (sound != nullptr)
        {
            sound->GetListenerPosition(&s_MixerListener);
        }
    }

    // max_submitted_sounds, between MIN_MIXER_VOICES and MIXER_MAX_ENTRIES.
    unsigned MixerVoiceBudget()
    {
        unsigned maxVoices = MIXER_MAX_ENTRIES;
        if (GetGameOption(GAME_OPT_AUDIO_GROUP) != 0)
        {
            unsigned const submitted = (unsigned)GetMaxSubmittedSounds();
            if (submitted >= MIXER_MAX_ENTRIES)
                maxVoices = MIXER_MAX_ENTRIES;
            else if ((int)submitted < (int)MIN_MIXER_VOICES)
                maxVoices = MIN_MIXER_VOICES;
            else
                maxVoices = submitted;
        }
        return maxVoices;
    }

    // The newest sources first. A source that is not heard or finds the table full starts silently.
    void RankAudibleSources(float deltaSeconds)
    {
        for (std::list<CSoundSource*>::reverse_iterator it = s_PlayingSources.rbegin();
             it != s_PlayingSources.rend(); ++it)
        {
            CSoundSource* const source = *it;
            if (source->IsPaused() != 0)
                continue;
            if (source->Update(&s_MixerListener, deltaSeconds) == 0)
                continue;
            unsigned char const flags = source->Flags;
            if ((flags & SOURCE_PLAYED) == 0)
                continue;
            if (!(source->GetMixerScale() == MIXER_NO_SCORE) && s_MixerRankedCount < MIXER_MAX_ENTRIES)
            {
                s_MixerRanked[s_MixerRankedCount] = source;
                ++s_MixerRankedCount;
            }
            else if ((flags & SOURCE_STARTED) == 0)
            {
                source->MarkStarted();
            }
        }
    }

    // Give the sources with the highest scores to ISoundManager.
    void SubmitRankedSources(unsigned maxVoices)
    {
        if (DALib::g_Sound == nullptr)
            return;
        Vc6Sort::Sort(s_MixerRanked, s_MixerRanked + s_MixerRankedCount, MixerRanksBefore());
        if (s_MixerRankedCount > maxVoices)
            s_MixerRankedCount = maxVoices;
        for (unsigned index = 0; index < s_MixerRankedCount; ++index)
        {
            CSoundSource* const source = s_MixerRanked[index];
            if ((source->Flags & SOURCE_STARTED) == 0)
                source->MarkStarted();
        }
        DALib::g_Sound->ReplaceAttachedList(reinterpret_cast<void**>(s_MixerRanked),
                                            s_MixerRankedCount);
        DALib::g_Sound->MixerTick(nullptr);
    }

    void StopFinishedSources()
    {
        // Stop removes the source from the list.
        for (std::list<CSoundSource*>::iterator it = s_PlayingSources.begin();
             it != s_PlayingSources.end();)
        {
            CSoundSource* const source = *it;
            ++it;
            if (source->IsPaused() == 0 && source->IsFinished() != 0)
                source->Stop();
        }
    }
} // namespace

// Retail: 0x00428040
void TickClientSoundMixer(ICamera* camera, float deltaSeconds)
{
    s_MixerRankedCount = 0;

    UpdateDuckingFade(deltaSeconds);
    UpdateMixerListener(camera);
    unsigned const maxVoices = MixerVoiceBudget();
    RankAudibleSources(deltaSeconds);
    SubmitRankedSources(maxVoices);
    StopFinishedSources();
}

// Retail: 0x0042b5e0
int CreateSoundArchWav(Archetype::ISound* arch, IFileSystem* parentFs)
{
    if (DALib::g_Sound == nullptr || DALib::g_DataFileSystem == nullptr)
        return NO_SM_ARCH_ID;

    char const* const relPath = arch->GetFileName();

    // The wav is opened as a file system of its own, which can lie inside the .utf of a voice
    // profile.
    void* childFs = nullptr;
    int smID = NO_SM_ARCH_ID;
    if (OpenWavFileSystem(relPath, parentFs, &childFs) != 0)
    {
        // The warning below follows as well.
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Sound filename \"%s\" not found.\n",
              __FILE__, __LINE__, relPath);
    }
    else
    {
        // The option USE_3D_SOUNDS.
        bool const no3DSounds = GetPerfOptionSlot(PERF_SLOT_USE3D_SOUNDS) < 1.f;
        bool const is2d = arch->Is2d();
        unsigned flags = (is2d || no3DSounds) ? (SOUND_ARCH_MUTE3D_AT_MAX_DISTANCE | SOUND_ARCH_PAN)
                                              : (SOUND_ARCH_MUTE3D_AT_MAX_DISTANCE | SOUND_ARCH3D);
        bool const pitchBendOn = GetGameOption(GAME_OPT_AUDIO_GROUP) != 0 &&
                                  GetGameOption(GAME_OPT_PITCH_BEND_SOUNDS) != 0;
        bool const bendable = arch->IsPitchBendable();
        if (bendable && pitchBendOn)
            flags |= SOUND_ARCH_FREQUENCY;
        smID = DALib::g_Sound->CreateArchetypeFromWav(static_cast<IDAComponent*>(childFs), flags);
    }

    if (smID == NO_SM_ARCH_ID)
    {
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: Failed to create archetype for sound filename \"%s\"\n",
              __FILE__, __LINE__, relPath);
    }

    ReleaseComponent(childFs);
    return smID;
}

void DestroyClientSoundWav(int smArchID)
{
    DALib::g_Sound->DestroyArchetype(smArchID);
}

namespace
{
    // About 2^-9.6; LinearToOptionDB gives SILENCE_DB there.
    const float SILENCE_LINEAR_RATIO = 0.0012886f;

    float LinearToOptionDB(float linear)
    {
        if (linear <= SILENCE_LINEAR_RATIO)
            return SILENCE_DB;
        return 10.0f * log2f(linear);
    }
} // namespace

// Retail: 0x00428e00
void SetClientAudioMusicVolume(float linear)
{
    s_AudioMusicDB = LinearToOptionDB(linear);
}

// Retail: 0x00428e30
void SetClientAudioAmbientVolume(float linear)
{
    s_AudioAmbientDB = LinearToOptionDB(linear);
}

// Retail: 0x00428e60
void SetClientAudioSfxVolume(float linear)
{
    s_AudioSfxDB = LinearToOptionDB(linear);
}

// Retail: 0x00428e90
void SetClientAudioInterfaceVolume(float linear)
{
    s_AudioInterfaceDB = LinearToOptionDB(linear);
}

// Retail: 0x00428ec0
void SetClientAudioVoiceVolume(float linear)
{
    s_AudioVoiceDB = LinearToOptionDB(linear);
}

Archetype::ISound* GetClientSoundSourceArch(ISoundSource* source)
{
    return static_cast<CSoundSource*>(source)->GetArch();
}

Archetype::ISound* GetClientSoundArchLinked(Archetype::ISound* arch)
{
    return arch->GetLinked();
}

float GetClientSoundArchRandomPitch(Archetype::ISound* arch)
{
    return arch->GetRandomPitch();
}

unsigned GetClientSoundArchID(Archetype::ISound* arch)
{
    return arch->GetID();
}

// Retail: 0x0042ac30
void SetClientSoundLOD(int lod)
{
    if (lod == s_SoundLOD)
        return;
    s_SoundLOD = lod;
    for (std::pair<unsigned const, CClientSoundArch*> const& entry : s_SoundArchs)
        entry.second->ResolveLOD(s_SoundLOD);
}

// Retail: 0x00429ea0
void SetClientSoundSourceCone(ISoundSource* sourcePtr, float innerAngle, float outerAngle)
{
    CSpatialSource* const source =
        static_cast<CSpatialSource*>(sourcePtr);
    source->SetConeAngles(innerAngle, outerAngle);
}

// Retail: 0x00429f10
void SetClientSoundSourceConeOutsideVolume(ISoundSource* sourcePtr, float volume)
{
    CSpatialSource* const source =
        static_cast<CSpatialSource*>(sourcePtr);
    source->SetConeOutsideVolume(volume);
}

void SetClientSoundSourceType(ISoundSource* sourcePtr, SoundSourceType type)
{
    static_cast<CSoundSource*>(sourcePtr)->Type = type;
}

// The power changes linearly. A negative *remaining means no fade.
// Retail: 0x00427940
bool ClientSoundFadeDB(float fromDB, float toDB, float dt, float* remaining, float* outDB)
{
    if (*remaining < 0.0f)
        return false;

    *remaining -= dt;
    // Also when the time is NaN, from a fade of 0 dB at the rate 0 (FadeBackgroundSource).
    if (!(*remaining > 0.0f))
    {
        *remaining = NO_FADE_TIME;
        *outDB = toDB;
        return true;
    }

    // Double, because the powers of the two ends can be nine orders of magnitude apart.
    double const from = exp(fromDB * DB_TO_LN_POWER);
    double const to = exp(toDB * DB_TO_LN_POWER);
    double const power = from + (to - from) * (dt / (*remaining + dt));
    *outDB = power > SILENCE_POWER_RATIO ? (float)(10.0 * log10(power)) : SILENCE_DB;
    return true;
}
