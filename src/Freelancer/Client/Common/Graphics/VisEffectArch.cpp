// Reads the effect archetypes from the effects ini files and finds them by nickname.
//
// Retail: freelancer.exe, Client\cmn\VisEffectArch.cpp, EffectArch.cpp and ALELib.cpp.

#include "VisEffectArch.h"

#include "Alchemy/Alchemy.h"
#include "Common/CliArch.h"
#include "Common/FLIDMaker.h"
#include "Common/INIColor.h"
#include "Common/INIReader.h"
#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "Space/Effects/EffectTypes.h"
#include "Common/Audio/ClientSoundArch.h"
#include "ReadFile/ReadFile.h"
#include "Decomp/TextOrEmpty.h"

#include <cstddef>
#include <map>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

BeamEffectArch* FindBeamEffectArchByNickname(char const* nickname);
VisEffectArch* FindVisEffectByNickname(char const* nickname);
EffectArch* FindEffectArch(unsigned const* nicknameID);

namespace
{
    const float BRIGHT_MIN = 0.01f;
    const float BRIGHT_MAX = 1.0f;

    // The four letters and the terminator.
    const int MATCH_LENGTH = 5;

    const int ALE_RELEASE_UNKNOWN = -1;

    const int ALE_FIRST_HANDLE = 1;

    // By nickname id. The map owns the archetypes.
    std::map<unsigned, EffectArch*> s_EffectArchs;

    bool s_FXRuntimeBound = false;

    char const* EffectArchNickname(EffectArch const* arch)
    {
        IDString name;
        name.ID = arch->NicknameID;
        return name.GetString();
    }

    struct ALENameLess
    {
        bool operator()(std::string const& a, std::string const& b) const
        {
            return _stricmp(a.c_str(), b.c_str()) < 0;
        }
    };

    struct ALELibEntry
    {
        int RefCount;
        int Handle;
    };

    std::map<std::string, ALELibEntry, ALENameLess> s_ALELib;
    int s_ALELibNextHandle = ALE_FIRST_HANDLE;

    // By nickname, without regard to case. ~VisEffectArch uses s_ALELib and the material cache, so
    // both must be constructed before this map: s_ALELib is defined above, and MaterialLib.cpp is
    // linked before this file (see the note in Freelancer.vcxproj).
    std::map<std::string, VisEffectArch, ALENameLess> s_VisEffects;

    // By nickname, without regard to case.
    std::map<std::string, BeamEffectArch, ALENameLess> s_BeamArches;

    void CopyZ(char* dest, int destChars, char const* src)
    {
        if (dest == nullptr || destChars <= 0)
            return;
        if (src == nullptr)
        {
            dest[0] = '\0';
            return;
        }
        strncpy(dest, src, (size_t)(destChars - 1));
        dest[destChars - 1] = '\0';
    }

    // Compares at most five characters.
    bool Match5(char const* value, char const* literal)
    {
        if (value == nullptr || literal == nullptr)
            return false;
        int remain = MATCH_LENGTH;
        char const* a = value;
        char const* b = literal;
        bool equal = true;
        while (remain != 0)
        {
            remain -= 1;
            equal = (*a == *b);
            if (!equal)
                break;
            a += 1;
            b += 1;
        }
        return equal;
    }

    // Retail: 0x0042ed30
    BeamEffectArch* BeamArchFindOrInsert(char const* nickname)
    {
        // An existing entry keeps its values.
        std::map<std::string, BeamEffectArch, ALENameLess>::iterator found =
            s_BeamArches.find(std::string(nickname));
        if (found != s_BeamArches.end())
            return &found->second;
        BeamEffectArch defaults;
        defaults.InitDefaults();
        std::pair<std::map<std::string, BeamEffectArch, ALENameLess>::iterator, bool> inserted =
            s_BeamArches.insert(
                std::pair<std::string const, BeamEffectArch>(std::string(nickname), defaults));
        return &inserted.first->second;
    }

    // Returns false when the section has no nickname.
    // Retail: 0x0042e850
    bool LoadBeamSection(INIReader* reader)
    {
        BeamEffectArch* current = nullptr;
        bool haveValue = reader->ReadValue();
        while (haveValue)
        {
            if (reader->IsValue("nickname"))
            {
                char* const nick = StringAlloc(reader->GetValueString(), false);
                current = BeamArchFindOrInsert(nick);
                current->Nickname = nick;
                if (reader->IsHeader("BeamSpear"))
                    current->SegmentMode = BeamEffectArch::SEGMENT_SPEAR;
                else if (reader->IsHeader("BeamBolt"))
                    current->SegmentMode = BeamEffectArch::SEGMENT_BOLT;
            }
            else if (current != nullptr)
            {
                current->ParseValue(reader);
            }
            haveValue = reader->ReadValue();
        }
        if (current != nullptr)
            current->Clamp();
        return current != nullptr;
    }

    void FormatEffectArchMiss(char const* format, char const* a, char const* b)
    {
        char buffer[0x2000];
        _snprintf(buffer, sizeof(buffer), format, a, b);
    }

    void LoadEffectSection(INIReader* reader, bool reload)
    {
        EffectArch* const arch = new EffectArch;
        while (reader->ReadValue())
            arch->ParseValue(reader);

        std::pair<std::map<unsigned, EffectArch*>::iterator, bool> const inserted =
            s_EffectArchs.insert(std::make_pair(arch->NicknameID, arch));
        if (inserted.second)
            return;

        if (reload)
        {
            inserted.first->second->Merge(arch);
        }
        else
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: [Effect] nickname = %s value is not unique. Aborted "
                  "second version.",
                  __FILE__, __LINE__, EffectArchNickname(arch));
        }

        delete arch;
    }

    // Retail: 0x0042e290
    void VisEffectBindFXRuntime()
    {
        if (s_FXRuntimeBound)
            return;
        s_FXRuntimeBound = true;
        if (DALib::g_FxRuntime == nullptr)
            return;
        DALib::g_FxRuntime->BindUnknown(DALib::g_Alchemy);
        DALib::g_FxRuntime->BindAlchemy(DALib::g_Alchemy);
        DALib::g_FxRuntime->BindEffectLibrary(DALib::g_FxEffectLibrary);
    }

    // Retail: 0x0042e2f0
    void VisEffectUnbindFXRuntime()
    {
        if (DALib::g_Alchemy != nullptr)
            DALib::g_Alchemy->ClearNodeLibrary();
        if (DALib::g_FxEffectLibrary != nullptr)
            DALib::g_FxEffectLibrary->ClearEffects();
        s_FXRuntimeBound = false;
    }

    // Values before the nickname are ignored. Returns false when the section has no nickname.
    // Retail: 0x0042dc40
    bool VisEffectLoadSection(INIReader* reader)
    {
        VisEffectArch* entry = nullptr;

        bool haveValue = reader->ReadValue();
        while (haveValue)
        {
            if (reader->IsValue("nickname"))
            {
                char const* const nick = StringAlloc(reader->GetValueString(), false);
                entry = &s_VisEffects[std::string(nick)];
                entry->Nickname = nick;
            }
            else if (entry != nullptr)
            {
                if (reader->IsValue("effect_crc"))
                {
                    entry->EffectCRC = (unsigned long)reader->GetValueInt(0);
                }
                else if (reader->IsValue("has_alpha"))
                {
                    entry->Translucent = reader->GetValueBool(0);
                }
                else if (reader->IsValue("alchemy"))
                {
                    CopyZ(entry->AlchemyPath, MAX_PATH, reader->GetValueString());
                }
                else if (reader->IsValue("textures"))
                {
                    char const* const texture = reader->GetValueString();
                    entry->Textures.push_back(std::string(TextOrEmpty(texture)));
                }
            }
            haveValue = reader->ReadValue();
        }
        return entry != nullptr;
    }
} // namespace

unsigned EffectArch::ColorDword() const
{
    return ((unsigned)LgtColorA << 24) |
           ((unsigned)LgtColorB << 16) |
           ((unsigned)LgtColorG << 8) |
           (unsigned)LgtColorR;
}

unsigned EffectArch::FlagsDword() const
{
    return (unsigned)Flags |
           ((unsigned)FlagsHigh[0] << 8) |
           ((unsigned)FlagsHigh[1] << 16) |
           ((unsigned)FlagsHigh[2] << 24);
}

// Retail: 0x0040eac0
int EffectArchLoadINI(char const* path, bool reload)
{
    VisEffectBindFXRuntime();

    size_t const oldCount = s_EffectArchs.size();

    INIReader reader;
    if (reader.Open(path, false) && reader.ReadHeader())
    {
        do
        {
            if (reader.IsHeader("Effect"))
            {
                LoadEffectSection(&reader, reload);
            }
            else if (reader.IsHeader("EffectLOD"))
            {
                LoadEffectLODSection(&reader);
            }
            else if (reader.IsHeader("EffectType"))
            {
                LoadEffectTypeSection(&reader);
            }
            else if (reader.IsHeader("VisEffect"))
            {
                VisEffectLoadSection(&reader);
            }
            else if (reader.IsHeader("BeamSpear") || reader.IsHeader("BeamBolt"))
            {
                LoadBeamSection(&reader);
            }
        } while (reader.ReadHeader());
    }

    return (int)(s_EffectArchs.size() - oldCount);
}

// Retail: 0x0040e250
EffectArch::EffectArch()
{
    EffectType = 0;
    NicknameID = 0;
    VisEffect = nullptr;
    VisEffectName = nullptr;
    VisGeneric = nullptr;
    VisBeam = nullptr;
    SndEffect = nullptr;
    LgtEffectLen = 0;
    LgtEffect[0] = '\0';
    LgtRangeScale = 1.0f;
    LgtTimeScale = 1.0f;
    LgtRadius = 0.0f;
    LgtColorR = 0xff;
    LgtColorG = 0xff;
    LgtColorB = 0xff;
    LgtColorA = 0xff;
    Flags = 0;
    FlagsHigh[0] = 0;
    FlagsHigh[1] = 0;
    FlagsHigh[2] = 0;
    RefCount = 0;
}

// Retail: 0x0040e2a0
EffectArch::~EffectArch()
{
    int dangling = RefCount;
    if (dangling <= 0)
        return;
    g_Fdump(FDUMP_WARNING,
          "%s(%d) : *** WARNING: Destroying effect archetype (%s) with %d dangling references. "
          "See SSTEVENS",
          __FILE__, __LINE__, EffectArchNickname(this), dangling);
    while (dangling > 0)
    {
        Release();
        --dangling;
    }
}

// Retail: 0x0040e300
bool EffectArch::ParseValue(INIReader* reader)
{
    if (reader->IsValue("nickname"))
    {
        NicknameID = CreateNicknameID(reader->GetValueString());
        return true;
    }
    if (reader->IsValue("effect_type"))
    {
        int const typeIndex = EffectTypeIndexFromName(reader->GetValueString());
        if (typeIndex == EFFECT_TYPE_COUNT)
        {
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: %s: [Effect] %s has the unknown effect type %s; the line "
                    "is left out\n",
                    __FILE__, __LINE__, reader->GetFileName(), EffectArchNickname(this),
                    reader->GetValueString());
            return true;
        }
        EffectType = typeIndex;
        EffectTypeInfo const* const info = EffectTypeInfoByIndex(typeIndex);
        if (info == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: EffectTypeInfo missing for EffectType (%d)",
                  __FILE__, __LINE__, EffectType);
            return true;
        }
        if (info->RunTime < 0.0f)
            Flags = (unsigned char)(Flags | EFFECT_ARCH_FLAG_LOOPING);
        else
            Flags = (unsigned char)(Flags & ~EFFECT_ARCH_FLAG_LOOPING);
        return true;
    }
    if (reader->IsValue("vis_effect"))
    {
        char const* const name = StringAlloc(reader->GetValueString(), false);
        VisEffect = FindVisEffectByNickname(name);
        if (VisEffect != nullptr)
            VisEffectName = VisEffect->Nickname;
        if (VisEffect == nullptr)
        {
            FormatEffectArchMiss("[Effect] %s couldn't find [VisEffect] %s.",
                                 EffectArchNickname(this), name);
        }
        return true;
    }
    if (reader->IsValue("vis_generic"))
    {
        char const* const name = StringAlloc(reader->GetValueString(), false);
        VisGeneric = FindVisEffectByNickname(name);
        if (VisGeneric == nullptr)
        {
            FormatEffectArchMiss("[Effect] %s couldn't find [VisEffect] %s.",
                                 EffectArchNickname(this), name);
        }
        return true;
    }
    if (reader->IsValue("vis_beam"))
    {
        char const* const name = StringAlloc(reader->GetValueString(), false);
        VisBeam = FindBeamEffectArchByNickname(name);
        if (VisBeam == nullptr)
        {
            FormatEffectArchMiss("[Effect] %s couldn't find [VisBeam] %s.",
                                 EffectArchNickname(this), name);
        }
        return true;
    }
    if (reader->IsValue("snd_effect"))
    {
        char const* const name = reader->GetValueString();
        IDString soundID;
        soundID.ID = CreateID(name);
        SndEffect = LookupClientSoundArch(&soundID);
        if (SndEffect == nullptr)
        {
            char const* const soundText = soundID.GetLogString();
            FormatEffectArchMiss("[Effect] %s couldn't find [Sound] %s.",
                                 EffectArchNickname(this), soundText);
        }
        return true;
    }
    if (reader->IsValue("lgt_effect"))
    {
        char const* const name = reader->GetValueString();
        if (name == nullptr)
        {
            LgtEffectLen = 0;
            LgtEffect[0] = '\0';
            return true;
        }
        size_t len = strlen(name);
        if (len >= sizeof(LgtEffect))
            len = sizeof(LgtEffect) - 1;
        memcpy(LgtEffect, name, len);
        LgtEffect[len] = '\0';
        LgtEffectLen = (unsigned)len;
        return true;
    }
    if (reader->IsValue("lgt_range_scale"))
    {
        LgtRangeScale = reader->GetValueFloat(0);
        return true;
    }
    if (reader->IsValue("lgt_time_scale"))
    {
        LgtTimeScale = reader->GetValueFloat(0);
        return true;
    }
    if (reader->IsValue("lgt_radius"))
    {
        LgtRadius = reader->GetValueFloat(0);
        return true;
    }
    if (!reader->IsValue("lgt_color"))
        return false;

    LgtColorR = (unsigned char)(long)reader->GetValueFloat(0);
    LgtColorG = (unsigned char)(long)reader->GetValueFloat(1);
    LgtColorB = (unsigned char)(long)reader->GetValueFloat(2);
    return true;
}

// The effect type, vis_generic and vis_beam keep the first definition.
// Retail: 0x0040e6e0
void EffectArch::Merge(EffectArch const* incoming)
{
    if (incoming->VisEffect != VisEffect)
    {
        char const* const newName =
            incoming->VisEffect != nullptr ? incoming->VisEffect->AlchemyPath : "NULL";
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s: 'vis_effect' changed to %s",
              __FILE__, __LINE__, EffectArchNickname(this), newName);
        VisEffect = incoming->VisEffect;
        VisEffectName = incoming->VisEffectName;
    }

    if (incoming->SndEffect != SndEffect)
    {
        char const* const newName =
            incoming->SndEffect != nullptr
                ? incoming->SndEffect->GetFileName()
                : "NULL";
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s: 'snd_effect' changed to %s",
              __FILE__, __LINE__, EffectArchNickname(this), newName);
        SndEffect = incoming->SndEffect;
    }

    if (strcmp(LgtEffect, incoming->LgtEffect) != 0)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s: 'lgt_effect.name' changed to %s.",
              __FILE__, __LINE__, LgtEffect, incoming->LgtEffect);
        size_t len = strlen(incoming->LgtEffect);
        if (len >= sizeof(LgtEffect))
            len = sizeof(LgtEffect) - 1;
        memmove(LgtEffect, incoming->LgtEffect, len);
        LgtEffect[len] = '\0';
        LgtEffectLen = (unsigned)len;
    }

    if (incoming->LgtRangeScale != LgtRangeScale)
    {
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: %.2f: 'lgt_effect.range_scale' changed to %.2f.",
              __FILE__, __LINE__, LgtRangeScale, incoming->LgtRangeScale);
        LgtRangeScale = incoming->LgtRangeScale;
    }
    if (incoming->LgtTimeScale != LgtTimeScale)
    {
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: %.2f: 'lgt_effect.time_scale' changed to %.2f.",
              __FILE__, __LINE__, LgtTimeScale, incoming->LgtTimeScale);
        LgtTimeScale = incoming->LgtTimeScale;
    }

    unsigned const oldColor = ColorDword();
    unsigned const newColor = incoming->ColorDword();
    if (newColor != oldColor)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %x: 'lgt_color_value' changed to %x.",
              __FILE__, __LINE__, oldColor, newColor);
        LgtColorR = incoming->LgtColorR;
        LgtColorG = incoming->LgtColorG;
        LgtColorB = incoming->LgtColorB;
        LgtColorA = incoming->LgtColorA;
    }

    if (incoming->LgtRadius != LgtRadius)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %2.f: 'lgt_radius' changed to %2.f.",
              __FILE__, __LINE__, LgtRadius, incoming->LgtRadius);
        LgtRadius = incoming->LgtRadius;
    }

    unsigned const oldFlags = FlagsDword();
    unsigned const newFlags = incoming->FlagsDword();
    if (newFlags == oldFlags)
        return;

    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %x: 'flags' changed to %x.", __FILE__, __LINE__, oldFlags, newFlags);
    Flags = incoming->Flags;
    FlagsHigh[0] = incoming->FlagsHigh[0];
    FlagsHigh[1] = incoming->FlagsHigh[1];
    FlagsHigh[2] = incoming->FlagsHigh[2];
}

// Retail: 0x0040ef30
void EffectArchShutdown()
{
    for (std::pair<unsigned const, EffectArch*> const& entry : s_EffectArchs)
        delete entry.second;
    s_EffectArchs.clear();

    VisEffectUnbindFXRuntime();
}

// Retail: 0x0042dd20
VisEffectArch* FindVisEffectByNickname(char const* nickname)
{
    std::map<std::string, VisEffectArch, ALENameLess>::iterator found =
        s_VisEffects.find(std::string(nickname));
    if (found == s_VisEffects.end())
        return nullptr;
    return &found->second;
}

// Retail: 0x0042e430
void BeamEffectArch::InitDefaults()
{
    Nickname = nullptr;
    SegmentMode = SEGMENT_SPEAR;
    UVModeV = HEAD_TEXTURE_STAR;
    UVModeU = TRAIL_TEXTURE_WIDE;
    // All values from ColorCore to the end are floats.
    int const floatCount =
        (int)((sizeof(BeamEffectArch) - offsetof(BeamEffectArch, ColorCore)) / sizeof(float));
    float* f = &ColorCore.r;
    for (int index = 0; index < floatCount; ++index)
        f[index] = 1.0f;
}

// The lengths are at least the core width, the brightness is in 0.01..1.
// Retail: 0x0042e920
void BeamEffectArch::Clamp()
{
    if (Radius0 < RadiusNear)
        Radius0 = RadiusNear;
    if (SegmentMode == SEGMENT_SPEAR)
    {
        if (Radius1 < RadiusNear)
            Radius1 = RadiusNear;
    }
    else if (SegmentMode == SEGMENT_BOLT)
    {
        if (Radius1 < SecCoreWidth)
            Radius1 = SecCoreWidth;
    }
    if (RadiusTip < RadiusNear)
        RadiusTip = RadiusNear;

    if (IntensityScale0 < BRIGHT_MIN)
    {
        IntensityScale0 = BRIGHT_MIN;
    }
    else if (IntensityScale0 > BRIGHT_MAX)
    {
        IntensityScale0 = BRIGHT_MAX;
    }

    if (IntensityScale1 < BRIGHT_MIN)
    {
        IntensityScale1 = BRIGHT_MIN;
        return;
    }
    if (IntensityScale1 > BRIGHT_MAX)
    {
        IntensityScale1 = BRIGHT_MAX;
    }
}

// Retail: 0x0042e4a0
bool BeamEffectArch::ParseValue(INIReader* reader)
{
    if (reader->IsValue("tip_color"))
    {
        ColorCore = ReadColor255(*reader);
        return true;
    }
    if (reader->IsValue("tail_color"))
    {
        ColorMid = ReadColor255(*reader);
        return true;
    }
    if (reader->IsValue("core_color"))
    {
        ColorOuter = ReadColor255(*reader);
        return true;
    }
    if (reader->IsValue("sec_core_color"))
    {
        ColorBand1 = ReadColor255(*reader);
        return true;
    }
    if (reader->IsValue("outter_color"))
    {
        ColorTip = ReadColor255(*reader);
        return true;
    }
    if (reader->IsValue("sec_outter_color"))
    {
        ColorBand2 = ReadColor255(*reader);
        return true;
    }
    if (reader->IsValue("tip_length"))
    {
        Radius0 = reader->GetValueFloat(0);
        return true;
    }
    if (reader->IsValue("tail_length"))
    {
        Radius1 = reader->GetValueFloat(0);
        return true;
    }
    if (reader->IsValue("core_length"))
    {
        RadiusMid = reader->GetValueFloat(0);
        return true;
    }
    if (reader->IsValue("core_width"))
    {
        RadiusNear = reader->GetValueFloat(0);
        return true;
    }
    if (reader->IsValue("sec_core_width"))
    {
        SecCoreWidth = reader->GetValueFloat(0);
        return true;
    }
    if (reader->IsValue("head_brightness"))
    {
        IntensityScale0 = reader->GetValueFloat(0);
        return true;
    }
    if (reader->IsValue("trail_brightness"))
    {
        IntensityScale1 = reader->GetValueFloat(0);
        return true;
    }
    if (reader->IsValue("flash_size"))
    {
        RadiusNearAlt = reader->GetValueFloat(0);
        return true;
    }
    if (reader->IsValue("head_width"))
    {
        RadiusTip = reader->GetValueFloat(0);
        return true;
    }
    if (reader->IsValue("head_texture"))
    {
        // Anything other than ball is star.
        char const* value = reader->GetValueString();
        if (!Match5(value, "star") && Match5(value, "ball"))
            UVModeV = HEAD_TEXTURE_BALL;
        else
            UVModeV = HEAD_TEXTURE_STAR;
        return true;
    }
    if (!reader->IsValue("trail_texture"))
        return false;

    // Anything other than thin is wide.
    char const* value = reader->GetValueString();
    if (!Match5(value, "wide") && Match5(value, "thin"))
        UVModeU = TRAIL_TEXTURE_THIN;
    else
        UVModeU = TRAIL_TEXTURE_WIDE;
    return true;
}

// Retail: 0x0042e9e0
BeamEffectArch* FindBeamEffectArchByNickname(char const* nickname)
{
    std::map<std::string, BeamEffectArch, ALENameLess>::iterator found =
        s_BeamArches.find(std::string(nickname));
    if (found == s_BeamArches.end())
        return nullptr;
    return &found->second;
}

// Retail: 0x0040f080
EffectArch* FindEffectArch(unsigned const* nicknameID)
{
    std::map<unsigned, EffectArch*>::iterator const found = s_EffectArchs.lower_bound(*nicknameID);
    if (found == s_EffectArchs.end() || *nicknameID < found->first)
        return nullptr;
    return found->second;
}

// Retail: 0x0040e960
void EffectArch::AddRef(unsigned /*param1*/)
{
    if (VisEffect != nullptr)
        VisEffect->AddRef();
    if (SndEffect != nullptr)
        AcquireClientSoundArch(SndEffect);
    ++RefCount;
}

// Retail: 0x0040e990
void EffectArch::Release()
{
    if (VisEffect != nullptr)
        VisEffect->Release();
    if (SndEffect != nullptr)
        ReleaseClientSoundArch(SndEffect);
    --RefCount;
}

// A texture file that cannot be loaded is removed from the list.
// Retail: 0x0042e1d0
bool VisEffectArch::LoadTextures()
{
    bool ok = false;
    size_t index = 0;
    while (index != Textures.size())
    {
        Archetype::CliMaterialEntry* const slot =
            Archetype::ResolveMaterialEntry(Textures[index].c_str(), true,
                                            DEFAULT_TEXTURE_SIZE_LIMIT);
        ok = slot != nullptr;
        if (ok)
        {
            TextureSlots.push_back(slot);
            ++index;
        }
        else
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: [VisEffect] %s: Failed to load texture library: %s.  "
                  "Removing from txm list.",
                  __FILE__, __LINE__, "temp",
                  Textures[index].c_str());
            Textures.erase(Textures.begin() + (ptrdiff_t)index);
        }
    }
    return ok;
}

void VisEffectArch::ReleaseTextures()
{
    for (Archetype::CliMaterialEntry*& slot : TextureSlots)
        Archetype::ReleaseMaterialEntrySlot(&slot);
    TextureSlots.clear();
}

// Retail: 0x0042edb0
VisEffectArch::~VisEffectArch()
{
    if (RefCount > 0)
    {
        ReleaseTextures();
        ALELibRelease(ALEHandle);
        ALEHandle = ALE_NO_HANDLE;
    }
}

// Retail: 0x0042e080
bool VisEffectArch::AddRef()
{
    bool loaded = false;
    if (RefCount > 0)
    {
        RefCount += 1;
        return loaded;
    }

    if (TextureSlots.size() != Textures.size())
    {
        ReleaseTextures();
        LoadTextures();
    }

    // The use still counts.
    if (AlchemyPath[0] == '\0')
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              __FILE__, __LINE__,
              "[VisEffect]: Missing ale file name!");
        RefCount += 1;
        return loaded;
    }

    ALEHandle = ALELibLoad(AlchemyPath);
    if (ALEHandle != ALE_NO_HANDLE)
        loaded = true;
    RefCount += 1;
    return loaded;
}

// Retail: 0x0042e160
bool VisEffectArch::Release()
{
    RefCount -= 1;
    if (RefCount != 0)
        return false;

    ReleaseTextures();
    ALELibRelease(ALEHandle);
    ALEHandle = ALE_NO_HANDLE;
    return true;
}

// A file that was loaded before is not loaded again, even when nothing uses it now.
// Retail: 0x00401160
int ALELibLoad(char const* aleName)
{
    if (aleName[0] == '\0')
        return ALE_NO_HANDLE;

    int handle = ALE_NO_HANDLE;
    std::map<std::string, ALELibEntry, ALENameLess>::iterator found =
        s_ALELib.find(std::string(aleName));
    if (found != s_ALELib.end())
    {
        found->second.RefCount += 1;
        handle = found->second.Handle;
    }
    if (handle != ALE_NO_HANDLE)
        return handle;

    if (DALib::g_Alchemy == nullptr)
        return handle;

    FileSystemDesc desc;
    desc.Init(aleName, "FileSystem");

    IFileSystem* fsOut = nullptr;
    if (static_cast<IFileSystem*>(DALib::g_DataFileSystem)
            ->CreateInstance(&desc, reinterpret_cast<void**>(&fsOut)) == GR_OK)
    {
        IFileSystem* const filesys = fsOut;
        DALib::g_Alchemy->LoadNodeLibrary(filesys);
        DALib::g_FxEffectLibrary->LoadALE(filesys);

        handle = s_ALELibNextHandle;
        s_ALELibNextHandle += 1;
        ALELibEntry entry;
        entry.RefCount = 1;
        entry.Handle = handle;
        s_ALELib.insert(std::make_pair(std::string(aleName), entry));
    }
    else
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Failed to load %s.",
              __FILE__, __LINE__, aleName);
    }

    if (fsOut != nullptr)
        fsOut->Release();
    return handle;
}

// Retail: 0x00401300
int ALELibRelease(int handle)
{
    if (handle == ALE_NO_HANDLE)
        return ALE_RELEASE_UNKNOWN;

    std::map<std::string, ALELibEntry, ALENameLess>::iterator it = s_ALELib.begin();
    while (it != s_ALELib.end())
    {
        if (it->second.Handle == handle)
            break;
        ++it;
    }
    if (it == s_ALELib.end())
        return ALE_RELEASE_UNKNOWN;

    it->second.RefCount -= 1;
    int const count = it->second.RefCount;
    if (count < 0)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s ref count < 0!",
              __FILE__, __LINE__, it->first.c_str());
    }
    return count;
}

// The handle counter goes on, so old handles stay unknown.
// Retail: 0x00401380
int ALELibShutdown()
{
    int dangling = 0;
    for (auto& [name, entry] : s_ALELib)
    {
        if (entry.RefCount <= 0)
            continue;

        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: ALELib::Shutdown(): %s has %d dangling refs.",
              __FILE__, __LINE__, name.c_str(),
              entry.RefCount);
        ++dangling;
    }

    s_ALELib.clear();
    return dangling;
}
