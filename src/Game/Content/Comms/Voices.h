// Voice data: the durations of the voice lines ([Voice] and [Sound] of audio\voices_*.ini) and
// the properties of the voices ([mVoiceProp] of the same files and of
// missions\voice_properties.ini).
//
// Retail: Content.dll.

#pragma once

#include <map>

#include "Common/IDTypes.h"

class INIReader;

// Appends the lines of the file and sorts the table. Returns its size.
int __cdecl LoadVoiceLines(INIReader* reader);
// Seconds, or -1 for an unknown line.
float __cdecl FindVoiceLineDuration(VoiceProfileID voiceID, VoiceLineID msgID);

// "gender", bits of VoiceProperties::Flags.
enum VoiceGender : unsigned int
{
    VOICE_GENDER_MALE = 0x1,
    VOICE_GENDER_FEMALE = 0x2
};

struct VoiceProperties
{
    VoiceProfileID VoiceID = NO_VOICE_ID;
    // VoiceGender and VoiceRole bits.
    unsigned int Flags = 0;
    std::map<unsigned int, int> PermutationCounts;  // name of a voice line -> number of recordings

    int GetPermutationCount(unsigned int nicknameID) const;
    bool SupportsRoles(unsigned int mask) const;
};

void __cdecl LoadVoiceProperties(INIReader* reader);
VoiceProperties* __cdecl FindVoiceProperties(VoiceProfileID voiceID);
