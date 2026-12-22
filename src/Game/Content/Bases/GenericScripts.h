// The generic bar scripts (scripts\gcs\genericScripts.ini), the scripts a voice must not play
// (scripts\gcs\GCSExcl.ini) and the behavior of a bar character built from them.
//
// Retail: Content.dll.

#pragma once

#include "BaseDB.h"
#include "Common/Costume.h"
#include "Common/RoomData.h"

#include <map>
#include <string>
#include <vector>

struct CharacterBehaviorDescription;

// The parts of a bar conversation, named by "set_segment".
enum GenericScriptSegmentType
{
    GSEG_FIDGET = 0x00,
    GSEG_A01AG = 0x01,
    GSEG_A02AG = 0x02,
    GSEG_A02CG = 0x03,
    GSEG_A02DG = 0x04,
    GSEG_A02EB = 0x05,
    GSEG_A03AG = 0x06,
    GSEG_A04AG = 0x07,
    GSEG_C01AR = 0x08,
    GSEG_D01AN = 0x09,
    GSEG_D01BG = 0x0a,
    GSEG_D01CG = 0x0b,
    GSEG_D01DG = 0x0c,
    GSEG_D01FG = 0x0d,
    GSEG_D01FGM = 0x0e,
    GSEG_D01HG = 0x0f,
    GSEG_D01KG = 0x10,
    GSEG_D01KGM = 0x11,
    GSEG_D02AP = 0x12,
    GSEG_D02APM = 0x13,
    GSEG_D02BP = 0x14,
    GSEG_D02DP = 0x15,
    GSEG_D02EP = 0x16,
    GSEG_D03AN = 0x17,
    GSEG_D04AG = 0x18,
    GSEG_D04BB = 0x19,
    GSEG_D05AP = 0x1a,
    GSEG_D05BP = 0x1b,
    GSEG_D06AG = 0x1c,
    GSEG_D07AG = 0x1d,
    GSEG_D07BG = 0x1e,
    GSEG_F01AB = 0x1f,
    GSEG_F01BB = 0x20,
    GSEG_F01DG = 0x21,
    GSEG_F01EG = 0x22,
    GSEG_F01FG = 0x23,
    GSEG_F01JG = 0x24,
    GSEG_F02AP = 0x25,
    GSEG_F03AR = 0x26,
    GSEG_F03BR = 0x27,
    GSEG_F03CR = 0x28,
    GSEG_F03DR = 0x29,
    GSEG_F04AG = 0x2a,
    GSEG_F04DG = 0x2b,
    GSEG_F04FG = 0x2c,
    GSEG_F04GP = 0x2d,
    GSEG_F05AG = 0x2e,
    GSEG_F05BG = 0x2f,
    GSEG_F05CG = 0x30,
    GSEG_F06AP = 0x31,
    GSEG_F07AP = 0x32,
    GSEG_F07BP = 0x33,
    GSEG_F07CP = 0x34,
    GSEG_F08DR = 0x35,
    GSEG_F08BR = 0x36,
    GSEG_F08CR = 0x37,
    GSEG_F09BP = 0x38,
    GSEG_F10AR = 0x39,
    GSEG_F10BR = 0x3a,
    GSEG_F10BRM = 0x3b,
    GSEG_W01CG = 0x3c,
    GSEG_W01BB = 0x3d,
    GSEG_W02AF = 0x3e,
    GSEG_W03BB = 0x3f,
    GSEG_W04BP = 0x40,
    GSEG_W04CP = 0x41,
    GSEG_COUNT = 0x42,   // also stands for no segment
};

// Gender 0 is "male", posture 0 is "stand"; any other value counts as 1.
constexpr int GENERIC_SCRIPT_GENDER_COUNT = 2;
constexpr int GENERIC_SCRIPT_POSTURE_COUNT = 2;

// Script names. Index: posture + 2 * (gender + 2 * segment).
extern std::vector<std::string>
    g_GenericScripts[GSEG_COUNT * GENERIC_SCRIPT_GENDER_COUNT * GENERIC_SCRIPT_POSTURE_COUNT];

// Voice id -> names of the scripts the voice must not play.
extern std::map<unsigned int, std::vector<std::string>> g_GcsExclusions;

void __cdecl LoadGenericScripts(char const* path);
void __cdecl UnloadGenericScripts();
void __cdecl LoadGcsExclusions(char const* path);

// A random script that voiceID may play, or null.
char const* __cdecl PickGenericScript(GenericScriptSegmentType segment, CostumeGender gender,
                                       SetpointPosture posture, unsigned int voiceID);
char const* __cdecl PickFidgetScript(CostumeGender gender, SetpointPosture posture);

// Builds the behavior of a character from its role and offer and starts it.
void __cdecl StartBarCharacterScript(BarCharacterList::iterator character);
