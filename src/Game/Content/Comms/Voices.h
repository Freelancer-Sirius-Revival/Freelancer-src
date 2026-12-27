// Voice data: the durations of the voice lines ([Voice] and [Sound] of audio\voices_*.ini) and
// the properties of the voices ([mVoiceProp] of the same files and of
// missions\voice_properties.ini).
//
// Retail: Content.dll.

#pragma once

#include <map>

class INIReader;

// Appends the lines of the file and sorts the table. Returns its size.
int __cdecl LoadVoiceLines(INIReader* reader);
// Seconds, or -1 for an unknown line.
float __cdecl FindVoiceLineDuration(unsigned int voiceID, unsigned int msgID);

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

    int GetPermutationCount(unsigned int nicknameID) const;
    bool SupportsRoles(unsigned int mask) const;
};

void __cdecl LoadVoiceProperties(INIReader* reader);
VoiceProperties* __cdecl FindVoiceProperties(unsigned int voiceID);
