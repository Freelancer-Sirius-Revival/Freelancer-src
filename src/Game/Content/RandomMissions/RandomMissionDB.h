// The tables of the random missions: difficulty per story stage (missions\RankDiff.ini), ship
// classes (missions\shipclasses.ini), ship mission properties (ships\shiparch.ini) and solar
// formations (RandomMissions\SolarFormations.ini). The caller opens and closes the reader of
// each loader.
//
// Retail: Content.dll.

#pragma once

#include "RandomMissionLoot.h"
#include "Core/ContentRef.h"
#include "X86Math/X86Math.h"

#include <list>
#include <map>
#include <vector>

class INIReader;

struct RmNamedValue
{
    char const* Name;
    int Value;
};

// Finds a name of an ini file in the table, whatever its case. False for an unknown name; *out then
// stays as it is.
template <typename EnumType, int count>
bool FindRmNamedValue(RmNamedValue const (&table)[count], char const* name, EnumType* out)
{
    for (RmNamedValue const& entry : table)
    {
        if (_stricmp(name, entry.Name) == 0)
        {
            *out = (EnumType)entry.Value;
            return true;
        }
    }
    return false;
}

extern RmNamedValue const RM_SOLAR_TYPES[4];

// The highest difficulty ([RandomMission] max_difficulty of decomp_extended.ini). Higher values
// of the tables and of mbases.ini are cut to it; offers and bonus loot above it are dropped.
extern float g_RmMaxDifficulty;
// The value within 0 and g_RmMaxDifficulty.
float __cdecl ClampRmDifficulty(double value);

constexpr float RM_DIFFICULTY_STEP = 1.3689f;

float GetRmStageDifficulty(int stage);
void __cdecl LoadRankDifficulties(INIReader* reader);
void __cdecl ClearRankDifficulties();

struct CContentPlayerState;

// 0 when no difficulty fits. In single player it stays near that of the story stage; in
// multiplayer it can exceed maxDifficulty.
float __cdecl PickRmMissionDifficulty(CContentPlayerState const* player, float minDifficulty,
                                      float maxDifficulty);

extern std::list<StarSystemID> g_RmDestSystems;

void __cdecl RegisterRmDestSystem(StarSystemID systemID);
void __cdecl ReleaseRmDestSystems();

extern std::map<unsigned int, std::vector<unsigned int>> g_RmShipClasses;

void __cdecl LoadShipClasses(INIReader* reader);
void __cdecl ClearShipClasses();
std::vector<unsigned int>* __cdecl FindShipClass(unsigned int shipClassID);
bool __cdecl FindShipClassByMembers(unsigned int* outShipClassID,
                                    std::vector<unsigned int> const& members);

extern std::map<GameArchetypeID, std::vector<unsigned int>> g_RmShipMissionProperties;

void __cdecl LoadShipMissionProperties(INIReader* reader);
bool __cdecl GetShipMissionProperties(GameArchetypeID shipArchID,
                                      std::vector<unsigned int>* outProperties);

struct RmSolarFormationSlot
{
    bool Mandatory;
    Matrix Orientation;
    Vector Position;
    RmSolarType SolarType;
};

struct RmSolarFormation
{
    unsigned int Nickname;
    std::vector<RmSolarFormationSlot> Slots;

    void CollectOptionalSlotTypes(std::vector<RmSolarType>* outTypes) const;
    void CollectMandatorySlotTypes(std::vector<RmSolarType>* outTypes) const;
    int GetSlotCount() const;
    RmSolarFormationSlot* GetSlot(unsigned int index);
};

std::map<unsigned int, RmSolarFormation>* __cdecl GetSolarFormations();
void __cdecl LoadSolarFormations(INIReader* reader);
