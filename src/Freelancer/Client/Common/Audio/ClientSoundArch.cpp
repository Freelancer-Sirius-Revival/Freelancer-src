// The [Sound] archetypes of the client: the INI files, the wavs and the sound level of detail.
//
// Retail: freelancer.exe, Client\cmn\SoundArch.cpp.

#include "ClientSoundArch.h"
#include "ISound.h"
#include "SoundConfig.h"

#include "Common/CmnMisc.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Core/GameOptions.h"
#include "Core/PerfOptions.h"
#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "Decomp/TextOrEmpty.h"
#include "ReadFile/ReadFile.h"
#include "SoundManager/SoundManager.h"

#include <algorithm>
#include <float.h>
#include <map>
#include <stdlib.h>
#include <string>
#include <string.h>
#include <windows.h>
#include <wrl/client.h>

namespace
{
    const float DEFAULT_RANGE_MIN = 50.f;
    const float DEFAULT_RANGE_MAX = 300.f;
    // "range" with one value: the far end is this many times the near end.
    const float RANGE_MAX_FACTOR = 30.f;

    // A [Sound] archetype. m_Linked is the archetype that plays at the current sound level of
    // detail: this one, the one `lod1` or `lod2` names, or null for NONE. The use count, the wav
    // and the random pitch are those of the linked archetype.
    struct CClientSoundArch : Archetype::ISound
    {
        int GetSmArchID() override;
        char const* GetFileName() const override;
        SoundSourceType GetSourceType() const override;
        bool Acquire() override;
        int Release() override;
        int GetUseCount() override;
        int GetAttenuation() const override;
        float GetRangeMin() const override;
        float GetRangeMax() const override;
        bool IsStreamer() const override;
        bool Is2d() const override;
        float GetRandomPitch() override;
        Archetype::ISound* GetLinked() override;
        bool IsPitchBendable() const override;
        // Retail: 0x004b5010
        int GetPriority() const override { return 0; }
        unsigned GetID() override { return m_NicknameID; }

        void ResolveLOD(int lod);
        void Redefine(CClientSoundArch const& src, bool force);
        bool ParseValue(INIReader& reader);
        // Limit the values that were read, with a warning for a wrong one.
        void CheckValues();
        static void Register(CClientSoundArch const& arch, bool force);

        void ResetRange()
        {
            m_RangeMax = SOUND_NO_RANGE;
            m_RangeMin = SOUND_NO_RANGE;
        }
        void SetNickname(char const* nick) { m_NicknameID = CreateNicknameID(nick); }
        // category holds SOUND_PERSIST_ bits.
        bool IsPersistent(unsigned category) const { return (m_Persist & category) != 0; }

    private:
        // The archetype for this level of detail; null for silence.
        CClientSoundArch* FindLODTarget(int lod);
        // False when value is unknown.
        bool ParseType(char const* value);

        // The comments give the INI keys.
        unsigned m_NicknameID = 0;               // "nickname"
        std::string m_File;                      // "file"
        int m_SmArchID = NO_SM_ARCH_ID;
        float m_RangeMin = DEFAULT_RANGE_MIN;    // "range"
        float m_RangeMax = DEFAULT_RANGE_MAX;
        SoundSourceType m_Type = SOUND_SOURCE_SFX; // "type"
        signed char m_Attenuation = 0;           // "attenuation", dB
        signed char m_PitchRange = 0;            // "crv_pitch", percent; 0 for no random pitch
        bool m_PitchBendable = false;            // "pitch_bendable" or "crv_pitch"
        bool m_Streamer = false;                 // "streamer"
        bool m_Is2d = false;                     // "is_2d"
        unsigned m_Persist = 0;                  // "persistent", SOUND_PERSIST_ bits
        unsigned m_LOD[2] = {};                  // "lod1", "lod2"
        bool m_LODResolved = false;              // m_Linked is valid
        CClientSoundArch* m_Linked = nullptr;
        int m_UnlinkedUseCount = 0;              // uses while m_Linked is null
        int m_UseCount = 0;
    };

    // By nickname id. Other code keeps pointers to the archetypes.
    std::map<unsigned, CClientSoundArch> s_SoundArchs;

    // The sound_level_of_detail option; 0 uses every archetype itself.
    int s_SoundLOD = 0;
    // `lod1` or `lod2` with this name means silence.
    unsigned const SOUND_NONE_ID = CreateID("NONE");

    // Retail: 0x0042bee0
    int CClientSoundArch::GetSmArchID()
    {
        if (GetLinked() == this)
            return m_SmArchID;
        if (m_Linked != nullptr)
            return m_Linked->GetSmArchID();
        return NO_SM_ARCH_ID;
    }

    // Null without a file.
    // Retail: 0x0042adc0
    char const* CClientSoundArch::GetFileName() const
    {
        return m_File.empty() ? nullptr : m_File.c_str();
    }

    // Retail: 0x0042add0
    SoundSourceType CClientSoundArch::GetSourceType() const
    {
        return m_Type;
    }

    // Retail: 0x0042b910
    int CClientSoundArch::GetUseCount()
    {
        if (GetLinked() == this)
            return m_UseCount;
        if (m_Linked != nullptr)
            return m_Linked->GetUseCount();
        return m_UnlinkedUseCount;
    }

    // Retail: 0x0042ade0
    int CClientSoundArch::GetAttenuation() const
    {
        return m_Attenuation;
    }

    // Retail: 0x0042adf0
    float CClientSoundArch::GetRangeMin() const
    {
        return m_RangeMin;
    }

    // Retail: 0x0042ae00
    float CClientSoundArch::GetRangeMax() const
    {
        return m_RangeMax;
    }

    // Retail: 0x0042ae10
    bool CClientSoundArch::IsStreamer() const
    {
        return m_Streamer;
    }

    // Retail: 0x0042ae20
    bool CClientSoundArch::Is2d() const
    {
        return m_Is2d;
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
        if (m_PitchRange <= 0)
            return 0.f;
        return (float)(rand() % (2 * m_PitchRange + 1) - m_PitchRange);
    }

    // Retail: 0x0042ae30
    bool CClientSoundArch::IsPitchBendable() const
    {
        return m_PitchBendable;
    }

    CClientSoundArch* CClientSoundArch::FindLODTarget(int lod)
    {
        if (lod <= 0)
            return this;
        // optlist.ini can give a level outside the range; it uses the last one.
        lod = std::clamp(lod, 1, (int)_countof(m_LOD));
        IDString lodName;
        lodName.ID = m_LOD[lod - 1];
        if (lodName.ID == 0 || lodName.ID == m_NicknameID)
            return this;
        if (lodName.ID == SOUND_NONE_ID)
            return nullptr;

        CClientSoundArch* const target = static_cast<CClientSoundArch*>(LookupClientSoundArch(&lodName));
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
        return target;
    }

    // The flag is set first, because Release, Acquire and GetUseCount below call GetLinked.
    // Retail: 0x0042bf90
    void CClientSoundArch::ResolveLOD(int lod)
    {
        m_LODResolved = true;
        if (m_Linked == nullptr)
            m_Linked = this;

        CClientSoundArch* const target = FindLODTarget(lod);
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
        if (!m_LODResolved)
            ResolveLOD(s_SoundLOD);
        return m_Linked;
    }

    // parentFs null means the DATA folder. Null when the file cannot be opened.
    Microsoft::WRL::ComPtr<IDAComponent> OpenWavFileSystem(char const* relPath, IFileSystem* parentFs)
    {
        FileSystemDesc desc;
        desc.Init(relPath, "FileSystem");
        desc.Implementation = parentFs != nullptr ? "UTF" : "DOS";

        IFileSystem* const parent = parentFs != nullptr ? parentFs : DALib::g_DataFileSystem;
        Microsoft::WRL::ComPtr<IDAComponent> wav;
        if (parent->CreateInstance(&desc, reinterpret_cast<void**>(wav.GetAddressOf())) != GR_OK)
            return nullptr;
        return wav;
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
            if (m_UseCount == 0 && m_SmArchID != NO_SM_ARCH_ID)
            {
                DALib::g_Sound->DestroyArchetype(m_SmArchID);
                m_SmArchID = NO_SM_ARCH_ID;
            }
            return m_UseCount;
        }
        if (m_Linked != nullptr)
            return m_Linked->Release();
        if (m_UnlinkedUseCount != 0)
            --m_UnlinkedUseCount;
        return m_UnlinkedUseCount;
    }

    // With the same file and without force, the loaded wav stays. Otherwise the uses are released
    // and taken again, which loads the new wav.
    // Retail: 0x0042bc70
    void CClientSoundArch::Redefine(CClientSoundArch const& src, bool force)
    {
        if (!force && m_File == src.m_File)
        {
            int const keepSmArchID = m_SmArchID;
            *this = src;
            m_SmArchID = keepSmArchID;
            return;
        }
        int const uses = GetUseCount();
        for (int index = 0; index < uses; ++index)
            Release();
        *this = src;
        for (int index = 0; index < uses; ++index)
            Acquire();
    }

    // Add arch to the registry, or redefine the archetype of the same nickname. The second of two
    // nicknames with the same id is refused.
    // Retail: 0x0042aef0
    void CClientSoundArch::Register(CClientSoundArch const& arch, bool force)
    {
        std::map<unsigned, CClientSoundArch>::iterator const found = s_SoundArchs.find(arch.m_NicknameID);
        if (found == s_SoundArchs.end())
        {
            s_SoundArchs.insert({arch.m_NicknameID, arch});
            return;
        }

        CClientSoundArch& existing = found->second;
        IDString id;
        id.ID = arch.m_NicknameID;
        IDString existingID;
        existingID.ID = existing.m_NicknameID;
        if (_stricmp(existingID.GetString(), id.GetString()) != 0)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Sound nickname collision (%s) and (%s)\n",
                  __FILE__, __LINE__, existingID.GetLogString(), id.GetLogString());
            return;
        }
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Redefining sound '%s'.\n", __FILE__, __LINE__, id.GetLogString());
        existing.Redefine(arch, force);
    }

    bool CClientSoundArch::ParseType(char const* value)
    {
        struct TypeName
        {
            char const* Name;
            SoundSourceType Type;
        };
        static TypeName const TYPES[] = {
            {"normal", SOUND_SOURCE_SFX},
            {"interface", SOUND_SOURCE_INTERFACE},
            {"voice", SOUND_SOURCE_VOICE},
            {"music", SOUND_SOURCE_MUSIC},
            {"ambience", SOUND_SOURCE_AMBIENT},
        };
        for (TypeName const& type : TYPES)
        {
            if (_stricmp(value, type.Name) == 0)
            {
                m_Type = type.Type;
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
            m_File = TextOrEmpty(reader.GetValueString());
            return true;
        }
        if (reader.IsValue("attenuation"))
        {
            m_Attenuation = (signed char)(int)reader.GetValueFloat(0);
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
                m_Persist = SOUND_PERSIST_SPACE;
            else if (_stricmp("gameflow", value) == 0)
                m_Persist = SOUND_PERSIST_GAMEFLOW;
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
            m_Streamer = reader.GetValueBool(0);
            return true;
        }
        if (reader.IsValue("is_2d"))
        {
            m_Is2d = reader.GetValueBool(0);
            return true;
        }
        if (reader.IsValue("pitch_bendable"))
        {
            m_PitchBendable = reader.GetValueBool(0);
            return true;
        }
        if (reader.IsValue("crv_pitch"))
        {
            m_PitchBendable = true;
            m_PitchRange = (signed char)(int)reader.GetValueFloat(0);
            return true;
        }
        if (reader.IsValue("lod1"))
        {
            // Also the value of "lod2" when that key is missing.
            m_LOD[0] = CreateID(reader.GetValueString());
            m_LOD[1] = m_LOD[0];
            return true;
        }
        if (reader.IsValue("lod2"))
        {
            m_LOD[1] = CreateID(reader.GetValueString());
            return true;
        }
        return false;
    }

    void CClientSoundArch::CheckValues()
    {
        int const clamped = std::clamp((int)m_Attenuation, (int)SILENCE_DB, 0);
        if (clamped != m_Attenuation)
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: sound \"%s\" has attenuation out of valid range "
                  "(0, -96)\n",
                  __FILE__, __LINE__, m_File.c_str());
        }
        m_Attenuation = (signed char)clamped;

        if (m_RangeMin < 0.0f)
        {
            ResetRange();
        }
        else if (m_RangeMin >= m_RangeMax && !_isnan(m_RangeMin) && !_isnan(m_RangeMax))
        {
            IDString id;
            id.ID = m_NicknameID;
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Sound archetype '%s' has invalid range.\n",
                  __FILE__, __LINE__, id.GetLogString());
        }
    }
} // namespace

// Retail: 0x0042b030
int LoadClientSoundArchINI(char const* fullPath, bool force)
{
    size_t const oldCount = s_SoundArchs.size();

    INIReader reader;
    if (reader.Open(fullPath, false))
    {
        reader.WarnUnknownNames();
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

            if (scratch.GetID() == 0)
            {
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: Sound has no nickname.  Skipping. Filename(%s) "
                      "IniFile(%s).",
                      __FILE__, __LINE__, TextOrEmpty(scratch.GetFileName()),
                      fullPath);
                continue;
            }
            scratch.CheckValues();
            CClientSoundArch::Register(scratch, force);
        }
    }

    return (int)(s_SoundArchs.size() - oldCount);
}

// Retail: 0x0042ae40
Archetype::ISound* LookupClientSoundArch(IDString const* id)
{
    if (!id->IsEmpty())
    {
        std::map<unsigned, CClientSoundArch>::iterator const found = s_SoundArchs.find(id->ID);
        if (found != s_SoundArchs.end())
            return &found->second;
    }
    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: unknown Sound archetype '%s'\n", __FILE__, __LINE__,
          id->GetLogString());
    return nullptr;
}

// Retail: 0x0042acb0
void PreloadClientSoundArchesByCategory(unsigned mask)
{
    for (auto& [id, arch] : s_SoundArchs)
    {
        if (arch.IsPersistent(mask) && arch.GetSmArchID() == NO_SM_ARCH_ID)
            arch.Acquire();
    }
}

// Retail: 0x0042ad30
void UnloadClientSoundArchesByCategory(unsigned mask)
{
    // An archetype that the preload did load has a wav now and keeps its use.
    for (auto& [id, arch] : s_SoundArchs)
    {
        if (arch.IsPersistent(mask) && arch.GetSmArchID() == NO_SM_ARCH_ID)
            arch.Release();
    }
}

// Retail: 0x0042b4d0
void ShutdownClientSoundArch()
{
    for (auto& [id, arch] : s_SoundArchs)
    {
        while (arch.Release() != 0)
        {
        }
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

// Retail: 0x0042b5e0
int CreateSoundArchWav(Archetype::ISound const* arch, IFileSystem* parentFs)
{
    if (DALib::g_Sound == nullptr || DALib::g_DataFileSystem == nullptr)
        return NO_SM_ARCH_ID;

    char const* const relPath = arch->GetFileName();

    // The wav is opened as a file system of its own, which can lie inside the .utf of a voice
    // profile.
    Microsoft::WRL::ComPtr<IDAComponent> const wav = OpenWavFileSystem(relPath, parentFs);
    int smID = NO_SM_ARCH_ID;
    if (wav == nullptr)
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
        smID = DALib::g_Sound->CreateArchetypeFromWav(wav.Get(), flags);
    }

    if (smID == NO_SM_ARCH_ID)
    {
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: Failed to create archetype for sound filename \"%s\"\n",
              __FILE__, __LINE__, relPath);
    }
    return smID;
}

void DestroyClientSoundWav(int smArchID)
{
    DALib::g_Sound->DestroyArchetype(smArchID);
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
    for (auto& [id, arch] : s_SoundArchs)
        arch.ResolveLOD(s_SoundLOD);
}
