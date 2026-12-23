// The [Effect] archetypes, and the reading of the effects ini files.
//
// Retail: freelancer.exe, Client\cmn\EffectArch.cpp.

#include "EffectArch.h"

#include "VisEffectArch.h"
#include "Alchemy/Alchemy.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Common/CliArch.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "Space/Effects/EffectTypes.h"

#include <map>
#include <stdio.h>
#include <string.h>

namespace
{
    // By nickname id. The map owns the archetypes.
    std::map<unsigned, EffectArch*> s_EffectArchs;

    bool s_FXRuntimeBound = false;

    char const* EffectArchNickname(EffectArch const* arch)
    {
        IDString name;
        name.ID = arch->NicknameID;
        return name.GetString();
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
                BeamEffectLoadSection(&reader);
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

// Retail: 0x0040f080
EffectArch* FindEffectArch(unsigned const* nicknameID)
{
    std::map<unsigned, EffectArch*>::iterator const found = s_EffectArchs.lower_bound(*nicknameID);
    if (found == s_EffectArchs.end() || *nicknameID < found->first)
        return nullptr;
    return found->second;
}

// Retail: 0x0040e960
void EffectArch::AddRef()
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
