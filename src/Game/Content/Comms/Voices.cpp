// Loaders and lookups of the voice line durations and the voice properties declared in
// Voices.h.
//
// Retail: Content.dll.

#include "Voices.h"

#include "Gcs.h"
#include "Common/INIReader.h"
#include "Decomp/Vc6Sort.h"
#include "DACOM/DACOM.h"
#include "Server/Pub.h"

#include <algorithm>
#include <cstring>
#include <utility>
#include <vector>

// Types, variables and helpers local to this file.
namespace
{
    // One [Sound] line.
    struct VoiceLine
    {
        VoiceProfileID VoiceID;
        VoiceLineID MsgID;
        float Duration;
    };

    // Sorted by VoiceID, then MsgID.
    std::vector<VoiceLine> s_VoiceLines;
    std::vector<VoiceProperties> s_VoiceProperties;

    bool VoiceLineLess(VoiceLine const& left, VoiceLine const& right)
    {
        if (left.VoiceID < right.VoiceID)
            return true;
        if (left.VoiceID > right.VoiceID)
            return false;
        return left.MsgID < right.MsgID;
    }

    // The words of supports_roles.
    struct VoiceRoleName
    {
        char const* Name;
        unsigned int Flags;
    };

    constexpr VoiceRoleName VOICE_ROLE_NAMES[] = {
        {"combat_lev_1", VOICE_ROLE_COMBAT_LEV_1},
        {"combat_lev_2", VOICE_ROLE_COMBAT_LEV_2},
        {"combat_lev_3", VOICE_ROLE_COMBAT_LEV_3},
        {"scan", VOICE_ROLE_SCAN},
        {"hail_hailee", VOICE_ROLE_HAIL_HAILEE},
        {"hail_dock", VOICE_ROLE_HAIL_DOCK},
        {"dockrequest_dock", VOICE_ROLE_DOCKREQUEST_DOCK},
        {"dockrequest_docker", VOICE_ROLE_DOCKREQUEST_DOCKER},
        {"behavior", VOICE_ROLE_BEHAVIOR},
        {"misc_chatter", VOICE_ROLE_MISC_CHATTER},
        {"fidget", VOICE_ROLE_FIDGET},
        {"combat_dock", VOICE_ROLE_COMBAT_DOCK},
        {"random_mission_ship", VOICE_ROLE_RANDOM_MISSION_SHIP},
        {"mission_commission", VOICE_ROLE_MISSION_COMMISSION},
    };

    // 0 for an unknown name. Case-sensitive.
    unsigned int GetVoiceRoleFlags(char const* name)
    {
        for (VoiceRoleName const& role : VOICE_ROLE_NAMES)
        {
            if (strcmp(role.Name, name) == 0)
                return role.Flags;
        }
        return 0;
    }
} // namespace

// Each [Sound] belongs to the [Voice] before it. Returns the size of the whole table.
// Retail: 0x06f67840
int __cdecl LoadVoiceLines(INIReader* reader)
{
    VoiceProfileID voiceID = NO_VOICE_ID;

    while (reader->ReadHeader())
    {
        if (reader->IsHeader("Voice"))
        {
            while (reader->ReadValue())
            {
                if (reader->IsValue("nickname"))
                    pub::GetVoiceID(voiceID, reader->GetValueString());
            }
        }
        else if (reader->IsHeader("Sound"))
        {
            VoiceLineID msgID = NO_LINE_ID;
            double duration = -1.0;
            while (reader->ReadValue())
            {
                if (reader->IsValue("msg"))
                    msgID = (VoiceLineID)pub::GetNicknameID(reader->GetValueString());
                else if (reader->IsValue("duration"))
                    duration = reader->GetValueFloat(0);
            }

            // A line of duration -1.0 is left out.
            if (duration != -1.0)
            {
                VoiceLine line;
                line.VoiceID = voiceID;
                line.MsgID = msgID;
                line.Duration = (float)duration;
                s_VoiceLines.push_back(line);
            }
        }
    }

    // This sort decides which of two equal keys is found.
    Vc6Sort::Sort(s_VoiceLines.data(), s_VoiceLines.data() + s_VoiceLines.size(), VoiceLineLess);
    return (int)s_VoiceLines.size();
}

// Retail: 0x06f67780
float __cdecl FindVoiceLineDuration(VoiceProfileID voiceID, VoiceLineID msgID)
{
    VoiceLine key;
    key.VoiceID = voiceID;
    key.MsgID = msgID;
    key.Duration = 0.0f;
    std::vector<VoiceLine>::iterator it =
        std::lower_bound(s_VoiceLines.begin(), s_VoiceLines.end(), key, VoiceLineLess);
    if (it != s_VoiceLines.end() && key.MsgID == it->MsgID && key.VoiceID == it->VoiceID)
        return it->Duration;
    return -1.0f;
}

// Retail: 0x06fa6760
void __cdecl LoadVoiceProperties(INIReader* reader)
{
    VoiceProfileID voiceID = NO_VOICE_ID;

    while (reader->ReadHeader())
    {
        if (!reader->IsHeader("mVoiceProp"))
            continue;

        // The existing record of the voice, or a new one that is added at the end of the
        // section.
        VoiceProperties* record = nullptr;
        VoiceProperties fresh;
        bool existing = false;

        while (reader->ReadValue())
        {
            if (reader->IsValue("voice"))
            {
                pub::GetVoiceID(voiceID, reader->GetValueString());
                record = FindVoiceProperties(voiceID);
                if (record != nullptr)
                {
                    existing = true;
                    continue;
                }
                fresh = VoiceProperties();
                fresh.VoiceID = voiceID;
                record = &fresh;
            }
            else if (record == nullptr)
            {
                // One line in the log for the key is enough.
                reader->AcceptName();
                g_Fdump(FDUMP_ERROR,
                        "%s(%d) : *** ERROR: %s line %d: [mVoiceProp] has %s before its voice "
                        "line; the line is left out\n",
                        __FILE__, __LINE__, reader->GetFileName(), reader->GetLineNum(),
                        reader->GetNamePtr());
            }
            else if (reader->IsValue("gender"))
            {
                // "male" is compared case-insensitively, "female" case-sensitively.
                char const* value = reader->GetValueString();
                if (_stricmp(value, "male") == 0)
                    record->Flags |= VOICE_GENDER_MALE;
                else if (strcmp(value, "female") == 0)
                    record->Flags |= VOICE_GENDER_FEMALE;
            }
            else if (reader->IsValue("supports_roles"))
            {
                for (unsigned int index = 0; !reader->IsValueEmpty(index); ++index)
                    record->Flags |= GetVoiceRoleFlags(reader->GetValueString(index));
            }
            else if (reader->IsValue("permutation_count"))
            {
                // The first value of a name is kept.
                unsigned int key = pub::GetNicknameID(reader->GetValueString(0));
                int count = reader->GetValueInt(1);
                record->PermutationCounts.insert(std::make_pair(key, count));
            }
        }

        if (record != nullptr && !existing)
            s_VoiceProperties.push_back(*record);
    }
}

// Retail: 0x06fa6de0
int VoiceProperties::GetPermutationCount(unsigned int nicknameID) const
{
    std::map<unsigned int, int>::const_iterator it = PermutationCounts.find(nicknameID);
    if (it == PermutationCounts.end())
        return 0;
    return it->second;
}

// Retail: 0x06fa6e30
bool VoiceProperties::SupportsRoles(unsigned int mask) const
{
    return (Flags & mask) == mask;
}

// Retail: 0x06fa6e50
VoiceProperties* __cdecl FindVoiceProperties(VoiceProfileID voiceID)
{
    for (VoiceProperties& properties : s_VoiceProperties)
    {
        if (properties.VoiceID == voiceID)
            return &properties;
    }
    return nullptr;
}
