// The [VisEffect] archetypes, and the beams and bolts of [BeamSpear] and [BeamBolt].
//
// Retail: freelancer.exe, Client\cmn\VisEffectArch.cpp.

#include "VisEffectArch.h"

#include "ALELib.h"
#include "Common/CliArch.h"
#include "Common/FLIDMaker.h"
#include "Common/INIColor.h"
#include "Common/INIReader.h"
#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "Decomp/TextOrEmpty.h"

#include <cstddef>
#include <map>
#include <string.h>

namespace
{
    const float BRIGHT_MIN = 0.01f;
    const float BRIGHT_MAX = 1.0f;

    // The four letters and the terminator.
    const int MATCH_LENGTH = 5;

    struct ALENameLess
    {
        bool operator()(std::string const& a, std::string const& b) const
        {
            return _stricmp(a.c_str(), b.c_str()) < 0;
        }
    };

    // By nickname, without regard to case. ~VisEffectArch uses the list of .ale files and the
    // material cache, so both must be constructed before this map: ALELib.cpp and MaterialLib.cpp are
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
} // namespace

// Retail: 0x0042e850
bool BeamEffectLoadSection(INIReader* reader)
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
