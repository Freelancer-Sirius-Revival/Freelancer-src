// Voice data: the durations of the voice lines ([Voice] and [Sound] of audio\voices_*.ini) and
// the properties of the voices ([mVoiceProp] of the same files and of
// missions\voice_properties.ini).
//
// Retail: Content.dll.

#pragma once

#include <map>
#include <vector>

class INIReader;

// One [Sound] line. The table is sorted by VoiceID, then MsgID.
struct VoiceLine
{
    unsigned int VoiceID;
    unsigned int MsgID;
    float Duration;
};

extern std::vector<VoiceLine> g_VoiceLines;

// Appends the lines of the file and sorts the table. Returns its size.
int __cdecl LoadVoiceLines(INIReader* reader);
// Seconds, or -1 for an unknown line.
float __cdecl FindVoiceLineDuration(unsigned int const* voiceID, unsigned int const* msgID);

// "gender", bits of VoiceProperties::Flags.
enum VoiceGender : unsigned int
{
    VOICE_GENDER_MALE = 0x1,
    VOICE_GENDER_FEMALE = 0x2
};

struct VoiceProperties
{
    unsigned int VoiceID;
    // VoiceGender and VoiceRole bits.
    unsigned int Flags;
    std::map<unsigned int, int> PermutationCounts;  // name of a voice line -> number of recordings

    int GetPermutationCount(unsigned int const* nicknameID) const;
    bool SupportsRoles(unsigned int mask) const;
};

extern std::vector<VoiceProperties> g_VoiceProperties;

void __cdecl LoadVoiceProperties(INIReader* reader);
VoiceProperties* __cdecl FindVoiceProperties(unsigned int const* voiceID);
