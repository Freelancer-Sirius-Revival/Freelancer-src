// The client's sound engine: the [Sound] archetype table, the heap of live sound sources, the
// per-frame mixer with its ducking fades, and the engine-thruster sound.
//
// The declarations and their descriptions are in ClientSoundArch.h; the archetype interface is
// in ISound.h and the audio settings it reads are in SoundConfig.h.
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

#include <cstdint>
#include <float.h>
#include <math.h>
#include <stddef.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <io.h>
#include <map>
#include <new>
#include <utility>
#include <windows.h>
#include <wrl/client.h>

// Types and helpers local to this file.
namespace
{
    static const float DEFAULT_RANGE_MIN = 50.f;
    static const float DEFAULT_RANGE_MAX = 300.f;
    static const unsigned DEFAULT_FLAGS = 0x10000000;
    // A range key with one value: the far end is this many times the near end.
    static const float RANGE_MAX_FACTOR = 30.f;
    // The fade time of a source or ducking fade that is not running.
    static const float NO_FADE_TIME = -1.f;
    // The cone angle of a source without a cone, in degrees.
    static const float FULL_CONE_DEGREES = 360.f;

    // CClientSoundArch::Flags. The low word holds the attenuation byte (dB, signed) and the
    // random pitch range byte; bits 16..19 the source type (SoundSourceType), 20 / 21 the
    // "persistent" key (space / gameflow).
    enum SoundArchFlag : unsigned
    {
        SOUND_ARCH_ATTENUATION_MASK = 0xff,      // attenuation, dB (signed byte)
        SOUND_ARCH_PITCH_RANGE_MASK = 0xff00,    // random pitch range (signed byte)
        SOUND_ARCH_TYPE_MASK = 0xf0000,          // SoundSourceType
        SOUND_ARCH_PERSIST_SPACE = 0x100000,     // persistent = space
        SOUND_ARCH_PERSIST_GAMEFLOW = 0x200000,  // persistent = gameflow
        SOUND_ARCH_PITCH_BENDABLE = 0x1000000,   // IsPitchBendable, ini key pitch_bendable
        SOUND_ARCH_RANDOM_PITCH = 0x2000000,     // GetRandomPitch answers a pitch, set by crv_pitch
        SOUND_ARCH_STREAMER = 0x4000000,        // IsStreamer, ini key streamer
        SOUND_ARCH2D = 0x8000000,              // Is2d, ini key is_2d
        SOUND_ARCH_LOD_RESOLVED = 0x20000000     // ResolveLOD has run
    };
    static const unsigned SOUND_ARCH_PITCH_RANGE_SHIFT = 8;
    static const unsigned SOUND_ARCH_PITCH_BENDABLE_SHIFT = 24;
    static const unsigned SOUND_ARCH_STREAMER_SHIFT = 26;
    static const unsigned SOUND_ARCH2D_SHIFT = 27;
    static const unsigned SOUND_ARCH_TYPE_SHIFT = 16;
    static const unsigned SOUND_ARCH_PERSIST_SHIFT = 20;
    // The persistence field the category walks test, after the shift.
    static const unsigned SOUND_ARCH_PERSIST_FIELD = 0xf;

    // A [Sound] archetype. GetSmArchID, Acquire, Release, GetUseCount and GetRandomPitch ask
    // GetLinked for the lod link and, when it is another archetype, hand the call on to that
    // archetype.
    struct CClientSoundArch : Archetype::ISound
    {
        CClientSoundArch();

        int GetSmArchID() override;
        char const* GetFileName() override;
        unsigned GetSourceType() override;
        unsigned char Acquire() override;
        int Release() override;
        int GetUseCount() override;
        int GetAttenuation() override;
        float GetRangeMin() override;
        float GetRangeMax() override;
        unsigned char IsStreamer() override;
        unsigned char Is2d() override;
        float GetRandomPitch() override;
        Archetype::ISound* GetLinked() override;
        unsigned char IsPitchBendable() override;
        // Retail: 0x004b5010
        int GetPriority() override { return 0; }
        unsigned GetID() override { return m_NicknameID; }

        void ResolveLOD(int lod);
        bool Redefine(CClientSoundArch* src, bool force);
        bool ParseValue(INIReader& reader);
        static CClientSoundArch* Register(CClientSoundArch* arch, bool force);

        char* GetFile() const { return m_File; }
        // The stored range ends (the non-virtual reads of m_RangeMin / m_RangeMax).
        float GetStoredRangeMin() const { return m_RangeMin; }
        float GetStoredRangeMax() const { return m_RangeMax; }

        // Both range ends SOUND_NO_RANGE, the far end first.
        void ResetRange()
        {
            m_RangeMax = SOUND_NO_RANGE;
            m_RangeMin = SOUND_NO_RANGE;
        }

        // The nickname's id and the text kept beside it (truncated to 63 characters).
        void SetNickname(char const* nick)
        {
            m_NicknameID = CreateNicknameID(nick);
            strncpy(m_Nickname, nick, sizeof(m_Nickname) - 1);
            m_Nickname[sizeof(m_Nickname) - 1] = '\0';
        }

    private:
        // The field copy of both arms of Redefine.
        void CopyFields(CClientSoundArch* src);
        // The `type =` table walk of ParseValue.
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
        unsigned short m_UnlinkedUseCount; // uses counted while the lod link resolves to NONE
        unsigned short m_UseCount;
        unsigned m_RefCount;
        char m_Nickname[64];
    };

    struct CSoundSource;

    // One node of the playing-source list: {next, prev, value}. A playing source keeps its own
    // node, which is how IsActive answers and how Stop unlinks in O(1).
    struct PlayingSourceNode
    {
        PlayingSourceNode* Next;
        PlayingSourceNode* Prev;
        CSoundSource* Value;
    };

    // Every started source, in a circular doubly linked list around a head node.
    struct PlayingSourceList
    {
        // Walks the nodes from the head's next on; operator* is the node's source. A walk whose
        // body can stop the current source steps past its node before the call.
        class Iterator
        {
        public:
            explicit Iterator(PlayingSourceNode* node) : m_Node(node) {}

            CSoundSource* operator*() const { return m_Node->Value; }
            Iterator& operator++()
            {
                m_Node = m_Node->Next;
                return *this;
            }
            Iterator& operator--()
            {
                m_Node = m_Node->Prev;
                return *this;
            }
            bool operator!=(Iterator other) const { return m_Node != other.m_Node; }

        private:
            PlayingSourceNode* m_Node;
        };

        PlayingSourceList();
        ~PlayingSourceList();

        // The first node (the head's next) and the head itself; each call reads the head.
        Iterator begin() const { return Iterator(m_Head->Next); }
        Iterator end() const { return Iterator(m_Head); }

        PlayingSourceNode* PushBack(CSoundSource* source);
        void Erase(PlayingSourceNode* node);

    private:
        PlayingSourceNode* m_Head;
        unsigned m_Size;
    };

    // CSoundSource::Flags.
    enum SoundSourceFlag : unsigned char
    {
        SOURCE_LOOP = 0x01,
        SOURCE_COCKPIT = 0x02,       // belongs to the cockpit / interior mix
        SOURCE_PLAYED = 0x04,        // played holds an archetype reference for DALib::g_Sound
        SOURCE_STARTED = 0x08,
        SOURCE_TICK_LATCHED = 0x10    // m_StartTick holds a tick count, not an offset
    };

    // A sound source: one playing instance of an archetype. CStreamedSource and CSpatialSource
    // derive from it below. Its size matters: it picks the Heap pool the block comes from and
    // goes back to (SoundSourceAlloc / SoundSourceFree).
    struct CSoundSource : ISoundSource
    {
        // oldFlags is the flag byte the allocation already held: its top three bits are kept,
        // and the pools do not clear memory.
        CSoundSource(unsigned char useSoundManager, unsigned char oldFlags);

        // The ISoundSource interface, src/include/SoundManager/SoundManager.h.
        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override;
        unsigned long DACOM_API Release() override;

        unsigned long DACOM_API MarkStarted() override;
        unsigned long DACOM_API GetStartTick() override;
        unsigned char DACOM_API IsActive() override;
        unsigned char DACOM_API Is3d() override;
        unsigned char DACOM_API IsLooping() override;
        int DACOM_API GetArchID() override;
        Genresult DACOM_API GetAttenuation(float* out) override;
        Genresult DACOM_API GetPitch(float* out) override;
        Genresult DACOM_API GetPan(long* out) override;
        // GetPosition and the cone and velocity getters are the 3D block: plain and streamed
        // sources answer them as unsupported. CSpatialSource overrides all five below.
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

        unsigned char __thiscall Start(void* arch, int extra) override;
        unsigned char __thiscall AltStart(void* arch) override;
        void __thiscall Stop() override;
        void __thiscall SetStartOffset(int offset) override;

        void __thiscall Pause() override;
        void __thiscall Resume() override;
        unsigned long __thiscall IsPaused() override { return m_PauseTick != 0 ? 1u : 0u; }
        unsigned char __thiscall IsFinished() override;
        unsigned long __thiscall GetDurationMs() override;
        void __thiscall ComputeMixerScore(const Vector* listener) override;
        void __thiscall SetAttenuation(float attenuation) override;
        void __thiscall SetPan(float newPan) override;
        void __thiscall SetLooping(unsigned char looping) override
        {
            Flags = (unsigned char)((Flags & ~SOURCE_LOOP) | (looping & 1u));
        }
        // SetPosition, SetVelocity and SetPose do nothing here; only CSpatialSource has
        // bodies.
        unsigned long __thiscall SetPosition(void* /*position*/) override { return 0; }
        void __thiscall SetVelocity(const Vector* /*Velocity*/) override {}
        void __thiscall SetPose(int /*AttachHandle*/, const Transform* /*Transform*/) override {}
        void __thiscall SetPitch(float newPitch) override;
        // Not attached.
        // Retail: 0x00450870
        int __thiscall GetAttachHandle() override { return INVALID_INSTANCE_INDEX; }

        // Retail: 0x0044fd00
        unsigned char __thiscall IsFadedOut() override { return 0; }
        // A source that still plays is stopped, then the live count drops by one.
        ~CSoundSource() override;
        // ComputeMixerScore with the listener, then the negation of IsFinished. The time step
        // is not read.
        // Retail: 0x00429690
        unsigned char __thiscall Update(const Vector* listener, float /*DeltaSeconds*/) override
        {
            ComputeMixerScore(listener);
            return IsFinished() == 0 ? 1u : 0u;
        }

        // The stop path once the source is known to be playing, shared by Stop, the
        // destructor and CStreamedSource::Stop.
        void StopLinked();

        // The block goes back to the pool of its class's size, any other size to free(),
        // matching SoundSourceAlloc.
        static void operator delete(void* block, size_t size);

        // m_Pitch without SetPitch's clamp.
        void StorePitch(float value) { m_Pitch = value; }
        Archetype::ISound* GetArch() const { return m_Arch; }
        // The play key's attenuation copied as bits.
        void SetAttenuationDBBits(float const& bits) { BitCopy(m_AttenuationDB, bits); }
        float GetMixerScale() const { return m_MixerScale; }

        int Type;                     // SoundSourceType, the mixer's volume category

    protected:
        int m_PauseTick;                // 0 = running; Pause stores the tick, Resume clears it
    public:
        unsigned char Flags;          // SoundSourceFlag bits

    private:
        float m_Pitch;
        int m_StartTick;
        Archetype::ISound* m_Arch;      // a CClientSoundArch or CVoiceMsg, used only through Archetype::ISound

    protected:
        float m_AttenuationDB;          // the per-source dB (the play key's, SetAttenuation)
        float m_Pan;

    private:
        int m_RefCount;
        float m_MixerScale;             // the mixer score ComputeMixerScore writes
        PlayingSourceNode* m_ListNode; // this source's node in s_PlayingSources, null when idle
    };

    // The archetype registry, ordered by nickname id. Each archetype is on the heap. Entries are
    // only ever removed at shutdown, so the addresses are stable, and the in-order walks see
    // ascending-id order.
    std::map<unsigned, CClientSoundArch*> s_SoundArchs;

    // --- Sound.cpp: the source family ---

    // Every started source, in start order (Start pushes at the back). Declared before the
    // three pools so it is built first.
    PlayingSourceList s_PlayingSources;

    // Live CSoundSource count (constructor up, destructor down; StopAllClientSounds warns if
    // not 0).
    int s_AliveSoundSourceCount = 0;

    // The object the mixer reads the listener velocity from (GetVelocity).
    ICamera* s_SoundListenerObject = nullptr;

    // A stream handle of IStreamer2::CreateStream counts only when it is neither 0 nor
    // STREAM_HANDLE_NOT_FOUND.
    bool IsStreamHandle(void* handle)
    {
        return handle != nullptr && handle != reinterpret_cast<void*>(STREAM_HANDLE_NOT_FOUND);
    }

    // A source that plays through IStreamer2 instead of a DALib::g_Sound buffer.
    struct CStreamedSource : CSoundSource
    {
        explicit CStreamedSource(unsigned char oldFlags);

        unsigned char __thiscall Start(void* arch, int extra) override;
        unsigned char __thiscall AltStart(void* arch) override;
        void __thiscall Stop() override;
        void __thiscall SetStartOffset(int offset) override;
        void __thiscall Pause() override;
        void __thiscall Resume() override;
        unsigned char __thiscall IsFinished() override;
        void __thiscall SetAttenuation(float attenuation) override;
        void __thiscall SetPan(float newPan) override;
        void __thiscall SetLooping(unsigned char looping) override;
        unsigned char __thiscall IsFadedOut() override;
        unsigned char __thiscall Update(const Vector* listener, float deltaSeconds) override;

        // The stream's volume from the dB terms.
        void ApplyVolume();
        // Start arch on the open stream at offset.
        unsigned char Restart(Archetype::ISound* arch, int offset);

        void SetFadeTargetDB(float value) { m_FadeTargetDB = value; }
        void SetFadeTime(float value) { m_FadeTime = value; }
        // A fade to targetDB over time seconds.
        void SetFade(float targetDB, float time)
        {
            m_FadeTargetDB = targetDB;
            m_FadeTime = time;
        }
        // The background slot lets go of the source: a fade to targetDB over time seconds,
        // marked as fading out.
        void BeginFadeOut(float targetDB, float time)
        {
            m_FadeTargetDB = targetDB;
            m_FadeTime = time;
            m_FadeOut = 1;
        }
        // The source has its stream (it has not stopped playing).
        bool HasStream() const { return IsStreamHandle(m_StreamHandle); }

    private:
        void* m_StreamHandle;     // IStreamer2 handle (0 / -1 = none)
        float m_FadeTargetDB;     // the dB the fade runs to
        float m_FadeTime;         // seconds left of the fade, NO_FADE_TIME = no fade
        unsigned char m_FadeOut; // set when the background slot let go of this source
    };

    // The background music and ambience. WriteBackgroundSource stores its play handle here.
    CStreamedSource* s_BackgroundMusic = nullptr;
    CStreamedSource* s_BackgroundAmbient = nullptr;

    // A positioned source; it may be attached to an engine instance.
    struct CSpatialSource : CSoundSource
    {
        explicit CSpatialSource(unsigned char oldFlags);

        unsigned char DACOM_API Is3d() override { return 1; }

        // The 3D getters CSoundSource answers as unsupported.
        Genresult DACOM_API GetPosition(Vector* out) override;
        Genresult DACOM_API GetConeAngles(unsigned long* inside,
                                          unsigned long* outside) override;
        Genresult DACOM_API GetConeOrientation(Vector* out) override;
        Genresult DACOM_API GetConeOutsideVolume(float* out) override;
        Genresult DACOM_API GetVelocity(Vector* out) override;
        // The world position setter (see the body).
        unsigned long __thiscall SetPosition(void* position) override;
        void __thiscall SetVelocity(const Vector* velocity) override;
        void __thiscall SetPose(int attachHandle, const Transform* pose) override;
        // Retail: 0x00428810
        int __thiscall GetAttachHandle() override { return m_Source3DID; }

        // Advance the local position only for an attached source before scoring it.
        // Retail: 0x0042a020
        unsigned char __thiscall Update(const Vector* listener, float deltaSeconds) override
        {
            if (m_Source3DID != INVALID_INSTANCE_INDEX)
            {
                // Only the Z product is rounded to float before adding the old position.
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

        // The cone gate the cone getters open with.
        bool HasCone() const;

        void SetConeAngles(float innerAngle, float outerAngle)
        {
            m_ConeInnerAngle = innerAngle;
            m_ConeOuterAngle = outerAngle;
        }
        void SetConeOutsideVolume(float volume) { m_ConeOutsideVolume = volume; }

    private:
        Vector m_Position;       // local to the attached instance, otherwise world space
        Vector m_ConeDirection;
        Vector m_Velocity;
        float m_ConeInnerAngle;
        float m_ConeOuterAngle;
        float m_ConeOutsideVolume;
        int m_Source3DID;    // attached engine instance, INVALID_INSTANCE_INDEX = free
    };

    // The three Heap pools of the sources, one per class size. SoundSourceAlloc /
    // SoundSourceFree pick by size; StopAllClientSounds shrinks all three.
    Heap s_SourceHeap(sizeof(CSoundSource), -1);
    Heap s_Source3DHeap(sizeof(CSpatialSource), -1);
    Heap s_StreamedHeap(sizeof(CStreamedSource), -1);

    // --- Sound.cpp globals ---

    // Master volume per source category, in dB. They start at 0 dB (unity), and only the
    // audio_* user options write them.
    float s_AudioVoiceDB = 0.f;     // audio_voice
    float s_AudioInterfaceDB = 0.f; // audio_interface
    float s_AudioSfxDB = 0.f;       // audio_sfx
    float s_AudioAmbientDB = 0.f;   // audio_ambient
    float s_AudioMusicDB = 0.f;     // audio_music

    // The current sound level of detail, written by the `sound_level_of_detail` option
    // (SetClientSoundLOD). 0 = "no lod", the start value.
    int s_SoundLOD = 0;
    // CreateID("NONE"): a lod slot naming NONE resolves to no archetype. Set at load time; only
    // ResolveLOD reads it.
    unsigned const SOUND_NONE_ID = CreateID("NONE");

    // TickClientSoundMixer's state.
    float s_DuckTargetDB = 0.f;
    float s_DuckCurrentDB = 0.f;
    int s_DuckRefCount = 0;
    float s_DuckTimer = NO_FADE_TIME;
    Vector s_MixerListener = {0.f, 0.f, 0.f};
    static const unsigned MIXER_MAX_ENTRIES = 0x80;
    CSoundSource* s_MixerRanked[MIXER_MAX_ENTRIES] = {};
    unsigned s_MixerRankedCount = 0;

    // The "no value" answer of the ISoundSource getters.
    static const Genresult GR_NO_VALUE = (Genresult)0xfffffff9;
    // The mixer score of a source that is not ranked.
    static const float MIXER_NO_SCORE = FLT_MAX;
    // The audio-mode term that mutes a source.
    static const float AUDIO_MODE_MUTE_DB = -1e10f;
    // The mixer score of a source without a position.
    static const float FLAT_SOURCE_SCORE = 100.f;
    // SetPitch's limits, in percent.
    static const float PITCH_MAX = 100.f;
    // The sign bit of a float.
    static const unsigned FLOAT_SIGN_BIT = 0x80000000;
    // exp(dB * DB_TO_LN_POWER) is the power ratio of a dB value: ln(10) / 10 as a float.
    static const float DB_TO_LN_POWER = 0.230258509516716f;
    // 10^-9.6 as a float: the power ratio at SILENCE_DB.
    static const float SILENCE_POWER_RATIO = 2.5118898627773945e-10f;
    // IStreamer2::SetVolume takes hundredths of a dB: at or below the floor the stream is
    // silent.
    static const float STREAM_VOLUME_FLOOR = -9600.f;
    static const long STREAM_VOLUME_SILENT = -9999;
    // A ducking fade target or rate above this means the ducking config's value.
    static const double DUCKING_CONFIG_THRESHOLD = 100000000.0;
    // The fewest voices max_submitted_sounds can ask for.
    static const unsigned MIN_MIXER_VOICES = 8;

    void ReleaseComponent(void* component);

    // The field defaults of a fresh archetype.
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
    unsigned CClientSoundArch::GetSourceType()
    {
        return (Flags & SOUND_ARCH_TYPE_MASK) >> SOUND_ARCH_TYPE_SHIFT;
    }

    // The own count when GetLinked is this, the link's count when linked, else the signed
    // m_UnlinkedUseCount.
    // Retail: 0x0042b910
    int CClientSoundArch::GetUseCount()
    {
        if (GetLinked() == this)
            return (short)m_UseCount;
        if (m_Linked != nullptr)
            return m_Linked->GetUseCount();
        return (short)m_UnlinkedUseCount;
    }

    // A signed byte.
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
    unsigned char CClientSoundArch::IsStreamer()
    {
        return (unsigned char)((Flags & SOUND_ARCH_STREAMER) != 0);
    }

    // Retail: 0x0042ae20
    unsigned char CClientSoundArch::Is2d()
    {
        return (unsigned char)((Flags & SOUND_ARCH2D) != 0);
    }

    // A random pitch offset: with SOUND_ARCH_RANDOM_PITCH set and a positive pitch byte
    // (Flags >> 8) of N, rand() % (2N+1) - N. Lod-linked archetypes delegate to the linked
    // archetype.
    // Retail: 0x0042bf10
    float CClientSoundArch::GetRandomPitch()
    {
        // The pitch byte is signed, and so is the modulo.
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
    unsigned char CClientSoundArch::IsPitchBendable()
    {
        return (unsigned char)((Flags & SOUND_ARCH_PITCH_BENDABLE) != 0);
    }

    // Extra attenuation from the current audio mode. SOURCE_COCKPIT marks a source of the
    // cockpit/interior mix.
    // Retail: 0x00429950
    float SourceModeDB(CSoundSource const* source, int mode)
    {
        if (mode == CLIENT_AUDIO_MODE_HUD && (source->Flags & SOURCE_COCKPIT) == 0)
            return GetClientCockpitAttenuation();
        if (mode == CLIENT_AUDIO_MODE_SPACE && (source->Flags & SOURCE_COCKPIT) != 0)
            return AUDIO_MODE_MUTE_DB;
        return 0.f;
    }

    // The category terms of a source's dB, shared by GetAttenuation and ApplyVolume. Type picks
    // the audio_* master volume; sfx / music / ambient / ducked voice add the ducking offset
    // s_DuckCurrentDB at x87 precision (double here), interface and plain voice do not. The
    // audio-mode term is 0, the cockpit attenuation or -1e10: HUD mode without SOURCE_COCKPIT /
    // space mode with it for sfx and ambient; space mode alone for interface, where it also
    // drops the master volume. Types past SOUND_SOURCE_VOICE_DUCKED contribute nothing.
    void SourceCategoryDB(CSoundSource const* source, double* outBase, double* outMode)
    {
        int const mode = GetClientAudioMode();
        double base = 0.0;
        double modeDB = 0.0;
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
            base = base + (double)s_DuckCurrentDB;
        *outBase = base;
        *outMode = modeDB;
    }

    // The low dword of MSVCRT ftol's 64-bit truncation: a value outside the int64 range (NaN
    // included) is the integer indefinite 0x8000000000000000, whose low dword is 0.
    long FtolLow32(double value)
    {
        if (value >= -9223372036854775808.0 && value < 9223372036854775808.0)
            return (long)(long long)value;
        return 0;
    }

    // A source answers no interface query and writes nothing to the out pointer.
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

    // No floor; at exactly zero the source is deleted. The destructor of a still-playing source
    // releases the list's reference once more and so takes the count below zero; there is no
    // second destroy.
    // Retail: 0x00429c70
    unsigned long DACOM_API CSoundSource::Release()
    {
        --m_RefCount;
        int const remaining = m_RefCount;
        if (remaining == 0)
            delete this;
        return (unsigned long)remaining;
    }

    // MarkStarted, then the tick the sound started on (ISoundManager::OneShotAlreadyExpired
    // reads it).
    // Retail: 0x004298f0
    unsigned long DACOM_API CSoundSource::GetStartTick()
    {
        if ((Flags & SOURCE_TICK_LATCHED) == 0)
            MarkStarted();
        return (unsigned long)m_StartTick;
    }

    // The source has a node in s_PlayingSources.
    // Retail: 0x00429910
    unsigned char DACOM_API CSoundSource::IsActive()
    {
        return m_ListNode != nullptr ? 1u : 0u;
    }

    // Plain and streamed sources are not 3D; CSpatialSource overrides it.
    // Retail: 0x0053f330
    unsigned char DACOM_API CSoundSource::Is3d()
    {
        return 0;
    }

    unsigned char DACOM_API CSoundSource::IsLooping()
    {
        return (unsigned char)(Flags & SOURCE_LOOP);
    }

    // The archetype's GetSmArchID.
    // Retail: 0x00429940
    int DACOM_API CSoundSource::GetArchID()
    {
        return m_Arch->GetSmArchID();
    }

    // The volume DALib::g_Sound applies to the instance, in dB. No archetype: *out = 0 and
    // GR_NO_VALUE. Summed on the x87; only "greater" clamps to 0.0 and only "less" to -96, so
    // NaN passes.
    // Retail: 0x004299e0
    Genresult DACOM_API CSoundSource::GetAttenuation(float* out)
    {
        if (m_Arch == nullptr)
        {
            *out = 0.f;
            return GR_NO_VALUE;
        }

        double const archAndSource = (double)m_Arch->GetAttenuation() +
                                     (double)m_AttenuationDB;
        double base = 0.0;
        double modeDB = 0.0;
        SourceCategoryDB(this, &base, &modeDB);

        double const total = archAndSource + (base + modeDB);
        if (total > 0.0)
            *out = 0.f;
        else if (total < (double)SILENCE_DB)
            *out = SILENCE_DB;
        else
            *out = (float)total;
        return GR_OK;
    }

    // The random pitch latched at play time, but only for archetypes that declared themselves
    // pitch-bendable. Only an exact 0.0 is rejected (a NaN pitch is handed out).
    // Retail: 0x00429b80
    Genresult DACOM_API CSoundSource::GetPitch(float* out)
    {
        if (m_Arch != nullptr && m_Arch->IsPitchBendable() != 0 && !(m_Pitch == 0.f))
        {
            *out = m_Pitch;
            return GR_OK;
        }
        *out = 0.f;
        return GR_NO_VALUE;
    }

    // Clamped to -96.0 .. 0.0; NaN passes.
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
        // ftol's low dword of the 64-bit truncation; an invalid conversion has a zero low dword.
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

    // Unsupported in plain and streamed sources, like the cone and velocity getters below. The
    // mixer guards all five with Is3d(), so a flat source is never asked.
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

    // The 3D math engine, acquired on first use; the CSpatialSource getters share it.
    CI3DMathEngine* s_SoundMathEngine = nullptr;

    CI3DMathEngine* AcquireSoundMathEngine()
    {
        return MathEngineCached(s_SoundMathEngine);
    }

    // Only attached sources need a transform to world space.
    // Retail: 0x00429d30
    Genresult DACOM_API CSpatialSource::GetPosition(Vector* out)
    {
        if (m_Source3DID != INVALID_INSTANCE_INDEX)
        {
            const InstanceIndex instance = m_Source3DID;
            Transform const* const instXform =
                DALib::g_Engine->GetInstanceTransform(instance);
            CI3DMathEngine* const math = AcquireSoundMathEngine();
            Vector const local = m_Position;
            Vector world;
            math->TransformXform(world, *instXform, local);
            *out = world;
            return GR_OK;
        }
        *out = m_Position;
        return GR_OK;
    }

    // Set the world position. Attached: the inverse of the instance transform turns the point
    // into the instance's frame; unattached, the point is stored as it is. The other source
    // classes do nothing here.
    // Retail: 0x00429ca0
    unsigned long __thiscall CSpatialSource::SetPosition(void* position)
    {
        Vector const* const worldPos = static_cast<Vector const*>(position);
        if (m_Source3DID != INVALID_INSTANCE_INDEX)
        {
            const InstanceIndex instance = m_Source3DID;
            Transform const* const instXform =
                DALib::g_Engine->GetInstanceTransform(instance);
            Vector local;
            AcquireSoundMathEngine()->InverseTransform(local, *instXform, *worldPos);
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

    // The distance setting scales only the far end of the range.
    Genresult DACOM_API CSoundSource::GetMaxDistance(float* out)
    {
        if (m_Arch == nullptr)
            return GR_NO_VALUE;
        float const scale = GetPerfOptionSlot(PERF_SLOT_SOUND_MAX_DIST_SCALE);
        *out = m_Arch->GetRangeMax() * scale;
        return GR_OK;
    }

    // ftol() truncates toward zero.
    int Ftol(float value)
    {
        return (int)value;
    }

    // A cone is "set" when inner > 0 or outer < 360.0f, both ordered compares (a NaN fails its
    // test).
    bool CSpatialSource::HasCone() const
    {
        return m_ConeInnerAngle > 0.f || m_ConeOuterAngle < FULL_CONE_DEGREES;
    }

    // Both angles truncated into ints.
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

    // Attached sources rotate the cone direction into world space.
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
            CI3DMathEngine* const math = AcquireSoundMathEngine();
            Vector const local = m_ConeDirection;
            Vector world;
            math->TransformMatrix(world, *orient, local);
            *out = world;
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

    // Unattached: m_Velocity. Attached: CObject::GetVelocity of the instance's user data;
    // null user data gives a zero vector.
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

    // Only the pose's position is kept; the orientation is fetched from the attached object
    // when it is needed. m_Source3DID first, then the position.
    // Retail: 0x00429e70
    void __thiscall CSpatialSource::SetPose(int attachHandle, const Transform* pose)
    {
        m_Source3DID = attachHandle;
        m_Position.x = pose->translation.x;
        m_Position.y = pose->translation.y;
        m_Position.z = pose->translation.z;
    }

    // The pitch percentage, clamped to [-100, 100].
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

    // Plain and 3D sources have no second way to start; only CStreamedSource has one.
    // Retail: 0x0053f330
    unsigned char __thiscall CSoundSource::AltStart(void* /*ArchArg*/)
    {
        return 0;
    }

    // Until MarkStarted, m_StartTick holds the offset in milliseconds. Once started,
    // backdate the start tick to give the same elapsed time.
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

    // Shift a latched start tick forward so the pause consumes no playback time.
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

    // Resolve this archetype's lod link. SOUND_ARCH_LOD_RESOLVED means "already resolved"; it
    // is set first so that the Acquire / Release / GetUseCount calls below re-enter GetLinked
    // harmlessly.
    // Retail: 0x0042bf90
    void CClientSoundArch::ResolveLOD(int lod)
    {
        Flags |= SOUND_ARCH_LOD_RESOLVED;
        if (m_Linked == nullptr)
            m_Linked = this;

        CClientSoundArch* target = this;
        // A level above the last link (a negative sound_level_of_detail default in a modded
        // optlist.ini) uses the last one.
        int const lastLevel = (int)(sizeof(m_LOD) / sizeof(m_LOD[0]));
        if (lod > lastLevel)
            lod = lastLevel;
        // Any lod above 0 picks the id at m_LOD[lod - 1] (lod1, lod2).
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
                    // LookupClientSoundArch emits its own miss warning first. Every registered
                    // archetype is a CClientSoundArch.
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

        // Move the outstanding wav references from the old link to the new one.
        int const uses = GetUseCount();
        for (int index = 0; index < uses; ++index)
        {
            Release();
            if (target != nullptr)
                target->Acquire();
        }
        m_Linked = target;
    }

    // Resolve the lod once, then hand back the link.
    // Retail: 0x0042bf70
    Archetype::ISound* CClientSoundArch::GetLinked()
    {
        if ((Flags & SOUND_ARCH_LOD_RESOLVED) == 0)
            ResolveLOD(s_SoundLOD);
        return m_Linked;
    }

    // The power-ratio fade step shared by the ducking fade of TickClientSoundMixer and the
    // streamed fade of CStreamedSource::Update, the same arithmetic as ClientSoundFadeDB: both
    // ends to power ratios through exp(dB * ln(10) / 10) (a float constant), moved
    // dt / (remaining + dt) of the way on the x87; at or below 10^-9.6 (a float) -96 dB, above
    // it 10 * log10. The result stays on the FPU for the caller, so it is returned as a double.
    double DBBlend(float fromDB, float toDB, float dt, double remaining)
    {
        double const k = (double)DB_TO_LN_POWER;
        double const from = exp((double)fromDB * k);
        double const to = exp((double)toDB * k);
        double const value =
            (to - from) * ((double)dt / (remaining + (double)dt)) + from;
        if (!(value > (double)SILENCE_POWER_RATIO))
            return (double)SILENCE_DB;
        return log10(value) * 10.0;
    }

    // The length of the sound in ms. No archetype, DALib::g_Sound id -1 or no ISoundArchetype
    // (QueryArchetype) -> 0. Otherwise the ISoundArchetype's duration, and when GetPitch hands
    // out a pitch, that pitch clamped to [-100, 100] divides it by pow(2.0, pitch * 0.01f) (the
    // length loaded as an unsigned qword), truncated by ftol. The archetype reference is
    // released on every path.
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
        double const adjusted = (double)result /
            pow(2.0, (double)pitch * (double)0.01f);
        // ftol's low dword of a signed 64-bit truncation.
        result = (unsigned long)FtolLow32(adjusted);
        return result;
    }

    // Looping -> not finished. No archetype, or no DALib::g_Sound for a SOURCE_PLAYED source ->
    // finished. Not started or not SOURCE_PLAYED -> not finished. DALib::g_Sound id -1 ->
    // finished. Otherwise finished once start tick + GetDurationMs is below the DALib::g_Sound
    // clock (unsigned).
    // Retail: 0x00429840
    unsigned char __thiscall CSoundSource::IsFinished()
    {
        if ((Flags & SOURCE_LOOP) != 0)
            return 0;
        if (m_Arch == nullptr || (DALib::g_Sound == nullptr && (Flags & SOURCE_PLAYED) != 0))
            return 1;

        if ((Flags & SOURCE_STARTED) == 0)
            return 0;
        if ((Flags & SOURCE_PLAYED) == 0)
            return 0;
        if (m_Arch->GetSmArchID() == NO_SM_ARCH_ID)
            return 1;

        unsigned const now = DALib::g_Sound->GetTickCountSlot();
        unsigned const duration = GetDurationMs();
        unsigned const end = (unsigned)m_StartTick + duration;
        return end < now ? 1u : 0u;
    }

    // Latch the start tick once, then mark the source started.
    // Under SOURCE_PLAYED without SOURCE_TICK_LATCHED the tick becomes clock - tick (clock alone
    // for a zero tick, the same value).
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

    // Exclude silent and out-of-range sources. Flat sounds score 100, while 3D sounds
    // rank by 10 * log10(minimum range / distance) using an approximate inverse distance.
    void __thiscall CSoundSource::ComputeMixerScore(const Vector* listener)
    {
        if (m_Arch != nullptr)
        {
            int const archDB = m_Arch->GetAttenuation();
            float sourceDB = m_AttenuationDB;
            // This sum is rounded to float; the following category sum stays in x87.
            const float combinedDB = (float)((double)archDB + sourceDB);
            float base = 0.f;
            float modeDB = 0.f;
            bool duck = false;
            switch (Type)
            {
            case SOUND_SOURCE_SFX:
                modeDB = SourceModeDB(this, GetClientAudioMode());
                base = s_AudioSfxDB;
                duck = true;
                break;
            case SOUND_SOURCE_INTERFACE:
                if (GetClientAudioMode() == CLIENT_AUDIO_MODE_SPACE)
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
                modeDB = SourceModeDB(this, GetClientAudioMode());
                base = s_AudioAmbientDB;
                duck = true;
                break;
            case SOUND_SOURCE_VOICE_DUCKED:
                base = s_AudioVoiceDB;
                duck = true;
                break;
            }
            // The sum stays in the x87 register; "<=" is false for NaN.
            bool silent;
            if (duck)
                silent = base + s_DuckCurrentDB + modeDB + combinedDB <= SILENCE_DB;
            else
                silent = base + modeDB + combinedDB <= SILENCE_DB;
            if (silent)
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
        // No intermediate float stores; Z squared, Y squared, then X squared.
        const float distSq = (listener->z - pos.z) * (listener->z - pos.z) +
                             (listener->y - pos.y) * (listener->y - pos.y) +
                             (listener->x - pos.x) * (listener->x - pos.x);

        float maxRange;
        if (GetMaxDistance(&maxRange) == GR_OK)
        {
            // The square stays in the x87 register.
            if (maxRange * maxRange < distSq)
            {
                m_MixerScale = MIXER_NO_SCORE;
                return;
            }
        }

        float minRange;
        if (GetMinDistance(&minRange) != GR_OK)
            minRange = 1.f;
        unsigned bits = BitCast<unsigned>(distSq);
        bits = FAST_INV_SQRT_SEED - ((bits >> 1) | (bits & FLOAT_SIGN_BIT));
        float guess = BitCast<float>(bits);
        float const half = 0.5f;
        float const threeHalves = 1.5f;
        double const ten = 10.0;
        float score;
        // A float inverse-sqrt intermediate or libm log10 changes the final rounding.
        __asm
        {
            fld minRange
            fld guess
            fmul guess
            fmul distSq
            fmul half
            fsubr threeHalves
            fmul guess
            fmul st(0), st(1)
            fldlg2
            fxch st(1)
            fyl2x
            fmul ten
            fstp st(1)
            fstp score
        }
        m_MixerScale = score;
    }

    // Push a streamed source's volume to its stream. Nothing while the handle is 0 (only 0 is
    // tested here) or the archetype is null. The sum is GetAttenuation's, computed inline and
    // not clamped to [-96, 0]: the category term (master [+ duck]) + mode, + the archetype's
    // attenuation, + m_AttenuationDB (read before the archetype call), all on the x87, times
    // 100.0 and stored as a float. Below -9600 it is -9999, above 0 it is 0, otherwise ftol (NaN
    // takes ftol). Then IStreamer2::SetVolume.
    // Retail: 0x0042a420
    void CStreamedSource::ApplyVolume()
    {
        if (m_StreamHandle == nullptr)
            return;
        float const sourceDB = m_AttenuationDB;
        if (GetArch() == nullptr)
            return;
        double const archDB = (double)GetArch()->GetAttenuation();
        double base = 0.0;
        double modeDB = 0.0;
        SourceCategoryDB(this, &base, &modeDB);
        double const sum = ((base + modeDB) + archDB) + (double)sourceDB;
        float const hundredths = (float)(sum * 100.0);
        long volume = 0;
        if (hundredths < STREAM_VOLUME_FLOOR)
            volume = STREAM_VOLUME_SILENT;
        else if (hundredths > 0.f)
            volume = 0;
        else
            volume = FtolLow32(hundredths);
        DALib::g_Streamer->SetVolume(m_StreamHandle, volume);
    }

    // Score before fading. An expired or unordered timer takes the target immediately.
    // Otherwise blend in power ratios using the unrounded time left.
    // Retail: 0x0042a6b0
    unsigned char __thiscall CStreamedSource::Update(const Vector* listener, float deltaSeconds)
    {
        ComputeMixerScore(listener);
        if (IsFinished() != 0)
            return 0;
        float const fromDB = m_AttenuationDB;
        float const toDB = m_FadeTargetDB;
        if (!(m_FadeTime < 0.f))
        {
            double const newFade =
                (double)m_FadeTime - (double)deltaSeconds;
            m_FadeTime = (float)newFade;
            double result = 0.0;
            if (!(newFade > 0.0))
            {
                m_FadeTime = NO_FADE_TIME;
                result = (double)toDB;
            }
            else
            {
                result = DBBlend(fromDB, toDB, deltaSeconds, newFade);
            }
            if (result < SILENCE_DB)
                m_AttenuationDB = SILENCE_DB;
            else if (result > 0.0)
                m_AttenuationDB = 0.f;
            else
                m_AttenuationDB = (float)result;
        }
        ApplyVolume();
        return 1;
    }

    // The mixer's ranking predicate (the less of the sort): a goes before b when both are
    // non-null and b's score is below a's (a NaN compares false).
    struct MixerRanksBefore
    {
        // Retail: 0x0042a970
        bool operator()(CSoundSource const* a, CSoundSource const* b) const
        {
            return a != nullptr && b != nullptr && b->GetMixerScale() < a->GetMixerScale();
        }
    };

    // The head node, linked to itself, size 0.
    // Retail: 0x004278a0
    PlayingSourceList::PlayingSourceList()
    {
        m_Head = static_cast<PlayingSourceNode*>(::operator new(sizeof(PlayingSourceNode)));
        m_Head->Next = m_Head;
        m_Head->Prev = m_Head;
        m_Size = 0;
    }

    // Every node still in the list is unlinked and freed, the size counting down with it, then
    // the head; head and size end up zero. The sources the nodes named are not touched.
    // Retail: 0x004278e0
    PlayingSourceList::~PlayingSourceList()
    {
        PlayingSourceNode* node = m_Head->Next;
        while (node != m_Head)
        {
            PlayingSourceNode* const erased = node;
            node = node->Next;
            Erase(erased);
        }
        ::operator delete(m_Head);
        m_Head = nullptr;
        m_Size = 0;
    }

    // A node made before the head, linked in, the size + 1. The source's m_ListNode then takes
    // head->Prev, which is that node.
    PlayingSourceNode* PlayingSourceList::PushBack(CSoundSource* source)
    {
        PlayingSourceNode* const head = m_Head;
        PlayingSourceNode* const node =
            static_cast<PlayingSourceNode*>(::operator new(sizeof(PlayingSourceNode)));
        node->Next = head;
        node->Prev = head->Prev;
        head->Prev = node;
        node->Prev->Next = node;
        node->Value = source;
        ++m_Size;
        return m_Head->Prev;
    }

    // The erase of every stop path: unlinked, freed, the size - 1.
    void PlayingSourceList::Erase(PlayingSourceNode* node)
    {
        node->Prev->Next = node->Next;
        node->Next->Prev = node->Prev;
        ::operator delete(node);
        --m_Size;
    }

    // What every stop path does once the source is known to be playing: under SOURCE_PLAYED the
    // archetype is released and, the flag re-tested, DALib::g_Sound detaches this play key;
    // then the node goes, m_ListNode is cleared and the reference the list held is released.
    void CSoundSource::StopLinked()
    {
        if ((Flags & SOURCE_PLAYED) != 0)
        {
            m_Arch->Release();
            if ((Flags & SOURCE_PLAYED) != 0)
                DALib::g_Sound->DetachPlayKey(this);
        }
        s_PlayingSources.Erase(m_ListNode);
        m_ListNode = nullptr;
        Release();
    }

    // Also run by the derived destructors: a source that still has a node takes the stop body,
    // then s_AliveSoundSourceCount drops by one. The stop body's Release is CSoundSource::Release
    // for every class, and the count is already at zero on this path, so the call only takes it
    // to -1. The stream handle of a streamed source is not touched.
    // Retail: 0x00429140
    CSoundSource::~CSoundSource()
    {
        if (m_ListNode != nullptr)
            StopLinked();
        --s_AliveSoundSourceCount;
    }

    // A Stop on an idle source is a no-op.
    // Retail: 0x004293e0
    void __thiscall CSoundSource::Stop()
    {
        if (IsActive() == 0)
            return;
        StopLinked();
    }

    // Queue the linked archetype for the mixer. The playing list holds a reference until Stop.
    // Retail: 0x004291c0
    unsigned char __thiscall CSoundSource::Start(void* archArg, int extra)
    {
        Archetype::ISound* const arch = static_cast<Archetype::ISound*>(archArg);
        if (IsActive() != 0)
        {
            // Same archetype already playing (compared by id, not by pointer): only move the
            // start offset.
            if (arch->GetID() == this->m_Arch->GetID())
            {
                SetStartOffset(extra);
                return 1;
            }
            // Different archetype: stop, warn, then start the new one.
            Stop();
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: attempted to re-play active sound (%s)",
                  __FILE__, __LINE__, arch->GetFileName());
        }
        if (arch == nullptr)
            return 0;
        Archetype::ISound* const linked = arch->GetLinked();
        this->m_Arch = linked;
        if (linked == nullptr)
            return 0;
        Type = (int)linked->GetSourceType();
        m_StartTick = extra;
        Flags = (unsigned char)(Flags & ~(SOURCE_STARTED | SOURCE_TICK_LATCHED));
        // SOURCE_PLAYED first needs DALib::g_Sound and the archetype's Acquire; either failing
        // answers false before anything is linked.
        if ((Flags & SOURCE_PLAYED) != 0)
        {
            if (DALib::g_Sound == nullptr)
                return 0;
            if (this->m_Arch->Acquire() == 0)
                return 0;
        }
        // AddRef for the list, then the push_back; m_ListNode = the new node. Playing it is the
        // mixer's job (TickClientSoundMixer hands the ranked sources to DALib::g_Sound).
        AddRef();
        m_ListNode = s_PlayingSources.PushBack(this);
        return 1;
    }

    // The flag byte's top three bits kept, m_MixerScale = MIXER_NO_SCORE, then
    // s_AliveSoundSourceCount counts it.
    // Retail: 0x00429040
    CSoundSource::CSoundSource(unsigned char useSoundManager, unsigned char oldFlags)
        : Type(SOUND_SOURCE_SFX), m_PauseTick(0),
          Flags((unsigned char)((oldFlags & 0xe0u) | ((useSoundManager & 1u) << 2))),
          m_Pitch(0.f), m_StartTick(0), m_Arch(nullptr), m_AttenuationDB(0.f), m_Pan(0.f), m_RefCount(1),
          m_MixerScale(MIXER_NO_SCORE), m_ListNode(nullptr)
    {
        ++s_AliveSoundSourceCount;
    }

    // Retail: 0x00428850
    CStreamedSource::CStreamedSource(unsigned char oldFlags)
        : CSoundSource(0, oldFlags), m_StreamHandle(nullptr), m_FadeTargetDB(0.f), m_FadeTime(NO_FADE_TIME),
          m_FadeOut(0)
    {
    }

    // Retail: 0x00428790
    CSpatialSource::CSpatialSource(unsigned char oldFlags)
        : CSoundSource(1, oldFlags), m_Position{}, m_ConeDirection{0.f, 0.f, 1.f}, m_Velocity{},
          m_ConeInnerAngle(0.f), m_ConeOuterAngle(FULL_CONE_DEGREES), m_ConeOutsideVolume(0.f),
          m_Source3DID(INVALID_INSTANCE_INDEX)
    {
    }

    // The flag byte a fresh block already holds: the CSoundSource constructor keeps its top
    // three bits, and neither the pools nor malloc clear memory.
    unsigned char BlockFlagByte(void const* block)
    {
        return static_cast<unsigned char const*>(block)[0xc];
    }

    // The sources' operator new: a CSoundSource, CStreamedSource or CSpatialSource comes from its
    // Heap pool, any other size from malloc (the thruster sound and the engine emitter).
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

    // The matching operator delete: Heap::Free on the pool of that size, free() for any other.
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

    // --- CStreamedSource ---

    // With DALib::g_Streamer and a stream handle (neither 0 nor -1): CSoundSource::Start(arch,
    // offset), called directly, not virtually; on success ApplyVolume, StartStream and
    // QueryStatus (an invalid status warns). The answer is only whether the handle is set.
    // Retail: 0x0042a2a0
    unsigned char CStreamedSource::Restart(Archetype::ISound* arch, int offset)
    {
        if (DALib::g_Streamer != nullptr && IsStreamHandle(m_StreamHandle))
        {
            if (CSoundSource::Start(arch, offset) != 0)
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
        return IsStreamHandle(m_StreamHandle) ? 1u : 0u;
    }

    // AltStart (open the stream), then Restart.
    // Retail: 0x0042a1d0
    unsigned char __thiscall CStreamedSource::Start(void* archArg, int extra)
    {
        Archetype::ISound* const soundArch = static_cast<Archetype::ISound*>(archArg);
        AltStart(soundArch);
        Restart(soundArch, extra);
        return IsStreamHandle(m_StreamHandle) ? 1u : 0u;
    }

    // Open the stream. No DALib::g_Streamer: true.
    // Retail: 0x0042a210
    unsigned char __thiscall CStreamedSource::AltStart(void* archArg)
    {
        Archetype::ISound* const soundArch = static_cast<Archetype::ISound*>(archArg);
        if (DALib::g_Streamer == nullptr)
            return 1;
        unsigned long const mode = IsLooping() != 0 ? 2u : 0u;
        char const* const name = soundArch->GetFileName();
        m_StreamHandle = DALib::g_Streamer->CreateStream(name, DALib::g_DataFileSystem, mode);
        if (!IsStreamHandle(m_StreamHandle))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Failed to start streamer sound %s", __FILE__, __LINE__, soundArch->GetFileName());
            return 0;
        }
        return 1;
    }

    // Only a 0 handle is skipped (not -1).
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

    // A streamed source cannot be moved.
    // Retail: 0x00428880
    void __thiscall CStreamedSource::SetStartOffset(int /*Offset*/)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
              "Tried to restart streaming sound");
    }

    // The background music is never paused.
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

    // Falls through to CSoundSource::IsFinished.
    // Retail: 0x0042a350
    unsigned char __thiscall CStreamedSource::IsFinished()
    {
        if (!IsStreamHandle(m_StreamHandle))
            return 1;
        if (IsFadedOut() != 0)
            return 1;
        unsigned long const status = DALib::g_Streamer->QueryStatus(m_StreamHandle);
        if (status == STREAM_STATUS_FINISHED || status == STREAM_STATUS_INVALID)
            return 1;
        return CSoundSource::IsFinished();
    }

    // Clamped to -96.0 .. 0.0, NaN passes; it also becomes the fade target with no fade time.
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

    // The pan clamped to [-10000, 10000]; with a non-zero handle GetPan reads it back as an
    // integer, clamped again, for IStreamer2::SetPan.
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

    // Nothing when IsLooping already answers looping (a byte compare). Switching a playing
    // source to looping only warns; the bit is set either way.
    // Retail: 0x0042a170
    void __thiscall CStreamedSource::SetLooping(unsigned char looping)
    {
        if (looping == IsLooping())
            return;
        if (IsActive() != 0 && looping != 0)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: streamed source %s attributes changing _after_ the stream "
                  "was started",
                  __FILE__, __LINE__, GetArch()->GetFileName());
        }
        Flags = (unsigned char)(((Flags ^ looping) & 1u) ^ Flags);
    }

    // Faded out: m_FadeOut set and m_AttenuationDB at or below m_FadeTargetDB (a NaN is
    // false).
    // Retail: 0x0042a0a0
    unsigned char __thiscall CStreamedSource::IsFadedOut()
    {
        if (m_FadeOut == 0)
            return 0;
        return m_AttenuationDB <= m_FadeTargetDB ? 1u : 0u;
    }

    int OpenWavFileSystem(char const* relPath, IFileSystem* parentFs, void** outFs)
    {
        if (outFs != nullptr)
            *outFs = nullptr;
        // Both candidates are IFileSystem, an IComponentFactory: plain CreateInstance, the same
        // one DALib::OpenData goes through. Without parentFs, DALib::g_DataFileSystem must not
        // be null.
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

    // CreateSoundArchWav, which creates the wav, is at file scope below.

    // Count even a failed wav creation. A link to NONE counts as a successful silent use.
    // Retail: 0x0042b840
    unsigned char CClientSoundArch::Acquire()
    {
        if (GetLinked() == this)
        {
            if (m_SmArchID == NO_SM_ARCH_ID && DALib::g_Sound != nullptr)
                m_SmArchID = CreateSoundArchWav(this, nullptr);
            ++m_UseCount;
            return m_SmArchID != NO_SM_ARCH_ID ? 1 : 0;
        }
        if (m_Linked != nullptr)
            return m_Linked->Acquire();
        // Lod resolved to NONE: the uses are counted in m_UnlinkedUseCount.
        ++m_UnlinkedUseCount;
        return 1;
    }

    // Returns the remaining count sign-extended from its word, not a flag.
    // Retail: 0x0042b8a0
    int CClientSoundArch::Release()
    {
        if (GetLinked() == this)
        {
            if (m_UseCount != 0)
                --m_UseCount;
            // Signed compare.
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

    // The field copy both arms of Redefine share: the id, file, archetype id and range ends, the
    // flag word bit-field by bit-field except bits 30..31, which stay the target's, the two lod
    // ids, the lod link and the two use counts. m_File is a malloc'd copy, so it moves from src
    // instead of being shared. m_Nickname is a copy of the nickname text and follows the id.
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

    // Redefine the registered archetype from src. The same file (case-sensitive compare) without
    // force keeps the loaded wav. Otherwise the outstanding uses are released, everything is
    // copied, and the same number of uses is taken again. Always true.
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

    // Register a parsed archetype; force is the loader's own argument. A non-empty id already
    // present: the same nickname text (stricmp of the two IDString::GetString results) warns
    // "Redefining" and redefines the registered one through Redefine; different texts under one
    // id are a collision ERROR and nothing is registered (null). Otherwise (a new id, or an
    // empty one) arch is copied in. Returns the registered archetype. The copy takes arch's
    // malloc'd file over on success.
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
        // Insert (a present key keeps its entry).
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
        // The ids follow SoundSourceType: normal is SOUND_SOURCE_SFX, ambience
        // SOUND_SOURCE_AMBIENT.
        static const char* const TYPES[] = {"normal", "interface", "voice", "music", "ambience"};
        static const unsigned TYPE_IDS[] = {
            SOUND_SOURCE_SFX, SOUND_SOURCE_INTERFACE, SOUND_SOURCE_VOICE,
            SOUND_SOURCE_MUSIC, SOUND_SOURCE_AMBIENT
        };
        for (int index = 0; index < (int)(sizeof(TYPES) / sizeof(TYPES[0])); ++index)
        {
            if (_stricmp(value, TYPES[index]) == 0)
            {
                Flags = ((TYPE_IDS[index] << SOUND_ARCH_TYPE_SHIFT) ^ Flags) &
                        SOUND_ARCH_TYPE_MASK ^ Flags;
                return true;
            }
        }
        return false;
    }

    // Parse one [Sound] key other than nickname. Only an unknown key returns false.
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
                // One value: the far end is a multiple of the near end.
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
            // The curve's random-pitch range goes into SOUND_ARCH_PITCH_RANGE_MASK (read by
            // GetRandomPitch).
            float const pitch = reader.GetValueFloat(0);
            unsigned char const pitchByte = (unsigned char)(int)pitch;
            Flags = (Flags & ~SOUND_ARCH_PITCH_RANGE_MASK) |
                    ((unsigned)pitchByte << SOUND_ARCH_PITCH_RANGE_SHIFT);
            return true;
        }
        // "lod1" fills both lod slots, "lod2" only the second.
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
            reader.LogLink("");
            return false;
        }
        unsigned const lodID = CreateID(reader.GetValueString());
        if (lodIndex < 2)
        {
            for (int fill = lodIndex; fill < 2; ++fill)
                m_LOD[fill] = lodID;
        }
        return true;
    }

    // The caller owns the AddRef'd reference (the star system tick releases it).
    unsigned char BindSource(CStreamedSource* source, ISoundSource** outSource)
    {
        if (source == nullptr)
            return 0;
        *outSource = source;
        source->AddRef();
        return 1;
    }

    // The shared body of SetClientBackgroundMusic / SetClientBackgroundAmbient. The fade time
    // is `music_fade_time` unless fade >= 0 (NaN keeps the default); the fade-out target is
    // `cross_fade_silence`. The same archetype already in the slot keeps playing; otherwise the
    // current source fades out and is released. Key bit 2 always yields a CStreamedSource.
    unsigned char WriteBackgroundSource(CStreamedSource** slot, unsigned nicknameID,
                                        unsigned flags, float fade, int sourceType)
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
                    return 1;
            }
            (*slot)->BeginFadeOut(silenceFloat, fadeTime);
            (*slot)->Release();
            *slot = nullptr;
        }
        if (id.IsEmpty())
            return 0;

        SoundPlayKey playKey = {};
        playKey.Offset = 0;
        playKey.Flags = SOUND_KEY_STREAMER | (flags & SOUND_KEY_LOOP);
        playKey.Position = {0.0f, 0.0f, 0.0f};
        playKey.AttenuationDB = silenceFloat;

        ISoundSource* handle = nullptr;
        Archetype::ISound* const arch = LookupClientSoundArch(&id);
        if (PlayClientSoundArch(arch, &playKey, &handle, 0) == 0)
            return 0;
        CStreamedSource* const source =
            static_cast<CStreamedSource*>(handle);
        *slot = source;
        source->Type = sourceType;
        source->SetFade(0.f, fadeTime);
        return 1;
    }

    // The engine equipment's sound emitter: a CSpatialSource that holds a reference on its
    // archetype. Of the virtual functions it replaces only the destructor.
    struct CEquipSoundEmitter : CSpatialSource
    {
        // Acquire's result is dropped.
        // Retail: 0x00527a70
        CEquipSoundEmitter(unsigned char oldFlags, Archetype::ISound* arch)
            : CSpatialSource(oldFlags), m_EmitterArch(arch)
        {
            m_EmitterArch->Acquire();
        }

        // CSoundSource::Stop called directly, the archetype released, then the CSoundSource
        // destructor.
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

    // The ship's thrusters as one sound: exterior (3D, at the thrusters' mean position) or, for
    // the player's own ship in the first-person camera, interior (flat). It replaces Is3d, the
    // 3D getters and the destructor.
    struct CThrusterSoundSource : CSoundSource
    {
        // Retail: 0x0052f3d0
        unsigned char DACOM_API Is3d() override { return m_Exterior; }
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
        // The third column of the ship's rotation.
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
        // Both archetypes released, then the CSoundSource destructor.
        // Retail: 0x0052f0a0
        ~CThrusterSoundSource() override
        {
            if (m_ExteriorArch != nullptr)
                m_ExteriorArch->Release();
            if (m_InteriorArch != nullptr)
                m_InteriorArch->Release();
        }

        // The field stores; the archetype lookups that follow are in Create.
        CThrusterSoundSource(unsigned char oldFlags, CClientEquippedObj* ship)
            : CSoundSource(1, oldFlags), m_Ship(ship), m_Exterior(1),
              m_InteriorArch(nullptr), m_ExteriorArch(nullptr)
        {
            m_ThrusterPosition = {0.0f, 0.0f, 0.0f};
        }

        // Exterior prefers the exterior archetype, interior the interior one; either falls back
        // on the other.
        Archetype::ISound* CurrentArch() const;
        // To interior -- the interior archetype is looked up and acquired on first use, then the
        // sound stopped so the next tick starts the other one.
        void SwitchToInterior();
        // The body of CreateClientThrusterSound.
        static ISoundSource* Create(CClientEquippedObj* ship);
        // The body of TickClientThrusterSound.
        void Tick();

    private:
        CClientEquippedObj* m_Ship;        // the ship (constructor argument)
        Vector m_ThrusterPosition;       // written by Tick
        // The original also has a dword here that only the constructor zeroes; it is left out.
        unsigned char m_Exterior;        // 1 = exterior (3D), 0 = interior
        Archetype::ISound* m_InteriorArch; // g_InteriorSoundName, player ship only
        Archetype::ISound* m_ExteriorArch; // g_ExteriorSoundName
    };

    // LookupClientSoundArch on one of the ThrusterEquipConsts names.
    Archetype::ISound* ThrusterLookupArch(IDString const& name)
    {
        return LookupClientSoundArch(&name);
    }

    Archetype::ISound* CThrusterSoundSource::CurrentArch() const
    {
        if (m_Exterior != 0)
            return m_ExteriorArch != nullptr ? m_ExteriorArch : m_InteriorArch;
        return m_InteriorArch != nullptr ? m_InteriorArch : m_ExteriorArch;
    }

    void CThrusterSoundSource::SwitchToInterior()
    {
        Archetype::ISound* const interior = m_InteriorArch;
        m_Exterior = 0;
        if (interior == nullptr)
        {
            m_InteriorArch = ThrusterLookupArch(ThrusterEquipConsts::g_InteriorSoundName);
            // The archetype is missing when no sound file defines the thrusters' interior sound;
            // CurrentArch then keeps the exterior one.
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

    CThrusterSoundSource* const self = new (block) CThrusterSoundSource(BlockFlagByte(block), ship);

    self->m_ExteriorArch = ThrusterLookupArch(ThrusterEquipConsts::g_ExteriorSoundName);
    if (self->m_ExteriorArch != nullptr)
        self->m_ExteriorArch->Acquire();

    // The interior one too when the ship is this client's: its owner player against this
    // client's connection id (an object that is not a CSimple counts as this client's).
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

    // Looping.
    self->Flags = (unsigned char)(self->Flags | SOURCE_LOOP);
    return self;
}

ISoundSource* CreateClientThrusterSound(CClientEquippedObj* ship)
{
    return CThrusterSoundSource::Create(ship);
}

// Sum thrust for the volume and average positions for the emitter. Switching views
// stops the current sound so the next tick can start the other one.
// Retail: 0x0052f110
void CThrusterSoundSource::Tick()
{
    if (CurrentArch() == nullptr)
        return;

    // Every functioning thruster that could thrust (the ship's equip-FX wrapper list, equipment
    // type exactly EQUIP_TYPE_THRUSTER) adds its thrust and its connection position.
    EquipFXListNode* const head =
        static_cast<EquipFXListNode*>(m_Ship->EquipFX.Head);
    float sumX = 0.0f;
    float sumY = 0.0f;
    float sumZ = 0.0f;
    float sumThrust = 0.0f;
    int count = 0;
    for (EquipFXListNode* node = head->Next; node != head; node = node->Next)
    {
        CEquip* const equip = node->Wrapper->GetEquip();
        if (equip->GetType() != EQUIP_TYPE_THRUSTER)
            continue;
        if (!equip->IsFunctioning())
            continue;
        CEThruster* const thruster = static_cast<CEThruster*>(equip);
        if (!thruster->CouldThrust())
            continue;
        float const thrust = thruster->GetThrust();
        Vector where;
        equip->GetConnectionPosition(&where, nullptr);
        ++count;
        sumX = where.x + sumX;
        sumY = sumY + where.y;
        sumZ = sumZ + where.z;
        sumThrust = thrust + sumThrust;
    }

    // Nothing thrusting (NaN sum included): stop when playing.
    if (count == 0 || !(sumThrust > 0.0f))
    {
        if (IsActive() != 0)
            Stop();
        return;
    }

    // 1/count stays on the FPU.
    double const invCount = 1.0 / (double)count;
    m_ThrusterPosition.x = (float)((double)sumX * invCount);
    m_ThrusterPosition.y = (float)((double)sumY * invCount);
    m_ThrusterPosition.z = (float)((double)sumZ * invCount);

    if (IsActive() == 0)
        Start(CurrentArch(), 0);

    // The level: a linear ramp between g_MinVolumeForce and g_MaxVolumeForce, then
    // 10*log10(level*0.8 + 0.2) dB.
    double level = 0.0;
    if (sumThrust < ThrusterEquipConsts::g_MinVolumeForce)
        level = 0.0;
    else if (sumThrust > ThrusterEquipConsts::g_MaxVolumeForce)
        level = 1.0;
    else
        level = ((double)sumThrust -
                 (double)ThrusterEquipConsts::g_MinVolumeForce) /
                ((double)ThrusterEquipConsts::g_MaxVolumeForce -
                 (double)ThrusterEquipConsts::g_MinVolumeForce);
    SetAttenuation((float)(log10(level * 0.8 + 0.2) * 10.0));

    // The player's own character in the first-person camera hears the interior sound.
    if (m_Ship->GetID() == GetPlayerCharacterID() && IsFirstPersonCameraCurrent())
    {
        if (m_Exterior == 0)
            return;
        SwitchToInterior();
        return;
    }

    // Back to exterior (1 stays, 0 flips and stops, any other value takes the interior switch).
    if (m_Exterior == 1)
        return;
    if (m_Exterior == 0)
    {
        m_Exterior = 1;
        Stop();
        return;
    }
    SwitchToInterior();
}

void TickClientThrusterSound(ISoundSource* sound, float /*Dt*/)
{
    // dt is not read.
    static_cast<CThrusterSoundSource*>(sound)->Tick();
}

// Returns how many archetypes the registry grew by.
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

            // A default archetype with both range ends reset to -1.0.
            CClientSoundArch scratch;
            scratch.ResetRange();
            while (reader.ReadValue())
            {
                if (reader.IsValue("nickname"))
                {
                    // The decomp also keeps the text.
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
                reader.LogLink("Sound has no nickname!");
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: Sound has no nickname.  Skipping. Filename(%s) "
                      "IniFile(%s).",
                      __FILE__, __LINE__, TextOrEmpty(scratch.GetFile()),
                      fullPath);
            }
            else
            {
                // The attenuation (signed low byte of Flags) clamped to [-96, 0]; an unordered
                // compare keeps the value.
                double const atten =
                    (double)(signed char)(scratch.Flags & SOUND_ARCH_ATTENUATION_MASK);
                float clamped;
                if (atten > 0.0)
                    clamped = 0.0f;
                else if (atten < SILENCE_DB)
                    clamped = SILENCE_DB;
                else
                    clamped = (float)atten;
                if (!((double)clamped == atten))
                {
                    g_Fdump(FDUMP_WARNING,
                          "%s(%d) : *** WARNING: sound \"%s\" has attenuation out of valid range "
                          "(0, -96)\n",
                          __FILE__, __LINE__, TextOrEmpty(scratch.GetFile()));
                }
                int const clampedInt = (int)clamped;
                scratch.Flags = (scratch.Flags & ~SOUND_ARCH_ATTENUATION_MASK) |
                                ((unsigned)clampedInt & SOUND_ARCH_ATTENUATION_MASK);

                if (scratch.GetStoredRangeMin() < 0.0f)
                {
                    scratch.ResetRange();
                }
                // No warning when the compare is unordered.
                else if (!(scratch.GetStoredRangeMin() < scratch.GetStoredRangeMax()) &&
                         !_isnan(scratch.GetStoredRangeMin()) && !_isnan(scratch.GetStoredRangeMax()))
                {
                    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Sound archetype '%s' has invalid range.\n",
                          __FILE__, __LINE__, id.GetLogString());
                }
                CClientSoundArch::Register(&scratch, force);
            }
            // The scratch's own malloc'd file, when CClientSoundArch::Register did not take it over.
            if (scratch.GetFile() != nullptr)
                free(scratch.GetFile());
        }
    }

    return (int)(s_SoundArchs.size() - oldCount);
}

// Retail: 0x0042ae40
Archetype::ISound* LookupClientSoundArch(IDString const* id)
{
    // An empty id warns too.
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
    // In-order walk of the registry.
    std::map<unsigned, CClientSoundArch*>::iterator it = s_SoundArchs.begin();
    for (; it != s_SoundArchs.end(); ++it)
    {
        CClientSoundArch* const arch = it->second;
        if ((((arch->Flags >> SOUND_ARCH_PERSIST_SHIFT) & mask) & SOUND_ARCH_PERSIST_FIELD) == 0)
            continue;
        if (arch->GetSmArchID() == NO_SM_ARCH_ID)
            arch->Acquire();
    }
}

// Retail: 0x0042ad30
void UnloadClientSoundArchesByCategory(unsigned mask)
{
    // Only archetypes whose DALib::g_Sound id is still NO_SM_ARCH_ID are released, the same test the
    // preload makes before its Acquire. An archetype the preload did load has an
    // id by now and keeps its reference.
    std::map<unsigned, CClientSoundArch*>::iterator it = s_SoundArchs.begin();
    for (; it != s_SoundArchs.end(); ++it)
    {
        CClientSoundArch* const arch = it->second;
        if ((((arch->Flags >> SOUND_ARCH_PERSIST_SHIFT) & mask) & SOUND_ARCH_PERSIST_FIELD) == 0)
            continue;
        if (arch->GetSmArchID() == NO_SM_ARCH_ID)
            arch->Release();
    }
}

// Every archetype in id order is released until it answers 0, then the registry is
// emptied. The decomp also frees each archetype's malloc'd file and heap entry.
// Retail: 0x0042b4d0
void ShutdownClientSoundArch()
{
    std::map<unsigned, CClientSoundArch*>::iterator it = s_SoundArchs.begin();
    for (; it != s_SoundArchs.end(); ++it)
    {
        CClientSoundArch* const arch = it->second;
        while (arch->Release() != 0)
        {
        }
    }
    for (it = s_SoundArchs.begin(); it != s_SoundArchs.end(); ++it)
    {
        free(it->second->GetFile());
        delete it->second;
    }
    s_SoundArchs.clear();
}

unsigned char AcquireClientSoundArch(Archetype::ISound* arch)
{
    // A null arch answers 0.
    if (arch == nullptr)
        return 0;
    return arch->Acquire();
}

unsigned char ReleaseClientSoundArch(Archetype::ISound* arch)
{
    // A null arch answers 0.
    if (arch == nullptr)
        return 0;
    return (unsigned char)arch->Release();
}

// Retail: 0x00427a10
unsigned char PreloadClientSoundArch(IDString const* id)
{
    if (id->IsEmpty())
        return 0;
    Archetype::ISound* const arch = LookupClientSoundArch(id);
    if (arch == nullptr)
        return 0;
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
    return static_cast<ISoundSource*>(new (block) CSpatialSource(BlockFlagByte(block)));
}

// Retail: 0x00513460
ISoundSource* CreateClientSoundSource()
{
    void* const block = SoundSourceAlloc(sizeof(CSoundSource));
    if (block == nullptr)
        return nullptr;
    return static_cast<ISoundSource*>(new (block) CSoundSource(1, BlockFlagByte(block)));
}

ISoundSource* CreateClientEquipSoundEmitter(Archetype::ISound* arch)
{
    // SoundSourceAlloc (malloc for this size) with its null test. arch must not be null.
    void* const block = SoundSourceAlloc(sizeof(CEquipSoundEmitter));
    if (block == nullptr)
        return nullptr;
    CEquipSoundEmitter* const emitter = new (block)
        CEquipSoundEmitter(BlockFlagByte(block), arch);
    return emitter;
}

Archetype::ISound* GetClientEquipSoundEmitterArch(ISoundSource* emitter)
{
    // The archetype the emitter holds.
    return static_cast<CEquipSoundEmitter*>(emitter)->GetEmitterArch();
}

// Streaming takes precedence over positioning. On success a requested handle
// carries a reference for the caller.
// Retail: 0x00428680
unsigned char PlayClientSoundArch(Archetype::ISound* arch, SoundPlayKey const* playKey,
                                  ISoundSource** outHandle, unsigned char altStart)
{
    // arch is a CClientSoundArch or a CVoiceMsg (the comm HUD): Archetype::ISound calls only.
    Archetype::ISound* const soundArch = arch;
    if (soundArch == nullptr)
        return 0;

    // Each source comes from its Heap pool. A pool block is missing when memory is exhausted;
    // the sound does not play then. The key's flags are read as one byte.
    unsigned char const* const keyFlags =
        playKey != nullptr ? reinterpret_cast<unsigned char const*>(&playKey->Flags) : nullptr;
    CSoundSource* source = nullptr;
    if (soundArch->IsStreamer() != 0 || (keyFlags != nullptr && (*keyFlags & SOUND_KEY_STREAMER) != 0))
    {
        void* const block = s_StreamedHeap.Malloc();
        if (block == nullptr)
            return 0;
        source = new (block) CStreamedSource(BlockFlagByte(block));
    }
    else if (keyFlags != nullptr && (*keyFlags & SOUND_KEY_SPATIAL) != 0)
    {
        void* const block = s_Source3DHeap.Malloc();
        if (block == nullptr)
            return 0;
        source = new (block) CSpatialSource(BlockFlagByte(block));
    }
    else
    {
        void* const block = s_SourceHeap.Malloc();
        if (block == nullptr)
            return 0;
        source = new (block) CSoundSource(1, BlockFlagByte(block));
    }

    // With a key: SOURCE_COCKPIT = SOUND_KEY_COCKPIT, SOURCE_LOOP = SOUND_KEY_LOOP, m_AttenuationDB = the key's
    // attenuation, then SetPosition with the key's position (CSpatialSource: the world
    // position; the other classes: nothing). SetPosition takes a non-const pointer and only
    // reads it.
    if (playKey != nullptr)
    {
        unsigned char bits = source->Flags;
        bits = (unsigned char)((((*keyFlags >> 2) ^ bits) & SOURCE_COCKPIT) ^ bits);
        bits = (unsigned char)(((*keyFlags ^ bits) & SOURCE_LOOP) ^ bits);
        source->Flags = bits;
        source->SetAttenuationDBBits(playKey->AttenuationDB);
        source->SetPosition(const_cast<Vector*>(&playKey->Position));
    }
    source->StorePitch(soundArch->GetRandomPitch());

    int const extra = playKey != nullptr ? (int)playKey->Offset : 0;
    unsigned char ok = 0;
    if (altStart == 0)
        ok = source->Start(soundArch, extra);
    else
        ok = source->AltStart(soundArch);

    // The creation reference is released either way.
    if (ok != 0 && outHandle != nullptr)
    {
        source->AddRef();
        *outHandle = source;
    }
    source->Release();
    return ok;
}

unsigned char RestartClientStreamedSound(ISoundSource* handle, Archetype::ISound* arch, int offset)
{
    // CStreamedSource::Restart on a source the Gf script started.
    return static_cast<CStreamedSource*>(handle)->Restart(arch, offset);
}

// Retail: 0x004285f0
unsigned char PlayClientSoundArchIfIdle(Archetype::ISound* arch, SoundPlayKey const* playKey,
                                        ISoundSource** outHandle)
{
    int count = 0;
    for (CSoundSource* const source : s_PlayingSources)
    {
        if (source->GetArch() == arch)
            ++count;
    }
    if (count != 0)
        return 0;
    return PlayClientSoundArch(arch, playKey, outHandle, 0);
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
    PlayClientSoundArch(arch, playKey, outHandle, 0);
}

// Retail: 0x004285c0
void StopClientSoundArch(Archetype::ISound* arch)
{
    // The next node is loaded before the match test, so a source that Stop
    // unlinks does not break the walk; the head is re-read after the call.
    for (PlayingSourceList::Iterator it = s_PlayingSources.begin(); it != s_PlayingSources.end();)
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
    // The next node is read after the call.
    for (PlayingSourceList::Iterator it = s_PlayingSources.begin(); it != s_PlayingSources.end(); ++it)
        (*it)->Pause();
}

// Retail: 0x00428580
void ResumePausedClientSounds()
{
    // The next node is read after the calls.
    for (PlayingSourceList::Iterator it = s_PlayingSources.begin(); it != s_PlayingSources.end(); ++it)
    {
        CSoundSource* const source = *it;
        if (source->IsPaused() != 0)
            source->Resume();
    }
}

// Retail: 0x00428ba0
unsigned char BindClientBackgroundMusic(ISoundSource** outSource)
{
    return BindSource(s_BackgroundMusic, outSource);
}

bool IsClientBackgroundMusicPlaying()
{
    return s_BackgroundMusic != nullptr && s_BackgroundMusic->HasStream() &&
           s_BackgroundMusic->IsPaused() == 0;
}

// Retail: 0x00428bc0
unsigned char BindClientBackgroundAmbient(ISoundSource** outSource)
{
    return BindSource(s_BackgroundAmbient, outSource);
}

// Retail: 0x004288e0
unsigned char SetClientBackgroundMusic(unsigned nicknameID, unsigned flags, float fade)
{
    return WriteBackgroundSource(&s_BackgroundMusic, nicknameID, flags, fade, SOUND_SOURCE_MUSIC);
}

// Retail: 0x00428a40
unsigned char SetClientBackgroundAmbient(unsigned nicknameID, unsigned flags, float fade)
{
    return WriteBackgroundSource(&s_BackgroundAmbient, nicknameID, flags, fade, SOUND_SOURCE_AMBIENT);
}

// Helpers local to this file.
namespace
{
    // The shared body of FadeClientBackgroundMusic / FadeClientBackgroundAmbient. A target
    // above 1e8 is replaced by the ducking down_by of the audio mode (GetClientDuckingConfig);
    // a rate above 1e8 takes that mode's down_time as the fade time.
    void FadeBackgroundSource(CStreamedSource* source, float targetDB, float rate)
    {
        if (source == nullptr)
            return;
        float downBy = 0.f;
        float downTime = 0.f;
        GetClientDuckingConfig(&downBy, &downTime, nullptr);
        float target = targetDB;
        if ((double)targetDB > DUCKING_CONFIG_THRESHOLD)
            target = downBy;
        if ((double)rate > DUCKING_CONFIG_THRESHOLD)
        {
            source->SetFadeTime(downTime);
            source->SetFadeTargetDB(target);
            return;
        }
        float current = 0.f;
        source->GetAttenuation(&current);
        source->SetFade(target, (float)fabs((target - current) / rate));
    }
} // namespace

// Retail: 0x00428c50
void FadeClientBackgroundMusic(int param1, float targetDB, float rate)
{
    // param1 is never read.
    (void)param1;
    FadeBackgroundSource(s_BackgroundMusic, targetDB, rate);
}

// Retail: 0x00428d00
void FadeClientBackgroundAmbient(int param1, float targetDB, float rate)
{
    // param1 is never read.
    (void)param1;
    FadeBackgroundSource(s_BackgroundAmbient, targetDB, rate);
}

// Retail: 0x00428db0
void PushClientSoundDucking()
{
    // The first push arms the spaceflight duck from `ducking_spaceflight_down_time` /
    // `_down_by`, read directly, not through GetClientDuckingConfig, so the RTC pair is never
    // used here whatever the audio mode.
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
    // Always `ducking_spaceflight_up_time`, even in RTC mode.
    --s_DuckRefCount;
    if (s_DuckRefCount == 0)
    {
        s_DuckTargetDB = 0.f;
        s_DuckTimer = GetClientSpaceflightDuckUpTime();
    }
}

// Always stop both background streams, then apply keepArch to the remaining list
// and clear any ducking in progress.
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
    // The next node is read before the call and the head re-read after it.
    for (PlayingSourceList::Iterator it = s_PlayingSources.begin(); it != s_PlayingSources.end();)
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

// Helpers local to this file.
namespace
{
    // An expired or unordered timer takes the target immediately. The blend uses
    // the time left rounded to float, unlike the streamed source fade.
    void UpdateDuckingFade(float deltaSeconds)
    {
        if (s_DuckTimer < 0.f)
            return;
        double const newTimer = (double)s_DuckTimer - (double)deltaSeconds;
        s_DuckTimer = (float)newTimer;
        if (!(newTimer > 0.0))
        {
            s_DuckTimer = NO_FADE_TIME;
            s_DuckCurrentDB = s_DuckTargetDB;
        }
        else
        {
            s_DuckCurrentDB = (float)DBBlend(s_DuckCurrentDB, s_DuckTargetDB, deltaSeconds,
                                             (double)s_DuckTimer);
        }
    }

    // The listener. s_MixerListener is zero until first written. The velocity comes from
    // s_SoundListenerObject, not the camera. With no camera the manager's own listener position
    // is read back.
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

    // The voice budget: MIXER_MAX_ENTRIES, or `max_submitted_sounds` when [AUDIO] is set --
    // the upper bound compared unsigned, the lower signed.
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

    // The audible sources: s_PlayingSources walked from the LAST node back to the first. A
    // score equal to MIXER_NO_SCORE (a NaN is ranked) or a full table takes the start latch
    // instead of a place in s_MixerRanked.
    void RankAudibleSources(float deltaSeconds)
    {
        PlayingSourceList::Iterator walk = s_PlayingSources.end();
        if (!(s_PlayingSources.begin() != walk))
            return;
        do
        {
            --walk;
            CSoundSource* const source = *walk;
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
        } while (walk != s_PlayingSources.begin());
    }

    // With a sound manager, sort by score using VC6 order, cut to the voice budget and set the
    // start latch for each remaining source before handing the table to ReplaceAttachedList.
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

    // Stop finished sources unless paused.
    void StopFinishedSources()
    {
        for (PlayingSourceList::Iterator it = s_PlayingSources.begin();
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
    // The ranked count is reset first.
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
    // One function for both archetype kinds: CClientSoundArch and CVoiceMsg differ only in what
    // GetFileName / Is2d / IsPitchBendable return.
    if (DALib::g_Sound == nullptr || DALib::g_DataFileSystem == nullptr)
        return NO_SM_ARCH_ID;

    char const* const relPath = arch->GetFileName();

    // The wav is opened as its own IFileSystem ("FileSystem", UTF inside parentFs or DOS
    // through DALib::g_DataFileSystem) and that component, not a path, goes to
    // ISoundManager::CreateArchetypeFromWav. This is what lets a CVoiceMsg read its wav out of
    // the profile .utf.
    void* childFs = nullptr;
    int smID = NO_SM_ARCH_ID;
    if (OpenWavFileSystem(relPath, parentFs, &childFs) != 0)
    {
        // Falls through to the "failed to create" dump below too.
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Sound filename \"%s\" not found.\n",
              __FILE__, __LINE__, relPath);
    }
    else
    {
        // A USE_3D_SOUNDS value below 1.0f turns 3D sounds off.
        bool const no3DSounds = GetPerfOptionSlot(PERF_SLOT_USE3D_SOUNDS) < 1.f;
        // Is2d is called even when 3D sounds are off.
        unsigned char const is2d = arch->Is2d();
        unsigned flags = (is2d != 0 || no3DSounds) ? (SOUND_ARCH_MUTE3D_AT_MAX_DISTANCE | SOUND_ARCH_PAN)
                                                      : (SOUND_ARCH_MUTE3D_AT_MAX_DISTANCE | SOUND_ARCH3D);
        bool const pitchBendOn = GetGameOption(GAME_OPT_AUDIO_GROUP) != 0 &&
                                  GetGameOption(GAME_OPT_PITCH_BEND_SOUNDS) != 0;
        // IsPitchBendable is always called.
        unsigned char const bendable = arch->IsPitchBendable();
        if (bendable != 0 && pitchBendOn)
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
    // The tail of CVoiceMsg::Release, which has already tested m_SmArchID against
    // NO_SM_ARCH_ID.
    DALib::g_Sound->DestroyArchetype(smArchID);
}

// Helpers local to this file.
namespace
{
    // The slider value at SILENCE_DB, about 2^-9.6.
    const float SILENCE_LINEAR_RATIO = 0.0012886f;
    // 10 / ln 2: ln(x) times this is 10 * log2(x).
    const double LN_TO_TEN_LOG2 = 14.426950454711914;

    // The shared body of the audio_* option callbacks: a 0..1 slider becomes 10*log2(x),
    // floored at SILENCE_DB (the threshold approximates 2^-9.6).
    float LinearToOptionDB(float linear)
    {
        // Unordered takes SILENCE_DB too.
        if (!(linear > SILENCE_LINEAR_RATIO))
            return SILENCE_DB;
        return (float)(log((double)linear) * LN_TO_TEN_LOG2);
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
    // The archetype Start stored.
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

// The `sound_level_of_detail` option callback: store the new level, then re-resolve the lod
// link of every registered archetype in id order.
// Retail: 0x0042ac30
void SetClientSoundLOD(int lod)
{
    if (lod == s_SoundLOD)
        return;
    s_SoundLOD = lod;
    std::map<unsigned, CClientSoundArch*>::iterator it = s_SoundArchs.begin();
    for (; it != s_SoundArchs.end(); ++it)
        it->second->ResolveLOD(s_SoundLOD);
}

// Retail: 0x00429ea0
void SetClientSoundSourceCone(ISoundSource* sourcePtr, float innerAngle, float outerAngle)
{
    // Not virtual; called directly.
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

void SetClientSoundSourceType(ISoundSource* sourcePtr, int type)
{
    // A plain store into the source's Type. sourcePtr must not be null.
    static_cast<CSoundSource*>(sourcePtr)->Type = type;
}

// Advance the fade in power ratios. A negative time leaves the output untouched.
// Retail: 0x00427940
bool ClientSoundFadeDB(float fromDB, float toDB, float dt, float* remaining, float* outDB)
{
    if (*remaining < 0.0f)
        return false;

    // Stored as a float, the x87 value kept for the test.
    double const newRemaining = (double)(*remaining) - (double)dt;
    *remaining = (float)newRemaining;
    if (!(newRemaining > 0.0))
    {
        *remaining = NO_FADE_TIME;
        *outDB = toDB;
        return true;
    }

    double const k = (double)DB_TO_LN_POWER;
    double const from = exp((double)fromDB * k);
    double const to = exp((double)toDB * k);
    double const linear =
        from + (to - from) * ((double)dt / (newRemaining + (double)dt));

    // NaN takes SILENCE_DB too.
    if (!(linear > (double)SILENCE_POWER_RATIO))
    {
        *outDB = SILENCE_DB;
        return true;
    }
    *outDB = (float)(log10(linear) * 10.0);
    return true;
}
