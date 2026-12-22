// Universe\MissionCreatedSolars.ini: the positions and infocards of bases that missions create.
// They have no [Object] in a system file.
//
// Retail: freelancer.exe, the MissionCreatedSolars loader.

#pragma once

//   [MissionCreatedSolar]
//   base     = <base nickname>
//   ids_info = <ids>
//   pos      = x, y, z

#include <vector>
#include "Math/Math3D.h"

struct MissionCreatedSolar
{
    unsigned BaseID;
    Vector Pos;
    int IDsInfo;
};

extern std::vector<MissionCreatedSolar> g_MissionCreatedSolars;
// Set before the file is opened, so a missing file is not tried again.
extern bool g_MissionCreatedSolarsLoaded;

// On the first call.
void LoadMissionCreatedSolars();

// False, with the outputs unchanged, for a base that is not in the file.
bool FindMissionCreatedSolar(unsigned baseID, Vector* outPos, int* outIDsInfo);

// The ids_info of a [MissionCreatedNonDockableSolar] section, for a solar that is no base. False
// for an unknown nickname. The stock file has no such section.
bool FindMissionCreatedNonDockableSolar(unsigned nicknameID, int* outIDsInfo);
